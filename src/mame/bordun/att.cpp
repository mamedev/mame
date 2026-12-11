// license:BSD-3-Clause
// copyright-holders:

/*
Bordun poker games on ATT / ATT III PCBs and derived hardware


TODO:
* this is basically bordun/skylncr.cpp without reels and PPIs and with more advanced sound. Merge?
* outputs
* lianhp3: title screen says 2003TM but PCB is from 2010? Was this really released in 2003?
* dahuangf: what are ports 0x20 and 0xa0 for? 0xa0 is only written around the sound CPU handshake

BTANB:
* sound test for lianhp3 doesn't work. It's still coded to send sound commands to 0xd0, but this game
  doesn't have an audio CPU.
*/


#include "emu.h"

#include "cpu/z180/hd647180x.h"
#include "cpu/z80/z80.h"
#include "machine/gen_latch.h"
#include "machine/nvram.h"
#include "sound/okim6295.h"
#include "sound/ymopl.h"
#include "video/ramdac.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"


namespace {

class att_state : public driver_device
{
public:
	att_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_gfxdecode(*this, "gfxdecode"),
		m_videoram(*this, "videoram"),
		m_colorram(*this, "colorram")
	{ }

	void att3(machine_config &config) ATTR_COLD;

protected:
	virtual void video_start() override ATTR_COLD;

	required_device<cpu_device> m_maincpu;

	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void program_map(address_map &map) ATTR_COLD;
	void ramdac_map(address_map &map) ATTR_COLD;

private:
	required_device<gfxdecode_device> m_gfxdecode;

	required_shared_ptr<uint8_t> m_videoram;
	required_shared_ptr<uint8_t> m_colorram;

	tilemap_t *m_tilemap = nullptr;

	void videoram_w(offs_t offset, uint8_t data);
	void colorram_w(offs_t offset, uint8_t data);
	TILE_GET_INFO_MEMBER(get_tile_info);

	void att3_io_map(address_map &map) ATTR_COLD;
};

class att_audiocpu_state : public att_state
{
public:
	att_audiocpu_state(const machine_config &mconfig, device_type type, const char *tag) :
		att_state(mconfig, type, tag),
		m_soundlatch2(*this, "soundlatch2")
	{ }

	void att(machine_config &config) ATTR_COLD;
	void attz180(machine_config &config) ATTR_COLD;
	void dahuangf(machine_config &config) ATTR_COLD;

	void init_dahuangf() ATTR_COLD;

private:
	required_device<generic_latch_8_device> m_soundlatch2;

	void att_io_map(address_map &map) ATTR_COLD;
	void att_audio_program_map(address_map &map) ATTR_COLD;
	void att_z80_audio_io_map(address_map &map) ATTR_COLD;
	void att_z180_audio_io_map(address_map &map) ATTR_COLD;
	void dahuangf_program_map(address_map &map) ATTR_COLD;
	void dahuangf_io_map(address_map &map) ATTR_COLD;
};


void att_state::videoram_w(offs_t offset, uint8_t data)
{
	m_videoram[offset] = data;
	m_tilemap->mark_tile_dirty(offset);
}

void att_state::colorram_w(offs_t offset, uint8_t data)
{
	m_colorram[offset] = data;
	m_tilemap->mark_tile_dirty(offset);
}


TILE_GET_INFO_MEMBER(att_state::get_tile_info)
{
	uint16_t const code = m_videoram[tile_index] + (m_colorram[tile_index] << 8);
	int const pal = (code & 0x8000) >> 15;
	tileinfo.set(0, code, pal ^ 1, TILE_FLIPYX( 0 ));
}

uint32_t att_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(rgb_t::black(), cliprect);

	m_tilemap->draw(screen, bitmap, cliprect, 0, 0);

	return 0;
}

void att_state::video_start()
{
	m_tilemap = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(att_state::get_tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 64, 32);
}


void att_state::program_map(address_map &map)
{
	map(0x0000, 0x7fff).rom();
	map(0x8000, 0x87ff).ram().share("nvram");
	map(0x8800, 0x8fff).ram().w(FUNC(att_state::videoram_w)).share(m_videoram);
	map(0x9000, 0x97ff).ram().w(FUNC(att_state::colorram_w)).share(m_colorram);
}

void att_state::att3_io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	map(0x00, 0x00).portr("IN0");
	map(0x01, 0x01).portr("IN1");
	map(0x02, 0x02).portr("DSW3");
	map(0x03, 0x03).portr("DSW2");
	map(0x10, 0x10).portr("DSW4");
	map(0x11, 0x11).portr("IN2");
	map(0x12, 0x12).portr("DSW1");
	// map(0x20, 0x20) // TODO: coin counter / outputs?
	map(0x40, 0x40).w("ramdac", FUNC(ramdac_device::index_w));
	map(0x41, 0x41).w("ramdac", FUNC(ramdac_device::pal_w));
	map(0x42, 0x42).w("ramdac", FUNC(ramdac_device::mask_w));
	map(0x70, 0x70).nopw();  // TODO: NMI clear? NOPed for now as it spams the log
	map(0xf6, 0xf6).lw8(NAME([this] (uint8_t data) { if (data != 0x00) logerror("Oki bank: %02x\n", data); }));  // TODO: Oki bank select?
	map(0xf7, 0xf7).rw("oki", FUNC(okim6295_device::read), FUNC(okim6295_device::write));
}

