// license:BSD-3-Clause
// copyright-holders:Miodrag Milanovic, friol
// thanks-to:FozzTexx
/***************************************************************************

    Smith Corona PWP System 14

    08/08/2021 Skeleton driver.

    The system is a video/disk module driving a monitor, with two input devices:
    a Smith Corona portable typewriter (keyboard and printer) on a two-wire serial
    link, and a separate 12-key keypad read through a shift register.

    The typewriter is simulated just enough to boot and type: it sends key codes
    (positions on the daisy wheel, which also index the character generator) and
    answers the power-on handshake. Printer output is discarded.

    This simulation lives in the driver only because MAME emulates none of the
    compatible typewriters. Once it does, the typewriter should become a separate
    device connected to the serial link, and the simulation should be removed.

    TODO:
    - printing and beeper
    - typewriter Index key code is a guess
    - delay before the typewriter first speaks is not measured

    Real machine photos and videos:
    https://twitter.com/FozzTexx/status/1424043157264617478

    User manual:
    https://archive.org/details/Smith-Corona-PWP-System-14-manual

    XTAL :  7.938 MHz
           14.364 MHz
            6.000 MHz

    FDC - WD2793A
    2 * AM9128 (2048x8 SRAM)
    NEC D4364 (8192x8 SRAM)
    2 * MT4067-12 (64Kx4 DRAM)
    CRT5037 - SMC 8621

****************************************************************************/

#include "emu.h"
#include "cpu/z80/z80.h"
#include "video/tms9927.h"
#include "machine/wd_fdc.h"
#include "imagedev/floppy.h"

#include "emupal.h"
#include "screen.h"


namespace {

// MicroDisk: 3.5" single sided, 40 tracks of 16 256-byte sectors (the layout written by the Prepare command)
class pwp14_state : public driver_device
{
public:
	pwp14_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_rombank(*this, "rombank")
		, m_rambank(*this, "rambank")
		, m_rom(*this, "maincpu")
		, m_vram(*this, "vram")
		, m_attr(*this, "attr")
		, m_chargen(*this, "chargen")
		, m_crtc(*this, "crtc")
		, m_palette(*this, "palette")
		, m_fdc(*this, "fdc")
		, m_floppy(*this, "fdc:0")
		, m_modifiers(*this, "MODIFIERS")
		, m_keypad(*this, "KEYPAD_%c", 'A')
	{ }

	void pwp14(machine_config &config);

