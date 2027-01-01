// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Olivetti Programma 101 (1965)

    The Programma 101 was a desktop programmable calculator, produced in Italy by Olivetti in 1965.
    While it is still debatable if it can be marked as the "first desktop personal computer", since it
    might fail to meet all the requirements to be considered a computer, it still represented a huge
    leap forward for desktop computing, with its unique combination of a magnificent design (by Mario
    Bellini) with a series of hardware innovations (by Pier Giorgio Perotto and his team) that allowed
    mass production at affordable costs.

    Built with discrete RTL logic, having no CPU and no ROM, the machine stored programs and data in a
    magnetostrictive delay line, and was able to record programs on magnetic cards and read them back.

    In MAME, the sequencer and the delay line memory are emulated by the OLIVETTI_P101 device, while
    this driver provides the keyboard, the mode buttons / decimal wheel, the lamps, the printer and
    the support for the magnetic cards (through text dump).

    Keyboard: the device samples the microswitch lines of Appendix A of the functional description at
    every revolution. A key with a code closes the lines of its code, digits 00-09, addresses 31-38
    (C R D A B F E /), instructions 20-2F (S, down, up, exchange, +, -, x, :, print, clear, (unused),
    root, V, W, Y, Z), plus the strobe AK; decimal point (AV) and minus (AM) have no strobe, clear
    closes AN with the strobe, the general reset AG (its first cycle).

    Magnetic card: one track of 120 characters (G, I, F, E, D in loading order). Card images (.p101)
    are text files in the format of Claudio Larini's P101Emul: one instruction per line in programming
    sheet notation, with the CP437 symbols of the operations, then a line starting with '#' and the
    constants of d, D, e, E, f and F. The short card (Print Program button pressed) uses the first 48
    characters for E and D. Loading a card image inserts the card: it passes under the head as soon as
    the machine waits for the operator, and is read into the program registers, or recorded from them
    (rewriting the image file) with the Record Program button pressed.

    The default layout follows the arrangement of the real keyboard:
    addresses F, E, D, C, B and the split key on the left with M up and Clear, the digits, the tall
    S key, the operation block with A and R, and the program start keys V, W, Y, Z below it; the
    mode buttons are labelled "Reg. Progr." e "Stampa Progr." as on the machine. The small key on the
    left of the keyboard is taken as the general reset. The decimal wheel, on the right of the
    keyboard, is in the machine configuration.

    The printed paper is shown on screen, in addition to the printout file: 28 columns, the last 24
    lines, with a 5x7 font for the printer symbols.

    TODO:
    - improve layout (adding decimal wheel and power key?) and paper handling (right timing and
      column positions of the real printing drum?)
    - test more programs and validate results vs. P101Emul or other implementations

***************************************************************************/

#include "emu.h"

#include "cpu/p101/p101.h"
#include "imagedev/printer.h"
#include "softlist_dev.h"

#include "emupal.h"
#include "screen.h"

#include <algorithm>

#include "p101.lh"


namespace {

// ======================> p101_card_image_device

class p101_card_image_device : public device_t, public device_image_interface
{
public:
	static constexpr u32 SIZE = 120;

	p101_card_image_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto insert_cb() { return m_insert_cb.bind(); }

	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);

	// device_image_interface implementation
	virtual std::pair<std::error_condition, std::string> call_load() override;
	virtual std::pair<std::error_condition, std::string> call_create(int format_type, util::option_resolution *format_options) override;

	virtual bool is_readable()  const noexcept override { return true; }
	virtual bool is_writeable() const noexcept override { return true; }
	virtual bool is_creatable() const noexcept override { return true; }
	virtual bool is_reset_on_load() const noexcept override { return false; }
	virtual const char *file_extensions() const noexcept override { return "p101"; }
	virtual const char *image_type_name() const noexcept override { return "card"; }
	virtual const char *image_brief_type_name() const noexcept override { return "card"; }
	virtual const char *image_interface() const noexcept override { return "p101_card"; }
	virtual const software_list_loader &get_software_list_loader() const override { return image_software_list_loader::instance(); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	std::error_condition parse(const std::vector<u8> &text, std::string &message);
	static bool encode_number(std::string_view text, u8 *chars, u32 &length, std::string &message);
	std::error_condition save();

	devcb_write_line m_insert_cb;   // the card is inserted in the machine
	u8 m_data[SIZE];
};

} // anonymous namespace

