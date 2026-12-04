// license:BSD-3-Clause
// copyright-holders:Brice Onken

/*
 * Sony popNEWS Color Framebuffer + NWP-515 15" Color CRT Monitor
 *
 * TODO: update below
 * The NWB-512 is a NEWS expansion card (board DSC-001) that provides a single-plane monochrome output at 816x1024
 * resolution. It has hardware-accelerated graphics, provided by the Sony CXD1029 raster operation controller, and pairs
 * with the NWP-512D 15" monochrome CRT display.
 *
 * This expansion card supports the following NEWS workstations:
 *  - All NWS-800/900 machines
 *  - NWS-1410/1510
 *  - PWS-1630
 *  - All NWS-1700/1800/1900 machines
 *  - All NWS-3800 machines
 *
 * Sources:
 *  - http://bitsavers.org/pdf/sony/news/1580/9-974-300-11_NWS-1510_1530_1580_EK_Model_Service_Manual_1989.pdf
 *  - http://bitsavers.org/pdf/sony/news/Sony_NEWS_Technical_Manual_3ed_199103.pdf
 *
 * TODO:
 *   - Cycle-accurate timing (especially for fb->fb copies and status bits)
 *   - Interrupt support for CPU-only models (iopboot, mrx, and the monitor don't use them because they have the free cycles to poll)
 *   - Refactoring for multiplanar framebuffer support (NWB-225A color framebuffer, etc.). The implementation uses the same raster operation controller,
 *     so the eventual drivers for those (when ROM dumps and board pictures are available) will be able to share code with the NWB-512.
 *   - Emulate DIP switches that set the address range
 */

#include "emu.h"
#include "news_popc.h"

#define LOG_CTRL (1U << 1)
#define LOG_ROP (1U << 2)
#define LOG_DATA (1U << 3)

#define VERBOSE (LOG_CTRL | LOG_ROP | LOG_GENERAL)
#include "logmacro.h"

#include <array>

// confirmed in first ns
namespace
{
	// Total FB size is 1MB (32 64K word x 4 bit MB81461 dual-port DRAM/VRAM chips arranged to be 8 64K word x 16 bit planes)
	// Total memory region is 1024 x 2048 pixels per plane, however, the ROM occupies the last 1024 rows in Y coordinate terms.
	constexpr uint16_t X_MAX = 1024; // TODO: what happens if X, which is 12 bits, is set to 0x1000 or greater? The right edge is exclusive, so it might just be allowed to target the final pixel correctly.
	constexpr uint16_t Y_MAX = 1024; // TODO: make this 1024 to restrict access to within fb?
}

namespace
{

	// Hardware raster operations for logging
	constexpr std::array RASTER_OPS = {
		"~S", "~(S | D)", "~S & D", "0", "~(S & D)", "~D", "S ^ D", "S & ~D", "~S | D", "~(S ^ D)", "D", "S & D", "1", "S | ~D", "S | D", "S"};

	// Takes in an x,y coordinate and returns the word offset into the framebuffer memory region
	constexpr uint32_t coordinate_to_word_offset(uint16_t x, uint16_t y)
	{
		return (y % Y_MAX) * (X_MAX / 16) + ((x % X_MAX) >> 4);
	}

	// Gets the pixel offset of a given x coordinate
	constexpr uint16_t x_to_pixel_offset(uint16_t x)
	{
		return ~x & 15; // pixel 0 = bit 15
	}

	// Extracts the X address from the data provided to an FB write
	constexpr uint16_t x_address(uint16_t data)
	{
		// When X is supplied, it is in D11-D0. (the manual sometimes excludes D11 unlike the 2048 NWB-512 does, sometimes not)
		return data & 0xfff;
	}

	// Extracts the Y address from the address provided to an FB write
	constexpr uint16_t y_address(uint16_t data) // word offset
	{
		return data & 0x7ff; // When Y is supplied, it is in A11-A1
	}

	// True if address written specifies that the write should also load the shift
	constexpr bool shift_load_requested(offs_t offset) // word offset
	{
		return offset & (0x2000 >> 1);
	}

	// True if address written specifies operation start
	constexpr bool execution_requested(offs_t offset) // word offset
	{
		return offset & (0x4000 >> 1);
	}

} // anonymous namespace

DEFINE_DEVICE_TYPE(NEWS_POPC, news_popc_device, "popc", "Sony popNEWS Color Framebuffer")

news_popc_device::news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) : device_t(mconfig, NEWS_POPC, tag, owner, clock),
																												 m_nwp_515(*this, "nwp_515"),
																												 m_ramdac(*this, "ramdac"),
																												 m_crtc(*this, "crtc"),
																												 m_kanji_rom(*this, "krom"),
																												 m_vsync_irq(*this),
																												 m_command_irq(*this),
																												 m_vram{
																													 {*this, "vramp0", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp1", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp2", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp3", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp4", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp5", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp6", 0x100000 / 8, ENDIANNESS_BIG},
																													 {*this, "vramp7", 0x100000 / 8, ENDIANNESS_BIG}}
{
}

