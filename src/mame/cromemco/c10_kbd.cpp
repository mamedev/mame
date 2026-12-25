// license:BSD-3-Clause
// copyright-holders:friol
/***************************************************************************

    Cromemco CKBA serial keyboard (HLE)

    Detached keyboard of the C-10, described in chapter 9 and appendix F of
    the C-10 Technical Reference Manual (023-4058). It transmits at 1200
    baud and receives at 125 baud, 8 data bits and one stop bit.

    The commands are the same for the host and for the local functions:

    80  beep
    81  change auto repeat rate                 (Control-Shift-D)
    82  toggle key click                        (Control-Shift-C)
    83  reset keyboard                          (Control-Shift-Esc)
    84  toggle numeric keypad                   (Control-Shift-N)
    85  send version/serial number string

    A later model, the CKBC, has a separate keypad and function keys.

    Hardware (schematic on page 96 of the C-5 Technical Reference Manual,
    023-4078): 8048 with a 4.608 MHz crystal, buzzer driven by P25, serial
    output on P27, serial input (labelled ALARM) on P26.

    TODO:
    - no dump of the 8048 internal ROM: the version number and the durations
      of the short beep and of the key click are guesses. The pitch and the
      length of the normal beep were measured on a recording of a real machine

***************************************************************************/

#include "emu.h"
#include "c10_kbd.h"

#include "machine/keyboard.ipp"

#include "sound/flt_biquad.h"

#include "speaker.h"


DEFINE_DEVICE_TYPE(CROMEMCO_CKBA, cromemco_ckba_device, "cromemco_ckba", "Cromemco CKBA Keyboard")


namespace {

enum : u8
{
	MOD_SHIFT      = 0x01,
	MOD_CTRL       = 0x02,
	MOD_ALPHA_LOCK = 0x04
};

// unshifted, shift, control, control-shift (table 9-1 of the technical manual)
u8 const KEYS[4][16][4] =
{
	{
		{ 0x31, 0x21, 0xf0, 0xf1 }, { 0x32, 0x22, 0xf2, 0xf3 }, { 0x33, 0x23, 0xf4, 0xf5 }, { 0x34, 0x24, 0xf6, 0xf7 },
		{ 0x35, 0x25, 0xf8, 0xf9 }, { 0x36, 0x26, 0xfa, 0xfb }, { 0x37, 0x27, 0xfc, 0xfd }, { 0x38, 0x28, 0xe3, 0xe1 },
		{ 0x39, 0x29, 0xe2, 0xe0 }, { 0x30, 0x5f, 0x1f, 0xe8 }, { 0x40, 0x60, 0x00, 0xfe }, { 0x5b, 0x7b, 0xff, 0xef },
		{ 0x5d, 0x7d, 0x1d, 0xee }, { 0x5e, 0x7e, 0x1e, 0xed }, { 0x5c, 0x7c, 0x1c, 0xec }, { 0, 0, 0, 0 }
	},
	{
		{ 0x9b, 0x9b, 0xc3, 0x83 }, { 0x71, 0x51, 0x11, 0xdd }, { 0x77, 0x57, 0x17, 0xdc }, { 0x65, 0x45, 0x05, 0xdb },
		{ 0x72, 0x52, 0x12, 0xda }, { 0x74, 0x54, 0x14, 0xd9 }, { 0x79, 0x59, 0x19, 0xe8 }, { 0x75, 0x55, 0x15, 0xe7 },
		{ 0x69, 0x49, 0x09, 0xe6 }, { 0x6f, 0x4f, 0x0f, 0xdf }, { 0x70, 0x50, 0x10, 0xea }, { 0x2d, 0x3d, 0xc2, 0xeb },
		{ 0x8d, 0x8d, 0x8d, 0x8d }, { 0x89, 0x89, 0xe9, 0xe9 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }
	},
	{
		{ 0x61, 0x41, 0x01, 0xd8 }, { 0x73, 0x53, 0x13, 0xd7 }, { 0x64, 0x44, 0x04, 0x81 }, { 0x66, 0x46, 0x06, 0xd6 },
		{ 0x67, 0x47, 0x07, 0xd5 }, { 0x68, 0x48, 0x08, 0x99 }, { 0x6a, 0x4a, 0x0a, 0xd4 }, { 0x6b, 0x4b, 0x0b, 0xd3 },
		{ 0x6c, 0x4c, 0x0c, 0xd2 }, { 0x3b, 0x2b, 0xc1, 0xd1 }, { 0x3a, 0x2a, 0xc0, 0xd0 }, { 0x8b, 0x8b, 0x8b, 0xcf },
		{ 0x8a, 0x8a, 0x8a, 0xce }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }
	},
	{
		{ 0x7a, 0x5a, 0x1a, 0xcd }, { 0x78, 0x58, 0x18, 0xcc }, { 0x63, 0x43, 0x03, 0x82 }, { 0x76, 0x56, 0x16, 0xcb },
		{ 0x62, 0x42, 0x02, 0xca }, { 0x6e, 0x4e, 0x0e, 0x84 }, { 0x6d, 0x4d, 0x0d, 0xc9 }, { 0x2c, 0x3c, 0xbf, 0xc8 },
		{ 0x2e, 0x3e, 0xbe, 0xc7 }, { 0x2f, 0x3f, 0xbd, 0xc6 }, { 0x88, 0x88, 0x88, 0xc5 }, { 0x8c, 0x8c, 0x8c, 0xc4 },
		{ 0x20, 0x20, 0x20, 0x20 }, { 0x7f, 0x7f, 0xde, 0xde }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }
	}
};

