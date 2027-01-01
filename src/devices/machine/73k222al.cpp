// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    TDK / Teridian 73K222AL V.22, V.21, Bell 212A, 103 single-chip modem

    Reference: Teridian 73K222AL data sheet, rev 6.0, July 2005

               ITU-T V.22 (1988)

    The data sheet gives ranges for the detectors, this uses the middle of
    each. RXA and TXA are 1.0 at the peak of a sine of 0 dBm0.

    Assumption: the carrier detector ignores the answer tone while that is
    detected, V.22 3.3 asks for it and the data sheet does not say. Long
    loop is only reported with a carrier.

    The data sheet says that some parts write a wrong value when a register
    gets an alternating pattern and then its complement over the serial
    command interface. That is not emulated.

***************************************************************************/

#include "emu.h"
#include "73k222al.h"

#include <algorithm>
#include <cmath>
#include <numbers>

//#define VERBOSE (LOG_GENERAL)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(TDK73K222AL, tdk73k222al_device, "73k222al", "TDK 73K222AL modem")


namespace {

// registers
enum : offs_t
{
	REG_CR0 = 0,
	REG_CR1 = 1,
	REG_DR = 2,
	REG_TR = 3,
	REG_ID = 6
};

// control register 0
enum : uint8_t
{
	CR0_ORIGINATE = 0x01,
	CR0_TX_ENABLE = 0x02,
	CR0_MODE = 0x3c,
	CR0_MODE_FSK = 0x30,
	CR0_MODULATION = 0x80    // FSK: V.21, DPSK: 600 bit/s
};

// control register 1
enum : uint8_t
{
	CR1_TEST = 0x03,
	CR1_TEST_ANALOG = 0x01,
	CR1_TEST_REMOTE = 0x02,
	CR1_TEST_LOCAL = 0x03,
	CR1_RESET = 0x04,
	CR1_CLK = 0x08,          // CLK: crystal, 16 times the data rate
	CR1_BYPASS_SCRAMBLER = 0x10,
	CR1_ENABLE_INT = 0x20,
	CR1_PATTERN = 0xc0,
	CR1_PATTERN_ALTERNATE = 0x40,
	CR1_PATTERN_MARK = 0x80,
	CR1_PATTERN_SPACE = 0xc0
};

// detect register
enum : uint8_t
{
	DR_LONG_LOOP = 0x01,
	DR_CALL_PROGRESS = 0x02,
	DR_ANSWER_TONE = 0x04,
	DR_CARRIER = 0x08,
	DR_UNSCRAMBLED_MARK = 0x10,
	DR_RECEIVE_DATA = 0x20
};

// tone register
enum : uint8_t
{
	TR_DTMF_CODE = 0x0f,
	TR_CCITT = 0x01,         // 2100 Hz answer tone, 550 Hz guard tone
	TR_OVERSPEED = 0x02,
	TR_DTMF = 0x10,
	TR_ANSWER_TONE = 0x20,
	TR_GUARD_TONE = 0x40,
	TR_RXD_DISABLE = 0x80
};

constexpr uint8_t ID_73K222AL = 0x80;

constexpr uint32_t ANSWER_TONE_BELL = 2225;
constexpr uint32_t ANSWER_TONE_CCITT = 2100;
constexpr uint32_t GUARD_TONE_1800 = 1800;
constexpr uint32_t GUARD_TONE_550 = 550;

constexpr uint32_t SAMPLE_RATE = 1200 * 16;
constexpr uint32_t TICK_RATE = SAMPLE_RATE / 2;

// data sheet: call progress 27-80/27-80 ms, answer tone 20-45/10-30 ms, carrier 15-45/10-24 ms
// from the line, less what the filters take
struct detect_delay { uint8_t bit; uint32_t on_us, off_us; };
constexpr detect_delay DETECT_DELAY[] =
{
	{ DR_CALL_PROGRESS, 45'000, 45'000 },
	{ DR_ANSWER_TONE,   24'000, 12'000 },
	{ DR_CARRIER,       22'000,  8'000 }
};

// 165.5 ms of unscrambled marks at 1200 bit/s
constexpr uint32_t UNSCRAMBLED_MARKS = 199;

// bits not yet sent that cause a stop bit to be deleted, and how often that may be
constexpr uint32_t STOP_BACKLOG = 2;
constexpr uint32_t STOP_KEEP = 8;
constexpr uint32_t STOP_KEEP_OVERSPEED = 4;

constexpr double CARRIER_LOW = 1200.0;
constexpr double CARRIER_HIGH = 2400.0;

// mean squares of the line's signal, -44 and -47, -37.5 and -39.5, -45.75 dBm0
constexpr double LEVEL_CARRIER_ON = 2.0e-5;
constexpr double LEVEL_CARRIER_OFF = 1.0e-5;
constexpr double LEVEL_CALL_PROGRESS_ON = 8.9e-5;
constexpr double LEVEL_CALL_PROGRESS_OFF = 5.6e-5;
constexpr double LEVEL_ANSWER_TONE = 1.33e-5;

constexpr double LEVEL_LONG_LOOP = 2.5e-4; // -33 dBm0

// part of the energy that has to be in the answer tone, makes the width 2.5 percent
constexpr double ANSWER_TONE_PART = 0.5;

// band pass 350 to 620 Hz, two of these
constexpr double CALL_PROGRESS_CENTER = 466.0;
constexpr double CALL_PROGRESS_Q = 1.7;

// codes 0 to 15 are D 1 2 3 4 5 6 7 8 9 0 * # A B C
constexpr uint16_t DTMF_TONES[16][2] =
{
	{ 941, 1633 }, { 697, 1209 }, { 697, 1336 }, { 697, 1477 },
	{ 770, 1209 }, { 770, 1336 }, { 770, 1477 }, { 852, 1209 },
	{ 852, 1336 }, { 852, 1477 }, { 941, 1336 }, { 941, 1209 },
	{ 941, 1477 }, { 697, 1633 }, { 770, 1633 }, { 852, 1633 }
};

// FSK frequencies: Bell 103 and V.21, answer and originate, space and mark
constexpr uint16_t FSK_TONES[2][2][2] =
{
	{ { 2025, 2225 }, { 1070, 1270 } },
	{ { 1850, 1650 }, { 1180,  980 } }
};

// output levels, DTMF -9 and -7 dBm0, others -10 dBm0
constexpr double LEVEL_DTMF_LOW = 0.355;
constexpr double LEVEL_DTMF_HIGH = 0.447;
constexpr double LEVEL_TONE = 0.316;
// guard tones 3 and 6 dB below the data
constexpr double LEVEL_GUARD_550 = 0.224;
constexpr double LEVEL_GUARD_1800 = 0.158;
constexpr double LEVEL_DPSK = 1.789; // for a pulse of unit energy

} // anonymous namespace


