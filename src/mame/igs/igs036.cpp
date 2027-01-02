// license:BSD-3-Clause
// copyright-holders:David Haywood

/*
    TODO:
    - add support for missing peripherals (not needed at the moment)
    - move igs036crypt handling into here (currently tricky due to ddpdojt using RAM not ROM)
    - figure out if the igs_m036.cpp video emulation is an IGS036 feature that PGM2 ignores
      (and if so, move handling into here too)
*/

#include "emu.h"
#include "igs036.h"

#include "cpu/arm7/arm7core.h"
#include "machine/nvram.h"

#include <algorithm>
#include <iterator>

// unknown configuration, but uses MPU not MMU, so closer to ARM946ES
igs036_cpu_device::igs036_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: arm946es_cpu_device(mconfig, IGS036, tag, owner, clock, address_map_constructor(FUNC(igs036_cpu_device::onboard_peripherals), this))
	, m_arm_aic(*this, "arm_aic")
	, m_pio(*this, "pio")
	, m_tc(*this, "tc")
	, m_do_decrypt(*this)
{
}

u32 igs036_cpu_device::encryption_control_r()
{
	return m_has_decrypted ? 4U : 0U;
}

void igs036_cpu_device::encryption_control_w(offs_t offset, u32 data, u32 mem_mask)
{
	// The internal ROM uploads 256 key bytes, then writes 4 here before reading
	// the external program. Other control bits are unknown.
	if (BIT(mem_mask, 2))
	{
		m_has_decrypted = BIT(data, 2);
		m_do_decrypt(m_has_decrypted);
	}
}

void igs036_cpu_device::onboard_peripherals(address_map &map)
{
	map(0x0000'0000, 0x0000'3fff).rom().region(DEVICE_SELF, 0);

	// this NVRAM range appears to be internal to the CPU
	map(0x0200'0000, 0x0200'ffff).ram().share("sram");

	// IGS036 system peripherals, also used by PGM2.
	map(0xfffa'0000, 0xfffa'00c7).m(m_tc, FUNC(at91_tc_device::regs_map));
	map(0xffff'ec00, 0xffff'ec7f).nopw(); // TODO: static memory controller
	map(0xffff'ee00, 0xffff'ee57).nopw(); // TODO: bus matrix
	map(0xffff'f000, 0xffff'f14b).m(m_arm_aic, FUNC(arm_aic_device::regs_map));
	map(0xffff'f200, 0xffff'f247).nopw(); // TODO: debug UART
	map(0xffff'f400, 0xffff'f5ff).m(m_pio, FUNC(at91_pio_device::regs_map));
	// Several internal ROMs verify that bit 2 reads back set after enabling
	// decryption, and stop before the checksum if it is clear.
	map(0xffff'fa08, 0xffff'fa0b).rw(FUNC(igs036_cpu_device::encryption_control_r), FUNC(igs036_cpu_device::encryption_control_w));
	map(0xffff'fa0c, 0xffff'fa0f).lr32(NAME([] () -> u32 { return 0x180; })).nopw(); // startup ready, as in pgm2.cpp
	map(0xffff'fc00, 0xffff'fcff).rw(FUNC(igs036_cpu_device::encryption_r), FUNC(igs036_cpu_device::encryption_w));
	map(0xffff'fd00, 0xffff'fd0b).nopw(); // TODO: reset controller
	map(0xffff'fd20, 0xffff'fd27).nopw(); // TODO: real-time timer control
	map(0xffff'fd28, 0xffff'fd2b).lr32(NAME([this] () -> u32 { return machine().time().seconds(); }));
	map(0xffff'fd40, 0xffff'fd4b).nopw(); // TODO: watchdog
}

void igs036_cpu_device::device_add_mconfig(machine_config &config)
{
	arm946es_cpu_device::device_add_mconfig(config);

	ARM_AIC(config, m_arm_aic);
	m_arm_aic->irq_callback().set_inputline(DEVICE_SELF, ARM7_IRQ_LINE);
	m_arm_aic->fiq_callback().set_inputline(DEVICE_SELF, ARM7_FIRQ_LINE);

	AT91_PIO(config, m_pio);

	// Keep the peripheral time base separate from the provisional CPU PLL.
	// Scaling it with the HD core clock accelerates input scanning/debounce
	// and breaks normal coin/button operation in Hou Ye Leyuan.
	// TODO: TIMER_CLOCK5 may be the 32768 Hz slow clock here, no game seen so far selects it.
	AT91_TC(config, m_tc, 20_MHz_XTAL);
	m_tc->irq_callback<0>().set([this] (int state) { m_arm_aic->set_irq(6, state); });
	m_tc->irq_callback<1>().set([this] (int state) { m_arm_aic->set_irq(7, state); });
	m_tc->irq_callback<2>().set([this] (int state) { m_arm_aic->set_irq(8, state); });

	NVRAM(config, "sram", nvram_device::DEFAULT_ALL_0);
}

u8 igs036_cpu_device::encryption_r(offs_t offset)
{
	return m_encryption_table[offset];
}

void igs036_cpu_device::encryption_w(offs_t offset, u8 data)
{
	m_encryption_table[offset] = data;
	// FIXME: verify key changes while decryption is enabled on hardware.
	if (m_has_decrypted)
		m_do_decrypt(1);
}


void igs036_cpu_device::device_start()
{
	arm946es_cpu_device::device_start();

	save_item(NAME(m_has_decrypted));
	save_item(NAME(m_encryption_table));
}

void igs036_cpu_device::device_reset()
{
	arm946es_cpu_device::device_reset();

	std::fill(std::begin(m_encryption_table), std::end(m_encryption_table), 0);

	m_has_decrypted = false;
}

DEFINE_DEVICE_TYPE(IGS036,       igs036_cpu_device,       "igs036",       "IGS036")
