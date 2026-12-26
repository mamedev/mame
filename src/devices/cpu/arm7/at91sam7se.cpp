// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/***************************************************************************

    Atmel AT91SAM7SE ARM7TDMI-based microcontrollers

    AT91SAM7SE256: 256 KiB flash (single plane), 32 KiB SRAM
    AT91SAM7SE512: 512 KiB flash (dual plane), 32 KiB SRAM

    Only what the VGame titles use is emulated:
    - AIC: SMR/SVR, IVR/FVR, IECR/IDCR/ICCR, EOICR, SPU
    - PIO A/B/C: PIO and output enable/disable, set/clear output data,
      pin data status
    - PMC: clock generator registers, main oscillator and PLL start-up
      delays in the status register
    - TC: capture mode with TIMER_CLOCK5 and RC compare trigger
    - DBGU: chip ID

    TODO:
    - remap (MC_RCR) and boot from the SAM-BA ROM (GPNVM2 clear)
    - AIC ISR/IPR/IMR/CISR, ISCR, fast forcing, debug and protect modes
    - PIO interrupts, multi-driver, pull-ups, input filters, ODSR write
      enables, peripheral A/B selection and pin functions
    - PMC clock switching (MCK is assumed to be the input clock)
    - TC waveform mode, RA/RB, TIMER_CLOCK1-4, external clocks and TIOA/TIOB
    - USART, SPI, TWI, SSC, PWM, ADC, UDP, RTT, PIT, WDT, RSTC, EFC, SMC,
      SDRAMC, ECC, DBGU UART, PDC

***************************************************************************/

#include "emu.h"
#include "at91sam7se.h"

#include "arm7core.h"

#include <algorithm>
#include <iterator>