tdk73k222al_device::tdk73k222al_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, TDK73K222AL, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	m_int_cb(*this),
	m_rxd_cb(*this),
	m_txclk_cb(*this),
	m_rxclk_cb(*this),
	m_clk_cb(*this),
	m_cr0(0),
	m_cr1(0),
	m_tr(0),
	m_dr(0),
	m_target(0),
	m_int_pending(false),
	m_int(1),
	m_rxd(1),
	m_txd(1),
	m_reset(0),
	m_exclk(1),
	m_address(0),
	m_shift(0),
	m_rd(1),
	m_wr(1),
	m_data(1),
	m_txclk(1),
	m_rxclk(1),
	m_clk(0),
	m_phase{},
	m_carrier_phase(0.0),
	m_symbol_sample(0),
	m_symbol_phase(0),
	m_scrambler(0),
	m_scrambler_ones(0),
	m_pattern(0),
	m_tx_character(0),
	m_tx_sample(0),
	m_tx_break(false),
	m_tx_kept(0),
	m_tx_last(1),
	m_tx_bit(1)
{
	reset_receiver();
}

void tdk73k222al_device::device_start()
{
	// square root of a raised cosine, 75 percent
	constexpr double ROLL_OFF = 0.75;
	double energy = 0.0;
	for (int i = 0; i <= PULSE_SAMPLES; i++)
	{
		// the offset keeps clear of the two points that have no value
		const double t = (double(i) - PULSE_SAMPLES / 2 + 1.0e-4) / SYMBOL_SAMPLES;
		const double x = 4.0 * ROLL_OFF * t;
		const double angle = std::numbers::pi * t;
		m_pulse[i] = (sin(angle * (1.0 - ROLL_OFF)) + x * cos(angle * (1.0 + ROLL_OFF))) / (angle * (1.0 - x * x));
		energy += m_pulse[i] * m_pulse[i];
	}
	for (double &sample : m_pulse)
		sample /= sqrt(energy);

	// transmitter and receiver are separate streams, so that a line can connect them
	m_rx_stream = stream_alloc(1, 0, SAMPLE_RATE);
	m_tx_stream = stream_alloc(0, 1, SAMPLE_RATE);

	m_tick_timer = timer_alloc(FUNC(tdk73k222al_device::tick), this);
	m_txclk_timer = timer_alloc(FUNC(tdk73k222al_device::internal_txclk), this);
	m_detect_timer[DETECT_CALL_PROGRESS] = timer_alloc(FUNC(tdk73k222al_device::detected<DETECT_CALL_PROGRESS>), this);
	m_detect_timer[DETECT_ANSWER_TONE] = timer_alloc(FUNC(tdk73k222al_device::detected<DETECT_ANSWER_TONE>), this);
	m_detect_timer[DETECT_CARRIER] = timer_alloc(FUNC(tdk73k222al_device::detected<DETECT_CARRIER>), this);

	save_item(NAME(m_cr0));
	save_item(NAME(m_cr1));
	save_item(NAME(m_tr));
	save_item(NAME(m_dr));
	save_item(NAME(m_target));
	save_item(NAME(m_int_pending));
	save_item(NAME(m_int));
	save_item(NAME(m_rxd));
	save_item(NAME(m_txd));
	save_item(NAME(m_reset));
	save_item(NAME(m_exclk));
	save_item(NAME(m_address));
	save_item(NAME(m_shift));
	save_item(NAME(m_rd));
	save_item(NAME(m_wr));
	save_item(NAME(m_data));
	save_item(NAME(m_txclk));
	save_item(NAME(m_rxclk));
	save_item(NAME(m_clk));
	save_item(NAME(m_phase));
	save_item(NAME(m_carrier_phase));
	save_item(NAME(m_symbol_sample));
	save_item(NAME(m_symbol_phase));
	save_item(NAME(m_scrambler));
	save_item(NAME(m_scrambler_ones));
	save_item(NAME(m_pattern));
	save_item(NAME(m_tx_character));
	save_item(NAME(m_tx_sample));
	save_item(NAME(m_tx_kept));
	save_item(NAME(m_tx_break));
	save_item(NAME(m_tx_last));
	save_item(NAME(m_carrier_level));
	save_item(NAME(m_descrambler));
	save_item(NAME(m_mark_count));
	save_item(NAME(m_rx_count));
	save_item(NAME(m_rx_held));
	save_item(NAME(m_rx_spaces));
	save_item(NAME(m_rx_break));
	save_item(NAME(m_tx_bit));
	save_item(NAME(m_rx_half));
	save_item(NAME(m_rx_clock));
	save_item(NAME(m_symbol_length));
	save_item(NAME(m_long_loop));
	save_item(NAME(m_rx_out));
	save_item(NAME(m_rx_delay));
	save_item(NAME(m_rx_delay_pos));
	save_item(NAME(m_rx_data));
	save_item(NAME(m_call_progress));
	save_item(NAME(m_answer_tone));
	save_item(NAME(m_tx_bits.data));
	save_item(NAME(m_tx_bits.first));
	save_item(NAME(m_tx_bits.count));
	save_item(NAME(m_loop.data));
	save_item(NAME(m_loop.first));
	save_item(NAME(m_loop.count));
	save_item(STRUCT_MEMBER(m_rx_bits.data, data));
	save_item(STRUCT_MEMBER(m_rx_bits.data, samples));
	save_item(NAME(m_rx_bits.first));
	save_item(NAME(m_rx_bits.count));
	save_item(STRUCT_MEMBER(m_symbols, re));
	save_item(STRUCT_MEMBER(m_symbols, im));
	save_item(STRUCT_MEMBER(m_history, re));
	save_item(STRUCT_MEMBER(m_history, im));
	save_item(NAME(m_middle.re));
	save_item(NAME(m_middle.im));
	save_item(NAME(m_previous.re));
	save_item(NAME(m_previous.im));
	save_item(NAME(m_history_pos));
	save_item(NAME(m_rx_phase));
	save_item(NAME(m_energy));
	save_item(NAME(m_energy_pos));
	save_item(NAME(m_strobe));
	save_item(NAME(m_timing));
	save_item(NAME(m_rx_samples));
	save_item(NAME(m_block));
	save_item(NAME(m_block_pos));
	save_item(NAME(m_filter));
	save_item(NAME(m_filter_energy));
}

