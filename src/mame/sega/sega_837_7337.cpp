// license:BSD-3-Clause
// copyright-holders:Craig Walker
/***************************************************************************

    Sega 837-7337 "Video & Drive" board

    Fitted in the attendant's tower of the R360 cabinet (G-LOC R360,
    Wing War R360).  It drives the attendant's monitor, reads the
    cabinet safety switches and controls the pitch and roll servo drives.

    Hardware (from PCB photos and the program ROMs):
      2 x NEC D70008AC-8 (Z80), 32 MHz master oscillator
      Yamaha V9958, 21.477 MHz
      NEC uPD23C1000 kanji ROM (IC53, 16x16 JIS level 1)
      2 x NEC uPD4701A encoder counters (pitch position, pitch and roll motor encoders)
      Sega 315-5338 I/O (non-A; emulated with the 315-5338A device, whose
        parallel ports match - its serial side is handled here instead),
      2 x NEC D8255AC-2, 8253 timer, 8251 USART
      93C46 EEPROM (IC55)
      2 x DAC1022 / AD7520 10-bit DACs -> pitch and roll servo speed, 4 x 8-bit DACs
      7 x PEEL 18CV8 (315-5434-01 to -07)

    Video CPU (EPR-13822 / EPR-13317 at IC22)
      0000-7fff  ROM
      8000-80ff  V9958 (A6-A7 select the port)
      8100-817f  kanji ROM window (write: 8100 = JIS low, 8101 = JIS high)
      8200       w  bank? (used with reads from 6000)
      8300       rw 93C46 EEPROM (bit 3 CLK, bit 5 DI/DO, bit 6 CS)
      8c00       w  ?
      e000-efff  RAM
      f000-ffff  RAM shared with the motion CPU (b000-bfff there)

    Motion CPU (EPR-13821A / EPR-13316 at IC27)
      0000-7fff  ROM
      8000-8003  uPD4701 #1 (X: pitch absolute position, 12 bits)
      8100-8103  uPD4701 #2 (X: pitch motor encoder, Y: roll motor encoder)
      8200       r  coarse pitch position (8 bits)
      8300-8303  w  8-bit DACs ("8BIT CH0-3" on the D/A test screen)
      8500       w  IRQ acknowledge
      8600, 8700, 8f02  w ?
      8800-880f  315-5338 I/O
                   port E (8804): attendant panel 0 COIN1 1 EMG.P 2 TESTP 3 SERVP 4 UP 5 DOWN 6 RIGHT 7 LEFT
                   port F (8805): attendant panel 0 ENT 1 COIN2 2 KEY 3 DOOR 4 MAT A 5 MAT B 6 MAT STEP
                   (all active low; names from the firmware's INPUT TEST screen)
                   port D (out): bit 0 pitch servo on, bit 3 ?
                   port G (in): bit 3 thermal switch, bit 4 pitch servo status (low = on)
                   port B: ?
                   8809/880a/880c/880d: serial link to a remote I/O chip in the cockpit
                   (through the slip ring); 8xh = read remote port x, 0xh = write remote port x
      8900-8903  8253 timer: ch0 -> RST 20h, ch1 -> RST 28h, ch2 -> 8251 clock
      8a00-8a03  8255 #0: game board link (port A out: status, port B in: commands)
      8b00-8b03  8255 #1
      8c00-8c01  8251 USART
      b000-bfff  RAM shared with the video CPU
      e000-ffff  RAM
      I/O 80h, 90h  10-bit motor DACs; OUT (C),r puts bits 8-9 on A8-A9
      Interrupt mode 0: RST 20h (main, ~244 Hz, ack at 8500), RST 28h (cockpit poll, ~122 Hz)

    Cockpit remote I/O, as the firmware reads it (RST 28h handler at 031eh):
      remote port 2: bits 0,2 = slot (slot = b0 << 1 | b2), bits 4-7 = joystick nibble
                     when bit 2 is set (index = bits 0-1: 0 = VOL X, 1 = VOL Y)
      remote port 3: data for that slot (active low)
        slot 0: 0 SHOT2 2 S.BAR 3 BM (beam sensor, active high)
        slot 1: roll absolute position bits 0-7
        slot 2: 0-3 roll position bits 8-11, 4 roll servo alarm, 5 roll servo on
        slot 3: 0 EMG.R 1 BACLL 2 BACLR 3 FITSW 4 TESTR 5 SERVR 6 START 7 SHOT1
      remote port 7: coarse roll position (8 bits)
      remote port 0: bit 0 toggles every poll, bit 2 roll servo on
      remote port 1: cockpit outputs (seatbelt, buckle lock, warning lamp/buzzer, start lamp)

    TODO:
      - everything marked '?' above
      - cockpit outputs (remote port 1) and lamps as MAME outputs
      - gravity / trim-pot offset in the platform model; real speeds and gear ratios

***************************************************************************/

