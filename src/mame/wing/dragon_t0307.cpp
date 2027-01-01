// license:BSD-3-Clause
// copyright-holders:

/*
Dragon medal video slots on DRAGON T0307-B PCB

Main components:
- Toshiba TMP92CM22FG (Furaijin) or TMP92CM22F (Ninja Shot) (IC1)
- 9.8304 MHz XTAL (X1, near IC1)
- WE 300B module, stickered 'EPS (WE300) MAIN CPU Ver.1.XX' (Furaijin) or 'EPS (WE300) MAIN CPU Ver.1.00' (Ninja Shot) (IC65)
- 12.288 MHz XTAL (X5, near IC65)
- Utron UT62256CSC-70LL RAM (IC67, near IC65)
- Labo Project Samurai Force IT5412 (IC22, video?)
- 20.000 MHz XTAL (X2, near IC22)
- 31.500 MHz XTAL (X3, near IC22)
- 40.000 MHz XTAL (X4, near IC22)
- 2x Micron MT48LC16M16A2TG-75 SDRAM (IC23, IC24)
- 2x Axell AX31102 AS-1 (IC79, IC80, sound?)
- 33.8688 MHz XTAL (X6, near IC80)
- Sanyo LA4708 audio amplifier
- Linear Technology LT1260CS triple video amplifier (IC34)
- Texas Instruments TL16C554A quad UART (IC72)
- 3x Maxim MAX3232E RS-232 transceivers (IC73, IC74, IC75)
- 3x Maxim MAX3491E RS-485 / RS-422 transceivers (IC76, IC77, IC78)
- R7301 (IC4, possibly Epson RTC-7301 RTC)
- M24C01 serial EEPROM (IC6)
- DRAGON T0204-A module with NEC D442000AGU-BB70X RAM (IC3, socket is empty on the Ninja Shot PCB)
- 3V lithium battery (BATT1)
- 14x Toshiba TD62164AP drivers (IC48-IC61)
- 5x WE0382-2 modules (CR1-CR5)
- 3x 8-DIP banks (SW1, SW2, SW3)
- VGA / SVGA jumper (J2), set to VGA on Furaijin and to SVGA on Ninja Shot
- unpopulated spaces for a PLD (IC5, with empty socket on Ninja Shot) and a DIP EPROM (IC2-2, silkscreened 8/16M)
*/


#include "emu.h"

#include "cpu/tlcs900/tmp94c241.h"
#include "machine/i2cmem.h"
#include "machine/ins8250.h"

#include "screen.h"
#include "speaker.h"


namespace {

class dragon_t0307_state : public driver_device
{
public:
	dragon_t0307_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{ }

	void dragon_t0307(machine_config &config) ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;

	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void program_map(address_map &map) ATTR_COLD;
};


uint32_t dragon_t0307_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(rgb_t::black(), cliprect);

	return 0;
}


void dragon_t0307_state::program_map(address_map &map)
{
	map(0xf00000, 0xffffff).rom().region("maincpu", 0);
}


static INPUT_PORTS_START( dragon_t0307 )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("DSW1")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW1:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW1:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW1:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW1:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW1:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW1:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW1:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW1:8" )

	PORT_START("DSW2")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW2:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW2:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW2:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW2:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW2:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW2:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW2:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW2:8" )

	PORT_START("DSW3")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW3:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW3:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW3:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW3:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW3:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW3:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW3:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW3:8" )
INPUT_PORTS_END


