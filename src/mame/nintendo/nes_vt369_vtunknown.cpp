// license:BSD-3-Clause
// copyright-holders:David Haywood
/***************************************************************************

  nes_vt369_vtunknown.cpp

  VT369 and unknown/higher

   - new screen modes
   - new registers for controlling banking
   - can run from SPI ROM
   - additional audio cpu (like VT1682) and multiplier on VT369 models

   (not all features are used all games, but anything that has an SPI ROM
    must at least be this tech level)

  TODO:
  this still needs significant cleanups before work is started on individual
  systems


  Bugs that exist on real hardware
  --------------------------------

  Some of the VT3xx versions of Move Fun (and reskins of it) have broken 'Lives' counter
  VT3xx versions of Mr Onion can show incorrect tiles behind keys that were picked up

  Bugs that need to be verified
  -----------------------------
  lxcmcypp (game 05, Turbo Hovercraft) has a broken raster split


  ***************************************************************************/

#include "emu.h"

#include "nes_vt369_vtunknown_soc.h"
#include "nes_vt4ffx_soc.h"
#include "vt_menu_protection.h"
#include "vt_menu_protection_lxcap.h"

#include "machine/eepromser.h"
#include "machine/i2cmem.h"

#include "multibyte.h"
#include "speaker.h"

namespace {

class vt369_base_state : public driver_device
{
public:
	vt369_base_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_io0(*this, "IO0"),
		m_io1(*this, "IO1"),
		m_exin(*this, "EXTRAIN%u", 0U),
		m_prgrom(*this, "mainrom")
	{ }

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	virtual u8 in0_r();
	virtual u8 in1_r();
	virtual void in0_w(u8 data);

	void vt369_map(address_map &map) ATTR_COLD;

	optional_ioport m_io0;
	optional_ioport m_io1;

	u8 m_latch0;
	u8 m_latch1;
	u8 m_previous_port0;

	optional_ioport_array<4> m_exin;

	/* Misc */
	u32 m_ahigh; // external banking bits

	required_region_ptr<u8> m_prgrom;

	void extbank_w(u8 data);
	void extbank_red5mam_w(u8 data);
	void extbank_h12p1000_w(u8 data);
	void extbank_500in1gf_w(u8 data);

protected:
	/* Extra IO */
	template <u8 NUM> u8 extrain_r();
	u8 default_4139_r();
	u8 default_414b_r();
};

class vt369_state : public vt369_base_state
{
public:
	vt369_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt369_base_state(mconfig, type, tag)
	{ }

	void vt_external_space_map_32mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_32mbyte_bank(address_map &map) ATTR_COLD;
	void vt_external_space_map_16mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_16mbyte_bank(address_map &map) ATTR_COLD;
	void vt_external_space_map_8mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_4mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_2mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_1mbyte(address_map &map) ATTR_COLD;
	void vt_external_space_map_512kbyte(address_map &map) ATTR_COLD;

	void init_lxcmcypp();
	void init_dgun2572();
	void init_s10fake();
	void init_f5_620();
	void init_tui240();

protected:
	u8 vt_rom_banked_r(offs_t offset);
};


class vt36x_state : public vt369_state
{
public:
	vt36x_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt369_state(mconfig, type, tag),
		m_soc(*this, "soc")
	{ }

	void vt36x(machine_config &config) ATTR_COLD;
	void vt36x_1mb(machine_config &config) ATTR_COLD;
	void vt36x_4mb(machine_config &config) ATTR_COLD;
	void vt36x_8mb(machine_config &config) ATTR_COLD;
	void vt36x_16mb(machine_config &config) ATTR_COLD;
	void vt36x_16mb_sdcard(machine_config &config) ATTR_COLD;
	void vt36x_32mb(machine_config &config) ATTR_COLD;
	void vt36x_32mb_2banks_lexi(machine_config &config) ATTR_COLD;
	void vt36x_32mb_2banks_lexi300(machine_config &config) ATTR_COLD;

	void vt36x_swap(machine_config &config) ATTR_COLD;
	void vt36x_swap_2mb(machine_config &config) ATTR_COLD;
	void vt36x_swap_4mb(machine_config &config) ATTR_COLD;
	void vt36x_swap_8mb(machine_config &config) ATTR_COLD;
	void vt36x_swap_512kb(machine_config &config) ATTR_COLD;

	void vt36x_altswap(machine_config &config) ATTR_COLD;
	void vt36x_altswap_2mb(machine_config &config) ATTR_COLD;
	void vt36x_altswap_4mb(machine_config &config) ATTR_COLD;
	void vt36x_altswap_16mb(machine_config &config) ATTR_COLD;
	void vt36x_altswap_32mb_4banks_red5mam(machine_config &config) ATTR_COLD;

	void vt369_unk(machine_config &config) ATTR_COLD;
	void vt369_unk_16mb(machine_config &config) ATTR_COLD;

protected:
	void configure_soc(vt3xx_soc_base_device *soc);

	required_device<vt3xx_soc_base_device> m_soc;
};

class vt4ffx_state : public vt369_state
{
public:
	vt4ffx_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt369_state(mconfig, type, tag),
		m_soc(*this, "soc")
	{ }

	void vt4ffx(machine_config &config) ATTR_COLD;
	void vt4ffx_16mb(machine_config &config) ATTR_COLD;
	void vt4ffx_32mb(machine_config &config) ATTR_COLD;
	void vt4ffx_h12p1000(machine_config &config) ATTR_COLD;
	void vt4ffx_500in1gf(machine_config &config) ATTR_COLD;

	void vt4ffx_vibesswap_1mb(machine_config &config) ATTR_COLD;
	void vt4ffx_vibesswap_8mb(machine_config &config) ATTR_COLD;
	void vt4ffx_vibesswap_16mb(machine_config &config) ATTR_COLD;
	void vt4ffx_gbox2020_4mb(machine_config &config) ATTR_COLD;
	void vt4ffx_gbox2020_8mb(machine_config &config) ATTR_COLD;
	void vt4ffx_gbox2020_16mb(machine_config &config) ATTR_COLD;
	void vt4ffx_s10swap_8mb(machine_config &config) ATTR_COLD;
	void vt4ffx_rsps300swap_16mb(machine_config &config) ATTR_COLD;

protected:
	void configure_soc(vt4ffx_soc_base_device *soc);

	required_device<vt4ffx_soc_base_device> m_soc;
};

class vt36x_gtct885_state : public vt36x_state
{
public:
	vt36x_gtct885_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt36x_state(mconfig, type, tag),
		m_protection(*this, "protection")
	{ }

	void vt36x_8mb_gtct885(machine_config &config) ATTR_COLD;
	void vt36x_altswap_2mb_36pcase(machine_config &config) ATTR_COLD;

private:
	u8 gtct885_prot_r();
	void gtct885_prot_w(u8 data);

	required_device<vt_menu_protection_device> m_protection;
};

class vt4ffx_goretrop_state : public vt4ffx_state
{
public:
	vt4ffx_goretrop_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt4ffx_state(mconfig, type, tag),
		m_protection(*this, "protection")
	{ }

	void vt4ffx_32mb_goretrop(machine_config &config) ATTR_COLD;
	void vt4ffx_1mb_rbbrite(machine_config &config) ATTR_COLD;

private:
	u8 goretrop_prot_r();
	void goretrop_prot_w(u8 data);

	required_device<vt_menu_protection_device> m_protection;
};

class vt36x_tetrtin_state : public vt36x_state
{
public:
	vt36x_tetrtin_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt36x_state(mconfig, type, tag),
		m_protection(*this, "protection")
	{ }

	void vt36x_1mb_tetrtin(machine_config& config) ATTR_COLD;
	void vt36x_8mb_lxcap(machine_config &config) ATTR_COLD;
	void vt36x_8mb_pixel(machine_config &config) ATTR_COLD;
	void vt36x_16mb_nesvt270(machine_config &config) ATTR_COLD;

protected:
	u8 lxcap_prot_r();
	void lxcap_prot_w(u8 data);
	u8 pixel_prot_r();
	void pixel_prot_w(u8 data);
	u8 nesvt270_prot_r();
	void nesvt270_prot_w(u8 data);

	required_device<vt_menu_protection_lxcap_device> m_protection;
};

class vt36x_otrail_state : public vt36x_tetrtin_state
{
public:
	vt36x_otrail_state(const machine_config &mconfig, device_type type, const char *tag) :
		vt36x_tetrtin_state(mconfig, type, tag),
		m_i2cmem(*this, "i2cmem"),
		m_dac(*this, "dac")
	{ }

	void vt36x_1mb_otrail(machine_config &config) ATTR_COLD;

private:
	void otrail_seeprom_w(u8 data);
	u8 otrail_seeprom_r();
	void otrail_sound_w(u8 data);

	required_device<i2cmem_device> m_i2cmem;
	required_device<dac_byte_interface> m_dac;
};


u8 vt369_state::vt_rom_banked_r(offs_t offset)
{
	return m_prgrom[m_ahigh | offset];
}

// VTxx can address 25-bit address space (32MB of ROM) so use maps with mirroring in depending on ROM size
void vt369_state::vt_external_space_map_32mbyte(address_map &map)
{
	map(0x0000000, 0x1ffffff).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_16mbyte_bank(address_map &map)
{
	map(0x0000000, 0x0ffffff).r(FUNC(vt369_state::vt_rom_banked_r));
}

void vt369_state::vt_external_space_map_32mbyte_bank(address_map &map)
{
	map(0x0000000, 0x1ffffff).r(FUNC(vt369_state::vt_rom_banked_r));
}

void vt369_state::vt_external_space_map_16mbyte(address_map &map)
{
	map(0x0000000, 0x0ffffff).mirror(0x1000000).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_8mbyte(address_map &map)
{
	map(0x0000000, 0x07fffff).mirror(0x1800000).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_4mbyte(address_map &map)
{
	map(0x0000000, 0x03fffff).mirror(0x1c00000).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_2mbyte(address_map &map)
{
	map(0x0000000, 0x01fffff).mirror(0x1e00000).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_1mbyte(address_map &map)
{
	map(0x0000000, 0x00fffff).mirror(0x1f00000).rom().region("mainrom", 0);
}

void vt369_state::vt_external_space_map_512kbyte(address_map &map)
{
	map(0x0000000, 0x007ffff).mirror(0x1f80000).rom().region("mainrom", 0);
}

template <u8 NUM> u8 vt369_base_state::extrain_r()
{
	if (m_exin[NUM])
		return m_exin[NUM]->read();
	else
	{
		logerror("%s: extrain_r (port %d) (not hooked up)\n", NUM, machine().describe_context());
	}
	return 0x00;
}

u8 vt369_base_state::default_4139_r()
{
	logerror("%s: default_4139_r (not hooked up)\n", machine().describe_context());
	return 0x00;
}

u8 vt369_base_state::default_414b_r()
{
	// pixel246 and mog_m320 at least require something to be here
	logerror("%s: default_414b_r (not hooked up)\n", machine().describe_context());
	return 0x00;
}

/* Standard I/O handlers (NES Controller clone) */

u8 vt369_base_state::in0_r()
{
	//logerror("%s: in0_r\n", machine().describe_context());
	u8 ret = 0x40;
	ret |= m_latch0 & 1;
	m_latch0 >>= 1;
	return ret;
}

u8 vt369_base_state::in1_r()
{
	//logerror("%s: in1_r\n", machine().describe_context());
	u8 ret = 0x40;
	ret |= m_latch1 & 1;
	m_latch1 >>= 1;
	return ret;
}

void vt369_base_state::in0_w(u8 data)
{
	//logerror("%s: in0_w %02x\n", machine().describe_context(), data);
	if ((data & 0x01) != (m_previous_port0 & 0x01))
	{
		if (data & 0x01)
		{
			m_latch0 = m_io0->read();
			m_latch1 = m_io1->read();
		}
	}

	m_previous_port0 = data;
}


void vt369_base_state::machine_start()
{
	m_latch0 = 0;
	m_latch1 = 0;
	m_previous_port0 = 0;

	save_item(NAME(m_latch0));
	save_item(NAME(m_latch1));
	save_item(NAME(m_previous_port0));

	save_item(NAME(m_ahigh));
}

void vt369_base_state::machine_reset()
{
	m_ahigh = 0;
}

void vt36x_state::configure_soc(vt3xx_soc_base_device *soc)
{
	soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_32mbyte);
	soc->read_0_callback().set(FUNC(vt36x_state::in0_r));
	soc->read_1_callback().set(FUNC(vt36x_state::in1_r));
	soc->write_0_callback().set(FUNC(vt36x_state::in0_w));

	soc->extra_read_0_callback().set(FUNC(vt36x_state::extrain_r<0>));
	soc->extra_read_1_callback().set(FUNC(vt36x_state::extrain_r<1>));
	soc->extra_read_2_callback().set(FUNC(vt36x_state::extrain_r<2>));
	soc->extra_read_3_callback().set(FUNC(vt36x_state::extrain_r<3>));

	soc->io_414b_read_callback().set(FUNC(vt36x_state::default_414b_r));
}

void vt4ffx_state::configure_soc(vt4ffx_soc_base_device *soc)
{
	soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_32mbyte);
	soc->read_0_callback().set(FUNC(vt4ffx_state::in0_r));
	soc->read_1_callback().set(FUNC(vt4ffx_state::in1_r));
	soc->write_0_callback().set(FUNC(vt4ffx_state::in0_w));

	soc->extra_read_0_callback().set(FUNC(vt4ffx_state::extrain_r<0>));
	soc->extra_read_1_callback().set(FUNC(vt4ffx_state::extrain_r<1>));
	soc->extra_read_2_callback().set(FUNC(vt4ffx_state::extrain_r<2>));
	soc->extra_read_3_callback().set(FUNC(vt4ffx_state::extrain_r<3>));

	soc->io_4139_read_callback().set(FUNC(vt4ffx_state::default_4139_r));
}




void vt36x_state::vt369_unk(machine_config &config)
{
	VT3XX_SOC_UNK_DG(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	m_soc->force_bad_dma();
}

void vt36x_state::vt369_unk_16mb(machine_config &config)
{
	vt369_unk(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_16mbyte);
}

// New mystery handheld architecture, VTxx derived
void vt36x_state::vt36x(machine_config &config)
{
	VT369_SOC_INTROM_NOSWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);

	m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
}

void vt4ffx_state::vt4ffx(machine_config &config)
{
	VT4FFX_SOC_NOSWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);

	m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
}

void vt36x_state::vt36x_swap(machine_config &config)
{
	VT369_SOC_INTROM_SWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
}

void vt36x_state::vt36x_swap_512kb(machine_config &config)
{
	vt36x_swap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_512kbyte);
}

void vt36x_state::vt36x_swap_2mb(machine_config &config)
{
	vt36x_swap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_2mbyte);
}

void vt36x_state::vt36x_swap_4mb(machine_config &config)
{
	vt36x_swap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_4mbyte);
}

