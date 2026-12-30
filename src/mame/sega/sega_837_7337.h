// license:BSD-3-Clause
// copyright-holders:Craig Walker
/***************************************************************************

    Sega 837-7337 "Video & Drive" board (R360 attendant tower)

***************************************************************************/

#ifndef MAME_SEGA_SEGA_837_7337_H
#define MAME_SEGA_SEGA_837_7337_H

#pragma once

#include "315_5338a.h"

#include "cpu/z80/z80.h"
#include "machine/eepromser.h"
#include "machine/i8251.h"
#include "machine/i8255.h"
#include "machine/pit8253.h"
#include "video/v9938.h"

#include "screen.h"


class sega_837_7337_device : public device_t
{
public:
	sega_837_7337_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// link to the game board: commands in on 8255 #0 port B, status out on port A
	void command_w(u8 data);
	u8 status_r();


protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

private:
	required_device<z80_device> m_videocpu;
	required_device<z80_device> m_motioncpu;
	required_device<v9958_device> m_vdp;
	required_device<eeprom_serial_93cxx_device> m_eeprom;
	required_device<sega_315_5338a_device> m_io;
	required_device<pit8253_device> m_pit;
	required_device_array<i8255_device, 2> m_ppi;
	required_device<i8251_device> m_usart;
	required_region_ptr<u8> m_kanji;
	required_shared_ptr<u8> m_shared_ram;
	required_ioport m_io_g;
	required_ioport_array<4> m_cockpit;
	required_ioport_array<2> m_cockpit_vol;


	// video CPU side
	u16 m_kanji_code;
	u8 m_video_bank;
	u8 m_eeprom_latch;

	// motion CPU side
	u8 m_irq_pending;
	u16 m_dac[2];
	u8 m_dac8[4];
	u8 m_link_command;
	u8 m_link_status;
	u8 m_io_d;

	// platform model: axis 0 = tower sensor / DAC 80h, axis 1 = cockpit sensor / DAC 90h
	double m_axis_pos[2];      // absolute position, 4096 counts per turn
	double m_axis_vel[2];      // counts per second
	double m_motor_count[2];   // motor shaft encoder
	attotime m_platform_time;

	// 315-5338 serial link to the cockpit I/O
	u8 m_remote_rx;
	u8 m_remote_tx;
	u8 m_remote_config;
	u8 m_remote_slot;
	u8 m_remote_out[7];

	void video_map(address_map &map) ATTR_COLD;
	void motion_map(address_map &map) ATTR_COLD;
	void motion_io_map(address_map &map) ATTR_COLD;

	u8 kanji_r(offs_t offset);
	void kanji_w(offs_t offset, u8 data);
	void video_bank_w(u8 data);
	u8 video_eeprom_r();
	void video_eeprom_w(u8 data);
	void video_8c00_w(u8 data);

	u8 encoder0_r(offs_t offset);
	u8 encoder1_r(offs_t offset);
	u8 io_g_r();
	bool servo_enabled(int axis) const;
	void platform_update();
	u8 io_r(offs_t offset);
	void io_w(offs_t offset, u8 data);
	u8 remote_read(int port);
	void remote_write(int port, u8 data);
	void motion_irq_w(int which, int state);
	IRQ_CALLBACK_MEMBER(motion_irq_ack);
	void motion_irq_ack_w(u8 data);
	void dac_w(offs_t offset, u8 data);
	void dac8_w(offs_t offset, u8 data);
	void motion_unknown_w(offs_t offset, u8 data);
};

DECLARE_DEVICE_TYPE(SEGA_837_7337, sega_837_7337_device)

#endif // MAME_SEGA_SEGA_837_7337_H
