// license:GPL-2.0+
// copyright-holders: Jarek Burczynski, R. Belmont

/****************************************************************************

    Metal Soldier Isaac II  (c) Taito 1985

    driver by Jarek Burczynski
    revised MCU simulation and cocktail support by R. Belmont

    TODO:
    - verify the angle thresholds of MCU commands 4 and 7 (or just dump the MCU)
    - sprites are probably banked differently (no way to be sure until MCU dump is available)
    - TA7630 emulation needs filter support (characteristics depend on the frequency)
    - TA7630 volume table is hand tuned to match the sample, but still slightly off.

****************************************************************************/

#include "emu.h"

#include "taito68705.h"

#include "cpu/z80/z80.h"
#include "cpu/m6805/m6805.h"
#include "machine/gen_latch.h"
#include "sound/ay8910.h"
#include "sound/msm5232.h"
#include "sound/ta7630.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"

#include "multibyte.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <utility>


// configurable logging
#define LOG_BG2CTRL     (1U << 1)
#define LOG_UNKWRITE    (1U << 2)
#define LOG_MCU         (1U << 3)
#define LOG_SOUND       (1U << 4)

//#define VERBOSE (LOG_GENERAL | LOG_BG2CTRL | LOG_UNKWRITE | LOGMCU | LOGSOUND)

#include "logmacro.h"

#define LOGBG2CTRL(...)     LOGMASKED(LOG_BG2CTRL,     __VA_ARGS__)
#define LOGUNKWRITE(...)    LOGMASKED(LOG_UNKWRITE,    __VA_ARGS__)
#define LOGMCU(...)         LOGMASKED(LOG_MCU,         __VA_ARGS__)
#define LOGSOUND(...)       LOGMASKED(LOG_SOUND,       __VA_ARGS__)


namespace {

// Disabled because the MCU dump is currently unavailable. -AS
//#define USE_MCU

class msisaac_state : public driver_device
{
public:
	msisaac_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_spriteram(*this, "spriteram"),
		m_videoram(*this, "videoram%u", 1U),
		m_mainrom(*this, "maincpu"),
		m_audiocpu(*this, "audiocpu"),
		m_maincpu(*this, "maincpu"),
		m_bmcu(*this, "bmcu"),
		m_msm(*this, "msm"),
		m_ta7630(*this, "ta7630"),
		m_gfxdecode(*this, "gfxdecode"),
		m_palette(*this, "palette"),
		m_soundlatch(*this, "soundlatch")
	{ }

	void msisaac(machine_config &config);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

private:
	// memory pointers
	required_shared_ptr<uint8_t> m_spriteram;
	required_shared_ptr_array<uint8_t, 3> m_videoram;
	required_region_ptr<uint8_t> m_mainrom;

	// video-related
	tilemap_t *m_bg_tilemap[2]{};
	tilemap_t *m_fg_tilemap = nullptr;
	uint8_t m_bg2_textbank = 0;

	// sound-related
	uint8_t m_sound_nmi_enable = 0;
	uint8_t m_pending_nmi = 0;

	// fake MCU
#ifndef USE_MCU
	uint8_t m_mcu_ram[0x80]{};
	uint8_t m_mcu_addr = 0;
	uint8_t m_mcu_result = 0;
	uint8_t m_direction = 0;
#endif

	uint8_t m_snd_ctrl[2]{};

	// devices
	required_device<cpu_device> m_audiocpu;
	required_device<cpu_device> m_maincpu;
	optional_device<taito68705_mcu_device> m_bmcu;
	required_device<msm5232_device> m_msm;
	required_device<ta7630_device> m_ta7630;
	required_device<gfxdecode_device> m_gfxdecode;
	required_device<palette_device> m_palette;
	required_device<generic_latch_8_device> m_soundlatch;

