// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************


 NES/Famicom cartridge emulation for Waixing PCBs

 Here we emulate the various PCBs used by Waixing for its games

 ***********************************************************************************************************/


#include "emu.h"
#include "waixing.h"

#define LOG_HIFREQ (1U << 1)

#ifdef NES_PCB_DEBUG
#define VERBOSE (LOG_GENERAL)
#else
#define VERBOSE (0)
#endif
#include "logmacro.h"


//-------------------------------------------------
//  constructor
//-------------------------------------------------

DEFINE_DEVICE_TYPE(NES_WAIXING_A,     nes_waixing_a_device,     "nes_waixing_a",     "NES Cart Waixing Type A PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_B,     nes_waixing_b_device,     "nes_waixing_b",     "NES Cart Waixing Type B PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_C,     nes_waixing_c_device,     "nes_waixing_c",     "NES Cart Waixing Type C PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_D,     nes_waixing_d_device,     "nes_waixing_d",     "NES Cart Waixing Type D PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_E,     nes_waixing_e_device,     "nes_waixing_e",     "NES Cart Waixing FS-303 PCB")
DEFINE_DEVICE_TYPE(NES_XIANFENG,      nes_xianfeng_device,      "nes_xianfeng",      "NES Cart Xiangfeng Cartoon PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_FS309, nes_waixing_fs309_device, "nes_waixing_fs309", "NES Cart Waixing FS-309 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_H,     nes_waixing_h_device,     "nes_waixing_h",     "NES Cart Waixing Type H PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_SH2,   nes_waixing_sh2_device,   "nes_waixing_sh2",   "NES Cart Waixing SH2 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_T9552, nes_waixing_t9552_device, "nes_waixing_t9552", "NES Cart Waixing T9552 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_SGZLZ, nes_waixing_sgzlz_device, "nes_waixing_sgzlz", "NES Cart Waixing San Guo Zhong Lie Zhuan PCB")
DEFINE_DEVICE_TYPE(NES_YANCHENG_CY2000_3,    nes_cy2000_3_device,    "nes_yancheng_cy2000_3",    "NES Cart Yancheng cy2000-3 PCB")
DEFINE_DEVICE_TYPE(NES_YANCHENG_CY2000_3_EE, nes_cy2000_3_ee_device, "nes_yancheng_cy2000_3_ee", "NES Cart Yancheng cy2000-3 PCB with EEPROM")
DEFINE_DEVICE_TYPE(NES_YANCHENG_YC0309,      nes_yc0309_device,      "nes_yancheng_yc0309",      "NES Cart Yancheng YC-03-09 compatible PCB (Waixing)")
DEFINE_DEVICE_TYPE(NES_YANCHENG_YC0309_EE,   nes_yc0309_ee_device,   "nes_yancheng_yc0309_ee",   "NES Cart Yancheng YC-03-09 PCB with EEPROM")
DEFINE_DEVICE_TYPE(NES_WAIXING_FW01,  nes_waixing_fw01_device,  "nes_waixing_fw01",  "NES Cart Waixing FW-01 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_WXZS2, nes_waixing_wxzs2_device, "nes_waixing_wxzs2", "NES Cart Waixing Wai Xing Zhan Shi 2 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_FS304, nes_waixing_fs304_device, "nes_waixing_fs304", "NES Cart Waixing FS-304 PCB")
DEFINE_DEVICE_TYPE(NES_WAIXING_FS005, nes_8025_fs005_device,    "nes_waixing_fs005", "NES Cart Waixing FS-005 PCB")
DEFINE_DEVICE_TYPE(NES_8025_LP8002KB, nes_8025_lp8002kb_device, "nes_8025_lp8002kb", "NES Cart LP-8002KB / SFC-12B PCB (8025)")
DEFINE_DEVICE_TYPE(NES_8025_FK23C,    nes_8025_fk23c_device,    "nes_8025_fk23c",    "NES Cart FK23C PCB (8025)")
DEFINE_DEVICE_TYPE(NES_8025_HST162,   nes_8025_hst162_device,   "nes_8025_hst162",   "NES Cart HST-162 PCB (8025)")


nes_waixing_a_device::nes_waixing_a_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: nes_txrom_device(mconfig, type, tag, owner, clock)
{
}

nes_waixing_a_device::nes_waixing_a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_a_device(mconfig, NES_WAIXING_A, tag, owner, clock)
{
}

nes_waixing_b_device::nes_waixing_b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_a_device(mconfig, NES_WAIXING_B, tag, owner, clock)
{
}

nes_waixing_c_device::nes_waixing_c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_a_device(mconfig, NES_WAIXING_C, tag, owner, clock)
{
}

nes_waixing_d_device::nes_waixing_d_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_a_device(mconfig, NES_WAIXING_D, tag, owner, clock)
{
}

nes_waixing_e_device::nes_waixing_e_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_a_device(mconfig, NES_WAIXING_E, tag, owner, clock)
	, m_ram_start(0xff)
	, m_ram_end(0x00)
{
}

nes_xianfeng_device::nes_xianfeng_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_txrom_device(mconfig, NES_XIANFENG, tag, owner, clock)
{
}

nes_waixing_fs309_device::nes_waixing_fs309_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_txrom_device(mconfig, NES_WAIXING_FS309, tag, owner, clock)
{
}

nes_waixing_h_device::nes_waixing_h_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: nes_txrom_device(mconfig, type, tag, owner, clock)
{
}

nes_waixing_h_device::nes_waixing_h_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_waixing_h_device(mconfig, NES_WAIXING_H, tag, owner, clock)
{
}

nes_waixing_sh2_device::nes_waixing_sh2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_txrom_device(mconfig, NES_WAIXING_SH2, tag, owner, clock)
{
}

nes_waixing_t9552_device::nes_waixing_t9552_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_txrom_device(mconfig, NES_WAIXING_T9552, tag, owner, clock), m_reg(0)
{
}

nes_waixing_sgzlz_device::nes_waixing_sgzlz_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_WAIXING_SGZLZ, tag, owner, clock), m_reg{ 0, 0, 0, 0 }
{
}

nes_cy2000_3_device::nes_cy2000_3_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, type, tag, owner, clock)
	, m_mirr(0)
	, m_latch(0)
{
}

nes_cy2000_3_device::nes_cy2000_3_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_cy2000_3_device(mconfig, NES_YANCHENG_CY2000_3, tag, owner, clock)
{
}

nes_cy2000_3_ee_device::nes_cy2000_3_ee_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_cy2000_3_device(mconfig, NES_YANCHENG_CY2000_3_EE, tag, owner, clock)
	, m_eeprom(*this, "eeprom")
{
}

nes_yc0309_device::nes_yc0309_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, type, tag, owner, clock)
	, m_mode(0)
{
}

nes_yc0309_device::nes_yc0309_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_yc0309_device(mconfig, NES_YANCHENG_YC0309, tag, owner, clock)
{
}

