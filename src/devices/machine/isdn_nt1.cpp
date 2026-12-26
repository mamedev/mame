// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    ISDN network termination (NT1)

    The NT side of the S interface (I.430, ETS 300 012), as the Siemens PEB
    2081 in NT mode. The bitbanger image is the network, for example a socket
    to a program that acts as the exchange. It has what this chip exchanges
    with the U interface circuit: GCI (IOM-2) frames, 8000 per second in each
    direction. A frame has 4 octets, the first bit is the most significant:

        B1, B2, monitor channel, D D C/I C/I C/I C/I MR MX

    C/I codes used:

                    from the network            to the network
        0000        DR deactivation request     TIM timing required
        0001        RES reset
        0010, 0011  TM1, TM2 test modes
        0100        RSY resynchronizing         RSY resynchronizing
        1000        AR activation request       AR activation request
        1010        ARL activation with loop 2
        1100        AI activation indication    AI activation indication
        1110        AIL same, with loop 2
        1111        DC deactivation confirm     DI deactivation indication

    Monitor messages:

        0001 ssss           from the network: S1 bits, to the network: Q bits
        0010 ssss           from the network: S2 bits
        1000 rrrr data      register write, or answer to a read
        1000 0000 0000 rrrr register read

    Frames are written in blocks of 10 ms. The other end is expected to send
    as many as it receives. Frames in transit are lost when a state is loaded.

    Differences from the PEB 2081:
    - The monitor channel has no timeout. (5 ms are less than the delay of
      the blocks.)
    - Registers without a function here only store data: the IOM-2 channel
      register except CIH, and the MAI pins.

    Assumptions:
    - The first S or Q bit is the most significant one in a message.
    - Nothing is sent to the TE while loop 2 isn't transparent.

    References: Siemens PEB 2081 (SBCX) V3.4 User's Manual 11.96; CCITT
    Recommendation I.430 (1988)

***************************************************************************/

#include "emu.h"
#include "isdn_nt1.h"

#include <algorithm>

//#define VERBOSE (LOG_GENERAL)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(ISDN_NT1, isdn_nt1_device, "isdn_nt1", "ISDN network termination (NT1)")


namespace {

constexpr u32 FRAME_RATE = 8'000;

// frames buffered before they are used, and at most
constexpr size_t BUFFER_START = 240;
constexpr size_t BUFFER_LIMIT = 8'000;

// frames without any from the network after which the line counts as lost
constexpr u16 SILENCE_LIMIT = 8'000;

// Q bits are sent as ones if the TE doesn't support them
constexpr u8 Q_IDLE = 0xf;

// longest time in state G4
constexpr u16 G4_LIMIT = FRAME_RATE * 32 / 1000;

constexpr unsigned MULTIFRAME = 20;

constexpr u8 CI_DR = 0x0;
constexpr u8 CI_TIM = 0x0;
constexpr u8 CI_RES = 0x1;
constexpr u8 CI_TM1 = 0x2;
constexpr u8 CI_TM2 = 0x3;
constexpr u8 CI_RSY = 0x4;
constexpr u8 CI_AR = 0x8;
constexpr u8 CI_ARL = 0xa;
constexpr u8 CI_AI = 0xc;
constexpr u8 CI_AIL = 0xe;
constexpr u8 CI_DC = 0xf;
constexpr u8 CI_DI = 0xf;

constexpr u8 ID_V34 = 0x42;

// bits of the configuration, loop-back and IOM-2 channel registers
constexpr u8 CONFIG_MFD = 0x80;
constexpr u8 CONFIG_LP = 0x10;
constexpr u8 CONFIG_SQM = 0x08;
constexpr u8 LOOP_SB1 = 0x40;
constexpr u8 LOOP_SB2 = 0x20;
constexpr u8 LOOP_SC = 0x10;
constexpr u8 LOOP_IB1 = 0x08;
constexpr u8 LOOP_IB2 = 0x04;
constexpr u8 LOOP_IB12 = 0x01;
constexpr u8 LOOP_DEFAULT = 0x02;
constexpr u8 CHANNEL_CIH = 0x01;

} // anonymous namespace


