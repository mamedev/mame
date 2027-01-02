// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
    Flash ROM emulation

    Explicitly supports:
    Intel 28F016S5 (byte-wide)
    AMD/Fujitsu 29F016 (byte-wide)
    Sharp LH28F400 (word-wide)

    Flash ROMs use a standardized command set across manufacturers,
    so this emulation should work even for non-Intel and non-Sharp chips
    as long as the game doesn't query the maker ID.

Notes:
- Page mode chips also start their programming cycle after a timeout. This
  has been implemented but no test case has been found yet.
- Device reset has been implemented for chips that have a reset pin, but no
  test case has been found yet.

*/

#include "emu.h"
#include "intelfsh.h"

#include <algorithm>
#include <bit>


//**************************************************************************
//  CONSTANTS
//**************************************************************************

namespace {

enum
{
	FM_NORMAL,  // normal read/write
	FM_READID,  // read ID
	FM_READSTATUS,  // read status
	FM_WRITEPART1,  // first half of programming, awaiting second
	FM_CLEARPART1,  // first half of clear, awaiting second
	FM_SETMASTER,   // first half of set master lock, awaiting on/off
	FM_READAMDID1,  // part 1 of alt ID sequence
	FM_READAMDID2,  // part 2 of alt ID sequence
	FM_READAMDID3,  // part 3 of alt ID sequence
	FM_ERASEAMD1,   // part 1 of AMD erase sequence
	FM_ERASEAMD2,   // part 2 of AMD erase sequence
	FM_ERASEAMD3,   // part 3 of AMD erase sequence
	FM_ERASEAMD4,   // part 4 of AMD erase sequence
	FM_BYTEPROGRAM,
	FM_WORDPROGRAM1,
	FM_WORDPROGRAM2,
	FM_BANKSELECT,
	FM_WRITEPAGEATMEL,
	FM_WRITEBUFFER1, // part 1 of write to buffer sequence
	FM_WRITEBUFFER2, // part 2 of write to buffer sequence
	FM_FAST_RESET,
	FM_WRITEPAGEWINBOND,
	FM_ERASEAMDSELECT,
	FM_READCFI,
	FM_READPROTECTION,
};

} // anonymous namespace


enum
{
	MFG_ALLIANCE = 0x52,
	MFG_AMD = 0x01,
	MFG_AMIC = 0x37,
	MFG_ATMEL = 0x1f,
	MFG_BRIGHT = 0xad,
	MFG_CATALYST = 0x31,
	MFG_EON = 0x1c,
	MFG_FUJITSU = 0x04,
	MFG_GIGADEVICE = 0xc8,
	MFG_HYUNDAI = 0xad,
	MFG_INTEL = 0x89,
	MFG_ISSI = 0xd5,
	MFG_MACRONIX = 0xc2,
	MFG_PANASONIC = 0x32,
	MFG_PMC = 0x9d,
	MFG_SAMSUNG = 0xec,
	MFG_SANYO = 0x62,
	MFG_SHARP = 0xb0,
	MFG_SPANSION = 0x01,
	MFG_SST = 0xbf,
	MFG_ST = 0x20,
	MFG_SYNCMOS = 0x40,
	MFG_TI = 0x97,
	MFG_TI_OLD = 0x01,
	MFG_TOSHIBA = 0x98,
	MFG_WINBOND_NEX = 0xef,
	MFG_WINBOND = 0xda
};



//**************************************************************************
//  GLOBAL VARIABLES
//**************************************************************************

// device type definition
DEFINE_DEVICE_TYPE(INTEL_28F016S5,           intel_28f016s5_device,           "intel_28f016s5",           "Intel 28F016S5 Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F016S,          sharp_lh28f016s_device,          "sharp_lh28f016s",          "Sharp LH28F016S Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F016S_16BIT,    sharp_lh28f016s_16bit_device,    "sharp_lh28f016s_16bit",    "Sharp LH28F016S Flash (16-bit)")
DEFINE_DEVICE_TYPE(ATMEL_29C010,             atmel_29c010_device,             "atmel_29c010",             "Atmel 29C010 Flash")
DEFINE_DEVICE_TYPE(ATMEL_29C020,             atmel_29c020_device,             "atmel_29c020",             "Atmel 29C020 Flash")
DEFINE_DEVICE_TYPE(AMD_29F010,               amd_29f010_device,               "amd_29f010",               "AMD 29F010 Flash")
DEFINE_DEVICE_TYPE(AMD_29F040,               amd_29f040_device,               "amd_29f040",               "AMD 29F040 Flash")
DEFINE_DEVICE_TYPE(AMD_29F080,               amd_29f080_device,               "amd_29f080",               "AMD 29F080 Flash")
DEFINE_DEVICE_TYPE(AMD_29F032,               amd_29f032_device,               "amd_29f032",               "AMD 29F032 Flash")
DEFINE_DEVICE_TYPE(AMD_29F400T,              amd_29f400t_device,              "amd_29f400t",              "AMD 29F400T Flash")
DEFINE_DEVICE_TYPE(AMD_29F800T,              amd_29f800t_device,              "amd_29f800t",              "AMD 29F800T Flash")
DEFINE_DEVICE_TYPE(AMD_29F800B_16BIT,        amd_29f800b_16bit_device,        "amd_29f800b_16bit",        "AMD 29F800B Flash (16-bit)")
DEFINE_DEVICE_TYPE(AMD_29LV160DT,            amd_29lv160dt_device,            "amd_29lv160dt",            "AMD 29LV160DT Flash")
DEFINE_DEVICE_TYPE(AMD_29LV160DB_16BIT,       amd_29lv160db_16bit_device,       "amd_29lv160db_16bit",       "AMD 29LV160DB Flash (16-bit)")
DEFINE_DEVICE_TYPE(AMD_29LV640MB,            amd_29lv640mb_device,            "amd_29lv640mb",            "AMD 29LV640MB Flash (16-bit)")
DEFINE_DEVICE_TYPE(AMD_29LV200T,             amd_29lv200t_device,             "amd_29lv200t",             "AMD 29LV200T Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29F160TE,         fujitsu_29f160te_device,         "mbm29f160te",              "Fujitsu MBM29F160TE Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29F160TE_16BIT,   fujitsu_29f160te_16bit_device,   "mbm29f160te_16bit",        "Fujitsu MBM29F160TE Flash (16-bit)")
DEFINE_DEVICE_TYPE(FUJITSU_29DL161TE_16BIT,  fujitsu_29dl161te_16bit_device,  "mbm29dl161te_16bit",       "Fujitsu MBM29DL161TE Flash (16-bit)")
DEFINE_DEVICE_TYPE(FUJITSU_29F016A,          fujitsu_29f016a_device,          "mbm29f016a",               "Fujitsu MBM29F016A Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29DL164BD,        fujitsu_29dl164bd_device,        "mbm29dl164bd",             "Fujitsu MBM29DL164BD Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29LV002TC,        fujitsu_29lv002tc_device,        "mbm29lv002tc",             "Fujitsu MBM29LV002TC Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29LV800B,         fujitsu_29lv800b_device,         "mbm29lv800b",              "Fujitsu MBM29LV800B Flash")
DEFINE_DEVICE_TYPE(FUJITSU_29LV160B,         fujitsu_29lv160b_device,         "mbm29lv160b",              "Fujitsu MBM29LV160B Flash")
DEFINE_DEVICE_TYPE(INTEL_E28F400B,           intel_e28f400b_device,           "intel_e28f400b",           "Intel E28F400B Flash")
DEFINE_DEVICE_TYPE(MACRONIX_29F008TC,        macronix_29f008tc_device,        "macronix_29f008tc",        "Macronix 29F008TC Flash")
DEFINE_DEVICE_TYPE(MACRONIX_29F1610MC,       macronix_29f1610mc_device,       "macronix_29f1610mc",       "Macronix 29F1610MC Flash")
DEFINE_DEVICE_TYPE(MACRONIX_29F1610MC_16BIT, macronix_29f1610mc_16bit_device, "macronix_29f1610mc_16bit", "Macronix 29F1610MC Flash (16-bit)")
DEFINE_DEVICE_TYPE(MACRONIX_29L001MC,        macronix_29l001mc_device,        "macronix_29l001mc",        "Macronix 29L001MC Flash")
DEFINE_DEVICE_TYPE(MACRONIX_29LV160TMC,      macronix_29lv160tmc_device,      "macronix_29lv160tmc",      "Macronix 29LV160TMC Flash")
DEFINE_DEVICE_TYPE(MACRONIX_29LV320ETTI,     macronix_29lv320etti_device,     "macronix_29lv320etti",     "Macronix 29LV320ETTI Flash")
DEFINE_DEVICE_TYPE(ST_M29W640GB,             st_m29w640gb_device,             "st_m29w640gb",             "ST M29W640GB Flash")
DEFINE_DEVICE_TYPE(ST_M29W640FT,             st_m29w640ft_device,             "st_m29w640ft",             "ST M29W640FT Flash")
DEFINE_DEVICE_TYPE(TMS_29F040,               tms_29f040_device,               "tms_29f040",               "Texas Instruments 29F040 Flash")

DEFINE_DEVICE_TYPE(PANASONIC_MN63F805MNP,    panasonic_mn63f805mnp_device,    "panasonic_mn63f805mnp",    "Panasonic MN63F805MNP Flash")
DEFINE_DEVICE_TYPE(SANYO_LE26FV10N1TS,       sanyo_le26fv10n1ts_device,       "sanyo_le26fv10n1ts",       "Sanyo LE26FV10N1TS Flash")
DEFINE_DEVICE_TYPE(SST_28SF040,              sst_28sf040_device,              "sst_28sf040",              "SST 28SF040 Flash")
DEFINE_DEVICE_TYPE(SST_39SF010,              sst_39sf010_device,              "sst_39sf010",              "SST 39SF010 Flash")
DEFINE_DEVICE_TYPE(SST_39SF020,              sst_39sf020_device,              "sst_39sf020",              "SST 39SF020 Flash")
DEFINE_DEVICE_TYPE(SST_39SF040,              sst_39sf040_device,              "sst_39sf040",              "SST 39SF040 Flash")
DEFINE_DEVICE_TYPE(SST_39VF020,              sst_39vf020_device,              "sst_39vf020",              "SST 39VF020 Flash")
DEFINE_DEVICE_TYPE(SST_49LF020,              sst_49lf020_device,              "sst_49lf020",              "SST 49LF020 Flash")

DEFINE_DEVICE_TYPE(AMD_AM29N643G,           amd_am29n643g_device,            "amd_am29n643g",           "AMD Am29N643G Flash")
DEFINE_DEVICE_TYPE(SAMSUNG_K8S2815ETA,       samsung_k8s2815eta_device,       "samsung_k8s2815eta",       "Samsung K8S2815ETA Flash")
DEFINE_DEVICE_TYPE(SAMSUNG_K8S6415ETA,       samsung_k8s6415eta_device,       "samsung_k8s6415eta",       "Samsung K8S6415ETA Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F400,           sharp_lh28f400_device,           "sharp_lh28f400",           "Sharp LH28F400 Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F800SG,         sharp_lh28f800sg_device,         "sharp_lh28f800sg",         "Sharp LH28F800SG Flash")
DEFINE_DEVICE_TYPE(INTEL_E28F008SA,          intel_e28f008sa_device,          "intel_e28f008sa",          "Intel E28F008SA Flash")
DEFINE_DEVICE_TYPE(INTEL_TE28F160,           intel_te28f160_device,           "intel_te28f160",           "Intel TE28F160 Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F160S3,         sharp_lh28f160s3_device,         "sharp_lh28f160s3",         "Sharp LH28F160S3 Flash")
DEFINE_DEVICE_TYPE(INTEL_TE28F320,           intel_te28f320_device,           "intel_te28f320",           "Intel TE28F320 Flash")
DEFINE_DEVICE_TYPE(SHARP_LH28F320BF,         sharp_lh28f320bf_device,         "sharp_lh28f320bf",         "Sharp LH28F320BFHE-PBTL Flash")
DEFINE_DEVICE_TYPE(INTEL_28F320J3D,          intel_28f320j3d_device,          "intel_28f320j3d",          "Intel 28F320J3D Flash")
DEFINE_DEVICE_TYPE(SPANSION_S29GL064S,       spansion_s29gl064s_device,       "spansion_s29gl064s",       "Spansion / Cypress S29GL064S Flash")
DEFINE_DEVICE_TYPE(INTEL_28F320J5,           intel_28f320j5_device,           "intel_28f320j5",           "Intel 28F320J5 Flash")
DEFINE_DEVICE_TYPE(INTEL_28F640J5,           intel_28f640j5_device,           "intel_28f640j5",           "Intel 28F640J5 Flash")

DEFINE_DEVICE_TYPE(SST_39VF400A,             sst_39vf400a_device,             "sst_39vf400a",             "SST 39VF400A Flash")

DEFINE_DEVICE_TYPE(ATMEL_49F4096,            atmel_49f4096_device,            "atmel_49f4096",            "Atmel AT49F4096 Flash")

DEFINE_DEVICE_TYPE(CAT28F020,                cat28f020_device,                "cat28f020",                "CSI CAT28F020 Flash")

DEFINE_DEVICE_TYPE(TC58FVT800,               tc58fvt800_device,               "tc58fvt800",               "Toshiba TC58FVT800 Flash")

DEFINE_DEVICE_TYPE(WINBOND_W29C020C,         winbond_w29c020c_device,               "winbond_w29c020c",               "Winbond W29C020C Flash")


//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  intelfsh_device - constructor
//-------------------------------------------------

intelfsh_device::intelfsh_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint8_t bits, uint32_t size, uint8_t maker_id, uint16_t device_id)
	: device_t(mconfig, type, tag, owner, clock),
		device_nvram_interface(mconfig, *this),
		m_region(*this, DEVICE_SELF),
		m_size(size),
		m_bits(bits),
		m_addrmask(0),
		m_device_id(device_id),
		m_device_id2(0),
		m_device_id3(0),
		m_maker_id(maker_id),
		m_sector_is_4k(false),
		m_sector_is_16k(false),
		m_top_boot_sector(false),
		m_bot_boot_sector(false),
		m_sector_erase_selection(false),
		m_erase_bank_boundary(0),
		m_erase_time_per_sector(false),
		m_page_size(0),
		m_page_timeout_usec(0),
		m_has_reset_pin(false),
		m_status(0x80),
		m_erase_sector(0),
		m_flash_mode(FM_NORMAL),
		m_flash_master_lock(false),
		m_timer(nullptr),
		m_bank(0),
		m_byte_count(0),
		m_sdp(false),
		m_page_address(0),
		m_fast_mode(false)
{
	assert(bits == 8 || bits == 16);
	assert(size != 0);
}

intelfsh8_device::intelfsh8_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint32_t size, uint8_t maker_id, uint16_t device_id)
	: intelfsh_device(mconfig, type, tag, owner, clock, 8, size, maker_id, device_id) { }

