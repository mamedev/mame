// license:BSD-3-Clause
// copyright-holders:Ryan Holtz
/***************************************************************************

    Fujifilm Microdevices MD8412B IEEE-1394 Link Layer Controller

    Customized device specifically for Namco System 23

***************************************************************************/

#ifndef MAME_NAMCO_MD8412B_S23_H
#define MAME_NAMCO_MD8412B_S23_H

#pragma once

#include "machine/md8412.h"

class md8412b_s23_device : public md8412_device
{
public:
	md8412b_s23_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual void device_reset() override ATTR_COLD;

	virtual void bus_reset() override;
	virtual void async_phase() override;
	virtual void iso_phase() override;

private:
	void handle_async_tx();
	void handle_iso_tx();

	void recv_self_id();
};

DECLARE_DEVICE_TYPE(MD8412B_S23, md8412b_s23_device)

#endif // MAME_NAMCO_MD8412B_S23_H