isdn_nt1_device::isdn_nt1_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ISDN_NT1, tag, owner, clock),
	m_bitbanger(*this, "link"),
	m_info_callback(*this),
	m_frame_timer(nullptr),
	m_started(false),
	m_rx_shift(0),
	m_rx_count(0)
{
}

void isdn_nt1_device::device_add_mconfig(machine_config &config)
{
	BITBANGER(config, m_bitbanger);
}

void isdn_nt1_device::device_start()
{
	m_frame_timer = timer_alloc(FUNC(isdn_nt1_device::frame), this);
	m_info_in = INFO_0;
	m_info_out = INFO_0;

	save_item(NAME(m_state));
	save_item(NAME(m_info_in));
	save_item(NAME(m_info_out));
	save_item(NAME(m_ci_in));
	save_item(NAME(m_ci_last));
	save_item(NAME(m_ci_out));
	save_item(NAME(m_b_in));
	save_item(NAME(m_b_out));
	save_item(NAME(m_d_in));
	save_item(NAME(m_d_in_count));
	save_item(NAME(m_d_out));
	save_item(NAME(m_d_out_count));
	save_item(NAME(m_e));
	save_item(NAME(m_g4_frames));
	save_item(NAME(m_arl));
	save_item(NAME(m_b_loop));
	save_item(NAME(m_regs));
	save_item(NAME(m_mf_frame));
	save_item(NAME(m_s1));
	save_item(NAME(m_s2));
	save_item(NAME(m_s1_next));
	save_item(NAME(m_s2_next));
	save_item(NAME(m_q_shift));
	save_item(NAME(m_q));
	save_item(NAME(m_mon_last));
	save_item(NAME(m_mon_rx_state));
	save_item(NAME(m_mon_rx_count));
	save_item(NAME(m_mon_rx_data));
	save_item(NAME(m_mon_tx_state));
	save_item(NAME(m_mon_tx_data));
	save_item(NAME(m_mon_tx_count));
	save_item(NAME(m_mon_tx_index));
	save_item(NAME(m_mon_tx_frames));
	save_item(NAME(m_mon_mr_off));
	save_item(NAME(m_q_pending));
	save_item(NAME(m_response_pending));
	save_item(NAME(m_response));
	save_item(NAME(m_mon_rx_gap));
	save_item(NAME(m_mon_tx_acknowledge));
	save_item(NAME(m_mr_in));
	save_item(NAME(m_silence));
	save_item(NAME(m_tx));
	save_item(NAME(m_tx_frame));
}

void isdn_nt1_device::device_reset()
{
	m_ci_in = CI_DC;
	m_ci_last = CI_DC;
	std::fill(std::begin(m_b_in), std::end(m_b_in), 0xff);
	std::fill(std::begin(m_b_out), std::end(m_b_out), 0xff);
	std::fill(std::begin(m_b_loop), std::end(m_b_loop), 0xff);
	m_d_in = 0;
	m_d_in_count = 0;
	m_d_out = 0;
	m_d_out_count = 0;
	m_e = 1;
	m_silence = SILENCE_LIMIT;
	std::fill(std::begin(m_tx), std::end(m_tx), 0xff);
	m_tx_frame = 0;
	m_arl = false;
	m_g4_frames = 0;
	m_mon_last = 0xff;
	m_mon_rx_state = MON_IDLE;
	m_mon_rx_count = 0;
	m_mon_rx_data = 0;
	m_mon_rx_gap = 0;
	m_mon_tx_acknowledge = false;
	m_mr_in = false;
	m_mon_tx_state = MON_IDLE;
	m_mon_tx_data[0] = m_mon_tx_data[1] = 0xff;
	m_mon_tx_count = 0;
	m_mon_tx_index = 0;
	m_mon_tx_frames = 0;
	m_mon_mr_off = 0;
	reset_registers();
	set_state(STATE_G1);

	const attotime period = attotime::from_hz(FRAME_RATE);
	m_frame_timer->adjust(period, 0, period);
}