void att_state::ramdac_map(address_map &map)
{
	map(0x000, 0x3ff).rw("ramdac", FUNC(ramdac_device::ramdac_pal_r), FUNC(ramdac_device::ramdac_rgb666_w));
}

void att_audiocpu_state::att_io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	map(0x00, 0x00).portr("IN0");
	map(0x01, 0x01).portr("IN1");
	map(0x02, 0x02).portr("DSW3");
	map(0x03, 0x03).portr("DSW2");
	map(0x10, 0x10).portr("DSW4");
	map(0x11, 0x11).portr("IN2");
	map(0x12, 0x12).portr("DSW1");
	// map(0x20, 0x20) // TODO: coin counter / outputs?
	map(0x40, 0x40).w("ramdac", FUNC(ramdac_device::index_w));
	map(0x41, 0x41).w("ramdac", FUNC(ramdac_device::pal_w));
	map(0x42, 0x42).w("ramdac", FUNC(ramdac_device::mask_w));
	map(0x70, 0x70).nopw();  // TODO: NMI clear? NOPed for now as it spams the log
	map(0xc0, 0xc0).r(m_soundlatch2, FUNC(generic_latch_8_device::read));
	map(0xd0, 0xd0).w("soundlatch", FUNC(generic_latch_8_device::write));
}

void att_audiocpu_state::dahuangf_program_map(address_map &map)
{
	program_map(map);

	map(0xc000, 0xffff).rom();
}

void att_audiocpu_state::dahuangf_io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	map(0x00, 0x00).portr("IN0");
	map(0x01, 0x01).portr("IN1");
	// 0x02, 0x03, 0x10 and 0x12 are read like the DIP switches of the other games, but there are no DIP switches on the PCB
	map(0x11, 0x11).portr("IN2");
	// map(0x20, 0x20) // TODO: coin counter / outputs?
	map(0x40, 0x40).w("ramdac", FUNC(ramdac_device::index_w));
	map(0x41, 0x41).w("ramdac", FUNC(ramdac_device::pal_w));
	map(0x42, 0x42).w("ramdac", FUNC(ramdac_device::mask_w));
	map(0x70, 0x70).nopw();  // TODO: NMI clear? NOPed for now as it spams the log
	map(0x80, 0x80).r(m_soundlatch2, FUNC(generic_latch_8_device::read));
	map(0x90, 0x90).w("soundlatch", FUNC(generic_latch_8_device::write));
	// map(0xa0, 0xa0) // TODO: written before and after the sound CPU handshake
}

void att_audiocpu_state::att_audio_program_map(address_map &map)
{
	map(0x0000, 0x3fff).rom();
	map(0x4000, 0x41ff).ram();
	map(0xf800, 0xffff).ram();
}

void att_audiocpu_state::att_z180_audio_io_map(address_map &map)
{
	// TODO: lots of reads / writes
	map.global_mask(0xff);

	map(0x80, 0x80).w(m_soundlatch2, FUNC(generic_latch_8_device::write));
	map(0x84, 0x84).r("soundlatch", FUNC(generic_latch_8_device::read));
	map(0x90, 0x91).w("ym2413", FUNC(ym2413_device::write));
}

void att_audiocpu_state::att_z80_audio_io_map(address_map &map)
{
	att_z180_audio_io_map(map);

	map(0x66, 0x66).lr8(NAME([this] () -> uint8_t { return m_soundlatch2->pending_r(); })); // on the HD647180X this is internal port G
}


