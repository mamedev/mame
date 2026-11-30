// license:BSD-3-Clause
// copyright-holders:David Haywood

/*
    Are these (dgunl3227, ra145) actually emulation based? there is a block of 0x40000 bytes at the start of the ROM that doesn't
    appear to be used, very similar in both units.  Banking also seems entirely illogical unless something else is managing it.
    The menu code in both seems to have the same origin, containing a bunch of unused pirate versions of MD games.
    The version of SF2 in the 'ra145' unit is the same as the one in the MSI unit, and expects region to report US even
    when some of the units run at PAL speed?
    It is also confirmed from real hardware videos that these units do not have the usual sprite limits (so masking effect on Sonic title screen fails)
*/

#include "emu.h"
#include "megadriv.h"

namespace {

/*
    PXP3 'RED' - NOT Firecore / RedKid, a different Mega Drive SoC + bank controller

    Reverse engineered from the dump only (all 148 menu entries boot with this):
    - none of the Firecore registers (0xb00000 / 0xb01000, VDP reg 0x18 extended mode, 0xa10104 GPIO
      banking) are used anywhere, the menus use the standard VDP
    - the 128MiB are 4 parts of 32MiB (selected through the mailbox below), each 8MiB starts with the same
      256KiB block (not 68k code: 8x16 VGA font, MD palettes, "/GAME" string, purpose unknown) and the 68k
      sees the 8MiB from offset 0x40000 on (the menus' own pointers confirm 68k address = flash - 0x40000,
      and no game is placed in the last 256KiB of an 8MiB chunk).  Emulated as a 0x40000 rotation per 8MiB
    - at reset the 'MAKE BY ZYX' program at 0x40000 is mapped at 0, it loads graphics and jumps to the main
      menu at 0x100000 ("999999 IN 1", 148 games, list at 0x102910, names at 0x102b7c, order at 0x1032ba)
    - game launch (from RAM): 0xa14400 = 0xbbbb, then a mailbox at 0xa16300: 0xa16308 = 0x5a5a,
      0xa1630a = game id (doubled byte), 0xa1630c = 0x5x5x / 0xaxax (x = 32MiB part), wait until
      0xa16300 == 0x5a5a and 0xa16302 == game id (the other side acknowledges), then write v to
      0xa13000 + (v & 0x1ff): v >> 3 selects the 512KiB unit in the part, with v bit 8 = 8MiB and
      v bit 7 = 16MiB (A23 / A24 swapped, the 5/a nibble mirrors v bit 7), then jump through the reset vector
    - the ZYX program itself also has a 10 game list using byte writes to 0xa13002..0xa1301c (+ 0xa14406 /
      0xa14404 / 0xa14408) and checks the cartridge slot via 0xa16106; 0xa16302-0xa16318 are also written
      with what looks like an LCD initialisation sequence.  Not emulated beyond logging
*/

class megadriv_pxp3red_state : public md_ctrl_state
{
public:
	megadriv_pxp3red_state(const machine_config &mconfig, device_type type, const char *tag) :
		md_ctrl_state(mconfig, type, tag),
		m_rom(*this, "maincpu")
	{ }

	void pxp3red_3b(machine_config &config) ATTR_COLD;
	void pxp3red_6b(machine_config &config) ATTR_COLD;

	void init_pxp();

private:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	void pxp3red(machine_config &config) ATTR_COLD;

	void pxp3red_map(address_map &map) ATTR_COLD;

	uint16_t rom_r(offs_t offset);
	void bank_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t mbox_r(offs_t offset);
	void mbox_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void sys_w(offs_t offset, uint16_t data, uint16_t mem_mask);

