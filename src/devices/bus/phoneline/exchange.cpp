// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Telephone exchange with a V.22 answering modem

    Not an emulation of any exchange. Tones are Brazil's from ITU-T E.180
    supplement 2: 425 Hz, continuous for dial tone, 0.25 s on and off for
    busy. Digits are taken from loop pulses and from DTMF. Any number calls
    the RS-232 slot: with a card in it (a null modem for example) the call
    is answered by a V.22 modem and the data goes to the card at 1200
    bit/s. Without one the caller gets busy tone.

    The handshake follows ITU-T V.25 and V.22: 2100 Hz for 3.3 s, 75 ms of
    silence, unscrambled marks, scrambled marks 270 ms after the caller's
    carrier arrives, then data after 765 ms. The modem is a 73K222AL.

    "Call the telephone" rings it, and hangs up when used again. The caller
    talks and listens on a handset of its own. Voice goes through A-law as in
    a digital exchange (G.711), tones are -10 dBm0 (E.180). The ringing
    current is on for 1 s and off for 4 s (Anatel Ato 14694/2017, 3.8.3).

    A call is charged by reversing the line when it is answered, or by 12 kHz
    pulses of 150 ms when it is answered and then every 2 minutes (Anatel Ato
    936/2018, 7.4.10.2 and 8.5.1.3; the rate is the one of its test).

    TODO:
    - loop current lost when the far end hangs up

***************************************************************************/

#include "emu.h"
#include "exchange.h"

#include "g711.h"

#include "bus/rs232/rs232.h"
#include "machine/73k222al.h"
#include "sound/phone_handset.h"

#include "speaker.h"

#include <algorithm>
#include <cmath>
#include <numbers>

//#define VERBOSE (LOG_GENERAL)
#include "logmacro.h"


namespace {

constexpr uint32_t TONE_CALL_PROGRESS = 425;
constexpr double TONE_LEVEL = 0.316; // -10 dBm0

constexpr uint32_t BUSY_MS = 250;
constexpr uint32_t RING_ON_MS = 1'000;
constexpr uint32_t RING_OFF_MS = 4'000;
constexpr uint32_t PICKUP_SILENCE_MS = 2'000;    // V.25: 1.8 to 2.5 s
constexpr uint32_t ANSWER_TONE_MS = 3'300;       // V.25: 2.6 to 4.0 s
constexpr uint32_t SILENCE_MS = 75;              // V.25
constexpr uint32_t TRAINING_MS = 270;            // V.22: scrambled ones from the caller
constexpr uint32_t TRAINED_MS = 765;             // V.22

constexpr uint32_t LISTEN_MS = 10;

constexpr uint32_t CHARGE_FREQUENCY = 12'000;
constexpr uint32_t CHARGE_PULSE_MS = 150;
constexpr uint32_t CHARGE_PAUSE_MS = 120'000 - CHARGE_PULSE_MS;

// 73K222AL registers and their values for the call
enum : offs_t
{
	MODEM_CR0 = 0,
	MODEM_CR1 = 1,
	MODEM_DR = 2,
	MODEM_TR = 3
};

constexpr uint8_t CR0_OFF = 0x00;
constexpr uint8_t CR0_RECEIVE = 0x18;            // answer, DPSK, 10 bits per character
constexpr uint8_t CR0_TRANSMIT = 0x1a;
constexpr uint8_t CR1_DATA = 0x00;
constexpr uint8_t CR1_UNSCRAMBLED_MARK = 0x90;
constexpr uint8_t CR1_SCRAMBLED_MARK = 0x80;
constexpr uint8_t DR_CARRIER = 0x08;
constexpr uint8_t TR_DATA = 0x00;
constexpr uint8_t TR_ANSWER_TONE = 0x21;         // 2100 Hz

// DTMF, with the weakest tone taken: -29 dBm0, and the part of the energy in the two tones
constexpr double DTMF_LOW[4] = { 697.0, 770.0, 852.0, 941.0 };
constexpr double DTMF_HIGH[4] = { 1209.0, 1336.0, 1477.0, 1633.0 };
constexpr char DTMF_KEYS[] = "123A456B789C*0#D";
constexpr double DTMF_LEVEL = 0.035;
constexpr double DTMF_PART = 0.8;
constexpr uint32_t DTMF_COUNT = 3;

// not from a standard
constexpr uint32_t INTERDIGIT_MS = 4'000;
constexpr uint32_t HANGUP_MS = 300;
constexpr uint32_t PULSE_END_MS = 200;

DEVICE_INPUT_DEFAULTS_START( null_modem_defaults )
	DEVICE_INPUT_DEFAULTS( "RS232_RXBAUD", 0xff, RS232_BAUD_1200 )
	DEVICE_INPUT_DEFAULTS( "RS232_TXBAUD", 0xff, RS232_BAUD_1200 )
	DEVICE_INPUT_DEFAULTS( "RS232_DATABITS", 0xff, RS232_DATABITS_8 )
	DEVICE_INPUT_DEFAULTS( "RS232_PARITY", 0xff, RS232_PARITY_NONE )
	DEVICE_INPUT_DEFAULTS( "RS232_STOPBITS", 0xff, RS232_STOPBITS_1 )
DEVICE_INPUT_DEFAULTS_END

class phoneline_exchange_device : public device_t, public device_sound_interface, public device_phoneline_interface
{
public:
	phoneline_exchange_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	DECLARE_INPUT_CHANGED_MEMBER(call_changed);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_phoneline_interface implementation
	virtual void line_loop(int state) override;

private:
	static constexpr uint32_t DTMF_SAMPLES = 160; // 20 ms