#define LOG_UNHANDLED   (1U << 1)
#define LOG_USART       (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGUNHANDLED(...)   LOGMASKED(LOG_UNHANDLED, __VA_ARGS__)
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
	m_sram(*this, "sram", 0x8000, ENDIANNESS_LITTLE),
	m_pio_in_cb(*this, 0xffff'ffff),
	m_pio_out_cb(*this),
	m_aic_input(AIC_EXTERNAL) // external interrupt pins idle high, internal requests idle low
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

	map(0xfffa'0000, 0xfffa'003f).m(*this, FUNC(at91sam7se_device::tc_map<0>));
	map(0xfffa'0040, 0xfffa'007f).m(*this, FUNC(at91sam7se_device::tc_map<1>));
	map(0xfffa'0080, 0xfffa'00bf).m(*this, FUNC(at91sam7se_device::tc_map<2>));
	map(0xfffc'0000, 0xfffc'3fff).rw(FUNC(at91sam7se_device::usart0_r), FUNC(at91sam7se_device::usart0_w));

	map(0xffff'f000, 0xffff'f07f).rw(FUNC(at91sam7se_device::aic_smr_r), FUNC(at91sam7se_device::aic_smr_w));
	map(0xffff'f080, 0xffff'f0ff).rw(FUNC(at91sam7se_device::aic_svr_r), FUNC(at91sam7se_device::aic_svr_w));
	map(0xffff'f100, 0xffff'f103).r(FUNC(at91sam7se_device::aic_ivr_r)).nopw(); // written in protect mode only
	map(0xffff'f104, 0xffff'f107).r(FUNC(at91sam7se_device::aic_fvr_r));
	map(0xffff'f120, 0xffff'f123).w(FUNC(at91sam7se_device::aic_iecr_w));
	map(0xffff'f124, 0xffff'f127).w(FUNC(at91sam7se_device::aic_idcr_w));
	map(0xffff'f128, 0xffff'f12b).w(FUNC(at91sam7se_device::aic_iccr_w));
	map(0xffff'f130, 0xffff'f133).w(FUNC(at91sam7se_device::aic_eoicr_w));
	map(0xffff'f134, 0xffff'f137).rw(FUNC(at91sam7se_device::aic_spu_r), FUNC(at91sam7se_device::aic_spu_w));

	map(0xffff'f240, 0xffff'f243).lr32(NAME([this] () -> u32 { return m_cidr; })); // DBGU_CIDR
	map(0xffff'f244, 0xffff'f247).lr32(NAME([] () -> u32 { return 0; })); // DBGU_EXID: CIDR.EXT is clear

	map(0xffff'f400, 0xffff'f5ff).m(*this, FUNC(at91sam7se_device::pio_map<0>));
	map(0xffff'f600, 0xffff'f7ff).m(*this, FUNC(at91sam7se_device::pio_map<1>));
	map(0xffff'f800, 0xffff'f9ff).m(*this, FUNC(at91sam7se_device::pio_map<2>));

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

template <u32 N>
void at91sam7se_device::pio_map(address_map &map)
{
	map(0x00, 0x03).w(FUNC(at91sam7se_device::pio_per_w<N>));
	map(0x04, 0x07).w(FUNC(at91sam7se_device::pio_pdr_w<N>));
	map(0x10, 0x13).w(FUNC(at91sam7se_device::pio_oer_w<N>));
	map(0x14, 0x17).w(FUNC(at91sam7se_device::pio_odr_w<N>));
	map(0x30, 0x33).w(FUNC(at91sam7se_device::pio_sodr_w<N>));
	map(0x34, 0x37).w(FUNC(at91sam7se_device::pio_codr_w<N>));
	map(0x3c, 0x3f).r(FUNC(at91sam7se_device::pio_pdsr_r<N>));
	map(0x70, 0x77).nopw(); // TODO: PIO_ASR/PIO_BSR peripheral A/B selection
}

template <u32 N>
void at91sam7se_device::tc_map(address_map &map)
{
	map(0x00, 0x03).w(FUNC(at91sam7se_device::tc_ccr_w<N>));
	map(0x04, 0x07).rw(FUNC(at91sam7se_device::tc_cmr_r<N>), FUNC(at91sam7se_device::tc_cmr_w<N>));
	map(0x10, 0x13).r(FUNC(at91sam7se_device::tc_cv_r<N>));
	map(0x10, 0x1b).nopw(); // TC_CV is read-only, TC_RA/TC_RB are read-only in capture mode
	map(0x1c, 0x1f).rw(FUNC(at91sam7se_device::tc_rc_r<N>), FUNC(at91sam7se_device::tc_rc_w<N>));
	map(0x20, 0x23).r(FUNC(at91sam7se_device::tc_sr_r<N>));
	map(0x24, 0x27).w(FUNC(at91sam7se_device::tc_ier_w<N>));
	map(0x28, 0x2b).w(FUNC(at91sam7se_device::tc_idr_w<N>));
	map(0x2c, 0x2f).r(FUNC(at91sam7se_device::tc_imr_r<N>));
}


void at91sam7se_device::device_start()
{
	arm7_cpu_device::device_start();

	m_tc_timer[0] = timer_alloc(FUNC(at91sam7se_device::tc_tick<0>), this);
	m_tc_timer[1] = timer_alloc(FUNC(at91sam7se_device::tc_tick<1>), this);
	m_tc_timer[2] = timer_alloc(FUNC(at91sam7se_device::tc_tick<2>), this);

	save_item(NAME(m_aic_smr));
	save_item(NAME(m_aic_svr));
	save_item(NAME(m_aic_spu));
	save_item(NAME(m_aic_imr));
	save_item(NAME(m_aic_input));
	save_item(NAME(m_aic_edge));
	save_item(NAME(m_aic_stack_prio));
	save_item(NAME(m_aic_sp));

	save_item(NAME(m_pio_psr));
	save_item(NAME(m_pio_osr));
	save_item(NAME(m_pio_odsr));

	save_item(NAME(m_ckgr_mor));
	save_item(NAME(m_ckgr_pllr));
	save_item(NAME(m_pmc_mckr));
	save_item(NAME(m_mosc_ready));
	save_item(NAME(m_pll_ready));

	save_item(NAME(m_tc_cmr));
	save_item(NAME(m_tc_rc));
	save_item(NAME(m_tc_sr));
	save_item(NAME(m_tc_imr));
	save_item(NAME(m_tc_count));
	save_item(NAME(m_tc_last));
	save_item(NAME(m_tc_target));
	save_item(NAME(m_tc_clken));
	save_item(NAME(m_tc_running));
}

void at91sam7se_device::device_reset()
{
	arm7_cpu_device::device_reset();

	std::fill(std::begin(m_aic_smr), std::end(m_aic_smr), 0);
	std::fill(std::begin(m_aic_svr), std::end(m_aic_svr), 0);
	m_aic_spu = 0;
	m_aic_imr = 0;
	m_aic_input &= AIC_EXTERNAL;
	m_aic_edge = 0;
	std::fill(std::begin(m_aic_stack_prio), std::end(m_aic_stack_prio), 0);
	m_aic_sp = 0;

	std::fill(std::begin(m_pio_psr), std::end(m_pio_psr), 0xffff'ffff);
	std::fill(std::begin(m_pio_osr), std::end(m_pio_osr), 0);
	std::fill(std::begin(m_pio_odsr), std::end(m_pio_odsr), 0);

	m_ckgr_mor = 0;
	m_ckgr_pllr = 0x3f00;
	m_pmc_mckr = 0;
	m_mosc_ready = attotime::never; // main oscillator disabled
	m_pll_ready = attotime::never; // MUL is zero, PLL disabled

	for (u32 ch = 0; ch < 3; ++ch)
	{
		m_tc_timer[ch]->adjust(attotime::never);
		m_tc_cmr[ch] = 0;
		m_tc_rc[ch] = 0;
		m_tc_sr[ch] = 0;
		m_tc_imr[ch] = 0;
		m_tc_count[ch] = 0;
		m_tc_last[ch] = 0;
		m_tc_target[ch] = 0;
		m_tc_clken[ch] = false;
		m_tc_running[ch] = false;
	}

	aic_update();
}


void at91sam7se_device::execute_set_input(int inputnum, int state)
{
	switch (inputnum)
	{
	case AIC_FIQ_LINE:
		aic_set_source(0, state);
		break;

	case AIC_IRQ0_LINE:
		aic_set_source(29, state);
		break;

	case AIC_IRQ1_LINE:
		aic_set_source(30, state);
		break;

	default:
		arm7_cpu_device::execute_set_input(inputnum, state);
		break;
	}
}


//**************************************************************************
//  AIC
//**************************************************************************

void at91sam7se_device::aic_set_source(u32 source, int state)
{
	u32 const bit = 1U << source;
	bool const level = state != 0;

	if (level == bool(m_aic_input & bit))
		return;

	m_aic_input ^= bit;

	// SRCTYPE 01/11 are edge triggered; external sources: 00 low level,
	// 01 negative edge, 10 high level, 11 positive edge; internal sources:
	// x0 high level, x1 positive edge
	u32 const srctype = BIT(m_aic_smr[source], 5, 2);

	if (BIT(srctype, 0))
	{
		bool const rising = !(AIC_EXTERNAL & bit) || BIT(srctype, 1);

		if (level == rising)
			m_aic_edge |= bit;
	}

	aic_update();
}

u32 at91sam7se_device::aic_pending() const
{
	u32 pending = 0;

	for (u32 source = 0; source < 32; ++source)
	{
		u32 const bit = 1U << source;
		u32 const srctype = BIT(m_aic_smr[source], 5, 2);

		if (BIT(srctype, 0))
		{
			pending |= m_aic_edge & bit;
		}
		else
		{
			bool const active_high = !(AIC_EXTERNAL & bit) || BIT(srctype, 1);

			if (bool(m_aic_input & bit) == active_high)
				pending |= bit;
		}
	}

	return pending;
}

int at91sam7se_device::aic_highest_irq() const
{
	// FIQ (source 0) is not prioritised
	u32 const active = aic_pending() & m_aic_imr & ~1U;
	int result = -1;

	for (u32 source = 1; source < 32; ++source)
	{
		if (BIT(active, source) && ((result < 0) || ((m_aic_smr[source] & 7) > (m_aic_smr[result] & 7))))
			result = source;
	}

	return result;
}

void at91sam7se_device::aic_update()
{
	set_fiq(BIT(aic_pending() & m_aic_imr, 0));

	// nIRQ is asserted for a pending source with a higher priority than the current level
	int const irq = aic_highest_irq();

	set_irq((irq >= 0) && (!m_aic_sp || ((m_aic_smr[irq] & 7) > m_aic_stack_prio[m_aic_sp - 1])));
}

u32 at91sam7se_device::aic_smr_r(offs_t offset)
{
	return m_aic_smr[offset];
}

void at91sam7se_device::aic_smr_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_aic_smr[offset]);

	aic_update();
}