void vt36x_state::vt36x_swap_8mb(machine_config &config)
{
	vt36x_swap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_8mbyte);
}

void vt36x_state::vt36x_altswap(machine_config &config)
{
	VT369_SOC_INTROM_ALTSWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
}

void vt36x_state::vt36x_altswap_2mb(machine_config &config)
{
	vt36x_altswap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_2mbyte);
}

void vt36x_state::vt36x_altswap_4mb(machine_config &config)
{
	vt36x_altswap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_4mbyte);
}

void vt36x_state::vt36x_altswap_16mb(machine_config &config)
{
	vt36x_altswap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_16mbyte);
}

void vt369_base_state::extbank_w(u8 data)
{
	m_ahigh = (data & 0x01) ? (1 << 25) : 0x0;
}

void vt369_base_state::extbank_red5mam_w(u8 data)
{
	m_ahigh = ((data & 0x03) << 25);
}

void vt369_base_state::extbank_h12p1000_w(u8 data)
{
	m_ahigh = ((data & 0x02) << 23);
}

void vt369_base_state::extbank_500in1gf_w(u8 data)
{
	m_ahigh = ((data & 0x08) << 21);
}




// has an unknown protection device supplying ~0x100 bytes of code (currently in "extra" region)

void vt36x_gtct885_state::gtct885_prot_w(u8 data)
{
	// direction is set to 0x38 before writing here
	// so 0x20, 0x10, and 0x08 are outputs
	// some kind of serial device

	m_protection->write_data(BIT(data, 5));
	m_protection->write_enable(BIT(data, 4));
	m_protection->write_clock(BIT(data, 3));
}

u8 vt36x_gtct885_state::gtct885_prot_r()
{
	// direction is set to 0x18 before reading here
	// 0x20 is input (gets shifted into carry, then rotated into RAM)
	return m_protection->read() ? 0x20 : 0x00;
}

void vt4ffx_goretrop_state::goretrop_prot_w(u8 data)
{
	// direction is set to 0x0e before writing here
	m_protection->write_data(BIT(data, 3));
	m_protection->write_enable(BIT(data, 2));
	m_protection->write_clock(BIT(~data, 1));
}

u8 vt4ffx_goretrop_state::goretrop_prot_r()
{
	// direction set to 0x06 before reading
	return (m_protection->read() ? 0x08 : 0x00);
}



void vt36x_tetrtin_state::lxcap_prot_w(u8 data)
{
	/*
	direction is set to 0x03 before writing

	uses the following RAM addresses while accessing device
	(lxcap / pactin / tetrtin)

	dad / e40 / e42 (80 - command)
	daf / e42 / e44 (xx - param)
	db1 / e44 / e46 (direction register?)
	db3 / e46 / e48 (data bits)

	*/

	m_protection->write_data(BIT(data, 1));
	m_protection->write_clock(BIT(data, 0));
}

u8 vt36x_tetrtin_state::lxcap_prot_r()
{
	// direction set to 0x01 before reading (making 0x02 the input)
	return (m_protection->read() ? 0x02 : 0x00);
}



void vt36x_tetrtin_state::pixel_prot_w(u8 data)
{
	m_protection->write_data(BIT(data, 4));
	m_protection->write_clock(BIT(data, 5));
}

u8 vt36x_tetrtin_state::pixel_prot_r()
{
	return (m_protection->read() ? 0x10 : 0x00);
}

u8 vt36x_tetrtin_state::nesvt270_prot_r()
{
	return 0x00;// (m_protection->read() ? 0x40 : 0x00);
}

void vt36x_tetrtin_state::nesvt270_prot_w(u8 data)
{
	//m_protection->write_data((data & 0x40) ? true : false);
	//m_protection->write_clock((data & 0x80) ? true : false);
}

void vt36x_otrail_state::otrail_seeprom_w(u8 data)
{
	m_i2cmem->write_scl(BIT(data, 2));
	m_i2cmem->write_sda(BIT(data, 3));
}

void vt36x_otrail_state::otrail_sound_w(u8 data)
{
	// is this really a DAC?
	//
	// it might be an another chip playing samples from an internal ROM
	// as there are longer sound clips and only short bursts of writes that
	// look more like commands
	m_dac->write(data & 0x07);
}

u8 vt36x_otrail_state::otrail_seeprom_r()
{
	return (m_i2cmem->read_sda() ? 0xff : 0xf7);
}



void vt36x_state::vt36x_altswap_32mb_4banks_red5mam(machine_config &config)
{
	vt36x_altswap(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_32mbyte_bank);
	m_soc->set_41e6_write_cb().set(FUNC(vt36x_state::extbank_red5mam_w));
}

void vt4ffx_state::vt4ffx_vibesswap_16mb(machine_config &config)
{
	VT4FFX_SOC_VIBESSWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	//m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte);
}

void vt4ffx_state::vt4ffx_vibesswap_8mb(machine_config &config)
{
	vt4ffx_vibesswap_16mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_8mbyte);
}

void vt4ffx_state::vt4ffx_vibesswap_1mb(machine_config &config)
{
	vt4ffx_vibesswap_16mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_1mbyte);
}

void vt4ffx_state::vt4ffx_gbox2020_8mb(machine_config &config)
{
	VT4FFX_SOC_GBOX2020(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	//m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_8mbyte);
}

void vt4ffx_state::vt4ffx_gbox2020_16mb(machine_config &config)
{
	vt4ffx_gbox2020_8mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte);
}

void vt4ffx_state::vt4ffx_gbox2020_4mb(machine_config &config)
{
	vt4ffx_gbox2020_8mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_4mbyte);
}

void vt4ffx_state::vt4ffx_s10swap_8mb(machine_config &config)
{
	VT4FFX_SOC_S10SWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_8mbyte);
}

void vt4ffx_state::vt4ffx_rsps300swap_16mb(machine_config &config)
{
	VT4FFX_SOC_RSPS300SWAP(config, m_soc, NTSC_APU_CLOCK);
	configure_soc(m_soc);
	//m_soc->set_default_palette_mode(PAL_MODE_NEW_RGB);
	m_soc->force_bad_dma();
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte);
}



void vt36x_state::vt36x_1mb(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_1mbyte);
}

void vt36x_state::vt36x_4mb(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_4mbyte);
}

void vt36x_state::vt36x_8mb(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_8mbyte);
}

void vt36x_state::vt36x_16mb(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_16mbyte);
}

void vt4ffx_state::vt4ffx_16mb(machine_config &config)
{
	vt4ffx(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte);
}

void vt36x_state::vt36x_16mb_sdcard(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_16mbyte);
}

void vt36x_state::vt36x_32mb(machine_config &config)
{
	vt36x(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_32mbyte);
}

void vt4ffx_state::vt4ffx_32mb(machine_config &config)
{
	vt4ffx(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_32mbyte);
}

void vt36x_state::vt36x_32mb_2banks_lexi(machine_config &config)
{
	vt36x_32mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_32mbyte_bank);
	m_soc->io_4152_write_callback().set(FUNC(vt36x_state::extbank_w));
}

void vt36x_state::vt36x_32mb_2banks_lexi300(machine_config &config)
{
	vt36x_32mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt36x_state::vt_external_space_map_32mbyte_bank);
	m_soc->set_411e_write_cb().set(FUNC(vt36x_state::extbank_w)); // could be on 411d
}

void vt36x_gtct885_state::vt36x_8mb_gtct885(machine_config &config)
{
	vt36x_8mb(config);
	m_soc->io_4153_read_callback().set(FUNC(vt36x_gtct885_state::gtct885_prot_r));
	m_soc->io_4152_write_callback().set(FUNC(vt36x_gtct885_state::gtct885_prot_w));

	VT_MENU_PROTECTION(config, m_protection);
}

void vt36x_gtct885_state::vt36x_altswap_2mb_36pcase(machine_config &config)
{
	vt36x_altswap_2mb(config);

	m_soc->io_4153_read_callback().set(FUNC(vt36x_gtct885_state::gtct885_prot_r));
	m_soc->io_4152_write_callback().set(FUNC(vt36x_gtct885_state::gtct885_prot_w));

	m_soc->enable_36pcase_gpio();
	VT_MENU_PROTECTION(config, m_protection);
	m_protection->set_read_start_byte(1);
	m_protection->enable_36pcase_late_protocol();
}

void vt4ffx_goretrop_state::vt4ffx_32mb_goretrop(machine_config &config)
{
	vt4ffx_32mb(config);
	m_soc->io_4139_read_callback().set(FUNC(vt4ffx_goretrop_state::goretrop_prot_r));
	m_soc->io_4139_write_callback().set(FUNC(vt4ffx_goretrop_state::goretrop_prot_w));

	VT_MENU_PROTECTION(config, m_protection);
}

void vt4ffx_goretrop_state::vt4ffx_1mb_rbbrite(machine_config &config)
{
	vt4ffx_32mb_goretrop(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_goretrop_state::vt_external_space_map_1mbyte);
}

void vt4ffx_state::vt4ffx_h12p1000(machine_config &config)
{
	vt4ffx_16mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte_bank);
	m_soc->io_4139_write_callback().set(FUNC(vt4ffx_state::extbank_h12p1000_w));
}