nes_yc0309_ee_device::nes_yc0309_ee_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_yc0309_device(mconfig, NES_YANCHENG_YC0309_EE, tag, owner, clock)
	, m_eeprom(*this, "eeprom")
{
}

nes_waixing_fw01_device::nes_waixing_fw01_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_WAIXING_FW01, tag, owner, clock)
{
}

nes_waixing_wxzs2_device::nes_waixing_wxzs2_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_WAIXING_WXZS2, tag, owner, clock)
{
}

nes_waixing_fs304_device::nes_waixing_fs304_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_WAIXING_FS304, tag, owner, clock)
	, m_chr_a12(0)
{
}


void nes_waixing_a_device::device_start()
{
	mmc3_start();
	save_item(NAME(mapper_ram));
}

void nes_waixing_a_device::pcb_reset()
{
	mmc3_common_initialize(0xff, 0xff, 0);

	std::fill(std::begin(mapper_ram), std::end(mapper_ram), 0x00);
}

void nes_waixing_e_device::device_start()
{
	nes_waixing_a_device::device_start();
	save_item(NAME(m_chr_ram_page));
	save_item(NAME(m_ram_start));
	save_item(NAME(m_ram_end));
}

void nes_waixing_e_device::pcb_reset()
{
	// the GAL powers on with CHR-RAM at banks $28-$2B
	select_chr_ram(0x80);
	nes_waixing_a_device::pcb_reset();
}

void nes_waixing_sh2_device::device_start()
{
	mmc3_start();
	save_item(NAME(m_reg));
}

void nes_waixing_sh2_device::pcb_reset()
{
	m_reg[0] = m_reg[1] = 0;
	mmc3_common_initialize(0xff, 0xff, 0);
	set_nt_mirroring(PPU_MIRROR_VERT); // first Fire Emblem doesn't properly set mirroring like the other games do
}

void nes_waixing_t9552_device::device_start()
{
	mmc3_start();
	save_item(NAME(m_reg));
}

void nes_waixing_t9552_device::pcb_reset()
{
	m_reg = 0;
	mmc3_common_initialize(0xff, 0xff, 0);
}

void nes_waixing_sgzlz_device::device_start()
{
	common_start();
	save_item(NAME(m_reg));
}

void nes_waixing_sgzlz_device::pcb_reset()
{
	prg32(0);
	chr8(0, m_chr_source);

	std::fill(std::begin(m_reg), std::end(m_reg), 0x00);
}

void nes_cy2000_3_device::device_start()
{
	common_start();
	save_item(NAME(m_reg));
	save_item(NAME(m_mirr));
	save_item(NAME(m_latch));
}

void nes_cy2000_3_ee_device::device_add_mconfig(machine_config &config)
{
	EEPROM_93C66_8BIT(config, m_eeprom); // ORG pin tied to GND: 8-bit words
}

void nes_cy2000_3_device::pcb_reset()
{
	chr8(0, m_chr_source);

	// all registers are cleared on reset: UxROM mode, the game boots in 16 KiB bank #31
	m_reg[0] = m_reg[1] = 0;
	m_mirr = 0;
	m_latch = 0;
	update_banks();
}

void nes_yc0309_device::device_start()
{
	common_start();
	save_item(NAME(m_reg));
	save_item(NAME(m_mode));
}

void nes_yc0309_ee_device::device_add_mconfig(machine_config &config)
{
	EEPROM_93C66_8BIT(config, m_eeprom); // ORG pin tied to GND: 8-bit words
}

void nes_yc0309_device::pcb_reset()
{
	chr8(0, m_chr_source);

	// all registers are cleared on reset: the game boots in 32 KiB bank #3
	m_reg[0] = m_reg[1] = 0;
	m_mode = 0;
	update_prg();
}

void nes_waixing_fs304_device::device_start()
{
	common_start();
	save_item(NAME(m_reg));
	save_item(NAME(m_chr_a12));
}

void nes_waixing_fs304_device::pcb_reset()
{
	chr8(0, m_chr_source);

	// all registers are cleared on reset: the game boots in 32 KiB bank #2
	std::fill(std::begin(m_reg), std::end(m_reg), 0x00);
	m_chr_a12 = 0;
	update_prg();
}





/*-------------------------------------------------
 mapper specific handlers
 -------------------------------------------------*/

/*-------------------------------------------------

 Waixing 43-393/43-406/860908C board (Type A)

 Games: Ji Jia Zhan Shi (Metal Max), Jia A - China Soccer
 League for Division A, Robot War IV, Traitor Legend
 (original 1997 release)

 MMC3 clone where CHR banks #8 and #9 point to 2 KiB of
 CHR-RAM instead of CHR-ROM.

 iNES: mapper 74

 In MAME: Supported.

 -------------------------------------------------*/

/* MIRROR_LOW and MIRROR_HIGH are swapped! */
void nes_waixing_a_device::chr_cb(int start, int bank, int source)
{
	if ((bank == 8) || (bank == 9))
		chr1_x(start, chr_ram_bank(bank), CHRRAM);
	else
		chr1_x(start, bank, CHRROM);
}

void nes_waixing_a_device::waixing_write(offs_t offset, uint8_t data)
{
	LOG("waixing_write, offset: %04x, data: %02x\n", offset, data);

	switch (offset & 0x6001)
	{
		case 0x2001:
			break;

		default:
			txrom_write(offset, data);
			break;
	}
}

uint8_t nes_waixing_a_device::read_l(offs_t offset)
{
	LOG("waixing read_l, offset: %04x\n", offset);
	offset += 0x100;
	if (offset >= 0x1000 && offset < 0x1400)
		return mapper_ram[offset & 0x3ff];
	else
		return 0xff;
}

void nes_waixing_a_device::write_l(offs_t offset, uint8_t data)
{
	LOG("waixing write_l, offset: %04x, data: %02x\n", offset, data);
	offset += 0x100;
	if (offset >= 0x1000 && offset < 0x1400)
		mapper_ram[offset & 0x3ff] = data;
}