u32 at91sam7se_device::aic_svr_r(offs_t offset)
{
	return m_aic_svr[offset];
}

void at91sam7se_device::aic_svr_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_aic_svr[offset]);
}

u32 at91sam7se_device::aic_ivr_r()
{
	int const irq = aic_highest_irq();

	if ((irq < 0) || (m_aic_sp && ((m_aic_smr[irq] & 7) <= m_aic_stack_prio[m_aic_sp - 1])))
	{
		// spurious interrupt: the handler still writes AIC_EOICR, so keep the
		// current level on the stack for it to pop and preserve any outer level
		if (!machine().side_effects_disabled() && m_aic_sp && (m_aic_sp < std::size(m_aic_stack_prio)))
		{
			m_aic_stack_prio[m_aic_sp] = m_aic_stack_prio[m_aic_sp - 1];
			++m_aic_sp;
		}

		return m_aic_spu;
	}

	if (!machine().side_effects_disabled())
	{
		// TODO: what happens when the stack overflows?
		if (m_aic_sp < std::size(m_aic_stack_prio))
			m_aic_stack_prio[m_aic_sp++] = m_aic_smr[irq] & 7;

		if (BIT(m_aic_smr[irq], 5))
			m_aic_edge &= ~(1U << irq);

		aic_update();
	}

	return m_aic_svr[irq];
}

