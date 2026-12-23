// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 bar code reader port

**********************************************************************/

#ifndef MAME_BUS_HX20_BCR_H
#define MAME_BUS_HX20_BCR_H

#pragma once


class device_hx20_bcr_interface;

class hx20_bcr_slot_device : public device_t, public device_single_card_slot_interface<device_hx20_bcr_interface>
{
public:
	template <typename T>
	hx20_bcr_slot_device(machine_config const &mconfig, char const *tag, device_t *owner, T &&opts, char const *dflt)
		: hx20_bcr_slot_device(mconfig, tag, owner, 0U)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}

	hx20_bcr_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	auto data_handler() { return m_write_data.bind(); }

	// host to card
	void power_w(int state);

	// card interface
	void data_w(int state) { m_write_data(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	devcb_write_line m_write_data;

	device_hx20_bcr_interface *m_card;
};


class device_hx20_bcr_interface : public device_interface
{
public:
	virtual void power_w(int state) { }

protected:
	device_hx20_bcr_interface(const machine_config &mconfig, device_t &device);

	hx20_bcr_slot_device *m_slot;
};


DECLARE_DEVICE_TYPE(HX20_BCR_SLOT, hx20_bcr_slot_device)

void hx20_bcr_cards(device_slot_interface &device);

#endif // MAME_BUS_HX20_BCR_H
