// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson Model-160 micro printer mechanism

**********************************************************************/

#include "emu.h"
#include "epson_m160.h"


//**************************************************************************
//  MACROS / CONSTANTS
//**************************************************************************

namespace {

constexpr int STEPS_PER_LINE = 252;
constexpr int DOTS_PER_HEAD = 36;
constexpr int HEADS = 4;
constexpr int FEED_STEP = 200;

constexpr attotime TS_PERIOD = attotime::from_usec(600);
constexpr attotime RS_DELAY = attotime::from_usec(100);
constexpr attotime RS_WIDTH = attotime::from_usec(300);

constexpr int DOT_PX = 2;
constexpr int PAPER_DPI = 154;
constexpr int PAPER_WIDTH = 352;
constexpr int PAPER_HEIGHT = 1700;
constexpr int LEFT_MARGIN = (PAPER_WIDTH - (HEADS * DOTS_PER_HEAD * DOT_PX)) / 2;

} // anonymous namespace



//**************************************************************************
//  DEVICE DEFINITION
//**************************************************************************

DEFINE_DEVICE_TYPE(EPSON_M160, epson_m160_device, "epson_m160", "Epson Model-160 micro printer")


//-------------------------------------------------
//  epson_m160_device - constructor
//-------------------------------------------------

epson_m160_device::epson_m160_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, EPSON_M160, tag, owner, clock),
	m_bitmap_printer(*this, "printer"),
	m_ts_cb(*this),
	m_rs_cb(*this),
	m_ts_timer(nullptr),
	m_rs_timer(nullptr),
	m_motor(0),
	m_brake(0),
	m_running(false),
	m_heads(0),
	m_ts(0),
	m_rs(1),
	m_step(0)
{
}


//-------------------------------------------------
//  device_add_mconfig - add device configuration
//-------------------------------------------------

void epson_m160_device::device_add_mconfig(machine_config &config)
{
	BITMAP_PRINTER(config, m_bitmap_printer, PAPER_WIDTH, PAPER_HEIGHT, PAPER_DPI, PAPER_DPI);
	m_bitmap_printer->set_continuous_feed(true);
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void epson_m160_device::device_start()
{
	m_ts_timer = timer_alloc(FUNC(epson_m160_device::ts_tick), this);
	m_rs_timer = timer_alloc(FUNC(epson_m160_device::rs_tick), this);

	save_item(NAME(m_motor));
	save_item(NAME(m_brake));
	save_item(NAME(m_running));
	save_item(NAME(m_heads));
	save_item(NAME(m_ts));
	save_item(NAME(m_rs));
	save_item(NAME(m_step));
}


//-------------------------------------------------
//  motor_w - motor drive
//-------------------------------------------------

void epson_m160_device::motor_w(int state)
{
	m_motor = state;
	update_motor();
}


//-------------------------------------------------
//  brake_w - motor brake
//-------------------------------------------------

void epson_m160_device::brake_w(int state)
{
	m_brake = state;
	update_motor();
}


//-------------------------------------------------
//  head_w - print solenoid
//-------------------------------------------------

void epson_m160_device::head_w(int head, int state)
{
	if (BIT(m_heads, head) == state)
		return;

	m_heads ^= 1 << head;

	if (state && m_running)
		print_dot(head);
}


//-------------------------------------------------
//  update_motor -
//-------------------------------------------------

void epson_m160_device::update_motor()
{
	bool const running = m_motor && !m_brake;

	if (running == m_running)
		return;

	m_running = running;

	if (running)
		m_ts_timer->adjust(TS_PERIOD, 0, TS_PERIOD);
	else
		m_ts_timer->reset();
}


//-------------------------------------------------
//  ts_tick - timing detector
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(epson_m160_device::ts_tick)
{
	m_step = (m_step + 1) % STEPS_PER_LINE;

	if (m_step == FEED_STEP)
	{
		m_bitmap_printer->setheadpos(m_bitmap_printer->m_xpos, m_bitmap_printer->m_ypos + DOT_PX);
		m_bitmap_printer->check_new_page();
	}

	if (m_step == STEPS_PER_LINE - 1)
		m_rs_timer->adjust(RS_DELAY, 0);

	m_ts = !m_ts;
	m_ts_cb(m_ts);
}


//-------------------------------------------------
//  rs_tick - reset detector
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(epson_m160_device::rs_tick)
{
	m_rs = param;
	m_rs_cb(m_rs);

	if (!param)
		m_rs_timer->adjust(RS_WIDTH, 1);
}


//-------------------------------------------------
//  print_dot - strike one dot with a head at the
//  current carriage position
//-------------------------------------------------

void epson_m160_device::print_dot(int head)
{
	int const dot = (m_step - head) / HEADS;
	if ((m_step < head) || (dot >= DOTS_PER_HEAD))
		return;

	m_bitmap_printer->check_new_page();

	int const x = LEFT_MARGIN + ((head * DOTS_PER_HEAD) + dot) * DOT_PX;
	int const y = m_bitmap_printer->m_ypos;

	for (int dy = 0; dy < DOT_PX; dy++)
		for (int dx = 0; dx < DOT_PX; dx++)
			m_bitmap_printer->draw_pixel(x + dx, y + dy, 0x000000);

	m_bitmap_printer->setheadpos(x, y);
}
