// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  Heathkit Terminal Logic Board (TLB) with the V19 (VT100 emulation) ROM

  V19 was written in 1983 by Bryan Jensen, Doug Washabaugh and
  Chuck Palmer, State College, PA, with later updates through 1993.
  It was developed for internal use at the Penn State University (PSU)
  Engineering Computer Lab.  It replaces the H19 firmware to make the
  terminal compatible with a DEC VT100 (ANSI mode) or VT52.  It was
  named V19 to tell it apart from a real VT100, since it has a 25 line
  screen instead of 24.

  The code is 8K, in two 2732 EPROMs.  These use both ROM sockets on
  the board: the bottom socket (U422 on an H19, U437 on the newer H19A)
  holds 0x0000-0x0fff, and the top socket (U423 on an H19, U436 on an
  H19A) holds 0x1000-0x1fff.  Jumpers on the board are changed so both
  sockets take 2732s and the ROM select is split on A12.  A13 is not
  decoded, so the pair repeats at 0x2000-0x3fff.  Scratchpad RAM, video
  RAM, I/O ports, the font ROM and the keyboard encoder ROM are all
  stock.

  Each terminal's ROM 2 was programmed with its own 6-digit PSU serial
  number in the last 6 bytes (0x1ffa-0x1fff), which the terminal sends
  as its answerback.  The image here has the default "000000".

  The current ROM images were made from the assembler's Intel hex output, with
  unused bytes filled with 0xff, not dumped from actual EPROMs, so flagged
  with BAD_DUMP.

  The DEC special graphics character set is shown using glyphs from the
  stock H19 font, so some characters are approximations.

****************************************************************************/

#include "emu.h"
#include "v19.h"

#include "tlbbase.h"


namespace bus::heathzenith::h19 {

namespace {

/**
 * Heath TLB with V19 ROM
 */
class heath_v19_tlb_device : public heath_tlb_device
{
public:
	heath_v19_tlb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	void mem_map(address_map &map) ATTR_COLD;
};


INPUT_PORTS_START( v19 )
	PORT_INCLUDE( tlb )

	PORT_MODIFY("SW401")
	// follows the divisor table in the firmware, 0 and 1 both select 110
	PORT_DIPNAME( 0x0f, 0x0c, "Baud Rate")        PORT_DIPLOCATION("SW401:1,2,3,4")
	PORT_DIPSETTING(    0x01, "110")
	PORT_DIPSETTING(    0x02, "150")
	PORT_DIPSETTING(    0x03, "300")
	PORT_DIPSETTING(    0x04, "600")
	PORT_DIPSETTING(    0x05, "1200")
	PORT_DIPSETTING(    0x06, "1800")
	PORT_DIPSETTING(    0x07, "2000")
	PORT_DIPSETTING(    0x08, "2400")
	PORT_DIPSETTING(    0x09, "3600")
	PORT_DIPSETTING(    0x0a, "4800")
	PORT_DIPSETTING(    0x0b, "7200")
	PORT_DIPSETTING(    0x0c, "9600")
	PORT_DIPSETTING(    0x0d, "19200")
	// The firmware's parity table has even, odd, mark, space and none.  At
	// power up it clears bits 4 and 5 whenever bit 5 is set, so mark and
	// space can't be selected from the switches.
	PORT_DIPNAME( 0x70, 0x40, "Parity")           PORT_DIPLOCATION("SW401:5,6,7")
	PORT_DIPSETTING(    0x00, "Even")
	PORT_DIPSETTING(    0x10, "Odd")
	PORT_DIPSETTING(    0x40, DEF_STR( None ) )
	PORT_DIPNAME( 0x80, 0x80, "Data Bits")        PORT_DIPLOCATION("SW401:8")
	PORT_DIPSETTING(    0x00, "7")
	PORT_DIPSETTING(    0x80, "8")

	PORT_MODIFY("SW402")
	PORT_DIPNAME( 0x01, 0x00, "Local Echo")       PORT_DIPLOCATION("SW402:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x00, "XON/XOFF")         PORT_DIPLOCATION("SW402:2")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x02, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, "Keyclick")         PORT_DIPLOCATION("SW402:3")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x04, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x00, "Keypad Shifted")   PORT_DIPLOCATION("SW402:4")
	PORT_DIPSETTING(    0x00, DEF_STR( No ) )
	PORT_DIPSETTING(    0x08, DEF_STR( Yes ) )
	PORT_DIPNAME( 0x10, 0x00, "Auto Wrap")        PORT_DIPLOCATION("SW402:5")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x00, "New Line")         PORT_DIPLOCATION("SW402:6")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x20, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "Bell")             PORT_DIPLOCATION("SW402:7")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x40, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "Mode")             PORT_DIPLOCATION("SW402:8")
	PORT_DIPSETTING(    0x00, "VT52")
	PORT_DIPSETTING(    0x80, "ANSI")
INPUT_PORTS_END


ROM_START( v19 )
	ROM_REGION( 0x2000, "maincpu", ROMREGION_ERASEFF )
	// V19 code, built from the assembler's Intel hex file
	ROM_LOAD( "2732_h19_v19_lo.u437",             0x0000, 0x1000, BAD_DUMP CRC(83a1da63) SHA1(5a63a4d9465bc4441b141a90a0bc9c3840921ee0))
	ROM_LOAD( "2732_h19_v19_hi.u436",             0x1000, 0x1000, BAD_DUMP CRC(c4d5e329) SHA1(9db6e50feccf1eae901210cc2c73544130c837b7))

	// Original font
	ROM_REGION( 0x0800, "chargen", 0 )
	ROM_LOAD( "2716_444-29_h19font.u420",         0x0000, 0x0800, CRC(d595ac1d) SHA1(130fb4ea8754106340c318592eec2d8a0deaf3d0))

	// Original keyboard
	ROM_REGION( 0x0800, "keyboard", 0 )
	ROM_LOAD( "2716_444-37_h19keyb.u445",         0x0000, 0x0800, CRC(5c3e6972) SHA1(df49ce64ae48652346a91648c58178a34fb37d3c))
ROM_END


heath_v19_tlb_device::heath_v19_tlb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: heath_tlb_device(mconfig, HEATH_V19, tag, owner, clock)
{
}

void heath_v19_tlb_device::device_add_mconfig(machine_config &config)
{
	heath_tlb_device::device_add_mconfig(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &heath_v19_tlb_device::mem_map);
}

void heath_v19_tlb_device::mem_map(address_map &map)
{
	heath_tlb_device::mem_map(map);

	// two 2732s, selected by A12
	map(0x0000, 0x1fff).mirror(0x2000).rom();
}

const tiny_rom_entry *heath_v19_tlb_device::device_rom_region() const
{
	return ROM_NAME(v19);
}

ioport_constructor heath_v19_tlb_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(v19);
}

} // anonymous namespace

} // namespace bus::heathzenith::h19

DEFINE_DEVICE_TYPE_PRIVATE(HEATH_V19, device_heath_tlb_card_interface, bus::heathzenith::h19::heath_v19_tlb_device, "heath_v19_tlb", "Heath Terminal Logic Board w/ V19 ROM")
