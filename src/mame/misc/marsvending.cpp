// license:BSD-3-Clause
// copyright-holders:vdmkenny

/*
  Mars Electronics controller (MCB110) for Automatic Products 110 series
  snack machines.

  Skeleton by ClawGrip.  The memory map, latches, inputs, I2C devices,
  display, selection panel, changer link and beeper are worked out from the
  firmware and the data sheets of the board's chips.

  Usage:
  - Insert coins or bills, then press a letter and a number.
  - To set up the machine, open the service door (O) and press the mode
    switch (F2): service, set prices, check prices, back to selling.
  - To set a price, type it on the PR screen, then press a letter and a
    number. Without a price, this clears the selection's price.
  - In service mode, press 10 and a code. Button 10 is 0, so 4, 10, 2
    selects German. 401-408 select the language, 200 sets the clock.
  - K returns to service mode. Closing the door runs the motor check.
  - The service manual for the later 111/112 describes the other codes.

  Crystal: 11.0592 MHz.  The program sets TH1 to 0xd0 for the changer link
  (600 baud), 0xe8 with SMOD for the audit port (2400 baud) and 0xfd or 0xfa
  with SMOD for 9600 baud; each is exact at 11.0592 MHz.  The crystal on a
  rev K board is marked 11.05.

  Beeper: Sonitron SM4B piezo buzzer, with marked + and - pins.  Hypothesis,
  not verified: it has its own oscillator, so the program only switches it on
  and off.  Its pitch is not known; the driver uses 3 kHz, which is typical
  of Sonitron's later SMA series.

  Memory map (external data space):
    0x0000-0x07ff  6116 RAM, battery backed ("XRAM")
    0x8000-0x8002  write: three output latches
    0x8000         read: one input byte

  Output latches:
    0x8000  bits 0-3 coin payout, active low (dollar, quarter, dime, nickel);
            bit 4 changer reset; bit 5 beeper, active low; bit 7 motor
            column 8; bit 6 motor column 9
    0x8001  motor rows 0-7
    0x8002  motor columns 0-7

  Input byte (0x8000), all active low:
    bits 0-3  four switches on the board: bit 2 is the mode switch, which
              enters service mode only while bits 0 and 1 are low; bit 1 is the
              door switch (low when open: the program logs the opening, and
              closing it runs the motor home check).
              Hypothesis, not verified: bit 0 is the key switch on P4
    bit 4     changer Interrupt
    bit 5     bill validator credit, one pulse per dollar
    bit 6     no motor fitted at the driven position
    bit 7     the selected motor's home switch

  Port 1: bit 0 display clock, bit 1 display reset (active low), bit 2 display
  data, bit 3 changer accept enable (low), bit 4 bill enable and escrow, bit 5
  bill return, bit 6 I2C clock,
  bit 7 I2C data for the PCF8583 (address 0xa2/0xa3) and the X24C04
  (address 0xa8/0xa9).  The main loop also toggles bit 7, which may strobe the
  DS1232 watchdog.

  Port 3: bit 0 serial receive (held low at power on, it starts the DEX/UCS
  audit session), bit 1 serial transmit, bit 2 selection panel, bits 3-4 set
  around serial sessions, bit 5 the changer's Send line.

  Selection panel: the 20 buttons (A to K without I, then 1 to 10) are read
  through external interrupt 0.  The program starts TH0 on a falling edge and
  counts its overflows until the next falling edge; the count is the key code,
  1 to 20, and 21 means no button.  It calibrates the overflow period on the
  no-button frames.  The key code order is the program's table at 0x3453:
  codes 1-10 are A to K, 11-19 are 1 to 9 and 20 is 10.  The real panel's
  timing is not known; the period used here makes every code read correctly.

  Payment: the program waits 1.5 seconds after power on for a message from a
  MicroMech changer (600 baud).  Without one, and if the panel has ever been
  seen, it uses a 9600 baud, 9-bit serial payment device instead, probably the
  European card reader of connector P9.  Without either it waits for remote
  vend commands.

  Motors: a motor runs when its row and column are both driven.  The program
  checks that the motor is at home when it starts it, that it has left home
  about a second later, and waits for it to come back home before it switches
  it off.  The time for one turn is not known.

  The service manual for the later 111/112 lists the board's connectors: P2
  motors (rows A-H, columns 1-10), P3 display and selection panel optics, P4
  mode key switch, P5 door switch, P6 bill validator, P7 changer, P9 European
  card reader and P10 the RS232 audit port.

  The shelves, prices and stock are a made up sample.  Prices are
  kept in the EEPROM and can be changed in service mode; the tags follow it.

  Not yet emulated: the card reader mode, the audit and remote vend
  serial links, the beeper's real pitch, switch 3, motor faults, and the
  dollar tube's capacity.

  Hardware for models 11x:
  ________________________________________________
 |        ___   ·········  ····    ::::::::      |
 |       |  |                                    |
 |   ___   ________   ________   ________   ___  |
 |· |2061 |74HC238N  |UDN2595A  |74HC03AN LMC555 |
 |·  ________   ________         ______________  |
 |· |ULN2064B  |74HC32AN        | HY6116AP-10 |  |
 |·                             |_____________|  |
 |   ________   ________        _______________  |
 |· |ULN2064B  |74HC572N       | EPROM        |  |
 |·                            |______________|  |
 |·             ________                         |
 |·            |CA3081_|         ________       ·|
 |·                             |74HC573N       ·|
 |·                       _____________________  |
 |·                      | Intel P80C31BH     | ·|
 |·                      |____________________| ·|
 |             ________                 Xtal     |
 |            |74HC572N               11.05 MHz  |
 |                    ________   ________        |
 |  _____            74HC4052N  |74HC541N        |
 | LM317T                        ________        |
 |·                             |74HC573N        |
 |·                 ________     ____            |
 |·                |LM339N_|    DS1232   SWITCH  |
 |·         ____                                 |
 |·        LMC555             ____    BUZZER    ·|
 |·                         ILCT6               ·|
 |                    ________      ________    ·|
 |·                  |74HC14N|     |UDN2595A    ·|
 |                     ____          ____       ·|
 |                    X24C04P       PCF8583P    ·|
 |  _____             ________     Xtal          |
 | LM2940CT          |DS14C88N                  ·|
 |                           3.6V BATTERY       :|
 |_______________________________________________|

 The PCB is marked 91-11-440.  Seen: rev F (mcb110-005, EPROM sticker Jun 1993, chips from
 1990) and rev K (31058i, EPROM sticker Apr 1994, chips from 1991).  The RAM is an HY6116AP-10
 or UM6116-2L, the watchdog a DS1232 or a Crystal 1232.

 Plus a display PCB with 10 digits, 16 segments per digit (character with decimal
 point and comma tail), controlled with a Rockwell 10957P-40 or compatible (Micrel, etc.).

*/