u32 at91sam7se_device::aic_fvr_r()
{
	// AIC_SPU when there is no fast interrupt
	if (!BIT(aic_pending() & m_aic_imr, 0))
		return m_aic_spu;

	if (!machine().side_effects_disabled() && BIT(m_aic_smr[0], 5))
	{
		m_aic_edge &= ~1U;

		aic_update();
	}

	return m_aic_svr[0];
}

void at91sam7se_device::aic_iecr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_aic_imr |= data & mem_mask;

	aic_update();
}

void at91sam7se_device::aic_idcr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_aic_imr &= ~(data & mem_mask);

	aic_update();
}

void at91sam7se_device::aic_iccr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_aic_edge &= ~(data & mem_mask);

	aic_update();
}

void at91sam7se_device::aic_eoicr_w(u32 data)
{
	if (m_aic_sp)
		--m_aic_sp;

	aic_update();
}

u32 at91sam7se_device::aic_spu_r()
{
	return m_aic_spu;
}

void at91sam7se_device::aic_spu_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_aic_spu);
}


//**************************************************************************
//  PIO
//**************************************************************************

u32 at91sam7se_device::pio_level(u32 port) const
{
	// lines not driven by the PIO controller read high through the internal
	// pull-ups, which are all enabled after reset
	// TODO: PIO_PUER/PIO_PUDR, lines driven by peripherals
	u32 const drive = m_pio_psr[port] & m_pio_osr[port];

	return (m_pio_odsr[port] & drive) | ~drive;
}

void at91sam7se_device::pio_update(u32 port, u32 old_level)
{
	u32 const level = pio_level(port);

	if (level != old_level)
		m_pio_out_cb[port](0, level, 0xffff'ffff);
}

template <u32 N>
void at91sam7se_device::pio_per_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_psr[N] |= data & mem_mask;

	pio_update(N, old);
}

template <u32 N>
void at91sam7se_device::pio_pdr_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_psr[N] &= ~(data & mem_mask);

	pio_update(N, old);
}

template <u32 N>
void at91sam7se_device::pio_oer_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_osr[N] |= data & mem_mask;

	pio_update(N, old);
}

template <u32 N>
void at91sam7se_device::pio_odr_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_osr[N] &= ~(data & mem_mask);

	pio_update(N, old);
}

template <u32 N>
void at91sam7se_device::pio_sodr_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_odsr[N] |= data & mem_mask;

	pio_update(N, old);
}

template <u32 N>
void at91sam7se_device::pio_codr_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = pio_level(N);
	m_pio_odsr[N] &= ~(data & mem_mask);

	pio_update(N, old);
}

