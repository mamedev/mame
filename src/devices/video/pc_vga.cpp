// license:BSD-3-Clause
// copyright-holders:Nathan Woods, Peter Trauner, Angelo Salese
/**************************************************************************************************

Video Graphics Adapter (VGA) section

TODO:
- https://github.com/mamedev/mame/issues/12068
- MAME 0.01: fix -novesa 92 Hz refresh rate bug. Sets mode 13h thru Allegro then overlays with
  a peculiar setup to obtain either 224x288 or 256x256 modes, regardless of -scanlines being set
  or not.

Notes:
- The VGA standard is compatible with MDA, CGA, Hercules, EGA
  (MDA, EGA, Hercules not real register compatible)
- several vga cards drive also MDA, CGA, EGA monitors, some vga cards have register compatible
  MDA, CGA, Hercules modes;
- SVGA is not a real interface but more like an overlay of the VGA standard that individual
  manufacturers put together and which eventually became the VESA consortium.
  It has incidentally a couple points in common across families but it's otherwise mostly a
  commercial naming rather than a real physical change over the bus slot.
  In the end we may not even need this extra device but rather move "SVGA mode"
  responsibility to RAMDACs.

References:
- http://www.osdever.net/FreeVGA/vga/vga.htm
- https://wiki.osdev.org/VGA_Hardware

ROM declarations (move to pc_vga_oak):

(oti 037 chip)
ROM_LOAD("oakvga.bin", 0xc0000, 0x8000, CRC(318c5f43) SHA1(2aeb6cf737fd87dfd08c9f5b5bc421fcdbab4ce9) )

***************************************************************************************************/

#include "emu.h"
#include "pc_vga.h"

#include "screen.h"

// screen setup changes, sorta akin to how an OSSC would print one.
// So stick to ~5 seconds, popmessage timing gymnastic not enough,
// user positioning corner & prettier (separate) UI box TBD.
#define LIVE_CRTC_SETUP 0
#include "ui/uimain.h"

#define LOG_WARN      (1U << 1)
#define LOG_REGS      (1U << 2) // deprecated
#define LOG_DSW       (1U << 3) // Input sense at $3c2
#define LOG_CRTC      (1U << 4) // CRTC setups with monitor geometry

#define VERBOSE (LOG_GENERAL | LOG_WARN)
//#define LOG_OUTPUT_FUNC osd_printf_info
#include "logmacro.h"

#define LOGWARN(...)           LOGMASKED(LOG_WARN, __VA_ARGS__)
#define LOGREGS(...)           LOGMASKED(LOG_REGS, __VA_ARGS__)
#define LOGDSW(...)            LOGMASKED(LOG_DSW, __VA_ARGS__)
#define LOGCRTC(...)           LOGMASKED(LOG_CRTC, __VA_ARGS__)


/***************************************************************************

    Generic VGA

***************************************************************************/
// device type definition
DEFINE_DEVICE_TYPE(VGA, vga_device, "vga", "VGA")

vga_device::vga_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_video_interface(mconfig, *this)
	, device_palette_interface(mconfig, *this)
	, device_memory_interface(mconfig, *this)
	, vga(*this)
	, m_input_sense(*this, "VGA_SENSE")
	, m_vsync_cb(*this)
{
	m_main_if_space_config = address_space_config("io_regs", ENDIANNESS_LITTLE, 8, 4, 0, address_map_constructor(FUNC(vga_device::io_3bx_3dx_map), this));
	m_crtc_space_config = address_space_config("crtc_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(vga_device::crtc_map), this));
	m_gc_space_config = address_space_config("gc_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(vga_device::gc_map), this));
	m_seq_space_config = address_space_config("sequencer_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(vga_device::sequencer_map), this));
	m_atc_space_config = address_space_config("attribute_regs", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(vga_device::attribute_map), this));
}

vga_device::vga_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: vga_device(mconfig, VGA, tag, owner, clock)
{
}

// zero everything, keep vtbls
void vga_device::zero()
{
	memset(vga.pens, 0, sizeof(vga.pens));
	vga.miscellaneous_output = 0;
	vga.feature_control = 0;
	memset(&vga.sequencer, 0, sizeof(vga.sequencer));
	memset(&vga.crtc, 0, sizeof(vga.crtc));
	memset(&vga.gc, 0, sizeof(vga.gc));
	memset(&vga.attribute, 0, sizeof(vga.attribute));
	memset(&vga.dac, 0, sizeof(vga.dac));
	memset(&vga.oak, 0, sizeof(vga.oak));
}

device_memory_interface::space_config_vector vga_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(MAIN_IF_REG, &m_main_if_space_config),
		std::make_pair(CRTC_REG, &m_crtc_space_config),
		std::make_pair(GC_REG, &m_gc_space_config),
		std::make_pair(SEQ_REG, &m_seq_space_config),
		std::make_pair(ATC_REG, &m_atc_space_config)
	};
}

void vga_device::device_start()
{
	zero();

	for (int i = 0; i < 0x100; i++)
		set_pen_color(i, 0, 0, 0);

	// Avoid an infinite loop when displaying.  0 is not possible anyway.
	vga.crtc.maximum_scan_line = 1;

	// copy over interfaces
	vga.memory = std::make_unique<uint8_t []>(vga.svga_intf.vram_size);
	memset(&vga.memory[0], 0, vga.svga_intf.vram_size);
	save_pointer(NAME(vga.memory), vga.svga_intf.vram_size);
	save_item(NAME(vga.pens));
	save_item(NAME(m_ioas));

	save_item(NAME(vga.miscellaneous_output));
	save_item(NAME(vga.feature_control));

	save_item(NAME(vga.sequencer.index));
	save_item(NAME(vga.sequencer.data));
	save_item(NAME(vga.sequencer.map_mask));
	save_item(NAME(vga.sequencer.char_sel.A));
	save_item(NAME(vga.sequencer.char_sel.B));
	save_item(NAME(vga.sequencer.char_sel.base));

	save_item(NAME(vga.crtc.index));
	save_item(NAME(vga.crtc.data));
	save_item(NAME(vga.crtc.horz_total));
	save_item(NAME(vga.crtc.horz_disp_end));
	save_item(NAME(vga.crtc.horz_blank_start));
	save_item(NAME(vga.crtc.horz_retrace_start));
	save_item(NAME(vga.crtc.horz_retrace_skew));
	save_item(NAME(vga.crtc.horz_retrace_end));
	save_item(NAME(vga.crtc.disp_enable_skew));
	save_item(NAME(vga.crtc.evra));
	save_item(NAME(vga.crtc.vert_total));
	save_item(NAME(vga.crtc.vert_disp_end));
	save_item(NAME(vga.crtc.vert_retrace_start));
	save_item(NAME(vga.crtc.vert_retrace_end));
	save_item(NAME(vga.crtc.vert_blank_start));
	save_item(NAME(vga.crtc.line_compare));
	save_item(NAME(vga.crtc.cursor_addr));
	save_item(NAME(vga.crtc.byte_panning));
	save_item(NAME(vga.crtc.preset_row_scan));
	save_item(NAME(vga.crtc.scan_doubling));
	save_item(NAME(vga.crtc.maximum_scan_line));
	save_item(NAME(vga.crtc.cursor_enable));
	save_item(NAME(vga.crtc.cursor_scan_start));
	save_item(NAME(vga.crtc.cursor_skew));
	save_item(NAME(vga.crtc.cursor_scan_end));
	save_item(NAME(vga.crtc.start_addr));
	save_item(NAME(vga.crtc.start_addr_latch));
	save_item(NAME(vga.crtc.protect_enable));
	save_item(NAME(vga.crtc.bandwidth));
	save_item(NAME(vga.crtc.offset));
	save_item(NAME(vga.crtc.word_mode));
	save_item(NAME(vga.crtc.dw));
	save_item(NAME(vga.crtc.div4));
	save_item(NAME(vga.crtc.underline_loc));
	save_item(NAME(vga.crtc.vert_blank_end));
	save_item(NAME(vga.crtc.sync_en));
	save_item(NAME(vga.crtc.aw));
	save_item(NAME(vga.crtc.div2));
	save_item(NAME(vga.crtc.sldiv));
	save_item(NAME(vga.crtc.map14));
	save_item(NAME(vga.crtc.map13));
	save_item(NAME(vga.crtc.irq_clear));
	save_item(NAME(vga.crtc.irq_disable));
	save_item(NAME(vga.crtc.irq_latch));
	save_item(NAME(vga.crtc.no_wrap));

	save_item(NAME(vga.gc.index));
	save_item(NAME(vga.gc.latch));
	save_item(NAME(vga.gc.set_reset));
	save_item(NAME(vga.gc.enable_set_reset));
	save_item(NAME(vga.gc.color_compare));
	save_item(NAME(vga.gc.logical_op));
	save_item(NAME(vga.gc.rotate_count));
	save_item(NAME(vga.gc.shift256));
	save_item(NAME(vga.gc.shift_reg));
	save_item(NAME(vga.gc.read_map_sel));
	save_item(NAME(vga.gc.read_mode));
	save_item(NAME(vga.gc.write_mode));
	save_item(NAME(vga.gc.color_dont_care));
	save_item(NAME(vga.gc.bit_mask));
	save_item(NAME(vga.gc.alpha_dis));
	save_item(NAME(vga.gc.memory_map_sel));
	save_item(NAME(vga.gc.host_oe));
	save_item(NAME(vga.gc.chain_oe));

	save_item(NAME(vga.attribute.index));
	save_item(NAME(vga.attribute.data));
	save_item(NAME(vga.attribute.state));
	save_item(NAME(vga.attribute.prot_bit));
	save_item(NAME(vga.attribute.pel_shift));
	save_item(NAME(vga.attribute.pel_shift_latch));

	save_item(NAME(vga.dac.read_index));
	save_item(NAME(vga.dac.write_index));
	save_item(NAME(vga.dac.mask));
	save_item(NAME(vga.dac.read));
	save_item(NAME(vga.dac.state));
	save_item(NAME(vga.dac.color));
	save_item(NAME(vga.dac.dirty));
	save_item(NAME(vga.dac.loading));

	m_vblank_timer = timer_alloc(FUNC(vga_device::vblank_timer_cb), this);
}

