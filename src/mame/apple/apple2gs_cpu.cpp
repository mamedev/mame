// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*********************************************************************

    apple2gs_cpu.cpp - Apple IIgs 65C816 as clocked by the FPI/CYA

	This wrapper for the W65816 device is clocked by the IIgs 14M
	clock and counts every bus cycle, with the bus transfer on the
	last clock of the cycle.

	Accelerator cards supply their own clock, and those interactions
	are approximated.  Correct modeling of the TransWarp GS and ZipGS
	are for future work.

*********************************************************************/

#include "emu.h"
#include "apple2gs_cpu.h"

#include <algorithm>
#include <utility>

DEFINE_DEVICE_TYPE(APPLE2GS_CPU, apple2gs_cpu_device, "apple2gs_cpu", "Apple IIgs W65C816 and FPI clocking")

apple2gs_cpu_device::apple2gs_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	w65816_device(mconfig, APPLE2GS_CPU, tag, owner, clock),
	m_cycle_type(*this),
	m_tick_clock(0),
	m_tick_attos(0),
	m_tick_per_second(0),
	m_tick_remainder(0),
	m_tick_base(0),
	m_run_end(0),
	m_refresh(0),
	m_deadline(0),
	m_slow_step(0),
	m_slow_counter(0),
	m_pending(false),
	m_slow(false),
	m_exact(true),
	m_scaled(false),
	m_running(false)
{
	std::fill(std::begin(m_bank_type), std::end(m_bank_type), u8(CYCLE_ASK));
}

void apple2gs_cpu_device::device_start()
{
	m_cycle_type.resolve_safe(u8(CYCLE_FAST));

	m_mintf = std::make_unique<mi_fpi>(*this);
	w65816_device::device_start();

	m_tick_clock = unscaled_clock();
	m_tick_attos = HZ_TO_ATTOSECONDS(m_tick_clock);
	m_tick_per_second = ATTOSECONDS_PER_SECOND / m_tick_attos;
	m_tick_remainder = ATTOSECONDS_PER_SECOND % m_tick_attos;

	save_item(NAME(m_bank_type));
	save_item(NAME(m_tick_base));
	save_item(NAME(m_refresh));
	save_item(NAME(m_deadline));
	save_item(NAME(m_slow_step));
	save_item(NAME(m_slow_counter));
	save_item(NAME(m_pending));
	save_item(NAME(m_slow));
	save_item(NAME(m_exact));
	save_item(NAME(m_scaled));
}

void apple2gs_cpu_device::device_reset()
{
	w65816_device::device_reset();

	m_pending = false;
	anchor_ticks();
}

// also called for a state load, which must keep the cycle that was under way
void apple2gs_cpu_device::device_clock_changed()
{
	const bool exact = (unscaled_clock() == m_tick_clock);
	const bool scaled = (clock() != unscaled_clock());
	if ((exact != m_exact) || (scaled != m_scaled))
	{
		m_exact = exact;
		m_scaled = scaled;
		m_pending = false;
		if (m_exact && !m_scaled)
		{
			anchor_ticks();
		}
	}
}

u32 apple2gs_cpu_device::execute_min_cycles() const noexcept
{
	// a fast bus cycle, or one clock of an accelerator
	return (unscaled_clock() == m_tick_clock) ? 5 : 1;
}

u32 apple2gs_cpu_device::execute_max_cycles() const noexcept
{
	// the longest instruction with every cycle on the Mega II side, the first one waiting out a long cycle
	const u32 cycles = w65816_device::execute_max_cycles();
	if (unscaled_clock() == m_tick_clock)
	{
		return (cycles * 14) + 15;
	}
	return cycles * (1 + ((m_slow_step + 0xffff) >> 16));
}

void apple2gs_cpu_device::execute_run()
{
	// the icount counts down to this, until something cuts the time slice short after a bus transfer
	m_run_end = m_tick_base + total_cycles() + m_icount;

	m_running = true;
	w65816_device::execute_run();
	m_running = false;
}

// the debugger's instruction hook is inside execute_run()
void apple2gs_cpu_device::state_import(const device_state_entry &entry)
{
	const bool running = std::exchange(m_running, false);
	w65816_device::state_import(entry);
	m_running = running;
}

// total_cycles() restarts on reset and counts something else on another clock
void apple2gs_cpu_device::anchor_ticks()
{
	m_tick_base = time_to_ticks(local_time()) - total_cycles();
	if (m_running)
	{
		m_run_end = m_tick_base + total_cycles() + m_icount;
	}
}

// the scheduler adds whole clock periods, so this divides by one rather than multiplying by the frequency
u64 apple2gs_cpu_device::time_to_ticks(const attotime &time) const
{
	const u64 seconds = time.seconds();
	return (seconds * m_tick_per_second) + (((seconds * m_tick_remainder) + time.attoseconds() + (m_tick_attos / 2)) / m_tick_attos);
}

// the first instant that time_to_ticks() gives a clock for
attotime apple2gs_cpu_device::tick_start(u64 tick) const
{
	if (tick == 0)
	{
		return attotime::zero;
	}

	const u64 seconds = tick / m_tick_per_second;
	return attotime(seconds_t(seconds), attoseconds_t((tick % m_tick_per_second) * m_tick_attos)) - attotime(0, attoseconds_t(seconds * m_tick_remainder) + (m_tick_attos / 2));
}

