// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi
#ifndef MAME_IGS_PGMPROT_IGS025_IGS028_H
#define MAME_IGS_PGMPROT_IGS025_IGS028_H

#pragma once

class pgm_028_025_state : public pgm_state
{
public:
	pgm_028_025_state(const machine_config &mconfig, device_type type, const char *tag)
		: pgm_state(mconfig, type, tag)
		, m_igs025(*this, "igs025")
		, m_igs028(*this, "igs028")
	{
	}

	void init_olds() ATTR_COLD;

	void pgm_028_025_ol(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<igs025_device> m_igs025;
	required_device<igs028_device> m_igs028;

	u8 m_igs025_port2 = 0;
	u8 m_igs028_ack = 0;

	u8 igs025_port2_r();
	void igs025_port2_w(u8 data);

	u8 source_data_r(u32 region, u8 addr);

	void olds_mem(address_map &map) ATTR_COLD;
};

INPUT_PORTS_EXTERN( olds );

#endif // MAME_IGS_PGMPROT_IGS025_IGS028_H
