// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Ales Dlabac
#ifndef MAME_BUS_M5_RAMBANK_H
#define MAME_BUS_M5_RAMBANK_H

#pragma once

#include "slot.h"


// ======================> m5_rambank_device (base for the homebrew 64KB RAM carts)

class m5_rambank_device : public device_t,
							public device_m5_cart_interface
{
public:
	virtual std::error_condition initialize_cartridge(std::string &message) override;

protected:
	m5_rambank_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// map the card in the slot view entry (once)
	virtual void install_memory(memory_view::memory_view_entry &page, address_space &io) = 0;
	// select the power-up configuration
	virtual void reset_mode() = 0;

	memory_share_creator<u8> m_cart_ram;
	u8 m_ram_mode;
	bool m_installed;
};


// ======================> m5_64kbi_device

class m5_64kbi_device : public m5_rambank_device
{
public:
	m5_64kbi_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	// device_t implementation
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

	virtual void install_memory(memory_view::memory_view_entry &page, address_space &io) override;
	virtual void reset_mode() override;

private:
	u8 mode_r();
	void mode_w(u8 data);
	void update_map();

	required_ioport m_dsw;
	memory_view m_mon_view;
	memory_view m_low_view;
};


// ======================> m5_64kbf_device

class m5_64kbf_device : public m5_rambank_device
{
public:
	m5_64kbf_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual std::error_condition initialize_cartridge(std::string &message) override;

protected:
	virtual void install_memory(memory_view::memory_view_entry &page, address_space &io) override;
	virtual void reset_mode() override;

private:
	void mode_w(u8 data);
	void update_map();

	memory_view m_low_view;
	memory_view m_high_view;
};


// ======================> m5_64krx_device

class m5_64krx_device : public m5_rambank_device
{
public:
	m5_64krx_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual std::error_condition initialize_cartridge(std::string &message) override;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

	virtual void install_memory(memory_view::memory_view_entry &page, address_space &io) override;
	virtual void reset_mode() override;

private:
	void mode_w(u8 data);
	void update_map();

	required_ioport m_dsw;
	memory_bank_array_creator<6> m_bank;
	std::unique_ptr<u8 []> m_blank;
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_ROM_64KBI, m5_64kbi_device)
DECLARE_DEVICE_TYPE(M5_ROM_64KBF, m5_64kbf_device)
DECLARE_DEVICE_TYPE(M5_ROM_64KRX, m5_64krx_device)

#endif // MAME_BUS_M5_RAMBANK_H