	void sound_command_w(uint8_t data);
	void nmi_disable_w(uint8_t data);
	void nmi_enable_w(uint8_t data);
	void unknown_w(uint8_t data);
	uint8_t mcu_r(offs_t offset);
	uint8_t mcu_status_r(offs_t offset);
	void mcu_w(offs_t offset, uint8_t data);
#ifndef USE_MCU
	uint8_t mcu_command(uint8_t cmd);
	void mcu_knapsack_decode();
#endif
	void fg_scrolly_w(uint8_t data);
	void fg_scrollx_w(uint8_t data);
	void bg2_scrollx_w(uint8_t data);
	template <uint8_t Which> void bg_scrolly_w(uint8_t data);
	void bg_scrollx_w(uint8_t data);
	void bg2_textbank_w(uint8_t data);
	void gfxctrl_w(uint8_t data);
	template <uint8_t Which> void bg_videoram_w(offs_t offset, uint8_t data);
	void fg_videoram_w(offs_t offset, uint8_t data);
	void sound_control_0_w(uint8_t data);
	void sound_control_1_w(uint8_t data);
	TILE_GET_INFO_MEMBER(get_fg_tile_info);
	TILE_GET_INFO_MEMBER(get_bg_tile_info);
	TILE_GET_INFO_MEMBER(get_bg2_tile_info);
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
	TIMER_CALLBACK_MEMBER(nmi_callback);
	void draw_sprites(bitmap_ind16 &bitmap, const rectangle &cliprect);
	void main_map(address_map &map) ATTR_COLD;
	void sound_map(address_map &map) ATTR_COLD;
};


/***************************************************************************

  Callbacks for the TileMap code

***************************************************************************/

TILE_GET_INFO_MEMBER(msisaac_state::get_fg_tile_info)
{
	int const tile_number = m_videoram[0][tile_index];
	tileinfo.set(0,
			tile_number,
			0x10,
			0);
}

TILE_GET_INFO_MEMBER(msisaac_state::get_bg_tile_info)
{
	int const tile_number = m_videoram[1][tile_index];
	tileinfo.set(1,
			0x100 + tile_number,
			0x30,
			0);
}

TILE_GET_INFO_MEMBER(msisaac_state::get_bg2_tile_info)
{
	int const tile_number = m_videoram[2][tile_index];

	// graphics 0 or 1
	int const gfx_b = (m_bg2_textbank >> 3) & 1;

	tileinfo.set(gfx_b,
			tile_number,
			0x20,
			0);
}

/***************************************************************************

  Start the video hardware emulation.

***************************************************************************/

void msisaac_state::video_start()
{
	m_bg_tilemap[0] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(msisaac_state::get_bg_tile_info)),  TILEMAP_SCAN_ROWS, 8, 8, 32, 32);
	m_bg_tilemap[1] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(msisaac_state::get_bg2_tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 32, 32);
	m_fg_tilemap    = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(msisaac_state::get_fg_tile_info)),  TILEMAP_SCAN_ROWS, 8, 8, 32, 32);

	m_bg_tilemap[1]->set_transparent_pen(0);
	m_fg_tilemap->set_transparent_pen(0);

	// Offsets from the game: home scroll values (fg -9, bg2 -11), bg2 = bg + 2 when
	// scrolled together.  And shifts of 24, 32 and 28 pixels when flipped.
	m_fg_tilemap->set_scrolldx(-9, 15);
	m_bg_tilemap[0]->set_scrolldx(-13, 19);
	m_bg_tilemap[1]->set_scrolldx(-11, 17);
}


/***************************************************************************

  Memory handlers

***************************************************************************/

void msisaac_state::fg_scrolly_w(uint8_t data)
{
	m_fg_tilemap->set_scrolly(0, data);
}

void msisaac_state::fg_scrollx_w(uint8_t data)
{
	m_fg_tilemap->set_scrollx(0, data);
}

template <uint8_t Which>
void msisaac_state::bg_scrolly_w(uint8_t data)
{
	m_bg_tilemap[Which]->set_scrolly(0, data);
}

void msisaac_state::bg_scrollx_w(uint8_t data)
{
	m_bg_tilemap[0]->set_scrollx(0, data);
}

void msisaac_state::bg2_scrollx_w(uint8_t data)
{
	m_bg_tilemap[1]->set_scrollx(0, data);
}


void msisaac_state::bg2_textbank_w(uint8_t data)
{
	if (m_bg2_textbank != data)
	{
		m_bg2_textbank = data;
		m_bg_tilemap[1]->mark_all_dirty();

		//check if we are correct on this one
		if ((data != 8) && (data != 0))
		{
			LOGBG2CTRL("bg2 control = %2x\n", data);
		}
	}
}

void msisaac_state::gfxctrl_w(uint8_t data)
{
	// both bits are cleared to flip, like Buggy Challenge
	flip_screen_x_set(BIT(~data, 1));
	flip_screen_y_set(BIT(~data, 0));
}

template <uint8_t Which>
void msisaac_state::bg_videoram_w(offs_t offset, uint8_t data)
{
	m_videoram[Which + 1][offset] = data;
	m_bg_tilemap[Which]->mark_tile_dirty(offset);
}

void msisaac_state::fg_videoram_w(offs_t offset, uint8_t data)
{
	m_videoram[0][offset] = data;
	m_fg_tilemap->mark_tile_dirty(offset);
}


