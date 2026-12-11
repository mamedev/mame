// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 microcassette drive

    Commands are shifted MSB first into an instruction register on
    the rising edge of CLK while the motor power (PWSW) is off. The
    register bits drive the capstan and head motor transistors.

    The tape counter is a photo-reflector on the take-up reel, so the
    count rate depends on how much tape is on the reel.

    TODO:
    - hub radius, tape thickness, counter marks, wind speed and head
      cam travel time are estimates

**********************************************************************/

#include "emu.h"
#include "mcass.h"

#include <algorithm>
#include <cmath>
#include <numbers>


DEFINE_DEVICE_TYPE(HX20_MCASS, hx20_mcass_device, "hx20_mcass", "Epson HX-20 microcassette drive")


namespace {

constexpr double PLAY_SPEED = 2.4;          // cm/s
constexpr double TAPE_LENGTH = 2160.0;      // cm, MC-30 side
constexpr double HUB_RADIUS = 0.5;          // cm
constexpr double TAPE_THICKNESS = 0.0012;   // cm
constexpr double COUNTER_EDGES = 4.0;       // per take-up reel revolution
constexpr double WIND_SPEED = 7.5;          // driving reel revolutions per second
constexpr double HEAD_TRAVEL = 0.3;         // s

double reel_radius(double length)
{
	using std::numbers::pi;

	return std::sqrt(HUB_RADIUS * HUB_RADIUS + length * TAPE_THICKNESS / pi);
}

double reel_length(double radius)
{
	using std::numbers::pi;

	return pi * (radius * radius - HUB_RADIUS * HUB_RADIUS) / TAPE_THICKNESS;
}

} // anonymous namespace


void hx20_mcass_device::device_add_mconfig(machine_config &config)
{
	CASSETTE(config, m_cassette);
	m_cassette->set_default_state(CASSETTE_STOPPED | CASSETTE_MOTOR_DISABLED | CASSETTE_SPEAKER_MUTED);
	m_cassette->set_interface("hx20_mcass");
}


hx20_mcass_device::hx20_mcass_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_MCASS, tag, owner, clock),
	device_hx20_pac_interface(mconfig, *this),
	m_cassette(*this, "cassette"),
	m_read_timer(nullptr),
	m_cmd(0),
	m_clk(0),
	m_cmmnd(0),
	m_pwsw(0),
	m_wd(0),
	m_rd(0),
	m_active(false),
	m_rec(false),
	m_pos(0.0),
	m_cam(0.0)
{
}


void hx20_mcass_device::device_start()
{
	m_read_timer = timer_alloc(FUNC(hx20_mcass_device::read_tick), this);
	m_time = machine().time();

	save_item(NAME(m_cmd));
	save_item(NAME(m_clk));
	save_item(NAME(m_cmmnd));
	save_item(NAME(m_pwsw));
	save_item(NAME(m_wd));
	save_item(NAME(m_rd));
	save_item(NAME(m_active));
	save_item(NAME(m_rec));
	save_item(NAME(m_pos));
	save_item(NAME(m_cam));
	save_item(NAME(m_time));
}


bool hx20_mcass_device::tape_in() const
{
	return m_cassette->exists();
}


int hx20_mcass_device::we() const
{
	return tape_in() && !m_cassette->is_readonly();
}


int hx20_mcass_device::capstan() const
{
	if (!m_pwsw)
		return CAPSTAN_STOP;

	if (BIT(m_cmd, 3))
		return BIT(m_cmd, 4) ? CAPSTAN_STOP : CAPSTAN_REW;

	if (BIT(m_cmd, 0))
		return BIT(m_cmd, 4) ? CAPSTAN_FF : CAPSTAN_PLAY;

	return CAPSTAN_STOP;
}


int hx20_mcass_device::cnt() const
{
	double const turns = (reel_radius(m_pos) - HUB_RADIUS) / TAPE_THICKNESS;

	return int(std::floor(turns * COUNTER_EDGES)) & 1;
}