	uint32_t screen_update_pxp3red(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	TIMER_CALLBACK_MEMBER(logo_done);

	required_region_ptr<uint16_t> m_rom;
	uint32_t m_base = 0;
	uint8_t m_part = 0;
	uint16_t m_mbox[0x10];
	bool m_logo = false;
	emu_timer *m_logo_timer = nullptr;
};

/*
    The 256KiB block at the start of every 8MiB is firmware for an 8051 type MCU (code from block offset 0x6000,
    stored big endian like the 68k data, starting with a table of LJMPs; MOV DPTR / MOVX / LCALL patterns throughout),
    an 8x16 font and a 320x240 RGB565 (little endian) "PXP3" boot picture at block offset 0x10000.  The MCU most
    likely shows the picture on the LCD before releasing the 68k and later handles the bank switching mailbox,
    which would also explain why the block is repeated in every 8MiB bank.  The MCU is not emulated, the picture
    is shown for a while after reset (HLE) with the 68k held in reset.
*/
uint32_t megadriv_pxp3red_state::screen_update_pxp3red(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	if (!m_logo)
		return screen_update_megadriv(screen, bitmap, cliprect);

	const rectangle &vis = screen.visible_area();
	const uint8_t *const rom = reinterpret_cast<const uint8_t *>(&m_rom[0]);
	for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
	{
		const int sy = (y - vis.min_y) * 240 / vis.height();
		for (int x = cliprect.left(); x <= cliprect.right(); x++)
		{
			const int sx = (x - vis.min_x) * 320 / vis.width();
			const uint32_t a = 0x10000 + (sy * 320 + sx) * 2; // on a little endian host the word swapped region holds the bytes in flash order
			const uint16_t v = rom[a] | (rom[a + 1] << 8);
			bitmap.pix(y, x) = rgb_t(pal5bit(v >> 11), pal6bit(v >> 5), pal5bit(v));
		}
	}
	return 0;
}

TIMER_CALLBACK_MEMBER(megadriv_pxp3red_state::logo_done)
{
	m_logo = false;
	m_maincpu->set_input_line(INPUT_LINE_RESET, CLEAR_LINE);
}

uint16_t megadriv_pxp3red_state::rom_r(offs_t offset)
{
	const uint32_t phys = (m_base + (offset << 1)) & 0x7ffffff;
	const uint32_t dump = (phys & ~0x7fffff) | ((phys + 0x40000) & 0x7fffff);
	return m_rom[dump >> 1];
}

void megadriv_pxp3red_state::bank_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	if (mem_mask == 0xffff)
	{
		// main menu: v written to 0xa13000 + (v & 0x1ff), 512KiB units within the selected 32MiB part
		m_base = (m_part << 25) | ((data & 0x1ff) << 16);
		logerror("write to banking register %02x %04x (new bank is %08x)\n", offset, data, m_base);
	}
	else
	{
		logerror("byte write to banking register %02x %04x %04x\n", offset, data, mem_mask);
	}
}

uint16_t megadriv_pxp3red_state::mbox_r(offs_t offset)
{
	switch (offset)
	{
	case 0: return m_mbox[4]; // echoes 0xa16308
	case 1: return m_mbox[5]; // echoes 0xa1630a
	}
	return m_mbox[offset];
}

void megadriv_pxp3red_state::mbox_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_mbox[offset]);
	if (offset == 6) // 0xa1630c
	{
		m_part = data & 3;
		logerror("%s: mailbox part %d (%04x)\n", machine().describe_context(), m_part, data);
	}
}

void megadriv_pxp3red_state::sys_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	logerror("%s: sys %06x = %04x & %04x\n", machine().describe_context(), 0xa14400 + offset * 2, data, mem_mask);
}

void megadriv_pxp3red_state::pxp3red_map(address_map &map)
{
	megadriv_68k_base_map(map);
	map(0x000000, 0x3fffff).r(FUNC(megadriv_pxp3red_state::rom_r));
	map(0xa13000, 0xa131ff).w(FUNC(megadriv_pxp3red_state::bank_w));
	map(0xa14400, 0xa1440f).w(FUNC(megadriv_pxp3red_state::sys_w));
	map(0xa16300, 0xa1631f).rw(FUNC(megadriv_pxp3red_state::mbox_r), FUNC(megadriv_pxp3red_state::mbox_w));
}

