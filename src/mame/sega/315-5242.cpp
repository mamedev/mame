// license:BSD-3-Clause
// copyright-holders:Bryan McPhail, Aaron Giles, cam900
/***************************************************************************

    315-5242.cpp

    Sega 315-5242 video DAC module ("color encoder")

    Used by:
    - segaorun.cpp (except outrunb)
    - segaxbd.cpp
    - segaybd.cpp
    - segac2.cpp
    - segas18.cpp
    - segas24.cpp

    Used on System C/C2, System 18, Super Hang-On (171-5480 video board),
    Out Run, X Board, Y Board, System 24 and System 32 (see the board list
    in segaic16.cpp).  Space Harrier and System 16B use discrete latches
    and resistors believed to be equivalent, and bootleg boards replace it
    with TTL parts or bootleggers custom chip/discrete logics.

    The module holds an OKI M71064 gate array, three resistor DACs printed
    on the module and three NPN emitter followers.

    Based on the module and die traces by Sean 'furrtek' Gonsalves:
    https://github.com/furrtek/SiliconRE/tree/master/Sega/315-5242
    Board usage of /GRAY from the reproduction thread:
    https://www.arcade-projects.com/threads/sega-315-5242-reproduction.14034/
    System 18 hookup from the schematic by Jose Tejada:
    https://github.com/jotego/jtbin/blob/master/sch/s18.pdf

    M71064
    ------
    The 15-bit RGB input and the control inputs are latched on the rising
    edge of the dot clock.

    - /BLANK low drives every output low and the shading outputs to high
      impedance.  This is the same level as black.
    - /GRAY low replaces all three components with (R + 2G + B) / 4
      (truncated).  This is done in logic, there is no lookup table.
      /GRAY is unconnected or tied high on System C/C2, X Board, Y Board
      and System 24.  On System 18 it is driven by 315-5296 port D bit 6
      (probably also driven by logic on System 32).
    - /SHADE low enables the shading output of each channel.  HI/LO high
      drives it low (shadow), HI/LO low drives it high (highlight).  The
      shading output of a channel stays high impedance while that component
      is zero (after greyscale conversion), so a component at zero is never
      shaded.

    DAC (one per channel)
    ---------------------
                             VCC
                              |
                             810
                              |
        bit 0 ---- 18.2k -----+
        bit 1 ----  9k   -----+
        bit 2 ----  4.5k -----+----------------------> unbuffered out
        bit 3 ---- 2.12k -----+
        bit 4 ----  1k   -----+---> NPN emitter follower ---- 10 ----> out
        shade ----  1k   -----+
                              |
                            1.25k
                              |
                             GND

    The pull-up holds the summing node at about 1.59V for black.  The
    shading resistor pulls towards 0V in shadow mode, so dark components
    in shadow end up below the black level, while highlighted bright
    components end up above full scale.  Levels are scaled so that black is
    0 and unshaded full scale is 255, and clipped to that range.

    Module pinout (from the trace, VCC and GND are not shown there):

         2  /GRAY          14  R out (unbuffered)    26  CLK (dot clock)
         3  B0             15  R out                 27  /BLANK
         4  B1             18  G out                 28  HI/LO
         5  B2             19  G out (unbuffered)    29  /SHADE
         6  B3             20  G4                    30  B out (unbuffered)
         7  B4             21  G3                    31  B out
         9  R0             22  G2
        10  R1             23  G1
        11  R2             25  G0
        12  R3
        13  R4

    When used with its own palette RAM, entries 0 to n-1 are the normal
    colours and entries n to 2n-1 are the same colours with /SHADE asserted.
    The RAM uses the Sega 16-bit board format:

        sBGR BBBB GGGG RRRR
        x000 4321 4321 4321

    with bits 14-12 holding the low bit of each component and bit 15
    selecting highlight (set) or shadow (clear) for the shaded entries.

    Boards whose palette can't be this device use convert()/convert_raw().
    On System 18 the palette also holds the VDP pens; the VDP's analog
    output is switched in after the module (74HC4066), so GRAY and shading
    don't apply to it.  System C/C2 only drives the upper four inputs of
    each component (4096 colours) and takes SHADE and HI/LO from the VDP.

    TODO:
    - The emitter followers are modelled as a fixed level shift; the
      monitor is assumed to treat the blanking level as black.

***************************************************************************/

#include "emu.h"
#include "315-5242.h"

#include <algorithm>