void isdn_nt1_device::device_post_load()
{
	// the octets that the other end has sent are in step with the connection, not with the state
	m_rx.clear();
	m_started = false;
}


//-------------------------------------------------
//  S interface
//-------------------------------------------------

void isdn_nt1_device::info_w(u8 info)
{
	if (m_info_in != info)
	{
		LOG("INFO %u from TE\n", info);
		m_info_in = info;
	}
}

u8 isdn_nt1_device::dch_r()
{
	u8 data = 1;
	if (m_state == STATE_G3 && m_d_in_count)
		data = BIT(m_d_in, --m_d_in_count);
	else if (m_state != STATE_G3)
		data = 0;

	if (loop2())
		d_to_network(data);

	return data | (m_e << 1);
}

void isdn_nt1_device::dch_w(u8 data)
{
	if (!loop2())
		d_to_network(BIT(data, 0));
}

void isdn_nt1_device::d_to_network(u8 bit)
{
	m_e = bit;
	if (m_state == STATE_G3 && m_d_out_count < 8)
	{
		m_d_out = (m_d_out << 1) | bit;
		m_d_out_count++;
	}
}

u8 isdn_nt1_device::bch_r(offs_t offset)
{
	offset &= 1;
	if (m_state != STATE_G3)
		return 0x00;

	// loops of data from the TE
	if (m_regs[REG_LOOP] & (offset ? LOOP_IB2 : LOOP_IB1))
		return m_b_loop[offset ^ ((m_regs[REG_LOOP] & LOOP_IB12) ? 1 : 0)];

	return m_b_in[offset];
}

void isdn_nt1_device::bch_w(offs_t offset, u8 data)
{
	m_b_out[offset & 1] = data;
	m_b_loop[offset & 1] = data;
}

u8 isdn_nt1_device::mf_r()
{
	if (m_regs[REG_CONFIG] & CONFIG_MFD)
		return 0;

	if (++m_mf_frame >= MULTIFRAME)
	{
		m_mf_frame = 0;
		m_s1 = m_s1_next;
		m_s2 = m_s2_next;
	}

	const unsigned position = m_mf_frame % 5;
	const unsigned bit = 3 - m_mf_frame / 5;
	u8 s = 0;
	if (position == 0)
		s = BIT(m_s1, bit);
	else if (position == 1)
		s = BIT(m_s2, bit);

	return (position == 0 ? 0x01 : 0x00) | (m_mf_frame == 0 ? 0x02 : 0x00) | (s << 2);
}

void isdn_nt1_device::fa_w(int state)
{
	if ((m_regs[REG_CONFIG] & CONFIG_MFD) || (m_mf_frame % 5) != 0)
		return;

	m_q_shift = ((m_q_shift << 1) | (state ? 1 : 0)) & 0x0f;
	if (m_mf_frame == MULTIFRAME - 5 && !m_q_pending && (m_q != m_q_shift || (m_regs[REG_CONFIG] & CONFIG_SQM)))
	{
		m_q = m_q_shift;
		m_q_pending = true;
	}
}


//-------------------------------------------------
//  activation
//-------------------------------------------------

void isdn_nt1_device::set_state(u8 state)
{
	static constexpr struct { u8 info, ci; } OUTPUT[] =
	{
		{ INFO_0, CI_TIM },
		{ INFO_UNFRAMED, CI_TIM },
		{ INFO_0, CI_DI },
		{ INFO_0, CI_AR },
		{ INFO_2, CI_AR },
		{ INFO_2, CI_AI },
		{ INFO_4, CI_AI },
		{ INFO_2, CI_RSY },
		{ INFO_2, CI_RSY },
		{ INFO_0, CI_TIM },
		{ INFO_0, CI_DI }
	};

	LOG("state %u\n", state);
	m_state = state;
	m_ci_out = OUTPUT[state].ci;
	m_info_out = OUTPUT[state].info;
	m_g4_frames = 0;
	m_info_callback((loop2() && (m_regs[REG_CONFIG] & CONFIG_LP)) ? INFO_0 : m_info_out);
}

