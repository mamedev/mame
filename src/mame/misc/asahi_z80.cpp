// license:BSD-3-Clause
// copyright-holders:

/*
ASAHI BUSSAN AS-10 PCB

Main components:
Z0840006PSC CPU
BR6265A-10LL RAM (battery backed, near CPU)
2x CY7C185-25PC RAM (near CPU)
24.000 MHz XTAL
ASAHI AS-613 custom (GFX?)
MB3773P watchdog timer
YM2149F PSG
toggle switch (SW1)
5x bank of 8 switches (DIPSWA-DIPSWE)
unpopulated space for a 6th bank of 8 switches (DIPSWF)


TODO:
- verify reel layer vertical offset
- outputs (F8, FA and F9 bits 0-6: lamps / counters?)
- F0, F2, F3 writes and F7 bit 0 / F1 bit 1 / F3 bit 0 changing with the active seat
- the title screen alternates two palette tables, but the second one is loaded from 0x56f0, in the middle of
  the first one. 0x57f0 has a proper table (same as the first one with red "AS"), so it's either a bug of the
  original program or a bad bit in the dump
*/


#include "emu.h"

#include "cpu/z80/z80.h"
#include "machine/mb3773.h"
#include "machine/nvram.h"
#include "machine/ticket.h"
#include "sound/ay8910.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"


namespace {

class asahi_z80_state : public driver_device
{
public:
	asahi_z80_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_watchdog(*this, "watchdog"),
		m_gfxdecode(*this, "gfxdecode"),
		m_hopper(*this, "hopper"),
		m_vram_view(*this, "vram_view"),
		m_bg_tileram(*this, "bg_tileram"),
		m_fg_tileram(*this, "fg_tileram"),
		m_reel_ram(*this, "reel_ram"),
		m_reel_scrollram(*this, "reel_scrollram"),
		m_rombank(*this, "rombank")
	{ }

	void asahi_z80(machine_config &config) ATTR_COLD;

	void init_asset() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;
	required_device<mb3773_device> m_watchdog;
	required_device<gfxdecode_device> m_gfxdecode;
	required_device<hopper_device> m_hopper;
	memory_view m_vram_view;

	required_shared_ptr<uint8_t> m_bg_tileram;
	required_shared_ptr<uint8_t> m_fg_tileram;
	required_shared_ptr<uint8_t> m_reel_ram;
	required_shared_ptr<uint8_t> m_reel_scrollram;
	required_memory_bank m_rombank;

	tilemap_t *m_bg_tilemap = nullptr;
	tilemap_t *m_fg_tilemap = nullptr;
	tilemap_t *m_reel_tilemap[8]{};

	uint8_t m_video_ctrl = 0;

	void bg_tileram_w(offs_t offset, uint8_t data);
	void fg_tileram_w(offs_t offset, uint8_t data);
	void reel_ram_w(offs_t offset, uint8_t data);

	TILE_GET_INFO_MEMBER(get_bg_tile_info);
	TILE_GET_INFO_MEMBER(get_fg_tile_info);
	TILE_GET_INFO_MEMBER(get_reel_tile_info);
	TILEMAP_MAPPER_MEMBER(reel_scan);
	void draw_reels(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void rombank_w(uint8_t data);
	void ctrl_w(uint8_t data);
	void video_ctrl_w(uint8_t data);
	void outputs_w(uint8_t data);

	void program_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;
};


// the reel layer is split into 8 bands of 32 lines and 8 columns of 64 pixels, each with its own scroll value at b000 + band * 8 + column.
// each band shows its own 512x256 block of reel RAM, and the scroll value is the block line shown at the top of the band.
// TODO: the 8 lines offset between bands and screen is a guess, it centers the reel symbols in their windows
// (it would fit with 240 visible lines centered in a 256 lines vertical counter)
void asahi_z80_state::draw_reels(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	for (int band = 0; band < 8; band++)
	{
		int const top = band * 32 - 8;

		rectangle clip(cliprect.min_x, cliprect.max_x, top, top + 31);
		clip &= cliprect;

		if (clip.empty())
			continue;

		// the reel layer is shifted 16 pixels to the left in the 6 reels slot screen
		m_reel_tilemap[band]->set_scrollx(0, BIT(m_video_ctrl, 3) ? 16 : 0);

		for (int col = 0; col < 8; col++)
			m_reel_tilemap[band]->set_scrolly(col, (m_reel_scrollram[(band << 3) | col] - top) & 0xff);

		m_reel_tilemap[band]->draw(screen, bitmap, clip, 0, 0);
	}
}

uint32_t asahi_z80_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	draw_reels(screen, bitmap, cliprect);
	m_bg_tilemap->draw(screen, bitmap, cliprect, 0, 0);
	m_fg_tilemap->draw(screen, bitmap, cliprect, 0, 0);

