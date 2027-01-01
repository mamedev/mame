// license:BSD-3-Clause
// copyright-holders:Carl Lom
/***************************************************************************

    TMS320C6745/C6747 phase-locked loop controller (PLLC0)

    Reference: SPRUH91D chapter 7.

    SYSCLK1, the CPU clock, is OSCIN in bypass mode or the output of the
    PLL (OSCIN / PREDIV x PLLM / POSTDIV), divided by PLLDIV1. The PLL
    locks at once, and GO operations complete at once. Reserved bits read
    as they do on hardware.

    TODO:
    - the other SYSCLKs (the peripherals don't depend on their rates)
    - divider and AUXCLK enables have no effect
    - write protection (PLL_MASTER_LOCK in CFGCHIP0)
    - emulation performance counters

***************************************************************************/

#include "emu.h"
#include "tms320c6745_pllc.h"

#include <algorithm>


namespace {

// PLLCTL
enum : u32
{
	PLLEN = 1U << 0,
	PLLPWRDN = 1U << 1,
	PLLRST = 1U << 3, // active low
	PLLENSRC = 1U << 5
};

constexpr u32 PLLCTL_MASK = 0x013b;
constexpr u32 DIVIDER_MASK = 0x801f;

constexpr u32 ratio(u32 divider)
{
	return (divider & 0x1f) + 1;
}

} // anonymous namespace


DEFINE_DEVICE_TYPE(TMS320C6745_PLLC, tms320c6745_pllc_device, "tms320c6745_pllc", "TMS320C6745 PLL controller")


tms320c6745_pllc_device::tms320c6745_pllc_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock) :
	device_t(mconfig, TMS320C6745_PLLC, tag, owner, clock),
	m_sysclk1_cb(*this),
	m_update(nullptr)
{
}

void tms320c6745_pllc_device::device_start()
{
	m_update = timer_alloc(FUNC(tms320c6745_pllc_device::update_sysclk1), this);

	save_item(NAME(m_pllctl));
	save_item(NAME(m_ocsel));
	save_item(NAME(m_pllm));
	save_item(NAME(m_prediv));
	save_item(NAME(m_oscdiv));
	save_item(NAME(m_postdiv));
	save_item(NAME(m_pllcmd));
	save_item(NAME(m_alnctl));
	save_item(NAME(m_cken));
	save_item(NAME(m_plldiv));
	save_item(NAME(m_divider));
}

void tms320c6745_pllc_device::device_reset()
{
	m_pllctl = 0x0072; // bypass mode, PLL powered down and in reset
	m_ocsel = 0x0014;
	m_pllm = 0x0013;
	m_prediv = 0x8000;
	m_oscdiv = 0x8000;
	m_postdiv = 0x8001;
	m_pllcmd = 0;
	m_alnctl = 0x01ff;
	m_cken = 0x0003;

	static constexpr u32 PLLDIV_DEFAULT[SYSCLKS] = { 0x8000, 0x8001, 0x8002, 0x8003, 0x8002, 0x8000, 0x8005 };
	std::copy(std::begin(PLLDIV_DEFAULT), std::end(PLLDIV_DEFAULT), std::begin(m_plldiv));
	std::copy(std::begin(PLLDIV_DEFAULT), std::end(PLLDIV_DEFAULT), std::begin(m_divider));

	m_update->adjust(attotime::never);
	update_sysclk1(0);
}