static INPUT_PORTS_START( lianhp2 )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_DEAL )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("soundlatch2", FUNC(generic_latch_8_device::pending_r))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )

	PORT_START("IN1")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_CANCEL )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no evident effect

	// SW1 on PCB is the reset button and SW2-5 are the DIP switches
	// test mode shows SW1-4 for the DIPs
	// thus to avoid user confusion let's follow the test mode

	PORT_START("DSW1")
	PORT_DIPNAME( 0x03, 0x03, "Max Bet" ) PORT_DIPLOCATION("SW1:8,7") // hard-coded to 100?
	PORT_DIPSETTING(    0x03, "100" )
	PORT_DIPSETTING(    0x02, "100 (duplicate)" )
	PORT_DIPSETTING(    0x01, "100 (duplicate)" )
	PORT_DIPSETTING(    0x00, "100 (duplicate)" )
	PORT_DIPNAME( 0x04, 0x04, "Clear Point As" ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(    0x04, "Create Point" )
	PORT_DIPSETTING(    0x00, "Coin" )
	PORT_DIPNAME( 0x08, 0x08, "Bonus Rate" ) PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(    0x00, "32" )
	PORT_DIPSETTING(    0x08, "48" )
	PORT_DIPNAME( 0x10, 0x10, "Straight Double Up" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "Double Up" ) PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x20, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "Card Type" ) PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x40, "Poker" )
	PORT_DIPSETTING(    0x00, "Animals" )
	PORT_DIPNAME( 0x80, 0x80, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:1") // not shown in test mode
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x03, 0x03, "Begin Bonus" ) PORT_DIPLOCATION("SW2:8,7")
	PORT_DIPSETTING(    0x03, "2000" )
	PORT_DIPSETTING(    0x02, "4000" )
	PORT_DIPSETTING(    0x01, "6000" )
	PORT_DIPSETTING(    0x00, "8000" )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:6") // not shown in test mode
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:5") // not shown in test mode
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:4") // not shown in test mode
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0xe0, 0xe0, DEF_STR( Coinage ) ) PORT_DIPLOCATION("SW2:3,2,1")
	PORT_DIPSETTING(    0xe0, "1" )
	PORT_DIPSETTING(    0xc0, "5" )
	PORT_DIPSETTING(    0xa0, "10" )
	PORT_DIPSETTING(    0x80, "25" )
	PORT_DIPSETTING(    0x60, "50" )
	PORT_DIPSETTING(    0x40, "100" )
	PORT_DIPSETTING(    0x20, "250" )
	PORT_DIPSETTING(    0x00, "500" )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x03, 0x03, "Min Bet" ) PORT_DIPLOCATION("SW3:8,7")
	PORT_DIPSETTING(    0x03, "1" )
	PORT_DIPSETTING(    0x02, "2" )
	PORT_DIPSETTING(    0x01, "4" )
	PORT_DIPSETTING(    0x00, "10" )
	PORT_DIPNAME( 0x1c, 0x1c, "Double Up Rate" ) PORT_DIPLOCATION("SW3:6,5,4")
	PORT_DIPSETTING(    0x00, "86" )
	PORT_DIPSETTING(    0x04, "87" )
	PORT_DIPSETTING(    0x08, "88" )
	PORT_DIPSETTING(    0x0c, "89" )
	PORT_DIPSETTING(    0x10, "90" )
	PORT_DIPSETTING(    0x14, "91" )
	PORT_DIPSETTING(    0x18, "92" )
	PORT_DIPSETTING(    0x1c, "93" )
	PORT_DIPNAME( 0xe0, 0xe0, "Play Rate" ) PORT_DIPLOCATION("SW3:3,2,1") // hard-coded to 100?
	PORT_DIPSETTING(    0xe0, "100" )
	PORT_DIPSETTING(    0xc0, "100 (duplicate)" )
	PORT_DIPSETTING(    0xa0, "100 (duplicate)" )
	PORT_DIPSETTING(    0x80, "100 (duplicate)" )
	PORT_DIPSETTING(    0x60, "100 (duplicate)" )
	PORT_DIPSETTING(    0x40, "100 (duplicate)" )
	PORT_DIPSETTING(    0x20, "100 (duplicate)" )
	PORT_DIPSETTING(    0x00, "100 (duplicate)" )

	PORT_START("DSW4")
	PORT_DIPNAME( 0x03, 0x03, "4 K Rate" ) PORT_DIPLOCATION("SW4:8,7")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x01, "70" )
	PORT_DIPSETTING(    0x02, "80" )
	PORT_DIPSETTING(    0x03, "90" )
	PORT_DIPNAME( 0x0c, 0x0c, "S F Rate" ) PORT_DIPLOCATION("SW4:6,5")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x04, "70" )
	PORT_DIPSETTING(    0x08, "80" )
	PORT_DIPSETTING(    0x0c, "90" )
	PORT_DIPNAME( 0x30, 0x30, "R S Rate" ) PORT_DIPLOCATION("SW4:4,3")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x10, "70" )
	PORT_DIPSETTING(    0x20, "80" )
	PORT_DIPSETTING(    0x30, "90" )
	PORT_DIPNAME( 0xc0, 0xc0, "5 K Rate" ) PORT_DIPLOCATION("SW4:2,1")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x40, "70" )
	PORT_DIPSETTING(    0x80, "80" )
	PORT_DIPSETTING(    0xc0, "90" )
INPUT_PORTS_END

static INPUT_PORTS_START( dahuangf )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_DEAL )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("soundlatch2", FUNC(generic_latch_8_device::pending_r))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )

	PORT_START("IN1")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_CANCEL )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	// no DIP switches on PCB, settings are stored in NVRAM
INPUT_PORTS_END

