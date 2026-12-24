// license:BSD-3-Clause
// copyright-holders:Carl Lom
#ifndef MAME_CPU_TMS320C6X_TMS320C6745_H
#define MAME_CPU_TMS320C6X_TMS320C6745_H

#pragma once

#include "tms320c6745_edma.h"
#include "tms320c6745_gpio.h"
#include "tms320c6745_i2c.h"
#include "tms320c6745_mcasp.h"
#include "tms320c6745_pllc.h"
#include "tms320c6745_psc.h"
#include "tms320c6745_spi.h"
#include "tms320c6745_timer.h"
#include "tms320c674x.h"

class tms320c6745_device : public tms320c674x_device
{
public:
	tms320c6745_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock);

	// BOOT[15:0] pin levels latched at reset (SYSCFG BOOTCFG)
	void set_boot_pins(u16 pins) { m_boot_pins = pins; }

	// peripheral connections
	template <typename... T> void set_spi_transfer_callback(u32 n, T &&... args) { m_spi[n].lookup()->set_transfer_callback(std::forward<T>(args)...); }
	auto spi_scs0(u32 n) { return m_spi[n].lookup()->scs0(); }
	template <u32 Bank> auto gpio_out() { return m_gpio.lookup()->out<Bank>(); }
	void set_mcasp_ahclk(u32 n, XTAL const &clock) { m_mcasp[n].lookup()->set_clock(clock); }
	template <u32 Serializer> auto mcasp_axr_w(u32 n) { return m_mcasp[n].lookup()->axr_w<Serializer>(); }
	template <u32 Serializer> auto mcasp_axr_r(u32 n) { return m_mcasp[n].lookup()->axr_r<Serializer>(); }
	template <typename... T> void set_i2c_start_callback(u32 n, T &&... args) { m_i2c[n].lookup()->set_start_callback(std::forward<T>(args)...); }
	template <typename... T> void set_i2c_write_callback(u32 n, T &&... args) { m_i2c[n].lookup()->set_write_callback(std::forward<T>(args)...); }
	template <typename... T> void set_i2c_read_callback(u32 n, T &&... args) { m_i2c[n].lookup()->set_read_callback(std::forward<T>(args)...); }
	template <typename... T> void set_i2c_stop_callback(u32 n, T &&... args) { m_i2c[n].lookup()->set_stop_callback(std::forward<T>(args)...); }

	void gpio_in_w(u32 bank, u16 data) { m_gpio->in_w(bank, data); }
	// PINMUXn, for a host to tell which peripheral drives a shared pin
	u32 pinmux(u32 n) const { return m_syscfg[0x120 / 4 + n]; }

protected:
	// device_t implementation
	virtual tiny_rom_entry const *device_rom_region() const override ATTR_COLD;

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	void internal_map(address_map &map) ATTR_COLD;
	void intc_map(address_map &map) ATTR_COLD;

	// interrupt controller; system events 4-127 come from the peripherals
	template <u32 N> void event_w(int state)
	{
		if (state)
			event(N);
	}
	void event(u32 n);
	void route(u32 n);
	void update_combined();
	void evtset_w(offs_t offset, u32 data);
	void evtclr_w(offs_t offset, u32 data);

	required_device<tms320c6745_pllc_device> m_pllc;
	required_device_array<tms320c6745_psc_device, 2> m_psc;
	required_device_array<tms320c6745_timer_device, 2> m_timer;
	required_device_array<tms320c6745_spi_device, 2> m_spi;
	required_device<tms320c6745_gpio_device> m_gpio;
	required_device_array<tms320c6745_i2c_device, 2> m_i2c;
	required_device_array<tms320c6745_mcasp_device, 2> m_mcasp;
	required_device<tms320c6745_edma_device> m_edma;

	u16 m_boot_pins;
	u32 m_syscfg[0x1000 / 4];

	u32 m_evtflag[4];
	u32 m_evtmask[4];
	u32 m_intmux[3];
	u8 m_combined;
};

DECLARE_DEVICE_TYPE(TMS320C6745, tms320c6745_device)

#endif // MAME_CPU_TMS320C6X_TMS320C6745_H
