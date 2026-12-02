// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Telephone line on a V5.1 interface

    The access network side of ETS 300 324-1 (February 1994), with one PSTN
    port. The bitbanger image is the local exchange's side of the 2048 kbit/s
    link, for example a socket to a program that connects the calls. All
    tones and the switching are up to that.

    The link is a stream of 32 octet frames (G.704, with CRC-4). Bit 1 of a
    time slot, the first one sent, is the most significant bit. Time slot 1
    has the port's audio in A-law and time slot 16 has C-channel 1. On that
    are LAPV5 and the control and PSTN protocols. The line is clocked by this
    end.

    Provisioned: variant 0, interface ID 1, the port has L3 address 0. What
    the standard leaves to national mappings is chosen here: cadenced ringing
    is 1 s on and 4 s off, a meter pulse is 150 ms of 12 kHz, digits are
    counted here, an open loop of 300 ms is on hook, the seizure carries no
    signal, originating calls have priority.

    TODO:
    - ISDN ports, re-provisioning, HDB3 and AIS
    - Other pulsed and steady signals, digits to the subscriber, protocol
      parameters, suppression of pulses
    - The link starts again after a state is loaded

***************************************************************************/

#include "emu.h"
#include "v51.h"

#include "g711.h"

#include <algorithm>

//#define VERBOSE (LOG_GENERAL)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(PHONELINE_V51, phoneline_v51_device, "phoneline_v51", "Telephone line on a V5.1 interface")


namespace {

// provisioning
constexpr uint8_t VARIANT = 0;
constexpr uint32_t INTERFACE_ID = 1;
constexpr uint16_t PORT_ADDRESS = 0;
constexpr unsigned BEARER_SLOT = 1;
constexpr unsigned C_CHANNEL_SLOT = 16;

// G.704 time slot 0
constexpr uint8_t TS0_SI = 0x80;
constexpr uint8_t TS0_FRAME_ALIGNMENT = 0x1b;
constexpr uint8_t TS0_MASK = 0x7f;
constexpr uint8_t TS0_NOT_FRAME_ALIGNMENT = 0x5f; // bit 2 set, spare bits 4 to 8 set
constexpr uint8_t TS0_BIT2 = 0x40;
constexpr uint8_t TS0_ALARM = 0x20;
constexpr unsigned ALIGNMENT_ERRORS = 3;          // G.706, consecutive
constexpr uint8_t CRC_ALIGNMENT = 0x0b;           // 001011, bit 1 of frames 1, 3 to 11
constexpr uint8_t IDLE = 0x54;

// LAPV5-EF and LAPV5-DL
constexpr uint16_t ADDRESS_PSTN = 8176;
constexpr uint16_t ADDRESS_CONTROL = 8177;
constexpr unsigned MAX_FRAME = 537;
constexpr uint16_t FCS_INITIAL = 0xffff;
constexpr uint16_t FCS_GOOD = 0xf0b8;
constexpr uint8_t FLAG = 0x7e;
constexpr uint8_t CONTROL_SABME = 0x6f;
constexpr uint8_t CONTROL_DM = 0x0f;
constexpr uint8_t CONTROL_UA = 0x63;
constexpr uint8_t CONTROL_RR = 0x01;
constexpr uint8_t CONTROL_RNR = 0x05;
constexpr uint8_t CONTROL_REJ = 0x09;
constexpr uint8_t CONTROL_PF = 0x10;
constexpr unsigned N200 = 3;
constexpr unsigned WINDOW = 7;

// layer 3
constexpr uint8_t PROTOCOL = 0x48;
enum : uint8_t
{
	ESTABLISH = 0x00,
	ESTABLISH_ACK = 0x01,
	SIGNAL = 0x02,
	SIGNAL_ACK = 0x03,
	DISCONNECT = 0x08,
	DISCONNECT_COMPLETE = 0x09,
	STATUS_ENQUIRY = 0x0c,
	STATUS = 0x0d,
	PROTOCOL_PARAMETER = 0x0e,
	PORT_CONTROL = 0x10,
	PORT_CONTROL_ACK = 0x11,
	COMMON_CONTROL = 0x12,
	COMMON_CONTROL_ACK = 0x13
};
enum : uint8_t
{
	IE_SEQUENCE_NUMBER = 0x00,
	IE_CADENCED_RINGING = 0x01,
	IE_PULSED_SIGNAL = 0x02,
	IE_STEADY_SIGNAL = 0x03,
	IE_DIGIT_SIGNAL = 0x04,
	IE_CAUSE = 0x13,
	IE_CONTROL_FUNCTION_ELEMENT = 0x20,
	IE_CONTROL_FUNCTION_ID = 0x21,
	IE_VARIANT = 0x22,
	IE_INTERFACE_ID = 0x23,
	IE_STATE = 0x90,
	IE_PULSE_NOTIFICATION = 0xc0,
	IE_REJECTION_CAUSE = 0xf0
};
constexpr uint8_t EXT = 0x80;
enum : uint8_t
{
	SIGNAL_NORMAL_POLARITY = 0x00,
	SIGNAL_REVERSED_POLARITY = 0x01,
	SIGNAL_OFF_HOOK = 0x04,
	SIGNAL_ON_HOOK = 0x05,
	SIGNAL_STOP_RINGING = 0x0e,
	PULSE_METER = 0x78
};
enum : uint8_t
{
	CAUSE_RESPONSE = 0x00,
	CAUSE_PROTOCOL_DISCRIMINATOR = 0x01,
	CAUSE_L3_ADDRESS = 0x03,
	CAUSE_MESSAGE_TYPE = 0x04,
	CAUSE_PATH_STATE = 0x0b
};
enum : uint8_t
{
	FE_UNBLOCK = 0x11,
	FE_BLOCK = 0x13
};
enum : uint8_t
{
	ID_VERIFY = 0x00,
	ID_NOT_READY = 0x02,
	ID_SWITCH_OVER = 0x03,
	ID_CANNOT_REPROVISION = 0x05,
	ID_REQUEST = 0x06,
	ID_VARIANT_AND_ID = 0x07,
	ID_RESTART_REQUEST = 0x10,
	ID_RESTART_COMPLETE = 0x11
};
constexpr uint16_t ADDRESS_COMMON = 8177;

constexpr int CONTROL_PORT = 0;
constexpr int CONTROL_COMMON = 1;

// acknowledge request indicator of a pulsed signal
constexpr unsigned PULSE_ACK_EACH = 1;
constexpr unsigned PULSE_ACK_ALL = 2;
constexpr unsigned PULSE_ACK_START = 3;

// national mapping, see above
constexpr int RING_ON_MS = 1'000;
constexpr int RING_OFF_MS = 4'000;
constexpr int METER_MS = 150;
constexpr int METER_PAUSE_MS = 150;
constexpr uint32_t METER_FREQUENCY = 12'000;
constexpr int ON_HOOK_MS = 300;
constexpr int DIGIT_END_MS = 200;

// the persistence check, its length is provisioned, and the time without octets that is a loss of signal
constexpr int PERSISTENCE_UP_MS = 100;
constexpr int PERSISTENCE_DOWN_MS = 500;
constexpr int NO_SIGNAL_MS = 200;

// samples to collect before playing, and the most to hold
constexpr size_t BUFFER_START = g711::SAMPLE_RATE * 40 / 1'000;
constexpr size_t BUFFER_LIMIT = g711::SAMPLE_RATE * 200 / 1'000;

uint16_t fcs(uint16_t crc, uint8_t data)
{
	crc ^= data;
	for (int i = 0; i < 8; i++)
		crc = (crc >> 1) ^ ((crc & 1) ? 0x8408 : 0);
	return crc;
}

// x^4 + x + 1
uint8_t crc4(uint8_t crc, uint8_t data)
{
	for (int i = 7; i >= 0; i--)
	{
		const int feedback = BIT(crc, 3) ^ BIT(data, i);
		crc = ((crc << 1) & 0x0f) ^ (feedback ? 0x03 : 0);
	}
	return crc;
}

} // anonymous namespace


