// license:BSD-3-Clause
// copyright-holders:Mike Naberezny
/**********************************************************************

    Progressive Peripherals & Software E-Link
    IEC to IEEE-488 interface emulation

**********************************************************************/

#ifndef MAME_BUS_CBMIEC_ELINK_H
#define MAME_BUS_CBMIEC_ELINK_H

#pragma once

#include "cbmiec.h"
#include "bus/ieee488/ieee488.h"
#include "cpu/m6502/r65c02.h"
#include "machine/6522via.h"
#include "machine/ds75160a.h"
#include "machine/ds75161a.h"



//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> cbm_elink_device

class cbm_elink_device : public device_t,
							public device_cbm_iec_interface
{
public:
	// construction/destruction
	cbm_elink_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	// device_cbm_iec_interface overrides
	virtual void cbm_iec_atn(int state) override;
	virtual void cbm_iec_reset(int state) override;

private:
	required_device<cpu_device> m_maincpu;
	required_device<via6522_device> m_via;
	required_device<ds75160a_device> m_ieee1;
	required_device<ds75161a_device> m_ieee2;
	required_device<ieee488_device> m_ieee;

	uint8_t via_r(offs_t offset);
	uint8_t via_pa_r();
	void via_pa_w(uint8_t data);
	uint8_t via_pb_r();
	void via_pb_w(uint8_t data);
	void via_ca2_w(int state);

	void elink_mem(address_map &map) ATTR_COLD;
};


// device type definition
DECLARE_DEVICE_TYPE(CBM_ELINK, cbm_elink_device)


#endif // MAME_BUS_CBMIEC_ELINK_H
