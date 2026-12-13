// license:BSD-3-Clause
// copyright-holders:Curt Coder
#ifndef MAME_EPSON_HX20_H
#define MAME_EPSON_HX20_H

#pragma once

#include "cpu/m6800/m6801.h"
#include "imagedev/cassette.h"
#include "machine/epson_m160.h"
#include "machine/mc146818.h"
#include "machine/nvram.h"
#include "sound/spkrdev.h"
#include "video/upd7227.h"

#include "bus/epson_sio/epson_sio.h"
#include "bus/generic/slot.h"
#include "bus/hx20/bcr.h"
#include "bus/hx20/exp.h"
#include "bus/hx20/pac.h"
#include "bus/rs232/rs232.h"

#include "emupal.h"

#define HD6301V1_MAIN_TAG   "8g"
#define HD6301V1_SLAVE_TAG  "6d"
#define MC146818_TAG        "6g"
#define CASSETTE_TAG        "cassette"
#define RS232_TAG           "rs232"
#define SCREEN_TAG          "screen"

class hx20_state : public driver_device
{
public:
	hx20_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, HD6301V1_MAIN_TAG)
		, m_subcpu(*this, HD6301V1_SLAVE_TAG)
		, m_rtc(*this, MC146818_TAG)
		, m_lcdc(*this, "lcdc%u", 0U)
		, m_speaker(*this, "speaker")
		, m_printer(*this, "printer")
		, m_cassette(*this, CASSETTE_TAG)
		, m_rs232(*this, RS232_TAG)
		, m_sio(*this, "sio")
		, m_pac(*this, "pac")
		, m_bcr(*this, "bcr")
		, m_mainrom(*this, HD6301V1_MAIN_TAG)
		, m_optrom(*this, "optrom")
		, m_exp(*this, "exp")
		, m_rome(*this, "rome")
		, m_ksc_io(*this, "KSC%u", 0U)
		, m_sw6(*this, "SW6")
		, m_slave_rx(1)
		, m_slave_tx(1)
		, m_slave_flag(1)
		, m_rtc_irq(CLEAR_LINE)
		, m_kbrequest(1)
	{ }

	void hx20(machine_config &config) ATTR_COLD;

protected:
	required_device<hd6301_cpu_device> m_maincpu;

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	void hx20_common(machine_config &config) ATTR_COLD;
	void hx20_io(address_map &map) ATTR_COLD;

private:
	required_device<hd6301_cpu_device> m_subcpu;
	required_device<mc146818_device> m_rtc;
	required_device_array<upd7227_device, 6> m_lcdc;
	required_device<speaker_sound_device> m_speaker;
	required_device<epson_m160_device> m_printer;
	required_device<cassette_image_device> m_cassette;
	required_device<rs232_port_device> m_rs232;
	required_device<epson_sio_device> m_sio;
	required_device<hx20_pac_slot_device> m_pac;
	required_device<hx20_bcr_slot_device> m_bcr;
	required_region_ptr<uint8_t> m_mainrom;
	optional_device<generic_slot_device> m_optrom;
	optional_device<hx20_expansion_slot_device> m_exp;
	memory_view m_rome;
	required_ioport_array<8> m_ksc_io;
	required_ioport m_sw6;

	void hx20_palette(palette_device &palette) const;
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	TIMER_CALLBACK_MEMBER(kb_tick);

	void ksc_w(uint8_t data);
	uint8_t krtn07_r();
	uint8_t krtn89_r();
	void lcd_cs_w(uint8_t data);
	void lcd_data_w(uint8_t data);
	uint8_t lcd_sck_r();

	DECLARE_DEVICE_IMAGE_LOAD_MEMBER( optrom_load );
	uint8_t optrom_r(offs_t offset);

	uint8_t main_p1_r();
	void main_p1_w(uint8_t data);
	uint8_t main_p2_r();
	void main_p2_w(uint8_t data);

	uint8_t slave_p1_r();
	void slave_p1_w(uint8_t data);
	uint8_t slave_p2_r();
	void slave_p2_w(uint8_t data);
	uint8_t slave_p3_r();
	void slave_p3_w(uint8_t data);
	uint8_t slave_p4_r();
	void slave_p4_w(uint8_t data);

	void rtc_irq_w(int state);

	void rs232_rxd_w(int state);
	void pac_si1_w(int state) { update_slave_p20(); }
	void bcr_data_w(int state);
	void sio_rx_w(int state) { m_sio_rx = state; }
	void sio_pin_w(int state) { m_sio_pin = state; }

	void update_interrupt();
	void update_kbrequest();
	int slave_p20() const;
	void update_slave_p20();
	void update_rs232();

	// CPU state
	uint8_t m_slave_sio = 0;
	uint8_t m_slave_rx = 0;
	uint8_t m_slave_tx = 0;
	uint8_t m_slave_flag = 0;
	uint8_t m_rtc_irq = 0;
	uint8_t m_slave_p4 = 0xff;

	// keyboard state
	emu_timer *m_kb_timer = nullptr;
	uint8_t m_ksc = 0;
	uint8_t m_kbrequest = 0;
	uint8_t m_kbmask = 0;
	uint8_t m_mo2 = 0;
	uint8_t m_bcr_data = 0;

	// video state
	uint8_t m_lcd_data = 0;

	// rs-232 state
	uint8_t m_rs232_rxd = 1;
	uint8_t m_rs232_power = 0;
	uint8_t m_main_txd = 1;
	uint8_t m_rs232_rts = 1;

	// sio state
	uint8_t m_sio_rx = 0;
	uint8_t m_sio_pin = 0;

	void hx20_mem(address_map &map) ATTR_COLD;
};

class cm6032_state : public hx20_state
{
public:
	cm6032_state(const machine_config &mconfig, device_type type, const char *tag)
		: hx20_state(mconfig, type, tag)
	{ }

	void cm6032(machine_config &config) ATTR_COLD;

private:
	void cm6032_mem(address_map &map) ATTR_COLD;
};

class cm6127_state : public cm6032_state
{
public:
	cm6127_state(const machine_config &mconfig, device_type type, const char *tag)
		: cm6032_state(mconfig, type, tag)
		, m_bank(*this, "bank")
	{ }

	void cm6127(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_reset() override ATTR_COLD;

private:
	memory_view m_bank;

	uint8_t bank_r(offs_t offset);
	void bank_w(offs_t offset, uint8_t data);

	void cm6127_mem(address_map &map) ATTR_COLD;
};

#endif // MAME_EPSON_HX20_H