void vt4ffx_state::vt4ffx_500in1gf(machine_config &config)
{
	vt4ffx_gbox2020_16mb(config);
	m_soc->set_addrmap(AS_PROGRAM, &vt4ffx_state::vt_external_space_map_16mbyte_bank);
	m_soc->io_4139_write_callback().set(FUNC(vt4ffx_state::extbank_500in1gf_w));
}

// there are also accesses to 4158 and 4151 which may be related to the I/O ports
void vt36x_tetrtin_state::vt36x_1mb_tetrtin(machine_config &config)
{
	vt36x_1mb(config);
	VT_MENU_PROTECTION_LXCAP(config, m_protection);

	m_soc->io_4153_read_callback().set(FUNC(vt36x_tetrtin_state::lxcap_prot_r));
	m_soc->io_4152_write_callback().set(FUNC(vt36x_tetrtin_state::lxcap_prot_w));
}

void vt36x_tetrtin_state::vt36x_8mb_lxcap(machine_config &config)
{
	vt36x_8mb(config);
	VT_MENU_PROTECTION_LXCAP(config, m_protection);

	m_soc->io_4153_read_callback().set(FUNC(vt36x_tetrtin_state::lxcap_prot_r));
	m_soc->io_4152_write_callback().set(FUNC(vt36x_tetrtin_state::lxcap_prot_w));
}

void vt36x_tetrtin_state::vt36x_8mb_pixel(machine_config &config)
{
	vt36x_8mb(config);
	VT_MENU_PROTECTION_LXCAP(config, m_protection);

	m_soc->io_414b_read_callback().set(FUNC(vt36x_tetrtin_state::pixel_prot_r));
	m_soc->io_414a_write_callback().set(FUNC(vt36x_tetrtin_state::pixel_prot_w));
}

void vt36x_tetrtin_state::vt36x_16mb_nesvt270(machine_config &config)
{
	vt36x_16mb(config);
	VT_MENU_PROTECTION_LXCAP(config, m_protection); // might not be this device

	m_soc->io_414b_read_callback().set(FUNC(vt36x_tetrtin_state::nesvt270_prot_r));
	m_soc->io_414b_write_callback().set(FUNC(vt36x_tetrtin_state::nesvt270_prot_w));
}


void vt36x_otrail_state::vt36x_1mb_otrail(machine_config &config)
{
	vt36x_1mb(config);
	VT_MENU_PROTECTION_LXCAP(config, m_protection);

	I2C_24C04(config, "i2cmem");

	SPEAKER(config, "internal").front_center();

	DAC_3BIT_R2R(config, m_dac, 0).add_route(ALL_OUTPUTS, "internal", 0.15); // unknown sound device (maybe a DAC)

	m_soc->io_414b_read_callback().set(FUNC(vt36x_otrail_state::pixel_prot_r));
	m_soc->io_414a_write_callback().set(FUNC(vt36x_otrail_state::pixel_prot_w));

	m_soc->io_4153_read_callback().set(FUNC(vt36x_otrail_state::otrail_seeprom_r));
	m_soc->io_4152_write_callback().set(FUNC(vt36x_otrail_state::otrail_seeprom_w));
	m_soc->io_4153_write_callback().set(FUNC(vt36x_otrail_state::otrail_sound_w));
}



static INPUT_PORTS_START( vt369 )
	PORT_START("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1) PORT_NAME("A")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("B")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START ) PORT_PLAYER(1)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1) PORT_8WAY

	PORT_START("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(2) PORT_NAME("A")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(2) PORT_NAME("B")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(2)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START ) PORT_PLAYER(2)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(2) PORT_8WAY
INPUT_PORTS_END

static INPUT_PORTS_START( vt369_rot )
	PORT_START("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1) PORT_NAME("A")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("B")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START ) PORT_PLAYER(1)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1) PORT_8WAY

	PORT_START("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(2) PORT_NAME("A")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(2) PORT_NAME("B")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_SELECT ) PORT_PLAYER(2)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START ) PORT_PLAYER(2)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(2) PORT_8WAY
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(2) PORT_8WAY
INPUT_PORTS_END

// internal ROMs - these seem to be generic, but that isn't yet verified, if they are move them to device
//
// maps at 0x1000-0x1fff on main CPU, and can boot using vectors in 1ffx area
// can also be mapped at 0x4000-0x4fff on the sound CPU, typically when this is
// done the main CPU fetch the vectors from 0x4000 and writes them to the RAM
// shared with the sound CPU vector area before enabling the sound CPU

#define VT3XX_INTERNAL_NO_SWAP \
	ROM_REGION( 0x1000, "soc:internal", 0 ) \
	ROM_LOAD( "internal.bin", 0x0000, 0x1000, CRC(da5850f0) SHA1(39d674d965818922aad5993e9499170d3ebc43bf) )

#define VT3XX_INTERNAL_OPCODE_SWAP \
	ROM_REGION( 0x1000, "soc:internal", 0 ) \
	ROM_LOAD( "internal.bin", 0x0000, 0x1000, CRC(57c9cea9) SHA1(4f338e5ef87a66601014ad726cfefefbc20dc4be) )

// below use Flash ROMs

ROM_START( dgun2593 )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "dreamgear300.bin", 0x00000, 0x8000000, CRC(4fe0ed02) SHA1(a55590557bacca65ed9a17c5bcf0a4e5cb223126) )
ROM_END

ROM_START( 240in1ar )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "mw-106-2g.u3", 0x00000, 0x8000000, CRC(c46d2ca9) SHA1(0fff7d3461ff620c5b5e43f54f9e7badd089b951) )
ROM_END

ROM_START( urban240 )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "urban240.u3", 0x00000, 0x8000000, CRC(73d03f0d) SHA1(a1615dba39e9114ace7a8ad68f46195da655bf35) )
ROM_END

ROM_START( jl2950 )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "jl2950.u3", 0x00000, 0x8000000, CRC(91aed900) SHA1(a2dfce489a66120237e68908319841440e5e7b60) )
ROM_END