DEFINE_DEVICE_TYPE(P101_CARD, p101_card_image_device, "olivetti_p101_card", "Olivetti Programma 101 magnetic card")


namespace {

p101_card_image_device::p101_card_image_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, P101_CARD, tag, owner, clock)
	, device_image_interface(mconfig, *this)
	, m_insert_cb(*this)
{
}

void p101_card_image_device::device_start()
{
	std::fill(std::begin(m_data), std::end(m_data), 0);
	save_item(NAME(m_data));
}

u8 p101_card_image_device::read(offs_t offset)
{
	return (offset < SIZE) ? m_data[offset] : 0;
}

// recording rewrites the image file
void p101_card_image_device::write(offs_t offset, u8 data)
{
	if (offset >= SIZE)
		return;

	m_data[offset] = data;
	if (is_loaded() && !is_readonly())
		save();
}

std::pair<std::error_condition, std::string> p101_card_image_device::call_load()
{
	std::fill(std::begin(m_data), std::end(m_data), 0);
	if (length() > 0x4000)
		return std::make_pair(image_error::INVALIDLENGTH, "Unsupported card image size");

	std::vector<u8> text(length());
	fread(text.data(), text.size());
	std::string message;
	std::error_condition const err = parse(text, message);
	if (err)
		return std::make_pair(err, message);

	m_insert_cb(1);
	return std::make_pair(std::error_condition(), std::string());
}

std::pair<std::error_condition, std::string> p101_card_image_device::call_create(int format_type, util::option_resolution *format_options)
{
	// a blank card
	std::fill(std::begin(m_data), std::end(m_data), 0);
	std::error_condition const err = save();
	if (err)
		return std::make_pair(err, "Cannot write the card image");

	m_insert_cb(1);
	return std::make_pair(std::error_condition(), std::string());
}

// register letters by TA-TC code (M has none) and operation symbols by opcode, in CP437
constexpr char CARD_REGS[8] = { 0, 'C', 'R', 'D', 'A', 'B', 'F', 'E' };
constexpr u8 CARD_OPS[16] = { 'S', 0x19, 0x18, 0x17, '+', '-', 'x', 0xf6, 0x04, '*', '?', 0xfb, 'V', 'W', 'Y', 'Z' };

// card positions of the constants of d, D, e, E, f and F
constexpr u32 CARD_CONSTANTS[6] = { 4 * 24 + 12, 4 * 24, 3 * 24 + 12, 3 * 24, 2 * 24 + 12, 2 * 24 };

// the program up to its last character, then no constants: data in D, E and F is written as the
// instructions of its characters, which read back to the same characters
std::error_condition p101_card_image_device::save()
{
	u32 count = SIZE;
	while (count && !m_data[count - 1])
		count--;

	std::string text;
	for (u32 i = 0; i < count; i++)
	{
		u8 const code = m_data[i];
		if (CARD_REGS[code & 7])
			text += CARD_REGS[code & 7];
		if (BIT(code, 3))
			text += '/';
		text += char(CARD_OPS[code >> 4]);
		text += "\r\n";
	}
	text += "#0\r\n";
	for (u32 i = 0; i < std::size(CARD_CONSTANTS); i++)
		text += "0\r\n";

	if (fseek(0, SEEK_SET))
		return image_error::UNSPECIFIED;
	if (fwrite(text.data(), text.size()) != text.size())
		return image_error::UNSPECIFIED;
	return image_core_file().truncate(text.size());
}

