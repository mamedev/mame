// license:BSD-3-Clause
// copyright-holders:Brice Onken

/*
 * Sony NWB-512 Monochrome Framebuffer and NWP-512D 15" Monochrome CRT Monitor
 *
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
 *     Note: The service manual for the 1500 series describes in detail how the raster operations generally work.
 *     However, while the newer framebuffers use a similar raster engine (using the WSC-SBLT that is an upgraded
 *     version of the CXD1029) and operate in a similar way, the surrounding details are different.
 *     I might not have captured all of those differences accurately yet.
 *  - http://bitsavers.org/pdf/sony/news/Sony_NEWS_Technical_Manual_3ed_199103.pdf
 *
 * TODO:
 *   - Add NEWS I/O Bus slot and convert this to it instead of regular device
 *   - Cycle-accurate timing (especially for fb->fb copies and status bits)
 *   - Interrupt support for CPU-only models (iopboot, mrx, and the monitor don't use them because they have the free cycles to poll)
 *   - Refactoring for multiplanar framebuffer support (NWB-225A color framebuffer, etc.). The implementation uses the same raster operation controller,
 *     so the eventual drivers for those (when ROM dumps and board pictures are available) will be able to share code with the NWB-512.
 *   - Determine dimming amounts from real hardware
 */

#include "emu.h"

#include "nwb_512.h"

#define LOG_CTRL (1U << 1)
#define LOG_ROP (1U << 2)
#define LOG_DATA (1U << 3)

#define VERBOSE 0
#include "logmacro.h"

DEFINE_DEVICE_TYPE(NWB_512, nwb_512_device, "nwb_512", "Sony NWB-512 monochrome framebuffer")

// The framebuffer font is only rendered properly if bit 5 is set.
// This might be some kind of ID or revision flag for the Kanji ROM (or the framebuffer as a whole).
nwb_512_device::nwb_512_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) : news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>(mconfig, NWB_512, tag, owner, clock, 2048, 2048, 0x20),
																											 m_nwp_512d(*this, "nwp_512d")
{
}

void nwb_512_device::map(address_map &map)
{
	map(0x00000, 0x0ffff).w(FUNC(nwb_512_device::destination_w));
	map(0x1a000, 0x1bfff).w(FUNC(nwb_512_device::pixel_w));
	map(0x20000, 0x27fff).w(FUNC(nwb_512_device::source_w));
	map(0x40000, 0x55fff).w(FUNC(nwb_512_device::limit_w));
	map(0x60000, 0x60fff).w(FUNC(nwb_512_device::rop_config_w));
	map(0x70000, 0x70fff).rw(FUNC(nwb_512_device::fifo_r), FUNC(nwb_512_device::fifo_w));
	map(0x80000, 0x80001).rw(FUNC(nwb_512_device::status_r), FUNC(nwb_512_device::ctrl_w));
	map(0xa0000, 0xa0003).noprw(); // Unknown, possibly planemask on multiplanar graphics cards with the same ROP engine

	map(0xc0000, 0xfffff).rom().region("krom", 0);
}

void nwb_512_device::device_start()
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

void nwb_512_device::device_add_mconfig(machine_config &config)
{
	// Sony NWP-512D 15" Monochrome CRT Monitor
	constexpr uint16_t HORIZONTAL = 816;
	constexpr uint16_t VERTICAL = 1024;

	// TODO: measure or find documentation for video timing
	// The board has a 70.7 MHz crystal
	// 1066 total lines guessed based on SXGA 1280*1024 mode
	// 1106 total horizontal clocks calculated to give ~59.97 Hz refresh
	SCREEN(config, m_nwp_512d);
	m_nwp_512d->set_raw(70.7_MHz_XTAL,
			1106, 0, HORIZONTAL,
			1066, 0, VERTICAL);
	m_nwp_512d->set_physical_aspect(4, 5); // portrait mode CRT, square-ish pixels/~4:5 ratio assumed
	m_nwp_512d->set_screen_update(FUNC(nwb_512_device::screen_update));
}

u32 nwb_512_device::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	const rgb_t white = current_dim_color();
	const rgb_t black = rgb_t::black();
	const uint16_t *const vram = m_vram[0];

	for (int y = cliprect.top(); y <= cliprect.bottom(); ++y)
	{
		// VRAM consists of two types of memory chips:
		// 4x NEC uPD41264C-12 64K x 4 dual-port DRAM chips (visible screen and small off-screen area)
		// 12x Fujitsu MB81464-12 64K x 4 DRAM chips (off-screen buffer)
		const uint16_t *const row = &vram[coordinate_to_word_offset(0, y)]; // Y: 2048 / 8 = 256 bytes per row, not all visible.
		uint32_t *dst_pixel = &bitmap.pix(y, cliprect.min_x);

		for (int x = cliprect.left(); x <= cliprect.right(); ++x)
		{
			// The NWB-512 is a dimmable pure-monochrome display. Based on pictures of the similar NWS-711 monitor
			// and the fact that NEWS Desk looks as it does on the laptop displays when assuming black-on-white,
			// the NWB-512 is most likely also black-on-white (1 = black, 0 = white).
			*dst_pixel++ = BIT(row[x >> 4], x_to_pixel_offset(x)) ? black : white;
		}
	}

	return 0;
}