#include "emu.h"
#include "sega_837_7337.h"

#define LOG_UNKNOWN (1U << 1)
#define LOG_DAC     (1U << 2)
#define LOG_LINK    (1U << 3)

#define VERBOSE (0)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(SEGA_837_7337, sega_837_7337_device, "sega_837_7337", "Sega 837-7337 Video & Drive board")

sega_837_7337_device::sega_837_7337_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, SEGA_837_7337, tag, owner, clock),
	m_videocpu(*this, "videocpu"),
	m_motioncpu(*this, "motioncpu"),
	m_vdp(*this, "vdp"),
	m_eeprom(*this, "eeprom"),
	m_io(*this, "io"),
	m_pit(*this, "pit"),
	m_ppi(*this, "ppi%u", 0U),
	m_usart(*this, "usart"),
	m_kanji(*this, "kanji"),
	m_shared_ram(*this, "shared_ram"),
	m_io_g(*this, "IO_G"),
	m_cockpit(*this, "COCKPIT%u", 0U),
	m_cockpit_vol(*this, "VOL_%c", 'X')
{
}


//**************************************************************************
//  VIDEO CPU
//**************************************************************************

void sega_837_7337_device::video_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("videocpu", 0);
	map(0x8000, 0x80ff).lrw8(
			NAME([this] (offs_t offset) { return m_vdp->read(offset >> 6); }),
			NAME([this] (offs_t offset, u8 data) { m_vdp->write(offset >> 6, data); }));
	map(0x8100, 0x817f).rw(FUNC(sega_837_7337_device::kanji_r), FUNC(sega_837_7337_device::kanji_w));
	map(0x8200, 0x8200).w(FUNC(sega_837_7337_device::video_bank_w));
	map(0x8300, 0x8300).rw(FUNC(sega_837_7337_device::video_eeprom_r), FUNC(sega_837_7337_device::video_eeprom_w));
	map(0x8c00, 0x8c00).w(FUNC(sega_837_7337_device::video_8c00_w));
	map(0xe000, 0xefff).ram();
	map(0xf000, 0xffff).ram().share(m_shared_ram);
}

// The kanji ROM holds 16x16 1bpp glyphs (32 bytes each), JIS level 1:
//   non-kanji rows 21-27: glyph = (lo >> 5) << 8 | (hi & 7) << 5 | (lo & 0x1f)
//   kanji rows 30-4f:     glyph = (lo >> 5) << 10 | (hi - 0x30) << 5 | (lo & 0x1f)
// The video CPU converts Shift-JIS to that layout itself (routine at 0538h), so the
// 16-bit latch is wired straight to the ROM address lines:
//   glyph A0-A4 = latch 0-4, A5 = latch 7, A6-A9 = latch 8-11, A10-A11 = latch 5-6
// The window returns the glyph expanded to 4bpp (Graphic 6 mode, 2 pixels per byte):
//   A2-A5 = row, A1 A6 A0 = pixel pair (0-7, left to right)
u8 sega_837_7337_device::kanji_r(offs_t offset)
{
	const u16 v = m_kanji_code;
	const u32 glyph = (v & 0x1f) | BIT(v, 7) << 5 | ((v >> 8) & 0x0f) << 6 | ((v >> 5) & 3) << 10;

	const unsigned row = (offset >> 2) & 0x0f;
	const unsigned pair = BIT(offset, 1) << 2 | BIT(offset, 6) << 1 | BIT(offset, 0);
	const u8 bits = m_kanji[(glyph * 32 + row * 2 + (pair >> 2)) & (m_kanji.length() - 1)];
	const unsigned shift = 6 - (pair & 3) * 2;

	return (BIT(bits, shift + 1) ? 0xf0 : 0x00) | (BIT(bits, shift) ? 0x0f : 0x00);
}