void news_popc_device::map(address_map &map)
{
	map(0x00000, 0x00001).rw(FUNC(news_popc_device::status_r), FUNC(news_popc_device::ctrl_w));
	map(0x02000, 0x02001).m(m_crtc, FUNC(hd6345_device::map)).mirror(0xfe); // mirror is a guess
	map(0x04000, 0x04007).m(m_ramdac, FUNC(bt458_device::map)).umask32(0x00ff00ff);
	map(0x20000, 0x27fff).rw(FUNC(news_popc_device::rop_config_r), FUNC(news_popc_device::rop_config_w));
	map(0x28000, 0x2ffff).w(FUNC(news_popc_device::destination_w));
	map(0x30000, 0x37fff).w(FUNC(news_popc_device::source_w));
	map(0x38000, 0x3ffff).w(FUNC(news_popc_device::limit_w));
}

void news_popc_device::device_start()
{
	// TODO: add new below for save state support
	save_item(NAME(m_state.ctrl));

	save_item(NAME(m_state.destination_x));
	save_item(NAME(m_state.current_destination_x));
	save_item(NAME(m_state.destination_y));

	save_item(NAME(m_state.source_x));
	save_item(NAME(m_state.current_source_x));
	save_item(NAME(m_state.source_y));

	save_item(NAME(m_state.limit_x));
	save_item(NAME(m_state.limit_y));
	save_item(NAME(m_state.rop_function));

	// Status
	save_item(NAME(m_state.req));
	save_item(NAME(m_state.exec));

	// Configuration flags
	save_item(NAME(m_state.x_direction));
	save_item(NAME(m_state.y_direction));
	save_item(NAME(m_state.row_fill));
	save_item(NAME(m_state.fb_read));
	save_item(NAME(m_state.fb_write));
	save_item(NAME(m_state.pixel_mode));

	// Internal state
	save_item(NAME(m_state.shift));
	save_item(NAME(m_state.carry));
	save_item(NAME(m_state.source_words_per_row));
	save_item(NAME(m_state.dest_words_per_row));
	save_item(NAME(m_state.source_words_left));
	save_item(NAME(m_state.dest_words_left));
	save_item(NAME(m_state.mask1));
	save_item(NAME(m_state.mask2));
	save_item(NAME(m_state.prime));
	save_item(NAME(m_state.prime_pending));
}

void news_popc_device::device_reset()
{
	reset_state();
}

void news_popc_device::device_add_mconfig(machine_config &config)
{
	constexpr uint16_t HORIZONTAL = 1024;
	constexpr uint16_t VERTICAL = 768;

	// Sony NWP-515 15" Color CRT Monitor
	SCREEN(config, m_nwp_515);
	m_nwp_515->set_raw(64.0_MHz_XTAL, 1312, 0, HORIZONTAL, 813, 0, VERTICAL);
	m_nwp_515->set_screen_update(FUNC(news_popc_device::screen_update));

	// AM81C458-80JC
	BT458(config, m_ramdac, 64.0_MHz_XTAL);

	// HD6445 CRTC
	HD6345(config, m_crtc, 64.0_MHz_XTAL / 16);
	m_crtc->out_vsync_callback().set([this](int state)
									 {
										if (state)
										{
											// TODO: does this clear automatically? Probably not
											m_state.vsync = state;
											update_irq();
										} });
	m_crtc->set_char_width(16);
	m_crtc->set_show_border_area(false);
}

u32 news_popc_device::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	for (int y = cliprect.top(); y <= cliprect.bottom(); ++y)
	{
		uint32_t *dst_pixel = &bitmap.pix(y, cliprect.min_x);

		for (int x = cliprect.left(); x <= cliprect.right(); ++x)
		{
			uint8_t color = 0;
			for (int plane = 0; plane < 8; ++plane)
			{
				color |= BIT(m_vram[plane][coordinate_to_word_offset(x, y)], x_to_pixel_offset(x)) << plane;
			}

			*dst_pixel++ = m_ramdac->pen_color(color);
		}
	}

	return 0;
}

void news_popc_device::destination_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s destination_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	m_state.destination_x = x_address(data);
	m_state.destination_y = y_address(offset);
	LOGMASKED(LOG_ROP, "%s destination_w(0x%x, 0x%x) x word offset = 0x%x\n", machine().describe_context(), m_state.destination_x, m_state.destination_y, m_state.destination_x >> 4);

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	check_operation_start(offset);
}