#include "emu.h"

#include "cpu/mcs51/i80c51.h"
#include "machine/i2cmem.h"
#include "machine/nvram.h"
#include "machine/pcf8583.h"
#include "sound/beep.h"
#include "video/roc10937.h"

#include "speaker.h"

#include "ioprocs.h"

#include <algorithm>

#include "marsvending.lh"

#define LOG_LATCH (1U << 1)
#define LOG_PORT  (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"


namespace {

class marsvending_state : public driver_device
{
public:
	marsvending_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_clock(*this, "clock"),
		m_i2cmem(*this, "i2cmem"),
		m_display(*this, "display"),
		m_beep(*this, "beep"),
		m_inputs(*this, "IN0"),
		m_select(*this, "SELECT"),
		m_config(*this, "CONFIG"),
		m_tubes(*this, "TUBES"),
		m_motor_output(*this, "motor%u", 0U),
		m_stock_output(*this, "stock%u", 0U),
		m_dollars_output(*this, "dollars%u", 0U),
		m_cents_output(*this, "cents%u", 0U),
		m_unset_output(*this, "unset%u", 0U),
		m_bin_output(*this, "bin"),
		m_door_output(*this, "door"),
		m_bill_output(*this, "bill"),
		m_tube_output(*this, "tube%u", 0U)
	{ }

	void marsvending(machine_config &config) ATTR_COLD;
	void init_marsvending() ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(bill_inserted);
	DECLARE_INPUT_CHANGED_MEMBER(coin_inserted);
	DECLARE_INPUT_CHANGED_MEMBER(escrow_return);
	DECLARE_INPUT_CHANGED_MEMBER(door_toggle);
	DECLARE_INPUT_CHANGED_MEMBER(restock);
	DECLARE_INPUT_CHANGED_MEMBER(tube_loaded);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	void prog_map(address_map &map) ATTR_COLD;
	void data_map(address_map &map) ATTR_COLD;

	uint8_t input_r();
	void latch_w(offs_t offset, uint8_t data);
	uint8_t p1_r();
	void p1_w(uint8_t data);
	uint8_t p3_r();
	void p3_w(uint8_t data);

	void update_motor();
	int motor_position() const;
	void fill_shelves();

	// sample machine: five shelves (A to E) of five selections
	static constexpr unsigned SHELVES = 5;
	static constexpr unsigned SHELF_WIDTH = 5;
	static constexpr uint8_t SPIRAL_CAPACITY = 12;
	static constexpr uint8_t PRICES[SHELVES * SHELF_WIDTH] = // cents
	{
		50, 50, 45, 45, 55,
		60, 60, 60, 50, 60,
		65, 75, 40, 80, 75,
		35, 35, 45, 40, 40,
		85, 70, 40, 100, 90
	};

	enum : uint8_t
	{
		BILL_IDLE,
		BILL_CREDIT,    // sending one pulse per dollar
		BILL_ESCROW,    // held, waiting for the controller
		BILL_STACKED    // sending the pulses that confirm it was stacked
	};

