// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Analog telephone line

***************************************************************************/

#include "emu.h"
#include "phoneline.h"

#include "exchange.h"
#include "v51.h"


DEFINE_DEVICE_TYPE(PHONELINE, phoneline_device, "phoneline", "Analog telephone line")


namespace {

constexpr uint32_t SAMPLE_RATE = 48'000;

// TEA1064A data sheet, March 1994, page 13 and table 1
constexpr double FEED_VOLTAGE = 48.0;
constexpr double FEED_RESISTANCE = 600.0;
constexpr double CABLE_RESISTANCE = 176.0; // for each km
constexpr double CABLE_LOSS_DB = 1.2;

INPUT_PORTS_START( phoneline )
	PORT_START("LENGTH")
	PORT_CONFNAME(0x07, 0x00, "Line length")
	PORT_CONFSETTING(   0x00, "0 km")
	PORT_CONFSETTING(   0x01, "1 km")
	PORT_CONFSETTING(   0x02, "2 km")
	PORT_CONFSETTING(   0x03, "3 km")
	PORT_CONFSETTING(   0x04, "4 km")
	PORT_CONFSETTING(   0x05, "5 km")
INPUT_PORTS_END

} // anonymous namespace


device_phoneline_interface::device_phoneline_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "phoneline"),
	m_line(dynamic_cast<phoneline_device *>(device.owner()))
{
}


void device_phoneline_interface::route_audio()
{
	// not in a slot when the device type is validated
	if (!m_line)
		return;

	device_sound_interface &sound = dynamic_cast<device_sound_interface &>(device());
	m_line->add_route(0, sound, 1.0, 0);
	sound.add_route(0, *m_line, 1.0, 1);
}


phoneline_device::phoneline_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, PHONELINE, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	device_single_card_slot_interface<device_phoneline_interface>(mconfig, *this),
	m_ring_cb(*this),
	m_polarity_cb(*this),
	m_charge_cb(*this),
	m_length(*this, "LENGTH"),
	m_loop(false)
{
}

ioport_constructor phoneline_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(phoneline);
}

double phoneline_device::feed_voltage() const
{
	return FEED_VOLTAGE;
}

double phoneline_device::feed_resistance() const
{
	return FEED_RESISTANCE + m_length->read() * CABLE_RESISTANCE;
}

void phoneline_device::device_start()
{
	m_card = get_card_device();

	// one stream for each direction
	for (sound_stream *&stream : m_streams)
		stream = stream_alloc(1, 1, SAMPLE_RATE);

	save_item(NAME(m_loop));
}

void phoneline_device::sound_stream_update(sound_stream &stream)
{
	const double gain = m_loop ? pow(10.0, m_length->read() * CABLE_LOSS_DB / -20.0) : 0.0;
	for (int i = 0; i < stream.samples(); i++)
		stream.put(0, i, stream.get(0, i) * gain);
}

void phoneline_device::loop_w(int state)
{
	if (state != m_loop)
	{
		for (sound_stream *stream : m_streams)
			stream->update();
		m_loop = state;
		if (m_card)
			m_card->line_loop(state);
	}
}

void phoneline_devices(device_slot_interface &device)
{
	device.option_add("exchange", PHONELINE_EXCHANGE);
	device.option_add("v51", PHONELINE_V51);
}
