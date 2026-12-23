// license:BSD-3-Clause
// copyright-holders:David Haywood
// thanks-to: sampson
/* Taito Type X Skeleton
 - PC based platforms

 (insert original hardware specs, plus any other details here)
 https://wiki.arcadeotaku.com/w/Taito_Type_X
 https://wiki.arcadeotaku.com/w/Taito_Type_X%C2%B2

  Vendor: Award
 Version: v1.00
  String: 10/14/2005-Springdale-G-6A79AD4FC-00
 Sign-on: TAITO BIOS 1.19 10/14/2005
Metadata: [ACPI] DSDT FACP RSDT
          [DMI] [BIOS] Phoenix Technologies, LTD 6.00 PG 10/14/2005
                [Board]  Springdale-G
                [CPU] Socket 478 Intel Intel(R) Pentium(R) 4 CPU
          [ID] Phoenix cME FirstBIOS Desktop v1.00
    ROMs: [8086:2572] Intel 82865G iGPU

        Type: Award
        Date: October 14 2005 (10/14/2005)
  Identifier: Springdale-G
Core version: v6.00 (6)
         Bus: PCI + ISA (A)
         CPU: Pentium 4 / Core / Athlon 64 (7)
     Chipset: Intel 865/G/P/PE/848P (Springdale) (79A)
Manufacturer: DFI (D4)
     Project: F-00

TODO:
 - Undumped custom BIOSes, at least regular Type X uses a Springdale spinoff.
   \- Type X: Intel 865G "TAITO BIOS 1.19" 10/14/2005-Springdale-G-6A79AD4FC-00
      a.k.a. DFI ITOX G7S620-N-G
   \- Type X+: as above plus better PCI video/sound cards
   \- Type X7: Intel 855GME + ICH4
   \- Type X2 & Satellite Terminal: Intel Q965 + ICH8 (in taitotx2.cpp)
   \- Type X Zero: MCP7A-ION
   \- Type X3: Intel Q67 express

 - GPUs also uses custom BIOSes, again undumped;

 - To access BIOS menu needs to hold CTRL+ALT+F9 on POST. The menu is password
   protected in plaintext ...

 - The BIOS cannot load any OS that isn't the intended ones, non canonical MBR
   checks? investigate;

 - there are a lot of hacked versions of the games designed to run on PCs
   this driver is for storing information about the unmodified versions only,
   the 'hacked to run on PC' versions are of no interest to MAME, only proper
   drive images.

 - For copy protection most if not all games uses a USB dongle with sim card that
   is necessary for decrypting game containers inside HDD cfr. page 12 of the Type X2
   manual

 - (old note) some of the games are said to be encrypted, how does this work,
   how do we get the keys? some images are copies of the files from an already mounted
   filesystem, again this isn't suitable for MAME.

 - Taito's NESiCAxLive platform requires a live connection to a dedicated
   Taito Type X Zero in-store "server", that will pass the info to a intranet
   connected Type X/X2. Notice that the Type X Zero will eventually try to connect thru
   "strict" ssl pinning, which will refuse any connection that isn't the internally
   defined CA.

 - Type X Zero can also be used on specific cab setups, for example connecting two
   Type X3 usf4 for versus mode.

 - Preliminary game lists (mainly from system16.com)

    Taito Type X games

    Chaos Breaker / Dark Awake
    Data Carddass Dragon Ball Z
    Dinoking III Allosaurus
    Dinomax
    Dragon Quest - Monster Battle Road
    Dragon Quest - Monster Battle Road II Legends
    Gigawing Generations
    Gouketsuji Ichizoku: Senzo Kuyou
    Harakari Professional Baseball
    Homura
    King Of Jurassic
    KOF Sky Stage
    Matrimelee Matsuri / Power Instinct V
    Raiden III
    Raiden IV
    Shikigami No Shiro III / The Castle of Shikigami III
    Spica Adventure
    Taisen Hot Gimmick 5
    Taisen Hot Gimmick Mix Party
    Tetris The Grand Master 3 - Terror-Instinct
    The King of Fighters 98 Ultimate Match
    Trouble Witches AC
    Usagi Online
    Valve Limit R
    Zoids Card Colosseum

    Taito Type X+ games

    Battle Gear 4
    Battle Gear 4 Tuned
    Half Life 2 Survivor
    Mobile Suit Gundam - Spirits of Zeon Senshi no Kioku
    War Of The Grail

    Taito Type X2 games

    Battle Fantasia
    BlazBlue: Calamity Trigger
    BlazBlue: Chrono Phantasma
    BlazBlue: Continuum Shift
    BlazBlue: Continuum Shift Extend
    BlazBlue: Continuum Shift II
    Chase H.Q. 2 / Chase H. Q. : Nancy Yori Kinkyuu Renraku
    Chou Chabudai Gaeshi!
    Chou Chabudai Gaeshi! 2
    Chou Chabudai Gaeshi! Kyojin No Hoshi
    Cyber Diver
    D1GP Arcade
    Dariusburst - Another Chronicle
    Dariusburst - Another Chronicle EX
    Elevator Action Death Parade
    Gunslinger Stratos
    Half Life 2: Survivor Ver. 2.0
    Haunted Museum / Panic Museum
    Haunted Museum II / Panic Museum II
    Hopping Kids
    Hopping Road
    KOF Maximum Impact: Regulation A
    KOF Maximum Impact: Regulation A2
    Lord Of Vermilion Re:2
    Matrimelee Matsuri / Power Instinct V
    P4U - Persona 4 The Ultimate In Mayonaka Arena
    P4U - Persona 4 The Ultimax Ultra Suplex Hold
    Samurai Spirits Sen / Samurai Shodown: Edge of Destiny
    Senko no Ronde DUO : Dis-United Order
    Street Fighter IV
    Super Street Fighter IV Arcade Edition
    The King of Fighters XII
    The King of Fighters XIII
    The King Of Fighters XIII Climax
    Top Speed
    Wacky Races

    Taito Type X2 satellite terminal games

    Aquarian Age Alternative
    Eternal Wheel
    Lord of Vermilion
    Lord of Vermilion II

    Taito Type X Zero games

    Card de Renketsu! Densha de Go!
    Groove Coaster
    Groove Coaster 2 Heavenly Festival
    Groove Coaster 3 Link Fever
    Groove Coaster 3 EX Dream Party
    Groove Coaster 4 Starlight Road
    Groove Coaster 4 EX Infinity Highway
    Groove Coaster 4 MAX Diamond Galaxy
    Groove Coaster EX
    Kickthrough Racers
    Mogutte Horehore
    Spin Gear

*/