/*-------------------------------------------------

 Waixing Board Type B

 Games: Sugoro Quest (C)

 MMC3 clone. This is a minor modification of Mapper 74,
 in the sense that it is the same board except for the
 CHRRAM pages.

 iNES: mapper 191

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_b_device::chr_cb(int start, int bank, int source)
{
	if (BIT(bank, 7))
		chr1_x(start, chr_ram_bank(bank), CHRRAM);
	else
		chr1_x(start, bank, CHRROM);
}

/*-------------------------------------------------

 Waixing Board Type C

 Games: Ying Lie Qun Xia Zhuan, Young Chivalry

 MMC3 clone. This is a minor modification of Mapper 74,
 in the sense that it is the same board except for the
 CHRRAM pages.

 iNES: mapper 192

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_c_device::chr_cb(int start, int bank, int source)
{
	if ((bank >= 0x08) && (bank <= 0x0b))
		chr1_x(start, chr_ram_bank(bank), CHRRAM);
	else
		chr1_x(start, bank, CHRROM);
}

/*-------------------------------------------------

 Waixing Board Type D

 Games: Super Robot Taisen (C)

 MMC3 clone. This is a minor modification of Mapper 74,
 in the sense that it is the same board except for the
 CHRRAM pages.

 iNES: mapper 194

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_d_device::chr_cb(int start, int bank, int source)
{
	if (bank < 0x02)
		chr1_x(start, chr_ram_bank(bank), CHRRAM);
	else
		chr1_x(start, bank, CHRROM);
}

/*-------------------------------------------------

 Waixing FS-303 board (Type E)

 Games: Columbus - Ougon no Yoake (C, original release),
 Captain Tsubasa Vol. II (C), Du Shen, Luo Ke Ren X; God
 Slayer (C) on a similar board with 4 KiB of PRG-RAM at
 $5000-$5FFF in addition to WRAM at $6000-$6FFF

 MMC3 clone with a GAL that maps 2 or 4 KiB of CHR-RAM in
 place of some CHR-ROM banks, selected by the number of the
 CHR-ROM bank that the PPU writes to.
 The common Captain Tsubasa Vol. II dumps are hacked to use
 a fixed setting, and do not work.

 iNES: mapper 195

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_e_device::chr_cb(int start, int bank, int source)
{
	bool const ram = (bank >= m_ram_start) && (bank <= m_ram_end);
	m_chr_ram_page[start] = ram ? 1 : 0;
	if (ram)
		chr1_x(start, chr_ram_bank(bank & 0x07), CHRRAM);	// only CHR A10-A12 reach the CHR-RAM
	else
		chr1_x(start, bank, CHRROM);
}

// the GAL decodes the value written to CHR-ROM
void nes_waixing_e_device::select_chr_ram(uint8_t bank)
{
	if (!BIT(bank, 7))
		return;

	// ROM only: empty range
	m_ram_start = 0xff;
	m_ram_end = 0x00;
	if (BIT(bank, 4))
		return;

	switch (bank & 0xca)
	{
		case 0x80: m_ram_start = 0x28; m_ram_end = 0x2b; break;
		case 0x82: m_ram_start = 0x00; m_ram_end = 0x03; break;
		case 0x88: m_ram_start = 0x4c; m_ram_end = 0x4f; break;
		case 0x8a: m_ram_start = 0x64; m_ram_end = 0x67; break;
		case 0xc0: m_ram_start = 0x46; m_ram_end = 0x47; break;
		case 0xc2: m_ram_start = 0x7c; m_ram_end = 0x7d; break;
		case 0xc8: m_ram_start = 0x0a; m_ram_end = 0x0b; break;
		case 0xca: break;
	}
}


uint8_t nes_waixing_e_device::chr_bank(int slot) const
{
	int const reg = slot ^ ((m_latch & 0x80) >> 5);
	uint8_t const bank = (reg < 4) ? ((m_mmc_vrom_bank[reg >> 1] & ~0x01) | (reg & 0x01)) : m_mmc_vrom_bank[reg - 2];
	return m_chr_base | (bank & m_chr_mask);
}

// a write to a CHR-ROM bank selects the CHR-RAM banks from the number of that bank
void nes_waixing_e_device::chr_w(offs_t offset, uint8_t data)
{
	if (m_chr_ram_page[BIT(offset, 10, 3)])
		nes_waixing_a_device::chr_w(offset, data);
	else
	{
		select_chr_ram(chr_bank(BIT(offset, 10, 3)));
		set_chr(m_chr_source, m_chr_base, m_chr_mask);
	}
}

// God Slayer board: the PRG-RAM (wram) is at $5000-$5FFF, the battery-backed WRAM (bwram) at $6000-$7FFF
uint8_t nes_waixing_e_device::read_l(offs_t offset)
{
	LOG("waixing_e read_l, offset: %04x\n", offset);

	offset += 0x100;
	if (offset >= 0x1000 && !m_prgram.empty())
		return m_prgram[offset & (m_prgram.size() - 1)];

	return get_open_bus();
}

void nes_waixing_e_device::write_l(offs_t offset, uint8_t data)
{
	LOG("waixing_e write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	if (offset >= 0x1000 && !m_prgram.empty())
		m_prgram[offset & (m_prgram.size() - 1)] = data;
}

/*-------------------------------------------------

 Xiangfeng Cartoon board

 Games: Tunshi Tiandi - Sanguo Waizhuan (Xiangfeng Cartoon's
 1994 translation of Tenchi wo Kurau II)

 MMC3 clone with 8 KiB of CHR-RAM, 8 KiB of battery-backed
 WRAM at $6000-$7FFF, and 4 KiB of non-backed WRAM at
 $5000-$5FFF (wram in the software list). The 640 KiB of
 PRG-ROM are in two chips: banks $00-$3F in the first
 (512 KiB), banks $40-$4F in the second (128 KiB), which
 also has the two fixed MMC3 banks, $4E and $4F.

 iNES: mapper 198

 In MAME: Supported.

 -------------------------------------------------*/

void nes_xianfeng_device::prg_cb(int start, int bank)
{
	prg8_x(start, BIT(bank, 6) ? (0x40 | (bank & 0x0f)) : (bank & 0x3f));
}

u8 nes_xianfeng_device::read_l(offs_t offset)
{
	LOGMASKED(LOG_HIFREQ, "waixing_f read_l, offset: %04x\n", offset);

	offset += 0x100;
	if (!m_prgram.empty() && offset >= 0x1000)
		return m_prgram[offset & 0x0fff & (m_prgram.size() - 1)];

	return get_open_bus();
}