phoneline_v51_device::phoneline_v51_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, PHONELINE_V51, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	device_phoneline_interface(mconfig, *this),
	m_bitbanger(*this, "link"),
	m_stream(nullptr),
	m_block_timer(nullptr),
	m_pstn(pstn_state::OUT_OF_SERVICE),
	m_loop(false),
	m_ringing(false),
	m_ring(0),
	m_polarity(0),
	m_charge(false)
{
}

void phoneline_v51_device::device_add_mconfig(machine_config &config)
{
	BITBANGER(config, m_bitbanger);

	route_audio();
}

void phoneline_v51_device::device_start()
{
	m_stream = stream_alloc(1, 1, g711::SAMPLE_RATE);
	m_block_timer = timer_alloc(FUNC(phoneline_v51_device::block), this);
	m_links[0].address = ADDRESS_PSTN;
	m_links[1].address = ADDRESS_CONTROL;
	// the rest depends on the other end, the link starts again
	save_item(NAME(m_loop));
	save_item(NAME(m_ring));
	save_item(NAME(m_polarity));
	save_item(NAME(m_charge));
}

void phoneline_v51_device::device_reset()
{
	m_rx_count = 0;
	m_rx_search = 0;
	m_rx_history.clear();
	m_rx_aligned = false;
	m_rx_odd = false;
	m_rx_errors = 0;
	m_rx_multiframe = false;
	m_rx_frame = 0;
	m_rx_si = 0;
	m_rx_crc[0] = m_rx_crc[1] = 0;
	m_rx_crc_received = 0;
	m_rx_alarm = false;
	m_tx_crc = 0;
	m_tx_crc_next = 0;
	m_tx_frame = 0;
	m_tx_e = 3;
	m_layer1 = false;
	m_last_input = attotime::zero;
	m_persistence.stop();
	m_tx_bits.clear();
	m_rx_ones = 0;
	m_rx_bits = 0;
	m_rx_shift = 0;
	m_rx_in_frame = false;
	m_rx_data.clear();
	m_tx.clear();
	m_rx.clear();
	m_started = false;
	m_port = port_state::BLOCKED;
	m_pstn = pstn_state::OUT_OF_SERVICE;
	m_released = false;
	m_dial_pulses = 0;
	m_loop_timer.stop();
	startup();
	m_system = system_state::STOPPED;
	m_system_timer.stop();
	reset_port();

	const attotime period = attotime::from_hz(g711::SAMPLE_RATE) * BLOCK_FRAMES;
	m_block_timer->adjust(period, 0, period);
}

void phoneline_v51_device::device_post_load()
{
	device_reset();
}


//-------------------------------------------------
//  layer 1
//-------------------------------------------------

void phoneline_v51_device::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < stream.samples(); i++)
	{
		m_tx.push_back(g711::alaw_encode(stream.get(0, i)));

		if (m_rx.size() >= BUFFER_START)
			m_started = true;
		if (m_rx.empty())
			m_started = false;

		double sample = 0.0;
		if (m_started)
		{
			sample = g711::alaw_decode(m_rx.front());
			m_rx.pop_front();
		}
		stream.put(0, i, bearer() ? sample : 0.0);
	}
}

TIMER_CALLBACK_MEMBER(phoneline_v51_device::block)
{
	m_stream->update();
	receive();

	const attotime now = machine().time();
	if (m_rx_aligned && ((now - m_last_input) >= attotime::from_msec(NO_SIGNAL_MS)))
		aligned(false);
	if (m_persistence.expired(now))
		layer1(m_rx_aligned && !m_rx_alarm);

	for (datalink &link : m_links)
		dl_timers(link);

	if (m_system_timer.expired(now))
		startup();

	for (int i = 0; i < 2; i++)
	{
		if (m_control_timer[i].expired(now))
		{
			// T01, T02
			if (m_control_tries[i]++)
			{
				LOG("no answer to the control message\n");
				m_control_queue[i].pop_front();
			}
			m_control_waiting[i] = false;
			if (m_control_tries[i] > 1)
				m_control_tries[i] = 0;
			send_control();
		}
	}

	if (m_restart_timer.expired(now))
		startup();

	port_timers();
	transmit();
}

void phoneline_v51_device::transmit()
{
	uint8_t data[BLOCK_FRAMES * SLOTS];
	uint8_t *frame = data;
	for (unsigned i = 0; i < BLOCK_FRAMES; i++, frame += SLOTS)
	{
		std::fill_n(frame, SLOTS, IDLE);

		const bool odd = m_tx_frame & 1;
		const unsigned sub = m_tx_frame % 8;
		if (odd)
		{
			frame[0] = TS0_NOT_FRAME_ALIGNMENT | (m_rx_aligned ? 0 : TS0_ALARM);
			const int si = (m_tx_frame < 13) ? BIT(CRC_ALIGNMENT, 5 - m_tx_frame / 2) : BIT(m_tx_e, (m_tx_frame == 13) ? 1 : 0);
			frame[0] |= si ? TS0_SI : 0;
		}
		else
		{
			frame[0] = TS0_FRAME_ALIGNMENT;
		}

		if (!m_tx.empty())
		{
			frame[BEARER_SLOT] = bearer() ? m_tx.front() : IDLE;
			m_tx.pop_front();
		}
		frame[C_CHANNEL_SLOT] = next_signaling_octet();

		// the CRC of a sub-multiframe is in the next one, calculated with the CRC bits zero
		for (unsigned slot = 0; slot < SLOTS; slot++)
			m_tx_crc_next = crc4(m_tx_crc_next, frame[slot]);
		if (!odd && BIT(m_tx_crc, 3 - sub / 2))
			frame[0] |= TS0_SI;
		if (sub == 7)
		{
			m_tx_crc = m_tx_crc_next;
			m_tx_crc_next = 0;
		}
		m_tx_frame = (m_tx_frame + 1) % MULTIFRAME;
	}
	if (m_bitbanger->exists())
		m_bitbanger->fwrite(data, sizeof(data));

	while (m_tx.size() > BLOCK_FRAMES)
		m_tx.pop_front();
}

