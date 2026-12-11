// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

North Star Advantage (1982)

Integrated computer: Z80A, 64KB of main RAM, a bit-mapped display, two double
sided, double density, hard sectored 5.25" floppy drives, a keyboard and six
slots for I/O boards (serial, parallel, hard disk controller, floating point).

Skeleton driver, based on the ADVANTAGE Technical Manual (North Star, 00464B,
1981), with dumps of the boot PROM and of the 8035 program. Keyboard matrix
loosely based on the tester by Evan and Frank Palazzolo.
The boot PROM dump matches the listing of the CRC routine of the manual
(at 814Eh) and the entry points it describes.

Memory: the 256KB space is made of 16 pages of 16KB. Four mapping registers
(output only, I/O ports A0-A3) select the page seen in each 16KB window of the
Z80 space; the register bits used are 7, 2, 1 and 0:

  0xxxxNNN  main RAM page NNN (0-3 are present)
  1xxxx0 0N display RAM, N = 0 is the first 16KB, N = 1 the last 4KB (repeated)
  1xxxx1xx  boot PROM (2KB, repeated)

Keyboard: Key Tronic keyboard (87 keys) read as 12 rows of 8 bits.

TODO: make floppy work (including comms between CPUs)

***************************************************************************/

#include "emu.h"

#include "cpu/mcs48/mcs48.h"
#include "cpu/z80/z80.h"
#include "sound/beep.h"
#include "sound/spkrdev.h"

#include "screen.h"
#include "softlist_dev.h"
#include "speaker.h"

#define LOG_DISK (1U << 1)
#define LOG_KBD  (1U << 2)

//#define VERBOSE (LOG_DISK | LOG_KBD)
#include "logmacro.h"


namespace {

class advantage_state : public driver_device
{
public:
	advantage_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_screen(*this, "screen"),
		m_kbdcpu(*this, "kbdcpu"),
		m_rows(*this, "ROW%u", 0U),
		m_led_cursor_lock(*this, "led_cursor_lock"),
		m_led_all_caps(*this, "led_all_caps"),
		m_beep(*this, "beep"),
		m_speaker(*this, "speaker_bit"),
		m_ram0(*this, "ram0", 0x4000U, ENDIANNESS_LITTLE),
		m_ram1(*this, "ram1", 0x4000U, ENDIANNESS_LITTLE),
		m_ram2(*this, "ram2", 0x4000U, ENDIANNESS_LITTLE),
		m_ram3(*this, "ram3", 0x4000U, ENDIANNESS_LITTLE),
		m_vram_lo(*this, "vram_lo", 0x4000U, ENDIANNESS_LITTLE),
		m_vram_hi(*this, "vram_hi", 0x1000U, ENDIANNESS_LITTLE),
		m_view{ { *this, "view0" }, { *this, "view1" }, { *this, "view2" }, { *this, "view3" } }
	{
	}

