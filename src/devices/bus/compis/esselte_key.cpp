// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Esselte Studium programvarunyckel (software protection key)

    An epoxy dongle for the Compis J5 control and measurement port,
    with a product number stamped on the shell.

    Key number 7 contains two cascaded SCL4021BE 8-bit parallel-in
    serial-out shift registers with hardwired parallel inputs:

        DIN 1   CLOCK (both chips)
        DIN 2   PARALLEL/SERIAL CONTROL (both chips)
        DIN 3   VSS
        DIN 5   chip 1 Q8
        DIN 6   VDD

    Chip 2 Q8 drives chip 1 SERIAL IN; chip 2 SERIAL IN is floating.

    The image holds the straps of chip 1 followed by those of chip 2,
    with PI-8 in bit 7.

*********************************************************************/

#include "emu.h"
#include "esselte_key.h"

#include "multibyte.h"

#include <algorithm>


DEFINE_DEVICE_TYPE(ESSELTE_KEY, esselte_key_device, "esselte_key", "Esselte Studium software protection key")


esselte_key_device::esselte_key_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ESSELTE_KEY, tag, owner, clock),
	device_compis_j5_interface(mconfig, *this),
	m_straps(0),
	m_shift(0),
	m_clock(0),
	m_pl(0)
{
}


void esselte_key_device::device_start()
{
	save_item(NAME(m_shift));
	save_item(NAME(m_clock));
	save_item(NAME(m_pl));
}


void esselte_key_device::device_reset()
{
	update_output();
}


std::pair<std::error_condition, std::string> esselte_key_device::load(device_image_interface &image)
{
	uint8_t data[2];

	if (image.loaded_through_softlist())
	{
		if (image.get_software_region_length("rom") != sizeof(data))
			return std::make_pair(image_error::INVALIDLENGTH, "Software key data must be 2 bytes");

		std::copy_n(image.get_software_region("rom"), sizeof(data), data);
	}
	else
	{
		if (image.length() != sizeof(data))
			return std::make_pair(image_error::INVALIDLENGTH, "Software key data must be 2 bytes");

		if (image.fread(data, sizeof(data)) != sizeof(data))
			return std::make_pair(image_error::UNSPECIFIED, "Error reading software key data");
	}

	m_straps = get_u16be(data);

	return std::make_pair(std::error_condition(), std::string());
}


void esselte_key_device::pin1_w(int state)
{
	if (state && !m_clock && !m_pl)
		m_shift <<= 1;

	m_clock = state;
	update_output();
}


void esselte_key_device::pin2_w(int state)
{
	if (m_pl && !state)
		m_shift = m_straps;

	m_pl = state;
	update_output();
}


void esselte_key_device::update_output()
{
	m_slot->pin5_w(BIT(m_pl ? m_straps : m_shift, 15));
}
