// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************

    M5 cart emulation

    Plain ROM carts (game carts, BASIC-I/G/F; the BASICs may also have some RAM on board) and the
    EM-5 32KB RAM expansion.

 ***********************************************************************************************************/

#include "emu.h"
#include "rom.h"


//-------------------------------------------------
//  GLOBAL VARIABLES
//-------------------------------------------------

DEFINE_DEVICE_TYPE(M5_ROM_STD, m5_rom_device, "m5_rom", "M5 Standard ROM Carts")
DEFINE_DEVICE_TYPE(M5_ROM_EM5, m5_em5_device, "m5_em5", "M5 EM-5 RAM Expansion Cart")


//-------------------------------------------------
//  m5_rom_device - constructor
//-------------------------------------------------

m5_rom_device::m5_rom_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_m5_cart_interface(mconfig, *this)
{
}

m5_rom_device::m5_rom_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_rom_device(mconfig, M5_ROM_STD, tag, owner, clock)
{
}


//-------------------------------------------------
//  initialize_cartridge - ROM at 0x2000-0x6fff,
//  on-board RAM (if any) from 0x8000
//-------------------------------------------------

std::error_condition m5_rom_device::initialize_cartridge(std::string &message)
{
	if (!page())
		return std::error_condition();

	if (m_rom_size)
		page()->install_rom(0x2000, std::min<offs_t>(0x2000 + m_rom_size - 1, 0x6fff), m_rom);

	if (!m_ram.empty())
		page()->install_ram(0x8000, std::min<offs_t>(0x8000 + m_ram.size() - 1, 0xffff), &m_ram[0]);

	return std::error_condition();
}


//-------------------------------------------------
//  m5_em5_device - constructor
//-------------------------------------------------

m5_em5_device::m5_em5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, M5_ROM_EM5, tag, owner, clock)
	, device_m5_cart_interface(mconfig, *this)
	, m_cart_ram(*this, "ram", 0x8000, ENDIANNESS_LITTLE)
	, m_installed(false)
{
}

void m5_em5_device::device_start()
{
}


//-------------------------------------------------
//  32KB of RAM at 0x8000-0xffff: from the software
//  list entry if any, else at the first reset (the
//  card does not need any media)
//-------------------------------------------------

std::error_condition m5_em5_device::initialize_cartridge(std::string &message)
{
	if (page() && !m_installed)
	{
		page()->install_ram(0x8000, 0xffff, &m_cart_ram[0]);
		m_installed = true;
	}
	return std::error_condition();
}

void m5_em5_device::device_reset()
{
	std::string message;
	initialize_cartridge(message);
}
