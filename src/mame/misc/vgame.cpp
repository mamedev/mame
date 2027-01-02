// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen

/*
Video slots / mahjongs by VGame.
*/


#include "emu.h"

#include "mahjong.h"

#include "cpu/arm7/arm7.h"
#include "cpu/arm7/at91sam7se.h"
#include "machine/eepromser.h"
#include "machine/ticket.h"
#include "machine/nvram.h"
#include "sound/okim6295.h"

#include "screen.h"
#include "speaker.h"

#include "util/multibyte.h"


namespace {

class vgame_state : public driver_device
{
public:
	void init_rom() ATTR_COLD;

protected:
	vgame_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_eeprom(*this, "eeprom"),
		m_screen(*this, "screen"),
		m_oki(*this, "oki")
	{ }

	required_device<eeprom_serial_93cxx_device> m_eeprom;
	required_device<screen_device> m_screen;
	required_device<okim6295_device> m_oki;

	void vgame_common(machine_config &config) ATTR_COLD;

private:
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
};

// Undumped internal firmware: retain the legacy loader approximation for these sets.
class vgame_skeleton_state : public vgame_state
{
public:
	vgame_skeleton_state(const machine_config &mconfig, device_type type, const char *tag) :
		vgame_state(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{ }

	void vgame(machine_config &config) ATTR_COLD;

	void init_cjlddz() ATTR_COLD;

protected:
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<arm7_cpu_device> m_maincpu;

	u32 m_program_address = 0;

	void program_map(address_map &map) ATTR_COLD;
	void decrypt_program_to_ram() ATTR_COLD;
};

class vgame_native_state : public vgame_state
{
public:
	vgame_native_state(const machine_config &mconfig, device_type type, const char *tag) :
		vgame_state(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_hopper(*this, "hopper"),
		m_gfx(*this, "gfx"),
		m_vram(*this, "vram"),
		m_palram(*this, "palram"),
		m_okibank(*this, "okibank%u", 0U),
		m_pa(*this, "PA")
	{ }

	void cmx(machine_config &config) ATTR_COLD;
	void bsl(machine_config &config) ATTR_COLD;

	void init_cmx() ATTR_COLD;
	void init_mjxy2() ATTR_COLD;
	void init_hbwang() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	required_device<at91sam7se_device> m_maincpu;
	required_device<hopper_device> m_hopper;

	void ext_map(address_map &map) ATTR_COLD;

private:
	required_region_ptr<u8> m_gfx;
	required_shared_ptr<u32> m_vram;
	required_shared_ptr<u32> m_palram;
	required_memory_bank_array<2> m_okibank;
	required_ioport m_pa;

	u32 m_gfx_unit_words = 1;

	void descramble_gfx_32bit(u16 lo_xor, u16 hi_xor) ATTR_COLD;

	void native_common(machine_config &config) ATTR_COLD;
	void poker_map(address_map &map) ATTR_COLD;
	void oki_map(address_map &map) ATTR_COLD;
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	u32 pioa_r();
	void oki_bank_w(u8 data);
};

// mahjong keyboard on a row select latch at 0x6000'0000, which also drives the hopper motor
class vgame_mj_state : public vgame_native_state
{
public:
	vgame_mj_state(const machine_config &mconfig, device_type type, const char *tag) :
		vgame_native_state(mconfig, type, tag),
		m_ext(*this, "EXT"),
		m_keys(*this, "KEY%u", 0U)
	{ }

	void mjxy2(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	required_ioport m_ext;
	required_ioport_array<5> m_keys;

	u16 m_key_select = 0;

	void mjxy2_map(address_map &map) ATTR_COLD;
	u16 keyboard_r();
	void keyboard_w(offs_t offset, u16 data, u16 mem_mask = ~0);
};


u32 vgame_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(rgb_t::black(), cliprect);
	return 0;
}

u32 vgame_native_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(rgb_t::black(), cliprect);

	u32 const gfx_words = m_gfx.bytes() / 2;

