// license:BSD-3-Clause
// copyright-holders:Jon Guidry
/*********************************************************************

    Tomy Tutor/Pyuuta cartridge slot

*********************************************************************/
#ifndef MAME_BUS_TUTOR_SLOT_H
#define MAME_BUS_TUTOR_SLOT_H

#pragma once

#include "imagedev/cartrom.h"


class tutor_cart_slot_device;


class device_tutor_cart_interface : public device_interface
{
public:
	virtual std::pair<std::error_condition, std::string> load() { return std::make_pair(std::error_condition(), std::string()); }

	// system has written to the cartridge enable/disable ports
	virtual void enable_w(int state) { }

	// true if the cartridge drives the bus instead of the system ROM
	virtual bool selected(offs_t address) const = 0;

	// full CPU address, only called for addresses the cartridge selects
	virtual u8 read(offs_t address) = 0;
	virtual void write(offs_t address, u8 data) { }

protected:
	device_tutor_cart_interface(const machine_config &mconfig, device_t &device);

	memory_region *cart_rom_region();

private:
	tutor_cart_slot_device *const m_slot;
};


class tutor_cart_slot_device :
	public device_t,
	public device_cartrom_image_interface,
	public device_single_card_slot_interface<device_tutor_cart_interface>
{
public:
	template <typename T>
	tutor_cart_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&opts, const char *dflt) :
		tutor_cart_slot_device(mconfig, tag, owner, u32(0))
	{
		set_options(std::forward<T>(opts), dflt, false);
	}

	tutor_cart_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// device_image_interface implementation
	virtual std::pair<std::error_condition, std::string> call_load() override;
	virtual void call_unload() override { }
	virtual bool is_reset_on_load() const noexcept override { return true; }
	virtual const char *image_interface() const noexcept override { return "tutor_cart"; }
	virtual const char *file_extensions() const noexcept override { return "bin"; }

	// device_slot_interface implementation
	virtual std::string get_default_card_software(get_default_card_software_hook &hook) const override;

	void enable_w(int state) { if (inserted()) m_cart->enable_w(state); }
	bool selected(offs_t address) const { return inserted() && m_cart->selected(address); }
	u8 read(offs_t address) { return m_cart->read(address); }
	void write(offs_t address, u8 data) { m_cart->write(address, data); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	bool inserted() const { return m_cart && exists(); }

	device_tutor_cart_interface *m_cart;

	friend class device_tutor_cart_interface;
};


void tutor_cart(device_slot_interface &device);

DECLARE_DEVICE_TYPE(TUTOR_CART_SLOT, tutor_cart_slot_device)

#endif // MAME_BUS_TUTOR_SLOT_H
