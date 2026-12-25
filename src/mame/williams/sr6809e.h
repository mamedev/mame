// license:BSD-3-Clause
// copyright-holders:Andrew Silverman
#ifndef MAME_WILLIAMS_SR6809E_H
#define MAME_WILLIAMS_SR6809E_H
#pragma once
#include "cpu/m6809/m6809.h"

#include <array>

DECLARE_DEVICE_TYPE(SR6809E, sr6809e_device)

// The video bus sequencer supplies E and Q edges independently of the host scheduler.
class sr6809e_device : public m6809_base_device
{
public:
	sr6809e_device(machine_config const &, char const *, device_t *, u32);
	auto lic() { return m_lic_func.bind(); }
	void q_falling_edge(attotime const &time);
	void clock_edge(attotime const &time);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void execute_run() override;
	virtual void execute_set_input(int inputnum, int state) override;

private:
	// The timestamp and E/Q tag use the same queue slot.
	static constexpr u32 EDGE_QUEUE_SIZE = 4096;

	void enqueue_edge(attotime const &time, bool is_q);
	uint16_t get_pending_interrupt();
	void sync_execute();
	void sync_acknowledge(bool waiting);
	bool sync_request() const;
	void sample_interrupts_at_q();
	void execute_edge_microcode();
	void edge_debugger_instruction_hook(offs_t pc);
	void edge_debugger_exception_hook(int exception);
	void lic_pending_w(int state);
	std::array<attotime, EDGE_QUEUE_SIZE> m_edge_times;
	std::array<bool, EDGE_QUEUE_SIZE> m_edge_is_q;
	bool m_sample_irq, m_sample_firq, m_ready_irq, m_ready_firq;
	bool m_raw_nmi, m_sample_nmi, m_ready_nmi;
	bool m_sync_waiting, m_sync_wake;
	u32 m_head, m_count;
	attotime m_last_edge_time;
	bool m_have_edge;
	s32 m_step_limit, m_vma_remaining;
	bool m_external_free_run;
	std::array<s32, 8> m_lic_pending;
	u32 m_lic_count;
};

DECLARE_DEVICE_TYPE(SR_SOUND6809E, sr_sound6809e_device)

// The sound board runs from a divided oscillator and stretches a selected
// FIFO bus cycle. Normal execution uses the scheduler's batched cycle budget.
class sr_sound6809e_device : public m6809_base_device
{
public:
	sr_sound6809e_device(machine_config const &config, char const *tag, device_t *owner, u32 clock);

	bool in_bus_cycle() const;
	void hold_bus();
	void release_bus_at(attotime const &time);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void execute_run() override;

private:
	class debug_bus_interface;
	void execute_one();
	bool m_in_bus_cycle;
	attotime m_earliest_bus;
	bool m_sound_free_run;
};

#endif // MAME_WILLIAMS_SR6809E_H