ROM_START( rtvgc300 )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "jg7800.bin", 0x00000, 0x8000000, CRC(44f50d4c) SHA1(39ad63220ddd72c5a77f125614efa77501efe59f) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( rtvgc300fz )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "jg7800fz.bin", 0x00000, 0x4000000, CRC(c9d319d2) SHA1(9d0d1435b802f63ce11b94ce54d11f4065b324cc) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( rtvgc300cr )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "jg7800dc-1.u6", 0x00000, 0x4000000, CRC(a21af365) SHA1(8af1370ccfd79c34de39d14c53438246519b16ba) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( rtvgc300pj )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "jg7800pjm-1.u6", 0x00000, 0x4000000, CRC(ea472bf0) SHA1(2864d96da0ecf123f1b143aa53c7faab5ed121d2) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( dgun2561 ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "dgun2561.bin", 0x00000, 0x4000000, CRC(a6e627b4) SHA1(2667d2feb02de349387f9dcfa5418e7ed3afeef6) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxccatv ) // all games selectable
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "120n1.bin", 0x00000, 0x2000000, CRC(6b9cf537) SHA1(44276c3ef928c76a3ecf404d2e531cd3ce5561af) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( jl2350 ) // all games selectable
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "jl2350.u6", 0x00000, 0x2000000, CRC(5bddb2ea) SHA1(41ab4881e1907ea25b8cd153de4aa02d8310b9c1) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcy ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "lxcmcy.bin", 0x00000, 0x4000000, CRC(3f3af72c) SHA1(76127054291568fcce1431d21af71f775cfb05a6) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( jl2377 ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl2377.u2", 0x00000, 0x4000000, CRC(cb3643c8) SHA1(c0d6211eddf28d1541e791d0bd3e5aef9f1d4d46) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcysw ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "starwars_jl2365swr-1.u2", 0x00000, 0x4000000, CRC(a34669db) SHA1(fc5c432492473cd0896ef95a67832d422294925a) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyfz ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// sub-board was marked for 2GB capacity (A0-A26 address lines), but only address lines A0-A24 are connected to the chip
	ROM_LOAD( "frozen_jl2365.u1", 0x00000, 0x4000000, CRC(41c64019) SHA1(17ec755d5f4afc39c2863b75367e6368c039f347) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyfza ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl2365fz-6.u2", 0x00000, 0x4000000, CRC(8d365623) SHA1(1484295264601113c2edd31a7b673266f10157d7) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyfzb ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl2367fz.u2", 0x00000, 0x4000000, CRC(c6fee0f2) SHA1(55ece7cebeda87eb0a7461073192e25944ffacc8) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcydp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// sub-board was marked for 2GB capacity (A0-A26 address lines), but only address lines A0-A24 are connected to the chip
	ROM_LOAD( "cyberarcade-disneyprincess.bin", 0x00000, 0x4000000, CRC(05946f81) SHA1(33eea2b70f5427e7613c836b8a08148731fac231) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyco ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl2360dc-1.u1", 0x00000, 0x4000000, CRC(710fcafc) SHA1(bfd7dba546b62f1ea337d6f7f8f32ffccffa0a0d) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END


ROM_START( lxcmcysp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// sub-board was marked for 2GB capacity (A0-A26 address lines), but only address lines A0-A24 are connected to the chip
	ROM_LOAD( "lexibookspiderman.bin", 0x00000, 0x4000000, CRC(ef6e8847) SHA1(0012df193c52fd48595d85886fd431619c5d5e3e) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyspa ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl2350sp.u2", 0x00000, 0x4000000, CRC(54c66fe0) SHA1(44d71881c0edb2c913f144fe0da8026958c6cfbb) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcycr ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "lexibook cars.bin", 0x00000, 0x4000000, CRC(198fe11b) SHA1(5e35caa3fc319ec69812c187a3ec89f01749f749) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcypj ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "pjmasks_cob66-1g-new02.u4", 0x00000, 0x4000000, CRC(d4380394) SHA1(d2b467db12ef541ab5e102ac095a84a64e66d4fe) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyba ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "barbie.bin", 0x00000, 0x4000000, CRC(e38af9d0) SHA1(a978a4da61f007c152c70233e9628dbebb427743) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcybao ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "barbie.bin", 0x00000, 0x4000000, CRC(e8ea0ade) SHA1(781f70e4dad9bc4a1178e6831292edbe00463a7c) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcybt ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "batman.bin", 0x00000, 0x4000000, CRC(9f8f15ce) SHA1(396122ce68008e9c8f35b98f5246e8dc7725df17) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyls ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "lexibook_stitch.bin", 0x00000, 0x4000000, CRC(f15f6a2d) SHA1(b92dbf0ce12aea0b58c7a873a3c72afcae11cde5) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyfd ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "dory.u2", 0x00000, 0x4000000, CRC(315bf615) SHA1(3b8b9c6428084ae82a38b7bcfe029180501f1488) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcydpn ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "dp150.bin", 0x00000, 0x4000000, CRC(dce19f81) SHA1(e74190d5eea4c31ec0cdcc374b988db2dc1d37c6) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyspn ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "lexi_sp_cca_150.u2", 0x00000, 0x4000000, CRC(f57ee9cf) SHA1(4c9a322439f0c255845167e5a2e3762e56665c4e) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcypp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "pawpatrol_compact.bin", 0x00000, 0x4000000, CRC(bf536762) SHA1(80dde8426a636bae33a82d779e564fa743eb3776) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcmcyppa ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "2365pa-5.u2", 0x00000, 0x4000000, CRC(181e2dc6) SHA1(5fc4e1fafa7c94f971fd2e5f4e36629002ee246f) )

	VT3XX_INTERNAL_NO_SWAP
ROM_END

ROM_START( lxcmcypp75 ) // all games selectable
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "jl2365pa-a.u1", 0x00000, 0x2000000, CRC(c6f17abd) SHA1(336ea385dec851a648d50b6f854920f95f86b21f) )

	VT3XX_INTERNAL_NO_SWAP
ROM_END

ROM_START( lxcypkdp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "ddp.u2", 0x00000, 0x4000000, CRC(ac5ce022) SHA1(450d11886385aeadc81e62090acd1d8ef8fedcd8) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcypksp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "pocketspiderman.u2", 0x00000, 0x4000000, CRC(3e1af689) SHA1(e2ca78c35cd6d827928cf284ea3dcf8b397d347c) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcypkpp ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl1895pa.u2", 0x00000, 0x4000000,  CRC(8f30441e) SHA1(20ada0c50077f174c8248a4123edb2566fe9a5a6) )
	ROM_IGNORE(0x4000000) // used a bigger ROM than needed, 2nd half is blank

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxcypkfz ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jl1895fz.u2", 0x00000, 0x4000000, CRC(6346a6cb) SHA1(a8172119fa49c90813f9a2b4341abbb4bd86f8ab) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END


ROM_START( lxcmc250 ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// sub-board was marked for 2GB capacity (A0-A26 address lines), but only address lines A0-A24 are connected to the chip
	ROM_LOAD( "250in1_cca250in1.u1", 0x00000, 0x4000000, CRC(54335d7c) SHA1(ecddc74b751806a61551d495dc733a642515f719) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxccminn ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// has also been seen with double sized ROM, but 2nd half only contained garbage and upper pin wasn't connected
	ROM_LOAD( "minnie_lexibook.bin", 0x00000, 0x4000000, CRC(1434460c) SHA1(9a0951f630d5412172e0a912d043897e4b8e9007) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( lxccplan ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	// has also been seen with double sized ROM, but 2nd half only contained garbage and upper pin wasn't connected
	ROM_LOAD( "planes_lexibook.bin", 0x00000, 0x4000000, CRC(f9ba6cfc) SHA1(e0f83f286653fb410638c01b928b391c5868d14f) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( jungle140 ) // all games selectable
	ROM_REGION( 0x4000000, "mainrom", 0 )
	ROM_LOAD( "jungle140.u2", 0x00000, 0x4000000, CRC(c1390acc) SHA1(942ae832fee770bcef57aa16de76943c8b57fad0) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( red5mam )
	ROM_REGION( 0x8000000, "mainrom", 0 )
	ROM_LOAD( "mam.u3", 0x00000, 0x8000000, CRC(0c0a0ecd) SHA1(2dfd8437de17fc9975698f1933dd81fbac78466d) )
ROM_END

ROM_START( nubsupmf )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "w25q32fv.bin", 0x00000, 0x400000,  CRC(5ca234b2) SHA1(3eba3e690f68116fd3e5e914f8bd16b1dc2c0bc4) )
ROM_END

ROM_START( 36pcase )
	ROM_REGION( 0x200000, "mainrom", 0 )
	ROM_LOAD( "25q16.ic3", 0x00000, 0x200000, CRC(a8edb73e) SHA1(1028656530e411607ffa3b63788b42e41bf971d7) )

	VT3XX_INTERNAL_NO_SWAP // verified for this set

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (put at 0xe01 in RAM) (checks for something before this)
	ROM_LOAD( "serial-rom.bin", 0x00000, 0x100, CRC(877fb90b) SHA1(f8aa2512460244b03fb2f3c013f063c836adf1bd) )
ROM_END


ROM_START( dvnimbus )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "2012-7-4-v1.bin", 0x00000, 0x1000000, CRC(a91d7aa6) SHA1(9421b70b281bb630752bc352c3715258044c0bbe) )
ROM_END

ROM_START( zonefusn ) // all games selectable
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "fusion.bin", 0x00000, 0x1000000, CRC(240bf970) SHA1(1b82d95a252c08e52fb8da6320276574a30b60db) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( sealvt ) // all games selectable
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "l157-44 v02.u1", 0x00000, 0x1000000, CRC(0fabced0) SHA1(3f8cd85b12b125b01c831c9f2f2937e29c1b6205) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( gcs2mgp ) // all games selectable
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "gcs2_v4.u3", 0x00000, 0x1000000, CRC(3b5be765) SHA1(c54f1a732d638b0ee582ca822715c9d3a3af5ef3) )
ROM_END

// VT369 using SPI ROMs

ROM_START( lpgm240 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q64jv.u1", 0x00000, 0x800000, CRC(b973e65b) SHA1(36ff137068ea56b4679c2db386ac0067de0a9eaf) )

	VT3XX_INTERNAL_OPCODE_SWAP
ROM_END

ROM_START( tup240 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "mini_arcade240.bin", 0x00000, 0x800000, CRC(d4b4bf6c) SHA1(9cf4557e27bc8659079c62abdd22a311e1843047) )

	VT3XX_INTERNAL_OPCODE_SWAP
ROM_END

ROM_START( orb240 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q64jv.u1", 0x00000, 0x800000, CRC(bcd5ebda) SHA1(2f46ae1ac1426df30fdb99724ea3a9d94c26db42) )
ROM_END

ROM_START( tui240 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "s29gl064n90tfi04.u2", 0x00000, 0x800000, CRC(f590949e) SHA1(3f2722aa0e4e041f052cebc693561dddd0c06604) )
ROM_END

ROM_START( sy889 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "sy889_w25q64.bin", 0x00000, 0x800000, CRC(fcdaa6fc) SHA1(0493747facf2172b8af22010851668bb18cbb3e4) )
ROM_END

ROM_START( sy888b )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "sy888b_f25q32.bin", 0x00000, 0x400000, CRC(a8298c33) SHA1(7112dd13d5fb5f9f9d496816758defd22773ec6e) )
ROM_END

ROM_START( mc_cb280 )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "w25q32.u5", 0x00000, 0x400000, CRC(c9541bdf) SHA1(f0ce46f18658ca5dbed881e5a80460e59820bbd0) )
ROM_END

ROM_START( rs8_260 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "mx29gl128eh.u2", 0x00000, 0x1000000, CRC(9e35aab7) SHA1(c3a62880f3e935b6d0b0919d7822929d03839fe6) )
ROM_END

ROM_START( unkra200 ) // "Winbond 25Q64FVSIG 1324" SPI ROM
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "retro_machine_rom", 0x00000, 0x800000, CRC(0e824aa7) SHA1(957e98868559ecc22b3fa42c76692417b76bf132) )
ROM_END

ROM_START( dgun2577 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "blackarcade_dump_dreambook-my_arcade.bin", 0x00000, 0x800000, CRC(9b95b912) SHA1(573c938a0f1acca8f3b75900fd0185bfe28d4fa5) )
ROM_END

ROM_START( lxcyber )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "lexibook_dump_correct.bin", 0x00000, 0x800000, CRC(74b71846) SHA1(e7dcfa7c53cc7d30678763c6e60f7a3250768849) )
ROM_END

ROM_START( gtct885 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "ct-885 g25q64c.bin", 0x00000, 0x800000, CRC(a5b2b568) SHA1(79de79364fa731e421627ec68e3bfa9d311aa7fc) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (might not be an eeprom) (copied to 0xe01 - 0xeff)
	ROM_LOAD( "mystery chip.bin", 0x00000, 0x100, CRC(8173c1c2) SHA1(7521a4676166a81a79209638491026b2d8e32895) )
ROM_END

ROM_START( rd5_240 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "red5.bin", 0x00000, 0x800000, CRC(0e564e73) SHA1(c29a927c830ab3876e9b63e2d41bef962c05518f) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection
	ROM_LOAD( "mystery chip.bin", 0x00000, 0x100, NO_DUMP )
	ROM_FILL( 0x000, 0x100, 0x60) // RTS opcodes work
ROM_END

ROM_START( rd5_240a )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "25q64.u3", 0x00000, 0x800000, CRC(8b97195d) SHA1(3a0738ca0cd55c000f78b65c64d08e7e6ae79b20) )
ROM_END

ROM_START( hema200 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "25q64.u3", 0x00000, 0x800000, CRC(acc9a9f8) SHA1(eca83bef789e8b9e13075588eb68fe7a94d9d527) )
ROM_END

ROM_START( myarccn )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "my_arcade_caveman_ninja.bin", 0x00000, 0x100000, CRC(dcc5590c) SHA1(a734cb9c81e58346ff5fa934347d7cb24a32cb39) )

	VT3XX_INTERNAL_NO_SWAP // verified for this set
ROM_END

ROM_START( hkb502 )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "red console.bin", 0x00000, 0x400000, CRC(e4766383) SHA1(64b0c20592f38928b3a639fa42b468ff09664808) )

	VT3XX_INTERNAL_NO_SWAP // verified for this set
ROM_END

ROM_START( hkb502a )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "hkb-502.bin", 0x00000, 0x400000, CRC(970f54d2) SHA1(b45df00d85a2e29fe9418563927584a048db94b3) )

	VT3XX_INTERNAL_NO_SWAP // verified for this set
ROM_END

ROM_START( lxcap )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "lexibook_cyber_arcade_pocket.bin", 0x00000, 0x800000, CRC(245d0cd3) SHA1(d91cca2d0f99a6ca202fa9ba6d03587ea8af0cd9) )

	VT3XX_INTERNAL_NO_SWAP // verified for this set

	//ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection
	// This table is just (0x100 - offset) & 0xff with a nibble swap applied at the end
	//
	// The chip here (which is accessed in a different way to gtct885 etc.) might not
	// be fetching data from a table, but doing a calculation
	//
	// we just do the calculation instead
	//ROM_LOAD( "mystery chip.bin", 0x00000, 0x100, CRC(491d206b) SHA1(a5411a7afe3b4df93b1b22e5533f5010bd3aaa93) )
ROM_END

ROM_START( denv150 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "denver150in1.bin", 0x00000, 0x800000, CRC(6b3819d7) SHA1(b0039945ce44a52ea224ab736d5f3c6980409b5d) )
	ROM_IGNORE(0x800000) // 2nd half is unused
ROM_END

ROM_START( egame150 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "rom.bin", 0x00000, 0x800000, CRC(a19644ea) SHA1(01c004d126edf792f71c1e9ed98b3c96d9278a69) )
ROM_END

ROM_START( mog_m320 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q64fv.bin", 0x00000, 0x800000, CRC(3c5e1b36) SHA1(4bcbf35ebf2b1714ccde5de758a89a6a39528f89) )
ROM_END

ROM_START( pixel246 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "g25q64.u2", 0x00000, 0x800000, CRC(0020f766) SHA1(a460387bcdc6b545619dfc63fa4acc8b3b53a546) )
ROM_END

ROM_START( otrail )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "g25q80cw.bin", 0x00000, 0x100000, CRC(b20a03ba) SHA1(c4ca8e590b07baaebed747537bc8f92e44bdd219) ) // dumped as QD25Q80C

	//VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing

	//ROM_REGION( 0x200, "seeprom", 0 )
	//ROM_LOAD( "t24c04a.bin", 0x000, 0x200, CRC(ce1fad6f) SHA1(82878996765739edba42042b6336460d5c8f8096) )
ROM_END

ROM_START( pactin )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "25q80a.u3", 0x00000, 0x100000, CRC(92935759) SHA1(2333e7dcab51fa34c8d875374371854121fff27a) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( pacarchh )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "p25q16sh.u1", 0x000000, 0x200000, CRC(0a7ee559) SHA1(53590f69480365cb1964043283316c364db7a634) )
ROM_END

ROM_START( tetrtin )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "25q80.u3", 0x00000, 0x100000, CRC(017a99b9) SHA1(e7f891762bbc3b80ae0f177654d8d066b7524bcd) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END


// GC31-369-20210702-V2 on PCB
ROM_START( unk128vt )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "w25q32.bin", 0x00000, 0x400000, CRC(35ccadf6) SHA1(80b25e374a097d1b9380b7e64013d7ac0d5aa2ca) )
ROM_END

ROM_START( 168pcase )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "25q32.u7", 0x000000, 0x400000, CRC(98e8e97a) SHA1(fd516ef2819a597130f5f7ace9a7838cb99ab08a) )
ROM_END

ROM_START( gbox2020 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "fgb2020.bin", 0x00000, 0x1000000, CRC(a685d943) SHA1(9b272daccd8fe244c910f031466a4fedd83d5236) ) // flash ROM
ROM_END

ROM_START( fined200 )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "29lv320.u1", 0x00000, 0x400000, CRC(45cefe71) SHA1(0dd5a5eed1fbdd109e831fa52eb5826ffef030d5) )
ROM_END