void tdk73k222al_device::device_reset()
{
	clear_registers();
}


//-------------------------------------------------
//  state helpers
//-------------------------------------------------

bool tdk73k222al_device::powered() const
{
	return (m_cr0 & CR0_MODE) != 0;
}

bool tdk73k222al_device::fsk() const
{
	return (m_cr0 & CR0_MODE) == CR0_MODE_FSK;
}

bool tdk73k222al_device::analog_loopback() const
{
	return powered() && ((m_cr1 & CR1_TEST) == CR1_TEST_ANALOG);
}

bool tdk73k222al_device::transmitting_data() const
{
	const bool tone = (m_tr & TR_DTMF) || ((m_tr & TR_ANSWER_TONE) && !(m_cr0 & CR0_ORIGINATE));
	return powered() && !tone && ((m_cr0 & CR0_TX_ENABLE) || analog_loopback());
}

bool tdk73k222al_device::transmit_high() const
{
	return !(m_cr0 & CR0_ORIGINATE);
}

bool tdk73k222al_device::receive_high() const
{
	return analog_loopback() ? transmit_high() : !transmit_high();
}

uint32_t tdk73k222al_device::bit_samples() const
{
	return (m_cr0 & CR0_MODULATION) ? SYMBOL_SAMPLES : (SYMBOL_SAMPLES / 2);
}

bool tdk73k222al_device::overspeed() const
{
	return (m_tr & (TR_DTMF | TR_OVERSPEED)) == TR_OVERSPEED;
}

// 8 to 11 in the asynchronous modes, or 0
uint32_t tdk73k222al_device::character_bits() const
{
	const uint32_t mode = (m_cr0 & CR0_MODE) >> 2;
	return ((mode & 0x0c) == 0x04) ? (8 + (mode & 3)) : 0;
}

// 1 internal, 2 external, 3 slave, or 0
uint32_t tdk73k222al_device::synchronous() const
{
	const uint32_t mode = (m_cr0 & CR0_MODE) >> 2;
	return (mode <= 3) ? mode : 0;
}

bool tdk73k222al_device::remote_loopback() const
{
	return powered() && !fsk() && ((m_cr1 & CR1_TEST) == CR1_TEST_REMOTE);
}

// detections that can cause an interrupt
uint8_t tdk73k222al_device::detect_mask() const
{
	uint8_t mask = 0;
	if (powered() && (m_cr1 & CR1_ENABLE_INT))
	{
		mask = DR_UNSCRAMBLED_MARK;
		if (!(m_cr0 & CR0_TX_ENABLE))
			mask |= DR_CALL_PROGRESS | DR_ANSWER_TONE;
		if (!(m_tr & TR_DTMF))
			mask |= DR_CARRIER;
	}
	return mask;
}

void tdk73k222al_device::clear_registers()
{
	update_streams();
	m_cr0 = 0;
	m_cr1 = 0;
	m_tr = 0;
	m_int_pending = false;
	update_detect();
	update_rxd();
	update_rxclk();
	update_int();
	update_clk();
}

// CLK output
void tdk73k222al_device::update_clk()
{
	const bool rate = (m_cr1 & CR1_CLK) && powered() && !fsk();
	const uint32_t frequency = rate ? (16 * SAMPLE_RATE / bit_samples()) : clock();
	if (frequency != m_clk)
	{
		m_clk = frequency;
		m_clk_cb(frequency);
	}
}