	return 0;
}

TILE_GET_INFO_MEMBER(asahi_z80_state::get_bg_tile_info)
{
	int const tile = m_bg_tileram[tile_index * 2] | ((m_bg_tileram[tile_index * 2 + 1] & 0x1f) << 8);
	int const color = (m_bg_tileram[tile_index * 2 + 1] & 0xe0) >> 5;
	tileinfo.set(0, tile, color, 0);
}

TILE_GET_INFO_MEMBER(asahi_z80_state::get_fg_tile_info)
{
	int const tile = m_fg_tileram[tile_index * 2] | ((m_fg_tileram[tile_index * 2 + 1] & 0x1f) << 8);
	int const color = (m_fg_tileram[tile_index * 2 + 1] & 0xe0) >> 5;
	tileinfo.set(0, tile, color, 0);
}

TILE_GET_INFO_MEMBER(asahi_z80_state::get_reel_tile_info)
{
	uint8_t const *const ram = reinterpret_cast<uint8_t const *>(tilemap.user_data());
	int const tile = ram[tile_index * 2] | ((ram[tile_index * 2 + 1] & 0x1f) << 8);
	int const color = (ram[tile_index * 2 + 1] & 0xe0) >> 5;
	tileinfo.set(1, tile, color, 0);
}

// each 0x400 bytes block is 32x16 tiles, written in 4x2 tiles groups going down, then 4 columns to the right
TILEMAP_MAPPER_MEMBER(asahi_z80_state::reel_scan)
{
	return ((col >> 2) << 6) | (((row >> 1) & 7) << 3) | ((row & 1) << 2) | (col & 3);
}

void asahi_z80_state::bg_tileram_w(offs_t offset, uint8_t data)
{
	m_bg_tileram[offset] = data;
	m_bg_tilemap->mark_tile_dirty(offset / 2);
}

void asahi_z80_state::fg_tileram_w(offs_t offset, uint8_t data)
{
	m_fg_tileram[offset] = data;
	m_fg_tilemap->mark_tile_dirty(offset / 2);
}

void asahi_z80_state::reel_ram_w(offs_t offset, uint8_t data)
{
	m_reel_ram[offset] = data;
	m_reel_tilemap[offset >> 10]->mark_tile_dirty((offset & 0x3ff) >> 1);
}

void asahi_z80_state::video_start()
{
	m_bg_tilemap = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(asahi_z80_state::get_bg_tile_info)), TILEMAP_SCAN_ROWS, 16, 8, 64, 32);
	m_fg_tilemap = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(asahi_z80_state::get_fg_tile_info)), TILEMAP_SCAN_ROWS, 16, 8, 64, 32);

	for (int i = 0; i < 8; i++)
	{
		m_reel_tilemap[i] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(asahi_z80_state::get_reel_tile_info)), tilemap_mapper_delegate(*this, FUNC(asahi_z80_state::reel_scan)), 16, 16, 32, 16);
		m_reel_tilemap[i]->set_user_data(&m_reel_ram[i << 10]);
		m_reel_tilemap[i]->set_scroll_cols(8);
	}

	m_bg_tilemap->set_transparent_pen(0x0f);
	m_fg_tilemap->set_transparent_pen(0);
}


void asahi_z80_state::machine_start()
{
	m_rombank->configure_entries(0, 16, memregion("maincpu")->base(), 0x2000);

	m_vram_view.select(0);

	save_item(NAME(m_video_ctrl));
}

void asahi_z80_state::rombank_w(uint8_t data)
{
	m_rombank->set_entry(data & 0x0f);

	if (data & 0xf0)
		logerror("%s rombank_w: %02x\n", machine().describe_context(), data);
}

