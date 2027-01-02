// license:BSD-3-Clause
// copyright-holders:friol
/***************************************************************************

    Wang Wangwriter (model 5503)

    Dedicated word processor, 1981. The main unit holds the electronics,
    one or two 5.25" drives and a daisy wheel printer; the display and
    the keyboard are a separate unit.

    CPU/disk board (7777):
    - Z80A CPU, Z80A CTC, Z80A PIO, 16 MHz crystal
    - TMS2716 boot PROM (L59)
    - Intel P8272 FDC (L27), polled through the PIO
    - CDP1854 or HD-6402 UART (L26) for the keyboard, 62500 baud
    - 8-way option switch (SW1)

    CRT/memory board (7775):
    - 96K of dynamic RAM (6 x 16K banks), 160K with the optional banks
    - TI TMS9927 (CRT5027) VTAC, 2K x 16 display RAM, 1K x 8 soft character RAM
    - 2708 character generator (L42)

    Printer driver board (7776):
    - Z80A PIO, stepper motor drivers, 7-segment error display

    Notes:
    - After power on the CPU is fed with NOPs until it reaches the PROM
      at C000.
    - The PROM shows the progress of the self test on the error display.
    - Drive 1 is the only drive on single drive machines, and the first
      one to be tried at boot.

    TODO:
    - Printer: only the lamps and the error display are emulated; the
      motors do nothing and the sensors always read as inactive
    - Reduced brightness of the line graphics
    - Display blanking while the CPU accesses the display RAM
    - Keyboard is simulated at the character level (its ROM isn't dumped)

    Sources: Wang schematics and maintenance manual 742-0863
    https://github.com/Nakazoto/WangWriter5503/wiki
	Restoration project:
	https://github.com/Ricapar/wang-writer-5503
	Videos with tests on the real hardware:
	https://www.youtube.com/watch?v=QoEhyQ0SXUE
	https://www.youtube.com/watch?v=i1l2tUaofUg

***************************************************************************/

#include "emu.h"

#include "cpu/z80/z80.h"
#include "imagedev/floppy.h"
#include "machine/upd765.h"
#include "machine/z80ctc.h"
#include "machine/z80daisy.h"
#include "machine/z80pio.h"
#include "sound/beep.h"
#include "sound/spkrdev.h"
#include "video/tms9927.h"

#include "emupal.h"
#include "screen.h"
#include "softlist_dev.h"
#include "speaker.h"

#include "formats/2d_dsk.h"

#include "wang5503.lh"

#define LOG_KBD     (1U << 1)
#define LOG_PRINTER (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGKBD(...)     LOGMASKED(LOG_KBD, __VA_ARGS__)
#define LOGPRINTER(...) LOGMASKED(LOG_PRINTER, __VA_ARGS__)


namespace {

class wang5503_state : public driver_device
{
public:
	wang5503_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_ctc(*this, "ctc"),
		m_pio(*this, "pio"),
		m_prnpio(*this, "prnpio"),
		m_fdc(*this, "fdc"),
		m_floppy(*this, "fdc:%u", 0U),
		m_vtac(*this, "vtac"),
		m_beeper(*this, "beeper"),
		m_clicker(*this, "clicker"),
		m_boot(*this, "boot"),
		m_bootrom(*this, "maincpu"),
		m_chargen(*this, "chargen"),
		m_bankram(*this, "bankram", 0x20000, ENDIANNESS_LITTLE),
		m_rambank(*this, "rambank"),
		m_shift(*this, "SHIFT"),
		m_errdisp(*this, "digit0"),
		m_leds(*this, "led%u", 0U)
	{ }

