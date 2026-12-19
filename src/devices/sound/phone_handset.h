// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Frequency response of a telephone handset

***************************************************************************/
#ifndef MAME_SOUND_PHONE_HANDSET_H
#define MAME_SOUND_PHONE_HANDSET_H

#pragma once


class phone_handset_device_base : public device_t, public device_sound_interface
{
protected:
	phone_handset_device_base(
			const machine_config &mconfig,
			device_type type,
			const char *tag,
			device_t *owner,
			uint32_t clock,
			bool receive);

	// device_t implementation
	virtual void device_start() override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	static constexpr uint32_t TAPS = 255;

	double gain(double frequency) const;

	bool const m_receive;

	double m_coefficients[TAPS];
	double m_history[TAPS];
	uint32_t m_position;
};

// microphone
class phone_send_device : public phone_handset_device_base
{
public:
	phone_send_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

// earpiece
class phone_receive_device : public phone_handset_device_base
{
public:
	phone_receive_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
};

DECLARE_DEVICE_TYPE(PHONE_SEND, phone_send_device)
DECLARE_DEVICE_TYPE(PHONE_RECEIVE, phone_receive_device)

#endif // MAME_SOUND_PHONE_HANDSET_H