void phoneline_v51_device::receive()
{
	uint8_t data[4096];
	uint32_t count;
	while ((count = m_bitbanger->input(data, sizeof(data))) != 0)
	{
		m_last_input = machine().time();
		for (uint32_t i = 0; i < count; i++)
			receive_octet(data[i]);
		if (count < sizeof(data))
			break;
	}
	while (m_rx.size() > BUFFER_LIMIT)
		m_rx.pop_front();
}

void phoneline_v51_device::receive_octet(uint8_t data)
{
	if (m_rx_aligned)
	{
		m_rx_octets[m_rx_count++] = data;
		if (m_rx_count == SLOTS)
		{
			m_rx_count = 0;
			receive_frame(m_rx_octets);
		}
		return;
	}

	// G.706: frame alignment signal, bit 2 of the next time slot 0, frame alignment signal
	m_rx_history.push_back(data);
	if (m_rx_history.size() <= 2 * SLOTS)
		return;
	if (((m_rx_history[0] & TS0_MASK) == TS0_FRAME_ALIGNMENT) && (m_rx_history[SLOTS] & TS0_BIT2)
			&& ((m_rx_history[2 * SLOTS] & TS0_MASK) == TS0_FRAME_ALIGNMENT))
	{
		m_rx_octets[0] = data;
		m_rx_count = 1;
		m_rx_odd = false;
		m_rx_history.clear();
		aligned(true);
		return;
	}
	m_rx_history.pop_front();
}

void phoneline_v51_device::receive_frame(const uint8_t *frame)
{
	const uint8_t ts0 = frame[0];
	if (!m_rx_odd)
	{
		m_rx_errors = ((ts0 & TS0_MASK) == TS0_FRAME_ALIGNMENT) ? 0 : (m_rx_errors + 1);
		if (m_rx_errors >= ALIGNMENT_ERRORS)
		{
			aligned(false);
			return;
		}
	}
	else
	{
		const bool alarm = ts0 & TS0_ALARM;
		if (alarm != m_rx_alarm)
		{
			m_rx_alarm = alarm;
			m_persistence.start(machine().time(), attotime::from_msec(alarm ? PERSISTENCE_DOWN_MS : PERSISTENCE_UP_MS));
		}

		m_rx_si = (m_rx_si << 1) | BIT(ts0, 7);
		if (!m_rx_multiframe && ((m_rx_si >> 2) == CRC_ALIGNMENT))
		{
			m_rx_multiframe = true;
			m_rx_frame = MULTIFRAME - 1;
			m_rx_crc[0] = m_rx_crc[1] = 0x10; // nothing to compare with yet
		}
		else if (m_rx_multiframe && (m_rx_frame == (MULTIFRAME - 1)) && ((m_rx_si >> 2) != CRC_ALIGNMENT))
		{
			m_rx_multiframe = false;
		}
	}

	if (m_rx_multiframe)
	{
		// m_rx_crc: the previous sub-multiframe's, and the one being calculated
		const unsigned sub = m_rx_frame % 8;
		if (!sub)
		{
			m_rx_crc[0] = m_rx_crc[1];
			m_rx_crc[1] = 0;
			m_rx_crc_received = 0;
		}
		const bool counting = !(m_rx_crc[1] & 0x10);
		for (unsigned slot = 0; counting && (slot < SLOTS); slot++)
			m_rx_crc[1] = crc4(m_rx_crc[1], (!slot && !m_rx_odd) ? (frame[0] & TS0_MASK) : frame[slot]);
		if (!m_rx_odd)
			m_rx_crc_received |= BIT(ts0, 7) << (3 - sub / 2);
		if (sub == 7)
		{
			const bool good = (m_rx_crc[0] & 0x10) || (m_rx_crc[0] == m_rx_crc_received);
			m_tx_e = ((m_tx_e << 1) | (good ? 1 : 0)) & 3;
			if (!good)
				LOG("CRC error\n");
		}
		m_rx_frame = (m_rx_frame + 1) % MULTIFRAME;
	}
	m_rx_odd = !m_rx_odd;

	if (m_layer1)
		m_rx.push_back(frame[BEARER_SLOT]);
	signaling_octet(frame[C_CHANNEL_SLOT]);
}

void phoneline_v51_device::aligned(bool state)
{
	m_rx_aligned = state;
	m_rx_errors = 0;
	m_rx_alarm = false;
	m_rx_multiframe = false;
	m_rx_si = 0;
	m_rx_count = state ? m_rx_count : 0;
	m_tx_e = 3;
	m_rx_in_frame = false;
	m_rx_history.clear();
	m_persistence.start(machine().time(), attotime::from_msec(state ? PERSISTENCE_UP_MS : PERSISTENCE_DOWN_MS));
	LOG("alignment %d\n", state);
}

void phoneline_v51_device::layer1(bool up)
{
	if (up == m_layer1)
		return;

	m_layer1 = up;
	LOG("layer 1 %s\n", up ? "up" : "down");
	if (up)
	{
		m_rx.clear();
		startup();
	}
	else
	{
		for (datalink &link : m_links)
		{
			link.state = dl_state::RELEASED;
			link.queue.clear();
			link.t200.stop();
			link.t203.stop();
		}
		pstn_clear();
		m_pstn = pstn_state::OUT_OF_SERVICE;
		m_port = port_state::BLOCKED;
		m_system = system_state::STOPPED;
		m_system_timer.stop();
		m_restart_timer.stop();
	}
}


//-------------------------------------------------
//  LAPV5-EF, frames in the C-channel
//-------------------------------------------------

void phoneline_v51_device::send_frame(const octets &data)
{
	unsigned ones = 0;
	const auto bits =
			[this, &ones] (uint8_t value)
			{
				for (int i = 0; i < 8; i++)
				{
					m_tx_bits.push_back(BIT(value, i));
					ones = BIT(value, i) ? (ones + 1) : 0;
					if (ones == 5)
					{
						m_tx_bits.push_back(false);
						ones = 0;
					}
				}
			};
	const auto flag =
			[this] ()
			{
				for (int i = 0; i < 8; i++)
					m_tx_bits.push_back(BIT(FLAG, i));
			};

	flag();
	uint16_t crc = FCS_INITIAL;
	for (uint8_t value : data)
	{
		crc = fcs(crc, value);
		bits(value);
	}
	crc = ~crc;
	bits(crc & 0xff);
	bits(crc >> 8);
	flag();
}

