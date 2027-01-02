// license:BSD-3-Clause
// copyright-holders:Patrick Mackinlay

/*
 * Siemens S26361-D279 SERAD serial interface board.
 *
 * This Multibus card was used with several Multibus-based computers from
 * Siemens, including the PC-MX2, MX300 and MX500. It has 3 SCN2681 DUARTs,
 * giving a total of two V24 and four SS97 serial ports. These are controlled
 * by an on-board 8085A microcontroller, with a dual-port RAM mailbox used to
 * communicate with the host.
 *
 * Sources:
 *  - https://oldcomputers-ddns.org/public/pub/rechner/siemens/mx-rm/pc-mx2/manuals/pc-mx2_pc2000_9780_logik.pdf
 *  - https://mx300i.narten.de/view_board.cfm?5EF287A1ABC3F4DCAFEA2BC2FAB8C504041A
 *
 * TODO:
 *  - SS97 ports with power on/reset signals
 */

#include "emu.h"
#include "serad.h"

#define VERBOSE 0
#include "logmacro.h"

DEFINE_DEVICE_TYPE(SERAD, serad_device, "serad", "Siemens S26361-D279 SERAD")

serad_device::serad_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock)
	: device_t(mconfig, SERAD, tag, owner, clock)
	, device_multibus_interface(mconfig, *this)
	, m_cpu(*this, "cpu")
	, m_mbx(*this, "mbx")
	, m_rst65(*this, "rst65")
	, m_duart(*this, "duart%u", 0U)
	, m_port(*this, "port%u", 0U)
	, m_hostint_rel(nullptr)
	, m_hostint_held(false)
	, m_buslock(false)
	, m_lockpend{}
	, m_lockpend_n(0)
	, m_installed(false)
{
}

ROM_START(serad)
	ROM_REGION(0x2000, "cpu", 0)
	ROM_LOAD("361d0279d031__e00422_tex.d31", 0x0000, 0x2000, CRC(369f5fd1) SHA1(6a1c2d351d5552d54d835b7726b3f9b921605d0e))
ROM_END

// the firmware's line settings for an SS97 port: 38400 baud, 7 data bits, odd parity
static DEVICE_INPUT_DEFAULTS_START(ss97_defaults)
	DEVICE_INPUT_DEFAULTS("RS232_TXBAUD", 0xff, RS232_BAUD_38400)
	DEVICE_INPUT_DEFAULTS("RS232_RXBAUD", 0xff, RS232_BAUD_38400)
	DEVICE_INPUT_DEFAULTS("RS232_DATABITS", 0xff, RS232_DATABITS_7)
	DEVICE_INPUT_DEFAULTS("RS232_PARITY", 0xff, RS232_PARITY_ODD)
	DEVICE_INPUT_DEFAULTS("RS232_STOPBITS", 0xff, RS232_STOPBITS_1)
DEVICE_INPUT_DEFAULTS_END

static INPUT_PORTS_START(serad)
	PORT_START("MEM")
	PORT_DIPNAME(0xfff, 0xef7, "Base Address")
	PORT_DIPSETTING(0xef7, "EF7000")
	PORT_DIPSETTING(0xef6, "EF6000")
	PORT_DIPSETTING(0xef5, "EF5000")
	PORT_DIPSETTING(0xef4, "EF4000")
	PORT_DIPSETTING(0xef3, "EF3000")

	// switches S9-S16, one closed: the Multibus interrupt the board raises for the host
	PORT_START("INT")
	PORT_DIPNAME(0xff, 0x08, "Interrupt Level")
	PORT_DIPSETTING(0x00, "None (polled)")
	PORT_DIPSETTING(0x01, "INT0")
	PORT_DIPSETTING(0x02, "INT1")
	PORT_DIPSETTING(0x04, "INT2")
	PORT_DIPSETTING(0x08, "INT3")
	PORT_DIPSETTING(0x10, "INT4")
	PORT_DIPSETTING(0x20, "INT5")
	PORT_DIPSETTING(0x40, "INT6")
	PORT_DIPSETTING(0x80, "INT7")

	PORT_START("PIO")
	PORT_DIPNAME(0xff, 0x10, "I/O Address")
	PORT_DIPSETTING(0x0f, "0F00")
	PORT_DIPSETTING(0x10, "1000")
	PORT_DIPSETTING(0x11, "1100")
	PORT_DIPSETTING(0x12, "1200")
	PORT_DIPSETTING(0x13, "1300")

	PORT_START("IRQ")
	PORT_DIPNAME(0xff, 0x00, "Interrupt")
	PORT_DIPSETTING(0x00, "None")
	PORT_DIPSETTING(0x01, "0")
	PORT_DIPSETTING(0x02, "1")
	PORT_DIPSETTING(0x04, "2")
	PORT_DIPSETTING(0x08, "3")
	PORT_DIPSETTING(0x10, "4")
	PORT_DIPSETTING(0x20, "5")
	PORT_DIPSETTING(0x40, "6")
	PORT_DIPSETTING(0x80, "7")