void sega_837_7337_device::kanji_w(offs_t offset, u8 data)
{
	if (offset & 1)
		m_kanji_code = (m_kanji_code & 0x00ff) | (data << 8);
	else
		m_kanji_code = (m_kanji_code & 0xff00) | data;
}

void sega_837_7337_device::video_bank_w(u8 data)
{
	LOGMASKED(LOG_UNKNOWN, "video: bank (8200) = %02x\n", data);
	m_video_bank = data;
}

u8 sega_837_7337_device::video_eeprom_r()
{
	// bit 5 = DO, rest unknown
	return (m_eeprom_latch & ~0x20) | (m_eeprom->do_read() ? 0x20 : 0x00);
}

void sega_837_7337_device::video_eeprom_w(u8 data)
{
	m_eeprom_latch = data;
	m_eeprom->di_write(BIT(data, 5));
	m_eeprom->cs_write(BIT(data, 6));
	m_eeprom->clk_write(BIT(data, 3));
}

void sega_837_7337_device::video_8c00_w(u8 data)
{
	LOGMASKED(LOG_UNKNOWN, "video: 8c00 = %02x\n", data);
}


//**************************************************************************
//  MOTION CPU
//**************************************************************************

void sega_837_7337_device::motion_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("motioncpu", 0);
	map(0x8000, 0x8003).r(FUNC(sega_837_7337_device::encoder0_r));
	map(0x8100, 0x8103).r(FUNC(sega_837_7337_device::encoder1_r));
	// coarse absolute pitch sensor, 256 steps per turn; the warm-up self-check (2542h) wants
	// it within 20h counts of the encoder (fault 07h; roll uses cockpit remote port 7, fault 08h)
	map(0x8200, 0x8200).lr8(NAME([this] () { platform_update(); return u8(u16(m_axis_pos[0]) >> 4); }));
	map(0x8300, 0x8303).w(FUNC(sega_837_7337_device::dac8_w));
	map(0x8500, 0x8500).w(FUNC(sega_837_7337_device::motion_irq_ack_w));
	map(0x8600, 0x8600).lw8(NAME([this] (u8 data) { motion_unknown_w(0x8600, data); }));
	map(0x8700, 0x8700).lw8(NAME([this] (u8 data) { motion_unknown_w(0x8700, data); }));
	map(0x8800, 0x880f).rw(FUNC(sega_837_7337_device::io_r), FUNC(sega_837_7337_device::io_w));
	map(0x8900, 0x8903).rw(m_pit, FUNC(pit8253_device::read), FUNC(pit8253_device::write));
	map(0x8a00, 0x8a03).rw(m_ppi[0], FUNC(i8255_device::read), FUNC(i8255_device::write));
	map(0x8b00, 0x8b03).rw(m_ppi[1], FUNC(i8255_device::read), FUNC(i8255_device::write));
	map(0x8c00, 0x8c01).rw(m_usart, FUNC(i8251_device::read), FUNC(i8251_device::write));
	map(0x8f00, 0x8f0f).lw8(NAME([this] (offs_t offset, u8 data) { motion_unknown_w(0x8f00 + offset, data); }));
	map(0xb000, 0xbfff).ram().share(m_shared_ram);
	map(0xe000, 0xffff).ram();
}

// 8001 bit 6 is a handshake from the video CPU: the motion CPU waits at boot (0136h) for it
// to go low, and the video CPU sets bit 6 of its 8300 latch once it has cleared VRAM and the
// shared text buffer.  Without this the motion CPU's first screen is wiped by the video CPU.
//
// The uPD4701s are read as 12-bit counters (the firmware masks the high byte with 0fh):
//   8000/8001  #1 X: absolute position of axis 0 (sensor in the tower)
//   8002/8003  #1 Y: not used
//   8100/8101  #2 X: motor encoder, axis 0
//   8102/8103  #2 Y: motor encoder, axis 1
// They are fed from the platform model rather than from input ports.
u8 sega_837_7337_device::encoder0_r(offs_t offset)
{
	platform_update();
	const u16 count = (offset & 2) ? 0 : (u16(m_axis_pos[0]) & 0xfff);
	u8 data = BIT(offset, 0) ? (count >> 8) : (count & 0xff);
	if (offset == 1)
		data = (data & ~0x40) | (BIT(m_eeprom_latch, 6) ? 0x00 : 0x40);
	return data;
}

