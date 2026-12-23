// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 display controller

    External TV/monitor display connected to the HX-20 high speed
    serial port, in front of a TF-20. An HD6301 with 2K of video RAM
    drives an MC6847; the HX-20 sends EPSP screen function packets
    (terminal number 30) and the controller keeps a virtual screen
    with a 32x16 window, or a 128x64 colour or 128x96 monochrome
    graphics screen.

    The HD6301 mask ROM and the 4K character generator are not dumped.
    The firmware is high level emulated from the Epson software
    reference manual (EPSP, chapter 15 function tables), with the
    virtual screen following the LCD virtual screen routines of the
    HX-20 main ROM, which implement the same functions.

**********************************************************************/

#include "emu.h"
#include "hx20dc.h"

#include "screen.h"

#include <algorithm>
#include <iterator>


namespace {

enum : uint8_t
{
	SOH = 0x01,
	STX = 0x02,
	ETX = 0x03,
	EOT = 0x04,
	ENQ = 0x05,
	ACK = 0x06,
	NAK = 0x15,
	PS = 0x31
};

constexpr uint8_t DEVICE_ID = 0x30;

} // anonymous namespace


//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************

DEFINE_DEVICE_TYPE(EPSON_HX20DC, epson_hx20dc_device, "epson_hx20dc", "Epson HX-20 display controller")


//-------------------------------------------------
//  ROM( hx20dc )
//-------------------------------------------------

ROM_START( hx20dc )
	ROM_REGION(0x1000, "mcu", 0)
	ROM_LOAD("hd6301v1.bin", 0x0000, 0x1000, NO_DUMP)

	ROM_REGION(0x1000, "chargen", 0)
	ROM_LOAD("chargen.bin", 0x0000, 0x1000, NO_DUMP)
ROM_END


//-------------------------------------------------
//  device_rom_region - device-specific ROM region
//-------------------------------------------------

const tiny_rom_entry *epson_hx20dc_device::device_rom_region() const
{
	return ROM_NAME( hx20dc );
}


//-------------------------------------------------
//  device_add_mconfig - add device configuration
//-------------------------------------------------

void epson_hx20dc_device::device_add_mconfig(machine_config &config)
{
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(3.579545_MHz_XTAL * 2, 456, 0, 372, 262, 0, 243);
	screen.set_screen_update(m_vdg, FUNC(mc6847_base_device::screen_update));

	MC6847(config, m_vdg, 3.579545_MHz_XTAL);
	m_vdg->set_screen("screen");
	m_vdg->input_callback().set(FUNC(epson_hx20dc_device::vdg_r));

	EPSON_SIO(config, m_sio_output, nullptr);
	m_sio_output->rx_callback().set(FUNC(epson_hx20dc_device::rxc_w));
	m_sio_output->pin_callback().set(FUNC(epson_hx20dc_device::pinc_w));
}


//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  epson_hx20dc_device - constructor
//-------------------------------------------------

