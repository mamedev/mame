// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/***************************************************************************

    Atmel AT91SAM7SE ARM7TDMI-based microcontrollers

    AT91SAM7SE256: 256 KiB flash (single plane), 32 KiB SRAM
    AT91SAM7SE512: 512 KiB flash (dual plane), 32 KiB SRAM

    Only what the VGame titles use is emulated:
    - AIC, PIO A/B/C, TC: see the devices in machine/
    - PMC: clock generator registers, main oscillator and PLL start-up
      delays in the status register
    - DBGU: chip ID

    TODO:
    - remap (MC_RCR) and boot from the SAM-BA ROM (GPNVM2 clear)
    - PMC clock switching (MCK is assumed to be the input clock)
    - USART, SPI, TWI, SSC, PWM, ADC, UDP, RTT, PIT, WDT, RSTC, EFC, SMC,
      SDRAMC, ECC, DBGU UART, PDC

***************************************************************************/

#include "emu.h"
#include "at91sam7se.h"

#include "arm7core.h"

#define LOG_USART       (1U << 1)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGUSART(...)       LOGMASKED(LOG_USART, __VA_ARGS__)


namespace {

// FIQ, IRQ0 and IRQ1 are the external interrupt sources
constexpr u32 AIC_EXTERNAL = (1U << 0) | (1U << 29) | (1U << 30);

// slow clock: internal RC oscillator, 22 to 42 kHz, 32 kHz typical
// (datasheet table 40-9); clocks the main oscillator and PLL start-up counters
constexpr u32 SLOW_CLOCK = 32'000;

} // anonymous namespace


DEFINE_DEVICE_TYPE(AT91SAM7SE256, at91sam7se256_device, "at91sam7se256", "Atmel AT91SAM7SE256")
DEFINE_DEVICE_TYPE(AT91SAM7SE512, at91sam7se512_device, "at91sam7se512", "Atmel AT91SAM7SE512")


at91sam7se_device::at91sam7se_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, u32 flash_size, u32 cidr) :
	arm7_cpu_device(
			mconfig,
			type,
			tag,
			owner,
			clock,
			4,
			ARCHFLAG_T | ARCHFLAG_NOCOPRO,
			ENDIANNESS_LITTLE,
			address_map_constructor(FUNC(at91sam7se_device::internal_map), this)),
	m_flash_size(flash_size),
	m_cidr(cidr),
	m_aic(*this, "aic"),
	m_pio(*this, "pio%c", 'a'),
	m_tc(*this, "tc"),
	m_sram(*this, "sram", 0x8000, ENDIANNESS_LITTLE)
{
}

at91sam7se256_device::at91sam7se256_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	at91sam7se_device(mconfig, AT91SAM7SE256, tag, owner, clock, 0x4'0000, 0x272a'0940)
{
}

at91sam7se512_device::at91sam7se512_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	at91sam7se_device(mconfig, AT91SAM7SE512, tag, owner, clock, 0x8'0000, 0x272a'0a40)
{
}


void at91sam7se_device::internal_map(address_map &map)
{
	// boot memory: flash (GPNVM2 set); only 0x00000000-0x0007ffff has been
	// checked on hardware, where the SE256 mirrors its 256 KiB
	map(0x0000'0000, m_flash_size - 1).mirror(0x0007'ffff & ~(m_flash_size - 1)).rom().region(DEVICE_SELF, 0);
	map(0x0010'0000, 0x0010'0000 + m_flash_size - 1).rom().region(DEVICE_SELF, 0);
	map(0x0020'0000, 0x0020'7fff).ram().share(m_sram); // upper aliases not verified

	map(0xfffa'0000, 0xfffa'00c7).m(m_tc, FUNC(at91_tc_device::regs_map));
	map(0xfffc'0000, 0xfffc'3fff).rw(FUNC(at91sam7se_device::usart0_r), FUNC(at91sam7se_device::usart0_w));

	map(0xffff'f000, 0xffff'f14b).m(m_aic, FUNC(arm_aic_device::regs_map));

	map(0xffff'f240, 0xffff'f243).lr32(NAME([this] () -> u32 { return m_cidr; })); // DBGU_CIDR
	map(0xffff'f244, 0xffff'f247).lr32(NAME([] () -> u32 { return 0; })); // DBGU_EXID: CIDR.EXT is clear

	map(0xffff'f400, 0xffff'f5ff).m(m_pio[0], FUNC(at91_pio_device::regs_map));
	map(0xffff'f600, 0xffff'f7ff).m(m_pio[1], FUNC(at91_pio_device::regs_map));
	map(0xffff'f800, 0xffff'f9ff).m(m_pio[2], FUNC(at91_pio_device::regs_map));

	map(0xffff'fc10, 0xffff'fc13).nopw(); // PMC_PCER: peripheral clocks are always enabled
	map(0xffff'fc20, 0xffff'fc23).w(FUNC(at91sam7se_device::ckgr_mor_w));
	map(0xffff'fc2c, 0xffff'fc2f).w(FUNC(at91sam7se_device::ckgr_pllr_w));
	map(0xffff'fc30, 0xffff'fc33).rw(FUNC(at91sam7se_device::pmc_mckr_r), FUNC(at91sam7se_device::pmc_mckr_w));
	map(0xffff'fc68, 0xffff'fc6b).r(FUNC(at91sam7se_device::pmc_sr_r));

	map(0xffff'fd00, 0xffff'fd0f).nopw(); // TODO: RSTC
	map(0xffff'fd40, 0xffff'fd4f).nopw(); // TODO: WDT
	map(0xffff'ff60, 0xffff'ff7f).nopw(); // TODO: EFC0/EFC1 flash mode
	map(0xffff'ff80, 0xffff'ffaf).nopw(); // TODO: EBI chip select assignment, SMC chip select registers
}


