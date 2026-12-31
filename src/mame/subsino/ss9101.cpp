// license:BSD-3-Clause
// copyright-holders:Luca Elia, David Haywood, Angelo Salese, Roberto Fresca
/***************************************************************************

    Subsino SS9100 / SS9101 custom video chips

    Used by the older Z180 based games (see subsino.cpp). The known boards have an SS9101 (DIP42), usually together with
    two SS9100 (QFP44). tesorone has a pLSI 1032 instead of the latter. It isn't known what each chip does, so the whole
    video circuit is emulated here. The bootlegs replace the chips with FPGAs.

    - Text layer: 64x32 tiles, 8x8 pixels, no scrolling. Pen 0 is transparent.
    - Three reels: 64x8 tiles each, 8x32 pixels, with column scroll. Each reel is only visible in its part of the screen.
    - Full screen background: the same RAM of the reels as a single layer of 64x32 tiles, 8x8 pixels. Only
      seen on an 8bpp board (trsocean).

    Reel color and bank, and the bits that enable reels and background, come from an output latch, which is connected
    differently on the 4bpp and 8bpp boards (see subsino.cpp).

    Reel scroll RAM, one byte per column:

    0c0-0ff    Reel 2
    140-17f    Reel 1
    180-1bf    Reel 0

***************************************************************************/

#include "emu.h"

#include "ss9101.h"

#include "screen.h"


DEFINE_DEVICE_TYPE(SS9101, ss9101_device, "ss9101", "Subsino SS9100 / SS9101 custom video chips")


ss9101_device::ss9101_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, SS9101, tag, owner, clock)
	, device_gfx_interface(mconfig, *this)
	, m_videoram(*this, "videoram", 0x800, ENDIANNESS_LITTLE)
	, m_colorram(*this, "colorram", 0x800, ENDIANNESS_LITTLE)
	, m_reel_ram(*this, "reel_ram", 0x800, ENDIANNESS_LITTLE)
	, m_reel_attr(*this, "reel_attr", 0x800, ENDIANNESS_LITTLE)
	, m_reel_scroll(*this, "reel_scroll", 0x200, ENDIANNESS_LITTLE)
	, m_text_tilemap(nullptr)
	, m_reel_tilemap{}
	, m_bg_tilemap(nullptr)
	, m_tile_bank(0)
	, m_reel_color(0)
	, m_reel_bank(0)
	, m_reels_enable(true)
	, m_bg_enable(false)
{
}

