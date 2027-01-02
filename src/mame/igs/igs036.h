// license:BSD-3-Clause
// copyright-holders:David Haywood
#ifndef MAME_IGS_IGS036_H
#define MAME_IGS_IGS036_H

#pragma once

#include "cpu/arm7/arm7.h"
#include "machine/atmel_arm_aic.h"
#include "machine/atmel_arm_pio.h"
#include "machine/atmel_arm_tc.h"

class igs036_cpu_device : public arm946es_cpu_device
{
public:
	// construction/destruction
	igs036_cpu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	void set_aic_irq(int level, int state) { m_arm_aic->set_irq(level, state); }

	u8 const *get_encryption_table() const { return m_encryption_table; }

	auto set_gpio_r() { return m_pio.lookup()->in_callback(); }
	auto set_gpio_w() { return m_pio.lookup()->out_callback(); }
	auto set_do_decrypt() { return m_do_decrypt.bind(); }

	bool get_has_decrypted() const { return m_has_decrypted; }

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void onboard_peripherals(address_map &map) ATTR_COLD;

	u32 encryption_control_r();
	void encryption_control_w(offs_t offset, u32 data, u32 mem_mask);
	u8 encryption_r(offs_t offset);
	void encryption_w(offs_t offset, u8 data);

	required_device<arm_aic_device> m_arm_aic;
	required_device<at91_pio_device> m_pio;
	required_device<at91_tc_device> m_tc;
	devcb_write_line m_do_decrypt;

	u8 m_encryption_table[0x100];
	bool m_has_decrypted;
};

DECLARE_DEVICE_TYPE(IGS036,       igs036_cpu_device)

#endif // MAME_IGS_IGS036_H