void news_popc_device::source_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s source_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s source_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	m_state.source_x = x_address(data);
	m_state.source_y = y_address(offset);
	m_state.source_is_rom = offset & (0x1000 >> 1); // A12 switches from FB to ROM
	LOGMASKED(LOG_ROP, "Source set to (0x%x, 0x%x) in %s\n", m_state.source_x, m_state.source_y, m_state.source_is_rom ? "ROM" : "FB");

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	check_operation_start(offset);
}

void news_popc_device::limit_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s limit_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s limit_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	m_state.limit_x = x_address(data);
	m_state.limit_y = y_address(offset);

	LOGMASKED(LOG_ROP, "Limit set to (0x%x, 0x%x) x word offset = 0x%x, source=%s destination=%s\n", m_state.limit_x, m_state.limit_y, (m_state.limit_x - 1) >> 4, m_state.fb_read ? "fb" : "host", m_state.fb_write ? "fb" : "host");
	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	check_operation_start(offset);
}

uint16_t news_popc_device::rop_config_r(offs_t offset, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "rop_config_r(0x%x, 0x%x)\n", offset, mem_mask);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s rop_config_w: framebuffer not enabled\n", machine().describe_context());
		return 0;
	}

	offset <<= 1; // use byte offset

	const uint8_t target_register = BIT(offset, 4, 3);
	const uint8_t target_plane = BIT(offset, 1, 3);


	switch (target_register)
	{
	case 0x0: // Read Data Register
	{
		m_state.read_plane_register = target_plane;
		const uint16_t data = fifo_r();
		LOGMASKED(LOG_ROP, "\tread plane %d data register -> 0x%x\n", target_plane, data);
		return data;
	}
	default:
		fatalerror("reading non-data register - is this valid?"); // TODO: ROP function, mask, command might be readable?
		break;
	}

	return 0x0;
}

void news_popc_device::rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "(%s) rop_config_w(0x%x, 0x%x)\n", machine().describe_context(), offset, data);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s rop_config_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	check_operation_start(offset);

	offset <<= 1; // use byte offset

	const uint8_t target_register = BIT(offset, 4, 3);
	const uint8_t target_plane = BIT(offset, 1, 3);
	switch (target_register)
	{
	case 0x0: // Read Plane Register
		// Based on the schematic, both reads and writes most likely write the "Read Plane Register" mentioned in section 3-9-8.
		m_state.read_plane_register = target_plane;
		LOGMASKED(LOG_ROP, "\tset read plane register -> 0x%x\n", target_plane);
		break;
	case 0x1: // ROP Function
	{
		const uint8_t opcode = data & 0xf;
		m_state.rop_function[target_plane] = opcode;
		LOGMASKED(LOG_ROP, "\tset plane %d function -> %s (0x%x)\n", target_plane, RASTER_OPS[opcode], opcode);
		break;
	}
	case 0x2: // ROP Mask
		m_state.rop_mask = data;
		LOGMASKED(LOG_ROP, "\tset ROP mask -> 0x%x\n", data);
		break;
	case 0x3: // Command Port
	{
		m_state.pixel_mode = !BIT(data, 0);
		// TODO: does bit 2, XEDR, need any special handling? (0 = HD BUS, 1 = Framebuffer, but the operation may be enough to distinguish them)
		m_state.x_direction = BIT(data, 2); // Copy/PCopy modes only
		m_state.y_direction = BIT(data, 3); // Copy/PCopy modes only
		m_state.mask_active = BIT(data, 4); // Copy/PCopy/HWrite modes only
		m_state.row_fill = BIT(data, 5);	// Copy/PCopy/HWrite modes only

		const uint8_t operation = BIT(data, 6, 2);
		if (operation == 0)
		{
			m_state.fb_read = true;
			m_state.fb_write = true;
			m_state.plane_copy = false;
		}
		else if (operation == 1)
		{
			m_state.fb_read = true;
			m_state.fb_write = true;
			m_state.plane_copy = true;
		}
		else if (operation == 2)
		{
			m_state.fb_read = false;
			m_state.fb_write = true;
			m_state.plane_copy = false;
		}
		else
		{
			m_state.fb_read = true;
			m_state.fb_write = false;
			m_state.plane_copy = false;
		}

		static constexpr std::string_view operations[] = {"fb->fb", "plane->fb", "hb->fb", "fb->hb"};
		LOGMASKED(LOG_ROP, "\tconfig = %s%s%s%s%s%s\n",
				  m_state.row_fill ? "rowfill " : "",
				  m_state.y_direction ? "yfwd " : "yrev ",
				  m_state.x_direction ? "xfwd " : "xrev ",
				  m_state.pixel_mode ? "pixel " : "word ",
				  m_state.mask_active ? "mask " : "",
				  operations[operation]);
		if (m_state.mask_active)
			fatalerror("mask active not implemented");
		break;
	}
	case 0x5: // Write Data Register
		LOGMASKED(LOG_ROP, "\twrite data register -> 0x%x\n", data);
		if (m_state.pixel_mode)
		{
			m_state.pixel_data = data; // TODO: if execute is not set, it probably just loads the data register (AMSKSEL/DOTM?)
		}
		else
		{
			fifo_w(data);
		}
		break;
	case 0x6: // Write Plane Register
	case 0x7: // Write Plane Register (DSC-008 driver writes to 0x6, but manual states 0x7 is the register)
	{
		const uint8_t mask = data & 0xff;
		m_state.plane_mask = mask;
		LOGMASKED(LOG_ROP, "\twrite plane mask register (via register 0x%x) -> 0x%x\n", target_register, mask);
		break;
	}
	case 0x4: // Unused?
	default:
		logerror("Unknown ROP config register 0x%x\n", target_register);
		break;
	}
}