#include "emu.h"
#include "cpu/i386/i386.h"
#include "machine/pci.h"


namespace {

class taito_type_x_state : public driver_device
{
public:
	taito_type_x_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
	{ }

	void taito_type_x(machine_config &config);

private:
	required_device<cpu_device> m_maincpu;

	void taito_type_x_map(address_map &map) ATTR_COLD;
};


void taito_type_x_state::taito_type_x_map(address_map &map)
{
	map(0x0000'0000, 0x0009'ffff).ram();
	map(0x000e'0000, 0x000f'ffff).rom().region("bios", 0x60000);
	map(0xfff8'0000, 0xffff'ffff).rom().region("bios", 0);
}

// todo: different configs for the different machine types.
void taito_type_x_state::taito_type_x(machine_config &config)
{
	// Socket T LGA775
	// TODO: more common with Celeron D @ 2.5 GHz with at least 533 MHz FSB
	PENTIUM4(config, m_maincpu, 100'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &taito_type_x_state::taito_type_x_map);

	PCI_ROOT(config, "pci");
	// ...
}

} // anonymous namespace


/***************************************************************************

  Game drivers

***************************************************************************/

// Type X
// TODO: provide actual ROM label
#define TYPEX_BIOS_ROM \
	ROM_REGION32_LE( 0x80000, "bios", ROMREGION_ERASEFF ) \
	ROM_LOAD("typexbios.bin", 0x00000, 0x80000, CRC(f298b705) SHA1(5996a2b5c362c2a417885fcb18554d07f6a9c243) )

ROM_START( taitotx )
	TYPEX_BIOS_ROM
ROM_END

ROM_START( chaosbrk )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "chaosbreaker_v2_02j", 0, SHA1(8fe7bdc20a8d9e81f08cef60324ed9ac978a16e9) )
ROM_END

ROM_START( goketsuj )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 160GB drive
	DISK_IMAGE( "goketsuji_v200906230", 0, SHA1(f0733fbb42994208e18c6afe67f1e9746351a3a2) )
ROM_END

ROM_START( gwinggen )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "gigawing_v2_02j", 0, SHA1(e09a2e5019111765689cb205cc94e7868c55e9ca) )
ROM_END

ROM_START( homura )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "homura_v2_04jpn", 0, SHA1(0d9d24583fa786b82bf27447408111bd4686033e) )
ROM_END

ROM_START( hotgmkmp )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "wdc wd400eb-11cpf0", 0, SHA1(15f8cf77b5bdc516a891022462a42521be1d7553) )
ROM_END

ROM_START( kof98um )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "kof98um_v1_00", 0, SHA1(cf21747ddcdf802d766a2bd6a3d75a965e89b2cf) )
ROM_END

ROM_START( kofskyst)
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" )
	// Single 40GB drive(KOF SKY STAGE - M9008134A - Ver.1.00J - 40.0 GB WD - WD400BB-22JHCO)
	// d1337c5ee363a6a95a9d1caf45857993 kof_sky_stage_ver.1.00j.img
	// 0x3b61ddf8 kof_sky_stage_ver.1.00j_ata_id.bin
	DISK_IMAGE( "kof_sky_stage_v1.00j", 0, SHA1(86bdd4c7cd6f198c07c125a65b5361afe1bdd199) )
ROM_END

ROM_START( raiden3 )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "raiden3_v2_01j", 0, SHA1(60142f765a0706e938b91cc41dc14eb67bd78615) )
ROM_END