INPUT_PORTS_END

const tiny_rom_entry *serad_device::device_rom_region() const
{
	return ROM_NAME(serad);
}

ioport_constructor serad_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(serad);
}

void serad_device::device_start()
{
	m_hostint_rel = timer_alloc(FUNC(serad_device::hostint_release), this);

	save_item(NAME(m_hostint_held));
	save_item(NAME(m_buslock));
	save_item(NAME(m_lockpend));
	save_item(NAME(m_lockpend_n));
}

void serad_device::device_reset()
{
	// the firmware probes unmapped addresses continuously
	for (int sp = 0; sp < 4; sp++)
		if (m_cpu->has_space(sp))
			m_cpu->space(sp).set_log_unmap(false);

	// the bus lock is released by a reset, and the writes it held off go through
	if (m_lockpend_n)
		buslock_w<false>(0);
	m_buslock = false;

	// the selected Multibus interrupt idles high
	if (u8 const sel = ioport("INT")->read())
		int_w(std::countr_zero(sel), 1);
	m_hostint_held = false;

	// a receiver with nothing connected idles at mark
	if (!m_port[0]->get_card_device()) m_duart[0]->rx_a_w(1);
	if (!m_port[1]->get_card_device()) m_duart[0]->rx_b_w(1);
	if (!m_port[2]->get_card_device()) m_duart[1]->rx_a_w(1);
	if (!m_port[3]->get_card_device()) m_duart[1]->rx_b_w(1);
	if (!m_port[4]->get_card_device()) m_duart[2]->rx_a_w(1);
	if (!m_port[5]->get_card_device()) m_duart[2]->rx_b_w(1);

	if (!m_installed)
	{
		u32 const mem = ioport("MEM")->read() << 12;
		u32 const pio = ioport("PIO")->read() << 8;

		// the host reads the mailbox RAM directly; its writes are subject to the bus lock
		m_bus->space(AS_PROGRAM).install_rom(mem, mem | 0xfff, m_mbx.target());
		m_bus->space(AS_PROGRAM).install_write_handler(mem, mem | 0xfff,
				write16s_delegate(*this, FUNC(serad_device::mbx_w)));
		m_bus->space(AS_IO).install_write_handler(pio, pio | 0xff, write8smo_delegate(*this, &serad_device::rst55_w<1>, "serad_device::rst55_w"));

		// the host acknowledges an interrupt by clearing the event summary at the head of the
		// mailbox, which releases the interrupt line
		m_bus->space(AS_PROGRAM).install_write_tap(mem, mem | 7, "hostack",
			[this](offs_t offset, u16 &data, u16 mem_mask)
			{
				hostint_ack();
			});

		m_installed = true;
	}
}