	enum call_state : uint8_t
	{
		IDLE,
		DIAL_TONE,
		DIALING,
		RINGBACK,
		PICKED_UP,
		ANSWER_TONE,
		SILENCE,
		TRAINING,
		TRAINED,
		CONNECTED,
		BUSY,
		RINGING,
		TALKING
	};

	void rs232_rxd_w(int state);

	void enter_state(call_state next);
	void set_state(call_state next);
	void tone(uint32_t frequency);
	void digit(char code);
	char detect_dtmf() const;

	TIMER_CALLBACK_MEMBER(step);
	TIMER_CALLBACK_MEMBER(charge_step);
	TIMER_CALLBACK_MEMBER(loop_timeout);
	TIMER_CALLBACK_MEMBER(listen);

	required_device<rs232_port_device> m_rs232;
	required_device<tdk73k222al_device> m_modem;
	required_ioport m_charge_config;

	sound_stream *m_stream;
	emu_timer *m_step_timer;
	emu_timer *m_loop_timer;
	emu_timer *m_charge_timer;
	emu_timer *m_listen_timer;

	uint8_t m_state; // call_state
	bool m_loop;
	uint8_t m_pulses;
	uint8_t m_on;
	uint8_t m_charge;
	uint32_t m_frequency;
	double m_phase;
	double m_dtmf[DTMF_SAMPLES];
	uint32_t m_dtmf_pos;
	uint8_t m_key;
	uint32_t m_key_count;
	uint32_t m_carrier_count;
};

INPUT_PORTS_START( exchange )
	PORT_START("CALL")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_R) PORT_NAME("Call the telephone")
			PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(phoneline_exchange_device::call_changed), 0)

	PORT_START("CHARGE")
	PORT_CONFNAME(0x01, 0x00, "Charging")
	PORT_CONFSETTING(   0x00, "Line reversal")
	PORT_CONFSETTING(   0x01, "12 kHz pulses")
INPUT_PORTS_END


phoneline_exchange_device::phoneline_exchange_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, PHONELINE_EXCHANGE, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	device_phoneline_interface(mconfig, *this),
	m_rs232(*this, "rs232"),
	m_modem(*this, "modem"),
	m_charge_config(*this, "CHARGE"),
	m_state(IDLE),
	m_loop(false),
	m_pulses(0),
	m_on(0),
	m_charge(0),
	m_frequency(0),
	m_phase(0.0),
	m_dtmf{},
	m_dtmf_pos(0),
	m_key(0),
	m_key_count(0),
	m_carrier_count(0)
{
}

ioport_constructor phoneline_exchange_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(exchange);
}