intelfsh16_device::intelfsh16_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint32_t size, uint8_t maker_id, uint16_t device_id)
	: intelfsh_device(mconfig, type, tag, owner, clock, 16, size, maker_id, device_id) { }


intel_28f016s5_device::intel_28f016s5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, INTEL_28F016S5, tag, owner, clock, 0x200000, MFG_INTEL, 0xaa) { m_has_reset_pin = true; }

fujitsu_29f160te_device::fujitsu_29f160te_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, FUJITSU_29F160TE, tag, owner, clock, 0x200000, MFG_FUJITSU, 0xd2) { m_top_boot_sector = true; m_has_reset_pin = true; }

fujitsu_29f160te_16bit_device::fujitsu_29f160te_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, FUJITSU_29F160TE_16BIT, tag, owner, clock, 0x200000, MFG_FUJITSU, 0xd2) { m_top_boot_sector = true; m_has_reset_pin = true; }

fujitsu_29dl161te_16bit_device::fujitsu_29dl161te_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, FUJITSU_29DL161TE_16BIT, tag, owner, clock, 0x200000, MFG_FUJITSU, 0x2236)
{
	m_sector_erase_selection = true;
	m_erase_bank_boundary = 0x1f0000;
	m_erase_time_per_sector = true;
	m_has_reset_pin = true;
}

fujitsu_29f016a_device::fujitsu_29f016a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, FUJITSU_29F016A, tag, owner, clock, 0x200000, MFG_FUJITSU, 0xad) { m_has_reset_pin = true; }

fujitsu_29dl164bd_device::fujitsu_29dl164bd_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, FUJITSU_29DL164BD, tag, owner, clock, 0x200000, MFG_FUJITSU, 0x35) { }

fujitsu_29lv002tc_device::fujitsu_29lv002tc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, FUJITSU_29LV002TC, tag, owner, clock, 0x40000, MFG_FUJITSU, 0x40) { }

fujitsu_29lv800b_device::fujitsu_29lv800b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, FUJITSU_29LV800B, tag, owner, clock, 0x100000, MFG_FUJITSU, 0x225b) { m_bot_boot_sector = true; m_has_reset_pin = true; }

fujitsu_29lv160b_device::fujitsu_29lv160b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, FUJITSU_29LV160B, tag, owner, clock, 0x200000, MFG_FUJITSU, 0x2249) { m_bot_boot_sector = true; m_has_reset_pin = true; }

sharp_lh28f016s_device::sharp_lh28f016s_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SHARP_LH28F016S, tag, owner, clock, 0x200000, MFG_INTEL, 0xaa) { m_has_reset_pin = true; }

sharp_lh28f016s_16bit_device::sharp_lh28f016s_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SHARP_LH28F016S_16BIT, tag, owner, clock, 0x200000, MFG_INTEL, 0xaa) { m_has_reset_pin = true; }

atmel_29c010_device::atmel_29c010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, ATMEL_29C010, tag, owner, clock, 0x20000, MFG_ATMEL, 0xd5) { m_page_size = 0x80; m_page_timeout_usec = 150; }

atmel_29c020_device::atmel_29c020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, ATMEL_29C020, tag, owner, clock, 0x40000, MFG_ATMEL, 0xda) { m_page_size = 0x100; m_page_timeout_usec = 150; }

atmel_49f4096_device::atmel_49f4096_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, ATMEL_49F4096, tag, owner, clock, 0x80000, MFG_ATMEL, 0x92) { m_sector_is_16k = true; }

amd_29f010_device::amd_29f010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F010, tag, owner, clock, 0x20000, MFG_AMD, 0x20) { m_sector_is_16k = true; m_has_reset_pin = true; }

amd_29f040_device::amd_29f040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F040, tag, owner, clock, 0x80000, MFG_AMD, 0xa4) { }