void vga_device::device_reset()
{
	/* clear out the VGA structure */
	memset(vga.pens, 0, sizeof(vga.pens));
	vga.miscellaneous_output = 0;
	m_ioas = false;
	vga.feature_control = 0;
	vga.sequencer.index = 0;
	memset(vga.sequencer.data, 0, sizeof(vga.sequencer.data));
	vga.crtc.index = 0;
	memset(vga.crtc.data, 0, sizeof(vga.crtc.data));
	vga.gc.index = 0;
	memset(vga.gc.latch, 0, sizeof(vga.gc.latch));
	memset(&vga.attribute, 0, sizeof(vga.attribute));
	memset(&vga.dac, 0, sizeof(vga.dac));
	memset(&vga.cursor, 0, sizeof(vga.cursor));
	memset(&vga.oak, 0, sizeof(vga.oak));

	vga.gc.memory_map_sel = 0x3; /* prevent xtbios excepting vga ram as system ram */
/* amstrad pc1640 bios relies on the position of
   the video memory area,
   so I introduced the reset to switch to b8000 area */
	vga.sequencer.data[4] = 0;

	/* TODO: real defaults */
	vga.crtc.line_compare = 0x3ff;
	/* skeleton/indiana.cpp boot PROM doesn't set this and assumes it's 0xff */
	vga.dac.mask = 0xff;
}

/**************************************
 *
 * Main I/O space
 *
 *************************************/

// A bare minimum VGA installs 3 main I/O areas, a fixed one at $3c0 and a moveable one at $3b0-$3bb
// (for MDA compatibility) and $3d0-$3df. $3bc-$3bf is canonically assigned to LPT3 in an IBM machine.
void vga_device::io_map(address_map &map)
{
	map.unmap_value_high();
//  map(0x00, 0x0b).view(m_ioas_3bx_view);
//  m_ioas_3bx_view[0](0x00, 0x0b).m(FUNC(vga_device::io_3bx_3dx_map));
//  m_ioas_3bx_view[1](0x00, 0x0b).unmaprw();
	map(0x00, 0x0b).lrw8(
		NAME([this] (offs_t offset) {
			if (m_ioas == false)
				return space(MAIN_IF_REG).read_byte(offset);
			return (u8)space().unmap();
		}),
		NAME([this] (offs_t offset, u8 data) {
			if (m_ioas == false)
			{
				space(MAIN_IF_REG).write_byte(offset, data);
			}
		})
	);

	map(0x10, 0x1f).m(FUNC(vga_device::io_3cx_map));

//  map(0x20, 0x2f).view(m_ioas_3dx_view);
//  m_ioas_3dx_view[0](0x20, 0x2f).unmaprw();
//  m_ioas_3dx_view[1](0x20, 0x2f).m(FUNC(vga_device::io_3bx_3dx_map));
	map(0x20, 0x2f).lrw8(
		NAME([this] (offs_t offset) {
			if (m_ioas == true)
				return space(MAIN_IF_REG).read_byte(offset);
			return (u8)space().unmap();
		}),
		NAME([this] (offs_t offset, u8 data) {
			if (m_ioas == true)
			{
				space(MAIN_IF_REG).write_byte(offset, data);
			}
		})
	);
}

void vga_device::io_3bx_3dx_map(address_map &map)
{
	map(0x04, 0x04).rw(FUNC(vga_device::crtc_address_r), FUNC(vga_device::crtc_address_w));
	map(0x05, 0x05).rw(FUNC(vga_device::crtc_data_r), FUNC(vga_device::crtc_data_w));
	map(0x0a, 0x0a).rw(FUNC(vga_device::input_status_1_r), FUNC(vga_device::feature_control_w));
	// TODO: move these to indicated subclasses
	map(0x08, 0x08).lr8(
		NAME([this] (offs_t offset) {
			LOG("VGA: 0x3d8 read %s\n", machine().describe_context());
			// TODO: PC-200 reads back CGA register here, everything else returns open bus OR CGA emulation of register 0x3d8
			return 0;
		})
	);
	map(0x0f, 0x0f).lr8(
		NAME([this] (offs_t offset) {
			LOG("VGA: 0x3df \"oak test\" read %s\n", machine().describe_context());
			/* oak test */
			//return 0;
			/* pega bios on/off */
			return 0x80;
		})
	);
}

void vga_device::io_3cx_map(address_map &map)
{
	map(0x00, 0x00).rw(FUNC(vga_device::atc_address_r), FUNC(vga_device::atc_address_data_w));
	// NOTE: netbsd VESAFindIsaDevice test ask for write to 0x3c1 to act as write to 0x3c0
	map(0x01, 0x01).rw(FUNC(vga_device::atc_data_r), FUNC(vga_device::atc_address_data_w));
	map(0x02, 0x02).rw(FUNC(vga_device::input_status_0_r), FUNC(vga_device::miscellaneous_output_w));
//  map(0x03, 0x03).w(FUNC(vga_device::wakeup_w));
	map(0x04, 0x04).rw(FUNC(vga_device::sequencer_address_r), FUNC(vga_device::sequencer_address_w));
	map(0x05, 0x05).rw(FUNC(vga_device::sequencer_data_r), FUNC(vga_device::sequencer_data_w));
	map(0x06, 0x06).rw(FUNC(vga_device::ramdac_mask_r), FUNC(vga_device::ramdac_mask_w));
	map(0x07, 0x07).rw(FUNC(vga_device::ramdac_state_r), FUNC(vga_device::ramdac_read_index_w));
	map(0x08, 0x08).rw(FUNC(vga_device::ramdac_write_index_r), FUNC(vga_device::ramdac_write_index_w));
	map(0x09, 0x09).rw(FUNC(vga_device::ramdac_data_r), FUNC(vga_device::ramdac_data_w));
	map(0x0a, 0x0a).r(FUNC(vga_device::feature_control_r));
	map(0x0c, 0x0c).r(FUNC(vga_device::miscellaneous_output_r));
	map(0x0e, 0x0e).rw(FUNC(vga_device::gc_address_r), FUNC(vga_device::gc_address_w));
	map(0x0f, 0x0f).rw(FUNC(vga_device::gc_data_r), FUNC(vga_device::gc_data_w));
	// TODO: doesn't belong here
	map(0x03, 0x03).lrw8(
		NAME([this] (offs_t offset) {
			return vga.oak.reg;
		}),
		NAME([this] (offs_t offset, u8 data) {
			vga.oak.reg = data;
		})
	);
}

/**************************************
 *
 * 3bx/3dx implementation
 *
 *************************************/

u8 vga_device::crtc_address_r(offs_t offset)
{
	return vga.crtc.index;
}

void vga_device::crtc_address_w(offs_t offset, u8 data)
{
	vga.crtc.index = data;
}

u8 vga_device::crtc_data_r(offs_t offset)
{
	return space(CRTC_REG).read_byte(vga.crtc.index);
}

void vga_device::crtc_data_w(offs_t offset, u8 data)
{
	vga.crtc.data[vga.crtc.index] = data;
	space(CRTC_REG).write_byte(vga.crtc.index, data);
}

u8 vga_device::input_status_1_r(offs_t offset)
{
	u8 res = 0;
	u8 hsync, vsync;
	vga.attribute.state = 0;

	// TODO: calculate hsync properly
	hsync = screen().hblank() & 1;
	vsync = vga_vsync(); //screen().vblank() & 1;

	res |= (hsync | vsync) & 1; // DD - display disable register
	res |= (vsync & 1) << 3; // VRetrace register

	/* ega diagnostic readback enough for oak bios */
	// TODO: move to OAK
	switch (vga.attribute.data[0x12]&0x30) {
	case 0:
		if (vga.attribute.data[0x11]&1)
			res |= 0x10;
		if (vga.attribute.data[0x11]&4)
			res |= 0x20;
		break;
	case 0x10:
		res |= (vga.attribute.data[0x11]&0x30);
		break;
	case 0x20:
		if (vga.attribute.data[0x11]&2)
			res |= 0x10;
		if (vga.attribute.data[0x11]&8)
			res |= 0x20;
		break;
	case 0x30:
		res |= (vga.attribute.data[0x11]&0xc0)>>2;
		break;
	}

	return res;
}

void vga_device::feature_control_w(offs_t offset, u8 data)
{
	vga.feature_control = data;
}

/**************************************
 *
 * 3cx implementation
 *
 *************************************/

u8 vga_device::atc_address_r(offs_t offset)
{
	return vga.attribute.index;
}

u8 vga_device::atc_data_r(offs_t offset)
{
	return space(ATC_REG).read_byte(vga.attribute.index);
}

void vga_device::atc_address_data_w(offs_t offset, u8 data)
{
	if (vga.attribute.state == 0)
	{
		vga.attribute.index = data;
	}
	else
	{
		space(ATC_REG).write_byte(vga.attribute.index, data);
	}

	vga.attribute.state = !vga.attribute.state;
}

u8 vga_device::input_status_0_r(offs_t offset)
{
	u8 res = 0x60; // is VGA
	const u8 sense_bit = (3 - (vga.miscellaneous_output >> 2)) & 3;
	LOGDSW("Reading sense bit %d\n", sense_bit);
	if(BIT(m_input_sense->read(), sense_bit))
		res |= 0x10;
	res |= vga.crtc.irq_latch << 7;
	return res;
}

void vga_device::miscellaneous_output_w(offs_t offset, u8 data)
{
	vga.miscellaneous_output = data;
	recompute_params();
	m_ioas = bool(BIT(data, 0));
}

u8 vga_device::sequencer_address_r(offs_t offset)
{
	return vga.sequencer.index;
}

u8 vga_device::sequencer_data_r(offs_t offset)
{
	return space(SEQ_REG).read_byte(vga.sequencer.index);
}

void vga_device::sequencer_address_w(offs_t offset, u8 data)
{
	vga.sequencer.index = data;
}

void vga_device::sequencer_data_w(offs_t offset, u8 data)
{
	// TODO: temporary cheat for read-back
	vga.sequencer.data[vga.sequencer.index] = data;
	space(SEQ_REG).write_byte(vga.sequencer.index, data);
}

u8 vga_device::ramdac_mask_r(offs_t offset)
{
	return vga.dac.mask;
}

u8 vga_device::ramdac_state_r(offs_t offset)
{
	return (vga.dac.read) ? 3 : 0;
}