u8 sega_837_7337_device::encoder1_r(offs_t offset)
{
	platform_update();
	const u16 count = s64(floor(m_motor_count[BIT(offset, 1)])) & 0xfff;
	return BIT(offset, 0) ? (count >> 8) : (count & 0xff);
}


//**************************************************************************
//  GAME BOARD LINK
//**************************************************************************

// The game sends one byte at a time; the V&D accepts it once it has read the same value
// twice (25fah).  Bits 7-6 select the command:
//   01: E388 = bits 0-5 (game state: 41-45h, 50h, 51h from G-LOC)
//   10: E38D = bits 0-1, E38F = bit 2, E38E = bits 3-4, E390 = bit 5
//   11: E389 = bits 0-5 (C0h from G-LOC)
// The status byte goes back on port A: bits 7-6 tell the game whether it may send the next
// command, bits 5-0 are a code (40h default, 41h-49h setup steps such as safety bar lowered,
// belt closed, start button, game start/over).
// G-LOC R360 connects these straight to its 315-5296 ports D/C; Wing War R360's Model 1 I/O
// board (CN6) sees both directions inverted.
void sega_837_7337_device::command_w(u8 data)
{
	if (data != m_link_command)
		LOGMASKED(LOG_LINK, "link: command <- game %02x\n", data);
	m_link_command = data;
}

u8 sega_837_7337_device::status_r()
{
	return m_link_status;
}

//**************************************************************************
//  PLATFORM MODEL
//**************************************************************************

// Each axis is a servo amplifier taking a 10-bit two's complement speed from its DAC
// (the firmware writes mag*2 for direction 1 and 3ffh - mag*2 for direction 2, routine
// 2357h), a motor with a shaft encoder and a 4096-count absolute position sensor.
// Direction 1 (positive DAC) makes the position count down (see 2b8eh).  The centring
// target is position 0 on both axes.
//
// The rates come from the warm-up self-check (0cfah): after spinning both axes open loop
// at fixed DAC levels (pitch 48h, roll 33h -> DAC words 090h / 066h) it requires
//   pitch position speed 0dh-11h counts per 20 ticks (fault 09h), roll 0fh-13h (fault 0ah)
//   pitch motor encoder speed 60h-7fh counts per tick (fault 0fh), roll 40h-5fh (fault 10h)
// with a tick of ~244 Hz.  The values below sit in the middle of those windows.
static constexpr double PLATFORM_TICK = 32'000'000.0 / 16 / 0x2000; // motion CPU main tick
static constexpr double PLATFORM_MAX_SPEED[2] = {                    // position counts/s at DAC 1ffh
		15.5 / 20 * PLATFORM_TICK / 0x090 * 0x1ff,
		17.5 / 20 * PLATFORM_TICK / 0x066 * 0x1ff };
static constexpr double PLATFORM_GEAR[2] = {                         // motor counts per position count
		0x70 / (15.5 / 20),
		0x50 / (17.5 / 20) };
static constexpr double PLATFORM_TAU = 0.08;                         // servo + mechanics time constant, s (guess)
static constexpr double PLATFORM_STEP = 0.001;                       // integration step, s

bool sega_837_7337_device::servo_enabled(int axis) const
{
	// axis 0: 315-5338 port D bit 0 (on at 240eh, off at 23b0h)
	// axis 1: cockpit remote port 0 bit 2 (on at 243fh, off at 23dfh)
	return axis ? BIT(m_remote_out[0], 2) : BIT(m_io_d, 0);
}

