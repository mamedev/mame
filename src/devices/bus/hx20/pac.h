// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 microcassette/ROM cartridge interface (CN8)

**********************************************************************

                +5 V    <--   *  1
                +5 V    <--   *  2
                0 V     ---   *  3
                0 V     ---   *  4
                MO1     <--   *  5
                MO2     <--   *  6
                MI1     -->   *  7
                VB      <--   *  8
                SIO4    <--   *  9
                SIO3    <--   * 10
                SIO2    <--   * 11
                SO1     <--   * 12
                SIO1    -->   * 13
                SI1     -->   * 14

**********************************************************************/

#ifndef MAME_BUS_HX20_PAC_H
#define MAME_BUS_HX20_PAC_H

#pragma once


class device_hx20_pac_interface;

class hx20_pac_slot_device : public device_t, public device_single_card_slot_interface<device_hx20_pac_interface>
{
public:
	template <typename T>
	hx20_pac_slot_device(machine_config const &mconfig, char const *tag, device_t *owner, T &&opts, char const *dflt)
		: hx20_pac_slot_device(mconfig, tag, owner, 0U)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}

	hx20_pac_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	auto si1_handler() { return m_write_si1.bind(); }

	// host to card
	void mo1_w(int state);
	void mo2_w(int state);
	void so1_w(int state);
	void sio2_w(int state);
	void sio3_w(int state);
	void sio4_w(int state);

	// card to host
	int mi1_r();
	int si1_r();
	int sio1_r();

	// card interface
	void si1_w(int state) { m_write_si1(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	devcb_write_line m_write_si1;

	device_hx20_pac_interface *m_card;
};


class device_hx20_pac_interface : public device_interface
{
public:
	virtual void mo1_w(int state) { }
	virtual void mo2_w(int state) { }
	virtual void so1_w(int state) { }
	virtual void sio2_w(int state) { }
	virtual void sio3_w(int state) { }
	virtual void sio4_w(int state) { }

	virtual int mi1_r() = 0;
	virtual int si1_r() = 0;
	virtual int sio1_r() = 0;

protected:
	device_hx20_pac_interface(const machine_config &mconfig, device_t &device);

	hx20_pac_slot_device *m_slot;
};


DECLARE_DEVICE_TYPE(HX20_PAC_SLOT, hx20_pac_slot_device)

void hx20_pac_cards(device_slot_interface &device);

#endif // MAME_BUS_HX20_PAC_H
