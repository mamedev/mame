// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
#ifndef MAME_MACHINE_ATMEL_ARM_PIO_H
#define MAME_MACHINE_ATMEL_ARM_PIO_H

#pragma once

DECLARE_DEVICE_TYPE(AT91_PIO, at91_pio_device)

class at91_pio_device : public device_t
{
public:
	at91_pio_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto in_callback() { return m_in_cb.bind(); }
	auto out_callback() { return m_out_cb.bind(); } // pin levels, lines that aren't driven are high

	void regs_map(address_map &map) ATTR_COLD;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_read32 m_in_cb;
	devcb_write32 m_out_cb;

	u32 m_psr;
	u32 m_osr;
	u32 m_odsr;
	u32 m_level;

	void update();

	void per_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void pdr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void oer_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void odr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void sodr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	void codr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	u32 pdsr_r();
};

#endif // MAME_MACHINE_ATMEL_ARM_PIO_H