uint8_t phoneline_v51_device::next_signaling_octet()
{
	uint8_t data = 0;
	for (int i = 0; i < 8; i++)
	{
		if (m_tx_bits.empty())
		{
			for (int j = 0; j < 8; j++)
				m_tx_bits.push_back(BIT(FLAG, j));
		}
		data = (data << 1) | (m_tx_bits.front() ? 1 : 0);
		m_tx_bits.pop_front();
	}
	return data;
}

void phoneline_v51_device::signaling_octet(uint8_t data)
{
	for (int i = 7; i >= 0; i--)
	{
		const int bit = BIT(data, i);
		if (bit)
		{
			m_rx_ones++;
			if (m_rx_ones >= 7)
			{
				// abort
				m_rx_in_frame = false;
				continue;
			}
		}
		else
		{
			const unsigned ones = m_rx_ones;
			m_rx_ones = 0;
			if (ones == 5)
				continue;
			if (ones == 6)
			{
				// a flag, whose first 7 bits were taken as data
				if (m_rx_in_frame && (m_rx_bits == 7))
					frame_received();
				m_rx_in_frame = true;
				m_rx_bits = 0;
				m_rx_data.clear();
				continue;
			}
		}

		if (m_rx_in_frame)
		{
			m_rx_shift = (m_rx_shift >> 1) | (bit << 7);
			if (++m_rx_bits == 8)
			{
				m_rx_bits = 0;
				m_rx_data.push_back(m_rx_shift);
				if (m_rx_data.size() > (MAX_FRAME + 2))
					m_rx_in_frame = false;
			}
		}
	}
}

void phoneline_v51_device::frame_received()
{
	// address, at least 3 octets, FCS
	if (m_rx_data.size() < 7)
		return;

	uint16_t crc = FCS_INITIAL;
	for (uint8_t value : m_rx_data)
		crc = fcs(crc, value);
	if (crc != FCS_GOOD)
	{
		LOG("FCS error\n");
		return;
	}
	if ((m_rx_data[0] & 1) || !(m_rx_data[1] & 1))
		return;

	// the envelope has the same address as the link
	const uint16_t address = ((m_rx_data[0] >> 2) << 7) | (m_rx_data[1] >> 1);
	if ((address == (((m_rx_data[2] >> 2) << 7) | (m_rx_data[3] >> 1))) && m_layer1)
		dl_receive(&m_rx_data[2], m_rx_data.size() - 4);
}


//-------------------------------------------------
//  LAPV5-DL, Q.921 as in clause 10
//-------------------------------------------------

void phoneline_v51_device::dl_unnumbered(datalink &link, bool command, uint8_t control)
{
	const uint8_t upper = (link.address >> 7) << 2;
	const uint8_t lower = ((link.address & 0x7f) << 1) | 1;
	// the access network is the user side: its commands have C/R = 0
	send_frame({ upper, lower, uint8_t(upper | (command ? 0 : 2)), lower, control });
}

void phoneline_v51_device::dl_supervisory(datalink &link, bool command, uint8_t control, bool pf)
{
	const uint8_t upper = (link.address >> 7) << 2;
	const uint8_t lower = ((link.address & 0x7f) << 1) | 1;
	send_frame({ upper, lower, uint8_t(upper | (command ? 0 : 2)), lower, control, uint8_t((link.vr << 1) | (pf ? 1 : 0)) });
}

void phoneline_v51_device::dl_establish(datalink &link, bool requested)
{
	if (requested)
		link.queue.clear();
	link.state = dl_state::AWAITING;
	link.requested = requested;
	link.retries = 0;
	link.rejected = link.peer_busy = false;
	link.t203.stop();
	link.t200.start(machine().time(), attotime::from_seconds(1));
	dl_unnumbered(link, true, CONTROL_SABME | CONTROL_PF);
}

void phoneline_v51_device::dl_established(datalink &link)
{
	link.state = dl_state::ESTABLISHED;
	link.vs = link.va = link.vr = 0;
	link.retries = 0;
	link.rejected = link.peer_busy = false;
	link.t200.stop();
	link.t203.start(machine().time(), attotime::from_seconds(10));

	// Annex C, 13, 15 and 16
	if (link.address == ADDRESS_CONTROL)
	{
		if ((m_system == system_state::STARTUP) || (m_system == system_state::WAIT_ID))
		{
			system(system_state::WAIT_ID);
			common_control(ID_REQUEST);
		}
	}
	else if (m_system == system_state::ACTIVATE_PSTN)
	{
		start_restart();
	}
}

void phoneline_v51_device::dl_released(datalink &link)
{
	LOG("link %d released\n", link.address);
	link.queue.clear();
	link.t200.stop();
	link.t203.stop();

	// Annex C, 17: the system management tries again at once
	dl_establish(link, true);
}

void phoneline_v51_device::dl_data(datalink &link, octets &&data)
{
	if ((link.state == dl_state::RELEASED) || (link.state == dl_state::AWAITING))
		return;

	link.queue.push_back(std::move(data));
	dl_send(link);
}

void phoneline_v51_device::dl_send(datalink &link)
{
	if ((link.state != dl_state::ESTABLISHED) || link.peer_busy)
		return;

	const uint8_t upper = (link.address >> 7) << 2;
	const uint8_t lower = ((link.address & 0x7f) << 1) | 1;
	for (unsigned sent = (link.vs - link.va) & 0x7f; (sent < link.queue.size()) && (sent < WINDOW); sent++)
	{
		octets frame{ upper, lower, upper, lower, uint8_t(link.vs << 1), uint8_t(link.vr << 1) };
		frame.insert(frame.end(), link.queue[sent].begin(), link.queue[sent].end());
		send_frame(frame);
		link.vs = (link.vs + 1) & 0x7f;
		link.t203.stop();
		if (!link.t200.running())
			link.t200.start(machine().time(), attotime::from_seconds(1));
	}
}

// false if N(R) is not between V(A) and V(S)
bool phoneline_v51_device::dl_acknowledge(datalink &link, uint8_t nr)
{
	const unsigned count = (nr - link.va) & 0x7f;
	if (count > ((link.vs - link.va) & 0x7f))
	{
		dl_establish(link, false);
		return false;
	}
	for (unsigned i = 0; (i < count) && !link.queue.empty(); i++)
		link.queue.pop_front();
	link.va = nr;
	if (link.state == dl_state::ESTABLISHED)
	{
		if (link.va == link.vs)
		{
			link.t200.stop();
			link.t203.start(machine().time(), attotime::from_seconds(10));
		}
		else if (count)
		{
			link.t200.start(machine().time(), attotime::from_seconds(1));
		}
	}
	return true;
}

// the frames from N(R) on are sent again
void phoneline_v51_device::dl_retransmit(datalink &link, uint8_t nr)
{
	link.vs = nr;
	link.state = dl_state::ESTABLISHED;
	link.retries = 0;
	link.t200.stop();
	link.t203.start(machine().time(), attotime::from_seconds(10));
	dl_send(link);
}