u64 apple2gs_cpu_device::ticks() const
{
	return (m_exact && !m_scaled && executing()) ? (m_tick_base + total_cycles()) : time_to_ticks(machine().time());
}

// how far a CPU access is into its Mega II cycle
u32 apple2gs_cpu_device::cycle_offset() const
{
	if (!m_exact || m_scaled)
	{
		return 0;
	}

	const u32 offset = ticks() % LINE_TICKS;
	return offset - cycle_start(cycle_at(offset));
}

// start and length of the first Mega II cycle at or after a clock
u64 apple2gs_cpu_device::megaii_sync(u64 tick, u32 &length)
{
	const u32 offset = tick % LINE_TICKS;
	const int cycle = (offset <= cycle_start(LONG_CYCLE)) ? ((offset + 13) / 14) : std::max<int>(LONG_CYCLE + 1, (offset + 11) / 14);

	length = cycle_ticks(cycle % LINE_CYCLES);
	return (tick - offset) + ((cycle == LINE_CYCLES) ? LINE_TICKS : cycle_start(cycle));
}

// returns the clock of the bus transfer for a cycle starting now
u64 apple2gs_cpu_device::schedule_cycle(u64 now, u8 type)
{
	// whatever the refresh counter asked for by now is done as this cycle starts
	const u64 count = (now + (REFRESH_TICKS - REFRESH_PHASE)) / REFRESH_TICKS;
	const bool refresh = (count != m_refresh);
	m_refresh = count;

	if (type == CYCLE_SLOW)
	{
		u32 length;
		return megaii_sync(now, length) + length - 1;
	}

	// only an access to the fast RAM has to wait for it
	return now + ((refresh && (type == CYCLE_RAM)) ? 9 : 4);
}

inline u8 apple2gs_cpu_device::cycle_type(offs_t address, bool write)
{
	const u8 type = m_bank_type[(address >> 16) & 0xff];
	return (type != CYCLE_ASK) ? type : m_cycle_type(address, write);
}

// returns true if the transfer has to wait for another time slice
inline bool apple2gs_cpu_device::begin_cycle(offs_t address, bool write)
{
	// the debugger moving the PC is not a bus cycle
	if (!m_running)
	{
		return false;
	}

	if (!m_exact)
	{
		if (!m_pending && (cycle_type(address, write) == CYCLE_SLOW))
		{
			m_slow_counter += m_slow_step;
			adjust_icount(-int(m_slow_counter >> 16));
			m_slow_counter &= 0xffff;
		}
		m_pending = true;
		return false;
	}

	const u64 now = m_run_end - m_icount;
	if (!m_pending)
	{
		m_deadline = schedule_cycle(now, m_slow ? u8(CYCLE_SLOW) : cycle_type(address, write));
		m_pending = true;
	}

	// wait as access_before_time() does, giving up the rest of a time slice that is too short
	if (m_deadline > now)
	{
		const s64 wait = m_deadline - now;
		if (m_icount <= wait)
		{
			defer_access();
			return true;
		}
		m_icount -= wait;
	}

	return false;
}

inline void apple2gs_cpu_device::end_cycle()
{
	// a device can still hold the transfer off, and it then goes ahead as soon as the CPU is back
	if (!access_to_be_redone_noclear())
	{
		m_pending = false;
	}
}

u8 apple2gs_cpu_device::mi_fpi::read(u32 adr)
{
	adr &= 0xffffff;
	if (m_cpu.begin_cycle(adr, false))
	{
		return 0;
	}

	const u8 data = m_program.read_interruptible(adr);
	m_cpu.end_cycle();
	return data;
}

u8 apple2gs_cpu_device::mi_fpi::read_sync(u32 adr)
{
	adr &= 0xffffff;
	if (m_cpu.begin_cycle(adr, false))
	{
		return 0;
	}

	const u8 data = m_csprogram.read_interruptible(adr);
	m_cpu.end_cycle();
	return data;
}

u8 apple2gs_cpu_device::mi_fpi::read_arg(u32 adr)
{
	adr &= 0xffffff;
	if (m_cpu.begin_cycle(adr, false))
	{
		return 0;
	}

	const u8 data = m_cprogram.read_interruptible(adr);
	m_cpu.end_cycle();
	return data;
}

u8 apple2gs_cpu_device::mi_fpi::read_vector(u16 adr)
{
	if (m_cpu.begin_cycle(adr | VECTOR_PULL, false))
	{
		return 0;
	}

	const u8 data = m_has_vectors ? m_vectors.read_interruptible(adr & 0x1f) : m_cprogram.read_interruptible(adr);
	m_cpu.end_cycle();
	return data;
}

void apple2gs_cpu_device::mi_fpi::write(u32 adr, u8 val)
{
	adr &= 0xffffff;
	if (m_cpu.begin_cycle(adr, true))
	{
		return;
	}

	m_program.write_interruptible(adr, val);
	m_cpu.end_cycle();
}