u8 vga_device::ramdac_write_index_r(offs_t offset)
{
	return vga.dac.write_index;
}

u8 vga_device::ramdac_data_r(offs_t offset)
{
	u8 res = space().unmap();
	if (vga.dac.read)
	{
		switch (vga.dac.state++)
		{
			case 0:
				res = vga.dac.color[3*vga.dac.read_index];
				break;
			case 1:
				res = vga.dac.color[3*vga.dac.read_index + 1];
				break;
			case 2:
				res = vga.dac.color[3*vga.dac.read_index + 2];
				break;
		}

		if (vga.dac.state == 3)
		{
			vga.dac.state = 0;
			vga.dac.read_index++;
		}
	}
	return res;
}

u8 vga_device::feature_control_r(offs_t offset)
{
	return vga.feature_control;
}

u8 vga_device::miscellaneous_output_r(offs_t offset)
{
	return vga.miscellaneous_output;
}

u8 vga_device::gc_address_r(offs_t offset)
{
	return vga.gc.index;
}

u8 vga_device::gc_data_r(offs_t offset)
{
	return space(GC_REG).read_byte(vga.gc.index);
}


void vga_device::ramdac_mask_w(offs_t offset, u8 data)
{
	vga.dac.mask = data;
	vga.dac.dirty = 1;
}

void vga_device::ramdac_read_index_w(offs_t offset, u8 data)
{
	vga.dac.read_index = data;
	vga.dac.state = 0;
	vga.dac.read = 1;
}

void vga_device::ramdac_write_index_w(offs_t offset, u8 data)
{
	vga.dac.write_index = data;
	vga.dac.state = 0;
	vga.dac.read = 0;
}

void vga_device::ramdac_data_w(offs_t offset, u8 data)
{
	if (!vga.dac.read)
	{
		vga.dac.loading[vga.dac.state] = data;
		vga.dac.state++;

		if (vga.dac.state==3)
		{
			vga.dac.color[3*vga.dac.write_index] = vga.dac.loading[0];
			vga.dac.color[3*vga.dac.write_index+1] = vga.dac.loading[1];
			vga.dac.color[3*vga.dac.write_index+2] = vga.dac.loading[2];
			vga.dac.dirty = 1;
			vga.dac.state = 0;
			vga.dac.write_index++;
		}
	}
}

void vga_device::gc_address_w(offs_t offset, u8 data)
{
	vga.gc.index=data;
}

void vga_device::gc_data_w(offs_t offset, u8 data)
{
	space(GC_REG).write_byte(vga.gc.index, data);
}


/**************************************
 *
 * CRTC
 *
 *************************************/

void vga_device::crtc_map(address_map &map)
{
	map(0x00, 0x00).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.horz_total & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			// doom (DOS) tries to write to protected regs
			LOGCRTC("CR00 H total %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_total = (vga.crtc.horz_total & ~0xff) | (data & 0xff);
			LOGCRTC("%04d\n", vga.crtc.horz_total);
			recompute_params();
		})
	);
	map(0x01, 0x01).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.horz_disp_end & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR01 H display end %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_disp_end = (vga.crtc.horz_disp_end & ~0xff) | (data & 0xff);
			LOGCRTC("%04d\n", vga.crtc.horz_disp_end);
			recompute_params();
		})
	);
	map(0x02, 0x02).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.horz_blank_start & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR02 H start blank %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_blank_start = (vga.crtc.horz_blank_start & ~0xff) | (data & 0xff);
			LOGCRTC("%04d\n", vga.crtc.horz_blank_start);
		})
	);
	map(0x03, 0x03).lrw8(
		NAME([this](offs_t offset) {
			u8 res = vga.crtc.horz_blank_end & 0x1f;
			res   |= (vga.crtc.disp_enable_skew & 3) << 5;
			res   |= (vga.crtc.evra & 1) << 7;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR03 H blank end %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_blank_end &= ~0x1f;
			vga.crtc.horz_blank_end |= data & 0x1f;
			vga.crtc.disp_enable_skew = (data & 0x60) >> 5;
			vga.crtc.evra = BIT(data, 7);
			LOGCRTC("%04d evra %d display enable skew %01x\n", vga.crtc.horz_blank_end, vga.crtc.evra, vga.crtc.disp_enable_skew);
		})
	);
	map(0x04, 0x04).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.horz_retrace_start & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR04 H retrace start %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_retrace_start = (vga.crtc.horz_retrace_start & ~0xff) | (data & 0xff);
			LOGCRTC("%04d\n", vga.crtc.horz_retrace_start);
		})
	);
	map(0x05, 0x05).lrw8(
		NAME([this](offs_t offset) {
			u8 res = (vga.crtc.horz_blank_end & 0x20) << 2;
			res   |= (vga.crtc.horz_retrace_skew & 3) << 5;
			res   |= (vga.crtc.horz_retrace_end & 0x1f);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR05 H blank end %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.horz_blank_end &= ~0x20;
			vga.crtc.horz_blank_end |= ((data & 0x80) >> 2);
			vga.crtc.horz_retrace_skew = ((data & 0x60) >> 5);
			vga.crtc.horz_retrace_end = (vga.crtc.horz_retrace_end & ~0x1f) | (data & 0x1f);
			LOGCRTC("%04d retrace skew %01d retrace end %02d\n"
				, vga.crtc.horz_blank_end
				, vga.crtc.horz_retrace_skew
				, vga.crtc.horz_retrace_end
			);
		})
	);
	map(0x06, 0x06).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.vert_total & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			LOGCRTC("CR06 V total %02x %s", data, vga.crtc.protect_enable ? "P?\n" : "-> ");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.vert_total &= ~0xff;
			vga.crtc.vert_total |= data & 0xff;
			LOGCRTC("%04d\n", vga.crtc.vert_total);
			recompute_params();
		})
	);
	// Overflow Register
	map(0x07, 0x07).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.line_compare & 0x100) >> 4;
			res    |= (vga.crtc.vert_retrace_start & 0x200) >> 2;
			res    |= (vga.crtc.vert_disp_end & 0x200) >> 3;
			res    |= (vga.crtc.vert_total & 0x200) >> 4;
			res    |= (vga.crtc.vert_blank_start & 0x100) >> 5;
			res    |= (vga.crtc.vert_retrace_start & 0x100) >> 6;
			res    |= (vga.crtc.vert_disp_end & 0x100) >> 7;
			res    |= (vga.crtc.vert_total & 0x100) >> 8;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.line_compare       &= ~0x100;
			vga.crtc.line_compare       |= ((data & 0x10) << (8-4));
			LOGCRTC("CR07 Overflow %02x -> line compare %04d %s", data, vga.crtc.line_compare, vga.crtc.protect_enable ? "P?\n" : "");
			if(vga.crtc.protect_enable)
				return;
			vga.crtc.vert_total         &= ~0x300;
			vga.crtc.vert_retrace_start &= ~0x300;
			vga.crtc.vert_disp_end      &= ~0x300;
			vga.crtc.vert_blank_start   &= ~0x100;
			vga.crtc.vert_retrace_start |= ((data & 0x80) << (9-7));
			vga.crtc.vert_disp_end      |= ((data & 0x40) << (9-6));
			vga.crtc.vert_total         |= ((data & 0x20) << (9-5));
			vga.crtc.vert_blank_start   |= ((data & 0x08) << (8-3));
			vga.crtc.vert_retrace_start |= ((data & 0x04) << (8-2));
			vga.crtc.vert_disp_end      |= ((data & 0x02) << (8-1));
			vga.crtc.vert_total         |= ((data & 0x01) << (8-0));
			LOGCRTC("V total %04d V retrace start %04d V display end %04d V blank start %04d\n"
				, vga.crtc.vert_total
				, vga.crtc.vert_retrace_start
				, vga.crtc.vert_disp_end
				, vga.crtc.vert_blank_start
			);
			recompute_params();
		})
	);
	// Preset Row Scan Register
	map(0x08, 0x08).lrw8(
		NAME([this](offs_t offset) {
			u8 res = (vga.crtc.byte_panning & 3) << 5;
			res |= (vga.crtc.preset_row_scan & 0x1f);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.byte_panning = (data & 0x60) >> 5;
			vga.crtc.preset_row_scan = (data & 0x1f);
			LOGCRTC("CR08 Preset Row Scan %02x -> %02d byte panning %d\n"
				, data
				, vga.crtc.preset_row_scan
				, vga.crtc.byte_panning
			);
		})
	);
	// Maximum Scan Line Register
	map(0x09, 0x09).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.maximum_scan_line - 1) & 0x1f;
			res    |= (vga.crtc.scan_doubling & 1) << 7;
			res    |= (vga.crtc.line_compare & 0x200) >> 3;
			res    |= (vga.crtc.vert_blank_start & 0x200) >> 4;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.line_compare      &= ~0x200;
			vga.crtc.vert_blank_start  &= ~0x200;
			vga.crtc.scan_doubling      = ((data & 0x80) >> 7);
			vga.crtc.line_compare      |= ((data & 0x40) << (9-6));
			vga.crtc.vert_blank_start  |= ((data & 0x20) << (9-5));
			vga.crtc.maximum_scan_line  = (data & 0x1f) + 1;
			LOGCRTC("CR09 Maximum Scan Line %02x -> %02d V blank start %04d line compare %04d scan doubling %d\n"
				, data
				, vga.crtc.maximum_scan_line
				, vga.crtc.vert_blank_start
				, vga.crtc.line_compare
				, vga.crtc.scan_doubling
			);
		})
	);
	map(0x0a, 0x0a).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.cursor_scan_start & 0x1f);
			res    |= ((vga.crtc.cursor_enable & 1) ^ 1) << 5;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.cursor_enable = ((data & 0x20) ^ 0x20) >> 5;
			vga.crtc.cursor_scan_start = data & 0x1f;
		})
	);
	map(0x0b, 0x0b).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.cursor_skew & 3) << 5;
			res    |= (vga.crtc.cursor_scan_end & 0x1f);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.cursor_skew = (data & 0x60) >> 5;
			vga.crtc.cursor_scan_end = data & 0x1f;
		})
	);
	map(0x0c, 0x0d).lrw8(
		NAME([this](offs_t offset) {
			return (vga.crtc.start_addr_latch >> ((offset & 1) ^ 1) * 8) & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.start_addr_latch &= ~(0xff << (((offset & 1) ^ 1) * 8));
			vga.crtc.start_addr_latch |= (data << (((offset & 1) ^ 1) * 8));
		})
	);
	map(0x0e, 0x0f).lrw8(
		NAME([this](offs_t offset) {
			return (vga.crtc.cursor_addr >> ((offset & 1) ^ 1)*8) & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.cursor_addr &= ~(0xff << (((offset & 1) ^ 1) * 8));
			vga.crtc.cursor_addr |= (data << (((offset & 1) ^ 1) * 8));
		})
	);
	map(0x10, 0x10).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.vert_retrace_start & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.vert_retrace_start &= ~0xff;
			vga.crtc.vert_retrace_start |= data & 0xff;
			LOGCRTC("CR10 V retrace start %02x -> %04d\n", data, vga.crtc.vert_retrace_start);
		})
	);
	map(0x11, 0x11).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.protect_enable & 1) << 7;
			res    |= (vga.crtc.bandwidth & 1) << 6;
			res    |= (vga.crtc.vert_retrace_end & 0xf);
			res    |= (vga.crtc.irq_clear & 1)  << 4;
			res    |= (vga.crtc.irq_disable & 1) << 5;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.protect_enable = BIT(data, 7);
			vga.crtc.bandwidth = BIT(data, 6);
			// IRQ: Original VGA only supports this for PS/2, but clone cards may supports this on ISA too
			// see https://scalibq.wordpress.com/2022/12/06/the-myth-of-the-vertical-retrace-interrupt/
			vga.crtc.irq_disable = BIT(data, 5);
			vga.crtc.irq_clear = BIT(data, 4);
			vga.crtc.vert_retrace_end = (vga.crtc.vert_retrace_end & ~0xf) | (data & 0x0f);

			if (vga.crtc.irq_clear == 0)
			{
				vga.crtc.irq_latch = 0;
				m_vsync_cb(0);
			}

			LOGCRTC("CR11 V retrace end %02x -> %02d protect enable %d bandwidth %d irq %02x\n"
				, data
				, vga.crtc.vert_retrace_end
				, vga.crtc.protect_enable
				, vga.crtc.bandwidth
				, data & 0x30
			);
		})
	);
	map(0x12, 0x12).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.vert_disp_end & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.vert_disp_end &= ~0xff;
			vga.crtc.vert_disp_end |= data & 0xff;
			LOGCRTC("CR12 V display end %02x -> %04d\n", data, vga.crtc.vert_disp_end);
			recompute_params();
		})
	);
	map(0x13, 0x13).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.offset & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.offset &= ~0xff;
			vga.crtc.offset |= data & 0xff;
		})
	);
	map(0x14, 0x14).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.dw & 1) << 6;
			res    |= (vga.crtc.div4 & 1) << 5;
			res    |= (vga.crtc.underline_loc & 0x1f);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.dw = (data & 0x40) >> 6;
			vga.crtc.div4 = (data & 0x20) >> 5;
			vga.crtc.underline_loc = (data & 0x1f);
		})
	);
	map(0x15, 0x15).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.vert_blank_start & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.vert_blank_start &= ~0xff;
			vga.crtc.vert_blank_start |= data & 0xff;
			LOGCRTC("CR15 V blank start %02x -> %04d\n", data, vga.crtc.vert_blank_start);
		})
	);
	map(0x16, 0x16).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.vert_blank_end & 0x7f;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.vert_blank_end = (vga.crtc.vert_blank_end & ~0x7f) | (data & 0x7f);
			LOGCRTC("CR16 V blank end %02x -> %04d\n", data, vga.crtc.vert_blank_end);
		})
	);
	map(0x17, 0x17).lrw8(
		NAME([this](offs_t offset) {
			u8 res  = (vga.crtc.sync_en & 1) << 7;
			res    |= (vga.crtc.word_mode & 1) << 6;
			res    |= (vga.crtc.aw & 1) << 5;
			res    |= (vga.crtc.div2 & 1) << 3;
			res    |= (vga.crtc.sldiv & 1) << 2;
			res    |= (vga.crtc.map14 & 1) << 1;
			res    |= (vga.crtc.map13 & 1) << 0;
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			const u8 old_sync = vga.crtc.sync_en;
			vga.crtc.sync_en = BIT(data, 7);
			vga.crtc.word_mode = BIT(data, 6);
			vga.crtc.aw = BIT(data, 5);
			vga.crtc.div2 = BIT(data, 3);
			vga.crtc.sldiv = BIT(data, 2);
			vga.crtc.map14 = BIT(data, 1);
			vga.crtc.map13 = BIT(data, 0);
			if (vga.crtc.sync_en != old_sync)
				recompute_params();

			LOGCRTC("CR17 Mode control %02x -> Sync Enable %d Word/Byte %d Address Wrap select %d\n"
				, data
				, vga.crtc.sync_en
				, vga.crtc.word_mode
				, vga.crtc.aw
			);
			LOGCRTC("\tDIV2 %d Scan Line Divide %d MAP14 %d MAP13 %d\n"
				, vga.crtc.div2
				, vga.crtc.sldiv
				, vga.crtc.map14
				, vga.crtc.map13
			);
		})
	);
	map(0x18, 0x18).lrw8(
		NAME([this](offs_t offset) {
			return vga.crtc.line_compare & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.crtc.line_compare &= ~0xff;
			vga.crtc.line_compare |= data & 0xff;
			LOGCRTC("CR18 Line Compare %02x -> %04d\n", data, vga.crtc.line_compare);
		})
	);
	// TODO: (undocumented) CR22 Memory Data Latch Register (read only)
	// map(0x22, 0x22).lr8(
	// (undocumented) CR24 Attribute Controller Toggle Register (read only)
		// 0--- ---- index
		// 1--- ---- data
	map(0x24, 0x24).lr8(
		NAME([this](offs_t offset) {
			if (!machine().side_effects_disabled())
				LOG("CR24 read undocumented Attribute reg\n");
			return vga.attribute.state << 7;
		})
	);
}

