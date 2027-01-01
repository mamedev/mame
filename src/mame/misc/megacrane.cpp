// license:BSD-3-Clause
// copyright-holders:stonedDiscord, vdmkenny
/****************************************************************************

    Elaut Megacrane

    This is the control board for one player's side of a crane game.
    It plays music during gameplay and voice effects when inserting a coin or
    when the game is over.

    ________________________________________
    |  ELAUT PCB 0220 REV02                 |
    D  Relay                  L6203  BD243  |
    B  Relay    TBAB10S                     |
    1  Relay              J5                |
    5                                       |
    |  HEF4021  ISD1420P                    |
    D  HEF4021  4116R-1          L6506      |
    B     ULN2003  4094  PM99BH   YMZ284    |
    2       4094                 W27E512    |
    5   JP2                74HCT573 74HCT00 |
    |  HEF4021  HEF4010                XTAL |
    IE                        68HC11E1CFN2  |
    C   JP3          TLP521          DIPSW1 |
    10 HEF4511 HEF4094 FM25040  LED         |
    |   EUROGRIJPER REV02                   |
    ________________________________________|

    All switches, lamps, displays and motors hang off shift registers on the
    SPI bus.  Every 5ms the program raises PA4 and exchanges four bytes.
    The FM25040 shares the bus and is selected by PD5.

    Outputs, in the order they are sent:
    0  operator display: digit select on bits 5-7, BCD on bits 0-3
    1  credit display: digit select on bit 5, LED on bit 4, BCD on bits 0-3,
       prize meter on bit 6, coin meter on bit 7
    2  motor select on bits 0-2, motor direction on bits 3-4 (both on to
       brake), button lamps on bits 5-6 (all active low), coin lockout on
       bit 7 (active high)
    3  ISD1420 message address on bits 0-4, control on bits 5-7

    Inputs, in the order they are received:
    0  coin channels
    1  gantry and claw switches, setting unit buttons
    2  player controls, prize sensor
    3  operator panel

    PA6 (OC2) is the motor drive PWM and PA5 (OC3) is the claw coil PWM.
    PA7 drives the LED on the board.  PE0-PE6 read the DIP switches and PE7
    is the power fail input.

    The gantry is simulated here: the motor outputs move it and its position
    closes the limit switches.  Prizes are not simulated, the prize sensor is
    an input.

    The operator settings are held in the MCU's internal EEPROM, which is not
    dumped.  It starts with the factory settings from the program's own table.
    Holding "Setting Unit S2" while the machine starts loads them again, and
    holding both buttons while it starts runs a self test.

    The ISD1420 holds recorded sound, stored as analog levels, so it cannot
    be dumped as a ROM.  The program asks for message 0 when a coin is
    accepted, message 2 when a prize is detected and message 16 as the attract
    sound.  Recordings of a machine give a 0.75 second sound for the
    coin, a 4.3 second sound for the prize and 11.9 seconds of music for the
    attract, which are used as samples.  A fourth recorded sound is not
    requested by this program.  The sound for a lost game is a YMZ284 tune.

    A game starts on a push forward, in every control mode.  With the DIP
    switches set to automatic start, a credit moves the claw forward and right
    for a second and starts the game by itself.

    XIRQ and SWI enter a monitor at $E1F3 that talks to a debug pod through
    reads of $E000-$E00F.  With an EPROM fitted it waits forever with the
    motor and claw outputs off.  XIRQ goes to connector J3.

    TODO:
    - The shift register wiring, PA0, PA5 and PA6 are taken from the program
      and need checking against the board
    - The meaning of the control lines of the ISD1420
    - The speed of the gantry and the claw are taken from a manual and from
      recordings, not measured on a machine
    - A view of the cabinet

****************************************************************************/

#include "emu.h"

#include "cpu/mc68hc11/mc68hc11.h"
#include "machine/nvram.h"
#include "sound/ay8910.h"
#include "sound/samples.h"