amd_29f080_device::amd_29f080_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F080, tag, owner, clock, 0x100000, MFG_AMD, 0xd5) { m_addrmask = 0x7ff; m_has_reset_pin = true; }

amd_29f032_device::amd_29f032_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F032, tag, owner, clock, 0x400000, MFG_AMD, 0x41) { m_addrmask = 0x7ff; m_has_reset_pin = true; }

amd_29f400t_device::amd_29f400t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F400T, tag, owner, clock, 0x80000, MFG_AMD, 0x23) { m_top_boot_sector = true; m_has_reset_pin = true; }

amd_29f800t_device::amd_29f800t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29F800T, tag, owner, clock, 0x100000, MFG_AMD, 0xda) { m_top_boot_sector = true; m_has_reset_pin = true; }

amd_29f800b_16bit_device::amd_29f800b_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, AMD_29F800B_16BIT, tag, owner, clock, 0x100000, MFG_AMD, 0x2258) { m_bot_boot_sector = true; m_has_reset_pin = true; }

amd_29lv160dt_device::amd_29lv160dt_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29LV160DT, tag, owner, clock, 0x200000, MFG_AMD, 0xc4) { m_has_reset_pin = true; }

amd_29lv160db_16bit_device::amd_29lv160db_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, AMD_29LV160DB_16BIT, tag, owner, clock, 0x200000, MFG_AMD, 0x2249)
{
	m_bot_boot_sector = true;
}

amd_29lv640mb_device::amd_29lv640mb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, AMD_29LV640MB, tag, owner, clock, 0x800000, MFG_AMD, 0x227e)
{
	m_device_id2 = 0x2210;
	m_device_id3 = 0x2200;
	m_bot_boot_sector = true;
	m_sector_erase_selection = true;
	m_has_reset_pin = true;
	m_addrmask = 0x7ff;
}

amd_29lv200t_device::amd_29lv200t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, AMD_29LV200T, tag, owner, clock, 0x40000, MFG_AMD, 0x3b) { m_has_reset_pin = true; }

cat28f020_device::cat28f020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, CAT28F020, tag, owner, clock, 0x40000, MFG_CATALYST, 0xbd) { }

intel_e28f008sa_device::intel_e28f008sa_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, INTEL_E28F008SA, tag, owner, clock, 0x100000, MFG_INTEL, 0xa2) { m_has_reset_pin = true; }

macronix_29f008tc_device::macronix_29f008tc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, MACRONIX_29F008TC, tag, owner, clock, 0x100000, MFG_MACRONIX, 0x81) { m_sector_is_4k = true; }

macronix_29f1610mc_device::macronix_29f1610mc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, MACRONIX_29F1610MC, tag, owner, clock, 0x200000, MFG_MACRONIX, 0xfa) { }

macronix_29f1610mc_16bit_device::macronix_29f1610mc_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, MACRONIX_29F1610MC_16BIT, tag, owner, clock, 0x100000, MFG_MACRONIX, 0xfa) { }

macronix_29l001mc_device::macronix_29l001mc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, MACRONIX_29L001MC, tag, owner, clock, 0x20000, MFG_MACRONIX, 0x51) { }

macronix_29lv160tmc_device::macronix_29lv160tmc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, MACRONIX_29LV160TMC, tag, owner, clock, 0x20000, MFG_MACRONIX, 0x49) { m_sector_is_16k = true; }

macronix_29lv320etti_device::macronix_29lv320etti_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, MACRONIX_29LV320ETTI, tag, owner, clock, 0x400000, MFG_MACRONIX, 0x22A7) { m_top_boot_sector = true; m_has_reset_pin = true; }

st_m29w640gb_device::st_m29w640gb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, ST_M29W640GB, tag, owner, clock, 0x800000, MFG_ST, 0x227e) { m_bot_boot_sector = true; m_device_id2 = 0x2210; m_device_id3 = 0x2200; m_has_reset_pin = true; }

st_m29w640ft_device::st_m29w640ft_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, ST_M29W640FT, tag, owner, clock, 0x800000, MFG_ST, 0x22ed) { m_sector_erase_selection = true; m_device_id2 = 0x2210; m_device_id3 = 0x2200; m_has_reset_pin = true; }

panasonic_mn63f805mnp_device::panasonic_mn63f805mnp_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, PANASONIC_MN63F805MNP, tag, owner, clock, 0x10000, MFG_PANASONIC, 0x1b) { m_sector_is_4k = true; }

sanyo_le26fv10n1ts_device::sanyo_le26fv10n1ts_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SANYO_LE26FV10N1TS, tag, owner, clock, 0x20000, MFG_SANYO, 0x13) { m_sector_is_4k = true; }

sst_28sf040_device::sst_28sf040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_28SF040, tag, owner, clock, 0x80000, MFG_SST, 0x04) { }

sst_39sf010_device::sst_39sf010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_39SF010, tag, owner, clock, 0x20000, MFG_SST, 0xb5) { m_addrmask = 0x7fff; m_sector_is_4k = true; }

sst_39sf020_device::sst_39sf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_39SF020, tag, owner, clock, 0x40000, MFG_SST, 0xb6) { m_addrmask = 0x7fff; m_sector_is_4k = true; }

sst_39sf040_device::sst_39sf040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_39SF040, tag, owner, clock, 0x80000, MFG_SST, 0xb7) { m_addrmask = 0x7fff; m_sector_is_4k = true; }

sst_39vf020_device::sst_39vf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_39VF020, tag, owner, clock, 0x40000, MFG_SST, 0xd6) { m_sector_is_4k = true; }

sst_49lf020_device::sst_49lf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, SST_49LF020, tag, owner, clock, 0x40000, MFG_SST, 0x61) { m_sector_is_4k = true; }

amd_am29n643g_device::amd_am29n643g_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: intelfsh16_device(mconfig, AMD_AM29N643G, tag, owner, clock, 0x800000, MFG_AMD, 0x257e)
{
	// NEM-4 service logs report 0001/257E. Extended ID words are unverified.
	m_device_id2 = 0x2502;
	m_device_id3 = 0x2500;
	m_has_reset_pin = true;
	m_little_endian = true;
	m_nokia_n643 = true;
}

samsung_k8s2815eta_device::samsung_k8s2815eta_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: intelfsh16_device(mconfig, SAMSUNG_K8S2815ETA, tag, owner, clock, 0x1000000, MFG_SAMSUNG, 0x22f8)
{
	m_has_reset_pin = true;
	m_little_endian = true;
}

samsung_k8s6415eta_device::samsung_k8s6415eta_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: intelfsh16_device(mconfig, SAMSUNG_K8S6415ETA, tag, owner, clock, 0x800000, MFG_SAMSUNG, 0x22fa)
{
	m_has_reset_pin = true;
	m_little_endian = true;
}

sharp_lh28f400_device::sharp_lh28f400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SHARP_LH28F400, tag, owner, clock, 0x80000, MFG_SHARP, 0xed) { m_has_reset_pin = true; }

// 16 symmetrical 64KB blocks
sharp_lh28f800sg_device::sharp_lh28f800sg_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SHARP_LH28F800SG, tag, owner, clock, 0x100000, MFG_SHARP, 0x50) { }

intel_te28f160_device::intel_te28f160_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_TE28F160, tag, owner, clock, 0x200000, MFG_SHARP, 0xd0) { m_has_reset_pin = true; }

sharp_lh28f160s3_device::sharp_lh28f160s3_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SHARP_LH28F160S3, tag, owner, clock, 0x200000, MFG_SHARP, 0xd0) { m_has_reset_pin = true; }

intel_te28f320_device::intel_te28f320_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_TE28F320, tag, owner, clock, 0x400000, MFG_INTEL, 0x8896) { m_has_reset_pin = true; }

spansion_s29gl064s_device::spansion_s29gl064s_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SPANSION_S29GL064S, tag, owner, clock, 0x800000, MFG_SPANSION, 0x227e)
{
	// senbbs
	m_sector_is_4k = false;
	m_has_reset_pin = true;
}

intel_e28f400b_device::intel_e28f400b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_E28F400B, tag, owner, clock, 0x80000, MFG_INTEL, 0x4471) { m_has_reset_pin = true; }

sharp_lh28f320bf_device::sharp_lh28f320bf_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SHARP_LH28F320BF, tag, owner, clock, 0x400000, MFG_SHARP, 0xb5) { m_has_reset_pin = true; }

intel_28f320j3d_device::intel_28f320j3d_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_28F320J3D, tag, owner, clock, 0x400000, MFG_INTEL, 0x16) { m_sector_is_4k = true; m_has_reset_pin = true; }

intel_28f320j5_device::intel_28f320j5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_28F320J5, tag, owner, clock, 0x400000, MFG_INTEL, 0x14)
{
	// funkball
//  m_sector_is_4k = true; 128kb?
	m_has_reset_pin = true;
}

intel_28f640j5_device::intel_28f640j5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, INTEL_28F640J5, tag, owner, clock, 0x800000, MFG_INTEL, 0x15) { m_has_reset_pin = true; }

sst_39vf400a_device::sst_39vf400a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, SST_39VF400A, tag, owner, clock, 0x80000, MFG_SST, 0xd6) { m_sector_is_4k = true; }


tms_29f040_device::tms_29f040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh8_device(mconfig, TMS_29F040, tag, owner, clock, 0x80000, MFG_AMD, 0xa4) { m_addrmask = 0x7fff; }

