// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    H-Pattern Shifter Helper

***************************************************************************/

#include "emu.h"
#include "hshift_helper.h"


DEFINE_DEVICE_TYPE(HSHIFT_HELPER, hshift_helper_device, "hshift_helper", "H-pattern shifter helper")

static INPUT_PORTS_START( hshift_conf )
	PORT_START("CONF")
	PORT_CONFNAME( 0x07, 0x01, "Shifter Type" )
	PORT_CONFSETTING(    0x01, "Buttons (sticky)" )   // for convenience for people without a shifter
	PORT_CONFSETTING(    0x03, "Buttons (toggling)" ) // avoids the need for the neutral button
	PORT_CONFSETTING(    0x05, "Sequential" )         // for spring-return shifter, paddles or buttons
	PORT_CONFSETTING(    0x00, "H-Pattern" )          // for use with a real shifter
INPUT_PORTS_END


hshift_helper_device::hshift_helper_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, HSHIFT_HELPER, tag, owner, clock)
	, m_conf(*this, "CONF")
	, m_has_neutral(true)
	, m_positions(4)
	, m_held(0)
{
}


ioport_constructor hshift_helper_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(hshift_conf);
}


void hshift_helper_device::device_start()
{
	m_gear = m_has_neutral ? 0 : 1; // start in neutral, or first gear if not supported

	// m_held follows the buttons, which aren't saved
	save_item(NAME(m_gear));
}


ioport_value hshift_helper_device::gears_r()
{
	// a real shifter closes the switches directly
	if (!BIT(m_conf->read(), 0))
		return m_held;

	return m_gear ? (1 << (m_gear - 1)) : 0;
}

INPUT_CHANGED_MEMBER(hshift_helper_device::gear_button)
{
	if (param)
	{
		if (newval)
			m_held |= 1 << (param - 1);
		else
			m_held &= ~(1 << (param - 1));
	}

	if (newval)
	{
		if ((param != m_gear) || !BIT(m_conf->read(), 1))
			m_gear = param;
		else if (m_has_neutral)
			m_gear = 0;
	}
}

INPUT_CHANGED_MEMBER(hshift_helper_device::shift_button)
{
	if (newval)
	{
		if (!param)
		{
			if (m_gear > (m_has_neutral ? 0 : 1))
				--m_gear;
		}
		else if (m_gear < m_positions)
		{
			++m_gear;
		}
	}
}
