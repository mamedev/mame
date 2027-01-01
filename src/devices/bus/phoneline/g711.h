// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    ITU-T G.711 A-law

***************************************************************************/
#ifndef MAME_BUS_PHONELINE_G711_H
#define MAME_BUS_PHONELINE_G711_H

#pragma once

#include <algorithm>
#include <cmath>


namespace g711 {

constexpr uint32_t SAMPLE_RATE = 8'000;
constexpr uint8_t SILENCE = 0xd5;

// samples are 1.0 at the peak of a 0 dBm0 sine, the A-law overloads at +3.14 dBm0
constexpr double OVERLOAD = 1.4355;

inline uint8_t alaw_encode(double sample)
{
	const int value = int(std::min(std::abs(sample) / OVERLOAD * 4'096.0, 4'095.0)); // 12 bits
	int segment = 0;
	while ((value >> segment) >= 64)
		segment++;

	const uint8_t code = (value < 32) ? (value >> 1) : (((segment + 1) << 4) | ((value >> (segment + 1)) & 0x0f));
	return (code | ((sample >= 0.0) ? 0x80 : 0x00)) ^ 0x55;
}

inline double alaw_decode(uint8_t data)
{
	data ^= 0x55;
	const int segment = (data >> 4) & 7;
	const int step = data & 0x0f;
	const int value = segment ? (((step << 1) + 33) << (segment - 1)) : ((step << 1) + 1);
	return (BIT(data, 7) ? value : -value) * OVERLOAD / 4'096.0;
}

} // namespace g711

#endif // MAME_BUS_PHONELINE_G711_H
