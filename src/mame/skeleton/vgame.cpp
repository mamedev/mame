// license:BSD-3-Clause
// copyright-holders:

/*
Video slots / mahjongs by VGame.
*/


#include "emu.h"

#include "cpu/arm7/arm7.h"
#include "machine/eepromser.h"
#include "sound/okim6295.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"

#include "util/multibyte.h"


namespace {

class vgame_state : public driver_device
{
public:
	vgame_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_intram(*this, "intram")
	{ }

	void vgame(machine_config &config) ATTR_COLD;

	void init_program() ATTR_COLD;
	void init_cjlddz() ATTR_COLD;

protected:
	virtual void video_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void program_map(address_map &map) ATTR_COLD;

	void decrypt_rom() ATTR_COLD;
	void decrypt_program_to_ram() ATTR_COLD;

	u32 m_program_address = 0;

	required_device<cpu_device> m_maincpu;
	required_shared_ptr<u32> m_intram;
};


uint32_t vgame_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{

	return 0;
}

void vgame_state::video_start()
{
}

void vgame_state::machine_reset()
{
	decrypt_program_to_ram();

	// decrypted code is in THUMB mode, jump to to it
	uint32_t *rom = (uint32_t*)memregion("maincpu")->base();
	rom[0] = 0xe59f0000;
	rom[1] = 0xe12fff10;
	rom[2] = 0x00200001;
}


// The external ROM executes at 0x20000000.  The missing internal loader
// also decodes an executable block into RAM at 0x00200000.
void vgame_state::program_map(address_map &map)
{
	map(0x00000000, 0x0003ffff).rom(); // 256KB (or maybe 512KB) internal ROM
	map(0x00200000, 0x0020ffff).ram().share(m_intram); // internal RAM area
	map(0x20000000, 0x201fffff).rom().region("mainrom", 0);
}


static INPUT_PORTS_START( hilice )
	PORT_START("IN0")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("DSW1")
	PORT_DIPUNKNOWN_DIPLOC(0x0001, 0x0001, "SW1:1")
	PORT_DIPUNKNOWN_DIPLOC(0x0002, 0x0002, "SW1:2")
	PORT_DIPUNKNOWN_DIPLOC(0x0004, 0x0004, "SW1:3")
	PORT_DIPUNKNOWN_DIPLOC(0x0008, 0x0008, "SW1:4")
	PORT_DIPUNKNOWN_DIPLOC(0x0010, 0x0010, "SW1:5")
	PORT_DIPUNKNOWN_DIPLOC(0x0020, 0x0020, "SW1:6")
	PORT_DIPUNKNOWN_DIPLOC(0x0040, 0x0040, "SW1:7")
	PORT_DIPUNKNOWN_DIPLOC(0x0080, 0x0080, "SW1:8")
	PORT_DIPUNKNOWN_DIPLOC(0x0100, 0x0100, "SW2:1")
	PORT_DIPUNKNOWN_DIPLOC(0x0200, 0x0200, "SW2:2")
	PORT_DIPUNKNOWN_DIPLOC(0x0400, 0x0400, "SW2:3")
	PORT_DIPUNKNOWN_DIPLOC(0x0800, 0x0800, "SW2:4")
	PORT_DIPUNKNOWN_DIPLOC(0x1000, 0x1000, "SW2:5")
	PORT_DIPUNKNOWN_DIPLOC(0x2000, 0x2000, "SW2:6")
	PORT_DIPUNKNOWN_DIPLOC(0x4000, 0x4000, "SW2:7")
	PORT_DIPUNKNOWN_DIPLOC(0x8000, 0x8000, "SW2:8")
INPUT_PORTS_END


// TODO: wrong, just enough to glimpse some alphanumerics
static GFXDECODE_START( gfx_vgame )
	GFXDECODE_ENTRY( "gfx", 0, gfx_16x16x4_packed_lsb, 0, 1 )
GFXDECODE_END


void vgame_state::vgame(machine_config &config)
{
	ARM7(config, m_maincpu, 44_MHz_XTAL); // likely AT91SAM7SE256/512; see board notes below
	m_maincpu->set_addrmap(AS_PROGRAM, &vgame_state::program_map);
	// m_maincpu->set_vblank_int("screen", FUNC(vgame_state::irq0_line_hold));

	EEPROM_93C66_16BIT(config, "eeprom");

	screen_device &screen(SCREEN(config, "screen")); // TODO
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(0));
	screen.set_size(64*8, 64*8);
	screen.set_visarea(0, 64*8-1, 0, 32*8-1);
	screen.set_screen_update(FUNC(vgame_state::screen_update));