/**************************************
 *
 * GC
 *
 *************************************/

void vga_device::gc_map(address_map &map)
{
	map.unmap_value_high();
	map(0x00, 0x00).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.set_reset & 0xf;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.set_reset = data & 0xf;
		})
	);
	map(0x01, 0x01).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.enable_set_reset & 0xf;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.enable_set_reset = data & 0xf;
		})
	);
	map(0x02, 0x02).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.color_compare & 0xf;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.color_compare = data & 0xf;
		})
	);
	map(0x03, 0x03).lrw8(
		NAME([this](offs_t offset) {
			return ((vga.gc.logical_op & 3) << 3) | (vga.gc.rotate_count & 7);
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.logical_op = (data & 0x18) >> 3;
			vga.gc.rotate_count = data & 7;
		})
	);
	map(0x04, 0x04).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.read_map_sel & 3;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.read_map_sel = data & 3;
		})
	);
	map(0x05, 0x05).lrw8(
		NAME([this](offs_t offset) {
			u8 res = (vga.gc.shift256 & 1) << 6;
			res |= (vga.gc.shift_reg & 1) << 5;
			res |= (vga.gc.host_oe & 1) << 4;
			res |= (vga.gc.read_mode & 1) << 3;
			res |= (vga.gc.write_mode & 3);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.shift256 = BIT(data, 6);
			vga.gc.shift_reg = BIT(data, 5);
			vga.gc.host_oe = BIT(data, 4);
			vga.gc.read_mode = BIT(data, 3);
			vga.gc.write_mode = data & 3;
			//if(data & 0x10 && vga.gc.alpha_dis)
			//  popmessage("Host O/E enabled, contact MAMEdev");
		})
	);
	map(0x06, 0x06).lrw8(
		NAME([this](offs_t offset) {
			u8 res = (vga.gc.memory_map_sel & 3) << 2;
			res |= (vga.gc.chain_oe & 1) << 1;
			res |= (vga.gc.alpha_dis & 1);
			return res;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.memory_map_sel = (data & 0xc) >> 2;
			vga.gc.chain_oe = BIT(data, 1);
			vga.gc.alpha_dis = BIT(data, 0);
			//if(data & 2 && vga.gc.alpha_dis)
			//  popmessage("Chain O/E enabled, contact MAMEdev");
		})
	);
	map(0x07, 0x07).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.color_dont_care & 0xf;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.color_dont_care = data & 0xf;
		})
	);
	map(0x08, 0x08).lrw8(
		NAME([this](offs_t offset) {
			return vga.gc.bit_mask & 0xff;
		}),
		NAME([this](offs_t offset, u8 data) {
			vga.gc.bit_mask = data & 0xff;
		})
	);
}

/**************************************
 *
 * Sequencer
 *
 *************************************/

void vga_device::sequencer_map(address_map &map)
{
	// TODO: legacy fallback trick
	map(0x00, 0xff).lr8(
		NAME([this] (offs_t offset) {
			const u8 res = vga.sequencer.data[offset];
			if (!machine().side_effects_disabled())
				LOGREGS("Reading unmapped sequencer read register [%02x] -> %02x (SVGA?)\n", offset, res);
			return res;
		})
	);
//  map(0x00, 0x00) Reset Register

	// $01 Clocking Mode
	// --x- ---- SD Screen Disable
	// ---x ---- S4 Shift Four Enable
	// ---- x--- DCR Dot Clock Rate
	// ---- -x-- SLR Shift/Load Rate
	// ---- ---x 9/8DM 9/8 Dot Mode (0 = 9 dots per character, 1 = 8 dots per character)
	map(0x01, 0x01).lw8(
		NAME([this] (offs_t offset, u8 data) {
			vga.sequencer.data[1] = data;
			recompute_params();
		})
	);
	map(0x02, 0x02).lw8(
		NAME([this] (offs_t offset, u8 data) {
			vga.sequencer.map_mask = data & 0xf;
		})
	);
	// $03 Character Map Select
	// --2- 84-- character select A
	// ---2 --84 character select B
	map(0x03, 0x03).lw8(
		NAME([this] (offs_t offset, u8 data) {
			vga.sequencer.char_sel.A = (((data & 0xc) >> 2) << 1) | ((data & 0x20) >> 5);
			vga.sequencer.char_sel.B = (((data & 0x3) >> 0) << 1) | ((data & 0x10) >> 4);
			// optimization for screen update inner loop
			vga.sequencer.char_sel.base[0] = 0x20000 + (vga.sequencer.char_sel.B * 0x2000);
			vga.sequencer.char_sel.base[1] = 0x20000 + (vga.sequencer.char_sel.A * 0x2000);
			//if(data)
			//  popmessage("Char SEL checker (%02x %02x)\n",vga.sequencer.char_sel.A,vga.sequencer.char_sel.B);
		})
	);
	// Sequencer Memory Mode Register
//  map(0x04, 0x04)
	// (undocumented) Sequencer Horizontal Character Counter Reset
	// Any write strobe to this register will lock the character generator until another write to other regs happens.
//  map(0x07, 0x07)
}