	void wang5503(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(key_changed);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	// attribute bits
	enum : u8
	{
		ATTR_DOWN   = 0x01, // one line down
		ATTR_UP     = 0x02, // two lines up
		ATTR_REV    = 0x04,
		ATTR_INTEN  = 0x08,
		ATTR_LEFT   = 0x10,
		ATTR_STEM   = 0x20,
		ATTR_RIGHT  = 0x40,
		ATTR_UNDER  = 0x80
	};

	void mem_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;

	u8 upper_r(offs_t offset);
	void upper_w(offs_t offset, u8 data);
	static offs_t cell_address(unsigned row, unsigned column);

	void clicker_w(u8 data);
	void alarm_w(u8 data);
	void upper_select_w(u8 data);
	void ram_bank_w(u8 data);
	void ctc_reset_w(u8 data);
	void ctc_w(offs_t offset, u8 data);
	TIMER_CALLBACK_MEMBER(ctc_write_deferred);
	u8 disk_control_r();
	void disk_control_w(u8 data);
	u8 disk_data_r();
	void disk_data_w(u8 data);
	void fdc_drq_w(int state);

	void pio_pb_w(u8 data);
	void pio_pb_in(int bit, int state);
	TIMER_CALLBACK_MEMBER(kbd_tick);
	TIMER_CALLBACK_MEMBER(click_end);
	TIMER_CALLBACK_MEMBER(alarm_end);

	void queue_key(u8 code, bool repeat);
	void set_repeat(int state);

	u8 printer_sensors_r();
	u8 printer_panel_r();
	void panel_leds_w(u8 data);
	void motor_w(offs_t offset, u8 data);
	void printer_control_w(u8 data);
	void error_display_w(u8 data);

	void palette(palette_device &palette) const ATTR_COLD;
	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
	void vsync_w(int state);

	required_device<z80_device> m_maincpu;
	required_device<z80ctc_device> m_ctc;
	required_device<z80pio_device> m_pio;
	required_device<z80pio_device> m_prnpio;
	required_device<i8272a_device> m_fdc;
	required_device_array<floppy_connector, 2> m_floppy;
	required_device<tms9927_device> m_vtac;
	required_device<beep_device> m_beeper;
	required_device<speaker_sound_device> m_clicker;
	memory_view m_boot;
	required_region_ptr<u8> m_bootrom;
	required_region_ptr<u8> m_chargen;
	memory_share_creator<u8> m_bankram;
	required_memory_bank m_rambank;
	required_ioport m_shift;
	output_finder<> m_errdisp;
	output_finder<4> m_leds;

	emu_timer *m_ctc_timer = nullptr;
	emu_timer *m_kbd_timer = nullptr;
	emu_timer *m_click_timer = nullptr;
	emu_timer *m_alarm_timer = nullptr;

	std::unique_ptr<u8[]> m_charram;
	std::unique_ptr<u8[]> m_attrram;
	std::unique_ptr<u8[]> m_softram;

	bool m_crt_select = false;
	u8 m_disk_control = 0;
	bool m_drq = false;
	u8 m_pio_pb = 0;
	u8 m_pio_pb_in = 0;
	bool m_prn_enable = false;
	u8 m_frame = 0;

	static constexpr unsigned KBD_FIFO_SIZE = 16;
	u8 m_kbd_fifo[KBD_FIFO_SIZE]{};
	bool m_kbd_fifo_repeat[KBD_FIFO_SIZE]{};
	u8 m_kbd_head = 0;
	u8 m_kbd_count = 0;
	u8 m_kbd_data = 0;
	u8 m_kbd_held = 0;
};


/***************************************************************************
    Memory
***************************************************************************/

void wang5503_state::mem_map(address_map &map)
{
	map(0x0000, 0x7fff).ram();
	map(0x8000, 0xbfff).bankrw(m_rambank);
	map(0x0000, 0xbfff).view(m_boot);
	m_boot[0](0x0000, 0xbfff).lr8(NAME([] () -> u8 { return 0x00; })); // NOPs
	map(0xc000, 0xffff).rw(FUNC(wang5503_state::upper_r), FUNC(wang5503_state::upper_w));
}

// the display RAM is packed so that columns 64-79 use the space left by rows 24-31
offs_t wang5503_state::cell_address(unsigned row, unsigned column)
{
	offs_t address = (column & 0x0f) | (BIT(row, 1, 2) << 4) | (BIT(row, 0) << 10);
	if (BIT(column, 6))
		address |= 0x300 | (BIT(row, 3, 2) << 6);
	else
		address |= (BIT(column, 4, 2) << 6) | (BIT(row, 3, 2) << 8);
	return address;
}

u8 wang5503_state::upper_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
	{
		m_maincpu->adjust_icount(-2); // two wait states
		if (!m_crt_select)
			m_boot.disable();
	}

	if (!m_crt_select)
		return m_bootrom[offset & 0x7ff];
	else if ((offset & 0x1800) == 0x1800)
		return 0xff; // soft character RAM is write only
	else
		return (BIT(offset, 13) ? m_charram : m_attrram)[cell_address(BIT(offset, 8, 5), offset & 0x7f)];
}

void wang5503_state::upper_w(offs_t offset, u8 data)
{
	m_maincpu->adjust_icount(-2);

	if (!m_crt_select)
		return;

	if ((offset & 0x1800) != 0x1800)
		(BIT(offset, 13) ? m_charram : m_attrram)[cell_address(BIT(offset, 8, 5), offset & 0x7f)] = data;
	else if (!BIT(offset, 13))
		m_softram[(offset & 0x7f) | (BIT(offset, 8, 3) << 7)] = data;
}

void wang5503_state::upper_select_w(u8 data)
{
	m_crt_select = BIT(data, 7);
}

void wang5503_state::ram_bank_w(u8 data)
{
	m_rambank->set_entry(data & 7);
}


/***************************************************************************
    I/O
***************************************************************************/

void wang5503_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map(0x00, 0x00).w(FUNC(wang5503_state::clicker_w));
	map(0x01, 0x01).w(FUNC(wang5503_state::alarm_w));
	map(0x03, 0x03).w(FUNC(wang5503_state::upper_select_w));
	map(0x05, 0x05).w(FUNC(wang5503_state::ram_bank_w));
	map(0x06, 0x06).w(FUNC(wang5503_state::ctc_reset_w));
	map(0x07, 0x07).portr("SW1");
	map(0x0a, 0x0a).rw(FUNC(wang5503_state::disk_control_r), FUNC(wang5503_state::disk_control_w));
	map(0x0b, 0x0b).rw(FUNC(wang5503_state::disk_data_r), FUNC(wang5503_state::disk_data_w));
	map(0x0c, 0x0c).r(m_fdc, FUNC(i8272a_device::msr_r));
	map(0x20, 0x23).r(m_ctc, FUNC(z80ctc_device::read)).w(FUNC(wang5503_state::ctc_w));
	map(0x30, 0x33).rw(m_pio, FUNC(z80pio_device::read), FUNC(z80pio_device::write));
	map(0x40, 0x4f).rw(m_vtac, FUNC(tms9927_device::read), FUNC(tms9927_device::write));
	map(0x50, 0x53).rw(m_prnpio, FUNC(z80pio_device::read), FUNC(z80pio_device::write));
	map(0x54, 0x54).w(FUNC(wang5503_state::panel_leds_w));
	map(0x58, 0x5b).w(FUNC(wang5503_state::motor_w));
	map(0x5c, 0x5c).w(FUNC(wang5503_state::printer_control_w));
	map(0x5f, 0x5f).w(FUNC(wang5503_state::error_display_w));
}