void news_popc_device::pixel_w(uint16_t data)
{
	LOGMASKED(LOG_ROP, "(%s) pixel_w(0x%x)\n", machine().describe_context(), data);
	// TODO: remove redundant checks like these here and elsewhere
	if (!m_state.enabled())
	{
		logerror("%s pixel_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	if (!m_state.pixel_mode)
	{
		logerror("%s pixel_w: Pixel write in word mode\n", machine().describe_context());
	}

	// TODO: switch this to use the destination x/y value
	const uint32_t word_offset = coordinate_to_word_offset(m_state.destination_x, m_state.destination_y);
	const uint16_t x_bit = x_to_pixel_offset(m_state.destination_x);

	// TODO: this is temporary
	execute_with_mask([&](plane_id plane)
					  {
						const uint8_t destination = BIT(m_vram[plane][word_offset], x_bit);

						// Use the result of the ROP engine before setting the pixel
						const bool new_state = execute_rop(m_state.rop_function[plane], data, destination) & 1;
						// LOGMASKED(LOG_DATA, "pixel_w(0x%x, 0x%x) => Change (0x%x, 0x%x) from %u to %u\n", offset, data, x, y, destination, new_state ? 1u : 0u);
						uint16_t pixel = m_vram[plane][word_offset];
						pixel = (pixel & ~(1U << x_bit)) | ((new_state ? 1U : 0U) << x_bit);
						m_vram[plane][word_offset] = pixel;
					  });
}

uint16_t news_popc_device::fifo_r()
{
	if (machine().side_effects_disabled())
	{
		// Reads only happen in the forward direction, so the shift logic to peek at the word is simple.
		uint16_t peek = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y);
		return uint16_t(peek >> m_state.shift | m_state.carry[m_state.read_plane_register]);
	}

	if (!m_state.is_fb_to_host() || !m_state.exec)
	{
		logerror("%s fifo_r: when read op is not executing\n", machine().describe_context());
		return 0;
	}

	uint16_t word = 0;

	m_state.req = true; // FB executing

	if (m_state.prime_pending)
	{
		// If the source row's coordinate is greater (or less when reverse), prime the shifter,
		// because two initial reads are needed. After this, the source and destination counts will be aligned.
		word = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y);
		shift(m_state.read_plane_register, word);
		m_state.prime_pending = false;
		m_state.advance_sxa();
	}

	word = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y);
	word = shift(m_state.read_plane_register, word);

	// Advance ROCC state
	m_state.advance_sxa();
	m_state.advance_dxa();

	if (m_state.dest_words_left == 0)
	{
		end_row();
	}

	m_state.req = false; // Waiting for data from host (or done with op)

	return word;
}