static INPUT_PORTS_START( lianhp3 )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_DEAL )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )

	PORT_START("IN1")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_POKER_CANCEL )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(4)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER(4)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER(4)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER(4)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER(4)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER(4)
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON7 ) PORT_PLAYER(4)

	// SW1 on PCB is the reset button and SW2-5 are the DIP switches
	// test mode shows SW1-4 for the DIPs
	// thus to avoid user confusion let's follow the test mode

	PORT_START("DSW1")
	PORT_DIPNAME( 0x03, 0x03, "Max Bet" ) PORT_DIPLOCATION("SW1:8,7")
	PORT_DIPSETTING(    0x03, "100" )
	PORT_DIPSETTING(    0x02, "500" )
	PORT_DIPSETTING(    0x01, "1000" )
	PORT_DIPSETTING(    0x00, "1500" )
	PORT_DIPNAME( 0x04, 0x04, "Clear Point As" ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(    0x04, "Coin" )
	PORT_DIPSETTING(    0x00, "Create Point" )
	PORT_DIPNAME( 0x08, 0x08, "Bonus Rate" ) PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(    0x00, "32" )
	PORT_DIPSETTING(    0x08, "48" )
	PORT_DIPNAME( 0x10, 0x10, "Straight Double Up" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "Double Up" ) PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x20, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "Card Type" ) PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x40, "Poker" )
	PORT_DIPSETTING(    0x00, "Animals" )
	PORT_DIPNAME( 0x80, 0x80, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:1") // not shown in test mode
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x03, 0x03, "Begin Bonus" ) PORT_DIPLOCATION("SW2:8,7")
	PORT_DIPSETTING(    0x03, "2000" )
	PORT_DIPSETTING(    0x02, "4000" )
	PORT_DIPSETTING(    0x01, "6000" )
	PORT_DIPSETTING(    0x00, "8000" )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:6") // not shown in test mode
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:5") // not shown in test mode
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:4") // not shown in test mode
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0xe0, 0xe0, DEF_STR( Coinage ) ) PORT_DIPLOCATION("SW2:3,2,1")
	PORT_DIPSETTING(    0xe0, "10" )
	PORT_DIPSETTING(    0xc0, "50" )
	PORT_DIPSETTING(    0xa0, "100" )
	PORT_DIPSETTING(    0x80, "250" )
	PORT_DIPSETTING(    0x60, "500" )
	PORT_DIPSETTING(    0x40, "1000" )
	PORT_DIPSETTING(    0x20, "2500" )
	PORT_DIPSETTING(    0x00, "5000" )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x03, 0x03, "Min Bet" ) PORT_DIPLOCATION("SW3:8,7")
	PORT_DIPSETTING(    0x03, "10" )
	PORT_DIPSETTING(    0x02, "20" )
	PORT_DIPSETTING(    0x01, "40" )
	PORT_DIPSETTING(    0x00, "50" )
	PORT_DIPNAME( 0x1c, 0x1c, "Double Up Rate" ) PORT_DIPLOCATION("SW3:6,5,4")
	PORT_DIPSETTING(    0x00, "86" )
	PORT_DIPSETTING(    0x04, "87" )
	PORT_DIPSETTING(    0x08, "88" )
	PORT_DIPSETTING(    0x0c, "89" )
	PORT_DIPSETTING(    0x10, "90" )
	PORT_DIPSETTING(    0x14, "91" )
	PORT_DIPSETTING(    0x18, "92" )
	PORT_DIPSETTING(    0x1c, "93" )
	PORT_DIPNAME( 0xe0, 0xe0, "Play Rate" ) PORT_DIPLOCATION("SW3:3,2,1")
	PORT_DIPSETTING(    0xe0, "0" )
	PORT_DIPSETTING(    0xc0, "1" )
	PORT_DIPSETTING(    0xa0, "10" )
	PORT_DIPSETTING(    0x80, "11" )
	PORT_DIPSETTING(    0x60, "100" )
	PORT_DIPSETTING(    0x40, "101" )
	PORT_DIPSETTING(    0x20, "110" )
	PORT_DIPSETTING(    0x00, "111" )

	PORT_START("DSW4")
	PORT_DIPNAME( 0x03, 0x03, "4 K Rate" ) PORT_DIPLOCATION("SW4:8,7")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x01, "70" )
	PORT_DIPSETTING(    0x02, "80" )
	PORT_DIPSETTING(    0x03, "90" )
	PORT_DIPNAME( 0x0c, 0x0c, "S F Rate" ) PORT_DIPLOCATION("SW4:6,5")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x04, "70" )
	PORT_DIPSETTING(    0x08, "80" )
	PORT_DIPSETTING(    0x0c, "90" )
	PORT_DIPNAME( 0x30, 0x30, "R S Rate" ) PORT_DIPLOCATION("SW4:4,3")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x10, "70" )
	PORT_DIPSETTING(    0x20, "80" )
	PORT_DIPSETTING(    0x30, "90" )
	PORT_DIPNAME( 0xc0, 0xc0, "5 K Rate" ) PORT_DIPLOCATION("SW4:2,1")
	PORT_DIPSETTING(    0x00, "70 (duplicate)" )
	PORT_DIPSETTING(    0x40, "70" )
	PORT_DIPSETTING(    0x80, "80" )
	PORT_DIPSETTING(    0xc0, "90" )
INPUT_PORTS_END


static const gfx_layout layout8x8x8 =
{
	8,8,
	RGN_FRAC(1,2),
	8,
	{ STEP8(0,1) },
	{
		8*0,8*1,
		RGN_FRAC(1,2)+8*0,RGN_FRAC(1,2)+8*1,
		8*2,8*3,
		RGN_FRAC(1,2)+8*2,RGN_FRAC(1,2)+8*3
	},
	{ STEP8(0,8*4) },
	8*8*4
};


static GFXDECODE_START( gfx_att )
	GFXDECODE_ENTRY( "tiles", 0, layout8x8x8, 0, 1 )
GFXDECODE_END

static GFXDECODE_START( gfx_att3 )
	GFXDECODE_ENTRY( "tiles", 0, gfx_8x8x8_raw, 0, 1 )
GFXDECODE_END


