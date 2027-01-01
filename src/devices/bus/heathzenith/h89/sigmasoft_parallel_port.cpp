// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  SigmaSoft Universal Parallel Interface Board

  Ports 0-5 go to the IGC interface connector. Ports 6 and 7 are the two
  Centronics interfaces, each with an output and an input connector:
    - a write latches the data on the output connector and pulses its data
      strobe low for about 1 microsecond
    - a read returns the input connector, which carries the printer status

  Port 7 is the first printer port (the IGC manual gives decimal 15 as the
  standard printer address). Status bits through the standard SigmaSoft
  Centronics cable, from the SPC: driver's Ready set option (decimal mask 30,
  ready 24):
    bit 0  data acknowledge
    bit 1  busy
    bit 2  paper empty
    bit 3  selected
    bit 4  no printer error
  Bits 5-7 aren't used by the cable and read high; the manual doesn't say how
  the board treats them.

  TODO
    - add support for hard/floppy drive controller
    - read strobe on the input connectors (unused by a printer)

****************************************************************************/

#include "emu.h"

#include "sigmasoft_parallel_port.h"

//
// Logging defines
//
#define LOG_REG  (1U << 1)   // Shows register setup
#define LOG_FUNC (1U << 2)   // Function calls

#define VERBOSE (0)

#include "logmacro.h"

#define LOGREG(...)        LOGMASKED(LOG_REG, __VA_ARGS__)
#define LOGFUNC(...)       LOGMASKED(LOG_FUNC, __VA_ARGS__)


static constexpr u16 SELECT_ADDR_MASK = 0xf8;

/**
 * The SigmaSoft Parallel Port
 */