/***************************************************************************

  Display refresh

***************************************************************************/
void msisaac_state::draw_sprites(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	const uint8_t *source = m_spriteram + 32 * 4 - 4;
	const uint8_t *finish = m_spriteram; // ?

	while (source >= finish)
	{
		int sx = source[0];
		int sy = 240 - source[1] - 1;
		int const attributes = source[2];
		int const sprite_number = source[3];

		int const color = (attributes >> 4) & 0xf;
		bool flipx = BIT(attributes, 0);
		bool flipy = BIT(attributes, 1);

		if (flip_screen_x())
		{
			sx = 243 - sx;
			flipx = !flipx;
		}
		if (flip_screen_y())
		{
			sy = 238 - sy;
			flipy = !flipy;
		}

		gfx_element *gfx = m_gfxdecode->gfx(2);

		if (attributes & 4)
		{
			//color = machine().rand() & 15;
			gfx = m_gfxdecode->gfx(3);
		}

		if (attributes & 8) // double size sprite
		{
			int const top = flip_screen_y() ? sy : (sy - 16);
			gfx->transpen(bitmap, cliprect,
				sprite_number + (flipy ? 0 : 1), color,
				flipx, flipy,
				sx, top, 0);
			gfx->transpen(bitmap, cliprect,
				sprite_number + (flipy ? 1 : 0), color,
				flipx, flipy,
				sx, top + 16, 0);
		}
		else
		{
			gfx->transpen(bitmap, cliprect,
				sprite_number,
				color,
				flipx, flipy,
				sx, sy, 0);
		}
		source -= 4;
	}
}

uint32_t msisaac_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	m_bg_tilemap[0]->draw(screen, bitmap, cliprect, 0, 0);
	m_bg_tilemap[1]->draw(screen, bitmap, cliprect, 0, 0);
	draw_sprites(bitmap, cliprect);
	m_fg_tilemap->draw(screen, bitmap, cliprect, 0, 0);
	return 0;
}


TIMER_CALLBACK_MEMBER(msisaac_state::nmi_callback)
{
	if (m_sound_nmi_enable)
		m_audiocpu->pulse_input_line(INPUT_LINE_NMI, attotime::zero);
	else
		m_pending_nmi = 1;
}

void msisaac_state::sound_command_w(uint8_t data)
{
	m_soundlatch->write(data);
	machine().scheduler().synchronize(timer_expired_delegate(FUNC(msisaac_state::nmi_callback),this), data);
}

void msisaac_state::nmi_disable_w(uint8_t data)
{
	m_sound_nmi_enable = 0;
}

void msisaac_state::nmi_enable_w(uint8_t data)
{
	m_sound_nmi_enable = 1;
	if (m_pending_nmi)
	{
		m_audiocpu->pulse_input_line(INPUT_LINE_NMI, attotime::zero);
		m_pending_nmi = 0;
	}
}

#if 0
void msisaac_state::coin_counter_w(offs_t offset, uint8_t data)
{
	machine().bookkeeping().coin_counter_w(offset,data);
}
#endif

void msisaac_state::unknown_w(uint8_t data)
{
	if (data != 0x08)
		LOGUNKWRITE("CPU #0 write to 0xf0a3 data = %2x", data);
}





/* If good MCU dump will be available, it should be fully working game */
/* To test the game without the MCU simply comment out #define USE_MCU */

/*
    MCU protocol as seen from the Z80:
    - 0x80 | n, then a data byte: store the byte in MCU variable n
    - 0x00-0x7f: run a command and latch one result byte

    Variables 0x30-0x34 are command inputs. At the start of every stage and
    life the game writes a knapsack sum of its stage, current player and
    two-player flag (E1CC-E1CE) to 0x40-0x47, command 0x0e decodes it, and
    the game reads the bits back from 0x40-0x42.
*/

#ifndef USE_MCU
// eight-way heading in the game's own coding: 0 is up (+dx), 2 is right (-dy), going clockwise
uint8_t mcu_heading(int dx, int dy)
{
	int const ax = std::abs(dx);
	int const ay = std::abs(dy);

	// tan(22.5 degrees) is about 5/12
	if (ay * 12 <= ax * 5)
		return (dx >= 0) ? 0 : 4;
	if (ax * 12 <= ay * 5)
		return (dy < 0) ? 2 : 6;
	if (dx > 0)
		return (dy < 0) ? 1 : 7;
	return (dy < 0) ? 3 : 5;
}