namespace {

//**************************************************************************
//  RESISTOR DAC
//**************************************************************************

using shade = sega315_5242_device::shade;

// resistor network of each channel; the M71064 outputs swing rail to rail
constexpr double VCC = 5.0;
constexpr double R_BIT[5] = { 18'200.0, 9'000.0, 4'500.0, 2'120.0, 1'000.0 };
constexpr double R_SHADE = 1'000.0;
constexpr double R_PULLUP = 810.0;
constexpr double R_PULLDOWN = 1'250.0;

// voltage at the summing node; compute_resistor_weights() can't be used:
// it has no constant term for the pull-up, which is what puts dark
// shadowed components below black, and passing the pull-up to it
// distorts the bit weights instead
constexpr double node_voltage(u32 value, shade sh)
{
	double conductance = (1.0 / R_PULLUP) + (1.0 / R_PULLDOWN);
	double current = VCC / R_PULLUP;
	for (int bit = 0; bit < 5; bit++)
	{
		conductance += 1.0 / R_BIT[bit];
		if (BIT(value, bit))
			current += VCC / R_BIT[bit];
	}
	if (sh != shade::NONE)
	{
		conductance += 1.0 / R_SHADE;
		if (sh == shade::HILIGHT)
			current += VCC / R_SHADE;
	}
	return current / conductance;
}

// output level for each shading state and 5-bit input; the emitter
// follower only shifts the level, so blanking (all outputs low, shading
// off) is the black reference and unshaded full scale is 255
class dac_levels
{
public:
	constexpr dac_levels()
	{
		const double black = node_voltage(0, shade::NONE);
		const double scale = 255.0 / (node_voltage(0x1f, shade::NONE) - black);
		for (u32 sh = 0; sh < 3; sh++)
		{
			for (u32 value = 0; value < 32; value++)
			{
				const double level = (node_voltage(value, shade(sh)) - black) * scale;
				m_level[sh][value] = u8(std::clamp(level, 0.0, 255.0) + 0.5);
			}
		}
	}

	constexpr u8 operator()(shade sh, u32 value) const { return m_level[u32(sh)][value]; }

private:
	u8 m_level[3][32] = { };
};

constexpr dac_levels DAC_LEVELS;

} // anonymous namespace

//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************

DEFINE_DEVICE_TYPE(SEGA315_5242, sega315_5242_device, "sega315_5242", "Sega 315-5242 video DAC")

sega315_5242_device::sega315_5242_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: sega315_5242_device(mconfig, tag, owner, clock, 0)
{
}

sega315_5242_device::sega315_5242_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock, u32 entries)
	: device_t(mconfig, SEGA315_5242, tag, owner, clock)
	, device_palette_interface(mconfig, *this)
	, m_entries(entries)
	, m_grey(false)
{
}

//-------------------------------------------------
//  device_start - start up the device
//-------------------------------------------------

void sega315_5242_device::device_start()
{
	// the palette RAM is the memory share with the same tag as the device
	const memory_share *const share = memshare(tag());
	if (!share || ((share->bytes() / 2) > m_entries))
		throw emu_fatalerror("%s: palette RAM missing or larger than %u entries", tag(), m_entries);
	m_paletteram.set(*share, 2);

	save_item(NAME(m_grey));
}

//-------------------------------------------------
//  palette_entries - normal and shaded colours
//  for each palette RAM entry
//-------------------------------------------------

u32 sega315_5242_device::palette_entries() const noexcept
{
	return m_entries * 2;
}

//**************************************************************************
//  PALETTE RAM AND INPUTS
//**************************************************************************

//-------------------------------------------------
//  update_entry - set the normal and shaded pen
//  colours for one palette RAM entry
//-------------------------------------------------

void sega315_5242_device::update_entry(offs_t index)
{
	const u16 raw = m_paletteram.read(index);
	set_pen_color(index, convert_raw(raw, false, m_grey));
	set_pen_color(index + m_entries, convert_raw(raw, true, m_grey));
}

//-------------------------------------------------
//  write16 - write to the palette RAM
//-------------------------------------------------

void sega315_5242_device::write16(offs_t offset, u16 data, u16 mem_mask)
{
	m_paletteram.write16(offset, data, mem_mask);
	update_entry(offset);
}

//-------------------------------------------------
//  grey_w - GRAY input; re-evaluates every
//  palette RAM entry
//-------------------------------------------------

void sega315_5242_device::grey_w(int state)
{
	if (bool(state) == m_grey)
		return;

	m_grey = bool(state);
	const u32 count = m_paletteram.bytes() / 2;
	for (u32 index = 0; index < count; index++)
		update_entry(index);
}

//**************************************************************************
//  COLOUR CONVERSION
//**************************************************************************

//-------------------------------------------------
//  convert - output for 5-bit R/G/B inputs with
//  the given shading and GRAY input states
//-------------------------------------------------

rgb_t sega315_5242_device::convert(u8 r, u8 g, u8 b, shade sh, bool grey)
{
	r &= 0x1f;
	g &= 0x1f;
	b &= 0x1f;

	// greyscale conversion, truncated
	if (grey)
		r = g = b = (r + (g << 1) + b) >> 2;

	// the shading output of a channel is only enabled while its component is non-zero
	const auto level = [sh] (u8 value) { return DAC_LEVELS(value ? sh : shade::NONE, value); };
	return rgb_t(level(r), level(g), level(b));
}

//-------------------------------------------------
//  convert_raw - convert a palette RAM word in
//  the Sega 16-bit board format
//-------------------------------------------------

rgb_t sega315_5242_device::convert_raw(u16 raw, bool shaded, bool grey)
{
	//     byte 0    byte 1
	//  sBGR BBBB GGGG RRRR
	//  x000 4321 4321 4321
	const u8 r = (BIT(raw, 0, 4) << 1) | BIT(raw, 12);
	const u8 g = (BIT(raw, 4, 4) << 1) | BIT(raw, 13);
	const u8 b = (BIT(raw, 8, 4) << 1) | BIT(raw, 14);

	// bit 15 selects highlight or shadow when shading is enabled
	const shade sh = !shaded ? shade::NONE : (BIT(raw, 15) ? shade::HILIGHT : shade::SHADOW);
	return convert(r, g, b, sh, grey);
}