#include "speaker.h"

#include "megacrane.lh"

#define LOG_VOICE (1U << 1)
#define LOG_FRAM  (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"


namespace {

class megacrane_state : public driver_device
{
public:
	megacrane_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_ymz(*this, "ymz")
		, m_samples(*this, "samples")
		, m_coins(*this, "COINS")
		, m_in(*this, "IN%u", 1U)
		, m_digits(*this, "digit%u", 0U)
		, m_leds(*this, "led%u", 0U)
		, m_lamps(*this, "lamp%u", 0U)
		, m_motors(*this, "motor%u", 0U)
		, m_position(*this, "position%u", 0U)
		, m_claw(*this, "claw")
		, m_lockout(*this, "lockout")
	{
	}

	void megacrane(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	// Time for the gantry to cross its range at full motor power.  Elaut's manual
	// for the Candy Man, which uses the same controller, says that the automatic
	// start takes the gantry to the middle of the cabinet.  This value makes the
	// 210 ticks of that move end there.
	static constexpr double TRAVEL_SECONDS = 1.77;

	// Time for the claw to cover its height at full motor power.  In the same
	// recording the claw takes 2.2 to 2.9 seconds to land on the prizes, and in
	// another it takes 3.4 seconds to come back up from a 2.7 second drop.  These
	// values give 2.9 seconds down to the floor with the factory speed setting.
	static constexpr double CLAW_DOWN_SECONDS = 1.29;
	static constexpr double CLAW_UP_SECONDS = 2.88;

	// times are in MCU cycles
	struct pwm_meter
	{
		uint64_t rise;
		uint64_t high;
		double duty;
		bool level;
	};

	void mem_map(address_map &map) ATTR_COLD;

	uint8_t porta_r();
	void porta_w(uint8_t data);
	void portd_w(uint8_t data);
	uint8_t spi_r();
	void spi_w(uint8_t data);

	bool fram_protected(uint16_t address) const;
	uint8_t fram_exchange(uint8_t data);
	uint8_t switches_r() const;
	void outputs_latched();
	void update_pwm(pwm_meter &meter, bool level);
	double read_pwm(pwm_meter &meter, uint64_t window);
	TIMER_CALLBACK_MEMBER(voice_done);

	required_device<mc68hc11_cpu_device> m_maincpu;
	required_device<ymz284_device> m_ymz;
	required_device<samples_device> m_samples;
	required_ioport m_coins;
	required_ioport_array<3> m_in;
	output_finder<5> m_digits;
	output_finder<3> m_leds;
	output_finder<2> m_lamps;
	output_finder<3> m_motors;
	output_finder<3> m_position;
	output_finder<> m_claw;
	output_finder<> m_lockout;

	emu_timer *m_voice_timer = nullptr;

	uint8_t m_fram[0x200];
	uint8_t m_fram_command = 0;
	uint16_t m_fram_address = 0;
	uint8_t m_fram_count = 0;
	uint8_t m_fram_status = 0;

	uint8_t m_porta = 0;
	uint8_t m_portd = 0;
	uint8_t m_spi_in = 0xff;
	uint8_t m_shift_count = 0;
	uint8_t m_shift_out[4] = { };
	uint8_t m_voice = 0;
	bool m_voice_playing = false;
	bool m_voice_eom = false;

	pwm_meter m_pwm[2] = { };
	uint64_t m_last_update = 0;
	double m_axis[3] = { };
};


void megacrane_state::mem_map(address_map &map)
{
	map(0x8000, 0xffff).rom().region("maincpu", 0x8000);

	// the YMZ284 shares the EPROM's chip enable and is written with R/W
	map(0x8000, 0x8000).mirror(0x7ffe).w(m_ymz, FUNC(ymz284_device::address_w));
	map(0x8001, 0x8001).mirror(0x7ffe).w(m_ymz, FUNC(ymz284_device::data_w));
}


//**************************************************************************
//  FM25040
//**************************************************************************

bool megacrane_state::fram_protected(uint16_t address) const
{
	// BP1 and BP0 protect the upper quarter, the upper half or all of the memory
	switch (BIT(m_fram_status, 2, 2))
	{
	case 1: return address >= 0x180;
	case 2: return address >= 0x100;
	case 3: return true;
	default: return false;
	}
}

uint8_t megacrane_state::fram_exchange(uint8_t data)
{
	uint8_t result = 0xff;

	if (m_fram_count == 0)
	{
		m_fram_command = data;
		switch (data & 0xf7)
		{
		case 0x04: // WRDI
			m_fram_status &= ~0x02;
			break;
		case 0x06: // WREN
			m_fram_status |= 0x02;
			break;
		}
	}
	else
	{
		switch (m_fram_command & 0xf7)
		{
		case 0x01: // WRSR
			if (m_fram_count == 1 && BIT(m_fram_status, 1))
				m_fram_status = (m_fram_status & 0x02) | (data & 0x0c);
			break;
		case 0x05: // RDSR
			result = m_fram_status;
			break;
		case 0x02: // WRITE
		case 0x03: // READ
			if (m_fram_count == 1)
			{
				m_fram_address = (BIT(m_fram_command, 3) << 8) | data;
			}
			else
			{
				if (BIT(m_fram_command, 0))
				{
					result = m_fram[m_fram_address];
				}
				else if (BIT(m_fram_status, 1) && !fram_protected(m_fram_address))
				{
					LOGMASKED(LOG_FRAM, "FRAM %03x = %02x\n", m_fram_address, data);
					m_fram[m_fram_address] = data;
				}
				m_fram_address = (m_fram_address + 1) & 0x1ff;
			}
			break;
		}
	}

	if (m_fram_count < 2)
		m_fram_count++;
	return result;
}


//**************************************************************************
//  MCU PORTS
//**************************************************************************

uint8_t megacrane_state::porta_r()
{
	// the ISD1420 pulses PA0 low at the end of a message
	return m_voice_eom ? 0x06 : 0x07;
}

void megacrane_state::porta_w(uint8_t data)
{
	const uint8_t changed = data ^ m_porta;
	m_porta = data;

	// PA4 starts a new exchange with the shift registers
	if (BIT(changed, 4) && BIT(data, 4))
		m_shift_count = 0;

	if (BIT(changed, 5))
		update_pwm(m_pwm[1], BIT(data, 5));
	if (BIT(changed, 6))
		update_pwm(m_pwm[0], BIT(data, 6));

	// the LED is between VCC and PA7
	m_leds[2] = !BIT(data, 7);
}

void megacrane_state::portd_w(uint8_t data)
{
	// PD5 selects the FM25040, a write is closed when it is released
	if (BIT(data, 5) && !BIT(m_portd, 5))
	{
		if ((m_fram_command & 0xf7) == 0x01 || (m_fram_command & 0xf7) == 0x02)
			m_fram_status &= ~0x02;
		m_fram_count = 0;
	}
	m_portd = data;
}

uint8_t megacrane_state::spi_r()
{
	return m_spi_in;
}

void megacrane_state::spi_w(uint8_t data)
{
	if (!BIT(m_portd, 5))
	{
		m_spi_in = fram_exchange(data);
	}
	else if (m_shift_count < 4)
	{
		// the inputs are active low
		switch (m_shift_count)
		{
		case 0: m_spi_in = ~m_coins->read(); break;
		case 1: m_spi_in = ~(m_in[0]->read() | switches_r()); break;
		case 2: m_spi_in = ~m_in[1]->read(); break;
		case 3: m_spi_in = ~m_in[2]->read(); break;
		}

		m_shift_out[m_shift_count++] = data;
		if (m_shift_count == 4)
			outputs_latched();
	}
}


//**************************************************************************
//  OUTPUTS AND GANTRY
//**************************************************************************

void megacrane_state::update_pwm(pwm_meter &meter, bool level)
{
	const uint64_t now = m_maincpu->total_cycles();
	if (level)
		meter.rise = now;
	else
		meter.high += now - meter.rise;
	meter.level = level;
}

double megacrane_state::read_pwm(pwm_meter &meter, uint64_t window)
{
	const uint64_t now = m_maincpu->total_cycles();
	if (meter.level)
	{
		meter.high += now - meter.rise;
		meter.rise = now;
	}

	if (window != 0)
	{
		const double duty = std::clamp(double(meter.high) / double(window), 0.0, 1.0);
		meter.duty += (duty - meter.duty) * 0.25;
	}
	meter.high = 0;
	return meter.duty;
}

uint8_t megacrane_state::switches_r() const
{
	uint8_t result = 0;

	if (m_axis[1] > 0.0)
		result |= 0x01; // SW2, gantry away from the left
	if (m_axis[2] > 0.0)
		result |= 0x04; // SW3, claw below the top
	if (m_axis[0] <= 0.0)
		result |= 0x08; // SW1, gantry at the front
	if (m_axis[2] < 1.0)
		result |= 0x10; // SW4, claw hanging on its string

	return result;
}

void megacrane_state::outputs_latched()
{
	// a 4511 decodes each digit and blanks it above nine
	static constexpr uint8_t SEGMENTS[16] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7c, 0x07, 0x7f, 0x67, 0, 0, 0, 0, 0, 0 };