	// the real times are not known; the program wants the motor off home within about a second and back
	// home within about four and a half seconds
	static constexpr attotime MOTOR_LEAVE = attotime::from_msec(200);
	static constexpr attotime MOTOR_TURN = attotime::from_msec(2000);

	static constexpr uint8_t CHANGER_POWER_UP = 0x63;
	static constexpr uint8_t CHANGER_ESCROW_RETURN = 0x6e;

	void changer_queue(uint8_t message);
	void changer_send_w(int state);
	void changer_payout(unsigned tube);
	unsigned tube_capacity(unsigned tube) const;
	void load_tube(unsigned tube);

	TIMER_CALLBACK_MEMBER(update_prices);
	TIMER_CALLBACK_MEMBER(pulse_step);
	TIMER_CALLBACK_MEMBER(bill_step);
	TIMER_CALLBACK_MEMBER(changer_bit);
	TIMER_CALLBACK_MEMBER(changer_done);

	required_device<i80c31_device> m_maincpu;
	required_device<pcf8583_device> m_clock;
	required_device<i2c_24c04_device> m_i2cmem;
	required_device<roc10957_device> m_display;
	required_device<beep_device> m_beep;
	required_ioport m_inputs;
	required_ioport m_select;
	required_ioport m_config;
	required_ioport m_tubes;
	output_finder<25> m_motor_output;
	output_finder<25> m_stock_output;
	output_finder<25> m_dollars_output;
	output_finder<25> m_cents_output;
	output_finder<25> m_unset_output;
	output_finder<> m_bin_output;
	output_finder<> m_door_output;
	output_finder<> m_bill_output;
	output_finder<4> m_tube_output;

	emu_timer *m_price_timer = nullptr;
	emu_timer *m_pulse_timer = nullptr;
	emu_timer *m_bill_timer = nullptr;
	emu_timer *m_changer_bit_timer = nullptr;
	emu_timer *m_changer_done_timer = nullptr;

	uint8_t m_latch[3];
	uint8_t m_p1;
	uint8_t m_p3;
	bool m_pulse_low;
	uint8_t m_bill_state;
	uint8_t m_bill_value;
	uint8_t m_bill_pulses;
	bool m_bill_low;
	uint32_t m_motor;
	uint8_t m_stock[SHELVES * SHELF_WIDTH];
	bool m_door_open;
	attotime m_motor_start;