	GFXDECODE(config, "gfxdecode", "palette", gfx_vgame);

	PALETTE(config, "palette").set_entries(0x100); // TODO

	SPEAKER(config, "mono").front_center();

	OKIM6295(config, "oki", 44_MHz_XTAL / 44, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0);
}

// VGAME-0030-02-AI PCB
// Hi Lice has bad program and graphics dumps; these ROMs need redumping.
ROM_START( hilice )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "hi_lice_v102fa.u13", 0x000000, 0x100000, BAD_DUMP CRC(4da87481) SHA1(5a20b254cfe8a2f087faa0dd17f682218a2ca1b2) ) // probably read as wrong ROM type
	ROM_CONTINUE(                               0x000000, 0x100000 )

	ROM_REGION( 0x400000, "gfx", 0 )
	ROM_LOAD16_BYTE( "hi_lice_cg_01fu3.u3", 0x000000, 0x200000, BAD_DUMP CRC(8ad6b233) SHA1(deaffd391265c885afb2f171089c1b33429470f1) ) // probably read as wrong ROM type
	ROM_LOAD16_BYTE( "hi_lice_cg_01fu8.u8", 0x000001, 0x200000, BAD_DUMP CRC(b1070209) SHA1(4568977fca2ff96b756a9600ad9a4730a6f8749a) ) // probably read as wrong ROM type + didn't give consistent reads

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "hi_lice_sp_100f.u45", 0x000000, 0x200000, CRC(b2588f54) SHA1(0d046e56596611954a9d2a9a30746d8aa370431b) ) // 1xxxxxxxxxxxxxxxxxxxx = 0x00
ROM_END

// VGAME-0030-02-AG PCB, almost identical to the hilice one.
// while all labels have 麻將學園 (Mahjong School) prepended to what's below, title screen shows 麻將學園 2 - Mahjong School 2
ROM_START( mjxy2 )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "vgame_mjschool_v100tw.bin", 0x00000, 0x40000, CRC(3aa0c245) SHA1(f2a10ee76647c88ff335bbc5a3e728674885b733) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 ) // dumped as EV29LV160 (same rare ROM as some IGS titles)
	ROM_LOAD( "u12_v108tw.u12", 0x000000, 0x200000, CRC(a6d99849) SHA1(c280635517d5ffded524e15048568817bd927bf9) )

	ROM_REGION( 0x400000, "gfx", 0 ) // dumped as EV29LV160 (same rare ROM as some IGS titles)
	ROM_LOAD16_BYTE( "u3_cg_v105.u3", 0x000000, 0x200000, CRC(fda38fb1) SHA1(7bd744e42f619254ebad2fb60f3851f61073fe8c) ) // FIXED BITS (xxxxxxxx0xxxxxxx)
	ROM_LOAD16_BYTE( "u7_cg_v105.u7", 0x000001, 0x200000, CRC(5acf5b99) SHA1(ee638635c25ab9d392b8a7ff79209e657ccfd5c0) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "u43_sp_v105.u43", 0x000000, 0x200000, CRC(5d1ab8f1) SHA1(56473b632dfdb210208ce3b35cb6861f07861cd7) )

	// EEPROM dump for mjxy2 was 0xff filled
ROM_END

