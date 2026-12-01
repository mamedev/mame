// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Star NL-10 Dot Matrix Printer

**********************************************************************/

#ifndef MAME_BUS_CBMIEC_NL10_H
#define MAME_BUS_CBMIEC_NL10_H

#pragma once

#include "cbmiec.h"

#include "bus/centronics/ctronics.h"
#include "cpu/m6800/m6801.h"



//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> star_nl10_device

class star_nl10_device : public device_t, public device_cbm_iec_interface, public device_centronics_peripheral_interface
{
public:
	static constexpr flags_type emulation_flags() { return flags::NOT_WORKING; }

	// construction/destruction
	star_nl10_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	// device_t implementation
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

	// device_cbm_iec_interface implementation
	virtual void cbm_iec_reset(int state) override;

private:
	required_device<hd6303y_cpu_device> m_maincpu;

	void mem_map(address_map &map) ATTR_COLD;
};


// device type definition
DECLARE_DEVICE_TYPE(STAR_NL10, star_nl10_device)


#endif // MAME_BUS_CBMIEC_NL10_H