void sega_837_7337_device::platform_update()
{
	const attotime now = machine().time();
	if (now <= m_platform_time)
		return;
	double remaining = (now - m_platform_time).as_double();
	m_platform_time = now;

	// called whenever the firmware reads a position or changes a drive output; integrate in small steps
	while (remaining > 0.0)
	{
		const double dt = std::min(remaining, PLATFORM_STEP);
		remaining -= dt;
		for (int axis = 0; axis < 2; axis++)
		{
			const int dac = util::sext(m_dac[axis], 10);
			const double target = servo_enabled(axis) ? dac * (PLATFORM_MAX_SPEED[axis] / 511.0) : 0.0;
			m_axis_vel[axis] += (target - m_axis_vel[axis]) * std::min(1.0, dt / PLATFORM_TAU);

			// direction 1 (positive DAC) is chosen when counting down is the shorter way home
			const double delta = -m_axis_vel[axis] * dt;
			m_axis_pos[axis] = fmod(m_axis_pos[axis] + delta + 4096.0, 4096.0);
			m_motor_count[axis] = fmod(m_motor_count[axis] + delta * PLATFORM_GEAR[axis] + 4096.0, 4096.0);
		}
	}
}

// port G: bit 3 = thermal switch tripped (fault 0ch)
//         bit 4 = axis 0 servo driver status, low while energised; the firmware waits for
//                 it to follow port D bit 0 and reports fault 01h after a0h ticks
u8 sega_837_7337_device::io_g_r()
{
	const u8 data = m_io_g->read();
	const bool driver_fault = !BIT(data, 4);
	return (data & ~0x10) | ((servo_enabled(0) && !driver_fault) ? 0x00 : 0x10);
}

//**************************************************************************
//  315-5338 SERIAL LINK TO THE COCKPIT
//**************************************************************************

u8 sega_837_7337_device::io_r(offs_t offset)
{
	switch (offset)
	{
	case 0x0c: return m_remote_rx;        // received data
	case 0x0d: return 0x08;               // status: transfer done, not busy
	default:   return m_io->read(offset);
	}
}

void sega_837_7337_device::io_w(offs_t offset, u8 data)
{
	switch (offset)
	{
	case 0x09:
		if (BIT(data, 7))
			m_remote_rx = remote_read(data & 7);
		else if (data < 7)
			remote_write(data, m_remote_tx);
		else if (data == 0x08)
			m_remote_config = m_remote_tx; // remote port directions (8ch: ports 2, 3, 7 in)
		else
			LOGMASKED(LOG_UNKNOWN, "motion: 315-5338 unknown serial command %02x\n", data);
		break;

	case 0x0a:
		m_remote_tx = data;
		break;

	default:
		m_io->write(offset, data);
		break;
	}
}

// model of the cockpit I/O board: it presents one of four slots per poll
u8 sega_837_7337_device::remote_read(int port)
{
	switch (port)
	{
	case 2:
	{
		m_remote_slot = (m_remote_slot + 1) & 3;
		u8 data = BIT(m_remote_slot, 1) | BIT(m_remote_slot, 0) << 2;
		if (BIT(m_remote_slot, 0))
			data |= m_cockpit_vol[BIT(m_remote_slot, 1)]->read() & 0xf0;
		return data;
	}

	case 3:
	{
		// slots 1 and 2 carry the cockpit's absolute position sensor (axis 1):
		// slot 1 = bits 0-7, slot 2 bits 0-3 = bits 8-11, slot 2 bits 4-7 = status
		// (bit 4 = servo driver alarm, bit 5 = high while the servo is energised, 243fh)
		u8 data = m_cockpit[m_remote_slot]->read();
		if (m_remote_slot == 1 || m_remote_slot == 2)
		{
			platform_update();
			const u16 pos = u16(m_axis_pos[1]) & 0xfff;
			if (m_remote_slot == 1)
				data = pos & 0xff;
			else
				data = (data & 0xd0) | (servo_enabled(1) ? 0x20 : 0x00) | (pos >> 8);
		}
		return data;
	}

	case 7:
		// coarse absolute roll sensor, 256 steps per turn (see 8200 for pitch)
		platform_update();
		return u8(u16(m_axis_pos[1]) >> 4);

	default:
		return 0xff;
	}
}

void sega_837_7337_device::remote_write(int port, u8 data)
{
	if (m_remote_out[port] != data)
		LOGMASKED(LOG_UNKNOWN, "motion: cockpit port %d = %02x\n", port, data);
	m_remote_out[port] = data;
}

