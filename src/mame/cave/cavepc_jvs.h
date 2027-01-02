// license:BSD-3-Clause
// copyright-holders:
// Cave CV2000XP Rev. 2.0 cabinet I/O (serial high-level emulation)
// Only the features needed by Deathsmiles II have been implemented.

#ifndef MAME_CAVE_CAVEPC_JVS_H
#define MAME_CAVE_CAVEPC_JVS_H

#pragma once

class cavepc_jvs_device : public device_t
{
public:
	static constexpr feature_type imperfect_features() { return feature::CONTROLS; }

	cavepc_jvs_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto switches() { return m_switches.bind(); }
	DECLARE_INPUT_CHANGED_MEMBER(coin_changed);
	void serial_reset(int state);
	void dtr_w(int state);
	void write(u8 data);
	u32 read(u8 *data, u32 length);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void report(u8 code, u8 hi, u8 lo);
	void sample_switches();

	u32 m_serial_count;
	devcb_read32 m_switches;
	u8 m_command_bytes;
	u8 m_request[69];
	u8 m_reply[16];
	u8 m_reply_length;
	u8 m_reply_pos;
	u16 m_coin_count = 0; // pending coin events
	bool m_coin_active;
	bool m_reporting;
	attotime m_next_sample;
};

DECLARE_DEVICE_TYPE(CAVEPC_JVS, cavepc_jvs_device)

#endif // MAME_CAVE_CAVEPC_JVS_H