	uint8_t m_changer_queue[8];
	uint8_t m_changer_count;
	uint8_t m_changer_bit;   // 0 idle, 1 start bit, 2-9 data, 10 stop bit
	bool m_changer_rxd;
	bool m_changer_send;
	bool m_changer_ending;
	uint8_t m_tube[4];       // dollar, quarter, dime, nickel, in the program's order
};


void marsvending_state::machine_start()
{
	m_price_timer = timer_alloc(FUNC(marsvending_state::update_prices), this);
	m_pulse_timer = timer_alloc(FUNC(marsvending_state::pulse_step), this);
	m_bill_timer = timer_alloc(FUNC(marsvending_state::bill_step), this);
	m_changer_bit_timer = timer_alloc(FUNC(marsvending_state::changer_bit), this);
	m_changer_done_timer = timer_alloc(FUNC(marsvending_state::changer_done), this);

	m_motor = 0;
	m_motor_start = attotime::zero;
	m_door_open = false;
	fill_shelves();

	save_item(NAME(m_latch));
	save_item(NAME(m_p1));
	save_item(NAME(m_p3));
	save_item(NAME(m_pulse_low));
	save_item(NAME(m_bill_state));
	save_item(NAME(m_bill_value));
	save_item(NAME(m_bill_pulses));
	save_item(NAME(m_bill_low));
	save_item(NAME(m_motor));
	save_item(NAME(m_stock));
	save_item(NAME(m_door_open));
	save_item(NAME(m_motor_start));
	save_item(NAME(m_changer_queue));
	save_item(NAME(m_changer_count));
	save_item(NAME(m_changer_bit));
	save_item(NAME(m_changer_rxd));
	save_item(NAME(m_changer_send));
	save_item(NAME(m_changer_ending));
	save_item(NAME(m_tube));
}

void marsvending_state::machine_reset()
{
	std::fill(std::begin(m_latch), std::end(m_latch), 0);
	m_p1 = 0xff;
	m_p3 = 0xff;
	m_pulse_low = false;
	m_bill_state = BILL_IDLE;
	m_bill_value = 0;
	m_bill_pulses = 0;
	m_bill_output = 0;
	m_bill_low = false;
	m_bill_timer->adjust(attotime::never);
	update_motor();

	for (unsigned i = 0; i < 4; i++)
		load_tube(i);
	m_changer_count = 0;
	m_changer_bit = 0;
	m_changer_rxd = true;
	m_changer_send = false;
	m_changer_ending = false;
	m_changer_bit_timer->adjust(attotime::never);
	m_changer_done_timer->adjust(attotime::never);

	m_maincpu->set_input_line(MCS51_INT0_LINE, CLEAR_LINE);
	m_pulse_timer->adjust(attotime::zero);
	m_price_timer->adjust(attotime::zero, 0, attotime::from_msec(250));
}


// Price tags: show the prices that the program has stored in the EEPROM

void marsvending_state::update_prices(s32 param)
{
	class memory_stream : public util::write_stream
	{
	public:
		virtual std::error_condition finalize() noexcept override { return std::error_condition(); }
		virtual std::error_condition flush() noexcept override { return std::error_condition(); }
		virtual std::error_condition write_some(void const *buffer, std::size_t length, std::size_t &actual) noexcept override
		{
			actual = std::min(length, std::size(m_data) - m_length);
			std::copy_n(reinterpret_cast<uint8_t const *>(buffer), actual, &m_data[m_length]);
			m_length += actual;
			return std::error_condition();
		}

		uint8_t m_data[0x200 + 1] = { };
		std::size_t m_length = 0;
	};

	memory_stream eeprom;
	m_i2cmem->nvram_save(eeprom);

	for (unsigned i = 0; i < SHELVES * SHELF_WIDTH; i++)
	{
		const uint8_t *const record = &eeprom.m_data[((i / SHELF_WIDTH) * 10 + (i % SHELF_WIDTH)) * 3 + 1];
		const uint16_t price = (record[0] | (record[1] << 8)) & 0x3fff; // the top two bits flag motor problems
		const bool unset = price == 0x3fff;
		m_unset_output[i] = unset ? 1 : 0;
		m_dollars_output[i] = unset ? 0 : (price / 100);
		m_cents_output[i] = unset ? 0 : (price % 100);
	}
}


// Selection panel: a train of short falling pulses on external interrupt 0.  The time between two pulses
// gives the key code: the program counts overflows of TH0 from the first pulse to the next, with code 21
// meaning no button.  It calibrates the overflow period on the idle frames.  The panel's real timing is
// not known; the period and offset here make the program's windows line up with every code.

void marsvending_state::pulse_step(s32 param)
{
	constexpr unsigned PANEL_PERIOD = 145; // machine cycles per key code step
	constexpr unsigned PANEL_OFFSET = 98;  // machine cycles added to every interval
	constexpr unsigned PULSE_WIDTH = 4;    // machine cycles
	constexpr unsigned NO_KEY = 21;

	const attotime cycle = attotime::from_ticks(12, m_maincpu->clock());

	if (!m_pulse_low)
	{
		m_maincpu->set_input_line(MCS51_INT0_LINE, ASSERT_LINE);
		m_pulse_low = true;
		m_pulse_timer->adjust(cycle * PULSE_WIDTH);
	}
	else
	{
		m_maincpu->set_input_line(MCS51_INT0_LINE, CLEAR_LINE);
		m_pulse_low = false;

		// the lowest pressed button wins
		const uint32_t pressed = m_select->read();
		unsigned code = NO_KEY;
		for (unsigned i = 0; i < 20; i++)
		{
			if (BIT(pressed, i))
			{
				code = i + 1;
				break;
			}
		}
		m_pulse_timer->adjust(cycle * (PANEL_OFFSET + code * PANEL_PERIOD - PULSE_WIDTH));
	}
}


// Bill validator: it accepts bills while P1.4 is low and sends one credit pulse per dollar on input bit 5.
// The program raises P1.4 to hold the bill in escrow, or leaves it low to have it stacked at once.  It lowers
// P1.4 to stack a held bill and pulses P1.5 to return it.  It removes the credit again unless the validator
// confirms that the bill was stacked by sending pulses a second time within 1.5 seconds (event 0x11).  The
// program debounces the line over 12 of its ticks and ends a burst after 100 ticks without a pulse.

INPUT_CHANGED_MEMBER(marsvending_state::bill_inserted)
{
	if (newval && (m_bill_state == BILL_IDLE) && !BIT(m_p1, 4))
	{
		m_bill_state = BILL_CREDIT;
		m_bill_value = param;
		m_bill_pulses = param;
		m_bill_output = param;
		m_bill_timer->adjust(attotime::zero);
	}
}

void marsvending_state::bill_step(s32 param)
{
	if (m_bill_low)
	{
		m_bill_low = false;
		m_bill_timer->adjust(attotime::from_msec(50));
	}
	else if (m_bill_pulses)
	{
		m_bill_low = true;
		m_bill_pulses--;
		m_bill_timer->adjust(attotime::from_msec(50));
	}
	else if (m_bill_state == BILL_CREDIT)
	{
		// give the program time to take the credit and choose between escrow and stacking
		m_bill_state = BILL_ESCROW;
		m_bill_timer->adjust(attotime::from_msec(200));
	}
	else if (m_bill_state == BILL_ESCROW)
	{
		if (!BIT(m_p1, 4))
		{
			m_bill_state = BILL_STACKED;
			m_bill_pulses = m_bill_value;
		}
		m_bill_timer->adjust(attotime::from_msec(20));
	}
	else
	{
		m_bill_state = BILL_IDLE;
		m_bill_output = 0;
	}
}


// Motors: a motor runs when its row and its column are driven.  Input bit 7 (active low) is the selected
// motor's home switch: the program checks that the motor is at home when it starts it, that it has left
// home about a second later, and then waits for it to come back home before it stops it.  Input bit 6
// (active low) means that no motor is fitted there; nine of those in a row count as a missing shelf.

void marsvending_state::fill_shelves()
{
	for (unsigned i = 0; i < std::size(m_stock); i++)
	{
		m_stock[i] = SPIRAL_CAPACITY;
		m_stock_output[i] = m_stock[i];
	}
}

int marsvending_state::motor_position() const
{
	// index of the selected motor on the fitted shelves, or -1
	for (unsigned row = 0; row < SHELVES; row++)
		for (unsigned column = 0; column < SHELF_WIDTH; column++)
			if (BIT(m_motor, 10 + row) && BIT(m_motor, column))
				return row * SHELF_WIDTH + column;
	return -1;
}

void marsvending_state::update_motor()
{
	const uint32_t columns = m_latch[2] | (BIT(m_latch[0], 7) << 8) | (BIT(m_latch[0], 6) << 9);
	const uint32_t motor = (m_latch[1] && columns) ? ((uint32_t(m_latch[1]) << 10) | columns) : 0;
	if (motor == m_motor)
		return;

	const int old = motor_position();
	if (old >= 0)
	{
		m_motor_output[old] = 0;
		if (((machine().time() - m_motor_start) >= MOTOR_TURN) && m_stock[old])
		{
			// a full turn drops a product into the delivery bin
			m_stock[old]--;
			m_stock_output[old] = m_stock[old];
			m_bin_output = old + 1;
		}
	}

	m_motor = motor;
	m_motor_start = machine().time();

	const int current = motor_position();
	if (current >= 0)
		m_motor_output[current] = 1;
}

INPUT_CHANGED_MEMBER(marsvending_state::door_toggle)
{
	if (newval)
	{
		m_door_open = !m_door_open;
		m_door_output = m_door_open ? 1 : 0;
	}
}

INPUT_CHANGED_MEMBER(marsvending_state::restock)
{
	// the shelves can only be reached with the door open
	if (newval && m_door_open)
	{
		fill_shelves();
		m_bin_output = 0;
	}
}


// Changer: the MicroMech interface of the Mars TRC-6000 and Coinco 9300-L.  The changer pulls Interrupt
// (input bit 4) low when it has a message, the controller pulls Send (P3.5) low, and the changer sends
// the byte at 600 baud, least significant bit first.  This controller then asks again and compares the
// two copies.  When Send stays released, the changer releases Interrupt.
//
// Coin message: bits 6-5 coin (0 dollar, 1 quarter, 2 dime, 3 nickel), bit 4 nickel tube has 7 or more,
// bit 3 dime tube has 9 or more, bit 2 quarter tube has 7 or more, bit 0 coin went to a tube.  The 7, 9
// and 7 are the low sensor levels in the Coinco 9300-L guide.

unsigned marsvending_state::tube_capacity(unsigned tube) const
{
	// full sensor levels from the Coinco 9300-L guide, which has no dollar tube
	switch (tube)
	{
		case 1: return BIT(m_config->read(), 3) ? 22 : 77;
		case 2: return 113;
		case 3: return 78;
		default: return 40; // not known
	}
}

void marsvending_state::load_tube(unsigned tube)
{
	// the operator loads the tubes by hand, at power on or whenever the setting is changed
	const unsigned capacity = tube_capacity(tube);
	switch (BIT(m_tubes->read(), tube * 2, 2))
	{
		case 0: m_tube[tube] = 0; break;
		case 1: m_tube[tube] = 6; break;
		case 2: m_tube[tube] = capacity / 2; break;
		case 3: m_tube[tube] = capacity; break;
	}
	m_tube_output[tube] = m_tube[tube];
}

INPUT_CHANGED_MEMBER(marsvending_state::tube_loaded)
{
	load_tube(param);
}

void marsvending_state::changer_queue(uint8_t message)
{
	if (BIT(m_config->read(), 2))
		return; // no changer

	// status messages carry bit 4 when the low quarter level is set
	if (BIT(message, 1) && BIT(m_config->read(), 3))
		message |= 0x10;

	if (m_changer_count < std::size(m_changer_queue))
		m_changer_queue[m_changer_count++] = message;
}

INPUT_CHANGED_MEMBER(marsvending_state::coin_inserted)
{
	if (!newval)
		return;

	const unsigned tube = param;
	const bool dollar_tube = BIT(m_config->read(), 1);
	bool routed = false;
	if ((tube || dollar_tube) && (m_tube[tube] < tube_capacity(tube)))
	{
		m_tube[tube]++;
		m_tube_output[tube] = m_tube[tube];
		routed = true;
	}

	changer_queue((tube << 5) | ((m_tube[3] >= 7) << 4) | ((m_tube[2] >= 9) << 3) | ((m_tube[1] >= 7) << 2) | (routed ? 1 : 0));
}

INPUT_CHANGED_MEMBER(marsvending_state::escrow_return)
{
	if (newval)
		changer_queue(CHANGER_ESCROW_RETURN);
}

void marsvending_state::changer_send_w(int state)
{
	const bool send = !state;
	if (send == m_changer_send)
		return;
	m_changer_send = send;

	if (send && m_changer_count && !m_changer_bit)
	{
		// asked for the message: send it (again)
		m_changer_ending = false;
		m_changer_done_timer->adjust(attotime::never);
		m_changer_bit = 1;
		m_changer_bit_timer->adjust(attotime::from_usec(500));
	}
	else if (!send && m_changer_count)
	{
		// release Interrupt unless the controller asks again within 4 ms
		m_changer_done_timer->adjust(attotime::from_msec(4));
	}
}

void marsvending_state::changer_bit(s32 param)
{
	if (!m_changer_bit)
		return;

	const uint8_t data = m_changer_queue[0];
	if (m_changer_bit == 1)
		m_changer_rxd = false;
	else if (m_changer_bit <= 9)
		m_changer_rxd = BIT(data, m_changer_bit - 2);
	else
		m_changer_rxd = true;

	if (m_changer_bit++ > 10)
	{
		m_changer_bit = 0;
		m_changer_rxd = true;
		return;
	}
	m_changer_bit_timer->adjust(attotime::from_hz(600));
}

void marsvending_state::changer_done(s32 param)
{
	if (!m_changer_count || m_changer_send || m_changer_bit)
		return;

	if (!m_changer_ending)
	{
		// release Interrupt, then leave a gap before the next message
		m_changer_ending = true;
		m_changer_done_timer->adjust(attotime::from_msec(20));
		return;
	}

	m_changer_ending = false;
	std::copy(std::begin(m_changer_queue) + 1, std::begin(m_changer_queue) + m_changer_count, std::begin(m_changer_queue));
	m_changer_count--;
}

void marsvending_state::changer_payout(unsigned tube)
{
	if (m_tube[tube])
	{
		m_tube[tube]--;
		m_tube_output[tube] = m_tube[tube];
	}
}


uint8_t marsvending_state::input_r()
{
	uint8_t data = m_inputs->read() | 0xf3;

	// service mode needs bits 0 and 1 low; bit 1 is the door switch, bit 0 may be P4's key switch
	if (m_door_open)
		data &= ~0x03;

	if (m_changer_count && !m_changer_ending)
		data &= ~0x10;

	if (m_bill_low)
		data &= ~0x20;

	if (m_motor && (motor_position() < 0))
	{
		data &= ~0x40;
	}
	else
	{
		const attotime running = machine().time() - m_motor_start;
		if (!m_motor || (running < MOTOR_LEAVE) || (running >= MOTOR_TURN))
			data &= ~0x80;
	}

	return data;
}

void marsvending_state::latch_w(offs_t offset, uint8_t data)
{
	const uint8_t old = m_latch[offset];
	if (old != data)
		LOGMASKED(LOG_LATCH, "%s: latch %d = %02x\n", machine().describe_context(), offset, data);
	m_latch[offset] = data;

	if (!offset)
	{
		// coin payout solenoids, active low
		for (unsigned tube = 0; tube < 4; tube++)
			if (BIT(old, tube) && !BIT(data, tube))
				changer_payout(tube);

		// changer reset: the changer reports a power up when released
		if (BIT(old, 4) && !BIT(data, 4))
			changer_queue(CHANGER_POWER_UP);

		m_beep->set_state(!BIT(data, 5));
	}

	update_motor();
}

uint8_t marsvending_state::p1_r()
{
	// the I2C data line is open drain: the master and both devices can pull it low
	uint8_t data = m_p1;
	if (!(m_i2cmem->read_sda() && m_clock->sda_r()))
		data &= 0x7f;
	return data;
}

void marsvending_state::p1_w(uint8_t data)
{
	const uint8_t changed = m_p1 ^ data;
	m_p1 = data;

	// display (Rockwell 10957 serial input)
	if (BIT(changed, 1))
		m_display->por(BIT(data, 1));
	if (BIT(changed, 2))
		m_display->data(BIT(data, 2));
	if (BIT(changed, 0))
		m_display->sclk(BIT(data, 0));

	// I2C
	if (BIT(changed, 6) || BIT(changed, 7))
	{
		m_i2cmem->write_scl(BIT(data, 6));
		m_i2cmem->write_sda(BIT(data, 7));
		m_clock->scl_w(BIT(data, 6));
		m_clock->sda_w(BIT(data, 7));
	}

	// the program returns a bill held in escrow
	if (BIT(changed, 5) && BIT(data, 5) && (m_bill_state == BILL_ESCROW))
	{
		m_bill_state = BILL_IDLE;
		m_bill_output = 0;
		m_bill_timer->adjust(attotime::never);
	}

	if (changed & 0x38)
		LOGMASKED(LOG_PORT, "%s: P1 bits 3-5 = %02x\n", machine().describe_context(), (data >> 3) & 7);
}

uint8_t marsvending_state::p3_r()
{
	// serial receive comes from the changer; the interrupt and timer pins come from the input lines
	return 0xfe | (m_changer_rxd ? 1 : 0);
}

void marsvending_state::p3_w(uint8_t data)
{
	if ((m_p3 ^ data) & 0x38)
		LOGMASKED(LOG_PORT, "%s: P3 bits 3-5 = %02x\n", machine().describe_context(), (data >> 3) & 7);
	m_p3 = data;

	changer_send_w(BIT(data, 5));
}


void marsvending_state::prog_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("maincpu", 0);
}