void tdk73k222al_device::update_streams()
{
	m_tx_stream->update();
	m_rx_stream->update();
}

TIMER_CALLBACK_MEMBER(tdk73k222al_device::tick)
{
	update_streams();
	update_detect();
	update_rxd();
	update_rxclk();
}


//-------------------------------------------------
//  detect circuitry
//-------------------------------------------------

void tdk73k222al_device::update_detect()
{
	// power down disables everything
	if (!powered())
	{
		for (emu_timer *timer : m_detect_timer)
			timer->adjust(attotime::never);
		m_tick_timer->adjust(attotime::never);
		m_txclk_timer->adjust(attotime::never);
		reset_receiver();
		m_loop.clear();
		m_tx_bits.clear();
		m_tx_sample = 0;
		m_tx_break = false;
		m_target = 0;
		m_dr = 0;
		return;
	}

	if (m_tick_timer->expire().is_never())
		m_tick_timer->adjust(attotime::from_hz(TICK_RATE), 0, attotime::from_hz(TICK_RATE));
	if (m_txclk_timer->expire().is_never())
		m_txclk_timer->adjust(attotime::from_hz(2 * SAMPLE_RATE / bit_samples()));

	uint8_t target = 0;
	if (m_call_progress)
		target |= DR_CALL_PROGRESS;
	if (m_answer_tone)
		target |= DR_ANSWER_TONE;
	if (m_carrier_level && !((m_target & DR_CARRIER) ? bool(m_dr & DR_ANSWER_TONE) : m_answer_tone))
		target |= DR_CARRIER;

	for (uint32_t i = 0; i < DETECT_COUNT; i++)
	{
		const detect_delay &delay = DETECT_DELAY[i];
		if ((target ^ m_target) & delay.bit)
			m_detect_timer[i]->adjust(attotime::from_usec((target & delay.bit) ? delay.on_us : delay.off_us), (target & delay.bit) ? 1 : 0);
	}
	m_target = target;

	if ((m_dr & DR_CARRIER) && m_long_loop)
		m_dr |= DR_LONG_LOOP;
	else
		m_dr &= ~DR_LONG_LOOP;

	// no delay apart from the count
	const bool marks = !fsk() && (m_dr & DR_CARRIER) && (m_mark_count >= UNSCRAMBLED_MARKS);
	if (marks != bool(m_dr & DR_UNSCRAMBLED_MARK))
	{
		m_dr ^= DR_UNSCRAMBLED_MARK;
		LOG("detect %02x\n", m_dr);
		if (detect_mask() & DR_UNSCRAMBLED_MARK)
			m_int_pending = true;
		update_int();
	}
}

template <uint32_t Detect> TIMER_CALLBACK_MEMBER(tdk73k222al_device::detected)
{
	const uint8_t bit = DETECT_DELAY[Detect].bit;
	const uint8_t old = m_dr;

	m_dr = param ? (m_dr | bit) : (m_dr & ~bit);
	if (m_dr == old)
		return;

	LOG("detect %02x\n", m_dr);
	if (bit & detect_mask())
		m_int_pending = true;
	update_rxd();
	update_int();
}

void tdk73k222al_device::update_int()
{
	const int state = (m_int_pending && (m_cr1 & CR1_ENABLE_INT) && powered()) ? 0 : 1;
	if (state != m_int)
	{
		m_int = state;
		m_int_cb(m_int);
	}
}


//-------------------------------------------------
//  data
//-------------------------------------------------

void tdk73k222al_device::update_rxd()
{
	int data = 1;

	if (powered())
	{
		switch (m_cr1 & CR1_TEST)
		{
		case CR1_TEST_REMOTE:
			data = 1;
			break;
		case CR1_TEST_LOCAL:
			data = m_txd;
			break;
		default:
			data = (m_dr & DR_CARRIER) ? m_rx_data : 1;
			break;
		}
	}

	m_dr = data ? (m_dr | DR_RECEIVE_DATA) : (m_dr & ~DR_RECEIVE_DATA);

	// the pin is pulled up when it is disabled
	if (m_tr & TR_RXD_DISABLE)
		data = 1;

	if (data != m_rxd)
	{
		m_rxd = data;
		m_rxd_cb(m_rxd);
	}
}


// valid as long as a carrier is present
void tdk73k222al_device::update_rxclk()
{
	const int state = (powered() && !fsk() && (m_dr & DR_CARRIER)) ? m_rx_clock : 1;
	if (state != m_rxclk)
	{
		m_rxclk = state;
		m_rxclk_cb(state);
		if (synchronous() == 3)
			txclk(state);
	}
}


//-------------------------------------------------
//  transmitter
//-------------------------------------------------