void tms320c6745_pllc_device::map(address_map &map)
{
	map(0x000, 0x003).lr32(NAME([] () -> u32 { return 0x4481'3c00; })); // REVID
	map(0x0e4, 0x0e7).lr32(NAME([] () -> u32 { return 1; })); // RSTYPE: power-on reset
	map(0x100, 0x103).lr32(NAME([this] () -> u32 { return m_pllctl; })).w(FUNC(tms320c6745_pllc_device::pllctl_w));
	map(0x104, 0x107).lrw32(
			NAME([this] () -> u32 { return m_ocsel; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_ocsel); m_ocsel &= 0x1f; }));
	map(0x110, 0x113).lr32(NAME([this] () -> u32 { return m_pllm; })).w(FUNC(tms320c6745_pllc_device::pllm_w));
	map(0x114, 0x117).lr32(NAME([this] () -> u32 { return m_prediv; })).w(FUNC(tms320c6745_pllc_device::prediv_w));
	map(0x118, 0x123).lrw32(
			NAME([this] (offs_t offset) -> u32 { return m_plldiv[offset]; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { plldiv_w(offset, data, mem_mask); })); // PLLDIV1-PLLDIV3
	map(0x124, 0x127).lrw32(
			NAME([this] () -> u32 { return m_oscdiv; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_oscdiv); m_oscdiv &= DIVIDER_MASK; }));
	map(0x128, 0x12b).lr32(NAME([this] () -> u32 { return m_postdiv; })).w(FUNC(tms320c6745_pllc_device::postdiv_w));
	map(0x138, 0x13b).lr32(NAME([this] () -> u32 { return m_pllcmd; })).w(FUNC(tms320c6745_pllc_device::pllcmd_w));
	map(0x13c, 0x13f).lr32(NAME([] () -> u32 { return 0x0006; })); // PLLSTAT: STABLE, no GO operation in progress; reserved bit 1 reads 1
	map(0x140, 0x143).lrw32(
			NAME([this] () -> u32 { return m_alnctl; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_alnctl); m_alnctl &= 0x1ff; }));
	map(0x144, 0x147).r(FUNC(tms320c6745_pllc_device::dchange_r));
	map(0x148, 0x14b).lrw32(
			NAME([this] () -> u32 { return m_cken; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { COMBINE_DATA(&m_cken); m_cken &= 3; }));
	map(0x14c, 0x14f).lr32(NAME([this] () -> u32 { return m_cken; })); // CKSTAT
	map(0x150, 0x153).r(FUNC(tms320c6745_pllc_device::systat_r));
	map(0x160, 0x16f).lrw32(
			NAME([this] (offs_t offset) -> u32 { return m_plldiv[offset + 3]; }),
			NAME([this] (offs_t offset, u32 data, u32 mem_mask) { plldiv_w(offset + 3, data, mem_mask); })); // PLLDIV4-PLLDIV7
}

u32 tms320c6745_pllc_device::sysclk1_frequency() const
{
	// PLLEN only works with PLLENSRC clear; a PLL that isn't running is taken as bypassed
	u64 frequency = clock();
	if ((m_pllctl & (PLLENSRC | PLLRST | PLLPWRDN | PLLEN)) == (PLLRST | PLLEN))
		frequency = frequency * (m_pllm + 1) / (ratio(m_prediv) * ratio(m_postdiv));
	return frequency / ratio(m_divider[0]);
}

TIMER_CALLBACK_MEMBER(tms320c6745_pllc_device::update_sysclk1)
{
	m_sysclk1_cb(sysclk1_frequency());
}

void tms320c6745_pllc_device::plldiv_w(offs_t offset, u32 data, u32 mem_mask)
{
	// takes effect with the next GO operation
	COMBINE_DATA(&m_plldiv[offset]);
	m_plldiv[offset] &= DIVIDER_MASK;
}

void tms320c6745_pllc_device::pllctl_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_pllctl);
	m_pllctl = (m_pllctl & PLLCTL_MASK) | 0x0040; // reserved bit 6 reads 1

	// the CPU's time slice has to end before its clock changes
	m_update->adjust(attotime::zero);
}

void tms320c6745_pllc_device::pllm_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_pllm);
	m_pllm &= 0x1f;
	m_update->adjust(attotime::zero);
}

void tms320c6745_pllc_device::prediv_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_prediv);
	m_prediv &= DIVIDER_MASK;
	m_update->adjust(attotime::zero);
}

void tms320c6745_pllc_device::postdiv_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_postdiv);
	m_postdiv &= DIVIDER_MASK;
	m_update->adjust(attotime::zero);
}

void tms320c6745_pllc_device::pllcmd_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (!ACCESSING_BITS_0_7)
		return;

	// GOSET loads the new SYSCLK dividers; the bit stays set until it's written with 0
	m_pllcmd = data & 1;
	if (m_pllcmd)
	{
		std::copy(std::begin(m_plldiv), std::end(m_plldiv), std::begin(m_divider));
		m_update->adjust(attotime::zero);
	}
}

u32 tms320c6745_pllc_device::dchange_r()
{
	// ratios written but not in use yet
	u32 result = 0;
	for (u32 n = 0; n < SYSCLKS; n++)
	{
		if (ratio(m_plldiv[n]) != ratio(m_divider[n]))
			result |= 1U << n;
	}
	return result;
}

u32 tms320c6745_pllc_device::systat_r()
{
	u32 result = 0x0180; // reserved bits 7 and 8 read 1
	for (u32 n = 0; n < SYSCLKS; n++)
		result |= BIT(m_divider[n], 15) << n;
	return result;
}
