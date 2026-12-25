// license:BSD-3-Clause
// copyright-holders:

/*
Yonin-uchi Mahjong Kyoushitsu (四人打 麻雀教室), SNK, 1983

PCB marked "SNK"
sticker: M6000151A
edge connector label: 四人打麻雀教室

Main components:
- NEC D780C-1 CPU (Z80 compatible)
- GI AY-3-8910 sound chip
- 18.432 MHz XTAL
- 4x OKI MSM5128-15RS RAMs (2Kx8)
- 4x 2764 program ROMs (P1-P4)
- 2x 2764 GFX ROMs (C1-C2)
- TBP28S42N PROM (512x8)
- 2x bank of 8 DIP switches
- NE555P timer
- M51516L audio amplifier
- volume pot

Navigating service mode:
- Press 1P B to get from RAM/ROM test to menu
- Hold 1P B to cycle through menu options
- Press 1P A to select menu option
- Press 1P B to return to menu from DIP switch, color, beam adjust and character tests
- Press 1P N to return to menu from sound test

TODO:
- probably works, but needs testing
*/

#include "emu.h"

#include "mahjong.h"

#include "cpu/z80/z80.h"
#include "sound/ay8910.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"
#include "video/resnet.h"


namespace {

class mjkyoush_state : public driver_device
{
public:
	mjkyoush_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_gfxdecode(*this, "gfxdecode"),
		m_tileram(*this, "tileram"),
		m_attrram(*this, "attrram"),
		m_keys{ { *this, "KEY%u", 0U }, { *this, "KEY%u", 5U } }
	{ }

	void mjkyoush(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

private:
	required_device<z80_device> m_maincpu;
	required_device<gfxdecode_device> m_gfxdecode;

	required_shared_ptr<uint8_t> m_tileram;
	required_shared_ptr<uint8_t> m_attrram;

	required_ioport_array<4> m_keys[2];

	tilemap_t *m_tilemap = nullptr;

	uint8_t m_input_select = 0;

	void palette_init(palette_device &palette) const ATTR_COLD;
	TILE_GET_INFO_MEMBER(get_tile_info);
	void tileram_w(offs_t offset, uint8_t data);
	void attrram_w(offs_t offset, uint8_t data);
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	template <uint8_t Player> uint8_t keys_r();
	void inputs_w(uint8_t data);

	void program_map(address_map &map) ATTR_COLD;
};


void mjkyoush_state::video_start()
{
	m_tilemap = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(mjkyoush_state::get_tile_info)), TILEMAP_SCAN_ROWS, 4, 8, 64, 32);
}

// resistor values read from the PCB (R37-R44: 220, 470, 470, 1K, 220, 470, 1K, 220)
// bit assignments deduced from the resulting colors, not traced
void mjkyoush_state::palette_init(palette_device &palette) const
{
	uint8_t const *const color_prom = memregion("proms")->base();
	static constexpr int resistances_rg[3] = { 1000, 470, 220 };
	static constexpr int resistances_b[2] = { 470, 220 };

	// compute the color output resistor weights
	double rweights[3], gweights[3], bweights[2];
	compute_resistor_weights(0, 255, -1.0,
			3, resistances_rg, rweights, 0, 0,
			3, resistances_rg, gweights, 0, 0,
			2, resistances_b,  bweights, 0, 0);

	// only the first half of the PROM is populated
	for (int i = 0; i < 0x100; i++)
	{
		int bit0, bit1, bit2;

		// red component
		bit0 = BIT(color_prom[i], 0);
		bit1 = BIT(color_prom[i], 1);
		bit2 = BIT(color_prom[i], 2);
		int const r = combine_weights(rweights, bit0, bit1, bit2);

		// green component
		bit0 = BIT(color_prom[i], 3);
		bit1 = BIT(color_prom[i], 4);
		bit2 = BIT(color_prom[i], 5);
		int const g = combine_weights(gweights, bit0, bit1, bit2);

		// blue component
		bit0 = BIT(color_prom[i], 6);
		bit1 = BIT(color_prom[i], 7);
		int const b = combine_weights(bweights, bit0, bit1);

		palette.set_pen_color(i, rgb_t(r, g, b));
	}
}

TILE_GET_INFO_MEMBER(mjkyoush_state::get_tile_info)
{
	int const code = m_tileram[tile_index] | ((m_attrram[tile_index] & 0x03) << 8);
	int const color = (m_attrram[tile_index] & 0xf0) >> 4;

	tileinfo.set(0, code, color, 0);
}

void mjkyoush_state::tileram_w(offs_t offset, uint8_t data)
{
	m_tileram[offset] = data;
	m_tilemap->mark_tile_dirty(offset);
}

