// license:BSD-3-Clause
// copyright-holders:Dave L. Rand
/*
 * Data Technology Corporation 86-1 Multibus host adaptor (ASSY 003-00002) for a SASI controller.
 * In the Siemens PC-MX2 it carries an OMTI 5400: the disk, diskette and tape subsystem.
 *
 * The host adaptor is plain TTL: a register file, two 24-bit bus-master address counters and a
 * SASI port.  The register use below is read from the PC-MX2 boot ROM and from
 * the SINIX "sa" driver:
 *
 *   base+0  write: start a command, bit 0 = interrupt on completion (the ROM writes 0 or 2 and
 *           polls), bit 2 = hold the controller in reset (SINIX, after a streamer failure);
 *           read: bit 7 = command complete, and the read releases the interrupt
 *   base+1  read: completion status byte from the controller (bits 0-1 non-zero = error)
 *   base+2, +3, +6  data buffer address, low / mid / high
 *   base+4, +5, +7  command descriptor block address, low / mid / high
 *
 * The adaptor's own manual has not been found.  The S-100 member of the family (DTC-10 Host
 * Adapter Specification, Data Technology Corporation, January 14, 1981) does the SASI handshake
 * by programmed I/O: its driver keeps a command pointer (CIOPB) and a data pointer (DMA), feeds
 * the command bytes on REQ, moves the data, then takes the completion status byte and the zero
 * message byte.  The Multibus registers above are those two pointers and that status byte held
 * in hardware, with the handshake run by the board as a bus master: it selects the controller,
 * answers each REQ from the pointer the bus phase names, and reports completion when the
 * controller leaves the bus.
 *
 * TODO:
 *  - a byte moves in no time; the length of the bus-master cycle is not known
 *  - interrupt and switch behaviour are inferred; bit 1 of the start byte is not understood
 *    (the ROM sets it per call, SINIX sets it on every command that moves data)
 *  - the controller is selected as SASI address 0; the board's address switches are not modelled
 */

#include "emu.h"
#include "dtc86.h"

#include "bus/nscsi/devices.h"
#include "machine/nscsi_bus.h"
#include "machine/nscsi_cb.h"

#include <algorithm>

#define VERBOSE (0)
#include "logmacro.h"

namespace {

class multibus_dtc86_device
	: public device_t
	, public device_multibus_interface
{
public:
	multibus_dtc86_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock)
		: device_t(mconfig, MULTIBUS_DTC86, tag, owner, clock)
		, device_multibus_interface(mconfig, *this)
		, m_sasi(*this, "sasi:7:scsicb")
		, m_irq_timer(nullptr)
		, m_byte_timer(nullptr)
		, m_reg{}
		, m_cdbp(0)
		, m_datap(0)
		, m_active(false)
		, m_done(false)
		, m_irq(false)
		, m_installed(false)
	{
	}

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	u16 reg_r(offs_t offset);
	void reg_w(offs_t offset, u16 data, u16 mem_mask);
	void command();
	void bsy_w(int state);
	void req_w(int state);
	TIMER_CALLBACK_MEMBER(byte);
	TIMER_CALLBACK_MEMBER(complete) { m_irq = true; int_w<2>(0); }   // Multibus INT is active low

	required_device<nscsi_callback_device> m_sasi;

	emu_timer *m_irq_timer;
	emu_timer *m_byte_timer;
	u8 m_reg[8];
	u32 m_cdbp;                     // command descriptor block address counter
	u32 m_datap;                    // data buffer address counter
	bool m_active;                  // a command is on the bus
	bool m_done;
	bool m_irq;
	bool m_installed;
};

void multibus_dtc86_device::device_add_mconfig(machine_config &config)
{
	NSCSI_BUS(config, "sasi");
	NSCSI_CONNECTOR(config, "sasi:0", default_scsi_devices, "omti5400");
	NSCSI_CONNECTOR(config, "sasi:7", default_scsi_devices, "scsicb", true)
		.option_add_internal("scsicb", NSCSI_CB)
		.machine_config([this](device_t *device) {
			downcast<nscsi_callback_device &>(*device).bsy_callback().set(*this, FUNC(multibus_dtc86_device::bsy_w));
			downcast<nscsi_callback_device &>(*device).req_callback().set(*this, FUNC(multibus_dtc86_device::req_w));
		});
}

void multibus_dtc86_device::device_start()
{
	m_irq_timer = timer_alloc(FUNC(multibus_dtc86_device::complete), this);
	m_byte_timer = timer_alloc(FUNC(multibus_dtc86_device::byte), this);

	save_item(NAME(m_reg));
	save_item(NAME(m_cdbp));
	save_item(NAME(m_datap));
	save_item(NAME(m_active));
	save_item(NAME(m_done));
	save_item(NAME(m_irq));
}

