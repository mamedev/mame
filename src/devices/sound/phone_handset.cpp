// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Frequency response of a telephone handset

    The intermediate reference system of ITU-T P.48 (1988), table 1: the
    nominal sensitivities of the sending and receiving parts of a typical
    telephone. Only the shape is used, 0 dB is the value at 1 kHz.

***************************************************************************/

#include "emu.h"
#include "phone_handset.h"

#include <algorithm>
#include <cmath>
#include <numbers>


DEFINE_DEVICE_TYPE(PHONE_SEND, phone_send_device, "phone_send", "Telephone handset microphone (ITU-T P.48)")
DEFINE_DEVICE_TYPE(PHONE_RECEIVE, phone_receive_device, "phone_receive", "Telephone handset earpiece (ITU-T P.48)")


namespace {

constexpr uint32_t SAMPLE_RATE = 16'000; // the table ends at 8 kHz

struct point
{
	double frequency;
	double send;    // dB V/Pa
	double receive; // dB Pa/V
};

constexpr point IRS[] =
{
	{   100.0, -45.8, -27.5 },
	{   125.0, -36.1, -18.8 },
	{   160.0, -25.6, -10.8 },
	{   200.0, -19.2,  -2.7 },
	{   250.0, -14.3,   2.7 },
	{   300.0, -11.3,   6.4 },
	{   315.0, -10.8,   7.2 },
	{   400.0,  -8.4,   9.9 },
	{   500.0,  -6.9,  11.3 },
	{   600.0,  -6.3,  11.8 },
	{   630.0,  -6.1,  11.9 },
	{   800.0,  -4.9,  12.3 },
	{ 1'000.0,  -3.7,  12.6 },
	{ 1'250.0,  -2.3,  12.5 },
	{ 1'600.0,  -0.6,  13.0 },
	{ 2'000.0,   0.3,  13.1 },
	{ 2'500.0,   1.8,  13.1 },
	{ 3'000.0,   1.5,  12.5 },
	{ 3'150.0,   1.8,  12.6 },
	{ 3'500.0,  -7.3,   3.9 },
	{ 4'000.0, -37.2, -31.6 },
	{ 5'000.0, -52.2, -54.9 },
	{ 6'300.0, -73.6, -67.5 },
	{ 8'000.0, -90.0, -90.0 }
};

} // anonymous namespace


phone_handset_device_base::phone_handset_device_base(
		const machine_config &mconfig,
		device_type type,
		const char *tag,
		device_t *owner,
		uint32_t clock,
		bool receive) :
	device_t(mconfig, type, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	m_receive(receive),
	m_position(0)
{
}

phone_send_device::phone_send_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	phone_handset_device_base(mconfig, PHONE_SEND, tag, owner, clock, false)
{
}

phone_receive_device::phone_receive_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	phone_handset_device_base(mconfig, PHONE_RECEIVE, tag, owner, clock, true)
{
}

double phone_handset_device_base::gain(double frequency) const
{
	// nothing below 100 Hz in the table
	if (frequency < IRS[0].frequency)
		return 0.0;

	const auto sensitivity = m_receive ? &point::receive : &point::send;
	const auto next = std::find_if(std::begin(IRS), std::end(IRS), [frequency] (const point &p) { return p.frequency >= frequency; });
	const auto reference = std::find_if(std::begin(IRS), std::end(IRS), [] (const point &p) { return p.frequency == 1'000.0; });
	double level = (*next).*sensitivity;
	if (next != std::begin(IRS))
	{
		const auto previous = next - 1;
		const double where = log(frequency / previous->frequency) / log(next->frequency / previous->frequency);
		level = (*previous).*sensitivity + where * (level - (*previous).*sensitivity);
	}
	return pow(10.0, (level - (*reference).*sensitivity) / 20.0);
}

void phone_handset_device_base::device_start()
{
	// linear phase filter by frequency sampling
	constexpr int CENTER = TAPS / 2;
	for (int n = 0; n < TAPS; n++)
	{
		double sum = 0.0;
		for (int k = 1; k <= CENTER; k++)
			sum += 2.0 * gain(double(k) * SAMPLE_RATE / TAPS) * cos(2.0 * std::numbers::pi * k * (n - CENTER) / TAPS);
		m_coefficients[n] = sum / TAPS;
	}
	std::fill(std::begin(m_history), std::end(m_history), 0.0);

	stream_alloc(1, 1, SAMPLE_RATE);

	save_item(NAME(m_history));
	save_item(NAME(m_position));
}

void phone_handset_device_base::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < stream.samples(); i++)
	{
		m_history[m_position] = stream.get(0, i);
		double sum = 0.0;
		for (uint32_t tap = 0; tap < TAPS; tap++)
			sum += m_coefficients[tap] * m_history[(m_position + TAPS - tap) % TAPS];
		m_position = (m_position + 1) % TAPS;
		stream.put(0, i, sum);
	}
}