void att_audiocpu_state::att(machine_config &config)
{
	Z80(config, m_maincpu, 12_MHz_XTAL / 4);
	m_maincpu->set_addrmap(AS_PROGRAM, &att_audiocpu_state::program_map);
	m_maincpu->set_addrmap(AS_IO, &att_audiocpu_state::att_io_map);
	m_maincpu->set_vblank_int("screen", FUNC(att_audiocpu_state::nmi_line_pulse));

	z80_device &audiocpu(Z80(config, "audiocpu", 12_MHz_XTAL / 4));
	audiocpu.set_addrmap(AS_PROGRAM, &att_audiocpu_state::att_audio_program_map);
	audiocpu.set_addrmap(AS_IO, &att_audiocpu_state::att_z80_audio_io_map);
	audiocpu.set_periodic_int(FUNC(att_audiocpu_state::irq0_line_hold), attotime::from_hz(4 * 60)); // TODO: find IRQ source

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(0));
	screen.set_size(512, 256);
	screen.set_visarea(0, 512-1, 0, 256-1);
	screen.set_screen_update(FUNC(att_audiocpu_state::screen_update));

	GFXDECODE(config, "gfxdecode", "palette", gfx_att);

	PALETTE(config, "palette").set_entries(0x100);

	ramdac_device &ramdac(RAMDAC(config, "ramdac", "palette"));
	ramdac.set_addrmap(0, &att_audiocpu_state::ramdac_map);

	GENERIC_LATCH_8(config, "soundlatch").data_pending_callback().set_inputline("audiocpu", INPUT_LINE_NMI);

	GENERIC_LATCH_8(config, m_soundlatch2);

	SPEAKER(config, "mono").front_center();

	YM2413(config, "ym2413", 3.579545_MHz_XTAL).add_route(ALL_OUTPUTS, "mono", 1.0);
}

void att_audiocpu_state::attz180(machine_config &config)
{
	att(config);

	hd647180x_device &audiocpu(HD647180X(config.replace(), "audiocpu", 12'000'000)); // TODO: model and clock not verified
	audiocpu.set_addrmap(AS_PROGRAM, &att_audiocpu_state::att_audio_program_map);
	audiocpu.set_addrmap(AS_IO, &att_audiocpu_state::att_z180_audio_io_map);
	audiocpu.in_pg_callback().set(m_soundlatch2, FUNC(generic_latch_8_device::pending_r));
}

void att_audiocpu_state::dahuangf(machine_config &config)
{
	att(config);

	m_maincpu->set_clock(12_MHz_XTAL); // absence of divider not verified, part rated for 10 MHz
	m_maincpu->set_addrmap(AS_PROGRAM, &att_audiocpu_state::dahuangf_program_map);
	m_maincpu->set_addrmap(AS_IO, &att_audiocpu_state::dahuangf_io_map);

	subdevice<cpu_device>("audiocpu")->set_clock(12_MHz_XTAL / 2); // divider not verified, part rated for 5 MHz

	GFXDECODE(config.replace(), "gfxdecode", "palette", gfx_att3);

	subdevice<ym2413_device>("ym2413")->set_clock(12_MHz_XTAL / 4); // divider not verified
}

void att_state::att3(machine_config &config)
{
	Z80(config, m_maincpu, 12_MHz_XTAL / 2);
	m_maincpu->set_addrmap(AS_PROGRAM, &att_state::program_map);
	m_maincpu->set_addrmap(AS_IO, &att_state::att3_io_map);
	m_maincpu->set_vblank_int("screen", FUNC(att_state::nmi_line_pulse));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(0));
	screen.set_size(512, 256);
	screen.set_visarea(0, 512-1, 0, 256-1);
	screen.set_screen_update(FUNC(att_state::screen_update));

	GFXDECODE(config, "gfxdecode", "palette", gfx_att3);

	PALETTE(config, "palette").set_entries(0x100);

	ramdac_device &ramdac(RAMDAC(config, "ramdac", "palette"));
	ramdac.set_addrmap(0, &att_state::ramdac_map);

	SPEAKER(config, "mono").front_center();

	OKIM6295(config, "oki", 12_MHz_XTAL / 12, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0);
}


/*
Lian Huan Pao, ATT III, 2010
Hardware Info By Guru
---------------------

ATT
  |--------------------------------|
|-| LM386 VOL   61256          Z80A|
|1  78L05                          |
|0                       GAL  GAL  |
|W  SW4       D32-06               |
|A  SW3                  UM70C171-08
|Y  SW2     3.579545MHz            |
|-| SW1                            |
  |         YM2413         D32-05  |
  | ULN2003S                       |
  |                        D32-04  |
|-|                                |
|2                         D32-03  |
|2                                 |
|W                         D32-02  |
|A      T518B                      |
|Y                            61256|
|        12MHz       EPM7128       |
|-|      D32-01               61256|
  |      BATT                      |
  |BUTTON    6116              Z80B|
  |--------------------------------|
Notes:
       Z80A - Sharp LH0080A Z80A CPU. Clock Input 3.000MHz [12/4]
       Z80B - Sharp LH0080B Z80B CPU. Clock Input 3.000MHz [12/4]
     YM2413 - Yamaha YM2413 OPLL FM Sound Chip. Clock Input 3.579545MHz
      LM386 - LM386 0.5W Audio Power Amplifier
      61256 - 32kB x8-bit SRAM
       6116 - 6116 2kB x8-bit SRAM (Battery-Backed)
      78L05 - 5V Linear Regulator (TO92)
      T518B - Mitsumi T518B Reset Chip
     BUTTON - Push Button Reset and Clear NVRAM
       D32* - ROMs
   ULN2003S - 7-Channel Darlington Transistor Array (SOIC16)
   UM70C171 - UMC UM70C171-80 Color Palette With Triple 6-Bit DAC
      SW1-4 - 8-Position DIP Switch
    EPM7128 - Altera MAX EPM7128 CPLD
       BATT - CR2032 Coin Cell
*/