// a constant goes in its half register only where the program left it free (unused, or S
// placeholders for instruction-data storage)
std::error_condition p101_card_image_device::parse(const std::vector<u8> &text, std::string &message)
{
	std::vector<std::string> lines(1);
	for (u8 const ch : text)
	{
		if ((ch == '\r') || (ch == '\n'))
		{
			if (!lines.back().empty())
				lines.emplace_back();
		}
		else if ((ch != ' ') && (ch != '\t'))
		{
			lines.back() += char(ch);
		}
	}

	u32 count = 0;
	u32 line = 0;
	for ( ; (line < lines.size()) && !lines[line].empty() && (lines[line][0] != '#'); line++)
	{
		std::string const &ins = lines[line];
		u32 pos = 0;
		u8 code = 0;
		for (u8 r = 1; r < std::size(CARD_REGS); r++)
		{
			if (ins[0] == CARD_REGS[r])
			{
				code = r;
				pos = 1;
				break;
			}
		}
		if ((pos < ins.size()) && (ins[pos] == '/'))
		{
			code |= 0x8;
			pos++;
		}

		bool found = false;
		if (pos == (ins.size() - 1))
		{
			for (u8 op = 0; op < std::size(CARD_OPS); op++)
			{
				if (u8(ins[pos]) == CARD_OPS[op])
				{
					code |= op << 4;
					found = true;
					break;
				}
			}
		}
		if (!found)
		{
			message = util::string_format("Unknown instruction '%s' at step %u", ins, count + 1);
			return image_error::INVALIDIMAGE;
		}
		if (count >= SIZE)
		{
			message = "More than 120 instructions";
			return image_error::INVALIDIMAGE;
		}
		m_data[count++] = code;
	}

	if ((line < lines.size()) && !lines[line].empty())
	{
		line++;
		for (u32 i = 0; (i < std::size(CARD_CONSTANTS)) && (line < lines.size()) && !lines[line].empty(); i++, line++)
		{
			u8 chars[12];
			u32 length = 0;
			if (!encode_number(lines[line], chars, length, message))
				return image_error::INVALIDIMAGE;
			u8 *const dest = &m_data[CARD_CONSTANTS[i]];
			if (std::all_of(dest, dest + length, [] (u8 c) { return c == 0; }))
				std::copy_n(chars, length, dest);
		}
	}
	return std::error_condition();
}

// a constant in a half register: least significant digit first, TB valid digit, TC negative, TD units
bool p101_card_image_device::encode_number(std::string_view text, u8 *chars, u32 &length, std::string &message)
{
	length = 0;
	bool negative = false;
	if (!text.empty() && (text[0] == '-'))
	{
		negative = true;
		text.remove_prefix(1);
	}

	std::string integer, fraction;
	bool point = false;
	for (char const ch : text)
	{
		if ((ch == '.') || (ch == ','))
			point = true;
		else if ((ch >= '0') && (ch <= '9'))
			(point ? fraction : integer) += ch;
		else
		{
			message = util::string_format("Invalid constant '%s'", std::string(text));
			return false;
		}
	}
	while ((integer.size() > 1) && (integer[0] == '0'))
		integer.erase(0, 1);
	if (integer.empty())
		integer = "0";

	std::string const digits = integer + fraction;
	if (digits.find_first_not_of('0') == std::string::npos)
		return true;
	if (digits.size() > 11)
	{
		message = util::string_format("Constant '%s' too long for a half register", std::string(text));
		return false;
	}

	u32 const decimals = fraction.size();
	for (u32 i = 0; i < digits.size(); i++)
	{
		u8 c = ((digits[digits.size() - 1 - i] - '0') << 4) | 0x02;
		if (negative)
			c |= 0x04;
		if (i == decimals)
			c |= 0x08;
		chars[i] = c;
	}
	length = digits.size();
	return true;
}


// ======================> p101_state

