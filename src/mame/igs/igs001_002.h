// license:BSD-3-Clause
// copyright-holders:David Haywood, Mirko Buffoni
/***************************************************************************

    IGS001 (AMT001) + IGS002 video, the IGS033 single-chip replacement
    and the IGS009 (wider maps, I/O ports)

***************************************************************************/

#ifndef MAME_IGS_IGS001_002_H
#define MAME_IGS_IGS001_002_H

#pragma once

#include "tilemap.h"


class igs001_002_device : public device_t
{
public:
	// text layer: turns the 16-bit entry (colour RAM << 8 | tile RAM) into tile number and colour,
	// the split depends on the board (default: 13-bit tile number, colour 2 * c + 1)
	using fg_tile_delegate = device_delegate<void (u16 data, u32 &code, u32 &color)>;
	// reels: turns the RAM byte into tile number and colour (default: byte + 0x100 * ((column + 1) & 3), colour 0)
	using reel_tile_delegate = device_delegate<void (u8 data, u8 column, u32 &code, u32 &color)>;

	template <typename T>
	igs001_002_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&gfxdecode_tag)
		: igs001_002_device(mconfig, tag, owner, u32(0))
	{
		set_gfxdecode_tag(std::forward<T>(gfxdecode_tag));
	}

	igs001_002_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	template <typename T> void set_gfxdecode_tag(T &&tag) { m_gfxdecode.set_tag(std::forward<T>(tag)); }

	template <typename... T> void set_fg_tile_callback(T &&... args) { m_fg_tile_cb.set(std::forward<T>(args)...); }
	template <typename... T> void set_reel_tile_callback(T &&... args) { m_reel_tile_cb.set(std::forward<T>(args)...); }

	u8 fg_tile_r(offs_t offset) { return m_fg_tile_ram[offset]; }
	void fg_tile_w(offs_t offset, u8 data);
	u8 fg_color_r(offs_t offset) { return m_fg_color_ram[offset]; }
	void fg_color_w(offs_t offset, u8 data);

	u8 reel_ram_r(offs_t offset) { return m_reel_ram[offset]; }
	void reel_ram_w(offs_t offset, u8 data);
	u8 reel_scroll_r(offs_t offset) { return m_reel_scroll[offset]; }
	void reel_scroll_w(offs_t offset, u8 data) { m_reel_scroll[offset] = data; }
	u8 reel_select_r(offs_t offset) { return m_reel_select[offset]; }
	void reel_select_w(offs_t offset, u8 data) { m_reel_select[offset] = data; }

	void mark_fg_dirty() { m_fg_tilemap->mark_all_dirty(); }

	void draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
	void draw_fg(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, u32 flags = 0);

protected:
	igs001_002_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, u8 columns, u8 scroll_shift, u8 select_shift);

	virtual void device_start() override ATTR_COLD;

private:
	static constexpr u8 REELS = 3;        // reels that can be selected
	static constexpr u8 REEL_BLOCKS = 4;  // the RAM has room for a fourth one

	// fixed in each chip
	u8 const m_columns;         // map width in tiles (the RAM row stride)
	u8 const m_scroll_shift;    // reel scroll unit, in lines (log2)
	u8 const m_select_shift;    // lines per reel select entry (log2)

	required_device<gfxdecode_device> m_gfxdecode;
	memory_share_creator<u8> m_fg_tile_ram;
	memory_share_creator<u8> m_fg_color_ram;
	memory_share_creator<u8> m_reel_ram;
	memory_share_creator<u8> m_reel_scroll;
	memory_share_creator<u8> m_reel_select;

	fg_tile_delegate m_fg_tile_cb;
	reel_tile_delegate m_reel_tile_cb;

	tilemap_t *m_fg_tilemap;
	tilemap_t *m_reel_tilemap[REELS];

	TILE_GET_INFO_MEMBER(get_fg_tile_info);
	template <u8 Reel> TILE_GET_INFO_MEMBER(get_reel_tile_info);
};

class igs033_device : public igs001_002_device
{
public:
	template <typename T>
	igs033_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&gfxdecode_tag)
		: igs033_device(mconfig, tag, owner, u32(0))
	{
		set_gfxdecode_tag(std::forward<T>(gfxdecode_tag));
	}

	igs033_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
};

class igs009_device : public igs001_002_device
{
public:
	template <typename T>
	igs009_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&gfxdecode_tag)
		: igs009_device(mconfig, tag, owner, u32(0))
	{
		set_gfxdecode_tag(std::forward<T>(gfxdecode_tag));
	}

	igs009_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// I/O: three 8-bit ports, direction set per bit by the CPU (indices 0x03-0x05, 1 = input)
	auto in_pa_callback() { return m_in_port_cb[0].bind(); }
	auto in_pb_callback() { return m_in_port_cb[1].bind(); }
	auto in_pc_callback() { return m_in_port_cb[2].bind(); }
	auto out_pa_callback() { return m_out_port_cb[0].bind(); }
	auto out_pb_callback() { return m_out_port_cb[1].bind(); }
	auto out_pc_callback() { return m_out_port_cb[2].bind(); }

	void io_index_w(u8 data) { m_io_index = data; }
	u8 io_data_r();
	void io_data_w(u8 data);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_read8::array<3> m_in_port_cb;
	devcb_write8::array<3> m_out_port_cb;

	u8 m_io_index;
	u8 m_port_latch[3];
	u8 m_port_dir[3];

	void port_w(u8 port, u8 data);
	void dir_w(u8 port, u8 data);
};

DECLARE_DEVICE_TYPE(IGS001_002, igs001_002_device)
DECLARE_DEVICE_TYPE(IGS033, igs033_device)
DECLARE_DEVICE_TYPE(IGS009, igs009_device)

#endif // MAME_IGS_IGS001_002_H