void sega_837_7337_device::motion_io_map(address_map &map)
{
	// full 16-bit I/O addresses: OUT (C),L with B holding bits 8-9 of the DAC value
	map(0x0000, 0xffff).w(FUNC(sega_837_7337_device::dac_w));
}

void sega_837_7337_device::dac_w(offs_t offset, u8 data)
{
	const unsigned which = (offset & 0xf0) == 0x80 ? 0 : (offset & 0xf0) == 0x90 ? 1 : 2;
	if (which > 1)
	{
		LOGMASKED(LOG_UNKNOWN, "motion: I/O write %04x = %02x\n", offset, data);
		return;
	}

	const u16 value = (offset & 0x0300) | data;
	if (value != m_dac[which])
	{
		LOGMASKED(LOG_DAC, "motion: DAC %d = %03x\n", which, value);
		platform_update();
	}
	m_dac[which] = value;
}

// four 8-bit DACs ("8BIT CH0-3" on the D/A OUTPUT test screen), purpose unknown
void sega_837_7337_device::dac8_w(offs_t offset, u8 data)
{
	if (m_dac8[offset] != data)
		LOGMASKED(LOG_DAC, "motion: 8-bit DAC %d = %02x\n", offset, data);
	m_dac8[offset] = data;
}

void sega_837_7337_device::motion_unknown_w(offs_t offset, u8 data)
{
	LOGMASKED(LOG_UNKNOWN, "motion: %04x = %02x\n", offset, data);
}

// interrupt sources: bit 0 = main (RST 20h), bit 1 = cockpit poll (RST 28h)
void sega_837_7337_device::motion_irq_w(int which, int state)
{
	if (state)
		m_irq_pending |= 1 << which;
	else
		m_irq_pending &= ~(1 << which);

	m_motioncpu->set_input_line(INPUT_LINE_IRQ0, m_irq_pending ? ASSERT_LINE : CLEAR_LINE);
}

IRQ_CALLBACK_MEMBER(sega_837_7337_device::motion_irq_ack)
{
	// the periodic request is latched and cleared by the acknowledge cycle;
	// otherwise the handler at 0044h (which starts with EI) would re-enter forever
	if (BIT(m_irq_pending, 0))
	{
		motion_irq_w(0, 0);
		return 0xe7; // RST 20h
	}
	if (BIT(m_irq_pending, 1))
	{
		motion_irq_w(1, 0);
		return 0xef; // RST 28h
	}
	return 0xff;
}

void sega_837_7337_device::motion_irq_ack_w(u8 data)
{
	motion_irq_w(0, 0);
}


//**************************************************************************
//  MACHINE CONFIGURATION
//**************************************************************************