constexpr int NO_CODE = -1;

// unshifted code and replacement of the keys changed by the numeric keypad function
struct numeric_key { u8 code; int numeric; };
numeric_key const NUMERIC_KEYS[] =
{
	{ 'u', '4' }, { 'i', '5' }, { 'o', '6' },
	{ 'j', '1' }, { 'k', '2' }, { 'l', '3' },
	{ 'm', '0' }, { ' ', '0' }, { ';', '+' }, { ':', '*' },
	{ '6', NO_CODE }, { '0', NO_CODE }, { '@', NO_CODE }, { '[', NO_CODE }, { ']', NO_CODE },
	{ 'y', NO_CODE }, { 'p', NO_CODE }, { 'h', NO_CODE }, { 'n', NO_CODE }
};

// delay in milliseconds, characters per second
struct repeat_rate { u16 delay, rate; };
repeat_rate const REPEAT_RATES[] = { { 300, 50 }, { 400, 33 }, { 500, 20 }, { 600, 17 }, { 700, 14 } };

constexpr u8 DEFAULT_RATE = 1;


INPUT_PORTS_START( cromemco_ckba )
	PORT_START("MOD")
	PORT_BIT( MOD_SHIFT,      IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Shift")      PORT_CODE(KEYCODE_LSHIFT) PORT_CODE(KEYCODE_RSHIFT) PORT_CHAR(UCHAR_SHIFT_1)
	PORT_BIT( MOD_CTRL,       IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Control")    PORT_CODE(KEYCODE_LCONTROL) PORT_CHAR(UCHAR_SHIFT_2)
	PORT_BIT( MOD_ALPHA_LOCK, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Alpha Lock") PORT_CODE(KEYCODE_CAPSLOCK) PORT_TOGGLE PORT_CHAR(UCHAR_MAMEKEY(CAPSLOCK))

	PORT_START("ROW0")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_1)          PORT_CHAR('1') PORT_CHAR('!')
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_2)          PORT_CHAR('2') PORT_CHAR('"')
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_3)          PORT_CHAR('3') PORT_CHAR('#')
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_4)          PORT_CHAR('4') PORT_CHAR('$')
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_5)          PORT_CHAR('5') PORT_CHAR('%')
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_6)          PORT_CHAR('6') PORT_CHAR('&')
	PORT_BIT( 0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_7)          PORT_CHAR('7') PORT_CHAR('\'')
	PORT_BIT( 0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_8)          PORT_CHAR('8') PORT_CHAR('(')
	PORT_BIT( 0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_9)          PORT_CHAR('9') PORT_CHAR(')')
	PORT_BIT( 0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_0)          PORT_CHAR('0') PORT_CHAR('_') PORT_CHAR(0x1f)
	PORT_BIT( 0x0400, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_TILDE)      PORT_CHAR('@') PORT_CHAR('`') PORT_CHAR(0x00)
	PORT_BIT( 0x0800, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_OPENBRACE)  PORT_CHAR('[') PORT_CHAR('{')
	PORT_BIT( 0x1000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_CLOSEBRACE) PORT_CHAR(']') PORT_CHAR('}') PORT_CHAR(0x1d)
	PORT_BIT( 0x2000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_EQUALS)     PORT_CHAR('^') PORT_CHAR('~') PORT_CHAR(0x1e)
	PORT_BIT( 0x4000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_BACKSLASH)  PORT_CHAR('\\') PORT_CHAR('|') PORT_CHAR(0x1c)
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("ROW1")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_ESC)        PORT_NAME("Esc") PORT_CHAR(27)
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Q)          PORT_CHAR('q') PORT_CHAR('Q') PORT_CHAR(0x11)
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_W)          PORT_CHAR('w') PORT_CHAR('W') PORT_CHAR(0x17)
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_E)          PORT_CHAR('e') PORT_CHAR('E') PORT_CHAR(0x05)
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_R)          PORT_CHAR('r') PORT_CHAR('R') PORT_CHAR(0x12)
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_T)          PORT_CHAR('t') PORT_CHAR('T') PORT_CHAR(0x14)
	PORT_BIT( 0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Y)          PORT_CHAR('y') PORT_CHAR('Y') PORT_CHAR(0x19)
	PORT_BIT( 0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_U)          PORT_CHAR('u') PORT_CHAR('U') PORT_CHAR(0x15)
	PORT_BIT( 0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_I)          PORT_CHAR('i') PORT_CHAR('I') PORT_CHAR(0x09)
	PORT_BIT( 0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_O)          PORT_CHAR('o') PORT_CHAR('O') PORT_CHAR(0x0f)
	PORT_BIT( 0x0400, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_P)          PORT_CHAR('p') PORT_CHAR('P') PORT_CHAR(0x10)
	PORT_BIT( 0x0800, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_MINUS)      PORT_CHAR('-') PORT_CHAR('=')
	PORT_BIT( 0x1000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_ENTER)      PORT_NAME("Return") PORT_CHAR(13)
	PORT_BIT( 0x2000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_TAB)        PORT_NAME("Tab") PORT_CHAR(9)
	PORT_BIT( 0xc000, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("ROW2")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_A)          PORT_CHAR('a') PORT_CHAR('A') PORT_CHAR(0x01)
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_S)          PORT_CHAR('s') PORT_CHAR('S') PORT_CHAR(0x13)
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_D)          PORT_CHAR('d') PORT_CHAR('D') PORT_CHAR(0x04)
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F)          PORT_CHAR('f') PORT_CHAR('F') PORT_CHAR(0x06)
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_G)          PORT_CHAR('g') PORT_CHAR('G') PORT_CHAR(0x07)
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_H)          PORT_CHAR('h') PORT_CHAR('H') PORT_CHAR(0x08)
	PORT_BIT( 0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_J)          PORT_CHAR('j') PORT_CHAR('J') PORT_CHAR(0x0a)
	PORT_BIT( 0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_K)          PORT_CHAR('k') PORT_CHAR('K') PORT_CHAR(0x0b)
	PORT_BIT( 0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_L)          PORT_CHAR('l') PORT_CHAR('L') PORT_CHAR(0x0c)
	PORT_BIT( 0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COLON)      PORT_CHAR(';') PORT_CHAR('+')
	PORT_BIT( 0x0400, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_QUOTE)      PORT_CHAR(':') PORT_CHAR('*')
	PORT_BIT( 0x0800, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_UP)         PORT_NAME(u8"\u2191") PORT_CHAR(UCHAR_MAMEKEY(UP))
	PORT_BIT( 0x1000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_DOWN)       PORT_NAME(u8"\u2193") PORT_CHAR(UCHAR_MAMEKEY(DOWN))
	PORT_BIT( 0xe000, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("ROW3")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Z)          PORT_CHAR('z') PORT_CHAR('Z') PORT_CHAR(0x1a)
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_X)          PORT_CHAR('x') PORT_CHAR('X') PORT_CHAR(0x18)
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_C)          PORT_CHAR('c') PORT_CHAR('C') PORT_CHAR(0x03)
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_V)          PORT_CHAR('v') PORT_CHAR('V') PORT_CHAR(0x16)
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_B)          PORT_CHAR('b') PORT_CHAR('B') PORT_CHAR(0x02)
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_N)          PORT_CHAR('n') PORT_CHAR('N') PORT_CHAR(0x0e)
	PORT_BIT( 0x0040, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_M)          PORT_CHAR('m') PORT_CHAR('M') PORT_CHAR(0x0d)
	PORT_BIT( 0x0080, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COMMA)      PORT_CHAR(',') PORT_CHAR('<')
	PORT_BIT( 0x0100, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_STOP)       PORT_CHAR('.') PORT_CHAR('>')
	PORT_BIT( 0x0200, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_SLASH)      PORT_CHAR('/') PORT_CHAR('?')
	PORT_BIT( 0x0400, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_LEFT)       PORT_NAME(u8"\u2190") PORT_CHAR(UCHAR_MAMEKEY(LEFT))
	PORT_BIT( 0x0800, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_RIGHT)      PORT_NAME(u8"\u2192") PORT_CHAR(UCHAR_MAMEKEY(RIGHT))
	PORT_BIT( 0x1000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_SPACE)      PORT_NAME("Space") PORT_CHAR(' ')
	PORT_BIT( 0x2000, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_BACKSPACE)  PORT_CODE(KEYCODE_DEL) PORT_NAME("Delete") PORT_CHAR(8) PORT_CHAR(UCHAR_MAMEKEY(DEL))
	PORT_BIT( 0xc000, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

} // anonymous namespace


