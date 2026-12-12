// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************


 NES/Famicom cartridge emulation for RCM PCBs


 Here we emulate the following PCBs

 * RCM GS2004 [mapper 283]
 * RCM GS2013 [mapper 283 also]
 * RCM GS2015 [mapper 216]
 * RCM Tetris Family 9in1 [mapper 61]
 * RCM 3D Block [mapper 355]

 ***********************************************************************************************************/


#include "emu.h"
#include "rcm.h"


#ifdef NES_PCB_DEBUG
#define VERBOSE (LOG_GENERAL)
#else
#define VERBOSE (0)
#endif
#include "logmacro.h"


//-------------------------------------------------
//  constructor
//-------------------------------------------------

DEFINE_DEVICE_TYPE(NES_GS2004,  nes_gs2004_device,  "nes_gs2004",    "NES Cart RCM GS-2004 PCB")
DEFINE_DEVICE_TYPE(NES_GS2013,  nes_gs2013_device,  "nes_gs2013",    "NES Cart RCM GS-2013 PCB")
DEFINE_DEVICE_TYPE(NES_GS2015,  nes_gs2015_device,  "nes_gs2015",    "NES Cart RCM GS-2015 PCB")
DEFINE_DEVICE_TYPE(NES_TF9IN1,  nes_tf9_device,     "nes_tetrisfam", "NES Cart RCM Tetris Family 9 in 1 PCB")
DEFINE_DEVICE_TYPE(NES_3DBLOCK, nes_3dblock_device, "nes_3dblock",   "NES Cart RCM 3D Block PCB")


nes_gs2015_device::nes_gs2015_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nes_nrom_device(mconfig, NES_GS2015, tag, owner, clock)
{
}

nes_gs2004_device::nes_gs2004_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, int bank)
	: nes_nrom_device(mconfig, type, tag, owner, clock), m_base(bank * 0x2000)
{
}

nes_gs2004_device::nes_gs2004_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_gs2004_device(mconfig, NES_GS2004, tag, owner, clock, 0x20)
{
}

nes_gs2013_device::nes_gs2013_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_gs2004_device(mconfig, NES_GS2013, tag, owner, clock, 0x1f)
{
}

nes_tf9_device::nes_tf9_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_nrom_device(mconfig, NES_TF9IN1, tag, owner, clock)
{
}

nes_3dblock_device::nes_3dblock_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: nes_nrom_device(mconfig, NES_3DBLOCK, tag, owner, clock)
	, m_pic(*this, "pic")
	, m_address(0)
{
}



void nes_3dblock_device::device_start()
{
	common_start();
	save_item(NAME(m_address));

	// the PIC samples the CPU bus and drives /IRQ for a few instructions: interleave at every PIC instruction
	machine().scheduler().add_quantum(attotime::from_hz(clock() / 4), attotime::never);
}

void nes_3dblock_device::pcb_start(running_machine &machine, u8 *ciram_ptr, bool cart_mounted)
{
	nes_nrom_device::pcb_start(machine, ciram_ptr, cart_mounted);

	// the PIC program comes from the pic16c54 data area of the software list
	if (get_misc_rom_size())
	{
		memory_region *const region = memregion("pic");
		memcpy(region->base(), get_misc_rom_base(), std::min<u32>(get_misc_rom_size(), region->bytes()));
	}
	else
		logerror("PIC16C54 program missing\n");

}


/*-------------------------------------------------
 mapper specific handlers
 -------------------------------------------------*/

/*-------------------------------------------------

 RCM GS2015 Board

 Games: Bonza, Magic Jewelry 2

 Very simple mapper: writes to 0x8000-0xffff sets prg32
 to offset and chr8 to offset>>1 (when chrrom is present)

 iNES: mapper 216

 In MAME: Partially supported. Bonza games have some
 sort of card inputs for gambling purposes.

 -------------------------------------------------*/

