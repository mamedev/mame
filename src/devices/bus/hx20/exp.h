// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 expansion unit interface (CN7)

**********************************************************************

                +5 V    <--   *  1  2  *   --> +5 V
                D7      <->   *  3  4  *   <-> D6
                D5      <->   *  5  6  *   <-> D4
                D3      <->   *  7  8  *   <-> D2
                D1      <->   *  9 10  *   <-> D0
                IOCS_   <--   * 11 12  *   --> Vc
                A0      <--   * 13 14  *   --> A1
                A2      <--   * 15 16  *   --> A3
                A4      <--   * 17 18  *   --> A5
                A6      <--   * 19 20  *   --> A7
                A8      <--   * 21 22  *   --> A9
                A10     <--   * 23 24  *   --> A11
                A12     <--   * 25 26  *   --> A13
                A14     <--   * 27 28  *   --> A15
                              * 29 30  *   --> R/W_
                RESET_  <--   * 31 32  *   --> E
                ROM E   -->   * 33 34  *
                0 V     ---   * 35 36  *   --- 0 V
                              * 37 38  *
                              * 39 40  *

**********************************************************************/

#ifndef MAME_BUS_HX20_EXP_H
#define MAME_BUS_HX20_EXP_H

#pragma once


class device_hx20_expansion_interface;

class hx20_expansion_slot_device : public device_t, public device_single_card_slot_interface<device_hx20_expansion_interface>
{
public:
	template <typename T>
	hx20_expansion_slot_device(machine_config const &mconfig, char const *tag, device_t *owner, T &&opts, char const *dflt)
		: hx20_expansion_slot_device(mconfig, tag, owner, 0U)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}

	hx20_expansion_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	template <typename T> void set_space(T &&tag, int spacenum) { m_space.set_tag(std::forward<T>(tag), spacenum); }
	void set_view(memory_view &view) { m_view = &view; }

	void install_memory();

	address_space &space() const { return *m_space; }
	memory_view &view() const { return *m_view; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	required_address_space m_space;
	memory_view *m_view;
	device_hx20_expansion_interface *m_card;
};


class device_hx20_expansion_interface : public device_interface
{
public:
	virtual void install_memory() = 0;

protected:
	device_hx20_expansion_interface(const machine_config &mconfig, device_t &device);

	hx20_expansion_slot_device *m_slot;
};


DECLARE_DEVICE_TYPE(HX20_EXPANSION_SLOT, hx20_expansion_slot_device)

void hx20_expansion_cards(device_slot_interface &device);

#endif // MAME_BUS_HX20_EXP_H