ROM_START( lianhp2 )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "d32-01-.u32", 0x0000, 0x8000, CRC(7f6f1b84) SHA1(daee04a8f77580e8aad99498bbbed14d7b0cde22) )

	ROM_REGION( 0x8000, "audiocpu", 0 )
	ROM_LOAD( "d32-06-.u12", 0x0000, 0x8000, CRC(988515b1) SHA1(e833077885784c420c96903e46217a4292c9e783) ) // 1xxxxxxxxxxxxxx = 0xFF

	ROM_REGION( 0x80000, "tiles", 0 )
	ROM_LOAD16_BYTE( "d32-02-.u4", 0x00000, 0x20000, CRC(867258ad) SHA1(f4047d3c921263d0df34d4357203b3e15c8c8de2) ) // 1xxxxxxxxxxxxxxxxx = 0xFF
	ROM_IGNORE(                             0x20000 )
	ROM_LOAD16_BYTE( "d32-03-.u5", 0x00001, 0x20000, CRC(93574235) SHA1(0e82b52f4169e146d1b4386a68a1a023d31da6fd) ) // 1xxxxxxxxxxxxxxxxx = 0xFF
	ROM_IGNORE(                             0x20000 )
	ROM_LOAD16_BYTE( "d32-04-.u6", 0x40000, 0x20000, CRC(72915ae7) SHA1(8dedcb4f7c57896bf27743f96afbdcc298e06a47) ) // 1xxxxxxxxxxxxxxxxx = 0xFF
	ROM_IGNORE(                             0x20000 )
	ROM_LOAD16_BYTE( "d32-05-.u7", 0x40001, 0x20000, CRC(aab2bd04) SHA1(18dcb9a2d7338bb98b5399c30cfd6ad8ed750cce) ) // 1xxxxxxxxxxxxxxxxx = 0xFF
	ROM_IGNORE(                             0x20000 )
ROM_END

// no PCB pics, audio ROM has Z180 specific opcodes
ROM_START( lianhp2a )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "u32", 0x0000, 0x8000, CRC(a42a02bb) SHA1(9767e008dd3350b27f4507e5d62eefda4b1271f4) )

	ROM_REGION( 0x8000, "audiocpu", 0 )
	ROM_LOAD( "u30", 0x0000, 0x8000, CRC(ff0032e9) SHA1(c4247e32f7aa805d77021b4aaeebce75eb180dbb) ) // 1xxxxxxxxxxxxxx = 0xFF

	ROM_REGION( 0x80000, "tiles", 0 ) // same as lianhp2, without second empty half
	ROM_LOAD16_BYTE( "u6", 0x00000, 0x20000, CRC(1d5b6a20) SHA1(2d43e54096ca9429a8939d51753eb001c6516796) )
	ROM_LOAD16_BYTE( "u5", 0x00001, 0x20000, CRC(07d1346b) SHA1(4cfa070453b83ad415fbbd2f33446f67db714584) )
	ROM_LOAD16_BYTE( "u4", 0x40000, 0x20000, CRC(380039c1) SHA1(6f7ca19864bac9d7dee9d8ccda5c155d2f8b1829) )
	ROM_LOAD16_BYTE( "u3", 0x40001, 0x20000, CRC(4a77a22f) SHA1(4d24a92299015bc6f686fc9c0b2650c020f0971e) )

	ROM_REGION( 0x400, "plds", ROMREGION_ERASE00 )
	ROM_LOAD( "16v8.u9",  0x000, 0x117, CRC(b8447b40) SHA1(afe7b122fc3b0daedf8a4bcb80864384c50f4034) )
	ROM_LOAD( "16v8.u26", 0x200, 0x117, CRC(c3eb781b) SHA1(8b854a542d288b29b145f46e386945d69110a0e6) )
ROM_END

/*
U2616V8                                         [0xa5c] CRC(d19faeb7) SHA1(bdd84168b78f6c54c1d7a626ee2c5eb664fab646) SUM(f59a)
U916V8                                          [0xa5c] CRC(862e769d) SHA1(d77053de0ca680140d832654c6f53548d03d718d) SUM(f566)
*/