void megadriv_pxp3red_state::machine_start()
{
	md_ctrl_state::machine_start();
	m_vdp->stop_timers();
	save_item(NAME(m_base));
	save_item(NAME(m_part));
	save_item(NAME(m_mbox));
	save_item(NAME(m_logo));
	m_logo_timer = timer_alloc(FUNC(megadriv_pxp3red_state::logo_done), this);
}

void megadriv_pxp3red_state::machine_reset()
{
	m_base = 0;
	m_part = 0;
	std::fill(std::begin(m_mbox), std::end(m_mbox), 0);
	md_ctrl_state::machine_reset();

	// boot picture shown by the MCU (HLE), the duration is a guess
	m_logo = true;
	m_maincpu->set_input_line(INPUT_LINE_RESET, ASSERT_LINE);
	m_logo_timer->adjust(attotime::from_msec(2500));
}

void megadriv_pxp3red_state::pxp3red(machine_config &config)
{
	md_ntsc(config);
	m_maincpu->set_addrmap(AS_PROGRAM, &megadriv_pxp3red_state::pxp3red_map);

	m_screen->set_screen_update(FUNC(megadriv_pxp3red_state::screen_update_pxp3red));
}

void megadriv_pxp3red_state::pxp3red_3b(machine_config &config)
{
	pxp3red(config);
	ctrl1_3button(config);
	ctrl2_3button(config);
}

void megadriv_pxp3red_state::pxp3red_6b(machine_config &config)
{
	pxp3red(config);
	ctrl1_6button(config);
	ctrl2_6button(config);
}

static INPUT_PORTS_START( unksoc_6button )
	PORT_INCLUDE( md_common )

	PORT_MODIFY("PAD1") // Extra buttons for Joypad 1 (6 button + start + mode)
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER(1) PORT_NAME("%p Z")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER(1) PORT_NAME("%p Y")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER(1) PORT_NAME("%p X")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_SELECT )  PORT_PLAYER(1) PORT_NAME("%p Mode")

	PORT_MODIFY("PAD2") // Extra buttons for Joypad 2 (6 button + start + mode)
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER(2) PORT_NAME("%p Z")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER(2) PORT_NAME("%p Y")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER(2) PORT_NAME("%p X")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_SELECT )  PORT_PLAYER(2) PORT_NAME("%p Mode")
INPUT_PORTS_END

