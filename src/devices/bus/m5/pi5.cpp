// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************

    M5 PI-5 parallel interface

    An 8255 (ports A, B, C and control at I/O 0x70-0x73) wired straight to a 34-pin connector, which
    also carries the /RST signal of the m.5. Made primarily for the FD-5 floppy disk unit, the only
    known "intelligent peripheral": for it, group A is set to mode 2, group B to mode 0, port B to
    output and port C lower to input. It can also be used as a general parallel interface.

    Port signals used with intelligent peripherals:
    PA0-PA7   data (bidirectional)
    PC7/OBF   transmit strobe -> peripheral      PC6/ACK   acknowledge <- peripheral
    PC4/STB   receive strobe <- peripheral       PC5/IBF   acknowledge -> peripheral
    PB0-PB2   address signals (AD0-AD2)          PB3       PIO/peripheral switch (0 = intelligent)
    PB6       /NMI system reset                  PB7       /RTY sequence reset
    PC0       CMD (command/status data) <-       PC1       DTO (input/output request) <-
    PC2       /RFD (request for data) <-, 10K pull-up

    TODO:
    - no general devices for the port (nothing connected reads 0xff)

 ***********************************************************************************************************/

#include "emu.h"
#include "pi5.h"

#include "fd5.h"


//-------------------------------------------------
//  GLOBAL VARIABLES
//-------------------------------------------------

DEFINE_DEVICE_TYPE(M5_PI5_PORT, m5_pi5_port_device, "m5_pi5_port", "M5 PI-5 parallel port")
DEFINE_DEVICE_TYPE(M5_ROM_PI5, m5_pi5_device, "m5_pi5", "Sord PI-5 Parallel I/O Cartridge")


//**************************************************************************
//  PI-5 port
//**************************************************************************

device_m5_pi5_interface::device_m5_pi5_interface(const machine_config &mconfig, device_t &device)
	: device_interface(device, "m5pi5")
	, m_port(nullptr)
{
}

device_m5_pi5_interface::~device_m5_pi5_interface()
{
}

i8255_device &device_m5_pi5_interface::ppi()
{
	return m_port->ppi();
}

m5_pi5_port_device::m5_pi5_port_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, M5_PI5_PORT, tag, owner, clock)
	, device_single_card_slot_interface<device_m5_pi5_interface>(mconfig, *this)
	, m_ppi(*this, finder_base::DUMMY_TAG)
	, m_card(nullptr)
{
}

void m5_pi5_port_device::device_start()
{
	m_card = get_card_device();
	if (m_card)
		m_card->m_port = this;
}


//**************************************************************************
//  PI-5 cart
//**************************************************************************

static void m5_pi5_cards(device_slot_interface &device)
{
	device.option_add("fd5", M5_FD5);
}

m5_pi5_device::m5_pi5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, M5_ROM_PI5, tag, owner, clock)
	, device_m5_cart_interface(mconfig, *this)
	, m_ppi(*this, "ppi")
	, m_port(*this, "port")
{
}

void m5_pi5_device::device_add_mconfig(machine_config &config)
{
	I8255(config, m_ppi);
	m_ppi->in_pa_callback().set(m_port, FUNC(m5_pi5_port_device::pa_r));
	m_ppi->out_pa_callback().set(m_port, FUNC(m5_pi5_port_device::pa_w));
	m_ppi->out_pb_callback().set(m_port, FUNC(m5_pi5_port_device::pb_w));
	m_ppi->in_pc_callback().set(m_port, FUNC(m5_pi5_port_device::pc_r));

	M5_PI5_PORT(config, m_port, m5_pi5_cards, "fd5");
	m_port->set_ppi(m_ppi);
}

void m5_pi5_device::device_start()
{
	// the card does not need any media: the 8255 goes on the bus at start
	if (io_space())
		io_space()->install_readwrite_handler(0x70, 0x73, read8sm_delegate(*m_ppi, FUNC(i8255_device::read)), write8sm_delegate(*m_ppi, FUNC(i8255_device::write)));
}