void ss9101_device::device_start()
{
	decode_gfx();

	m_text_tilemap = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(ss9101_device::get_text_tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 64, 32);
	m_text_tilemap->set_transparent_pen(0);

	if (gfx(1))
	{
		m_reel_tilemap[0] = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(ss9101_device::get_reel_tile_info<0>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
		m_reel_tilemap[1] = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(ss9101_device::get_reel_tile_info<1>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
		m_reel_tilemap[2] = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(ss9101_device::get_reel_tile_info<2>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);

		for (auto &reel : m_reel_tilemap)
			reel->set_scroll_cols(64);
	}

	if (gfx(2))
		m_bg_tilemap = &machine().tilemap().create(*this, tilemap_get_info_delegate(*this, FUNC(ss9101_device::get_bg_tile_info)), TILEMAP_SCAN_ROWS, 8, 8, 64, 32);

	save_item(NAME(m_tile_bank));
	save_item(NAME(m_reel_color));
	save_item(NAME(m_reel_bank));
	save_item(NAME(m_reels_enable));
	save_item(NAME(m_bg_enable));
}

void ss9101_device::device_reset()
{
	tile_bank_w(0);
}


void ss9101_device::set_reel_color(u8 color)
{
	if (m_reel_color != color)
	{
		m_reel_color = color;

		reels_changed();
	}
}

void ss9101_device::set_reel_bank(u8 bank)
{
	if (m_reel_bank != bank)
	{
		m_reel_bank = bank;

		reels_changed();
	}
}

void ss9101_device::reels_changed()
{
	for (tilemap_t *tilemap : { m_reel_tilemap[0], m_reel_tilemap[1], m_reel_tilemap[2], m_bg_tilemap })
	{
		if (tilemap)
			tilemap->mark_all_dirty();
	}
}

void ss9101_device::tile_bank_w(u8 data)
{
	const u8 bank = BIT(data, 0);

	if (m_tile_bank != bank)
	{
		m_tile_bank = bank;

		m_text_tilemap->mark_all_dirty();
	}
}

void ss9101_device::videoram_w(offs_t offset, u8 data)
{
	m_videoram[offset] = data;

	m_text_tilemap->mark_tile_dirty(offset);
}

void ss9101_device::colorram_w(offs_t offset, u8 data)
{
	m_colorram[offset] = data;

	m_text_tilemap->mark_tile_dirty(offset);
}

void ss9101_device::reel_ram_w(offs_t offset, u8 data)
{
	m_reel_ram[offset] = data;

	reel_tile_changed(offset);
}

void ss9101_device::reel_attr_w(offs_t offset, u8 data)
{
	m_reel_attr[offset] = data;

	reel_tile_changed(offset);
}

void ss9101_device::reel_tile_changed(offs_t offset)
{
	const u8 reel = offset >> 9;

	if (reel < 3 && m_reel_tilemap[reel])
		m_reel_tilemap[reel]->mark_tile_dirty(offset & 0x1ff);

	if (m_bg_tilemap)
		m_bg_tilemap->mark_tile_dirty(offset);
}


TILE_GET_INFO_MEMBER(ss9101_device::get_text_tile_info)
{
	const u16 data = m_videoram[tile_index] | (m_colorram[tile_index] << 8);

	if (gfx(0)->granularity() == 256) // 8bpp
		tileinfo.set(0, data & 0x3fff, 0, 0);
	else
		tileinfo.set(0, (m_tile_bank << 12) | (BIT(data, 12, 4) << 8) | (data & 0xff), BIT(data, 8, 4), 0);
}

template <u8 Reel>
TILE_GET_INFO_MEMBER(ss9101_device::get_reel_tile_info)
{
	tileinfo.set(1, reel_code((Reel << 9) | tile_index), m_reel_color, 0);
}

// The whole reel RAM as a single layer of 8x8 tiles. The code selects an 8x32 tile, its top two bits which 8 lines of it.
TILE_GET_INFO_MEMBER(ss9101_device::get_bg_tile_info)
{
	const u16 code = reel_code(tile_index);

	tileinfo.set(2, ((code & 0x3fff) << 2) | (code >> 14), 0, 0);
}


void ss9101_device::draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	// TODO: are these hardcoded, or registers? Areas based on stbsub d-up game in attract mode
	static constexpr struct { u16 top, bottom, scroll; } REELS[3] = {
			{   0,  87, 0x180 },
			{  88, 143, 0x140 },
			{ 144, 255, 0x0c0 } };

	for (int reel = 0; reel < 3; reel++)
	{
		rectangle visible(cliprect.left(), cliprect.right(), REELS[reel].top, REELS[reel].bottom);
		visible &= cliprect;

		for (int i = 0; i < 64; i++)
			m_reel_tilemap[reel]->set_scrolly(i, m_reel_scroll[REELS[reel].scroll | i]);

		m_reel_tilemap[reel]->draw(screen, bitmap, visible, 0, 0);
	}
}

u32 ss9101_device::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	if (m_reels_enable)
	{
		if (m_bg_tilemap && m_bg_enable)
			m_bg_tilemap->draw(screen, bitmap, cliprect, 0, 0);
		else if (m_reel_tilemap[0])
			draw_reels(screen, bitmap, cliprect);
	}

	m_text_tilemap->draw(screen, bitmap, cliprect, 0, 0);

	return 0;
}
