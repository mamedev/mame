// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  Light pen for the SigmaSoft Interactive Graphics Controller (IGC)

    The light pen connects to the Left input device connector, which it
    can share with a joystick. This header is private to bus/heathzenith/h19.

****************************************************************************/

#ifndef MAME_BUS_HEATHZENITH_H19_IGC_LIGHTPEN_H
#define MAME_BUS_HEATHZENITH_H19_IGC_LIGHTPEN_H

#pragma once

#include "screen.h"

#include <utility>


namespace bus::heathzenith::h19 {

class device_igc_lightpen_interface;

/**
 * Light pen signals of the IGC's Left input device connector
 */
class igc_lightpen_port_device : public device_t, public device_single_card_slot_interface<device_igc_lightpen_interface>
{
public:
	template <typename T>
	igc_lightpen_port_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&opts, const char *dflt)
		: igc_lightpen_port_device(mconfig, tag, owner, 0)
	{
		set_options(std::forward<T>(opts), dflt, false);
	}
	igc_lightpen_port_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	template <typename T> void set_screen_tag(T &&tag) { m_screen.set_tag(std::forward<T>(tag)); }

	// active low light pen strobe
	auto lpstb_callback() { return m_lpstb_cb.bind(); }

	// data lines driven by the pen, released when nothing is connected
	u8 data_r();

	// card interface
	screen_device &screen() const { return *m_screen; }
	void lpstb_w(int state) { m_lpstb_cb(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

private:
	required_device<screen_device> m_screen;
	devcb_write_line m_lpstb_cb;

	device_igc_lightpen_interface *m_card;
};

/**
 * Light pen plugged into the IGC
 */
class device_igc_lightpen_interface : public device_interface
{
public:
	virtual u8 data_r();

protected:
	device_igc_lightpen_interface(const machine_config &mconfig, device_t &device);

	igc_lightpen_port_device *const m_port;
};

void igc_lightpen_devices(device_slot_interface &device);

} // namespace bus::heathzenith::h19

DECLARE_DEVICE_TYPE_NS(HEATH_IGC_LIGHTPEN_PORT, bus::heathzenith::h19, igc_lightpen_port_device)

#endif // MAME_BUS_HEATHZENITH_H19_IGC_LIGHTPEN_H
