// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Star NL-10 Dot Matrix Printer

**********************************************************************/

/*

Parallel Interface Cartridge PCB Layout
---------------------------------------

HCN-24
8093 1531-1
NL-10 I/F-P

|--|----------------------|--|
|  |---------CN1----------|  |
|                            |
|                            |
|                27256       |
|                            |
|                            |
|         M54610P            |
|                            |
|     |-------CN2------|     |
|-----|----------------|-----|

Notes: (all IC's shown)
      27256   - Mitsubishi MSL27256K-20 32k x8 EPROM (DIP28) labelled 'NLP 1.7'
      M54610P - Mitsubishi M54610P 8-Bit Parallel Data Interface for Printer (DIP36)
      CN1     - 2x22-pin IDC connector
      CN2     - 36-pin Centronics connector

*/

#include "emu.h"
#include "nl10.h"



//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************

DEFINE_DEVICE_TYPE(STAR_NL10, star_nl10_device, "nl10", "Star NL-10 Dot Matrix Printer")


//-------------------------------------------------
//  ROM( nl10 )
//-------------------------------------------------

ROM_START( nl10 )
	ROM_REGION( 0x8000, "rom", 0 )
	ROM_DEFAULT_BIOS("nlc15")
	ROM_SYSTEM_BIOS( 0, "nlc11", "Commodore 64/128 v1.1" )
	ROMX_LOAD( "nlc 1.1.ic2", 0x0000, 0x8000, CRC(be5ef7bd) SHA1(bc2189547e47f6bfaaa115c31dc8a35c353a384e), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "nlc15", "Commodore 64/128 v1.5" )
	ROMX_LOAD( "nlc 1.5.ic2", 0x0000, 0x8000, CRC(748840b6) SHA1(5b3b9e8a93d5d77a49160b3d0c2489ba7be99c9a), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "nlp17", "Standard Parallel v1.7" )
	ROMX_LOAD( "nlp 1.7.ic1", 0x0000, 0x8000, CRC(817304ac) SHA1(4b51941e66bc0265a6d4b90f4b8d538d5b4ef3c2), ROM_BIOS(2) )
ROM_END


//-------------------------------------------------
//  rom_region - device-specific ROM region
//-------------------------------------------------

const tiny_rom_entry *star_nl10_device::device_rom_region() const
{
	return ROM_NAME( nl10 );
}



//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  star_nl10_device - constructor
//-------------------------------------------------

star_nl10_device::star_nl10_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, STAR_NL10, tag, owner, clock),
	device_cbm_iec_interface(mconfig, *this),
	device_centronics_peripheral_interface(mconfig, *this),
	m_maincpu(*this, "maincpu")
{
}


//-------------------------------------------------
//  mem_map - CPU memory map
//-------------------------------------------------

void star_nl10_device::mem_map(address_map &map)
{
	map(0x6000, 0x7fff).ram();
	map(0x8000, 0xffff).rom().region("rom", 0);
}


//-------------------------------------------------
//  device_add_mconfig - machine configuration
//-------------------------------------------------

void star_nl10_device::device_add_mconfig(machine_config &config)
{
	HD6303Y(config, m_maincpu, 8'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &star_nl10_device::mem_map);
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void star_nl10_device::device_start()
{
}


//-------------------------------------------------
//  cbm_iec_reset -
//-------------------------------------------------

void star_nl10_device::cbm_iec_reset(int state)
{
	if (!state)
	{
		reset();
	}
}
