// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    H-Pattern Shifter Helper

    This simplifies playing games that use an H-pattern shifter with no
    neutral switch using a variety of input devices.  The user can
    select sticky buttons with a neutral button, toggling buttons (press
    the button for the selected gear to return to neutral), a sequential
    shifter (buttons to shift up and down), and a real H-pattern
    shifter.  The default is for a four-position shifter, but the number
    of positions can be configured.

    gears_r returns a value with a bits set for the selected gear (bit 0
    for first gear, bit 1 for second gear, etc.), or no bits set if
    neutral is selected.

    The system should supply the following inputs:
    * Gear buttons (one for each position):
      Call gear_button on change with 1-based gear number as parameter.
      Conditionally enable on
      ("shifter:CONF", H_MASK, EQUALS, H_ON)
    * Neutral button:
      Call gear_button on change with 0 as parameter.
      Conditionally enable on
      ("shifter:CONF", N_MASK, EQUALS, N_ON)
    * Shift down/up button:
      Call shift_button on change with 0/1 as parameter.
      Conditionally enable on
      ("shifter:CONF", SEQ_MASK, EQUALS, SEQ_ON)

    gears_r returns the switches with bit n set while gear n + 1 is
    engaged; the driver places them and sets their polarity.

***************************************************************************/

#ifndef MAME_SHARED_HSHIFT_HELPER_H
#define MAME_SHARED_HSHIFT_HELPER_H

#pragma once


// simplify input ports - can't avoid preprocessor for this
#define HSHIFT_CONDITION_H(tag)    PORT_CONDITION(tag ":CONF", hshift_helper_device::H_MASK, EQUALS, hshift_helper_device::H_ON)
#define HSHIFT_CONDITION_N(tag)    PORT_CONDITION(tag ":CONF", hshift_helper_device::N_MASK, EQUALS, hshift_helper_device::N_ON)
#define HSHIFT_CONDITION_SEQ(tag)  PORT_CONDITION(tag ":CONF", hshift_helper_device::SEQ_MASK, EQUALS, hshift_helper_device::SEQ_ON)


class hshift_helper_device : public device_t
{
public:
	static constexpr ioport_value H_MASK     = 0x04;
	static constexpr ioport_value H_ON       = 0x00;
	static constexpr ioport_value N_MASK     = 0x07;
	static constexpr ioport_value N_ON       = 0x01;
	static constexpr ioport_value SEQ_MASK   = 0x04;
	static constexpr ioport_value SEQ_ON     = 0x04;

	hshift_helper_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	void set_has_neutral(bool has_neutral) { m_has_neutral = has_neutral; }
	void set_positions(uint8_t positions) { m_positions = positions; }

	ioport_value gears_r();
	template <unsigned... Bit> ioport_value gears_swap_r() { return bitswap(gears_r(), Bit...); }

	DECLARE_INPUT_CHANGED_MEMBER(gear_button);
	DECLARE_INPUT_CHANGED_MEMBER(shift_button);

protected:
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

private:
	required_ioport m_conf;

	bool    m_has_neutral; // does the game support a neutral position?
	uint8_t m_positions;   // number of positions (excluding neutral)
	uint8_t m_gear;        // selected gear for the button and sequential types
	uint8_t m_held;        // gear buttons held down, for the H-pattern type
};

DECLARE_DEVICE_TYPE(HSHIFT_HELPER, hshift_helper_device)

#endif // MAME_SHARED_HSHIFT_HELPER_H
