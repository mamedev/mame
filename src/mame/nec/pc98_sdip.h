// license:BSD-3-Clause
// copyright-holders:Angelo Salese

#ifndef MAME_NEC_PC98_SDIP_H
#define MAME_NEC_PC98_SDIP_H

#pragma once

#include "machine/nvram.h"


class pc98_sdip_device : public device_t,
						 public device_nvram_interface
{
public:
	pc98_sdip_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);
	void bank_w(int state);

	// legacy i/f
	// [0] bit 0 odd parity, ignore it for DSW translation
	// (display type, PC-9821 can't set 15 kHz)
	ioport_value dsw1_r() { return m_sdip_ram[0] | 1; }
	// [1] bit 4 odd parity, translates as DSW2 MEMSW init from [3] bit 5
	ioport_value dsw2_r() { return (m_sdip_ram[1] & 0xef) | (BIT(m_sdip_ram[3], 5) << 4); }
	// FIXME: not necessarily linear
	ioport_value dsw3_r() {
		const u8 fdc_setting = (m_sdip_ram[2] & 3) ^ 2;
		//popmessage("%s %s", BIT(fdc_setting, 1) ? "2HD" : "2DD", BIT(fdc_setting, 0) ? "fixed" : "auto-detect");
		return (fdc_setting) | (m_sdip_ram[2] & 0x7c) | (0 << 7);
	}

	// pc9821ap2 stealth SRAM
	bool cg_access_r() { return BIT(m_sdip_ram[10], 2); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void nvram_default() override;
	virtual bool nvram_read(util::read_stream &file) override;
	virtual bool nvram_write(util::write_stream &file) override;

private:
	u8 m_sdip_ram[24];
	const u8 m_sdip_size = 24;
	bool m_bank = 0;
};

class pc98_ext_sdip_device : public device_t,
							 public device_nvram_interface
{
public:
	pc98_ext_sdip_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	u8 data_r(offs_t offset);
	void data_w(offs_t offset, u8 data);
	void access_w(offs_t offset, u8 data);
	void address_w(offs_t offset, u8 data);

	// legacy i/f
	// TODO: as above applied to the newer format
//  ioport_value dsw1_r() { return m_sdip_ram[0] | 1; }
//  ioport_value dsw2_r() { return (m_sdip_ram[1] & 0xef) | (BIT(m_sdip_ram[3], 5) << 4); }
//  ioport_value dsw3_r() { return (fdc_setting) | (m_sdip_ram[2] & 0x7c) | (0 << 7); }

	// TODO: assumed and unconfirmed
	bool cg_access_r() { return BIT(m_sdip_ram[6], 2); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void nvram_default() override;
	virtual bool nvram_read(util::read_stream &file) override;
	virtual bool nvram_write(util::write_stream &file) override;

private:
	u8 m_sdip_ram[0x100];
	const u16 m_sdip_size = 0x100;
	u8 m_address;
	u8 m_access;
};

// device type definition
DECLARE_DEVICE_TYPE(PC98_SDIP,     pc98_sdip_device)
DECLARE_DEVICE_TYPE(PC98_EXT_SDIP, pc98_ext_sdip_device)

#endif // MAME_NEC_PC98_SDIP_H