void phoneline_v51_device::dl_timers(datalink &link)
{
	const attotime now = machine().time();
	if (link.t200.expired(now))
	{
		if (link.state == dl_state::AWAITING)
		{
			if (link.retries >= N200)
			{
				dl_released(link);
			}
			else
			{
				link.retries++;
				dl_unnumbered(link, true, CONTROL_SABME | CONTROL_PF);
				link.t200.start(now, attotime::from_seconds(1));
			}
		}
		else if (link.state != dl_state::RELEASED)
		{
			// the state of the other end is asked for
			if ((link.state == dl_state::RECOVERY) && (link.retries >= N200))
			{
				dl_establish(link, false);
			}
			else
			{
				if (link.state == dl_state::ESTABLISHED)
					link.retries = 0;
				link.state = dl_state::RECOVERY;
				link.retries++;
				dl_supervisory(link, true, CONTROL_RR, true);
				link.t200.start(now, attotime::from_seconds(1));
			}
		}
	}
	if (link.t203.expired(now) && (link.state == dl_state::ESTABLISHED))
	{
		link.state = dl_state::RECOVERY;
		link.retries = 0;
		dl_supervisory(link, true, CONTROL_RR, true);
		link.t200.start(now, attotime::from_seconds(1));
	}
}

void phoneline_v51_device::dl_receive(const uint8_t *data, unsigned length)
{
	if (length < 3)
		return;

	const uint16_t address = ((data[0] >> 2) << 7) | (data[1] >> 1);
	const auto found = std::find_if(std::begin(m_links), std::end(m_links), [address] (const datalink &l) { return l.address == address; });
	if (found == std::end(m_links))
		return;

	datalink &link = *found;
	const bool command = BIT(data[0], 1); // of the network side
	const uint8_t control = data[2];
	const attotime now = machine().time();

	if ((control & 3) == 3)
	{
		const bool pf = control & CONTROL_PF;
		switch (control & ~CONTROL_PF)
		{
		case CONTROL_SABME:
			if (!command)
				break;
			dl_unnumbered(link, false, CONTROL_UA | (pf ? CONTROL_PF : 0));
			if (link.state == dl_state::AWAITING)
				break; // both are establishing, the UA follows
			if (link.vs != link.va)
				link.queue.clear();
			dl_established(link);
			dl_send(link);
			break;

		case CONTROL_UA:
			if ((link.state == dl_state::AWAITING) && pf && !command)
			{
				if (!link.requested && (link.vs != link.va))
					link.queue.clear();
				dl_established(link);
				dl_send(link);
			}
			break;

		case CONTROL_DM:
			if (command)
				break;
			if (link.state == dl_state::AWAITING)
			{
				if (pf)
				{
					// the other end is not ready, try again later
					link.retries = 0;
					link.t200.start(now, attotime::from_seconds(1));
				}
			}
			else if (!pf)
			{
				dl_establish(link, false);
			}
			break;
		}
		return;
	}

	if ((length < 4) || ((link.state != dl_state::ESTABLISHED) && (link.state != dl_state::RECOVERY)))
		return;

	const uint8_t nr = data[3] >> 1;
	const bool pf = data[3] & 1;

	if (!(control & 1))
	{
		// I frame
		if (!command)
			return;
		const uint8_t ns = control >> 1;
		const bool expected = ns == link.vr;
		if (expected)
		{
			link.vr = (link.vr + 1) & 0x7f;
			link.rejected = false;
		}
		else if (!link.rejected)
		{
			link.rejected = true;
			dl_supervisory(link, false, CONTROL_REJ, pf);
		}
		else if (pf)
		{
			dl_supervisory(link, false, CONTROL_RR, true);
		}
		if (expected)
			dl_supervisory(link, false, CONTROL_RR, pf);

		if (!dl_acknowledge(link, nr))
			return;
		dl_send(link);

		if (expected)
		{
			const octets message(data + 4, data + length);
			if (link.address == ADDRESS_CONTROL)
				control_receive(message);
			else
				pstn_receive(message);
		}
		return;
	}

	const uint8_t type = control & 0x0f;
	if ((type != CONTROL_RR) && (type != CONTROL_RNR) && (type != CONTROL_REJ))
		return;

	link.peer_busy = type == CONTROL_RNR;
	if (command && pf)
		dl_supervisory(link, false, CONTROL_RR, true);

	if (!dl_acknowledge(link, nr))
		return;

	if (link.state == dl_state::RECOVERY)
	{
		// the answer to the poll
		if (!command && pf)
			dl_retransmit(link, nr);
	}
	else if (type == CONTROL_REJ)
	{
		dl_retransmit(link, nr);
	}
	else
	{
		dl_send(link);
	}
}


//-------------------------------------------------
//  system management, annex C
//-------------------------------------------------

void phoneline_v51_device::system(system_state state)
{
	m_system = state;
	// a start that does not get on is repeated (annex C, 14a)
	if (state == system_state::IN_SERVICE)
		m_system_timer.stop();
	else
		m_system_timer.start(machine().time(), attotime::from_seconds(300));
}

void phoneline_v51_device::startup()
{
	for (datalink &link : m_links)
	{
		link.state = dl_state::RELEASED;
		link.vs = link.va = link.vr = 0;
		link.retries = 0;
		link.peer_busy = link.rejected = link.requested = false;
		link.queue.clear();
		link.t200.stop();
		link.t203.stop();
	}
	for (int i = 0; i < 2; i++)
	{
		m_control_queue[i].clear();
		m_control_waiting[i] = false;
		m_control_tries[i] = 0;
		m_control_timer[i].stop();
	}
	m_restart_timer.stop();
	pstn_clear();
	m_pstn = pstn_state::OUT_OF_SERVICE;
	m_port = port_state::BLOCKED;
	if (m_layer1)
	{
		system(system_state::STARTUP);
		dl_establish(m_links[1], true);
	}
}

void phoneline_v51_device::start_restart()
{
	system(system_state::RESTART);
	m_restart_timer.start(machine().time(), attotime::from_seconds(120)); // TR2
	pstn_restart();
	common_control(ID_RESTART_REQUEST);
}


//-------------------------------------------------
//  control protocol, clause 14
//-------------------------------------------------

void phoneline_v51_device::common_control(uint8_t id, octets &&elements)
{
	octets message{
			PROTOCOL, uint8_t((ADDRESS_COMMON >> 7) << 2), uint8_t(((ADDRESS_COMMON & 0x7f) << 1) | 1),
			COMMON_CONTROL, IE_CONTROL_FUNCTION_ID, 1, uint8_t(EXT | id) };
	message.insert(message.end(), elements.begin(), elements.end());
	m_control_queue[CONTROL_COMMON].push_back(std::move(message));
	send_control();
}

