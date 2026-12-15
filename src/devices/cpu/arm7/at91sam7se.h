// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/***************************************************************************

    Atmel AT91SAM7SE ARM7TDMI-based microcontrollers

    Only the peripheral functions used by the software seen so far are
    emulated.

***************************************************************************/

#ifndef MAME_CPU_ARM7_AT91SAM7SE_H
#define MAME_CPU_ARM7_AT91SAM7SE_H

#pragma once

#include "arm7.h"


class at91sam7se_device : public arm7_cpu_device
{
public:
	static constexpr feature_type unemulated_features() { return feature::COMMS; }

	// external interrupt pins, routed through the AIC; the line state is the
	// pin level (ASSERT_LINE = high), SRCTYPE in AIC_SMR decides what triggers
	enum
	{
		AIC_FIQ_LINE = ARM7_NUM_LINES,
		AIC_IRQ0_LINE,
		AIC_IRQ1_LINE
	};

	// PIOA, PIOB, PIOC
	template <u32 N> auto pio_in() { return m_pio_in_cb[N].bind(); }
	template <u32 N> auto pio_out() { return m_pio_out_cb[N].bind(); }

protected:
	at91sam7se_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, u32 flash_size, u32 cidr);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void execute_set_input(int inputnum, int state) override;

private:
	void internal_map(address_map &map) ATTR_COLD;
	template <u32 N> void pio_map(address_map &map) ATTR_COLD;
	template <u32 N> void tc_map(address_map &map) ATTR_COLD;

	// AIC
	u32 aic_smr_r(offs_t offset);
	void aic_smr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 aic_svr_r(offs_t offset);
	void aic_svr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 aic_ivr_r();
	u32 aic_fvr_r();
	void aic_iecr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void aic_idcr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void aic_iccr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void aic_eoicr_w(u32 data);
	u32 aic_spu_r();
	void aic_spu_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void aic_set_source(u32 source, int state);
	u32 aic_pending() const;
	int aic_highest_irq() const;
	void aic_update();

	// PIO
	template <u32 N> void pio_per_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void pio_pdr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void pio_oer_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void pio_odr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void pio_sodr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void pio_codr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 pio_pdsr_r();
	u32 pio_level(u32 port) const;
	void pio_update(u32 port, u32 old_level);

	// PMC
	void ckgr_mor_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void ckgr_pllr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 pmc_mckr_r();
	void pmc_mckr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 pmc_sr_r();

	// TC
	template <u32 N> void tc_ccr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 tc_cmr_r();
	template <u32 N> void tc_cmr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 tc_cv_r();
	template <u32 N> u32 tc_rc_r();
	template <u32 N> void tc_rc_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 tc_sr_r();
	template <u32 N> void tc_ier_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void tc_idr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 tc_imr_r();
	u32 tc_divider(u32 ch) const;
	u64 tc_edge(u32 ch) const;
	u16 tc_counter(u32 ch) const;
	void tc_sync(u32 ch);
	void tc_schedule(u32 ch);
	void tc_update_irq(u32 ch);
	template <u32 N> TIMER_CALLBACK_MEMBER(tc_tick);

	// USART0
	u32 usart0_r(offs_t offset, u32 mem_mask = ~0U);
	void usart0_w(offs_t offset, u32 data, u32 mem_mask = ~0U);

	const u32 m_flash_size;
	const u32 m_cidr;

	memory_share_creator<u32> m_sram;

	devcb_read32::array<3> m_pio_in_cb;
	devcb_write32::array<3> m_pio_out_cb;

	// AIC
	u32 m_aic_smr[32];
	u32 m_aic_svr[32];
	u32 m_aic_spu;
	u32 m_aic_imr;
	u32 m_aic_input;        // pin levels of external sources, request lines of internal ones
	u32 m_aic_edge;         // latched edge-triggered interrupts
	u8 m_aic_stack_prio[8];
	u8 m_aic_sp;

	// PIO
	u32 m_pio_psr[3];
	u32 m_pio_osr[3];
	u32 m_pio_odsr[3];

	// PMC
	u32 m_ckgr_mor;
	u32 m_ckgr_pllr;
	u32 m_pmc_mckr;
	attotime m_mosc_ready;  // when MOSCS sets
	attotime m_pll_ready;   // when LOCK sets

	// TC
	emu_timer *m_tc_timer[3];
	u32 m_tc_cmr[3];
	u32 m_tc_rc[3];
	u32 m_tc_sr[3];
	u32 m_tc_imr[3];
	u16 m_tc_count[3];      // counter value at m_tc_last
	u64 m_tc_last[3];       // last selected clock edge accounted for in m_tc_count
	u64 m_tc_target[3];     // clock edge of the next scheduled event
	bool m_tc_clken[3];
	bool m_tc_running[3];
};


class at91sam7se256_device : public at91sam7se_device
{
public:
	at91sam7se256_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
};

class at91sam7se512_device : public at91sam7se_device
{
public:
	at91sam7se512_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
};


DECLARE_DEVICE_TYPE(AT91SAM7SE256, at91sam7se256_device)
DECLARE_DEVICE_TYPE(AT91SAM7SE512, at91sam7se512_device)

#endif // MAME_CPU_ARM7_AT91SAM7SE_H
