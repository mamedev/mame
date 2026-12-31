// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/***************************************************************************

    Atmel AT91 Timer Counter

    Integrated in the AT91SAM microcontrollers, three 16-bit channels.
    Follows the TC chapter of the AT91SAM7SE512/256/32 datasheet (doc6222).

    Capture mode with the internal clocks and RC compare trigger is emulated.

    TODO:
    - waveform mode, RA/RB, external clocks and triggers, TIOA/TIOB
    - TIMER_CLOCK5 is the slow clock instead of MCK / 1024 in some families

***************************************************************************/

#include "emu.h"
#include "atmel_arm_tc.h"

#include <algorithm>

#define LOG_UNHANDLED   (1U << 1)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGUNHANDLED(...)   LOGMASKED(LOG_UNHANDLED, __VA_ARGS__)


DEFINE_DEVICE_TYPE(AT91_TC, at91_tc_device, "at91_tc", "Atmel AT91 Timer Counter")


at91_tc_device::at91_tc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, AT91_TC, tag, owner, clock),
	m_irq_cb(*this)
{
}

void at91_tc_device::regs_map(address_map &map)
{
	map(0x00, 0x3f).m(*this, FUNC(at91_tc_device::channel_map<0>));
	map(0x40, 0x7f).m(*this, FUNC(at91_tc_device::channel_map<1>));
	map(0x80, 0xbf).m(*this, FUNC(at91_tc_device::channel_map<2>));
	map(0xc0, 0xc3).w(FUNC(at91_tc_device::bcr_w));
	map(0xc4, 0xc7).nopw(); // TODO: TC_BMR external clock selection
}

template <u32 N>
void at91_tc_device::channel_map(address_map &map)
{
	map(0x00, 0x03).w(FUNC(at91_tc_device::ccr_w<N>));
	map(0x04, 0x07).rw(FUNC(at91_tc_device::cmr_r<N>), FUNC(at91_tc_device::cmr_w<N>));
	map(0x10, 0x13).r(FUNC(at91_tc_device::cv_r<N>));
	map(0x10, 0x1b).nopw(); // TC_CV is read-only, TC_RA/TC_RB are read-only in capture mode
	map(0x1c, 0x1f).rw(FUNC(at91_tc_device::rc_r<N>), FUNC(at91_tc_device::rc_w<N>));
	map(0x20, 0x23).r(FUNC(at91_tc_device::sr_r<N>));
	map(0x24, 0x27).w(FUNC(at91_tc_device::ier_w<N>));
	map(0x28, 0x2b).w(FUNC(at91_tc_device::idr_w<N>));
	map(0x2c, 0x2f).r(FUNC(at91_tc_device::imr_r<N>));
}


void at91_tc_device::device_start()
{
	m_timer[0] = timer_alloc(FUNC(at91_tc_device::tick<0>), this);
	m_timer[1] = timer_alloc(FUNC(at91_tc_device::tick<1>), this);
	m_timer[2] = timer_alloc(FUNC(at91_tc_device::tick<2>), this);

	save_item(NAME(m_cmr));
	save_item(NAME(m_rc));
	save_item(NAME(m_sr));
	save_item(NAME(m_imr));
	save_item(NAME(m_count));
	save_item(NAME(m_last));
	save_item(NAME(m_target));
	save_item(NAME(m_clken));
	save_item(NAME(m_running));
}

void at91_tc_device::device_reset()
{
	for (u32 ch = 0; ch < 3; ++ch)
	{
		m_timer[ch]->adjust(attotime::never);
		m_cmr[ch] = 0;
		m_rc[ch] = 0;
		m_sr[ch] = 0;
		m_imr[ch] = 0;
		m_count[ch] = 0;
		m_last[ch] = 0;
		m_target[ch] = 0;
		m_clken[ch] = false;
		m_running[ch] = false;

		update_irq(ch);
	}
}


u32 at91_tc_device::divider(u32 ch) const
{
	// TIMER_CLOCK1 to TIMER_CLOCK5, external clocks are not supported
	static constexpr u32 DIVIDERS[8] = { 2, 8, 32, 128, 1024, 0, 0, 0 };

	return DIVIDERS[m_cmr[ch] & 7];
}

u64 at91_tc_device::edge(u32 ch) const
{
	// index of the last selected clock edge, counted from the free-running
	// MCK prescaler; only valid while a supported clock is selected
	return attotime_to_clocks(machine().time()) / divider(ch);
}

u16 at91_tc_device::counter(u32 ch) const
{
	if (m_clken[ch] && m_running[ch] && divider(ch))
	{
		u64 const now = edge(ch);

		if (now > m_last[ch])
			return m_count[ch] + (now - m_last[ch]);
	}

	return m_count[ch];
}

