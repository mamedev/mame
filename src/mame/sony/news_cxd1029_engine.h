// license:BSD-3-Clause
// copyright-holders:Brice Onken

// Sony NEWS CXD1029-family framebuffer shared library

#ifndef MAME_SONY_NEWS_CXD1029_ENGINE_H
#define MAME_SONY_NEWS_CXD1029_ENGINE_H

#pragma once

#include <array>
#include <bit>

#define CHECK_ENABLED()                                                                   \
	do                                                                                    \
	{                                                                                     \
		if (!m_state.fb_enabled())                                                        \
		{                                                                                 \
			if (!machine().side_effects_disabled())                                       \
				logerror("%s: framebuffer not enabled!\n", machine().describe_context()); \
			return;                                                                       \
		}                                                                                 \
	} while (false)

#define CHECK_ENABLED_WITH_RETURN()                                                       \
	do                                                                                    \
	{                                                                                     \
		if (!m_state.fb_enabled())                                                        \
		{                                                                                 \
			if (!machine().side_effects_disabled())                                       \
				logerror("%s: framebuffer not enabled!\n", machine().describe_context()); \
			return 0;                                                                     \
		}                                                                                 \
	} while (false)

enum class news_rop_engine_type
{
	CXD1029,
	SBLT
};

template <news_rop_engine_type Engine, int PlaneCount>
class news_cxd1029_family_device : public device_t
{
	static_assert(PlaneCount >= 1 && PlaneCount <= 8);

public:
	auto irq_callback()
	{
		return m_irq.bind();
	}

protected:
	using plane_id = uint8_t;

	// Each plane gets a framebuffer of X_MAX x Y_MAX.
	// The derived class will extract the necessary data in the form needed for each card
	const uint16_t X_MAX;
	const uint16_t X_MASK;
	const uint16_t Y_MAX;
	const uint16_t Y_MASK;

	const uint8_t STATUS_BASE;

	devcb_write_line m_irq;
	bool m_irq_state = false;

	memory_share_array_creator<uint16_t, PlaneCount> m_vram;
	optional_region_ptr<uint16_t> m_kanji_rom;

	struct rocc_state
	{
		// Registers
		uint16_t ctrl = 0;

		uint16_t destination_x = 0;         // DRXA
		uint16_t current_destination_x = 0; // DXA
		uint16_t destination_y = 0;         // DYA

		uint16_t source_x = 0;         // SRXA
		uint16_t current_source_x = 0; // SXA
		uint16_t source_y = 0;         // SYA

		uint16_t limit_x = 0; // LXA
		uint16_t limit_y = 0; // YC

		uint8_t plane_mask = 0;
		uint8_t read_plane_register = 0;

		uint16_t rop_mask = 0; // global bitmask, 1 = pixel should not be changed when executing ROP
		std::array<uint8_t, PlaneCount> rop_function = {};

		// ROCC state
		//  req exec: 00 = idle, 10 = command running, 01 = waiting for host data, 11 = fb busy
		// While req is set by fifo_write/fifo_read and on fb->fb copies, it is mostly a placeholder
		// for now because fb ops are executed instantly. Once the timing is emulated, then
		// req will be more important.
		bool req = false;  // FB executing op
		bool exec = false; // FB executing command

		bool vsync = false;       // VSync active
		bool vsync_irq = false;   // VSync IRQ triggered
		bool command_irq = false; // Command complete IRQ triggered (triggered on exec falling edge)

		// Configuration flags
		bool x_direction = false; // true = left -> right
		bool y_direction = false; // true = top -> bottom
		bool row_fill = false;
		bool fb_read = false;
		bool fb_write = false;
		bool pixel_mode = false;
		bool xedr = false; // 0 = HD BUS (ROM, host, or another plane), 1 = Framebuffer (Use internal shift register)

		// WSC-SBLT family-specific configuration flags
		bool mask_mode = false; // TODO: this is not implemented yet - it is mentioned in the DSC-008 manual.
		bool plane_copy = false;

		// Internal state
		uint16_t shift = 0;
		uint16_t source_words_per_row = 0;
		uint16_t dest_words_per_row = 0;
		uint16_t source_words_left = 0;
		uint16_t dest_words_left = 0;
		uint16_t mask1 = 0;
		uint16_t mask2 = 0;
		uint16_t write_data = 0;
		bool prime = false; // /PRED - when src phase > dst phase, there are two source words needed to get/set first dst/src (or one source word that needs to be shifted for alignment purposes)
		bool prime_pending = false;
		std::array<uint16_t, PlaneCount> carry = {}; // leftover bits after shifting

		bool is_read() const
		{
			return fb_read && !fb_write;
		}

		bool is_copy() const
		{
			return fb_write && fb_read;
		}

		bool is_pcopy() const
		{
			return news_cxd1029_family_device::is_sblt() && fb_write && fb_read && plane_copy;
		}

		bool fb_enabled() const
		{
			return ctrl & 0x1;
		}

		bool kanji_rom_enabled() const
		{
			return ctrl & 0x2;
		}

		bool vsync_irq_enabled() const
		{
			return ctrl & 0x8;
		}

		bool command_irq_enabled() const
		{
			return ctrl & 0x10;
		}

		bool busy() const
		{
			return req && exec;
		}

		void advance_sxa()
		{
			current_source_x += x_direction ? 16 : -16;
			--source_words_left;
		}