void at91sam7se_device::device_add_mconfig(machine_config &config)
{
	arm7_cpu_device::device_add_mconfig(config);

	ARM_AIC(config, m_aic);
	m_aic->set_external_sources(AIC_EXTERNAL);
	m_aic->irq_callback().set_inputline(DEVICE_SELF, ARM7_IRQ_LINE);
	m_aic->fiq_callback().set_inputline(DEVICE_SELF, ARM7_FIRQ_LINE);

	for (auto &pio : m_pio)
		AT91_PIO(config, pio);

	AT91_TC(config, m_tc, DERIVED_CLOCK(1, 1));
	m_tc->irq_callback<0>().set([this] (int state) { m_aic->set_irq(12, state); });
	m_tc->irq_callback<1>().set([this] (int state) { m_aic->set_irq(13, state); });
	m_tc->irq_callback<2>().set([this] (int state) { m_aic->set_irq(14, state); });
}

void at91sam7se_device::device_start()
{
	arm7_cpu_device::device_start();

	save_item(NAME(m_ckgr_mor));
	save_item(NAME(m_ckgr_pllr));
	save_item(NAME(m_pmc_mckr));
	save_item(NAME(m_mosc_ready));
	save_item(NAME(m_pll_ready));
}

void at91sam7se_device::device_reset()
{
	arm7_cpu_device::device_reset();

	m_ckgr_mor = 0;
	m_ckgr_pllr = 0x3f00;
	m_pmc_mckr = 0;
	m_mosc_ready = attotime::never; // main oscillator disabled
	m_pll_ready = attotime::never; // MUL is zero, PLL disabled
}


void at91sam7se_device::execute_set_input(int inputnum, int state)
{
	switch (inputnum)
	{
	case AIC_FIQ_LINE:
		m_aic->set_irq(0, state);
		break;

	case AIC_IRQ0_LINE:
		m_aic->set_irq(29, state);
		break;

	case AIC_IRQ1_LINE:
		m_aic->set_irq(30, state);
		break;

	default:
		arm7_cpu_device::execute_set_input(inputnum, state);
		break;
	}
}


//**************************************************************************
//  PMC
//**************************************************************************

void at91sam7se_device::ckgr_mor_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_ckgr_mor);

	// MOSCS: set immediately when bypassed, after 8 * OSCOUNT slow clock
	// cycles when enabled, cleared when both are off
	if (BIT(m_ckgr_mor, 1))
		m_mosc_ready = machine().time();
	else if (BIT(m_ckgr_mor, 0))
		m_mosc_ready = machine().time() + attotime::from_ticks(8 * BIT(m_ckgr_mor, 8, 8), SLOW_CLOCK);
	else
		m_mosc_ready = attotime::never;
}

void at91sam7se_device::ckgr_pllr_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_ckgr_pllr);

	// LOCK: cleared on every write, set after PLLCOUNT slow clock cycles
	// unless MUL is zero (PLL disabled)
	if (BIT(m_ckgr_pllr, 16, 11))
		m_pll_ready = machine().time() + attotime::from_ticks(BIT(m_ckgr_pllr, 8, 6), SLOW_CLOCK);
	else
		m_pll_ready = attotime::never;
}

u32 at91sam7se_device::pmc_mckr_r()
{
	return m_pmc_mckr;
}

void at91sam7se_device::pmc_mckr_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_pmc_mckr);
}

u32 at91sam7se_device::pmc_sr_r()
{
	// MCKRDY; LOCK and MOSCS once their start-up time has elapsed
	attotime const now = machine().time();

	return 0x08 | ((now >= m_pll_ready) ? 0x04 : 0x00) | ((now >= m_mosc_ready) ? 0x01 : 0x00);
}


//**************************************************************************
//  USART0
//**************************************************************************

// TODO: only initialised by the VGame titles, which never read it or transmit
u32 at91sam7se_device::usart0_r(offs_t offset, u32 mem_mask)
{
	if (!machine().side_effects_disabled())
		LOGUSART("%s: USART0 read %08x & %08x\n", machine().describe_context(), 0xfffc'0000 + offset * 4, mem_mask);
	return 0;
}

void at91sam7se_device::usart0_w(offs_t offset, u32 data, u32 mem_mask)
{
	LOGUSART("%s: USART0 write %08x = %08x & %08x\n", machine().describe_context(), 0xfffc'0000 + offset * 4, data, mem_mask);
}