/**************************************
 *
 * Attribute (ATC)
 *
 *************************************/

/*
 * xx-- ---- <reserved>
 * --x- ---- Palette RAM address source (0) CPU access (1) ATC access
 *           \- NB: leaving to '0' will disable video output from the ATC,
 *                  and cause overscan drawing in canvas instead.
 * ---x xxxx index register
 *
 */
void vga_device::attribute_map(address_map &map)
{
	map.global_mask(0x3f);
	map.unmap_value_high();
	map(0x00, 0x0f).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[offset & 0x1f]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.data[offset & 0x1f] = data & 0x3f; })
	);
	map(0x20, 0x2f).noprw();
	// $10 Mode Control
	// x--- ---- P54S Palette Bits 5-4 Select
	// -x-- ---- 8BIT 8-bit Color Enable
	// --x- ---- PPM Pixel Panning Mode
	// ---x ---- <reserved>
	// ---- x--- BLINK Blink Enable
	// ---- -x-- LGE Line Graphics Mode
	// ---- --x- MONO Monochrome Emulation (strapping bit in most implementations)
	// ---- ---x ATGE Attribute Controller Graphics Enable
	map(0x10, 0x10).mirror(0x20).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[0x10]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.data[0x10] = data & 0xff; })
	);
	// $11 Overscan Color
	// xxxx xxxx Overscan Palette Index
	map(0x11, 0x11).mirror(0x20).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[0x11]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.data[0x11] = data & 0xff; })
	);
	// $12 Color Plane Enable
	// ---- xxxx Color Plane Enable
	// TODO: verify following three if they acts as strapping on reserved bits
	map(0x12, 0x12).mirror(0x20).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[0x12]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.data[0x12] = data & 0xff; })
	);
	// $13 Horizontal PEL shift
	// ---- xxxx Pixel Shift Count
	map(0x13, 0x13).mirror(0x20).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[0x13]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.pel_shift_latch = vga.attribute.data[0x13] = data & 0xf; })
	);
	// $14 Color Select
	// ---- xx-- Color Select 7-6
	// ---- --xx Color Select 5-4
	map(0x14, 0x14).mirror(0x20).lrw8(
		NAME([this] (offs_t offset) { return vga.attribute.data[0x14]; }),
		NAME([this] (offs_t offset, u8 data) { vga.attribute.pel_shift_latch = vga.attribute.data[0x14] = data & 0xf; })
	);
}

/**************************************
 *
 * Drawing routines
 *
 *************************************/

uint16_t vga_device::offset()
{
//  popmessage("Offset: %04x  %s %s **",vga.crtc.offset,vga.crtc.dw?"DW":"--",vga.crtc.word_mode?"BYTE":"WORD");
	if(vga.crtc.dw)
		return vga.crtc.offset << 3;
	if(vga.crtc.word_mode)
		return vga.crtc.offset << 1;
	else
		return vga.crtc.offset << 2;
}

// TODO: move this (VGA mode 13h) logic when latching not at display time
uint32_t vga_device::start_addr()
{
//  popmessage("Offset: %04x  %s %s **",vga.crtc.offset,vga.crtc.dw?"DW":"--",vga.crtc.word_mode?"BYTE":"WORD");
	if(vga.crtc.dw)
		return vga.crtc.start_addr << 2;
	if(vga.crtc.word_mode)
		return vga.crtc.start_addr << 0;
	else
		return vga.crtc.start_addr << 1;
}

uint8_t vga_device::vga_latch_write(int offs, uint8_t data)
{
	uint8_t res = 0;

	switch (vga.gc.write_mode & 3) {
	case 0:
		data = rotate_right(data);
		if(vga.gc.enable_set_reset & 1<<offs)
			res = vga_logical_op((vga.gc.set_reset & 1<<offs) ? vga.gc.bit_mask : 0, offs,vga.gc.bit_mask);
		else
			res = vga_logical_op(data, offs, vga.gc.bit_mask);
		break;
	case 1:
		res = vga.gc.latch[offs];
		break;
	case 2:
		res = vga_logical_op((data & 1<<offs) ? 0xff : 0x00,offs,vga.gc.bit_mask);
		break;
	case 3:
		data = rotate_right(data);
		res = vga_logical_op((vga.gc.set_reset & 1<<offs) ? 0xff : 0x00,offs,data&vga.gc.bit_mask);
		break;
	}

	return res;
}

void vga_device::vga_vh_text(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	// TODO: make it a subclassable function, cfr. PR2 Video Select in Paradise family
	#define TEXT_COPY_9COLUMN(ch) (((ch & 0xe0) == 0xc0) && (vga.attribute.data[0x10] & 4))

	int width = BIT(vga.sequencer.data[1], 0) ? 8 : 9;
	int height = (vga.crtc.maximum_scan_line) * (vga.crtc.scan_doubling + 1);

	const u32 frame_number = screen().frame_number();

	if(vga.crtc.cursor_enable)
		vga.cursor.visible = frame_number & 0x10;
	else
		vga.cursor.visible = 0;

	bool blink_rate = frame_number & 0x20;
	const int TEXT_LINES = vga.crtc.vert_disp_end + 1;
	const bool blink_sel = !!BIT(vga.attribute.data[0x10], 3);
	// blink disabled translates MSB of attribute as extra intensity for background color
	// - win95+ scandisk uses this (yellow fill bar)
	const uint8_t back_color_mask = (!blink_sel << 7) | 0x70;

	for (int addr = vga.crtc.start_addr, line = -vga.crtc.preset_row_scan; line < TEXT_LINES;
			line += height, addr += (offset() >> 1))
	{
		for (int pos = addr, column=0; column < vga.crtc.horz_disp_end + 1; column++, pos++)
		{
			const uint8_t ch   = vga.memory[(pos << 1) + 0];
			const uint8_t attr = vga.memory[(pos << 1) + 1];
			const uint32_t font_base = vga.sequencer.char_sel.base[BIT(attr, 3)] + (ch << 5);
			const uint8_t blink_en = (blink_sel && blink_rate) ? BIT(attr, 7) : 0;

			uint8_t fore_col = attr & 0x0f;
			uint8_t back_col = (attr & back_color_mask) >> 4;

			for (int h = std::max(-line, 0); (h < height) && (line + h < std::min(TEXT_LINES, bitmap.height())); h++)
			{
				uint32_t *const bitmapline = &bitmap.pix(line + h);
				uint8_t bits = vga.memory[font_base + (h >> (vga.crtc.scan_doubling))];

				int mask, w;
				for (mask = 0x80, w = 0; (w < width) && (w < 8); w++, mask >>= 1)
				{
					pen_t pen;
					if (bits & mask)
						pen = vga.pens[blink_en ? back_col : fore_col];
					else
						pen = vga.pens[back_col];

					const int dest_x = column * width + w;
					if(!screen().visible_area().contains(dest_x, line+h))
						continue;

					bitmapline[dest_x] = pen;
				}
				if (w < width)
				{
					/* 9 column */
					pen_t pen;
					if (TEXT_COPY_9COLUMN(ch) && (bits & 1))
						pen = vga.pens[blink_en ? back_col : fore_col];
					else
						pen = vga.pens[back_col];

					const int dest_x = column * width + w;

					if(!screen().visible_area().contains(dest_x, line+h))
						continue;

					bitmapline[dest_x] = pen;
				}
			}

			if (vga.cursor.visible && (pos == vga.crtc.cursor_addr))
			{
				for (int h = vga.crtc.cursor_scan_start;
						(h <= vga.crtc.cursor_scan_end) && (h < height) && (line + h < TEXT_LINES);
						h++)
				{
					const int dest_x = column * width;

					if(!screen().visible_area().contains(dest_x, line + h))
						continue;
					bitmap.plot_box(dest_x, line + h, width, 1, vga.pens[attr & 0xf]);
				}
			}
		}
	}
}

// Modes 0Dh, 0Eh, 10h, 12h
// fn is a misnomer, essentially handles 16 colors modes
// i.e. what turbocpp has support of in graphics.h
void vga_device::vga_vh_ega(bitmap_rgb32 &bitmap,  const rectangle &cliprect)
{
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);
	// - tim has a V display end of 479 but a V blank start of 399
	const int LINES = std::min<uint16_t>(vga.crtc.vert_disp_end + 1, vga.crtc.vert_blank_start) * (get_interlace_mode() + 1);
	const int EGA_COLUMNS = vga.crtc.horz_disp_end + 1;
	int pel_shift = (vga.attribute.pel_shift & 7);

	// TODO: figure out color it takes (attribute [0] or [0x11]?)
	bitmap.fill(0, cliprect);

	for (int addr = vga.crtc.start_addr, line = 0; line < LINES; line += height, addr += offset())
	{
		for (int yi=0;yi<height;yi++)
		{
			uint32_t *const bitmapline = &bitmap.pix(line + yi);
			// ibm_5150:batmanmv uses this on gameplay for both EGA and "VGA" modes
			// NOTE: EGA mode in that game sets 663, should be 303 like the other mode
			// causing no status bar to appear. This is a known btanb in how VGA
			// handles EGA mode, cfr. https://www.os2museum.com/wp/fantasyland-on-vga/
			if((line + yi) == (vga.crtc.line_compare & 0x3ff))
			{
				addr = 0;
				pel_shift = 0;
			}

			for (int pos=addr, c=0, column=0; column<EGA_COLUMNS+1; column++, c+=8, pos=(pos+1)&0xffff)
			{
				int data[4] = {
						vga.memory[(pos & 0xffff)],
						vga.memory[(pos & 0xffff)+0x10000]<<1,
						vga.memory[(pos & 0xffff)+0x20000]<<2,
						vga.memory[(pos & 0xffff)+0x30000]<<3 };

				for (int i = 7; i >= 0; i--)
				{
					pen_t pen = vga.pens[(data[0]&1) | (data[1]&2) | (data[2]&4) | (data[3]&8)];

					data[0]>>=1;
					data[1]>>=1;
					data[2]>>=1;
					data[3]>>=1;

					if(!screen().visible_area().contains(c+i-pel_shift, line + yi))
						continue;
					bitmapline[c+i-pel_shift] = pen;
				}
			}
		}
	}
}

