// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_NES_WAIXING_H
#define MAME_BUS_NES_WAIXING_H

#pragma once

#include "mmc3.h"

#include "machine/eepromser.h"


// ======================> nes_waixing_a_device

class nes_waixing_a_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_waixing_a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual void waixing_write(offs_t offset, uint8_t data);
	virtual void write_h(offs_t offset, uint8_t data) override { waixing_write(offset, data); }
	virtual void chr_cb(int start, int bank, int source) override;

	virtual void pcb_reset() override;

protected:
	nes_waixing_a_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	// CHR-RAM smaller than 8 KiB (2 or 4 KiB on these boards) is mirrored
	int chr_ram_bank(int bank) const { return bank & ((get_vram_size() >> 10) - 1); }

	uint8_t mapper_ram[0x400];
};


// ======================> nes_waixing_b_device

class nes_waixing_b_device : public nes_waixing_a_device
{
public:
	// construction/destruction
	nes_waixing_b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void chr_cb(int start, int bank, int source) override;
};


// ======================> nes_waixing_c_device

class nes_waixing_c_device : public nes_waixing_a_device
{
public:
	// construction/destruction
	nes_waixing_c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void chr_cb(int start, int bank, int source) override;
};


// ======================> nes_waixing_d_device

class nes_waixing_d_device : public nes_waixing_a_device
{
public:
	// construction/destruction
	nes_waixing_d_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void chr_cb(int start, int bank, int source) override;
};


// ======================> nes_waixing_e_device

class nes_waixing_e_device : public nes_waixing_a_device
{
public:
	// construction/destruction
	nes_waixing_e_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual void chr_w(offs_t offset, uint8_t data) override;
	virtual void chr_cb(int start, int bank, int source) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

private:
	uint8_t chr_bank(int slot) const;
	void select_chr_ram(uint8_t bank);

	uint8_t m_chr_ram_page[8];	// 1 KiB CHR slots currently mapped to CHR-RAM
	uint8_t m_ram_start;		// first CHR bank mapped to CHR-RAM
	uint8_t m_ram_end;		// last CHR bank mapped to CHR-RAM
};


// ======================> nes_xianfeng_device

class nes_xianfeng_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_xianfeng_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	virtual u8 read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, u8 data) override;

protected:
	virtual void prg_cb(int start, int bank) override;
};


// ======================> nes_waixing_fs309_device

class nes_waixing_fs309_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_waixing_fs309_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	virtual u8 read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, u8 data) override;
	virtual u8 read_m(offs_t offset) override;
	virtual void write_m(offs_t offset, u8 data) override;

protected:
	virtual void set_chr(uint8_t chr, int chr_base, int chr_mask) override;
};


// ======================> nes_waixing_h_device

class nes_waixing_h_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_waixing_h_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_h(offs_t offset, uint8_t data) override;
	virtual void chr_cb(int start, int bank, int source) override;

	// This PCB does not have 1K of internal RAM, so it's not derived from nes_waixing_a_device!!

protected:
	nes_waixing_h_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);
};


// ======================> nes_waixing_sh2_device

class nes_waixing_sh2_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_waixing_sh2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	virtual u8 chr_r(offs_t offset) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	virtual void set_chr(u8 chr, int chr_base, int chr_mask) override;

private:
	u8 m_reg[2];
};


// ======================> nes_waixing_t9552_device

class nes_waixing_t9552_device : public nes_txrom_device
{
public:
	// construction/destruction
	nes_waixing_t9552_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual void prg_cb(int start, int bank) override;
	virtual void chr_cb(int start, int bank, int source) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

private:
	uint8_t m_reg;		// $5000
};


// ======================> nes_waixing_sgzlz_device

class nes_waixing_sgzlz_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_waixing_sgzlz_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	uint8_t m_reg[4];
};


// ======================> nes_cy2000_3_device

class nes_cy2000_3_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_cy2000_3_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual uint8_t nt_r(offs_t offset) override;
	virtual uint8_t chr_r(offs_t offset) override;

	virtual void pcb_reset() override;

protected:
	nes_cy2000_3_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;

private:
	void update_banks();

	uint8_t m_reg[2];	// $5000, $5100
	uint8_t m_mirr;  	// $5300
	uint8_t m_latch; 	// PPU A9 (bit 1) and A0 (bit 0) latched on the last nametable fetch (1 bpp mode)
};


