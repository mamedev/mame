// license:BSD-3-Clause
// copyright-holders:Nathan Woods, Andrew Silverman
#include "emu.h"
#include "sr6809e.h"

#include "cpu/m6809/m6809inl.h"

#include "debugger.h"

#include <algorithm>
#include <memory>

DEFINE_DEVICE_TYPE(SR6809E, sr6809e_device, "sr6809e", "Star Rider externally clocked 6809E")

sr6809e_device::sr6809e_device(machine_config const &config, char const *tag, device_t *owner, u32 clock)
	: m6809_base_device(config, tag, owner, clock, SR6809E, 1)
	, m_edge_times{}
	, m_edge_is_q{}
	, m_sample_irq(false)
	, m_sample_firq(false)
	, m_ready_irq(false)
	, m_ready_firq(false)
	, m_raw_nmi(false)
	, m_sample_nmi(false)
	, m_ready_nmi(false)
	, m_sync_waiting(false)
	, m_sync_wake(false)
	, m_head(0)
	, m_count(0)
	, m_last_edge_time(attotime::zero)
	, m_have_edge(false)
	, m_step_limit(0)
	, m_vma_remaining(0)
	, m_external_free_run(false)
	, m_lic_pending{}
	, m_lic_count(0)
{
}

void sr6809e_device::device_start()
{
	m6809_base_device::device_start();
	save_item(NAME(m_edge_is_q));
	save_item(NAME(m_sample_irq));
	save_item(NAME(m_sample_firq));
	save_item(NAME(m_ready_irq));
	save_item(NAME(m_ready_firq));
	save_item(NAME(m_raw_nmi));
	save_item(NAME(m_sample_nmi));
	save_item(NAME(m_ready_nmi));
	save_item(NAME(m_sync_waiting));
	save_item(NAME(m_sync_wake));
	save_item(NAME(m_edge_times));
	save_item(NAME(m_head));
	save_item(NAME(m_count));
	save_item(NAME(m_vma_remaining));
	save_item(NAME(m_last_edge_time));
	save_item(NAME(m_have_edge));
	save_item(NAME(m_external_free_run));
	save_item(NAME(m_lic_pending));
	save_item(NAME(m_lic_count));
}

void sr6809e_device::device_reset()
{
	m6809_base_device::device_reset();
	m_head = m_count = m_lic_count = 0;
	m_edge_is_q.fill(false);
	m_sample_irq = m_sample_firq = m_ready_irq = m_ready_firq = false;
	m_sync_waiting = m_sync_wake = false;
	// Reset discards pending samples without inventing an edge on a held pin.
	m_sample_nmi = m_ready_nmi = m_raw_nmi;
	m6809_base_device::execute_set_input(INPUT_LINE_NMI, m_raw_nmi ? ASSERT_LINE : CLEAR_LINE);
	m_vma_remaining = 0;
	m_external_free_run = false;
	m_last_edge_time = attotime::zero;
	m_have_edge = false;
	suspend(SUSPEND_REASON_CLOCK, false);
}

void sr6809e_device::clock_edge(attotime const &time)
{
	enqueue_edge(time, false);
}

void sr6809e_device::enqueue_edge(attotime const &time, bool is_q)
{
	if (m_have_edge && time <= m_last_edge_time)
		fatalerror("external CPU edge timestamps must strictly increase");
	if (m_count == EDGE_QUEUE_SIZE)
		fatalerror("external CPU edge queue overflow");

	u32 const tail = (m_head + m_count) % EDGE_QUEUE_SIZE;
	m_edge_is_q[tail] = is_q;
	m_edge_times[tail] = time;
	++m_count;
	m_last_edge_time = time;
	m_have_edge = true;
	if (suspended(SUSPEND_REASON_CLOCK))
		resume(SUSPEND_REASON_CLOCK);
}

void sr6809e_device::lic_pending_w(int state)
{
	if (m_lic_count == m_lic_pending.size())
		fatalerror("external CPU LIC transition overflow");
	m_lic_pending[m_lic_count++] = state;
}

// The inherited bus helpers consume one accounting tick before observing time.
// execute_run lends that tick in advance; debugger callbacks precede the bus
// access and must instead observe the external edge, not the borrowed budget.
void sr6809e_device::edge_debugger_instruction_hook(offs_t pc)
{
	int const allowance = (m_icount > m_step_limit) ? 1 : 0;
	m_icount -= allowance;
	debugger_instruction_hook(pc);
	m_icount += allowance;
}

