// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson H20EU expansion unit

**********************************************************************/

#ifndef MAME_BUS_HX20_H20EU_H
#define MAME_BUS_HX20_H20EU_H

#pragma once

#include "exp.h"

#include "bus/generic/slot.h"
#include "machine/nvram.h"


class hx20_h20eu_device : public device_t, public device_hx20_expansion_interface
{
public:
	hx20_h20eu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// device_hx20_expansion_interface implementation
	virtual void install_memory() override;

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	required_device<nvram_device> m_nvram;
	required_device_array<generic_slot_device, 2> m_rom;
	required_ioport m_sw2;
	required_ioport m_jumpers;
	memory_share_creator<uint8_t> m_ram;
	memory_passthrough_handler m_latch_tap;

	uint8_t m_latch;

	std::pair<std::error_condition, std::string> load_rom(generic_slot_device &slot);
	DECLARE_DEVICE_IMAGE_LOAD_MEMBER(rom0_load) { return load_rom(*m_rom[0]); }
	DECLARE_DEVICE_IMAGE_LOAD_MEMBER(rom1_load) { return load_rom(*m_rom[1]); }

	uint8_t rom_r(int socket, offs_t offset);
	void latch_w(offs_t offset);
};


DECLARE_DEVICE_TYPE(HX20_H20EU, hx20_h20eu_device)

#endif // MAME_BUS_HX20_H20EU_H