void phoneline_exchange_device::device_add_mconfig(machine_config &config)
{
	MICROPHONE(config, "mic").front_center().add_route(0, "send", 1.0);
	PHONE_SEND(config, "send").add_route(0, DEVICE_SELF, 1.0, 1);
	SPEAKER(config, "earpiece").front_center();
	PHONE_RECEIVE(config, "receive").add_route(0, "earpiece", 1.0);
	add_route(1, "receive", 1.0);
	route_audio();

	TDK73K222AL(config, m_modem, 11.0592_MHz_XTAL);
	m_modem->rxd_callback().set([this] (int state) { if (m_state == CONNECTED) m_rs232->write_txd(state); });
	m_modem->add_route(0, DEVICE_SELF, 1.0, 2);
	add_route(2, "modem", 1.0);

	RS232_PORT(config, m_rs232, default_rs232_devices, nullptr);
	m_rs232->set_option_device_input_defaults("null_modem", DEVICE_INPUT_DEFAULTS_NAME(null_modem_defaults));
	m_rs232->rxd_handler().set(FUNC(phoneline_exchange_device::rs232_rxd_w));
}

void phoneline_exchange_device::device_start()
{
	m_stream = stream_alloc(3, 3, g711::SAMPLE_RATE);
	m_step_timer = timer_alloc(FUNC(phoneline_exchange_device::step), this);
	m_charge_timer = timer_alloc(FUNC(phoneline_exchange_device::charge_step), this);
	m_listen_timer = timer_alloc(FUNC(phoneline_exchange_device::listen), this);
	m_loop_timer = timer_alloc(FUNC(phoneline_exchange_device::loop_timeout), this);

	save_item(NAME(m_state));
	save_item(NAME(m_loop));
	save_item(NAME(m_pulses));
	save_item(NAME(m_on));
	save_item(NAME(m_charge));
	save_item(NAME(m_frequency));
	save_item(NAME(m_phase));
	save_item(NAME(m_dtmf));
	save_item(NAME(m_dtmf_pos));
	save_item(NAME(m_key));
	save_item(NAME(m_key_count));
	save_item(NAME(m_carrier_count));
}

void phoneline_exchange_device::device_reset()
{
	// the modem resets itself after this
	enter_state(IDLE);
}


//-------------------------------------------------
//  audio
//-------------------------------------------------

void phoneline_exchange_device::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < stream.samples(); i++)
	{
		const double telephone = g711::alaw_decode(g711::alaw_encode(stream.get(0, i)));
		m_dtmf[m_dtmf_pos] = telephone;
		m_dtmf_pos = (m_dtmf_pos + 1) % DTMF_SAMPLES;

		double sample = 0.0;
		if (m_frequency)
		{
			sample = TONE_LEVEL * sin(m_phase * 2.0 * std::numbers::pi);
			m_phase += double(m_frequency) / stream.sample_rate();
			m_phase -= floor(m_phase);
		}
		else if (m_state == TALKING)
		{
			sample = stream.get(1, i);
		}
		else if ((m_state >= PICKED_UP) && (m_state <= CONNECTED))
		{
			sample = stream.get(2, i);
		}
		stream.put(0, i, g711::alaw_decode(g711::alaw_encode(sample)));
		stream.put(1, i, (m_state == TALKING) ? telephone : 0.0);
		stream.put(2, i, ((m_state >= PICKED_UP) && (m_state <= CONNECTED)) ? telephone : 0.0);
	}
}


//-------------------------------------------------
//  states
//-------------------------------------------------

void phoneline_exchange_device::tone(uint32_t frequency)
{
	m_stream->update();
	m_frequency = frequency;
}