void multibus_dtc86_device::device_reset()
{
	if (!m_installed)
	{
		// the PC-MX2 boot ROM and SINIX address the register file at Multibus I/O 0x0800
		m_bus->space(AS_IO).install_readwrite_handler(0x0800, 0x0807,
			read16sm_delegate(*this, FUNC(multibus_dtc86_device::reg_r)),
			write16s_delegate(*this, FUNC(multibus_dtc86_device::reg_w)));
		m_installed = true;
	}
	int_w<2>(1);
	m_irq = false;
	m_done = false;
	m_active = false;
	m_irq_timer->adjust(attotime::never);
	m_byte_timer->adjust(attotime::never);
	std::fill(std::begin(m_reg), std::end(m_reg), 0);

	m_sasi->sel_w(0);
	m_sasi->ack_w(0);
	m_sasi->write(0);
	m_sasi->rst_w(1);
	m_sasi->rst_w(0);
}

u16 multibus_dtc86_device::reg_r(offs_t offset)
{
	u16 data = u16(m_reg[offset * 2]) | (u16(m_reg[offset * 2 + 1]) << 8);
	if (offset == 0 && m_done)
	{
		data |= 0x80;
		if (m_irq && !machine().side_effects_disabled())
		{
			m_irq = false;
			int_w<2>(1);
		}
	}
	return data;
}

void multibus_dtc86_device::reg_w(offs_t offset, u16 data, u16 mem_mask)
{
	bool const in_reset = BIT(m_reg[0], 2);
	if (ACCESSING_BITS_0_7)
		m_reg[offset * 2] = data & 0xff;
	if (ACCESSING_BITS_8_15)
		m_reg[offset * 2 + 1] = data >> 8;
	if (offset == 0 && ACCESSING_BITS_0_7)
	{
		if (BIT(data, 2))
		{
			// the reset line to the controller, held for as long as the bit is set
			m_irq_timer->adjust(attotime::never);
			m_byte_timer->adjust(attotime::never);
			m_irq = false;
			int_w<2>(1);
			m_done = false;
			m_active = false;
			m_sasi->sel_w(0);
			m_sasi->ack_w(0);
			m_sasi->write(0);
			m_sasi->rst_w(1);
		}
		else if (in_reset)
			m_sasi->rst_w(0);
		else
			command();
	}
}

// load the two address counters and select the controller
void multibus_dtc86_device::command()
{
	if (m_active)
	{
		logerror("start ignored: a command is still on the bus\n");
		return;
	}

	m_cdbp = u32(m_reg[4]) | (u32(m_reg[5]) << 8) | (u32(m_reg[7]) << 16);
	m_datap = u32(m_reg[2]) | (u32(m_reg[3]) << 8) | (u32(m_reg[6]) << 16);

	if (m_irq)
		int_w<2>(1);
	m_irq = false;
	m_done = false;
	m_irq_timer->adjust(attotime::never);

	LOG("start %02x cdb %06x data %06x\n", m_reg[0], m_cdbp, m_datap);

	m_active = true;
	m_sasi->write(0x01);
	m_sasi->sel_w(1);
}

void multibus_dtc86_device::bsy_w(int state)
{
	if (!m_active)
		return;

	if (state)
	{
		// the controller has answered the selection
		m_sasi->sel_w(0);
		m_sasi->write(0);
	}
	else
	{
		// the controller has left the bus: the command is complete
		m_active = false;
		m_done = true;
		// bit 0 of the start byte asks for an interrupt: the boot ROM polls, SINIX sets it and waits
		if (BIT(m_reg[0], 0))
			m_irq_timer->adjust(attotime::from_usec(500));
	}
}

void multibus_dtc86_device::req_w(int state)
{
	if (!m_active)
		return;

	if (state)
		m_byte_timer->adjust(attotime::zero);
	else
	{
		m_sasi->ack_w(0);
		m_sasi->write(0);
	}
}

// one byte, to or from the place the bus phase names
TIMER_CALLBACK_MEMBER(multibus_dtc86_device::byte)
{
	if (!m_active || !m_sasi->req_r())
		return;

	address_space &memory = m_bus->space(AS_PROGRAM);
	if (!m_sasi->io_r())
	{
		u32 &pointer = m_sasi->cd_r() ? m_cdbp : m_datap;
		m_sasi->write(memory.read_byte(pointer));
		pointer = (pointer + 1) & 0xffffff;
	}
	else if (!m_sasi->cd_r())
	{
		memory.write_byte(m_datap, m_sasi->read());
		m_datap = (m_datap + 1) & 0xffffff;
	}
	else if (!m_sasi->msg_r())
		m_reg[1] = m_sasi->read();       // completion status; the message byte after it is only acknowledged

	m_sasi->ack_w(1);
}

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(MULTIBUS_DTC86, device_multibus_interface, multibus_dtc86_device, "dtc86", "DTC 86-1 Multibus SASI host adaptor")