// Mode 13h (256 colors) every pixel actually double height/width
// i.e. a 320x200 is really 640x400
void vga_device::vga_vh_vga(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);
	int pel_shift = (vga.attribute.pel_shift & 6);
	int addrmask = vga.crtc.no_wrap ? -1 : 0xffff;

	const int LINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);
	/* line compare is screen sensitive */
	uint16_t mask_comp = 0x3ff; //| (LINES & 0x300);
	const int VGA_COLUMNS = vga.crtc.horz_disp_end + 1;
//  popmessage("%02x %02x",vga.attribute.pel_shift,vga.sequencer.data[4] & 0x08);

	int curr_addr = 0;

	// TODO: merge these two versions
	if(!(vga.sequencer.data[4] & 0x08))
	{
		for (int addr = start_addr(), line=0; line < LINES; line+=height, addr+=offset(), curr_addr+=offset())
		{
			for(int yi = 0;yi < height; yi++)
			{
				if((line + yi) < (vga.crtc.line_compare & mask_comp))
					curr_addr = addr;
				if((line + yi) == (vga.crtc.line_compare & mask_comp))
				{
					curr_addr = 0;
					pel_shift = 0;
				}
				uint32_t *const bitmapline = &bitmap.pix(line + yi);
				for (int pos=curr_addr, c=0, column=0; column < VGA_COLUMNS + 1; column++, c+=8, pos++)
				{
					if(pos > 0x80000/4)
						return;

					for(int xi=0;xi<8;xi++)
					{
						if (!screen().visible_area().contains(c+xi-(pel_shift), line + yi))
							continue;
						bitmapline[c+xi-(pel_shift)] = pen(vga.memory[(pos & addrmask)+((xi >> 1)*0x10000)]);
					}
				}
			}
		}
	}
	else
	{
		for (int addr = start_addr(), line=0; line < LINES; line+=height, addr+=offset(), curr_addr+=offset())
		{
			for(int yi = 0;yi < height; yi++)
			{
				if((line + yi) < (vga.crtc.line_compare & mask_comp))
					curr_addr = addr;
				if((line + yi) == (vga.crtc.line_compare & mask_comp))
				{
					curr_addr = 0;
					pel_shift = 0;
				}
				uint32_t *const bitmapline = &bitmap.pix(line + yi);
				//addr %= 0x80000;
				for (int pos=curr_addr, c=0, column=0; column<VGA_COLUMNS+1; column++, c+=0x10, pos+=0x8)
				{
					if(pos + 0x08 > 0x80000)
						return;

					for (int xi=0;xi<0x10;xi++)
					{
						if(!screen().visible_area().contains(c+xi-(pel_shift), line + yi))
							continue;
						bitmapline[c+xi-pel_shift] = pen(vga.memory[(pos+(xi >> 1)) & addrmask]);
					}
				}
			}
		}
	}
}

// Modes 04h and 05h
void vga_device::vga_vh_cga(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	const int LINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);

	const int height = (vga.crtc.scan_doubling + 1);
	const int width = (vga.crtc.horz_disp_end + 1) * 8;

	for(int y = 0; y < LINES; y++)
	{
		uint32_t addr = ((y & 1) * 0x2000) + (((y & ~1) >> 1) * width/4);

		for(int x=0;x<width;x+=4)
		{
			for(int yi=0;yi<height;yi++)
			{
				uint32_t *const bitmapline = &bitmap.pix(y * height + yi);

				for(int xi=0;xi<4;xi++)
				{
					pen_t pen = vga.pens[(vga.memory[addr] >> (6-xi*2)) & 3];
					if(!screen().visible_area().contains(x+xi, y * height + yi))
						continue;
					bitmapline[x+xi] = pen;
				}
			}

			addr++;
		}
	}
}

// Modes 06h and 11h
void vga_device::vga_vh_mono(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	const int LINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);

	const int height = (vga.crtc.scan_doubling + 1);
	const int width = (vga.crtc.horz_disp_end + 1) * 8;

	for(int y = 0; y < LINES; y++)
	{
		uint32_t addr = ((y & 1) * 0x2000) + (((y & ~1) >> 1) * width/8);

		for(int x=0;x<width;x+=8)
		{
			for(int yi=0;yi<height;yi++)
			{
				uint32_t *const bitmapline = &bitmap.pix(y * height + yi);

				for(int xi=0;xi<8;xi++)
				{
					pen_t pen = vga.pens[(vga.memory[addr] >> (7-xi)) & 1];
					if(!screen().visible_area().contains(x+xi, y * height + yi))
						continue;
					bitmapline[x+xi] = pen;
				}
			}

			addr++;
		}
	}
}

void vga_device::palette_update()
{
	for (int i = 0; i < 256; i++)
	{
		set_pen_color(
			i,
			pal6bit(vga.dac.color[3 * (i & vga.dac.mask) + 0] & 0x3f),
			pal6bit(vga.dac.color[3 * (i & vga.dac.mask) + 1] & 0x3f),
			pal6bit(vga.dac.color[3 * (i & vga.dac.mask) + 2] & 0x3f)
		);
	}
}


uint8_t vga_device::pc_vga_choosevideomode()
{
	if (!vga.crtc.sync_en || BIT(vga.sequencer.data[1], 5))
		return SCREEN_OFF;

	// !GRAPHIC_MODE
	if (!vga.gc.alpha_dis)
	{
		return TEXT_MODE;
	}
	else if (vga.gc.shift256)
	{
		return VGA_MODE;
	}
	else if (vga.gc.shift_reg)
	{
		return CGA_MODE;
	}
	else if (vga.gc.memory_map_sel == 0x03)
	{
		return MONO_MODE;
	}
	else
	{
		return EGA_MODE;
	}
}

uint32_t vga_device::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	uint8_t cur_mode = pc_vga_choosevideomode();

	switch(cur_mode)
	{
		case SCREEN_OFF:   bitmap.fill  (black_pen(), cliprect);break;
		case TEXT_MODE:    vga_vh_text  (bitmap, cliprect); break;
		case VGA_MODE:     vga_vh_vga   (bitmap, cliprect); break;
		case EGA_MODE:     vga_vh_ega   (bitmap, cliprect); break;
		case CGA_MODE:     vga_vh_cga   (bitmap, cliprect); break;
		case MONO_MODE:    vga_vh_mono  (bitmap, cliprect); break;
	}

	return 0;
}

/**************************************
 *
 * CRTC setups
 *
 *************************************/

void vga_device::recompute_params_clock(int divisor, int xtal)
{
	assert(divisor > 0);
	assert(xtal > 0);

	/* safety check */
	if(!vga.crtc.horz_disp_end || !vga.crtc.vert_disp_end || !vga.crtc.horz_total || !vga.crtc.vert_total)
		return;

	// if not in graphic mode and not Clocking Mode bit 0 select 9 dots per charset
	const uint8_t hclock_m = !vga.gc.alpha_dis && !BIT(vga.sequencer.data[1], 0) ? 9 : 8;
	// TODO: we are ought to bump the display bitmap rather than do this
	const float horz_clocks = (float)(hclock_m) / divisor;
	const int htotal_period = (vga.crtc.horz_total + 5) * horz_clocks;

	const u8 is_interlace_mode = get_interlace_mode() + 1;
	const int vtotal_period = (vga.crtc.vert_total + 2) * is_interlace_mode;
	const int display_pixels = ((vga.crtc.horz_disp_end + 1) * horz_clocks);
	const int display_lines = vga.crtc.vert_disp_end * is_interlace_mode;

	rectangle visarea(0, display_pixels - 1, 0, display_lines);

	// TODO: improve/complete clocking modes
	const int pixel_clock = xtal >> BIT(vga.sequencer.data[1], 3);
	attotime refresh  = attotime::from_ticks(htotal_period * vtotal_period, pixel_clock);

	screen().configure(htotal_period, vtotal_period, visarea, refresh);

	// TODO: the significant other has to learn that this is an ugly short-circuit
	// fails in tvga9000 15bpp test
	assert(htotal_period > display_pixels);
	assert(vtotal_period > display_lines);

	if (LIVE_CRTC_SETUP)
	{
		// how a monitor can stand selected refresh rate wildly depends on type employed.
		// 50 ~ 85 Hz for pure VGA, for VESA max can go up to roughly 120 to 200 Hz,
		// assume anything beyond these ranges a bug (can tell if the UI becomes super
		// unresponsive, check "System Information" in UI menu).
		// NOTE: the adapter itself has to stand the extra bandwidth strain thru MCLK too
		machine().ui().popup_time(5, "%dx%d-%c %.2f kHz %.2f Hz\n%dx%d%-22s"
			, htotal_period, vtotal_period, get_interlace_mode() ? 'i' : 'p'
			, attotime::from_ticks(htotal_period, pixel_clock).as_khz(), refresh.as_hz()
			, display_pixels, display_lines + 1, "\u00A0"
		);
	}

	m_vblank_timer->adjust(vga.crtc.sync_en ? screen().time_until_pos(vga.crtc.vert_retrace_start) : attotime::never, 0 );
}

// TODO: rename me
void vga_device::recompute_params()
{
	if(vga.miscellaneous_output & 8)
		LOGWARN("Warning: VGA external clock latch selected\n");
	else
		recompute_params_clock(1, ((vga.miscellaneous_output & 0xc) ? XTAL(28'636'363) : XTAL(25'174'800)).value());
}

