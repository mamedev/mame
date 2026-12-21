// license:BSD-3-Clause
// copyright-holders:Mark Garlanger, Paul Galbraith
/***************************************************************************

  Heathkit H-17 Hard-sectored Floppy Disk Controller

  Heath built the same controller for both of its busses:

    H-88-1 - H89 right-hand slot (P506)
    H-8-17 - H8 Benton Harbor bus

  Both run the same 444-19 ROM, so both decode the same four ports and
  present the same registers. Only the way the card connects to the host
  differs, so everything except the bus attachment is here.

****************************************************************************/

#ifndef MAME_BUS_HEATHZENITH_H8X_COMMON_H17_FDC_BASE_H
#define MAME_BUS_HEATHZENITH_H8X_COMMON_H17_FDC_BASE_H

#pragma once

#include "imagedev/floppy.h"
#include "machine/s2350.h"
#include "machine/timer.h"


class heath_h17_fdc_base_device : public device_t
{
public:
	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);

	void side_select_w(int state);

protected:
	heath_h17_fdc_base_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	// Bit 7 of the control port write-enables the controller's 1k of RAM. On
	// the H-88-1 that RAM is on the H89 CPU board, so the bit leaves the card
	// as the P506 FMWE signal. On the H-8-17 the RAM is on the card itself.
	virtual void set_ram_write_enable(int state) = 0;

	// The host bus clock, which the card divides down for the USRT.
	virtual u32 bus_clock() = 0;

	// Reset clears the control port: no drive selected, motor off, RAM
	// write-protected.
	void clear_ctrl();

	void start_tx_clock();
	void reset_rx_separator();

private:
	static constexpr u8 MAX_FLOPPY_DRIVES = 3;

	void ctrl_w(u8 val);
	u8 floppy_status_r();

	static void floppy_formats(format_registration &fr);
	floppy_image_device *selected_floppy(int drive);
	floppy_image_device *first_selected_floppy();
	void set_floppy(floppy_image_device *floppy);
	void step_w(int state);
	void dir_w(int state);
	void set_motor(bool motor_on);
	void schedule_rx_cell();
	void rx_emit_cell();

	void sync_character_received(int state);

	TIMER_CALLBACK_MEMBER(rx_timer_cb);
	TIMER_DEVICE_CALLBACK_MEMBER(tx_timer_cb);

	required_device<s2350_device> m_s2350;
	required_device_array<floppy_connector, MAX_FLOPPY_DRIVES> m_floppies;
	required_device<timer_device> m_tx_timer;
	emu_timer *m_rx_timer;

	attotime m_rx_cell_start;
	attotime m_rx_scan;
	bool     m_rx_have_clock;
	bool     m_rx_data;

	bool m_motor_on;
	bool m_write_gate;
	bool m_sync_char_received; // the sync latch, bit 3 of the floppy status port
	u8   m_side;
	u8   m_drive_select; // one bit for each drive, bit 0 = drive 0
	bool m_step;         // the step bit of the control port

	// The first selected drive, which supplies the read data and status.
	// It is not saved; device_post_load() finds it again from m_drive_select.
	floppy_image_device *m_floppy;

	/// write bit control port
	static constexpr u8 CTRL_WRITE_GATE       = 0;
	static constexpr u8 CTRL_DRIVE_SELECT_0   = 1;
	static constexpr u8 CTRL_DRIVE_SELECT_1   = 2;
	static constexpr u8 CTRL_DRIVE_SELECT_2   = 3;
	static constexpr u8 CTRL_MOTOR_ON         = 4; // Controls all the drives
	static constexpr u8 CTRL_DIRECTION        = 5; // (0 = out)
	static constexpr u8 CTRL_STEP_COMMAND     = 6; // (Active high)
	static constexpr u8 CTRL_WRITE_ENABLE_RAM = 7; // 0 - write protected

	// USRT clock is the 2 MHz bus clock divided by 16, so the board only reads
	// and writes the disk correctly with a 2.048 MHz bus clock.
	static constexpr u32 USRT_CLOCK_DIVIDER = 16;

	u32 usrt_clock() { return bus_clock() / USRT_CLOCK_DIVIDER; }

	// A bit cell holds an FM clock half-cell followed by a data half-cell.
	attotime fm_cell_time() { return attotime::from_hz(usrt_clock() * 2); }
	attotime fm_bit_time()  { return attotime::from_hz(usrt_clock()); }
};

#endif // MAME_BUS_HEATHZENITH_H8X_COMMON_H17_FDC_BASE_H