/*
Chao Ji Sai Jin Hua (201CN), VGAME, 2007
Chao Ji Dou Niu (V305CN), VGAME, 2008 (book-keeping screen shows V400 .0)
Hardware Info By Guru
---------------------

This is a small PCB using a design that looks very similar to some IGS027A PCBs using the same parts and the
same text font but with a simpler modern design using mostly surface-mounted parts. The PCB number also has a
similar format to IGS PCBs. It is possible VGAME is an IGS company or it was run by ex-IGS employees who set
up their own company doing the same thing using knowledge gained from working at IGS.

The CPU is a QFP128 which is an unusual footprint for a CPU and appears to be similar (but not identical) to
the special IGS027A used by lhzb3sjb. The same pin that was found to be the serial port when trojaning
lhzb3sjb goes to a connector on the edge of the board and appears to be the debug/programming port. When the
program ROM is removed the message that shows on screen from the internal ROM is very similar to the messages
shown by other IGS027A games.
The graphics chip appears to be something similar to IGS023 or IGS031.
The graphics ROM is a 48 pin (DIP48) flash ROM or a TSOP48 flash ROM with the same part number mounted onto a
DIP48 to TSOP48 adapter board and wired 1:1 by signal. These EN29L* chips have (so far) only been seen on IGS PCBs.

To enter I/O check screen: Boot with test switch on.
To enter H/W check screen: When on I/O check screen, press service credit while test switch is on.
Note this only works with Chao Ji Sai Jin Hua


VGAME-0023-00-AE-1
  |----------------------------------------|
|-|   U1             HD1      BT1          |
|              44MHz                    SW3|
|2    U2                      62256        |
|2             CS18HS0256                  |
|W  |-------|  CS18HS0256     U36          |
|A  | VGAME |         93C66.U11            |
|Y  |  003  |                 |------|     |
|   |       |         SW2     | VGAME|  JP2|
|   |-------|                 | -00X |     |
|-|                   SW1     |------|     |
  |  1117(1)                               |
  |                                        |
|-|   U24                                  |
|10                                        |
|W       VOL      6295              1117(3)|
|A  TDA1519                                |
|Y           1117(2) ULN2004        ULN2004|
|-------|          JAMMA             |-----|
        |----------------------------|
Notes:
      VGAME-00x - CPU. Clock Input 44.000MHz on Pin 125.
                  Likely a rebadged Atmel AT91SAM7SE256/512, with at least 256 KiB of internal flash.
                  The QFP128 package, clock input on pin 125 and ROM/RAM address ranges match this family.
                  The recovered 28-31 KiB RAM code at 0x00200000 fits the 32 KiB SRAM of these variants.
                  Exact chip identification and internal flash capacity remain unconfirmed.
                  Each chip is printed with a game-specific code.
                  "VGAME-002" - Chao Ji Sai Jin Hua
                  "VGAME-007" - Chao Ji Dou Niu
                  007 also seen on Mahjong School 2 and Chaoji Laizi Dou Dizhu so these might use the same internal ROM.
      VGAME-003 - QFP240 Custom Graphics Chip. Possibly similar to IGS023 or IGS031. Chip has additional
                  logic and other functions such as providing the 1MHz clock for the M6295.
                  The same type of chip exists on Mahjong School 2 and Chaoji Laizi Dou Dizhu marked "VGAME-008"
           6295 - OKI M6295 4-Channel ADPCM Voice Synthesis LSI. Clock Input 1.000MHz [44/44]. Pin 7 HIGH
                  1MHz clock comes from VGAME-003.
          62256 - Lyontek LY62256SL-70LL 32kB x8-bit 3.3V SRAM (main RAM)
     CS18HS0256 - Chiplus CS18HS02563JCR10 32kB x8-bit 3.3V SRAM (video RAM)
      93C66.U11 - 93C66 512 x8-bit or 256 x16-bit (4kB) EEPROM.
                  ORG pin connected to VCC so it's configured as 256 x16-bit.
                  EEPROM is connected directly to the CPU.
                  EEPROM was dumped on both games.
                  Chao Ji Dou Niu EEPROM is 0xFF filled and the game works even without the chip installed.
                  Chao Ji Sai Jin Hua EEPROM contains data filled to the end and if not populated shows
                  "V201CN  RESET" (V201 is the internal ROM version).
                  It's possible the EEPROM may be used for protection to stop game-swapping on the same PCB
                  where the CPU internal ROM is the same.
        SW1/SW2 - 8-Position DIP Switch
            SW3 - Toggle Switch for NVRAM Clear and System Reset
            JP2 - 8-Pin Header. Possibly Debug/Programming Port. Possibly serial port on CPU connects here.
        1117(1) - Unisonic Technologies LD1117A-LADAUJ 1A Adjustable Linear Regulator, set to 1.5V
        1117(2) - Unisonic Technologies LD1117A-LADAUJ 1A Adjustable Linear Regulator, set to 5.0V
        1117(3) - Unisonic Technologies LD1117A-LADAUJ 1A Adjustable Linear Regulator, set to 3.3V
        ULN2004 - Toshiba ULN2004 7-Channel Darlington Transistor Array
            HD1 - 4-Pin Connector for Network Link (same type used by some IGS Link games)
            BT1 - CR2032 3.0V Coin Battery
        TDA1519 - Philips TDA1519C 22W BTL Stereo Power Amplifier
             U1 - DIP42 Socket (not used)
             U2 - DIP48 Socket. An adapter PCB is plugged in containing one EN29LV320AB-70TCP 3.3V 32Mbit Flash
                  ROM (graphics).
            U24 - DIP42 Socket with 27C160 EPROM (OKI samples)
            U36 - DIP42 Socket with Macronix MX29L1611GPC-12 3.3V 16Mbit Flash ROM (main program)
*/

