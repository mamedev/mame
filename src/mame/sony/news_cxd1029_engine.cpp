// license:BSD-3-Clause
// copyright-holders:Brice Onken

/*
 * Sony CXD1029 family framebuffers
 *
 * The early Sony NEWS framebuffers used the CXD1029 ROP chip alongside a cycle controller to provide accelerated monochrome and color graphics.
 * Sony iterated on this design with the WSC-SBLT ROP chip, which is an upgraded CXD1029 that also includes support for two planes at once.
 * The Raster Operation Cycle Controller of the WSC-SBLT framebuffers (like those used in the NEWS/popNEWS 15xx series) maintains many similarities
 * with the CXD1029 framebuffers. This class handles the common details of the CXD1029/WSC-SBLT and their associated ROCCs. Derived classes handle
 * the card-specific differences and the outputs, as those are different between generations of card as well as between the monochrome and color cards.
 *
 * Known framebuffers that could use this class (incomplete list):
 *  - NWB-512 (DSC-001): Monochrome framebuffer expansion card (models with the original 16-bit expansion bus like the NWS-800, NWS-1700, and NWS-3800)
 *  - NWB-225A (DSC-???): Color framebuffer expansion card (models with the original 16-bit expansion bus like the NWS-800, NWS-1700, and NWS-3800)
 *  - DSC-007: POP-MONO framebuffer (integrated framebuffer card for NEWS/popNEWS 15xx series, and likely the 14xx)
 *  - DSC-008: POP-COLOR framebuffer (integrated framebuffer card for NEWS/popNEWS 15xx series, and likely the 14xx)
 *
 * Sources:
 *  - http://bitsavers.org/pdf/sony/news/1580/9-974-300-11_NWS-1510_1530_1580_EK_Model_Service_Manual_1989.pdf
 *  - http://bitsavers.org/pdf/sony/news/Sony_NEWS_Technical_Manual_3ed_199103.pdf
 *
 * TODO:
 *   - Add NEWS I/O Bus slot and convert this to it instead of regular device
 *   - Cycle-accurate timing (especially for fb->fb copies and status bits)
 *   - Determine dimming amounts for the monochrome framebuffers from real hardware
 */

#include "emu.h"

#include "news_cxd1029_engine.h"

#define LOG_CTRL (1U << 1)
#define LOG_ROP (1U << 2)
#define LOG_DATA (1U << 3)

#define VERBOSE (0)
#include "logmacro.h"