// ======================> nes_cy2000_3_ee_device

class nes_cy2000_3_ee_device : public nes_cy2000_3_device
{
public:
	// construction/destruction
	nes_cy2000_3_ee_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	required_device<eeprom_serial_93cxx_device> m_eeprom;
};


// ======================> nes_yc0309_device

class nes_yc0309_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_yc0309_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	nes_yc0309_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	// D0/D1 swap of the writes to $5000-$5200, active when $5300.0 is clear
	uint8_t swap_data(uint8_t data) const { return BIT(m_mode, 0) ? data : bitswap<8>(data, 7, 6, 5, 4, 3, 2, 0, 1); }

private:
	void update_prg();

	uint8_t m_reg[2];       // $5000, $5100
	uint8_t m_mode;         // $5300
};


// ======================> nes_yc0309_ee_device

class nes_yc0309_ee_device : public nes_yc0309_device
{
public:
	// construction/destruction
	nes_yc0309_ee_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	required_device<eeprom_serial_93cxx_device> m_eeprom;
};


// ======================> nes_8025_device

// 8025 enhanced MMC3 chipset (mapper 176): common part of the boards
class nes_8025_device : public nes_txrom_device
{
public:
	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual void write_h(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	nes_8025_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, int mmc3_prg_bits, bool ext_mode, uint8_t reg_mask);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	virtual void set_prg(int prg_base, int prg_mask) override;
	virtual void set_chr(uint8_t chr, int chr_base, int chr_mask) override;

	// board specific parts
	virtual uint32_t prg_high() const { return 0; }		// 8 KiB PRG bank bits above PRG A20
	virtual uint8_t prg_outer() const { return m_prg_outer; }	// bits of $5xx1 used for PRG
	virtual uint8_t chr_outer() const { return m_chr_outer; }	// bits of $5xx2 used for CHR
	virtual uint32_t chr_high() const { return 0; }		// 1 KiB CHR bank bits above CHR A20
	virtual uint32_t nrom_chr_bank() const { return (chr_outer() << 3 | chr_high()) >> 3; }	// 8 KiB bank in NROM CHR mode
	virtual void write_extra(int reg, uint8_t data) { }	// registers $5xx4-$5xx7
	virtual uint8_t solder_pad() { return 0; }
	virtual int chr_source(int bank) const { return m_chr_source; }
	virtual bool regs_enabled() const { return true; }	// outer bank registers visible in $5000-$5FFF

	void update_banks();

	uint8_t m_mode;		// $5xx0
	uint8_t m_prg_outer;	// $5xx1
	uint8_t m_chr_outer;	// $5xx2
	uint8_t m_ext;		// $5xx3
	uint8_t m_ext_chr[2];	// extended MMC3 mode CHR registers $A and $B
	uint8_t m_unrom_latch;

private:
	int const m_mmc3_prg_bits;
	bool const m_ext_mode;		// extended MMC3 mode available ($5xx3)
	uint8_t const m_reg_mask;	// outer bank register select
	uint8_t m_pad;		// solder pad: registers answer when A(4 + pad) is set
};


// ======================> nes_8025_bmc_device

// multicart boards, with the solder pad set by a jumper
class nes_8025_bmc_device : public nes_8025_device
{
protected:
	nes_8025_bmc_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, int mmc3_prg_bits, bool ext_mode, uint8_t reg_mask);

	virtual ioport_constructor device_input_ports() const override;

	virtual uint8_t solder_pad() override { return m_jumper->read(); }

	// boards with both CHR-ROM and CHR-RAM select them with $5xx0.5
	bool chr_rom_and_ram() const { return get_vrom_size() && get_vram_size(); }
	virtual int chr_source(int bank) const override { return (chr_rom_and_ram() && BIT(m_mode, 5)) ? CHRRAM : m_chr_source; }

private:
	required_ioport m_jumper;
};


// ======================> nes_8025_lp8002kb_device

class nes_8025_lp8002kb_device : public nes_8025_bmc_device
{
public:
	// construction/destruction
	nes_8025_lp8002kb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
};


// ======================> nes_8025_fk23c_device