sigmasoft_parallel_port::sigmasoft_parallel_port(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: sigmasoft_parallel_port(mconfig, H89BUS_SIGMASOFT_PARALLEL, tag, owner, clock)
{
}

sigmasoft_parallel_port::sigmasoft_parallel_port(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_h89bus_left_card_interface(mconfig, *this)
	, m_jumpers(*this, "JUMPERS")
	, m_centronics(*this, "port%u", 6U)
	, m_cent_data_out(*this, "port%u_data", 6U)
	, m_cent_status_in(*this, "port%u_status", 6U)
{
}

void sigmasoft_parallel_port::device_add_mconfig(machine_config &config)
{
	for (u32 i = 0; i < m_centronics.size(); i++)
	{
		OUTPUT_LATCH(config, m_cent_data_out[i]);
		INPUT_BUFFER(config, m_cent_status_in[i]);

		// a printer on port 7, the first printer port
		CENTRONICS(config, m_centronics[i], centronics_devices, i ? "printer" : nullptr);
		m_centronics[i]->set_output_latch(*m_cent_data_out[i]);
		m_centronics[i]->ack_handler().set(m_cent_status_in[i], FUNC(input_buffer_device::write_bit0));
		m_centronics[i]->busy_handler().set(m_cent_status_in[i], FUNC(input_buffer_device::write_bit1));
		m_centronics[i]->perror_handler().set(m_cent_status_in[i], FUNC(input_buffer_device::write_bit2));
		m_centronics[i]->select_handler().set(m_cent_status_in[i], FUNC(input_buffer_device::write_bit3));
		m_centronics[i]->fault_handler().set(m_cent_status_in[i], FUNC(input_buffer_device::write_bit4));
	}
}

void sigmasoft_parallel_port::centronics_w(u32 n, u8 data)
{
	m_cent_data_out[n]->write(data);

	m_centronics[n]->write_strobe(0);
	m_strobe_timer[n]->adjust(attotime::from_usec(1), n);
}

TIMER_CALLBACK_MEMBER(sigmasoft_parallel_port::strobe_end)
{
	m_centronics[param]->write_strobe(1);
}

void sigmasoft_parallel_port::igc_w(u8 offset, u8 val)
{
}

void sigmasoft_parallel_port::write(offs_t offset, u8 data)
{
	LOGFUNC("%s: write reg 0x%02x: 0x%02x\n", machine().describe_context(), offset, data);

	offset &= 0x07;

	switch (offset)
	{
		case 0:
		case 1:
		case 2:
		case 3:
		case 4:
		case 5:
			igc_w(offset, data);
			break;
		case 6:
		case 7:
			centronics_w(offset - 6, data);
			break;
	}
}

u8 sigmasoft_parallel_port::igc_r(u8 offset)
{
	return 0;
}

u8 sigmasoft_parallel_port::read(offs_t offset)
{
	u8 value = 0;

	offset &= 0x07;

	switch (offset)
	{
		case 0:
		case 1:
		case 2:
		case 3:
		case 4:
		case 5:
			value = igc_r(offset);
			break;
		case 6:
		case 7:
			value = m_cent_status_in[offset - 6]->read();
			break;
	}

	if (!machine().side_effects_disabled())
	{
		LOGFUNC("%s: read reg 0x%02x: 0x%02x\n", machine().describe_context(), offset, value);
	}

	return value;
}

void sigmasoft_parallel_port::device_start()
{
	m_installed = false;

	for (auto &timer : m_strobe_timer)
	{
		timer = timer_alloc(FUNC(sigmasoft_parallel_port::strobe_end), this);
	}

	save_item(NAME(m_installed));
}

void sigmasoft_parallel_port::device_reset()
{
	// the data strobes idle high
	for (u32 i = 0; i < m_centronics.size(); i++)
	{
		m_strobe_timer[i]->reset();
		m_centronics[i]->write_strobe(1);
	}

	ioport_value const jumpers(m_jumpers->read());

	m_enabled = bool(jumpers & 0x20);

	m_base_addr = (jumpers & 0x1f) << 3;

	if (!m_installed)
	{
		if (m_enabled)
		{
			h89bus().install_io_device(m_base_addr, m_base_addr + 7,
				read8sm_delegate(*this, FUNC(sigmasoft_parallel_port::read)),
				write8sm_delegate(*this, FUNC(sigmasoft_parallel_port::write)));
		}

		m_installed = true;
	}
}

static INPUT_PORTS_START( sigmasoft_parallel_port_device )
	PORT_START("JUMPERS")
	PORT_CONFNAME(0x01, 0x01, "Port Address Selection a3" )
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x01, "1")
	PORT_CONFNAME(0x02, 0x00, "Port Address Selection a4" )
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x02, "1")
	PORT_CONFNAME(0x04, 0x00, "Port Address Selection a5" )
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x04, "1")
	PORT_CONFNAME(0x08, 0x00, "Port Address Selection a6" )
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x08, "1")
	PORT_CONFNAME(0x10, 0x00, "Port Address Selection a7" )
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x10, "1")

	PORT_CONFNAME(0x20, 0x20, "Enabled" )
	PORT_CONFSETTING(   0x00, DEF_STR( No ))
	PORT_CONFSETTING(   0x20, DEF_STR( Yes ))
INPUT_PORTS_END

ioport_constructor sigmasoft_parallel_port::device_input_ports() const
{
	return INPUT_PORTS_NAME(sigmasoft_parallel_port_device);
}


/**
 * The SigmaSoft Parallel Port connected to a SigmaSoft IGC board
 */
sigmasoft_parallel_port_igc::sigmasoft_parallel_port_igc(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock):
	sigmasoft_parallel_port(mconfig, H89BUS_SIGMASOFT_PARALLEL_IGC, tag, owner, clock),
	m_tlbc(*this, finder_base::DUMMY_TAG)
{
}

void sigmasoft_parallel_port_igc::igc_w(u8 offset, u8 val)
{
	m_tlbc->sigma_w(offset, val);
}

u8 sigmasoft_parallel_port_igc::igc_r(u8 offset)
{
	return m_tlbc->sigma_r(offset);
}


DEFINE_DEVICE_TYPE_PRIVATE(H89BUS_SIGMASOFT_PARALLEL,     device_h89bus_left_card_interface, sigmasoft_parallel_port,     "sigmasoft_parallel_port",     "SigmaSoft Universal Parallel Board")
DEFINE_DEVICE_TYPE_PRIVATE(H89BUS_SIGMASOFT_PARALLEL_IGC, device_h89bus_left_card_interface, sigmasoft_parallel_port_igc, "sigmasoft_parallel_port_igc", "SigmaSoft Universal Parallel Board connected to SigmaSoft IGC")
