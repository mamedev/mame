// license:BSD-3-Clause
// copyright-holders:Brice Onken

// Sony NWB-512 Monochrome Framebuffer and NWP-512D 15" Monochrome CRT Monitor

#ifndef MAME_SONY_NWB_512_H
#define MAME_SONY_NWB_512_H

#pragma once

#include "news_cxd1029_engine.h"

#include "screen.h"

class nwb_512_device : public news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>
{
public:
	nwb_512_device(const machine_config &mconfig, const char *tag, device_t *owner) : nwb_512_device(mconfig, tag, owner, 0)
	{
	}

	nwb_512_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void map(address_map &map) ATTR_COLD;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	// The NWB-512 only works with the NWP-512D monitor, per the Sony NEWS Technical Manual
	required_device<screen_device> m_nwp_512d;

	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, rectangle const &cliprect);

	// Register read/write ports
	void destination_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void source_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void limit_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void pixel_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t fifo_r(offs_t offset, uint16_t mem_mask);
	void fifo_w(offs_t offset, uint16_t data, uint16_t mem_mask);

	// Helper functions
	virtual void reset_state() override;
};

DECLARE_DEVICE_TYPE(NWB_512, nwb_512_device)

#endif // MAME_SONY_NWB_512_H
