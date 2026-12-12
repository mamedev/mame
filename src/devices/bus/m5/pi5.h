// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_M5_PI5_H
#define MAME_BUS_M5_PI5_H

#pragma once

#include "slot.h"

#include "machine/i8255.h"


// PI-5 parallel interface cart, used to connect the FD-5 floppy disk unit

class m5_pi5_port_device;


// ======================> device_m5_pi5_interface (device on the PI-5 parallel port)

class device_m5_pi5_interface : public device_interface
{
public:
	virtual ~device_m5_pi5_interface();

	// 8255 ports, seen from the m.5 side
	virtual u8 pa_r() { return 0xff; }
	virtual void pa_w(u8 data) { }
	virtual void pb_w(u8 data) { }
	virtual u8 pc_r() { return 0xff; }

protected:
	device_m5_pi5_interface(const machine_config &mconfig, device_t &device);

	// the PI-5 8255, for the handshake lines driven by the peripheral
	i8255_device &ppi();

private:
	friend class m5_pi5_port_device;
	m5_pi5_port_device *m_port;
};


// ======================> m5_pi5_port_device

class m5_pi5_port_device : public device_t,
							public device_single_card_slot_interface<device_m5_pi5_interface>
{
public:
	template <typename T>
	m5_pi5_port_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&opts, const char *dflt)
		: m5_pi5_port_device(mconfig, tag, owner, 0)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}

	m5_pi5_port_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	template <typename T> void set_ppi(T &&tag) { m_ppi.set_tag(std::forward<T>(tag)); }

	u8 pa_r() { return m_card ? m_card->pa_r() : 0xff; }
	void pa_w(u8 data) { if (m_card) m_card->pa_w(data); }
	void pb_w(u8 data) { if (m_card) m_card->pb_w(data); }
	u8 pc_r() { return m_card ? m_card->pc_r() : 0xff; }

	i8255_device &ppi() { return *m_ppi; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	required_device<i8255_device> m_ppi;
	device_m5_pi5_interface *m_card;
};


// ======================> m5_pi5_device

class m5_pi5_device : public device_t,
						public device_m5_cart_interface
{
public:
	m5_pi5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	required_device<i8255_device> m_ppi;
	required_device<m5_pi5_port_device> m_port;
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_PI5_PORT, m5_pi5_port_device)
DECLARE_DEVICE_TYPE(M5_ROM_PI5, m5_pi5_device)

#endif // MAME_BUS_M5_PI5_H