uint8_t msisaac_state::mcu_command(uint8_t cmd)
{
	switch (cmd)
	{
		// start-up check
		case 0x5f:
			return 0xca;

		// two-player flag for a one-player start, also clears the PLAYER-1/2 banner
		case 0x01:
			return 0;

		// player heading from the joystick bits in 0x30 (left, right, down, up, active low)
		case 0x02:
		{
			static constexpr int8_t table[16] = { -1, 2, 6, -1, 0, 1, 7, 0, 4, 3, 5, 4, -1, 2, 6, -1 };

			int8_t const dir = table[m_mcu_ram[0x30] & 0x0f];
			if (dir >= 0)
				m_direction = dir;
			return m_direction;
		}

		// heading of the push the player gets from a moving object, 0x34 = 9 * (dx + 4) + (dy + 4)
		case 0x04:
			return mcu_heading(m_mcu_ram[0x34] / 9 - 4, m_mcu_ram[0x34] % 9 - 4);

		// maze enemy turning a corner: diagonal between the old heading (0x30, mask) and the new one (0x31, index)
		case 0x05:
		{
			uint8_t const dirs = m_mcu_ram[0x30] | (1 << (~m_mcu_ram[0x31] & 3));
			if (BIT(dirs, 0))
				return BIT(dirs, 2) ? 3 : 2;
			else
				return BIT(dirs, 2) ? 0 : 1;
		}

		// 15 degree sector for 0x33 = 32 * dx / dy, from 0 (along dx) to 6 (along dy)
		case 0x07:
		{
			static constexpr uint8_t bounds[6] = { 244, 78, 42, 25, 14, 5 };

			uint8_t sector = 0;
			while ((sector < 6) && (m_mcu_ram[0x33] < bounds[sector]))
				sector++;
			return sector;
		}

		// results not used by the game
		case 0x09:
		case 0x0a:
			return 0;

		case 0x0e:
			mcu_knapsack_decode();
			return 0;

		case 0x40:
		case 0x41:
		case 0x42:
			return m_mcu_ram[cmd];

		default:
			logerror("%s: unknown MCU command %02x\n", machine().describe_context(), cmd);
			return 0;
	}
}

void msisaac_state::mcu_knapsack_decode()
{
	// the game's own table of weights at 0x1def, one per bit
	uint64_t weights[20];
	for (int i = 0; i < 20; i++)
		weights[i] = get_u64le(&m_mainrom[0x1def + (i * 8)]);

	uint64_t sum = 0;
	for (int i = 7; i >= 0; i--)
		sum = (sum << 8) | m_mcu_ram[0x40 + i];

	// meet in the middle: every sum of the low ten weights, then look up what each high-half sum leaves
	std::pair<uint64_t, uint16_t> low[1 << 10];
	for (int m = 0; m < (1 << 10); m++)
	{
		uint64_t s = 0;
		for (int i = 0; i < 10; i++)
		{
			if (BIT(m, i))
				s += weights[i];
		}
		low[m] = std::make_pair(s, uint16_t(m));
	}
	std::ranges::sort(low);

	uint32_t mask = 0;
	for (int h = 0; h < (1 << 10); h++)
	{
		uint64_t s = 0;
		for (int i = 0; i < 10; i++)
		{
			if (BIT(h, i))
				s += weights[10 + i];
		}
		auto const found = std::ranges::lower_bound(low, std::make_pair(sum - s, uint16_t(0)));
		if ((found != std::end(low)) && (found->first == sum - s))
		{
			mask = (h << 10) | found->second;
			break;
		}
	}
	if (!mask && sum)
		logerror("%s: no knapsack solution for %016x\n", machine().describe_context(), sum);

	m_mcu_ram[0x40] = mask & 0xff;
	m_mcu_ram[0x41] = (mask >> 8) & 0xff;
	m_mcu_ram[0x42] = (mask >> 16) & 0x0f;
}
#endif

uint8_t msisaac_state::mcu_r(offs_t offset)
{
#ifdef USE_MCU
	return m_bmcu->buggychl_mcu_r(offset);
#else
	return m_mcu_result;
#endif
}

uint8_t msisaac_state::mcu_status_r(offs_t offset)
{
#ifdef USE_MCU
	return m_bmcu->buggychl_mcu_status_r(offset);
#else
	return 3;   // MCU ready / CPU data ready
#endif
}

void msisaac_state::mcu_w(offs_t offset, uint8_t data)
{
#ifdef USE_MCU
	m_bmcu->buggychl_mcu_w(offset,data);
#else
	if (BIT(m_mcu_addr, 7))
	{
		m_mcu_ram[m_mcu_addr & 0x7f] = data;
		m_mcu_addr = 0;
	}
	else if (BIT(data, 7))
	{
		m_mcu_addr = data;
	}
	else
	{
		m_mcu_result = mcu_command(data);
	}
#endif
}