// Names follow the firmware's INPUT TEST screen (MACH TEST MENU -> 1. INPUT TEST):
//   KEY  DOOR  BACLL BM / UP SERVP BACLR MA / DOWN SERVR FITSW MB / RIGHT TESTP S.BAR ST /
//   LEFT TESTR EMG.P / ENT START EMG.R / COIN1 SHOT1 VOL X / COIN2 SHOT2 VOL Y
// P = attendant panel, R = rider (cockpit).  Default keys avoid the game's own controls.
static INPUT_PORTS_START( sega_837_7337 )

	// attendant's tower
	PORT_START("IO_E")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_COIN1 ) PORT_NAME("Attendant Coin 1")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Emergency Stop (EMG.P)") PORT_CODE(KEYCODE_E) PORT_TOGGLE
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Test (TESTP)") PORT_CODE(KEYCODE_SLASH_PAD)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Service (SERVP)") PORT_CODE(KEYCODE_ASTERISK)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Up") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Down") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Right") PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Left") PORT_CODE(KEYCODE_4_PAD)

	PORT_START("IO_F")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Enter (ENT)") PORT_CODE(KEYCODE_ENTER_PAD)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_COIN2 ) PORT_NAME("Attendant Coin 2")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Attendant Key") PORT_CODE(KEYCODE_K) PORT_TOGGLE
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Door") PORT_CODE(KEYCODE_O) PORT_TOGGLE
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Safety Mat A") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Safety Mat B") PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Safety Mat Step") PORT_CODE(KEYCODE_0_PAD)
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IO_B")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )
	// bits 0, 1, 2 and 5 are copied to lamp outputs by the firmware
	PORT_START("IO_G")
	PORT_BIT( 0x07, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Tower Thermal Switch Tripped") PORT_TOGGLE
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Tower Servo Driver Fault") PORT_TOGGLE
	PORT_BIT( 0xe0, IP_ACTIVE_LOW, IPT_UNKNOWN )


	// cockpit, through the slip ring
	PORT_START("COCKPIT0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("Cockpit Shot 2 (SHOT2)")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Safety Bar (S.BAR)") PORT_CODE(KEYCODE_V) PORT_TOGGLE
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Safety Beam Blocked (BM)") PORT_CODE(KEYCODE_J)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Cockpit Thermal Switch Tripped") PORT_TOGGLE
	PORT_BIT( 0xe0, IP_ACTIVE_LOW, IPT_UNKNOWN )

	// slot 1 and slot 2 bits 0-3, 5 come from the platform model
	PORT_START("COCKPIT1")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("COCKPIT2")
	PORT_BIT( 0x2f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Cockpit Servo Driver Fault") PORT_TOGGLE
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("COCKPIT3")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Emergency Stop (EMG.R)") PORT_CODE(KEYCODE_R) PORT_TOGGLE
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Seatbelt Left (BACLL)") PORT_CODE(KEYCODE_B) PORT_TOGGLE
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Seatbelt Right (BACLR)") PORT_CODE(KEYCODE_N) PORT_TOGGLE
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Seatbelt Fit (FITSW)") PORT_CODE(KEYCODE_M) PORT_TOGGLE
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Test (TESTR)")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Cockpit Service (SERVR)")
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_START1 ) PORT_NAME("Cockpit Start")
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Cockpit Shot 1 (SHOT1)")

	PORT_START("VOL_X")
	PORT_BIT( 0xff, 0x80, IPT_AD_STICK_X ) PORT_SENSITIVITY(100) PORT_KEYDELTA(4)
	PORT_START("VOL_Y")
	PORT_BIT( 0xff, 0x80, IPT_AD_STICK_Y ) PORT_SENSITIVITY(100) PORT_KEYDELTA(4)
INPUT_PORTS_END

ioport_constructor sega_837_7337_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(sega_837_7337);
}