uint8_t vga_device::vga_vsync()
{
	uint8_t res;
	uint16_t vblank_start,vblank_end,vpos;

	/* calculate vblank start / end positions */
	res = 0;
	vblank_start = vga.crtc.vert_retrace_start;
	vblank_end = vga.crtc.vert_retrace_start + vga.crtc.vert_retrace_end;
	vpos = screen().vpos();

	/* check if we are under vblank period */
	// TODO: should be + 2 already, probably bad on interlace
	if(vblank_end > vga.crtc.vert_total)
	{
		vblank_end -= vga.crtc.vert_total;
		if(vpos >= vblank_start || vpos <= vblank_end)
			res = 1;
	}
	else
	{
		if(vpos >= vblank_start && vpos <= vblank_end)
			res = 1;
	}

	//popmessage("%d %d %d - SR1=%02x",vblank_start,vblank_end,vga.crtc.vert_total,vga.sequencer.data[1]);

	return res;
}

/*
  4 additional dipswitches
  seems to have emulation modes at register level
  (mda/hgc lines bit 8 not identical to ega/vga)

  standard ega/vga dipswitches
  00000000  320x200
  00000001  640x200 hanging
  00000010  640x200 hanging
  00000011  640x200 hanging

  00000100  640x350 hanging
  00000101  640x350 hanging EGA mono
  00000110  320x200
  00000111  640x200

  00001000  640x200
  00001001  640x200
  00001010  720x350 partial visible
  00001011  720x350 partial visible

  00001100  320x200
  00001101  320x200
  00001110  320x200
  00001111  320x200
*/
static INPUT_PORTS_START(vga_sense)
	PORT_START("VGA_SENSE")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END

ioport_constructor vga_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(vga_sense);
}

// TODO: convert to mapped space
uint8_t vga_device::mem_r(offs_t offset)
{
	switch(vga.gc.memory_map_sel & 0x03)
	{
		case 0: break;
		case 1: offset &= 0x0ffff; break;
		case 2: offset -= 0x10000; offset &= 0x07fff; break;
		case 3: offset -= 0x18000; offset &= 0x07fff; break;
	}

	if(vga.sequencer.data[4] & 4)
	{
		int data;
		if (!machine().side_effects_disabled())
		{
			vga.gc.latch[0]=vga.memory[(offset)];
			vga.gc.latch[1]=vga.memory[(offset)+0x10000];
			vga.gc.latch[2]=vga.memory[(offset)+0x20000];
			vga.gc.latch[3]=vga.memory[(offset)+0x30000];
		}

		if (vga.gc.read_mode)
		{
			// In Read Mode 1 latch is checked against this
			// cfr. lombrall & intsocch where they RMW sprite-like objects
			// and anything outside this formula goes transparent.
			const u8 target_color = (vga.gc.color_compare & vga.gc.color_dont_care);
			data = 0;

			for(u8 byte = 0; byte < 8; byte++)
			{
				u8 fill_latch = 0;
				for(u8 layer = 0; layer < 4; layer++)
				{
					if(vga.gc.latch[layer] & 1 << byte)
						fill_latch |= 1 << layer;
				}
				fill_latch &= vga.gc.color_dont_care;
				if(fill_latch == target_color)
					data |= 1 << byte;
			}
		}
		else
			data=vga.gc.latch[vga.gc.read_map_sel];

		return data;
	}
	else
	{
		uint8_t i,data;

		data = 0;
		//printf("%08x\n",offset);

		for(i=0;i<4;i++)
		{
			if(vga.sequencer.map_mask & 1 << i)
				data |= vga.memory[offset+i*0x10000];
		}

		return data;
	}

	// never executed
	//return 0;
}

void vga_device::mem_w(offs_t offset, uint8_t data)
{
	//Inside each case must prevent writes to non-mapped VGA memory regions, not only mask the offset.
	switch(vga.gc.memory_map_sel & 0x03)
	{
		case 0: break;
		case 1:
			if(offset & 0x10000)
				return;

			offset &= 0x0ffff;
			break;
		case 2:
			if((offset & 0x18000) != 0x10000)
				return;

			offset &= 0x07fff;
			break;
		case 3:
			if((offset & 0x18000) != 0x18000)
				return;

			offset &= 0x07fff;
			break;
	}

	{
		uint8_t i;

		for(i=0;i<4;i++)
		{
			if(vga.sequencer.map_mask & 1 << i)
				vga.memory[offset+i*0x10000] = (vga.sequencer.data[4] & 4) ? vga_latch_write(i,data) : data;
		}
		return;
	}
}

// TODO: is there any non-SVGA capable board capable of linear access?
uint8_t vga_device::mem_linear_r(offs_t offset)
{
	return vga.memory[offset % vga.svga_intf.vram_size];
}

void vga_device::mem_linear_w(offs_t offset, uint8_t data)
{
	vga.memory[offset % vga.svga_intf.vram_size] = data;
}

TIMER_CALLBACK_MEMBER(vga_device::vblank_timer_cb)
{
	// shouldn't be here if monitor isn't synced
	if (!vga.crtc.sync_en)
		return;

	int vsync = param;

	if (vsync)
	{
		// start address and PEL shifting happens at vsync, not before
		vga.crtc.start_addr = latch_start_addr();
		vga.attribute.pel_shift = vga.attribute.pel_shift_latch;

		if (vga.crtc.irq_latch == 0 && vga.crtc.irq_disable == 0)
		{
			vga.crtc.irq_latch = 1;
			m_vsync_cb(1);
		}

		m_vblank_timer->adjust( screen().time_until_pos(vga.crtc.vert_retrace_start), 0 );
	}
	else
	{
		// palette updating, done for convenience at the start of vblank
		// TBD if colors can change midframe, if true then we need a roundtrip in drawing routines
		// and probably is implementation specific ...
		if (vga.dac.dirty)
		{
			palette_update();
			vga.dac.dirty = 0;
		}

		// TODO: Mode Control bit 6 unused, also cache and cleanup
		const u8 attr_p54s = BIT(vga.attribute.data[0x10], 7);
		const u8 attr_base_mask = attr_p54s ? 0x0f : 0x3f;
		const u8 attr_sel_mask = attr_p54s ? 0xf : 0xc;
		const u8 attr_color_select = (vga.attribute.data[0x14] & attr_sel_mask) << 4;
		for (int i = 0; i < 16; i++)
			vga.pens[i] = pen((vga.attribute.data[i] & attr_base_mask) | attr_color_select);

		m_vblank_timer->adjust( screen().time_until_pos(vga.crtc.vert_retrace_start + vga.crtc.vert_retrace_end), 1 );
	}
}

// ISA bus bindings

void vga_device::enter_setup_mode()
{
	// ...
}

/*
 * ---x ---- setup mode (only $102 accessible if this is on)
 * ---- x--- Enable $03xx I/O and memory accesses
 * ---- -xxx BIOS ROM page select for lowest 4 Kbyte range
 *
 * The generic ISA sequence is:
 * $46e8 0x10 (setup mode)
 * $0102 0x01 (wakeup core)
 * $46e8 0x0e
 *
 */
void vga_device::mode_setup_w(offs_t offset, u8 data)
{
	LOG("mode_setup_w %02x\n", data);
	if (BIT(data, 4))
	{
		enter_setup_mode();
	}
}

/**************************************
 *
 * SVGA overrides
 *
 *************************************/

svga_device::svga_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: vga_device(mconfig, type, tag, owner, clock)
{
}

void svga_device::zero()
{
	vga_device::zero();
	memset(&svga, 0, sizeof(svga));
}

void svga_device::device_start()
{
	vga_device::device_start();
	memset(&svga, 0, sizeof(svga));

	save_item(NAME(svga.bank_r));
	save_item(NAME(svga.bank_w));
	save_item(NAME(svga.rgb8_en));
	save_item(NAME(svga.rgb15_en));
	save_item(NAME(svga.rgb16_en));
	save_item(NAME(svga.rgb24_en));
	save_item(NAME(svga.rgb32_en));
	save_item(NAME(svga.id));
}

// Helper for the non-chain 4 mode (usually sequencer $4 bit 3)
// 0) vpool draws in non-chain 4 mode when using the specific drivers in Video Setup, these helpers.
// 1) Scorched Earth (and sc2000 VESA drivers) puts that high so to just have linear access.
u8 svga_device::unchained_mem_r(offs_t offset, u32 bank_offset)
{
	const uint32_t base_offset = bank_offset + (offset * 4);
	uint8_t data = 0;

	for(uint8_t i = 0; i < 4; i++)
	{
		if(vga.sequencer.map_mask & 1 << i)
		{
			data |= vga.memory[(base_offset + i) % vga.svga_intf.vram_size];
		}
	}

	return data;
}

void svga_device::unchained_mem_w(offs_t offset, u32 bank_offset, u8 data)
{
	const uint32_t base_offset = bank_offset + (offset * 4);

	for(int i = 0; i < 4; i++)
	{
		if (BIT(vga.sequencer.map_mask, i))
		{
			vga.memory[(base_offset + i) % vga.svga_intf.vram_size] =
				BIT(vga.sequencer.data[4], 2) ? vga_latch_write(i, data) : data;
		}
	}
}


u16 svga_device::line_compare_mask()
{
	return 0x3ff;
}

void svga_device::svga_vh_rgb8(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);

	const uint16_t mask_comp = line_compare_mask();
	int curr_addr = 0;

	// clear the backbuffer for 320x240 linear modes, avoid transitional artifacts
	bitmap.fill(0, cliprect);

//  uint16_t line_length;
//  if(vga.crtc.dw)
//      line_length = vga.crtc.offset << 3;  // doubleword mode
//  else
//  {
//      line_length = vga.crtc.offset << 4;
//  }

	const int VGA_COLUMNS = vga.crtc.horz_disp_end + 1;
	const int LINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);

	for (int addr = vga.crtc.start_addr, line=0; line < LINES; line+=height, addr += offset(), curr_addr+=offset())
	{
		for (int yi = 0;yi < height; yi++)
		{
			if((line + yi) < (vga.crtc.line_compare & mask_comp))
				curr_addr = addr;
			if((line + yi) == (vga.crtc.line_compare & mask_comp))
				curr_addr = 0;
			uint32_t *const bitmapline = &bitmap.pix(line + yi);
			addr %= vga.svga_intf.vram_size;
			for (int pos = curr_addr, c = 0, column = 0; column < VGA_COLUMNS; column++, c+=8, pos+=0x8)
			{
				if(pos + 0x08 >= vga.svga_intf.vram_size)
					return;

				for (int xi = 0; xi < 8; xi++)
				{
					const int dest_x = c + xi;

					if(!screen().visible_area().contains(dest_x, line + yi))
						continue;
					bitmapline[dest_x] = pen(vga.memory[pos + xi]);
				}
			}
		}
	}
}