// asynchronous to synchronous converter: whole characters from TXD
void tdk73k222al_device::sample_txd()
{
	const uint32_t bits = character_bits();
	if (!bits || remote_loopback())
		return;

	if (!m_tx_sample)
	{
		if (m_txd || !m_tx_last)
		{
			m_tx_last = m_txd;
			return;
		}
		m_tx_character = 0;
		if (m_tx_break)
		{
			// V.14: the break and a mark come before the next character
			if (!m_tx_bits.full())
				m_tx_bits.push_back(1);
			m_tx_break = false;
		}
	}
	m_tx_last = m_txd;

	const uint32_t length = bit_samples();
	const uint32_t bit = m_tx_sample / length;
	if ((m_tx_sample % length) == (length / 2))
		m_tx_character |= uint32_t(m_txd) << bit;
	m_tx_sample++;

	if (m_tx_sample > ((bits - 1) * length + length / 2))
	{
		const bool stop = BIT(m_tx_character, bits - 1);
		const auto queue =
				[this] (uint32_t data, uint32_t count)
				{
					for (uint32_t i = 0; (i < count) && !m_tx_bits.full(); i++)
						m_tx_bits.push_back(BIT(data, i));
				};
		const uint32_t keep = overspeed() ? STOP_KEEP_OVERSPEED : STOP_KEEP;
		if (stop && (m_tx_bits.count >= STOP_BACKLOG) && (m_tx_kept >= keep))
		{
			m_tx_kept = 0;
			queue(m_tx_character, bits - 1);
		}
		else if (stop || m_tx_character)
		{
			// a missing stop bit is inserted
			m_tx_kept++;
			queue(m_tx_character | (1U << (bits - 1)), bits);
		}
		else
		{
			// break
			queue(0, 2 * bits + 3);
			m_tx_break = true;
		}
		m_tx_sample = 0;
	}
}

// synchronous modes: TXD on the rising edge of the clock
void tdk73k222al_device::queue_bit(int data)
{
	// no more than two symbols behind when the clocks differ
	if (m_tx_bits.count >= 4)
		m_tx_bits.pop_front();
	m_tx_bits.push_back(data);
}

void tdk73k222al_device::txclk(int state)
{
	if (state == m_txclk)
		return;

	m_txclk = state;
	if (state && synchronous() && !remote_loopback())
	{
		m_tx_stream->update();
		queue_bit(m_txd);
	}
	m_txclk_cb(state);
}

TIMER_CALLBACK_MEMBER(tdk73k222al_device::internal_txclk)
{
	m_txclk_timer->adjust(attotime::from_hz(2 * SAMPLE_RATE / bit_samples()));
	if (synchronous() < 2)
		txclk(m_txclk ^ 1);
}

int tdk73k222al_device::transmit_bit()
{
	switch (m_cr1 & CR1_PATTERN)
	{
	case CR1_PATTERN_ALTERNATE:
		m_pattern ^= 1;
		return m_pattern;
	case CR1_PATTERN_MARK:
		return 1;
	case CR1_PATTERN_SPACE:
		return 0;
	}

	if (!m_tx_bits.empty() && (remote_loopback() || synchronous()))
	{
		const int bit = m_tx_bits.front();
		m_tx_bits.pop_front();
		m_tx_bit = bit;
		return bit;
	}
	if (remote_loopback() || synchronous())
		return m_tx_bit;
	if (m_tx_bits.empty())
	{
		// a break lasts at least 2N + 3 bits, or until TXD ends it
		m_tx_break = m_tx_break && !m_txd;
		return m_tx_break ? 0 : 1;
	}

	const int data = m_tx_bits.front();
	m_tx_bits.pop_front();
	return data;
}

void tdk73k222al_device::transmit_symbol()
{
	// quarter turns for 00, 01, 10, 11
	static constexpr uint8_t TURNS[4] = { 1, 0, 2, 3 };

	uint8_t data = 0;
	const uint32_t bits = (m_cr0 & CR0_MODULATION) ? 1 : 2;
	for (uint32_t i = 0; i < bits; i++)
	{
		int bit = transmit_bit();
		if (!(m_cr1 & CR1_BYPASS_SCRAMBLER))
		{
			if (m_scrambler_ones >= 64)
			{
				bit ^= 1;
				m_scrambler_ones = 0;
			}
			bit ^= BIT(m_scrambler, 13) ^ BIT(m_scrambler, 16);
			m_scrambler_ones = bit ? (m_scrambler_ones + 1) : 0;
		}
		m_scrambler = (m_scrambler << 1) | bit;
		data = (data << 1) | bit;
	}
	if (bits == 1)
		data *= 3;

	m_symbol_phase = (m_symbol_phase + TURNS[data]) & 3;
	std::copy_backward(std::begin(m_symbols), std::end(m_symbols) - 1, std::end(m_symbols));
	m_symbols[0] = transmitting_data() ? std::polar(1.0, m_symbol_phase * std::numbers::pi / 2.0) : std::complex<double>();
}