void sr6809e_device::edge_debugger_exception_hook(int exception)
{
	int const allowance = (m_icount > m_step_limit) ? 1 : 0;
	m_icount -= allowance;
	debugger_exception_hook(exception);
	m_icount += allowance;
}

void sr6809e_device::execute_edge_microcode()
{
#include "sr6809e_registers.hxx"

	switch (pop_state())
	{
#include "sr6809e.hxx"
	}
}

void sr6809e_device::execute_run()
{
	while (m_icount > 0)
	{
		// Stay enrolled between edges. Falling Q samples the interrupt inputs.
		// Each E edge runs the dispatcher for one bus cycle.
		if (!m_count)
		{
			m_icount = 0;
			return;
		}
		attotime const now = local_time();
		attotime const edge = m_edge_times[m_head];
		attotime const remaining = edge - now;
		// Round up on the current scheduler grid. A deadline in the preceding
		// accounting tick can execute at the current boundary.
		if (remaining <= attotime::zero - cycles_to_attotime(1))
			fatalerror("external CPU late edge: now=%.12f edge=%.12f", now.as_double(), edge.as_double());
		u64 delta = 0;
		if (remaining > attotime::zero)
		{
			delta = attotime_to_cycles(remaining);
			if (cycles_to_attotime(delta) < remaining)
				++delta;
		}
		if (delta > u64(m_icount))
		{
			m_icount = 0;
			return;
		}
		// Lend the microcode an accounting tick to consume at the boundary.
		attotime const boundary = now + cycles_to_attotime(delta);
		m_icount -= int(delta) - 1;
		m_step_limit = m_icount - 1;
		if (m_edge_is_q[m_head])
		{
			--m_icount;
			sample_interrupts_at_q();
			m_head = (m_head + 1) % EDGE_QUEUE_SIZE;
			--m_count;
			continue;
		}
		do
		{
			execute_edge_microcode();
		} while (m_icount > m_step_limit);
		// Memory-mapped handlers may abort this timeslice after consuming the bus
		// cycle. The scheduler then steals the unused budget; m_icount alone no
		// longer measures cycle duration. Its adjusted local time still does.
		if (local_time() != boundary)
			fatalerror("external CPU cycle boundary mismatch: actual=%.12f expected=%.12f",
					local_time().as_double(), boundary.as_double());
		for (u32 i = 0; i < m_lic_count; ++i)
			m_lic_func(m_lic_pending[i]);
		m_lic_count = 0;
		m_head = (m_head + 1) % EDGE_QUEUE_SIZE;
		--m_count;
	}
}

// Motorola M6809PM section 1.11.10: sample at falling Q; allow at least
// one bus cycle before recognition. This does not model analog setup/hold.
void sr6809e_device::q_falling_edge(attotime const &time)
{
	enqueue_edge(time, true);
}

uint16_t sr6809e_device::get_pending_interrupt()
{
	if (m_nmi_asserted)
		return VECTOR_NMI;
	if (!(m_cc & CC_F) && m_firq_line && m_ready_firq)
		return VECTOR_FIRQ;
	if (!(m_cc & CC_I) && m_irq_line && m_ready_irq)
		return VECTOR_IRQ;
	return 0;
}

void sr6809e_device::execute_set_input(int inputnum, int state)
{
	if (inputnum == INPUT_LINE_NMI)
	{
		m_raw_nmi = state != CLEAR_LINE;
		return;
	}
	m6809_base_device::execute_set_input(inputnum, state);
}

void sr6809e_device::sync_execute()
{
	dummy_read_opcode_arg(0);
	// Falling Q can sample the first acknowledge cycle before the next E edge.
	sync_acknowledge(true);
}

void sr6809e_device::sync_acknowledge(bool waiting)
{
	m_sync_waiting = waiting;
	m_sync_wake = false;
	m_syncack_write_func(waiting);
}

bool sr6809e_device::sync_request() const
{
	return m_sync_wake || m_nmi_asserted || (m_firq_line && m_ready_firq) || (m_irq_line && m_ready_irq);
}

