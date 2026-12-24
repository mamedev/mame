// license:BSD-3-Clause
// copyright-holders:Carl Lom
#ifndef MAME_CPU_TMS320C6X_TMS320C6745_PLLC_H
#define MAME_CPU_TMS320C6X_TMS320C6745_PLLC_H

#pragma once

class tms320c6745_pllc_device : public device_t
{
public:
	// the device clock is OSCIN
	tms320c6745_pllc_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock);

	// frequency of SYSCLK1, the CPU clock, in Hz
	auto sysclk1() { return m_sysclk1_cb.bind(); }

	void map(address_map &map) ATTR_COLD;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr u32 SYSCLKS = 7;

	u32 sysclk1_frequency() const;
	TIMER_CALLBACK_MEMBER(update_sysclk1);

	void plldiv_w(offs_t offset, u32 data, u32 mem_mask);
	void pllctl_w(offs_t offset, u32 data, u32 mem_mask);
	void pllm_w(offs_t offset, u32 data, u32 mem_mask);
	void prediv_w(offs_t offset, u32 data, u32 mem_mask);
	void postdiv_w(offs_t offset, u32 data, u32 mem_mask);
	void pllcmd_w(offs_t offset, u32 data, u32 mem_mask);
	u32 dchange_r();
	u32 systat_r();

	devcb_write32 m_sysclk1_cb;
	emu_timer *m_update;

	u32 m_pllctl;
	u32 m_ocsel;
	u32 m_pllm;
	u32 m_prediv;
	u32 m_oscdiv;
	u32 m_postdiv;
	u32 m_pllcmd;
	u32 m_alnctl;
	u32 m_cken;
	u32 m_plldiv[SYSCLKS];  // PLLDIV1-PLLDIV7 as written
	u32 m_divider[SYSCLKS]; // the dividers in use, set by a GO operation
};

DECLARE_DEVICE_TYPE(TMS320C6745_PLLC, tms320c6745_pllc_device)

#endif // MAME_CPU_TMS320C6X_TMS320C6745_PLLC_H
