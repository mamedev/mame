// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson Model-160 micro printer mechanism

    A four solenoid print head on a lead cam carriage prints one 144 dot
    line per cam revolution, each head covering 36 adjacent dots. The
    motor drives a tachogenerator that delivers the timing signal TS, and
    a reed switch on the lead cam delivers one reset pulse RS per dot line.

        MOTOR   motor drive, active high
        BRAKE   motor short-circuit brake, active high
        A..D    print solenoids, active high, A covering the leftmost
                36 dots and firing first after the reset pulse

        TS      timing detector, toggles 252 times per dot line
        RS      reset detector, active low

**********************************************************************/

#ifndef MAME_MACHINE_EPSON_M160_H
#define MAME_MACHINE_EPSON_M160_H

#pragma once

#include "machine/bitmap_printer.h"


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> epson_m160_device

class epson_m160_device : public device_t
{
public:
	// construction/destruction
	epson_m160_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// configuration
	auto ts_handler() { return m_ts_cb.bind(); }
	auto rs_handler() { return m_rs_cb.bind(); }

	void motor_w(int state);
	void brake_w(int state);
	void head_w(int head, int state);

	int ts_r() const { return m_ts; }
	int rs_r() const { return m_rs; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(ts_tick);
	TIMER_CALLBACK_MEMBER(rs_tick);

	void update_motor();
	void print_dot(int head);

	required_device<bitmap_printer_device> m_bitmap_printer;

	devcb_write_line m_ts_cb;
	devcb_write_line m_rs_cb;

	emu_timer *m_ts_timer;
	emu_timer *m_rs_timer;

	uint8_t m_motor;
	uint8_t m_brake;
	bool m_running;
	uint8_t m_heads;
	uint8_t m_ts;
	uint8_t m_rs;
	uint8_t m_step;
};


// device type definition
DECLARE_DEVICE_TYPE(EPSON_M160, epson_m160_device)


#endif // MAME_MACHINE_EPSON_M160_H