	// operator display
	const uint8_t panel = ~m_shift_out[0];
	if (BIT(panel, 6))
		m_digits[2] = SEGMENTS[panel & 0x0f];
	if (BIT(panel, 7))
		m_digits[3] = SEGMENTS[panel & 0x0f];
	if (BIT(panel, 5))
		m_digits[4] = SEGMENTS[panel & 0x0f];

	// credit display
	const uint8_t credit = m_shift_out[1] ^ 0x2f;
	m_digits[BIT(credit, 5) ? 0 : 1] = SEGMENTS[credit & 0x0f];
	m_leds[BIT(credit, 5) ? 1 : 0] = BIT(credit, 4);
	machine().bookkeeping().coin_counter_w(0, BIT(credit, 7));
	machine().bookkeeping().coin_counter_w(1, BIT(credit, 6));

	// motors, lamps and coin lockout
	const uint8_t drive = ~m_shift_out[2];
	for (int i = 0; i < 3; i++)
		m_motors[i] = BIT(drive, i) ? BIT(drive, 3, 2) : 0;
	m_lamps[0] = BIT(drive, 5);
	m_lamps[1] = BIT(drive, 6);
	m_lockout = BIT(m_shift_out[2], 7);
	machine().bookkeeping().coin_lockout_global_w(BIT(m_shift_out[2], 7));