void phoneline_v51_device::port_control(uint8_t element)
{
	m_control_queue[CONTROL_PORT].push_back({
			PROTOCOL, uint8_t(((PORT_ADDRESS >> 8) << 1) | 1), uint8_t(PORT_ADDRESS),
			PORT_CONTROL, IE_CONTROL_FUNCTION_ELEMENT, 1, uint8_t(EXT | element) });
	send_control();
}

void phoneline_v51_device::send_control()
{
	for (int i = 0; i < 2; i++)
	{
		if (!m_control_waiting[i] && !m_control_queue[i].empty())
		{
			m_control_waiting[i] = true;
			m_control_timer[i].start(machine().time(), attotime::from_seconds(1));
			dl_data(m_links[1], octets(m_control_queue[i].front()));
		}
	}
}

void phoneline_v51_device::control_receive(const octets &data)
{
	if ((data.size() < 7) || (data[0] != PROTOCOL))
		return;

	const uint8_t type = data[3] & 0x7f;
	const uint8_t value = data[6] & 0x7f;
	const bool common = !(data[1] & 1);
	const uint8_t element = common ? IE_CONTROL_FUNCTION_ID : IE_CONTROL_FUNCTION_ELEMENT;
	if ((data[4] != element) || (data[5] != 1))
		return;
	if (common ? ((((data[1] >> 2) << 7) | (data[2] >> 1)) != ADDRESS_COMMON) : ((((data[1] >> 1) << 8) | data[2]) != PORT_ADDRESS))
		return;

	const int channel = common ? CONTROL_COMMON : CONTROL_PORT;
	const uint8_t request = common ? COMMON_CONTROL : PORT_CONTROL;
	if (type == (request | 1))
	{
		if (m_control_waiting[channel] && ((m_control_queue[channel].front()[6] & 0x7f) == value))
		{
			m_control_queue[channel].pop_front();
			m_control_waiting[channel] = false;
			m_control_tries[channel] = 0;
			m_control_timer[channel].stop();
			send_control();
		}
		return;
	}
	if (type != request)
		return;

	dl_data(m_links[1], octets{ PROTOCOL, data[1], data[2], uint8_t(request | 1), element, 1, uint8_t(EXT | value) });

	if (!common)
	{
		port_event(value);
		return;
	}

	LOG("common control %02x\n", value);
	switch (value)
	{
	case ID_REQUEST:
		common_control(ID_VARIANT_AND_ID, {
				IE_VARIANT, 1, EXT | VARIANT,
				IE_INTERFACE_ID, 3, uint8_t(INTERFACE_ID >> 16), uint8_t(INTERFACE_ID >> 8), uint8_t(INTERFACE_ID) });
		break;

	case ID_VARIANT_AND_ID:
		if ((m_system == system_state::WAIT_ID) && (data.size() >= 15))
		{
			const bool match = (data[7] == IE_VARIANT) && ((data[9] & 0x7f) == VARIANT) && (data[10] == IE_INTERFACE_ID)
					&& (((data[12] << 16) | (data[13] << 8) | data[14]) == INTERFACE_ID);
			if (match)
			{
				system(system_state::ACTIVATE_PSTN);
				if (m_links[0].state == dl_state::ESTABLISHED)
					start_restart();
				else
					dl_establish(m_links[0], true);
			}
			else
			{
				logerror("The local exchange has another variant or interface ID\n");
			}
		}
		break;

	case ID_VERIFY:
		common_control(ID_NOT_READY, { IE_VARIANT, 1, uint8_t(EXT | ((data.size() >= 10) ? data[9] : 0)), IE_REJECTION_CAUSE });
		break;

	case ID_SWITCH_OVER:
		common_control(ID_CANNOT_REPROVISION, { IE_VARIANT, 1, uint8_t(EXT | ((data.size() >= 10) ? data[9] : 0)), IE_REJECTION_CAUSE });
		break;

	case ID_RESTART_REQUEST:
		if ((m_system == system_state::RESTART) || (m_system == system_state::IN_SERVICE))
		{
			pstn_restart();
			common_control(ID_RESTART_COMPLETE);
			if (m_system == system_state::IN_SERVICE)
				pstn_restarted();
		}
		break;

	case ID_RESTART_COMPLETE:
		if (m_system == system_state::RESTART)
		{
			m_restart_timer.stop();
			system(system_state::IN_SERVICE);
			pstn_restarted();
			unblock_port();
		}
		break;
	}
}

// table 40
void phoneline_v51_device::unblock_port()
{
	if (m_port == port_state::BLOCKED)
	{
		m_port = port_state::LOCAL_UNBLOCK;
		port_control(FE_UNBLOCK); // FE202
	}
}

void phoneline_v51_device::port_event(uint8_t element)
{
	LOG("port control %02x\n", element);
	if (element == FE_UNBLOCK) // FE201
	{
		switch (m_port)
		{
		case port_state::BLOCKED:
			m_port = port_state::REMOTE_UNBLOCK;
			// the management agrees to the unblocking when it is in service
			if (m_system == system_state::IN_SERVICE)
			{
				m_port = port_state::OPERATIONAL;
				port_control(FE_UNBLOCK);
			}
			break;
		case port_state::LOCAL_UNBLOCK:
			m_port = port_state::OPERATIONAL;
			break;
		case port_state::REMOTE_UNBLOCK:
			break;
		case port_state::OPERATIONAL:
			port_control(FE_UNBLOCK);
			break;
		}
		if ((m_port == port_state::OPERATIONAL) && ((m_pstn == pstn_state::BLOCKED) || (m_pstn == pstn_state::IDLE)))
			pstn_null();
	}
	else if (element == FE_BLOCK) // FE203
	{
		m_port = port_state::BLOCKED;
		const bool send = (m_pstn != pstn_state::OUT_OF_SERVICE) && (m_pstn != pstn_state::BLOCKED);
		pstn_clear();
		if (send)
			pstn_send(DISCONNECT_COMPLETE);
		m_pstn = pstn_state::BLOCKED;
	}
}


//-------------------------------------------------
//  PSTN protocol, clause 13, table 29
//-------------------------------------------------

void phoneline_v51_device::pstn_send(uint8_t type, octets &&elements)
{
	octets message{ PROTOCOL, uint8_t(((PORT_ADDRESS >> 8) << 1) | 1), uint8_t(PORT_ADDRESS), type };
	message.insert(message.end(), elements.begin(), elements.end());
	dl_data(m_links[0], std::move(message));
}

void phoneline_v51_device::pstn_status(uint8_t cause, uint8_t type)
{
	const uint8_t state = IE_STATE | uint8_t(m_pstn);
	const bool diagnostic = (cause == CAUSE_MESSAGE_TYPE) || (cause == CAUSE_PATH_STATE);
	if (diagnostic)
		pstn_send(STATUS, { state, IE_CAUSE, 2, uint8_t(EXT | cause), type });
	else
		pstn_send(STATUS, { state, IE_CAUSE, 1, uint8_t(EXT | cause) });
}