namespace
{
constexpr uint16_t KROM_SELECT = 0x800; // Y[11] is used as the ROM select line
constexpr uint16_t KROM_Y_MASK = 0x7ff; // Y bits that reach the ROM (Y[10:0] -> MA[16:6])
} // namespace

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::device_start()
{
	save_item(NAME(m_irq_state));
	save_item(NAME(m_state.ctrl));
	save_item(NAME(m_state.destination_x));
	save_item(NAME(m_state.current_destination_x));
	save_item(NAME(m_state.destination_y));
	save_item(NAME(m_state.source_x));
	save_item(NAME(m_state.current_source_x));
	save_item(NAME(m_state.source_y));
	save_item(NAME(m_state.limit_x));
	save_item(NAME(m_state.limit_y));
	save_item(NAME(m_state.plane_mask));
	save_item(NAME(m_state.read_plane_register));
	save_item(NAME(m_state.rop_function));
	save_item(NAME(m_state.rop_mask));
	save_item(NAME(m_state.req));
	save_item(NAME(m_state.exec));
	save_item(NAME(m_state.vsync));
	save_item(NAME(m_state.vsync_irq));
	save_item(NAME(m_state.command_irq));
	save_item(NAME(m_state.x_direction));
	save_item(NAME(m_state.y_direction));
	save_item(NAME(m_state.row_fill));
	save_item(NAME(m_state.fb_read));
	save_item(NAME(m_state.fb_write));
	save_item(NAME(m_state.pixel_mode));
	save_item(NAME(m_state.xedr));
	save_item(NAME(m_state.mask_mode));
	save_item(NAME(m_state.plane_copy));
	save_item(NAME(m_state.shift));
	save_item(NAME(m_state.source_words_per_row));
	save_item(NAME(m_state.dest_words_per_row));
	save_item(NAME(m_state.source_words_left));
	save_item(NAME(m_state.dest_words_left));
	save_item(NAME(m_state.mask1));
	save_item(NAME(m_state.mask2));
	save_item(NAME(m_state.write_data));
	save_item(NAME(m_state.prime));
	save_item(NAME(m_state.prime_pending));
	save_item(NAME(m_state.carry));
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::device_reset()
{
	reset_state();
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::reset_state()
{
	// The DSC-008 service manual does not elaborate on what is or isn't cleared on disable
	// (and system behavior doesn't seem to care).
	const bool preserve_vsync = m_state.vsync; // VSYNC is not latched
	m_state = {};
	m_state.vsync = preserve_vsync;

	update_irq();
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::pixel_write(uint16_t data)
{
	LOGMASKED(LOG_ROP, "(%s) pixel_write(0x%x)\n", machine().describe_context(), data);
	if (!m_state.pixel_mode)
	{
		logerror("%s pixel_write: Pixel write in word mode\n", machine().describe_context());
	}

	const uint32_t word_offset = coordinate_to_word_offset(m_state.destination_x, m_state.destination_y);
	const uint16_t x_bit = x_to_pixel_offset(m_state.destination_x);
	execute_with_planemask([&](plane_id plane)
	{
		const uint8_t destination = BIT(m_vram[plane][word_offset], x_bit);
		const bool new_state = execute_rop(m_state.rop_function[plane], data, destination) & 1;

		uint16_t pixel = m_vram[plane][word_offset];
		pixel = (pixel & ~(1U << x_bit)) | ((new_state ? 1U : 0U) << x_bit);
		m_vram[plane][word_offset] = pixel;
	});
}

template <news_rop_engine_type Engine, int PlaneCount>
uint16_t news_cxd1029_family_device<Engine, PlaneCount>::fifo_read()
{
	if (machine().side_effects_disabled())
	{
		return peek(m_state.read_plane_register);
	}

	if (!m_state.is_read() || !m_state.exec)
	{
		logerror("%s fifo_read: when read op is not executing\n", machine().describe_context());
		return 0;
	}

	uint16_t word = 0;

	m_state.req = true; // FB executing

	if (m_state.prime_pending)
	{
		// If the source row's coordinate is greater (or less when reverse), prime the shifter,
		// because two initial reads are needed. After this, the source and destination counts will be aligned.
		word = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y, true);
		shift(m_state.read_plane_register, word);
		m_state.prime_pending = false;
		m_state.advance_sxa();
	}

	word = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y, true);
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

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::fifo_write(uint16_t data)
{
	LOGMASKED(LOG_DATA, "(%s) fifo_write(0x%x)\n", machine().describe_context(), data);

	// One write kickstarts the reading process when triggered op for the early framebuffers
	if (!is_sblt() && m_state.is_read())
	{
		LOGMASKED(LOG_DATA, "%s fifo_write: start read operation\n", machine().describe_context());
		start_operation();
		return;
	}
	else if (m_state.is_read())
	{
		logerror("%s fifo_write: write to fifo when executing readback, ignoring\n", machine().describe_context());
		return;
	}

	if (m_state.pixel_mode || !m_state.exec)
	{
		logerror("%s fifo_write: word write in pixel mode or not active, ignoring\n", machine().describe_context());
		return;
	}

	m_state.req = true; // FB executing
	if (!m_state.row_fill)
	{
		rop_cycle(fill_source_data(data));
	}
	else
	{
		// Assume row fill always populates the rest of the destination after running input data through the shifter
		// I haven't found any evidence to the contrary.
		while (m_state.dest_words_left > 0)
		{
			execute_with_planemask([&](plane_id plane)
			{
				const uint16_t shifted_data = shift(plane, data);
				rop(plane, shifted_data);
			});
			// Advance ROCC state
			m_state.advance_dxa();
			m_state.advance_sxa();
		}
		end_row();
	}
	m_state.req = false; // Waiting for next host read (or op complete)
}

template <news_rop_engine_type Engine, int PlaneCount>
uint16_t news_cxd1029_family_device<Engine, PlaneCount>::status_r()
{
	return STATUS_BASE |
		   (m_state.command_irq ? 0x10 : 0x0) |
		   (m_state.vsync_irq ? 0x8 : 0x0) |
		   (m_state.vsync ? 0x4 : 0x0) |
		   (m_state.exec ? 0x2 : 0x0) |
		   (m_state.req ? 0x1 : 0x0);
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::ctrl_w(uint16_t data)
{
	const bool enabled = data & 0x1;
	if (!enabled)
	{
		reset_state();
	}

	m_state.ctrl = data & 0xff;

	if (!m_state.vsync_irq_enabled())
	{
		m_state.vsync_irq = false;
	}

	if (!m_state.command_irq_enabled())
	{
		m_state.command_irq = false;
	}

	update_irq(); // IRQ enable bits might have changed

	if (!enabled)
	{
		LOGMASKED(LOG_CTRL, "%s ctrl_w(0x%x): Reset\n", machine().describe_context(), data);
	}
	else
	{
		LOGMASKED(LOG_CTRL, "%s ctrl_w(0x%x): %sVSIRQ %s, ROPIRQ %s\n", machine().describe_context(), data,
				is_sblt() ? (m_state.kanji_rom_enabled() ? "ROM enabled, " : "ROM disabled, ") : "",
				m_state.vsync_irq_enabled() ? "enabled" : "disabled",
				m_state.command_irq_enabled() ? "enabled" : "disabled");
	}
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::destination_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s destination_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!check_enabled()) return;

	m_state.destination_x = x_address(data);
	m_state.destination_y = y_address(offset);

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	LOGMASKED(LOG_ROP, "%s Destination set to (0x%x, 0x%x)\n", machine().describe_context(), m_state.destination_x, m_state.destination_y);
	check_operation_start(offset);
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::source_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	LOGMASKED(LOG_ROP, "%s source_w(0x%x, 0x%x, 0x%x)\n", machine().describe_context(), offset, data, mem_mask);
	check_mem_mask(mem_mask);
	if (!check_enabled()) return;

	m_state.source_x = x_address(data);
	m_state.source_y = y_address(offset);

	if (shift_load_requested(offset))
	{
		m_state.load_shift_count();
	}

	LOGMASKED(LOG_ROP, "Source set to (0x%x, 0x%x)\n", m_state.source_x, m_state.source_y);
	check_operation_start(offset);
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::on_vsync_changed(int state)
{
	// VSync IRQ is triggered on the Vsync rising edge
	if (state && !m_state.vsync && m_state.vsync_irq_enabled())
	{
		m_state.vsync_irq = true;
	}

	m_state.vsync = state;
	update_irq();
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::check_mem_mask(uint16_t mem_mask)
{
	if (mem_mask != 0xffff)
	{
		// Registers are 16-bit. Log this just in case to chase down issues later.
		logerror("%s: unexpected non-word access with mem mask 0x%x!\n", machine().describe_context(), mem_mask);
	}
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::check_operation_start(offs_t offset)
{
	if (!execution_requested(offset))
	{
		return;
	}

	if (m_state.pixel_mode)
	{
		// On SBLT, pixel mode operations run immediately using the pixel/location data written before.
		// The CXD1029 flavor has a separate port for pixel writes that is written to after the
		// setup process, with the coordinates set by the write instead.
		if (is_sblt())
		{
			if (m_state.is_copy())
			{
				// The service manual does not mention a pixel copy mode, so it most likely doesn't exist.
				logerror("%s: pixel copy not implemented\n", machine().describe_context());
			}
			else
			{
				pixel_write(m_state.write_data);
			}
		}

		return;
	}

	start_operation();

	if (m_state.is_copy() && m_state.exec)
	{
		execute_copy_op();
	}
}

// TODO: This executes copies immediately, faster than real hardware.
template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::execute_copy_op()
{
	m_state.req = true; // FB executing and no input from host needed, so req will stay high throughout

	if (m_state.is_pcopy())
	{
		while (m_state.busy())
		{
			const uint16_t source = coordinate_to_data(m_state.read_plane_register, m_state.current_source_x, m_state.source_y, true);
			LOGMASKED(LOG_DATA, "plane->fb: sx = 0x%x sy = 0x%x data = 0x%x\n", m_state.current_source_x, m_state.source_y, source);
			rop_cycle(fill_source_data(source));
		}
	}
	else
	{
		while (m_state.busy())
		{
			LOGMASKED(LOG_DATA, "fb->fb: sx = 0x%x sy = 0x%x\n", m_state.current_source_x, m_state.source_y);
			std::array<uint16_t, PlaneCount> source_data;
			execute_with_planemask([this, &source_data](plane_id plane)
			{
				source_data[plane] = coordinate_to_data(plane, m_state.current_source_x, m_state.source_y, true);
			});
			rop_cycle(source_data);
			LOGMASKED(LOG_DATA, "fb->fb: YC = 0x%x\n", m_state.limit_y);
		}
	}
}

template <news_rop_engine_type Engine, int PlaneCount>
uint16_t news_cxd1029_family_device<Engine, PlaneCount>::execute_rop(uint8_t opcode, uint16_t source, uint16_t destination)
{
	uint16_t result = 0;

	switch (opcode & 0xf)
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
	}

	LOGMASKED(LOG_DATA, "execute_rop(0x%x/%s, 0x%x, 0x%x) = 0x%x\n", opcode, RASTER_OPS[opcode], source, destination, result);
	return result;
}

template <news_rop_engine_type Engine, int PlaneCount>
uint16_t news_cxd1029_family_device<Engine, PlaneCount>::shift(plane_id plane, uint16_t data)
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

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::rop(plane_id plane, uint16_t source)
{
	const offs_t word_offset = coordinate_to_word_offset(m_state.current_destination_x, m_state.destination_y);
	const uint16_t destination = coordinate_to_data(plane, m_state.current_destination_x, m_state.destination_y, false);

	// Execute raster operation with the appropriate source and destination data
	uint16_t result = execute_rop(m_state.rop_function[plane], source, destination);

	LOGMASKED(LOG_DATA, "rop_cycle plane %d:\n", plane);
	LOGMASKED(LOG_DATA, "\tx,y(0x%x, 0x%x) => offs 0x%x\n", m_state.current_destination_x, m_state.destination_y, word_offset);
	LOGMASKED(LOG_DATA, "\tshift = 0x%x, source = 0x%x, carry = 0x%x, destination = 0x%x\n", m_state.shift, source, m_state.carry[plane], destination);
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

	// Apply global ROP mask (always 0 for CXD1029 since it doesn't seem to have this feature)
	result = (result & ~m_state.rop_mask) | (destination & m_state.rop_mask);

	// Write result back to VRAM
	m_vram[plane][word_offset] = result;
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::rop_cycle(std::array<uint16_t, PlaneCount> const &source_data)
{
	if (m_state.prime_pending)
	{
		// If the source is ahead of the destination (in the scan direction), we need to prime the shifter so carry is correct.
		execute_with_planemask([this, &source_data](plane_id plane)
		{
			shift(plane, source_data[plane]);
		});
		m_state.prime_pending = false;
		m_state.advance_sxa();

		if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
		{
			// In this case, the prime has to be written directly, because the row consisted of one source word and one destination word
			// which still triggers the priming mechanism (/PRED), as the applied shift is still needed to align the source data properly.
			execute_with_planemask([this](plane_id plane)
			{
				rop(plane, m_state.carry[plane]);
			});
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

	execute_with_planemask([this, &source_data](plane_id plane)
	{
		uint16_t source = shift(plane, source_data[plane]);
		rop(plane, source);
	});

	// Advance ROCC state
	m_state.advance_dxa();
	m_state.advance_sxa();

	if (m_state.source_words_left == 0 && m_state.dest_words_left > 0)
	{
		execute_with_planemask([this](plane_id plane)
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

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::end_row()
{
	m_state.current_destination_x = m_state.start_destination_x();
	m_state.current_source_x = m_state.start_source_x();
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

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::start_operation()
{
	if (m_state.exec)
	{
		// op already started, ignore
		return;
	}

	LOGMASKED(LOG_ROP, "%s start_operation()\n", machine().describe_context());

	// The DSC-008 section of the NWS-15xx service manual implies that the direction bit is not
	// supported/used for reads. For now, assume the same for the NWB-512.
	if (m_state.is_read() && !m_state.x_direction)
	{
		logerror("%s start_operation: Reverse reads are not supported, skipping\n", machine().describe_context());
		return;
	}

	// Set exec flag as operation is starting.
	// req will be set only while the fb is actively doing something
	m_state.exec = true;

	// Latch SRXA and DRXA into SXA and DXA
	m_state.current_destination_x = m_state.start_destination_x();
	m_state.current_source_x = m_state.start_source_x();

	// Compute the phase of the source and destination (used to determine how the shifter is loaded)
	const uint16_t src_phase = (m_state.x_direction ? m_state.start_source_x() : ~m_state.start_source_x()) & 15;
	const uint16_t dest_phase = (m_state.x_direction ? m_state.start_destination_x() : ~m_state.start_destination_x()) & 15;
	const bool read = !m_state.fb_write;

	// fwd: [dest, limit), rev: [limit, dest), but read is inclusive rather than exclusive and only works in the forward direction.
	const uint16_t width = (m_state.x_direction ? m_state.limit_x - m_state.destination_x : m_state.destination_x - m_state.limit_x) + (read ? 1 : 0);

	m_state.prime = src_phase > dest_phase; // In this case, we will need to fetch an extra word from the source
	m_state.prime_pending = m_state.prime;

	// Round up by adding 15 to ensure all words are captured.
	// Will read one fewer words per row if we need to prime the shifter to align.
	m_state.dest_words_per_row = ((dest_phase + width + 15) >> 4) - (read && m_state.prime ? 1 : 0);
	m_state.source_words_per_row = read ? m_state.dest_words_per_row : (src_phase + width + 15) >> 4; // Not used for reads

	m_state.source_words_left = m_state.source_words_per_row;
	m_state.dest_words_left = m_state.dest_words_per_row;
	LOGMASKED(LOG_DATA, "start_operation: Source words per row: %d, Destination words per row: %d, priming required = %s\n", m_state.source_words_per_row, m_state.dest_words_per_row, m_state.prime ? "yes" : "no");

	// If writing to the framebuffer, update masks to preserve bits that shouldn't be modified
	if (m_state.fb_write)
	{
		const uint16_t x_lo = m_state.x_direction ? m_state.destination_x : m_state.limit_x;
		const uint16_t x_hi = (m_state.x_direction ? m_state.limit_x : m_state.destination_x) - 1; // exclusive edge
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

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::end_operation()
{
	LOGMASKED(LOG_ROP, "ROP completed!\n");
	m_state.req = false;
	m_state.exec = false;

	// The DSC-008 instruction manual mentions that SRXA/DRXA[3:0] are cleared independently (see: /CLRDEST and /SFH).
	// This may not be accurate. Hardware confirmation is needed.
	m_state.source_x &= ~0xf;
	m_state.destination_x &= ~0xf;

	if (m_state.command_irq_enabled())
	{
		m_state.command_irq = true;
	}
	update_irq();
}

template <news_rop_engine_type Engine, int PlaneCount>
void news_cxd1029_family_device<Engine, PlaneCount>::update_irq()
{
	const bool irq_state = m_state.vsync_irq || m_state.command_irq;
	if (m_irq_state != irq_state)
	{
		m_irq_state = irq_state;
		m_irq(m_irq_state);
	}
}

template <news_rop_engine_type Engine, int PlaneCount>
uint16_t news_cxd1029_family_device<Engine, PlaneCount>::coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool source)
{
	// On WSC-SBLT cards, ROM is mapped above the framebuffer region starting at KROM_SELECT (0x800).
	if (is_sblt() && source && m_state.kanji_rom_enabled() && (y & KROM_SELECT) && !m_state.xedr)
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

	const uint32_t word_offset = coordinate_to_word_offset(x, y);
	return m_vram[plane][word_offset];
}

template <news_rop_engine_type Engine, int PlaneCount>
rgb_t news_cxd1029_family_device<Engine, PlaneCount>::current_dim_color()
{
	// Assume darkest dim is 25% brightness (0b11) with 50% (0b10) and 75% (0b01) as the other options.
	// The DSC-001 dim functions in iopboot/mrx write 0b11 to bits 7:6 of the status register when the
	// sxsession screen saver is active. The NWS-15xx service manual backs this up for the DSC-007 from 0b00 (brightest) -> 0b11 (darkest),
	// but does not elaborate on the exact degree of dimming.
	const uint8_t dim = BIT(m_state.ctrl, 6, 2);
	if (!dim)
	{
		return rgb_t::white();
	}

	const uint8_t gray_value = 64 * (4 - dim);
	return rgb_t(gray_value, gray_value, gray_value);
}

template class news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>; // NWB-512
template class news_cxd1029_family_device<news_rop_engine_type::SBLT, 8>;    // POP-COLOR
