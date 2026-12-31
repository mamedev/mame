// license:BSD-3-Clause
// copyright-holders:
/**************************************************************************************************

  Vendor: Phoenix
 Version: 4.0 Release 6.0
Metadata: [ACPI] DSDT FACP SSDT
          [Build] DEVEL2N1
                  04/11/07 19:01:26
          [DMI] [Board] TOPS TypeX2 Rev A00/00B
                [System] TOPS TypeX2 N/A
          [ID] Phoenix TrustedCore(tm) Embedded
          [LAN] PXE
          [Table] INTEL ICH LPC (Bridge)
                  INTEL P60 (Cache)
    ROMs: [11ab:4362] Marvell 88E8053 PCIe GbE
          [8086:2681] Intel 631xESB/632xESB SATA AHCI
          [8086:2822]       SATA (RAID 0/1/5/10) In-box Compatible ID (Desktop RST)
          [8086:2982]       82G35 Express iGPU

**************************************************************************************************/

#include "emu.h"
#include "cpu/i386/i386.h"
#include "machine/pci.h"

namespace {

class taito_type_x2_state : public driver_device
{
public:
	taito_type_x2_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
	{ }

	void taito_type_x2(machine_config &config);

private:
	required_device<cpu_device> m_maincpu;

	void taito_type_x2_map(address_map &map) ATTR_COLD;
};


void taito_type_x2_state::taito_type_x2_map(address_map &map)
{
	map(0x0000'0000, 0x0009'ffff).ram();
	map(0x000e'0000, 0x000f'ffff).rom().region("bios", 0xe0000);
	map(0xfff0'0000, 0xffff'ffff).rom().region("bios", 0);
}

void taito_type_x2_state::taito_type_x2(machine_config &config)
{
	// TODO: Socket LGA775
	PENTIUM4(config, m_maincpu, 100'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &taito_type_x2_state::taito_type_x2_map);

	PCI_ROOT(config, "pci");
	// ...
}

} // anonymous namespace


// TODO: pinpoint semantics (both have same build date/version, as above), provide actual ROM label
#define TYPEX2_BIOS_ROM \
	ROM_REGION32_LE( 0x100000, "bios", ROMREGION_ERASEFF ) \
	ROM_SYSTEM_BIOS( 0, "normal", "Taito Type X2 (unknown HW revision)" ) \
	ROMX_LOAD("typex2.rom", 0x00000, 0x100000, CRC(9ed0eab8) SHA1(c9922a4b479b013b47bd3546149d4f874f76d4fa), ROM_BIOS(0) ) \
	ROM_SYSTEM_BIOS( 1, "215a", "Taito Type X2 (TX2_215A HW)") \
	ROMX_LOAD("tx2_215a.rom", 0x00000, 0x100000, CRC(fdb08de1) SHA1(6834ee1e1eddcf16151e6e22d0420124179711cf), ROM_BIOS(1) )


ROM_START( taitotx2 )
	TYPEX2_BIOS_ROM
ROM_END


ROM_START( chasehq2 )
	TYPEX2_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 80GB drive
	// 2188b8d76766c34580d99bf5ab0848fc 696092ff8467034acc4b34702006b3afbcb90082 chase_hq_2_v2.0.6.jp.001
	DISK_IMAGE( "chase_hq_2_v2.0.6.jp", 0, SHA1(900620e27c1465dff4ced4b6ae479356c9a785e0) )
ROM_END

ROM_START( samspsen )
	TYPEX2_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 80GB drive
	//e19435da2cd417d1e2949d14a043d6e1 50ef9af80b11984c56e4f765a6f827fa5d22b404 samurai spirits sen.v1.00.001
	DISK_IMAGE( "samurai spirits sen.v1.00", 0, SHA1(5c687604066301a5b7c60f7fc778f0961efce0b6) )
ROM_END

ROM_START( kofxii )
	TYPEX2_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 80GB drive
	//2ff6b2d33ab7e915733a4328c73695de xii_ver.1.img
	DISK_IMAGE( "kof xii.v1.00", 0, SHA1(9caaca4cf4d3bacd218932004f0c761337ee8a6f) )
ROM_END

GAME( 2006, taitotx2, 0, taito_type_x2, 0, taito_type_x2_state, empty_init, ROT0, "Taito", "Taito Type X2 BIOS", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_IS_BIOS_ROOT )

GAME( 2006, chasehq2, 0, taito_type_x2, 0, taito_type_x2_state, empty_init, ROT0, "Taito",        "Chase H.Q. 2 (v2.0.6.JP)",         MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2008, samspsen, 0, taito_type_x2, 0, taito_type_x2_state, empty_init, ROT0, "SNK Playmore", "Samurai Spirits Sen (v1.00)",      MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2009, kofxii,   0, taito_type_x2, 0, taito_type_x2_state, empty_init, ROT0, "SNK Playmore", "The King of Fighters XII (v1.00)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