void wang5503_state::ctc_reset_w(u8 data)
{
	m_ctc->reset();
}

/*
    A CTC timer starts on T2 of the machine cycle after the one that loads the
    time constant, and INT is asserted more than a clock after the zero count.
    The self test depends on that: it counts timer interrupts in a delay loop
    and expects exactly 0x44 (mod 0x100), but the interrupt routine changes the
    flags, so any interrupt taken between DEC D and JR NZ alters the length of
    the loop. With two wait states per PROM access the count is only right if
    the first period starts 3 or 4 clocks after the end of the OUT instruction,
    that is 7 or 8 after the write as seen by this handler.
*/
void wang5503_state::ctc_w(offs_t offset, u8 data)
{
	m_ctc_timer->adjust(m_maincpu->clocks_to_attotime(15) / 2, (offset << 8) | data);
}

TIMER_CALLBACK_MEMBER(wang5503_state::ctc_write_deferred)
{
	m_ctc->write(param >> 8, param & 0xff);
}

// both sounds are sent to the speaker in the keyboard
void wang5503_state::clicker_w(u8 data)
{
	m_clicker->level_w(1);
	m_click_timer->adjust(attotime::from_msec(2));
}

TIMER_CALLBACK_MEMBER(wang5503_state::click_end)
{
	m_clicker->level_w(0);
}

void wang5503_state::alarm_w(u8 data)
{
	m_beeper->set_state(1);
	m_alarm_timer->adjust(attotime::from_msec(74)); // 220K, 1uF
}

TIMER_CALLBACK_MEMBER(wang5503_state::alarm_end)
{
	m_beeper->set_state(0);
}


/***************************************************************************
    Floppy disk
***************************************************************************/

u8 wang5503_state::disk_control_r()
{
	return m_disk_control;
}

void wang5503_state::disk_control_w(u8 data)
{
	// 7,6: door lock 0,1  5: FDC reset  4: terminal count  3,2: motor on 0,1
	m_disk_control = data;

	for (int i = 0; i < 2; i++)
		if (floppy_image_device *const floppy = m_floppy[i]->get_device())
			floppy->mon_w(!BIT(data, 3 - i));

	m_fdc->tc_w(BIT(data, 4));
	m_fdc->reset_w(BIT(data, 5));
}

// a data request also asserts DACK for the next access
void wang5503_state::fdc_drq_w(int state)
{
	m_drq = state;
	pio_pb_in(6, state);
}

u8 wang5503_state::disk_data_r()
{
	if (machine().side_effects_disabled())
		return 0xff;

	return m_drq ? m_fdc->dma_r() : m_fdc->fifo_r();
}

void wang5503_state::disk_data_w(u8 data)
{
	if (m_drq)
		m_fdc->dma_w(data);
	else
		m_fdc->fifo_w(data);
}


/***************************************************************************
    Keyboard
***************************************************************************/

/*
    Characters are sent as 7 bits of key position and one of shift. For the
    keys that repeat, the keyboard then keeps the data line low as long as
    the key is down, and the CPU sees that on bit 0 of the PIO port B.
    Bit 1 of the same port is sent to the keyboard as a strobe.
*/

void wang5503_state::queue_key(u8 code, bool repeat)
{
	if (m_kbd_count >= KBD_FIFO_SIZE)
		return;

	const unsigned pos = (m_kbd_head + m_kbd_count++) % KBD_FIFO_SIZE;
	m_kbd_fifo[pos] = code;
	m_kbd_fifo_repeat[pos] = repeat;
	if (m_kbd_timer->remaining().is_never())
		m_kbd_timer->adjust(attotime::from_msec(1));
}

void wang5503_state::set_repeat(int state)
{
	pio_pb_in(0, state);
}

TIMER_CALLBACK_MEMBER(wang5503_state::kbd_tick)
{
	if (!m_kbd_count)
		return;

	m_kbd_data = m_kbd_fifo[m_kbd_head];
	const bool repeat = m_kbd_fifo_repeat[m_kbd_head];
	m_kbd_head = (m_kbd_head + 1) % KBD_FIFO_SIZE;
	m_kbd_count--;

	LOGKBD("keyboard data %02x\n", m_kbd_data);
	m_pio->strobe_a(0);
	m_pio->strobe_a(1);
	set_repeat(repeat && m_kbd_held == (m_kbd_data & 0x7f));

	// the UART can't take another character for about 11 ms (100K, 0.33uF)
	m_kbd_timer->adjust(attotime::from_msec(15));
}