void serad_device::device_add_mconfig(machine_config &config)
{
	I8085A(config, m_cpu, 20_MHz_XTAL / 2); // P8085AH-2
	m_cpu->set_addrmap(AS_PROGRAM, &serad_device::mem_map);
	m_cpu->set_addrmap(AS_IO, &serad_device::pio_map);

	INPUT_MERGER_ANY_HIGH(config, m_rst65);
	m_rst65->output_handler().set_inputline(m_cpu, I8085_RST65_LINE);

	SCN2681(config, m_duart[0], 7.3728_MHz_XTAL / 2);
	SCN2681(config, m_duart[1], 7.3728_MHz_XTAL / 2);
	SCN2681(config, m_duart[2], 7.3728_MHz_XTAL / 2);

	m_duart[0]->irq_cb().set(m_rst65, FUNC(input_merger_any_high_device::in_w<0>));
	m_duart[1]->irq_cb().set(m_rst65, FUNC(input_merger_any_high_device::in_w<1>));
	m_duart[2]->irq_cb().set(m_rst65, FUNC(input_merger_any_high_device::in_w<2>));

	RS232_PORT(config, m_port[0], default_rs232_devices, "s97801"); // SS97, the system console
	m_port[0]->set_option_device_input_defaults("null_modem", DEVICE_INPUT_DEFAULTS_NAME(ss97_defaults));
	m_port[0]->set_option_device_input_defaults("terminal", DEVICE_INPUT_DEFAULTS_NAME(ss97_defaults));
	m_port[0]->set_option_device_input_defaults("pty", DEVICE_INPUT_DEFAULTS_NAME(ss97_defaults));
	RS232_PORT(config, m_port[1], default_rs232_devices, nullptr); // SS97
	RS232_PORT(config, m_port[2], default_rs232_devices, nullptr); // V24
	RS232_PORT(config, m_port[3], default_rs232_devices, nullptr); // SS97
	RS232_PORT(config, m_port[4], default_rs232_devices, nullptr); // SS97
	RS232_PORT(config, m_port[5], default_rs232_devices, nullptr); // V24

	m_duart[0]->a_tx_cb().set(m_port[0], FUNC(rs232_port_device::write_txd));
	m_duart[0]->b_tx_cb().set(m_port[1], FUNC(rs232_port_device::write_txd));
	m_duart[0]->outport_cb().set(
		[this](u8 data)
		{
			// clear 0
			// clear 1
			// -
			// -
			m_duart[1]->ip0_w(BIT(data, 4)); // rxrdy0
			m_duart[1]->ip1_w(BIT(data, 5)); // rxrdy1
			m_duart[0]->ip0_w(BIT(data, 6)); // txrdy0
			m_duart[0]->ip1_w(BIT(data, 7)); // txrdy1
		}
	);

	m_duart[1]->a_tx_cb().set(m_port[2], FUNC(rs232_port_device::write_txd));
	m_duart[1]->b_tx_cb().set(m_port[3], FUNC(rs232_port_device::write_txd));
	m_duart[1]->outport_cb().set(
		[this](u8 data)
		{
			m_port[2]->write_rts(BIT(data, 0)); // s2.k2 (rts)
			// clear 3
			// -
			m_port[2]->write_dtr(BIT(data, 3)); // s1.k2 (dtr)
			m_duart[1]->ip2_w(BIT(data, 4)); // rxrdy2
			m_duart[1]->ip3_w(BIT(data, 5)); // rxrdy3
			m_duart[0]->ip2_w(BIT(data, 6)); // txrdy2
			m_duart[0]->ip3_w(BIT(data, 7)); // txrdy3
		}
	);

	m_duart[2]->a_tx_cb().set(m_port[4], FUNC(rs232_port_device::write_txd));
	m_duart[2]->b_tx_cb().set(m_port[5], FUNC(rs232_port_device::write_txd));
	m_duart[2]->outport_cb().set(
		[this](u8 data)
		{
			// clear 4
			m_port[5]->write_rts(BIT(data, 1)); // s2.k5 (rts)
			// resled
			m_port[5]->write_dtr(BIT(data, 3)); // s1.k5 (dtr)
			m_duart[1]->ip4_w(BIT(data, 4)); // rxrdy4
			m_duart[1]->ip5_w(BIT(data, 5)); // rxrdy5
			m_duart[0]->ip4_w(BIT(data, 6)); // txrdy4
			m_duart[0]->ip5_w(BIT(data, 7)); // txrdy5
		}
	);

	m_port[0]->rxd_handler().set(m_duart[0], FUNC(scn2681_device::rx_a_w));
	m_port[0]->cts_handler().set(m_duart[0], FUNC(scn2681_device::ip0_w));
	m_port[0]->dcd_handler().set(m_duart[0], FUNC(scn2681_device::ip2_w));
	m_port[1]->rxd_handler().set(m_duart[0], FUNC(scn2681_device::rx_b_w));
	m_port[1]->cts_handler().set(m_duart[0], FUNC(scn2681_device::ip1_w));
	m_port[1]->dcd_handler().set(m_duart[0], FUNC(scn2681_device::ip3_w));
	m_port[2]->rxd_handler().set(m_duart[1], FUNC(scn2681_device::rx_a_w));
	m_port[2]->cts_handler().set(m_duart[2], FUNC(scn2681_device::ip0_w));
	m_port[3]->rxd_handler().set(m_duart[1], FUNC(scn2681_device::rx_b_w));
	m_port[4]->rxd_handler().set(m_duart[2], FUNC(scn2681_device::rx_a_w));
	m_port[5]->rxd_handler().set(m_duart[2], FUNC(scn2681_device::rx_b_w));
	m_port[5]->cts_handler().set(m_duart[2], FUNC(scn2681_device::ip1_w));
}