class p101_state : public driver_device
{
public:
	p101_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_printer(*this, "printer")
		, m_card(*this, "card")
		, m_screen(*this, "screen")
		, m_digits(*this, "DIGITS")
		, m_special(*this, "SPECIAL")
		, m_addresses(*this, "ADDRESS")
		, m_instructions(*this, "INSTRUCTIONS")
		, m_modes(*this, "MODES")
		, m_decimals(*this, "DECIMALS")
		, m_green(*this, "green_led")
		, m_red(*this, "red_led")
		, m_locked(*this, "keyboard_locked")
	{ }

	void p101(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	static constexpr u32 PAPER_COLUMNS = 28;
	static constexpr u32 PAPER_LINES = 24;
	static constexpr u32 GLYPH_WIDTH = 6;
	static constexpr u32 GLYPH_HEIGHT = 9;
	static constexpr u32 PAPER_MARGIN = 4;

	u16 keyboard_r();
	void print_w(u8 data);
	void paper_char(char32_t ch);
	void paper_palette(palette_device &palette) const ATTR_COLD;
	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	required_device<olivetti_p101_device> m_maincpu;
	required_device<printer_image_device> m_printer;
	required_device<p101_card_image_device> m_card;
	required_device<screen_device> m_screen;
	required_ioport m_digits;
	required_ioport m_special;
	required_ioport m_addresses;
	required_ioport m_instructions;
	required_ioport m_modes;
	required_ioport m_decimals;
	output_finder<> m_green;
	output_finder<> m_red;
	output_finder<> m_locked;

	u8 m_paper[PAPER_LINES][PAPER_COLUMNS];  // glyph indices, 0 = blank
	u8 m_paper_line;                         // line being printed (bottom of the screen)
	u8 m_paper_column;
	u32 m_utf8_char;                         // UTF-8 decoding of the printer output
	u8 m_utf8_left;
};


/***************************************************************************
    Paper
***************************************************************************/

// 5x7 font for the printed symbols, bit 4 is the leftmost pixel
struct p101_glyph
{
	char32_t ch;
	u8 rows[7];
};

const p101_glyph PAPER_FONT[] =
{
	{ U' ', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
	{ U'0', { 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e } },
	{ U'1', { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e } },
	{ U'2', { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f } },
	{ U'3', { 0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e } },
	{ U'4', { 0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02 } },
	{ U'5', { 0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e } },
	{ U'6', { 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e } },
	{ U'7', { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
	{ U'8', { 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e } },
	{ U'9', { 0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c } },
	{ U',', { 0x00, 0x00, 0x00, 0x00, 0x0c, 0x04, 0x08 } },
	{ U'-', { 0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00 } },
	{ U'+', { 0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00 } },
	{ U':', { 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x00 } },
	{ U'*', { 0x00, 0x15, 0x0e, 0x1f, 0x0e, 0x15, 0x00 } },
	{ U'/', { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 } },
	{ U'A', { 0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 } },
	{ U'B', { 0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e } },
	{ U'C', { 0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e } },
	{ U'D', { 0x1c, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1c } },
	{ U'E', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f } },
	{ U'F', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10 } },
	{ U'R', { 0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11 } },
	{ U'S', { 0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e } },
	{ U'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04 } },
	{ U'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0a } },
	{ U'Y', { 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04 } },
	{ U'Z', { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f } },
	{ U'a', { 0x00, 0x00, 0x0e, 0x01, 0x0f, 0x11, 0x0f } },
	{ U'b', { 0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1e } },
	{ U'c', { 0x00, 0x00, 0x0e, 0x10, 0x10, 0x11, 0x0e } },
	{ U'd', { 0x01, 0x01, 0x0d, 0x13, 0x11, 0x11, 0x0f } },
	{ U'e', { 0x00, 0x00, 0x0e, 0x11, 0x1f, 0x10, 0x0e } },
	{ U'f', { 0x06, 0x09, 0x08, 0x1c, 0x08, 0x08, 0x08 } },
	{ U'r', { 0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10 } },
	{ U'\u2193', { 0x04, 0x04, 0x04, 0x04, 0x15, 0x0e, 0x04 } }, // ↓
	{ U'\u2191', { 0x04, 0x0e, 0x15, 0x04, 0x04, 0x04, 0x04 } }, // ↑
	{ U'\u2195', { 0x04, 0x0e, 0x15, 0x04, 0x15, 0x0e, 0x04 } }, // ↕
	{ U'\u00d7', { 0x00, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x00 } }, // ×
	{ U'\u25ca', { 0x04, 0x0a, 0x0a, 0x11, 0x0a, 0x0a, 0x04 } }, // ◊
	{ U'\u221a', { 0x07, 0x04, 0x04, 0x04, 0x14, 0x0c, 0x04 } }  // √
};

void p101_state::machine_start()
{
	std::fill_n(&m_paper[0][0], PAPER_LINES * PAPER_COLUMNS, 0);
	m_paper_line = 0;
	m_paper_column = 0;
	m_utf8_char = 0;
	m_utf8_left = 0;

	save_item(NAME(m_paper));
	save_item(NAME(m_paper_line));
	save_item(NAME(m_paper_column));
	save_item(NAME(m_utf8_char));
	save_item(NAME(m_utf8_left));
}

// printer output: to the printout file, and to the paper on screen
void p101_state::print_w(u8 data)
{
	m_printer->output(data);

	if (m_utf8_left && ((data & 0xc0) == 0x80))
	{
		m_utf8_char = (m_utf8_char << 6) | (data & 0x3f);
		if (!--m_utf8_left)
			paper_char(m_utf8_char);
	}
	else if ((data & 0xe0) == 0xc0)
	{
		m_utf8_char = data & 0x1f;
		m_utf8_left = 1;
	}
	else if ((data & 0xf0) == 0xe0)
	{
		m_utf8_char = data & 0x0f;
		m_utf8_left = 2;
	}
	else
	{
		m_utf8_left = 0;
		paper_char(data);
	}
}

void p101_state::paper_char(char32_t ch)
{
	if (ch == U'\n')
	{
		// line feed: the paper moves up by one line
		m_paper_line = (m_paper_line + 1) % PAPER_LINES;
		std::fill_n(&m_paper[m_paper_line][0], PAPER_COLUMNS, 0);
		m_paper_column = 0;
		return;
	}

	if (m_paper_column >= PAPER_COLUMNS)
		return;

	u8 glyph = 0;
	for (u32 i = 0; i < std::size(PAPER_FONT); i++)
		if (PAPER_FONT[i].ch == ch)
			glyph = i;
	m_paper[m_paper_line][m_paper_column++] = glyph;
}

void p101_state::paper_palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(0xf4, 0xf1, 0xe4)); // paper
	palette.set_pen_color(1, rgb_t(0x2a, 0x2a, 0x3a)); // ink
}

// the last lines printed, the line being printed at the bottom
u32 p101_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	for (u32 row = 0; row < PAPER_LINES; row++)
	{
		u8 const line = (m_paper_line + 1 + row) % PAPER_LINES;
		for (u32 col = 0; col < PAPER_COLUMNS; col++)
		{
			p101_glyph const &glyph = PAPER_FONT[m_paper[line][col]];
			int const x0 = PAPER_MARGIN + col * GLYPH_WIDTH;
			int const y0 = PAPER_MARGIN + row * GLYPH_HEIGHT;
			for (int y = 0; y < 7; y++)
				for (int x = 0; x < 5; x++)
					if (BIT(glyph.rows[y], 4 - x) && cliprect.contains(x0 + x, y0 + y))
						bitmap.pix(y0 + y, x0 + x) = 1;
		}
	}
	return 0;
}


/***************************************************************************
    Inputs
***************************************************************************/

// keyboard microswitch lines of the keys pressed (Appendix A of the functional description): the keys
// with a code close their code lines plus the strobe AK, the others their own lines
u16 p101_state::keyboard_r()
{
	static constexpr u8 DIGIT_CODES[10] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09 };
	static constexpr u8 ADDRESS_CODES[8] = { 0x34, 0x32, 0x35, 0x31, 0x33, 0x37, 0x36, 0x38 }; // A R B C D E F /
	static constexpr u8 INSTRUCTION_CODES[15] = {
		0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f
	};
	static constexpr u16 SPECIAL_LINES[4] = {
		olivetti_p101_device::KEY_AB | olivetti_p101_device::KEY_AD | olivetti_p101_device::KEY_AV,                                 // decimal point
		olivetti_p101_device::KEY_AA | olivetti_p101_device::KEY_AB | olivetti_p101_device::KEY_AD | olivetti_p101_device::KEY_AM,  // minus
		olivetti_p101_device::KEY_AC | olivetti_p101_device::KEY_AD | olivetti_p101_device::KEY_AK | olivetti_p101_device::KEY_AN,  // clear
		olivetti_p101_device::KEY_AG
	};                                                                                              // general reset

