// license:BSD-3-Clause
// copyright-holders:Brice Onken

/*
 * Sony NEWS/popNEWS POP-COLOR Framebuffer
 *
 * The POP-COLOR is an internal NEWS card (board DSC-008) that provides an 8-plane color output at 1024x768
 * resolution. It has hardware-accelerated graphics, provided by the Sony WSC-SBLT raster operation controllers,
 * and pairs with the NWP-515 14" or NWP-519 17" color CRT displays.
 *
 * This expansion card supports at least the following NEWS workstations:
 *  - NWS-1460
 *  - NWS-1530/80
 *  - PWS-1560
 *
 * Sources:
 *  - http://bitsavers.org/pdf/sony/news/1580/9-974-300-11_NWS-1510_1530_1580_EK_Model_Service_Manual_1989.pdf
 *  - http://bitsavers.org/pdf/sony/news/Sony_NEWS_Technical_Manual_3ed_199103.pdf
 *
 * TODO:
 *   - Cycle-accurate timing (especially for fb->fb copies and status bits)
 *   - Emulate the DIP switches that set the address range.
 *   - Per-word ROP Mask mode (NEWS-OS seems not to use it, but some other software could)
 *   - Convert to NEWS I/O bus slot interface
 */

#include "emu.h"

#include "news_popc.h"

#include <string_view>

#define LOG_ROP (1U << 1)

#define VERBOSE (0)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(NEWS_POPC, news_popc_device, "news_popc", "Sony POP-COLOR framebuffer")

namespace
{

// According to the doc, bit 6 = 1 means color framebuffer, but the kernel and ROM expect bit 7 to be 1 as well.
// It is a floating LS541 input pin in the schematic, which means it will (more or less) always return 1.
// Bit 5, version, is 0 for DSC-008
constexpr uint8_t POPCOLOR_STATUS_BASE = 0xc0;

constexpr uint16_t KROM_SELECT = 0x800; // Y[11] is used as the ROM select line
constexpr uint16_t KROM_Y_MASK = 0x7ff; // Y bits that reach the ROM (Y[10:0] -> MA[16:6])

} // namespace

news_popc_device::news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	news_cxd1029_family_device<8, 1024, 1024>(mconfig, NEWS_POPC, tag, owner, clock, POPCOLOR_STATUS_BASE),
	m_nwp_515(*this, "nwp_515"),
	m_ramdac(*this, "ramdac"),
	m_crtc(*this, "crtc"),
	m_kanji_rom(*this, "krom")
{
}

void news_popc_device::map(address_map &map)
{
	map(0x00000, 0x00001).rw(FUNC(news_popc_device::status_r), FUNC(news_popc_device::ctrl_w));
	map(0x02000, 0x02001).mirror(0xfe).m(m_crtc, FUNC(hd6345_device::map)); // mirror is a guess
	map(0x04000, 0x04007).umask32(0x00ff00ff).m(m_ramdac, FUNC(bt458_device::map));
	map(0x20000, 0x27fff).rw(FUNC(news_popc_device::rop_config_r), FUNC(news_popc_device::rop_config_w));
	map(0x28000, 0x2ffff).w(FUNC(news_popc_device::destination_w));
	map(0x30000, 0x37fff).w(FUNC(news_popc_device::source_w));
	map(0x38000, 0x3ffff).w(FUNC(news_popc_device::limit_w));
}

void news_popc_device::device_add_mconfig(machine_config &config)
{
	news_cxd1029_family_device<8, 1024, 1024>::device_add_mconfig(config);

	// Sony NWP-515 14" Color CRT Monitor
	SCREEN(config, m_nwp_515);

	// AM81C458-80JC
	BT458(config, m_ramdac, 64.0_MHz_XTAL);

	// HD6445 CRTC
	HD6345(config, m_crtc, 64.0_MHz_XTAL / 16);
	m_crtc->set_screen(m_nwp_515);
	m_crtc->out_vsync_callback().set(FUNC(news_popc_device::on_vsync_changed));
	m_crtc->set_update_row_callback(FUNC(news_popc_device::update_row));
	m_crtc->set_char_width(16);
	m_crtc->set_show_border_area(false);
	m_nwp_515->set_screen_update(m_crtc, FUNC(hd6345_device::screen_update));
}

void news_popc_device::check_operation_start(offs_t offset)
{
	// On SBLT, pixel mode operations run immediately using the pixel/location data written before.
	// The CXD1029 flavor has a separate port for pixel writes that is written to after the
	// setup process, with the coordinates set by the write instead.
	if (execution_requested(offset) && m_state.pixel_mode)
	{
		if (m_state.is_copy())
		{
			// The service manual does not mention a pixel copy mode
			logerror("%s: pixel copy not implemented\n", machine().describe_context());
		}
		else
		{
			pixel_write(m_state.destination_x, m_state.destination_y, m_state.write_data);
		}
		return;
	}

	news_cxd1029_family_device<8, 1024, 1024>::check_operation_start(offset);
}

