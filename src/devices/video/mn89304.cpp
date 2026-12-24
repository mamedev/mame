// license:BSD-3-Clause
// copyright-holders:Angelo Salese
/**************************************************************************************************

Panasonic MN8930x LCD/CRT VGA cores

TODO:
- guesswork based, figuring out more details warrants more targets using this line;
- MN89302;
- MN89303;
- MN89303A;

**************************************************************************************************/

#include "emu.h"
#include "mn89304.h"

#define LOG_XGA (1U << 1)

#define VERBOSE (LOG_GENERAL | LOG_XGA)
//#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"


DEFINE_DEVICE_TYPE(MN89304_VGA, mn89304_vga_device, "mn89304_vga", "Panasonic MN89304 VGA")
DEFINE_DEVICE_TYPE(MN89306_VGA, mn89306_vga_device, "mn89306_vga", "Panasonic MN89306 VGA")


/*
 *
 * MN89304 (kn5000)
 *
 */

mn89304_vga_device::mn89304_vga_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: svga_device(mconfig, type, tag, owner, clock)
{
	// ...
}

mn89304_vga_device::mn89304_vga_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: mn89304_vga_device(mconfig, MN89304_VGA, tag, owner, clock)
{
	// ...
}

void mn89304_vga_device::device_reset()
{
	svga_device::device_reset();
	svga.rgb8_en = 1;
}

// TODO: sets up mode 0, by default it will throw 155 Hz, something should divide it by 3
void mn89304_vga_device::recompute_params()
{
	u8 xtal_select = (vga.miscellaneous_output & 0x0c) >> 2;
	int xtal;

	switch(xtal_select & 3)
	{
		case 0: xtal = XTAL(25'174'800).value() / 3; break;
		case 1: xtal = XTAL(28'636'363).value() / 3; break;
		case 2:
		default:
			throw emu_fatalerror("MN89304: setup ext. clock select");
	}

	recompute_params_clock(1, xtal);
}


void mn89304_vga_device::palette_update()
{
	// 4bpp RAMDAC
	for (int i = 0; i < 256; i++)
	{
		set_pen_color(
			i,
			pal4bit(vga.dac.color[3*(i & vga.dac.mask) + 0]),
			pal4bit(vga.dac.color[3*(i & vga.dac.mask) + 1]),
			pal4bit(vga.dac.color[3*(i & vga.dac.mask) + 2])
		);
	}
}

uint16_t mn89304_vga_device::offset()
{
	// TODO: translate as vga.crtc.offset calc
	return svga_device::offset() << 3;
}

/*
 *
 * MN89306 overrides (landhigha)
 *
 */

mn89306_vga_device::mn89306_vga_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: mn89304_vga_device(mconfig, MN89306_VGA, tag, owner, clock)
{
	m_crtc_space_config = address_space_config("crtc_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(mn89306_vga_device::crtc_map), this));
	m_gc_space_config = address_space_config("gc_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(mn89306_vga_device::gc_map), this));
	m_seq_space_config = address_space_config("sequencer_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(mn89306_vga_device::sequencer_map), this));
}

void mn89306_vga_device::device_start()
{
	mn89304_vga_device::device_start();

	save_item(NAME(m_cr19));
	save_item(NAME(m_cr1a));
	save_item(NAME(m_sr08));
	save_item(NAME(m_sr13));

	save_item(NAME(m_gr42));
	save_item(NAME(m_gr45));
	save_item(NAME(m_gr48));
	save_item(NAME(m_gr4a));
}

void mn89306_vga_device::device_reset()
{
	mn89304_vga_device::device_reset();

	m_cr19 = m_cr1a = 0;
	m_sr08 = m_sr13 = 0;
}

void mn89306_vga_device::crtc_map(address_map &map)
{
	mn89304_vga_device::crtc_map(map);
	map(0x19, 0x19).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOG("CR19: read\n");
			return m_cr19;
		}),
		NAME([this] (offs_t offset, u8 data) {
			if (data)
				LOG("CR19: write %02x\n", data);
			m_cr19 = data;
		})
	);
	map(0x1a, 0x1a).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOG("CR1A: read\n");
			return m_cr1a;
		}),
		NAME([this] (offs_t offset, u8 data) {
			if (data != 1)
				LOG("CR1A: write %02x\n", data);
			m_cr1a = data;
			// TODO: landhigha *enables* CRTC protect enable then tries to set it up anyway
			// Either the setup writes are actually debug red herring and the thing is expected to be
			// auto done thru strapping instead, or this is some kind of redirection for the LCD ...
			vga.crtc.protect_enable = 0;
		})
	);
}