	// The ISD1420 holds three messages, which the program selects with the
	// address on bits 0-4.  Bit 6 goes low to start one and bit 7 goes high
	// before each new one.
	const uint8_t voice = ~m_shift_out[3];
	if (BIT(voice, 7) && !BIT(m_voice, 7))
	{
		m_samples->stop(0);
	}
	if (BIT(m_voice, 6) && !BIT(voice, 6))
	{
		LOGMASKED(LOG_VOICE, "voice message %02x\n", voice & 0x1f);
		switch (voice & 0x1f)
		{
		case 0x00: m_samples->start(0, 0); break; // coin
		case 0x02: m_samples->start(0, 1); break; // prize
		case 0x10: m_samples->start(0, 2); break; // attract
		}
		m_voice_playing = true;
	}
	else if (m_voice_playing && !m_samples->playing(0))
	{
		// the ISD1420 pulses its end of message output
		m_voice_playing = false;
		m_voice_eom = true;
		m_voice_timer->adjust(attotime::from_msec(15));
	}
	m_voice = voice;

	// move the gantry
	const uint64_t now = m_maincpu->total_cycles();
	const uint64_t window = now - m_last_update;
	const double seconds = m_maincpu->cycles_to_attotime(window).as_double();
	m_last_update = now;

	const double power = read_pwm(m_pwm[0], window);
	// a motor is braked by switching both directions on
	const double direction = (BIT(drive, 3, 2) == 1) ? 1.0 : (BIT(drive, 3, 2) == 2) ? -1.0 : 0.0;
	for (int i = 0; i < 3; i++)
	{
		if (BIT(drive, i))
		{
			const double range = (i != 2) ? TRAVEL_SECONDS : (direction > 0.0) ? CLAW_DOWN_SECONDS : CLAW_UP_SECONDS;
			m_axis[i] = std::clamp(m_axis[i] + direction * power * seconds / range, 0.0, 1.0);
		}
		m_position[i] = int(m_axis[i] * 1000.0);
	}
	m_claw = int(read_pwm(m_pwm[1], window) * 100.0);
}

TIMER_CALLBACK_MEMBER(megacrane_state::voice_done)
{
	m_voice_eom = false;
}


//**************************************************************************
//  INPUTS
//**************************************************************************

static const char *const megacrane_sample_names[] =
{
	"*megacrane",
	"coin",
	"win",
	"attract",
	nullptr
};

static INPUT_PORTS_START(megacrane)
	PORT_START("COINS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_COIN3)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_COIN4)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_COIN5)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_COIN6)
	PORT_CONFNAME(0x40, 0x00, "Coin Inputs")
	PORT_CONFSETTING(   0x00, "Active Low")
	PORT_CONFSETTING(   0x40, "Active High")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_START("IN1")
	PORT_BIT(0x1d, IP_ACTIVE_HIGH, IPT_CUSTOM) // gantry and claw switches
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_SERVICE2) PORT_NAME("Setting Unit S2")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SERVICE1) PORT_NAME("Setting Unit S1")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_START("IN2")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Stop Button")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_NAME("Left")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_NAME("Right / Button 2")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_NAME("Back")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_NAME("Forward / Button 1")
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Quickstart") // only shown by the self test
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Prize Sensor") PORT_CODE(KEYCODE_P)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_START("IN3")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Payout Up / Next Setting") PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Payout Down / Previous Setting") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Strength Up / Value Up") PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Strength Down / Value Down") PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Settings") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Exit") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Free Game") PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Panel: Test Claw") PORT_CODE(KEYCODE_6_PAD)

	PORT_START("SW1") // read inverted
	PORT_DIPNAME(0x03, 0x03, "Controls") PORT_DIPLOCATION("SW1:1,2")
	PORT_DIPSETTING(   0x03, "Two Buttons, One Press Each")
	PORT_DIPSETTING(   0x02, "Two Buttons")
	PORT_DIPSETTING(   0x01, DEF_STR(Joystick))
	PORT_DIPSETTING(   0x00, "Joystick, Automatic Start")
	PORT_DIPNAME(0x04, 0x04, "Payout Control") PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(   0x04, "Every Nth Game")
	PORT_DIPSETTING(   0x00, "Balance")
	PORT_DIPNAME(0x08, 0x08, "Pause After Return") PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(   0x08, "0.2 Seconds")
	PORT_DIPSETTING(   0x00, "1.6 Seconds")
	PORT_DIPUNUSED_DIPLOC(0x10, 0x10, "SW1:5")
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Free_Play)) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(   0x20, DEF_STR(Off))
	PORT_DIPSETTING(   0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Clear Credits at Power On") PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(   0x40, DEF_STR(Off))
	PORT_DIPSETTING(   0x00, DEF_STR(On))
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_CUSTOM) // power fail
INPUT_PORTS_END