INPUT_CHANGED_MEMBER(wang5503_state::key_changed)
{
	const u8 code = param & 0x7f;
	const bool repeat = (code & 0x78) == 0x28; // cursor, space, backspace, period, hyphen

	if (newval)
	{
		m_kbd_held = code;
		set_repeat(0);
		queue_key(code | (m_shift->read() ? 0x80 : 0x00), repeat);
	}
	else if (m_kbd_held == code)
	{
		m_kbd_held = 0;
		set_repeat(0);
	}
}

// 0: repeat key down, 6: disk data request, 7: disk interrupt
void wang5503_state::pio_pb_in(int bit, int state)
{
	m_pio_pb_in = (m_pio_pb_in & ~(1 << bit)) | (state << bit);
	m_pio->port_b_write(m_pio_pb_in);
}

void wang5503_state::pio_pb_w(u8 data)
{
	if (BIT(data & ~m_pio_pb, 1))
	{
		LOGKBD("keyboard strobe\n");
		queue_key(0x00, false);
	}
	m_pio_pb = data;
}


/***************************************************************************
    Printer
***************************************************************************/

u8 wang5503_state::printer_sensors_r()
{
	return 0xff;
}

u8 wang5503_state::printer_panel_r()
{
	return m_prn_enable ? 0xff : 0x7f;
}

void wang5503_state::panel_leds_w(u8 data)
{
	for (int i = 0; i < 4; i++)
		m_leds[i] = BIT(data, i);
}

void wang5503_state::motor_w(offs_t offset, u8 data)
{
	LOGPRINTER("%s: motor %u = %02x\n", machine().describe_context(), offset, data);
}

void wang5503_state::printer_control_w(u8 data)
{
	LOGPRINTER("%s: printer control %02x\n", machine().describe_context(), data);
	m_prn_enable = BIT(data, 5);
	m_prnpio->port_b_write(printer_panel_r());
}

void wang5503_state::error_display_w(u8 data)
{
	m_errdisp = bitswap<8>(~data, 7, 5, 1, 2, 3, 4, 6, 0);
}


/***************************************************************************
    Video
***************************************************************************/

void wang5503_state::palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(0x00, 0x00, 0x00));
	palette.set_pen_color(1, rgb_t(0x20, 0xb0, 0x80)); // normal
	palette.set_pen_color(2, rgb_t(0x40, 0xff, 0xc0)); // high intensity
	palette.set_pen_color(3, rgb_t(0x18, 0x80, 0x60)); // reverse
	palette.set_pen_color(4, rgb_t(0x20, 0xb0, 0x80)); // reverse, high intensity
	palette.set_pen_color(5, rgb_t(0x18, 0x88, 0x60)); // one-dot gap, normal
	palette.set_pen_color(6, rgb_t(0x34, 0xd8, 0xa0)); // one-dot gap, high intensity
}

u32 wang5503_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);
	if (m_vtac->screen_reset())
		return 0;

	rectangle cursor;
	const bool cursor_on = m_vtac->cursor_bounds(cursor) && (m_frame & 0x30);

	for (int y = cliprect.top(); y <= std::min(cliprect.bottom(), 24 * 11 - 1); y++)
	{
		const unsigned row = (y / 11 + m_vtac->upscroll_offset()) % 24;
		const unsigned line = y % 11;

		for (int column = 0; column < 80; column++)
		{
			const offs_t cell = cell_address(row, column);
			const u8 code = m_charram[cell];
			const u8 attr = m_attrram[cell];

			// bit 8 is the leftmost dot
			u16 dots = 0;

			const u8 charline = (line + 13 + ((attr & ATTR_DOWN) ? 0 : 1) + ((attr & ATTR_UP) ? 2 : 0)) & 0x0f;
			if (charline < 8)
				dots = BIT(code, 7) ? m_softram[(code & 0x7f) | (charline << 7)] : m_chargen[(code << 3) | charline];

			// line graphics
			const bool under = (attr & ATTR_UNDER) && line == 10;
			const bool left = under || ((attr & ATTR_LEFT) && line == 0);
			const bool right = under || ((attr & ATTR_RIGHT) && line == 0);
			if (left)
				dots |= 0x1f0;
			if (right)
				dots |= 0x01f;
			if (attr & ATTR_STEM)
				dots |= 0x010;

			const bool in_cursor = cursor_on && line >= 9 && cursor.contains(column * 9, y);
			if (in_cursor)
				dots = 0x1ff;

			const bool bright = (attr & ATTR_INTEN) || in_cursor;
			u16 pen = bright ? 2 : 1;
			u16 gaps = 0;
			if (attr & ATTR_REV)
			{
				// dots are stretched in reverse video
				dots = ~(dots | (dots >> 1));
				pen = bright ? 4 : 3;
			}
			else
			{
				// The character generator draws horizontal strokes with every other dot. There's no
				// dot stretching here, but the monitor is too slow to show the gaps between them.
				gaps = ~dots & (dots << 1) & (dots >> 1);
			}

			for (int x = 0; x < 9; x++)
			{
				if (!cliprect.contains(column * 9 + x, y))
					continue;

				if (BIT(dots, 8 - x))
					bitmap.pix(y, column * 9 + x) = pen;
				else if (BIT(gaps, 8 - x))
					bitmap.pix(y, column * 9 + x) = bright ? 6 : 5;
			}
		}
	}

	return 0;
}