	void advantage(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	// view entries of each 16KB window
	enum : int
	{
		VIEW_RAM0 = 0,      // main RAM pages 0-3 are entries 0-3
		VIEW_DISPLAY_LO = 4,
		VIEW_DISPLAY_HI = 5,
		VIEW_BOOT = 6,
		VIEW_NONE = 7
	};

	void mem_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;

	void map_w(offs_t offset, u8 data);
	void update_map(u8 window);

	u8 parity_r();
	u8 disk_data_r();
	void disk_data_w(u8 data);
	u8 disk_sync_r();
	void drive_control_w(u8 data);
	u8 read_flag_clear_r();
	void read_flag_set_w(u8 data);
	u8 beep_r();
	void write_flag_set_w(u8 data);
	void scan_w(u8 data);
	u8 display_flag_clear_r();
	void display_flag_clear_w(u8 data);
	u8 nmi_clear_r();
	void nmi_clear_w(u8 data);
	u8 status1_r();
	u8 status2_r();
	void control_w(u8 data);

	TIMER_CALLBACK_MEMBER(beep_off);

	void kbd_prog_map(address_map &map) ATTR_COLD;
	void kbd_io_map(address_map &map) ATTR_COLD;
	u8 kbd_p1_r();
	void kbd_p1_w(u8 data);
	u8 kbd_p2_r();
	void kbd_p2_w(u8 data);
	int kbd_t1_r();
	void status2_w(u8 data);
	void vblank_w(int state);
	void update_irq();
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	required_device<z80_device> m_maincpu;
	required_device<screen_device> m_screen;
	required_device<i8035_device> m_kbdcpu;
	required_ioport_array<12> m_rows;
	output_finder<> m_led_cursor_lock;
	output_finder<> m_led_all_caps;
	required_device<beep_device> m_beep;
	required_device<speaker_sound_device> m_speaker;

	memory_share_creator<u8> m_ram0;    // main RAM, pages 0-3
	memory_share_creator<u8> m_ram1;
	memory_share_creator<u8> m_ram2;
	memory_share_creator<u8> m_ram3;
	memory_share_creator<u8> m_vram_lo;
	memory_share_creator<u8> m_vram_hi;
	memory_view m_view[4];

	emu_timer *m_beep_timer = nullptr;

	u8 m_map[4];            // memory mapping registers
	u8 m_control;           // I/O control register
	u8 m_scan_start;        // start scan register
	u8 m_drive_control;     // drive control register
	bool m_display_flag;    // set at the end of each vertical scan
	bool m_nmi;             // power reset non-maskable interrupt present

	// keyboard processor (8035)
	u8 m_status2;           // I/O status register 2, written by the 8035
	u8 m_kbd_p1;            // keyboard bus, as output by the 8035
	u8 m_kbd_p2;
	u8 m_kbd_address;        // keyboard row address, latched by the strobe
};


/***************************************************************************
    Memory and I/O maps
***************************************************************************/

void advantage_state::mem_map(address_map &map)
{
	memory_share_creator<u8> const *const ram[4] = { &m_ram0, &m_ram1, &m_ram2, &m_ram3 };

	for (u8 window = 0; window < 4; window++)
	{
		offs_t const start = window * 0x4000;
		offs_t const end = start + 0x3fff;

		map(start, end).view(m_view[window]);
		for (u8 page = 0; page < 4; page++)
			m_view[window][VIEW_RAM0 + page](start, end).ram().share(*ram[page]);
		m_view[window][VIEW_DISPLAY_LO](start, end).ram().share(m_vram_lo);
		m_view[window][VIEW_DISPLAY_HI](start, start + 0x0fff).mirror(0x3000).ram().share(m_vram_hi);
		m_view[window][VIEW_BOOT](start, start + 0x07ff).mirror(0x3800).rom().region("bootrom", 0);
		m_view[window][VIEW_NONE](start, end).unmaprw();
	}
}

void advantage_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	// 00-5F: I/O boards, 70-77: board identification (all ones with no boards)

