// license:BSD-3-Clause
// copyright-holders:
// ATI Radeon HD 3200 integrated graphics (RS780).
// Only the features needed by Deathsmiles II have been implemented.

#ifndef MAME_VIDEO_RS780_H
#define MAME_VIDEO_RS780_H

#pragma once

#include <array>
#include <memory>

class rs780_device : public device_t, public device_video_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; }

	rs780_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
	virtual ~rs780_device() override;

	void set_ram(const char *tag, u32 base)
	{
		m_extram.set_tag(tag);
		m_ram_base = base;
	}

	// The host bridge also exposes the memory controller's indexed register bank.
	u32 &mc_register(u32 index) { return m_mc[index & 0x3ff]; }
	u32 bridge_r(u8 reg) const { return m_igp_bridge[reg / 4]; }
	void bridge_w(u8 reg, u32 data, u32 mem_mask);
	bool secondary(u8 bus) const;
	u32 config_r(u8 function, u8 reg) const { return m_igp[function & 1][reg / 4]; }
	void config_w(u8 function, u8 reg, u32 data, u32 mem_mask);
	bool memory_r(u32 address, u32 &data);
	bool memory_w(u32 address, u32 data, u32 mem_mask);
	u8 io_base() const { return m_igp[0][5] >> 8; }
	bool io_enabled(u32 port) const;
	u32 io_r(u32 port);
	void io_w(u32 port, u32 data, u32 mem_mask);

	auto irq() { return m_irq.bind(); }
	bool native_display() const;
	u32 screen_update(bitmap_rgb32 &bitmap, const rectangle &cliprect);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	class renderer;
	struct gpu_vertex;
	class vertex_reader;
	static constexpr u32 SIDEPORT_SIZE = 128U << 20;
	using gpu_vector = std::array<float, 4>;
	static constexpr u32 GFX_WORDS = 0x10000 / 4;
	static constexpr u32 CONTEXT_WORDS = (0x40000 - 0x28000) / 4;
	static constexpr u32 ME_WORDS = 1792 * 3;

	devcb_write_line m_irq;
	required_shared_ptr<u32> m_extram;
	memory_share_creator<u32> m_sideport;
	std::unique_ptr<renderer> m_renderer;
	u32 m_ram_base;
	u32 m_cp_init[6];
	// RS780 PFP words and the three dwords per ME instruction.
	u32 m_pfp_ram[576];
	std::unique_ptr<u32[]> m_me_ram;
	std::unique_ptr<u32[]> m_cp_state;
	u32 m_cp_control[4];
	u32 m_cp_bitmap[5];
	u32 m_ib_position;
	bool m_display_wait;
	u32 m_igp_bridge[64];
	u32 m_igp[2][64];
	std::unique_ptr<u32[]> m_gfx_regs;
	u32 m_lut[2][256];
	u32 m_gfx_timer_base;
	u8 m_ddc_fifo[16];
	u8 m_ddc_offset;
	u8 m_ddc_pos;
	bool m_ddc_selected;
	u32 m_mc[0x400];

	// Active D1 graphics plane, indexed relative to D1GRPH_ENABLE.
	u32 m_scanout[15];
	emu_timer *m_hblank_timer = nullptr;

	u32 scanout(u32 reg) const { return m_scanout[(reg - 0x6100) / 4]; }
	void resume_display_wait();
	void interrupt_event(u32 source);
	void update_irq();
	void interrupt_control(u32 reg, u32 data, u32 mem_mask);
	bool end_of_pipe(const u32 *args);

	void display_changed();
	void display_update(bool horizontal);
	void vblank(screen_device &screen, bool state);
	TIMER_CALLBACK_MEMBER(hblank);

	u32 *igp_vram(u64 offset);
	u32 *igp_physical(u64 address, bool system);
	u32 *igp_vm(u64 address, bool write, const u32 **pte = nullptr);
	void igp_run_ring();
	bool igp_bitmap(u32 op, const u32 *args, u32 count);
	bool igp_copy(const u32 *args, u32 count);
	bool igp_paint(const u32 *args, u32 count);
	u64 igp_element(u32 x, u32 y, u32 pitch, u32 mode, bool depth = false, u32 words = 1) const;
	static u64 igp_surface_address(u64 base, u64 offset, u32 mode);
	bool igp_vertex(u32 id, gpu_vertex &v, vertex_reader &reader);
	bool igp_fetch_vertex(u32 id, gpu_vector *gpr, vertex_reader &reader);
	bool igp_draw_indexed(const u32 *args, u32 count);
	bool igp_draw(u32 vertices);
	bool igp_constant_quad(const gpu_vertex *v, const u32 *cf, u64 ps);
	bool igp_colour_quad(const gpu_vertex *v);
	bool igp_pm4(u32 op, const u32 *args, u32 count);
	bool igp_packet0(u32 reg, const u32 *args, u32 count);
	bool igp_context_regs(u32 op, const u32 *args, u32 count);
	bool igp_indirect(const u32 *descriptor);
	u64 igp_fb_base() const { return u64(m_mc[0x210] & 0xffff) << 16; }
	bool igp_memory(u32 address, u32 *&value);
	u32 *igp_register(u32 reg);
	u32 igp_read(u32 *value);
	void igp_write(u32 *value, u32 data, u32 mem_mask);
	void gfx_i2c();
};

DECLARE_DEVICE_TYPE(RS780, rs780_device)

#endif // MAME_VIDEO_RS780_H