cromemco_ckba_device::cromemco_ckba_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, CROMEMCO_CKBA, tag, owner, clock)
	, device_buffered_serial_interface(mconfig, *this)
	, device_matrix_keyboard_interface(mconfig, *this, "ROW0", "ROW1", "ROW2", "ROW3")
	, m_txd_cb(*this)
	, m_beeper(*this, "beeper")
	, m_modifiers(*this, "MOD")
	, m_beep_timer(nullptr)
	, m_repeat_rate(DEFAULT_RATE)
	, m_click(false)
	, m_numeric(false)
{
}

ioport_constructor cromemco_ckba_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(cromemco_ckba);
}

void cromemco_ckba_device::device_add_mconfig(machine_config &config)
{
	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beeper, 2400).add_route(ALL_OUTPUTS, "filter", 0.25);
	FILTER_BIQUAD(config, "filter").setup(filter_biquad_device::biquad_type::LOWPASS, 2000, 0.707, 1.0).add_route(ALL_OUTPUTS, "mono", 1.0);
}

void cromemco_ckba_device::device_start()
{
	m_beep_timer = timer_alloc(FUNC(cromemco_ckba_device::beep_off), this);

	save_item(NAME(m_repeat_rate));
	save_item(NAME(m_click));
	save_item(NAME(m_numeric));

	set_data_frame(1, 8, PARITY_NONE, STOP_BITS_1);
	set_tra_rate(1200);
	set_rcv_rate(125);
}

