// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote
#ifndef MAME_GAELCO_GAELCO_DS5002FP_HLE_H
#define MAME_GAELCO_GAELCO_DS5002FP_HLE_H

#pragma once

#include "machine/nvram.h"

#include <optional>


class gaelco_alighunt_hle_device : public device_t, public device_memory_interface
{
public:
	gaelco_alighunt_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// for scripts taken from another version of the 68000 program
	void set_address_offset(s32 offset) { m_address_offset = offset; }
	void set_checksum(u16 checksum) { m_checksum = checksum; }

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override ATTR_COLD;

private:
	enum : u8
	{
		PHASE_HANDSHAKE,
		PHASE_CHECKSUM,
		PHASE_RESTORE,
		PHASE_POLL,
		PHASE_FRAME,
		PHASE_COUNTDOWN,
		PHASE_SCRIPT,
		PHASE_STATUS,
		PHASE_ANSWER,
		PHASE_COMMAND,
		PHASE_SPECIAL,
		PHASE_CALL,
		PHASE_STOP,
		PHASE_SEARCH,
		PHASE_SPAWN,
		PHASE_COMMAND_END,
		PHASE_END,
		PHASE_SET_DELAY,
		PHASE_STORE_CHECK,
		PHASE_STORE,
		PHASE_HALTED
	};

	TIMER_CALLBACK_MEMBER(tick);
	void next(u8 phase, u32 cycles);

	u8 xdata_r(u16 offset);
	u16 xdata_word_r(u16 offset);
	void host_address_w(offs_t offset, u16 source);
	void clear_busy();

	void handshake();
	void checksum();
	void restore_scores();
	void poll();
	void frame();
	void countdown();
	void script();
	void status();
	void answer();
	void command();
	void special();
	void call();
	void stop();
	void search();
	void spawn();
	void command_end();
	void end_script();
	void set_delay();
	void store_check();
	void store_scores();
	u8 scores_sum() const;

	address_space_config const m_hostmem_config;
	required_region_ptr<u8> m_sram;
	required_device<nvram_device> m_nvram;
	memory_access<16, 0, 0, ENDIANNESS_BIG>::specific m_hostmem;
	emu_timer *m_timer;
	s32 m_address_offset;
	std::optional<u16> m_checksum;
	u32 m_checksum_cycles;
	u8 m_scores[0x21]; // SRAM 0x7000-0x7020
	u8 m_phase;
	u8 m_frames;
	u8 m_flags;
	u8 m_script;
	u16 m_base; // start of the current script, from the scripts table
	u16 m_command;
	u8 m_slot;
	u16 m_wait;
};

DECLARE_DEVICE_TYPE(GAELCO_ALIGHUNT_HLE, gaelco_alighunt_hle_device)

#endif // MAME_GAELCO_GAELCO_DS5002FP_HLE_H
