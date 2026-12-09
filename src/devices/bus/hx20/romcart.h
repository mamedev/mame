// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 ROM cartridge

**********************************************************************/

#ifndef MAME_BUS_HX20_ROMCART_H
#define MAME_BUS_HX20_ROMCART_H

#pragma once

#include "pac.h"

#include "bus/generic/slot.h"


class hx20_romcart_device : public device_t, public device_hx20_pac_interface
{
public:
	hx20_romcart_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// device_hx20_pac_interface implementation
	virtual void mo1_w(int state) override;
	virtual void mo2_w(int state) override;
	virtual void sio2_w(int state) override;
	virtual void sio3_w(int state) override;
	virtual void sio4_w(int state) override;

	virtual int mi1_r() override;
	virtual int si1_r() override;
	virtual int sio1_r() override;

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

private:
	required_device<generic_slot_device> m_rom;

	uint16_t m_counter;
	uint8_t m_sr;
	uint8_t m_mo1;
	uint8_t m_mo2;
	uint8_t m_clear;
	uint8_t m_srclr;
	uint8_t m_power;

	DECLARE_DEVICE_IMAGE_LOAD_MEMBER(rom_load);
};


DECLARE_DEVICE_TYPE(HX20_ROMCART, hx20_romcart_device)

#endif // MAME_BUS_HX20_ROMCART_H