	DECLARE_INPUT_CHANGED_MEMBER(key_pressed);

private:
	virtual void machine_reset() override ATTR_COLD;
	virtual void machine_start() override ATTR_COLD;
	uint32_t screen_update_pwp14(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	void pwp14_io(address_map &map) ATTR_COLD;
	void pwp14_mem(address_map &map) ATTR_COLD;
	void control1_w(uint8_t data);
	void control2_w(uint8_t data);
	u8 typewriter_r();
	void vsync_w(int state);
	void hsync_w(int state);
	void drq_w(int state);
	void update_nmi();

	// High level simulation of the typewriter (the "unit") at the other end of the serial link.
	// TODO: move this to a separate device when MAME emulates one of the compatible typewriters.
	void unit_clock();
	void unit_queue(u8 data);
	void unit_received(u8 data);
	TIMER_CALLBACK_MEMBER(unit_tick);

	required_device<cpu_device> m_maincpu;
	required_memory_bank m_rombank;
	required_memory_bank m_rambank;
	required_region_ptr<u8> m_rom;
	required_shared_ptr<u8> m_vram;
	required_shared_ptr<u8> m_attr;
	required_region_ptr<uint8_t> m_chargen;
	required_device<crt5037_device> m_crtc;
	required_device<palette_device> m_palette;
	required_device<wd2793_device> m_fdc;
	required_device<floppy_connector> m_floppy;
	required_ioport m_modifiers;
	required_ioport_array<2> m_keypad;
	std::unique_ptr<u8[]> m_dram;
	u8 m_keypad_shift = 0xff;
	u8 m_irq_hsync = 0;
	u8 m_drq = 0;

	enum : u8 { LINK_IDLE, LINK_HOST_SENDS, LINK_UNIT_SENDS };

	emu_timer *m_unit_timer = nullptr;
	attotime m_last_edge;
	attotime m_power_on; // the unit stays silent until then
	u8 m_out = 0;          // last value written to port $60
	u8 m_link = LINK_IDLE;
	u8 m_edges = 0;        // clock edges since the start of the current byte
	u16 m_shift = 0;
	u8 m_data_line = 1;    // bit 0 of port $60 reads
	u8 m_request_line = 1; // bit 1 of port $60 reads, active low
	u8 m_queue[16] = { };
	u8 m_head = 0;
	u8 m_count = 0;
};


void pwp14_state::pwp14_mem(address_map &map)
{
	map(0x0000, 0x5fff).bankr(m_rombank);
	map(0x1000, 0x1fff).writeonly().share(m_vram);
	map(0x2000, 0x2fff).writeonly().share(m_attr);
	map(0x6000, 0x7fff).ram(); // D4364
	map(0x8000, 0xffff).bankrw(m_rambank); // 2 x MT4067, two 32K pages
}

// bit 7: ROM page, bit 3: floppy motor, bit 0: interrupt source (0 = VSYNC, 1 = HSYNC)
void pwp14_state::control1_w(uint8_t data)
{
	m_irq_hsync = BIT(data, 0);
	if (floppy_image_device *floppy = m_floppy->get_device())
	{
		floppy->mon_w(!BIT(data, 3));

		// the firmware only waits about 1/3 s after starting the motor, less than the two revolutions
		// the generic drive takes to report ready, so report ready as soon as a disk is spinning
		m_fdc->set_force_ready(BIT(data, 3) && floppy->exists());
	}
	m_rombank->set_entry(BIT(data, 7));
}

// bit 7: DRAM page (A15), bit 3: keypad load, bit 2: keypad clock, bit 1: unit clock, bit 0: unit data
void pwp14_state::control2_w(uint8_t data)
{
	m_rambank->set_entry(BIT(data, 7));

	// the keypad is read through a shift register, MSB first
	if (BIT(data, 3))
	{
		// keys 0-6 of the first group are read with bit 7 set, a key of the second group pulls bit 7 low
		u8 const group_b = m_keypad[1]->read();
		m_keypad_shift = (group_b != 0x1f) ? group_b : (0x80 | m_keypad[0]->read());
	}
	else if (BIT(data, 2) && !BIT(m_out, 2))
		m_keypad_shift <<= 1;

	bool const edge = BIT(data ^ m_out, 1);
	m_out = data;
	update_nmi();
	if (edge)
		unit_clock();
}

void pwp14_state::drq_w(int state)
{
	m_drq = state;
	update_nmi();
}

// Sector transfers use NMI, enabled while port $60 bits 2 and 3 are both low; Format and Read Address poll instead
void pwp14_state::update_nmi()
{
	m_maincpu->set_input_line(INPUT_LINE_NMI, (m_drq && !(m_out & 0x0c)) ? ASSERT_LINE : CLEAR_LINE);
}

u8 pwp14_state::typewriter_r()
{
	// bit 0: unit data/acknowledge, bit 1: unit request (active low), bit 2: keypad data
	// bit 7 reads back the DRAM page: the interrupt handler saves it on entry and restores it on exit
	return (m_out & 0x80) | (BIT(m_keypad_shift, 7) << 2) | (m_request_line << 1) | m_data_line;
}

// Bytes are 8 bits, LSB first, plus even parity; the CPU clocks both directions.
void pwp14_state::unit_clock()
{
	m_last_edge = machine().time();
	if (m_link == LINK_IDLE)
	{
		m_link = LINK_HOST_SENDS;
		m_edges = 0;
		m_shift = 0;
	}
	m_edges++;

	if (m_link == LINK_HOST_SENDS)
	{
		if (m_edges == 1)
			m_data_line = 0; // ready, later also the acknowledge
		else if ((m_edges & 1) && m_edges <= 19)
			m_shift |= BIT(m_out, 0) << ((m_edges - 3) / 2);
		else if (m_edges == 24)
		{
			m_data_line = 1;
			m_link = LINK_IDLE;
			unit_received(m_shift & 0xff);
		}
	}
	else
	{
		u8 const data = m_queue[m_head];
		if (m_edges == 5)
			m_request_line = 1;

		if ((m_edges & 1) && m_edges >= 5 && m_edges <= 21)
		{
			int const bit = (m_edges - 5) / 2;
			m_data_line = !((bit < 8) ? BIT(data, bit) : (BIT(data, 0) ^ BIT(data, 1) ^ BIT(data, 2) ^ BIT(data, 3) ^ BIT(data, 4) ^ BIT(data, 5) ^ BIT(data, 6) ^ BIT(data, 7))); // inverted
		}
		else if (m_edges == 22)
			m_data_line = 1;
		else if (m_edges == 26)
		{
			logerror("unit -> cpu %02x\n", data);
			m_head = (m_head + 1) % std::size(m_queue);
			m_count--;
			m_link = LINK_IDLE;
		}
	}
}

void pwp14_state::unit_queue(u8 data)
{
	if (m_count < std::size(m_queue))
		m_queue[(m_head + m_count++) % std::size(m_queue)] = data;
}

// typewriter keys send their position on the daisy wheel, which is also their character code; CODE adds 0x80
INPUT_CHANGED_MEMBER(pwp14_state::key_pressed)
{
	if (newval)
	{
		u8 const modifiers = m_modifiers->read();
		u8 data = (modifiers & 0x03) ? (param >> 8) : (param & 0xff);
		if (modifiers & 0x04)
			data |= 0x80;
		unit_queue(data);
	}
}

void pwp14_state::unit_received(u8 data)
{
	logerror("cpu -> unit %02x\n", data);

	// $73 is sent until the unit answers $72
	// the CPU echoes status bytes back as an acknowledge, so $72 from the CPU must not be answered
	if (data == 0x73)
		unit_queue(0x72);
}

TIMER_CALLBACK_MEMBER(pwp14_state::unit_tick)
{
	attotime const quiet = machine().time() - m_last_edge;

	// drop incomplete transfers; an unanswered request stays up
	if (m_link != LINK_IDLE && m_edges && quiet > attotime::from_msec(20))
	{
		m_link = LINK_IDLE;
		m_data_line = 1;
		m_request_line = 1;
	}

	if (m_link == LINK_IDLE && m_count && quiet > attotime::from_msec(2) && machine().time() >= m_power_on)
	{
		m_link = LINK_UNIT_SENDS;
		m_edges = 0;
		m_request_line = 0;
	}
}

// The interrupt handler moves one character to video RAM per interrupt, and selects HSYNC while doing so
void pwp14_state::vsync_w(int state)
{
	if (state && !m_irq_hsync)
		m_maincpu->set_input_line(INPUT_LINE_IRQ0, HOLD_LINE);
}

void pwp14_state::hsync_w(int state)
{
	if (state && m_irq_hsync)
		m_maincpu->set_input_line(INPUT_LINE_IRQ0, HOLD_LINE);
}

void pwp14_state::pwp14_io(address_map &map)
{
	map.unmap_value_high();
	map.global_mask(0xff);
	map(0x00, 0x0f).rw(m_crtc, FUNC(crt5037_device::read), FUNC(crt5037_device::write));
	map(0x20, 0x23).rw(m_fdc, FUNC(wd2793_device::read), FUNC(wd2793_device::write));
	map(0x40, 0x40).w(FUNC(pwp14_state::control1_w));
	map(0x60, 0x60).rw(FUNC(pwp14_state::typewriter_r), FUNC(pwp14_state::control2_w));
}

/* Input ports */
static INPUT_PORTS_START( pwp14 )
	PORT_START("ROW0")
	PORT_BIT(0x00000001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_1) PORT_CHAR('1') PORT_CHAR('!') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x534f)
	PORT_BIT(0x00000002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_2) PORT_CHAR('2') PORT_CHAR('@') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x503d)
	PORT_BIT(0x00000004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_3) PORT_CHAR('3') PORT_CHAR('#') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x543a)
	PORT_BIT(0x00000008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_4) PORT_CHAR('4') PORT_CHAR('$') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x5217)
	PORT_BIT(0x00000010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_5) PORT_CHAR('5') PORT_CHAR('%') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x201a)
	PORT_BIT(0x00000020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_6) PORT_CHAR('6') PORT_CHAR(162) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x5915)
	PORT_BIT(0x00000040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_7) PORT_CHAR('7') PORT_CHAR('&') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2921)
	PORT_BIT(0x00000080, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_8) PORT_CHAR('8') PORT_CHAR('*') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2c3f)
	PORT_BIT(0x00000100, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_9) PORT_CHAR('9') PORT_CHAR('(') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x3523)
	PORT_BIT(0x00000200, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_0) PORT_CHAR('0') PORT_CHAR(')') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x3747)
	PORT_BIT(0x00000400, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_MINUS) PORT_CHAR('-') PORT_CHAR('_') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x491f)
	PORT_BIT(0x00000800, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_EQUALS) PORT_CHAR('=') PORT_CHAR('+') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2e30)

	PORT_START("ROW1")
	PORT_BIT(0x00000001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_A) PORT_CHAR('a') PORT_CHAR('A') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2206)
	PORT_BIT(0x00000002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_B) PORT_CHAR('b') PORT_CHAR('B') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1927)
	PORT_BIT(0x00000004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_C) PORT_CHAR('c') PORT_CHAR('C') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2b43)
	PORT_BIT(0x00000008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_D) PORT_CHAR('d') PORT_CHAR('D') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x4825)
	PORT_BIT(0x00000010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_E) PORT_CHAR('e') PORT_CHAR('E') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x4002)
	PORT_BIT(0x00000020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F) PORT_CHAR('f') PORT_CHAR('F') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x080d)
	PORT_BIT(0x00000040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_G) PORT_CHAR('g') PORT_CHAR('G') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x0c1e)
	PORT_BIT(0x00000080, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_H) PORT_CHAR('h') PORT_CHAR('H') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x3146)
	PORT_BIT(0x00000100, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_I) PORT_CHAR('i') PORT_CHAR('I') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x0e03)
	PORT_BIT(0x00000200, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_J) PORT_CHAR('j') PORT_CHAR('J') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x091b)
	PORT_BIT(0x00000400, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_K) PORT_CHAR('k') PORT_CHAR('K') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2d42)
	PORT_BIT(0x00000800, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_L) PORT_CHAR('l') PORT_CHAR('L') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1139)
	PORT_BIT(0x00001000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_M) PORT_CHAR('m') PORT_CHAR('M') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x4a4e)
	PORT_BIT(0x00002000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_N) PORT_CHAR('n') PORT_CHAR('N') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2436)
	PORT_BIT(0x00004000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_O) PORT_CHAR('o') PORT_CHAR('O') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x0f0a)
	PORT_BIT(0x00008000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_P) PORT_CHAR('p') PORT_CHAR('P') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1026)
	PORT_BIT(0x00010000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_Q) PORT_CHAR('q') PORT_CHAR('Q') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x343e)
	PORT_BIT(0x00020000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_R) PORT_CHAR('r') PORT_CHAR('R') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x3344)
	PORT_BIT(0x00040000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_S) PORT_CHAR('s') PORT_CHAR('S') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x383b)
	PORT_BIT(0x00080000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_T) PORT_CHAR('t') PORT_CHAR('T') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1604)
	PORT_BIT(0x00100000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_U) PORT_CHAR('u') PORT_CHAR('U') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x0b13)
	PORT_BIT(0x00200000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_V) PORT_CHAR('v') PORT_CHAR('V') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x0507)
	PORT_BIT(0x00400000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_W) PORT_CHAR('w') PORT_CHAR('W') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1418)
	PORT_BIT(0x00800000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_X) PORT_CHAR('x') PORT_CHAR('X') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2f4c)
	PORT_BIT(0x01000000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_Y) PORT_CHAR('y') PORT_CHAR('Y') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1228)
	PORT_BIT(0x02000000, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_Z) PORT_CHAR('z') PORT_CHAR('Z') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1c3c)

	PORT_START("ROW2")
	PORT_BIT(0x00000001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_OPENBRACE) PORT_CHAR(189) PORT_CHAR(188) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x5657)
	PORT_BIT(0x00000002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_CLOSEBRACE) PORT_CHAR(']') PORT_CHAR('[') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x4d58)
	PORT_BIT(0x00000004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_COLON) PORT_CHAR(';') PORT_CHAR(':') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1d51)
	PORT_BIT(0x00000008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_QUOTE) PORT_CHAR('\'') PORT_CHAR('"') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x454b)
	PORT_BIT(0x00000010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_COMMA) PORT_CHAR(',') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x2a2a)
	PORT_BIT(0x00000020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_STOP) PORT_CHAR('.') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x1d41)
	PORT_BIT(0x00000040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_SLASH) PORT_CHAR('/') PORT_CHAR('?') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x3255)

	PORT_START("ROW3")
	PORT_BIT(0x00000001, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_SPACE) PORT_NAME("Space") PORT_CHAR(' ') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6868)
	PORT_BIT(0x00000002, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_ENTER) PORT_NAME("Return") PORT_CHAR(13) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6666)
	PORT_BIT(0x00000004, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_TAB) PORT_NAME("Tab") PORT_CHAR('\t') PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6565)
	PORT_BIT(0x00000008, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_BACKSPACE) PORT_NAME("Back Space") PORT_CHAR(8) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6969)
	PORT_BIT(0x00000010, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_DEL) PORT_NAME("Correct") PORT_CHAR(UCHAR_MAMEKEY(DEL)) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6a6a)
	PORT_BIT(0x00000020, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_PGDN) PORT_NAME("Word Eraser") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x7b7b)
	PORT_BIT(0x00000040, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F5) PORT_NAME("Left Margin") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6c6c)
	PORT_BIT(0x00000080, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F6) PORT_NAME("Right Margin") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6d6d)
	PORT_BIT(0x00000100, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F7) PORT_NAME("Tab Set") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6f6f)
	PORT_BIT(0x00000200, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F8) PORT_NAME("Tab Clear") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6b6b)
	PORT_BIT(0x00000400, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_F9) PORT_NAME("Index") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(pwp14_state::key_pressed), 0x6e6e)

	PORT_START("MODIFIERS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_LSHIFT) PORT_CODE(KEYCODE_RSHIFT) PORT_NAME("Shift") PORT_CHAR(UCHAR_SHIFT_1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_CAPSLOCK) PORT_NAME("Lock") PORT_TOGGLE
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CODE(KEYCODE_LCONTROL) PORT_NAME("Code")

	// separate keypad unit
	PORT_START("KEYPAD_A")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F1) PORT_NAME("WP/Type")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F2) PORT_NAME("Menu")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F3) PORT_NAME("Search")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F4) PORT_NAME("Marker")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_INSERT) PORT_NAME("Insert")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F10) PORT_NAME("Page End")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F12) PORT_NAME("Stop Code")

	PORT_START("KEYPAD_B")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_LEFT) PORT_NAME("Cursor Left")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_UP) PORT_NAME("Cursor Up")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_END) PORT_NAME("Cursor Advance")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_RIGHT) PORT_NAME("Cursor Right")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_DOWN) PORT_NAME("Cursor Down")
