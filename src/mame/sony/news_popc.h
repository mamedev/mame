// license:BSD-3-Clause
// copyright-holders:Brice Onken

// Sony NEWS POPC

#ifndef MAME_SONY_NEWS_POPC_H
#define MAME_SONY_NEWS_POPC_H

#pragma once

#include "video/bt45x.h"
#include "video/mc6845.h"
#include "screen.h"

#include <functional>

class news_popc_device : public device_t
{
public:
	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner) : news_popc_device(mconfig, tag, owner, 0)
	{
	}

	news_popc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void map(address_map &map) ATTR_COLD;

	auto vsync_irq_callback() { return m_vsync_irq.bind(); }
	auto command_irq_callback() { return m_command_irq.bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	using plane_id = uint8_t;

private:
	// todo: mention the types of monitors it works with here
	required_device<screen_device> m_nwp_515;
	required_device<bt458_device> m_ramdac;
	required_device<hd6345_device> m_crtc;
	required_region_ptr<u16> m_kanji_rom;

	devcb_write_line m_vsync_irq;
	devcb_write_line m_command_irq;

	// VRAM consists of 32 MB81461-12PSZ 64K x 4 bit dual-port DRAMs.
	// Each WSC-SBLT channel is connected to 4 chips to have 8 64K x 16 bit planes
	memory_share_creator<uint16_t> m_vram[8];

	// Framebuffer state
	// WSC-SBLT: raster operation engine
	// ROCC - Raster Operation Cycle Controller, state machine for framebuffer
	// Where the NWS-1500 service manual uses specific names for signals, they are noted below.
	// Technically, they may not have used this terminology on this framebuffer, but it seems
	// to work the same way, at least.
	struct state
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
		uint8_t rop_function[8] = {0, 0, 0, 0, 0, 0, 0, 0};
		uint16_t rop_mask = 0; // bitmask, 1 = pixel should not be changed when executing ROP
		uint8_t rop_mode = 0;
		uint8_t plane_mask = 0;
		uint8_t read_plane_register = 0;

		// Status flags
		//  req exec: 00 = idle, 10 = command running, 01 = waiting for host data, 11 = fb busy
		// While req is set by fifo_w/fifo_r and on fb->fb copies, it is mostly a placeholder
		// for now because fb ops are executed instantly. Once the timing is emulated, then
		// req will be more important.
		bool req = false;  // FB executing op
		bool exec = false; // FB executing command
		bool vsync = false; // VSync active latch
		bool vsync_irq = false; // VSync IRQ triggered
		bool command_complete = false; // Command completed latch
		bool command_irq = false; // Command complete IRQ triggered

		// Configuration flags
		bool x_direction = false; // true = left -> right
		bool y_direction = false; // true = top -> bottom
		bool row_fill = false;
		bool fb_read = false;
		bool fb_write = false;
		bool pixel_mode = false;
		bool mask_active = false; // TODO: change to per-word mask
		bool plane_copy = false;
		bool source_is_rom = false;

		// Internal state
		uint16_t shift = 0;
		uint16_t carry[8] = {0, 0, 0, 0, 0, 0, 0, 0}; // leftover bits after shifting
		uint16_t source_words_per_row = 0;
		uint16_t dest_words_per_row = 0;
		uint16_t source_words_left = 0;
		uint16_t dest_words_left = 0;
		uint16_t mask1 = 0;
		uint16_t mask2 = 0;
		uint16_t pixel_data;
		bool prime = false;
		bool prime_pending = false; // /PRED - when src phase > dst phase, there are two source words needed to get/set first dst/src (or one source word that needs to be shifted for alignment purposes)

		bool is_fb_to_host() const
		{
			return fb_read && !fb_write;
		}

		bool is_copy() const
		{
			return fb_write && fb_read && !plane_copy;
		}

		bool is_pcopy() const
		{
			return fb_write && fb_read && plane_copy;
		}

		bool is_fb_to_fb() const
		{
			return fb_read && fb_write;
		}

		bool enabled() const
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
			for (int i = 0; i < 8; ++i)
			{
				carry[i] = 0;
			}
		}

	} m_state;

	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, rectangle const &cliprect);

	// Register read/write ports
	void destination_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void source_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void limit_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t rop_config_r(offs_t offset, uint16_t mem_mask);
	void rop_config_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void pixel_w(uint16_t data);
	uint16_t fifo_r();
	void fifo_w(uint16_t data);
	uint16_t status_r();
	void ctrl_w(uint16_t data);

	// Helper functions
	void reset_state();
	void check_mem_mask(uint16_t mem_mask);
	void check_operation_start(offs_t offset);
	uint16_t coordinate_to_data(plane_id plane, uint16_t x, uint16_t y, bool rom = false);
	uint16_t execute_rop(uint8_t opcode, uint16_t source, uint16_t destination);
	uint16_t shift(plane_id plane, uint16_t data);
	uint16_t shift_peek(uint16_t data) const;
	void rop(plane_id plane, uint16_t source);
	void rop_cycle(uint16_t data); // one source -> all
	void rop_cycle(); // intra-plane copy (pcopy)
	void end_row();
	void start_operation();
	void end_operation();
	void update_irq();

	void execute_all(std::function<void(plane_id)> operation)
	{
		for (plane_id plane = 0; plane < 8; ++plane)
		{
			operation(plane);
		}
	}

	void execute_with_mask(std::function<void(plane_id)> operation)
	{
		for (plane_id plane = 0; plane < 8; ++plane)
		{
			if (m_state.plane_mask & (1 << plane))
			{
				operation(plane);
			}
		}
	}
};

DECLARE_DEVICE_TYPE(NEWS_POPC, news_popc_device)

#endif // MAME_SONY_NEWS_POPC_H