void msisaac_state::main_map(address_map &map)
{
	map(0x0000, 0xdfff).rom();
	map(0xe000, 0xe7ff).ram();
	map(0xe800, 0xefff).ram().w(m_palette, FUNC(palette_device::write8)).share("palette");
	map(0xf000, 0xf000).w(FUNC(msisaac_state::bg2_textbank_w));
	map(0xf001, 0xf001).nopw();                    // ???
	map(0xf002, 0xf002).w(FUNC(msisaac_state::gfxctrl_w));

	map(0xf060, 0xf060).w(FUNC(msisaac_state::sound_command_w));
	map(0xf061, 0xf061).nopw(); //sound_reset ????

	map(0xf0a3, 0xf0a3).w(FUNC(msisaac_state::unknown_w));         // ???? written in interrupt routine

	map(0xf0c0, 0xf0c0).w(FUNC(msisaac_state::fg_scrollx_w));
	map(0xf0c1, 0xf0c1).w(FUNC(msisaac_state::fg_scrolly_w));
	map(0xf0c2, 0xf0c2).w(FUNC(msisaac_state::bg2_scrollx_w));
	map(0xf0c3, 0xf0c3).w(FUNC(msisaac_state::bg_scrolly_w<1>));
	map(0xf0c4, 0xf0c4).w(FUNC(msisaac_state::bg_scrollx_w));
	map(0xf0c5, 0xf0c5).w(FUNC(msisaac_state::bg_scrolly_w<0>));

	map(0xf0e0, 0xf0e0).rw(FUNC(msisaac_state::mcu_r), FUNC(msisaac_state::mcu_w));
	map(0xf0e1, 0xf0e1).r(FUNC(msisaac_state::mcu_status_r));

	map(0xf080, 0xf080).portr("DSW1");
	map(0xf081, 0xf081).portr("DSW2");
	map(0xf082, 0xf082).portr("DSW3");
	map(0xf083, 0xf083).portr("IN0");
	map(0xf084, 0xf084).portr("IN1");
	map(0xf086, 0xf086).portr("IN2");

	map(0xf100, 0xf17f).ram().share("spriteram");
	map(0xf400, 0xf7ff).ram().w(FUNC(msisaac_state::fg_videoram_w)).share(m_videoram[0]);
	map(0xf800, 0xfbff).ram().w(FUNC(msisaac_state::bg_videoram_w<1>)).share(m_videoram[2]);
	map(0xfc00, 0xffff).ram().w(FUNC(msisaac_state::bg_videoram_w<0>)).share(m_videoram[1]);
//  map(0xf801, 0xf801).w(FUNC(msisaac_state::bgcolor_w));
//  map(0xfc03, 0xfc04).w(FUNC(msisaac_state::coin_counter_w));
}

void msisaac_state::sound_control_0_w(uint8_t data)
{
	m_snd_ctrl[0] = data;
	LOGSOUND("SND0 0 = %2x 1 = %2x", m_snd_ctrl[0], m_snd_ctrl[1]);

	for (int i = 0; i < 4; i++)
	{
		// group1
		m_ta7630->set_channel_volume(m_msm, i, m_snd_ctrl[0] & 0xf);
		// group2
		m_ta7630->set_channel_volume(m_msm, i + 4, m_snd_ctrl[0] >> 4);
	}
//  m_msm->set_output_gain(0, m_vol_ctrl[m_snd_ctrl[0] & 15] / 100.0);    // group1 from msm5232
//  m_msm->set_output_gain(1, m_vol_ctrl[m_snd_ctrl[0] & 15] / 100.0);    // group1 from msm5232
//  m_msm->set_output_gain(2, m_vol_ctrl[m_snd_ctrl[0] & 15] / 100.0);    // group1 from msm5232
//  m_msm->set_output_gain(3, m_vol_ctrl[m_snd_ctrl[0] & 15] / 100.0);    // group1 from msm5232
//  m_msm->set_output_gain(4, m_vol_ctrl[(m_snd_ctrl[0] >> 4) & 15] / 100.0); // group2 from msm5232
//  m_msm->set_output_gain(5, m_vol_ctrl[(m_snd_ctrl[0] >> 4) & 15] / 100.0); // group2 from msm5232
//  m_msm->set_output_gain(6, m_vol_ctrl[(m_snd_ctrl[0] >> 4) & 15] / 100.0); // group2 from msm5232
//  m_msm->set_output_gain(7, m_vol_ctrl[(m_snd_ctrl[0] >> 4) & 15] / 100.0); // group2 from msm5232
}
void msisaac_state::sound_control_1_w(uint8_t data)
{
	m_snd_ctrl[1] = data;
	LOGSOUND("SND1 0 = %2x 1 = %2x", m_snd_ctrl[0], m_snd_ctrl[1]);
}

void msisaac_state::sound_map(address_map &map)
{
	map(0x0000, 0x3fff).rom();
	map(0x4000, 0x47ff).ram();
	map(0x8000, 0x8001).w("ay1", FUNC(ay8910_device::address_data_w));
	map(0x8002, 0x8003).w("ay2", FUNC(ay8910_device::address_data_w));
	map(0x8010, 0x801d).w(m_msm, FUNC(msm5232_device::write));
	map(0x8020, 0x8020).w(FUNC(msisaac_state::sound_control_0_w));
	map(0x8030, 0x8030).w(FUNC(msisaac_state::sound_control_1_w));
	map(0xc000, 0xc000).r(m_soundlatch, FUNC(generic_latch_8_device::read));
	map(0xc001, 0xc001).w(FUNC(msisaac_state::nmi_enable_w));
	map(0xc002, 0xc002).w(FUNC(msisaac_state::nmi_disable_w));
	map(0xc003, 0xc003).nopw(); // ???, this is NOT mixer_enable
	map(0xe000, 0xffff).nopr(); // space for diagnostic ROM (not dumped, not reachable)
}