		void advance_dxa()
		{
			current_destination_x += x_direction ? 16 : -16;
			--dest_words_left;
		}

		void advance_sya()
		{
			source_y += y_direction ? 1 : -1;
		}

		void advance_dya()
		{
			destination_y += y_direction ? 1 : -1;
		}

		void load_shift_count()
		{
			// Determines how much to shift source by to align it with destination
			shift = (destination_x % 16 - source_x % 16) & 0xf;
		}

		void clear_carry()
		{
			for (int i = 0; i < PlaneCount; ++i)
			{
				carry[i] = 0;
			}
		}

		// The below helpers adjust the destination and source for the reverse direction,
		// where the right edge is always exclusive and thus the source/destination start one pixel left.
		uint16_t start_destination_x() const
		{
			return x_direction ? destination_x : destination_x - 1;
		}

		uint16_t start_source_x() const
		{
			return x_direction ? source_x : source_x - 1;
		}

	} m_state;

	// Hardware raster operations for logging
	static constexpr std::array RASTER_OPS = {
			"~S", "~(S | D)", "~S & D", "0", "~(S & D)", "~D", "S ^ D", "S & ~D", "~S | D", "~(S ^ D)", "D", "S & D", "1", "S | ~D", "S | D", "S"};

	news_cxd1029_family_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint16_t x_max, uint16_t y_max, uint8_t status_base)
		: device_t(mconfig, type, tag, owner, clock),
		  X_MAX(x_max),
		  X_MASK(x_max - 1),
		  Y_MAX(y_max),
		  Y_MASK(y_max - 1),
		  STATUS_BASE(status_base),
		  m_irq(*this),
		  // X_MAX * Y_MAX = total pixels per plane, divided by 8 bits/pix per byte gives plane size in bytes
		  m_vram(*this, "vramp%u", 0U, X_MAX * Y_MAX / 8U, ENDIANNESS_BIG),
		  m_kanji_rom(*this, finder_base::DUMMY_TAG)
	{
		// Some of the math used by this class assumes X_MAX and Y_MAX are powers of two.
		// This works for all NEWS framebuffer sizes I am aware of.
		assert(std::has_single_bit(x_max) && std::has_single_bit(y_max));
	}

	template <typename T>
	void set_kanji_rom(T &&kanji_rom)
	{
		static_assert(is_sblt());
		m_kanji_rom.set_tag(*this, std::forward<T>(kanji_rom));
	}

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void reset_state();

	void pixel_write(uint16_t data);
	uint16_t fifo_read();
	void fifo_write(uint16_t data);
	uint16_t status_r();
	void ctrl_w(uint16_t data);

	void on_vsync_changed(int state);

	void check_mem_mask(uint16_t mem_mask);
	void check_operation_start(offs_t offset);

	void execute_copy_op();
	uint16_t execute_rop(uint8_t opcode, uint16_t source, uint16_t destination);
	uint16_t shift(plane_id plane, uint16_t data);
	void rop(plane_id plane, uint16_t source);
	void rop_cycle(std::array<uint16_t, PlaneCount> source_data);
	void end_row();
	void start_operation();
	void end_operation();
	void update_irq();

	uint16_t coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool source);
	rgb_t current_dim_color(); // monochrome-only

	template <typename F>
	void execute_with_planemask(F &&operation)
	{
		for (plane_id plane = 0; plane < PlaneCount; ++plane)
		{
			if (m_state.plane_mask & (1 << plane))
			{
				operation(plane);
			}
		}
	}

	// Takes in an x,y coordinate and returns the word offset into the framebuffer memory region
	uint32_t coordinate_to_word_offset(uint16_t x, uint16_t y)
	{
		return (y & Y_MASK) * (X_MAX >> 4) + ((x & X_MASK) >> 4);
	}

	// Gets the pixel offset of a given x coordinate
	constexpr uint16_t x_to_pixel_offset(uint16_t x)
	{
		return ~x & 15; // pixel 0 = bit 15
	}

	// Extracts the X address from the data provided to an FB write
	constexpr uint16_t x_address(uint16_t data)
	{
		// When X is supplied, it is in D11-D0
		return data & 0xfff;
	}

	// Extracts the Y address from the address provided to an FB write
	constexpr uint16_t y_address(uint16_t data) // word offset
	{
		// When Y is supplied, it is in A12-A1
		return data & 0xfff;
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

	std::array<uint16_t, PlaneCount> fill_source_data(uint16_t source_data)
	{
		std::array<uint16_t, PlaneCount> source_data_array;
		source_data_array.fill(source_data);
		return source_data_array;
	}

	uint16_t peek(plane_id plane)
	{
		// Reads only happen in the forward direction, so the shift logic to peek at the word is simple.
		uint16_t word = coordinate_to_data(plane, m_state.current_source_x, m_state.source_y, true);
		return uint16_t(word >> m_state.shift | m_state.carry[plane]);
	}

private:
	static constexpr bool is_sblt()
	{
		return Engine == news_rop_engine_type::SBLT;
	}
};

extern template class news_cxd1029_family_device<news_rop_engine_type::CXD1029, 1>; // NWB-512
extern template class news_cxd1029_family_device<news_rop_engine_type::SBLT, 8>;    // POP-COLOR

#endif // MAME_SONY_NEWS_CXD1029_ENGINE_H
