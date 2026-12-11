// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote

/***************************************************************************

    UMC UM348x multi-instrument melody generator family

***************************************************************************/

#ifndef MAME_SOUND_UM348X_H
#define MAME_SOUND_UM348X_H

#pragma once


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

class um348x_device : public device_t, public device_sound_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::SOUND; }

	// R2 and C2, in parallel between ENV and VDD
	void set_env_rc(double r2, double c2) { m_env_r2 = r2; m_env_c2 = c2; }

	void ce_w(int state);
	void lp_w(int state);
	void sl_w(int state);
	void as_w(int state);

	int tsp_r() { m_stream->update(); return m_playing ? 1 : 0; }

protected:
	um348x_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_clock_changed() override;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	void decode_tone_rom() ATTR_COLD;
	void update_env_rates();
	void stop();
	void start_song();
	void next_song();
	void start_word(u16 index);
	void advance_word();
	u16 melody_start(u8 melody) const;

	required_memory_region m_notes;
	required_memory_region m_offsets;
	required_memory_region m_tones;

	sound_stream *m_stream;
	u8 m_divisors[16]; // oscillator half-period per tone code
	u16 m_data_end; // last word that can sound; everything after is filler

	double m_env_r2;
	double m_env_c2;
	double m_env_target; // level C2 charges towards while ENV is pulled low
	double m_env_charge; // per-cycle factors for the RC steps
	double m_env_decay;

	u8 m_ce;
	u8 m_lp;
	u8 m_sl;
	u8 m_as;

	u8 m_song; // where the select counter is pointing

	// playback state
	bool m_playing;
	bool m_sounding; // the current word has a tone
	bool m_end_gap; // in the silence that closes the list
	u16 m_note_index; // current word, 0..511
	u16 m_note_start; // first word of the current melody
	u16 m_note_end; // one past the last word of the current melody
	u8 m_tempo; // base units per tick
	bool m_mandolin; // only the first base unit of each tick sounds
	u16 m_tick_cycles; // oscillator cycles into the current tick
	u32 m_word_cycles; // oscillator cycles left in the current word
	u8 m_divisor; // half-period in oscillator cycles
	u8 m_div_count; // countdown to the next output toggle, 0 = stopped
	s8 m_out; // current output level, -1 or +1
	u16 m_pulse_cycles; // left of the timbre pulse that pulls ENV low
	double m_env; // voltage on C2, as a fraction of VDD
};


class um3481a_device : public um348x_device
{
public:
	um3481a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
};


class um34811a_device : public um348x_device
{
public:
	um34811a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

protected:
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
};


DECLARE_DEVICE_TYPE(UM3481A, um3481a_device)
DECLARE_DEVICE_TYPE(UM34811A, um34811a_device)

#endif // MAME_SOUND_UM348X_H