void marsvending_state::data_map(address_map &map)
{
	map(0x0000, 0x07ff).ram().share("xram");
	map(0x8000, 0x8000).r(FUNC(marsvending_state::input_r));
	map(0x8000, 0x8002).w(FUNC(marsvending_state::latch_w));
}

static INPUT_PORTS_START( marsvending )
	PORT_START("SELECT") // selection panel, in key code order
	PORT_BIT( 0x00001, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection A") PORT_CODE(KEYCODE_A)
	PORT_BIT( 0x00002, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection B") PORT_CODE(KEYCODE_B)
	PORT_BIT( 0x00004, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection C") PORT_CODE(KEYCODE_C)
	PORT_BIT( 0x00008, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection D") PORT_CODE(KEYCODE_D)
	PORT_BIT( 0x00010, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection E") PORT_CODE(KEYCODE_E)
	PORT_BIT( 0x00020, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection F") PORT_CODE(KEYCODE_F)
	PORT_BIT( 0x00040, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection G") PORT_CODE(KEYCODE_G)
	PORT_BIT( 0x00080, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection H") PORT_CODE(KEYCODE_H)
	PORT_BIT( 0x00100, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection J") PORT_CODE(KEYCODE_J)
	PORT_BIT( 0x00200, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection K") PORT_CODE(KEYCODE_K)
	PORT_BIT( 0x00400, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 1") PORT_CODE(KEYCODE_1)
	PORT_BIT( 0x00800, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 2") PORT_CODE(KEYCODE_2)
	PORT_BIT( 0x01000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 3") PORT_CODE(KEYCODE_3)
	PORT_BIT( 0x02000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 4") PORT_CODE(KEYCODE_4)
	PORT_BIT( 0x04000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 5") PORT_CODE(KEYCODE_5)
	PORT_BIT( 0x08000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 6") PORT_CODE(KEYCODE_6)
	PORT_BIT( 0x10000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 7") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x20000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 8") PORT_CODE(KEYCODE_8)
	PORT_BIT( 0x40000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 9") PORT_CODE(KEYCODE_9)
	PORT_BIT( 0x80000, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Selection 10") PORT_CODE(KEYCODE_0)

	PORT_START("IN0")
	PORT_BIT( 0x03, IP_ACTIVE_LOW, IPT_UNUSED ) // door, see input_r
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Mode Switch")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Switch 3") PORT_CODE(KEYCODE_F1)
	PORT_BIT( 0xf0, IP_ACTIVE_LOW, IPT_UNUSED ) // changer, bill validator and motors, see input_r

	PORT_START("DOOR")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Open/Close Door") PORT_CODE(KEYCODE_O) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::door_toggle), 0)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Restock Shelves") PORT_CODE(KEYCODE_S) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::restock), 0)

	PORT_START("COINS")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN4 ) PORT_NAME("Dollar Coin") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::coin_inserted), 0)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_COIN5 ) PORT_NAME("Quarter") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::coin_inserted), 1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN6 ) PORT_NAME("Dime") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::coin_inserted), 2)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_COIN7 ) PORT_NAME("Nickel") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::coin_inserted), 3)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Coin Return") PORT_CODE(KEYCODE_R) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::escrow_return), 0)

	PORT_START("CONFIG")
	PORT_CONFNAME( 0x02, 0x00, "Dollar coin tube" )
	PORT_CONFSETTING(    0x00, DEF_STR( No ) )
	PORT_CONFSETTING(    0x02, DEF_STR( Yes ) )
	PORT_CONFNAME( 0x04, 0x00, "Changer" )
	PORT_CONFSETTING(    0x00, "Fitted" )
	PORT_CONFSETTING(    0x04, "Not fitted (card reader, not emulated)" )
	PORT_CONFNAME( 0x08, 0x00, "Changer quarter tube level" )
	PORT_CONFSETTING(    0x00, "High (77)" )
	PORT_CONFSETTING(    0x08, "Low (22)" )

	PORT_START("TUBES")
	PORT_CONFNAME( 0xc0, 0xc0, "Changer nickel tube" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::tube_loaded), 3)
	PORT_CONFSETTING(    0x00, "Empty" )
	PORT_CONFSETTING(    0x40, "Low" )
	PORT_CONFSETTING(    0x80, "Half" )
	PORT_CONFSETTING(    0xc0, "Full" )
	PORT_CONFNAME( 0x30, 0x30, "Changer dime tube" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::tube_loaded), 2)
	PORT_CONFSETTING(    0x00, "Empty" )
	PORT_CONFSETTING(    0x10, "Low" )
	PORT_CONFSETTING(    0x20, "Half" )
	PORT_CONFSETTING(    0x30, "Full" )
	PORT_CONFNAME( 0x0c, 0x0c, "Changer quarter tube" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::tube_loaded), 1)
	PORT_CONFSETTING(    0x00, "Empty" )
	PORT_CONFSETTING(    0x04, "Low" )
	PORT_CONFSETTING(    0x08, "Half" )
	PORT_CONFSETTING(    0x0c, "Full" )
	PORT_CONFNAME( 0x03, 0x00, "Changer dollar tube" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::tube_loaded), 0)
	PORT_CONFSETTING(    0x00, "Empty" )
	PORT_CONFSETTING(    0x01, "Low" )
	PORT_CONFSETTING(    0x02, "Half" )
	PORT_CONFSETTING(    0x03, "Full" )

	PORT_START("BILLS")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) PORT_NAME("$1 Bill") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::bill_inserted), 1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_COIN2 ) PORT_NAME("$2 Bill") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::bill_inserted), 2)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN3 ) PORT_NAME("$5 Bill") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(marsvending_state::bill_inserted), 5)