static INPUT_PORTS_START( ra145_6button )
	PORT_INCLUDE( unksoc_6button )

	PORT_MODIFY("PAD2") // no 2nd pad
	PORT_BIT( 0x0fff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("RESET") // RESET button on controller to the left of START
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(1) PORT_NAME("Reset")
INPUT_PORTS_END

static INPUT_PORTS_START( dgunl_1player )
	PORT_INCLUDE( md_common )

	PORT_MODIFY("PAD1")
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNUSED  )                                  PORT_CONDITION("DEBUG", 0x01, EQUALS, 0x00)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("%p C") PORT_CONDITION("DEBUG", 0x01, EQUALS, 0x01)

	PORT_MODIFY("PAD2") // no 2nd pad
	PORT_BIT( 0x0fff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("RESET") // RESET button to the left of START
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(1) PORT_NAME("Reset")

	// the unit only has 2 buttons, A and B, strings are changed to remove references to C, even if behavior in Pac-Mania still exists and differs between them
	// however, Pac-Man still has a test mode which requires holding A+C on startup
	PORT_START("DEBUG")
	PORT_CONFNAME( 0x01, 0x00, "Enable Button C" )
	PORT_CONFSETTING(    0x00, DEF_STR( No ) )
	PORT_CONFSETTING(    0x01, DEF_STR( Yes ) )
INPUT_PORTS_END


ROM_START( dgunl3227 )
	ROM_REGION( 0x400000, "maincpu", ROMREGION_ERASE00 )
	ROMX_LOAD( "pacmantc58fvm5t2a.bin", 0x000000, 0x400000, CRC(b09fa599) SHA1(3cc50bee7ef91608848fb34185a0723d2b82b46f), ROM_GROUPDWORD | ROM_REVERSE )
ROM_END

ROM_START( dgunl3227a )
	ROM_REGION( 0x400000, "maincpu", ROMREGION_ERASE00 )
	ROMX_LOAD( "myarcadepacman_s99jl032hbt1_9991227e_as_s29jl032h55tai01.bin", 0x000000, 0x400000, CRC(ecead966) SHA1(971e8da6eb720f670f4148c7e07922e4f24eb609), ROM_GROUPDWORD | ROM_REVERSE )
ROM_END

ROM_START( ra145 )
	/*
	Data for the following games is corrupt (ranges approximate, based on areas of inconsistent readout)

	3c0000 - 43ffff - James Bond 007 - The Duel   (400171 - 41c600 is corrupt)
	4c0000 - 53ffff - Robocop 3                   (507bd4 - 50ad43 is corrupt)
	540000 - 5bffff - Hokuto no Ken               (540006 - 55fff2 is corrupt)
	640000 - 6bffff - Batman                      (640042 - 65ffaf is corrupt)
	7c0000 - 7fffff - Rambo 3                     (7e031a - 7fffb9 is corrupt)

	Unfortunately as many of the games in this unit have been hacked, or are using pirate versions of the games
	from the mid 90s (in a few cases, complete with trainers) that seem to have dropped out of circulation it
	is not possible to repair the data in dump from the damaged unit.  (TODO: check if these are the same
	revisions as in pxp3r)

	The unit also includes a duplicate copy of Thunder Force II instead of Revenge of Shinobi, this however
	is not a dump issue, nor is Wacky Worlds being swapped with Fun and Games in the menu
	*/

	ROM_REGION( 0x8000000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD16_WORD_SWAP( "ra145.bin", 0x000000, 0x8000000, BAD_DUMP CRC(30583950) SHA1(855eae232e3830a505f9bc1a26edb3a7d15ce4d1) )
ROM_END

ROM_START(pxp3r)
	ROM_REGION(0x8000000, "maincpu", ROMREGION_ERASEFF)
	ROM_LOAD16_WORD_SWAP( "pxp3_red.bin", 0x0000,  0x8000000, CRC(2099e6c8) SHA1(da068db534809a4b34ae532f9404b37910992f92) )
ROM_END

void megadriv_pxp3red_state::init_pxp()
{
	// could just be that 2 address lines were swapped when dumping
	uint8_t* rom = memregion("maincpu")->base();
	size_t len = memregion("maincpu")->bytes();

	std::vector<u8> buffer(len);

	for (int i = 0; i < len; i++)
		buffer[i] = rom[bitswap<29>(i, 28, 27, 26, 25, // upper bank
			23, 24, 22, 21, 20, 19, 18, 17, 16, // lower bank
			15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0)]; // non-banked

	std::copy(buffer.begin(), buffer.end(), &rom[0]);

	init_megadriv();
}

} // anonymous namespace

// the parent set has updated software explaining how to insert coins in Pac-Man as well as an updated copyright string
CONS( 2018, dgunl3227,  0,        0, pxp3red_3b, dgunl_1player, megadriv_pxp3red_state, init_megadriv, "dreamGEAR", "My Arcade Pac-Man Pocket Player (DGUNL-3227)", 0 )
CONS( 2018, dgunl3227a, dgunl3227,0, pxp3red_3b, dgunl_1player, megadriv_pxp3red_state, init_megadriv, "dreamGEAR", "My Arcade Pac-Man Pocket Player (DGUNL-3227, older)", 0 )

CONS( 2018, ra145,      0,        0, pxp3red_6b, ra145_6button, megadriv_pxp3red_state, init_megadriv, "<unknown>", "Retro Arcade 16 Bits Classic Edition Mini TV Game Console - 145 Classic Games - TV Arcade Plug and Play (Mega Drive bootlegs)", MACHINE_NOT_WORKING )

CONS( 201?, pxp3r,      0,        0, pxp3red_3b, dgunl_1player, megadriv_pxp3red_state, init_pxp,      "<unknown>", "PXP3 (Mega Drive handheld, with 8051)", 0 )
