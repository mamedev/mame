// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
/*********************************************************************

    Apple IWM floppy disk controller

*********************************************************************/
#ifndef MAME_MACHINE_IWM_H
#define MAME_MACHINE_IWM_H

#pragma once

#include "applefdintf.h"


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************


class iwm_device: public applefdintf_device
{
public:
	// construction/destruction
	iwm_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, uint32_t q3_clock = 0);
	iwm_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, XTAL q3_clock) :
		iwm_device(mconfig, tag, owner, clock, q3_clock.value()) {}

	// optional Q3 from the host, for a machine where it is not a steady clock:
	// the number of clocks up to a time, and the time the count first reaches a number
	// (q3_clock must still be set, it is what enables the Q3 time base)
	using q3_count_delegate = device_delegate<u64 (const attotime &tm)>;
	using q3_time_delegate = device_delegate<attotime (u64 clocks)>;

	template <typename... T> void set_q3_count(T &&... args) { m_q3_count.set(std::forward<T>(args)...); }
	template <typename... T> void set_q3_time(T &&... args) { m_q3_time.set(std::forward<T>(args)...); }

	virtual u8 read(offs_t offset) override;
	virtual void write(offs_t offset, u8 data) override;

	virtual void set_floppy(floppy_image_device *floppy) override;
	virtual floppy_image_device *get_floppy() const override;

	virtual void sync() override;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	TIMER_CALLBACK_MEMBER(update_timer_tick);

private:
	enum {
		MODE_IDLE,
		MODE_ACTIVE, MODE_DELAY, // m_active modes
		MODE_READ, MODE_WRITE    // m_rw modes
	};

	// state machine states
	enum {
		S_IDLE,
		SR_WINDOW_EDGE_0,
		SR_WINDOW_EDGE_1,
		SW_WINDOW_LOAD,
		SW_WINDOW_MIDDLE,
		SW_WINDOW_END,
		SW_UNDERRUN,
	};

	q3_count_delegate m_q3_count;
	q3_time_delegate m_q3_time;

	floppy_image_device *m_floppy;
	emu_timer *m_timer;
	u64 m_last_sync, m_next_state_change, m_sync_update, m_async_update;
	u32 m_q3_clock;
	int m_active, m_rw, m_rw_state;
	u8 m_data, m_whd, m_mode, m_status, m_control, m_rw_bit_count;
	u8 m_rsh, m_wsh;
	u8 m_devsel;
	bool m_q3_clock_active;

	void control(int offset, u8 data);
	u64 time_to_cycles(const attotime &tm) const;
	attotime cycles_to_time(u64 cycles) const;

	void mode_w(u8 data);
	void data_w(u8 data);

	u64 window_size() const;
	u64 half_window_size() const;
	u64 read_register_update_delay() const;
	inline bool is_sync() const;
	void write_clock_start();
	void write_clock_stop();
};

DECLARE_DEVICE_TYPE(IWM, iwm_device)

#endif  /* MAME_MACHINE_IWM_H */