void phoneline_v51_device::pstn_clear()
{
	m_t1.stop();
	m_t3.stop();
	m_tr.stop();
	m_tt.stop();
	m_t3_count = 0;
	reset_port();
}

// the null state, the subscriber's line is looked at again
void phoneline_v51_device::pstn_null()
{
	pstn_clear();
	m_stream->update();
	m_pstn = pstn_state::IDLE;
	m_ss = m_sa = m_sr = 0;
	if (m_loop && (m_port == port_state::OPERATIONAL))
		pstn_establish();
}

void phoneline_v51_device::pstn_restart()
{
	if (m_pstn == pstn_state::BLOCKED)
		return;
	const bool send = m_pstn != pstn_state::OUT_OF_SERVICE;
	pstn_clear();
	if (send)
		pstn_send(DISCONNECT_COMPLETE);
	m_pstn = pstn_state::OUT_OF_SERVICE;
}

void phoneline_v51_device::pstn_restarted()
{
	if (m_pstn == pstn_state::OUT_OF_SERVICE)
		pstn_null();
}

void phoneline_v51_device::pstn_establish()
{
	m_ss = m_sa = m_sr = 0;
	m_pstn = pstn_state::INITIATED;
	m_t1.start(machine().time(), attotime::from_seconds(4));
	pstn_send(ESTABLISH);
}

void phoneline_v51_device::pstn_active()
{
	m_stream->update();
	m_t1.stop();
	m_pstn = pstn_state::ACTIVE;
	m_rx.clear();
	m_started = false;
}

// a layer 3 error
void phoneline_v51_device::pstn_fail()
{
	logerror("PSTN protocol error\n");
	pstn_clear();
	m_stream->update();
	m_pstn = pstn_state::DISCONNECT;
	pstn_send(DISCONNECT);
	m_t3_count = 0;
	m_t3.start(machine().time(), attotime::from_seconds(2));
}

void phoneline_v51_device::pstn_signal(octets &&elements)
{
	if (((m_ss - m_sa) & 0x7f) >= 0x7f)
	{
		pstn_fail();
		return;
	}
	octets data{ IE_SEQUENCE_NUMBER, 1, uint8_t(EXT | m_ss) };
	data.insert(data.end(), elements.begin(), elements.end());
	m_ss = (m_ss + 1) & 0x7f;
	if (!m_tt.running())
		m_tt.start(machine().time(), attotime::from_seconds(10));
	pstn_send(SIGNAL, std::move(data));
}

// the sequence number and the first other element
bool phoneline_v51_device::pstn_elements(const octets &data, octets &signal, int &sequence)
{
	sequence = -1;
	for (size_t i = 4; i < data.size(); )
	{
		const bool single = data[i] & 0x80;
		const size_t length = single ? 1 : (((i + 1) < data.size()) ? (2 + data[i + 1]) : 0);
		if (!length || ((i + length) > data.size()))
			return false;
		if ((data[i] == IE_SEQUENCE_NUMBER) && (length == 3))
			sequence = data[i + 2] & 0x7f;
		else if (signal.empty())
			signal.assign(data.begin() + i, data.begin() + i + length);
		i += length;
	}
	return true;
}

// an element that changes the line
bool phoneline_v51_device::pstn_apply(const octets &signal)
{
	if (signal.empty())
		return true;

	LOG("signal %02x %02x\n", signal[0], (signal.size() > 2) ? signal[2] : 0);
	if (signal.size() < 3)
		return false;
	const uint8_t value = signal[2] & 0x7f;
	switch (signal[0])
	{
	case IE_CADENCED_RINGING:
		if (!m_loop)
			set_ringing(true);
		return true;

	case IE_STEADY_SIGNAL:
		switch (value)
		{
		case SIGNAL_NORMAL_POLARITY:
			set_polarity(0);
			return true;
		case SIGNAL_REVERSED_POLARITY:
			set_polarity(1);
			return true;
		case SIGNAL_STOP_RINGING:
			set_ringing(false);
			return true;
		}
		return false;

	case IE_PULSED_SIGNAL:
		if (value == PULSE_METER)
		{
			const bool counted = (signal.size() >= 5) && !(signal[3] & EXT);
			const unsigned count = counted ? (signal[4] & 0x1f) : 1;
			if (!count)
				return false;
			m_pulse_ack = counted ? ((signal[4] >> 5) & 3) : 0;
			m_pulses_left = count;
			if (m_pulse_ack == PULSE_ACK_START)
				pstn_signal({ IE_PULSE_NOTIFICATION });
			if (!m_pulse_timer.running())
				pulse_step();
			return true;
		}
		return false;
	}
	return false;
}

