// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Esselte Studium programvarunyckel (software protection key)

*********************************************************************/

#ifndef MAME_BUS_COMPIS_ESSELTE_KEY_H
#define MAME_BUS_COMPIS_ESSELTE_KEY_H

#pragma once

#include "j5.h"


class esselte_key_device : public device_t,
						  public device_compis_j5_interface
{
public:
	esselte_key_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_compis_j5_interface implementation
	virtual std::pair<std::error_condition, std::string> load(device_image_interface &image) override;
	virtual void pin1_w(int state) override;
	virtual void pin2_w(int state) override;

private:
	void update_output();

	uint16_t m_straps;
	uint16_t m_shift;
	uint8_t m_clock;
	uint8_t m_pl;
};


DECLARE_DEVICE_TYPE(ESSELTE_KEY, esselte_key_device)

#endif // MAME_BUS_COMPIS_ESSELTE_KEY_H