	// 512 variable-size objects, two DWORDs each. Graphics addresses and
	// widths are in units of one (cmx, bsl) or two (mjxy2) LE16 words, each
	// word holding three 5-bit pixels, leftmost pixel in the low bits
	// (normalized by the init_ functions).
	for (u32 obj = 0; obj < 512; ++obj)
	{
		u32 const pos = m_vram[obj * 2];
		u32 const attr = m_vram[obj * 2 + 1];

		if (BIT(attr, 3))
			continue;

		int const x = util::sext((pos >> 16) & 0x7ff, 11);
		u32 const y = pos & 0xff;
		u32 const width = ((pos >> 27) | ((attr & 7) << 5)) + 1;
		u32 const height = ((pos >> 8) & 0xff) + 1;
		u32 const source = (attr >> 4) & 0x3fffff;
		u32 const palette = (attr >> 26) * 32;
		u32 const groups = width * m_gfx_unit_words;

		for (u32 row = 0; row < height; ++row)
		{
			int const sy = (y + row) & 0xff;

			if (!cliprect.containsy(sy))
				continue;

			u32 *const dest = &bitmap.pix(sy);
			u32 const line = (source + row * width) * m_gfx_unit_words;

			for (u32 group = 0; group < groups; ++group)
			{
				u32 const address = line + group;

				if (address >= gfx_words)
					continue;

				u16 const data = get_u16le(&m_gfx[address * 2]);

				for (u32 lane = 0; lane < 3; ++lane)
				{
					u8 const pixel = (data >> (lane * 5)) & 0x1f;
					int const sx = x + int(group * 3 + lane);

					if (!pixel || !cliprect.containsx(sx))
						continue;

					u32 const pen = palette + pixel;
					u16 const color = m_palram[pen / 2] >> ((pen & 1) * 16);

					// xBBBBBGGGGGRRRRR, confirmed against Woolly Mammoth hardware video.
					dest[sx] = rgb_t(pal5bit(color), pal5bit(color >> 5), pal5bit(color >> 10));
				}
			}
		}
	}

	return 0;
}


void vgame_native_state::machine_start()
{
	vgame_state::machine_start();

	for (auto &bank : m_okibank)
		bank->configure_entries(0, 16, memregion("oki")->base(), 0x20000);
}

void vgame_mj_state::machine_start()
{
	vgame_native_state::machine_start();

	save_item(NAME(m_key_select));
}

void vgame_native_state::machine_reset()
{
	vgame_state::machine_reset();

	m_okibank[0]->set_entry(0);
	m_okibank[1]->set_entry(0);
}

void vgame_skeleton_state::machine_reset()
{
	vgame_state::machine_reset();
	decrypt_program_to_ram();

	// decrypted code is in THUMB mode, jump to to it
	uint32_t *rom = (uint32_t*)memregion("maincpu")->base();
	rom[0] = 0xe59f0000;
	rom[1] = 0xe12fff10;
	rom[2] = 0x00200001;
}


u32 vgame_native_state::pioa_r()
{
	return (m_pa->read() & ~(1U << 24)) | (u32(m_eeprom->do_read()) << 24);
}

u16 vgame_mj_state::keyboard_r()
{
	// rows selected by low bits 23-27 at 0x60000000
	u16 data = m_ext->read();

	for (u32 i = 0; i < 5; ++i)
	{
		if (!BIT(m_key_select, 7 + i))
			data &= m_keys[i]->read() | 0xffc0;
	}

	return data;
}

void vgame_mj_state::keyboard_w(offs_t offset, u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_key_select);

