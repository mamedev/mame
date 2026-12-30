// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Curt Coder, Ales Dlabac
#ifndef MAME_BUS_M5_FD5_H
#define MAME_BUS_M5_FD5_H

#pragma once

#include "pi5.h"

#include "cpu/z80/z80.h"
#include "imagedev/floppy.h"
#include "machine/upd765.h"


// ======================> m5_fd5_device

class m5_fd5_device : public device_t,
						public device_m5_pi5_interface
{
public:
	m5_fd5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// device_m5_pi5_interface implementation
	virtual u8 pa_r() override;
	virtual void pa_w(u8 data) override;
	virtual void pb_w(u8 data) override;
	virtual u8 pc_r() override;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	static constexpr int MOTOR_TIMEOUT = 3; // seconds

	u8 data_r();
	void data_w(u8 data);
	u8 com_r();
	void com_w(u8 data);
	void ctrl_w(u8 data);
	void tc_w(u8 data);

	TIMER_CALLBACK_MEMBER(motor_timeout);

	void fd5_io(address_map &map) ATTR_COLD;
	void fd5_mem(address_map &map) ATTR_COLD;

	static void floppy_formats(format_registration &fr) ATTR_COLD;

	required_device<z80_device> m_cpu;
	required_device<upd765a_device> m_fdc;
	required_device<floppy_connector> m_floppy;
	emu_timer *m_motor_timer;

	u8 m_data;
	u8 m_com;
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_FD5, m5_fd5_device)

#endif // MAME_BUS_M5_FD5_H
