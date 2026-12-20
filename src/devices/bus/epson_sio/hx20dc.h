// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 display controller

**********************************************************************/

#ifndef MAME_BUS_EPSON_SIO_HX20DC_H
#define MAME_BUS_EPSON_SIO_HX20DC_H

#pragma once

#include "epson_sio.h"
#include "video/mc6847.h"
#include "diserial.h"

#include <utility>


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

class epson_hx20dc_device : public device_t,
							public device_serial_interface,
							public device_epson_sio_interface
{
public:
	// construction/destruction
	epson_hx20dc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_reset_after_children() override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	// device_serial_interface implementation
	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

	// device_epson_sio_interface implementation
	virtual void tx_w(int state) override;
	virtual void pout_w(int state) override;

private:
	static constexpr uint16_t TEXT_SIZE = 0x200;
	static constexpr uint16_t VS_TOP = 0x200;
	static constexpr uint16_t VS_SIZE = 0x600;
	static constexpr uint8_t WIN_X = 31;
	static constexpr uint8_t WIN_Y = 15;

	enum : uint8_t
	{
		FLAG_LIST = 0x01,
		FLAG_CURSOR = 0x40,
		FLAG_MOVED = 0x80
	};

	enum : uint8_t
	{
		LINK_IDLE = 0,
		LINK_PS,
		LINK_DID,
		LINK_SID,
		LINK_ENQ,
		LINK_SELECTED,
		LINK_HEADER,
		LINK_TEXT,
		LINK_REPLY_HEADER,
		LINK_REPLY_TEXT,
		LINK_REPLY_EOT
	};

	enum : uint8_t
	{
		MODE_TEXT = 0,
		MODE_COLOR,
		MODE_MONO
	};

	uint8_t vdg_r(offs_t offset);
	void rxc_w(int state);
	void pinc_w(int state);

	// EPSP link
	void link_receive(uint8_t data);
	void send(uint8_t data);
	void send_reply_header();
	void send_reply_text();
	void execute();

	// virtual screen
	uint8_t &vs(uint16_t addr) { return m_vram[addr & 0x7ff]; }
	uint8_t &line_status(uint8_t y) { return vs(m_end + 1 + y); }
	uint16_t vs_addr(uint8_t x, uint8_t y) const { return m_top + y * (m_w1 + 1) + x; }
	std::pair<uint8_t, uint8_t> vs_pos(uint16_t addr) const;
	std::pair<uint8_t, uint8_t> window_pos() const { return vs_pos(m_win); }
	std::pair<uint8_t, uint8_t> cursor_pos() const;
	uint16_t cursor_addr() const { return m_win + m_cy * (m_w1 + 1) + m_cx; }
	void window_to(uint8_t x, uint8_t y);
	void window_left_edge();
	void window_right_edge();
	void window_bottom();
	void window_up();
	void window_down();
	void window_left();
	void window_right();
	void cursor_left();
	void cursor_right();
	void cursor_up();
	void cursor_down();
	void tab();
	void home();
	void clear_to_end();
	void clear_to_end_of_line();
	void line_extent();
	void fill_blank(uint16_t from, uint16_t to);
	void scroll_up();
	void insert_line();
	void insert();
	void erase();
	void carriage_return();
	void line_feed();
	void control(uint8_t data);
	void put_char(uint8_t data);
	void write_char(uint8_t data);
	bool set_size(uint8_t w1, uint8_t h1);
	void set_cursor(uint8_t x, uint8_t y);
	void set_window(uint8_t x, uint8_t y);
	void init_screen();

	// display
	void cursor_hide();
	void cursor_show();
	void draw_char(uint8_t x, uint8_t y, uint8_t data);
	void refresh();
	void update_vdg();
	void set_mode(uint8_t mode, uint8_t background);
	void clear_graphics(uint8_t color);
	void plot(int16_t x, int16_t y, uint8_t color);
	uint8_t point(int16_t x, int16_t y);
	void line(int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint8_t color);

	required_device<mc6847_base_device> m_vdg;
	required_device<epson_sio_device> m_sio_output;

	memory_share_creator<uint8_t> m_vram;

	// serial line
	uint8_t m_txd;
	uint8_t m_rxc;
	uint8_t m_txbuf[0x110];
	uint16_t m_txlen;
	uint16_t m_txpos;

	// EPSP link
	uint8_t m_link;
	uint8_t m_did;
	uint8_t m_sid;
	uint8_t m_header[6];
	uint8_t m_text[0x103];
	uint16_t m_count;
	uint8_t m_sum;
	uint8_t m_response;
	bool m_reply_pending;
	uint8_t m_reply[0x100];
	uint16_t m_reply_len;

	// virtual screen
	uint16_t m_top;
	uint16_t m_end;
	uint16_t m_win;
	uint8_t m_w1;
	uint8_t m_h1;
	uint8_t m_cx;
	uint8_t m_cy;
	uint8_t m_hstep;
	uint8_t m_vstep;
	uint8_t m_margin;
	uint8_t m_speed;
	uint8_t m_flags;
	uint8_t m_save_x;
	uint8_t m_save_y;
	uint8_t m_first;
	uint8_t m_next;
	uint16_t m_line_start;
	uint16_t m_line_end;
	uint8_t m_acc_x;
	uint8_t m_acc_y;
	uint8_t m_charset;

	// display
	bool m_cursor_visible;
	uint8_t m_mode;
	uint8_t m_css;
};


// device type definition
DECLARE_DEVICE_TYPE(EPSON_HX20DC, epson_hx20dc_device)


#endif // MAME_BUS_EPSON_SIO_HX20DC_H