	m_hopper->motor_w(BIT(m_key_select, 4));
}

void vgame_native_state::oki_bank_w(u8 data)
{
	// Low and high nibbles select independent 128 KiB sample banks.
	m_okibank[0]->set_entry(data & 0x0f);
	m_okibank[1]->set_entry(data >> 4);
}


// The external ROM executes at 0x20000000.  The missing internal loader
// also decodes an executable block into RAM at 0x00200000.
void vgame_skeleton_state::program_map(address_map &map)
{
	map(0x00000000, 0x0003ffff).rom(); // undumped variants
	map(0x00200000, 0x0020ffff).ram(); // internal RAM area
	map(0x20000000, 0x201fffff).rom().region("mainrom", 0);
}

// AT91SAM7SE external bus interface: NCS0 at 0x10000000, NCS1 at 0x20000000 and so on
void vgame_native_state::ext_map(address_map &map)
{
	map(0x10000000, 0x10007fff).ram().share("nvram"); // battery-backed 32 KiB SRAM; upper decode unverified
	map(0x20000000, 0x201fffff).rom().region("mainrom", 0);
	map(0x30000000, 0x30000003).umask32(0x000000ff).rw(m_oki, FUNC(okim6295_device::read), FUNC(okim6295_device::write));
	map(0x50000000, 0x50000fff).ram().share(m_vram);
	map(0x50001000, 0x50001fff).ram().share(m_palram);
	map(0x50002000, 0x50003fff).ram(); // TODO: video control and board I/O
	map(0x50002800, 0x50002803).umask32(0x000000ff).w(FUNC(vgame_native_state::oki_bank_w));
	map(0x60000000, 0x60000003).umask32(0x0000ffff).portr("EXT");
}

void vgame_native_state::poker_map(address_map &map)
{
	ext_map(map);
	map(0x50003800, 0x50003803).umask32(0x000000ff).lw8(NAME([this] (u8 data) { m_hopper->motor_w(BIT(data, 0)); }));
}

void vgame_mj_state::mjxy2_map(address_map &map)
{
	ext_map(map);
	map(0x60000000, 0x60000003).umask32(0x0000ffff).r(FUNC(vgame_mj_state::keyboard_r));
	map(0x60000000, 0x60000003).umask32(0xffff0000).w(FUNC(vgame_mj_state::keyboard_w));
}

void vgame_native_state::oki_map(address_map &map)
{
	map(0x00000, 0x1ffff).bankr(m_okibank[0]);
	map(0x20000, 0x3ffff).bankr(m_okibank[1]);
}


// Switch positions come from the I/O test screens, which agree in all sets with dumped internal ROM. No pin found for SW2:8.
static INPUT_PORTS_START( dsw )
	PORT_START("PA")
	PORT_DIPUNKNOWN_DIPLOC( 0x00040000, 0x00040000, "SW1:1" )
	PORT_DIPNAME( 0x00020000, 0x00000000, "Cabinet Link" ) PORT_DIPLOCATION("SW1:2") // the only switch set to on in the hbwang PCB photo
	PORT_DIPSETTING(          0x00000000, "Standalone" )
	PORT_DIPSETTING(          0x00020000, "Linked" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00010000, 0x00010000, "SW1:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00008000, 0x00008000, "SW1:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00004000, 0x00004000, "SW1:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00002000, 0x00002000, "SW1:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00001000, 0x00001000, "SW1:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000800, 0x00000800, "SW1:8" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000400, 0x00000400, "SW2:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000200, 0x00000200, "SW2:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000100, 0x00000100, "SW2:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000080, 0x00000080, "SW2:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000010, 0x00000010, "SW2:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000008, 0x00000008, "SW2:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x00000004, 0x00000004, "SW2:7" )
	PORT_BIT( 0x7ff80063, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
INPUT_PORTS_END

static INPUT_PORTS_START( cmx )
	PORT_INCLUDE(dsw)

	// Default switch settings select key table 1 at 0x200000b0.
	// Pin assignments come from the five descriptors at 0x20000000.
	PORT_MODIFY("PA")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x20000000, IP_ACTIVE_LOW, IPT_GAMBLE_BET )

	PORT_START("PB")
	PORT_BIT( 0x00040000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x00100000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x00200000, IP_ACTIVE_LOW, IPT_POKER_HOLD5 ) PORT_NAME("Hold 5 / Buy")
	PORT_BIT( 0x00400000, IP_ACTIVE_LOW, IPT_POKER_HOLD4 ) PORT_NAME("Hold 4 / Double Double Up")
	PORT_BIT( 0x00800000, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_POKER_HOLD1 ) PORT_NAME("Hold 1 / Half Double Up")
	PORT_BIT( 0x04000000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x08000000, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )
	PORT_BIT( 0x20000000, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x40000000, IP_ACTIVE_LOW, IPT_SERVICE )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Start / Draw")
	PORT_BIT( 0x000bffff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("EXT")
	PORT_BIT( 0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( cjdn )
	PORT_INCLUDE(cmx)

	// Default operator settings select the POKER panel; functions verified in the I/O test.
	PORT_MODIFY("PA")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH ) PORT_NAME("Red")
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_GAMBLE_LOW ) PORT_NAME("Black")

	PORT_MODIFY("PB")
	PORT_BIT( 0x00200000, IP_ACTIVE_LOW, IPT_POKER_HOLD5 ) PORT_NAME("Hold 5 / Give Up")
	PORT_BIT( 0x00400000, IP_ACTIVE_LOW, IPT_POKER_HOLD4 ) PORT_NAME("Hold 4 / Help")
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 )
INPUT_PORTS_END

static INPUT_PORTS_START( cjsjh )
	PORT_INCLUDE(dsw)