void mjkyoush_state::attrram_w(offs_t offset, uint8_t data)
{
	m_attrram[offset] = data;
	m_tilemap->mark_tile_dirty(offset);
}

uint32_t mjkyoush_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	m_tilemap->draw(screen, bitmap, cliprect, 0, 0);

	return 0;
}


void mjkyoush_state::machine_start()
{
	save_item(NAME(m_input_select));
}

template <uint8_t Player>
uint8_t mjkyoush_state::keys_r()
{
	uint8_t data = 0x3f;

	for (int i = 0; i < 4; i++)
		if (BIT(m_input_select, 3 - i))
			data &= m_keys[Player][i]->read();

	return ~data & 0x3f; // the CPU sees the keys as active high
}

void mjkyoush_state::inputs_w(uint8_t data)
{
	machine().bookkeeping().coin_counter_w(0, BIT(data, 0));
	machine().bookkeeping().coin_counter_w(1, BIT(data, 1));

	flip_screen_set(BIT(data, 2));

	if (data & 0x08)
		logerror("%s inputs_w: %02x\n", machine().describe_context(), data);

	m_input_select = (data & 0xf0) >> 4;
}


void mjkyoush_state::program_map(address_map &map)
{
	map(0x0000, 0x7fff).rom();
	map(0x8000, 0x8fff).ram();
	map(0xa000, 0xa7ff).ram().w(FUNC(mjkyoush_state::tileram_w)).share(m_tileram);
	map(0xa800, 0xafff).ram().w(FUNC(mjkyoush_state::attrram_w)).share(m_attrram);
	map(0xb000, 0xb000).portr("DSW1");
	map(0xb001, 0xb001).portr("DSW2");
	map(0xb002, 0xb002).w(FUNC(mjkyoush_state::inputs_w));
	map(0xb800, 0xb800).rw("ay", FUNC(ay8910_device::data_r), FUNC(ay8910_device::address_w));
	map(0xb801, 0xb801).w("ay", FUNC(ay8910_device::data_w));
}


static INPUT_PORTS_START( mjkyoush )
	// Not quite a standard mahjong matrix:
	// * Start is on the second row where Bet would usually be
	// * Chotto Matte is in the matrix position where Start would usually be
	PORT_INCLUDE(mahjong_matrix_2p)

	PORT_MODIFY("KEY0")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_FLIP_FLOP ) PORT_PLAYER(1) PORT_NAME("%p Chotto Matte (Pause)") // only works if enabled by DIP switch

	PORT_MODIFY("KEY1")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_START1 )

	PORT_MODIFY("KEY5")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_FLIP_FLOP ) PORT_PLAYER(2) PORT_NAME("%p Chotto Matte (Pause)") // only works if enabled by DIP switch

	PORT_MODIFY("KEY6")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_START2 )

	PORT_START("COINS")
	PORT_BIT( 0x3f, IP_ACTIVE_HIGH, IPT_UNUSED ) // P1 keys
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_COIN2 )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_COIN1 )

	PORT_START("DSW1")
	PORT_DIPNAME( 0x07, 0x07, DEF_STR( Coin_A ) )       PORT_DIPLOCATION("SW1:8,7,6")
	PORT_DIPSETTING(    0x00, DEF_STR( 5C_1C ) )
	PORT_DIPSETTING(    0x01, DEF_STR( 3C_1C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x07, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x05, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_4C ) )
	PORT_DIPSETTING(    0x03, DEF_STR( 1C_5C ) )
	PORT_DIPNAME( 0x18, 0x18, DEF_STR( Coin_B ) )       PORT_DIPLOCATION("SW1:5,4")
	PORT_DIPSETTING(    0x18, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x10, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_5C ) )
	PORT_DIPNAME( 0x20, 0x20, "CPU Speed" )             PORT_DIPLOCATION("SW1:3") // delay between CPU players' turns
	PORT_DIPSETTING(    0x20, DEF_STR( Normal ) )
	PORT_DIPSETTING(    0x00, "Fast" )
	PORT_DIPNAME( 0x40, 0x40, "Allow Pause" )           PORT_DIPLOCATION("SW1:2") // Chotto Matte button pauses, Start resumes
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "Time Countdown" )        PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x80, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x03, 0x03, "End of Match Bonus" )    PORT_DIPLOCATION("SW2:8,7")
	PORT_DIPSETTING(    0x02, "1st Place 1 Credit" )
	PORT_DIPSETTING(    0x03, "1st Place 2 Credits, 2nd Place 1 Credit" )
	PORT_DIPSETTING(    0x01, "1st Place Extra Time" )
	PORT_DIPSETTING(    0x00, "1st Place Extra Time" )
	PORT_DIPNAME( 0x0c, 0x0c, "Initial Time" )          PORT_DIPLOCATION("SW2:6,5")
	PORT_DIPSETTING(    0x0c, "150" )
	PORT_DIPSETTING(    0x08, "200" )
	PORT_DIPSETTING(    0x04, "250" )
	PORT_DIPSETTING(    0x00, "300" )
	PORT_DIPNAME( 0x30, 0x30, DEF_STR( Difficulty ) )   PORT_DIPLOCATION("SW2:4,3") // how often CPU players are given the tiles they need
	PORT_DIPSETTING(    0x30, DEF_STR( Easy ) )
	PORT_DIPSETTING(    0x20, DEF_STR( Easy ) )
	PORT_DIPSETTING(    0x10, DEF_STR( Normal ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Hard ) )
	PORT_SERVICE_DIPLOC(0x40, IP_ACTIVE_LOW, "SW2:2" )  // checked at boot only
	PORT_DIPUNUSED_DIPLOC(0x80, 0x80, "SW2:1" )
