// license:BSD-3-Clause
// copyright-holders:friol
/***************************************************************************

    Cromemco CKBA serial keyboard (HLE)

***************************************************************************/

#ifndef MAME_CROMEMCO_C10_KBD_H
#define MAME_CROMEMCO_C10_KBD_H

#pragma once

#include "machine/keyboard.h"
#include "sound/beep.h"
#include "diserial.h"


class cromemco_ckba_device : public device_t,
							public device_buffered_serial_interface<16>,
							protected device_matrix_keyboard_interface<4>
{
public:
	cromemco_ckba_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto txd_callback() { return m_txd_cb.bind(); }

	void rxd_w(int state) { rx_w(state); }

protected:
	// device_t implementation
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_buffered_serial_interface implementation
	virtual void tra_callback() override;
	virtual void received_byte(u8 byte) override;

	// device_matrix_keyboard_interface implementation
	virtual void key_make(u8 row, u8 column) override;
	virtual void key_repeat(u8 row, u8 column) override;
	virtual void key_break(u8 row, u8 column) override;

private:
	TIMER_CALLBACK_MEMBER(beep_off);

	void set_defaults();
	void beep(int msec);
	void command(u8 code);
	int translate(u8 row, u8 column) const;

	devcb_write_line m_txd_cb;
	required_device<beep_device> m_beeper;
	required_ioport m_modifiers;

	emu_timer *m_beep_timer;

	u8 m_repeat_rate;
	bool m_click;
	bool m_numeric;
};


DECLARE_DEVICE_TYPE(CROMEMCO_CKBA, cromemco_ckba_device)

#endif // MAME_CROMEMCO_C10_KBD_H