INPUT_PORTS_END


void pwp14_state::machine_reset()
{
	m_rombank->set_entry(0);
	m_rambank->set_entry(0);
	m_irq_hsync = 0;
	m_drq = 0;

	m_fdc->set_floppy(m_floppy->get_device());
	m_fdc->dden_w(0); // MFM

	m_out = 0x0c;
	m_link = LINK_IDLE;
	m_data_line = 1;
	m_request_line = 1;
	m_head = 0;
	m_count = 0;
	m_last_edge = machine().time();
	// the unit speaks first, once the boot code is waiting for it (delay not measured)
	m_power_on = machine().time() + attotime::from_seconds(2);

	unit_queue(0x72); // the boot code waits for the unit to speak first
	m_unit_timer->adjust(attotime::from_msec(1), 0, attotime::from_msec(1));
}

void pwp14_state::machine_start()
{
	m_dram = make_unique_clear<u8[]>(0x10000);
	save_pointer(NAME(m_dram), 0x10000);

	m_rombank->configure_entries(0, 2, &m_rom[0], 0x8000);
	m_rambank->configure_entries(0, 2, m_dram.get(), 0x8000);

	m_unit_timer = timer_alloc(FUNC(pwp14_state::unit_tick), this);

	save_item(NAME(m_irq_hsync));
	save_item(NAME(m_drq));
	save_item(NAME(m_keypad_shift));
	save_item(NAME(m_last_edge));
	save_item(NAME(m_power_on));
	save_item(NAME(m_out));
	save_item(NAME(m_link));
	save_item(NAME(m_edges));
	save_item(NAME(m_shift));
	save_item(NAME(m_data_line));
	save_item(NAME(m_request_line));
	save_item(NAME(m_queue));
	save_item(NAME(m_head));
	save_item(NAME(m_count));
}

