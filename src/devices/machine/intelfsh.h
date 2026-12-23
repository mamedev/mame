// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
    Intel Flash ROM emulation
*/

#ifndef MAME_MACHINE_INTELFSH_H
#define MAME_MACHINE_INTELFSH_H

#pragma once

class intelfsh_device : public device_t,
						public device_nvram_interface
{
public:
	uint8_t *base() { return &m_data[0]; }

	bool is_ready();
	bool array_read_mode(offs_t offset) const;
	void set_write_start(u32 byte_address) { m_write_start = byte_address; }
	void set_mirrored_ids(bool enable) { m_mirrored_ids = enable; }

protected:
	// construction/destruction
	intelfsh_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint8_t bits, uint32_t size, uint8_t maker_id, uint16_t device_id);

	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_nvram_interface overrides
	virtual void nvram_default() override;
	virtual bool nvram_read(util::read_stream &file) override;
	virtual bool nvram_write(util::write_stream &file) override;

	// derived helpers
	uint32_t read_full(uint32_t offset);
	void write_full(uint32_t offset, uint32_t data);
	void page_load_start();
	void complete_page_write();

	TIMER_CALLBACK_MEMBER(delay_tick);

	optional_memory_region   m_region;

	// configuration state
	uint32_t                 m_size;
	uint8_t                  m_bits;
	uint32_t                 m_addrmask;
	uint16_t                 m_device_id;
	uint16_t                 m_device_id2;
	uint16_t                 m_device_id3;
	uint8_t                  m_maker_id;
	bool                     m_sector_is_4k;
	bool                     m_sector_is_16k;
	bool                     m_top_boot_sector;
	bool                     m_bot_boot_sector;
	bool                     m_sector_erase_selection; // multi-sector erase with eight 8 KiB boot sectors
	uint32_t                 m_erase_bank_boundary; // byte offset; zero for a single bank
	bool                     m_erase_time_per_sector;
	uint16_t                 m_page_size;
	uint32_t                 m_page_timeout_usec;

	// whether the device has a hardware reset pin
	bool                     m_has_reset_pin;

	// internal state
	std::unique_ptr<uint8_t[]> m_data;
	uint8_t                  m_status;
	int32_t                  m_erase_sector;
	int32_t                  m_flash_mode;
	bool                     m_flash_master_lock;
	emu_timer *              m_timer;
	int32_t                  m_bank;
	uint16_t                 m_byte_count;
	bool                     m_sdp;

	uint8_t                  m_write_buffer[32];
	uint32_t                 m_write_buffer_start_address;
	uint32_t                 m_write_buffer_count;
	uint32_t                 m_page_address;
	std::unique_ptr<uint8_t[]> m_page_buffer;

	bool                     m_fast_mode;
	bool                     m_little_endian = false;
	bool                     m_nokia_n643 = false;

private:
	u16 read_word(u32 address) const;
	void program_word(u32 address, u16 data);
	u32 burst_sector_size(u32 byte_address) const;
	bool erase_sector_contains(u32 address) const;
	void start_burst_erase(u32 address, bool status_register);
	u16 read_n643_id(u32 address) const;

	u32                      m_write_start = 0;
	u32                      m_erase_poll_words = 0;
	u32                      m_protection_bank = 0;
	attotime                 m_erase_remaining = attotime::zero;
	bool                     m_erase_status_register = false;
	bool                     m_mirrored_ids = false;
	bool                     m_amd_programmed = false;

	static constexpr uint32_t ERASE_BLOCK_SIZE = 8 * 1024;

	uint32_t erase_sector_size(uint32_t byte_address) const;
	void select_erase_sector(uint32_t address);

	std::unique_ptr<bool[]>    m_erase_selected;
	uint8_t                  m_erase_banks;
};


// ======================> intelfsh8_device

class intelfsh8_device : public intelfsh_device
{
public:
	// public interface
	uint8_t read(offs_t offset) { return read_full(offset); }
	void write(offs_t offset, uint8_t data) { write_full(offset, data); }

	uint8_t read_raw(offs_t offset) { return m_data[offset]; }
	void write_raw(offs_t offset, uint8_t data) { m_data[offset] = data; }

protected:
	// construction/destruction
	intelfsh8_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint32_t size, uint8_t maker_id, uint16_t device_id);
};