	u16 lines = 0;
	u32 const digits = m_digits->read();
	for (u32 i = 0; i < std::size(DIGIT_CODES); i++)
		if (BIT(digits, i))
			lines |= DIGIT_CODES[i] | olivetti_p101_device::KEY_AK;
	u32 const addresses = m_addresses->read();
	for (u32 i = 0; i < std::size(ADDRESS_CODES); i++)
		if (BIT(addresses, i))
			lines |= ADDRESS_CODES[i] | olivetti_p101_device::KEY_AK;
	u32 const instructions = m_instructions->read();
	for (u32 i = 0; i < std::size(INSTRUCTION_CODES); i++)
		if (BIT(instructions, i))
			lines |= INSTRUCTION_CODES[i] | olivetti_p101_device::KEY_AK;
	u32 const special = m_special->read();
	for (u32 i = 0; i < std::size(SPECIAL_LINES); i++)
		if (BIT(special, i))
			lines |= SPECIAL_LINES[i];
	return lines;
}

static INPUT_PORTS_START( p101 )
	PORT_START("DIGITS")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_0) PORT_CHAR('0')
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_1) PORT_CHAR('1')
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_2) PORT_CHAR('2')
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_3) PORT_CHAR('3')
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_4) PORT_CHAR('4')
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_5) PORT_CHAR('5')
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_6) PORT_CHAR('6')
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_7) PORT_CHAR('7')
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_8) PORT_CHAR('8')
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_9) PORT_CHAR('9')

	PORT_START("SPECIAL")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_COMMA) PORT_CHAR(',')
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Minus (negative number)") PORT_CODE(KEYCODE_MINUS)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Clear") PORT_CODE(KEYCODE_BACKSPACE)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Reset") PORT_CODE(KEYCODE_ESC)

	PORT_START("ADDRESS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_A) PORT_CHAR('A')
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_R) PORT_CHAR('R')
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_B) PORT_CHAR('B')
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_C) PORT_CHAR('C')
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_D) PORT_CHAR('D')
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_E) PORT_CHAR('E')
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F) PORT_CHAR('F')
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("/ (split)") PORT_CODE(KEYCODE_SLASH)

	PORT_START("INSTRUCTIONS")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_S) PORT_CHAR('S')
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"A\u2193 (register to A)") PORT_CODE(KEYCODE_DOWN) // ↓
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"M\u2191 (M to register)") PORT_CODE(KEYCODE_UP) // ↑
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"A\u2195 (exchange with A)") PORT_CODE(KEYCODE_X) // ↕
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_PLUS_PAD) PORT_CHAR('+')
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("- (subtract)") PORT_CODE(KEYCODE_MINUS_PAD)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"×") PORT_CODE(KEYCODE_ASTERISK)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_SLASH_PAD) PORT_CHAR(':')
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"\u25ca (print)") PORT_CODE(KEYCODE_P) // ◊
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("* (clear register)") PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME(u8"\u221a") PORT_CODE(KEYCODE_T) // √
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_V) PORT_CHAR('V')
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_W) PORT_CHAR('W')
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_Y) PORT_CHAR('Y')
	PORT_BIT(0x4000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_Z) PORT_CHAR('Z')

	PORT_START("MODES")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Reg. Pr. (record program)") PORT_CODE(KEYCODE_F1) PORT_TOGGLE
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Stampa Pr. (print program)") PORT_CODE(KEYCODE_F2) PORT_TOGGLE

	PORT_START("DECIMALS")
	PORT_CONFNAME(0x0f, 0x02, "Decimal wheel")
	PORT_CONFSETTING(0x00, "0")
	PORT_CONFSETTING(0x01, "1")
	PORT_CONFSETTING(0x02, "2")
	PORT_CONFSETTING(0x03, "3")
	PORT_CONFSETTING(0x04, "4")
	PORT_CONFSETTING(0x05, "5")
	PORT_CONFSETTING(0x06, "6")
	PORT_CONFSETTING(0x07, "7")
	PORT_CONFSETTING(0x08, "8")
	PORT_CONFSETTING(0x09, "9")
	PORT_CONFSETTING(0x0a, "10")
	PORT_CONFSETTING(0x0b, "11")
	PORT_CONFSETTING(0x0c, "12")
	PORT_CONFSETTING(0x0d, "13")
	PORT_CONFSETTING(0x0e, "14")
	PORT_CONFSETTING(0x0f, "15")