INPUT_PORTS_END


static const gfx_layout charlayout =
{
	4, 8,
	RGN_FRAC(1, 2),
	4,
	{ RGN_FRAC(1, 2) + 0, RGN_FRAC(1, 2) + 4, RGN_FRAC(0, 2) + 0, RGN_FRAC(0, 2) + 4 },
	{ STEP4(0, 1) },
	{ STEP8(0, 8) },
	8 * 8
};

static GFXDECODE_START( gfx_mjkyoush )
	GFXDECODE_ENTRY( "tiles", 0, charlayout, 0, 16 )
GFXDECODE_END


void mjkyoush_state::mjkyoush(machine_config &config)
{
	Z80(config, m_maincpu, 18.432_MHz_XTAL / 8); // divider not verified
	m_maincpu->set_addrmap(AS_PROGRAM, &mjkyoush_state::program_map);
	m_maincpu->set_vblank_int("screen", FUNC(mjkyoush_state::irq0_line_hold));

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_size(32*8, 32*8);
	screen.set_visarea(0*8, 32*8-1, 0*8, 32*8-1);
	screen.set_screen_update(FUNC(mjkyoush_state::screen_update));
	screen.set_palette("palette");

	GFXDECODE(config, "gfxdecode", "palette", gfx_mjkyoush);

	PALETTE(config, "palette", FUNC(mjkyoush_state::palette_init), 256);

	SPEAKER(config, "mono").front_center();

	ay8910_device &ay(AY8910(config, "ay", 18.432_MHz_XTAL / 8)); // divider not verified
	ay.port_a_read_callback().set(FUNC(mjkyoush_state::keys_r<0>)).mask(0x3f);
	ay.port_a_read_callback().append_ioport("COINS").mask(0xc0);
	ay.port_b_read_callback().set(FUNC(mjkyoush_state::keys_r<1>));
	ay.add_route(ALL_OUTPUTS, "mono", 1.0);
}


ROM_START( mjkyoush )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "p1.r7", 0x0000, 0x2000, CRC(bd3b738f) SHA1(cc2a002e0a6c32230d0557f301716f446919dada) )
	ROM_LOAD( "p2.n7", 0x2000, 0x2000, CRC(dc3c5daa) SHA1(49c958fa52f5ecb08a527bea5ec157513904db76) )
	ROM_LOAD( "p3.m7", 0x4000, 0x2000, CRC(fcbfe647) SHA1(dfa024edaa3d3ac5868beb9a1158034fa67f6781) )
	ROM_LOAD( "p4.k7", 0x6000, 0x2000, CRC(3f44c521) SHA1(38bca8971829e9213f52a688861eb90faefe6f16) )

	ROM_REGION( 0x4000, "tiles", 0 )
	ROM_LOAD( "c1.a7", 0x0000, 0x2000, CRC(002e610e) SHA1(e87280e940d437153cff81a9e72f44be69ca2b61) )
	ROM_LOAD( "c2.c7", 0x2000, 0x2000, CRC(1c3a44a5) SHA1(3dc6fa6288939013fe27272c58321027bc2a7c84) )

	ROM_REGION( 0x200, "proms", 0 )
	ROM_LOAD( "tbp28s42n.c4", 0x000, 0x200, CRC(ab98840f) SHA1(076bab89cbf525acb0cc3c712b8296961e734a34) )
ROM_END

} // anonymous namespace


GAME( 1983, mjkyoush, 0, mjkyoush, mjkyoush, mjkyoush_state, empty_init, ROT0, "SNK", "Yonin-uchi Mahjong Kyoushitsu (Japan)", MACHINE_NOT_WORKING | MACHINE_SUPPORTS_SAVE )
