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

DEFINE_DEVICE_TYPE(NEWS_POPC, news_popc_device, "popc", "Sony popNEWS Color Framebuffer")

// According to the doc, bit 6 = 1 means color framebuffer, but the kernel and ROM expect bit 7 to be 1 as well.
// Bit 5, version, is 0 for DSC-008
news_popc_device::news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) : news_cxd1029_family_device<NewsRopEngineType::SBLT, 8>(mconfig, NEWS_POPC, tag, owner, clock, 1024, 1024, 0xc0),
																												 m_nwp_515(*this, "nwp_515"),
																												 m_ramdac(*this, "ramdac"),
																												 m_crtc(*this, "crtc")
{
	set_kanji_rom("krom");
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
	// TODO: move this to base class, only add unique stuff from this class (if any)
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
	switch (target_register)
	{
	case 0x0: // Read Data Register
	{
		const uint8_t target_plane = BIT(offset, 1, 3);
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

	check_operation_start(offset); // TODO: should this happen after the switch-case for pixel data to be correct?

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
	case 0x2:					 // ROP Mask
		m_state.rop_mask = data; // TODO: use this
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