INPUT_PORTS_END


/***************************************************************************
    Machine configuration
***************************************************************************/

void p101_state::p101(machine_config &config)
{
	OLIVETTI_P101(config, m_maincpu, olivetti_p101_device::SLOT_CLOCK);
	m_maincpu->keyboard_cb().set(FUNC(p101_state::keyboard_r));
	m_maincpu->print_cb().set(FUNC(p101_state::print_w));
	m_maincpu->modes_cb().set_ioport(m_modes);
	m_maincpu->decimals_cb().set_ioport(m_decimals);
	m_maincpu->green_lamp_cb().set([this] (int state) { m_green = state; });
	m_maincpu->red_lamp_cb().set([this] (int state) { m_red = state; });
	m_maincpu->keyboard_lock_cb().set([this] (int state) { m_locked = state; });
	m_maincpu->card_read_cb().set(m_card, FUNC(p101_card_image_device::read));
	m_maincpu->card_write_cb().set(m_card, FUNC(p101_card_image_device::write));

	PRINTER(config, m_printer, 0);

	// the printed paper, as a screen
	SCREEN(config, m_screen);
	m_screen->set_refresh_hz(50);
	m_screen->set_vblank_time(ATTOSECONDS_IN_USEC(0));
	m_screen->set_size(PAPER_COLUMNS * GLYPH_WIDTH + 2 * PAPER_MARGIN, PAPER_LINES * GLYPH_HEIGHT + 2 * PAPER_MARGIN);
	m_screen->set_visarea_full();
	m_screen->set_screen_update(FUNC(p101_state::screen_update));
	m_screen->set_palette("palette");

	PALETTE(config, "palette", FUNC(p101_state::paper_palette), 2);

	P101_CARD(config, m_card, 0);
	m_card->insert_cb().set([this] (int state) { m_maincpu->card_insert(); });

	SOFTWARE_LIST(config, "card_list").set_original("p101_card");

	config.set_default_layout(layout_p101);
}


ROM_START( p101 )
ROM_END

} // anonymous namespace


//    YEAR  NAME  PARENT  COMPAT  MACHINE  INPUT  CLASS       INIT        COMPANY     FULLNAME          FLAGS
SYST( 1965, p101, 0,      0,      p101,    p101,  p101_state, empty_init, "Olivetti", "Programma 101",  MACHINE_NOT_WORKING | MACHINE_NO_SOUND_HW )