void nwb_512_device::destination_w(offs_t offset, uint16_t data, uint16_t mem_mask)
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

void nwb_512_device::source_w(offs_t offset, uint16_t data, uint16_t mem_mask)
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

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	LOGMASKED(LOG_ROP, "Source set to (0x%x, 0x%x)\n", m_state.source_x, m_state.source_y);
	check_operation_start(offset);
}

void nwb_512_device::limit_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s limit_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s limit_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	// The read/write bits seem to be set here in a slightly different way from the DSC-008.
	// This behavior is an educated guess based on what iopboot, mrx, the NWS-800 monitor, and NWS-3800 monitor expect.
	const bool write_op_start = execution_requested(offset);
	m_state.fb_write = write_op_start;                              // A14 = start write op
	m_state.fb_read = !write_op_start || (offset & (0x10000 >> 1)); // A14 clear = read only, otherwise read source type from A16 if writing

	m_state.limit_x = x_address(data);
	m_state.limit_y = y_address(offset);

	LOGMASKED(LOG_ROP, "Limit set to (0x%x, 0x%x) x word offset = 0x%x, source=%s destination=%s\n", m_state.limit_x, m_state.limit_y, (m_state.limit_x - 1) >> 4, m_state.fb_read ? "fb" : "host", m_state.fb_write ? "fb" : "host");
	check_operation_start(offset);
}

void nwb_512_device::rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "(%s) rop_config_w(0x%x, 0x%x)\n", machine().describe_context(), offset, data);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s rop_config_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	// These mappings are an educated guess based on NWS-1500 service manual and iopboot/mrx behavior
	// Experimentation on hardware or an NWB-512/DSC-001 service manual would be required to determine the function of the
	// other bits, since the DSC-008 probably differs from this card.
	offset <<= 1; // use byte offset
	m_state.x_direction = offset & 0x10;
	m_state.y_direction = offset & 0x20;
	m_state.row_fill = offset & 0x80;
	m_state.pixel_mode = offset & 0x800;

	const bool load_rop_function = offset & 0x400;
	if (load_rop_function)
	{
		m_state.rop_function[0] = data & 0xf;
	}

	LOGMASKED(LOG_ROP, "\t%s%s%s%s%s\n",
			m_state.row_fill ? "rowfill " : "",
			m_state.y_direction ? "yfwd " : "yrev ",
			m_state.x_direction ? "xfwd " : "xrev ",
			m_state.pixel_mode ? "pixel " : "word ",
			load_rop_function ? util::string_format("func=0x%x/%s", m_state.rop_function[0], RASTER_OPS[m_state.rop_function[0]]) : "");
}

void nwb_512_device::pixel_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "(%s) pixel_w(0x%x, 0x%x)\n", machine().describe_context(), offset, data);
	check_mem_mask(mem_mask);
	if (!m_state.enabled())
	{
		logerror("%s pixel_w: framebuffer not enabled\n", machine().describe_context());
		return;
	}

	if (!m_state.pixel_mode)
	{
		logerror("%s pixel_w: Pixel write in word mode\n", machine().describe_context());
	}

	// Set pixel to 1 at X (data), Y (offset[12:1])
	const uint16_t x = x_address(data);
	const uint16_t y = y_address(offset);
	const uint32_t word_offset = coordinate_to_word_offset(x, y);
	const uint16_t x_bit = x_to_pixel_offset(x);
	const uint8_t destination = BIT(m_vram[0][word_offset], x_bit);

	// Use the result of the ROP engine before setting the pixel
	const bool new_state = execute_rop(m_state.rop_function[0], 1, destination) & 1;
	LOGMASKED(LOG_DATA, "pixel_w(0x%x, 0x%x) => Change (0x%x, 0x%x) from %u to %u\n", offset, data, x, y, destination, new_state ? 1u : 0u);

	// Set desired pixel
	uint16_t pixel = m_vram[0][word_offset];
	pixel = (pixel & ~(1U << x_bit)) | ((new_state ? 1U : 0U) << x_bit);
	m_vram[0][word_offset] = pixel;
}

uint16_t nwb_512_device::fifo_r(offs_t offset, uint16_t mem_mask)
{
	LOGMASKED(LOG_DATA, "(%s) fifo_r(0x%x, 0x%x)\n", machine().describe_context(), offset, mem_mask);
	check_mem_mask(mem_mask);
	return news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>::fifo_r();
}

void nwb_512_device::fifo_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	check_mem_mask(mem_mask);
	news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>::fifo_w(data);
}

void nwb_512_device::reset_state()
{
	news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>::reset_state();
	m_state.plane_mask = 0x1; // Monochrome FB always has its only plane active
}

ROM_START(nwb_512)
// NWB-512 Kanji ROM
ROM_REGION32_BE(0x40000, "krom", 0)
ROM_LOAD16_BYTE("hn62301ap-aa1.ic128", 0x0000, 0x20000, CRC(3eaa0dbc) SHA1(9c4e66cc122fd60963f51649c945cdfc39f230eb))
ROM_LOAD16_BYTE("hn62301ap-aa2.ic127", 0x0001, 0x20000, CRC(b8705af7) SHA1(915333f082ecbfee512f1166fc38d9dd29dcaf26))
ROM_END

const tiny_rom_entry *nwb_512_device::device_rom_region() const
{
	return ROM_NAME(nwb_512);
}
