// license:BSD-3-Clause
// copyright-holders:R. Belmont
/***************************************************************************

    Kawai R-100 PCM generator
    Mitsubishi M60009-0104 (AGU) and M60009-0103 (DGU)
    Emulation by R. Belmont

    TODO: level and pan laws and rounding are not verified, but sound reasonable
          vs. real hardware recordings

***************************************************************************/

#include "emu.h"
#include "m60009.h"

#include <algorithm>
#include <cmath>


DEFINE_DEVICE_TYPE(M60009, m60009_device, "m60009", "Kawai M60009 AGU/DGU")

m60009_device::m60009_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, M60009, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_rom(*this, DEVICE_SELF)
	, m_stream(nullptr)
	, m_linear{}
	, m_gain{}
{
}

void m60009_device::device_start()
{
	m_stream = stream_alloc(0, 10, clock() / 160); // ten 16-clock slots per sample

	// samples are a sign bit and an 11-bit logarithmic magnitude
	for (int i = 0; i < 0x800; i++)
	{
		m_linear[i] = i ? std::lround(std::exp2(i / 128.0 - 1.0)) : 0;
		m_linear[i | 0x800] = -m_linear[i];
	}

	m_gain[0] = 0;
	for (int i = 1; i < 0x80; i++)
	{
		m_gain[i] = std::exp2((i - 127) / 16.0f);
	}

	save_item(STRUCT_MEMBER(m_voice, control));
	save_item(STRUCT_MEMBER(m_voice, start));
	save_item(STRUCT_MEMBER(m_voice, end));
	save_item(STRUCT_MEMBER(m_voice, level));
	save_item(STRUCT_MEMBER(m_voice, step));
	save_item(STRUCT_MEMBER(m_voice, position));
}

void m60009_device::device_reset()
{
	for (auto &voice : m_voice)
	{
		voice = voice_t();
	}
}

void m60009_device::write(offs_t offset, u8 data)
{
	m_stream->update();
	voice_t &voice = m_voice[BIT(offset, 3, 3)];

	switch (offset & 7)
	{
		case 0:
			// a voice starts on the rising edge of bit 0
			if (BIT(data, 0) && !BIT(voice.control, 0))
			{
				voice.position = u32(voice.start) << 22;
			}
			voice.control = data;
			break;

		case 1:
			voice.start = data;
			break;

		case 2:
			voice.end = data;
			break;

		case 3:
			voice.level = data & 0x7f;
			break;

		case 4:
			voice.step = (voice.step & 0xff00) | data;
			break;

		case 5:
			voice.step = (voice.step & 0x00ff) | (data << 8);
			break;

		case 6:
			// Always written with the channel number shifted left by 3 bits (?)
			break;

		case 7:
			// Written once at power-on with $ff.  Enable?  Clear?
			for (auto &v : m_voice)
			{
				v.control = 0;
			}
			break;
	}
}

void m60009_device::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < stream.samples(); i++)
	{
		float left = 0, right = 0;
		for (int ch = 0; ch < 8; ch++)
		{
			voice_t &voice = m_voice[ch];
			if (!BIT(voice.control, 0))
			{
				continue;
			}

			// 18.12 fixed point word address
			const u16 raw = m_rom[voice.position >> 12] & 0xfff;
			const float sample = m_linear[raw] * m_gain[voice.level] / 16.0f;

			if (BIT(voice.control, 2))
			{
				stream.put_int(ch, i, std::lround(sample), 2048);
			}

			if (BIT(voice.control, 3))
			{
				const int pan = std::max<int>(1, BIT(voice.control, 4, 4)) - 8;
				left += sample * std::min(7, 7 - pan) / 7;
				right += sample * std::min(7, 7 + pan) / 7;
			}

			voice.position += voice.step;

			// an end page of 0 is the end of the ROM
			if ((voice.position >> 22) >= (voice.end ? voice.end : 0x100))
			{
				voice.control &= ~1;
			}
		}

		stream.put_int_clamp(8, i, std::lround(left * 0.5f), 2048);
		stream.put_int_clamp(9, i, std::lround(right * 0.5f), 2048);
	}
}