void cromemco_ckba_device::device_reset()
{
	clear_fifo();
	receive_register_reset();
	transmit_register_reset();
	m_txd_cb(1);

	set_defaults();
	m_beeper->set_state(0);

	reset_key_state();
	typematic_stop();
	start_processing(attotime::from_msec(3)); // 12 ms for the whole matrix
}

void cromemco_ckba_device::set_defaults()
{
	m_repeat_rate = DEFAULT_RATE;
	m_click = false;
	m_numeric = false;
}

TIMER_CALLBACK_MEMBER(cromemco_ckba_device::beep_off)
{
	m_beeper->set_state(0);
}

void cromemco_ckba_device::beep(int msec)
{
	m_beeper->set_state(1);
	m_beep_timer->adjust(attotime::from_msec(msec));
}


//-------------------------------------------------
//  serial link
//-------------------------------------------------

void cromemco_ckba_device::tra_callback()
{
	m_txd_cb(transmit_register_get_data_bit());
}

void cromemco_ckba_device::received_byte(u8 byte)
{
	command(byte);
}

void cromemco_ckba_device::command(u8 code)
{
	switch (code)
	{
	case 0x80:
		beep(220);
		break;

	case 0x81:
		m_repeat_rate = (m_repeat_rate + 1) % std::size(REPEAT_RATES);
		if (m_repeat_rate == DEFAULT_RATE)
			beep(50);
		break;

	case 0x82:
		m_click = !m_click;
		break;

	case 0x83:
		set_defaults();
		break;

	case 0x84:
		m_numeric = !m_numeric;
		break;

	case 0x85:
		// STX, STX, version, revision, language, copyright message, EOT
		for (char const data : { '\x02', '\x02', '1', '0', 'U', 'S', 'A', '1', '\x7f', ' ', '8', '3', ' ', 'C', 'I', '\x04' })
			transmit_byte(data);
		break;

	default:
		logerror("unknown command %02x\n", code);
		break;
	}
}