void wang5503_state::vsync_w(int state)
{
	m_ctc->trg2(state);
	if (state)
		m_frame++;
}


/***************************************************************************
    Machine
***************************************************************************/

void wang5503_state::machine_start()
{
	m_charram = make_unique_clear<u8[]>(0x800);
	m_attrram = make_unique_clear<u8[]>(0x800);
	m_softram = make_unique_clear<u8[]>(0x400);

	m_rambank->configure_entries(0, 8, m_bankram.target(), 0x4000);

	m_ctc_timer = timer_alloc(FUNC(wang5503_state::ctc_write_deferred), this);
	m_kbd_timer = timer_alloc(FUNC(wang5503_state::kbd_tick), this);
	m_click_timer = timer_alloc(FUNC(wang5503_state::click_end), this);
	m_alarm_timer = timer_alloc(FUNC(wang5503_state::alarm_end), this);

	save_pointer(NAME(m_charram), 0x800);
	save_pointer(NAME(m_attrram), 0x800);
	save_pointer(NAME(m_softram), 0x400);
	save_item(NAME(m_crt_select));
	save_item(NAME(m_disk_control));
	save_item(NAME(m_drq));
	save_item(NAME(m_pio_pb));
	save_item(NAME(m_pio_pb_in));
	save_item(NAME(m_prn_enable));
	save_item(NAME(m_frame));
	save_item(NAME(m_kbd_fifo));
	save_item(NAME(m_kbd_fifo_repeat));
	save_item(NAME(m_kbd_head));
	save_item(NAME(m_kbd_count));
	save_item(NAME(m_kbd_data));
	save_item(NAME(m_kbd_held));
}

void wang5503_state::machine_reset()
{
	m_boot.select(0);
	m_crt_select = false;
	m_rambank->set_entry(0);
	m_drq = false;
	m_pio_pb = 0;
	m_kbd_count = 0;
	m_kbd_held = 0;
	m_kbd_timer->adjust(attotime::never);

	disk_control_w(0);
	panel_leds_w(0);
	error_display_w(0);
	printer_control_w(0);
}


/***************************************************************************
    Inputs
***************************************************************************/

#define WW_KEY(bit, code) \
	PORT_BIT(1U << (bit), IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(wang5503_state::key_changed), code)

