// license:BSD-3-Clause
// copyright-holders:Angelo Salese

#ifndef MAME_VIDEO_MN89304_H
#define MAME_VIDEO_MN89304_H

#pragma once

#include "video/pc_vga.h"

#include "screen.h"


class mn89304_vga_device : public svga_device
{
public:
	// construction/destruction
	mn89304_vga_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	mn89304_vga_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock = 0);

	virtual void device_reset() override ATTR_COLD;

	virtual void palette_update() override;
	virtual void recompute_params() override;
	virtual uint16_t offset() override;
};

class mn89306_vga_device : public mn89304_vga_device
{
public:
	// construction/destruction
	mn89306_vga_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	virtual uint8_t mem_r(offs_t offset) override;
	virtual void mem_w(offs_t offset, uint8_t data) override;

protected:
	virtual void crtc_map(address_map &map) override ATTR_COLD;
	virtual void gc_map(address_map &map) override ATTR_COLD;
	virtual void sequencer_map(address_map &map) override ATTR_COLD;

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual uint16_t offset() override;
	virtual uint32_t latch_start_addr() override;

	virtual void recompute_params() override;

	void trigger_xga_draw(u8 cr40);
private:
	u8 m_cr19, m_cr1a;

	u8 m_sr08;
	u8 m_sr13;
	u8 m_sr1c;

	u8 m_gr42[3];
	u8 m_gr45[3];
	u8 m_gr48[2];
	u8 m_gr4a[2];
};


DECLARE_DEVICE_TYPE(MN89304_VGA, mn89304_vga_device)
DECLARE_DEVICE_TYPE(MN89306_VGA, mn89306_vga_device)

#endif // MAME_VIDEO_MN89304_H