	// parity control: bit 0 enables parity error interrupts, bit 1 clears the parity error flag
	map(0x60, 0x60).mirror(0x0f).r(FUNC(advantage_state::parity_r)).nopw();
	map(0x80, 0x80).mirror(0x0c).rw(FUNC(advantage_state::disk_data_r), FUNC(advantage_state::disk_data_w));
	map(0x81, 0x81).mirror(0x0c).rw(FUNC(advantage_state::disk_sync_r), FUNC(advantage_state::drive_control_w));
	map(0x82, 0x82).mirror(0x0c).rw(FUNC(advantage_state::read_flag_clear_r), FUNC(advantage_state::read_flag_set_w));
	map(0x83, 0x83).mirror(0x0c).rw(FUNC(advantage_state::beep_r), FUNC(advantage_state::write_flag_set_w));
	map(0x90, 0x90).mirror(0x0f).w(FUNC(advantage_state::scan_w));
	map(0xa0, 0xa3).mirror(0x0c).w(FUNC(advantage_state::map_w));
	map(0xb0, 0xb0).mirror(0x0f).rw(FUNC(advantage_state::display_flag_clear_r), FUNC(advantage_state::display_flag_clear_w));
	map(0xc0, 0xc0).mirror(0x0f).rw(FUNC(advantage_state::nmi_clear_r), FUNC(advantage_state::nmi_clear_w));
	map(0xd0, 0xd0).mirror(0x0f).r(FUNC(advantage_state::status2_r));
	map(0xe0, 0xe0).mirror(0x0f).r(FUNC(advantage_state::status1_r));
	map(0xf0, 0xf0).mirror(0x0f).w(FUNC(advantage_state::control_w));
}


/***************************************************************************
    Memory mapping
***************************************************************************/

void advantage_state::map_w(offs_t offset, u8 data)
{
	m_map[offset] = data;
	update_map(offset);
}

// page number is made of bits 7, 2, 1 and 0
void advantage_state::update_map(u8 window)
{
	u8 const page = bitswap<4>(m_map[window], 7, 2, 1, 0);

	int entry = VIEW_NONE;
	if (page < 4)
		entry = VIEW_RAM0 + page;
	else if (page == 8)
		entry = VIEW_DISPLAY_LO;
	else if (page == 9)
		entry = VIEW_DISPLAY_HI;
	else if (page >= 12)
		entry = VIEW_BOOT;

	m_view[window].select(entry);
}

u8 advantage_state::parity_r()
{
	// a zero in bit 7 would be a parity error (not emulated)
	return 0xff;
}


/***************************************************************************
    Disk controller
***************************************************************************/

u8 advantage_state::disk_data_r()
{
	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_DISK, "%s: disk data read\n", machine().describe_context());
	return 0xff;
}

void advantage_state::disk_data_w(u8 data)
{
	LOGMASKED(LOG_DISK, "%s: disk data write %02X\n", machine().describe_context(), data);
}

u8 advantage_state::disk_sync_r()
{
	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_DISK, "%s: disk sync byte read\n", machine().describe_context());
	return 0xff;
}

// bit 0 drive 1, bit 1 drive 2, bit 4 step pulse, bit 5 step direction or precompensation, bit 6 side
void advantage_state::drive_control_w(u8 data)
{
	m_drive_control = data;
	LOGMASKED(LOG_DISK, "%s: drive control %02X\n", machine().describe_context(), data);
}

u8 advantage_state::read_flag_clear_r()
{
	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_DISK, "%s: clear disk read flag\n", machine().describe_context());
	return 0xff;
}

void advantage_state::read_flag_set_w(u8 data)
{
	LOGMASKED(LOG_DISK, "%s: set disk read flag\n", machine().describe_context());
}

// standard beep: 1920 Hz for half a second
u8 advantage_state::beep_r()
{
	if (!machine().side_effects_disabled())
	{
		m_beep->set_state(1);
		m_beep_timer->adjust(attotime::from_msec(500));
	}
	return 0xff;
}

void advantage_state::write_flag_set_w(u8 data)
{
	LOGMASKED(LOG_DISK, "%s: set disk write flag\n", machine().describe_context());
}

TIMER_CALLBACK_MEMBER(advantage_state::beep_off)
{
	m_beep->set_state(0);
}


/***************************************************************************
    Display
***************************************************************************/

void advantage_state::scan_w(u8 data)
{
	m_scan_start = data;
}

u8 advantage_state::display_flag_clear_r()
{
	if (!machine().side_effects_disabled())
	{
		m_display_flag = false;
		update_irq();
	}
	return 0xff;
}

void advantage_state::display_flag_clear_w(u8 data)
{
	m_display_flag = false;
	update_irq();
}

void advantage_state::vblank_w(int state)
{
	if (state)
	{
		m_display_flag = true;
		update_irq();
	}
}

// 80 columns of 256 lines: the address is (column << 8) | line, the line wraps around
u32 advantage_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	rgb_t const foreground(0x40, 0xff, 0x60);
	rgb_t const background = rgb_t::black();

	if (BIT(m_control, 5))
	{
		bitmap.fill(background, cliprect);
		return 0;
	}

	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		u8 const line = y + m_scan_start;
		u32 *const dest = &bitmap.pix(y);
		for (int x = cliprect.left(); x <= cliprect.right(); x++)
		{
			u16 const address = ((x >> 3) << 8) | line;
			u8 const data = (address < 0x4000) ? m_vram_lo[address] : m_vram_hi[address - 0x4000];
			dest[x] = BIT(data, ~x & 7) ? foreground : background;
		}
	}

	return 0;
}