void svga_device::svga_vh_rgb15(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	constexpr uint32_t IV = 0xff000000;
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);

	const int TLINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);
	const int TGA_COLUMNS = vga.crtc.horz_disp_end + 1;
	/* line compare is screen sensitive */
//  uint16_t mask_comp = 0xff | (TLINES & 0x300);
	int curr_addr = 0;
	(void)curr_addr;
	int yi = 0;

	bitmap.fill(0, cliprect);

	for (int addr = vga.crtc.start_addr, line = 0; line < TLINES; line+=height, addr+=offset(), curr_addr+=offset())
	{
		uint32_t *const bitmapline = &bitmap.pix(line);
		addr %= vga.svga_intf.vram_size;
		for (int pos = addr, c = 0, column = 0; column < TGA_COLUMNS; column++, c+=8, pos+=0x10)
		{
			if(pos + 0x10 >= vga.svga_intf.vram_size)
				return;
			for(int xi = 0, xm = 0; xi < 8; xi++, xm+=2)
			{
				const int dest_x = c + xi;

				if(!screen().visible_area().contains(dest_x, line + yi))
					continue;

				const u16 MV = (vga.memory[pos + xm] + (vga.memory[pos + xm + 1] << 8));
				int r = (MV & 0x7c00) >> 10;
				int g = (MV & 0x03e0) >> 5;
				int b = (MV & 0x001f) >> 0;
				r = (r << 3) | (r & 0x7);
				g = (g << 3) | (g & 0x7);
				b = (b << 3) | (b & 0x7);
				bitmapline[dest_x] = IV | (r << 16) | (g << 8) | (b << 0);
			}
		}
	}
}

void svga_device::svga_vh_rgb16(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	constexpr uint32_t IV = 0xff000000;
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);
	const int TLINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);
	const int TGA_COLUMNS = vga.crtc.horz_disp_end + 1;

	/* line compare is screen sensitive */
//  uint16_t mask_comp = 0xff | (TLINES & 0x300);
	int curr_addr = 0;
	(void)curr_addr;
	int yi = 0;

	bitmap.fill(0, cliprect);

	for (int addr = vga.crtc.start_addr, line = 0; line < TLINES; line += height, addr += offset(), curr_addr += offset())
	{
		uint32_t *const bitmapline = &bitmap.pix(line);
		addr %= vga.svga_intf.vram_size;
		for (int pos=addr, c=0, column=0; column<TGA_COLUMNS; column++, c+=8, pos+=0x10)
		{
			if(pos + 0x10 >= vga.svga_intf.vram_size)
				return;
			for (int xi = 0, xm = 0; xi < 8; xi++, xm+=2)
			{
				const int dest_x = c + xi;

				if(!screen().visible_area().contains(dest_x, line + yi))
					continue;

				const u16 MV = (vga.memory[pos + xm] + (vga.memory[pos + xm + 1] << 8));
				int r = (MV & 0xf800) >> 11;
				int g = (MV & 0x07e0) >> 5;
				int b = (MV & 0x001f) >> 0;
				r = (r << 3) | (r & 0x7);
				g = (g << 2) | (g & 0x3);
				b = (b << 3) | (b & 0x7);
				bitmapline[dest_x] = IV | (r << 16) | (g << 8) | (b << 0);
			}
		}
	}
}

void svga_device::svga_vh_rgb24(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	constexpr uint32_t ID = 0xff000000;
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);
	const int TLINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);
	const int TGA_COLUMNS = vga.crtc.horz_disp_end + 1;

	/* line compare is screen sensitive */
//  uint16_t mask_comp = 0xff | (TLINES & 0x300);
	int curr_addr = 0;
	(void)curr_addr;
	int yi = 0;

	bitmap.fill(0, cliprect);

	for (int addr = vga.crtc.start_addr, line=0; line < TLINES; line+=height, addr += offset(), curr_addr += offset())
	{
		uint32_t *const bitmapline = &bitmap.pix(line);
		addr %= vga.svga_intf.vram_size;
		for (int pos = addr, c = 0, column = 0; column < TGA_COLUMNS; column++, c+=8, pos+=24)
		{
			if(pos + 24 >= vga.svga_intf.vram_size)
				return;
			for (int xi = 0, xm = 0; xi < 8; xi++, xm+=3)
			{
				const int dest_x = c + xi;

				if(!screen().visible_area().contains(dest_x, line + yi))
					continue;

				const u32 MD = (vga.memory[pos + xm] + (vga.memory[pos + xm + 1] << 8)+(vga.memory[pos + xm + 2] << 16));

				int r = (MD & 0xff0000) >> 16;
				int g = (MD & 0x00ff00) >> 8;
				int b = (MD & 0x0000ff) >> 0;
				bitmapline[dest_x] = ID | (r << 16) | (g << 8) | (b << 0);
			}
		}
	}
}

void svga_device::svga_vh_rgb32(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	constexpr uint32_t ID = 0xff000000;
	const int height = vga.crtc.maximum_scan_line * (vga.crtc.scan_doubling + 1);
	const int TLINES = (vga.crtc.vert_disp_end + 1) * (get_interlace_mode() + 1);
	const int TGA_COLUMNS = vga.crtc.horz_disp_end + 1;

//  uint16_t mask_comp;

	/* line compare is screen sensitive */
//  mask_comp = 0xff | (TLINES & 0x300);
	int curr_addr = 0;
	(void)curr_addr;
	int yi = 0;

	bitmap.fill(0, cliprect);

	for (int addr = vga.crtc.start_addr, line = 0; line < TLINES; line+=height, addr += offset(), curr_addr += offset())
	{
		uint32_t *const bitmapline = &bitmap.pix(line);
		addr %= vga.svga_intf.vram_size;
		for (int pos = addr, c = 0, column = 0; column < TGA_COLUMNS; column++, c+=8, pos+=0x20)
		{
			if(pos + 0x20 >= vga.svga_intf.vram_size)
				return;
			for (int xi = 0,xm = 0; xi < 8; xi++, xm+=4)
			{
				if(!screen().visible_area().contains(c + xi, line + yi))
					continue;

				const u32 MD = (vga.memory[pos + xm] + (vga.memory[pos + xm + 1] << 8) + (vga.memory[pos + xm + 2] << 16));
				int r = (MD & 0xff0000) >> 16;
				int g = (MD & 0x00ff00) >> 8;
				int b = (MD & 0x0000ff) >> 0;
				bitmapline[c+xi] = ID | (r << 16) | (g << 8) | (b << 0);
			}
		}
	}
}

// TODO: inherit from base class
uint8_t svga_device::pc_vga_choosevideomode()
{
	if (!vga.crtc.sync_en || BIT(vga.sequencer.data[1], 5))
		return SCREEN_OFF;

	if (svga.rgb32_en)
	{
		return RGB32_MODE;
	}
	else if (svga.rgb24_en)
	{
		return RGB24_MODE;
	}
	else if (svga.rgb16_en)
	{
		return RGB16_MODE;
	}
	else if (svga.rgb15_en)
	{
		return RGB15_MODE;
	}
	else if (svga.rgb8_en)
	{
		return RGB8_MODE;
	}
	else if (!vga.gc.alpha_dis) // !GRAPHIC_MODE
	{
		return TEXT_MODE;
	}
	else if (vga.gc.shift256)
	{
		return VGA_MODE;
	}
	else if (vga.gc.shift_reg)
	{
		return CGA_MODE;
	}
	else if (vga.gc.memory_map_sel == 0x03)
	{
		return MONO_MODE;
	}
	else
	{
		return EGA_MODE;
	}
}

uint8_t svga_device::get_video_depth()
{
	switch(pc_vga_choosevideomode())
	{
		case VGA_MODE:
		case RGB8_MODE:
			return 8;
		case RGB15_MODE:
		case RGB16_MODE:
			return 16;
		case RGB24_MODE:
		case RGB32_MODE:
			return 32;
	}
	return 0;
}

// TODO: fallback logic, probably wrong most of the time
uint32_t svga_device::latch_start_addr()
{
	if (svga.rgb32_en)
		return vga.crtc.start_addr_latch << 2;

	if (svga.rgb24_en)
		return vga.crtc.start_addr_latch << 3;

	if (svga.rgb15_en || svga.rgb16_en)
		return vga.crtc.start_addr_latch << 2;

	if (svga.rgb8_en)
	{
		// TODO: this logic should be in clients not here
		uint8_t start_shift = (!(vga.sequencer.data[4] & 0x08) || svga.ignore_chain4) ? 2 : 0;
		return vga.crtc.start_addr_latch << start_shift;
	}

	return vga_device::latch_start_addr();
}

// TODO: inherit from base class
uint32_t svga_device::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	uint8_t cur_mode = pc_vga_choosevideomode();

	switch(cur_mode)
	{
		case SCREEN_OFF:   bitmap.fill  (black_pen(), cliprect);break;
		case TEXT_MODE:    vga_vh_text  (bitmap, cliprect); break;
		case VGA_MODE:     vga_vh_vga   (bitmap, cliprect); break;
		case EGA_MODE:     vga_vh_ega   (bitmap, cliprect); break;
		case CGA_MODE:     vga_vh_cga   (bitmap, cliprect); break;
		case MONO_MODE:    vga_vh_mono  (bitmap, cliprect); break;
		case RGB8_MODE:    svga_vh_rgb8 (bitmap, cliprect); break;
		case RGB15_MODE:   svga_vh_rgb15(bitmap, cliprect); break;
		case RGB16_MODE:   svga_vh_rgb16(bitmap, cliprect); break;
		case RGB24_MODE:   svga_vh_rgb24(bitmap, cliprect); break;
		case RGB32_MODE:   svga_vh_rgb32(bitmap, cliprect); break;
	}

	return 0;
}