void sega_837_7337_device::device_add_mconfig(machine_config &config)
{
	constexpr XTAL MASTER_CLOCK = 32_MHz_XTAL;

	Z80(config, m_videocpu, MASTER_CLOCK / 4);
	m_videocpu->set_addrmap(AS_PROGRAM, &sega_837_7337_device::video_map);

	Z80(config, m_motioncpu, MASTER_CLOCK / 4);
	m_motioncpu->set_addrmap(AS_PROGRAM, &sega_837_7337_device::motion_map);
	m_motioncpu->set_addrmap(AS_IO, &sega_837_7337_device::motion_io_map);
	m_motioncpu->set_irq_acknowledge_callback(FUNC(sega_837_7337_device::motion_irq_ack));

	// attendant's monitor
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raster();
	screen.set_screen_update(m_vdp, FUNC(v9958_device::screen_update));

	V9958(config, m_vdp, 21.477272_MHz_XTAL);
	m_vdp->set_screen_ntsc("screen");
	m_vdp->set_vram_size(0x20000);
	m_vdp->int_cb().set_inputline(m_videocpu, INPUT_LINE_IRQ0);

	EEPROM_93C46_16BIT(config, m_eeprom);

	SEGA_315_5338A(config, m_io, 0);
	m_io->in_pb_callback().set_ioport("IO_B");
	m_io->in_pe_callback().set_ioport("IO_E");
	m_io->in_pf_callback().set_ioport("IO_F");
	m_io->in_pg_callback().set(FUNC(sega_837_7337_device::io_g_r));
	m_io->out_pa_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 315-5338A port A = %02x\n", data); });
	m_io->out_pc_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 315-5338A port C = %02x\n", data); });
	m_io->out_pd_callback().set([this] (u8 data)
	{
		// bit 0 = axis 0 servo driver on
		if (data != m_io_d)
			LOGMASKED(LOG_UNKNOWN, "motion: 315-5338A port D = %02x\n", data);
		platform_update();
		m_io_d = data;
	});

	// clocks are guesses: 2 MHz gives ~244 Hz on counter 0 (the board has a "250HZ" jumper).
	// Counter 1 (cockpit poll, count 4000h) must be much faster than counter 0 (count 2000h):
	// one slot is read per poll, and the warm-up self-check's roll speed window (0fh-13h counts
	// per 20 main ticks) can only be met if the roll position refreshes every ~2 main ticks.
	PIT8253(config, m_pit);
	m_pit->set_clk<0>(MASTER_CLOCK / 16);
	m_pit->set_clk<1>(MASTER_CLOCK / 4);
	m_pit->set_clk<2>(MASTER_CLOCK / 16);
	m_pit->out_handler<0>().set([this] (int state) { if (state) motion_irq_w(0, 1); });
	m_pit->out_handler<1>().set([this] (int state) { if (state) motion_irq_w(1, 1); });
	m_pit->out_handler<2>().set(m_usart, FUNC(i8251_device::write_txc));
	m_pit->out_handler<2>().append(m_usart, FUNC(i8251_device::write_rxc));

	// game board link (mode 0: A out, B in, C out)
	I8255(config, m_ppi[0]);
	m_ppi[0]->in_pb_callback().set([this] () { return m_link_command; });
	m_ppi[0]->out_pa_callback().set([this] (u8 data)
	{
		if (data != m_link_status)
			LOGMASKED(LOG_LINK, "link: status -> game %02x\n", data);
		m_link_status = data;
	});
	m_ppi[0]->out_pc_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 8255#0 port C = %02x\n", data); });

	I8255(config, m_ppi[1]);
	m_ppi[1]->out_pa_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 8255#1 port A = %02x\n", data); });
	m_ppi[1]->out_pb_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 8255#1 port B = %02x\n", data); });
	m_ppi[1]->out_pc_callback().set([this] (u8 data) { LOGMASKED(LOG_UNKNOWN, "motion: 8255#1 port C = %02x\n", data); });

	I8251(config, m_usart, MASTER_CLOCK / 4);
}

void sega_837_7337_device::device_start()
{
	m_kanji_code = 0;
	m_video_bank = 0;
	m_eeprom_latch = 0;
	m_irq_pending = 0;
	std::fill(std::begin(m_dac), std::end(m_dac), 0);
	std::fill(std::begin(m_dac8), std::end(m_dac8), 0);
	m_link_command = 0xff;
	m_link_status = 0xff;
	save_item(NAME(m_link_command));
	save_item(NAME(m_link_status));
	m_io_d = 0xff;
	m_remote_rx = m_remote_tx = m_remote_config = 0;
	m_remote_slot = 0;
	std::fill(std::begin(m_remote_out), std::end(m_remote_out), 0xff);

	// the platform is assumed to have been parked at the centre position
	std::fill(std::begin(m_axis_pos), std::end(m_axis_pos), 0.0);
	std::fill(std::begin(m_axis_vel), std::end(m_axis_vel), 0.0);
	std::fill(std::begin(m_motor_count), std::end(m_motor_count), 0.0);
	m_platform_time = attotime::zero;

	save_item(NAME(m_io_d));
	save_item(NAME(m_dac8));
	save_item(NAME(m_axis_pos));
	save_item(NAME(m_axis_vel));
	save_item(NAME(m_motor_count));
	save_item(NAME(m_platform_time));

	save_item(NAME(m_remote_rx));
	save_item(NAME(m_remote_tx));
	save_item(NAME(m_remote_config));
	save_item(NAME(m_remote_slot));
	save_item(NAME(m_remote_out));
	save_item(NAME(m_kanji_code));
	save_item(NAME(m_video_bank));
	save_item(NAME(m_eeprom_latch));
	save_item(NAME(m_irq_pending));
	save_item(NAME(m_dac));
}

void sega_837_7337_device::device_reset()
{
	m_irq_pending = 0;

	// the servo amplifiers drop out when the board resets
	std::fill(std::begin(m_dac), std::end(m_dac), 0);
	m_io_d = 0xff;
	std::fill(std::begin(m_remote_out), std::end(m_remote_out), 0xff);
	m_platform_time = machine().time();
}