void tdk73k222al_device::transmit(sound_stream &stream)
{
	uint32_t frequency[2] = { 0, 0 };
	double level[2] = { LEVEL_TONE, LEVEL_TONE };
	const bool enabled = powered() && (m_cr0 & CR0_TX_ENABLE);

	if (m_tr & TR_DTMF)
	{
		// DTMF overrides all other transmit functions
		frequency[0] = DTMF_TONES[m_tr & TR_DTMF_CODE][0];
		frequency[1] = DTMF_TONES[m_tr & TR_DTMF_CODE][1];
		level[0] = LEVEL_DTMF_LOW;
		level[1] = LEVEL_DTMF_HIGH;
	}
	else if ((m_tr & TR_ANSWER_TONE) && !(m_cr0 & CR0_ORIGINATE))
	{
		frequency[0] = (m_tr & TR_CCITT) ? ANSWER_TONE_CCITT : ANSWER_TONE_BELL;
	}
	else if (!fsk() && (m_tr & TR_GUARD_TONE) && transmit_high())
	{
		frequency[0] = (m_tr & TR_CCITT) ? GUARD_TONE_550 : GUARD_TONE_1800;
		level[0] = (m_tr & TR_CCITT) ? LEVEL_GUARD_550 : LEVEL_GUARD_1800;
	}

	const double carrier = (transmit_high() ? CARRIER_HIGH : CARRIER_LOW) / SAMPLE_RATE;
	for (int i = 0; i < stream.samples(); i++)
	{
		double sample = 0.0;
		if (powered())
		{
			if (fsk() && transmitting_data())
			{
				int data = m_txd;
				if ((m_cr1 & CR1_PATTERN) == CR1_PATTERN_ALTERNATE)
					data = (m_symbol_sample / (SAMPLE_RATE / 300)) & 1;
				else if (m_cr1 & CR1_PATTERN)
					data = ((m_cr1 & CR1_PATTERN) == CR1_PATTERN_MARK) ? 1 : 0;
				frequency[0] = FSK_TONES[(m_cr0 & CR0_MODULATION) ? 1 : 0][m_cr0 & CR0_ORIGINATE][data];
			}

			for (int tone = 0; tone < 2; tone++)
			{
				if (frequency[tone])
				{
					sample += level[tone] * sin(m_phase[tone] * 2.0 * std::numbers::pi);
					m_phase[tone] += double(frequency[tone]) / SAMPLE_RATE;
					m_phase[tone] -= floor(m_phase[tone]);
				}
			}

			if (fsk())
			{
				m_symbol_sample = (m_symbol_sample + 1) % (2 * SAMPLE_RATE / 300);
			}
			else
			{
				sample_txd();
				if (!m_symbol_sample)
					transmit_symbol();

				std::complex<double> baseband = 0.0;
				for (uint32_t symbol = 0; symbol < std::size(m_symbols); symbol++)
				{
					const uint32_t position = symbol * SYMBOL_SAMPLES + m_symbol_sample;
					if (position <= PULSE_SAMPLES)
						baseband += std::complex<double>(m_symbols[symbol]) * m_pulse[position];
				}
				sample += LEVEL_DPSK * (baseband * std::polar(1.0, m_carrier_phase * 2.0 * std::numbers::pi)).real();
				m_carrier_phase += carrier;
				m_carrier_phase -= floor(m_carrier_phase);
				m_symbol_sample = (m_symbol_sample + 1) % SYMBOL_SAMPLES;
			}

			if (analog_loopback())
			{
				if (m_loop.full())
					m_loop.pop_front();
				m_loop.push_back(sample);
			}
		}
		stream.put(0, i, enabled ? sample : 0.0);
	}
}


//-------------------------------------------------
//  receiver
//-------------------------------------------------

void tdk73k222al_device::reset_receiver()
{
	std::fill(std::begin(m_history), std::end(m_history), phasor());
	m_history_pos = 0;
	m_rx_phase = 0.0;
	std::fill(std::begin(m_energy), std::end(m_energy), 0.0);
	m_energy_pos = 0;
	m_carrier_level = false;
	m_strobe = 0;
	m_timing = 0.0;
	m_middle = phasor();
	m_previous = phasor();
	m_descrambler = 0;
	m_mark_count = 0;
	m_rx_count = 0;
	m_rx_held = 0;
	m_rx_spaces = false;
	m_rx_break = false;
	m_rx_bits.clear();
	m_rx_samples = 0.0;
	m_rx_out = 1;
	std::fill(std::begin(m_rx_delay), std::end(m_rx_delay), 3);
	m_rx_delay_pos = 0;
	m_rx_half = 0.0;
	m_rx_clock = 1;
	m_symbol_length = SYMBOL_SAMPLES;
	m_long_loop = false;
	m_rx_data = 1;
	std::fill(std::begin(m_block), std::end(m_block), 0.0);
	m_block_pos = 0;
	for (auto &filter : m_filter)
		std::fill(std::begin(filter), std::end(filter), 0.0);
	m_filter_energy = 0.0;
	m_call_progress = false;
	m_answer_tone = false;
}

// call progress and answer tone
void tdk73k222al_device::receive_block()
{
	const double call_progress = m_filter_energy / BLOCK_SAMPLES;
	m_call_progress = call_progress >= (m_call_progress ? LEVEL_CALL_PROGRESS_OFF : LEVEL_CALL_PROGRESS_ON);
	m_filter_energy = 0.0;

	m_answer_tone = false;
	if ((m_cr0 & CR0_ORIGINATE) && !analog_loopback())
	{
		const double frequency = (m_tr & TR_CCITT) ? ANSWER_TONE_CCITT : ANSWER_TONE_BELL;
		std::complex<double> tone = 0.0;
		double energy = 0.0;
		for (uint32_t i = 0; i < BLOCK_SAMPLES; i++)
		{
			tone += m_block[i] * std::polar(1.0, -2.0 * std::numbers::pi * frequency * i / SAMPLE_RATE);
			energy += m_block[i] * m_block[i];
		}
		const double power = 2.0 * std::norm(tone) / (double(BLOCK_SAMPLES) * BLOCK_SAMPLES);
		m_answer_tone = (power >= LEVEL_ANSWER_TONE) && (power >= (ANSWER_TONE_PART * energy / BLOCK_SAMPLES));
	}
}

std::complex<double> tdk73k222al_device::receive_filter() const
{
	std::complex<double> value = 0.0;
	uint32_t position = m_history_pos;
	for (double coefficient : m_pulse)
	{
		value += coefficient * std::complex<double>(m_history[position]);
		position = (position + 1) % std::size(m_history);
	}
	return value;
}

