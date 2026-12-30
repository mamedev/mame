// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_M5_ROM_H
#define MAME_BUS_M5_ROM_H

#pragma once

#include "slot.h"


// ======================> m5_rom_device

class m5_rom_device : public device_t,
						public device_m5_cart_interface
{
public:
	// construction/destruction
	m5_rom_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual std::error_condition initialize_cartridge(std::string &message) override;

protected:
	m5_rom_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device_t implementation
	virtual void device_start() override ATTR_COLD { }
};


// ======================> m5_em5_device

class m5_em5_device : public device_t,
						public device_m5_cart_interface
{
public:
	// construction/destruction
	m5_em5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual std::error_condition initialize_cartridge(std::string &message) override;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	memory_share_creator<u8> m_cart_ram;
	bool m_installed;
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_ROM_STD, m5_rom_device)
DECLARE_DEVICE_TYPE(M5_ROM_EM5, m5_em5_device)

#endif // MAME_BUS_M5_ROM_H
