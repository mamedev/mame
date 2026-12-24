// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************


 NES/Famicom cartridge emulation for Nanjing PCBs


 TODO:
 - submapper 1 (NJ-YUYIN0106 with ADPCM chip)

 ***********************************************************************************************************/


#include "emu.h"
#include "nanjing.h"


#ifdef NES_PCB_DEBUG
#define VERBOSE (LOG_GENERAL)
#else
#define VERBOSE (0)
#endif
#include "logmacro.h"


//-------------------------------------------------
//  constructor
//-------------------------------------------------

DEFINE_DEVICE_TYPE(NES_NANJING, nes_nanjing_device, "nes_nanjing", "NES Cart Nanjing PCB")


nes_nanjing_device::nes_nanjing_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_NANJING, tag, owner, clock)
	, m_mode(0)
	, m_feedback(0)
	, m_chr_a12(0)
{
}


void nes_nanjing_device::device_start()
{
	common_start();
	save_item(NAME(m_bank));
	save_item(NAME(m_mode));
	save_item(NAME(m_feedback));
	save_item(NAME(m_chr_a12));
}

void nes_nanjing_device::pcb_reset()
{
	chr8(0, m_chr_source);

	// all registers are cleared on reset: the game boots in 32 KiB bank #3
	m_bank[0] = m_bank[1] = 0;
	m_mode = 0;
	m_feedback = 0;
	m_chr_a12 = 0;
	update_prg();
}



/*-------------------------------------------------
 mapper specific handlers
 -------------------------------------------------*/

/*-------------------------------------------------

 Nanjing FC-001 board

 Games: most Nanjing games (Harvest Moon, Diablo,
 Final Fantasy IV, ...)

 The PRG bank order is the one read with $5300=$04, as in
 NES 2.0 images: older dumps might have the 32 KiB banks
 1 and 2 of every group of 4 swapped and do not work.

 iNES: mapper 163

 In MAME: Supported.

 -------------------------------------------------*/

// Automatic 4 KiB CHR-RAM switch: on the nametable fetch CHR A12 is latched, so the left pattern table
// is used for the top half of any nametable and the right one for the bottom half, regardless of the
// scroll position. CHR-RAM writes go through $2007 outside rendering and stay linear.
uint8_t nes_nanjing_device::nt_r(offs_t offset)
{
	if ((offset & 0x3ff) < 0x3c0)
		m_chr_a12 = BIT(offset, 9);
	return device_nes_cart_interface::nt_r(offset);
}

uint8_t nes_nanjing_device::chr_r(offs_t offset)
{
	if (BIT(m_bank[0], 7))
		offset = (offset & 0x0fff) | (m_chr_a12 << 12);
	return device_nes_cart_interface::chr_r(offset);
}

void nes_nanjing_device::update_prg()
{
	u8 bank = (m_bank[1] & 0x03) << 4 | (m_bank[0] & 0x0f);
	if (!BIT(m_mode, 2))
		bank |= 0x03;
	prg32(bank);
}

void nes_nanjing_device::write_l(offs_t offset, uint8_t data)
{
	LOG("nanjing write_l, offset: %04x, data: %02x\n", offset, data);

	offset += 0x100;
	u8 const real_bank = BIT(m_mode, 0) ? bitswap<8>(data, 7, 6, 5, 4, 3, 2, 0, 1) : data;

	switch (offset & 0x1f00)
	{
		case 0x1000:
			m_bank[0] = real_bank;
			update_prg();
			break;

		case 0x1100:
			if (!BIT(offset, 0))
				m_feedback = BIT(real_bank, 2);
			else if (BIT(real_bank, 0))
				m_feedback ^= 1;
			break;

		case 0x1200:
			// 1 MiB games connect both PRG A19 and A20 outputs to ROM A19: no bit swap
			m_bank[1] = (m_prg_chunks <= 0x40) ? (BIT(data, 0) | BIT(data, 1)) : real_bank;
			update_prg();
			break;

		case 0x1300:
			m_mode = data;
			update_prg();
			break;
	}
}

uint8_t nes_nanjing_device::read_l(offs_t offset)
{
	LOG("nanjing read_l, offset: %04x\n", offset);

	offset += 0x100;
	if ((offset & 0x1300) == 0x1100)
		return (get_open_bus() & ~0x04) | (m_feedback ? 0 : 0x04);

	return get_open_bus();
}