uint32_t pwp14_state::screen_update_pwp14(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		// the firmware lays out text rows 128 bytes apart, in both 40 and 80 column modes
		int const row = ((y / 8) + m_crtc->upscroll_offset()) % 24;

		for (int x = cliprect.left(); x <= cliprect.right(); x++)
		{
			int const offset = row * 128 + (x / 8);
			// attribute bit 0: reverse video, bit 1: graphics set (Smith Corona logo)
			int const code = ((m_attr[offset] & 3) << 8) | m_vram[offset];

			bitmap.pix(y, x) = BIT(m_chargen[(code << 3) | (y & 7)], 7 - (x & 7));
		}
	}

	return 0;
}

/* F4 Character Displayer */
static const gfx_layout pwp14_charlayout =
{
	8, 8,                   /* 8 x 8 characters */
	1024,                   /* 1024 characters */
	1,                      /* 1 bits per pixel */
	{ 0 },                  /* no bitplanes */
	/* x offsets */
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	/* y offsets */
	{ 0*8, 1*8, 2*8, 3*8, 4*8, 5*8, 6*8, 7*8 },
	8*8                 /* every char takes 2 x 8 bytes */
};

static GFXDECODE_START( gfx_pwp14 )
	GFXDECODE_ENTRY( "chargen", 0x0000, pwp14_charlayout, 0, 1 )