epson_hx20dc_device::epson_hx20dc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, EPSON_HX20DC, tag, owner, clock),
	device_serial_interface(mconfig, *this),
	device_epson_sio_interface(mconfig, *this),
	m_vdg(*this, "vdg"),
	m_sio_output(*this, "sio"),
	m_vram(*this, "vram", 0x800, ENDIANNESS_LITTLE),
	m_txd(1),
	m_rxc(1)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void epson_hx20dc_device::device_start()
{
	std::fill_n(&m_vram[0], 0x800, 0x20);

	set_data_frame(1, 8, PARITY_NONE, STOP_BITS_1);
	set_rate(38'400);

	save_item(NAME(m_txd));
	save_item(NAME(m_rxc));
	save_item(NAME(m_txbuf));
	save_item(NAME(m_txlen));
	save_item(NAME(m_txpos));
	save_item(NAME(m_link));
	save_item(NAME(m_did));
	save_item(NAME(m_sid));
	save_item(NAME(m_header));
	save_item(NAME(m_text));
	save_item(NAME(m_count));
	save_item(NAME(m_sum));
	save_item(NAME(m_response));
	save_item(NAME(m_reply_pending));
	save_item(NAME(m_reply));
	save_item(NAME(m_reply_len));
	save_item(NAME(m_top));
	save_item(NAME(m_end));
	save_item(NAME(m_win));
	save_item(NAME(m_w1));
	save_item(NAME(m_h1));
	save_item(NAME(m_cx));
	save_item(NAME(m_cy));
	save_item(NAME(m_hstep));
	save_item(NAME(m_vstep));
	save_item(NAME(m_margin));
	save_item(NAME(m_speed));
	save_item(NAME(m_flags));
	save_item(NAME(m_save_x));
	save_item(NAME(m_save_y));
	save_item(NAME(m_first));
	save_item(NAME(m_next));
	save_item(NAME(m_line_start));
	save_item(NAME(m_line_end));
	save_item(NAME(m_acc_x));
	save_item(NAME(m_acc_y));
	save_item(NAME(m_charset));
	save_item(NAME(m_cursor_visible));
	save_item(NAME(m_mode));
	save_item(NAME(m_css));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void epson_hx20dc_device::device_reset()
{
	receive_register_reset();
	transmit_register_reset();

	m_txlen = 0;
	m_txpos = 0;
	m_link = LINK_IDLE;
	m_did = 0;
	m_sid = 0;
	std::fill(std::begin(m_header), std::end(m_header), 0);
	std::fill(std::begin(m_text), std::end(m_text), 0);
	m_count = 0;
	m_sum = 0;
	m_response = NAK;
	m_reply_pending = false;
	std::fill(std::begin(m_reply), std::end(m_reply), 0);
	m_reply_len = 0;

	init_screen();

	m_txd = 1;
	m_slot->rx_w(m_txd && m_rxc);
}

void epson_hx20dc_device::device_reset_after_children()
{
	update_vdg();
}


//-------------------------------------------------
//  init_screen - power on defaults
//-------------------------------------------------

void epson_hx20dc_device::init_screen()
{
	m_hstep = 1;
	m_vstep = 1;
	m_margin = 1;
	m_speed = 9;
	m_acc_x = 0;
	m_acc_y = 0;
	m_charset = 0;
	m_cursor_visible = false;
	m_save_x = 0;
	m_save_y = 0;
	m_first = 0;
	m_next = 0;
	m_line_start = 0;
	m_line_end = 0;

	m_mode = MODE_TEXT;
	m_css = 0;
	update_vdg();

	set_size(WIN_X, WIN_Y);
}


//**************************************************************************
//  VIDEO
//**************************************************************************

uint8_t epson_hx20dc_device::vdg_r(offs_t offset)
{
	if (offset == ~offs_t(0))
		return 0xff;

	uint8_t data = m_vram[offset & 0x7ff];

	if (m_mode != MODE_TEXT)
		return data;

	bool inverse = m_cursor_visible && (offset == m_save_y * 32U + m_save_x);

	if (data >= 0x60 && data < 0x80)
		data -= 0x20;
	else if (data < 0x20 || data >= 0x80)
		data = 0x20;

	m_vdg->inv_w(inverse ? 1 : 0);

	return data & 0x3f;
}

void epson_hx20dc_device::draw_char(uint8_t x, uint8_t y, uint8_t data)
{
	if (m_mode == MODE_TEXT)
		m_vram[y * 32 + x] = data;
}

void epson_hx20dc_device::cursor_hide()
{
	if (m_flags & FLAG_CURSOR)
	{
		draw_char(m_save_x, m_save_y, vs(cursor_addr()));
		m_cursor_visible = false;
	}
}

void epson_hx20dc_device::cursor_show()
{
	if (m_flags & FLAG_CURSOR)
	{
		m_save_x = m_cx;
		m_save_y = m_cy;
		draw_char(m_cx, m_cy, vs(cursor_addr()));
		m_cursor_visible = true;
	}
}

void epson_hx20dc_device::refresh()
{
	if (m_mode == MODE_TEXT)
	{
		for (int y = 0; y <= WIN_Y; y++)
			for (int x = 0; x <= WIN_X; x++)
				m_vram[y * 32 + x] = vs(m_win + y * (m_w1 + 1) + x);
	}

	cursor_show();
}

void epson_hx20dc_device::update_vdg()
{
	m_vdg->ag_w(m_mode != MODE_TEXT);
	m_vdg->gm2_w(0);
	m_vdg->gm1_w(m_mode != MODE_TEXT);
	m_vdg->gm0_w(m_mode == MODE_MONO);
	m_vdg->css_w(m_css);
}

void epson_hx20dc_device::set_mode(uint8_t mode, uint8_t background)
{
	bool const from_graphics = (m_mode != MODE_TEXT);

	m_mode = mode;

	if (mode == MODE_TEXT)
	{
		if (from_graphics)
			set_size(m_w1, m_h1);
	}
	else
	{
		m_css = BIT(background, 2);
		clear_graphics(background);
	}

	update_vdg();
}

void epson_hx20dc_device::clear_graphics(uint8_t color)
{
	if (m_mode == MODE_COLOR)
		std::fill_n(&m_vram[0], 0x800, (color & 0x03) * 0x55);
	else if (m_mode == MODE_MONO)
		std::fill_n(&m_vram[0], 0x600, (color & 0x03) ? 0xff : 0x00);
}

void epson_hx20dc_device::plot(int16_t x, int16_t y, uint8_t color)
{
	if (x < 0 || x >= 128 || y < 0 || y >= 96)
		return;

	if (m_mode == MODE_COLOR)
	{
		int const shift = (3 - (x & 3)) * 2;
		uint8_t &data = m_vram[(y * 2 / 3) * 32 + (x >> 2)];
		data = (data & ~(0x03 << shift)) | ((color & 0x03) << shift);
	}
	else if (m_mode == MODE_MONO)
	{
		uint8_t const mask = 0x80 >> (x & 7);
		uint8_t &data = m_vram[y * 16 + (x >> 3)];
		data = (color & 0x03) ? (data | mask) : (data & ~mask);
	}
}

uint8_t epson_hx20dc_device::point(int16_t x, int16_t y)
{
	if (x < 0 || x >= 128 || y < 0 || y >= 96)
		return 0xff;

	if (m_mode == MODE_COLOR)
		return (m_vram[(y * 2 / 3) * 32 + (x >> 2)] >> ((3 - (x & 3)) * 2)) & 0x03;
	else if (m_mode == MODE_MONO)
		return BIT(m_vram[y * 16 + (x >> 3)], 7 - (x & 7));

	return 0xff;
}

void epson_hx20dc_device::line(int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint8_t color)
{
	uint16_t dx = x2 - x1;
	int16_t sx = 1;
	if (int16_t(dx) < 0)
	{
		dx = -dx;
		sx = -1;
	}

	uint16_t dy = y2 - y1;
	int16_t sy = 1;
	if (int16_t(dy) < 0)
	{
		dy = -dy;
		sy = -1;
	}

	bool const x_major = (dy <= dx);
	uint16_t const major_d = x_major ? dx : dy;
	uint16_t const minor_d = x_major ? dy : dx;
	uint16_t acc = major_d >> 1;

	for (uint16_t count = 0; ; count++)
	{
		plot(x1, y1, color);

		if (count == major_d)
			break;

		if (x_major)
			x1 += sx;
		else
			y1 += sy;

		acc += minor_d;
		if (acc >= major_d)
		{
			acc -= major_d;
			if (x_major)
				y1 += sy;
			else
				x1 += sx;
		}
	}
}


//**************************************************************************
//  VIRTUAL SCREEN
//**************************************************************************

std::pair<uint8_t, uint8_t> epson_hx20dc_device::vs_pos(uint16_t addr) const
{
	uint16_t const offset = addr - m_top;
	uint16_t const width = m_w1 + 1;

	return std::make_pair(uint8_t(offset % width), uint8_t(offset / width));
}

std::pair<uint8_t, uint8_t> epson_hx20dc_device::cursor_pos() const
{
	auto const [x, y] = window_pos();

	return std::make_pair(uint8_t(x + m_cx), uint8_t(y + m_cy));
}

void epson_hx20dc_device::window_to(uint8_t x, uint8_t y)
{
	m_win = vs_addr(x, y);
	m_flags |= FLAG_MOVED;
}

void epson_hx20dc_device::window_left_edge()
{
	window_to(0, window_pos().second);
}

void epson_hx20dc_device::window_right_edge()
{
	window_to(m_w1 - WIN_X, window_pos().second);
}

void epson_hx20dc_device::window_bottom()
{
	window_to(window_pos().first, m_h1 - WIN_Y);
}

void epson_hx20dc_device::window_up()
{
	auto const [x, y] = window_pos();

	window_to(x, (y >= m_vstep) ? (y - m_vstep) : 0);
}

void epson_hx20dc_device::window_down()
{
	auto const [x, y] = window_pos();
	uint16_t const bottom = y + WIN_Y + m_vstep;

	if (bottom > m_h1)
		window_bottom();
	else
		window_to(x, bottom - WIN_Y);
}

void epson_hx20dc_device::window_left()
{
	auto const [x, y] = window_pos();

	window_to((x >= m_hstep) ? (x - m_hstep) : 0, y);
}

void epson_hx20dc_device::window_right()
{
	auto const [x, y] = window_pos();
	uint16_t const right = x + WIN_X + m_hstep;

	if (right > m_w1)
		window_right_edge();
	else
		window_to(right - WIN_X, y);
}

void epson_hx20dc_device::cursor_left()
{
	if (cursor_pos().first == 0)
	{
		window_right_edge();
		m_cx = WIN_X;
		cursor_up();
		return;
	}

	if (m_cx >= m_margin)
	{
		m_cx--;
		return;
	}

	uint16_t const win = m_win;
	uint8_t const step = m_hstep;
	m_hstep = 1;
	window_left();
	m_hstep = step;

	if (m_win == win)
		m_cx--;
}

void epson_hx20dc_device::cursor_right()
{
	if (cursor_pos().first == m_w1)
	{
		window_left_edge();
		m_cx = 0;
		cursor_down();
		return;
	}

	if (uint8_t(WIN_X - m_cx) >= m_margin)
	{
		m_cx++;
		return;
	}

	uint16_t const win = m_win;
	uint8_t const step = m_hstep;
	m_hstep = 1;
	window_right();
	m_hstep = step;

	if (m_win == win)
		m_cx++;
}

void epson_hx20dc_device::cursor_up()
{
	if (m_cy)
	{
		m_cy--;
		return;
	}

	uint8_t const step = m_vstep;
	m_vstep = 1;
	window_up();
	m_vstep = step;
}

void epson_hx20dc_device::cursor_down()
{
	if (m_cy != WIN_Y)
	{
		m_cy++;
		return;
	}

	uint8_t const step = m_vstep;
	m_vstep = 1;
	window_down();
	m_vstep = step;
}

void epson_hx20dc_device::tab()
{
	for (uint8_t column = cursor_pos().first & 7; column != 8; column++)
		cursor_right();

	if (cursor_pos().first < 8)
		m_cx = 0;
}

void epson_hx20dc_device::home()
{
	m_win = m_top;
	m_cx = 0;
	m_cy = 0;
}

void epson_hx20dc_device::fill_blank(uint16_t from, uint16_t to)
{
	for (uint16_t addr = from; addr <= to; addr++)
		vs(addr) = 0x20;
}

void epson_hx20dc_device::clear_to_end()
{
	fill_blank(cursor_addr(), m_end);

	for (uint16_t addr = m_end + 1 + cursor_pos().second + 1; int8_t(vs(addr)) <= 0; addr++)
		vs(addr) = 0;
}

void epson_hx20dc_device::line_extent()
{
	uint8_t y = cursor_pos().second;

	while (y && line_status(y))
		y--;

	m_first = y;

	do
	{
		y++;
	}
	while (int8_t(line_status(y)) < 0);

	m_next = y;
	m_line_end = vs_addr(0, m_next) - 1;
	m_line_start = vs_addr(0, m_first);
}

void epson_hx20dc_device::clear_to_end_of_line()
{
	line_extent();
	fill_blank(cursor_addr(), m_line_end);
}

void epson_hx20dc_device::scroll_up()
{
	uint16_t const width = m_w1 + 1;

	line_status(0) = 0;

	uint16_t addr = m_top;
	while (vs(addr + width))
	{
		vs(addr) = vs(addr + width);
		addr++;
	}

	fill_blank(addr, m_end);

	uint8_t y = 1;
	while (int8_t(line_status(y + 1)) <= 0)
	{
		line_status(y) = line_status(y + 1);
		y++;
	}
	line_status(y) = 0;
}

void epson_hx20dc_device::insert_line()
{
	uint16_t const width = m_w1 + 1;
	uint8_t const last = vs(m_line_end);

	vs(m_line_end) = 0;

	uint16_t addr = m_end - width;
	while (vs(addr))
	{
		vs(addr + width) = vs(addr);
		addr--;
	}

	vs(addr) = last;
	fill_blank(addr + 1, addr + width);

	for (uint8_t y = m_h1 - 1; y >= m_next; y--)
		line_status(y + 1) = line_status(y);

	line_status(m_next) = 0xff;
}

void epson_hx20dc_device::insert()
{
	while (true)
	{
		line_extent();

		if (vs(m_line_end) == 0x20)
		{
			uint16_t const cursor = cursor_addr();

			if (cursor != m_line_end)
			{
				uint8_t const data = vs(cursor);
				vs(cursor) = 0;

				uint16_t addr = m_line_end;
				while (vs(addr - 1))
				{
					vs(addr) = vs(addr - 1);
					addr--;
				}

				vs(addr) = data;
				vs(addr - 1) = 0x20;
				return;
			}
		}

		if (m_next > m_h1)
		{
			scroll_up();
			cursor_left();
			line_status(m_h1) = 0xff;
			cursor_right();
			cursor_up();
		}
		else
		{
			insert_line();
		}
	}
}

void epson_hx20dc_device::erase()
{
	line_extent();

	uint16_t addr = cursor_addr();

	if (addr != m_line_start)
	{
		addr--;
		cursor_left();
	}

	uint8_t const mark = vs(m_line_end + 1);
	vs(m_line_end + 1) = 0;

	while (vs(addr + 1))
	{
		vs(addr) = vs(addr + 1);
		addr++;
	}

	vs(addr) = 0x20;
	vs(addr + 1) = mark;
}

void epson_hx20dc_device::carriage_return()
{
	window_left_edge();

	uint8_t const y = cursor_pos().second;
	m_cx = 0;

	if (int8_t(line_status(y + 1)) <= 0)
		line_status(y + 1) = 0;
}

void epson_hx20dc_device::line_feed()
{
	if (cursor_pos().second == m_h1)
		scroll_up();
	else
		cursor_down();
}

void epson_hx20dc_device::control(uint8_t data)
{
	switch (data)
	{
	case 0x01: window_left_edge(); m_cx = 0; break;
	case 0x04: m_cx = 9; window_right(); break;
	case 0x05: clear_to_end_of_line(); break;
	case 0x06: window_right_edge(); m_cx = WIN_X; break;
	case 0x08: erase(); break;
	case 0x09: tab(); break;
	case 0x0a: line_feed(); break;
	case 0x0b: home(); break;
	case 0x0c: home(); clear_to_end(); break;
	case 0x0d: carriage_return(); break;
	case 0x10: window_up(); break;
	case 0x11: window_down(); break;
	case 0x12: insert(); break;
	case 0x13: m_cx = 9; window_left(); break;
	case 0x1a: clear_to_end(); break;
	case 0x1c: cursor_right(); break;
	case 0x1d: cursor_left(); break;
	case 0x1e: cursor_up(); break;
	case 0x1f: cursor_down(); break;
	default: put_char(data); break;
	}
}

void epson_hx20dc_device::put_char(uint8_t data)
{
	if (data < 0x20)
		return;

	m_flags &= ~FLAG_MOVED;
	vs(cursor_addr()) = data;

	auto [x, y] = cursor_pos();

	if (x == m_w1)
	{
		if (y == m_h1)
		{
			scroll_up();
			m_flags |= FLAG_MOVED;
			y--;
		}

		line_status(y + 1) = 0xff;
	}

	cursor_right();
}

void epson_hx20dc_device::write_char(uint8_t data)
{
	cursor_hide();

	m_save_x = m_cx;
	m_save_y = m_cy;
	m_flags |= FLAG_MOVED;

	uint8_t const margin = m_margin;
	if (m_flags & FLAG_LIST)
		m_margin = 1;

	control(data);

	m_margin = margin;

	if (m_flags & FLAG_LIST)
	{
		uint8_t const x = window_pos().first;

		if (x > 1)
			return;

		if (x == 1)
		{
			uint16_t const win = m_win;
			m_win--;
			refresh();
			m_win = win;
			return;
		}
	}

	if (data == 0x16)
	{
		m_flags |= FLAG_CURSOR;
		cursor_show();
	}
	else if (data == 0x17)
	{
		cursor_hide();
		m_flags &= ~FLAG_CURSOR;
	}
	else if (m_flags & FLAG_MOVED)
	{
		refresh();
	}
	else
	{
		draw_char(m_save_x, m_save_y, data);
		cursor_show();
	}
}

bool epson_hx20dc_device::set_size(uint8_t w1, uint8_t h1)
{
	w1 = std::max(w1, WIN_X);
	h1 = std::max(h1, WIN_Y);

	uint16_t const width = w1 + 1;
	uint16_t const height = h1 + 1;

	if (width * height + height + 1 > VS_SIZE)
		return false;

	m_top = VS_TOP;
	m_win = m_top;
	m_w1 = w1;
	m_h1 = h1;
	m_end = m_top + width * height - 1;
	m_cx = 0;
	m_cy = 0;
	m_flags = FLAG_MOVED | FLAG_CURSOR;

	fill_blank(m_top, m_end);

	for (uint16_t y = 0; y < height; y++)
		line_status(y) = 0;
	line_status(height) = 1;

	if (m_mode == MODE_TEXT)
		std::fill_n(&m_vram[0], TEXT_SIZE, 0x20);

	m_cursor_visible = false;

	return true;
}

void epson_hx20dc_device::set_cursor(uint8_t x, uint8_t y)
{
	x = std::min(x, m_w1);
	y = std::min(y, m_h1);

	cursor_hide();

	auto const [wx, wy] = window_pos();

	if (x >= wx && (x - wx) <= WIN_X && y >= wy && (y - wy) <= WIN_Y)
	{
		m_cx = x - wx;
		m_cy = y - wy;
		refresh();
		return;
	}

	m_cx = 0;
	m_cy = 0;

	uint8_t nx = x;
	if (uint8_t(m_w1 - x) < WIN_X)
	{
		m_cx = WIN_X - (m_w1 - x);
		nx = m_w1 - WIN_X;
	}

	uint8_t ny = y;
	if (uint8_t(m_h1 - y) < WIN_Y)
	{
		m_cy = WIN_Y - (m_h1 - y);
		ny = m_h1 - WIN_Y;
	}

	window_to(nx, ny);
	refresh();
}

void epson_hx20dc_device::set_window(uint8_t x, uint8_t y)
{
	window_to(std::min<uint8_t>(x, m_w1 - WIN_X), std::min<uint8_t>(y, m_h1 - WIN_Y));
	refresh();
}


//**************************************************************************
//  EPSP
//**************************************************************************

void epson_hx20dc_device::execute()
{
	uint8_t const fnc = m_header[3];
	uint8_t const *const d = m_text;
	auto const word = [d] (int i) { return int16_t((d[i] << 8) | d[i + 1]); };

	m_reply_len = 0;
	auto const reply = [this] (std::initializer_list<uint8_t> data)
	{
		for (uint8_t const b : data)
			m_reply[m_reply_len++] = b;
	};

	switch (fnc)
	{
	case 0x85:
		init_screen();
		reply({ 0x00 });
		break;

	case 0x86:
		reply({ DEVICE_ID, uint8_t((0x8000 + VS_TOP) >> 8), uint8_t(VS_TOP), uint8_t(VS_SIZE >> 8), uint8_t(VS_SIZE) });
		break;

	case 0x87:
		reply({ uint8_t(set_size(d[0], d[1]) ? 0x00 : 0xff) });
		break;

	case 0x88: reply({ m_w1, m_h1 }); break;
	case 0x89: reply({ WIN_X, WIN_Y }); break;
	case 0xc0: set_window(d[0], d[1]); break;
	case 0x8a: { auto const [x, y] = window_pos(); reply({ x, y }); } break;
	case 0xc2: set_cursor(d[0], d[1]); break;
	case 0x8c: { auto const [x, y] = cursor_pos(); reply({ x, y }); } break;
	case 0xc3: m_margin = d[0]; break;
	case 0x8d: reply({ m_margin }); break;
	case 0xc4: m_hstep = d[0]; m_vstep = d[1]; break;
	case 0x8e: reply({ m_hstep, m_vstep }); break;

	case 0xc5:
		m_flags |= FLAG_LIST;
		window_left_edge();
		refresh();
		break;

	case 0xc6: m_flags &= ~FLAG_LIST; break;
	case 0xc7: plot(word(0), word(2), d[4]); break;
	case 0x8f: reply({ point(word(0), word(2)) }); break;
	case 0xc8: line(word(0), word(2), word(4), word(6), d[8]); break;

	case 0x91:
		line_extent();
		reply({ 0x00, m_first, m_w1, uint8_t(m_next - 1) });
		break;

	case 0xc9: line_status(d[0]) = 0; break;

	case 0x92:
		write_char(d[0]);
		{ auto const [x, y] = cursor_pos(); reply({ x, y }); }
		break;

	case 0xca: clear_graphics(d[0]); break;
	case 0xcb: m_speed = d[0]; break;

	case 0x93:
		if ((d[0] == 0) == (d[1] == 0) || d[1] > 2)
		{
			reply({ 0xff });
		}
		else
		{
			set_mode(d[0] ? MODE_TEXT : (d[1] == 1) ? MODE_COLOR : MODE_MONO, d[2]);
			reply({ 0x00 });
		}
		break;

	case 0xcd:
		vs(vs_addr(m_acc_x, m_acc_y)) = d[0];
		refresh();
		break;

	case 0xce: m_acc_x = d[0]; m_acc_y = d[1]; break;
	case 0x95: reply({ vs(vs_addr(m_acc_x, m_acc_y)), m_css }); break;

	case 0xcf:
		m_css = d[0] & 0x01;
		update_vdg();
		break;

	case 0x97:
		{
			uint16_t const addr = vs_addr(d[0], d[1]);
			uint16_t const count = d[2] ? d[2] : 0x100;
			for (uint16_t i = 0; i < count; i++)
				m_reply[m_reply_len++] = vs(addr + i);
		}
		break;

	case 0x98:
		write_char(d[0]);
		line_extent();
		{ auto const [x, y] = cursor_pos(); reply({ x, y, m_first, uint8_t(m_next - 1) }); }
		break;

	case 0xd4: m_charset = d[0]; break;

	default:
		logerror("Unknown function %02x\n", fnc);
		if (!BIT(fnc, 6))
			reply({ 0xff });
		break;
	}

	m_reply_pending = !BIT(fnc, 6) && m_reply_len;
}

void epson_hx20dc_device::send(uint8_t data)
{
	if (m_txlen < std::size(m_txbuf))
		m_txbuf[m_txlen++] = data;

	if (is_transmit_register_empty())
		tra_complete();
}

void epson_hx20dc_device::send_reply_header()
{
	uint8_t const header[] = { SOH, 0x01, m_sid, DEVICE_ID, m_header[3], uint8_t(m_reply_len - 1) };
	uint8_t sum = 0;

	for (uint8_t const b : header)
	{
		send(b);
		sum += b;
	}

	send(uint8_t(-sum));
	m_link = LINK_REPLY_HEADER;
}

void epson_hx20dc_device::send_reply_text()
{
	uint8_t sum = STX;

	send(STX);
	for (uint16_t i = 0; i < m_reply_len; i++)
	{
		send(m_reply[i]);
		sum += m_reply[i];
	}
	send(ETX);
	sum += ETX;
	send(uint8_t(-sum));
	m_link = LINK_REPLY_TEXT;
}

void epson_hx20dc_device::link_receive(uint8_t data)
{
	switch (m_link)
	{
	case LINK_IDLE:
		if (data == EOT)
			m_link = LINK_PS;
		break;

	case LINK_PS:
		if (data == PS)
			m_link = LINK_DID;
		else if (data != EOT)
			m_link = LINK_IDLE;
		break;

	case LINK_DID:
		m_did = data;
		m_link = LINK_SID;
		break;

	case LINK_SID:
		m_sid = data;
		m_link = LINK_ENQ;
		break;

	case LINK_ENQ:
		if (data == ENQ && m_did == DEVICE_ID)
		{
			m_response = ACK;
			m_reply_pending = false;
			send(ACK);
			m_link = LINK_SELECTED;
		}
		else
		{
			m_link = (data == EOT) ? LINK_PS : LINK_IDLE;
		}
		break;

	case LINK_SELECTED:
		switch (data)
		{
		case SOH:
			m_sum = data;
			m_count = 0;
			m_link = LINK_HEADER;
			break;

		case STX:
			m_sum = data;
			m_count = 0;
			m_link = LINK_TEXT;
			break;

		case ENQ:
			send(m_response);
			break;

		case EOT:
			if (m_reply_pending)
				send_reply_header();
			else
				m_link = LINK_PS;
			break;
		}
		break;

	case LINK_HEADER:
		m_header[m_count++] = data;
		m_sum += data;

		if (m_count == std::size(m_header))
		{
			m_response = (!m_sum && !m_header[0] && m_header[1] == DEVICE_ID) ? ACK : NAK;
			if (m_response == NAK)
				m_header[4] = 0;
			send(m_response);
			m_link = LINK_SELECTED;
		}
		break;

	case LINK_TEXT:
		m_text[m_count++] = data;
		m_sum += data;

		if (m_count == m_header[4] + 3U)
		{
			m_response = (!m_sum && m_text[m_header[4] + 1] == ETX) ? ACK : NAK;
			send(m_response);
			m_link = LINK_SELECTED;

			if (m_response == ACK)
				execute();
		}
		break;

	case LINK_REPLY_HEADER:
		if (data == ACK)
			send_reply_text();
		else if (data == NAK)
			send_reply_header();
		break;

	case LINK_REPLY_TEXT:
		if (data == ACK)
		{
			m_reply_pending = false;
			send(EOT);
			m_link = LINK_REPLY_EOT;
		}
		else if (data == NAK)
		{
			send_reply_text();
		}
		break;

	case LINK_REPLY_EOT:
		m_link = (data == EOT) ? LINK_PS : LINK_IDLE;
		break;
	}
}


//**************************************************************************
//  SERIAL
//**************************************************************************

void epson_hx20dc_device::rcv_complete()
{
	receive_register_extract();
	link_receive(get_received_char());
}

void epson_hx20dc_device::tra_callback()
{
	m_txd = transmit_register_get_data_bit();
	m_slot->rx_w(m_txd && m_rxc);
}

void epson_hx20dc_device::tra_complete()
{
	if (m_txpos < m_txlen)
	{
		transmit_register_setup(m_txbuf[m_txpos++]);

		if (m_txpos == m_txlen)
		{
			m_txpos = 0;
			m_txlen = 0;
		}
	}
}

void epson_hx20dc_device::tx_w(int state)
{
	device_serial_interface::rx_w(state);
	m_sio_output->tx_w(state);
}

void epson_hx20dc_device::pout_w(int state)
{
	m_sio_output->pout_w(state);
}

void epson_hx20dc_device::rxc_w(int state)
{
	m_rxc = state;
	m_slot->rx_w(m_txd && m_rxc);
}

void epson_hx20dc_device::pinc_w(int state)
{
	m_slot->pin_w(state);
}