static INPUT_PORTS_START( msisaac )
	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x00, "DSW1 Unknown 0" )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x00, "DSW1 Unknown 1" )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x02, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Free_Play ) )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x18, 0x10, DEF_STR( Lives ) )
	PORT_DIPSETTING(    0x00, "1" )
	PORT_DIPSETTING(    0x08, "2" )
	PORT_DIPSETTING(    0x10, "3" )
	PORT_DIPSETTING(    0x18, "4" )
	PORT_DIPNAME( 0x20, 0x00, "DSW1 Unknown 5" )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x20, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x00, DEF_STR( Flip_Screen ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x40, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x00, DEF_STR( Cabinet ) )   // cocktail reads player 2 from IN2
	PORT_DIPSETTING(    0x00, DEF_STR( Upright ) )
	PORT_DIPSETTING(    0x80, DEF_STR( Cocktail ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0f, 0x00, DEF_STR( Coin_A ) )
	PORT_DIPSETTING(    0x0f, DEF_STR( 9C_1C ) )
	PORT_DIPSETTING(    0x0e, DEF_STR( 8C_1C ) )
	PORT_DIPSETTING(    0x0d, DEF_STR( 7C_1C ) )
	PORT_DIPSETTING(    0x0c, DEF_STR( 6C_1C ) )
	PORT_DIPSETTING(    0x0b, DEF_STR( 5C_1C ) )
	PORT_DIPSETTING(    0x0a, DEF_STR( 4C_1C ) )
	PORT_DIPSETTING(    0x09, DEF_STR( 3C_1C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x01, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x03, DEF_STR( 1C_4C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x05, DEF_STR( 1C_6C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 1C_7C ) )
	PORT_DIPSETTING(    0x07, DEF_STR( 1C_8C ) )
	PORT_DIPNAME( 0xf0, 0x00, DEF_STR( Coin_B ) )
	PORT_DIPSETTING(    0xf0, DEF_STR( 9C_1C ) )
	PORT_DIPSETTING(    0xe0, DEF_STR( 8C_1C ) )
	PORT_DIPSETTING(    0xd0, DEF_STR( 7C_1C ) )
	PORT_DIPSETTING(    0xc0, DEF_STR( 6C_1C ) )
	PORT_DIPSETTING(    0xb0, DEF_STR( 5C_1C ) )
	PORT_DIPSETTING(    0xa0, DEF_STR( 4C_1C ) )
	PORT_DIPSETTING(    0x90, DEF_STR( 3C_1C ) )
	PORT_DIPSETTING(    0x80, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x10, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x20, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x30, DEF_STR( 1C_4C ) )
	PORT_DIPSETTING(    0x40, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x50, DEF_STR( 1C_6C ) )
	PORT_DIPSETTING(    0x60, DEF_STR( 1C_7C ) )
	PORT_DIPSETTING(    0x70, DEF_STR( 1C_8C ) )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x01, 0x00, DEF_STR( Demo_Sounds ) )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x00, "DSW3 Unknown 1" )
	PORT_DIPSETTING(    0x00, "00" )
	PORT_DIPSETTING(    0x02, "02" )
	PORT_DIPNAME( 0x04, 0x04, "Invulnerability (Cheat)")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x00, "DSW3 Unknown 3" )
	PORT_DIPSETTING(    0x00, "00" )
	PORT_DIPSETTING(    0x08, "08" )
	PORT_DIPNAME( 0x30, 0x00, "Copyright Notice" )
	PORT_DIPSETTING(    0x00, "(C) 1985 Taito Corporation" )
	PORT_DIPSETTING(    0x10, "(C) Taito Corporation" )
	PORT_DIPSETTING(    0x20, "(C) Taito Corp. MCMLXXXV" )
	PORT_DIPSETTING(    0x30, "(C) Taito Corporation" )
	PORT_DIPNAME( 0x40, 0x00, "Coinage Display" )
	PORT_DIPSETTING(    0x40, "Insert Coin" )
	PORT_DIPSETTING(    0x00, "Coins/Credits" )
	PORT_DIPNAME( 0x80, 0x80, DEF_STR( Coinage) )
	PORT_DIPSETTING(    0x80, "A and B" )
	PORT_DIPSETTING(    0x00, "A only" )

	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_START1 )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_START2 )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN )   //??
	PORT_BIT( 0x08, IP_ACTIVE_LOW,  IPT_TILT )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_COIN1 )
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_COIN2 )
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNKNOWN )   //??
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_UNKNOWN )   //??

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_8WAY
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_8WAY
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_COCKTAIL
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_COCKTAIL
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_8WAY PORT_COCKTAIL
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_8WAY PORT_COCKTAIL
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_8WAY PORT_COCKTAIL
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_8WAY PORT_COCKTAIL
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

