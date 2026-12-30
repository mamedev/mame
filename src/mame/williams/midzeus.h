// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*************************************************************************

    Driver for Midway Zeus games

**************************************************************************/
#ifndef MAME_WILLIAMS_MIDZEUS_H
#define MAME_WILLIAMS_MIDZEUS_H

#pragma once

#include "midwayic.h"

#include "machine/timekpr.h"
#include "video/poly.h"

#include "emupal.h"
#include "screen.h"

#include <array>

/*************************************
 *
 *  Type definitions
 *
 *************************************/

struct mz_poly_extra_data
{
	// one step of the blend mode, see zeus_blend
	struct blend_step
	{
		uint8_t     factor = 0;
		uint8_t     color = 0;
		uint8_t     operand = 0;
		uint8_t     operation = 0;
		bool        doubled = false;
	};

	void *          renderbase = nullptr;       // frame buffer
	uint8_t *       greenbase = nullptr;        // and the sixth bit of green for each of its pixels
	const uint16_t *palette = nullptr;
	uint32_t        texbase = 0;                // in bytes
	uint16_t        texwidth = 0;
	uint8_t         textype = 0;
	uint8_t         texshift = 0;               // 0, 1, 2 = 8, 4, 2 bits per texel
	uint8_t         umask = 0;
	uint16_t        voffset = 0;
	bool            solid = false;
	bool            transparent = false;        // color 0 is not drawn
	bool            right_to_left = false;
	bool            depth_test_enable = false;
	bool            depth_write_enable = false;
	int32_t         depth_max = 0;
	uint16_t        solidcolor[3]{};            // red, green, blue; can be more than 0xff
	uint32_t        alpha = 0;
	uint8_t         steps = 0;
	uint8_t         brightness = 0;
	blend_step      step[4];
};


class midzeus_state;

class midzeus_renderer : public poly_manager<int64_t, mz_poly_extra_data, 4>
{
public:
	midzeus_renderer(midzeus_state &state);

	void render_poly(int32_t scanline, const extent_t& extent, const mz_poly_extra_data& object, int threadid);

	void zeus_draw_quad(bool long_fmt, const uint32_t *databuffer, const uint8_t *corner, bool logit);
	void zeus_fill_screen();
	void palette_changed() { m_palette_dirty = true; }
	void blend_mode_changed();
	void model_finished() { m_model_finished = true; }
	void finish_quad();
	void finish(const char *reason) { finish_quad(); wait(reason); }
	void before_save() { finish("pre-save"); }
	void after_load() { m_palette_dirty = true; m_held_rows[0] = m_held_rows[1] = 0; }

private:
	void zeus_draw_polygon(vertex_t *vert, mz_poly_extra_data &extra);
	int64_t zeus_light_level(uint32_t normal) const;
	void set_solid_color(mz_poly_extra_data &extra) const;
	void set_blend_mode(mz_poly_extra_data &extra) const;
	void set_draw_mode(mz_poly_extra_data &extra) const;
	bool set_source(uint32_t ctrl_word, mz_poly_extra_data &extra);

	midzeus_state& m_state;

	using palette_array = std::array<uint16_t, 256>;
	poly_array<palette_array, 1> m_palettes;    // the pixels are drawn later, so each palette is kept until then
	bool m_palette_dirty = true;

	extent_t m_extents[2][512]{};

	// the last quad is held back, because the next model can still change its blend mode
	mz_poly_extra_data m_held;
	int m_held_top = 0;
	int m_held_rows[2]{};                       // rows of each of m_extents
	bool m_model_finished = false;              // the model it belongs to
};

typedef midzeus_renderer::vertex_t poly_vertex;


class midzeus_state : public driver_device
{
	friend class midzeus_renderer;

public:
	midzeus_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_zeusbase(*this, "zeusbase"),
		m_maincpu(*this, "maincpu"),
		m_screen(*this, "screen"),
		m_palette(*this, "palette"),
		m_ioasic(*this, "ioasic"),
		m_ram_base(*this, "ram_base"),
		m_nvram(*this, "nvram"),
		m_tms320c32_control(*this, "tms320c32_ctl"),
		m_mainbank(*this, "mainbank")
	{ }

	void mk4(machine_config &config) ATTR_COLD;

	optional_shared_ptr<uint32_t> m_zeusbase;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

	void cmos_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t cmos_r(offs_t offset);
	void cmos_protect_w(uint32_t data);
	uint32_t disk_asic_jr_r(offs_t offset);
	void disk_asic_jr_w(offs_t offset, uint32_t data);
	uint32_t tms320c32_control_r(offs_t offset);
	void tms320c32_control_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t zeus_r(offs_t offset);
	void zeus_w(offs_t offset, uint32_t data);

	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
	void vsync_changed(int state);
	virtual void rearm_vsync();
	TIMER_CALLBACK_MEMBER(vsync_start);