static INPUT_PORTS_START( wang5503 )
	PORT_START("SW1")
	PORT_DIPNAME(0x07, 0x03, "Paged RAM") PORT_DIPLOCATION("SW1:1,2,3")
	PORT_DIPSETTING(   0x03, "64K (standard)")
	PORT_DIPSETTING(   0x07, "128K")
	PORT_DIPNAME(0x08, 0x00, "Disk Drives") PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(   0x00, "1")
	PORT_DIPSETTING(   0x08, "2")
	PORT_DIPUNKNOWN_DIPLOC(0x10, 0x00, "SW1:5")
	PORT_DIPUNKNOWN_DIPLOC(0x20, 0x00, "SW1:6")
	PORT_DIPUNKNOWN_DIPLOC(0x40, 0x00, "SW1:7")
	PORT_DIPUNKNOWN_DIPLOC(0x80, 0x00, "SW1:8")

	PORT_START("SHIFT")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Shift") PORT_CODE(KEYCODE_LSHIFT) PORT_CODE(KEYCODE_RSHIFT) PORT_CHAR(UCHAR_SHIFT_1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Lock") PORT_CODE(KEYCODE_CAPSLOCK) PORT_CHAR(UCHAR_MAMEKEY(CAPSLOCK)) PORT_TOGGLE

	PORT_START("KEYS0")
	WW_KEY( 0, 0x7e) PORT_NAME("Indent")        PORT_CODE(KEYCODE_F1)  PORT_CHAR(UCHAR_MAMEKEY(F1))
	WW_KEY( 1, 0x7d) PORT_NAME("Page")          PORT_CODE(KEYCODE_F2)  PORT_CHAR(UCHAR_MAMEKEY(F2))
	WW_KEY( 2, 0x7c) PORT_NAME("Center")        PORT_CODE(KEYCODE_F3)  PORT_CHAR(UCHAR_MAMEKEY(F3))
	WW_KEY( 3, 0x7b) PORT_NAME("Dec Tab")       PORT_CODE(KEYCODE_F4)  PORT_CHAR(UCHAR_MAMEKEY(F4))
	WW_KEY( 4, 0x7a) PORT_NAME("Format")        PORT_CODE(KEYCODE_F5)  PORT_CHAR(UCHAR_MAMEKEY(F5))
	WW_KEY( 5, 0x79) PORT_NAME("Merge")         PORT_CODE(KEYCODE_F6)  PORT_CHAR(UCHAR_MAMEKEY(F6))
	WW_KEY( 6, 0x78) PORT_NAME("Note")          PORT_CODE(KEYCODE_F7)  PORT_CHAR(UCHAR_MAMEKEY(F7))
	WW_KEY( 7, 0x77) PORT_NAME("Stop")          PORT_CODE(KEYCODE_F8)  PORT_CHAR(UCHAR_MAMEKEY(F8))
	WW_KEY( 8, 0x76) PORT_NAME("Search")        PORT_CODE(KEYCODE_F9)  PORT_CHAR(UCHAR_MAMEKEY(F9))
	WW_KEY( 9, 0x75) PORT_NAME("Replace")       PORT_CODE(KEYCODE_F10) PORT_CHAR(UCHAR_MAMEKEY(F10))
	WW_KEY(10, 0x74) PORT_NAME("Copy")          PORT_CODE(KEYCODE_F11) PORT_CHAR(UCHAR_MAMEKEY(F11))
	WW_KEY(11, 0x73) PORT_NAME("Move")          PORT_CODE(KEYCODE_F12) PORT_CHAR(UCHAR_MAMEKEY(F12))
	WW_KEY(12, 0x72) PORT_NAME("Command")       PORT_CODE(KEYCODE_LCONTROL) PORT_CHAR(UCHAR_MAMEKEY(LCONTROL))
	WW_KEY(13, 0x71) PORT_NAME(u8"Super/Subscript (\u2191\u2193)") PORT_CODE(KEYCODE_7_PAD) PORT_CHAR(UCHAR_MAMEKEY(7_PAD))
	WW_KEY(14, 0x70) PORT_NAME("Underscore (blank key)") PORT_CODE(KEYCODE_8_PAD) PORT_CHAR(UCHAR_MAMEKEY(8_PAD))
	WW_KEY(15, 0x11) PORT_NAME("Go To Page")    PORT_CODE(KEYCODE_HOME) PORT_CHAR(UCHAR_MAMEKEY(HOME))
	WW_KEY(16, 0x12) PORT_NAME("Cancel")        PORT_CODE(KEYCODE_ESC)  PORT_CHAR(UCHAR_MAMEKEY(ESC))

	PORT_START("KEYS1")
	WW_KEY( 0, 0x6e) PORT_CODE(KEYCODE_1) PORT_CHAR('1') PORT_CHAR('!')
	WW_KEY( 1, 0x6d) PORT_CODE(KEYCODE_2) PORT_CHAR('2') PORT_CHAR('@')
	WW_KEY( 2, 0x6c) PORT_CODE(KEYCODE_3) PORT_CHAR('3') PORT_CHAR('#')
	WW_KEY( 3, 0x6b) PORT_CODE(KEYCODE_4) PORT_CHAR('4') PORT_CHAR('$')
	WW_KEY( 4, 0x6a) PORT_CODE(KEYCODE_5) PORT_CHAR('5') PORT_CHAR('%')
	WW_KEY( 5, 0x69) PORT_CODE(KEYCODE_6) PORT_CHAR('6') PORT_CHAR(0xa2)
	WW_KEY( 6, 0x68) PORT_CODE(KEYCODE_7) PORT_CHAR('7') PORT_CHAR('&')
	WW_KEY( 7, 0x67) PORT_CODE(KEYCODE_8) PORT_CHAR('8') PORT_CHAR('*')
	WW_KEY( 8, 0x66) PORT_CODE(KEYCODE_9) PORT_CHAR('9') PORT_CHAR('(')
	WW_KEY( 9, 0x65) PORT_CODE(KEYCODE_0) PORT_CHAR('0') PORT_CHAR(')')
	WW_KEY(10, 0x2f) PORT_CODE(KEYCODE_MINUS) PORT_CHAR('-') PORT_CHAR('_')
	WW_KEY(11, 0x64) PORT_CODE(KEYCODE_EQUALS) PORT_CHAR('=') PORT_CHAR('+')
	WW_KEY(12, 0x2b) PORT_NAME("Backspace") PORT_CODE(KEYCODE_BACKSPACE) PORT_CHAR(8)
	WW_KEY(13, 0x53) PORT_NAME("Execute")         PORT_CODE(KEYCODE_ENTER_PAD) PORT_CODE(KEYCODE_END) PORT_CHAR(UCHAR_MAMEKEY(END))
	WW_KEY(14, 0x62) PORT_NAME("Insert")          PORT_CODE(KEYCODE_INSERT) PORT_CHAR(UCHAR_MAMEKEY(INSERT))
	WW_KEY(15, 0x61) PORT_NAME("Previous Screen") PORT_CODE(KEYCODE_PGUP) PORT_CHAR(UCHAR_MAMEKEY(PGUP))

	PORT_START("KEYS2")
	WW_KEY( 0, 0x6f) PORT_NAME("Tab") PORT_CODE(KEYCODE_TAB) PORT_CHAR(9)
	WW_KEY( 1, 0x5f) PORT_CODE(KEYCODE_Q) PORT_CHAR('q') PORT_CHAR('Q')
	WW_KEY( 2, 0x5e) PORT_CODE(KEYCODE_W) PORT_CHAR('w') PORT_CHAR('W')
	WW_KEY( 3, 0x5d) PORT_CODE(KEYCODE_E) PORT_CHAR('e') PORT_CHAR('E')
	WW_KEY( 4, 0x5c) PORT_CODE(KEYCODE_R) PORT_CHAR('r') PORT_CHAR('R')
	WW_KEY( 5, 0x5b) PORT_CODE(KEYCODE_T) PORT_CHAR('t') PORT_CHAR('T')
	WW_KEY( 6, 0x5a) PORT_CODE(KEYCODE_Y) PORT_CHAR('y') PORT_CHAR('Y')
	WW_KEY( 7, 0x59) PORT_CODE(KEYCODE_U) PORT_CHAR('u') PORT_CHAR('U')
	WW_KEY( 8, 0x58) PORT_CODE(KEYCODE_I) PORT_CHAR('i') PORT_CHAR('I')
	WW_KEY( 9, 0x57) PORT_CODE(KEYCODE_O) PORT_CHAR('o') PORT_CHAR('O')
	WW_KEY(10, 0x56) PORT_CODE(KEYCODE_P) PORT_CHAR('p') PORT_CHAR('P')
	WW_KEY(11, 0x55) PORT_CODE(KEYCODE_OPENBRACE) PORT_CHAR('[') PORT_CHAR(']')
	WW_KEY(12, 0x54) PORT_NAME("GL") PORT_CODE(KEYCODE_CLOSEBRACE)
	WW_KEY(13, 0x52) PORT_NAME("Delete")      PORT_CODE(KEYCODE_DEL)  PORT_CHAR(UCHAR_MAMEKEY(DEL))
	WW_KEY(14, 0x51) PORT_NAME("Next Screen") PORT_CODE(KEYCODE_PGDN) PORT_CHAR(UCHAR_MAMEKEY(PGDN))

	PORT_START("KEYS3")
	WW_KEY( 0, 0x4f) PORT_CODE(KEYCODE_A) PORT_CHAR('a') PORT_CHAR('A')
	WW_KEY( 1, 0x4e) PORT_CODE(KEYCODE_S) PORT_CHAR('s') PORT_CHAR('S')
	WW_KEY( 2, 0x4d) PORT_CODE(KEYCODE_D) PORT_CHAR('d') PORT_CHAR('D')
	WW_KEY( 3, 0x4c) PORT_CODE(KEYCODE_F) PORT_CHAR('f') PORT_CHAR('F')
	WW_KEY( 4, 0x4b) PORT_CODE(KEYCODE_G) PORT_CHAR('g') PORT_CHAR('G')
	WW_KEY( 5, 0x4a) PORT_CODE(KEYCODE_H) PORT_CHAR('h') PORT_CHAR('H')
	WW_KEY( 6, 0x49) PORT_CODE(KEYCODE_J) PORT_CHAR('j') PORT_CHAR('J')
	WW_KEY( 7, 0x48) PORT_CODE(KEYCODE_K) PORT_CHAR('k') PORT_CHAR('K')
	WW_KEY( 8, 0x47) PORT_CODE(KEYCODE_L) PORT_CHAR('l') PORT_CHAR('L')
	WW_KEY( 9, 0x46) PORT_CODE(KEYCODE_COLON) PORT_CHAR(';') PORT_CHAR(':')
	WW_KEY(10, 0x45) PORT_CODE(KEYCODE_QUOTE) PORT_CHAR('\'') PORT_CHAR('"')
	WW_KEY(11, 0x44) PORT_NAME("Return") PORT_CODE(KEYCODE_ENTER) PORT_CHAR(13)
	WW_KEY(12, 0x3f) PORT_CODE(KEYCODE_Z) PORT_CHAR('z') PORT_CHAR('Z')
	WW_KEY(13, 0x3e) PORT_CODE(KEYCODE_X) PORT_CHAR('x') PORT_CHAR('X')
	WW_KEY(14, 0x3d) PORT_CODE(KEYCODE_C) PORT_CHAR('c') PORT_CHAR('C')
	WW_KEY(15, 0x3c) PORT_CODE(KEYCODE_V) PORT_CHAR('v') PORT_CHAR('V')
	WW_KEY(16, 0x3b) PORT_CODE(KEYCODE_B) PORT_CHAR('b') PORT_CHAR('B')
	WW_KEY(17, 0x3a) PORT_CODE(KEYCODE_N) PORT_CHAR('n') PORT_CHAR('N')
	WW_KEY(18, 0x39) PORT_CODE(KEYCODE_M) PORT_CHAR('m') PORT_CHAR('M')
	WW_KEY(19, 0x38) PORT_CODE(KEYCODE_COMMA) PORT_CHAR(',')
	WW_KEY(20, 0x2a) PORT_CODE(KEYCODE_STOP) PORT_CHAR('.')
	WW_KEY(21, 0x37) PORT_CODE(KEYCODE_SLASH) PORT_CHAR('/') PORT_CHAR('?')
	WW_KEY(22, 0x2c) PORT_NAME("Space") PORT_CODE(KEYCODE_SPACE) PORT_CHAR(' ')
	WW_KEY(23, 0x29) PORT_NAME("Cursor North") PORT_CODE(KEYCODE_UP)    PORT_CHAR(UCHAR_MAMEKEY(UP))
	WW_KEY(24, 0x28) PORT_NAME("Cursor South") PORT_CODE(KEYCODE_DOWN)  PORT_CHAR(UCHAR_MAMEKEY(DOWN))
	WW_KEY(25, 0x2d) PORT_NAME("Cursor West") PORT_CODE(KEYCODE_LEFT)  PORT_CHAR(UCHAR_MAMEKEY(LEFT))
	WW_KEY(26, 0x2e) PORT_NAME("Cursor East") PORT_CODE(KEYCODE_RIGHT) PORT_CHAR(UCHAR_MAMEKEY(RIGHT))