void news_popc_device::fifo_w(uint16_t data)
{
	LOGMASKED(LOG_DATA, "(%s) fifo_w(0x%x)\n", machine().describe_context(), data);
	if (!m_state.enabled())
	{
		logerror("%s fifo_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	// One write kickstarts the reading process when triggered op is a read
	if (m_state.is_fb_to_host())
	{
		LOGMASKED(LOG_DATA, "%s fifo_w: start read operation\n", machine().describe_context());
		start_operation();
		return;
	}

	if (m_state.pixel_mode || !m_state.exec)
	{
		logerror("%s fifo_w: word write in pixel mode or not active, ignoring\n", machine().describe_context());
		return;
	}

	m_state.req = true; // FB executing
	if (!m_state.row_fill)
	{
		rop_cycle(data);
	}
	else
	{
		// Assume row fill always populates the rest of the destination after running input data through the shifter
		// I haven't found any evidence to the contrary.
		while (m_state.dest_words_left > 0)
		{
			execute_with_mask([&](plane_id plane)
							  {
						const uint16_t shifted_data = shift(plane, data);
						rop(plane, shifted_data); });
			// Advance ROCC state
			m_state.advance_dxa();
			m_state.advance_sxa();
		}
		end_row();
	}
	m_state.req = false; // Waiting for next host read (or op complete)
}

uint16_t news_popc_device::status_r()
{
	// LOG("%s status_r\n", machine().describe_context());
	constexpr uint16_t COLOR = 0xc0; // According to the doc, bit 6 = 1 means color framebuffer, but the kernel and ROM expect bit 7 to be 1 as well
	// Bit 5, version, is 0 for DSC-008
	return COLOR |
		   (m_state.command_complete ? 0x10 : 0x0) |
		   (m_state.vsync_irq ? 0x8 : 0x0) |
		   (m_state.vsync ? 0x4 : 0x0) |
		   (m_state.exec ? 0x2 : 0x0) |
		   (m_state.req ? 0x1 : 0x0);
}

void news_popc_device::ctrl_w(uint16_t data)
{
	LOGMASKED(LOG_CTRL, "%s ctrl_w(0x%x)\n", machine().describe_context(), data);

	const bool enabled = data & 0x1;
	if (!enabled)
	{
		reset_state();
	}

	m_state.ctrl = data & 0xff;
	if (!enabled)
	{
		LOGMASKED(LOG_CTRL, "\t\tReset");
	}
	else
	{
		LOGMASKED(LOG_CTRL, "\t\tROM %s, VSIRQ %s, ROPIRQ %s\n", m_state.ctrl & 0x2 ? "enabled" : "disabled", m_state.ctrl & 0x8 ? "enabled" : "disabled", m_state.ctrl & 0x10 ? "enabled" : "disabled");
	}

	// IRQ enable bits also clear their latches
	if (!m_state.vsync_irq_enabled())
	{
		m_state.vsync = false;
	}

	if (!m_state.command_irq_enabled())
	{
		m_state.command_complete = false;
	}

	update_irq(); // IRQ enable bits might have changed
}

void news_popc_device::reset_state()
{
	// The DSC-008 service manual does not elaborate on what is or isn't cleared on disable
	// (and system behavior doesn't seem to care).
	m_state = {};
}

void news_popc_device::check_mem_mask(uint16_t mem_mask)
{
	if (mem_mask != 0xffff)
	{
		// Registers are 16-bit. Log this just in case to chase down issues later.
		logerror("%s unexpected non-word access with mem mask 0x%x!\n", machine().describe_context(), mem_mask);
	}
}

void news_popc_device::check_operation_start(offs_t offset)
{
	if (!execution_requested(offset))
	{
		return;
	}

	if (m_state.pixel_mode)
	{
		// pixel mode operations run immediately. If there is a pixel-mode fb->fb or plane->fb copy,
		// this doesn't cover that case. The hardware might allow this even if NEWS-OS doesn't use it.
		if (m_state.is_copy() || m_state.is_pcopy()) {
			fatalerror("pixel copy not implemented"); // TODO: figure out if this is valid
		}

		pixel_w(m_state.pixel_data);
		return;
	}

	// Adjust source and destination coordinates for the reverse direction if necessary,
	// because the left edge is always inclusive (right edge exclusive).
	if (!m_state.x_direction)
	{
		--m_state.destination_x;
		--m_state.source_x;
		--m_state.limit_x;
	}

	start_operation();

	// TODO: This executes copies immediately, faster than real hardware
	if (m_state.is_fb_to_fb() && m_state.exec)
	{
		m_state.req = true; // FB executing, no input from host needed, so req will stay high throughout

		if (m_state.is_pcopy())
		{
			while (m_state.busy())
			{
				// TODO: assume read plane mask register is used to select the source plane
				const uint16_t source_data = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y, m_state.source_is_rom);
				LOGMASKED(LOG_DATA, "plane->fb: sx = 0x%x sy = 0x%x data = 0x%x\n", m_state.current_source_x, m_state.source_y, source_data);
				rop_cycle(source_data); // When the ROP is done, this will clear the status flags
			}
		}
		else
		{
			while (m_state.busy())
			{
				LOGMASKED(LOG_DATA, "fb->fb: sx = 0x%x sy = 0x%x\n", m_state.current_source_x, m_state.source_y);
				rop_cycle();
				LOGMASKED(LOG_DATA, "fb->fb: YC = 0x%x\n", m_state.limit_y);
			}
		}
	}
}

uint16_t news_popc_device::coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool rom)
{
	if (rom)
	{
		const uint32_t fb_word_offset = coordinate_to_word_offset(x, y);

		// The address lines to the HN62321BPs are swizzled to transform from the framebuffer coordinates to ROM coordinates on the fly
		// M/A16-10 map directly. MA* comes from the uPD65013G (already works in word offsets). RA1 -> MA0...RA17 -> MA16. TODO: is the top bit being chomped?

		uint32_t rom_offset = fb_word_offset & 0x1fc00; // Preserve A16-10
		rom_offset |= (fb_word_offset & 0x3f) << 4;		// Move MA5-0 to A9-4
		rom_offset |= (fb_word_offset & 0x3c0) >> 6;	// Move MA9-6 to A3-0

		LOG("Reading from Kanji ROM, coordinate = (0x%x, 0x%x) -> fb offset 0x%x -> rom offset 0x%x -> data 0x%x\n", x, y, fb_word_offset, rom_offset, m_kanji_rom[rom_offset]);
		return m_kanji_rom[rom_offset];
	}
	const uint32_t word_offset = coordinate_to_word_offset(x, y);
	return m_vram[plane][word_offset];
}