/***************************************************************************
    Shared I/O registers
***************************************************************************/

u8 advantage_state::nmi_clear_r()
{
	if (!machine().side_effects_disabled())
		m_nmi = false;
	return 0xff;
}

void advantage_state::nmi_clear_w(u8 data)
{
	m_nmi = false;
}

// bit 0 keyboard interrupt, bit 1 I/O board interrupt (0 = interrupting), bit 2 display flag,
// bit 3 non-maskable interrupt (0 = present), bits 4-7 are disk signals
u8 advantage_state::status1_r()
{
	u8 data = 0x02;

	if (BIT(m_kbd_p2, 0))
		data |= 0x01;
	if (m_display_flag)
		data |= 0x04;
	if (!m_nmi)
		data |= 0x08;

	return data;
}

// written by the 8035: bit 7 command acknowledge, bit 6 keyboard data, bit 5 character overrun,
// bit 4 auto repeat, bits 0-3 depend on the command
u8 advantage_state::status2_r()
{
	return m_status2;
}

// bits 0-2 command, bit 3 acquire mode, bit 4 I/O reset (active low), bit 5 blank display,
// bit 6 speaker data, bit 7 enable display interrupt
void advantage_state::control_w(u8 data)
{
	m_control = data;

	m_speaker->level_w(BIT(data, 6));
	m_kbdcpu->set_input_line(MCS48_INPUT_IRQ, BIT(data, 2) ? CLEAR_LINE : ASSERT_LINE);
	m_kbdcpu->set_input_line(INPUT_LINE_RESET, BIT(data, 4) ? CLEAR_LINE : ASSERT_LINE);

	update_irq();
}


/***************************************************************************
    8035 keyboard processor
***************************************************************************/

void advantage_state::kbd_prog_map(address_map &map)
{
	map(0x000, 0x7ff).mirror(0x800).rom().region("kbdcpu", 0);
}

void advantage_state::kbd_io_map(address_map &map)
{
	map(0x00, 0xff).w(FUNC(advantage_state::status2_w));
}

void advantage_state::status2_w(u8 data)
{
	LOGMASKED(LOG_KBD, "%s: status register 2 %02X\n", machine().describe_context(), data);
	m_status2 = data;
}

// keyboard row data while the strobe is active (a zero is a key pressed)
u8 advantage_state::kbd_p1_r()
{
	if (BIT(m_kbd_p2, 7) || (m_kbd_address & 0x0f) >= 12)
		return 0xff;
	return m_rows[m_kbd_address & 0x0f]->read();
}

void advantage_state::kbd_p1_w(u8 data)
{
	m_kbd_p1 = data;
}

// bit 4 is the command bit 0 of the I/O control register
u8 advantage_state::kbd_p2_r()
{
	return BIT(m_control, 0) ? 0xff : 0xef;
}

void advantage_state::kbd_p2_w(u8 data)
{
	u8 const changed = m_kbd_p2 ^ data;
	m_kbd_p2 = data;

	// keyboard strobe: the keyboard latches the row address and the LED commands
	if (BIT(changed, 7) && !BIT(data, 7))
	{
		m_kbd_address = m_kbd_p1;
		if (BIT(m_kbd_p1, 4))
			m_led_cursor_lock = 0;
		if (BIT(m_kbd_p1, 5))
			m_led_cursor_lock = 1;
		if (BIT(m_kbd_p1, 6))
			m_led_all_caps = 0;
		if (BIT(m_kbd_p1, 7))
			m_led_all_caps = 1;
	}

	if (BIT(changed, 1))
		LOGMASKED(LOG_DISK, "disk motors %s\n", BIT(data, 1) ? "off" : "on");

	// keyboard reset: non-maskable interrupt to the Z80
	if (BIT(changed, 6) && !BIT(data, 6))
	{
		LOGMASKED(LOG_KBD, "keyboard reset\n");
		m_nmi = true;
		m_maincpu->pulse_input_line(INPUT_LINE_NMI, attotime::zero);
	}

	update_irq();
}

