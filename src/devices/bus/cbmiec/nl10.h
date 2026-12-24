// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Star NL-10 Dot Matrix Printer

**********************************************************************/

#ifndef MAME_BUS_CBMIEC_NL10_H
#define MAME_BUS_CBMIEC_NL10_H

#pragma once

#include "cbmiec.h"

#include "bus/centronics/ctronics.h"
#include "cpu/m6800/m6801.h"
#include "machine/bitmap_printer.h"



//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> star_nl10_device

class star_nl10_device : public device_t
{
protected:
	// construction/destruction
	star_nl10_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset_after_children() override ATTR_COLD;

	virtual u8 iface_p2_r() = 0;
	virtual void iface_p2_w(u8 data) = 0;
	virtual u8 iface_p5_r() = 0;
	virtual void iface_p5_w(u8 data) = 0;

	void mem_map(address_map &map) ATTR_COLD;

	required_device<hd6303y_cpu_device> m_maincpu;

private:
	enum
	{
		LED_POWER = 0,
		LED_ONLINE,
		LED_BOLD,
		LED_MODE
	};

	required_device<bitmap_printer_device> m_bitmap_printer;
	required_device<stepper_device> m_pf_stepper;
	required_ioport m_panel;
	required_ioport m_sensors;
	output_finder<7> m_leds;

	u8 m_p2;
	u8 m_p5;
	u8 m_p6;
	u8 m_needles;
	s16 m_cr_pos;
	s8 m_cr_dir;
	attotime m_cr_step_time;
	attotime m_cr_step_period;

	void update_leds();
	void fire();

	u8 p2_r();
	void p2_w(u8 data);
	u8 p5_r();
	void p5_w(u8 data);
	void p6_w(u8 data);
};


// ======================> star_nl10_commodore_device

class star_nl10_commodore_device : public star_nl10_device, public device_cbm_iec_interface
{
public:
	// construction/destruction
	star_nl10_commodore_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	// device_t implementation
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_reset_after_children() override ATTR_COLD;

	// device_cbm_iec_interface implementation
	virtual void cbm_iec_atn(int state) override;
	virtual void cbm_iec_reset(int state) override;

	// star_nl10_device implementation
	virtual u8 iface_p2_r() override;
	virtual void iface_p2_w(u8 data) override;
	virtual u8 iface_p5_r() override;
	virtual void iface_p5_w(u8 data) override;
};


// ======================> star_nl10_parallel_device

class star_nl10_parallel_device : public star_nl10_device, public device_centronics_peripheral_interface
{
public:
	// construction/destruction
	star_nl10_parallel_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	// device_t implementation
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset_after_children() override ATTR_COLD;

	// device_centronics_peripheral_interface implementation
	virtual void input_strobe(int state) override;
	virtual void input_data0(int state) override { set_data(0, state); }
	virtual void input_data1(int state) override { set_data(1, state); }
	virtual void input_data2(int state) override { set_data(2, state); }
	virtual void input_data3(int state) override { set_data(3, state); }
	virtual void input_data4(int state) override { set_data(4, state); }
	virtual void input_data5(int state) override { set_data(5, state); }
	virtual void input_data6(int state) override { set_data(6, state); }
	virtual void input_data7(int state) override { set_data(7, state); }
	virtual void input_init(int state) override;

	// star_nl10_device implementation
	virtual u8 iface_p2_r() override;
	virtual void iface_p2_w(u8 data) override;
	virtual u8 iface_p5_r() override;
	virtual void iface_p5_w(u8 data) override;

private:
	u8 m_p24;
	u8 m_data;
	u8 m_latch;
	u8 m_strobe;
	u8 m_full;
	u8 m_busy;
	u8 m_ack;

	void set_data(int bit, int state) { m_data = (m_data & ~(1 << bit)) | (state ? 1 << bit : 0); }
	void update_busy();

	u8 latch_r();
	void latch_w(u8 data);

	void parallel_map(address_map &map) ATTR_COLD;
};


// device type definitions
DECLARE_DEVICE_TYPE(STAR_NL10_COMMODORE, star_nl10_commodore_device)
DECLARE_DEVICE_TYPE(STAR_NL10_PARALLEL, star_nl10_parallel_device)


#endif // MAME_BUS_CBMIEC_NL10_H