void phoneline_exchange_device::enter_state(call_state next)
{
	m_stream->update();
	LOG("state %d\n", next);
	m_state = next;
	m_on = 1;
	m_step_timer->adjust(attotime::never);

	// charging starts when the called party answers
	const bool answered = (next >= PICKED_UP) && (next <= CONNECTED);
	const bool pulses = BIT(m_charge_config->read(), 0);
	m_line->polarity(answered && !pulses);
	if (!answered)
	{
		m_charge_timer->adjust(attotime::never);
		m_charge = 0;
		m_line->charge(0);
	}
	else if (pulses && m_charge_timer->expire().is_never())
	{
		m_charge_timer->adjust(attotime::zero);
	}
	m_line->ring(next == RINGING);

	m_rs232->write_rts(next != CONNECTED);
	m_rs232->write_dtr(next != CONNECTED);
	if (next != CONNECTED)
		m_rs232->write_txd(1);

	// what to listen for
	if ((next == DIAL_TONE) || (next == DIALING) || (next == TRAINING))
		m_listen_timer->adjust(attotime::from_msec(LISTEN_MS), 0, attotime::from_msec(LISTEN_MS));
	else
		m_listen_timer->adjust(attotime::never);
	m_carrier_count = 0;

	switch (next)
	{
	case IDLE:
		m_pulses = 0;
		m_key = 0;
		m_key_count = 0;
		tone(0);
		break;
	case DIAL_TONE:
		tone(TONE_CALL_PROGRESS);
		break;
	case DIALING:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(INTERDIGIT_MS));
		break;
	case RINGBACK:
		tone(TONE_CALL_PROGRESS);
		m_step_timer->adjust(attotime::from_msec(RING_ON_MS));
		break;
	case PICKED_UP:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(PICKUP_SILENCE_MS));
		break;
	case ANSWER_TONE:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(ANSWER_TONE_MS));
		break;
	case SILENCE:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(SILENCE_MS));
		break;
	case RINGING:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(RING_ON_MS));
		break;
	case TRAINED:
		tone(0);
		m_step_timer->adjust(attotime::from_msec(TRAINED_MS));
		break;
	case TRAINING:
	case CONNECTED:
	case TALKING:
		tone(0);
		break;
	case BUSY:
		tone(TONE_CALL_PROGRESS);
		m_step_timer->adjust(attotime::from_msec(BUSY_MS));
		break;
	}
}

void phoneline_exchange_device::set_state(call_state next)
{
	enter_state(next);

	// the called modem
	uint8_t cr0 = CR0_OFF;
	uint8_t cr1 = CR1_DATA;
	switch (next)
	{
	case ANSWER_TONE:
		cr0 = CR0_TRANSMIT;
		break;
	case SILENCE:
		cr0 = CR0_RECEIVE;
		break;
	case TRAINING:
		cr0 = CR0_TRANSMIT;
		cr1 = CR1_UNSCRAMBLED_MARK;
		break;
	case TRAINED:
		cr0 = CR0_TRANSMIT;
		cr1 = CR1_SCRAMBLED_MARK;
		break;
	case CONNECTED:
		cr0 = CR0_TRANSMIT;
		break;
	default:
		break;
	}
	m_modem->write(MODEM_TR, (next == ANSWER_TONE) ? TR_ANSWER_TONE : TR_DATA);
	m_modem->write(MODEM_CR1, cr1);
	m_modem->write(MODEM_CR0, cr0);
}

TIMER_CALLBACK_MEMBER(phoneline_exchange_device::step)
{
	switch (m_state)
	{
	case DIALING:
		set_state(m_rs232->get_card_device() ? RINGBACK : BUSY);
		break;
	case RINGBACK:
		set_state(PICKED_UP);
		break;
	case PICKED_UP:
		set_state(ANSWER_TONE);
		break;
	case ANSWER_TONE:
		set_state(SILENCE);
		break;
	case SILENCE:
		set_state(TRAINING);
		break;
	case TRAINED:
		set_state(CONNECTED);
		break;
	case RINGING:
		m_on ^= 1;
		m_line->ring(m_on);
		m_step_timer->adjust(attotime::from_msec(m_on ? RING_ON_MS : RING_OFF_MS));
		break;
	case BUSY:
		m_on ^= 1;
		tone(m_on ? TONE_CALL_PROGRESS : 0);
		m_step_timer->adjust(attotime::from_msec(BUSY_MS));
		break;
	default:
		break;
	}
}


TIMER_CALLBACK_MEMBER(phoneline_exchange_device::charge_step)
{
	m_charge ^= 1;
	m_line->charge(m_charge ? CHARGE_FREQUENCY : 0);
	m_charge_timer->adjust(attotime::from_msec(m_charge ? CHARGE_PULSE_MS : CHARGE_PAUSE_MS));
}


//-------------------------------------------------
//  dialing
//-------------------------------------------------