INPUT_PORTS_END


static const gfx_layout char_layout =
{
	8,8,
	0x400,
	4,
	{ 0*0x2000*8, 1*0x2000*8, 2*0x2000*8, 3*0x2000*8 },
	{ 7,6,5,4,3,2,1,0 },
	{ 0*8,1*8,2*8,3*8,4*8,5*8,6*8,7*8 },
	8*8
};

static const gfx_layout tile_layout =
{
	16,16,
	0x100,
	4,
	{ 0*0x2000*8, 1*0x2000*8, 2*0x2000*8, 3*0x2000*8 },
	{ 7,6,5,4,3,2,1,0,  64+7,64+6,64+5,64+4,64+3,64+2,64+1,64+0 },
	{ 0*8,1*8,2*8,3*8,4*8,5*8,6*8,7*8, 16*8, 17*8, 18*8, 19*8, 20*8, 21*8, 22*8, 23*8 },
	32*8
};

static GFXDECODE_START( gfx_msisaac )
	GFXDECODE_ENTRY( "gfx1", 0, char_layout, 0, 64 )
	GFXDECODE_ENTRY( "gfx2", 0, char_layout, 0, 64 )
	GFXDECODE_ENTRY( "gfx1", 0, tile_layout, 0, 64 )
	GFXDECODE_ENTRY( "gfx2", 0, tile_layout, 0, 64 )
GFXDECODE_END


/*******************************************************************************/

void msisaac_state::machine_start()
{
	// video
	save_item(NAME(m_bg2_textbank));
	// sound
	save_item(NAME(m_sound_nmi_enable));
	save_item(NAME(m_pending_nmi));
	save_item(NAME(m_snd_ctrl));

#ifndef USE_MCU
	save_item(NAME(m_mcu_ram));
	save_item(NAME(m_mcu_addr));
	save_item(NAME(m_mcu_result));
	save_item(NAME(m_direction));
#endif
}

void msisaac_state::machine_reset()
{
	// video
	m_bg2_textbank = 0;
	// sound
	m_sound_nmi_enable = 0;
	m_pending_nmi = 0;
	m_snd_ctrl[0] = 0;
	m_snd_ctrl[1] = 0;

#ifdef USE_MCU
	m_mcu->set_input_line(0, CLEAR_LINE);
#else
	std::ranges::fill(m_mcu_ram, 0);
	m_mcu_addr = 0;
	m_mcu_result = 0;
	m_direction = 0;
#endif
}

void msisaac_state::msisaac(machine_config &config)
{
	// basic machine hardware
	Z80(config, m_maincpu, 4'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &msisaac_state::main_map);
	m_maincpu->set_vblank_int("screen", FUNC(msisaac_state::irq0_line_hold));

	Z80(config, m_audiocpu, 4'000'000);
	m_audiocpu->set_addrmap(AS_PROGRAM, &msisaac_state::sound_map);
	m_audiocpu->set_vblank_int("screen", FUNC(msisaac_state::irq0_line_hold));    // source of IRQs is unknown

#ifdef USE_MCU
	M68705(config, "mcu", 8'000'000 / 2).set_addrmap(AS_PROGRAM, &msisaac_state::buggychl_mcu_map);  // 4 MHz
	BUGGYCHL_MCU(config, m_bmcu, 0);
#endif

	// video hardware
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500)); // not accurate
	screen.set_size(32*8, 32*8);
	screen.set_visarea(0, 32*8-1, 1*8, 31*8-1);
	screen.set_screen_update(FUNC(msisaac_state::screen_update));
	screen.set_palette(m_palette);

	GFXDECODE(config, m_gfxdecode, m_palette, gfx_msisaac);
	PALETTE(config, m_palette).set_format(palette_device::xRGB_444, 1024);

	// sound hardware
	SPEAKER(config, "mono").front_center();

	GENERIC_LATCH_8(config, m_soundlatch);
	TA7630(config, m_ta7630);

	AY8910(config, "ay1", 2'000'000).add_route(ALL_OUTPUTS, "mono", 0.15);
	// port A/B likely to be TA7630 filters

	AY8910(config, "ay2", 2'000'000).add_route(ALL_OUTPUTS, "mono", 0.15);
	// port A/B likely to be TA7630 filters

	MSM5232(config, m_msm, 2'000'000);
	m_msm->set_capacitors(1e-6, 1e-6, 1e-6, 1e-6, 1e-6, 1e-6, 1e-6, 1e-6); // 1 uF capacitors (match the sample, not verified, standard)
	m_msm->add_route(0, "mono", 1.0);   // pin 28  2'-1
	m_msm->add_route(1, "mono", 1.0);   // pin 29  4'-1
	m_msm->add_route(2, "mono", 1.0);   // pin 30  8'-1
	m_msm->add_route(3, "mono", 1.0);   // pin 31 16'-1
	m_msm->add_route(4, "mono", 1.0);   // pin 36  2'-2
	m_msm->add_route(5, "mono", 1.0);   // pin 35  4'-2
	m_msm->add_route(6, "mono", 1.0);   // pin 34  8'-2
	m_msm->add_route(7, "mono", 1.0);   // pin 33 16'-2
	// pin 1 SOLO  8'       not mapped
	// pin 2 SOLO 16'       not mapped
	// pin 22 Noise Output  not mapped
}