void nes_xianfeng_device::write_l(offs_t offset, u8 data)
{
	LOGMASKED(LOG_HIFREQ, "waixing_f write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	if (!m_prgram.empty() && offset >= 0x1000)
		m_prgram[offset & 0x0fff & (m_prgram.size() - 1)] = data;
}

/*-------------------------------------------------

 Waixing FS-309 board

 Games: Chengjisihan, Fengse Huanxiang / Tangmu Lixian Ji,
 Tunshi Tiandi - Sanguo Waizhuan (1 MiB re-release),
 Datang Fengyun VI Dai

 TNROM-compatible MMC3 clone that supports more than 512 KiB
 of PRG-ROM, with 8 KiB of unbanked CHR-RAM and 32 KiB of
 battery-backed PRG-RAM, of which 12 KiB are mapped at
 $5000-$7FFF.

 iNES: mappers 199, 223

 In MAME: Supported.

 -------------------------------------------------*/

// the games do not set the CHR bank registers to a contiguous 8 KiB block
void nes_waixing_fs309_device::set_chr(u8 chr, int chr_base, int chr_mask)
{
}

// $5000-$7FFF is one contiguous 12 KiB window of the PRG-RAM
u8 nes_waixing_fs309_device::read_l(offs_t offset)
{
	offset += 0x100;
	if (offset >= 0x1000)
		return nes_txrom_device::read_m(offset - 0x1000);

	return get_open_bus();
}

void nes_waixing_fs309_device::write_l(offs_t offset, u8 data)
{
	offset += 0x100;
	if (offset >= 0x1000)
		nes_txrom_device::write_m(offset - 0x1000, data);
}

u8 nes_waixing_fs309_device::read_m(offs_t offset)
{
	return nes_txrom_device::read_m(offset + 0x1000);
}

void nes_waixing_fs309_device::write_m(offs_t offset, u8 data)
{
	nes_txrom_device::write_m(offset + 0x1000, data);
}

/*-------------------------------------------------

 Waixing F003 board (Type H)

 Games: Yong Zhe Dou E Long VII - Dragon Quest (Dragon Quest
 VII translation), and smaller games with CHR-RAM

 MMC3 clone with unbanked CHR-RAM, where the MMC3 CHR A11
 output drives PRG A19.

 iNES: mapper 245

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_h_device::chr_cb(int start, int bank, int source)
{
	if (source == CHRROM)
		chr1_x(start, bank, source);
}

void nes_waixing_h_device::write_h(offs_t offset, uint8_t data)
{
	LOG("waixing_h write_h, offset: %04x, data: %02x\n", offset, data);

	txrom_write(offset, data);

	// PRG A19 is CHR A11 of CHR register 0 ($8000.7 = 0) or 2 ($8000.7 = 1)
	if (!(offset & 0x6000))
	{
		m_prg_base = BIT(m_mmc_vrom_bank[BIT(m_latch, 7) ? 2 : 0], 1) << 6;
		m_prg_mask = 0x3f;
		set_prg(m_prg_base, m_prg_mask);
	}
}

/*-------------------------------------------------

 Waixing SH2 Board

 Games: Fire Emblem (C), Fire Emblem Gaiden (C),
 Zhentian Shi Yongshi

 MMC3 clone with MMC2-like CHR banking.

 iNES: mapper 165

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_sh2_device::set_chr(u8 chr, int chr_base, int chr_mask)
{
	int bank1 = m_mmc_vrom_bank[m_reg[0] ? 1 : 0] >> 2;
	int bank2 = m_mmc_vrom_bank[m_reg[1] ? 4 : 2] >> 2;

	chr4_0(bank1, bank1 ? CHRROM : CHRRAM);
	chr4_4(bank2, bank2 ? CHRROM : CHRRAM);
}

u8 nes_waixing_sh2_device::chr_r(offs_t offset)
{
	int val = device_nes_cart_interface::chr_r(offset);

	switch (offset & 0xff8)
	{
		case 0xfd0:
		case 0xfe8:
			m_reg[BIT(offset, 12)] = BIT(offset, 3);
			set_chr(m_chr_source, m_chr_base, m_chr_mask);
			break;
	}

	return val;
}

/*-------------------------------------------------

 Waixing boards with the T9552 chip

 Games: San Shi Liu Ji, Duo Bao Xiao Ying Hao - Guang Ming
 yu An Hei Chuan Shuo, Shui Hu Zhuan, Feng Shen Bang (Myth
 Struggle)

 MMC3 clone plus the T9552 chip, which scrambles the PRG and
 CHR address lines with one of 4 PRG and 8 CHR patterns
 selected by $5000. All known games write $02 there at boot,
 which gives the real bank order of the ROMs. The banks are
 expected in that order, as in mapper 4 submapper 5 files;
 mapper 249 files store them as seen with $00 and are put
 in order when loaded.

 iNES: mapper 249; NES 2.0: mapper 4 submapper 5

 In MAME: Supported.

 -------------------------------------------------*/

// PRG A14-A17 and CHR A12-A17 as scrambled by the pattern in $5000, with the banks in the real order (pattern 2)
void nes_waixing_t9552_device::prg_cb(int start, int bank)
{
	switch (m_reg & 0x03)
	{
		case 0: bank = (bank & ~0x1e) | bitswap<4>(bank, 1, 2, 4, 3) << 1; break;
		case 1: bank = (bank & ~0x1e) | bitswap<4>(bank, 2, 1, 3, 4) << 1; break;
		case 2: break;
		case 3: bank = (bank & ~0x1e) | bitswap<4>(bank, 3, 4, 1, 2) << 1; break;
	}
	prg8_x(start, bank);
}

void nes_waixing_t9552_device::chr_cb(int start, int bank, int source)
{
	switch (m_reg & 0x07)
	{
		case 0: bank = (bank & ~0xfc) | bitswap<6>(bank, 3, 4, 7, 6, 2, 5) << 2; break;
		case 1: bank = (bank & ~0xfc) | bitswap<6>(bank, 6, 7, 2, 3, 5, 4) << 2; break;
		case 2: break;
		case 3: bank = (bank & ~0xfc) | bitswap<6>(bank, 5, 7, 3, 2, 4, 6) << 2; break;
		case 4: bank = (bank & ~0xfc) | bitswap<6>(bank, 4, 2, 6, 7, 3, 5) << 2; break;
		case 5: bank = (bank & ~0xfc) | bitswap<6>(bank, 3, 7, 6, 5, 2, 4) << 2; break;
		case 6: bank = (bank & ~0xfc) | bitswap<6>(bank, 7, 2, 5, 4, 6, 3) << 2; break;
		case 7: bank = (bank & ~0xfc) | bitswap<6>(bank, 4, 3, 7, 6, 5, 2) << 2; break;
	}
	chr1_x(start, bank, source);
}

void nes_waixing_t9552_device::write_l(offs_t offset, uint8_t data)
{
	LOG("waixing_t9552 write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	if (offset >= 0x1000)
	{
		m_reg = data;
		set_prg(m_prg_base, m_prg_mask);
		set_chr(m_chr_source, m_chr_base, m_chr_mask);
	}
}

/*-------------------------------------------------

 Waixing San Guo Zhong Lie Zhuan Board

 Games: Fan Kong Jing Ying, San Guo Zhong Lie Zhuan, Xing
 Ji Zheng Ba, Chong Wu Da Jia Zu Bu Luo Fen Zheng

 iNES: mapper 178

 In MAME: Supported.

 Implementations wildly vary between emulators, but
 Cah4e3's implementation boots up both the games and
 the educational carts that assumedly use this board.

 TODO: Is this even correct compared to real hardware?

 -------------------------------------------------*/

void nes_waixing_sgzlz_device::write_l(offs_t offset, uint8_t data)
{
	LOG("waixing_sgzlz write_l, offset: %04x, data: %02x\n", offset, data);
	if (offset >= 0x700 && offset <= 0xEFF)
	{
		m_reg[offset & 0x03] = data;
		const uint8_t hbank = m_reg[1] & 0x7;
		const uint8_t lbank = m_reg[2];
		const uint8_t bank = (lbank << 3) | hbank;

		// NESDev docs do it like this:
		// case 0x700:
		//  set_nt_mirroring(data ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
		// case 0x701:
		//  reg1 = (value >> 1);
		//  bank = reg1 + (reg2 << 2);
		//  prg32(bank);
		//  break;
		// case 0x702:
		//  reg2 = value;
		//  break;

		if (BIT(m_reg[0], 1))
		{
			// UNROM-ish mode
			prg16_89ab(bank);
			if (BIT(m_reg[0], 3))
			{
				prg16_cdef((lbank << 3) | 6 | BIT(m_reg[1], 0));
			}
			else
			{
				prg16_cdef((lbank << 3) | 7);
			}
		}
		else
		{   // NROM mode
			if (BIT(m_reg[0], 3))
			{
				prg16_89ab(bank);
				prg16_cdef(bank);
			}
			else
			{
				prg32(bank >> 1);
			}
		}

		set_nt_mirroring(BIT(m_reg[0], 0) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
	}
}

/*-------------------------------------------------

 Dongda PEC-9588 / Yancheng cy2000-3 board

 Games: Final Fantasy V, Da Hua Xi You, Chibi Maruko-chan,
 Yue Fei Zhuan, Dark Seed, Pokemon Gold (Yancheng)

 All known carts save to a 93C66 EEPROM, but there 
 are address lines for PRG-RAM and we support the same
 board without EEPROM in the cy2000_3 variant.

 iNES: mapper 164

 In MAME: Supported.

 -------------------------------------------------*/

void nes_cy2000_3_device::update_banks()
{
	u8 const outer = m_reg[1] & 0x03;
	if (BIT(m_reg[0], 4))
	{
		prg32(outer << 4 | (m_reg[0] & 0x0f));
		set_nt_mirroring(BIT(m_mirr, 7) ? PPU_MIRROR_VERT : PPU_MIRROR_HORZ);
	}
	else
	{
		prg16_89ab(outer << 5 | BIT(m_reg[0], 5) << 4 | (m_reg[0] & 0x0f));
		prg16_cdef(outer << 5 | (BIT(m_reg[0], 6) ? (0x1c | BIT(m_reg[0], 0) << 1) : 0x1f));
		set_nt_mirroring(PPU_MIRROR_VERT);
	}
}

void nes_cy2000_3_device::write_l(offs_t offset, uint8_t data)
{
	LOG("cy2000_3 write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	switch (offset & 0xff00)
	{
		case 0x1000:
			m_reg[0] = data;
			update_banks();
			break;

		case 0x1100:
			m_reg[1] = data;
			update_banks();
			break;

		case 0x1300:
			m_mirr = data;
			update_banks();
			break;
	}
}

// 93C66 EEPROM on $5200 (write) and $5500 (read, inverted data)
void nes_cy2000_3_ee_device::write_l(offs_t offset, uint8_t data)
{
	if (((offset + 0x100) & 0xff00) == 0x1200)
	{
		m_eeprom->di_write(BIT(data, 0));
		m_eeprom->cs_write(BIT(data, 4));
		m_eeprom->clk_write(BIT(data, 1));
	}
	else
		nes_cy2000_3_device::write_l(offset, data);
}

uint8_t nes_cy2000_3_ee_device::read_l(offs_t offset)
{
	if (((offset + 0x100) & 0xff00) == 0x1500)
		return (get_open_bus() & ~0x04) | (m_eeprom->do_read() ? 0 : 0x04);

	return nes_cy2000_3_device::read_l(offset);
}

// Board can set 1bpp mode, and 8 KiB CHR-RAM are used to cover entire screen
// page is set similarly to the A12 latch in Nanjing boards (mapper 163)
uint8_t nes_cy2000_3_device::nt_r(offs_t offset)
{
	if ((offset & 0x3ff) < 0x3c0)
		m_latch = BIT(offset, 9) << 1 | BIT(offset, 0);
	return device_nes_cart_interface::nt_r(offset);
}

uint8_t nes_cy2000_3_device::chr_r(offs_t offset)
{
	if (BIT(m_reg[0], 7))
		offset = (offset & ~0x1008) | BIT(m_latch, 1) << 12 | BIT(m_latch, 0) << 3;
	return device_nes_cart_interface::chr_r(offset);
}

/*-------------------------------------------------

 Yancheng YC-03-09 board and compatible Waixing board

 Games: Pokemon Crystal, Da Hua San Guo (Yancheng); original 
 editions of Pet Family, Pet Evolve, Pokemon Diamond, Pokemon
 Red, Digimon 4 Crystal and Commandos (Waixing)

 CPU D0 and D1 are connected in reverse compared to mappers
 162 and 163, hence the opposite meaning of $5300.0. The PRG
 bank order is the one read with $5300=$07.

 Yancheng games save to a 93C66 EEPROM, while Waixing games
 use battery backed WRAM.

 NES 2.0: mapper 558

 In MAME: Supported.

 -------------------------------------------------*/

void nes_yc0309_device::update_prg()
{
	u8 bank = (m_reg[1] & 0x03) << 4 | (m_reg[0] & 0x0f);
	if (!BIT(m_mode, 2))
		bank |= 0x03;
	prg32(bank);
}

void nes_yc0309_device::write_l(offs_t offset, uint8_t data)
{
	LOG("yc0309 write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	u8 const swapped = swap_data(data);

	if ((offset & 0xff00) == 0x1000)
	{
		m_reg[0] = swapped;
		update_prg();
	}
	else if ((offset & 0xfb00) == 0x1100)
	{
		m_reg[1] = swapped;
		update_prg();
	}
	else if ((offset & 0xff00) == 0x1300)
	{
		m_mode = data;
		update_prg();
	}
}

// 93C66 EEPROM on $5200 (write, data and clock subject to the bit swap) and $5500 (read)
void nes_yc0309_ee_device::write_l(offs_t offset, uint8_t data)
{
	if (((offset + 0x100) & 0xff00) == 0x1200)
	{
		u8 const swapped = swap_data(data);
		m_eeprom->di_write(BIT(swapped, 0));
		m_eeprom->cs_write(BIT(swapped, 2));
		m_eeprom->clk_write(BIT(swapped, 1));
	}
	else
		nes_yc0309_device::write_l(offset, data);
}

uint8_t nes_yc0309_ee_device::read_l(offs_t offset)
{
	if (((offset + 0x100) & 0xff00) == 0x1500)
		return (get_open_bus() & ~0x04) | (m_eeprom->do_read() ? 0x04 : 0);

	return nes_yc0309_device::read_l(offset);
}

/*-------------------------------------------------

 8025 chipset boards

 -------------------------------------------------*/

nes_8025_device::nes_8025_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, int mmc3_prg_bits, bool ext_mode, uint8_t reg_mask)
	: nes_txrom_device(mconfig, type, tag, owner, clock)
	, m_mode(0)
	, m_prg_outer(0)
	, m_chr_outer(0)
	, m_ext(0)
	, m_unrom_latch(0)
	, m_mmc3_prg_bits(mmc3_prg_bits)
	, m_ext_mode(ext_mode)
	, m_reg_mask(reg_mask)
	, m_pad(0)
{
}

nes_8025_fs005_device::nes_8025_fs005_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_8025_device(mconfig, NES_WAIXING_FS005, tag, owner, clock, 6, true, 0x03)
	, m_ram_cfg(0)
{
}

void nes_8025_device::device_start()
{
	mmc3_start();
	save_item(NAME(m_mode));
	save_item(NAME(m_prg_outer));
	save_item(NAME(m_chr_outer));
	save_item(NAME(m_ext));
	save_item(NAME(m_ext_chr));
	save_item(NAME(m_unrom_latch));
}

void nes_8025_device::pcb_reset()
{
	m_pad = solder_pad() & 0x07;
	m_mode = m_prg_outer = m_chr_outer = m_ext = m_unrom_latch = 0;
	mmc3_common_initialize(0xff, 0xff, 0);

	// power-on values of the MMC3 registers $6-$B
	m_mmc_prg_bank[0] = 0x00;
	m_mmc_prg_bank[1] = 0x01;
	m_mmc_prg_bank[2] = 0xfe;
	m_mmc_prg_bank[3] = 0xff;
	m_ext_chr[0] = m_ext_chr[1] = 0xff;
	update_banks();
}

void nes_8025_fs005_device::device_start()
{
	nes_8025_device::device_start();
	save_item(NAME(m_ram_cfg));
}

void nes_8025_fs005_device::pcb_reset()
{
	m_ram_cfg = 0;
	nes_8025_device::pcb_reset();
}

/*-------------------------------------------------

 8025 enhanced MMC3 chipset

 MMC3 clone with outer bank registers in $5000-$5FFF, NROM
 and UNROM modes, and an extended MMC3 mode with four more
 bank registers. The boards differ in the higher PRG/CHR
 address lines and in a few extra registers.

 iNES: mapper 176 (submappers 0-5)

 -------------------------------------------------*/

void nes_8025_device::update_banks()
{
	set_prg(m_prg_base, m_prg_mask);
	set_chr(m_chr_source, m_chr_base, m_chr_mask);
}

void nes_8025_device::set_prg(int prg_base, int prg_mask)
{
	uint32_t const high = prg_high();
	uint32_t const outer = prg_outer() << 1;    // in 8 KiB banks
	bool const flip = BIT(m_latch, 6);

	if (BIT(m_ext, 1))
	{
		// extended MMC3 mode: four selectable 8 KiB banks, 8 MMC3 bits
		prg8_89(high | (m_mmc_prg_bank[flip ? 2 : 0] & 0xff));
		prg8_ab(high | (m_mmc_prg_bank[1] & 0xff));
		prg8_cd(high | (m_mmc_prg_bank[flip ? 0 : 2] & 0xff));
		prg8_ef(high | (m_mmc_prg_bank[3] & 0xff));
		return;
	}

	switch (m_mode & 0x07)
	{
		case 0: case 1: case 2: case 6: case 7:
		{
			// modes 6-7 are undocumented: Meng Huan Xian Jing (Hengge) sets mode 7 and needs the whole PRG-ROM as in mode 0
			int const mode = m_mode & 0x07;
			uint32_t mask = 0x0f;
			if (mode == 0 || mode >= 6)
				mask = (m_mmc3_prg_bits == 8) ? 0xff : 0x3f;
			else if (mode == 1)
				mask = 0x1f;
			uint32_t const base = high | (outer & ~mask);
			prg8_89(base | ((flip ? 0xfe : m_mmc_prg_bank[0]) & mask));
			prg8_ab(base | (m_mmc_prg_bank[1] & mask));
			prg8_cd(base | ((flip ? m_mmc_prg_bank[0] : 0xfe) & mask));
			prg8_ef(base | (0xff & mask));
			break;
		}

		case 3: // NROM-128
			prg16_89ab((high >> 1) | prg_outer());
			prg16_cdef((high >> 1) | prg_outer());
			break;

		case 4: // NROM-256
			prg32((high >> 2) | (prg_outer() >> 1));
			break;

		case 5: // UNROM
			prg16_89ab((high >> 1) | (prg_outer() & ~0x07) | (m_unrom_latch & 0x07));
			prg16_cdef((high >> 1) | (prg_outer() & ~0x07) | 0x07);
			break;
	}
}

void nes_8025_device::set_chr(uint8_t chr, int chr_base, int chr_mask)
{
	uint32_t const outer = chr_outer() << 3 | chr_high();    // in 1K banks

	if (BIT(m_mode, 6))
	{
		// NROM CHR mode: CHR A10-A12 from the PPU
		uint32_t const bank = nrom_chr_bank() << 3;
		for (int i = 0; i < 8; i++)
			chr1_x(i, bank | i, chr_source(bank | i));
		return;
	}

	uint32_t const mask = BIT(m_mode, 4) ? 0x7f : 0xff;
	uint32_t const base = outer & ~mask;
	uint8_t const page = BIT(m_latch, 7) ? 4 : 0;
	uint32_t bank[8];
	if (BIT(m_ext, 1))
	{
		// extended MMC3 mode: $A and $B split the two 2 KiB banks of $0 and $1
		bank[0] = m_mmc_vrom_bank[0];	// $0: PPU $0000-$03FF
		bank[1] = m_ext_chr[0];		// $A: PPU $0400-$07FF
		bank[2] = m_mmc_vrom_bank[1];	// $1: PPU $0800-$0BFF
		bank[3] = m_ext_chr[1];		// $B: PPU $0C00-$0FFF
		for (int i = 4; i < 8; i++)
			bank[i] = m_mmc_vrom_bank[i - 2];	// $2-$5: PPU $1000-$1FFF
	}
	else
	{
		bank[0] = m_mmc_vrom_bank[0] & ~0x01;
		bank[1] = m_mmc_vrom_bank[0] | 0x01;
		bank[2] = m_mmc_vrom_bank[1] & ~0x01;
		bank[3] = m_mmc_vrom_bank[1] | 0x01;
		for (int i = 4; i < 8; i++)
			bank[i] = m_mmc_vrom_bank[i - 2];
	}
	for (int i = 0; i < 8; i++)
	{
		uint32_t const b = base | (bank[i] & mask);
		chr1_x(page ^ i, b, chr_source(b));
	}
}

void nes_8025_device::write_l(offs_t offset, uint8_t data)
{
	LOG("8025 write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	if (offset < 0x1000 || !BIT(offset, 4 + m_pad) || !regs_enabled())
		return;

	switch (offset & m_reg_mask)
	{
		case 0: m_mode = data; break;
		case 1: m_prg_outer = data; break;
		case 2: m_chr_outer = data; break;
		case 3: if (m_ext_mode) m_ext = data; break;
		default: write_extra(offset & m_reg_mask, data); break;
	}
	update_banks();
}

void nes_8025_device::write_h(offs_t offset, uint8_t data)
{
	LOG("8025 write_h, offset: %04x, data: %02x\n", offset, data);

	if ((m_mode & 0x07) == 5)
	{
		m_unrom_latch = data;
		set_prg(m_prg_base, m_prg_mask);
	}

	// MMC3 registers at mask $E003
	if (offset & 0x0002)
		return;

	if ((offset & 0x6001) == 0x0001 && BIT(m_ext, 1))
	{
		// extended MMC3 mode: bank registers $0-$B
		uint8_t const cmd = m_latch & 0x0f;
		if (cmd < 6)
			m_mmc_vrom_bank[cmd] = data;
		else if (cmd < 10)
			m_mmc_prg_bank[cmd - 6] = data;
		else if (cmd < 12)
			m_ext_chr[cmd - 10] = data;
		update_banks();
		return;
	}

	txrom_write(offset, data);
}

/*-------------------------------------------------

 Waixing FS-005/FS-006 board (8025 chipset)

 Games: Waixing re-releases from 2005 on (Columbus, Traitor
 Legend, Dragon Ball Z Gaiden, ...), 245-in-1 Real Game

 $A001 can turn into a RAM configuration register (32 KiB of
 banked WRAM, CHR-RAM in place of the first 8 KiB of CHR,
 single-screen mirroring), which the games also use for
 their copy protection.

 NES 2.0: mapper 176, submapper 2

 In MAME: Supported.

 -------------------------------------------------*/

uint32_t nes_8025_fs005_device::prg_high() const
{
	return BIT(m_mode, 3) << 8 | BIT(m_mode, 7) << 9 | BIT(m_chr_outer, 6) << 10 | BIT(m_chr_outer, 7) << 11 | BIT(m_chr_outer, 5) << 12;
}

int nes_8025_fs005_device::chr_source(int bank) const
{
	if (ram_config() && BIT(m_ram_cfg, 2) && bank < 8)
		return CHRRAM;
	return m_chr_source;
}

bool nes_8025_fs005_device::regs_enabled() const
{
	return !ram_config() || BIT(m_ram_cfg, 6);
}

uint8_t nes_8025_fs005_device::read_l(offs_t offset)
{
	offset += 0x100;
	if (offset >= 0x1000 && !regs_enabled())
		return device_nes_cart_interface::read_m(0x5000 | (offset & 0x0fff));

	return get_open_bus();
}

void nes_8025_fs005_device::write_l(offs_t offset, uint8_t data)
{
	if ((offset + 0x100) >= 0x1000 && !regs_enabled())
		device_nes_cart_interface::write_m(0x5000 | ((offset + 0x100) & 0x0fff), data);
	else
		nes_8025_device::write_l(offset, data);
}

uint8_t nes_8025_fs005_device::read_m(offs_t offset)
{
	if (!ram_config())
		return nes_8025_device::read_m(offset);

	if (BIT(m_ram_cfg, 7))
		return device_nes_cart_interface::read_m((m_ram_cfg & 0x03) << 13 | offset);

	return get_open_bus();
}

void nes_8025_fs005_device::write_m(offs_t offset, uint8_t data)
{
	if (!ram_config())
		nes_8025_device::write_m(offset, data);
	else if (BIT(m_ram_cfg, 7))
		device_nes_cart_interface::write_m((m_ram_cfg & 0x03) << 13 | offset, data);
}

void nes_8025_fs005_device::write_h(offs_t offset, uint8_t data)
{
	switch (offset & 0x6003)
	{
		case 0x2000:
			m_mmc_mirror = data;
			if ((data & 0x02) && ram_config())
				set_nt_mirroring(BIT(data, 0) ? PPU_MIRROR_HIGH : PPU_MIRROR_LOW);
			else
				set_nt_mirroring(BIT(data, 0) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
			break;

		case 0x2001:
			if (BIT(data, 5) || ram_config())
			{
				m_ram_cfg = data;
				update_banks();
			}
			else
				m_wram_protect = data;
			break;

		default:
			nes_8025_device::write_h(offset, data);
			break;
	}
}

/*-------------------------------------------------

 8025 chipset multicart boards

 The solder pad that selects which address bit enables the
 outer bank registers is a jumper: setting 0 works with any
 ROM image, some multicarts only show their menu with others.

 -------------------------------------------------*/

INPUT_PORTS_START( 8025_pad )
	PORT_START("JUMPER")
	PORT_CONFNAME( 0x07, 0x00, "Solder pad" )
	PORT_CONFSETTING(    0x00, "0 ($5013)" )
	PORT_CONFSETTING(    0x01, "1 ($5023)" )
	PORT_CONFSETTING(    0x02, "2 ($5043)" )
	PORT_CONFSETTING(    0x03, "3 ($5083)" )
	PORT_CONFSETTING(    0x04, "4 ($5103)" )
	PORT_CONFSETTING(    0x05, "5 ($5203)" )
	PORT_CONFSETTING(    0x06, "6 ($5403)" )
	PORT_CONFSETTING(    0x07, "7 ($5803)" )
INPUT_PORTS_END

ioport_constructor nes_8025_bmc_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( 8025_pad );
}

nes_8025_bmc_device::nes_8025_bmc_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, int mmc3_prg_bits, bool ext_mode, uint8_t reg_mask)
	: nes_8025_device(mconfig, type, tag, owner, clock, mmc3_prg_bits, ext_mode, reg_mask)
	, m_jumper(*this, "JUMPER")
{
}

/*-------------------------------------------------

 LP-8002KB / SFC-12B boards (8025 chipset, submapper 0)

 Games: YH-xxx multicarts, Rockman 6-in-1

 6 MMC3 PRG bits, no extended MMC3 mode. The SFC-12B board
 mounts both CHR-ROM and CHR-RAM, selected with $5xx0.5.

 NES 2.0: mapper 176, submapper 0

 In MAME: Supported.

 -------------------------------------------------*/

nes_8025_lp8002kb_device::nes_8025_lp8002kb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_8025_bmc_device(mconfig, NES_8025_LP8002KB, tag, owner, clock, 6, false, 0x03)
{
}

/*-------------------------------------------------

 FK23C boards (FK-xxx/BS-xxx, 8025 chipset, submapper 1)

 Games: FK-xxxx multicarts

 8 MMC3 PRG bits (fixed banks $FE/$FF), extended MMC3 mode,
 and a CNROM latch at $8000-$FFFF for the inner CHR bank in
 NROM CHR mode when $5xx0.5 is clear (16 or 32 KiB outer CHR
 bank, $5xx0.4).

 NES 2.0: mapper 176, submapper 1

 In MAME: Supported.

 -------------------------------------------------*/

nes_8025_fk23c_device::nes_8025_fk23c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_8025_bmc_device(mconfig, NES_8025_FK23C, tag, owner, clock, 8, true, 0x03)
	, m_cnrom_latch(0)
{
}

void nes_8025_fk23c_device::device_start()
{
	nes_8025_bmc_device::device_start();
	save_item(NAME(m_cnrom_latch));
}

void nes_8025_fk23c_device::pcb_reset()
{
	m_cnrom_latch = 0;
	nes_8025_bmc_device::pcb_reset();
}

uint32_t nes_8025_fk23c_device::nrom_chr_bank() const
{
	if (!cnrom_mode())
		return nes_8025_bmc_device::nrom_chr_bank();

	uint8_t const mask = BIT(m_mode, 4) ? 0x01 : 0x03;
	return (chr_outer() & ~mask) | (m_cnrom_latch & mask);
}

void nes_8025_fk23c_device::write_h(offs_t offset, uint8_t data)
{
	if (cnrom_mode())
	{
		m_cnrom_latch = data;
		set_chr(m_chr_source, m_chr_base, m_chr_mask);
	}
	nes_8025_bmc_device::write_h(offset, data);
}

/*-------------------------------------------------

 HST-162 board (8025 chipset, submapper 5)

 Games: Game 500-in-1

 6 MMC3 PRG bits; $5xx1 only gives PRG A18-A14, PRG A24-A19
 come from $4800 (mask $F800).

 NES 2.0: mapper 176, submapper 5

 In MAME: Supported.

 -------------------------------------------------*/

nes_8025_hst162_device::nes_8025_hst162_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_8025_bmc_device(mconfig, NES_8025_HST162, tag, owner, clock, 6, false, 0x03)
	, m_prg_msb(0)
{
}

void nes_8025_hst162_device::device_start()
{
	nes_8025_bmc_device::device_start();
	save_item(NAME(m_prg_msb));
}

void nes_8025_hst162_device::pcb_reset()
{
	m_prg_msb = 0;
	nes_8025_bmc_device::pcb_reset();
}

void nes_8025_hst162_device::write_l(offs_t offset, uint8_t data)
{
	if (((offset + 0x4100) & 0xf800) == 0x4800)
	{
		m_prg_msb = data & 0x3f;
		update_banks();
	}
	else
		nes_8025_bmc_device::write_l(offset, data);
}

/*-------------------------------------------------

 Waixing FW-01 board

 Games: Wai Xing Zhan Shi, Dragon Quest VIII, Jue Zhan Tai Ping
 Yang (512K); Biohazard, Grandia, San Xia Wu Yi, Xiao Ao
 Jiang Hu (1M)

 Waixing variant of the address latch multicart boards, with
 8K of battery-backed WRAM and 8K of CHR-RAM, without the
 UNROM-like modes: the 16K bank is either mirrored at $C000
 or extended to 32K. CPU A8 drives PRG A19 on the 1M
 version. Similar boards are used by Nanjing, Yancheng and
 other Chinese RPG publishers.

 iNES: mappers 242 and 227 (with battery)

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_fw01_device::pcb_reset()
{
	prg16_89ab(0);
	prg16_cdef(0);
	chr8(0, m_chr_source);
	set_nt_mirroring(PPU_MIRROR_VERT);
}

void nes_waixing_fw01_device::write_h(offs_t offset, uint8_t data)
{
	LOG("waixing_fw01 write_h, offset: %04x, data: %02x\n", offset, data);

	// address latch: A8 PRG A19, A6-A2 PRG A18-A14, A1 mirroring, A0 32K bank
	uint8_t const bank = BIT(offset, 8) << 5 | BIT(offset, 2, 5);
	if (BIT(offset, 0))
		prg32(bank >> 1);
	else
	{
		prg16_89ab(bank);
		prg16_cdef(bank);
	}
	set_nt_mirroring(BIT(offset, 1) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
}

/*-------------------------------------------------

 Waixing WXZS2 / PS2 board

 Games: Wai Xing Zhan Shi 2 (aka Phantasy Star 2),
 Bao Xiao Tien Guo, Bio Hazard, Pokemon Gold, Subor (R)

 FIXME: This used to be mapper 15. NesDev research says the
 only two games found on board K-1029 (now in multigame.cpp)
 are the two Contra multicarts. All other Waixing games
 appear to be ROM hacks to work with mapper 15. Games on
 this device need to be reassigned to correct device and/or
 replaced with original dumps that match the original boards.

 -------------------------------------------------*/

void nes_waixing_wxzs2_device::write_h(offs_t offset, uint8_t data)
{
	uint8_t flip = BIT(data, 7);
	uint8_t helper = data << 1;

	LOG("waixing_wxzs2 write_h, offset: %04x, data: %02x\n", offset, data);

	set_nt_mirroring(BIT(data, 6) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);

	switch (offset & 0x0fff)
	{
		case 0x000:
			prg8_89((helper + 0) ^ flip);
			prg8_ab((helper + 1) ^ flip);
			prg8_cd((helper + 2) ^ flip);
			prg8_ef((helper + 3) ^ flip);
			break;
		case 0x001:
			helper |= flip;
			prg8_89(helper);
			prg8_ab(helper + 1);
			prg8_cd(helper + 1);
			prg8_ef(helper + 1);
			break;
		case 0x002:
			helper |= flip;
			prg8_89(helper);
			prg8_ab(helper);
			prg8_cd(helper);
			prg8_ef(helper);
			break;
		case 0x003:
			helper |= flip;
			prg8_89(helper);
			prg8_ab(helper + 1);
			prg8_cd(helper);
			prg8_ef(helper + 1);
			break;
	}
}

/*-------------------------------------------------

 Waixing FS304 board

 Games: Zelda - A Link to the Past, Pharaoh, Fire Emblem -
 Seisen no Keifu, Mummy by Waixing; three Nanjing games
 on a compatible board (NJ023, NJ024, NJ025)

 iNES: mapper 162

 In MAME: Supported.

 -------------------------------------------------*/

void nes_waixing_fs304_device::update_prg()
{
	u8 const a16 = BIT(m_reg[3], 2) ? BIT(m_reg[0], 1) : 1;
	u8 const a15 = !BIT(m_reg[3], 0) ? BIT(m_reg[1], 1) : BIT(m_reg[3], 2) ? BIT(m_reg[0], 0) : 1;
	prg32((m_reg[2] & 0x03) << 4 | (m_reg[0] & 0x0c) | a16 << 1 | a15);
}

void nes_waixing_fs304_device::write_l(offs_t offset, uint8_t data)
{
	LOG("fs304 write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	switch (offset & 0xff00)
	{
		case 0x1000:
		case 0x1100:
		case 0x1200:
		case 0x1300:
			m_reg[BIT(offset, 8, 2)] = data;
			update_prg();
			break;
	}
}

// Automatic 4 KiB CHR-RAM switch, as in Nanjing boards (mapper 163).
uint8_t nes_waixing_fs304_device::nt_r(offs_t offset)
{
	if ((offset & 0x3ff) < 0x3c0)
		m_chr_a12 = BIT(offset, 9);
	return device_nes_cart_interface::nt_r(offset);
}

uint8_t nes_waixing_fs304_device::chr_r(offs_t offset)
{
	if (BIT(m_reg[0], 7))
		offset = (offset & 0x0fff) | (m_chr_a12 << 12);
	return device_nes_cart_interface::chr_r(offset);
}