ROM_START( cjdn ) // Oct  1 2008 15:58:54 string in ROM
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "v305cn.u8", 0x000000, 0x200000, CRC(bffb20c0) SHA1(bf2293bfc4711d0b930c491f579418d5e7c0800f) )

	ROM_REGION( 0x400000, "gfx", 0 )
	ROM_LOAD( "gfx_flashrom", 0x000000, 0x400000, CRC(4018790e) SHA1(2b292d4cbfa5d7c3129a7e0c8012bde519e85ef1) )  // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp_101g.u24", 0x000000, 0x200000, CRC(f361a725) SHA1(9404f955126f16c7f4a2c52e799791f6f2703b5f) )

	// EEPROM dump for cjdn was 0xff filled
ROM_END

ROM_START( cjsjh ) // Nov  2 2007 16:05:26 string in ROM
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "vxxxcn.u8", 0x000000, 0x200000, CRC(911d8dce) SHA1(1d9386c4a9e118d02b5b29f9e9ce90ef1d6f419f) ) // label not readable

	ROM_REGION( 0x400000, "gfx", 0 )
	ROM_LOAD( "gfx.u2", 0x000000, 0x400000, CRC(e2964db3) SHA1(21e021c88136083445b430c618a8eb74e2147d4f) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp.u24", 0x000000, 0x200000, CRC(ad11c8b9) SHA1(0547a57ff2183e65fa1d51234799a3d521b018c5) )

	ROM_REGION16_BE( 0x200, "eeprom", 0 )
	ROM_LOAD16_WORD_SWAP( "cjsjh_93c66a.u11", 0x000, 0x200, CRC(cbaeab4f) SHA1(505d91ee1b0d219aa55e3262b3bf712c4d9c2408) )
ROM_END

// VGAME-0023-00-AE-1 PCB, CPU marked VGAME-007
// 长毛象 (Cháng Máo Xiàng) (Woolly Mammoth)
ROM_START( cmx )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "vgame_5poker_v100cn.bin", 0x00000, 0x40000, CRC(dbd64fdc) SHA1(d85268df7815bba4ac807526e1dcd092c12c7d25) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "s104cn.u8", 0x000000, 0x200000, CRC(17f94060) SHA1(88adb308878e696a59a7954d473ff30711aae6cb) ) // POKER V104CN BY VGAME string in ROM

	ROM_REGION( 0x200000, "gfx", 0 )
	ROM_LOAD( "cg_101c.u1", 0x000000, 0x200000, CRC(89953c6b) SHA1(012fa19940fdccb294054b803e76ad8de5f6de3b) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp_101f.u24", 0x000000, 0x200000, CRC(571e5951) SHA1(beda2c59b15aa550db5620d967ce4be807c77de6) ) // 1xxxxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION16_BE( 0x200, "eeprom", 0 )
	ROM_LOAD( "93c66.u11", 0x000, 0x200, CRC(284deace) SHA1(e7bec795446c7f4e884a3338f12484843829d779) )
ROM_END

// VGAME-0023-00-AE-1 PCB, CPU marked VGAME-002
// 变色龙 (Biàn Sè Lóng) (Chameleon)
ROM_START( bsl )
	ROM_REGION( 0x80000, "maincpu", 0 )
	ROM_LOAD( "vgame_6poker_v300cn.bin", 0x00000, 0x80000, CRC(40eceae4) SHA1(6feb7185d28bb38f6c17a7204dc52a6cd9564162) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "v304.u8", 0x000000, 0x200000, CRC(73f60865) SHA1(0fe2e420aa2602b374cbfd1962b291f91f3b8e37) ) // POKER V504CN BY VGAME string in ROM

	ROM_REGION( 0x200000, "gfx", 0 )
	ROM_LOAD( "cg_201f.u1", 0x000000, 0x200000, CRC(c446383e) SHA1(16ddafedc6b8b52f4ffafd57b18599ebe4f9239c) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp.u24", 0x000000, 0x200000, CRC(3730de43) SHA1(75edb8063d3d6d5a97a83ac128871f5c8a650691) ) // label not readable

	ROM_REGION16_BE( 0x200, "eeprom", 0 )
	ROM_LOAD( "93c66.u11", 0x000, 0x200, CRC(cdb0a0c1) SHA1(37f3727b043e7363c500c94471f2161103d0aba1) )
ROM_END

ROM_START( cjlddz )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "u12.u12", 0x000000, 0x200000, CRC(b35ff3cb) SHA1(fe1fa4448153a449f28b776ef452be860d119e7b) )

	ROM_REGION( 0x800000, "gfx", 0 )
	ROM_LOAD16_BYTE( "u2_cg_v101.u2", 0x000000, 0x400000, CRC(37eec9f9) SHA1(c0fcce6ccf28583920eae2558133a5ba2e1fb68b) ) // FIXED BITS (xxxxxxxx0xxxxxxx)
	ROM_LOAD16_BYTE( "u8_cg_v101.u8", 0x000001, 0x400000, CRC(eb3ccdf1) SHA1(f0420f967d4decda3643975205eacdb8c0536bef) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "u43_sp_v100.u43", 0x000000, 0x200000, CRC(ec57f98b) SHA1(ada7e8248d6d9fbd3b3b5caaad45ea814f09edd6) )

	ROM_REGION16_BE( 0x200, "eeprom", 0 )
	ROM_LOAD16_WORD_SWAP( "cjlddz_93c66a.u13", 0x000, 0x200, CRC(3930b2ff) SHA1(69e1e7b8654ff3696ab7f210fa69a5aed9cb59fb) )
ROM_END

void vgame_state::decrypt_rom()
{
	uint8_t *rom = memregion("mainrom")->base();

	// Byte addresses.  Unused space follows p[n+1] = (253*p[n] + 41) & 0xff,
	// providing known plaintext for both XOR bits over the entire address range.
	for (uint32_t i = 0; i < memregion("mainrom")->bytes(); i += 2)
	{
		if (i & 0x2010)
			rom[i] ^= 0x02;
		if ((i & 0x2020) || ((i & 0x0202) == 0x0002))
			rom[i] ^= 0x20;
	}

}

void vgame_state::decrypt_program_to_ram()
{
	if (!m_program_address)
		return;

	uint8_t *rom = memregion("mainrom")->base();
	address_space &space = m_maincpu->space(AS_PROGRAM);

	// In these six dumps, the initial key equals the filler byte at 0x80000:
	// cjdn 0x0e, cjsjh 0x0c, mjxy2 0x35, cjlddz 0x76, cmx 0x22, bsl 0x88.
	uint8_t key = rom[0x80000];
	uint32_t rambase = 0x00200000;
	for (uint32_t i = 0; i < 0x10000; ++i)
	{
		space.write_byte(i + rambase, rom[m_program_address + i] ^ key);
		key = (85 * key + 145) & 0xff;
	}
	for (uint32_t i = 0; i < 0x10000; i += 4)
	{
		uint32_t const word = space.read_dword(i + rambase);
		space.write_dword(i + rambase, (word << 1) | (word >> 31));
	}
}

void vgame_state::init_program()
{
	decrypt_rom();
	m_program_address = 0x30000;
}

void vgame_state::init_cjlddz()
{
	decrypt_rom();
	m_program_address = 0x70000;
}

} // anonymous namespace


GAME( 200?, hilice,  0, vgame, hilice, vgame_state, empty_init,   ROT0, "VGame", "Hi Lice (V102FA)",                            MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, mjxy2,   0, vgame, hilice, vgame_state, init_program, ROT0, "VGame", "Majiang Xueyuan 2 - Mahjong School (V108TW)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 2008, cjdn,    0, vgame, hilice, vgame_state, init_program, ROT0, "VGame", "Chao Ji Dou Niu (V305CN)",                    MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 2007, cjsjh,   0, vgame, hilice, vgame_state, init_program, ROT0, "VGame", "Chao Ji Sai Jin Hua (V201CN)",                MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, cjlddz,  0, vgame, hilice, vgame_state, init_cjlddz,  ROT0, "VGame", "Chao Ji Laizi Dou Dizhu (V109CN)",            MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, cmx,     0, vgame, hilice, vgame_state, init_program, ROT0, "VGame", "Chang Mao Xiang (V104CN)",                    MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, bsl,     0, vgame, hilice, vgame_state, init_program, ROT0, "VGame", "Bian Se Long (V504CN)",                       MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