tc58fvt800_device::tc58fvt800_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, TC58FVT800, tag, owner, clock, 0x100000, MFG_TOSHIBA, 0x4f) { m_top_boot_sector = true; m_has_reset_pin = true; }

winbond_w29c020c_device::winbond_w29c020c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: intelfsh16_device(mconfig, WINBOND_W29C020C, tag, owner, clock, 0x40000, MFG_WINBOND, 0x45) {
	m_addrmask = 0xffff;
	m_page_size = 0x80;
	m_page_timeout_usec = 200;
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void intelfsh_device::device_start()
{
	uint32_t const page_bytes = m_page_size * ((m_bits == 16) ? 2 : 1);
	m_data = std::make_unique<uint8_t []>(m_size);
	if (m_page_size > 0)
	{
		m_page_buffer = std::make_unique<uint8_t []>(page_bytes);
		page_load_start();
	}
	m_timer = timer_alloc(FUNC(intelfsh_device::delay_tick), this);
	if (m_sector_erase_selection)
	{
		m_erase_selected = make_unique_clear<bool []>(m_size / ERASE_BLOCK_SIZE);
		save_pointer(NAME(m_erase_selected), m_size / ERASE_BLOCK_SIZE);
	}
	if (m_erase_bank_boundary)
	{
		m_erase_banks = 0;
		save_item(NAME(m_erase_banks));
	}

	save_item( NAME(m_status) );
	save_item( NAME(m_erase_sector) );
	save_item( NAME(m_flash_mode) );
	save_item( NAME(m_flash_master_lock) );
	save_item( NAME(m_bank) );
	save_item( NAME(m_byte_count) );
	save_item( NAME(m_sdp) );
	save_item( NAME(m_write_buffer) );
	save_item( NAME(m_write_buffer_start_address) );
	save_item( NAME(m_write_buffer_count) );
	save_item( NAME(m_fast_mode) );
	save_item( NAME(m_page_address) );
	if (m_page_size > 0)
		save_pointer( NAME(m_page_buffer), page_bytes );
	if (m_maker_id == MFG_SAMSUNG || m_nokia_n643)
	{
		save_item(NAME(m_erase_poll_words));
		save_item(NAME(m_protection_bank));
		save_item(NAME(m_erase_remaining));
		save_item(NAME(m_erase_status_register));
		save_item(NAME(m_amd_programmed));
	}
	save_pointer( &m_data[0], "m_data", m_size);
}

void intelfsh_device::device_reset()
{
	// a hardware reset terminates any pending operation and returns the state machine to read mode
	if (m_has_reset_pin)
	{
		m_flash_mode = FM_NORMAL;
		m_status = 0x80;
		m_amd_programmed = false;
		m_erase_poll_words = 0;
		m_erase_remaining = attotime::zero;
		m_timer->reset();
		if (m_sector_erase_selection)
			std::fill_n(m_erase_selected.get(), m_size / ERASE_BLOCK_SIZE, false);
		if (m_erase_bank_boundary)
			m_erase_banks = 0;
	}
}

//-------------------------------------------------
//  is_ready - emulates the *Busy/Ready pin on some
//             flash devices.
//-------------------------------------------------

bool intelfsh_device::is_ready()
{
	return (m_status & 0x80) ? true : false;
}

//-------------------------------------------------
//  delay_tick - handle delayed commands/events
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(intelfsh_device::delay_tick)
{
	if (m_erase_poll_words)
	{
		std::fill_n(&m_data[m_erase_sector * 2], m_erase_poll_words * 2, 0xff);
		m_erase_poll_words = 0;
		m_status = 0x80;
		return;
	}

	switch( m_flash_mode )
	{
	case FM_READSTATUS:
		m_status = 0x80;
		break;

	case FM_ERASEAMDSELECT:
	{
		uint32_t sectors = 0;
		for (uint32_t base = 0; base < m_size; )
		{
			uint32_t const length = erase_sector_size(base);
			if (m_erase_selected[base / ERASE_BLOCK_SIZE])
			{
				std::fill_n(&m_data[base], length, 0xff);
				++sectors;
			}
			base += length;
		}
		m_status |= 1 << 3;
		m_flash_mode = FM_ERASEAMD4;
		// TODO: Verify absolute erase timing.
		m_timer->adjust(attotime::from_seconds(m_erase_time_per_sector ? sectors : 1));
		break;
	}

	case FM_ERASEAMD4:
		m_flash_mode = FM_NORMAL;
		m_status = 0x80;
		if (m_erase_bank_boundary)
			m_erase_banks = 0;
		break;

	case FM_WRITEPAGEATMEL:
	case FM_WRITEPAGEWINBOND:
		// the byte-load period ended without a new write: write the latched page
		complete_page_write();
		break;
	}
}


//-------------------------------------------------
//  nvram_default - called to initialize NVRAM to
//  its default state
//-------------------------------------------------

void intelfsh_device::nvram_default()
{
	// region always wins
	if (m_region.found())
	{
		uint32_t bytes = m_region->bytes();
		if (bytes > m_size)
			bytes = m_size;

		if (m_little_endian)
		{
			std::copy_n(m_region->base(), bytes, m_data.get());
			std::fill_n(m_data.get() + bytes, m_size - bytes, 0xff);
		}
		else if (m_bits == 8)
		{
			for (offs_t offs = 0; offs < bytes; offs++)
				m_data[offs] = m_region->as_u8(offs);
		}
		else
		{
			for (offs_t offs = 0; offs < bytes; offs += 2) {
				uint16_t v = m_region->as_u16(offs / 2);
				m_data[offs] = v >> 8;
				m_data[offs+1] = v;
			}
		}
		return;
	}

	// otherwise, default to 0xff
	memset(&m_data[0], 0xff, m_size);
}


//-------------------------------------------------
//  nvram_read - called to read NVRAM from the
//  .nv file
//-------------------------------------------------

bool intelfsh_device::nvram_read(util::read_stream &file)
{
	auto const [err, actual] = read(file, &m_data[0], m_size);
	return !err && (actual == m_size);
}


//-------------------------------------------------
//  nvram_write - called to write NVRAM to the
//  .nv file
//-------------------------------------------------

bool intelfsh_device::nvram_write(util::write_stream &file)
{
	auto const [err, actual] = write(file, &m_data[0], m_size);
	return !err;
}


//-------------------------------------------------
//  read_full - generic read, called by the
//  bit-width-specific readers
//-------------------------------------------------

bool intelfsh_device::array_read_mode(offs_t offset) const
{
	if (erase_sector_contains(offset))
		return false;

	switch (m_flash_mode)
	{
	case FM_READID:
	case FM_READAMDID3:
	case FM_READCFI:
	case FM_READSTATUS:
	case FM_WRITEBUFFER1:
	case FM_WRITEBUFFER2:
	case FM_ERASEAMDSELECT:
	case FM_ERASEAMD4:
		return false;
	case FM_READPROTECTION:
		return (offset >> 20) != m_protection_bank;
	default:
		return true;
	}
}

bool intelfsh_device::erase_sector_contains(u32 address) const
{
	return address - u32(m_erase_sector) < m_erase_poll_words;
}

void intelfsh_device::start_burst_erase(u32 address, bool status_register)
{
	u32 const size = burst_sector_size(address * 2);
	u32 const base = (address * 2) & ~(size - 1);
	if (m_erase_poll_words || base < m_write_start)
	{
		m_flash_mode = FM_NORMAL;
		return;
	}
	m_erase_poll_words = size / 2;
	m_erase_sector = base / 2;
	m_erase_status_register = status_register;
	m_flash_mode = status_register ? FM_READSTATUS : FM_NORMAL;
	m_status = status_register ? 0 : 0x08;
	// Am29BDS643G typical sector erase time. Samsung timing is provisional.
	m_timer->adjust(attotime::from_msec(400));
}

u32 intelfsh_device::burst_sector_size(u32 byte_address) const
{
	if (m_nokia_n643)
	{
		// Only banks A and B have 16 KiB boot sectors (AMD 25692A2, table 7).
		return byte_address >= 0x400000 && (byte_address & 0x1fffff) >= 0x1f0000 ? 0x4000 : 0x10000;
	}

	return byte_address >= m_size - 0x10000 ? 0x2000 : 0x10000;
}

u16 intelfsh_device::read_n643_id(u32 address) const
{
	// NEM-4 polls mirrored IDs in the CS1 C: window.
	if (m_mirrored_ids && address * 2 >= m_write_start)
		address &= 7;

	switch (address)
	{
	case 0x00: return m_maker_id;
	case 0x01: return m_device_id;
	case 0x03: return 0x0042;
	case 0x0e: return m_device_id2;
	case 0x0f: return m_device_id3;
	default:   return 0;
	}
}

u16 intelfsh_device::read_word(u32 address) const
{
	u8 const *const bytes = &m_data[address * 2];
	return m_little_endian ? (bytes[1] << 8) | bytes[0] : (bytes[0] << 8) | bytes[1];
}

void intelfsh_device::program_word(u32 address, u16 data)
{
	u8 *const bytes = &m_data[address * 2];
	bytes[m_little_endian ? 1 : 0] &= data >> 8;
	bytes[m_little_endian ? 0 : 1] &= data;
}

uint32_t intelfsh_device::read_full(uint32_t address)
{
	uint32_t data = 0;
	address += m_bank << 16;

	if (erase_sector_contains(address) && !m_erase_status_register && m_flash_mode == FM_NORMAL)
	{
		u16 const status = m_status;
		if (!machine().side_effects_disabled())
			m_status ^= (m_erase_remaining == attotime::zero) ? 0x44 : 0x04;
		return status;
	}
	switch( m_flash_mode )
	{
	default:
	case FM_NORMAL:
		switch( m_bits )
		{
		case 8:
			data = m_data[address];
			break;
		case 16:
			data = read_word(address);
			break;
		}
		break;
	case FM_READPROTECTION:
		data = (address >> 20) == m_protection_bank ? 1 : read_word(address);
		break;
	case FM_READCFI:
	{
		static constexpr u8 query[] = { 'Q', 'R', 'Y', 2, 0, 0x40 };
		u32 const word = address & 0xff;
		if (word >= 0x10 && word < 0x10 + std::size(query))
			data = query[word - 0x10];
		else if (word == 0x27)
			data = std::bit_width(m_size) - 1;
		break;
	}
	case FM_READSTATUS:
	case FM_WRITEBUFFER2:
		data = m_status;
		break;
	case FM_WRITEBUFFER1:
		data = 0x80; // extended status register for write buffer flag
		break;
	case FM_READAMDID3:
		if (m_nokia_n643)
			data = read_n643_id(address);
		else if ((m_maker_id == MFG_FUJITSU && m_device_id == 0x35) || (m_maker_id == MFG_AMD && m_device_id == 0x3b))
		{
			// used in Fujitsu 29DL16X 8bits mode
			// used in AMD 29LV200 8bits mode
			switch (address & 0xff)
			{
				case 0: data = m_maker_id; break;
				case 2: data = m_device_id; break;
				case 4: data = 0; break;
			}
		}
		else if (m_maker_id == MFG_ST)
		{
			switch (address & 0xff)
			{
				case 0x00: data = m_maker_id; break;
				case 0x02: data = m_device_id; break;
				case 0x04: logerror("Block Protection Status not implemented.\n"); break;
				case 0x06: logerror("Extended Memory Block Verify Code not implemented.\n"); break;
				case 0x1c: data = m_device_id2; break;
				case 0x1e: data = m_device_id3; break;
			}
		}
		else if (m_maker_id == MFG_WINBOND)
		{
			// magistr16 checks that the device ID returns either 0x45 or 0x46, on upper byte
			// (repeated in both nibbles? cfr. page 8)
			switch (address)
			{
				case 0: data = m_maker_id << 8; break;
				case 1: data = m_device_id << 8; break;
				// TODO: lockout mode returns 0xff (unused by magistr16)
				case 2: data = 0xfe << 8; break;
				default:
					// should be address $3fff2 only
					if (!machine().side_effects_disabled())
						logerror("warning: lockout read %06x\n", address);
					data = 0xfe << 8;
					break;
			}
		}
		else if (m_maker_id == MFG_TOSHIBA && (m_device_id == 0xab || m_device_id == 0x2c || m_device_id == 0x2f))
		{
			// SNK Neo Geo Pocket cartridge flash: the BIOS also checks the block
			// protection status (0x02) and the lock status (0x80) beyond the IDs
			switch (address & 0xff)
			{
				case 0: data = m_maker_id; break;
				case 1: data = m_device_id; break;
				case 2: data = 0x02; break;
				case 3: data = 0x80; break;
			}
		}
		else
		{
			switch (address & 0xff)
			{
				case 0: data = m_maker_id; break;
				case 1: data = m_device_id; break;
				case 2: data = 0; break;
				case 14: data = m_device_id2; break;
				case 15: data = m_device_id3; break;
			}
		}
		break;
	case FM_READID:
		if (m_nokia_n643)
			data = read_n643_id(address);
		else if (m_maker_id == MFG_INTEL && m_device_id == 0x16)
		{
			switch (address & 0xff)
			{
				case 0: data = m_maker_id; break;
				case 2: data = m_device_id; break;
				case 4: data = 0; break;
			}
		}
		else
		{
			switch (address & 0xff)
			{
			case 0: // maker ID
				data = m_maker_id;
				break;
			case 1: // chip ID
				data = m_device_id;
				break;
			case 2: // block lock config
				data = 0; // we don't support this yet
				break;
			case 3: // master lock config
				if (m_flash_master_lock)
				{
					data = 1;
				}
				else
				{
					data = 0;
				}
				break;
			}
		}
		break;
	case FM_ERASEAMDSELECT:
	case FM_ERASEAMD4:
	{
		bool read_array = false;
		bool toggle_dq2 = true;
		if (m_sector_erase_selection)
		{
			// DQ6 toggles in busy banks and DQ2 only in selected sectors.
			uint32_t const byte_address = address * (m_bits / 8);
			if (m_erase_bank_boundary)
				read_array = !BIT(m_erase_banks, byte_address >= m_erase_bank_boundary);
			toggle_dq2 = m_erase_sector < 0 || m_erase_selected[byte_address / ERASE_BLOCK_SIZE];
		}
		else
		{
			// MBM29F016A permits DQ6 polling at any address during erase.
			// Firebeat's pop'n music polls sector 0 while erasing other sectors.
			read_array =
				!(m_maker_id == MFG_FUJITSU && m_device_id == 0xad)
				&& ((address < m_erase_sector) || (address >= m_erase_sector + (64 * 1024)));
		}

		if (read_array)
		{
			switch( m_bits )
			{
			case 8:
				data = m_data[address];
				break;
			case 16:
				data = read_word(address);
				break;
			}
		}
		else
		{
			uint8_t status = m_status ^ (1 << 6);
			if (toggle_dq2)
				status ^= 1 << 2;
			else
				status |= 1 << 2;
			if (!machine().side_effects_disabled())
				m_status = status;
			data = m_sector_erase_selection ? status : m_status;
		}
		break;
	}
	}

	//if (m_flash_mode != FM_NORMAL) logerror( "intelflash_read( %08x ) %08x\n", address, data );

	return data;
}


//-------------------------------------------------
//  erase_sector_size - size of the sector in bytes
//-------------------------------------------------

uint32_t intelfsh_device::erase_sector_size(uint32_t byte_address) const
{
	// Multi-sector erase parts split the first or last 64 KiB into eight 8 KiB sectors.
	bool const boot = m_bot_boot_sector ? (byte_address < 64 * 1024) : (byte_address >= m_size - 64 * 1024);
	return boot ? ERASE_BLOCK_SIZE : 64 * 1024;
}


//-------------------------------------------------
//  select_erase_sector - extend the pending erase
//-------------------------------------------------

void intelfsh_device::select_erase_sector(uint32_t address)
{
	uint32_t const byte_address = address * (m_bits / 8);
	uint32_t const length = erase_sector_size(byte_address);
	uint32_t const base = byte_address & ~(length - 1);
	std::fill_n(&m_erase_selected[base / ERASE_BLOCK_SIZE], length / ERASE_BLOCK_SIZE, true);
	m_erase_sector = base / (m_bits / 8);
	if (m_erase_bank_boundary)
		m_erase_banks |= (base >= m_erase_bank_boundary) ? 2 : 1;
	// Every additional sector selection restarts the erase timeout.
	m_timer->adjust(attotime::from_usec(50));
}


//-------------------------------------------------
//  write_full - generic write, called by the
//  bit-width-specific writers
//-------------------------------------------------

void intelfsh_device::write_full(uint32_t address, uint32_t data)
{
	//logerror( "intelflash_write( %u : %08x, %08x )\n", m_flash_mode, address, data );

	address += m_bank << 16;
	bool const samsung = m_maker_id == MFG_SAMSUNG;
	bool const burst = samsung || m_nokia_n643;
	u32 const unlock_mask = m_nokia_n643 ? 0x3ff : 0x7ff;
	bool const unlock1 = burst && (address & unlock_mask) == (m_nokia_n643 ? 0x155 : 0x555);
	bool const unlock2 = burst && (address & unlock_mask) == 0x2aa;

	if (m_erase_poll_words)
	{
		if (m_erase_remaining == attotime::zero)
		{
			if ((data & 0xff) == 0xb0)
			{
				m_erase_remaining = m_timer->remaining();
				m_timer->reset();
				m_status = m_erase_status_register ? 0xc0 : 0x80;
			}
			return;
		}
		if ((m_flash_mode == FM_NORMAL || m_flash_mode == FM_READSTATUS)
				&& (data & 0xff) == (m_erase_status_register ? 0xd0 : 0x30))
		{
			m_timer->adjust(m_erase_remaining);
			m_erase_remaining = attotime::zero;
			m_status = m_erase_status_register ? 0 : 0x08;
			m_flash_mode = m_erase_status_register ? FM_READSTATUS : FM_NORMAL;
			return;
		}
	}

	switch( m_flash_mode )
	{
	case FM_NORMAL:
	case FM_READSTATUS:
	case FM_READID:
	case FM_READAMDID3:
	case FM_READCFI:
	case FM_READPROTECTION:
		switch( data & 0xff )
		{
		case 0xf0:
		case 0xff:  // reset chip mode
			m_flash_mode = FM_NORMAL;
			m_amd_programmed = false;
			break;
		case 0x98:
			if (samsung && (address & 0x7ff) == 0x55)
				m_flash_mode = FM_READCFI;
			else
				logerror("%s: Unknown flash mode byte %x\n", machine().describe_context(), data & 0xff);
			break;
		case 0x90:
			if (m_nokia_n643 && address != 0 && address != 0x5555)
				break;
			// TODO: W640GB also needs this path
			if ( m_fast_mode && (m_maker_id == MFG_FUJITSU || (m_maker_id == MFG_ST && (m_device_id == 0x22ed || m_device_id == 0x227e))) ) // reset from fast mode (when fast mode is enabled)
				m_flash_mode = FM_FAST_RESET;
			else // read ID
				m_flash_mode = FM_READID;
			break;
		case 0x40:
		case 0x10:  // program
			if (!burst || address * 2 >= m_write_start)
				m_flash_mode = FM_WRITEPART1;
			break;
		case 0x50:  // clear status reg
			if (burst)
				m_flash_mode = FM_NORMAL;
			else if (((m_maker_id == MFG_SST && m_device_id == 0x61) || (m_maker_id == MFG_AMD && m_device_id == 0x20)) && (m_flash_mode == FM_NORMAL))
				logerror("Invalid flash mode byte %x\n", data & 0xff);
			else if (m_maker_id == MFG_ST && (address & 0xfff) == 0xaaa)
				m_flash_mode = FM_WORDPROGRAM1;
			else
			{
				m_status = 0x80;
				m_flash_mode = FM_READSTATUS;
			}
			break;
		case 0x20:  // block erase
			if (burst)
			{
				// The native programmer writes 0x20 after AMD programming.
				if (m_amd_programmed)
					m_amd_programmed = false;
				else if (!m_erase_poll_words && address * 2 >= m_write_start)
				{
					u32 const words = burst_sector_size(address * 2) / 2;
					m_erase_sector = address & ~(words - 1);
					m_flash_mode = FM_CLEARPART1;
				}
			}
			else if (m_maker_id == MFG_SST && m_device_id == 0x61)
				logerror("Unknown flash mode byte %x\n", data & 0xff);
			else if (m_maker_id == MFG_ST && (m_device_id == 0x22ed || m_device_id == 0x227e))
			{
				// unlock bypass
				m_flash_mode = FM_NORMAL;
				m_fast_mode = true;
			}
			else
			{
				m_flash_mode = FM_CLEARPART1;
			}
			break;
		case 0x60:  // set master lock
			// Samsung sector locking is unimplemented.
			if (m_nokia_n643)
			{
				m_protection_bank = address >> 20;
				m_flash_mode = FM_READPROTECTION;
			}
			else if (!samsung)
				m_flash_mode = FM_SETMASTER;
			break;
		case 0x70:  // read status
			m_flash_mode = FM_READSTATUS;
			break;
		case 0xa0: // fast program (fast mode must be enabled)
			if ( m_fast_mode && (m_maker_id == MFG_FUJITSU || (m_maker_id == MFG_ST && (m_device_id == 0x22ed || m_device_id == 0x227e))) )
			{
				m_flash_mode = FM_BYTEPROGRAM;
			}
			else
				logerror( "%s: Unknown flash mode byte %x\n", machine().describe_context(), data & 0xff );
			break;
		case 0xaa:  // AMD ID select part 1
			if ((address & 0xfff) == 0x555 || unlock1)
			{
				m_flash_mode = FM_READAMDID1;
			}
			else if( ( address & 0xfff ) == 0xaaa )
			{
				m_flash_mode = FM_READAMDID1;
			}
			break;
		case 0xe8:
			// Write to buffer (Intel StrataFlash series)
			if ( m_maker_id == MFG_INTEL && m_device_id >= 0x14 && m_device_id <= 0x16 )
				m_flash_mode = FM_WRITEBUFFER1;
			else
				logerror( "%s: Unknown flash mode byte %x\n", machine().describe_context(), data & 0xff );
			break;
		case 0x01:
		case 0xd0:
			if (m_flash_mode == FM_READPROTECTION)
			{
				m_flash_mode = FM_NORMAL;
				break;
			}
			[[fallthrough]];
		default:
			logerror( "%s: Unknown flash mode byte %x\n", machine().describe_context(), data & 0xff );
			break;
		}
		break;
	case FM_READAMDID1:
		if (unlock2 && (data & 0xff) == 0x55)
			m_flash_mode = FM_READAMDID2;
		else if( ( address & 0xffff ) == 0x2aa && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_READAMDID2;
		}
		else if( ( address & 0xffff ) == 0x2aaa && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_READAMDID2;
		}
		else if( ( address & 0xfff ) == 0x555 && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_READAMDID2;
		}
		// for AMD 29F080 address bits A11-A19 don't care, for TMS 29F040 address bits A15-A18 don't care
		else if( ( address & m_addrmask ) == ( 0xaaaa & m_addrmask ) && ( data & 0xff ) == 0x55 && m_addrmask )
		{
			m_flash_mode = FM_READAMDID2;
		}
		else
		{
			logerror( "unexpected %08x=%02x in FM_READAMDID1\n", address, data & 0xff );
			m_flash_mode = FM_NORMAL;
		}
		break;
	case FM_READAMDID2:
		if (unlock1 && (data & 0xff) == 0x90)
			m_flash_mode = FM_READAMDID3;
		else if (unlock1 && (data & 0xff) == 0x80)
			m_flash_mode = FM_ERASEAMD1;
		else if (unlock1 && (data & 0xff) == 0xa0)
			m_flash_mode = FM_BYTEPROGRAM;
		else if (((samsung && unlock1) || (m_nokia_n643 && (address & 0xfff) == 0x555)) && (data & 0xff) == 0xc0)
		{
			m_protection_bank = address >> 20;
			m_flash_mode = FM_READPROTECTION;
		}
		else if( ( address & 0xffff ) == 0x555 && ( data & 0xff ) == 0x90 )
		{
			m_flash_mode = FM_READAMDID3;
		}
		else if( ( address & 0xffff ) == 0x5555 && ( data & 0xff ) == 0x90 )
		{
			m_flash_mode = FM_READAMDID3;
		}
		else if( ( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0x90 )
		{
			m_flash_mode = FM_READAMDID3;
		}
		else if( ( address & 0xffff ) == 0x555 && ( data & 0xff ) == 0x80 )
		{
			m_flash_mode = FM_ERASEAMD1;
		}
		else if( ( address & 0xffff ) == 0x5555 && ( data & 0xff ) == 0x80 )
		{
			m_flash_mode = FM_ERASEAMD1;
		}
		else if( ( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0x80 )
		{
			m_flash_mode = FM_ERASEAMD1;
		}
		else if( ( address & 0xffff ) == 0x555 && ( data & 0xff ) == 0xa0 )
		{
			m_flash_mode = FM_BYTEPROGRAM;
		}
		else if( ( address & 0xffff ) == 0x5555 && ( data & 0xff ) == 0xa0 )
		{
			if (m_maker_id == MFG_ATMEL && (m_device_id == 0xd5 || m_device_id == 0xda))
			{
				m_sdp = true;
				m_flash_mode = FM_WRITEPAGEATMEL;
				m_byte_count = 0;
				m_page_address = address;
				m_timer->adjust(attotime::from_usec(m_page_timeout_usec));
			}
			else if (m_maker_id == MFG_WINBOND)
			{
				logerror("%s: enter Winbond SDP\n", machine().describe_context());
				m_flash_mode = FM_WRITEPAGEWINBOND;
				m_byte_count = 0;
				m_page_address = address;
				m_timer->adjust(attotime::from_usec(m_page_timeout_usec));
			}
			else
			{
				m_flash_mode = FM_BYTEPROGRAM;
			}
		}
		else if( ( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0xa0 )
		{
			m_flash_mode = FM_BYTEPROGRAM;
		}
		else if( ( address & 0xffff ) == 0x555 && ( data & 0xff ) == 0xf0 )
		{
			m_flash_mode = FM_NORMAL;
		}
		else if( ( address & 0xffff ) == 0x5555 && ( data & 0xff ) == 0xf0 )
		{
			m_flash_mode = FM_NORMAL;
		}
		else if( ( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0xf0 )
		{
			m_flash_mode = FM_NORMAL;
		}
		else if( ( address & 0xffff ) == 0x5555 && ( data & 0xff ) == 0xb0 && m_maker_id == MFG_SANYO && m_device_id == 0x13 )
		{
			m_flash_mode = FM_BANKSELECT;
		}

		// for AMD 29F080 address bits A11-A19 don't care, for TMS 29F040 address bits A15-A18 don't care
		else if(( address & m_addrmask ) == ( 0x5555 & m_addrmask ) && ( data & 0xff ) == 0x80 && m_addrmask )
		{
			m_flash_mode = FM_ERASEAMD1;
		}
		else if(( address & m_addrmask ) == ( 0x5555 & m_addrmask ) && ( data & 0xff ) == 0x90 && m_addrmask )
		{
			m_flash_mode = FM_READAMDID3;
		}
		else if(( address & m_addrmask ) == ( 0x5555 & m_addrmask ) && ( data & 0xff ) == 0xa0 && m_addrmask )
		{
			m_flash_mode = FM_BYTEPROGRAM;
		}
		else if(( address & m_addrmask ) == ( 0x5555 & m_addrmask ) && ( data & 0xff ) == 0xf0 && m_addrmask )
		{
			m_flash_mode = FM_NORMAL;
		}
		// Fast mode
		else if( ( ( address & 0xfff ) == 0xaaa || ( address & 0xfff ) == 0x555 ) && ( data & 0xff ) == 0x20 )
		{
			m_flash_mode = FM_NORMAL;
			m_fast_mode = true;
		}
		else
		{
			logerror( "unexpected %08x=%02x in FM_READAMDID2\n", address, data & 0xff );
			m_flash_mode = FM_NORMAL;
		}
		break;
	case FM_ERASEAMD1:
		if (unlock1 && (data & 0xff) == 0xaa)
			m_flash_mode = FM_ERASEAMD2;
		else if( ( address & 0xfff ) == 0x555 && ( data & 0xff ) == 0xaa )
		{
			m_flash_mode = FM_ERASEAMD2;
		}
		else if( ( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0xaa )
		{
			m_flash_mode = FM_ERASEAMD2;
		}
		else
		{
			logerror( "unexpected %08x=%02x in FM_ERASEAMD1\n", address, data & 0xff );
		}
		break;
	case FM_ERASEAMD2:
		if (unlock2 && (data & 0xff) == 0x55)
			m_flash_mode = FM_ERASEAMD3;
		else if( ( address & 0xffff ) == 0x2aa && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_ERASEAMD3;
		}
		else if( ( address & 0xffff ) == 0x2aaa && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_ERASEAMD3;
		}
		else if( ( address & 0xfff ) == 0x555 && ( data & 0xff ) == 0x55 )
		{
			m_flash_mode = FM_ERASEAMD3;
		}
		else if( ( address & m_addrmask ) == 0x2aaa && ( data & 0xff ) == 0x55 && m_addrmask )
		{
			m_flash_mode = FM_ERASEAMD3;
		}
		else
		{
			logerror( "unexpected %08x=%02x in FM_ERASEAMD2\n", address, data & 0xff );
		}
		break;
	case FM_ERASEAMD3:
		if (burst && (data & 0xff) == 0x10 && (m_write_start || m_erase_poll_words))
		{
			m_flash_mode = FM_NORMAL;
		}
		else if( (( address & 0xfff ) == 0x555 && ( data & 0xff ) == 0x10 ) ||
			(( address & 0xfff ) == 0xaaa && ( data & 0xff ) == 0x10 ) )
		{
			// chip erase
			if (m_maker_id == MFG_FUJITSU && m_device_id == 0x40)
			{
				// hardcoded for Dreamcast, TODO properly handle sector protection
				memset(&m_data[0], 0xff, 0x3A000);
				memset(&m_data[0x3C000], 0xff, 0x04000);
			}
			else
				memset(&m_data[0], 0xff, m_size);

			m_status = 1 << 3;
			m_flash_mode = FM_ERASEAMD4;
			if (m_sector_erase_selection)
				m_erase_sector = -1;
			if (m_erase_bank_boundary)
				m_erase_banks = 3;

			if (m_sector_is_4k)
			{
				m_timer->adjust( attotime::from_seconds( 1 ) );
			}
			else if(m_sector_is_16k)
			{
				m_timer->adjust( attotime::from_seconds( 4 ) );
			}
			else
			{
				m_timer->adjust( attotime::from_seconds( 16 ) );
			}
		}
		else if( ( data & 0xff ) == 0x30 )
		{
			if (burst)
			{
				m_flash_mode = FM_NORMAL;
				start_burst_erase(address, false);
				break;
			}

			if (m_sector_erase_selection)
			{
				std::fill_n(m_erase_selected.get(), m_size / ERASE_BLOCK_SIZE, false);
				if (m_erase_bank_boundary)
					m_erase_banks = 0;
				m_status = 0;
				m_flash_mode = FM_ERASEAMDSELECT;
				select_erase_sector(address);
				break;
			}

			// sector erase
			uint32_t base = address * ((m_bits == 16) ? 2 : 1);
			if (m_sector_is_4k)
			{
				memset(&m_data[base & ~0xfff], 0xff, 4 * 1024);
				m_erase_sector = address & ((m_bits == 16) ? ~0x7ff : ~0xfff);
				m_timer->adjust( attotime::from_msec( 125 ) );
			}
			else if(m_sector_is_16k)
			{
				memset(&m_data[base & ~0x3fff], 0xff, 16 * 1024);
				m_erase_sector = address & ((m_bits == 16) ? ~0x1fff : ~0x3fff);
				m_timer->adjust( attotime::from_msec( 500 ) );
			}
			else if(m_top_boot_sector && base >= (m_size - 64*1024))
			{
				if (base >= (m_size - (16*1024)))
				{
					memset(&m_data[base & ~0x3fff], 0xff, 16 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0x1fff : ~0x3fff);
					m_timer->adjust( attotime::from_msec( 500 ) );
				}
				else if (base >= (m_size - (32*1024)))
				{
					memset(&m_data[base & ~0x1fff], 0xff, 8 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0xfff : ~0x1fff);
					m_timer->adjust( attotime::from_msec( 250 ) );
				}
				else
				{
					memset(&m_data[base & ~0x7fff], 0xff, 32 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0x3fff : ~0x7fff);
					m_timer->adjust( attotime::from_msec( 500 ) );
				}
			}
			else if(m_bot_boot_sector && base < (64*1024))
			{
				if (m_maker_id == MFG_ST)
				{
					memset(&m_data[base & ~0x1fff], 0xff, 8 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0xfff : ~0x1fff);
					m_timer->adjust(attotime::from_msec(250));
				}
				else if (base < (16*1024))
				{
					memset(&m_data[base & ~0x3fff], 0xff, 16 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0x1fff : ~0x3fff);
					m_timer->adjust( attotime::from_msec( 500 ) );
				}
				else if (base < (32*1024))
				{
					memset(&m_data[base & ~0x1fff], 0xff, 8 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0xfff : ~0x1fff);
					m_timer->adjust( attotime::from_msec( 250 ) );
				}
				else
				{
					memset(&m_data[base & ~0x7fff], 0xff, 32 * 1024);
					m_erase_sector = address & ((m_bits == 16) ? ~0x3fff : ~0x7fff);
					m_timer->adjust( attotime::from_msec( 500 ) );
				}
			}
			else if (m_maker_id == MFG_FUJITSU && m_device_id == 0x40)
			{
				constexpr u32 sectors[] = { 0x10000, 0x10000, 0x10000, 0x08000, 0x02000, 0x02000, 0x4000 };

				u32 sec_num = 0;
				u32 toffset = base;
				while (toffset >= sectors[sec_num])
					toffset -= sectors[sec_num++];
				u32 sec_len = sectors[sec_num];

				if (sec_num != 5) // hardcoded for Dreamcast, TODO properly handle sector protection
				{
					memset(&m_data[base & ~(sec_len - 1)], 0xff, sec_len);
				}
				m_erase_sector = address & ~(sec_len - 1);
				m_timer->adjust(attotime::from_seconds(1));
			}
			else
			{
				memset(&m_data[base & ~0xffff], 0xff, 64 * 1024);
				m_erase_sector = address & ((m_bits == 16) ? ~0x7fff : ~0xffff);
				m_timer->adjust( attotime::from_seconds( 1 ) );
			}

			m_status = 1 << 3;
			m_flash_mode = FM_ERASEAMD4;
		}
		else if ((data & 0xff) == 0x20 && m_maker_id == MFG_ATMEL && (m_device_id == 0xd5 || m_device_id == 0xda))
		{
			m_sdp = false;
			m_flash_mode = FM_WRITEPAGEATMEL;
			m_byte_count = 0;
			m_page_address = address;
			m_timer->adjust(attotime::from_usec(m_page_timeout_usec));
		}
		else if (m_maker_id == MFG_WINBOND && (data & 0xff) == 0x60 && (( address & 0xffff ) == 0x5555))
		{
			m_flash_mode = FM_READAMDID3;
			logerror("%s: Winbond enter ID mode\n", machine().describe_context());
		}
		else
		{
			logerror( "unexpected %08x=%02x in FM_ERASEAMD3\n", address, data & 0xff );
		}
		break;
	case FM_ERASEAMDSELECT:
		if ((data & 0xff) == 0x30)
			select_erase_sector(address);
		else if ((data & 0xff) != 0xb0) // TODO: erase suspend
		{
			m_timer->reset();
			m_status = 0x80;
			m_flash_mode = FM_NORMAL;
			if (m_erase_bank_boundary)
				m_erase_banks = 0;
		}
		break;

	case FM_BYTEPROGRAM:
		switch( m_bits )
		{
		case 8:
			if (m_maker_id == MFG_FUJITSU && m_device_id == 0x40)
			{
				// TODO: properly handle sector protection; hardcoded for Dreamcast
				if (address < 0x3a000 || address >= 0x3c000)
					m_data[address] &= data;
			}
			else
			{
				m_data[address] &= data;
			}
			break;
		case 16: // senbbs test mode requires this, note, flash type is guessed there based on manufacturer + device ident as markings were erased
			if (!burst || (address * 2 >= m_write_start && !erase_sector_contains(address)))
				program_word(address, data);
			m_amd_programmed = burst;
			break;
		default:
			logerror( "FM_BYTEPROGRAM not supported when m_bits == %d (address %08x data %04x)\n", m_bits, address, data );
			break;
		}
		m_flash_mode = FM_NORMAL;
		break;
	case FM_WORDPROGRAM1:
		switch(m_bits)
		{
		case 8:
			m_data[address] &= data;
			break;
		case 16:  // 16bit mode not tested
			logerror("16-bit mode word programming not tested.\n");
			m_data[address*2] &= data >> 8;
			m_data[address*2+1] &= data;
			break;
		default:
			logerror("FM_WORDPROGRAM not supported when m_bits == %d (address %08x data %04x)\n", m_bits, address, data);
			break;
		}
		m_flash_mode = FM_WORDPROGRAM2;
		break;
	case FM_WORDPROGRAM2:
		switch(m_bits)
		{
		case 8:
			m_data[address] &= data;
			break;
		case 16:
			logerror("16-bit mode word programming not tested.\n");
			m_data[address*2] &= data >> 8;
			m_data[address*2+1] &= data;
			break;
		default:
			logerror("FM_WORDPROGRAM not supported when m_bits == %d (address %08x data %04x)\n", m_bits, address, data);
			break;
		}
		m_flash_mode = FM_NORMAL;
		break;
	case FM_WRITEPART1:
		switch( m_bits )
		{
		case 8:
			m_data[address] &= data;
			break;
		case 16:
			if (!burst || (address * 2 >= m_write_start && !erase_sector_contains(address)))
				program_word(address, data);
			break;
		default:
			logerror( "FM_WRITEPART1 not supported when m_bits == %d\n", m_bits );
			break;
		}
		m_status = 0x80;
		if (m_maker_id == MFG_SST && m_device_id == 0x04)
			m_flash_mode = FM_NORMAL;
		else
			m_flash_mode = FM_READSTATUS;
		break;
	case FM_WRITEPAGEATMEL:
		if (m_byte_count == 0 && !m_sdp && (address & 0xfff) == 0x555 && (data & 0xff) == 0xaa)
		{
			m_timer->reset();
			m_flash_mode = FM_READAMDID1;
		}
		else
		{
			m_page_address = address;

			switch( m_bits )
			{
			case 8:
				m_page_buffer[address & (m_page_size - 1)] = data;
				break;
			case 16:
				m_page_buffer[(address*2) & (m_page_size*2 - 1)] = data >> 8;
				m_page_buffer[(address*2+1) & (m_page_size*2 - 1)] = data;
				break;
			default:
				logerror( "FM_WRITEPAGEATMEL not supported when m_bits == %d\n", m_bits );
				break;
			}

			m_byte_count++;

			if (m_byte_count == m_page_size)
			{
				complete_page_write();
			}
			else
			{
				// a new byte load restarts the load period timeout
				m_timer->adjust(attotime::from_usec(m_page_timeout_usec));
			}
		}
		break;
	case FM_WRITEPAGEWINBOND:
		if ((address & 0xffff) == 0x5555 && (data & 0xff) == 0x20)
		{
			m_timer->reset();
			page_load_start();
			m_flash_mode = FM_NORMAL;
		}
		else
		{
			// TODO: magistr16 writes in byte units, confirm me
			// (and propagates due of 68k byte smearing)
			m_page_address = address;

			m_page_buffer[(address*2) & (m_page_size*2 - 1)] = data >> 8;
			m_page_buffer[(address*2+1) & (m_page_size*2 - 1)] = data;

			m_byte_count++;

			if (m_byte_count == m_page_size)
			{
				complete_page_write();
			}
			else
			{
				// a new byte load restarts the load period timeout
				m_timer->adjust(attotime::from_usec(m_page_timeout_usec));
			}
		}
		break;

	case FM_CLEARPART1:
		if (burst)
		{
			u32 const size = burst_sector_size(address * 2);
			u32 const base = (address * 2) & ~(size - 1);
			if ((data & 0xff) == 0xd0 && (base / 2) == m_erase_sector)
			{
				start_burst_erase(address, true);
			}
			else
				m_flash_mode = FM_NORMAL;
			break;
		}
		if( ( data & 0xff ) == 0xd0 )
		{
			if (m_maker_id == MFG_SST && m_device_id == 0x04)
			{
				// clear the 256 bytes block containing the current address to all 0xffs
				uint32_t base = address * ((m_bits == 16) ? 2 : 1);
				memset(&m_data[base & ~0xff], 0xff, 256);

				m_timer->adjust( attotime::from_msec( 4 ) );
			}
			else if (m_maker_id == MFG_INTEL && m_device_id == 0x4471)
			{
				// 00000-03fff -  16KB boot block (may be write protected via external pins)
				// 04000-05fff -   8KB parameter block
				// 06000-07fff -   8KB parameter block
				// 08000-1ffff -  96KB main block
				// 20000-3ffff - 128KB main block
				// 40000-5ffff - 128KB main block
				// 60000-7ffff - 128KB main block
				// erase duration is 0.3s for boot and parameter blocks, and 0.6s for main blocks
				uint32_t base = (address & 0x3ffff) * 2;
				int size, duration;
				if (base < 0x4000)
				{
					base = 0;
					size = 0x4000;
					duration = 300;
				}
				else if (base < 0x8000)
				{
					base &= 0x6000;
					size = 0x2000;
					duration = 300;
				}
				else if (base < 0x20000)
				{
					base = 0x8000;
					size = 0x18000;
					duration = 600;
				}
				else
				{
					base &= 0x60000;
					size = 0x20000;
					duration = 600;
				}

				// clear the block containing the current address to all 0xffffs
				memset(&m_data[base], 0xff, size);

				m_timer->adjust( attotime::from_msec( duration ) );
			}
			else
			{
				// clear the 64k block containing the current address to all 0xffs
				uint32_t base = address * ((m_bits == 16) ? 2 : 1);
				memset(&m_data[base & ~0xffff], 0xff, 64 * 1024);

				m_timer->adjust( attotime::from_seconds( 1 ) );
			}

			m_status = 0x00;
			m_flash_mode = FM_READSTATUS;
			break;
		}
		else
		{
			logerror( "unexpected %02x in FM_CLEARPART1\n", data & 0xff );
		}
		break;
	case FM_SETMASTER:
		switch( data & 0xff )
		{
		case 0xf1:
			m_flash_master_lock = true;
			break;
		case 0xd0:
			m_flash_master_lock = false;
			break;
		default:
			logerror( "unexpected %08x=%02x in FM_SETMASTER:\n", address, data & 0xff );
			break;
		}
		m_flash_mode = FM_READSTATUS;
		break;
	case FM_WRITEBUFFER1:
		// Datasheets don't specify what happens when the word count is outside of
		// the valid range so clamp and pray
		if ( m_bits == 16 )
			m_write_buffer_count = std::min<uint32_t>(data, 0xf) + 1;
		else
			m_write_buffer_count = std::min<uint32_t>(data, 0x1f) + 1;

		m_status = 0x80;
		m_flash_mode = FM_WRITEBUFFER2;
		m_byte_count = 0;
		break;
	case FM_WRITEBUFFER2:
		{
			if ( m_byte_count < m_write_buffer_count )
			{
				if ( m_byte_count == 0 )
					m_write_buffer_start_address = address;

				if ( address >= m_write_buffer_start_address + m_write_buffer_count )
				{
					// All subsequent addresses must lie within the start address plus the count
					// Set error bits and abort
					m_status = (1 << 4) | (1 << 5);
					m_flash_mode = FM_READSTATUS;
				}
				else
				{
					if ( m_bits == 8 )
					{
						m_write_buffer[m_byte_count] = data;
					}
					else
					{
						m_write_buffer[m_byte_count * 2] = data >> 8;
						m_write_buffer[m_byte_count * 2 + 1] = data;
					}

					m_byte_count++;
				}
			}
			else
			{
				if ( ( data & 0xff ) == 0xd0 )
				{
					// Confirmation byte received, commit buffered data
					uint32_t base = m_write_buffer_start_address * ((m_bits == 16) ? 2 : 1);
					uint32_t len = m_write_buffer_count * ((m_bits == 16) ? 2 : 1);
					for (uint32_t i = 0; i < len; i++)
						m_data[base + i] &= m_write_buffer[i];
					m_status = 0x80;
				}
				else
				{
					// Invalid Command/Sequence, set error bits and abort
					m_status = (1 << 4) | (1 << 5);
				}

				m_flash_mode = FM_READSTATUS;
			}
		}
		break;
	case FM_BANKSELECT:
		m_bank = data & 0xff;
		m_flash_mode = FM_NORMAL;
		break;
	case FM_FAST_RESET:
		if ( ( data & 0xff ) == 0xf0 || ( data & 0xff ) == 0 ) {
			m_fast_mode = false;
			m_flash_mode = FM_NORMAL;
		} else
			logerror( "unexpected %08x=%02x in FM_FAST_RESET:\n", address, data & 0xff );
		break;
	}
}


void intelfsh_device::page_load_start()
{
	if (m_page_size > 0)
		memset(m_page_buffer.get(), 0xff, m_page_size * ((m_bits == 16) ? 2 : 1));
	m_byte_count = 0;
}


// the byte-load period ends: the device erases the latched page, programs the
// latched data, and returns to read mode as its page-write state requires
void intelfsh_device::complete_page_write()
{
	m_timer->reset();

	uint32_t const page_bytes = m_page_size * ((m_bits == 16) ? 2 : 1);
	uint32_t const base = (m_page_address * ((m_bits == 16) ? 2 : 1)) & ~(page_bytes - 1);
	memcpy(&m_data[base], m_page_buffer.get(), page_bytes);
	page_load_start();

	if (m_flash_mode == FM_WRITEPAGEWINBOND)
	{
		m_flash_mode = FM_NORMAL;
		m_sdp = false;
	}
	else if (m_sdp)
		m_flash_mode = FM_NORMAL;
}