//-------------------------------------------------
//  keys
//-------------------------------------------------

int cromemco_ckba_device::translate(u8 row, u8 column) const
{
	ioport_value const mod = m_modifiers->read();
	u8 const (&key)[4] = KEYS[row][column];

	if (mod & MOD_CTRL)
		return key[(mod & MOD_SHIFT) ? 3 : 2];

	// alpha lock turns the numeric keypad off
	if (m_numeric && !(mod & (MOD_SHIFT | MOD_ALPHA_LOCK)))
	{
		for (numeric_key const &n : NUMERIC_KEYS)
		{
			if (n.code == key[0])
				return n.numeric;
		}
	}

	// alpha lock only affects letters, shift reverses it
	bool shift = mod & MOD_SHIFT;
	if ((mod & MOD_ALPHA_LOCK) && key[0] >= 'a' && key[0] <= 'z')
		shift = !shift;

	return key[shift ? 1 : 0];
}

void cromemco_ckba_device::key_make(u8 row, u8 column)
{
	int const code = translate(row, column);

	if (code >= 0x80 && code <= 0x84)
	{
		command(code);
		return;
	}

	if (code == NO_CODE)
		return;

	transmit_byte(code);
	if (m_click)
		beep(5);

	repeat_rate const &repeat = REPEAT_RATES[m_repeat_rate];
	typematic_start(row, column, attotime::from_msec(repeat.delay), attotime::from_hz(repeat.rate));
}

void cromemco_ckba_device::key_repeat(u8 row, u8 column)
{
	int const code = translate(row, column);

	// drop repeats the serial link cannot keep up with
	if (fifo_empty() && code != NO_CODE && (code < 0x80 || code > 0x84))
		transmit_byte(code);
}

void cromemco_ckba_device::key_break(u8 row, u8 column)
{
	if (typematic_is(row, column))
		typematic_stop();
}