void asahi_z80_state::ctrl_w(uint8_t data)
{
	// bit 0: set when the second seat takes control, TODO
	// bit 4: TODO, set most of the time
	// bit 5: CPU access to the text / reel VRAM

	m_vram_view.select(BIT(data, 5));

	if (data & 0xce)
		logerror("%s ctrl_w: %02x\n", machine().describe_context(), data);
}


void asahi_z80_state::video_ctrl_w(uint8_t data)
{
	// bit 3: reel layer horizontal offset, set with the 6 reels slot screen
	m_video_ctrl = data;

	if (data & 0xf7)
		logerror("%s video_ctrl_w: %02x\n", machine().describe_context(), data);
}

void asahi_z80_state::outputs_w(uint8_t data)
{
	// bits 0-6: TODO, written every frame (counters / lamps?)

	m_hopper->motor_w(BIT(data, 7));

	// the writes also kick the watchdog: during the boot delay loop at 0x3c9e the game writes 0 here about every 0.26 seconds
	m_watchdog->write_line_ck(1);
	m_watchdog->write_line_ck(0);

	if (data & 0x7f)
		logerror("%s outputs_w: %02x\n", machine().describe_context(), data);
}


void asahi_z80_state::program_map(address_map &map)
{
	map(0x0000, 0x3fff).rom();
	map(0x4000, 0x5fff).bankr(m_rombank);
	map(0x8000, 0x9fff).ram().share("nvram");
	map(0xa000, 0xa0ff).ram().w("palette", FUNC(palette_device::write8)).share("palette");
	map(0xb000, 0xb03f).ram().share(m_reel_scrollram);
	map(0xc000, 0xdfff).view(m_vram_view);
	m_vram_view[0](0xc000, 0xcfff).ram().w(FUNC(asahi_z80_state::bg_tileram_w)).share(m_bg_tileram);
	m_vram_view[0](0xd000, 0xdfff).ram().w(FUNC(asahi_z80_state::fg_tileram_w)).share(m_fg_tileram);
	m_vram_view[1](0xc000, 0xdfff).ram().w(FUNC(asahi_z80_state::reel_ram_w)).share(m_reel_ram);
}

void asahi_z80_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	map(0xec, 0xec).portr("IN0").w("ym", FUNC(ym2149_device::address_w));
	map(0xee, 0xee).rw("ym", FUNC(ym2149_device::data_r), FUNC(ym2149_device::data_w));
	map(0xf0, 0xf0).portr("DSW1");
	map(0xf1, 0xf1).portr("DSW2").w(FUNC(asahi_z80_state::video_ctrl_w));
	map(0xf2, 0xf2).portr("DSW3");
	map(0xf3, 0xf3).portr("DSW4");
	map(0xf4, 0xf4).portr("DSW5");
	map(0xf6, 0xf6).w(FUNC(asahi_z80_state::rombank_w));
	map(0xf7, 0xf7).w(FUNC(asahi_z80_state::ctrl_w));
	map(0xf9, 0xf9).w(FUNC(asahi_z80_state::outputs_w));
}