void serad_device::mem_map(address_map &map)
{
	map(0x0000, 0x1fff).rom().region("cpu", 0).mirror(0x2000);
	map(0x4000, 0x4fff).ram().share("mbx").mirror(0x3000);
	map(0x8000, 0x87ff).ram();
}

// Host write to the mailbox RAM.  The firmware brackets its read-modify-write of a shared cell
// with the Multibus lock (output 0x40 to lock, 0x50 to unlock), which keeps the host off the bus.
// A host write that arrives while the lock is held is applied when it is released.
void serad_device::mbx_w(offs_t offset, u16 data, u16 mem_mask)
{
	if (m_buslock && m_lockpend_n < std::size(m_lockpend))
	{
		m_lockpend[m_lockpend_n][0] = offset;
		m_lockpend[m_lockpend_n][1] = data;
		m_lockpend[m_lockpend_n][2] = mem_mask;
		m_lockpend_n++;
		return;
	}
	if (ACCESSING_BITS_0_7)
		m_mbx[(offset * 2) & 0xfff] = data & 0xff;
	if (ACCESSING_BITS_8_15)
		m_mbx[(offset * 2 + 1) & 0xfff] = data >> 8;
}

template <bool Lock> void serad_device::buslock_w(u8 data)
{
	m_buslock = Lock;
	if (!Lock)
	{
		for (u8 i = 0; i < m_lockpend_n; i++)
		{
			offs_t const off = m_lockpend[i][0];
			u16 const d = m_lockpend[i][1], m = m_lockpend[i][2];
			if (m & 0x00ff)
				m_mbx[(off * 2) & 0xfff] = d & 0xff;
			if (m & 0xff00)
				m_mbx[(off * 2 + 1) & 0xfff] = d >> 8;
		}
		m_lockpend_n = 0;
	}
}

template void serad_device::buslock_w<true>(u8 data);
template void serad_device::buslock_w<false>(u8 data);

// Output 0x30: the firmware strobes the selected Multibus interrupt after posting an event.  The
// line is held until the host acknowledges, or for the width of the strobe.
void serad_device::hostint_w(u8 data)
{
	u8 const sel = ioport("INT")->read();
	if (!sel)
		return;
	int_w(std::countr_zero(sel), 0);
	m_hostint_held = true;
	m_hostint_rel->adjust(attotime::from_usec(100));
}

TIMER_CALLBACK_MEMBER(serad_device::hostint_release)
{
	hostint_ack();
}

void serad_device::hostint_ack()
{
	if (!m_hostint_held)
		return;
	m_hostint_held = false;
	if (u8 const sel = ioport("INT")->read())
		int_w(std::countr_zero(sel), 1);
}

void serad_device::pio_map(address_map &map)
{
	map(0x00, 0x0f).rw(m_duart[0], FUNC(scn2681_device::read), FUNC(scn2681_device::write)); // duart 0
	map(0x10, 0x1f).rw(m_duart[1], FUNC(scn2681_device::read), FUNC(scn2681_device::write)); // duart 2
	map(0x20, 0x2f).rw(m_duart[2], FUNC(scn2681_device::read), FUNC(scn2681_device::write)); // duart 4
	map(0x30, 0x3f).w(FUNC(serad_device::hostint_w)); // multibus interrupt
	map(0x40, 0x4f).w(FUNC(serad_device::buslock_w<true>));  // multibus lock
	map(0x50, 0x5f).w(FUNC(serad_device::buslock_w<false>)); // multibus unlock
	map(0x60, 0x6f).w(FUNC(serad_device::rst55_w<0>));
	//map(0x70, 0x7f); // TODO: power
}