template <u32 N>
u32 at91sam7se_device::pio_pdsr_r()
{
	u32 const drive = m_pio_psr[N] & m_pio_osr[N];

	return (m_pio_in_cb[N]() & ~drive) | (m_pio_odsr[N] & drive);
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
//  TC
//**************************************************************************

u32 at91sam7se_device::tc_divider(u32 ch) const
{
	// TIMER_CLOCK5 (MCK / 1024) only
	return ((m_tc_cmr[ch] & 7) == 4) ? 1024 : 0;
}

u64 at91sam7se_device::tc_edge(u32 ch) const
{
	// index of the last selected clock edge, counted from the free-running
	// MCK prescaler; only valid while a supported clock is selected
	return attotime_to_clocks(machine().time()) / tc_divider(ch);
}

u16 at91sam7se_device::tc_counter(u32 ch) const
{
	if (m_tc_clken[ch] && m_tc_running[ch] && tc_divider(ch))
	{
		u64 const edge = tc_edge(ch);

		if (edge > m_tc_last[ch])
			return m_tc_count[ch] + (edge - m_tc_last[ch]);
	}

	return m_tc_count[ch];
}

void at91sam7se_device::tc_sync(u32 ch)
{
	// account for the clock edges up to now, keeping the prescaler phase
	if (tc_divider(ch))
	{
		m_tc_count[ch] = tc_counter(ch);
		m_tc_last[ch] = std::max(m_tc_last[ch], tc_edge(ch));
	}
}

void at91sam7se_device::tc_schedule(u32 ch)
{
	u32 const divider = tc_divider(ch);

	if (!m_tc_clken[ch] || !m_tc_running[ch] || !divider)
	{
		m_tc_timer[ch]->adjust(attotime::never);

		return;
	}

	// schedule the next RC compare or 16-bit overflow, not every counter tick
	u32 ticks = 0x1'0000 - m_tc_count[ch];
	u32 const compare = u16(m_tc_rc[ch] - m_tc_count[ch]);

	if (compare)
		ticks = std::min(ticks, compare);

	m_tc_target[ch] = m_tc_last[ch] + ticks;

	attotime const when = clocks_to_attotime(m_tc_target[ch] * divider);
	attotime const now = machine().time();
	m_tc_timer[ch]->adjust((when > now) ? (when - now) : attotime::zero);
}

void at91sam7se_device::tc_update_irq(u32 ch)
{
	// level-sensitive request, cleared by reading TC_SR
	aic_set_source(12 + ch, (m_tc_sr[ch] & m_tc_imr[ch]) ? 1 : 0);
}

template <u32 N>
TIMER_CALLBACK_MEMBER(at91sam7se_device::tc_tick)
{
	m_tc_count[N] += m_tc_target[N] - m_tc_last[N];
	m_tc_last[N] = m_tc_target[N];

	if (!m_tc_count[N])
		m_tc_sr[N] |= 0x01; // COVFS

	if (m_tc_count[N] == m_tc_rc[N])
	{
		m_tc_sr[N] |= 0x10; // CPCS

		if (BIT(m_tc_cmr[N], 14))
			m_tc_count[N] = 0; // CPCTRG
	}

	tc_schedule(N);

	tc_update_irq(N);
}

template <u32 N>
void at91sam7se_device::tc_ccr_w(offs_t offset, u32 data, u32 mem_mask)
{
	data &= mem_mask;

	// a command without CLKEN, CLKDIS or SWTRG changes nothing
	if (!(data & 7))
		return;

	tc_sync(N);

	// CLKDIS has priority over CLKEN
	if (BIT(data, 1))
		m_tc_clken[N] = false;
	else if (BIT(data, 0))
		m_tc_clken[N] = true;

	if (BIT(data, 2)) // SWTRG
	{
		m_tc_count[N] = 0;

		if (m_tc_clken[N])
			m_tc_running[N] = true;
	}

	tc_schedule(N);
}

template <u32 N>
u32 at91sam7se_device::tc_cmr_r()
{
	return m_tc_cmr[N];
}

template <u32 N>
void at91sam7se_device::tc_cmr_w(offs_t offset, u32 data, u32 mem_mask)
{
	tc_sync(N);
	u32 const old_divider = tc_divider(N);
	COMBINE_DATA(&m_tc_cmr[N]);

	// count the edges of a newly selected clock from now
	if (tc_divider(N) && (tc_divider(N) != old_divider))
		m_tc_last[N] = tc_edge(N);

	if (BIT(m_tc_cmr[N], 15))
		LOGUNHANDLED("%s: TC%u waveform mode not supported\n", machine().describe_context(), N);

	if ((m_tc_cmr[N] & 7) != 4)
		LOGUNHANDLED("%s: TC%u clock %u not supported\n", machine().describe_context(), N, m_tc_cmr[N] & 7);

	tc_schedule(N);
}

template <u32 N>
u32 at91sam7se_device::tc_cv_r()
{
	return tc_counter(N);
}

template <u32 N>
u32 at91sam7se_device::tc_rc_r()
{
	return m_tc_rc[N];
}

template <u32 N>
void at91sam7se_device::tc_rc_w(offs_t offset, u32 data, u32 mem_mask)
{
	tc_sync(N);
	mem_mask &= 0xffff;
	COMBINE_DATA(&m_tc_rc[N]);

	tc_schedule(N);
}

template <u32 N>
u32 at91sam7se_device::tc_sr_r()
{
	// event bits are cleared on read
	u32 const result = m_tc_sr[N] | (m_tc_clken[N] ? 0x1'0000 : 0); // CLKSTA

	if (!machine().side_effects_disabled())
	{
		m_tc_sr[N] = 0;
		tc_update_irq(N);
	}

	return result;
}

template <u32 N>
void at91sam7se_device::tc_ier_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_tc_imr[N] |= data & mem_mask & 0xff;

	tc_update_irq(N);
}

template <u32 N>
void at91sam7se_device::tc_idr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_tc_imr[N] &= ~(data & mem_mask & 0xff);

	tc_update_irq(N);
}

template <u32 N>
u32 at91sam7se_device::tc_imr_r()
{
	return m_tc_imr[N];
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