INPUT_PORTS_END

void marsvending_state::marsvending(machine_config &config)
{
	NVRAM(config, "xram", nvram_device::DEFAULT_ALL_0); // 6116 RAM kept by the 3.6V battery

	I80C31(config, m_maincpu, 11.0592_MHz_XTAL); // Intel P80C31BH
	m_maincpu->set_addrmap(AS_PROGRAM, &marsvending_state::prog_map);
	m_maincpu->set_addrmap(AS_DATA, &marsvending_state::data_map);
	m_maincpu->port_in_cb<1>().set(FUNC(marsvending_state::p1_r));
	m_maincpu->port_out_cb<1>().set(FUNC(marsvending_state::p1_w));
	m_maincpu->port_in_cb<3>().set(FUNC(marsvending_state::p3_r));
	m_maincpu->port_out_cb<3>().set(FUNC(marsvending_state::p3_w));

	PCF8583(config, m_clock, 32.768_kHz_XTAL).set_a0(1); // PCF8583P, address 0xa2/0xa3

	I2C_24C04(config, m_i2cmem).set_e2(1); // X24C04P, address 0xa8/0xa9

	ROC10957(config, m_display); // Rockwell 10957P-40 or compatible, 10 digits, 16 segments per digit (character with decimal point and comma tail)

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beep, 3000).add_route(ALL_OUTPUTS, "mono", 0.5); // Sonitron SM4B, pitch not known

	config.set_default_layout(layout_marsvending);
}