uint16_t news_popc_device::coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool source) const
{
	// On WSC-SBLT cards, ROM is mapped above the framebuffer region starting at KROM_SELECT (0x800).
	if (source && m_state.kanji_rom_enabled() && (y & KROM_SELECT) && !m_state.xedr)
	{
		// Note: the math here assumes the SBLT's coordinate widths. If later cards use a similar engine but use bits above X[9], this will need to be made generic.
		// The address lines to the HN62321BPs are swizzled to transform from the framebuffer coordinates to ROM coordinates on the fly
		// M/A16-10 map directly. MA* comes from the uPD65013G (already works in word offsets). RA1 -> MA0...RA17 -> MA16.
		const uint32_t fb_word_offset = ((y & KROM_Y_MASK) << 6) | ((x & X_MASK) >> 4);

		uint32_t rom_offset = fb_word_offset & 0x1fc00; // Preserve A16-10
		rom_offset |= (fb_word_offset & 0x3f) << 4;     // Move MA5-0 to A9-4
		rom_offset |= (fb_word_offset & 0x3c0) >> 6;    // Move MA9-6 to A3-0
		return m_kanji_rom[rom_offset];
	}

	return news_cxd1029_family_device<8, 1024, 1024>::coordinate_to_data(plane, x, y, source);
}

MC6845_UPDATE_ROW(news_popc_device::update_row)
{
	uint32_t *dst = &bitmap.pix(y); // Starting address of row we are drawing
	const uint32_t line = (BIT(ma, 6, 7) << 3) | (ra & 7); // VY9-VY0 on schematic comes from MA12-MA6, RA2-RA0

	for (int x = 0; x < x_count; x++) // Runs for each character column we are drawing
	{
		const uint32_t word = (line << 6) | x; // Each row is 64 words, so x is the lower 6 bits of the word address.

		std::array<uint16_t, 8> data{};
		for (int plane = 0; plane < 8; plane++)
		{
			data[plane] = m_vram[plane][word];
		}

		for (int bit = 15; bit >= 0; bit--)
		{
			uint8_t color = 0;
			for (int plane = 0; plane < 8; plane++)
			{
				color |= BIT(data[plane], bit) << plane;
			}
			*dst++ = m_ramdac->pen_color(color);
		}
	}
}

void news_popc_device::limit_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s limit_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!check_enabled()) return;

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
	if (!check_enabled()) return 0;

	offset <<= 1; // use byte offset

	const uint8_t target_register = BIT(offset, 4, 3);
	const uint8_t target_plane = BIT(offset, 1, 3);

	if (machine().side_effects_disabled())
	{
		return peek(target_plane);
	}
	else if (target_register != 0)
	{
		// This doesn't seem to be possible, but I might have missed something on the schematic.
		logerror("%s rop_config_r: register offset 0x%x other than the Read Data Register!\n", machine().describe_context(), target_register);
	}

	m_state.read_plane_register = target_plane;

	const uint16_t data = fifo_read();
	LOGMASKED(LOG_ROP, "\tread plane %d data register -> 0x%x\n", target_plane, data);
	return data;
}

void news_popc_device::rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "(%s) rop_config_w(0x%x, 0x%x)\n", machine().describe_context(), offset, data);
	check_mem_mask(mem_mask);
	if (!check_enabled()) return;

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	offset <<= 1; // use byte offset

	const uint8_t target_register = BIT(offset, 4, 3);
	const uint8_t target_plane = BIT(offset, 1, 3);
	switch (target_register)
	{
	case 0x0: // Read Plane Register (for inter-plane copies)
		m_state.read_plane_register = data & 0x7;
		LOGMASKED(LOG_ROP, "\tset read plane register -> 0x%x\n", m_state.read_plane_register);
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
		m_state.xedr = BIT(data, 1);
		m_state.x_direction = BIT(data, 2); // Copy/PCopy modes only
		m_state.y_direction = BIT(data, 3); // Copy/PCopy modes only
		m_state.mask_mode = BIT(data, 4);   // Copy/PCopy/HWrite modes only
		m_state.row_fill = BIT(data, 5);    // Copy/PCopy/HWrite modes only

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
				m_state.mask_mode ? "mask " : "",
				operations[operation]);
		break;
	}
	case 0x5: // Write Data Register
		LOGMASKED(LOG_ROP, "\twrite data register -> 0x%x\n", data);
		m_state.write_data = data;
		break;
	case 0x6: // Write Plane Register
	case 0x7: // Write Plane Register (POP-COLOR driver writes to 0x6, but manual states 0x7 is the register)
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

	check_operation_start(offset >> 1);

	// When a write op is running, this write allows the next ROP to run.
	if (target_register == 0x5 && !m_state.pixel_mode)
	{
		fifo_write(m_state.write_data);
	}
}

ROM_START(news_popc)
	// DSC-008 Kanji ROM, 2 x HN62321BP (128K x 8-bit mask ROM)
	ROM_REGION16_BE(0x40000, "krom", 0)
	ROM_LOAD16_BYTE("hn62321bp-aa1.ic14", 0x00000, 0x20000, CRC(db274954) SHA1(4bc9b8a862ce9bdbf43c70f84921253876e21e58))
	ROM_LOAD16_BYTE("hn62321bp-aa2.ic15", 0x00001, 0x20000, CRC(0d7686c7) SHA1(b0be18166b4690518e6a11ea194cc1c7a1ea6347))
ROM_END

const tiny_rom_entry *news_popc_device::device_rom_region() const
{
	return ROM_NAME(news_popc);
}