// ======================> intelfsh16_device

class intelfsh16_device : public intelfsh_device
{
public:
	// public interface
	uint16_t read(offs_t offset) { return read_full(offset); }
	void write(offs_t offset, uint16_t data) { write_full(offset, data); }

	uint16_t read_raw(offs_t offset) { return m_data[offset*2] | (m_data[offset*2+1] << 8); }
	void write_raw(offs_t offset, uint16_t data) { m_data[offset*2] = data; m_data[offset*2+1] = data >> 8; }

protected:
	// construction/destruction
	intelfsh16_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint32_t size, uint8_t maker_id, uint16_t device_id);
};


// ======================> trivial variants

class amd_am29n643g_device : public intelfsh16_device
{
public:
	amd_am29n643g_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
};

class samsung_k8s2815eta_device : public intelfsh16_device
{
public:
	samsung_k8s2815eta_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
};

class samsung_k8s6415eta_device : public intelfsh16_device
{
public:
	samsung_k8s6415eta_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
};

// 8-bit variants
class intel_28f016s5_device : public intelfsh8_device
{
public:
	intel_28f016s5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29f160te_device : public intelfsh8_device
{
public:
	fujitsu_29f160te_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29f016a_device : public intelfsh8_device
{
public:
	fujitsu_29f016a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29dl164bd_device : public intelfsh8_device
{
public:
	fujitsu_29dl164bd_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29lv002tc_device : public intelfsh8_device
{
public:
	fujitsu_29lv002tc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class atmel_29c010_device : public intelfsh8_device
{
public:
	atmel_29c010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f010_device : public intelfsh8_device
{
public:
	amd_29f010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f040_device : public intelfsh8_device
{
public:
	amd_29f040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f080_device : public intelfsh8_device
{
public:
	amd_29f080_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f032_device : public intelfsh8_device
{
public:
	amd_29f032_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f400t_device : public intelfsh8_device
{
public:
	amd_29f400t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f800t_device : public intelfsh8_device
{
public:
	amd_29f800t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29lv160dt_device : public intelfsh8_device
{
public:
	amd_29lv160dt_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29lv200t_device : public intelfsh8_device
{
public:
	amd_29lv200t_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class atmel_29c020_device : public intelfsh8_device
{
public:
	atmel_29c020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f016s_device : public intelfsh8_device
{
public:
	sharp_lh28f016s_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_e28f008sa_device : public intelfsh8_device
{
public:
	intel_e28f008sa_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29f008tc_device : public intelfsh8_device
{
public:
	macronix_29f008tc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29f1610mc_device : public intelfsh8_device
{
public:
	macronix_29f1610mc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29l001mc_device : public intelfsh8_device
{
public:
	macronix_29l001mc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29lv160tmc_device : public intelfsh8_device
{
public:
	macronix_29lv160tmc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29lv320etti_device : public intelfsh8_device
{
public:
	macronix_29lv320etti_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

// TODO: both m29w640 can be either 8 or 16 bit interface
class st_m29w640gb_device : public intelfsh8_device
{
public:
	st_m29w640gb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class st_m29w640ft_device : public intelfsh16_device
{
public:
	st_m29w640ft_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class panasonic_mn63f805mnp_device : public intelfsh8_device
{
public:
	panasonic_mn63f805mnp_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sanyo_le26fv10n1ts_device : public intelfsh8_device
{
public:
	sanyo_le26fv10n1ts_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_28sf040_device : public intelfsh8_device
{
public:
	sst_28sf040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_39sf010_device : public intelfsh8_device
{
public:
	sst_39sf010_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_39sf020_device : public intelfsh8_device
{
public:
	sst_39sf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_39sf040_device : public intelfsh8_device
{
public:
	sst_39sf040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_39vf020_device : public intelfsh8_device
{
public:
	sst_39vf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_49lf020_device : public intelfsh8_device
{
public:
	sst_49lf020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class tms_29f040_device : public intelfsh8_device
{
public:
	tms_29f040_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class cat28f020_device : public intelfsh8_device
{
public:
	cat28f020_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

// 16-bit variants
class fujitsu_29f160te_16bit_device : public intelfsh16_device
{
public:
	fujitsu_29f160te_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29dl161te_16bit_device : public intelfsh16_device
{
public:
	fujitsu_29dl161te_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f400_device : public intelfsh16_device
{
public:
	sharp_lh28f400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f800sg_device : public intelfsh16_device
{
public:
	sharp_lh28f800sg_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_te28f160_device : public intelfsh16_device
{
public:
	intel_te28f160_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f160s3_device : public intelfsh16_device
{
public:
	sharp_lh28f160s3_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_te28f320_device : public intelfsh16_device
{
public:
	intel_te28f320_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class spansion_s29gl064s_device : public intelfsh16_device
{
public:
	spansion_s29gl064s_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_e28f400b_device : public intelfsh16_device
{
public:
	intel_e28f400b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f320bf_device : public intelfsh16_device
{
public:
	sharp_lh28f320bf_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_28f320j3d_device : public intelfsh16_device
{
public:
	intel_28f320j3d_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_28f320j5_device : public intelfsh16_device
{
public:
	intel_28f320j5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class intel_28f640j5_device : public intelfsh16_device
{
public:
	intel_28f640j5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sst_39vf400a_device : public intelfsh16_device
{
public:
	sst_39vf400a_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class atmel_49f4096_device : public intelfsh16_device
{
public:
	atmel_49f4096_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class tc58fvt800_device : public intelfsh16_device
{
public:
	tc58fvt800_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29lv800b_device : public intelfsh16_device
{
public:
	fujitsu_29lv800b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class fujitsu_29lv160b_device : public intelfsh16_device
{
public:
	fujitsu_29lv160b_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29f800b_16bit_device : public intelfsh16_device
{
public:
	amd_29f800b_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29lv160db_16bit_device : public intelfsh16_device
{
public:
	amd_29lv160db_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class amd_29lv640mb_device : public intelfsh16_device
{
public:
	amd_29lv640mb_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class sharp_lh28f016s_16bit_device : public intelfsh16_device
{
public:
	sharp_lh28f016s_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class macronix_29f1610mc_16bit_device : public intelfsh16_device
{
public:
	macronix_29f1610mc_16bit_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

class winbond_w29c020c_device : public intelfsh16_device
{
public:
	winbond_w29c020c_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};



// device type definition
DECLARE_DEVICE_TYPE(INTEL_28F016S5,          intel_28f016s5_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F016S,         sharp_lh28f016s_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F016S_16BIT,   sharp_lh28f016s_16bit_device)
DECLARE_DEVICE_TYPE(ATMEL_29C010,            atmel_29c010_device)
DECLARE_DEVICE_TYPE(ATMEL_29C020,            atmel_29c020_device)
DECLARE_DEVICE_TYPE(AMD_29F010,              amd_29f010_device)
DECLARE_DEVICE_TYPE(AMD_29F040,              amd_29f040_device)
DECLARE_DEVICE_TYPE(AMD_29F080,              amd_29f080_device)
DECLARE_DEVICE_TYPE(AMD_29F032,              amd_29f032_device)
DECLARE_DEVICE_TYPE(AMD_29F400T,             amd_29f400t_device)
DECLARE_DEVICE_TYPE(AMD_29F800T,             amd_29f800t_device)
DECLARE_DEVICE_TYPE(AMD_29F800B_16BIT,       amd_29f800b_16bit_device)
DECLARE_DEVICE_TYPE(AMD_29LV160DB_16BIT,     amd_29lv160db_16bit_device)
DECLARE_DEVICE_TYPE(AMD_29LV160DT,           amd_29lv160dt_device)
DECLARE_DEVICE_TYPE(AMD_29LV640MB,           amd_29lv640mb_device)
DECLARE_DEVICE_TYPE(AMD_29LV200T,            amd_29lv200t_device)
DECLARE_DEVICE_TYPE(FUJITSU_29F160TE,        fujitsu_29f160te_device)
DECLARE_DEVICE_TYPE(FUJITSU_29F160TE_16BIT,  fujitsu_29f160te_16bit_device)
DECLARE_DEVICE_TYPE(FUJITSU_29DL161TE_16BIT, fujitsu_29dl161te_16bit_device)
DECLARE_DEVICE_TYPE(FUJITSU_29F016A,         fujitsu_29f016a_device)
DECLARE_DEVICE_TYPE(FUJITSU_29DL164BD,       fujitsu_29dl164bd_device)
DECLARE_DEVICE_TYPE(FUJITSU_29LV002TC,       fujitsu_29lv002tc_device)
DECLARE_DEVICE_TYPE(FUJITSU_29LV800B,        fujitsu_29lv800b_device)
DECLARE_DEVICE_TYPE(FUJITSU_29LV160B,        fujitsu_29lv160b_device)
DECLARE_DEVICE_TYPE(INTEL_E28F400B,          intel_e28f400b_device)
DECLARE_DEVICE_TYPE(MACRONIX_29F008TC,       macronix_29f008tc_device)
DECLARE_DEVICE_TYPE(MACRONIX_29F1610MC,      macronix_29f1610mc_device)
DECLARE_DEVICE_TYPE(MACRONIX_29F1610MC_16BIT,macronix_29f1610mc_16bit_device)
DECLARE_DEVICE_TYPE(MACRONIX_29L001MC,       macronix_29l001mc_device)
DECLARE_DEVICE_TYPE(MACRONIX_29LV160TMC,     macronix_29lv160tmc_device)
DECLARE_DEVICE_TYPE(MACRONIX_29LV320ETTI,    macronix_29lv320etti_device)
DECLARE_DEVICE_TYPE(ST_M29W640GB,            st_m29w640gb_device)
DECLARE_DEVICE_TYPE(ST_M29W640FT,            st_m29w640ft_device)
DECLARE_DEVICE_TYPE(TMS_29F040,              tms_29f040_device)

DECLARE_DEVICE_TYPE(PANASONIC_MN63F805MNP,   panasonic_mn63f805mnp_device)
DECLARE_DEVICE_TYPE(SANYO_LE26FV10N1TS,      sanyo_le26fv10n1ts_device)
DECLARE_DEVICE_TYPE(SST_28SF040,             sst_28sf040_device)
DECLARE_DEVICE_TYPE(SST_39SF010,             sst_39sf010_device)
DECLARE_DEVICE_TYPE(SST_39SF020,             sst_39sf020_device)
DECLARE_DEVICE_TYPE(SST_39SF040,             sst_39sf040_device)
DECLARE_DEVICE_TYPE(SST_39VF020,             sst_39vf020_device)
DECLARE_DEVICE_TYPE(SST_49LF020,             sst_49lf020_device)

DECLARE_DEVICE_TYPE(AMD_AM29N643G,          amd_am29n643g_device)
DECLARE_DEVICE_TYPE(SAMSUNG_K8S2815ETA,      samsung_k8s2815eta_device)
DECLARE_DEVICE_TYPE(SAMSUNG_K8S6415ETA,      samsung_k8s6415eta_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F400,          sharp_lh28f400_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F800SG,        sharp_lh28f800sg_device)
DECLARE_DEVICE_TYPE(INTEL_E28F008SA,         intel_e28f008sa_device)
DECLARE_DEVICE_TYPE(INTEL_TE28F160,          intel_te28f160_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F160S3,        sharp_lh28f160s3_device)
DECLARE_DEVICE_TYPE(INTEL_TE28F320,          intel_te28f320_device)
DECLARE_DEVICE_TYPE(SPANSION_S29GL064S,      spansion_s29gl064s_device)
DECLARE_DEVICE_TYPE(SHARP_LH28F320BF,        sharp_lh28f320bf_device)
DECLARE_DEVICE_TYPE(INTEL_28F320J3D,         intel_28f320j3d_device)
DECLARE_DEVICE_TYPE(INTEL_28F320J5,          intel_28f320j5_device)
DECLARE_DEVICE_TYPE(INTEL_28F640J5,          intel_28f640j5_device)
DECLARE_DEVICE_TYPE(SST_39VF400A,            sst_39vf400a_device)
DECLARE_DEVICE_TYPE(ATMEL_49F4096,           atmel_49f4096_device)
DECLARE_DEVICE_TYPE(CAT28F020,               cat28f020_device)
DECLARE_DEVICE_TYPE(TC58FVT800,              tc58fvt800_device)
DECLARE_DEVICE_TYPE(WINBOND_W29C020C,        winbond_w29c020c_device)

#endif // MAME_MACHINE_INTELFSH_H
