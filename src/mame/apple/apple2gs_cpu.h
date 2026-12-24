// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*********************************************************************

    apple2gs_cpu.h - Apple IIgs 65C816 as clocked by the FPI

*********************************************************************/

#ifndef MAME_APPLE_APPLE2GS_CPU_H
#define MAME_APPLE_APPLE2GS_CPU_H

#pragma once

#include "cpu/m6502/w65816.h"

class apple2gs_cpu_device : public w65816_device
{
public:
	// what the FPI does with a bus cycle
	enum : u8
	{
		CYCLE_FAST = 0, // ROM or FPI register
		CYCLE_RAM,      // fast RAM
		CYCLE_SLOW,     // Mega II
		CYCLE_ASK       // depends on the address, ask the callback (fast without one)
	};

	// set in the address given to the cycle type callback for a vector pull
	static constexpr offs_t VECTOR_PULL = 0x0100'0000;

	// a Mega II scan line in 14M clocks: 64 cycles of 14 and a long one of 16
	static constexpr u32 LINE_TICKS = 912;
	static constexpr int LINE_CYCLES = 65;
	static constexpr int LONG_CYCLE = 42; // the first one after the 40 columns

	using cycle_type_delegate = device_delegate<u8 (offs_t address, bool write)>;

	apple2gs_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	template <typename... T> void set_cycle_type(T &&... args) { m_cycle_type.set(std::forward<T>(args)...); }

	void set_bank_cycle_type(u8 bank, u8 type) { m_bank_type[bank] = type; }
	void set_slow(bool slow) { m_slow = slow; }
	void set_slow_step(u32 step) { m_slow_step = step; }

	// time in 14M clocks, and where that is in the Mega II's scan line
	u64 ticks() const;
	u64 time_to_ticks(const attotime &time) const;
	attotime tick_start(u64 tick) const;
	attotime ticks_to_time(u32 ticks) const { return attotime(0, attoseconds_t(ticks) * m_tick_attos); }
	int line_cycle() const { return cycle_at(ticks() % LINE_TICKS); }
	u32 cycle_offset() const;

	static constexpr u32 cycle_start(int cycle) { return (cycle * 14) + ((cycle > LONG_CYCLE) ? 2 : 0); }
	static constexpr u32 cycle_ticks(int cycle) { return (cycle == LONG_CYCLE) ? 16 : 14; }
	static constexpr int cycle_at(u32 offset)
	{
		if (offset < cycle_start(LONG_CYCLE))
		{
			return offset / 14;
		}
		return (offset < cycle_start(LONG_CYCLE + 1)) ? LONG_CYCLE : ((offset - 2) / 14);
	}

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_clock_changed() override;
	virtual u32 execute_min_cycles() const noexcept override;
	virtual u32 execute_max_cycles() const noexcept override;
	virtual void execute_run() override;
	virtual void state_import(const device_state_entry &entry) override;

private:
	class mi_fpi : public mi_default
	{
	public:
		mi_fpi(apple2gs_cpu_device &cpu) : m_cpu(cpu) { }

		virtual u8 read(u32 adr) override;
		virtual u8 read_sync(u32 adr) override;
		virtual u8 read_arg(u32 adr) override;
		virtual u8 read_vector(u16 adr) override;
		virtual void write(u32 adr, u8 val) override;

	private:
		apple2gs_cpu_device &m_cpu;
	};

	// a counter that never stops asks for a fast RAM refresh this often; its phase against the scan line
	// is odd on the hardware measured, and which odd clock depends on when the machine was switched on
	static constexpr u32 REFRESH_TICKS = 50;
	static constexpr u32 REFRESH_PHASE = 49;

	u8 cycle_type(offs_t address, bool write);
	bool begin_cycle(offs_t address, bool write);
	void end_cycle();
	u64 schedule_cycle(u64 now, u8 type);
	void anchor_ticks();

	static u64 megaii_sync(u64 tick, u32 &length);

	cycle_type_delegate m_cycle_type;
	u8 m_bank_type[256];

	u32 m_tick_clock;
	attoseconds_t m_tick_attos;
	u64 m_tick_per_second, m_tick_remainder;

	u64 m_tick_base;        // 14M clock at which total_cycles() was zero
	u64 m_run_end;          // 14M clock at which the time slice runs out
	u64 m_refresh;          // refresh requests so far, as of the last cycle
	u64 m_deadline;         // 14M clock of the bus transfer under way
	u32 m_slow_step;        // a 1 MHz cycle in 16.16 CPU cycles, for an accelerator
	u32 m_slow_counter;
	bool m_pending;
	bool m_slow;
	bool m_exact;
	bool m_scaled;
	bool m_running;
};

DECLARE_DEVICE_TYPE(APPLE2GS_CPU, apple2gs_cpu_device)

#endif // MAME_APPLE_APPLE2GS_CPU_H