void phoneline_v51_device::pstn_receive(const octets &data)
{
	if (data.size() < 4)
		return;
	if (data[0] != PROTOCOL)
	{
		pstn_status(CAUSE_PROTOCOL_DISCRIMINATOR, 0);
		return;
	}
	if (!(data[1] & 1) || ((((data[1] >> 1) << 8) | data[2]) != PORT_ADDRESS))
		return; // an unknown port

	const uint8_t type = data[3] & 0x7f;
	octets signal;
	int sequence;
	if (!pstn_elements(data, signal, sequence))
		return;

	LOG("PSTN message %02x in state %d\n", type, int(m_pstn));
	const attotime now = machine().time();
	switch (type)
	{
	case ESTABLISH:
		switch (m_pstn)
		{
		case pstn_state::IDLE:
			m_ss = m_sa = m_sr = 0;
			pstn_active();
			pstn_apply(signal);
			pstn_send(ESTABLISH_ACK);
			if (m_loop)
				pstn_signal({ IE_STEADY_SIGNAL, 1, EXT | SIGNAL_OFF_HOOK });
			break;
		case pstn_state::INITIATED:
		case pstn_state::ABORT:
			// originating calls have priority
			break;
		case pstn_state::OUT_OF_SERVICE:
		case pstn_state::ACTIVE:
		case pstn_state::BLOCKED:
			pstn_status(CAUSE_PATH_STATE, type);
			break;
		default:
			break;
		}
		break;

	case ESTABLISH_ACK:
		if (m_pstn == pstn_state::INITIATED)
		{
			pstn_active();
			pstn_apply(signal);
		}
		else if (m_pstn == pstn_state::ABORT)
		{
			pstn_clear();
			m_pstn = pstn_state::DISCONNECT;
			pstn_send(DISCONNECT);
			m_t3.start(now, attotime::from_seconds(2));
		}
		else if (m_pstn != pstn_state::DISCONNECT)
		{
			pstn_status(CAUSE_PATH_STATE, type);
		}
		break;

	case SIGNAL:
	case PROTOCOL_PARAMETER:
		if (m_pstn == pstn_state::ACTIVE)
		{
			if (sequence != m_sr)
			{
				pstn_fail();
				break;
			}
			m_sr = (m_sr + 1) & 0x7f;
			if (!m_tr.running())
				m_tr.start(now, attotime::from_seconds(5));
			if (type == SIGNAL)
				pstn_apply(signal);
		}
		else if (m_pstn != pstn_state::DISCONNECT)
		{
			pstn_status(CAUSE_PATH_STATE, type);
		}
		break;

	case SIGNAL_ACK:
		if (m_pstn == pstn_state::ACTIVE)
		{
			if ((sequence < 0) || (((sequence - m_sa) & 0x7f) > ((m_ss - m_sa) & 0x7f)))
			{
				pstn_fail();
				break;
			}
			m_sa = sequence;
			if (m_sa == m_ss)
				m_tt.stop();
			else
				m_tt.start(now, attotime::from_seconds(10));
		}
		else if (m_pstn != pstn_state::DISCONNECT)
		{
			pstn_status(CAUSE_PATH_STATE, type);
		}
		break;

	case DISCONNECT:
		if ((m_pstn == pstn_state::OUT_OF_SERVICE) || (m_pstn == pstn_state::BLOCKED))
		{
			pstn_status(CAUSE_PATH_STATE, type);
		}
		else if (m_pstn == pstn_state::DISCONNECT)
		{
			pstn_null();
		}
		else
		{
			pstn_apply(signal);
			pstn_send(DISCONNECT_COMPLETE);
			if (m_pstn != pstn_state::IDLE)
				pstn_null();
		}
		break;

	case DISCONNECT_COMPLETE:
		if ((m_pstn == pstn_state::OUT_OF_SERVICE) || (m_pstn == pstn_state::BLOCKED))
		{
			pstn_status(CAUSE_PATH_STATE, type);
		}
		else if (m_pstn != pstn_state::IDLE)
		{
			pstn_null();
		}
		break;

	case STATUS_ENQUIRY:
		pstn_status(CAUSE_RESPONSE, type);
		break;

	default:
		pstn_status(CAUSE_MESSAGE_TYPE, type);
		break;
	}
}


//-------------------------------------------------
//  the port
//-------------------------------------------------

void phoneline_v51_device::set_ring(int state)
{
	if (state != m_ring)
	{
		m_ring = state;
		m_line->ring(state);
	}
}

void phoneline_v51_device::set_ringing(bool state)
{
	m_ringing = state;
	set_ring(state ? 1 : 0);
	if (state)
		m_ring_timer.start(machine().time(), attotime::from_msec(RING_ON_MS));
	else
		m_ring_timer.stop();
}

void phoneline_v51_device::set_polarity(int state)
{
	if (state != m_polarity)
	{
		m_polarity = state;
		m_line->polarity(state);
	}
}

void phoneline_v51_device::set_charge(bool state)
{
	if (state != m_charge)
	{
		m_charge = state;
		m_line->charge(state ? METER_FREQUENCY : 0);
	}
}

void phoneline_v51_device::reset_port()
{
	set_ringing(false);
	set_polarity(0);
	set_charge(false);
	m_pulses_left = 0;
	m_pulse_ack = 0;
	m_pulse_timer.stop();
	m_loop_timer.stop();
	m_dial_pulses = 0;
	m_released = !m_loop;
}

void phoneline_v51_device::pulse_step()
{
	if (m_charge)
	{
		set_charge(false);
		m_pulses_left--;
		if ((m_pulse_ack == PULSE_ACK_EACH) || ((m_pulse_ack == PULSE_ACK_ALL) && !m_pulses_left))
			pstn_signal({ IE_PULSE_NOTIFICATION });
		if (m_pulses_left)
			m_pulse_timer.start(machine().time(), attotime::from_msec(METER_PAUSE_MS));
	}
	else if (m_pulses_left)
	{
		set_charge(true);
		m_pulse_timer.start(machine().time(), attotime::from_msec(METER_MS));
	}
}

void phoneline_v51_device::line_loop(int state)
{
	m_loop = state;
	switch (m_pstn)
	{
	case pstn_state::IDLE:
		if (state && (m_port == port_state::OPERATIONAL))
		{
			m_released = false;
			pstn_establish();
		}
		break;

	case pstn_state::INITIATED:
		if (!state)
			m_pstn = pstn_state::ABORT;
		break;

	case pstn_state::ABORT:
		if (state)
			m_pstn = pstn_state::INITIATED;
		break;

	case pstn_state::ACTIVE:
		if (state)
		{
			if (m_ringing)
				set_ringing(false);
			if (m_released)
			{
				m_released = false;
				pstn_signal({ IE_STEADY_SIGNAL, 1, EXT | SIGNAL_OFF_HOOK });
			}
			else
			{
				// the end of a pulse of a digit
				m_dial_pulses++;
				m_loop_timer.start(machine().time(), attotime::from_msec(DIGIT_END_MS));
			}
		}
		else if (!m_released)
		{
			m_loop_timer.start(machine().time(), attotime::from_msec(ON_HOOK_MS));
		}
		break;

	default:
		break;
	}
}

void phoneline_v51_device::port_timers()
{
	const attotime now = machine().time();

	if (m_ring_timer.expired(now))
	{
		set_ring(m_ring ^ 1);
		m_ring_timer.start(now, attotime::from_msec(m_ring ? RING_ON_MS : RING_OFF_MS));
	}
	if (m_pulse_timer.expired(now))
		pulse_step();

	if (m_loop_timer.expired(now) && (m_pstn == pstn_state::ACTIVE))
	{
		const unsigned pulses = m_dial_pulses;
		m_dial_pulses = 0;
		if (!m_loop)
		{
			m_released = true;
			pstn_signal({ IE_STEADY_SIGNAL, 1, EXT | SIGNAL_ON_HOOK });
		}
		else if ((pulses >= 1) && (pulses <= 15))
		{
			pstn_signal({ IE_DIGIT_SIGNAL, 1, uint8_t(EXT | pulses) });
		}
	}

	if (m_t1.expired(now))
	{
		// T1, then T2
		if (m_pstn == pstn_state::INITIATED)
		{
			pstn_send(ESTABLISH);
			m_t1.start(now, attotime::from_seconds(10));
		}
		else if (m_pstn == pstn_state::ABORT)
		{
			pstn_null();
		}
	}
	if (m_t3.expired(now))
	{
		if (++m_t3_count >= 3)
		{
			pstn_null();
		}
		else
		{
			pstn_send(DISCONNECT);
			m_t3.start(now, attotime::from_seconds(2));
		}
	}
	if (m_tr.expired(now))
		pstn_send(SIGNAL_ACK, { IE_SEQUENCE_NUMBER, 1, uint8_t(EXT | m_sr) });
	if (m_tt.expired(now))
		pstn_fail();
}