void marsvending_state::init_marsvending()
{
	// Sample prices for the stocked shelves, used when there is no saved EEPROM.  A record is three bytes:
	// the price in cents, low byte first (0x3fff when not set), and the product code (0xff when not set).
	uint8_t *const eeprom = memregion("i2cmem")->base();
	for (unsigned row = 0; row < 8; row++)
	{
		for (unsigned column = 0; column < 10; column++)
		{
			const bool fitted = (row < SHELVES) && (column < SHELF_WIDTH);
			const uint16_t price = fitted ? PRICES[row * SHELF_WIDTH + column] : 0x3fff;
			uint8_t *const record = &eeprom[(row * 10 + column) * 3 + 1];
			record[0] = price & 0xff;
			record[1] = price >> 8;
			record[2] = 0xff;
		}
	}
}

ROM_START( apvm110 )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "31058i.bin",     0x0000, 0x8000, CRC(b83a7b19) SHA1(8e7dffd2c1040017151a2da5bd72a16eda542fc5) )

	ROM_REGION( 0x200, "i2cmem", ROMREGION_ERASEFF ) // filled with sample prices
ROM_END

ROM_START( apvm110a )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "mcb110-005.bin", 0x0000, 0x8000, CRC(94e0e2a2) SHA1(cfa5d41d5ff9dfdd0a042be7e1a321cf4b0253c2) )

	ROM_REGION( 0x200, "i2cmem", ROMREGION_ERASEFF ) // filled with sample prices
ROM_END


} // anonymous namespace


SYST( 1990, apvm110,  0,       0, marsvending, marsvending, marsvending_state, init_marsvending, "Mars Electronics", "Automatic Products Vending Machine model 110 (set 1)", MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING )
SYST( 1990, apvm110a, apvm110, 0, marsvending, marsvending, marsvending_state, init_marsvending, "Mars Electronics", "Automatic Products Vending Machine model 110 (set 2)", MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING )
