// license:BSD-3-Clause
// copyright-holders:Alex Marshall,nimitz,austere
#ifndef MAME_SOUND_ICS2115_H
#define MAME_SOUND_ICS2115_H

#pragma once


//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> ics2115_device

class ics2115_device : public device_t, public device_sound_interface, public device_memory_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::SOUND; } // Incorrect/Unverified interrupt, interpolation;
	// current ramping behavior is seems like incorrect?

	// construction/destruction
	ics2115_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto irq() { return m_irq_cb.bind(); }

	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);

	// 16-bit read / write handlers (when /IOCS16 is low)
	u16 word_r(offs_t offset, u16 mem_mask);
	void word_w(offs_t offset, u16 data, u16 mem_mask);
	TIMER_CALLBACK_MEMBER(timer_cb);

protected:
	// device-level overrides
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_clock_changed() override;

	// device_sound_interface overrides
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_memory_interface configuration
	virtual space_config_vector memory_space_config() const override;

	address_space_config m_data_config;

private:
	static constexpr u16 revision = 0x1;

	struct ics2115_voice {
		struct {
			s32 left;
			u32 acc, start, end; // address counters (20.9 fixed point)
			u16 fc;              // frequency (6.9 fixed point)
			u8 saddr;
		} osc;

		struct {
			s32 left;
			s32 add;
			s32 start, end;
			s32 acc;
			u16 regacc;
			u8 incr;
			u8 pan, mode;
		} vol;

		struct {
			u8 done() const { return BIT(value, 0); } // done flag
			u8 stop() const { return BIT(value, 1); } // stop flag
			// padding
			// IRQ on variable?
			void set_done() { value |= 1U << 0; }
			u8 value;
		} osc_ctrl;

		struct {
			u8 ulaw()        const { return BIT(value, 0); } // compressed sample format
			u8 sixteenbit()  const { return BIT(value, 1); } // 16-bit sample format (ignored for u-law)
			// unused
			u8 loop()        const { return BIT(value, 3); } // loop enable
			u8 loop_bidir()  const { return BIT(value, 4); } // bi-directional loop enable
			u8 irq()         const { return BIT(value, 5); } // enable IRQ generation
			u8 invert()      const { return BIT(value, 6); } // invert direction
			u8 irq_pending() const { return BIT(value, 7); } // (read only?) IRQ pending
			// IRQ on variable?
			void set_irq_pending() { value |= 1U << 7; }
			void clr_irq_pending() { value &= ~(1U << 7); }
			void toggle_invert()   { value ^= 1U << 6; }
			u8 value;
		} osc_conf;

		struct {
			u8 done()        const { return BIT(value, 0); } // indicates ramp has stopped
			u8 stop()        const { return BIT(value, 1); } // stops the ramp
			u8 rollover()    const { return BIT(value, 2); } // rollover (TODO)
			u8 loop()        const { return BIT(value, 3); } // loop enable
			u8 loop_bidir()  const { return BIT(value, 4); } // bi-directional loop enable
			u8 irq()         const { return BIT(value, 5); } // enable IRQ generation
			u8 invert()      const { return BIT(value, 6); } // invert direction
			u8 irq_pending() const { return BIT(value, 7); } // (read only?) IRQ pending
			u8 noenvelope()  const { return done() | stop(); }
			void set_done()        { value |= 1U << 0; }
			void set_stop()        { value |= 1U << 1; }
			void set_irq_pending() { value |= 1U << 7; }
			void clr_irq_pending() { value &= ~(1U << 7); }
			u8 value;
		} vol_ctrl;

		u16 regs[0x20]; // channel registers
		bool playing();
		int update_volume_envelope();
		int update_oscillator();
	};

	struct ics2115_timer {
		u8 scale, preset;
		emu_timer *timer;
		u64 period;  /* in nsec */
	};

	// internal register helper functions
	u16 reg_read();
	void reg_write(u16 data, u16 mem_mask);
	void recalc_timer(int timer);
	void keyon();
	void recalc_irq();

	// stream helper functions
	int fill_output(ics2115_voice& voice, sound_stream &stream);
	s32 get_sample(ics2115_voice& voice);
	u8 read_sample(ics2115_voice& voice, u32 addr) { return m_cache.read_byte((voice.osc.saddr << 20) | (addr & 0xfffff)); }

	sound_stream *m_stream;

	// internal state
	memory_access<24, 0, 0, ENDIANNESS_LITTLE>::cache m_cache;
	required_region_ptr<u8> m_rom;
	devcb_write_line m_irq_cb;

	s16 m_ulaw[256];
	u16 m_volume[4096];
	u16 m_panlaw[256];
	u32 m_volinc_frac[32];

	ics2115_voice m_voice[32];
	ics2115_timer m_timer[2];

	u8 m_active_osc;
	u8 m_osc_select;
	u8 m_reg_select;
	u8 m_irq_enabled, m_irq_pending;
	bool m_irq_on;

	u16 m_regs[0x40]; // global registers
};


// device type definition
DECLARE_DEVICE_TYPE(ICS2115, ics2115_device)

#endif // MAME_SOUND_ICS2115_H
