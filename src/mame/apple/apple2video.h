// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*********************************************************************

    apple/apple2video.h  - Video handling for Apple II and IIgs

*********************************************************************/

#ifndef MAME_APPLE_APPLE2VIDEO_H
#define MAME_APPLE_APPLE2VIDEO_H

#include "emupal.h"

#define BORDER_LEFT  (16 * 2)
#define BORDER_RIGHT (16 * 2)
#define BORDER_TOP   (16)    // (plus bottom)

class a2_video_device : public device_t, public device_palette_interface, public device_video_interface
{
public:
	// Models with different text-mode behavior. II includes the II+ and IIE includes the IIc and IIc Plus.
	enum class model : u8 { II, II_J_PLUS, IVEL_ULTRA, DODO, IIE, PRAVETZ_8C, IIGS };

	// construction/destruction
	a2_video_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	u32 m_GSborder_colors[16]{}, m_shr_palette[256]{};
	u8 m_shr_scbs[200]{};
	std::unique_ptr<bitmap_ind16> m_8bit_graphics;

	void txt_w(int state);
	void mix_w(int state);
	void scr_w(int state);
	void res_w(int state);
	void an2_w(int state);
	void an3_w(int state);

	bool get_graphics() const   { return m_graphics; }
	bool get_hires() const      { return m_hires; }
	bool get_dhires() const     { return m_dhires; }
	bool get_page2() const      { return m_page2; }
	bool get_80col() const      { return m_80col; }
	bool get_80store() const    { return m_80store; }
	bool get_mix() const        { return m_mix; }
	bool get_altcharset() const { return m_altcharset; }
	bool get_monohgr() const    { return m_monohgr; }

	void a80col_w(bool b80Col);
	void a80store_w(bool b80Store);
	void altcharset_w(bool altch);
	void monohgr_w(bool mono)       { m_monohgr = mono; }

	// IIgs-specific accessors
	void set_GS_monochrome(u8 mono) { m_monochrome = mono; }
	u8 get_GS_textcol()             { return (m_GSfg << 4) | m_GSbg; }
	void set_GS_textcol(u8 textcol);
	u8 get_GS_border()              { return m_GSborder; }
	void set_GS_border(u8 border);
	const u8 get_newvideo()         { return m_newvideo; }
	void set_newvideo(u8 newvideo);
	u8 get_GS_langsel()             { return m_GS_langsel; }
	bool is_pal_video_mode()        { return BIT(m_GS_langsel, 4); }
	void set_GS_langsel(u8 langsel);
	void set_SHR_color(u8 color, u32 rgb) { m_shr_palette[color] = rgb; }
	void set_GS_border_color(u8 color, u32 rgb) { m_GSborder_colors[color] = rgb; }
	void set_SHR_scb(u8 shrline, u8 scb) { m_shr_scbs[shrline] = scb; }

	// a driver that knows where its bus cycles fall on the scan line can say where the beam is
	using beam_pos_delegate = device_delegate<void (int &vpos, int &hpos)>;
	template <typename... T> void set_beam_pos(T &&... args) { m_beam_pos.set(std::forward<T>(args)...); }

	void set_base_model(model base_model)       { m_base_model = base_model; }
	void set_ram_pointers(u8 *main, u8 *aux)    { m_ram_ptr = main; m_aux_ptr = aux; }
	void set_ram_masks(u16 ram_mask, u16 aux_mask) { m_ram_mask = ram_mask; m_aux_mask = aux_mask; }
	void set_hgr2(u16 hgr2)                     { m_hgr2 = hgr2; }
	void set_char_pointer(u8 *charptr, int size) { m_char_ptr = charptr; m_char_size = size; }
	void setup_GS_graphics() { m_8bit_graphics = std::make_unique<bitmap_ind16>(560, 192); }

	u16 scanner_address(int h_clock, int v_clock);
	u32 scanner_address_GS(int h_clock, int v_clock);

	template <model Model, bool Invert, bool Flip>
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	uint32_t screen_update_GS(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void set_iie_langsw(u8 iie_langsw) { m_iie_langsw = iie_langsw; }
	u8 get_iie_langsw() const { return m_iie_langsw; }

protected:
	a2_video_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	virtual void device_reset() override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

	virtual uint32_t palette_entries() const noexcept override;
	void init_palette();

private:
	template <model Model, bool Invert, bool Flip>
	void text_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, int beginrow, int endrow);

	template <model Model, bool Invert, bool Flip>
	unsigned get_text_character(uint32_t code, int row);

	template<bool Double>
	void lores_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, int beginrow, int endrow);
	void hgr_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, int beginrow, int endrow);
	void dhgr_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, int beginrow, int endrow);

	void render_line(uint16_t *out, uint16_t const *in, int startcol, int stopcol, bool monochrome, bool is_80_column);

	void delayed_update(int cycles);
	bool use_page_2() const;

	bool composite_monitor();
	bool monochrome_monitor();
	bool rgb_monitor();

	int composite_color_mode();
	bool composite_lores_artifacts();
	bool composite_text_color(bool is_80_column);
	bool monochrome_dhr_shift();
	int monochrome_hue();

	u8 *m_ram_ptr = nullptr, *m_aux_ptr = nullptr, *m_char_ptr = nullptr;
	u16 m_ram_mask = 0xffff, m_aux_mask = 0xffff;
	u16 m_hgr2 = 0x4000;
	int m_char_size = 0;
	bool m_page2 = false;
	bool m_flash = false;
	bool m_mix = false;
	bool m_graphics = false;
	bool m_hires = false;
	bool m_dhires = false;
	bool m_80col = false;
	bool m_altcharset = false;
	bool m_an2 = false;
	bool m_80store = false;
	bool m_monohgr = false;
	u8 m_GSfg = 0, m_GSbg = 0, m_GSborder = 0, m_newvideo = 0, m_GS_langsel = 0, m_monochrome = 0, m_rgbmode = 0;
	u8 m_shr_fill = 0;
	u8 m_iie_langsw = 0; // language switch/modification on IIe/IIc/IIc+ and clones
	u8 m_scanner_period;
	u8 m_delay_bias;
	model m_base_model;
	optional_ioport m_vidconfig;
	beam_pos_delegate m_beam_pos;
};

// a2_video_device with composite monitor dip switch settings
class a2_video_device_composite : public a2_video_device
{
public:
	a2_video_device_composite(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
protected:
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
};

// a2_video_device with composite settings plus Video-7 RGB card option
class a2_video_device_composite_rgb : public a2_video_device
{
public:
	a2_video_device_composite_rgb(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
protected:
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
};

// device type definition
DECLARE_DEVICE_TYPE(APPLE2_VIDEO, a2_video_device)
DECLARE_DEVICE_TYPE(APPLE2_VIDEO_COMPOSITE, a2_video_device_composite)
DECLARE_DEVICE_TYPE(APPLE2_VIDEO_COMPOSITE_RGB, a2_video_device_composite_rgb)

#endif // MAME_APPLE_APPLE2VIDEO_H