int advantage_state::kbd_t1_r()
{
	return BIT(m_control, 1);
}

// maskable interrupts: keyboard, display flag, I/O boards, parity error
void advantage_state::update_irq()
{
	bool const keyboard = BIT(m_kbd_p2, 0);
	bool const display = m_display_flag && BIT(m_control, 7);

	m_maincpu->set_input_line(INPUT_LINE_IRQ0, (keyboard || display) ? ASSERT_LINE : CLEAR_LINE);
}


/***************************************************************************
    Machine
***************************************************************************/

void advantage_state::machine_start()
{
	m_beep_timer = timer_alloc(FUNC(advantage_state::beep_off), this);

	save_item(NAME(m_map));
	save_item(NAME(m_control));
	save_item(NAME(m_scan_start));
	save_item(NAME(m_drive_control));
	save_item(NAME(m_display_flag));
	save_item(NAME(m_nmi));
	save_item(NAME(m_status2));
	save_item(NAME(m_kbd_p1));
	save_item(NAME(m_kbd_p2));
	save_item(NAME(m_kbd_address));
}

void advantage_state::machine_reset()
{
	// FIXME: the power reset NMI should only force reads from the boot PROM, writes go to main RAM
	for (u8 window = 0; window < 4; window++)
	{
		m_map[window] = 0xfc;
		update_map(window);
	}

	m_control = 0x00;
	m_scan_start = 0;
	m_drive_control = 0;
	m_display_flag = false;
	m_nmi = true;

	m_status2 = 0xff;
	m_kbd_p1 = 0xff;
	m_kbd_p2 = 0xff;
	m_kbd_address = 0x0f;
	m_kbdcpu->set_input_line(MCS48_INPUT_IRQ, ASSERT_LINE);
	m_kbdcpu->set_input_line(INPUT_LINE_RESET, ASSERT_LINE); // I/O reset until the bootstrap releases it

	m_beep->set_state(0);
	m_speaker->level_w(0);
	update_irq();
}

void advantage_state::advantage(machine_config &config)
{
	Z80(config, m_maincpu, 4'000'000); // crystal not known
	m_maincpu->set_addrmap(AS_PROGRAM, &advantage_state::mem_map);
	m_maincpu->set_addrmap(AS_IO, &advantage_state::io_map);

	// 640x240, the dot clock and the blanking times are not known
	SCREEN(config, m_screen);
	m_screen->set_raw(16'000'000, 1024, 0, 640, 262, 0, 240);
	m_screen->set_screen_update(FUNC(advantage_state::screen_update));
	m_screen->screen_vblank().set(FUNC(advantage_state::vblank_w));

	I8035(config, m_kbdcpu, 8'000'000); // clock not known
	m_kbdcpu->set_addrmap(AS_PROGRAM, &advantage_state::kbd_prog_map);
	m_kbdcpu->set_addrmap(AS_IO, &advantage_state::kbd_io_map);
	m_kbdcpu->p1_in_cb().set(FUNC(advantage_state::kbd_p1_r));
	m_kbdcpu->p1_out_cb().set(FUNC(advantage_state::kbd_p1_w));
	m_kbdcpu->p2_in_cb().set(FUNC(advantage_state::kbd_p2_r));
	m_kbdcpu->p2_out_cb().set(FUNC(advantage_state::kbd_p2_w));
	m_kbdcpu->t0_in_cb().set_constant(0); // sector pulses (no drives yet)
	m_kbdcpu->t1_in_cb().set(FUNC(advantage_state::kbd_t1_r));

	SPEAKER(config, "mono").front_center();
	SPEAKER_SOUND(config, m_speaker).add_route(ALL_OUTPUTS, "mono", 0.25);
	BEEP(config, m_beep, 1920).add_route(ALL_OUTPUTS, "mono", 0.5);

	SOFTWARE_LIST(config, "flop_list").set_original("advantage");
}