	// Default operator settings select the JAMMA panel; functions verified in the I/O test.
	PORT_MODIFY("PA")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("Look / Small / Half Double Up")
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_GAMBLE_BET ) PORT_NAME("Bet / Compare / Double Up")
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )

	PORT_START("PB")
	PORT_BIT( 0x00100000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x00200000, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_NAME("Give Up / Big / Double Double Up")
	PORT_BIT( 0x00400000, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_4WAY PORT_NAME("Right / Raise 0.2")
	PORT_BIT( 0x00800000, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_4WAY PORT_NAME("Left / Raise 0.1")
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_4WAY PORT_NAME("Down / Call")
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_4WAY PORT_NAME("Up / Raise 0.5")
	PORT_BIT( 0x04000000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x08000000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x20000000, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x40000000, IP_ACTIVE_LOW, IPT_SERVICE )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Start / Take Score")
	PORT_BIT( 0x100fffff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("EXT")
	PORT_BIT( 0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( hbwang )
	PORT_INCLUDE(dsw)
	PORT_INCLUDE(mahjong_matrix_1p_bet_wup) // same key numbers as mjxy2, only used when the MJ panel is selected in the operator settings

	// Default operator settings select the JAMMA panel; functions verified in the I/O test.
	PORT_MODIFY("PA")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_GAMBLE_LOW ) PORT_NAME("Small / Half Double Up")
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_GAMBLE_BET ) PORT_NAME("Bet / Double Up")
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )

	PORT_START("PB")
	PORT_BIT( 0x00100000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x00200000, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH ) PORT_NAME("Big / Double Double Up")
	PORT_BIT( 0x00400000, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )
	PORT_BIT( 0x00800000, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x04000000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x08000000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x20000000, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Buy")
	PORT_BIT( 0x40000000, IP_ACTIVE_LOW, IPT_SERVICE )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Start / Take Score")
	PORT_BIT( 0x000fffff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("EXT")
	PORT_BIT( 0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

static INPUT_PORTS_START( mjxy2 )
	// Functions come from the key tables at 0x2000003c (49 entries each); setting 18
	// selects table 0 (JAMMA panel) or table 4 (mahjong keyboard, default).
	// Pin numbering for table 0 comes from the five descriptors at 0x20000000.
	// Names from the I/O test tables at 0x20009460 (MJ) and 0x20009670 (JAMMA).
	PORT_INCLUDE(dsw)
	PORT_INCLUDE(mahjong_matrix_1p_bet_wup) // key numbers 0x8000-0x801d in key table 4: row * 6 + column

	PORT_MODIFY("PA")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Confirm")
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )

	PORT_START("PB")
	PORT_BIT( 0x00100000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x00200000, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("Draw / Discard")
	PORT_BIT( 0x00400000, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_4WAY // HOLD4 in the QC test
	PORT_BIT( 0x00800000, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_4WAY  // HOLD3
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_4WAY  // HOLD2
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_4WAY    // HOLD1
	PORT_BIT( 0x04000000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x08000000, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x20000000, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x40000000, IP_ACTIVE_LOW, IPT_SERVICE )
	PORT_BIT( 0x80000000, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Start / Take Score / Swap")
	PORT_BIT( 0x100fffff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("EXT")
	PORT_BIT( 0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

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


void vgame_state::vgame_common(machine_config &config)
{
	EEPROM_93C66_16BIT(config, m_eeprom);

	screen_device &screen(SCREEN(config, m_screen)); // TODO
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(0));
	screen.set_size(64*8, 64*8);
	screen.set_visarea(0, 64*8-1, 0, 32*8-1);
	screen.set_screen_update(FUNC(vgame_state::screen_update));

	SPEAKER(config, "mono").front_center();

	OKIM6295(config, m_oki, 44_MHz_XTAL / 44, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0);
}

void vgame_skeleton_state::vgame(machine_config &config)
{
	ARM7(config, m_maincpu, 44_MHz_XTAL); // TODO: AT91SAM7SE256 or AT91SAM7SE512, internal flash not dumped
	m_maincpu->set_addrmap(AS_PROGRAM, &vgame_skeleton_state::program_map);

	vgame_common(config);
}

void vgame_native_state::native_common(machine_config &config)
{
	m_maincpu->set_addrmap(AS_PROGRAM, &vgame_native_state::poker_map);
	m_maincpu->pio_in<0>().set(FUNC(vgame_native_state::pioa_r));
	m_maincpu->pio_in<1>().set_ioport("PB");
	m_maincpu->pio_out<0>().set(m_eeprom, FUNC(eeprom_serial_93cxx_device::di_write)).bit(25);
	m_maincpu->pio_out<0>().append(m_eeprom, FUNC(eeprom_serial_93cxx_device::clk_write)).bit(27);
	m_maincpu->pio_out<2>().set(m_eeprom, FUNC(eeprom_serial_93cxx_device::cs_write)).bit(20);

	vgame_common(config);

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	HOPPER(config, m_hopper, attotime::from_msec(50));

	m_screen->set_screen_update(FUNC(vgame_native_state::screen_update));
	m_screen->screen_vblank().set_inputline(m_maincpu, at91sam7se_device::AIC_FIQ_LINE).invert(); // FIQ pin follows /VBLANK

	m_oki->set_addrmap(0, &vgame_native_state::oki_map);
}

void vgame_native_state::cmx(machine_config &config)
{
	// VGAME-007 identifies as AT91SAM7SE256 (CIDR 0x272a0940): 256 KiB flash,
	// 32 KiB SRAM. A CRC-checked hardware scan of 0x00000000-0x0007ffff
	// confirms that 0x00040000-0x0007ffff mirrors the first 256 KiB.
	// The games bypass the main oscillator, MCK is the 44 MHz clock on XIN.
	AT91SAM7SE256(config, m_maincpu, 44_MHz_XTAL);

	native_common(config);
}

void vgame_native_state::bsl(machine_config &config)
{
	// Chameleon's captured CIDR is 0x272a0a40: SAM7SE512, silicon version 0.
	// Both complete hardware scans agree on all 512 KiB, including the erased
	// tail at 0x0000c3b4-0x0007ffff. This does not have cmx's 256 KiB mirror.
	AT91SAM7SE512(config, m_maincpu, 44_MHz_XTAL);

	native_common(config);
}

void vgame_mj_state::mjxy2(machine_config &config)
{
	cmx(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &vgame_mj_state::mjxy2_map);
}


// VGAME-0030-02-AI PCB
// Hi Lice has bad program and graphics dumps; these ROMs need redumping.
ROM_START( hilice )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "hi_lice_v102fa.u13", 0x000000, 0x100000, BAD_DUMP CRC(4da87481) SHA1(5a20b254cfe8a2f087faa0dd17f682218a2ca1b2) ) // probably read as wrong ROM type
	ROM_CONTINUE(                   0x000000, 0x100000 )

	ROM_REGION( 0x400000, "gfx", 0 )
	ROM_LOAD32_WORD( "hi_lice_cg_01fu3.u3", 0x000000, 0x200000, BAD_DUMP CRC(8ad6b233) SHA1(deaffd391265c885afb2f171089c1b33429470f1) ) // probably read as wrong ROM type
	ROM_LOAD32_WORD( "hi_lice_cg_01fu8.u8", 0x000002, 0x200000, BAD_DUMP CRC(b1070209) SHA1(4568977fca2ff96b756a9600ad9a4730a6f8749a) ) // probably read as wrong ROM type + didn't give consistent reads

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "hi_lice_sp_100f.u45", 0x000000, 0x200000, CRC(b2588f54) SHA1(0d046e56596611954a9d2a9a30746d8aa370431b) ) // 1xxxxxxxxxxxxxxxxxxxx = 0x00
ROM_END

// VGAME-0030-02-AG PCB, almost identical to the hilice one.
// while all labels have 麻將學園 (Mahjong School) prepended to what's below, title screen shows 麻將學園 2 - Mahjong School 2
ROM_START( mjxy2 )
	ROM_REGION( 0x40000, "maincpu", 0 ) // VGAME-007 (AT91SAM7SE256): the original 512K read had the 256K flash mirrored
	ROM_LOAD( "vgame_mjschool_v100tw.bin", 0x00000, 0x40000, CRC(3aa0c245) SHA1(f2a10ee76647c88ff335bbc5a3e728674885b733) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 ) // dumped as EV29LV160 (same rare ROM as some IGS titles)
	ROM_LOAD( "u12_v108tw.u12", 0x000000, 0x200000, CRC(a6d99849) SHA1(c280635517d5ffded524e15048568817bd927bf9) )

	ROM_REGION( 0x400000, "gfx", 0 ) // dumped as EV29LV160 (same rare ROM as some IGS titles)
	ROM_LOAD32_WORD( "u3_cg_v105.u3", 0x000000, 0x200000, CRC(fda38fb1) SHA1(7bd744e42f619254ebad2fb60f3851f61073fe8c) ) // FIXED BITS (xxxxxxxx0xxxxxxx)
	ROM_LOAD32_WORD( "u7_cg_v105.u7", 0x000002, 0x200000, CRC(5acf5b99) SHA1(ee638635c25ab9d392b8a7ff79209e657ccfd5c0) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "u43_sp_v105.u43", 0x000000, 0x200000, CRC(5d1ab8f1) SHA1(56473b632dfdb210208ce3b35cb6861f07861cd7) )

	// EEPROM dump for mjxy2 was 0xff filled
ROM_END

// VGAME-0030-02-AG PCB, same as mjxy2
// all labels have 海霸王 (Hai Ba Wang) prepended to what's below
ROM_START( hbwang ) // Feb  3 2009 10:46:49 string in internal ROM
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "vgame_sealord_s100cn.bin", 0x00000, 0x40000, CRC(51b3a4e4) SHA1(a54cd6d18f1c912b790c03ae2b5f28355961d0ce) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 ) // dumped as EV29LV160
	ROM_LOAD( "s101cn.u12", 0x000000, 0x200000, CRC(425536f0) SHA1(d659838db3a4484fa7391160f2a6b1725675a36b) )

	ROM_REGION( 0x400000, "gfx", 0 ) // dumped as EV29LV160
	ROM_LOAD32_WORD( "cg_01cu3.u3", 0x000000, 0x200000, CRC(0610e599) SHA1(fe2e1988bb9485bceab4cab2a8e5250d17781477) ) // FIXED BITS (xxxxxxxx0xxxxxxx)
	ROM_LOAD32_WORD( "cg_01cu7.u7", 0x000002, 0x200000, CRC(eae4c994) SHA1(bb98c5da47cdfe8b1d81b276f563fa9025b82f9f) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp_101.u43", 0x000000, 0x200000, CRC(95a42430) SHA1(65ba44d4360c02f91d1265477a85ac79f3eb2e6f) ) // 1xxxxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION16_LE( 0x200, "eeprom", 0 )
	// not dumped, initialized by the game itself: password-protected reset (hold Bookkeeping during boot), then code number and machine number
	// set to 001 as it refuses to start a game without them
	ROM_LOAD( "93c66.u13", 0x000, 0x200, CRC(ad82aa10) SHA1(29f5150f54f330b5804a25eb90bed6c3ce539ef3) )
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
                  Woolly Mammoth's VGAME-007 reads DBGU_CIDR = 0x272a0940:
                  Atmel AT91SAM7SE256, silicon version 0, 256 KiB internal flash
                  and 32 KiB internal SRAM. Chameleon's VGAME-002 reads 0x272a0a40:
                  AT91SAM7SE512 version 0, 512 KiB flash and 32 KiB SRAM. Its
                  two complete CRC-checked hardware scans agree byte-for-byte;
                  0x0000c3b4-0x0007ffff is erased, with no 256 KiB repetition.
                  Package/temperature ordering suffixes are not encoded in CIDR.
                  Chao Ji Dou Niu's CPU also reads 0x272a0940 and Chao Ji Sai Jin Hua's 0x272a0a40.
                  Other games/markings remain unverified.
                  Woolly Mammoth mirrors flash at 0x00040000-0x0007ffff.
                  Its flash bytes 0x0000f52c-0x0003ffff are erased (0xff).
                  The full chip-sized dumps retain their verified erased tails.
                  Each chip is printed with a game-specific code.
                  "VGAME-002" - Chao Ji Sai Jin Hua
                  "VGAME-007" - Chao Ji Dou Niu
                  007 also seen on Mahjong School 2 and Chaoji Laizi Dou Dizhu. The marking doesn't identify the
                  internal ROM, all those dumped so far are different.
      VGAME-003 - QFP240 Custom Graphics Chip. Possibly similar to IGS023 or IGS031. Chip has additional
                  logic and other functions such as providing the 1MHz clock for the M6295.
                  The same type of chip exists on Mahjong School 2 and Chaoji Laizi Dou Dizhu marked "VGAME-008"
           6295 - OKI M6295 4-Channel ADPCM Voice Synthesis LSI. Clock Input 1.000MHz [44/44]. Pin 7 HIGH
                  1MHz clock comes from VGAME-003.
          62256 - Lyontek LY62256SL-70LL 32kB x8-bit 3.3V SRAM (main RAM)
     CS18HS0256 - Chiplus CS18HS02563JCR10 32kB x8-bit 3.3V SRAM (video RAM)
      93C66.U11 - 93C66 512 x8-bit or 256 x16-bit (4 Kbit) EEPROM.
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
	ROM_LOAD( "vgame_douniu_v100cn.bin", 0x00000, 0x40000, CRC(2af18a29) SHA1(02f9ad85147c9f9d4a386d77feffbf23612da951) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "v305cn.u8", 0x000000, 0x200000, CRC(bffb20c0) SHA1(bf2293bfc4711d0b930c491f579418d5e7c0800f) )

	ROM_REGION( 0x400000, "gfx", 0 )
	ROM_LOAD( "gfx_flashrom", 0x000000, 0x400000, CRC(4018790e) SHA1(2b292d4cbfa5d7c3129a7e0c8012bde519e85ef1) )  // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp_101g.u24", 0x000000, 0x200000, CRC(f361a725) SHA1(9404f955126f16c7f4a2c52e799791f6f2703b5f) )

	// EEPROM dump for cjdn was 0xff filled
ROM_END

ROM_START( cjsjh ) // Nov  2 2007 16:05:26 string in ROM
	ROM_REGION( 0x80000, "maincpu", 0 )
	ROM_LOAD( "vgame_jinhua_v201cn.bin", 0x00000, 0x80000, CRC(fd1d6522) SHA1(03b022485aa6583d5fff06c25e8fa0124e9126ef) )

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
	// Full internal flash recovered through the hardware display, with page CRCs.
	ROM_LOAD( "vgame_5poker_v100cn.bin", 0x00000, 0x40000, CRC(dbd64fdc) SHA1(d85268df7815bba4ac807526e1dcd092c12c7d25) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "s104cn.u8", 0x000000, 0x200000, CRC(17f94060) SHA1(88adb308878e696a59a7954d473ff30711aae6cb) ) // POKER V104CN BY VGAME string in ROM

	ROM_REGION( 0x200000, "gfx", 0 )
	ROM_LOAD( "cg_101c.u1", 0x000000, 0x200000, CRC(89953c6b) SHA1(012fa19940fdccb294054b803e76ad8de5f6de3b) ) // three 5-bit pixels per LE16 word; unused bit 15 is zero

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp_101f.u24", 0x000000, 0x200000, CRC(571e5951) SHA1(beda2c59b15aa550db5620d967ce4be807c77de6) ) // 1xxxxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION16_LE( 0x200, "eeprom", 0 )
	ROM_LOAD( "93c66.u11", 0x000, 0x200, CRC(284deace) SHA1(e7bec795446c7f4e884a3338f12484843829d779) ) // AI generated
ROM_END

// VGAME-0023-00-AE-1 PCB, CPU marked VGAME-002
// 变色龙 (Biàn Sè Lóng) (Chameleon)
ROM_START( bsl )
	ROM_REGION( 0x80000, "maincpu", 0 )
	// Full SAM7SE512 flash recovered from two independently CRC-checked hardware scans.
	ROM_LOAD( "vgame_6poker_v300cn.bin", 0x00000, 0x80000, CRC(40eceae4) SHA1(6feb7185d28bb38f6c17a7204dc52a6cd9564162) )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "v304.u8", 0x000000, 0x200000, CRC(73f60865) SHA1(0fe2e420aa2602b374cbfd1962b291f91f3b8e37) ) // POKER V504CN BY VGAME string in ROM

	ROM_REGION( 0x200000, "gfx", 0 )
	ROM_LOAD( "cg_201f.u1", 0x000000, 0x200000, CRC(c446383e) SHA1(16ddafedc6b8b52f4ffafd57b18599ebe4f9239c) ) // three 5-bit pixels per LE16 word; unused bit 15 is zero

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "sp.u24", 0x000000, 0x200000, CRC(3730de43) SHA1(75edb8063d3d6d5a97a83ac128871f5c8a650691) ) // label not readable

	ROM_REGION16_LE( 0x200, "eeprom", 0 )
	ROM_LOAD( "93c66.u11", 0x000, 0x200, CRC(cdb0a0c1) SHA1(37f3727b043e7363c500c94471f2161103d0aba1) ) // AI generated
ROM_END

ROM_START( cjlddz )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "internal.bin",  0x00000, 0x40000, NO_DUMP )

	ROM_REGION32_LE( 0x200000, "mainrom", 0 )
	ROM_LOAD( "u12.u12", 0x000000, 0x200000, CRC(b35ff3cb) SHA1(fe1fa4448153a449f28b776ef452be860d119e7b) )

	ROM_REGION( 0x800000, "gfx", 0 )
	ROM_LOAD32_WORD( "u2_cg_v101.u2", 0x000000, 0x400000, CRC(37eec9f9) SHA1(c0fcce6ccf28583920eae2558133a5ba2e1fb68b) ) // FIXED BITS (xxxxxxxx0xxxxxxx)
	ROM_LOAD32_WORD( "u8_cg_v101.u8", 0x000002, 0x400000, CRC(eb3ccdf1) SHA1(f0420f967d4decda3643975205eacdb8c0536bef) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "u43_sp_v100.u43", 0x000000, 0x200000, CRC(ec57f98b) SHA1(ada7e8248d6d9fbd3b3b5caaad45ea814f09edd6) )

	ROM_REGION16_BE( 0x200, "eeprom", 0 )
	ROM_LOAD16_WORD_SWAP( "cjlddz_93c66a.u13", 0x000, 0x200, CRC(3930b2ff) SHA1(69e1e7b8654ff3696ab7f210fa69a5aed9cb59fb) )
ROM_END


void vgame_state::init_rom()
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

void vgame_native_state::init_cmx()
{
	init_rom();

	// fixed XOR on the data lines; the first two lanes have reversed bit order
	u8 *const gfx = memregion("gfx")->base();

	for (u32 i = 0; i < memregion("gfx")->bytes(); i += 2)
	{
		u16 const data = get_u16le(&gfx[i]) ^ 0x018c;

		put_u16le(&gfx[i], bitswap<16>(data, 15, 14, 13, 12, 11, 10, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4));
	}
}

void vgame_native_state::descramble_gfx_32bit(u16 lo_xor, u16 hi_xor)
{
	m_gfx_unit_words = 2;

	// two 16-bit ROMs on a 32-bit bus, six pixels per unit: u3 holds the
	// first three with all lanes bit-reversed, u7 the last three with only
	// its first lane bit-reversed; each ROM has its own fixed data line XOR
	u8 *const gfx = memregion("gfx")->base();

	for (u32 i = 0; i < memregion("gfx")->bytes(); i += 4)
	{
		u16 const lo = get_u16le(&gfx[i]) ^ lo_xor;
		u16 const hi = get_u16le(&gfx[i + 2]) ^ hi_xor;

		put_u16le(&gfx[i], bitswap<16>(lo, 15, 10, 11, 12, 13, 14, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4));
		put_u16le(&gfx[i + 2], bitswap<16>(hi, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 0, 1, 2, 3, 4));
	}
}

void vgame_native_state::init_mjxy2()
{
	init_rom();
	descramble_gfx_32bit(0x0000, 0x0000);
}

void vgame_native_state::init_hbwang()
{
	init_rom();
	descramble_gfx_32bit(0x514a, 0x0014);
}

void vgame_skeleton_state::decrypt_program_to_ram()
{
	if (!m_program_address)
		return;

	uint8_t *rom = memregion("mainrom")->base();
	address_space &space = m_maincpu->space(AS_PROGRAM);

	// In these seven dumps, the initial key equals the filler byte at 0x80000:
	// cjdn 0x0e, cjsjh 0x0c, mjxy2 0x35, cjlddz 0x76, cmx 0x22, bsl 0x88,
	// hbwang 0x99.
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

void vgame_skeleton_state::init_cjlddz()
{
	init_rom();

	m_program_address = 0x70000;
}


} // anonymous namespace


GAME( 200?, hilice,  0, vgame, hilice, vgame_skeleton_state, empty_init,   ROT0, "VGame", "Hi Lice (V102FA)",                            MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, mjxy2,   0, mjxy2, mjxy2,  vgame_mj_state,       init_mjxy2,   ROT0, "VGame", "Majiang Xueyuan 2 - Mahjong School (V108TW)", MACHINE_NOT_WORKING )
GAME( 2009, hbwang,  0, mjxy2, hbwang, vgame_mj_state,       init_hbwang,  ROT0, "VGame", "Hai Ba Wang (S101CN)",                        MACHINE_NOT_WORKING )
GAME( 2008, cjdn,    0, cmx,   cjdn,   vgame_native_state,   init_cmx,     ROT0, "VGame", "Chao Ji Dou Niu (V305CN)",                    MACHINE_NOT_WORKING )
GAME( 2007, cjsjh,   0, bsl,   cjsjh,  vgame_native_state,   init_cmx,     ROT0, "VGame", "Chao Ji Sai Jin Hua (V201CN)",                MACHINE_NOT_WORKING )
GAME( 200?, cjlddz,  0, vgame, hilice, vgame_skeleton_state, init_cjlddz,  ROT0, "VGame", "Chao Ji Laizi Dou Dizhu (V109CN)",            MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 200?, cmx,     0, cmx,   cmx,    vgame_native_state,   init_cmx,     ROT0, "VGame", "Chang Mao Xiang (V104CN)",                    MACHINE_NOT_WORKING )
GAME( 200?, bsl,     0, bsl,   cmx,    vgame_native_state,   init_cmx,     ROT0, "VGame", "Bian Se Long (V504CN)",                       MACHINE_NOT_WORKING )