uint16_t news_popc_device::execute_rop(uint8_t opcode, uint16_t source, uint16_t destination)
{
	uint16_t result;

	switch (opcode)
	{
	case 0x0:
		result = ~source;
		break;
	case 0x1:
		result = ~(source | destination);
		break;
	case 0x2:
		result = ~source & destination;
		break;
	case 0x3:
		result = 0;
		break;
	case 0x4:
		result = ~(source & destination);
		break;
	case 0x5:
		result = ~destination;
		break;
	case 0x6:
		result = source ^ destination;
		break;
	case 0x7:
		result = source & ~destination;
		break;
	case 0x8:
		result = ~source | destination;
		break;
	case 0x9:
		result = ~(source ^ destination);
		break;
	case 0xa:
		result = destination;
		break;
	case 0xb:
		result = source & destination;
		break;
	case 0xc:
		result = 0xffff;
		break;
	case 0xd:
		result = source | ~destination;
		break;
	case 0xe:
		result = source | destination;
		break;
	case 0xf:
		result = source;
		break;
	default:
		fatalerror("invalid ROP function code 0x%x", opcode);
	}

	LOGMASKED(LOG_DATA, "execute_rop(0x%x/%s, 0x%x, 0x%x) = 0x%x\n", opcode, RASTER_OPS[opcode], source, destination, result);
	return result;
}

uint16_t news_popc_device::shift(plane_id plane, uint16_t data)
{
	// Calculate source by shifting bits and update carryover
	uint16_t result;
	if (m_state.x_direction) // L -> R
	{
		result = uint16_t(data >> m_state.shift | m_state.carry[plane]);
		m_state.carry[plane] = uint16_t(uint32_t(data) << (16 - m_state.shift) & 0xffff);
	}
	else // R -> L
	{
		const uint16_t shift_complement = (16 - m_state.shift) & 0xf;
		result = uint16_t(data << shift_complement | m_state.carry[plane]);
		m_state.carry[plane] = uint16_t(uint32_t(data) >> (16 - shift_complement) & 0xffff);
	}

	return result;
}

void news_popc_device::rop(plane_id plane, uint16_t source)
{
	const offs_t word_offset = coordinate_to_word_offset(m_state.current_destination_x, m_state.destination_y);
	const uint16_t destination = coordinate_to_data(plane, m_state.current_destination_x, m_state.destination_y);

	// Execute raster operation with the appropriate source and destination data
	uint16_t result = execute_rop(m_state.rop_function[plane], source, destination);

	LOGMASKED(LOG_DATA, "rop_cycle plane %d:\n", plane);
	LOGMASKED(LOG_DATA, "\tx,y(0x%x, 0x%x) => offs 0x%x\n", m_state.current_destination_x, m_state.destination_y, word_offset);
	LOGMASKED(LOG_DATA, "\tshift = 0x%x, source = 0x%x, carry = 0x%x, destination = 0x%x\n", m_state.shift, source, m_state.carry, destination);
	LOGMASKED(LOG_DATA, "\trop result = 0x%x\n", result);
	const bool first_word = m_state.dest_words_left == m_state.dest_words_per_row;
	const bool last_word = m_state.dest_words_left == 1;

	if (first_word) // first word of row
	{
		const uint16_t mask = m_state.x_direction ? m_state.mask1 : m_state.mask2;
		result = (result & ~mask) | (destination & mask);
	}

	if (last_word) // last word of row
	{
		const uint16_t mask = m_state.x_direction ? m_state.mask2 : m_state.mask1;
		result = (result & ~mask) | (destination & mask);
	}

	// Write result back to VRAM
	m_vram[plane][word_offset] = result;
}