//**************************************************************************
//  MACHINE
//**************************************************************************

void megacrane_state::machine_start()
{
	m_voice_timer = timer_alloc(FUNC(megacrane_state::voice_done), this);

	subdevice<nvram_device>("nvram")->set_base(m_fram, sizeof(m_fram));

	save_item(NAME(m_fram));
	save_item(NAME(m_fram_command));
	save_item(NAME(m_fram_address));
	save_item(NAME(m_fram_count));
	save_item(NAME(m_fram_status));
	save_item(NAME(m_porta));
	save_item(NAME(m_portd));
	save_item(NAME(m_spi_in));
	save_item(NAME(m_shift_count));
	save_item(NAME(m_shift_out));
	save_item(NAME(m_voice));
	save_item(NAME(m_voice_playing));
	save_item(NAME(m_voice_eom));
	save_item(STRUCT_MEMBER(m_pwm, rise));
	save_item(STRUCT_MEMBER(m_pwm, high));
	save_item(STRUCT_MEMBER(m_pwm, duty));
	save_item(STRUCT_MEMBER(m_pwm, level));
	save_item(NAME(m_last_update));
	save_item(NAME(m_axis));
}

void megacrane_state::machine_reset()
{
	m_portd = 0x20;
	m_fram_count = 0;
	m_shift_count = 4;
	m_voice_playing = false;
	m_voice_eom = false;
	m_last_update = m_maincpu->total_cycles();
}