void sr6809e_device::sample_interrupts_at_q()
{
	m_ready_irq = m_sample_irq;
	m_ready_firq = m_sample_firq;
	m_sample_irq = m_irq_line;
	m_sample_firq = m_firq_line;
	// A sampled request can end SYNC even if it is gone when the next E edge
	// runs. Vector selection still uses the delayed sample, live pin and mask.
	if (m_sync_waiting && (m_sample_irq || m_sample_firq))
		m_sync_wake = true;
	if (m_ready_nmi != m_sample_nmi)
	{
		m_ready_nmi = m_sample_nmi;
		m6809_base_device::execute_set_input(INPUT_LINE_NMI, m_ready_nmi ? ASSERT_LINE : CLEAR_LINE);
	}
	m_sample_nmi = m_raw_nmi;
}

DEFINE_DEVICE_TYPE(SR_SOUND6809E, sr_sound6809e_device, "sr_sound6809e", "Star Rider sound MC6809E")

// Debugger expression accesses use the address space directly, including those
// issued inside an instruction or exception hook on the executing sound CPU.
class sr_sound6809e_device::debug_bus_interface : public mi_default
{
public:
	explicit debug_bus_interface(bool &active) : m_active(active) { }

	virtual u8 read(u16 address) override
	{
		cycle const access(m_active);
		return mi_default::read(address);
	}

	virtual u8 read_opcode(u16 address) override
	{
		cycle const access(m_active);
		return mi_default::read_opcode(address);
	}

	virtual u8 read_opcode_arg(u16 address) override
	{
		cycle const access(m_active);
		return mi_default::read_opcode_arg(address);
	}

	virtual void write(u16 address, u8 data) override
	{
		cycle const access(m_active);
		mi_default::write(address, data);
	}

private:
	class cycle
	{
	public:
		explicit cycle(bool &active) : m_active(active) { m_active = true; }
		~cycle() { m_active = false; }

	private:
		bool &m_active;
	};

	bool &m_active;
};

sr_sound6809e_device::sr_sound6809e_device(machine_config const &config, char const *tag, device_t *owner, u32 clock)
	: m6809_base_device(config, tag, owner, clock, SR_SOUND6809E, 1)
	, m_in_bus_cycle(true)
	, m_earliest_bus(attotime::never)
{
}

void sr_sound6809e_device::device_start()
{
	if (debugger_enabled())
	{
		m_in_bus_cycle = false;
		m_mintf = std::make_unique<debug_bus_interface>(m_in_bus_cycle);
	}
	m6809_base_device::device_start();
	save_item(NAME(m_earliest_bus));
	// The stock dispatcher owns a private free-run flag. Save the flag used
	// by this dispatcher alongside the inherited registers and continuation.
	m_sound_free_run = false;
	save_item(NAME(m_sound_free_run));
}

void sr_sound6809e_device::device_reset()
{
	m6809_base_device::device_reset();
	m_sound_free_run = false;
}

bool sr_sound6809e_device::in_bus_cycle() const
{
	// A watchpoint action can access the mapping while the real CPU bus
	// cycle is still on the stack. MAME marks that nested debugger context.
	return executing() && m_in_bus_cycle && !machine().side_effects_disabled() &&
			(!debugger_enabled() || !machine().debugger().within_instruction_hook());
}

void sr_sound6809e_device::hold_bus()
{
	m_earliest_bus = attotime::never;
	suspend(SUSPEND_REASON_SPIN, true);
}

void sr_sound6809e_device::release_bus_at(attotime const &time)
{
	m_earliest_bus = time;
	resume(SUSPEND_REASON_SPIN);
}

// A FIFO access can end the slice in the middle of an instruction. Yield
// after that access and resume the continuation at or after board release.
// The stock dispatcher embeds the stock instruction body directly. Generate a
// Star Rider body with the extra yield points so other 6809 users keep their
// own instruction timing and continuation IDs.
inline void sr_sound6809e_device::execute_one()
{
#include "sr6809e_registers.hxx"

	switch (pop_state())
	{
#include "sr6809e_sound.hxx"
	}
}

void sr_sound6809e_device::execute_run()
{
	if (!m_earliest_bus.is_never())
	{
		attotime const delay = m_earliest_bus - local_time();
		attotime const period = cycles_to_attotime(1);
		if (delay > period)
		{
			// The 6809 charges the cycle before calling the bus handler.
			// Consume slots ending before release using the current CPU rate.
			// A slot ending exactly at release is available to the core.
			attoseconds_t const skip = (delay.as_attoseconds() - 1) / period.as_attoseconds();
			eat_cycles(std::min<attoseconds_t>(skip, cycles_remaining()));
			if (!cycles_remaining())
				return;
		}
		m_earliest_bus = attotime::never;
	}

	do
	{
		execute_one();
	} while (m_icount > 0);
}
