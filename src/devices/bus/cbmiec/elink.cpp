// license:BSD-3-Clause
// copyright-holders:Mike Naberezny
/**********************************************************************

    Progressive Peripherals & Software E-Link
    IEC to IEEE-488 interface emulation

*********************************************************************/

/*

The E-Link is a transparent interface like the Interpod.  It has an IEC
cable that connects to a computer and a card edge like on the PETs to
connect IEEE-488 peripherals.  There is no configuration of any kind,
just hook it up and it translates IEC to IEEE-488.

The board has "310212 REV 3" on the underside.  There are no reference
designators (e.g. "U1") anywhere on the board.

List of all chips on the board:

    CPU      - R65C02 (only NMOS instructions used)
    VIA      - R6522
    ROM      - NEC D2732C PROM (only the upper 2K is used)
    IEEE-488 - TI 75160 and 75161 pair
    XTAL     - 1 MHz

Note there is no RAM chip (the VIA Timer 1 registers are used as a
2-byte stack!).  There is also no IEC driver chip like the 7406 in
the Commodore IEC drives.

https://mikenaberezny.com/commodore/devices/c64-128/elink-ieee-488-interface/

*/

#include "emu.h"
#include "elink.h"



//**************************************************************************
//  MACROS / CONSTANTS
//**************************************************************************

#define R65C02_TAG      "maincpu"
#define R6522_TAG       "via"
#define DS75160A_TAG    "ds75160a"
#define DS75161A_TAG    "ds75161a"



//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************

DEFINE_DEVICE_TYPE(CBM_ELINK, cbm_elink_device, "cbm_elink", "Progressive Peripherals & Software E-Link")


//-------------------------------------------------
//  ROM( elink )
//-------------------------------------------------

ROM_START( elink )
	ROM_REGION( 0x1000, R65C02_TAG, 0 )
	// D2732C PROM has no label and there's no reference designator on the board
	ROM_LOAD( "elink.bin", 0x0000, 0x1000, CRC(1cb06880) SHA1(17710ca33e4c663cf4939fe08979a7c43e3874ba) )
ROM_END


//-------------------------------------------------
//  rom_region - device-specific ROM region
//-------------------------------------------------

const tiny_rom_entry *cbm_elink_device::device_rom_region() const
{
	return ROM_NAME( elink );
}


//-------------------------------------------------
//  ADDRESS_MAP( elink_mem )
//-------------------------------------------------

void cbm_elink_device::elink_mem(address_map &map)
{
	map(0x0100, 0x010f).mirror(0x7ef0).r(FUNC(cbm_elink_device::via_r)).w(m_via, FUNC(via6522_device::write));
	map(0x8000, 0x8fff).mirror(0x7000).rom().region(R65C02_TAG, 0);
}


//-------------------------------------------------
//  via_r - VIA read
//-------------------------------------------------

uint8_t cbm_elink_device::via_r(offs_t offset)
{
	// port B samples the IEC bus
	if (offset == 0 && !m_bus->sample_ready(*m_maincpu))
		return 0xff;

	// ports A and B sample the IEEE-488 bus
	if ((offset == 0 || offset == 1 || offset == 15) && !m_ieee->sample_ready(*m_maincpu))
		return 0xff;

	return m_via->read(offset);
}

uint8_t cbm_elink_device::via_pa_r()
{
	/*

	    bit     description

	    PA0     DIO1
	    PA1     DIO2
	    PA2     DIO3
	    PA3     DIO4
	    PA4     DIO5
	    PA5     DIO6
	    PA6     DIO7
	    PA7     DIO8

	*/

	return m_ieee1->read();
}

void cbm_elink_device::via_pa_w(uint8_t data)
{
	m_ieee1->write(data);
}

uint8_t cbm_elink_device::via_pb_r()
{
	/*

	    bit     description

	    PB0     IEC DATA sense
	    PB1
	    PB2     NDAC sense (when TE is high)
	    PB3     NRFD sense (when TE is high)
	    PB4     DAV sense (when TE is low)
	    PB5     EOI sense (when TE is low)
	    PB6     IEC ATN sense
	    PB7     IEC CLK sense

	*/

	uint8_t data = 0;

	data |= m_bus->data_r();
	data |= m_ieee2->ndac_r() << 2;
	data |= m_ieee2->nrfd_r() << 3;
	data |= m_ieee2->dav_r() << 4;
	data |= m_ieee2->eoi_r() << 5;
	data |= m_bus->atn_r() << 6;
	data |= m_bus->clk_r() << 7;

	return data;
}