INPUT_PORTS_END


/***************************************************************************
    Machine configuration
***************************************************************************/

const z80_daisy_config daisy_chain[] =
{
	{ "ctc" },
	{ "pio" },
	{ "prnpio" },
	{ nullptr }
};

void wang5503_floppies(device_slot_interface &device)
{
	device.option_add("525dd", FLOPPY_525_DD);
}

void wang5503_floppy_formats(format_registration &fr)
{
	fr.add_mfm_containers();
	fr.add(FLOPPY_2D_FORMAT);
}

void wang5503_state::wang5503(machine_config &config)
{
	constexpr XTAL MASTER_CLOCK = 16_MHz_XTAL;

	Z80(config, m_maincpu, MASTER_CLOCK / 4);
	m_maincpu->set_addrmap(AS_PROGRAM, &wang5503_state::mem_map);
	m_maincpu->set_addrmap(AS_IO, &wang5503_state::io_map);
	m_maincpu->set_daisy_config(daisy_chain);

	Z80CTC(config, m_ctc, MASTER_CLOCK / 4);
	m_ctc->intr_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);

	Z80PIO(config, m_pio, MASTER_CLOCK / 4);
	m_pio->out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	m_pio->in_pa_callback().set([this] () { return m_kbd_data; });
	m_pio->in_pb_callback().set([this] () { return m_pio_pb_in; });
	m_pio->out_pb_callback().set(FUNC(wang5503_state::pio_pb_w));

	Z80PIO(config, m_prnpio, MASTER_CLOCK / 4);
	m_prnpio->out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	m_prnpio->in_pa_callback().set(FUNC(wang5503_state::printer_sensors_r));
	m_prnpio->in_pb_callback().set(FUNC(wang5503_state::printer_panel_r));

	// ready is tied high
	I8272A(config, m_fdc, MASTER_CLOCK / 4, false);
	m_fdc->intrq_wr_callback().set([this] (int state) { pio_pb_in(7, state); });
	m_fdc->drq_wr_callback().set(FUNC(wang5503_state::fdc_drq_w));
	FLOPPY_CONNECTOR(config, m_floppy[0], wang5503_floppies, nullptr, wang5503_floppy_formats).enable_sound(true);
	FLOPPY_CONNECTOR(config, m_floppy[1], wang5503_floppies, "525dd", wang5503_floppy_formats).enable_sound(true);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(MASTER_CLOCK, 900, 0, 720, 296, 0, 264);
	screen.set_screen_update(FUNC(wang5503_state::screen_update));
	screen.set_palette("palette");
	PALETTE(config, "palette", FUNC(wang5503_state::palette), 7);

	TMS9927(config, m_vtac, MASTER_CLOCK / 9);
	m_vtac->set_char_width(9);
	m_vtac->set_screen("screen");
	m_vtac->vsyn_callback().set(FUNC(wang5503_state::vsync_w));

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beeper, 1000).add_route(ALL_OUTPUTS, "mono", 0.50);
	SPEAKER_SOUND(config, m_clicker).add_route(ALL_OUTPUTS, "mono", 0.25);

	config.set_default_layout(layout_wang5503);

	SOFTWARE_LIST(config, "flop_list").set_original("wang5503_flop");
}


/***************************************************************************
    ROM definitions
***************************************************************************/

ROM_START( wang5503 )
	ROM_REGION(0x0800, "maincpu", 0)
	ROM_LOAD("d2716.l59", 0x0000, 0x0800, CRC(6485612e) SHA1(a5b9aa4193432099f216d5352e378c020c5ee7b7))

	ROM_REGION(0x0400, "chargen", 0)
	ROM_LOAD("378-3035-r1.l42", 0x0000, 0x0400, CRC(4c24dcef) SHA1(976cb96ec72bad4efbf369fbc9ff56d2ffa88ee6))
ROM_END

} // anonymous namespace


//    YEAR  NAME      PARENT  COMPAT  MACHINE   INPUT     CLASS           INIT        COMPANY              FULLNAME                 FLAGS
COMP( 1981, wang5503, 0,      0,      wang5503, wang5503, wang5503_state, empty_init, "Wang Laboratories", "Wangwriter (5503)", MACHINE_NOT_WORKING | MACHINE_NODEVICE_PRINTER | MACHINE_SUPPORTS_SAVE )
