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
	virtual void device_reset() override ATTR_COLD;

	virtual void palette_update() override;
	virtual void recompute_params() override;
	virtual uint16_t offset() override;
};

DECLARE_DEVICE_TYPE(MN89304_VGA, mn89304_vga_device)

#endif // MAME_VIDEO_MN89304_H