void dragon_t0307_state::dragon_t0307(machine_config &config)
{
	TMP94C241(config, m_maincpu, 9.8304_MHz_XTAL); // TODO: actually TMP92CM22, which has different internal peripherals
	m_maincpu->set_addrmap(AS_PROGRAM, &dragon_t0307_state::program_map);

	// TODO: WE 300B module (unknown contents), 12.288 MHz XTAL nearby

	I2C_24C01(config, "eeprom");

	// TL16C554A, equivalent to 4x TL16C550
	NS16550(config, "uart0", 9.8304_MHz_XTAL); // clock not verified
	NS16550(config, "uart1", 9.8304_MHz_XTAL); // clock not verified
	NS16550(config, "uart2", 9.8304_MHz_XTAL); // clock not verified
	NS16550(config, "uart3", 9.8304_MHz_XTAL); // clock not verified

	// TODO: R7301 (RTC?)

	screen_device &screen(SCREEN(config, "screen")); // TODO: everything
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500));
	screen.set_size(640, 480);
	screen.set_visarea_full();
	screen.set_screen_update(FUNC(dragon_t0307_state::screen_update));

	// IT5412 video

	SPEAKER(config, "speaker", 2).front();

	// TODO: 2x AX31102 sound
}


// The value in brackets on each sticker is the 16-bit sum of the ROM's bytes.

ROM_START( furaijin )
	ROM_REGION16_LE( 0x100000, "maincpu", 0 )
	ROM_LOAD( "furaijin_r05_jpn-am_bank_v9_03_9199.ic2-1", 0x000000, 0x100000, CRC(ab09b7bd) SHA1(d1814eab567b13ef4dc87484c3998f08288e4b43) )

	ROM_REGION( 0x20000, "eps_bank", 0 )
	ROM_LOAD( "eps_bank_ver_1_00_a928.ic66", 0x00000, 0x20000, CRC(32300499) SHA1(a84a2195ab720d7852b7e4c52cb0d77c25b6a723) )

	ROM_REGION( 0x8000000, "chr", 0 )
	ROM_LOAD( "furaijin_r5_jpn_chr-01_f2c2.ic25",            0x0000000, 0x1000000, CRC(67bc8e4c) SHA1(17c5013597159ef517304a14c31cf2362d55390e) )
	ROM_LOAD( "furaijin_r5_jpn_chr-02_07a2.ic26",            0x1000000, 0x1000000, CRC(10d32bfc) SHA1(24e6c11c9c3a2bc6b8ef6805594ad1ce6ed2a021) )
	ROM_LOAD( "furaijin_r5_jpn_chr-03_e8f9.ic27",            0x2000000, 0x1000000, BAD_DUMP CRC(5fe2aedb) SHA1(9d88d0385aa93bdbe305ce61246f519e7cc4432e) ) // sums to 0xe979 instead of 0xe8f9
	ROM_LOAD( "furaijin_r5_jpn_chr-04_25a8.ic28",            0x3000000, 0x1000000, CRC(2682da52) SHA1(a8005caf0da716fec72afdb46f4dd1863b5ea415) )
	ROM_LOAD( "furaijin_r5_jpn_chr-05_d22f.ic29",            0x4000000, 0x1000000, CRC(0372178c) SHA1(e12cd6be7a28fd616333d5f33689dd6942779eac) )
	ROM_LOAD( "furaijin_r5_jpn_chr-06_9451.ic30",            0x5000000, 0x1000000, CRC(1439bea0) SHA1(929665ff754822d62e3ad028dededb8ddcb4f728) )
	ROM_LOAD( "dragon_reel_jpn_d-up_com_chr-07_9788.ic31",   0x6000000, 0x1000000, CRC(57663d14) SHA1(1f5ec084dff9d966b603aad4bbc5b9df197e1dd1) )
	ROM_LOAD( "dragon_ascii_jpn_chr-08_4858.ic32",           0x7000000, 0x1000000, CRC(4666975d) SHA1(9d3c8ddb4f57b6b868a7bc0c87450365a34999da) )

	ROM_REGION( 0x800000, "sound1", 0 )
	ROM_LOAD( "furaijin-5_15_jpn_sound-1_9385.ic81",         0x000000, 0x800000, CRC(955ad455) SHA1(ed89336b25bd81c2d607faaf5c1e3227407096d2) )

	ROM_REGION( 0x800000, "sound2", 0 )
	ROM_LOAD( "dragon_reel_jpn_d-up_com_sound-2_9491.ic82",  0x000000, 0x800000, CRC(3749e378) SHA1(67a9df5305c8ea208d1b827c51505d96f0e7a5f3) )

	ROM_REGION( 0x80, "eeprom", 0 )
	ROM_LOAD( "m24c01.ic6", 0x00, 0x80, CRC(652d544c) SHA1(cd5bd20e9a0f22d7367cc169e2844a02751c7c91) ) // blank
