// license:BSD-3-Clause
// copyright-holders:Bryan McPhail, Aaron Giles, cam900
/***************************************************************************

    315-5242.h

    Sega 315-5242 video DAC module (OKI M71064 + resistor DAC)

***************************************************************************/

#ifndef MAME_SEGA_315_5242_H
#define MAME_SEGA_315_5242_H

#pragma once

#include "memarray.h"

//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// device type definition
DECLARE_DEVICE_TYPE(SEGA315_5242, sega315_5242_device)

class sega315_5242_device : public device_t, public device_palette_interface
{
public:
	// state of the SHADE and HI/LO inputs
	enum class shade : u8
	{
		NONE = 0,   // SHADE negated: shading outputs are high impedance
		SHADOW,     // SHADE asserted, HI/LO high: shading outputs pull down
		HILIGHT     // SHADE asserted, HI/LO low: shading outputs pull up
	};

	// construction/destruction
	sega315_5242_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, u32 entries);
	sega315_5242_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// configuration
	void set_entries(u32 entries) { m_entries = entries; }

	// palette RAM write handler; the RAM is the memory share with the same tag as the device
	void write16(offs_t offset, u16 data, u16 mem_mask = ~0);

	// GRAY input (asserted when state is non-zero)
	void grey_w(int state);

	// module output without a device instance, for boards whose palette has
	// a different layout or also holds pens for other video sources
	static rgb_t convert(u8 r, u8 g, u8 b, shade sh = shade::NONE, bool grey = false);
	static rgb_t convert_raw(u16 raw, bool shaded, bool grey = false); // sBGR BBBB GGGG RRRR, s = highlight

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

	// device_palette_interface implementation
	virtual u32 palette_entries() const noexcept override;

private:
	void update_entry(offs_t index);

	u32 m_entries; // number of palette RAM entries
	memory_array m_paletteram;
	bool m_grey; // GRAY input asserted
};

#endif  // MAME_SEGA_315_5242_H
