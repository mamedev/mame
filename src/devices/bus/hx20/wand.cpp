// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson H00BR bar code wand

    Hand-held wand for the HX-20 bar code reader port. It sends the
    bars it sees as a raw level (1 = black, 0 = white); decoding is
    done by the Epson bar code software running on the HX-20.

    Entering a code in the barcode reader menu swipes that label
    while the wand is powered.

    TODO:
    - module width (EAN nominal 0.33 mm) and swipe speeds are estimates

**********************************************************************/

#include "emu.h"
#include "wand.h"

#include <algorithm>
#include <iterator>


namespace {

constexpr double MODULE_WIDTH = 0.33; // mm

constexpr double SWIPE_SPEED[] = { 25.0, 76.0, 150.0, 250.0, 500.0, 760.0, 1500.0 }; // mm/s

} // anonymous namespace


DEFINE_DEVICE_TYPE(HX20_WAND, hx20_wand_device, "hx20_wand", "Epson H00BR bar code wand")


static INPUT_PORTS_START( hx20_wand )
	PORT_START("CONFIG")
	PORT_CONFNAME( 0x07, 0x03, "Swipe Speed" )
	PORT_CONFSETTING(    0x00, "25 mm/s" )
	PORT_CONFSETTING(    0x01, "76 mm/s" )
	PORT_CONFSETTING(    0x02, "150 mm/s" )
	PORT_CONFSETTING(    0x03, "250 mm/s" )
	PORT_CONFSETTING(    0x04, "500 mm/s" )
	PORT_CONFSETTING(    0x05, "760 mm/s" )
	PORT_CONFSETTING(    0x06, "1500 mm/s" )
	PORT_CONFNAME( 0x08, 0x00, "Swipe Direction" )
	PORT_CONFSETTING(    0x00, "Left to Right" )
	PORT_CONFSETTING(    0x08, "Right to Left" )
INPUT_PORTS_END

ioport_constructor hx20_wand_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( hx20_wand );
}


void hx20_wand_device::device_add_mconfig(machine_config &config)
{
	BARCODE_READER(config, m_reader);
}


hx20_wand_device::hx20_wand_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_WAND, tag, owner, clock),
	device_hx20_bcr_interface(mconfig, *this),
	m_reader(*this, "reader"),
	m_config(*this, "CONFIG"),
	m_poll_timer(nullptr),
	m_run_timer(nullptr),
	m_power(0),
	m_data(0),
	m_scanning(false),
	m_length(0),
	m_pos(0)
{
}


void hx20_wand_device::device_start()
{
	m_poll_timer = timer_alloc(FUNC(hx20_wand_device::poll_tick), this);
	m_run_timer = timer_alloc(FUNC(hx20_wand_device::run_tick), this);

	std::fill(std::begin(m_pixels), std::end(m_pixels), 0);

	save_item(NAME(m_power));
	save_item(NAME(m_data));
	save_item(NAME(m_scanning));
	save_item(NAME(m_pixels));
	save_item(NAME(m_length));
	save_item(NAME(m_pos));
}


void hx20_wand_device::output(int state)
{
	if (m_data != state)
	{
		m_data = state;
		m_slot->data_w(state);
	}
}


void hx20_wand_device::power_w(int state)
{
	if (m_power == state)
		return;

	m_power = state;

	if (m_power)
	{
		output(1);
		m_poll_timer->adjust(attotime::from_msec(20), 0, attotime::from_msec(20));
	}
	else
	{
		m_poll_timer->adjust(attotime::never);
		m_run_timer->adjust(attotime::never);
		m_scanning = false;
		output(0);
	}
}


TIMER_CALLBACK_MEMBER(hx20_wand_device::poll_tick)
{
	if (!m_scanning && m_reader->get_pending_code())
		start_scan();
}


void hx20_wand_device::start_scan()
{
	m_length = 0;

	while (m_reader->get_pending_code())
	{
		int const pixel = m_reader->read_pixel();

		if (m_reader->get_pending_code() && m_length < std::size(m_pixels))
			m_pixels[m_length++] = pixel;
	}

	if (BIT(m_config->read(), 3))
		std::reverse(m_pixels, m_pixels + m_length);

	m_scanning = true;
	m_pos = 0;
	run_tick(0);
}


TIMER_CALLBACK_MEMBER(hx20_wand_device::run_tick)
{
	if (m_pos >= m_length)
	{
		m_scanning = false;
		output(1);
		return;
	}

	uint8_t const pixel = m_pixels[m_pos];
	uint32_t modules = 0;

	while (m_pos < m_length && m_pixels[m_pos] == pixel)
	{
		m_pos++;
		modules++;
	}

	// bar code reader pixels are 0 for black
	output(!pixel);

	double const speed = SWIPE_SPEED[std::min<uint32_t>(m_config->read() & 0x07, std::size(SWIPE_SPEED) - 1)];
	m_run_timer->adjust(attotime::from_double(modules * MODULE_WIDTH / speed));
}