void nes_gs2015_device::write_h(offs_t offset, uint8_t data)
{
	LOG("gs2015 write_h, offset: %04x, data: %02x\n", offset, data);

	prg32(offset);
	chr8(offset >> 1, m_chr_source);
}

uint8_t nes_gs2015_device::read_m(offs_t offset)
{
	LOG("gs2015 read_m, offset: %04x\n", offset);
	return 0;   // Videopoker Bonza needs this (sort of protection? or related to inputs?)
}

/*-------------------------------------------------

 Boards BMC-GS2004, BMC-GS2013

 Games: Tetris Family 6-in-1, 5-in-1, 12-in-1

 NES 2.0: mapper 283

 In MAME: Supported.

 -------------------------------------------------*/

u8 nes_gs2004_device::read_m(offs_t offset)
{
	LOG("gs2004 read_m, offset: %04x\n", offset);
	return m_prg[m_base + offset];    // fixed base differs per device
}

void nes_gs2004_device::write_h(offs_t offset, u8 data)
{
	LOG("gs2004 write_h, offset: %04x, data: %02x\n", offset, data);
	prg32(data);
}

/*-------------------------------------------------

 Bootleg Board by RCM for Tetris Family

 Games: Tetris Family 9 in 1, 20 in 1

 iNES: mapper 61

 In MAME: Supported.

 -------------------------------------------------*/

void nes_tf9_device::write_h(offs_t offset, u8 data)
{
	LOG("tetrisfam write_h, offset: %04x, data: %02x\n", offset, data);

	u8 bank = (offset & 0x0f) << 1 | BIT(offset, 5);
	u8 mode = !BIT(offset, 4);
	prg16_89ab(bank & ~mode);
	prg16_cdef(bank | mode);

	set_nt_mirroring(BIT(offset, 7) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
}

/*-------------------------------------------------

 Bootleg Board by RCM for 3-D Block

 Games: 3-D Block Hwang Shinwei version, Block Force

 NROM with 8K CHR-RAM, plus a PIC16C54 clocked by M2.

 NES 2.0: mapper 355

 In MAME: Supported with the PIC program in the
 pic16c54 data area of the software list, or in the
 miscellaneous ROM of a NES 2.0 file.

 -------------------------------------------------*/

// the PIC gets requests from the game at E180-E1FF
u8 nes_3dblock_device::read_h(offs_t offset)
{
	if (!machine().side_effects_disabled())
		m_address = 0x8000 | offset;
	return hi_access_rom(offset);
}

// RA0 /IRQ (output), RA1 A6, RA2 A5, RA3 A4
u8 nes_3dblock_device::pic_porta_r()
{
	return (bitswap<3>(m_address, 4, 5, 6) << 1) | 1;
}

void nes_3dblock_device::pic_porta_w(offs_t offset, u8 data, u8 mem_mask)
{
	set_irq_line((BIT(mem_mask, 0) && !BIT(data, 0)) ? ASSERT_LINE : CLEAR_LINE);
}

// RB0 A12, RB1 A7, RB2 A10, RB3 A11, RB4 A9, RB5 A8, RB6 A13, RB7 A14
u8 nes_3dblock_device::pic_portb_r()
{
	return bitswap<8>(m_address, 14, 13, 8, 9, 11, 10, 7, 12);
}

void nes_3dblock_device::device_add_mconfig(machine_config &config)
{
	// clocked by M2: one instruction every four CPU cycles
	PIC16C54(config, m_pic, DERIVED_CLOCK(1, 1));
	m_pic->read_a().set(FUNC(nes_3dblock_device::pic_porta_r));
	m_pic->write_a().set(FUNC(nes_3dblock_device::pic_porta_w));
	m_pic->read_b().set(FUNC(nes_3dblock_device::pic_portb_r));
}

ROM_START( 3dblock_pic )
	ROM_REGION16_LE( 0x400, "pic", ROMREGION_ERASE00 )
ROM_END

const tiny_rom_entry *nes_3dblock_device::device_rom_region() const
{
	return ROM_NAME( 3dblock_pic );
}
