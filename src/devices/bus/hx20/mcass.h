// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 microcassette drive

**********************************************************************/

#ifndef MAME_BUS_HX20_MCASS_H
#define MAME_BUS_HX20_MCASS_H

#pragma once

#include "pac.h"

#include "imagedev/cassette.h"


class hx20_mcass_device : public device_t, public device_hx20_pac_interface
{
public:
	hx20_mcass_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// device_hx20_pac_interface implementation
	virtual void so1_w(int state) override;
	virtual void sio2_w(int state) override;
	virtual void sio3_w(int state) override;
	virtual void sio4_w(int state) override;

	virtual int mi1_r() override;
	virtual int si1_r() override;
	virtual int sio1_r() override;

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

private:
	enum
	{
		CAPSTAN_STOP = 0,
		CAPSTAN_PLAY,
		CAPSTAN_FF,
		CAPSTAN_REW
	};

	required_device<cassette_image_device> m_cassette;
	emu_timer *m_read_timer;

	uint8_t m_cmd;
	uint8_t m_clk;
	uint8_t m_cmmnd;
	uint8_t m_pwsw;
	uint8_t m_wd;
	uint8_t m_rd;
	bool m_active;
	bool m_rec;
	double m_pos;
	double m_cam;
	attotime m_time;

	TIMER_CALLBACK_MEMBER(read_tick);

	bool tape_in() const;
	int capstan() const;
	bool hsw() const { return m_cam >= 0.5; }
	int cnt() const;
	int we() const;
	void advance();
	void update_transport();
};


DECLARE_DEVICE_TYPE(HX20_MCASS, hx20_mcass_device)

#endif // MAME_BUS_HX20_MCASS_H