void tdk73k222al_device::receive_dpsk(std::complex<double> value)
{
	// timing error from the sample between two symbols (Gardner)
	const std::complex<double> previous(m_previous);
	const double power = std::norm(value) + std::norm(previous);
	if (power > 0.0)
		m_timing += 3.0 * (std::conj(std::complex<double>(m_middle)) * (value - previous)).real() / power;

	// dibits for 0, 90, 180 and 270 degrees
	static constexpr uint8_t DIBITS[4] = { 1, 0, 2, 3 };
	const double turn = std::arg(value * std::conj(previous)) / (std::numbers::pi / 2.0);
	m_previous = value;
	const uint8_t data = DIBITS[uint32_t(int(lround(turn)) + 4) & 3];

	if (m_cr0 & CR0_MODULATION)
	{
		receive_bit(BIT(data, 1) & BIT(data, 0));
	}
	else
	{
		receive_bit(BIT(data, 1));
		receive_bit(BIT(data, 0));
	}
}

void tdk73k222al_device::receive_bit(int data)
{
	m_mark_count = data ? std::min(m_mark_count + 1, UNSCRAMBLED_MARKS) : 0;

	const int descrambled = data ^ BIT(m_descrambler, 13) ^ BIT(m_descrambler, 16);
	m_descrambler = (m_descrambler << 1) | data;

	if (remote_loopback())
		queue_bit(descrambled);

	if (!(m_dr & DR_CARRIER))
	{
		m_rx_count = 0;
		m_rx_held = 0;
		m_rx_break = false;
	}
	else
	{
		convert_bit(descrambled);
	}
}

// synchronous to asynchronous converter: puts deleted stop bits back
void tdk73k222al_device::convert_bit(int data)
{
	const uint32_t bits = character_bits();
	if (!bits)
	{
		output_bit(data, false);
		return;
	}

	if (m_rx_break)
	{
		// lasts until a mark
		output_bit(data, data);
		m_rx_break = !data;
		return;
	}

	if (m_rx_held)
	{
		// after a character of only spaces without a stop bit: another character, or a break
		if (!data && (m_rx_held < (bits - 1)))
		{
			m_rx_held++;
			return;
		}
		if (!data)
		{
			m_rx_break = true;
			while (m_rx_held)
			{
				output_bit(0, false);
				m_rx_held--;
			}
			output_bit(0, false);
			return;
		}
		output_bit(1, true);
		m_rx_count = m_rx_held;
		while (m_rx_held)
		{
			output_bit(0, false);
			m_rx_held--;
		}
		m_rx_spaces = true;
	}

	if (m_rx_count == (bits - 1))
	{
		m_rx_count = 0;
		if (data)
		{
			output_bit(1, true);
			return;
		}
		if (m_rx_spaces)
		{
			m_rx_held = 1;
			return;
		}
		output_bit(1, true);
	}

	if (!m_rx_count && data)
	{
		if (m_rx_bits.empty())
			output_bit(1, false);
		return;
	}

	m_rx_spaces = !data && (!m_rx_count || m_rx_spaces);
	output_bit(data, false);
	m_rx_count++;
}

void tdk73k222al_device::output_bit(int data, bool stop)
{
	// 1219 bit/s and in overspeed mode a shorter stop bit make up for those put back
	double length = bit_samples();
	if (synchronous())
	{
		// in step with the received symbols
		length *= double(m_symbol_length) / SYMBOL_SAMPLES;
	}
	else if (m_rx_bits.count > 2)
	{
		length *= 63.0 / 64.0;
		if (stop && overspeed())
			length *= 7.0 / 8.0;
	}
	if (!m_rx_bits.full())
		m_rx_bits.push_back(out_bit{ uint8_t(data), length });
}

