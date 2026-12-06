// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Analog telephone line

    The slot belongs to the telephone, the card is what the pair of wires
    leads to: an exchange, or an extension of a PBX. Audio goes both ways,
    1.0 is the peak of a sine of 0 dBm0. Loop state, polarity, ringing
    current and charge pulses are events.

    The cable between them is 0.5 mm twisted pair, 176 ohm and 1.2 dB for each
    km, the length is in Machine Configuration. The feed is 48 V through 600
    ohm. Both are the figures of the TEA1064A data sheet.

    Inputs:  0 from the telephone, 1 from the card
    Outputs: 0 to the card, 1 to the telephone

***************************************************************************/
#ifndef MAME_BUS_PHONELINE_PHONELINE_H
#define MAME_BUS_PHONELINE_PHONELINE_H

#pragma once


class device_phoneline_interface;

class phoneline_device :
		public device_t,
		public device_sound_interface,
		public device_single_card_slot_interface<device_phoneline_interface>
{
public:
	template <typename T>
	phoneline_device(const machine_config &mconfig, const char *tag, device_t *owner, T &&opts, const char *dflt)
		: phoneline_device(mconfig, tag, owner, 0U)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}
	phoneline_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// from the line
	auto ring_callback() { return m_ring_cb.bind(); }
	auto polarity_callback() { return m_polarity_cb.bind(); } // 1 = reversed

	auto charge_callback() { return m_charge_cb.bind(); }     // frequency in Hz, 0 = no pulse

	// to the line
	void loop_w(int state); // 1 = loop closed

	// direct current, open circuit voltage and resistance in ohm
	double feed_voltage() const;
	double feed_resistance() const;

	// for the card
	void ring(int state) { m_ring_cb(state); }
	void polarity(int state) { m_polarity_cb(state); }
	void charge(uint32_t frequency) { m_charge_cb(frequency); }

protected:
	// device_t implementation
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	devcb_write_line m_ring_cb;
	devcb_write_line m_polarity_cb;
	devcb_write32 m_charge_cb;

	required_ioport m_length;

	device_phoneline_interface *m_card;
	sound_stream *m_streams[2];
	bool m_loop;
};


class device_phoneline_interface : public device_interface
{
	friend class phoneline_device;

protected:
	device_phoneline_interface(const machine_config &mconfig, device_t &device);

	virtual void line_loop(int state) { }

	// connects output 0 and input 0 of the card, for its device_add_mconfig
	void route_audio();

	phoneline_device *const m_line;
};

void phoneline_devices(device_slot_interface &device);

DECLARE_DEVICE_TYPE(PHONELINE, phoneline_device)

#endif // MAME_BUS_PHONELINE_PHONELINE_H