bool isdn_nt1_device::ard() const
{
	return m_ci_in == CI_AR || m_ci_in == CI_ARL;
}

bool isdn_nt1_device::aid() const
{
	return m_ci_in == CI_AI || m_ci_in == CI_AIL;
}

bool isdn_nt1_device::loop2() const
{
	return m_arl || (m_state == STATE_G3 && (m_ci_in == CI_AIL || (m_regs[REG_LOOP] & LOOP_SC)));
}

void isdn_nt1_device::update_state()
{
	const bool old_loop = loop2();
	const u8 old = m_state;
	u8 state = old;

	// what is sent is received in loop 2
	const bool info_3 = old_loop || m_info_in == INFO_3;

	switch (m_ci_in)
	{
	case CI_RES:
		state = STATE_RESET;
		break;

	case CI_TM1:
	case CI_TM2:
		state = STATE_TEST;
		break;

	case CI_DR:
		if (state != STATE_G4_WAIT)
			state = STATE_G4;
		break;
	}

	if (m_ci_in != CI_ARL && m_ci_in != CI_AIL)
		m_arl = false;

	switch (state)
	{
	case STATE_RESET:
	case STATE_TEST:
		if (m_ci_in == CI_DC)
			state = STATE_G1;
		break;

	case STATE_G1:
	case STATE_G1_REQUEST:
	case STATE_G4_WAIT:
	case STATE_G4:
		if (ard())
		{
			m_arl = m_ci_in == CI_ARL;
			state = STATE_G2;
		}
		else if (state == STATE_G4 && old == STATE_G4 && (m_info_in == INFO_0 || ++m_g4_frames >= G4_LIMIT))
			state = STATE_G4_WAIT;
		else if (state == STATE_G4_WAIT && m_ci_in == CI_DC)
			state = STATE_G1;
		else if (state == STATE_G1 && m_info_in != INFO_0)
			state = STATE_G1_REQUEST;
		break;

	case STATE_G2:
		if (info_3)
			state = STATE_G2_WAIT;
		break;

	case STATE_G2_WAIT:
	case STATE_G3:
	case STATE_G2_LOST:
		if (m_ci_in == CI_RSY)
			state = STATE_G3_LOST;
		else if (!info_3)
			state = STATE_G2_LOST;
		else if (state == STATE_G2_LOST)
			state = STATE_G2_WAIT;
		else if (aid())
			state = STATE_G3;
		else if (ard())
			state = STATE_G2_WAIT;
		break;

	case STATE_G3_LOST:
		if (ard() || aid())
			state = STATE_G2_LOST;
		break;
	}

	if (state != old || loop2() != old_loop)
	{
		if (state == STATE_RESET && old != STATE_RESET)
			reset_registers();
		if (state != old)
			set_state(state);
		else
			m_info_callback((loop2() && (m_regs[REG_CONFIG] & CONFIG_LP)) ? INFO_0 : m_info_out);
	}
}


//-------------------------------------------------
//  monitor channel
//-------------------------------------------------

void isdn_nt1_device::reset_registers()
{
	std::fill(std::begin(m_regs), std::end(m_regs), 0x00);
	m_regs[REG_ID] = ID_V34;
	m_regs[REG_LOOP] = LOOP_DEFAULT;
	m_mf_frame = MULTIFRAME - 1;
	m_s1 = m_s1_next = 0;
	m_s2 = m_s2_next = 0;
	m_q_shift = m_q = Q_IDLE;
	m_q_pending = false;
	m_response_pending = false;
	m_response = 0;
}