void tdk73k222al_device::receive(sound_stream &stream)
{
	if (!powered())
		return;

	const bool mark_high = !(m_cr0 & CR0_MODULATION); // Bell 103, V.21 has the mark lower
	double frequency = receive_high() ? CARRIER_HIGH : CARRIER_LOW;
	if (fsk())
	{
		const auto &tones = FSK_TONES[(m_cr0 & CR0_MODULATION) ? 1 : 0][receive_high() ? 0 : 1];
		frequency = (tones[0] + tones[1]) / 2.0;
	}

	// call progress band pass
	const double w = 2.0 * std::numbers::pi * CALL_PROGRESS_CENTER / SAMPLE_RATE;
	const double alpha = sin(w) / (2.0 * CALL_PROGRESS_Q);
	const double b = alpha / (1.0 + alpha);
	const double a1 = -2.0 * cos(w) / (1.0 + alpha);
	const double a2 = (1.0 - alpha) / (1.0 + alpha);

	for (int i = 0; i < stream.samples(); i++)
	{
		double sample = stream.get(0, i);
		if (analog_loopback())
		{
			sample = 0.0;
			if (!m_loop.empty())
			{
				sample = m_loop.front();
				m_loop.pop_front();
			}
		}

		double filtered = sample;
		for (auto &z : m_filter)
		{
			const double out = b * filtered + z[0];
			z[0] = z[1] - a1 * out;
			z[1] = -b * filtered - a2 * out;
			filtered = out;
		}
		m_filter_energy += filtered * filtered;
		m_block[m_block_pos] = sample;
		m_block_pos = (m_block_pos + 1) % BLOCK_SAMPLES;
		if (!m_block_pos)
			receive_block();

		m_history[m_history_pos] = sample * std::polar(1.0, -2.0 * std::numbers::pi * m_rx_phase);
		m_history_pos = (m_history_pos + 1) % std::size(m_history);
		m_rx_phase += frequency / SAMPLE_RATE;
		m_rx_phase -= floor(m_rx_phase);

		m_strobe++;
		const bool middle = m_strobe == (SYMBOL_SAMPLES / 2);
		const bool end = m_strobe >= SYMBOL_SAMPLES;
		const bool sampling = fsk() ? !(m_strobe % 8) : (middle || end);
		if (sampling)
		{
			const std::complex<double> value = receive_filter();

			// a signal of 0 dBm0, mean square 0.5, gives 8
			m_energy[m_energy_pos] = std::norm(value) / 16.0;
			m_energy_pos = (m_energy_pos + 1) % std::size(m_energy);
			double energy = 0.0;
			for (double e : m_energy)
				energy += e / std::size(m_energy);
			m_carrier_level = energy >= (m_carrier_level ? LEVEL_CARRIER_OFF : LEVEL_CARRIER_ON);
			m_long_loop = energy < LEVEL_LONG_LOOP;

			if (fsk())
			{
				const bool high = std::arg(value * std::conj(std::complex<double>(m_previous))) > 0.0;
				m_previous = value;
				m_rx_data = (high == mark_high) ? 1 : 0;
			}
			else if (middle)
			{
				m_middle = value;
			}
			else
			{
				receive_dpsk(value);
			}
		}
		if (end)
		{
			m_strobe = 0;
			m_symbol_length = SYMBOL_SAMPLES;
			if (!fsk() && (fabs(m_timing) >= 1.0))
			{
				// sampled too late with a positive error
				m_strobe = (m_timing > 0.0) ? 1 : -1;
				m_symbol_length -= m_strobe;
				m_timing -= m_strobe;
			}
		}

		if (!fsk())
		{
			if (m_rx_samples >= 1.0)
				m_rx_samples -= 1.0;
			if (m_rx_samples < 1.0)
			{
				if (!m_rx_bits.empty())
				{
					// the fraction left over keeps the rate exact
					m_rx_out = m_rx_bits.front().data;
					m_rx_samples += m_rx_bits.front().samples;
					m_rx_half = m_rx_bits.front().samples / 2.0;
					m_rx_bits.pop_front();
				}
				else
				{
					m_rx_samples = 0.0;
				}
			}
			// RXCLK falls when a bit starts
			const uint8_t out = m_rx_out | ((m_rx_samples <= m_rx_half) ? 2 : 0);
			m_rx_data = BIT(m_rx_delay[m_rx_delay_pos], 0);
			m_rx_clock = BIT(m_rx_delay[m_rx_delay_pos], 1);
			m_rx_delay[m_rx_delay_pos] = out;
			m_rx_delay_pos = (m_rx_delay_pos + 1) % DELAY_SAMPLES;
		}
	}
}


//-------------------------------------------------
//  pins
//-------------------------------------------------

void tdk73k222al_device::reset_w(int state)
{
	if (state && !m_reset)
		clear_registers();
	m_reset = state;
}

void tdk73k222al_device::exclk_w(int state)
{
	// the falling edge shifts the serial command interface, LSB first
	if (m_exclk && !state)
		m_shift = (m_shift >> 1) | ((m_rd && m_data) ? 0x80 : 0x00);

	m_exclk = state;
	if (synchronous() == 2)
		txclk(state);
}

void tdk73k222al_device::rd_w(int state)
{
	if (m_rd && !state)
		m_shift = read(m_address);
	m_rd = state;
}

void tdk73k222al_device::wr_w(int state)
{
	if (!m_wr && state)
		write(m_address, m_shift);
	m_wr = state;
}

void tdk73k222al_device::txd_w(int state)
{
	if (state == m_txd)
		return;

	m_tx_stream->update();
	m_txd = state;
	update_rxd();
}


//-------------------------------------------------
//  registers
//-------------------------------------------------

uint8_t tdk73k222al_device::read(offs_t offset)
{
	switch (offset & 7)
	{
	case REG_CR0:
		return m_cr0;

	case REG_CR1:
		return m_cr1;

	case REG_DR:
		{
			const uint8_t data = m_dr;
			if (!machine().side_effects_disabled())
			{
				m_int_pending = false;
				update_int();
			}
			return data;
		}

	case REG_TR:
		return m_tr;

	case REG_ID:
		return ID_73K222AL;
	}

	if (!machine().side_effects_disabled())
		logerror("%s: read from undefined register %d\n", machine().describe_context(), offset & 7);
	return 0xff;
}

void tdk73k222al_device::write(offs_t offset, uint8_t data)
{
	update_streams();

	if (m_reset)
		return;

	switch (offset & 7)
	{
	case REG_CR0:
		LOG("%s: CR0 %02x\n", machine().describe_context(), data);
		m_cr0 = data;
		break;

	case REG_CR1:
		LOG("%s: CR1 %02x\n", machine().describe_context(), data);
		if (data & CR1_RESET)
		{
			clear_registers();
			return;
		}
		m_cr1 = data;
		break;

	case REG_TR:
		LOG("%s: TR %02x\n", machine().describe_context(), data);
		m_tr = data;
		break;

	default:
		logerror("%s: write %02x to register %d\n", machine().describe_context(), data, offset & 7);
		return;
	}

	update_detect();
	update_rxd();
	update_rxclk();
	update_int();
	update_clk();
}


//-------------------------------------------------
//  TXA output and RXA input
//-------------------------------------------------

void tdk73k222al_device::sound_stream_update(sound_stream &stream)
{
	if (&stream == m_tx_stream)
		transmit(stream);
	else
		receive(stream);
}
