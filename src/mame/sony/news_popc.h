// license:BSD-3-Clause
// copyright-holders:Brice Onken

// Sony NEWS POPC

#ifndef MAME_SONY_NEWS_POPC_H
#define MAME_SONY_NEWS_POPC_H

#pragma once

#include "news_cxd1029_engine.h"

#include "video/bt45x.h"
#include "video/mc6845.h"

#include "screen.h"

class news_popc_device : public news_cxd1029_family_device<8, 1024, 1024>
{
public:
	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; }

	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner) : news_popc_device(mconfig, tag, owner, 0)
	{
	}

	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	void map(address_map &map) ATTR_COLD;

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void check_operation_start(offs_t offset) override;
	virtual uint16_t coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool source) const override;

private:
	required_device<screen_device> m_nwp_515; // NWP-515 (14") or NWP-519 (17")
	required_device<bt458_device> m_ramdac;
	required_device<hd6345_device> m_crtc;
	required_region_ptr<uint16_t> m_kanji_rom;

	MC6845_UPDATE_ROW(update_row);

	// Register read/write ports
	void limit_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t rop_config_r(offs_t offset, uint16_t mem_mask);
	void rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask);
};

DECLARE_DEVICE_TYPE(NEWS_POPC, news_popc_device)

#endif // MAME_SONY_NEWS_POPC_H