ROM_START( vibes240 ) // from a unit with translucent blue case
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "s29gl128n10tfi01.u2", 0x000000, 0x1000000, CRC(2b0a26f1) SHA1(0bd6465fc7f1c9c73069245ab6fcd1bdbe3a82d8) )
ROM_END

ROM_START( vibes240a ) // might just be a bad dump of the same revision as vibes240
	ROM_REGION( 0x1000000, "mainrom", 0 )
	// wouldn't read consistently
	ROM_LOAD( "s29gl128p11tfi01.bin", 0x000000, 0x1000000, BAD_DUMP CRC(c04c5527) SHA1(58737084e1b1a2862f50f07feeab79593ca13862) )
ROM_END

ROM_START( vibes240e )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	// wouldn't read consistently
	ROM_LOAD( "vibes.u2", 0x000000, 0x1000000, BAD_DUMP CRC(a747971a) SHA1(2399d4f32d0054a06397bead069b498e634dbe37) )
ROM_END

ROM_START( asthh )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "29dl800ba.u2", 0x000000, 0x100000, CRC(1fbad073) SHA1(e358d24e2e383a71b41fc4e0cbf9d8a7d09c4d9d) )
ROM_END

ROM_START( cmndohh )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "mbm29dl800ba.u2", 0x000000, 0x100000, CRC(7fd797a2) SHA1(1f7350e013e135cf8b23ca74c8a9cac3ca6e9382) )
ROM_END

ROM_START( retro620 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "620in1_retrofc.bin", 0x00000, 0x1000000, CRC(2698f4e5) SHA1(8b9551c22071c48a7ebc1635ca37ebe7a3b33c4b) ) // BGA on subboard
ROM_END

ROM_START( t3_630 )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "s29gl128n10tfi01.bin", 0x00000, 0x1000000, CRC(7458a598) SHA1(cd35dda56c4531095c7026c88e02e35b1aae730a) )
ROM_END

ROM_START( lexi30 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "lexi30.u3", 0x00000, 0x800000, CRC(0d4307ea) SHA1(0d7cf492f796b0bb871deebaca38a3ff3b2ed1e6) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( jl1810gr )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "jl1810gr.u3", 0x00000, 0x1000000, CRC(c0a62d05) SHA1(1d5536e96d65ee9a0aab2fd5b155ee87d5eb2938) )

	VT3XX_INTERNAL_NO_SWAP // not verified for this set, used for testing
ROM_END

ROM_START( matet10 )
	ROM_REGION( 0x200000, "mainrom", 0 )
	ROM_LOAD( "tetriskeychain_p25q16sh_856015.bin", 0x00000, 0x200000, CRC(e7e11945) SHA1(5ab07ae80d554cc423497230c736fdaae5c98d23) )
ROM_END

ROM_START( matetsl )
	ROM_REGION( 0x80000, "mainrom", 0 )
	ROM_LOAD( "slurpeetetris_p25q40sh_856013.bin", 0x00000, 0x80000, CRC(67691f19) SHA1(7ad7787ec907019b1e4ea64698e598f555cabeeb) )
ROM_END

ROM_START( nesvt270 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "w25q128jvs.u3", 0x00000, 0x1000000, CRC(8ff28dcc) SHA1(ea1aab0beb54c0b5a9a79211542f8f0f7fce676d) )
ROM_END

ROM_START( rbbrite )
	ROM_REGION( 0x100000, "mainrom", 0 )
	ROM_LOAD( "coleco_rainbowbrite_29dl800ba_000422cb.bin", 0x00000, 0x100000, CRC(d2ad0d7d) SHA1(4423a5aa2eda20b3621ab46e951ac08dc2d24789) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (put at 0x701 in RAM)
	ROM_LOAD( "mystery chip.bin", 0x00000, 0x100, NO_DUMP )
	ROM_FILL( 0x000, 0x100, 0x60) // wants actual code here, just RTS opcodes don't work
	// jumps to 0706
	// jumps to 072b
	// jumps to 072f
	// jumps to 0743
	// jumps to 07d9
	// (same addresses as goretrop, maybe same data is expected)
ROM_END

/*

goretrop / goretropa have 2 copies of the main licensed game list in the ROM (not including the 'bonus' games)
the 2nd copy has 2 extra games, gargoyle qst 2 & mega man (maybe due to regional licensing?)

goretrop has 2 additional games over goretropa; commando and higemaru so is probably the newer set

001 8 eyes
002 1942
003 1943
004 bad dudes
005 bad st brawler
006 bionic commando
007 buggy popper
008 burgertime
009 code name viper
010 commando (not in the goretropa set)
011 dark lord
012 dash galaxy
013 exed exes
014 gargoyle qst 2 (not in first copy of the list)
015 ghost n goblins
016 gun smoke
017 higemaru (not in the goretropa set)
018 legendary wings
019 mega man (not in first copy of the list)
020 mega man 2
021 mega man 3
022 m final fight
023 motor city
024 mutant virus
025 nightshade
026 noahs ark
027 power punch
028 pyramids of ra done
029 rescue mission
030 section z
031 side pocket
032 sonson
033 street fighter 2010
034 strider
035 target renegade
036 tetris
037 thunderbolt 2
038 treasure master
039 trojan

both sets have 225 bonus games

*/

ROM_START( goretrop )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "goretroportable.bin", 0x00000, 0x2000000, CRC(e7279dd3) SHA1(5f096ce22e46f112c2cc6588cb1c527f4f0430b5) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (copied to 0x701 - 0x7ff)
	ROM_LOAD( "goretrop_8pin.bin", 0x000, 0x100, CRC(0917af6d) SHA1(4077f46ef7928ceee9c67a746c741eaac12847c6) ) // dumped from this unit
ROM_END

ROM_START( goretropa )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "goretro.bin", 0x00000, 0x2000000, CRC(e2c579cc) SHA1(b5cb8883d1f0b238fc9966ac635583dd5c66bcfe) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (copied to 0x701 - 0x7ff)
	ROM_LOAD( "goretrop_8pin.bin", 0x000, 0x100, CRC(0917af6d) SHA1(4077f46ef7928ceee9c67a746c741eaac12847c6) )
ROM_END

ROM_START( goretropu13 )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "goretroportable250p_v13.bin", 0x00000, 0x2000000, CRC(b2a94173) SHA1(e64989f4b0a29820b0dce5e0ca91abb8f247c269) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (copied to 0x701 - 0x7ff)
	ROM_LOAD( "goretrop_8pin.bin", 0x000, 0x100, CRC(0917af6d) SHA1(4077f46ef7928ceee9c67a746c741eaac12847c6) )
ROM_END

ROM_START( goretropu12 )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "goretroportable250p_v12.bin", 0x00000, 0x2000000, CRC(fda93863) SHA1(75e48ac27e5520953676894747d6d06307cdc1af) )

	ROM_REGION( 0x100, "protection", 0 ) // data from additional 8-pin chip for protection (copied to 0x701 - 0x7ff)
	ROM_LOAD( "goretrop_8pin.bin", 0x000, 0x100, CRC(0917af6d) SHA1(4077f46ef7928ceee9c67a746c741eaac12847c6) )
ROM_END

ROM_START( s10fake )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "s29gl064a90tfir4.bin", 0x00000, 0x800000, CRC(8ba78851) SHA1(d482fc56efbbdf6ff890b775144fd49ecaa1b539) )
ROM_END

ROM_START( mc_89in1 )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "89in1.bin", 0x00000, 0x400000, CRC(b97f8ce5) SHA1(1a8e67f2b58a671ceec2b0ed18ec5954a71ae63a) )
ROM_END

ROM_START( mc_110cb )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "29w320dt.bin", 0x00000, 0x400000, CRC(a4bed7eb) SHA1(f1aa89916264ba781d3f1390a2336ef42129b607) )
ROM_END

ROM_START( mc_138cb )
	ROM_REGION( 0x400000, "mainrom", 0 )
	ROM_LOAD( "138-in-1 coolbaby, coolboy rs-5, pcb060-10009011v1.3.bin", 0x00000, 0x400000, CRC(6b5b1a1a) SHA1(2df0cd717bd0de0b0c973ac356426ddbb0d736fa) )
ROM_END

ROM_START( jl2050 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "jl2050.u5", 0x00000, 0x1000000, CRC(f96c5c02) SHA1(c7d0b57c2622b5213d3c7e6532495d9da74d4b01) )
ROM_END

ROM_START( supr200 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q64jv.u1", 0x00000, 0x800000, CRC(89b6f026) SHA1(4ba21d3d803984a9a6daf24f91cb429f566a2f4c) )
ROM_END

ROM_START( tiger108 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "p25d32sh.u3", 0x00000, 0x400000, CRC(50f036f6) SHA1(f7744585869406ad6068b89b13bd7972b161862b) )
ROM_END

ROM_START( gon100 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "p25d32sh.bin", 0x00000, 0x400000, CRC(6d852ab0) SHA1(4e90054d4632581f15aafff9e950f80d6bbcb1d5) )
ROM_END

ROM_START( 100burgr )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "p25d32sh.bin", 0x00000, 0x400000, CRC(db65f960) SHA1(60a9a716f83033cb0387124611c08e8c6975aa9a) )
ROM_END

ROM_START( d12power )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "25q128.u2", 0x00000, 0x1000000, CRC(02650ad4) SHA1(ca346409e11732d97b892c356fc5da61dc16ab01) )
ROM_END

ROM_START( d9_500 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "w25q128jv.u3", 0x00000, 0x1000000, CRC(66b137ce) SHA1(699ffaaf086bdb2001b0c4323b1e098f2dd3f885) )
ROM_END

ROM_START( zl383 )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "s29gl064n90tfi04.u2", 0x00000, 0x800000, CRC(58e0011e) SHA1(38a3ed236f055b1a73cbb9582fc5ea151a296ba9) )
ROM_END

ROM_START( unk198vt )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q640.ic3", 0x00000, 0x800000, CRC(a5a3537d) SHA1(43b1883c20a33e370951d466c5b9f3e4a9c82dca) )
ROM_END

ROM_START( dgun2572 )
	ROM_REGION( 0x2000000, "mainrom", 0 ) // extra pins on subboard not marked
	// should be 128MBytes, not 32
	ROM_LOAD( "dreamgearwgun.bin", 0x00000, 0x2000000, BAD_DUMP CRC(92b55c75) SHA1(c7b2319e304a4bf480b5dcd4f24af2e6ba834d0d) )
ROM_END


ROM_START( gb50_150 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "w25q128jvsiq.bin", 0x00000, 0x1000000, CRC(3cc43fcb) SHA1(6c5e09fadb14e99e6db8c316026d124326a90557) )
ROM_END

ROM_START( a6plus )
	ROM_REGION( 0x800000, "mainrom", 0 )
	ROM_LOAD( "w25q64jv.u3", 0x00000, 0x800000, CRC(c62f9570) SHA1(eed64d7b022a1274892992ec53d41f189679ebd3) )

	// 512MByte SD Card, seems to contain remains of a linux install in the filesystem
	// There are NES images also present, used by the device, but they don't seem to be in the filesystem so
	// probably accessed directly?
	//
	// When a game is selected it loads from the card (showing a 'loading' screen) unless the game is the
	// previous one loaded, in which case it boots immediately, presumably due to already existing in the
	// flash ROM
	DISK_REGION( "sdcard" )
	DISK_IMAGE( "a6plus", 0, SHA1(ce8fb23443008c921c6541e71da37c1dc6a06e5f) )
ROM_END

ROM_START( h12p1000 )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "h12pro1000.u12", 0x00000, 0x2000000, CRC(b471cb79) SHA1(2324d82a6ae00537090fb534cdf4e4ac6a74ebaf) )
ROM_END

ROM_START( s10_520 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "s10_white_520.bin", 0x00000, 0x1000000, CRC(552ffddb) SHA1(6a1be8bead43eceb51e674499159e850d4c115be) )
	ROM_FILL( 0x07f3d9, 1, 0x64 ) // bug in init code? how does this work on hardware
ROM_END

ROM_START( s5_520 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "s5_520_gamebox.u4", 0x00000, 0x1000000, CRC(19a7608e) SHA1(e2560752be0eda30cb935d601ee96a41215a277c) )
ROM_END

