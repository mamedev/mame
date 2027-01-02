// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    TeleNova Compis J5 control and measurement port emulation

**********************************************************************

    6-pin DIN (IEC 60130-9 / DIN 45322 6/240°)

        1   output, open collector (8255 PC0)
        2   output, open collector (8255 PC1)
        3   0V
        4   input, pulled up (8255 PB0)
        5   input, pulled up (8255 PB1)
        6   +5V

**********************************************************************/

#ifndef MAME_BUS_COMPIS_J5_H
#define MAME_BUS_COMPIS_J5_H

#pragma once

#include "imagedev/cartrom.h"


class compis_j5_slot_device;


class device_compis_j5_interface : public device_interface
{
public:
	virtual std::pair<std::error_condition, std::string> load(device_image_interface &image);

	virtual void pin1_w(int state);
	virtual void pin2_w(int state);

protected:
	device_compis_j5_interface(const machine_config &mconfig, device_t &device);

	compis_j5_slot_device *const m_slot;
};


class compis_j5_slot_device : public device_t,
							  public device_rom_image_interface,
							  public device_single_card_slot_interface<device_compis_j5_interface>
{
public:
	template <typename T>
	compis_j5_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&opts, const char *dflt)
		: compis_j5_slot_device(mconfig, tag, owner)
	{
		set_options(std::forward<T>(opts), dflt, false);
	}
	compis_j5_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	auto pin4_handler() { return m_write_pin4.bind(); }
	auto pin5_handler() { return m_write_pin5.bind(); }

	// computer interface
	void pin1_w(int state) { if (m_card) m_card->pin1_w(state); }
	void pin2_w(int state) { if (m_card) m_card->pin2_w(state); }

	// card interface
	void pin4_w(int state) { m_write_pin4(state); }
	void pin5_w(int state) { m_write_pin5(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

	// device_image_interface implementation
	virtual std::pair<std::error_condition, std::string> call_load() override;
	virtual bool is_reset_on_load() const noexcept override { return true; }
	virtual const char *image_interface() const noexcept override { return "compis_j5"; }
	virtual const char *file_extensions() const noexcept override { return "bin"; }

	// device_slot_interface implementation
	virtual std::string get_default_card_software(get_default_card_software_hook &hook) const override;

private:
	devcb_write_line m_write_pin4;
	devcb_write_line m_write_pin5;

	device_compis_j5_interface *m_card;
};


DECLARE_DEVICE_TYPE(COMPIS_J5_SLOT, compis_j5_slot_device)


void compis_j5_devices(device_slot_interface &device);


#endif // MAME_BUS_COMPIS_J5_H