/*
Lian Huan Pao 3, Bordun, 2003?
Hardware Info By Guru
---------------------

TAIWAN ATT III
2010.12.18
030514
  |--------------------------------|
|-| UPC1241H VOL          ATT_III_1|
|1    C1815    78L05               |
|0                    6295         |
|W  86171                          |
|A                        ATT_III_2|
|Y             A1117_3.3           |
|-|                                |
  |                                |
  |                                |
  |  12MHz             |---------| |
|-|                    |         | |
|2                     |  ACTEL  | |
|2   ULN2003           |A54SX16A | |
|W JC817               |-F QFP208| |
|A JC817               |---------| |
|Y JC817                     SW2   |
|  JC817                     SW3   |
|-|JC817     Z80      24257  SW4   |
  |   SW1         6116       SW5   |
  |    BATT   ATT_III_3    T518B   |
  |--------------------------------|
Notes:
        Z80 - Toshiba TMPZ84C000AP-6 Z80B CPU. Clock Input 6.000MHz [12/2]
       6295 - Oki M6295 ADPCM Sample Player. Clock Input 1.000MHz [12/12]. Pin 7 HIGH
   UPC1241H - NEC uPC1241H 7W Audio Power Amplifier
      24257 - Winbond W24257ak-15 32kB x8-bit SRAM
       6116 - 6116 2kB x8-bit SRAM (Battery-Backed)
      78L05 - 5V Linear Regulator (TO92)
      T518B - Mitsumi T518B Reset Chip
   ATT_III* - ROMs; 3=Z80 Program, 2=Graphics, 1=Oki Samples
    ULN2003 - 7-Channel Darlington Transistor Array
      86171 - HMC HM86171-80 Color Palette With Triple 6-Bit DAC
        SW1 - Push Button Reset and Clear NVRAM
      SW2-5 - 8-Position DIP Switch
      ACTEL - Actel A54SX16A-F QFP208 FPGA
       BATT - 3.6V Nicad Barrel Battery
      C1815 - 2SC1815 General-Purpose NPN Transistor
  A1117_3.3 - 3.3V Linear Regulator for powering FPGA
      JC817 - Kento JC817 Photo-Coupler (equivalent to Sharp PC817X)
*/

ROM_START( lianhp3 )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "att-iii_3.bin", 0x0000, 0x8000, CRC(9041bfa9) SHA1(047046f8c533ed00a06e2d3cb6328a517ba1e6c2) )

	ROM_REGION( 0x80000, "tiles", 0 )
	ROM_LOAD( "att-iii_2.bin", 0x00000, 0x80000, CRC(53baa37b) SHA1(548a9d6e01d31d65bd2c35be16778cbc5a315b54) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "att-iii_1.bin", 0x00000, 0x80000, CRC(05b3974c) SHA1(70feb9c9fc8d7619838319696e10d65ef55dadfc) )
ROM_END

/*
大黄蜂 (Dà Huángfēng) (Bumblebee)

The PCB came labeled as 幸运金手指 (Xìngyùn Jīn Shǒuzhǐ) (Lucky Golden Finger), but the game shows 大黄蜂.

DS-110821-FJ

main components:
T84C00AM-10 CPU (main)
UT62L256CSC-35LL RAM (near main CPU)
W24257S-70LL RAM (near main CPU)
unmarked RAM (near main CPU)
3x 27C256-sized RAM (various manufacturers)
T84C00AM-5 CPU (sound)
UT62L256CSC-35LL RAM (near audio CPU)
2x 12 MHz XTAL
Altera MAX EPM7128SQC100-7
UM70C171-80 RAMDAC
U2413 sound chip

The main CPU program is encrypted (data bits 5 and 6 and address lines A8 and A13 swapped).
The sound CPU program is the same as lianhp2's.

The game expects some values in the battery-backed RAM that no code writes:
- 0x8690 = 0x59 (checked at 0x0180, loops forever otherwise)
- 0x8723-0x8726 = 21 F0 69 E9 (compared with ROM at 0x7b79 at 0xd2e5, loops forever otherwise; then
  it's executed: LD HL,$69F0 / JP (HL))
- 0x869c = 0x23 (checked at 0xe3b8, loops forever otherwise)
- 0x869e = 0xa6 (checked at 0xe594, loops forever otherwise)
The game also checks for the "GDX9YW" signature at 0x8080 and for valid BCD data at 0x8100-0x81ff
and clears all of 0x8000-0x87ff if the check fails, which also clears the values above.

If 0x868f isn't 0x91, after the title screen the game asks for a password: the PASS line shows a
random 6-digit challenge, the password is entered with HOLD1-3 (2 digits each) and confirmed with DEAL.
With the BCD pairs of the challenge reversed (shown 772643 -> C = 432677), the expected password is
21^n * C mod 1000000, where n is the number of DEAL presses on the password screen, including the one
confirming the password (the DEAL press that leaves the title screen also counts), shown after the
fixed 88 with the BCD pairs reversed again. E.g. shown 772643, first attempt: 441 * 432677 mod 1000000
= 810557, enter 88570581. This assumes 0x8650-0x8652 and 0x8660-0x8662 are 0, otherwise they are
subtracted from the result (see 0x6870). The correct password sets 0x868f to 0x91; the memory clear
routine at 0xea50 sets it back to 0.

The title is selected by 0x8699, which no code writes: 0 or >= 2 shows 大黄蜂, 1 should show 金手指王
(Jīn Shǒuzhǐ Wáng), but the program draws a 38x8 tiles block from tile 0x2e04, where the tile ROMs have
the 24x8 tiles 金指王 logo (the 38x8 tiles 金手指王 logo is at 0x2aea), so the title is garbled. 0x8699 also
selects other texts shown in game (see 0xe9a0).

Settings: the test button shows the current settings, DOUBLE UP from there asks for a 4-digit password
(entered with HOLD1-4, confirmed with BET). The user password is compared with 0x87b9-0x87bc, which are
initialized to FF FF 00 00, so it can't be entered. The master password 2586 (stored at 0xefcc) enters
the SW2-SW5 mode, which edits the 4 bytes replacing the DIP switches (0x8020, 0x8028, 0x8030, 0x8038):
HOLD1-4 increment them by 1 (by 0x10 when HOLD5 is held), DEAL saves and exits.

The default NVRAM is handcrafted with just these values, the signature and 0x868f = 0x91.
*/