/*******************************************************************************/

ROM_START( msisaac )
	ROM_REGION( 0x10000, "maincpu", 0 ) // Z80
	ROM_LOAD( "a34_11.bin", 0x0000, 0x4000, CRC(40819334) SHA1(65352607165043909a09e96c07f7060f6ce087e6) )
	ROM_LOAD( "a34_12.bin", 0x4000, 0x4000, CRC(4c50b298) SHA1(5962882ad37ba6990ba2a6312b570f214cd4c103) )
	ROM_LOAD( "a34_13.bin", 0x8000, 0x4000, CRC(2e2b09b3) SHA1(daa715282ed9ef2e519e252a684ef28085becabd) )
	ROM_LOAD( "a34_10.bin", 0xc000, 0x2000, CRC(a2c53dc1) SHA1(14f23511f92bcfc94447dabe2826555d68bc1caa) )

	ROM_REGION( 0x10000, "audiocpu", 0 ) // Z80
	ROM_LOAD( "a34_01.bin", 0x0000, 0x4000, CRC(545e45e7) SHA1(18ddb1ec8809bb62ae1c1068cd16cd3c933bf6ba) )

	ROM_REGION( 0x0800,  "mcu", 0 )
	ROM_LOAD( "a34_14.mcu", 0x0000, 0x0800, NO_DUMP )

// I tried following MCUs; none of them work with this game:
//  ROM_LOAD( "a30-14"    , 0x0000, 0x0800, CRC(c4690279) SHA1(60bc77e03b9be434bb97a374a2fedeb8d049a660) ) //40love
//  ROM_LOAD( "a22-19.31",  0x0000, 0x0800, CRC(06a71df0) SHA1(28183e6769e1471e7f28dc2a9f5b54e14b7ef339) ) //buggy challenge
//  ROM_LOAD( "a45-19",     0x0000, 0x0800, CRC(5378253c) SHA1(e1ae1ab01e470b896c1d74ad4088928602a21a1b) ) //flstory
//  ROM_LOAD( "a54-19",     0x0000, 0x0800, CRC(0e8b8846) SHA1(a4a105462b0127229bb7edfadd2e581c7e40f1cc) ) //lkage

	ROM_REGION( 0x8000, "gfx1", 0 )
	ROM_LOAD( "a34_02.bin", 0x0000, 0x2000, CRC(50da1a81) SHA1(8aa5a896f3e1173155d4574f5e1c2703e334cf44) )
	ROM_LOAD( "a34_03.bin", 0x2000, 0x2000, CRC(728a549e) SHA1(8969569d4b7a3ba7b740dbd236c047a46b723617) )
	ROM_LOAD( "a34_04.bin", 0x4000, 0x2000, CRC(e7d19f1c) SHA1(d55ee8085256c1f6a254d3249997326eebba7d88) )
	ROM_LOAD( "a34_05.bin", 0x6000, 0x2000, CRC(bed2107d) SHA1(83b16ca8a1b131aa6a2976cdbe907109750eaf71) )

	ROM_REGION( 0x8000, "gfx2", 0 )
	ROM_LOAD( "a34_06.bin", 0x0000, 0x2000, CRC(4ec71687) SHA1(e88f0c61a172fbca1784c95246776bf64c071bf7) )
	ROM_LOAD( "a34_07.bin", 0x2000, 0x2000, CRC(24922abf) SHA1(e42b4947b8c84bdf62990205308b8c187352d001) )
	ROM_LOAD( "a34_08.bin", 0x4000, 0x2000, CRC(3ddbf4c0) SHA1(7dd82aba661addd0a905bc185c1a6d7f2e21e0c6) )
	ROM_LOAD( "a34_09.bin", 0x6000, 0x2000, CRC(23eb089d) SHA1(fcf48862825bf09ba3718cbade0e163a660e1a68) )
ROM_END

} // anonymous namespace


GAME( 1985, msisaac, 0, msisaac, msisaac, msisaac_state, empty_init, ROT270, "Taito", "Metal Soldier Isaac II", MACHINE_UNEMULATED_PROTECTION | MACHINE_SUPPORTS_SAVE )
