// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
/*
    SCSP (YMF292-F) header
*/

#ifndef MAME_SOUND_SCSP_H
#define MAME_SOUND_SCSP_H

#pragma once

#include "scspdsp.h"

#include "dirom.h"
#include "diserial.h"


class scsp_device : public device_t,
	public device_sound_interface,
	public device_rom_interface<20, 1, 0, ENDIANNESS_BIG>,
	public device_serial_interface
{
public:
	// not emulated: EG bypass, the wave mask, DMA timing, and the external, MIDI output and sample interrupts
	static constexpr feature_type imperfect_features() { return feature::SOUND; }

	scsp_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 22'579'200);

	auto irq_cb() { return m_irq_cb.bind(); }
	auto main_irq_cb() { return m_main_irq_cb.bind(); }
	auto midi_out_cb() { return m_midi_out_cb.bind(); }

	// SCSP register access
	u16 read(offs_t offset, u16 mem_mask = ~0);
	void write(offs_t offset, u16 data, u16 mem_mask = ~0);

	// MIDI I/O access (used for comms on Model 2/3)
	void midi_in(int state) { rx_w(state); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void device_clock_changed() override;

	// device_rom_interface implementation
	virtual void rom_bank_pre_change() override;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_serial_interface implementation
	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

private:
	enum eg_phase : u8 { EG_ATTACK, EG_DECAY1, EG_DECAY2, EG_RELEASE };

	// a slot's output reaches the sound stack (FM modulation source) only
	// after the next 4 slots have been processed
	static constexpr u32 FM_DELAY = 5;

	// fractional bits of the sample position
	static constexpr s32 PHASE_SHIFT = 14;

	// bytes in each MIDI FIFO
	static constexpr u8 MIDI_FIFO_SIZE = 4;

	struct slot_state
	{
		// register fields
		bool key_on;            // KYONB
		u16 sb_xor;             // SBCTL, sample bit inversion
		u8 ssctl;               // sound source
		u8 lpctl;               // loop mode
		bool pcm8b;
		u32 sa;                 // start address
		u16 lsa;                // loop start, in samples
		u16 lea;                // loop end, in samples
		u8 ar, d1r, d2r, rr;    // envelope rates
		u8 dl;                  // decay level
		u8 krs;                 // key rate scaling
		bool eghold;
		bool lpslnk;
		bool stwinh;            // no sound stack write
		bool sdir;              // sound direct, bypasses EG, TL and ALFO
		u8 tl;                  // total level
		u8 mdl, mdxsl, mdysl;   // FM modulation level and inputs
		s8 oct;                 // octave, -8 to 7
		u16 fns;                // frequency number, 11 bits
		bool lfore;             // LFO reset
		u8 lfof;                // LFO frequency
		u8 plfows, plfos;       // pitch LFO waveform and depth
		u8 alfows, alfos;       // amplitude LFO waveform and depth
		u8 isel, imxl;          // DSP input mix select and level
		u8 disdl, dipan;        // direct send level and pan
		u8 efsdl, efpan;        // effect send level and pan

		// bits that read back as written, with nothing emulated behind them
		bool eg_bypass;         // register 0x0a bit 15, EG bypass (undocumented)
		bool wave_mask;         // register 0x10 bit 15, MSK (undocumented)
		u8 spare_0c;            // register 0x0c bits 11-10
		bool spare_14;          // register 0x14 bit 7

		// playback state
		bool active;
		bool backwards;         // the wave is playing backwards
		u32 cur_addr;           // play position, PHASE_SHIFT fractional bits
		u32 step;               // pitch step without the pitch LFO
		u8 eg_state;            // eg_phase
		s32 eg_level;           // 10-bit attenuation: 0 = full level, 0x3ff = silent
		u8 lfo_phase;           // shared by the pitch and the amplitude LFO
		u16 lfo_prescale;       // samples since the last LFO phase step
	};

	struct timer_state
	{
		emu_timer *timer;
		u8 ctl;                 // TxCTL: the counter steps every 2^ctl samples
		u64 base;               // sample at which the counter holds base_value
		u8 base_value;
	};

	devcb_write8 m_irq_cb;
	devcb_write_line m_main_irq_cb;
	devcb_write_line m_midi_out_cb;

	sound_stream *m_stream;

	slot_state m_slots[32];

	// sound stack: slot outputs used as FM modulation inputs
	s16 m_sound_stack[64];
	u8 m_stack_ptr;
	s16 m_delay_buf[FM_DELAY];
	bool m_delay_inhibit[FM_DELAY]; // STWINH of the slot that sent the value
	u8 m_delay_ptr;

	u32 m_lfsr;             // noise source
	u32 m_eg_counter;       // sample counter that paces the envelope generators
	u8 m_mvol;              // master volume

	// slot monitor
	u8 m_mslc;
	u16 m_mslc_data;

	// MIDI
	u8 m_midi_in_fifo[MIDI_FIFO_SIZE];
	u8 m_midi_in_r, m_midi_in_count;
	bool m_midi_in_overflow; // MIOVF: a byte arrived while the input FIFO was full
	u8 m_midi_out_fifo[MIDI_FIFO_SIZE]; // bytes waiting for the transmitter
	u8 m_midi_out_r, m_midi_out_count;

	// interrupts
	u16 m_scieb, m_scipd;
	u8 m_scilv[3];
	u16 m_mcieb, m_mcipd;
	u8 m_irq_level;         // sound CPU interrupt output level, 0 = none
	bool m_main_irq_state;  // main CPU interrupt output level

	timer_state m_timers[3];

	// DMA
	u32 m_dma_dmea;
	u16 m_dma_drga;
	u16 m_dma_dtlg;
	bool m_dma_dgate;
	bool m_dma_ddir;

	scsp_dsp m_dsp;

	// registers
	static u16 slot_control_r(slot_state const &slot);
	void slot_control_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_start_r(slot_state const &slot);
	void slot_start_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_loop_start_r(slot_state const &slot);
	void slot_loop_start_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_loop_end_r(slot_state const &slot);
	void slot_loop_end_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_attack_decay_r(slot_state const &slot);
	void slot_attack_decay_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_release_r(slot_state const &slot);
	void slot_release_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_level_r(slot_state const &slot);
	void slot_level_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_modulation_r(slot_state const &slot);
	void slot_modulation_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_pitch_r(slot_state const &slot);
	void slot_pitch_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_lfo_r(slot_state const &slot);
	void slot_lfo_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_dsp_input_r(slot_state const &slot);
	void slot_dsp_input_w(slot_state &slot, u16 data, u16 mem_mask);
	static u16 slot_send_r(slot_state const &slot);
	void slot_send_w(slot_state &slot, u16 data, u16 mem_mask);
	void mode_w(u8 data);
	void ringbuf_w(u16 data, u16 mem_mask);
	u16 midi_in_r(u16 mem_mask);
	void midi_out_w(u8 data);
	u16 monitor_r();
	void monitor_w(u8 data);
	void dma_mem_addr_w(u16 data, u16 mem_mask);
	void dma_reg_addr_w(u16 data, u16 mem_mask);
	u16 dma_ctrl_r();
	void dma_ctrl_w(u16 data, u16 mem_mask);
	void timer_w(offs_t offset, u16 data, u16 mem_mask);
	u16 scieb_r();
	void scieb_w(u16 data, u16 mem_mask);
	u16 scipd_r();
	void scipd_w(u16 data, u16 mem_mask);
	void scire_w(u16 data, u16 mem_mask);
	u8 scilv_r(offs_t offset);
	void scilv_w(offs_t offset, u8 data);
	u16 mcieb_r();
	void mcieb_w(u16 data, u16 mem_mask);
	u16 mcipd_r();
	void mcipd_w(u16 data, u16 mem_mask);
	void mcire_w(u16 data, u16 mem_mask);
	u16 sound_stack_r(offs_t offset);
	void sound_stack_w(offs_t offset, u16 data, u16 mem_mask);
	u16 coef_r(offs_t offset);
	void coef_w(offs_t offset, u16 data, u16 mem_mask);
	u16 madrs_r(offs_t offset);
	void madrs_w(offs_t offset, u16 data, u16 mem_mask);
	u16 mpro_r(offs_t offset);
	void mpro_w(offs_t offset, u16 data, u16 mem_mask);
	u16 temp_r(offs_t offset);
	void temp_w(offs_t offset, u16 data, u16 mem_mask);
	u16 mems_r(offs_t offset);
	void mems_w(offs_t offset, u16 data, u16 mem_mask);
	u16 mixs_r(offs_t offset);
	void mixs_w(offs_t offset, u16 data, u16 mem_mask);
	u16 efreg_r(offs_t offset);
	void efreg_w(offs_t offset, u16 data, u16 mem_mask);
	u16 exts_r(offs_t offset);

	// interrupts
	u8 decode_sci(u8 irq) const;
	void check_pending_irq();
	void main_check_pending_irq(u16 irq_type);

	// timers
	u64 current_sample() const;
	static constexpr u8 timer_counter(timer_state const &t, u64 sample);
	void timer_schedule(int which);
	TIMER_CALLBACK_MEMBER(timer_cb);

	// slots
	void key_execute();
	static void start_slot(slot_state &slot);
	static constexpr u32 pitch_step(slot_state const &slot, s32 plfo);
	static constexpr int eg_krs(slot_state const &slot);
	u32 eg_increment(int rate) const;
	int eg_update(slot_state &slot);
	static void lfo_step(slot_state &slot);
	s32 plfo_value(slot_state const &slot) const;
	u32 alfo_value(slot_state const &slot) const;
	s32 wave_sample(slot_state const &slot, slot_state const &next);
	static void advance_slot(slot_state &slot, u32 step);
	s32 update_slot(slot_state &slot, slot_state const &next);
	static void add_output(s32 (&mix)[2], s32 sample, u8 level, u8 pan);
	void do_master_samples(sound_stream &stream);

	void exec_dma();
};

DECLARE_DEVICE_TYPE(SCSP, scsp_device)

#endif // MAME_SOUND_SCSP_H