void news_popc_device::rop_cycle(uint16_t data)
{
	if (m_state.prime_pending)
	{
		// If the source is ahead of the destination (in the scan direction), we need to prime the shifter so carry is correct.
		execute_with_mask([this, data](plane_id plane)
						  { shift(plane, data); });
		m_state.prime_pending = false;
		m_state.advance_sxa();

		if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
		{
			// In this case, the prime has to be written directly, because the row consisted of one source word and one destination word
			// which still triggers the priming mechanism (/PRED, set when), as the applied shift is still needed to align the source data properly.
			execute_with_mask([this](plane_id plane)
							  { rop(plane, m_state.carry[plane]); });
			// Advance ROCC state
			m_state.advance_dxa();
			m_state.advance_sxa();
		}

		// Because we are writing a word, we might have to end the row
		if (m_state.dest_words_left == 0)
		{
			end_row();
		}

		return;
	}

	execute_with_mask([this, data](plane_id plane)
					  {
			uint16_t source_data = shift(plane, data);
			rop(plane, source_data); });

	// Advance ROCC state
	m_state.advance_dxa();
	m_state.advance_sxa();

	if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
	{
		execute_with_mask([this](plane_id plane)
						  {
							  rop(plane, m_state.carry[plane]); // shifter remainder as the transaction is complete, nothing further from the source
						  });
		// Advance ROCC state
		m_state.advance_dxa();
		m_state.advance_sxa();
	}

	if (m_state.dest_words_left == 0)
	{
		end_row(); // reset X, step Y, rearm mask1, clear carry, maybe finish op
	}
}

// TODO: fix copy+paste with above
void news_popc_device::rop_cycle()
{
	if (m_state.prime_pending)
	{
		// If the source is ahead of the destination (in the scan direction), we need to prime the shifter so carry is correct.
		execute_with_mask([this](plane_id plane)
						  {
							// TODO: is this possible to be run in plane->fb copy?
							const uint16_t source_data = coordinate_to_data(plane, m_state.current_source_x, m_state.source_y, m_state.source_is_rom);
							shift(plane, source_data); });
		m_state.prime_pending = false;
		m_state.advance_sxa();

		if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
		{
			// In this case, the prime has to be written directly, because the row consisted of one source word and one destination word
			// which still triggers the priming mechanism (/PRED, set when), as the applied shift is still needed to align the source data properly.
			execute_with_mask([this](plane_id plane)
							  { rop(plane, m_state.carry[plane]); });
			// Advance ROCC state
			m_state.advance_dxa();
			m_state.advance_sxa();
		}

		// Because we are writing a word, we might have to end the row
		if (m_state.dest_words_left == 0)
		{
			end_row();
		}

		return;
	}

	execute_with_mask([this](plane_id plane)
					  {
							// TODO: is this possible to be run in plane->fb copy?
			uint16_t source_data = coordinate_to_data(plane, m_state.current_source_x, m_state.source_y, m_state.source_is_rom);

			source_data = shift(plane, source_data);
			rop(plane, source_data); });
	// Advance ROCC state
	m_state.advance_dxa();
	m_state.advance_sxa();

	if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
	{
		execute_with_mask([this](plane_id plane)
						  {
							  rop(plane, m_state.carry[plane]); // shifter remainder as the transaction is complete, nothing further from the source
						  });

		// Advance ROCC state
		m_state.advance_dxa();
		m_state.advance_sxa();
	}

	if (m_state.dest_words_left == 0)
	{
		end_row(); // reset X, step Y, rearm mask1, clear carry, maybe finish op
	}
}

void news_popc_device::end_row()
{
	m_state.current_destination_x = m_state.destination_x;
	m_state.current_source_x = m_state.source_x;
	m_state.advance_dya();
	m_state.advance_sya();
	m_state.clear_carry();

	if (!m_state.limit_y)
	{
		end_operation();
	}
	else
	{
		m_state.dest_words_left = m_state.dest_words_per_row;
		m_state.source_words_left = m_state.source_words_per_row;
		m_state.prime_pending = m_state.prime;
		--m_state.limit_y;
	}
}