ROM_END

ROM_START( ninjasht )
	ROM_REGION16_LE( 0x100000, "maincpu", 0 )
	ROM_LOAD( "ninja_shot_jpn-am_bank_v_9_02_c442.ic2-1", 0x000000, 0x100000, CRC(ce6bd9c2) SHA1(7722ab471b13dc83c38fa96fe1a859d79eab4692) )

	ROM_REGION( 0x20000, "eps_bank", 0 )
	ROM_LOAD( "eps_bank_ver_1_00_a928.ic66", 0x00000, 0x20000, CRC(32300499) SHA1(a84a2195ab720d7852b7e4c52cb0d77c25b6a723) )

	ROM_REGION( 0x8000000, "chr", ROMREGION_ERASEFF )
	ROM_LOAD( "ninja_shot_jpn_chr-01_83e4.ic25",   0x0000000, 0x1000000, CRC(708f8c5e) SHA1(b177ab68418fb142643e6671efe8556b495eb11d) )
	ROM_LOAD( "ninja_shot_jpn_chr-02_1fc4.ic26",   0x1000000, 0x1000000, CRC(5e70709e) SHA1(1c32b4af39885c69de338be693dccbda60f25b32) )
	ROM_LOAD( "ninja_shot_jpn_chr-03_86b1.ic27",   0x2000000, 0x1000000, CRC(5b24acec) SHA1(a860adbf4dbeb1cf3269b59a1869e2f1a6dda45c) )
	ROM_LOAD( "ninja_shot_jpn_chr-04_9159.ic28",   0x3000000, 0x1000000, CRC(d4d9c6c5) SHA1(e17d476d05db1c096e4e70e0db374c4696ff2d84) )
	// IC29, IC30 and IC31 sockets are empty
	ROM_LOAD( "dragon_ascii_jpn_chr-08_4858.ic32", 0x7000000, 0x1000000, CRC(4666975d) SHA1(9d3c8ddb4f57b6b868a7bc0c87450365a34999da) )

	ROM_REGION( 0x800000, "sound1", 0 )
	ROM_LOAD( "ninja_shot_jpn_sound_da3c.ic81",    0x000000, 0x800000, CRC(6aa5cd71) SHA1(47a9f2d286343f06a74bfc70424b4dcbb95942a6) )

	ROM_REGION( 0x800000, "sound2", 0 )
	ROM_LOAD( "ninja_shot_jpn_sound_da3c.ic82",    0x000000, 0x800000, CRC(6aa5cd71) SHA1(47a9f2d286343f06a74bfc70424b4dcbb95942a6) ) // same as IC81

	ROM_REGION( 0x80, "eeprom", 0 )
	ROM_LOAD( "m24c01.ic6", 0x00, 0x80, CRC(652d544c) SHA1(cd5bd20e9a0f22d7367cc169e2844a02751c7c91) ) // blank
ROM_END

} // anonymous namespace


GAME( 2005?, furaijin, 0, dragon_t0307, dragon_t0307, dragon_t0307_state, empty_init, ROT0, "Dragon", "Furaijin (Japan, R05, v9.03)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING ) // PCB inspection sticker dated 05.9.9
GAME( 2004?, ninjasht, 0, dragon_t0307, dragon_t0307, dragon_t0307_state, empty_init, ROT0, "Dragon", "Ninja Shot (Japan, v9.02)",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING ) // PCB inspection sticker dated 04.12.7