void cbm_elink_device::via_pb_w(uint8_t data)
{
	/*

	    bit     description

	    PB0
	    PB1     IEC DATA drive, inverted
	    PB2     NDAC drive (when TE is low)
	    PB3     NRFD drive (when TE is low)
	    PB4     DAV drive (when TE is high)
	    PB5     EOI drive (when TE is high)
	    PB6
	    PB7     IEC CLK drive (when PB7 is an output)

	*/

	m_bus->data_w(this, !BIT(data, 1));
	m_bus->clk_w(this, BIT(data, 7));

	m_ieee2->ndac_w(BIT(data, 2));
	m_ieee2->nrfd_w(BIT(data, 3));
	m_ieee2->dav_w(BIT(data, 4));
	m_ieee2->eoi_w(BIT(data, 5));
}

void cbm_elink_device::via_ca2_w(int state)
{
	m_ieee1->te_w(state);
	m_ieee2->te_w(state);
}


//-------------------------------------------------
//  device_add_mconfig - add device configuration
//-------------------------------------------------

void cbm_elink_device::device_add_mconfig(machine_config &config)
{
	R65C02(config, m_maincpu, XTAL(1'000'000));
	m_maincpu->set_addrmap(AS_PROGRAM, &cbm_elink_device::elink_mem);

	MOS6522(config, m_via, XTAL(1'000'000));
	m_via->irq_handler().set_inputline(m_maincpu, m6502_device::IRQ_LINE);
	m_via->readpa_handler().set(FUNC(cbm_elink_device::via_pa_r));
	m_via->readpb_handler().set(FUNC(cbm_elink_device::via_pb_r));
	m_via->writepa_handler().set(FUNC(cbm_elink_device::via_pa_w));
	m_via->writepb_handler().set(FUNC(cbm_elink_device::via_pb_w));
	m_via->ca2_handler().set(FUNC(cbm_elink_device::via_ca2_w));
	m_via->cb2_handler().set(m_ieee2, FUNC(ds75161a_device::atn_w));

	DS75160A(config, m_ieee1);
	m_ieee1->read_callback().set(m_ieee, FUNC(ieee488_device::dio_r));
	m_ieee1->write_callback().set(m_ieee, FUNC(ieee488_device::host_dio_w));

	DS75161A(config, m_ieee2);
	m_ieee2->in_ren().set(m_ieee, FUNC(ieee488_device::ren_r));
	m_ieee2->in_ifc().set(m_ieee, FUNC(ieee488_device::ifc_r));
	m_ieee2->in_ndac().set(m_ieee, FUNC(ieee488_device::ndac_r));
	m_ieee2->in_nrfd().set(m_ieee, FUNC(ieee488_device::nrfd_r));
	m_ieee2->in_dav().set(m_ieee, FUNC(ieee488_device::dav_r));
	m_ieee2->in_eoi().set(m_ieee, FUNC(ieee488_device::eoi_r));
	m_ieee2->in_atn().set(m_ieee, FUNC(ieee488_device::atn_r));
	m_ieee2->in_srq().set(m_ieee, FUNC(ieee488_device::srq_r));
	m_ieee2->out_ren().set(m_ieee, FUNC(ieee488_device::host_ren_w));
	m_ieee2->out_ifc().set(m_ieee, FUNC(ieee488_device::host_ifc_w));
	m_ieee2->out_ndac().set(m_ieee, FUNC(ieee488_device::host_ndac_w));
	m_ieee2->out_nrfd().set(m_ieee, FUNC(ieee488_device::host_nrfd_w));
	m_ieee2->out_dav().set(m_ieee, FUNC(ieee488_device::host_dav_w));
	m_ieee2->out_eoi().set(m_ieee, FUNC(ieee488_device::host_eoi_w));
	m_ieee2->out_atn().set(m_ieee, FUNC(ieee488_device::host_atn_w));
	m_ieee2->out_srq().set(m_ieee, FUNC(ieee488_device::host_srq_w));

	ieee488_device::add_cbm_devices(config, nullptr);
}



//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  cbm_elink_device - constructor
//-------------------------------------------------

cbm_elink_device::cbm_elink_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, CBM_ELINK, tag, owner, clock),
	device_cbm_iec_interface(mconfig, *this),
	m_maincpu(*this, R65C02_TAG),
	m_via(*this, R6522_TAG),
	m_ieee1(*this, DS75160A_TAG),
	m_ieee2(*this, DS75161A_TAG),
	m_ieee(*this, IEEE488_TAG)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void cbm_elink_device::device_start()
{
	m_via->write_ca1(1);
}


//-------------------------------------------------
//  cbm_iec_atn -
//-------------------------------------------------

void cbm_elink_device::cbm_iec_atn(int state)
{
	m_via->write_ca1(state);
}


//-------------------------------------------------
//  cbm_iec_reset -
//-------------------------------------------------

void cbm_elink_device::cbm_iec_reset(int state)
{
	if (!state)
	{
		reset();
	}
}