void mn89306_vga_device::gc_map(address_map &map)
{
	mn89304_vga_device::gc_map(map);

	// clearly uses all 8 bits for fill param
	map(0x00, 0x00).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.set_reset & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.set_reset = data & 0xff;
		})
	);

	// bit 7: XGA busy flag
	map(0x40, 0x40).lrw8(
		NAME([] () { return 0; }),
		NAME([this] (offs_t offset, u8 data) {
			trigger_xga_draw(data);
		})
	);

	// source address for GR40 = 31
	map(0x42, 0x44).lw8(NAME([this] (offs_t offset, u8 data) {
		m_gr42[offset] = data;
	}));
	// destination address
	map(0x45, 0x47).lw8(NAME([this] (offs_t offset, u8 data) {
		m_gr45[offset] = data;
	}));
	// width
	map(0x48, 0x49).lw8(NAME([this] (offs_t offset, u8 data) {
		m_gr48[offset] = data;
	}));
	// height
	map(0x4a, 0x4b).lw8(NAME([this] (offs_t offset, u8 data) {
		m_gr4a[offset] = data;
	}));
	// zeroed at startup
	map(0x4c, 0x4c).lw8(NAME([this] (offs_t offset, u8 data) {
		LOGMASKED(LOG_XGA, "GR4C: %02x\n", data);
	}));
	map(0x4d, 0x4d).lw8(NAME([this] (offs_t offset, u8 data) {
		LOGMASKED(LOG_XGA, "GR4D: %02x\n", data);
	}));
	// wrote once with 0x40 at startup
	map(0x4e, 0x4e).lw8(NAME([this] (offs_t offset, u8 data) {
		LOGMASKED(LOG_XGA, "GR4E: %02x\n", data);
	}));
	// some flag (0x08 for GR40 = 0x01, 0x00 for GR40 = 0x31)
	map(0x52, 0x52).lw8(NAME([this] (offs_t offset, u8 data) {
		LOGMASKED(LOG_XGA, "GR52: %02x\n", data);
	}));
}

void mn89306_vga_device::sequencer_map(address_map &map)
{
	mn89304_vga_device::sequencer_map(map);
	// SR06 bit 0: extension unlock?
	// SR08: bits 7-4 selects lower part of bank, bits 3-0 always 1?
	map(0x08, 0x08).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOG("SR08: read\n");
			return m_sr08;
		}),
		NAME([this] (offs_t offset, u8 data) {
			m_sr08 = data;
			LOG("SR08 %02x\n", data);
			svga.bank_w = (BIT(m_sr08, 4, 2) & 3) | (BIT(m_sr13, 6, 2) << 2);
		})
	);
	// SR13: bits 7-6 selects upper part of bank (game sets either 0x41 or 0x81)
	map(0x13, 0x13).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOG("SR13: read\n");
			return m_sr13;
		}),
		NAME([this] (offs_t offset, u8 data) {
			m_sr13 = data;
			LOG("SR13 %02x\n", data);
			svga.bank_w = (BIT(m_sr08, 4, 2) & 3) | (BIT(m_sr13, 6, 2) << 2);
		})
	);
	map(0x1c, 0x1c).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOG("SR1C: read\n");

			return m_sr1c;
		}),
		NAME([this] (offs_t offset, u8 data) {
			m_sr1c = data;
			// HACK: landhigha keeps sync_en disabled even after setting V blank end
			// program writes SR1C = 0 SR20 = 0xff SR1C = 4 before proceeding with XGA transfers.
			vga.crtc.sync_en = BIT(data, 2);
			// it also wants to really draw in 640x480 (display end goes at 224, half frame control?)
			vga.crtc.vert_disp_end = vga.crtc.vert_blank_start;
			// and line compare bit 8 must be from somewhere ...
			vga.crtc.line_compare |= 0x100;
			LOG("SR1C: write %02x (LCD sync? %d)\n", data, BIT(data, 2));
			recompute_params();
		})
	);
}