class nes_8025_fk23c_device : public nes_8025_bmc_device
{
public:
	// construction/destruction
	nes_8025_fk23c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_h(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	virtual uint32_t nrom_chr_bank() const override;

private:
	bool cnrom_mode() const { return BIT(m_mode, 6) && !BIT(m_mode, 5) && !chr_rom_and_ram(); }

	uint8_t m_cnrom_latch;
};


// ======================> nes_8025_hst162_device

class nes_8025_hst162_device : public nes_8025_bmc_device
{
public:
	// construction/destruction
	nes_8025_hst162_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	virtual uint32_t prg_high() const override { return m_prg_msb << 6; }
	virtual uint8_t prg_outer() const override { return m_prg_outer & 0x1f; }

private:
	uint8_t m_prg_msb;	// $4800: PRG A24-A19
};


// ======================> nes_8025_fs005_device

class nes_8025_fs005_device : public nes_8025_device
{
public:
	// construction/destruction
	nes_8025_fs005_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual uint8_t read_l(offs_t offset) override;
	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual uint8_t read_m(offs_t offset) override;
	virtual void write_m(offs_t offset, uint8_t data) override;
	virtual void write_h(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

	virtual uint32_t prg_high() const override;
	virtual uint8_t chr_outer() const override { return m_chr_outer & 0x1f; }
	virtual int chr_source(int bank) const override;
	virtual bool regs_enabled() const override;

private:
	bool ram_config() const { return BIT(m_ram_cfg, 5); }

	uint8_t m_ram_cfg;	// $A001 once its bit 5 is set
};


// ======================> nes_waixing_fw01_device

class nes_waixing_fw01_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_waixing_fw01_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_h(offs_t offset, uint8_t data) override;

	virtual void pcb_reset() override;
};


// ======================> nes_waixing_wxzs2_device

class nes_waixing_wxzs2_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_waixing_wxzs2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_h(offs_t offset, uint8_t data) override;
};


// ======================> nes_waixing_fs304_device

class nes_waixing_fs304_device : public nes_nrom_device
{
public:
	// construction/destruction
	nes_waixing_fs304_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	virtual void write_l(offs_t offset, uint8_t data) override;
	virtual uint8_t nt_r(offs_t offset) override;
	virtual uint8_t chr_r(offs_t offset) override;

	virtual void pcb_reset() override;

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;

private:
	void update_prg();

	uint8_t m_reg[4];
	uint8_t m_chr_a12;      // PPU A9 latched on the last nametable fetch (automatic CHR-RAM switch)
};


// device type definition
DECLARE_DEVICE_TYPE(NES_WAIXING_A,     nes_waixing_a_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_B,     nes_waixing_b_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_C,     nes_waixing_c_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_D,     nes_waixing_d_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_E,     nes_waixing_e_device)
DECLARE_DEVICE_TYPE(NES_XIANFENG,      nes_xianfeng_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_FS309, nes_waixing_fs309_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_H,     nes_waixing_h_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_SH2,   nes_waixing_sh2_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_T9552, nes_waixing_t9552_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_SGZLZ, nes_waixing_sgzlz_device)
DECLARE_DEVICE_TYPE(NES_YANCHENG_CY2000_3,    nes_cy2000_3_device)
DECLARE_DEVICE_TYPE(NES_YANCHENG_CY2000_3_EE, nes_cy2000_3_ee_device)
DECLARE_DEVICE_TYPE(NES_YANCHENG_YC0309,      nes_yc0309_device)
DECLARE_DEVICE_TYPE(NES_YANCHENG_YC0309_EE,   nes_yc0309_ee_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_FW01,  nes_waixing_fw01_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_WXZS2, nes_waixing_wxzs2_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_FS304, nes_waixing_fs304_device)
DECLARE_DEVICE_TYPE(NES_WAIXING_FS005, nes_8025_fs005_device)
DECLARE_DEVICE_TYPE(NES_8025_LP8002KB, nes_8025_lp8002kb_device)
DECLARE_DEVICE_TYPE(NES_8025_FK23C,    nes_8025_fk23c_device)
DECLARE_DEVICE_TYPE(NES_8025_HST162,   nes_8025_hst162_device)

#endif // MAME_BUS_NES_WAIXING_H
