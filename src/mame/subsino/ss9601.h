// license:BSD-3-Clause
// copyright-holders:Luca Elia, Peter Wilhelmsen
/***************************************************************************

    Subsino SS9601 / SG002 / SG001 tilemap chips

***************************************************************************/

#ifndef MAME_SUBSINO_SS9601_H
#define MAME_SUBSINO_SS9601_H

#pragma once

#include "dirom.h"


class ss9601_device : public device_t, public device_rom_interface<24>
{
public:
	ss9601_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// registers
	void regs_w(offs_t offset, u8 data) { m_regs[offset] = data; }
	void scroll_control_w(u8 data) { m_scroll_control = data; }
	void tile_size_w(u8 data) { m_tile_size = data; }
	void latch_w(u8 data) { m_regs[0x2f] = data; }
	void latch2_w(u8 data) { m_latch2 = data; }

	// VRAM, split in low and high bytes
	u8 vram_lo_r(offs_t offset) { return m_vram[offset]; }
	u8 vram_hi_r(offs_t offset) { return m_vram[offset] >> 8; }
	void vram_lo_w(offs_t offset, u8 data) { m_vram[offset] = (m_vram[offset] & 0xff00) | data; }
	void vram_hi_w(offs_t offset, u8 data) { m_vram[offset] = (m_vram[offset] & 0x00ff) | (u16(data) << 8); }

	// VRAM, both bytes at once: the low one comes from a latch
	void vram_latch_w(offs_t offset, u8 data) { m_vram[offset] = (u16(data) << 8) | m_regs[0x2f]; }
	void vram_latch2_w(offs_t offset, u8 data) { m_vram[offset] = (u16(data) << 8) | m_latch2; }

	// VRAM, through a 4 KiB window banked by the first latch
	u8 vram_banked_r(offs_t offset);
	void vram_banked_w(offs_t offset, u8 data);

	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

protected:
	ss9601_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void draw(bitmap_ind16 &bitmap, const rectangle &cliprect);
	virtual void tile_row_r(u16 code, u8 row, bool opaque, u8 (&pens)[8]);

	void draw_layer(bitmap_ind16 &bitmap, const rectangle &cliprect, int layer, bool opaque);

	u8 m_regs[0x100];
	memory_share_creator<u16> m_vram;

private:
	u8 m_latch2;
	u8 m_scroll_control;
	u8 m_tile_size;
};


class sg001_device : public ss9601_device
{
public:
	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; }

	sg001_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// TODO: convert to address_map once we have a better grasp of this
	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);

	virtual void draw(bitmap_ind16 &bitmap, const rectangle &cliprect) override;

protected:
	virtual void tile_row_r(u16 code, u8 row, bool opaque, u8 (&pens)[8]) override;

private:
	u8 rom_r(u16 code, u32 offset);
	void draw_sprite(bitmap_ind16 &bitmap, const rectangle &cliprect, int sprite);
	void blitter_exec();
};


DECLARE_DEVICE_TYPE(SS9601, ss9601_device)
DECLARE_DEVICE_TYPE(SG001,  sg001_device)

#endif // MAME_SUBSINO_SS9601_H