void at91_tc_device::sync(u32 ch)
{
	// account for the clock edges up to now, keeping the prescaler phase
	if (divider(ch))
	{
		m_count[ch] = counter(ch);
		m_last[ch] = std::max(m_last[ch], edge(ch));
	}
}

void at91_tc_device::trigger(u32 ch)
{
	m_count[ch] = 0;

	if (m_clken[ch])
		m_running[ch] = true;
}

void at91_tc_device::schedule(u32 ch)
{
	u32 const div = divider(ch);

	if (!m_clken[ch] || !m_running[ch] || !div)
	{
		m_timer[ch]->adjust(attotime::never);

		return;
	}

	// schedule the next RC compare or 16-bit overflow, not every counter tick
	u32 ticks = 0x1'0000 - m_count[ch];
	u32 const compare = u16(m_rc[ch] - m_count[ch]);

	if (compare)
		ticks = std::min(ticks, compare);

	m_target[ch] = m_last[ch] + ticks;

	attotime const when = clocks_to_attotime(m_target[ch] * div);
	attotime const now = machine().time();
	m_timer[ch]->adjust((when > now) ? (when - now) : attotime::zero);
}

void at91_tc_device::update_irq(u32 ch)
{
	// level-sensitive request, cleared by reading TC_SR
	m_irq_cb[ch]((m_sr[ch] & m_imr[ch]) ? ASSERT_LINE : CLEAR_LINE);
}

template <u32 N>
TIMER_CALLBACK_MEMBER(at91_tc_device::tick)
{
	m_count[N] += m_target[N] - m_last[N];
	m_last[N] = m_target[N];

	if (!m_count[N])
		m_sr[N] |= 0x01; // COVFS

	if (m_count[N] == m_rc[N])
	{
		m_sr[N] |= 0x10; // CPCS

		if (BIT(m_cmr[N], 14))
			m_count[N] = 0; // CPCTRG
	}

	schedule(N);

	update_irq(N);
}

template <u32 N>
void at91_tc_device::ccr_w(offs_t offset, u32 data, u32 mem_mask)
{
	data &= mem_mask;

	// a command without CLKEN, CLKDIS or SWTRG changes nothing
	if (!(data & 7))
		return;

	sync(N);

	// CLKDIS has priority over CLKEN
	if (BIT(data, 1))
		m_clken[N] = false;
	else if (BIT(data, 0))
		m_clken[N] = true;

	if (BIT(data, 2)) // SWTRG
		trigger(N);

	schedule(N);
}

template <u32 N>
u32 at91_tc_device::cmr_r()
{
	return m_cmr[N];
}

template <u32 N>
void at91_tc_device::cmr_w(offs_t offset, u32 data, u32 mem_mask)
{
	sync(N);
	u32 const old_divider = divider(N);
	COMBINE_DATA(&m_cmr[N]);

	// count the edges of a newly selected clock from now
	if (divider(N) && (divider(N) != old_divider))
		m_last[N] = edge(N);

	if (BIT(m_cmr[N], 15))
		LOGUNHANDLED("%s: TC%u waveform mode not supported\n", machine().describe_context(), N);

	if (!divider(N))
		LOGUNHANDLED("%s: TC%u clock %u not supported\n", machine().describe_context(), N, m_cmr[N] & 7);

	schedule(N);
}

template <u32 N>
u32 at91_tc_device::cv_r()
{
	return counter(N);
}

template <u32 N>
u32 at91_tc_device::rc_r()
{
	return m_rc[N];
}

template <u32 N>
void at91_tc_device::rc_w(offs_t offset, u32 data, u32 mem_mask)
{
	sync(N);
	mem_mask &= 0xffff;
	COMBINE_DATA(&m_rc[N]);

	schedule(N);
}

template <u32 N>
u32 at91_tc_device::sr_r()
{
	// event bits are cleared on read
	u32 const result = m_sr[N] | (m_clken[N] ? 0x1'0000 : 0); // CLKSTA

	if (!machine().side_effects_disabled())
	{
		m_sr[N] = 0;
		update_irq(N);
	}

	return result;
}

template <u32 N>
void at91_tc_device::ier_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_imr[N] |= data & mem_mask & 0xff;

	update_irq(N);
}

template <u32 N>
void at91_tc_device::idr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_imr[N] &= ~(data & mem_mask & 0xff);

	update_irq(N);
}

template <u32 N>
u32 at91_tc_device::imr_r()
{
	return m_imr[N];
}

void at91_tc_device::bcr_w(u32 data)
{
	if (BIT(data, 0)) // SYNC: software trigger on all channels
	{
		for (u32 ch = 0; ch < 3; ++ch)
		{
			sync(ch);
			trigger(ch);
			schedule(ch);
		}
	}
}
