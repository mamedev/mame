// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  Light pen for the SigmaSoft Interactive Graphics Controller (IGC)

    The light pen uses two signals of the Left input device connector:
      pin 9     data bit 7, the pen switch
      pin 11    active low light pen strobe

    The manual doesn't give the switch's polarity, it's assumed to be active
    low like the joystick switches.

    A joystick on the same connector only uses data bits 0-4, so both can
    be connected at the same time.

****************************************************************************/

#include "emu.h"
#include "igc_lightpen.h"

#include <algorithm>


DECLARE_DEVICE_TYPE_NS(HEATH_IGC_LIGHTPEN, bus::heathzenith::h19, device_igc_lightpen_interface)


namespace bus::heathzenith::h19 {

/**
 * Light pen signals of the IGC's Left input device connector
 */
igc_lightpen_port_device::igc_lightpen_port_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, HEATH_IGC_LIGHTPEN_PORT, tag, owner, clock)
	, device_single_card_slot_interface<device_igc_lightpen_interface>(mconfig, *this)
	, m_screen(*this, finder_base::DUMMY_TAG)
	, m_lpstb_cb(*this)
	, m_card(nullptr)
{
}

void igc_lightpen_port_device::device_start()
{
	m_card = get_card_device();
}

u8 igc_lightpen_port_device::data_r()
{
	return m_card ? m_card->data_r() : 0xff;
}


device_igc_lightpen_interface::device_igc_lightpen_interface(const machine_config &mconfig, device_t &device)
	: device_interface(device, "igclightpen")
	, m_port(dynamic_cast<igc_lightpen_port_device *>(device.owner()))
{
}

u8 device_igc_lightpen_interface::data_r()
{
	return 0xff;
}


namespace {

/**
 * Light pen
 *
 * The pen strobes the IGC when it sees the beam, latching the address of the
 * video memory byte being displayed. The IGC manual doesn't say which light
 * pens were used, this is a generic pen.
 */
class igc_lightpen_device : public device_t, public device_igc_lightpen_interface
{
public:
	igc_lightpen_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// device_igc_lightpen_interface implementation
	virtual u8 data_r() override;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

private:
	// half width, in pixels, of the area the pen sees
	static constexpr int SENSOR_RADIUS = 2;

	// number of lines above and including the beam that the pen sees
	static constexpr int SENSOR_LINES = 3;

	TIMER_CALLBACK_MEMBER(beam_hit);

	void screen_vblank(screen_device &screen, bool vblank_state);
	bool light_detected(int x, int y) const;

	required_ioport m_switch;
	required_ioport m_x;
	required_ioport m_y;

	emu_timer *m_beam_timer;
};

INPUT_PORTS_START( igc_lightpen )
	PORT_START("SWITCH")
	PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("%p Light Pen Switch")

	PORT_START("X")
	PORT_BIT( 0xff, 0x80, IPT_LIGHTGUN_X ) PORT_CROSSHAIR(X, 1.0, 0.0, 0) PORT_SENSITIVITY(50) PORT_KEYDELTA(10)

	PORT_START("Y")
	PORT_BIT( 0xff, 0x80, IPT_LIGHTGUN_Y ) PORT_CROSSHAIR(Y, 1.0, 0.0, 0) PORT_SENSITIVITY(50) PORT_KEYDELTA(10)
INPUT_PORTS_END

igc_lightpen_device::igc_lightpen_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, HEATH_IGC_LIGHTPEN, tag, owner, clock)
	, device_igc_lightpen_interface(mconfig, *this)
	, m_switch(*this, "SWITCH")
	, m_x(*this, "X")
	, m_y(*this, "Y")
	, m_beam_timer(nullptr)
{
}

ioport_constructor igc_lightpen_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(igc_lightpen);
}

void igc_lightpen_device::device_start()
{
	m_beam_timer = timer_alloc(FUNC(igc_lightpen_device::beam_hit), this);

	m_port->screen().register_vblank_callback(vblank_state_delegate(&igc_lightpen_device::screen_vblank, this));
}

u8 igc_lightpen_device::data_r()
{
	return m_switch->read();
}

// Inputs are updated at the start of vertical blanking, so this is where the pen
// will be when the beam next passes it. The crosshair covers the visible picture.
void igc_lightpen_device::screen_vblank(screen_device &screen, bool vblank_state)
{
	if (vblank_state)
	{
		rectangle const &visarea = screen.visible_area();

		int const x = visarea.left() + m_x->read() * visarea.width() / 256;
		int const y = visarea.top() + m_y->read() * visarea.height() / 256;

		m_beam_timer->adjust(screen.time_until_pos(y, x));
	}
}

// true if at least half of the area around the beam that it has drawn is lit
bool igc_lightpen_device::light_detected(int x, int y) const
{
	screen_device &screen = m_port->screen();

	// the CRTC may have changed the visible area since the timer was set
	if (!screen.visible_area().contains(x, y))
	{
		return false;
	}

	// draw the whole line, the CRTC counts a line drawn in two parts as two lines
	screen.update_partial(y);

	rectangle area(x - SENSOR_RADIUS, x + SENSOR_RADIUS, y - SENSOR_LINES + 1, y);
	area &= screen.visible_area();

	int lit = 0;
	int drawn = 0;

	for (int j = area.top(); j <= area.bottom(); j++)
	{
		// the beam hasn't reached the pixels to its right yet
		int const right = (j == y) ? x : area.right();

		for (int i = area.left(); i <= right; i++)
		{
			rgb_t const pix = screen.pixel(i, j);

			if (std::max({ pix.r(), pix.g(), pix.b() }) >= 0x80)
			{
				lit++;
			}

			drawn++;
		}
	}

	return lit * 2 >= drawn;
}

TIMER_CALLBACK_MEMBER(igc_lightpen_device::beam_hit)
{
	screen_device const &screen = m_port->screen();

	if (light_detected(screen.hpos(), screen.vpos()))
	{
		m_port->lpstb_w(0);
		m_port->lpstb_w(1);
	}
}

} // anonymous namespace

} // namespace bus::heathzenith::h19

DEFINE_DEVICE_TYPE(HEATH_IGC_LIGHTPEN_PORT, bus::heathzenith::h19::igc_lightpen_port_device, "heath_igc_lightpen_port", "SigmaSoft IGC light pen connection")
DEFINE_DEVICE_TYPE_PRIVATE(HEATH_IGC_LIGHTPEN, bus::heathzenith::h19::device_igc_lightpen_interface, bus::heathzenith::h19::igc_lightpen_device, "heath_igc_lightpen", "Generic light pen (SigmaSoft IGC)")


namespace bus::heathzenith::h19 {

void igc_lightpen_devices(device_slot_interface &device)
{
	device.option_add("lightpen", HEATH_IGC_LIGHTPEN);
}

} // namespace bus::heathzenith::h19