void megacrane_state::megacrane(machine_config &config)
{
	MC68HC11E1(config, m_maincpu, 8_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &megacrane_state::mem_map);
	m_maincpu->in_pa_callback().set(FUNC(megacrane_state::porta_r));
	m_maincpu->out_pa_callback().set(FUNC(megacrane_state::porta_w));
	m_maincpu->out_pd_callback().set(FUNC(megacrane_state::portd_w));
	m_maincpu->in_pe_callback().set_ioport("SW1");
	m_maincpu->in_spi_data_callback().set(FUNC(megacrane_state::spi_r));
	m_maincpu->out_spi_data_callback().set(FUNC(megacrane_state::spi_w));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	config.set_default_layout(layout_megacrane);

	SPEAKER(config, "mono").front_center();

	// Recordings of the machine give a 2MHz master clock, the same as the MCU's E clock.
	// The YMZ284 divides its clock by 32 where the YM2149 divides by 16, which the
	// device does not emulate, so it is given half the rate here.
	YMZ284(config, m_ymz, 8_MHz_XTAL / 8).add_route(ALL_OUTPUTS, "mono", 0.22);

	// In a recording of a machine the ISD1420's messages are as loud as the YMZ284's tunes.
	SAMPLES(config, m_samples);
	m_samples->set_channels(1);
	m_samples->set_samples_names(megacrane_sample_names);
	m_samples->add_route(ALL_OUTPUTS, "mono", 1.0);
}


ROM_START(megacrane)
	ROM_REGION(0x10000, "maincpu", 0)
	ROM_LOAD("elaut_2001_eu_mg_i_02.39.07.u5", 0x0000, 0x10000, CRC(feb5cfa1) SHA1(3c091543c0419ea15a5d66d2b9602668e7c35b10))

	// The MCU's EEPROM is not dumped.  These are the factory settings, which the
	// program keeps at $9064 and writes when "Setting Unit S2" is held at power on.
	ROM_REGION(0x200, "maincpu:eeprom", ROMREGION_ERASEFF)
	ROM_COPY("maincpu", 0x9064, 0x0000, 0x14)

	ROM_REGION(0x200, "nvram", 0)
	ROM_LOAD("fm25040.u4", 0x0000, 0x200, CRC(b77297fe) SHA1(c404f7a254395412d8ee3a7090a2d67848923409))
ROM_END

} // anonymous namespace


GAME( 1997, megacrane, 0,     megacrane, megacrane, megacrane_state, empty_init, ROT0, "Elaut", "Megacrane", MACHINE_IMPERFECT_SOUND | MACHINE_MECHANICAL | MACHINE_SUPPORTS_SAVE )