void hx20_mcass_device::advance()
{
	attotime const now = machine().time();
	double const dt = (now - m_time).as_double();
	m_time = now;

	if (!m_pwsw)
		return;

	if (BIT(m_cmd, 5) && !BIT(m_cmd, 6))
		m_cam = std::fmod(m_cam + dt / (2.0 * HEAD_TRAVEL), 1.0);

	if (!tape_in())
		return;

	double const wind = WIND_SPEED * dt * TAPE_THICKNESS;

	switch (capstan())
	{
	case CAPSTAN_PLAY:
		m_pos = std::min(m_pos + PLAY_SPEED * dt, TAPE_LENGTH);
		break;

	case CAPSTAN_FF:
		m_pos = std::min(reel_length(reel_radius(m_pos) + wind), TAPE_LENGTH);
		break;

	case CAPSTAN_REW:
		m_pos = std::max(TAPE_LENGTH - reel_length(reel_radius(TAPE_LENGTH - m_pos) + wind), 0.0);
		break;
	}
}


void hx20_mcass_device::update_transport()
{
	bool const active = (capstan() == CAPSTAN_PLAY) && tape_in() && (m_pos < TAPE_LENGTH);
	bool const rec = active && BIT(m_cmd, 7);

	if (active == m_active && rec == m_rec)
		return;

	m_cassette->change_state(CASSETTE_STOPPED | CASSETTE_MOTOR_DISABLED, CASSETTE_MASK_UISTATE | CASSETTE_MASK_MOTOR);

	m_active = active;
	m_rec = rec;

	if (m_active)
	{
		double const time = m_pos / PLAY_SPEED;
		double const length = m_cassette->get_length();

		if (m_rec && (time > length))
			m_cassette->get_image()->put_sample(0, length, time - length, 0);

		m_cassette->seek(time, SEEK_SET);
		m_cassette->change_state((m_rec ? CASSETTE_RECORD : CASSETTE_PLAY) | CASSETTE_MOTOR_ENABLED, CASSETTE_MASK_UISTATE | CASSETTE_MASK_MOTOR);

		if (m_rec)
			m_cassette->output(m_wd ? 1.0 : -1.0);

		m_read_timer->adjust(attotime::zero, 0, attotime::from_hz(50'000));
	}
	else
	{
		m_read_timer->adjust(attotime::never);
	}

	read_tick(0);
}


TIMER_CALLBACK_MEMBER(hx20_mcass_device::read_tick)
{
	advance();

	if (m_active && (m_pos >= TAPE_LENGTH))
	{
		update_transport();
		return;
	}

	int rd = 0;

	if (m_active && !m_rec && hsw() && (m_pos / PLAY_SPEED < m_cassette->get_length()))
		rd = m_cassette->input() < 0.0;

	if (m_rd != rd)
	{
		m_rd = rd;

		if (!m_clk)
			m_slot->si1_w(m_rd);
	}
}


void hx20_mcass_device::so1_w(int state)
{
	m_wd = state;

	if (m_rec)
		m_cassette->output(m_wd ? 1.0 : -1.0);
}


void hx20_mcass_device::sio2_w(int state)
{
	if (m_clk == state)
		return;

	advance();

	if (state)
		m_cmd = (m_cmd << 1) | m_cmmnd;

	m_clk = state;

	update_transport();
}


void hx20_mcass_device::sio3_w(int state)
{
	m_cmmnd = state;
}


void hx20_mcass_device::sio4_w(int state)
{
	if (m_pwsw == state)
		return;

	advance();

	m_pwsw = state;

	update_transport();
}


int hx20_mcass_device::mi1_r()
{
	if (!m_pwsw)
		return tape_in();

	if (!machine().side_effects_disabled())
		advance();

	return cnt();
}


int hx20_mcass_device::si1_r()
{
	return m_clk ? we() : m_rd;
}


int hx20_mcass_device::sio1_r()
{
	if (!machine().side_effects_disabled())
		advance();

	if (m_clk)
		return hsw();

	return m_pwsw ? cnt() : 0;
}