static INPUT_PORTS_START( asset )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_SERVICE_NO_TOGGLE( 0x02, IP_ACTIVE_LOW ) // shows settings and high scores, P1 Double Up clears the high scores, P1 Start exits
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Hopper Empty") PORT_TOGGLE
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r)) // polarity selected by DIPSWB:8
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN ) // never read

	// two seats: the side without a bet takes control by pressing High
	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH ) PORT_PLAYER(1) PORT_NAME("P1 High / Hold 3")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP ) PORT_PLAYER(1) PORT_NAME("P1 Double Up / Hold 1")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE ) PORT_PLAYER(1) PORT_NAME("P1 Take / Hold 2")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_GAMBLE_BET ) PORT_PLAYER(1) PORT_NAME("P1 Bet / Deal")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_LOW ) PORT_PLAYER(1) PORT_NAME("P1 Low / Hold 4")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("P1 Start / Stop Reels / Hold 5") // stopping the reels is enabled by DIPSWA:5
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH ) PORT_PLAYER(2) PORT_NAME("P2 High / Hold 3")
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP ) PORT_PLAYER(2) PORT_NAME("P2 Double Up / Hold 1")

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE ) PORT_PLAYER(2) PORT_NAME("P2 Take / Hold 2")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_BET ) PORT_PLAYER(2) PORT_NAME("P2 Bet / Deal")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_LOW ) PORT_PLAYER(2) PORT_NAME("P2 Low / Hold 4")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_START2 ) PORT_NAME("P2 Start / Stop Reels / Hold 5")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_COIN3 ) // ratio from DIPSWC:7-8
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_COIN4 ) // ratio from DIPSWD:1-4, the same used for the hopper
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_COIN2 ) // ratio from DIPSWC:4-6
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_COIN1 ) // ratio from DIPSWC:1-3

	PORT_START("DSW1")
	PORT_DIPNAME( 0x07, 0x07, "Main Game Rate" ) PORT_DIPLOCATION("DIPSWA:1,2,3")
	PORT_DIPSETTING(    0x00, "65%" )
	PORT_DIPSETTING(    0x01, "68%" )
	PORT_DIPSETTING(    0x02, "71%" )
	PORT_DIPSETTING(    0x03, "74%" )
	PORT_DIPSETTING(    0x04, "77%" )
	PORT_DIPSETTING(    0x05, "80%" )
	PORT_DIPSETTING(    0x06, "83%" )
	PORT_DIPSETTING(    0x07, "86%" )
	PORT_DIPNAME( 0x08, 0x08, "Double Up Rate" ) PORT_DIPLOCATION("DIPSWA:4")
	PORT_DIPSETTING(    0x00, "70%" )
	PORT_DIPSETTING(    0x08, "80%" )
	PORT_DIPNAME( 0x10, 0x10, "Stop Reels With Start" ) PORT_DIPLOCATION("DIPSWA:5")
	PORT_DIPSETTING(    0x10, DEF_STR( No ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Yes ) )
	PORT_DIPNAME( 0x20, 0x20, "Poker Auto Hold Jokers" ) PORT_DIPLOCATION("DIPSWA:6") // TODO: verify
	PORT_DIPSETTING(    0x00, DEF_STR( No ) )
	PORT_DIPSETTING(    0x20, DEF_STR( Yes ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "DIPSWA:7" ) // used while counting the wins
	PORT_DIPNAME( 0x80, 0x80, "Wins Paid To" ) PORT_DIPLOCATION("DIPSWA:8")
	PORT_DIPSETTING(    0x80, "Credits" )
	PORT_DIPSETTING(    0x00, "Hopper" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x03, 0x03, "Max Bet" ) PORT_DIPLOCATION("DIPSWB:1,2")
	PORT_DIPSETTING(    0x00, "16" )
	PORT_DIPSETTING(    0x01, "32" )
	PORT_DIPSETTING(    0x02, "64" )
	PORT_DIPSETTING(    0x03, "80" )
	PORT_DIPNAME( 0x1c, 0x1c, "Limit" ) PORT_DIPLOCATION("DIPSWB:3,4,5") // shown during the game
	PORT_DIPSETTING(    0x00, "5000" )
	PORT_DIPSETTING(    0x04, "10000" )
	PORT_DIPSETTING(    0x08, "20000" )
	PORT_DIPSETTING(    0x0c, "30000" )
	PORT_DIPSETTING(    0x10, "40000" )
	PORT_DIPSETTING(    0x14, "50000" )
	PORT_DIPSETTING(    0x18, "80000" )
	PORT_DIPSETTING(    0x1c, "100000" )
	PORT_DIPNAME( 0x60, 0x60, "Hopper Payout Limit" ) PORT_DIPLOCATION("DIPSWB:6,7") // LIMIT OVER, CALL ATTENDANT
	PORT_DIPSETTING(    0x00, "300" )
	PORT_DIPSETTING(    0x20, "500" )
	PORT_DIPSETTING(    0x40, "1000" )
	PORT_DIPSETTING(    0x60, DEF_STR( None ) )
	PORT_DIPNAME( 0x80, 0x80, "Hopper Sensor" ) PORT_DIPLOCATION("DIPSWB:8") // the other uses are disabled by the byte at ROM 0x0037
	PORT_DIPSETTING(    0x00, "Active Low" )
	PORT_DIPSETTING(    0x80, "Active High" )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x07, 0x07, DEF_STR( Coin_A ) ) PORT_DIPLOCATION("DIPSWC:1,2,3")
	PORT_DIPSETTING(    0x07, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x05, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_10C ) )
	PORT_DIPSETTING(    0x03, DEF_STR( 1C_20C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 1C_25C ) )
	PORT_DIPSETTING(    0x01, "1 Coin/40 Credits" )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_50C ) )
	PORT_DIPNAME( 0x38, 0x38, DEF_STR( Coin_B ) ) PORT_DIPLOCATION("DIPSWC:4,5,6")
	PORT_DIPSETTING(    0x38, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x30, DEF_STR( 1C_10C ) )
	PORT_DIPSETTING(    0x28, DEF_STR( 1C_20C ) )
	PORT_DIPSETTING(    0x20, DEF_STR( 1C_25C ) )
	PORT_DIPSETTING(    0x18, "1 Coin/40 Credits" )
	PORT_DIPSETTING(    0x10, DEF_STR( 1C_50C ) )
	PORT_DIPSETTING(    0x08, "1 Coin/80 Credits" )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_100C ) )
	PORT_DIPNAME( 0xc0, 0xc0, "Coin C" ) PORT_DIPLOCATION("DIPSWC:7,8")
	PORT_DIPSETTING(    0xc0, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x80, DEF_STR( 1C_10C ) )
	PORT_DIPSETTING(    0x40, DEF_STR( 1C_25C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_50C ) )

	PORT_START("DSW4")
	PORT_DIPNAME( 0x0f, 0x0f, "Coin D / Hopper" ) PORT_DIPLOCATION("DIPSWD:1,2,3,4")
	PORT_DIPSETTING(    0x00, DEF_STR( 10C_1C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 5C_1C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 4C_1C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 3C_1C ) )
	PORT_DIPSETTING(    0x01, DEF_STR( 5C_2C ) )
	PORT_DIPSETTING(    0x03, DEF_STR( 4C_2C ) )
	PORT_DIPSETTING(    0x09, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x05, DEF_STR( 3C_2C ) )
	PORT_DIPSETTING(    0x0f, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 2C_3C ) )
	PORT_DIPSETTING(    0x0e, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x07, DEF_STR( 2C_5C ) )
	PORT_DIPSETTING(    0x0d, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x0c, DEF_STR( 1C_4C ) )
	PORT_DIPSETTING(    0x0b, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x0a, DEF_STR( 1C_10C ) )
	PORT_DIPNAME( 0x70, 0x70, "Coin In Credit Limit" ) PORT_DIPLOCATION("DIPSWD:5,6,7") // TODO: verify, compared with the credits in the coin routine
	PORT_DIPSETTING(    0x70, "1000" )
	PORT_DIPSETTING(    0x60, "2000" )
	PORT_DIPSETTING(    0x50, "3000" )
	PORT_DIPSETTING(    0x40, "5000" )
	PORT_DIPSETTING(    0x30, "7000" )
	PORT_DIPSETTING(    0x20, "10000" )
	PORT_DIPSETTING(    0x10, "20000" )
	PORT_DIPSETTING(    0x00, DEF_STR( None ) )
	PORT_DIPNAME( 0x80, 0x00, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("DIPSWD:8")
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("DSW5")
	PORT_DIPNAME( 0x03, 0x03, "Key Out Unit (Table A)" ) PORT_DIPLOCATION("DIPSWE:1,2")
	PORT_DIPSETTING(    0x00, "1000" )
	PORT_DIPSETTING(    0x01, "500" )
	PORT_DIPSETTING(    0x02, "100" )
	PORT_DIPSETTING(    0x03, "1" )
	PORT_DIPNAME( 0x04, 0x04, "Auto Key Out When Idle" ) PORT_DIPLOCATION("DIPSWE:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x18, 0x18, "Auto Key Out Time" ) PORT_DIPLOCATION("DIPSWE:4,5")
	PORT_DIPSETTING(    0x00, "3 Minutes" )
	PORT_DIPSETTING(    0x08, "5 Minutes" )
	PORT_DIPSETTING(    0x10, "10 Minutes" )
	PORT_DIPSETTING(    0x18, "15 Minutes" )
	PORT_DIPNAME( 0x20, 0x20, "Key Out Unit Table" ) PORT_DIPLOCATION("DIPSWE:6")
	PORT_DIPSETTING(    0x20, "A" )
	PORT_DIPSETTING(    0x00, "B" )
	PORT_DIPNAME( 0xc0, 0xc0, "Key Out Unit (Table B)" ) PORT_DIPLOCATION("DIPSWE:7,8")
	PORT_DIPSETTING(    0x00, "500" )
	PORT_DIPSETTING(    0x40, "600" )
	PORT_DIPSETTING(    0x80, "700" )
	PORT_DIPSETTING(    0xc0, "1000" )
INPUT_PORTS_END


static const gfx_layout tiles16x8_layout =
{
	16, 8,
	RGN_FRAC(1,1),
	4,
	{ STEP4(0,1) },
	{ 4, 0, 12, 8, 20, 16, 28, 24, 36, 32, 44, 40, 52, 48, 60, 56 },
	{ STEP8(0,16*4) },
	16*8*4
};

static GFXDECODE_START( gfx )
	GFXDECODE_ENTRY( "tiles", 0, tiles16x8_layout,         0, 8 )
	GFXDECODE_ENTRY( "tiles", 0, gfx_16x16x4_packed_lsb,   0, 8 )
GFXDECODE_END


void asahi_z80_state::asahi_z80(machine_config &config)
{
	Z80(config, m_maincpu, 24_MHz_XTAL / 4); // divider not verified, but CPU is rated for 6 MHz
	m_maincpu->set_addrmap(AS_PROGRAM, &asahi_z80_state::program_map);
	m_maincpu->set_addrmap(AS_IO, &asahi_z80_state::io_map);
	m_maincpu->set_vblank_int("screen", FUNC(asahi_z80_state::irq0_line_hold)); // TODO: verify source

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	MB3773(config, m_watchdog);

	screen_device &screen(SCREEN(config, "screen")); // TODO
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500));
	screen.set_size(64*16, 32*8);
	screen.set_visarea(0, 32*16-1, 0, 30*8-1); // the game never uses the last 2 text rows
	screen.set_screen_update(FUNC(asahi_z80_state::screen_update));

	GFXDECODE(config, "gfxdecode", "palette", gfx);

	PALETTE(config, "palette").set_format(palette_device::xRGB_555, 0x80);

	HOPPER(config, m_hopper, attotime::from_msec(100));

	// sound hardware
	SPEAKER(config, "mono").front_center();

	ym2149_device &ym(YM2149(config, "ym", 24_MHz_XTAL / 16)); // divider not verified
	ym.port_a_read_callback().set_ioport("IN1");
	ym.port_b_read_callback().set_ioport("IN2");
	ym.add_route(ALL_OUTPUTS, "mono", 1.00);
}