ROM_START( dahuangf )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "w27e512-12u3", 0x00000, 0x10000, CRC(f4ddd0e8) SHA1(87a7650952d7fba7b2466bbdb7a5e2aac8f9397b) )

	ROM_REGION( 0x8000, "audiocpu", 0 ) // 0xxxxxxxxxxxxxxxxx = 0x00, then 4 copies of the program; the last 3 are identical to lianhp2's d32-06-.u12, the first one differs in 1 byte
	ROM_LOAD( "romv.bin", 0x0000, 0x8000, CRC(f529914e) SHA1(224f12479e1c2e6305e10a8ddf388329d3e7a158) )
	ROM_CONTINUE(         0x0000, 0x8000 )
	ROM_CONTINUE(         0x0000, 0x8000 )
	ROM_CONTINUE(         0x0000, 0x8000 )
	ROM_CONTINUE(         0x0000, 0x8000 )
	ROM_CONTINUE(         0x0000, 0x8000 )
	ROM_IGNORE(                   0x10000 )

	ROM_REGION( 0x100000, "tiles", 0 ) // all GFX ROM ideally should be dumped from another PCB, to be 100% sure
	ROM_LOAD32_BYTE( "romi.bin",   0x00000, 0x40000, CRC(8fb47616) SHA1(b245ae882aa7b268281d8fdf07b997a2e3966813) )
	ROM_LOAD32_BYTE( "romii.bin",  0x00001, 0x40000, CRC(4e42dd73) SHA1(69fe2dfb5edc40e0ddf83257edfe7974a95873a3) BAD_DUMP )
	ROM_LOAD32_BYTE( "romiii.bin", 0x00002, 0x40000, CRC(9c362008) SHA1(7e32e9bc607761606782442400c26fd7f0503d71) )
	ROM_LOAD32_BYTE( "romiv.bin",  0x00003, 0x40000, CRC(6fec3ac4) SHA1(b4e97d9da63d8bb756ae122df3c56c6477974e50) )

	ROM_REGION( 0x400, "plds", ROMREGION_ERASE00 )
	ROM_LOAD( "gal16v8b-15lp", 0x000, 0x117, NO_DUMP )
	ROM_LOAD( "gal16v8a-25lp", 0x200, 0x117, NO_DUMP )

	ROM_REGION( 0x800, "nvram", 0 ) // handcrafted: just the values the game expects and the signature, see notes above
	ROM_LOAD( "dahuangf_nvram.bin", 0x000, 0x800, CRC(5b7f49e9) SHA1(6612d847ad33d843bcb40b5951ffd0566dfe3612) )
ROM_END


void att_audiocpu_state::init_dahuangf()
{
	uint8_t *rom = memregion("maincpu")->base();
	std::vector<uint8_t> buffer(&rom[0], &rom[0x10000]);

	for (int i = 0; i < 0x10000; i++)
		rom[i] = bitswap<8>(buffer[bitswap<16>(i, 15, 14, 8, 12, 11, 10, 9, 13, 7, 6, 5, 4, 3, 2, 1, 0)], 7, 5, 6, 4, 3, 2, 1, 0);
}

} // anonymous namespace


GAME( 200?, lianhp2,  0,       att,      lianhp2,  att_audiocpu_state, empty_init,    ROT0, "Bordun",    "Lian Huan Pao - ATT II (Z80 audio CPU)",  MACHINE_IMPERFECT_SOUND | MACHINE_SUPPORTS_SAVE ) // audio IRQ timing
GAME( 200?, lianhp2a, lianhp2, attz180,  lianhp2,  att_audiocpu_state, empty_init,    ROT0, "Bordun",    "Lian Huan Pao - ATT II (Z180 audio CPU)", MACHINE_IMPERFECT_SOUND | MACHINE_SUPPORTS_SAVE ) // audio IRQ timing
GAME( 2003, lianhp3,  0,       att3,     lianhp3,  att_state,          empty_init,    ROT0, "Bordun",    "Lian Huan Pao - ATT III",                 MACHINE_SUPPORTS_SAVE )
GAME( 200?, dahuangf, 0,       dahuangf, dahuangf, att_audiocpu_state, init_dahuangf, ROT0, "<unknown>", "Da Huangfeng",                            MACHINE_IMPERFECT_SOUND | MACHINE_SUPPORTS_SAVE ) // audio IRQ timing
