// license:BSD-3-Clause
// copyright-holders:R. Belmont
#ifndef MAME_KAWAI_M60009_H
#define MAME_KAWAI_M60009_H

#pragma once

class m60009_device : public device_t, public device_sound_interface
{
public:
	m60009_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void write(offs_t offset, u8 data);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	struct voice_t
	{
		u8 control = 0;
		u8 start = 0;
		u8 end = 0;
		u8 level = 0;
		u16 step = 0;
		u32 position = 0;
	};

	required_region_ptr<u16> m_rom;
	sound_stream *m_stream;
	voice_t m_voice[8];
	s16 m_linear[0x1000];
	float m_gain[0x80];
};

DECLARE_DEVICE_TYPE(M60009, m60009_device)

#endif // MAME_KAWAI_M60009_H
