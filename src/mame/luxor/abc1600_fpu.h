// license:BSD-3-Clause
// copyright-holders:Peter Odelvall | pod63
/**********************************************************************

    Luxor ABC 1600 floating point option slot

    The option board is fitted in the 68008 socket, and carries the
    CPU itself.

**********************************************************************/

#ifndef MAME_LUXOR_ABC1600_FPU_H
#define MAME_LUXOR_ABC1600_FPU_H

#pragma once

#include "machine/ns32081.h"


// ======================> device_abc1600_fpu_interface

class device_abc1600_fpu_interface : public device_interface
{
public:
	// supervisor data accesses at 80000h-FFFFFh
	virtual uint8_t fpu_r(offs_t offset) = 0;
	virtual void fpu_w(offs_t offset, uint8_t data) = 0;

protected:
	device_abc1600_fpu_interface(const machine_config &mconfig, device_t &device);
};


// ======================> abc1600_fpu_slot_device

class abc1600_fpu_slot_device : public device_t, public device_single_card_slot_interface<device_abc1600_fpu_interface>
{
public:
	template <typename T>
	abc1600_fpu_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, T &&opts, const char *dflt) :
		abc1600_fpu_slot_device(mconfig, tag, owner, clock)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}
	abc1600_fpu_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	uint8_t read(offs_t offset) { return m_card ? m_card->fpu_r(offset) : 0; }
	void write(offs_t offset, uint8_t data) { if (m_card) m_card->fpu_w(offset, data); }

protected:
	virtual void device_start() override ATTR_COLD;

private:
	device_abc1600_fpu_interface *m_card;
};


// ======================> abc1600_fpu_5156_device

class abc1600_fpu_5156_device : public device_t, public device_abc1600_fpu_interface
{
public:
	abc1600_fpu_5156_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_abc1600_fpu_interface implementation
	virtual uint8_t fpu_r(offs_t offset) override;
	virtual void fpu_w(offs_t offset, uint8_t data) override;

private:
	void spc_w(int state) { if (!state) m_done = true; }

	required_device<ns32081_device> m_fpu;

	bool m_done;
	uint8_t m_hi;
	uint8_t m_lo;
};


void abc1600_fpu_cards(device_slot_interface &device);

DECLARE_DEVICE_TYPE(ABC1600_FPU_SLOT, abc1600_fpu_slot_device)
DECLARE_DEVICE_TYPE(ABC1600_FPU_5156, abc1600_fpu_5156_device)

#endif // MAME_LUXOR_ABC1600_FPU_H