void isdn_nt1_device::mon_receive(u8 data, bool mx)
{
	// an octet is valid when it is in two frames
	const bool valid = mx && data == m_mon_last;
	m_mon_last = data;

	switch (m_mon_rx_state)
	{
	case MON_IDLE:
	case MON_GAP:
		if (valid)
		{
			m_mon_rx_state = MON_BYTE;
			mon_command(data);
		}
		else if (!mx && ++m_mon_rx_gap == 2)
		{
			// end of message
			m_mon_rx_state = MON_IDLE;
			m_mon_rx_count = 0;
		}
		break;

	case MON_BYTE:
		if (!mx)
		{
			m_mon_rx_state = MON_GAP;
			m_mon_rx_gap = 1;
		}
		break;
	}
	if (m_mon_rx_state == MON_IDLE)
		m_mon_rx_gap = 0;
}

void isdn_nt1_device::mon_command(u8 data)
{
	if (m_mon_rx_count == 0)
	{
		m_mon_rx_data = data;
		switch (data >> 4)
		{
		case 1:
			m_s1_next = data & 0x0f;
			break;

		case 2:
			if (m_regs[REG_CONFIG] & CONFIG_SQM)
				m_s2_next = data & 0x0f;
			break;
		}
	}
	else if (m_mon_rx_count == 1 && (m_mon_rx_data >> 4) == 8)
	{
		const u8 reg = m_mon_rx_data & 0x0f;
		if (reg == 0)
		{
			if (data < REG_COUNT)
			{
				m_response = data;
				m_response_pending = true;
			}
		}
		else if (reg < REG_COUNT)
		{
			LOG("register %u = %02x\n", reg, data);
			m_regs[reg] = data;
			if (reg == REG_SM_CI && (m_regs[REG_CHANNEL] & CHANNEL_CIH))
				m_ci_in = data >> 4;
		}
	}
	if (m_mon_rx_count < 0xff)
		m_mon_rx_count++;
}

u8 isdn_nt1_device::mon_register(u8 reg) const
{
	switch (reg)
	{
	case REG_CONFIG:
		return m_regs[reg] & ~CONFIG_MFD; // no multiframe is detected by an NT

	case REG_SM_CI:
		return (m_ci_out << 4) | (m_regs[reg] & 0x0f);

	case REG_MAI:
		return m_regs[reg] & 0xf0; // nothing is connected to the inputs

	default:
		return m_regs[reg];
	}
}

u8 isdn_nt1_device::mon_transmit(bool mr, u8 &data)
{
	m_mon_mr_off = mr ? 0 : std::min(m_mon_mr_off + 1, 2);

	switch (m_mon_tx_state)
	{
	case MON_IDLE:
		if (m_mon_mr_off < 2)
			break;
		if (m_q_pending)
		{
			m_mon_tx_data[0] = 0x10 | m_q;
			m_mon_tx_count = 1;
			m_q_pending = false;
		}
		else if (m_response_pending)
		{
			m_mon_tx_data[0] = 0x80 | m_response;
			m_mon_tx_data[1] = mon_register(m_response);
			m_mon_tx_count = 2;
			m_response_pending = false;
		}
		else
			break;
		m_mon_tx_index = 0;
		m_mon_tx_state = MON_BYTE;
		break;

	case MON_GAP:
		m_mon_tx_state = MON_BYTE;
		break;

	case MON_BYTE:
		if (m_mon_tx_index != 0 && m_mon_mr_off == 2)
		{
			// the message is aborted
			m_mon_tx_state = MON_END;
			m_mon_tx_frames = 0;
		}
		else if (mr && (m_mon_tx_index == 0 || m_mon_tx_acknowledge))
		{
			m_mon_tx_acknowledge = false;
			if (++m_mon_tx_index == m_mon_tx_count)
			{
				m_mon_tx_state = MON_END;
				m_mon_tx_frames = 0;
			}
			else
				m_mon_tx_state = MON_GAP;
		}
		else if (!mr && m_mon_tx_index != 0)
			m_mon_tx_acknowledge = true;
		break;

	case MON_END:
		if (++m_mon_tx_frames == 2)
			m_mon_tx_state = MON_IDLE;
		break;
	}

	u8 handshake = 0x03;
	if (m_mon_tx_state == MON_BYTE || m_mon_tx_state == MON_GAP)
		data = m_mon_tx_data[m_mon_tx_index];
	if (m_mon_tx_state == MON_BYTE)
		handshake &= ~0x01;
	if (m_mon_rx_state == MON_BYTE)
		handshake &= ~0x02;
	return handshake;
}