ROM_START( raiden4 )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "raiden4_v1_00j", 0, SHA1(f5ad509f57067089e0217df6d05036484b06a41a) )
ROM_END

ROM_START( shikiga3 )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 20GB drive
	DISK_IMAGE( "shikigami3_v2_06jpn", 0, SHA1(4bf41ab1a3f2cd51cd2b1e6183959d2a4878449d) )
ROM_END

ROM_START( spicaadv )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	DISK_IMAGE( "spicaadventure_v2_03j", 0, SHA1(218ee0670a7b895f42480f0fe6719ecd4f4ba9e6) )
ROM_END

// stickers: CPU Cel 2.5 GHz  MEM 256 MB  GRA 9600XT
//           TAITO Type X  Model 006B   No 150FG0217  AC100V  50/60Hz 2.5A
//           Windows(R) XP Embedded    00039-111-243-487    X11-15305
//
//           USAGI   M9006613A  VER.2.04JPN     40.0GB  WD  WD400BB-22JHCO
ROM_START( usagiol )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive, WD Caviar model WD400BB, LBA 78165360
	DISK_IMAGE( "usagionline_v2_04j", 0, SHA1(6d4a780c40ee5c9b0192932e926f144d76b87262) )
ROM_END

ROM_START( trbwtchs )
	TYPEX_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 160GB drive
	DISK_IMAGE( "troublewitches_ac_v1.00j", 0, SHA1(733ecbae040dd32447230d3fc81e6f8614715ee5) )
ROM_END


GAME( 2004, taitotx,  0,       taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Taito",     "Taito Type X BIOS", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_IS_BIOS_ROOT )

GAME( 2004, chaosbrk, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Taito",                                      "Chaos Breaker (v2.02J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2004, gwinggen, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Takumi",                                     "Giga Wing Generations (v2.02J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2005, homura,   taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "SKonec Entertainment",                       "Homura (v2.04J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2005, hotgmkmp, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "XNauts",                                     "Taisen Hot Gimmick Mix Party", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2005, raiden3,  taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "MOSS / Seibu Kaihatsu",                      "Raiden III (v2.01J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2005, spicaadv, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Taito",                                      "Spica Adventure (v2.03J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2005, usagiol,  taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Taito / Warashi",                            "Usagi: Yasei no Topai Online (v2.04J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2006, shikiga3, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Alfa System / SKonec Entertainment",         "Shikigami no Shiro III (v2.06J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2007, raiden4,  taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "MOSS / Seibu Kaihatsu",                      "Raiden IV (v1.00J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2008, kof98um,  taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "SNK Playmore",                               "The King of Fighters '98: Ultimate Match (v1.00)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2008, trbwtchs, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Adventure Planning Service / Studio SiestA", "Trouble Witches AC (v1.00J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2009, goketsuj, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Atlus",                                      "Gouketsuji Ichizoku: Senzo Kuyou (v200906230)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
GAME( 2010, kofskyst, taitotx, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "MOSS / SNK Playmore",                        "KOF Sky Stage (v1.00J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )


// Type X+
// TODO: lift BAD_DUMP after verification, provide actual ROM label
// same motherboard type, may or may not be different
#define TYPEXP_BIOS_ROM \
	ROM_REGION32_LE( 0x80000, "bios", ROMREGION_ERASEFF ) \
	ROM_LOAD("typexplusbios.bin", 0x00000, 0x80000, BAD_DUMP CRC(f298b705) SHA1(5996a2b5c362c2a417885fcb18554d07f6a9c243) )

ROM_START( taitotxp )
	TYPEXP_BIOS_ROM
ROM_END

// stickers: CPU P4 2.8 GHz  MEM 512 MB  GRA 9600XT
//           TAITO Type X+  Model 012A  No 470GM1941  AC100V  50/60Hz 3.5A
//           Windows(R) XP Embedded    00039-209-795-804    X11-15305
//
//           ****   M9006981A  VER.1.00   40.0GB  WD  WD400BB-22JHCO
ROM_START( wontmuch )
	TYPEXP_BIOS_ROM

	ROM_REGION( 0x1000, "dongle", ROMREGION_ERASEFF )
	ROM_LOAD("dongle.pic", 0, 0x1000, NO_DUMP )

	DISK_REGION( "ide:0:hdd" ) // Single 40GB drive
	// 5BC6813ADBE1525BAFED792FC12C27AB
	DISK_IMAGE( "wontmuch_v1.00", 0, SHA1(fcc9719aa68234e3df5e8cb9cd7bcb1b0dcb66b1) )
ROM_END

GAME( 2006, taitotxp, 0,        taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Taito",     "Taito Type X+ BIOS", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_IS_BIOS_ROOT )

GAME( 2006, wontmuch, taitotxp, taito_type_x, 0, taito_type_x_state, empty_init, ROT0, "Capcom", "Won!Tertainment Music Channel (v1.00)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_UNEMULATED_PROTECTION )