// landhigha uses mode 0 25 MHz path
// raw values produces a 640x224
void mn89306_vga_device::recompute_params()
{
	u8 xtal_select = (vga.miscellaneous_output & 0x0c) >> 2;
	int xtal;

	switch(xtal_select & 3)
	{
		case 0: xtal = XTAL(25'174'800).value() / 1; break;
		case 1: xtal = XTAL(28'636'363).value() / 1; break;
		case 2:
		default:
			throw emu_fatalerror("MN89306: setup ext. clock select");
	}

	recompute_params_clock(1, xtal);
}

// sets 0x28,
uint16_t mn89306_vga_device::offset()
{
	return vga.crtc.offset << 4;
}

// sets 0x9600, transfers wants it to be shifted by 3 (4b000)
uint32_t mn89306_vga_device::latch_start_addr()
{
	return vga.crtc.start_addr_latch << 3;
}

// landhigha uses a regular banked VGA space
// TODO: reading may really happen with the other nibble
uint8_t mn89306_vga_device::mem_r(offs_t offset)
{
	return svga_device::mem_linear_r(offset + (svga.bank_w) * 0x20000);
}

void mn89306_vga_device::mem_w(offs_t offset, uint8_t data)
{
	svga_device::mem_linear_w(offset + (svga.bank_w) * 0x20000, data);
}

// 2 operands 16 ROPs, with pattern/monochrome expansions (that landhigha doesn't seem to use)
// -xxx ---- parameter
// -000 ---- fill
// -011 ---- BitBlt
// -100 ---- <unknown, during gameplay>
// ---- ---x draw trigger
void mn89306_vga_device::trigger_xga_draw(u8 cr40)
{
	LOGMASKED(LOG_XGA, "=== Draw %02x\n", cr40);
	if (!BIT(cr40, 0))
	{
		LOG("Warning: CR40 write with %02x\n", cr40);
		return;
	}

	const u32 raw_src = (m_gr42[2] << 16) | (m_gr42[1] << 8) | m_gr42[0];
	const u32 raw_dst = (m_gr45[2] << 16) | (m_gr45[1] << 8) | m_gr45[0];

	const u16 raw_width  = (m_gr48[1] << 8) | m_gr48[0];
	const u16 raw_height = (m_gr4a[1] << 8) | m_gr4a[0];

	LOGMASKED(LOG_XGA, "\traw: %06x %06x %04x %04x\n", raw_src, raw_dst, raw_width, raw_height);

	const u32 src_addr = raw_src & 0x1f'ffff;
	const u32 dst_addr = raw_dst & 0x1f'ffff;
	const u16 width  = raw_width & 0x3ff;
	const u16 height = raw_height & 0x3ff;
	const u16 dst_pitch = 0x28 << 4;

	switch(cr40 & 0x70)
	{
		case 0x00:
		{
			const u8 fill_pen = vga.gc.set_reset;
			// TODO: figure out why bars on plane select gets some (ignored) width 0 calls
			// (ignored? minimum fill = 1? Special meaning?)
			LOGMASKED(LOG_XGA, "\tFill %02x: %06x %d x %d\n", fill_pen, dst_addr, width, height);

			for (int y = 0; y < height; y++)
			{
				const u32 dst_y = dst_addr + y * dst_pitch;

				for (int x = 0; x < width; x++)
				{
					mem_linear_w((dst_y + x) & 0x1f'ffff, fill_pen);
				}
			}
			break;
		}
		case 0x30:
		{
			LOGMASKED(LOG_XGA, "\tBitBlt: %06x -> %06x %d x %d\n", src_addr, dst_addr, width, height);

			for (int y = 0; y < height; y++)
			{
				const u32 src_y = raw_src + y * width;
				const u32 dst_y = dst_addr + y * dst_pitch;

				for (int x = 0; x < width; x++)
				{
					const u8 res = mem_linear_r((src_y + x) & 0x1f'ffff);
					mem_linear_w((dst_y + x) & 0x1f'ffff, res);
				}
			}

			break;
		}
		default:
			// uses 0x41 during gameplay
			LOGMASKED(LOG_XGA, "\tUnknown type!\n");
			break;
	}
	//machine().debug_break();
}