void news_popc_device::start_operation()
{
	LOGMASKED(LOG_ROP, "start_operation()\n"); // TODO: move to be after exec check
	if (m_state.exec)
	{
		// op already started, ignore
		return;
	}

	// The DSC-008 section of the NWS-15xx service manual implies that the direction bit is not
	// supported/used for reads. For now, assume the same for the NWB-512.
	if (m_state.is_fb_to_host() && !m_state.x_direction)
	{
		logerror("%s start_operation: Reverse reads are not supported, skipping\n", machine().describe_context());
		return;
	}

	// Set exec flag as operation is starting.
	// req will be set only while the fb is actively doing something
	m_state.exec = true;

	// Latch SRXA and DRXA into SXA and DXA
	m_state.current_destination_x = m_state.destination_x;
	m_state.current_source_x = m_state.source_x;

	// Compute the phase of the source and destination (used to determine how the shifter is loaded)
	const uint16_t src_phase = (m_state.x_direction ? m_state.source_x : ~m_state.source_x) & 15;
	const uint16_t dest_phase = (m_state.x_direction ? m_state.destination_x : ~m_state.destination_x) & 15;
	const bool read = !m_state.fb_write;

	// fwd: [dest, limit), rev: [limit, dest), but read is inclusive rather than exclusive and only works in the forward direction.
	const uint16_t width = (m_state.x_direction ? m_state.limit_x - m_state.destination_x : m_state.destination_x - m_state.limit_x) + (read ? 1 : 0);

	m_state.prime = src_phase > dest_phase; // In this case, we will need to fetch an extra word from the source
	m_state.prime_pending = m_state.prime;

	m_state.dest_words_per_row = ((dest_phase + width + 15) >> 4)									  // Round up by adding 15 to ensure all words are captured
								 - (read && m_state.prime ? 1 : 0);									  // Will read one fewer words per row if we need to prime the shifter to align
	m_state.source_words_per_row = read ? m_state.dest_words_per_row : (src_phase + width + 15) >> 4; // Not used for reads

	m_state.source_words_left = m_state.source_words_per_row;
	m_state.dest_words_left = m_state.dest_words_per_row;
	LOGMASKED(LOG_DATA, "start_operation: Source words per row: %d, Destination words per row: %d, priming required = %s\n", m_state.source_words_per_row, m_state.dest_words_per_row, m_state.prime ? "yes" : "no");

	// If writing to the framebuffer, update masks to preserve bits that shouldn't be modified
	if (m_state.fb_write)
	{
		uint16_t x_lo, x_hi;
		if (m_state.x_direction)
		{
			x_lo = m_state.destination_x;
			x_hi = m_state.limit_x - 1;
		}
		else
		{
			x_lo = m_state.limit_x + 1;
			x_hi = m_state.destination_x;
		}
		m_state.mask1 = ~(0xffff >> (x_lo & 0xf));
		m_state.mask2 = 0xffff >> ((x_hi & 0xf) + 1);
	}

	// Sanity-check to avoid causing unexpected member variable wrapping issues in the driver.
	// I never saw these cases while testing, and I am not sure yet what real hardware would do here.
	if (m_state.dest_words_per_row == 0)
	{
		logerror("%s start_operation: unexpected empty operation detected, skipping\n", machine().describe_context());
		end_operation();
	}
	else if (m_state.x_direction ? (m_state.destination_x > m_state.limit_x) : (m_state.limit_x > m_state.destination_x))
	{
		logerror("%s start_operation: invalid destination/limit configuration, skipping\n", machine().describe_context());
		end_operation();
	}
}

void news_popc_device::end_operation()
{
	LOGMASKED(LOG_ROP, "ROP completed!\n");
	m_state.req = false;
	m_state.exec = false;
	m_state.command_complete = true;

	// The DSC-008 instruction manual mentions that SRXA/DRXA[3:0] are cleared independently (see: /CLRDEST and /SFH).
	// This may not be accurate. Hardware confirmation is needed.
	m_state.source_x &= ~0xf;
	m_state.destination_x &= ~0xf;

	update_irq();
}

void news_popc_device::update_irq()
{
	const bool vsync_irq_state = m_state.vsync_irq_enabled() && m_state.vsync;
	if (m_state.vsync_irq != vsync_irq_state)
	{
		m_state.vsync_irq = vsync_irq_state;
		m_vsync_irq(m_state.vsync_irq);
	}

	const bool command_irq_state = m_state.command_irq_enabled() && m_state.command_complete;
	if (m_state.command_irq != command_irq_state)
	{
		m_state.command_irq = command_irq_state;
		m_command_irq(m_state.command_irq);
	}
}

ROM_START(news_popc)
// 2 x HN62321BP (128K x 8-bit mask ROM)
// TODO (reminder): indent ROM_LOAD back, leaving for now to be able to run autoformatter
ROM_REGION16_BE(0x40000, "krom", ROMREGION_ERASEFF)
ROM_LOAD16_BYTE("aa1.ic14", 0x00000, 0x20000, CRC(db274954) SHA1(4bc9b8a862ce9bdbf43c70f84921253876e21e58))
ROM_LOAD16_BYTE("aa2.ic15", 0x00001, 0x20000, CRC(0d7686c7) SHA1(b0be18166b4690518e6a11ea194cc1c7a1ea6347))
ROM_END

const tiny_rom_entry *news_popc_device::device_rom_region() const
{
	return ROM_NAME(news_popc);
}