void phoneline_exchange_device::digit(char code)
{
	if ((m_state == DIAL_TONE) || (m_state == DIALING))
	{
		LOG("digit %c\n", code);
		set_state(DIALING);
	}
}

void phoneline_exchange_device::line_loop(int state)
{
	m_loop = state != 0;
	if (state && (m_state == RINGING))
	{
		m_loop_timer->adjust(attotime::never);
		set_state(TALKING);
	}
	else if (state && (m_state == IDLE))
	{
		m_loop_timer->adjust(attotime::never);
		set_state(DIAL_TONE);
	}
	else
	{
		// a short break is a dial pulse
		if (state)
			m_pulses++;
		m_loop_timer->adjust(attotime::from_msec(state ? PULSE_END_MS : HANGUP_MS));
	}
}

TIMER_CALLBACK_MEMBER(phoneline_exchange_device::loop_timeout)
{
	if (!m_loop)
	{
		set_state(IDLE);
	}
	else if (m_pulses)
	{
		const uint8_t pulses = m_pulses;
		m_pulses = 0;
		if (pulses <= 10)
			digit('0' + (pulses % 10));
	}
}

char phoneline_exchange_device::detect_dtmf() const
{
	const auto level =
			[this] (double frequency)
			{
				double re = 0.0;
				double im = 0.0;
				for (uint32_t i = 0; i < DTMF_SAMPLES; i++)
				{
					const double angle = 2.0 * std::numbers::pi * frequency * i / g711::SAMPLE_RATE;
					re += m_dtmf[(m_dtmf_pos + i) % DTMF_SAMPLES] * cos(angle);
					im += m_dtmf[(m_dtmf_pos + i) % DTMF_SAMPLES] * sin(angle);
				}
				return 2.0 * sqrt(re * re + im * im) / DTMF_SAMPLES;
			};

	uint32_t key[2] = { 0, 0 };
	double best[2] = { 0.0, 0.0 };
	for (uint32_t i = 0; i < 4; i++)
	{
		const double found[2] = { level(DTMF_LOW[i]), level(DTMF_HIGH[i]) };
		for (uint32_t group = 0; group < 2; group++)
		{
			if (found[group] > best[group])
			{
				best[group] = found[group];
				key[group] = i;
			}
		}
	}

	double energy = 0.0;
	for (double sample : m_dtmf)
		energy += sample * sample;
	const double tones = (best[0] * best[0] + best[1] * best[1]) / 2.0;
	if ((std::min(best[0], best[1]) < DTMF_LEVEL) || (tones < (DTMF_PART * energy / DTMF_SAMPLES)))
		return 0;
	return DTMF_KEYS[key[0] * 4 + key[1]];
}

TIMER_CALLBACK_MEMBER(phoneline_exchange_device::listen)
{
	if (m_state == TRAINING)
	{
		m_carrier_count = (m_modem->read(MODEM_DR) & DR_CARRIER) ? (m_carrier_count + 1) : 0;
		if (m_carrier_count >= (TRAINING_MS / LISTEN_MS))
			set_state(TRAINED);
		return;
	}

	m_stream->update();
	const char key = detect_dtmf();
	m_key_count = (key == m_key) ? (m_key_count + 1) : 0;
	m_key = key;
	if (key && (m_key_count == DTMF_COUNT))
		digit(key);
}


//-------------------------------------------------
//  calls to the telephone
//-------------------------------------------------

INPUT_CHANGED_MEMBER(phoneline_exchange_device::call_changed)
{
	if (!newval)
		return;

	switch (m_state)
	{
	case IDLE:
		set_state(RINGING);
		break;
	case RINGING:
		set_state(IDLE);
		break;
	case TALKING:
		set_state(BUSY);
		break;
	default:
		break;
	}
}


//-------------------------------------------------
//  data
//-------------------------------------------------

void phoneline_exchange_device::rs232_rxd_w(int state)
{
	m_modem->txd_w((m_state == CONNECTED) ? state : 1);
}

} // anonymous namespace


DEFINE_DEVICE_TYPE_PRIVATE(PHONELINE_EXCHANGE, device_phoneline_interface, phoneline_exchange_device, "phoneline_exchange", "Telephone exchange")