//-------------------------------------------------
//  network
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(isdn_nt1_device::frame)
{
	receive();
	update_state();
	transmit();
}

void isdn_nt1_device::receive()
{
	if (m_tx_frame == 0)
	{
		u8 data[4096];
		u32 count;
		while ((count = m_bitbanger->input(data, sizeof(data))) != 0)
		{
			for (u32 i = 0; i < count; i++)
			{
				m_rx_shift = (m_rx_shift << 8) | data[i];
				if (++m_rx_count == FRAME_OCTETS)
				{
					m_rx_count = 0;
					m_rx.push_back(m_rx_shift);
				}
			}
			if (count < sizeof(data))
				break;
		}
		if (m_rx.size() > BUFFER_LIMIT)
			m_rx.erase(m_rx.begin(), m_rx.end() - BUFFER_START);
	}

	if (m_rx.size() >= BUFFER_START)
		m_started = true;
	else if (m_rx.empty())
		m_started = false;

	if (m_started)
	{
		const u32 data = m_rx.front();
		m_rx.pop_front();
		m_silence = 0;

		m_b_in[0] = data >> 24;
		m_b_in[1] = data >> 16;
		if (m_d_in_count <= 6)
		{
			m_d_in = (m_d_in << 2) | BIT(data, 6, 2);
			m_d_in_count += 2;
		}

		// a code is valid when it is in two frames
		const u8 ci = BIT(data, 2, 4);
		if (ci == m_ci_last && !(m_regs[REG_CHANNEL] & CHANNEL_CIH))
			m_ci_in = ci;
		m_ci_last = ci;

		mon_receive(data >> 8, !BIT(data, 0));
		m_mr_in = !BIT(data, 1);
	}
	else
	{
		m_b_in[0] = m_b_in[1] = 0xff;
		if (m_silence < SILENCE_LIMIT)
			m_silence++;
		else
			m_ci_in = (m_state >= STATE_G2 && m_state <= STATE_G4) ? CI_DR : CI_DC;
		m_mr_in = false;
	}

	// the bits of a deactivated channel are not for the next activation
	if (m_state != STATE_G3)
	{
		m_d_in_count = 0;
		m_d_out_count = 0;
	}
}

void isdn_nt1_device::transmit()
{
	u8 *const data = &m_tx[m_tx_frame * FRAME_OCTETS];
	const bool active = m_state == STATE_G3;

	for (unsigned i = 0; i < 2; i++)
	{
		const bool loop = loop2() || (m_regs[REG_LOOP] & (i ? LOOP_SB2 : LOOP_SB1));
		data[i] = !active ? 0xff : loop ? m_b_in[i] : m_b_out[i];
	}
	data[2] = 0xff;
	const u8 handshake = mon_transmit(m_mr_in, data[2]);

	// a TE that has no connection to a B-channel sends binary 1
	m_b_out[0] = m_b_out[1] = 0xff;

	u8 d = 3;
	if (m_d_out_count >= 2)
	{
		m_d_out_count -= 2;
		d = BIT(m_d_out, m_d_out_count, 2);
	}
	data[3] = (d << 6) | (m_ci_out << 2) | handshake;

	if (++m_tx_frame == BLOCK_FRAMES)
	{
		m_tx_frame = 0;
		if (m_bitbanger->exists())
			m_bitbanger->fwrite(m_tx, sizeof(m_tx));
	}
}
