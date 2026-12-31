// license:BSD-3-Clause
// copyright-holders:Luca Elia, David Haywood, Angelo Salese, Roberto Fresca
/***************************************************************************

    Subsino SS9100 / SS9101 custom video chips

***************************************************************************/

#ifndef MAME_SUBSINO_SS9101_H
#define MAME_SUBSINO_SS9101_H

#pragma once

#include "tilemap.h"


class ss9101_device : public device_t, public device_gfx_interface
{
public:
	template <typename T>
	ss9101_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&palette_tag, const gfx_decode_entry *gfxinfo)
		: ss9101_device(mconfig, tag, owner, u32(0))
	{
		set_info(gfxinfo);
		set_palette(std::forward<T>(palette_tag));
	}

	ss9101_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// text layer
	void tile_bank_w(u8 data);
	u8 videoram_r(offs_t offset) { return m_videoram[offset]; }
	void videoram_w(offs_t offset, u8 data);
	u8 colorram_r(offs_t offset) { return m_colorram[offset]; }
	void colorram_w(offs_t offset, u8 data);

	// reels / background
	u8 reel_ram_r(offs_t offset) { return m_reel_ram[offset]; }
	void reel_ram_w(offs_t offset, u8 data);
	u8 reel_attr_r(offs_t offset) { return m_reel_attr[offset]; }
	void reel_attr_w(offs_t offset, u8 data);
	u8 reel_scroll_r(offs_t offset) { return m_reel_scroll[offset]; }
	void reel_scroll_w(offs_t offset, u8 data) { m_reel_scroll[offset] = data; }

	// signals driven by an output latch, connected differently on each board
	void set_reel_color(u8 color);
	void set_reel_bank(u8 bank);
	void set_reels_enable(bool enable) { m_reels_enable = enable; }
	void set_bg_enable(bool enable) { m_bg_enable = enable; }

	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	memory_share_creator<u8> m_videoram;
	memory_share_creator<u8> m_colorram;
	memory_share_creator<u8> m_reel_ram;
	memory_share_creator<u8> m_reel_attr;
	memory_share_creator<u8> m_reel_scroll;

	tilemap_t *m_text_tilemap;
	tilemap_t *m_reel_tilemap[3];
	tilemap_t *m_bg_tilemap;

	u8 m_tile_bank;
	u8 m_reel_color;
	u8 m_reel_bank;
	bool m_reels_enable;
	bool m_bg_enable;

	u16 reel_code(offs_t offset) const { return m_reel_ram[offset] | ((m_reel_attr[offset] | m_reel_bank) << 8); }
	void reels_changed();
	void reel_tile_changed(offs_t offset);

	TILE_GET_INFO_MEMBER(get_text_tile_info);
	template <u8 Reel> TILE_GET_INFO_MEMBER(get_reel_tile_info);
	TILE_GET_INFO_MEMBER(get_bg_tile_info);

	void draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
};


DECLARE_DEVICE_TYPE(SS9101, ss9101_device)

#endif // MAME_SUBSINO_SS9101_H
