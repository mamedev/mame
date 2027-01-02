// license:BSD-3-Clause
// copyright-holders:
// Cave CV2000XP Rev. 2.0 cabinet I/O (serial high-level emulation)
// Only the features needed by Deathsmiles II have been implemented.

#include "emu.h"
#include "cavepc_jvs.h"

#include <algorithm>
#include <iterator>

DEFINE_DEVICE_TYPE(CAVEPC_JVS, cavepc_jvs_device, "cavepc_jvs", "Cave CV2000XP Rev. 2.0 cabinet controller")

cavepc_jvs_device::cavepc_jvs_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, CAVEPC_JVS, tag, owner, clock)
	, m_switches(*this, 0)
	, m_coin_count(0)
	, m_coin_active(false)
{
}

void cavepc_jvs_device::device_start()
{
	save_item(NAME(m_serial_count));
	save_item(NAME(m_command_bytes));
	save_item(NAME(m_request));
	save_item(NAME(m_reply));
	save_item(NAME(m_reply_length));
	save_item(NAME(m_reply_pos));
	save_item(NAME(m_coin_count));
	save_item(NAME(m_coin_active));
	save_item(NAME(m_reporting));
	save_item(NAME(m_next_sample));
}

void cavepc_jvs_device::device_reset()
{
	serial_reset(1);
}

// Resetting the serial adapter must not discard a physical coin edge.
void cavepc_jvs_device::serial_reset(int state)
{
	if (state)
	{
		m_serial_count = 0;
		std::fill_n(m_request, std::size(m_request), 0);
		std::fill_n(m_reply, std::size(m_reply), 0);
		m_command_bytes = m_reply_length = m_reply_pos = 0;
		m_reporting = false;
		m_next_sample = attotime::zero;
	}
}

void cavepc_jvs_device::dtr_w(int state)
{
	// The start and stop commands can override DTR after the line changes.
	m_reply_length = m_reply_pos = m_command_bytes = 0;
	m_reporting = bool(state);
	m_next_sample = machine().time() + attotime::from_msec(8);
}

// Keep coin edges until the next report. An input may be pressed
// and released between two USB polls, or held across many polls.
INPUT_CHANGED_MEMBER(cavepc_jvs_device::coin_changed)
{
	if (newval && !m_coin_active && m_coin_count != 0xffff)
		++m_coin_count;
	m_coin_active = bool(newval);
}

// CV2000XP serial protocol observed in the installed game's input
// driver. Reports are a byte stream, independent of USB packet size.
// P is the cabinet, Q/R the two players and S a coin event.
// Q high byte bits 1/0 fire left/right. Low byte bit 7 uses a bomb.
// The remaining inputs, report interval and the response to @ are
// provisional. No controller firmware dump is available.
void cavepc_jvs_device::report(u8 code, u8 hi, u8 lo)
{
	m_reply[m_reply_length++] = code;
	m_reply[m_reply_length++] = hi;
	m_reply[m_reply_length++] = lo;
	// The original game reads four bytes at a time. This byte refreshes
	// its 6000 ms watchdog, including on idle P/Q/R reports. A separate
	// one-byte heartbeat would shift the following reports out of phase.
	m_reply[m_reply_length++] = '!';
}

void cavepc_jvs_device::sample_switches()
{
	const u32 input = m_switches();
	m_reply_length = m_reply_pos = 0;
	report('P', BIT(input, 17) ? 0x80 : 0, 0);
	report('Q', u8(input), BIT(input, 18) ? 0x80 : 0);
	report('R', u8(input >> 8), BIT(input, 19) ? 0x80 : 0);
	// Unlike P/Q/R, S is an event. Do not send it while idle.
	if (m_coin_count)
	{
		report('S', 0, 0);
		--m_coin_count;
	}
	m_next_sample = machine().time() + attotime::from_msec(8);
}

void cavepc_jvs_device::write(u8 data)
{
	if (!m_command_bytes && data != '@' && data != '&' && data != '+')
		return;
	m_request[m_command_bytes++] = data;
	const bool block = m_request[0] == '+';
	if (m_command_bytes < (block ? std::size(m_request) : 4))
		return;
	m_command_bytes = 0;
	if (block)
	{
		// A separate 64-byte block transfer uses a four-byte header
		// and a trailer. Its semantics have not yet been established.
		if (m_serial_count++ < 16)
			logerror("CV2000XP: unhandled block %02x\n", m_request[3]);
		return;
	}
	if (m_request[1] != '*' || m_request[2] != '*' || m_request[3] != '*')
		return;
	m_reply_pos = m_reply_length = 0;
	m_reporting = m_request[0] == '&';
	if (m_reporting)
	{
		// Original deathsm2 CV2000XP board serial, returned on COM3 without a terminator.
		static constexpr char SERIAL_REPLY[] = "&50237576";
		m_reply_length = std::size(SERIAL_REPLY) - 1;
		std::copy_n(SERIAL_REPLY, m_reply_length, m_reply);
		m_next_sample = machine().time() + attotime::from_msec(8);
	}
	else
		report('!', 0, 0);
}

u32 cavepc_jvs_device::read(u8 *data, u32 length)
{
	if (m_reply_pos == m_reply_length && m_reporting && machine().time() >= m_next_sample)
		sample_switches();
	if (m_reply_pos == m_reply_length)
		return 0;
	const u32 actual = std::min<u32>(length, m_reply_length - m_reply_pos);
	std::copy_n(m_reply + m_reply_pos, actual, data);
	m_reply_pos += actual;
	return actual;
}