ROM_START( 500in1hh )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "500in1.bin", 0x00000, 0x1000000, CRC(50f44c1a) SHA1(8ba3d2b71d0619b3ae45bcbcc6d58162f93b1069) )
ROM_END

ROM_START( vt248in1 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "248in1.bin", 0x00000, 0x1000000, CRC(dc55775b) SHA1(0084106028cdaed26ff3c24e692898091d80b17b) )
ROM_END

ROM_START( miniso256 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "256in1.bin", 0x00000, 0x400000, CRC(1955afb9) SHA1(100c7cf9eec831b491eb817892f6659759295866) )
	ROM_CONTINUE(0x800000, 0x400000)
	ROM_CONTINUE(0x400000, 0x400000)
	ROM_CONTINUE(0xc00000, 0x400000)
ROM_END

ROM_START( vt333in1 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "333in1.u7", 0x00000, 0x1000000, CRC(9af99bab) SHA1(2d63e76458dd7cf24f9bc76064564fbec7f671e0) )
ROM_END

ROM_START( f5_620 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "f5_620in1.u4", 0x00000, 0x1000000, CRC(e3ec27c8) SHA1(d377ccf9bdbe60f6d484360b4b13c3b132628676) )
ROM_END

ROM_START( rsps300 )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "s29gl128p10tfi01.u2", 0x00000, 0x1000000, CRC(77c0a7fc) SHA1(dde5f24596d34e0a1305df92ba267a868bd386d4) )
ROM_END

ROM_START( 500in1gf )
	ROM_REGION( 0x2000000, "mainrom", 0 )
	ROM_LOAD( "s29gl256n10tfi01.u2", 0x00000, 0x2000000, CRC(1c7012aa) SHA1(9513b07ed1eb0f19619bd9c9199d261c6e9348bd) )
ROM_END

ROM_START( 200in1fn )
	ROM_REGION( 0x1000000, "mainrom", 0 )
	ROM_LOAD( "200in1.u3", 0x000000, 0x1000000, CRC(9db30eac) SHA1(32cf7db7fc6a3facf59739b3fbe66c8bf1615ea3) )
ROM_END

void vt369_state::init_lxcmcypp()
{
	int size = memregion("mainrom")->bytes()/2;
	u16* ROM = (u16*)memregion("mainrom")->base();

	for (int i = 0; i < size; i++)
	{
		ROM[i] = bitswap<16>(ROM[i], 4, 5, 6, 7, 0, 1, 2, 3, 12, 13, 14, 15, 8, 9, 10, 11);
	}
}

void vt369_state::init_dgun2572()
{
	// this might simply be due to an incorrect pinout when dumping
	u8 *rom = memregion("mainrom")->base();
	for (offs_t base = 0; base < 0x2000000; base += 0x200)
	{
		std::vector<u8> orig(&rom[base], &rom[base + 0x200]);
		for (offs_t offset = 0; offset < 0x200; offset += 2)
		{
			u16 data = get_u16le(&orig[bitswap<8>(offset, 6, 1, 8, 3, 4, 5, 2, 7) << 1]);
			put_u16le(&rom[base + offset], bitswap<16>(data, 15, 14, 13, 12, 11, 10, 1, 8, 7, 6, 5, 4, 0, 2, 9, 3));
		}
	}
}

void vt369_state::init_s10fake()
{
	uint8_t *romdata = memregion("mainrom")->base();
	int size = memregion("mainrom")->bytes();
	for (offs_t i = 0; i < size; i += 2)
	{
		uint16_t w = get_u16le(&romdata[i]);
		put_u16le(&romdata[i], (w & 0xf9f9) | (w & 0x0600) >> 8 | (w & 0x0006) << 8);
	}
}

void vt369_state::init_f5_620()
{
	uint8_t *romdata = memregion("mainrom")->base();
	int size = memregion("mainrom")->bytes();
	for (offs_t i = 0; i < size; i += 2)
	{
		uint16_t w = get_u16le(&romdata[i]);
		put_u16le(&romdata[i], (w & 0xfbfb) | (w & 0x0400) >> 8 | (w & 0x0004) << 8);
	}
}

void vt369_state::init_tui240()
{
	uint8_t *romdata = memregion("mainrom")->base();
	int size = memregion("mainrom")->bytes();
	for (offs_t i = 0; i < size; i += 2)
	{
		uint16_t w = get_u16le(&romdata[i]);
		put_u16le(&romdata[i], (w & 0xf9f9) | (w & 0x0200) >> 7 | (w & 0x0004) << 7 | (w & 0x0400) >> 9 | (w & 0x0002) << 9);
	}
}


} // anonymous namespace


// Might not be VT369
// First half of games don't work, probably bad dump
CONS( 201?, dvnimbus,   0,        0,  vt369_unk_16mb, vt369, vt36x_state, empty_init, "<unknown>", "DVTech Nimbus 176 in 1", MACHINE_NOT_WORKING )

