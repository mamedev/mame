// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_NES_NANJING_H
#define MAME_BUS_NES_NANJING_H

#pragma once

#include "nxrom.h"


// ======================> nes_nanjing_device

class nes_nanjing_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_nanjing_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;

	virtual uint8_t nt_r(offs_t offset) override;
	virtual uint8_t chr_r(offs_t offset) override;
	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

private:
	void update_prg();

	uint8_t m_bank[2];      // $5000 (PRG A18..A15, CHR-RAM switch), $5200 (PRG A20..A19)
	uint8_t m_mode;         // $5300
	uint8_t m_feedback;     // F bit of the protection feedback
	uint8_t m_chr_a12;      // PPU A9 latched on the last nametable fetch (automatic CHR-RAM switch)
};


// device type definition
DECLARE_DEVICE_TYPE(NES_NANJING, nes_nanjing_device)

#endif // MAME_BUS_NES_NANJING_H
