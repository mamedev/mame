// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_M5_EXPANDER_H
#define MAME_BUS_M5_EXPANDER_H

#pragma once

#include "slot.h"


// ======================> m5_expander_device (EB-5 and EC-5 slot expansions)

class m5_expander_device : public device_t,
							public device_m5_cart_interface
{
protected:
	m5_expander_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, u32 slots);

	// device_t implementation
	virtual void device_resolve_objects() override ATTR_COLD;
	virtual void device_start() override ATTR_COLD { }
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	optional_device_array<m5_cart_slot_device, 3> m_slot;
	u32 const m_slots;
};


// ======================> m5_eb5_device

class m5_eb5_device : public m5_expander_device
{
public:
	m5_eb5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
};


// ======================> m5_ec5_device

class m5_ec5_device : public m5_expander_device
{
public:
	m5_ec5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_ROM_EB5, m5_eb5_device)
DECLARE_DEVICE_TYPE(M5_ROM_EC5, m5_ec5_device)

#endif // MAME_BUS_M5_EXPANDER_H