// BL-901-V2.0, 20190611 on PCB
CONS( 2019, 200in1fn, 0,  0,  vt36x_altswap_16mb, vt369, vt36x_state, empty_init, "<unknown>", "200 in 1 Handheld Console (with bad menu font)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

/****************************************************************************************************************

    Things below seem on heavily enhanced hardware of unknown VT type

    It's possible some of these are the same as some of the ones above (sy889, rminitv, dgun2573 etc.) but with
    more features used.

    In some cases these might be almost entirely different, and it is likely a number don't belong in this
    driver at all.

****************************************************************************************************************/

CONS( 2012, lexi30,    0,  0,  vt36x_8mb,  vt369_rot, vt36x_state, empty_init, "Lexibook", "Arcade Center - 30-in-1 (JL1800_01)", MACHINE_IMPERFECT_GRAPHICS | ROT270 )

// Q2 1.8 VER1.2 2012.03.18 on PCB
CONS( 2012, jl1810gr,  0,  0,  vt36x_16mb, vt369_rot, vt36x_state, empty_init, "Lexibook", "Arcade Center - 60-in-1 (JL1810GR)", MACHINE_IMPERFECT_GRAPHICS | ROT270 )

CONS( 2012, lxccatv,   0,  0,  vt36x_32mb, vt369,     vt36x_state, empty_init, "Lexibook", "Compact Cyber Arcade TV - 120 in 1 (JL2370)", MACHINE_IMPERFECT_GRAPHICS ) // 32MByte ROM, 2011 on case, 2012 on PCB

CONS( 2012, jl2350,    0,  0,  vt36x_32mb, vt369,     vt36x_state, empty_init, "Lexibook", "Compact Cyber Arcade - 120 in 1 (JL2350)", MACHINE_IMPERFECT_GRAPHICS )

// All Lexibook units below have 64Mbyte ROMs, must be externally banked, or different addressing scheme

// these sets which render as 'vertical' still have a number of games (mostly hacks) not working properly
CONS( 2012, lxcmcysp,  0,         0,  vt36x_32mb_2banks_lexi, vt369_rot, vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Spider-Man (120-in-1)", MACHINE_NOT_WORKING | ROT270) // renders vertically, but screen stretches it to horizontal
CONS( 2012, lxcmcyspa, lxcmcysp,  0,  vt36x_32mb_2banks_lexi, vt369_rot, vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Spider-Man (JL2350SP, 120-in-1)", MACHINE_NOT_WORKING | ROT270)
CONS( 2012, lxcmcybao, 0,         0,  vt36x_32mb_2banks_lexi, vt369_rot, vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Barbie (120-in-1)", MACHINE_NOT_WORKING | ROT270)

CONS( 2012, lxcmcydp,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Disney Princess (120-in-1)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcyco,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Cars (JL2360DC-1, 120-in-1)", MACHINE_IMPERFECT_GRAPHICS )
// JL2365 models (150-in-1 versions)
CONS( 200?, lxcmcysw,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Star Wars Rebels (JL2365SW)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 200?, lxcmcyfz,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Frozen (JL2365FZ)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2018, lxcmcypj,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - PJ Masks (JL2365PJM)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcyba,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Barbie (JL2365BB)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcycr,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Cars (JL2365DC)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcyfd,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - Finding Dory", MACHINE_IMPERFECT_GRAPHICS )
// later JL2365 models (with added bitswap)
CONS( 200?, lxcmcyfza, lxcmcyfz,  0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Frozen (JL2365FZ-6)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2018, lxcmcyppa, lxcmcypp,  0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Paw Patrol (JL2365PA-5)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2018, lxcmcypp75,lxcmcypp,  0,  vt36x_32mb,             vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Paw Patrol (JL2365PA-A, 75-in-1)", MACHINE_IMPERFECT_GRAPHICS )
// JL2367 models (150-in-1 versions, newer case style)
CONS( 2018, lxcmcypp,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Paw Patrol (JL2367PA)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2020, lxcmcybt,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Batman (JL2367BAT)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2021, lxcmcyls,  0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Lilo & Stitch (JL2367D)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcydpn, 0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Disney Princess (JL2367DP, 150-in-1)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2014, lxcmcyspn, 0,         0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Spider-Man (JL2367SP, 150-in-1)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 200?, lxcmcyfzb, lxcmcyfz,  0,  vt36x_32mb_2banks_lexi, vt369,     vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - Frozen (JL2367FZ)", MACHINE_IMPERFECT_GRAPHICS )

// JL1895 models, Cyber Arcade Pocket.  This make strange use of the LCDC, the menus are vertical (so must be copied to the LCD rotated) but the games are horizontal as usual
CONS( 201?, lxcypkdp,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Cyber Arcade Pocket - Disney Princess (JL1895DP)", MACHINE_NOT_WORKING )
CONS( 201?, lxcypksp,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Cyber Arcade Pocket - Spider-Man (JL1895SP-2)", MACHINE_NOT_WORKING )
CONS( 201?, lxcypkpp,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Cyber Arcade Pocket - Paw Patrol (JL1895PA)", MACHINE_NOT_WORKING )
CONS( 201?, lxcypkfz,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Cyber Arcade Pocket - Frozen (JL1895FZ)", MACHINE_NOT_WORKING )

CONS( 200?, lxccminn,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Console Colour - Minnie Mouse (JL2800MN)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 200?, lxccplan,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Console Colour - Disney's Planes (JL2800PL)", MACHINE_IMPERFECT_GRAPHICS )
// similar menus to the lxccminn/lxccplan sets
CONS( 2013, lxcmcy,    0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - 200 in 1 (JL2355)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2012, dgun2561,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init, "dreamGEAR", "My Arcade Portable Gaming System with 140 Games (DGUN-2561)", MACHINE_IMPERFECT_GRAPHICS )

CONS( 200?, lxcmc250,  0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init,    "Lexibook", "Compact Cyber Arcade - 250-in-1 (JL2375)", MACHINE_IMPERFECT_GRAPHICS )

// JL2367-V1.03 20200228 on PCB, JL2377 on case
CONS( 2020, jl2377,    0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, init_lxcmcypp, "Lexibook", "Compact Cyber Arcade - 250 in 1 (JL2377)", MACHINE_IMPERFECT_GRAPHICS )

// 2013.04.02 date on PCB, 2011 on menu
CONS( 2013, jungle140, 0,  0,  vt36x_32mb_2banks_lexi, vt369, vt36x_state, empty_init, "ZipStar / Jungle's", "ZipStar 140-in-1 (PCMX07)", MACHINE_IMPERFECT_GRAPHICS )

// GB-NO13-Main-VT389-2 on PCBs - uses higher resolution mode for the menus (twice hres and interlaced)
// currently renders without high-res/interlace support
CONS( 2016, rtvgc300,  0,  0,  vt36x_32mb_2banks_lexi300, vt369, vt36x_state, empty_init,    "Lexibook", "Retro TV Game Console - 300 Games", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2017, rtvgc300fz,0,  0,  vt36x_32mb_2banks_lexi300, vt369, vt36x_state, empty_init,    "Lexibook", "Retro TV Game Console - Frozen - 300 Games", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2017, rtvgc300cr,0,  0,  vt36x_32mb_2banks_lexi300, vt369, vt36x_state, empty_init,    "Lexibook", "Retro TV Game Console - Disney Cars - 300 Games (JG7800DC-1)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2018, rtvgc300pj,0,  0,  vt36x_32mb_2banks_lexi300, vt369, vt36x_state, empty_init,    "Lexibook", "Retro TV Game Console - PJ Masks - 300 Games (JG7800PJM-1)", MACHINE_IMPERFECT_GRAPHICS )


/* The following are also confirmed to be NES/VT derived units, most having a standard set of games with a handful of lazy graphic mods thrown in to fit the unit theme

    (Handheld units, but different form factor to Compact Cyber Arcade, charged via USB, different menus)
    Lexibook Console Colour - Barbie

    further case variations of supported units may exist with different product numbers and slightly different ROM data
*/

// uncertain, NOT SPI ROM
CONS( 200?, zonefusn,  0,         0,  vt36x_16mb,     vt369, vt36x_state, empty_init, "Ultimate Products / Jungle's Soft", "Zone Fusion",  MACHINE_IMPERFECT_GRAPHICS )
// same as above but without Jungle's Soft boot logo? model number taken from cover of manual
CONS( 200?, sealvt,    zonefusn,  0,  vt36x_16mb,     vt369, vt36x_state, empty_init, "Lexibook / Sit Up Limited / Jungle's Soft", "Seal 30-in-1 (VT based, Model FN098134)",  MACHINE_IMPERFECT_GRAPHICS )

// many games lack sound, not a bug
CONS( 200?, gcs2mgp,   0,  0,  vt36x_altswap_16mb, vt369_rot, vt36x_state, empty_init, "Jungle's Soft", "Mini Game Player 48-in-1",  MACHINE_IMPERFECT_GRAPHICS | ROT270 )

// NOT SPI roms, altswap sets code starts with '6a'

CONS( 201?, red5mam,  0,  0,  vt36x_altswap_32mb_4banks_red5mam, vt369, vt36x_state, empty_init, "Red5", "Mini Arcade Machine (Red5, 'Xtra Game')", MACHINE_NOT_WORKING )

CONS( 2016, dgun2593,  0,  0,  vt36x_altswap_32mb_4banks_red5mam, vt369, vt36x_state, empty_init, "dreamGEAR", "My Arcade Retro Arcade Machine - 300 Handheld Video Games (DGUN-2593)", MACHINE_NOT_WORKING )

CONS( 201?, urban240,  0,  0,  vt36x_altswap_32mb_4banks_red5mam, vt369, vt36x_state, empty_init, "Urban Outfitters", "Mini Arcade Machine 240-in-1 (translucent case)", MACHINE_NOT_WORKING )
// same style menu as urban240, but more games (45 Sports, 112 Arcade, 75 Puzzle, 68 Shooting)
CONS( 201?, jl2950,    0,  0,  vt36x_altswap_32mb_4banks_red5mam, vt369, vt36x_state, empty_init, "Lexibook", "Cyber Arcade 300-in-1 (JL2950)", MACHINE_NOT_WORKING )

// Not the same as the other 240-in-1 machine from Thumbs Up below (tup240) This one makes greater use of newer VT features with most games having sampled music, not APU sound.
// Several of the games contained in here are buggy / broken on real hardware (see https://www.youtube.com/watch?v=-mgGNaDQ1HE )
CONS( 201?, 240in1ar,  0,  0,  vt36x_altswap_32mb_4banks_red5mam, vt369, vt36x_state, empty_init, "Thumbs Up", "Mini Arcade Machine (Thumbs Up, 240IN1ARC)", MACHINE_NOT_WORKING )
// portable fan + famiclone combo handheld, very similar to 240in1ar, pacman doesn't work (check why)
CONS( 2020, nubsupmf,   0,      0,  vt36x_altswap_4mb, vt369, vt36x_state, empty_init, "<unknown>", "NubSup Mini Game Fan", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// protected both with accesses involving 41e7 / 41eb / 414f (probably more IO ports, to get 2 bytes in RAM) and the serial devices to get ~0x100 bytes of code
CONS( 202?, 36pcase,    0,      0,  vt36x_altswap_2mb_36pcase, vt369, vt36x_gtct885_state, empty_init, "<unknown>", "36-in-1 Classic Games phone case", MACHINE_IMPERFECT_GRAPHICS )


/*****************************************************************************
* below are VT369? games that use flash ROM

  some of these might be closer to VT32 (due to requiring different default
  palette mode, and having encryption where 369 has 6000 bank enable)
*****************************************************************************/

// different SoC (and language select music) from 2019 version, opcodes are scrambled
CONS( 2020, gbox2020, gbox2019, 0, vt4ffx_gbox2020_16mb, vt369, vt4ffx_state, empty_init, "Sup", "Game Box 400 in 1 (2020 PCB)", MACHINE_NOT_WORKING )

// GB-40-36V1.2 and 20180825 on PCB, assuming to be from Sup although unit wasn't branded
CONS( 2018, rsps300,  0,        0,  vt4ffx_rsps300swap_16mb, vt369, vt4ffx_state, empty_init,   "Sup", "Retro Station Pocket System GB-40 300 in 1",  MACHINE_NOT_WORKING )

// HKDSUP Ver.2.0 2024.09.05 on PCB
CONS( 2024, fined200, 0,        0, vt4ffx_gbox2020_4mb, vt369, vt4ffx_state, empty_init, "Sup", "Fine & Dandy 200 in 1", MACHINE_NOT_WORKING )

// unknown tech, probably from 2021, probably VT369, ROM wouldn't read consistently
// several games don't work (eg. Curly Monkey 2) but the parent set should be a good dump
CONS( 202?, vibes240, 0,        0,  vt4ffx_vibesswap_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "Vibes Retro Pocket Gamer 240-in-1 (set 1)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
// bad dump
CONS( 202?, vibes240a,vibes240, 0,  vt4ffx_vibesswap_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "Vibes Retro Pocket Gamer 240-in-1 (set 2)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
// also a bad dump, different encryption, but Curly Monkey 2 works here, only first 2 opcodes are encrypted
CONS( 202?, vibes240e,vibes240, 0,  vt4ffx_gbox2020_16mb,  vt369, vt4ffx_state, empty_init, "<unknown>", "Vibes Retro Pocket Gamer 240-in-1 (alt encryption)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// uses unsupported screen mode
CONS( 202?, asthh,    0,        0,  vt4ffx_vibesswap_1mb, vt369, vt4ffx_state, empty_init, "<unknown>", "Asteroids: Classic Arcade Game", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// seems to be built on top of some kind of multigame bootleg
CONS( 202?, cmndohh,  0,        0,  vt4ffx_vibesswap_1mb, vt369, vt4ffx_state, empty_init, "<unknown>", "Commando: Classic Arcade Game", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// has TUI (holiday company) logo on packaging, no other manufacturer details
CONS( 201?, tui240,   0,        0,  vt4ffx_gbox2020_8mb,   vt369, vt4ffx_state, init_tui240, "<unknown>",  "TUI 240-in-1", MACHINE_NOT_WORKING )

// boots and runs, but not all games have been tested
CONS( 202?, t3_630,   0,        0,  vt4ffx_vibesswap_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "630 Games in 1 Handheld (T3)", MACHINE_NOT_WORKING )

CONS( 202?, zl383,    0,        0,  vt4ffx_vibesswap_8mb,  vt369, vt4ffx_state, empty_init, "<unknown>", "ZL-383 400-in-1 Handheld Console", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

CONS( 202?, retro620, 0,        0,  vt4ffx_vibesswap_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "Retro FC 620-in-1", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// all games after the first 180 listed on the menu are duplicates. BTANB: games 501-520 are mislabeled duplicates: e.g., "511. Exerion" actually loads Pac-Man.
// unused routines suggest this was originally developed for nes_vt42xx.cpp hardware (cf. g9_666, g5_500 with the same bitswap)
// there are other S10 units available
CONS( 202?, s10fake,   0,  0,  vt4ffx_s10swap_8mb, vt369, vt4ffx_state, init_s10fake, "<unknown>", "S10 Handheld Game Console (520-in-1, fake entries)", MACHINE_NOT_WORKING )
// different version, same packaging.  Larger ROM, fewer duplicates etc.
CONS( 202?, s10_520,   0,  0,  vt4ffx_gbox2020_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "S10 Handheld Game Console (520-in-1)",  MACHINE_NOT_WORKING )
// similar to above, but no scramble?
CONS( 202?, s5_520,    0,  0,  vt4ffx_16mb,          vt369, vt4ffx_state, empty_init, "<unknown>", "S5 Game Box (520-in-1)",  MACHINE_NOT_WORKING )
// fewer games, but does have the scramble
CONS( 202?, 500in1hh,  0,  0,  vt4ffx_gbox2020_16mb, vt369, vt4ffx_state, empty_init, "<unknown>", "500-in-1 Handheld Game",  MACHINE_NOT_WORKING )
// 32MByte ROM, but doesn't expect plain mapping
CONS( 202?, 500in1gf,  0,  0,  vt4ffx_500in1gf,      vt369, vt4ffx_state, init_s10fake, "<unknown>", "500-in-1 Handheld Game (German / French / English / Chinese menu)",  MACHINE_NOT_WORKING )

// there were also 'F1' units, shaped like a car, ROM may or may not be the same
CONS( 202?, f5_620,    0,  0,  vt4ffx_16mb,        vt369, vt4ffx_state, init_f5_620,   "<unknown>", "F5 Handheld Game Console (620-in-1)",  MACHINE_NOT_WORKING )

CONS( 202?, h12p1000,  0,  0,  vt4ffx_h12p1000,    vt369, vt4ffx_state, empty_init,    "<unknown>", "H12 Pro 1000 in 1 Handheld Game Console", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

CONS( 201?, rs8_260,   0,        0,  vt4ffx_16mb, vt369, vt4ffx_state, empty_init, "CoolBaby",   "CoolBaby RS-8 (260 in 1)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

CONS( 202?, vt248in1,  0,  0,  vt4ffx_16mb,        vt369, vt4ffx_state, empty_init,    "<unknown>", "Retro Gaming Console (248-in-1, Model 3-06-068-32)",  MACHINE_NOT_WORKING )

CONS( 202?, miniso256, 0,  0,  vt4ffx_16mb,        vt369, vt4ffx_state, empty_init,    "Miniso", "Ice Brick Series Transparent Handheld (256-in-1, GC26)",  MACHINE_NOT_WORKING )

CONS( 202?, vt333in1,  0,  0,  vt4ffx_16mb,        vt369, vt4ffx_state, empty_init,    "<unknown>", "333-in-1 Handheld Console (JKT-JP02-256M-A3 PCB)",  MACHINE_NOT_WORKING )

/*****************************************************************************
* below are VT369 games that use SQI / SPI ROM
*****************************************************************************/

// Runs well, minor GFX issues in intro
CONS( 2017, sy889,      0,        0,  vt36x_8mb, vt369, vt36x_state, empty_init, "SY Corp",   "SY-889 300 in 1 Handheld", MACHINE_IMPERFECT_GRAPHICS )
CONS( 2016, sy888b,     0,        0,  vt36x_4mb, vt369, vt36x_state, empty_init, "SY Corp",   "SY-888B 288 in 1 Handheld", MACHINE_IMPERFECT_GRAPHICS )

// Same hardware as SY-889
CONS( 201?, mc_cb280,   0,        0,  vt36x_swap_4mb, vt369, vt36x_state, empty_init, "CoolBoy",   "Coolboy RS-18 (280 in 1)", MACHINE_IMPERFECT_GRAPHICS )

// this is similar to mog_m320 below, but gets to the menu (still has chr banking issues)
// both of these access a protection device (same as lxcap but on a different port?) but only mog_m320 cares about the result?
CONS( 201?, pixel246,   0,        0,  vt36x_8mb_pixel, vt369, vt36x_tetrtin_state, empty_init, "Shanghai Weimeng Network Technology Co.,Ltd / dreamhax", "Pixels 246-in-1 Game Player (DH-628)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 2016, mog_m320,   pixel246, 0,  vt36x_8mb_pixel, vt369, vt36x_tetrtin_state, empty_init, "MOGIS",    "MOGIS M320 246 in 1 Handheld", MACHINE_NOT_WORKING )

// VT369, but doesn't use most features
CONS( 200?, lpgm240,    0,        0,  vt36x_swap_8mb,        vt369, vt36x_state, empty_init, "<unknown>", "Let's Play! Game Machine 240 in 1", MACHINE_NOT_WORKING ) // mini 'retro-arcade' style cabinet
CONS( 200?, tup240,     lpgm240,  0,  vt36x_swap_8mb,        vt369, vt36x_state, empty_init, "Thumbs Up", "Thumbs Up 240-in-1 Mini Arcade Machine", MACHINE_NOT_WORKING )
CONS( 201?, orb240,     lpgm240,  0,  vt36x_swap_8mb,        vt369, vt36x_state, empty_init, "Orb Gaming", "Orb Gaming 240-in-1 Handheld", MACHINE_NOT_WORKING ) // silver handheld

// VT369, but doesn't use most features
CONS( 201?, unkra200,   mc_tv200, 0,  vt36x_8mb, vt369, vt36x_state, empty_init, "<unknown>",    "200 in 1 Retro Arcade", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 201?, dgun2577,   mc_tv200, 0,  vt36x_8mb, vt369, vt36x_state, empty_init, "dreamGEAR",    "My Arcade Retro Machine 200-in-1 (DGUN-2577)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 201?, lxcyber,    mc_tv200, 0,  vt36x_8mb, vt369, vt36x_state, empty_init, "Lexibook",     "Cyber Arcade 200-in-1", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
 // menu is protected with code from extra ROM
CONS( 201?, gtct885,    mc_tv200, 0,  vt36x_8mb_gtct885, vt369, vt36x_gtct885_state, empty_init, "Gaming Tech",  "Gaming Tech CT-885", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
 // similar to above, but with 40 extra games, menu is protected with code from extra ROM (although RTS opcodes seem to work)
CONS( 201?, rd5_240,    0,        0,  vt36x_8mb_gtct885, vt369, vt36x_gtct885_state, empty_init, "Red5",         "Mini Arcade Machine 240-in-1 (Red5)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 201?, rd5_240a,   rd5_240,  0,  vt36x_8mb,         vt369, vt36x_state,         empty_init, "Red5",         "240-in-1 Handheld (Red5)", MACHINE_NOT_WORKING )

CONS( 201?, hema200,    0,        0,  vt36x_8mb,         vt369, vt36x_state,         empty_init, "Hema", "Game Time Arcade Machine (200-in-1, Hema, BL-883-Z-V1.5 PCB)", MACHINE_NOT_WORKING )

CONS( 201?, hkb502,   0,      0,  vt36x_4mb, vt369, vt36x_state, empty_init, "<unknown>", "HKB-502 268-in-1 (set 1)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 201?, hkb502a,  hkb502, 0,  vt36x_4mb, vt369, vt36x_state, empty_init, "<unknown>", "HKB-502 268-in-1 (set 2)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
// similar to above, fewer games in menu
CONS( 2021, unk128vt, 0,      0,  vt36x_4mb, vt369, vt36x_state, empty_init, "<unknown>", "unknown VT369 based 128-in-1 (GC31-369-20210702-V2)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// case was for an iPhone 11, but seems to be available for many different phones
CONS( 202?, 168pcase, 0,      0,  vt36x_4mb, vt369, vt36x_state, empty_init, "<unknown>", "Diier-D-10 168-in-1 phone case", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// uses a LCD with resolution of 160x128 (image scaled to fit for some games, others run natively at 160x128)
// contains a protection chip, command 80 XX returns a byte
// game 13 (Powerpul Girl) has entirely broken graphics even on the real device
CONS( 201?, lxcap,    0,      0,  vt36x_8mb_lxcap, vt369, vt36x_tetrtin_state, empty_init, "Lexibook", "Cyber Arcade Pocket (JL1895)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// seems to be running the NES version of Pac-Man with some extra splash screens, has extra protection (the same as lxcap)
// pactin has broken gfx in cutscenes (needs checking against real device)
CONS( 2021, pactin,     0,        0,  vt36x_1mb_tetrtin, vt369, vt36x_tetrtin_state, empty_init, "Fizz Creations", "Pac-Man Arcade in a Tin", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 2021, tetrtin,    0,        0,  vt36x_1mb_tetrtin, vt369, vt36x_tetrtin_state, empty_init, "Fizz Creations", "Tetris Arcade in a Tin", MACHINE_IMPERFECT_GRAPHICS )

// this version doesn't have the broken cutscene graphics
CONS( 2021, pacarchh,   0,        0,  vt36x_swap_8mb,    vt369, vt36x_state,         empty_init, "Fizz Creations", "Pac-Man Arcade Handheld", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// 2022 date on 'BL-867 PCB03' PCB, has extra protection?
CONS( 2022, nesvt270,    0,  0,  vt36x_16mb_nesvt270, vt369, vt36x_tetrtin_state, empty_init, "<unknown>", "unknown VT3xx based 270-in-1 (BL-867 PCB03)", MACHINE_NOT_WORKING )

// VT369, but doesn't use most features
CONS( 201?, myarccn,   0, 0,  vt36x_1mb, vt369, vt36x_state, empty_init, "dreamGEAR", "My Arcade Caveman Ninja", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// confirmed VT369, uses more features (including sound CPU)
CONS( 201?, denv150,   0,        0,  vt36x_8mb, vt369, vt36x_state, empty_init, "Denver", "Denver Game Console GMP-240C 150-in-1", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 201?, egame150,  denv150,  0,  vt36x_swap_8mb, vt369, vt36x_state, empty_init, "<unknown>", "E-Game! 150-in-1", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// uncertain, uses SPI ROM so probably VT369, has extra protection? (but RAM test goes up to 0x2000, over the internal ROM area?)
CONS( 2017, otrail,    0,        0,  vt36x_1mb_otrail, vt369, vt36x_otrail_state, empty_init, "Basic Fun", "The Oregon Trail", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// uses a low res display (so vt3xx?)
CONS( 2021, matet10,   0,        0,  vt36x_swap_2mb, vt369, vt36x_state, empty_init, "dreamGEAR", "My Arcade Tetris (DGUNL-7083, Pixel Pocket, with 10 bonus games)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )
CONS( 2021, matetsl,   0,        0,  vt36x_swap_512kb, vt369, vt36x_state, empty_init, "dreamGEAR", "My Arcade Tetris (Slurpee)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS ) // no bonus games on this model

// Runs well, all games seem to work
CONS( 201?, mc_89in1,  0,        0,  vt36x_4mb, vt369, vt36x_state, empty_init, "<unknown>", "89 in 1 Mini Game Console (060-92023011V1.0)", MACHINE_IMPERFECT_GRAPHICS )

// both offer chinese or english menus
CONS( 200?, mc_110cb,  0,        0,  vt36x_4mb, vt369, vt36x_state, empty_init, "CoolBoy", "110 in 1 CoolBaby (CoolBoy RS-1S)", MACHINE_IMPERFECT_GRAPHICS )
CONS( 200?, mc_138cb,  0,        0,  vt36x_4mb, vt369, vt36x_state, empty_init, "CoolBoy", "138 in 1 CoolBaby (CoolBoy RS-5, PCB060-10009011V1.3)", MACHINE_IMPERFECT_GRAPHICS )

CONS( 200?, jl2050,    0,        0,  vt36x_16mb, vt369, vt36x_state, empty_init, "LexiBook / JungleTac / NiceCode",  "Cyber Console Center 200-in-1 (JL2050)", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND )

// the menus are very different to the plug-in TV version found in ppgc200g
CONS( 201?, supr200,    0,        0,  vt36x_swap_8mb, vt369, vt36x_state, empty_init, "Fizz Creations",  "Supreme 200 (handheld)", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND )

CONS( 201?, tiger108,  0,        0,  vt36x_swap_4mb, vt369, vt36x_state, empty_init, "Zebra AS / Tiger Retail", "Spillekonsol Game console - 108-in-1", MACHINE_IMPERFECT_GRAPHICS )

CONS( 201?, gon100,    0,        0,  vt36x_swap_4mb, vt369, vt36x_state, empty_init, "<unknown>", "Game On 100-in-1", MACHINE_IMPERFECT_GRAPHICS )
// very similar to gon100, but menu is at a different resolution
CONS( 201?, 100burgr,  0,        0,  vt36x_swap_4mb, vt369, vt36x_state, empty_init, "Tiger Retail / Zebra A/S", "100-in-1 Handheld Game (burger shape)", MACHINE_IMPERFECT_GRAPHICS )

CONS( 201?, d12power,  0,        0,  vt36x_16mb, vt369, vt36x_state, empty_init, "SZDiiER", "Power - Charging and playing games (D12) (416-in-1)", MACHINE_IMPERFECT_GRAPHICS )

// Super Chinese backgrounds don't show properly at least, sold as 'D9' but PCB has D-10D-V1.1 21-8-30 on it
CONS( 2021, d9_500,    0,        0,  vt36x_16mb, vt369, vt36x_state, empty_init, "<unknown>", "D9 500 in 1 Handheld Game Console", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// GB-50 console supports loading games from SD card (not emulated), main ROM is QSPI flash
// Games loaded from SD card are loaded into the QSPI flash at 0x800000 - dump is from a clean factory console
// PCB is marked "389" so possibly VT389 but VT369 string in a debug message in firmware
CONS( 2019, gb50_150,  0,        0,  vt36x_16mb_sdcard, vt369, vt36x_state, empty_init, "<unknown>",  "GB-50 Retro Station Pocket System", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND )

// Games are stored on an SD card (outside of the filesystem?)
// 8Bt is as printed on the box, not a typo
CONS( 202?, a6plus,    0,        0,  vt36x_8mb, vt369, vt36x_state, empty_init, "<unknown>", "Retro Arcade FC A6Plus - 8Bt Game Console", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND )

// available in red and white cases, ROM is the same, uploads sound prog so definitely 36x
CONS( 202?, unk198vt, 0,        0,  vt36x_8mb,  vt369, vt36x_state, empty_init, "<unknown>", "198-in-1 Handheld Console", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_GRAPHICS )

// has extra protection (using ports at 4138 / 4139, copied to 0x701)
CONS( 2018, rbbrite,    0,        0,  vt4ffx_1mb_rbbrite, vt369, vt4ffx_goretrop_state, empty_init, "Coleco", "Rainbow Brite (mini-arcade)", MACHINE_NOT_WORKING )

// has extra protection (using ports at 4138 / 4139, copied to 0x701)
CONS( 2018, goretrop,  0,         0,  vt4ffx_32mb_goretrop, vt369, vt4ffx_goretrop_state, empty_init,    "Retro-Bit", "Go Retro Portable 260+ Games", MACHINE_NOT_WORKING )
CONS( 2018, goretropa, goretrop,  0,  vt4ffx_32mb_goretrop, vt369, vt4ffx_goretrop_state, empty_init,    "Retro-Bit", "Go Retro Portable 260+ Games (older)", MACHINE_NOT_WORKING ) // doesn't have commando or higemaru
// these US versions have 1.2 and 1.3 printed on the packaging
CONS( 2018, goretropu13,goretrop, 0,  vt4ffx_32mb_goretrop, vt369, vt4ffx_goretrop_state, empty_init,    "Retro-Bit", "Go Retro Portable 250+ Games (US, V1.3)", MACHINE_NOT_WORKING )
CONS( 2018, goretropu12,goretrop, 0,  vt4ffx_32mb_goretrop, vt369, vt4ffx_goretrop_state, empty_init,    "Retro-Bit", "Go Retro Portable 250+ Games (US, V1.2)", MACHINE_NOT_WORKING )

// possibly VT269; contains high-resolution versions of classic NES games
// sub-CPU hangs on unemulated $2117 register and later uses vtsetdbk to switch opcode encryption
// also a bad dump (1/4 correct size)
CONS( 201?, dgun2572, 0,  0,  vt36x_32mb, vt369, vt36x_state, init_dgun2572, "dreamGEAR", "My Arcade Wireless Video Game Station 200-in-1 (DGUN-2572)", MACHINE_NOT_WORKING )