	void zeus_map(address_map &map) ATTR_COLD;
	void midzeus(machine_config &config);

	emu_timer *     m_vsync_start_timer = nullptr;
	uint32_t        m_disk_asic_jr[0x10]{};

	uint8_t         m_cmos_protected = 0;

	emu_timer *     m_timer[2]{};

	required_device<cpu_device> m_maincpu;
	required_device<screen_device> m_screen;
	optional_device<palette_device> m_palette;
	required_device<midway_ioasic_device> m_ioasic;
	required_shared_ptr<uint32_t> m_ram_base;
	required_shared_ptr<uint32_t> m_nvram;
	required_shared_ptr<uint32_t> m_tms320c32_control;
	optional_memory_bank m_mainbank;

private:
	static inline constexpr XTAL MIDZEUS_VIDEO_CLOCK = 66.6667_MHz_XTAL;

	// what a command does, as read from the microcode that the game has loaded for it
	struct zeus_command
	{
		enum { NONE, REG16, REG32, MATRIX, LIGHT, QUAD, CLEAR } job = NONE;
		enum { RETURN, FIFO, MODEL } next = RETURN; // where the next command comes from
		bool    load = false;                   // loads a block: target in the command word, source in the word after it
		bool    depth_scale = false;            // sets the depth scale from the command word
		bool    texture = false;                // sets the texture from the word after that
		bool    wait = false;                   // waits until the last quad is finished
		uint8_t fifo_words = 0;                 // words taken from the FIFO after the command word
		uint8_t model_blocks = 0;               // 64-bit blocks taken from the model data after the command's own
		uint8_t corner[4] = { 0, 1, 2, 3 };     // the corner that each vertex of the data becomes
	};

	void exit_handler();
	void zeus_pointer_w(uint32_t which, uint32_t data, bool logit);
	void zeus_register16_w(offs_t offset, uint16_t data, bool logit);
	void zeus_register32_w(offs_t offset, uint32_t data, bool logit);
	void zeus_register_update(offs_t offset);
	int zeus_fifo_process(const uint32_t *data, int numwords);
	zeus_command zeus_read_microcode(uint8_t command) const;
	void zeus_draw_model(bool logit);
	void zeus_clear(const uint32_t *data);
	offs_t zeus_port_start() const;
	void zeus_port_fetch();
	void zeus_port_step();

	void log_fifo_command(const uint32_t *data, int numwords, const char *suffix);
	void log_waveram(uint32_t length_and_base);

	void *waveram0_ptr_from_block_addr(uint32_t addr);
	void *waveram0_ptr_from_expanded_addr(uint32_t addr);
	void *waveram1_ptr_from_expanded_addr(uint32_t addr);

	std::unique_ptr<midzeus_renderer> m_poly;
	uint8_t     m_log_fifo = 0;

	uint32_t    m_zeus_fifo[20]{};
	uint8_t     m_zeus_fifo_words = 0;
	int16_t     m_zeus_matrix[3][3]{};
	int32_t     m_zeus_point[3]{};
	int16_t     m_zeus_light[3]{};
	int16_t     m_zeus_depth_scale = 0;  // in units of 1/0x8000
	uint16_t    m_zeus_palette[256]{};
	uint32_t    m_zeus_clear[2]{};      // what a clear writes: two pixels and their depths
	int64_t     m_zeus_step[4]{};       // steps from pixel to pixel in the last row that had any
	int         m_zeus_enable_logging = 0;
	uint32_t    m_zeus_objdata = 0;
	rectangle   m_zeus_cliprect;

	std::unique_ptr<uint32_t[]> m_waveram[2];
	std::unique_ptr<uint8_t[]> m_green_lsb; // the sixth bit of green for each pixel of m_waveram[1]
	int         m_yoffs = 0;
	int         m_texel_width = 0;
};

class invasnab_state : public midzeus_state
{
public:
	invasnab_state(const machine_config &mconfig, device_type type, const char *tag) :
		midzeus_state(mconfig, type, tag),
		m_io_gun_x(*this, "GUNX%u", 1U),
		m_io_gun_y(*this, "GUNY%u", 1U),
		m_io_gun_trigger(*this, "TRIGGER")
	{ }

	void invasn(machine_config &config);

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	void invasn_gun_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t invasn_gun_r();

	void update_gun_irq();
	TIMER_CALLBACK_MEMBER(invasn_gun_callback);

	void invasnab_map(address_map &map) ATTR_COLD;

	uint32_t        m_gun_control = 0;
	uint8_t         m_gun_irq_state = 0;
	emu_timer *     m_gun_timer[2]{};
	int32_t         m_gun_x[2]{}, m_gun_y[2]{};

	required_ioport_array<2> m_io_gun_x;
	required_ioport_array<2> m_io_gun_y;
	required_ioport m_io_gun_trigger;
};

#endif // MAME_WILLIAMS_MIDZEUS_H
