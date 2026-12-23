// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson H00BR bar code wand

**********************************************************************/

#ifndef MAME_BUS_HX20_WAND_H
#define MAME_BUS_HX20_WAND_H

#pragma once

#include "bcr.h"

#include "machine/bcreader.h"


class hx20_wand_device : public device_t, public device_hx20_bcr_interface
{
public:
	hx20_wand_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// device_hx20_bcr_interface implementation
	virtual void power_w(int state) override;

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

private:
	required_device<barcode_reader_device> m_reader;
	required_ioport m_config;

	emu_timer *m_poll_timer;
	emu_timer *m_run_timer;

	uint8_t m_power;
	uint8_t m_data;
	bool m_scanning;
	uint8_t m_pixels[256];
	uint16_t m_length;
	uint16_t m_pos;

	TIMER_CALLBACK_MEMBER(poll_tick);
	TIMER_CALLBACK_MEMBER(run_tick);

	void output(int state);
	void start_scan();
};


DECLARE_DEVICE_TYPE(HX20_WAND, hx20_wand_device)

#endif // MAME_BUS_HX20_WAND_H