ROM_START( asset )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "ac_c.ic2", 0x00000, 0x20000, CRC(5dc819d8) SHA1(62e3ce90c4616ecdd4dfad34ed0a7bd0bb1c0829) )

	ROM_REGION( 0x80000, "tiles", 0 )
	ROM_LOAD( "as.ic11", 0x00000, 0x80000, CRC(804aaf72) SHA1(8eec7d1b8511d5b1795e607f9b4d5ba9e8cdc895) )

	ROM_REGION( 0x600, "pld", ROMREGION_ERASE00 )
	ROM_LOAD( "palce16v8q-15.ic6",  0x000, 0x117, NO_DUMP )
	ROM_LOAD( "palce16v8q-15.ic7",  0x200, 0x117, NO_DUMP )
	ROM_LOAD( "palce16v8q-15.ic21", 0x400, 0x117, NO_DUMP )
ROM_END


void asahi_z80_state::init_asset()
{
	uint8_t *rom = memregion("maincpu")->base();

	for (int i = 0; i < 0x20000; i++)
	{
		switch (i & 0x03)
		{
			case 0x00: rom[i] ^= 0xe9; break;
			case 0x01: rom[i] ^= 0x61; break;
			case 0x02: rom[i] ^= 0xad; break;
			case 0x03: rom[i] ^= 0x25; break;
		}

		if (i & 0x04)
			rom[i] ^= 0x30;

		if (i & 0x08)
			rom[i] ^= 0x02;

		if (i & 0x10)
			rom[i] ^= 0x01;

		rom[i] = bitswap<8>(rom[i], 5, 4, 7, 6, 0, 1, 2, 3);
	}
}

} // anonymous namespace


GAME( 1995, asset, 0, asahi_z80, asset, asahi_z80_state, init_asset, ROT0, "Asahi Bussan", "Asset", MACHINE_SUPPORTS_SAVE)
