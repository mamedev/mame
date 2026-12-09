// license:BSD-3-Clause
// copyright-holders:Brice Onken

// Sony NEWS POPC

#ifndef MAME_SONY_NEWS_POPC_H
#define MAME_SONY_NEWS_POPC_H

#pragma once

#include "news_cxd1029_engine.h"

#include "screen.h"
#include "video/bt45x.h"
#include "video/mc6845.h"

class news_popc_device : public news_cxd1029_family_device<news_rop_engine_type::SBLT, 8>
{
public:
	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner) : news_popc_device(mconfig, tag, owner, 0)
	{
	}

	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void map(address_map &map) ATTR_COLD;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	using plane_id = uint8_t;

private:
	// todo: mention the types of monitors it works with here
	required_device<screen_device> m_nwp_515;
	required_device<bt458_device> m_ramdac;
	required_device<hd6345_device> m_crtc;

	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, rectangle const &cliprect);

	// Register read/write ports
	void destination_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void source_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void limit_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t rop_config_r(offs_t offset, uint16_t mem_mask);
	void rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask);
};

DECLARE_DEVICE_TYPE(NEWS_POPC, news_popc_device)

#endif // MAME_SONY_NEWS_POPC_H
