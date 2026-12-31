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

#include "machine/atmel_arm_aic.h"
#include "machine/atmel_arm_pio.h"
#include "machine/atmel_arm_tc.h"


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
	template <u32 N> auto pio_in() { return m_pio[N].lookup()->in_callback(); }
	template <u32 N> auto pio_out() { return m_pio[N].lookup()->out_callback(); }

protected:
	at91sam7se_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, u32 flash_size, u32 cidr);

	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual void execute_set_input(int inputnum, int state) override;

private:
	void internal_map(address_map &map) ATTR_COLD;

	// PMC
	void ckgr_mor_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void ckgr_pllr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 pmc_mckr_r();
	void pmc_mckr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 pmc_sr_r();

	// USART0
	u32 usart0_r(offs_t offset, u32 mem_mask = ~0U);
	void usart0_w(offs_t offset, u32 data, u32 mem_mask = ~0U);

	const u32 m_flash_size;
	const u32 m_cidr;

	required_device<arm_aic_device> m_aic;
	required_device_array<at91_pio_device, 3> m_pio;
	required_device<at91_tc_device> m_tc;
	memory_share_creator<u32> m_sram;

	// PMC
	u32 m_ckgr_mor;
	u32 m_ckgr_pllr;
	u32 m_pmc_mckr;
	attotime m_mosc_ready;  // when MOSCS sets
	attotime m_pll_ready;   // when LOCK sets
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