INPUT_PORTS_START( advantage )
	PORT_START("ROW0")
	PORT_BIT( 0x03, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Control") PORT_CODE(KEYCODE_LCONTROL) PORT_CHAR(UCHAR_MAMEKEY(LCONTROL))
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Left Shift") PORT_CODE(KEYCODE_LSHIFT) PORT_CHAR(UCHAR_SHIFT_1)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Cursor Lock") PORT_CODE(KEYCODE_SCRLOCK) PORT_CHAR(UCHAR_MAMEKEY(SCRLOCK))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Cmnd") PORT_CODE(KEYCODE_LALT) PORT_CHAR(UCHAR_MAMEKEY(LALT))
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("All Caps") PORT_CODE(KEYCODE_CAPSLOCK) PORT_CHAR(UCHAR_MAMEKEY(CAPSLOCK))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Right Shift") PORT_CODE(KEYCODE_RSHIFT) PORT_CHAR(UCHAR_SHIFT_1)

	PORT_START("ROW1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_6_PAD) PORT_CHAR(UCHAR_MAMEKEY(6_PAD))
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_3_PAD) PORT_CHAR(UCHAR_MAMEKEY(3_PAD))
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_ENTER_PAD) PORT_CHAR(UCHAR_MAMEKEY(ENTER_PAD))
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME(", (keypad)") PORT_CODE(KEYCODE_PLUS_PAD) PORT_CHAR(UCHAR_MAMEKEY(PLUS_PAD))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_9_PAD) PORT_CHAR(UCHAR_MAMEKEY(9_PAD))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ROW2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_BACKSLASH) PORT_CHAR('\\') PORT_CHAR('~')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_4_PAD) PORT_CHAR(UCHAR_MAMEKEY(4_PAD))
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_ENTER) PORT_CHAR(13)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_1_PAD) PORT_CHAR(UCHAR_MAMEKEY(1_PAD))
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_MINUS_PAD) PORT_CHAR(UCHAR_MAMEKEY(MINUS_PAD))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_7_PAD) PORT_CHAR(UCHAR_MAMEKEY(7_PAD))
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F2) PORT_CHAR(UCHAR_MAMEKEY(F2))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ROW3")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_8_PAD) PORT_CHAR(UCHAR_MAMEKEY(8_PAD))
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_5_PAD) PORT_CHAR(UCHAR_MAMEKEY(5_PAD))
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_2_PAD) PORT_CHAR(UCHAR_MAMEKEY(2_PAD))
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME(". (keypad)") PORT_CODE(KEYCODE_DEL_PAD) PORT_CHAR(UCHAR_MAMEKEY(DEL_PAD))
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F1) PORT_CHAR(UCHAR_MAMEKEY(F1))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_ESC) PORT_CHAR(27)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_TILDE) PORT_CHAR('`') PORT_CHAR('|')
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_0_PAD) PORT_CHAR(UCHAR_MAMEKEY(0_PAD))

	PORT_START("ROW4")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_5) PORT_CHAR('5') PORT_CHAR('%')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_O) PORT_CHAR('o') PORT_CHAR('O')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_K) PORT_CHAR('k') PORT_CHAR('K')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_M) PORT_CHAR('m') PORT_CHAR('M')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F12) PORT_CHAR(UCHAR_MAMEKEY(F12))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_0) PORT_CHAR('0') PORT_CHAR(')')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F8) PORT_CHAR(UCHAR_MAMEKEY(F8))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Z) PORT_CHAR('z') PORT_CHAR('Z')

	PORT_START("ROW5")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_4) PORT_CHAR('4') PORT_CHAR('$')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_E) PORT_CHAR('e') PORT_CHAR('E')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_A) PORT_CHAR('a') PORT_CHAR('A')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_L) PORT_CHAR('l') PORT_CHAR('L')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F7) PORT_CHAR(UCHAR_MAMEKEY(F7))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_P) PORT_CHAR('p') PORT_CHAR('P')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F13) PORT_CHAR(UCHAR_MAMEKEY(F13))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COMMA) PORT_CHAR(',') PORT_CHAR('<')

	PORT_START("ROW6")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_2) PORT_CHAR('2') PORT_CHAR('@')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Q) PORT_CHAR('q') PORT_CHAR('Q')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_OPENBRACE) PORT_CHAR('[') PORT_CHAR('{')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F5) PORT_CHAR(UCHAR_MAMEKEY(F5))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_EQUALS) PORT_CHAR('=') PORT_CHAR('+')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F15) PORT_CHAR(UCHAR_MAMEKEY(F15))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ROW7")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_MINUS) PORT_CHAR('-') PORT_CHAR('_')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_W) PORT_CHAR('w') PORT_CHAR('W')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COLON) PORT_CHAR(';') PORT_CHAR(':')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F14) PORT_CHAR(UCHAR_MAMEKEY(F14))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_3) PORT_CHAR('3') PORT_CHAR('#')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F6) PORT_CHAR(UCHAR_MAMEKEY(F6))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_STOP) PORT_CHAR('.') PORT_CHAR('>')

	PORT_START("ROW8")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_T) PORT_CHAR('t') PORT_CHAR('T')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F) PORT_CHAR('f') PORT_CHAR('F')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_G) PORT_CHAR('g') PORT_CHAR('G')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_C) PORT_CHAR('c') PORT_CHAR('C')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F10) PORT_CHAR(UCHAR_MAMEKEY(F10))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Y) PORT_CHAR('y') PORT_CHAR('Y')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_7) PORT_CHAR('7') PORT_CHAR('&')
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_V) PORT_CHAR('v') PORT_CHAR('V')

	PORT_START("ROW9")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_9) PORT_CHAR('9') PORT_CHAR('(')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_R) PORT_CHAR('r') PORT_CHAR('R')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_J) PORT_CHAR('j') PORT_CHAR('J')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_S) PORT_CHAR('s') PORT_CHAR('S')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F9) PORT_CHAR(UCHAR_MAMEKEY(F9))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_I) PORT_CHAR('i') PORT_CHAR('I')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_6) PORT_CHAR('6') PORT_CHAR('^')
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_N) PORT_CHAR('n') PORT_CHAR('N')

	PORT_START("ROW10")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_U) PORT_CHAR('u') PORT_CHAR('U')
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_D) PORT_CHAR('d') PORT_CHAR('D')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_B) PORT_CHAR('b') PORT_CHAR('B')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_X) PORT_CHAR('x') PORT_CHAR('X')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F11) PORT_CHAR(UCHAR_MAMEKEY(F11))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_H) PORT_CHAR('h') PORT_CHAR('H')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_8) PORT_CHAR('8') PORT_CHAR('*')
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_SPACE) PORT_CHAR(' ')

	PORT_START("ROW11")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_NAME("Delete") PORT_CODE(KEYCODE_BACKSPACE) PORT_CHAR(8)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_CLOSEBRACE) PORT_CHAR(']') PORT_CHAR('}')
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_TAB) PORT_CHAR('\t')
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_QUOTE) PORT_CHAR('\'') PORT_CHAR('"')
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F3) PORT_CHAR(UCHAR_MAMEKEY(F3))
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_1) PORT_CHAR('1') PORT_CHAR('!')
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F4) PORT_CHAR(UCHAR_MAMEKEY(F4))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_KEYBOARD ) PORT_CODE(KEYCODE_SLASH) PORT_CHAR('/') PORT_CHAR('?')
INPUT_PORTS_END


ROM_START( nsadvant )
	ROM_REGION( 0x0800, "bootrom", 0 )
	ROM_LOAD( "advantage_boot_prom.bin", 0x0000, 0x0800, CRC(09eb8aa3) SHA1(11b5fc73b4135963c495ba9500d7eb736ab0c8a2) )

	ROM_REGION( 0x0800, "kbdcpu", 0 )
	ROM_LOAD( "advantage_8035_rom.bin", 0x0000, 0x0800, CRC(9373a4fd) SHA1(e2ba0f7d426bf4441c2dc19a3d5dbc52c2834ea4) )
ROM_END

} // anonymous namespace


COMP( 1982, nsadvant, 0, 0, advantage, advantage, advantage_state, empty_init, "North Star Computers", "Advantage", MACHINE_NOT_WORKING )