GFXDECODE_END

static void pwp14_floppies(device_slot_interface &device)
{
	device.option_add("35ssdd", FLOPPY_35_SSDD);
}

void pwp14_state::pwp14(machine_config &config)
{
	/* basic machine hardware */
	Z80(config, m_maincpu, XTAL(6'000'000)); // Z8400BPS
	m_maincpu->set_addrmap(AS_PROGRAM, &pwp14_state::pwp14_mem);
	m_maincpu->set_addrmap(AS_IO, &pwp14_state::pwp14_io);


	/* video hardware */
	screen_device &screen(SCREEN(config, "screen").set_color(rgb_t::green()));
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500)); /* not accurate */
	screen.set_size(640, 192);
	screen.set_visarea_full();
	screen.set_screen_update(FUNC(pwp14_state::screen_update_pwp14));
	screen.set_palette("palette");

	GFXDECODE(config, "gfxdecode", "palette", gfx_pwp14);

	PALETTE(config, "palette", palette_device::MONOCHROME);
	CRT5037(config, m_crtc, 14'364'000 / 8); // unknown clock
	m_crtc->set_char_width(8);
	m_crtc->set_screen("screen");
	m_crtc->vsyn_callback().set(FUNC(pwp14_state::vsync_w));
	m_crtc->hsyn_callback().set(FUNC(pwp14_state::hsync_w));

	WD2793(config, m_fdc, XTAL(1'000'000)); // double density rate, source crystal not identified
	m_fdc->drq_wr_callback().set(FUNC(pwp14_state::drq_w));
	FLOPPY_CONNECTOR(config, m_floppy, pwp14_floppies, "35ssdd", floppy_image_device::default_mfm_floppy_formats);
}

/* ROM definition */
ROM_START( pwp14 )
	ROM_REGION( 0x10000, "maincpu", 0 )
	ROM_LOAD( "750524.bin", 0x0000, 0x8000, CRC(775b0e1a) SHA1(d546ef2bd4e09b2f182ffe0e393895ebad613fcc))
	ROM_LOAD( "750525.bin", 0x8000, 0x8000, CRC(673e20b5) SHA1(66e3a98cbc5969e6c64a25e39fb0df7f741e6345))

	ROM_REGION(0x2000, "chargen",0)
	ROM_LOAD( "750504.bin", 0x0000, 0x2000, CRC(b9062df6) SHA1(e79044765093b1d1954254d4a839a9e443d624d6))
ROM_END

} // anonymous namespace


/* Driver */

//    YEAR  NAME   PARENT  COMPAT  MACHINE  INPUT  CLASS        INIT        COMPANY         FULLNAME  FLAGS
COMP( 1986, pwp14, 0,      0,      pwp14,   pwp14, pwp14_state, empty_init, "Smith Corona", "PWP System 14",  MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_SUPPORTS_SAVE )
