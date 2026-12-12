// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
// thanks-to: kingshriek
/*
    Sega/Yamaha YMF292-F (SCSP = Saturn Custom Sound Processor) emulation
    By ElSemi
    MAME/M1 conversion and cleanup by R. Belmont
    Additional code and bugfixes by kingshriek

    This chip has 32 voices.  Each voice can play a sample or be part of
    an FM construct.  Unlike traditional Yamaha FM chips, the base waveform
    for the FM still comes from the wavetable RAM.

    ChangeLog:
    * November 25, 2003  (ES) Fixed buggy timers and envelope overflows.
                         (RB) Improved sample rates other than 44100, multiple
                             chips now works properly.
    * December 02, 2003  (ES) Added DISDL register support, improves mix.
    * April 28, 2004     (ES) Corrected envelope rates, added key-rate scaling,
                             added ringbuffer support.
    * January 8, 2005    (RB) Added ability to specify region offset for RAM.
    * January 26, 2007   (ES) Added on-board DSP capability
    * September 24, 2007 (RB+ES) Removed fake reverb.  Rewrote timers and IRQ handling.
                             Fixed case where voice frequency is updated while looping.
                             Enabled DSP again.
    * December 16, 2007  (kingshriek) Many EG bug fixes, implemented effects mixer,
                             implemented FM.
    * January 5, 2008    (kingshriek+RB) Working, good-sounding FM, removed obsolete non-USEDSP code.
    * April 22, 2009     ("PluginNinja") Improved slot monitor, misc cleanups
    * June 6, 2011       (AS) Rewrote DMA from scratch, Darius 2 relies on it.
*/

#include "emu.h"
#include "scsp.h"

#include <algorithm>
#include <bit>
#include <iterator>

#define LOG_MIDI    (1U << 1)
#define LOG_DMA     (1U << 2)
#define LOG_EXTS    (1U << 3)
#define LOG_CPU_IRQ (1U << 4)

#define VERBOSE (0)
#include "logmacro.h"


namespace {

// 17-bit noise generator, steps once per slot
constexpr u32 next_lfsr(u32 lfsr)
{
	return (lfsr >> 1) | ((((lfsr >> 5) ^ lfsr) & 1) << 16);
}

// Attenuates a sample in 3 dB steps: every two steps halve it and an odd
// step takes off a further quarter. The result has 14 more fractional bits
// than the sample, enough for the largest send level and pan attenuation.
constexpr s32 attenuate_3db(s32 sample, u32 steps)
{
	s32 const halved = (sample * (1 << 14)) >> (steps >> 1);
	return BIT(steps, 0) ? (halved - (halved >> 2)) : halved;
}

// TEMP, MEMS and MIXS are split over two registers: the low bits in the first,
// the rest in the second
constexpr u16 split_r(s32 value, offs_t offset, int low_bits)
{
	return BIT(offset, 0) ? u16(value >> low_bits) : (value & util::make_bitmask<s32>(low_bits));
}

void split_w(s32 &value, offs_t offset, u16 data, u16 mem_mask, int low_bits, int width)
{
	u16 word = split_r(value, offset, low_bits);
	COMBINE_DATA(&word);
	s32 const low_mask = util::make_bitmask<s32>(low_bits);
	if (BIT(offset, 0))
		value = util::sext((value & low_mask) | (s32(word) << low_bits), width);
	else
		value = (value & ~low_mask) | (word & low_mask);
}

// interrupt sources, as bits of SCILV0-2
enum : u8
{
	SCI_EX0 = 0,
	SCI_EX1,
	SCI_EX2,
	SCI_MIDI,
	SCI_DMA,
	SCI_CPU,
	SCI_TIMA,
	SCI_TIMB
};

} // anonymous namespace


DEFINE_DEVICE_TYPE(SCSP, scsp_device, "scsp", "Yamaha YMF292-F SCSP")

scsp_device::scsp_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, SCSP, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, device_rom_interface(mconfig, *this)
	, device_serial_interface(mconfig, *this)
	, m_irq_cb(*this)
	, m_main_irq_cb(*this)
	, m_midi_out_cb(*this)
	, m_stream(nullptr)
{
}

// register block, 0x1000 bytes on a 16-bit bus; unused locations read as 0
u16 scsp_device::read(offs_t offset, u16 mem_mask)
{
	offs_t const addr = (offset << 1) & 0xffe;
	if (addr < 0x400)
	{
		// slot registers: 0x20 bytes per slot, the last 4 words are unused
		slot_state const &slot = m_slots[BIT(addr, 5, 5)];
		switch (addr & 0x1e)
		{
		case 0x00: return slot_control_r(slot);
		case 0x02: return slot_start_r(slot);
		case 0x04: return slot_loop_start_r(slot);
		case 0x06: return slot_loop_end_r(slot);
		case 0x08: return slot_attack_decay_r(slot);
		case 0x0a: return slot_release_r(slot);
		case 0x0c: return slot_level_r(slot);
		case 0x0e: return slot_modulation_r(slot);
		case 0x10: return slot_pitch_r(slot);
		case 0x12: return slot_lfo_r(slot);
		case 0x14: return slot_dsp_input_r(slot);
		case 0x16: return slot_send_r(slot);
		default:   return 0;
		}
	}
	else if (addr < 0x600)
	{
		switch (addr)
		{
		case 0x404: return midi_in_r(mem_mask);
		case 0x408: return monitor_r();
		case 0x416: return dma_ctrl_r();
		case 0x41e: return scieb_r();
		case 0x420: return scipd_r();
		case 0x424:
		case 0x426:
		case 0x428: return scilv_r((addr - 0x424) >> 1);
		case 0x42a: return mcieb_r();
		case 0x42c: return mcipd_r();
		default:    return 0;
		}
	}
	else if (addr < 0x680)
		return sound_stack_r((addr - 0x600) >> 1);
	else if (addr < 0x700)
		return 0;
	else if (addr < 0x780)
		return coef_r((addr - 0x700) >> 1);
	else if (addr < 0x7c0)
		return madrs_r((addr - 0x780) >> 1);
	else if (addr < 0x800)
		return 0;
	else if (addr < 0xc00)
		return mpro_r((addr - 0x800) >> 1);
	else if (addr < 0xe00)
		return temp_r((addr - 0xc00) >> 1);
	else if (addr < 0xe80)
		return mems_r((addr - 0xe00) >> 1);
	else if (addr < 0xec0)
		return mixs_r((addr - 0xe80) >> 1);
	else if (addr < 0xee0)
		return efreg_r((addr - 0xec0) >> 1);
	else if (addr < 0xee4)
		return exts_r((addr - 0xee0) >> 1);
	else
		return 0;
}

void scsp_device::write(offs_t offset, u16 data, u16 mem_mask)
{
	offs_t const addr = (offset << 1) & 0xffe;
	if (addr < 0x400)
	{
		slot_state &slot = m_slots[BIT(addr, 5, 5)];
		switch (addr & 0x1e)
		{
		case 0x00: slot_control_w(slot, data, mem_mask); break;
		case 0x02: slot_start_w(slot, data, mem_mask); break;
		case 0x04: slot_loop_start_w(slot, data, mem_mask); break;
		case 0x06: slot_loop_end_w(slot, data, mem_mask); break;
		case 0x08: slot_attack_decay_w(slot, data, mem_mask); break;
		case 0x0a: slot_release_w(slot, data, mem_mask); break;
		case 0x0c: slot_level_w(slot, data, mem_mask); break;
		case 0x0e: slot_modulation_w(slot, data, mem_mask); break;
		case 0x10: slot_pitch_w(slot, data, mem_mask); break;
		case 0x12: slot_lfo_w(slot, data, mem_mask); break;
		case 0x14: slot_dsp_input_w(slot, data, mem_mask); break;
		case 0x16: slot_send_w(slot, data, mem_mask); break;
		}
	}
	else if (addr < 0x600)
	{
		switch (addr)
		{
		case 0x400:
			if (ACCESSING_BITS_0_7)
				mode_w(data & 0xff);
			break;
		case 0x402: ringbuf_w(data, mem_mask); break;
		case 0x406:
			if (ACCESSING_BITS_0_7)
				midi_out_w(data & 0xff);
			break;
		case 0x408:
			if (ACCESSING_BITS_8_15)
				monitor_w(data >> 8);
			break;
		case 0x412: dma_mem_addr_w(data, mem_mask); break;
		case 0x414: dma_reg_addr_w(data, mem_mask); break;
		case 0x416: dma_ctrl_w(data, mem_mask); break;
		case 0x418:
		case 0x41a:
		case 0x41c: timer_w((addr - 0x418) >> 1, data, mem_mask); break;
		case 0x41e: scieb_w(data, mem_mask); break;
		case 0x420: scipd_w(data, mem_mask); break;
		case 0x422: scire_w(data, mem_mask); break;
		case 0x424:
		case 0x426:
		case 0x428:
			if (ACCESSING_BITS_0_7)
				scilv_w((addr - 0x424) >> 1, data & 0xff);
			break;
		case 0x42a: mcieb_w(data, mem_mask); break;
		case 0x42c: mcipd_w(data, mem_mask); break;
		case 0x42e: mcire_w(data, mem_mask); break;
		}
	}
	else if (addr < 0x680)
		sound_stack_w((addr - 0x600) >> 1, data, mem_mask);
	else if ((addr >= 0x700) && (addr < 0x780))
		coef_w((addr - 0x700) >> 1, data, mem_mask);
	else if ((addr >= 0x780) && (addr < 0x7c0))
		madrs_w((addr - 0x780) >> 1, data, mem_mask);
	else if ((addr >= 0x800) && (addr < 0xc00))
		mpro_w((addr - 0x800) >> 1, data, mem_mask);
	else if ((addr >= 0xc00) && (addr < 0xe00))
		temp_w((addr - 0xc00) >> 1, data, mem_mask);
	else if ((addr >= 0xe00) && (addr < 0xe80))
		mems_w((addr - 0xe00) >> 1, data, mem_mask);
	else if ((addr >= 0xe80) && (addr < 0xec0))
		mixs_w((addr - 0xe80) >> 1, data, mem_mask);
	else if ((addr >= 0xec0) && (addr < 0xee0))
		efreg_w((addr - 0xec0) >> 1, data, mem_mask);
	// EXTS (0xee0-0xee3, the CD-DA input) is read only, MADRS doesn't mirror
	// at 0x7c0-0x7ff
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void scsp_device::device_start()
{
	m_dsp.init();
	m_dsp.space = &space(0);

	// Stereo output with EXTS0,1 Input (External digital audio output)
	m_stream = stream_alloc(2, 2, clock() / 512);

	for (slot_state &slot : m_slots)
	{
		slot = slot_state();
		slot.step = pitch_step(slot, 0);
		slot.eg_state = EG_RELEASE;
		slot.eg_level = 0x3ff;
	}

	std::fill(std::begin(m_sound_stack), std::end(m_sound_stack), 0);
	m_stack_ptr = 0;
	std::fill(std::begin(m_delay_buf), std::end(m_delay_buf), 0);
	std::fill(std::begin(m_delay_inhibit), std::end(m_delay_inhibit), false);
	m_delay_ptr = 0;
	m_lfsr = 1;
	m_eg_counter = 0;
	m_mvol = 0;
	m_mslc = 0;
	m_mslc_data = 0;

	std::fill(std::begin(m_midi_in_fifo), std::end(m_midi_in_fifo), 0);
	m_midi_in_r = m_midi_in_count = 0;
	m_midi_in_overflow = false;
	std::fill(std::begin(m_midi_out_fifo), std::end(m_midi_out_fifo), 0);
	m_midi_out_r = m_midi_out_count = 0;

	m_scieb = m_scipd = 0;
	std::fill(std::begin(m_scilv), std::end(m_scilv), 0);
	m_mcieb = m_mcipd = 0;
	m_irq_level = 0;
	m_main_irq_state = false;

	m_dma_dmea = 0;
	m_dma_drga = 0;
	m_dma_dtlg = 0;
	m_dma_dgate = false;
	m_dma_ddir = false;

	// the timers count from power on
	for (int i = 0; i < std::size(m_timers); i++)
	{
		timer_state &t = m_timers[i];
		t.timer = timer_alloc(FUNC(scsp_device::timer_cb), this);
		t.ctl = 0;
		t.base = 0;
		t.base_value = 0;
		timer_schedule(i);
	}

	save_item(STRUCT_MEMBER(m_slots, key_on));
	save_item(STRUCT_MEMBER(m_slots, sb_xor));
	save_item(STRUCT_MEMBER(m_slots, ssctl));
	save_item(STRUCT_MEMBER(m_slots, lpctl));
	save_item(STRUCT_MEMBER(m_slots, pcm8b));
	save_item(STRUCT_MEMBER(m_slots, sa));
	save_item(STRUCT_MEMBER(m_slots, lsa));
	save_item(STRUCT_MEMBER(m_slots, lea));
	save_item(STRUCT_MEMBER(m_slots, ar));
	save_item(STRUCT_MEMBER(m_slots, d1r));
	save_item(STRUCT_MEMBER(m_slots, d2r));
	save_item(STRUCT_MEMBER(m_slots, rr));
	save_item(STRUCT_MEMBER(m_slots, dl));
	save_item(STRUCT_MEMBER(m_slots, krs));
	save_item(STRUCT_MEMBER(m_slots, eghold));
	save_item(STRUCT_MEMBER(m_slots, lpslnk));
	save_item(STRUCT_MEMBER(m_slots, stwinh));
	save_item(STRUCT_MEMBER(m_slots, sdir));
	save_item(STRUCT_MEMBER(m_slots, tl));
	save_item(STRUCT_MEMBER(m_slots, mdl));
	save_item(STRUCT_MEMBER(m_slots, mdxsl));
	save_item(STRUCT_MEMBER(m_slots, mdysl));
	save_item(STRUCT_MEMBER(m_slots, oct));
	save_item(STRUCT_MEMBER(m_slots, fns));
	save_item(STRUCT_MEMBER(m_slots, lfore));
	save_item(STRUCT_MEMBER(m_slots, lfof));
	save_item(STRUCT_MEMBER(m_slots, plfows));
	save_item(STRUCT_MEMBER(m_slots, plfos));
	save_item(STRUCT_MEMBER(m_slots, alfows));
	save_item(STRUCT_MEMBER(m_slots, alfos));
	save_item(STRUCT_MEMBER(m_slots, isel));
	save_item(STRUCT_MEMBER(m_slots, imxl));
	save_item(STRUCT_MEMBER(m_slots, disdl));
	save_item(STRUCT_MEMBER(m_slots, dipan));
	save_item(STRUCT_MEMBER(m_slots, efsdl));
	save_item(STRUCT_MEMBER(m_slots, efpan));
	save_item(STRUCT_MEMBER(m_slots, eg_bypass));
	save_item(STRUCT_MEMBER(m_slots, wave_mask));
	save_item(STRUCT_MEMBER(m_slots, spare_0c));
	save_item(STRUCT_MEMBER(m_slots, spare_14));
	save_item(STRUCT_MEMBER(m_slots, active));
	save_item(STRUCT_MEMBER(m_slots, backwards));
	save_item(STRUCT_MEMBER(m_slots, cur_addr));
	save_item(STRUCT_MEMBER(m_slots, eg_state));
	save_item(STRUCT_MEMBER(m_slots, eg_level));
	save_item(STRUCT_MEMBER(m_slots, lfo_phase));
	save_item(STRUCT_MEMBER(m_slots, lfo_prescale));

	save_item(NAME(m_sound_stack));
	save_item(NAME(m_stack_ptr));
	save_item(NAME(m_delay_buf));
	save_item(NAME(m_delay_inhibit));
	save_item(NAME(m_delay_ptr));
	save_item(NAME(m_lfsr));
	save_item(NAME(m_eg_counter));
	save_item(NAME(m_mvol));

	save_item(NAME(m_mslc));
	save_item(NAME(m_mslc_data));

	save_item(NAME(m_midi_in_fifo));
	save_item(NAME(m_midi_in_r));
	save_item(NAME(m_midi_in_count));
	save_item(NAME(m_midi_in_overflow));
	save_item(NAME(m_midi_out_fifo));
	save_item(NAME(m_midi_out_r));
	save_item(NAME(m_midi_out_count));

	save_item(NAME(m_scieb));
	save_item(NAME(m_scipd));
	save_item(NAME(m_scilv));
	save_item(NAME(m_mcieb));
	save_item(NAME(m_mcipd));
	save_item(NAME(m_irq_level));
	save_item(NAME(m_main_irq_state));

	save_item(STRUCT_MEMBER(m_timers, ctl));
	save_item(STRUCT_MEMBER(m_timers, base));
	save_item(STRUCT_MEMBER(m_timers, base_value));

	save_item(NAME(m_dma_dmea));
	save_item(NAME(m_dma_drga));
	save_item(NAME(m_dma_dtlg));
	save_item(NAME(m_dma_dgate));
	save_item(NAME(m_dma_ddir));

	save_item(NAME(m_dsp.rbp));
	save_item(NAME(m_dsp.rbl));
	save_item(NAME(m_dsp.coef));
	save_item(NAME(m_dsp.madrs));
	save_item(NAME(m_dsp.mpro));
	save_item(NAME(m_dsp.temp));
	save_item(NAME(m_dsp.mems));
	save_item(NAME(m_dsp.dec));
	save_item(NAME(m_dsp.acc));
	save_item(NAME(m_dsp.inputs));
	save_item(NAME(m_dsp.frc_reg));
	save_item(NAME(m_dsp.y_reg));
	save_item(NAME(m_dsp.adrs_reg));
	save_item(NAME(m_dsp.mem_val));
	save_item(NAME(m_dsp.mem_addr));
	save_item(NAME(m_dsp.mem_wdata));
	save_item(NAME(m_dsp.mrd_pending));
	save_item(NAME(m_dsp.mrd_nofl));
	save_item(NAME(m_dsp.mwt_pending));
	save_item(NAME(m_dsp.mixs));
	save_item(NAME(m_dsp.exts));
	save_item(NAME(m_dsp.efreg));
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void scsp_device::device_reset()
{
	set_data_frame(1, 8, PARITY_NONE, STOP_BITS_1);
	set_rate(31250);
}

//-------------------------------------------------
//  device_post_load - called after loading a saved state
//-------------------------------------------------

void scsp_device::device_post_load()
{
	// the pitch steps and DSP program length aren't saved
	for (slot_state &slot : m_slots)
		slot.step = pitch_step(slot, 0);
	m_dsp.update_program_length();
}

//-------------------------------------------------
//  device_clock_changed - called if the clock
//  changes
//-------------------------------------------------

void scsp_device::device_clock_changed()
{
	m_stream->set_sample_rate(clock() / 512);
	for (int i = 0; i < std::size(m_timers); i++)
		timer_schedule(i);
}

void scsp_device::rom_bank_pre_change()
{
	m_stream->update();
}

//-------------------------------------------------
//  sound_stream_update - handle a stream update
//-------------------------------------------------

void scsp_device::sound_stream_update(sound_stream &stream)
{
	do_master_samples(stream);

	// MSLC     |  CA   |SGC|EG
	// f e d c b a 9 8 7 6 5 4 3 2 1 0

	// latch the new MSLC, updates every 44.1 kHz
	// cfr. vstriker (GK reflecting ball with heavy shots) and srallyc (PowerGames BGM bleeps at end)
	slot_state const &slot = m_slots[m_mslc];
	u16 const sgc = slot.eg_state & 3;
	u16 const ca = (slot.cur_addr >> (PHASE_SHIFT + 12)) & 0xf;
	u16 const eg = ((slot.eg_state == EG_ATTACK) && slot.eghold) ? 0 : (slot.eg_level >> 5);
	// NOTE: according to the manual MSLC is write only, CA, SGC and EG read only.
	// saturn:toughtrk will hang on Human logo otherwise
	m_mslc_data = (ca << 7) | (sgc << 5) | eg;

	// TODO: 1 sample (1Fs) 44.1 kHz irq here.
}


//**************************************************************************
//  REGISTERS
//**************************************************************************

// slot registers read back from the decoded fields, so unused bits read as 0

u16 scsp_device::slot_control_r(slot_state const &slot)
{
	// KYONEX always reads as 0
	return (slot.key_on ? 0x0800 : 0) | (BIT(slot.sb_xor, 14, 2) << 9) | (slot.ssctl << 7) | (slot.lpctl << 5) | (slot.pcm8b ? 0x0010 : 0) | BIT(slot.sa, 16, 4);
}

void scsp_device::slot_control_w(slot_state &slot, u16 data, u16 mem_mask)
{
	// SBCTL bit 0 inverts the sample's magnitude bits, bit 1 its sign bit
	static constexpr u16 SB_XOR[4] = { 0x0000, 0x7fff, 0x8000, 0xffff };

	m_stream->update();
	u16 reg = slot_control_r(slot);
	COMBINE_DATA(&reg);
	slot.key_on = BIT(reg, 11);
	slot.sb_xor = SB_XOR[BIT(reg, 9, 2)];
	slot.ssctl = BIT(reg, 7, 2);
	slot.lpctl = BIT(reg, 5, 2);
	slot.pcm8b = BIT(reg, 4);
	slot.sa = (u32(BIT(reg, 0, 4)) << 16) | (slot.sa & 0xffff);

	// KYONEX keys every slot on or off according to its KYONB
	if (BIT(reg, 12))
		key_execute();
}

u16 scsp_device::slot_start_r(slot_state const &slot)
{
	return slot.sa & 0xffff;
}

void scsp_device::slot_start_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot.sa & 0xffff;
	COMBINE_DATA(&reg);
	slot.sa = (slot.sa & 0xf'0000) | reg;
}

u16 scsp_device::slot_loop_start_r(slot_state const &slot)
{
	return slot.lsa;
}

void scsp_device::slot_loop_start_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&slot.lsa);
}

u16 scsp_device::slot_loop_end_r(slot_state const &slot)
{
	return slot.lea;
}

void scsp_device::slot_loop_end_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&slot.lea);
}

u16 scsp_device::slot_attack_decay_r(slot_state const &slot)
{
	return (slot.d2r << 11) | (slot.d1r << 6) | (slot.eghold ? 0x0020 : 0) | slot.ar;
}

void scsp_device::slot_attack_decay_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_attack_decay_r(slot);
	COMBINE_DATA(&reg);
	slot.d2r = BIT(reg, 11, 5);
	slot.d1r = BIT(reg, 6, 5);
	slot.eghold = BIT(reg, 5);
	slot.ar = BIT(reg, 0, 5);
}

u16 scsp_device::slot_release_r(slot_state const &slot)
{
	return (slot.eg_bypass ? 0x8000 : 0) | (slot.lpslnk ? 0x4000 : 0) | (slot.krs << 10) | (slot.dl << 5) | slot.rr;
}

void scsp_device::slot_release_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_release_r(slot);
	COMBINE_DATA(&reg);
	slot.eg_bypass = BIT(reg, 15);
	slot.lpslnk = BIT(reg, 14);
	slot.krs = BIT(reg, 10, 4);
	slot.dl = BIT(reg, 5, 5);
	slot.rr = BIT(reg, 0, 5);
}

u16 scsp_device::slot_level_r(slot_state const &slot)
{
	return (slot.spare_0c << 10) | (slot.stwinh ? 0x0200 : 0) | (slot.sdir ? 0x0100 : 0) | slot.tl;
}

void scsp_device::slot_level_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_level_r(slot);
	COMBINE_DATA(&reg);
	slot.spare_0c = BIT(reg, 10, 2);
	slot.stwinh = BIT(reg, 9);
	slot.sdir = BIT(reg, 8);
	slot.tl = BIT(reg, 0, 8);
}

u16 scsp_device::slot_modulation_r(slot_state const &slot)
{
	return (slot.mdl << 12) | (slot.mdxsl << 6) | slot.mdysl;
}

void scsp_device::slot_modulation_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_modulation_r(slot);
	COMBINE_DATA(&reg);
	slot.mdl = BIT(reg, 12, 4);
	slot.mdxsl = BIT(reg, 6, 6);
	slot.mdysl = BIT(reg, 0, 6);
}

u16 scsp_device::slot_pitch_r(slot_state const &slot)
{
	return (slot.wave_mask ? 0x8000 : 0) | ((slot.oct & 0x0f) << 11) | slot.fns;
}

void scsp_device::slot_pitch_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_pitch_r(slot);
	COMBINE_DATA(&reg);
	slot.wave_mask = BIT(reg, 15);
	slot.oct = util::sext(BIT(reg, 11, 4), 4);
	slot.fns = BIT(reg, 0, 11);
	slot.step = pitch_step(slot, 0);
}

u16 scsp_device::slot_lfo_r(slot_state const &slot)
{
	return (slot.lfore ? 0x8000 : 0) | (slot.lfof << 10) | (slot.plfows << 8) | (slot.plfos << 5) | (slot.alfows << 3) | slot.alfos;
}

void scsp_device::slot_lfo_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_lfo_r(slot);
	COMBINE_DATA(&reg);
	slot.lfore = BIT(reg, 15);
	slot.lfof = BIT(reg, 10, 5);
	slot.plfows = BIT(reg, 8, 2);
	slot.plfos = BIT(reg, 5, 3);
	slot.alfows = BIT(reg, 3, 2);
	slot.alfos = BIT(reg, 0, 3);
}

u16 scsp_device::slot_dsp_input_r(slot_state const &slot)
{
	return (slot.spare_14 ? 0x0080 : 0) | (slot.isel << 3) | slot.imxl;
}

void scsp_device::slot_dsp_input_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_dsp_input_r(slot);
	COMBINE_DATA(&reg);
	slot.spare_14 = BIT(reg, 7);
	slot.isel = BIT(reg, 3, 4);
	slot.imxl = BIT(reg, 0, 3);
}

u16 scsp_device::slot_send_r(slot_state const &slot)
{
	return (slot.disdl << 13) | (slot.dipan << 8) | (slot.efsdl << 5) | slot.efpan;
}

void scsp_device::slot_send_w(slot_state &slot, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = slot_send_r(slot);
	COMBINE_DATA(&reg);
	slot.disdl = BIT(reg, 13, 3);
	slot.dipan = BIT(reg, 8, 5);
	slot.efsdl = BIT(reg, 5, 3);
	slot.efpan = BIT(reg, 0, 5);
}

void scsp_device::mode_w(u8 data)
{
	// MEM4MB and DAC18B in the upper byte don't change anything here
	m_stream->update();
	m_mvol = data & 0x0f;
}

void scsp_device::ringbuf_w(u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 reg = (std::countr_zero(m_dsp.rbl >> 13) << 7) | m_dsp.rbp;
	COMBINE_DATA(&reg);
	m_dsp.rbl = 0x2000 << BIT(reg, 7, 2); // 8 / 16 / 32 / 64 kwords
	m_dsp.rbp = BIT(reg, 0, 7);
}

u16 scsp_device::midi_in_r(u16 mem_mask)
{
	// MOFUL/MOEMP/MIOVF/MIFUL/MIEMP, and MIBUF, the oldest byte in the input FIFO
	u16 data = m_midi_in_fifo[m_midi_in_r];
	if (m_midi_out_count == MIDI_FIFO_SIZE)
		data |= 0x1000;
	if (!m_midi_out_count)
		data |= 0x0800;
	if (m_midi_in_overflow)
		data |= 0x0400;
	if (m_midi_in_count == MIDI_FIFO_SIZE)
		data |= 0x0200;
	if (!m_midi_in_count)
		data |= 0x0100;

	// only reading MIBUF takes the byte: the status half alone doesn't
	if (ACCESSING_BITS_0_7 && !machine().side_effects_disabled())
	{
		LOGMASKED(LOG_MIDI, "%s: MIDI input read %04x\n", machine().describe_context(), data);
		m_midi_in_overflow = false;
		if (m_midi_in_count)
		{
			m_midi_in_r = (m_midi_in_r + 1) % MIDI_FIFO_SIZE;
			--m_midi_in_count;
		}
		if (!m_midi_in_count) // the MIDI input interrupt lasts until the input FIFO is empty
		{
			m_scipd &= ~0x08;
			check_pending_irq();
		}
	}
	return data;
}

void scsp_device::midi_out_w(u8 data)
{
	// The byte goes straight to the transmitter when it's idle, otherwise it
	// waits in the output FIFO. A byte written while the FIFO is full is lost.
	if (is_transmit_register_empty() && !m_midi_out_count)
	{
		transmit_register_setup(data);
	}
	else if (m_midi_out_count < MIDI_FIFO_SIZE)
	{
		m_midi_out_fifo[(m_midi_out_r + m_midi_out_count) % MIDI_FIFO_SIZE] = data;
		++m_midi_out_count;
	}
	else
	{
		logerror("%s: MIDI output overflow, %02x lost\n", machine().describe_context(), data);
	}
}

u16 scsp_device::monitor_r()
{
	m_stream->update();
	return m_mslc_data;
}

void scsp_device::monitor_w(u8 data)
{
	// docs claims MSLC to be 0x7800 but saturn:jikkparo doesn't agree,
	// assume doc mistake out of being 0~31 slots
	m_stream->update();
	m_mslc = BIT(data, 3, 5);
}

void scsp_device::dma_mem_addr_w(u16 data, u16 mem_mask)
{
	// DMEA bits 15-1
	u16 reg = m_dma_dmea & 0xfffe;
	COMBINE_DATA(&reg);
	m_dma_dmea = (m_dma_dmea & 0xf'0000) | (reg & 0xfffe);
}

void scsp_device::dma_reg_addr_w(u16 data, u16 mem_mask)
{
	// DMEA bits 19-16 and DRGA
	u16 reg = (BIT(m_dma_dmea, 16, 4) << 12) | m_dma_drga;
	COMBINE_DATA(&reg);
	m_dma_dmea = (u32(BIT(reg, 12, 4)) << 16) | (m_dma_dmea & 0xfffe);
	m_dma_drga = reg & 0x0ffe;
}

u16 scsp_device::dma_ctrl_r()
{
	// only DGATE and DDIR read back (DEXE too, but transfers end at once)
	return (m_dma_dgate ? 0x4000 : 0) | (m_dma_ddir ? 0x2000 : 0);
}

void scsp_device::dma_ctrl_w(u16 data, u16 mem_mask)
{
	u16 reg = dma_ctrl_r() | m_dma_dtlg;
	COMBINE_DATA(&reg);
	m_dma_dtlg = reg & 0x0ffe;
	m_dma_ddir = BIT(reg, 13);
	m_dma_dgate = BIT(reg, 14);
	if (BIT(reg, 12)) // DEXE
		exec_dma();
}

void scsp_device::timer_w(offs_t offset, u16 data, u16 mem_mask)
{
	timer_state &t = m_timers[offset];
	u64 const now = current_sample();
	bool changed = false;
	if (ACCESSING_BITS_8_15)
	{
		u8 const ctl = BIT(data, 8, 3);
		if (ctl != t.ctl)
		{
			// the count carries on at the new rate from the next step (a value
			// written but not loaded yet stays pending)
			if (now >= t.base)
				t.base_value = timer_counter(t, now) + 1;
			t.ctl = ctl;
			t.base = ((now >> ctl) + 1) << ctl;
			changed = true;
		}
	}
	if (ACCESSING_BITS_0_7)
	{
		// the counter loads the new value on its next step
		t.base_value = data & 0xff;
		t.base = ((now >> t.ctl) + 1) << t.ctl;
		changed = true;
	}

	// writing the same TxCTL again leaves the timer running as it was
	if (changed)
		timer_schedule(offset);
}

u16 scsp_device::scieb_r()
{
	return m_scieb;
}

void scsp_device::scieb_w(u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_scieb);
	m_scieb &= 0x07ff;
	check_pending_irq();
	if (m_scieb & 0x600)
		logerror("%s: unhandled SCIEB bits enabled %04x\n", machine().describe_context(), m_scieb);
}

u16 scsp_device::scipd_r()
{
	return m_scipd;
}

void scsp_device::scipd_w(u16 data, u16 mem_mask)
{
	// SCIPD is read only except for bit 5, CPU interrupts
	if (data & mem_mask & 0x20)
	{
		m_scipd |= 0x20;
		// TODO: our use case (arcadegh) still doesn't have sound (but clearly executes irq 7s)
		// log it anyway so we can validate the behaviour with anything else using this
		// - documentation claims 7 to "not use because tied to dev board irq",
		//   that doesn't stop this game using it anyway.
		if (m_scieb & 0x20)
			LOGMASKED(LOG_CPU_IRQ, "%s: SCIPD write CPU irq 0x20\n", machine().describe_context());
	}
	check_pending_irq();
}

void scsp_device::scire_w(u16 data, u16 mem_mask)
{
	u16 const reset = data & mem_mask;
	m_scipd &= ~reset;
	check_pending_irq();

	// HACK: for saturn:sakurat (reported from real hardware; crocj disagrees),
	// a timer bit reset while its counter holds 0xff is set again in SCIPD.
	// The 68k interrupt isn't raised again until the next check.
	u64 const now = current_sample();
	for (int i = 0; i < std::size(m_timers); i++)
	{
		timer_state const &t = m_timers[i];
		if (BIT(reset, 6 + i) && (now >= t.base) && (timer_counter(t, now) == 0xff))
			m_scipd |= 0x40 << i;
	}
}

u8 scsp_device::scilv_r(offs_t offset)
{
	return m_scilv[offset];
}

void scsp_device::scilv_w(offs_t offset, u8 data)
{
	m_scilv[offset] = data;
	check_pending_irq();
}

u16 scsp_device::mcieb_r()
{
	return m_mcieb;
}

void scsp_device::mcieb_w(u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_mcieb);
	m_mcieb &= 0x07ff;
	main_check_pending_irq(0);
	if (m_mcieb & ~0x1f0)
		logerror("%s: unhandled MCIEB bits enabled %04x\n", machine().describe_context(), m_mcieb);
}

u16 scsp_device::mcipd_r()
{
	return m_mcipd;
}

void scsp_device::mcipd_w(u16 data, u16 mem_mask)
{
	// MCIPD is read only except for bit 5, CPU interrupts
	if (data & mem_mask & 0x20)
		main_check_pending_irq(0x20);
}

void scsp_device::mcire_w(u16 data, u16 mem_mask)
{
	m_mcipd &= ~(data & mem_mask);
	main_check_pending_irq(0);
}

u16 scsp_device::sound_stack_r(offs_t offset)
{
	m_stream->update();
	return m_sound_stack[offset];
}

void scsp_device::sound_stack_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 value = m_sound_stack[offset];
	COMBINE_DATA(&value);
	m_sound_stack[offset] = value;
}

u16 scsp_device::coef_r(offs_t offset)
{
	return m_dsp.coef[offset];
}

void scsp_device::coef_w(offs_t offset, u16 data, u16 mem_mask)
{
	// 13 bits in bits 15-3, the low bits read as 0
	m_stream->update();
	u16 value = m_dsp.coef[offset];
	COMBINE_DATA(&value);
	m_dsp.coef[offset] = value & 0xfff8;
}

u16 scsp_device::madrs_r(offs_t offset)
{
	return m_dsp.madrs[offset];
}

void scsp_device::madrs_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&m_dsp.madrs[offset]);
}

u16 scsp_device::mpro_r(offs_t offset)
{
	return m_dsp.mpro[offset];
}

void scsp_device::mpro_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&m_dsp.mpro[offset]);
	m_dsp.update_program_length();
}

// TEMP and MEMS hold 24 bits: bits 7-0 in the first word, 23-8 in the second
u16 scsp_device::temp_r(offs_t offset)
{
	m_stream->update();
	return split_r(m_dsp.temp[offset >> 1], offset, 8);
}

void scsp_device::temp_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	split_w(m_dsp.temp[offset >> 1], offset, data, mem_mask, 8, 24);
}

u16 scsp_device::mems_r(offs_t offset)
{
	m_stream->update();
	return split_r(m_dsp.mems[offset >> 1], offset, 8);
}

void scsp_device::mems_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	split_w(m_dsp.mems[offset >> 1], offset, data, mem_mask, 8, 24);
}

// MIXS holds 20 bits: bits 3-0 in the first word, 19-4 in the second
u16 scsp_device::mixs_r(offs_t offset)
{
	m_stream->update();
	return split_r(m_dsp.mixs[offset >> 1], offset, 4);
}

void scsp_device::mixs_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	split_w(m_dsp.mixs[offset >> 1], offset, data, mem_mask, 4, 20);
}

u16 scsp_device::efreg_r(offs_t offset)
{
	m_stream->update();
	return m_dsp.efreg[offset];
}

void scsp_device::efreg_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 value = m_dsp.efreg[offset];
	COMBINE_DATA(&value);
	m_dsp.efreg[offset] = value;
}

u16 scsp_device::exts_r(offs_t offset)
{
	// saturn Multiplayer Audio CDs and kyutnkai (68k PC=004A3A) reads from 0xee0/0xee2 EXTS
	// returns back current sample, makes the balloons in former to inflate.
	m_stream->update();
	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_EXTS, "%s: EXTS%x read\n", machine().describe_context(), offset);
	return m_dsp.exts[offset];
}


//**************************************************************************
//  INTERRUPTS
//**************************************************************************

// sound CPU interrupt level of a source, from SCILV0-2
u8 scsp_device::decode_sci(u8 irq) const
{
	return (BIT(m_scilv[0], irq) << 0) | (BIT(m_scilv[1], irq) << 1) | (BIT(m_scilv[2], irq) << 2);
}

// Updates the sound CPU interrupt output, the highest level among the
// enabled pending interrupts
void scsp_device::check_pending_irq()
{
	// MIDI input stays pending while the input FIFO holds data
	if (m_midi_in_count)
		m_scipd |= 0x08;

	// sources 8-10 (timer C, MIDI output, sample) share the level of
	// source 7 (timer B)
	u16 pend = m_scipd & m_scieb;
	if (pend & 0x700)
		pend = (pend & 0xff) | (1 << SCI_TIMB);
	u8 level = 0;
	for (int i = 0; i < 8; i++)
	{
		if (BIT(pend, i))
			level = std::max(level, decode_sci(i));
	}

	if (level != m_irq_level)
	{
		if (m_irq_level)
			m_irq_cb(m_irq_level, CLEAR_LINE);
		m_irq_level = level;
		if (level)
			m_irq_cb(level, ASSERT_LINE);
	}
}

void scsp_device::main_check_pending_irq(u16 irq_type)
{
	// the main CPU interrupt output is the level of MCIPD & MCIEB
	m_mcipd |= irq_type;
	bool const state = (m_mcipd & m_mcieb) != 0;
	if (state != m_main_irq_state)
	{
		m_main_irq_state = state;
		m_main_irq_cb(state);
	}
}


//**************************************************************************
//  TIMERS
//**************************************************************************

// The three timers are 8-bit counters stepping every 2^TxCTL samples. A value
// written to TIMx is loaded on the next step, and the timer interrupt is
// raised each time the counter reaches 0xff, which is every 256 steps unless
// it gets reloaded. Their registers are write only.

u64 scsp_device::current_sample() const
{
	return machine().time().as_ticks(clock() / 512);
}

constexpr u8 scsp_device::timer_counter(timer_state const &t, u64 sample)
{
	return t.base_value + ((sample - t.base) >> t.ctl);
}

void scsp_device::timer_schedule(int which)
{
	timer_state const &t = m_timers[which];
	u32 const rate = clock() / 512;
	u64 const period = u64(256) << t.ctl;
	u64 fire = t.base + (u64(u8(0xff - t.base_value)) << t.ctl);

	// a time already past (only after a clock change) was the last expiry,
	// so wait for the next one
	u64 const sample = current_sample();
	if (fire <= sample)
		fire += ((sample - fire) / period + 1) * period;

	attotime const when = attotime::from_ticks(fire, rate);
	attotime const now = machine().time();
	t.timer->adjust((when > now) ? (when - now) : attotime::zero, which, attotime::from_ticks(period, rate));
}

TIMER_CALLBACK_MEMBER(scsp_device::timer_cb)
{
	m_scipd |= 0x40 << param;
	check_pending_irq();
	main_check_pending_irq(0x40 << param);
}


//**************************************************************************
//  SLOTS
//**************************************************************************

void scsp_device::key_execute()
{
	// key on only applies to slots in release, key off to the others
	for (slot_state &slot : m_slots)
	{
		if (slot.key_on && (slot.eg_state == EG_RELEASE))
			start_slot(slot);
		else if (!slot.key_on && (slot.eg_state != EG_RELEASE))
			slot.eg_state = EG_RELEASE;
	}
}

void scsp_device::start_slot(slot_state &slot)
{
	slot.active = true;
	slot.backwards = false;
	slot.cur_addr = 0;
	slot.step = pitch_step(slot, 0);
	slot.eg_state = EG_ATTACK;
	// the attack starts from attenuation 0x280, or from full level when
	// AR + KRS >= 0x20
	slot.eg_level = ((slot.ar + eg_krs(slot)) >= 0x20) ? 0 : 0x280;
	// the LFO keeps running across key on, only LFORE resets it
}

// Pitch step; the pitch LFO offsets the frequency number before the octave
// shift
constexpr u32 scsp_device::pitch_step(slot_state const &slot, s32 plfo)
{
	int const shift = slot.oct + PHASE_SHIFT - 10;
	u32 const fn = (slot.fns ^ 0x400) + plfo;
	return (shift >= 0) ? (fn << shift) : (fn >> -shift);
}

// Key rate scaling: offset added to the 5-bit AR/D1R/D2R/RR values
constexpr int scsp_device::eg_krs(slot_state const &slot)
{
	if (slot.krs == 0xf) // scaling off
		return 0;
	return std::clamp<int>(slot.krs + slot.oct, 0, 0xf);
}

// Level change on the current sample for an effective rate (0-63)
u32 scsp_device::eg_increment(int rate) const
{
	// Step patterns. Below rate 48 the EG gets a chance to step once every
	// 2^(12 - rate / 4) samples and the pattern picks which of 8 such chances
	// step by 1; from rate 48 up it can step every other sample, by the
	// amounts in the second table times 2^((rate - 48) / 4) (8 from rate 60).
	static constexpr u8 EG_INC[2][8] = {
		{ 0, 1, 0, 1, 0, 1, 0, 1 },
		{ 0, 1, 1, 1, 0, 1, 1, 1 } };
	static constexpr u8 EG_INC_FAST[2][8] = {
		{ 1, 1, 1, 1, 1, 1, 1, 1 },
		{ 2, 1, 2, 1, 2, 1, 2, 1 } };

	// the effective rate is always even below 60, so only bit 1 picks a row
	if (rate < 2)
		return 0;
	if (rate < 48)
	{
		int const shift = 12 - (rate >> 2);
		if (m_eg_counter & util::make_bitmask<u32>(shift))
			return 0;
		return EG_INC[BIT(rate, 1)][(m_eg_counter >> shift) & 7];
	}
	if (m_eg_counter & 1)
		return 0;
	if (rate >= 60)
		return 8;
	return EG_INC_FAST[BIT(rate, 1)][(m_eg_counter >> 1) & 7] << ((rate - 48) >> 2);
}

// Advances the envelope by one sample, returns the attenuation to apply
// (10 bit, 0 = full level)
int scsp_device::eg_update(slot_state &slot)
{
	// 5-bit rate of the current phase, read live from the registers
	u8 const rates[4] = { slot.ar, slot.d1r, slot.d2r, slot.rr };
	int const rate = rates[slot.eg_state];
	int const krs = eg_krs(slot);
	int const prev = slot.eg_level;
	int const inc = eg_increment(std::min((rate + krs) << 1, 0x3f));

	if (slot.eg_state == EG_ATTACK)
	{
		// Exponential: each step removes 1/16 (times the increment) of the
		// remaining attenuation. With AR + KRS >= 0x20 the attack started at
		// full level (start_slot) and doesn't step at all.
		if (rate && inc && prev && ((rate + krs) < 0x20))
			slot.eg_level = prev - (((prev + 1) * inc + 15) >> 4);
		// with LPSLNK, decay 1 starts when playback reaches the loop start
		// instead (see update_slot)
		if (!slot.lpslnk && !prev)
			slot.eg_state = EG_DECAY1;
	}
	else
	{
		// Decay 1, decay 2 and release are linear in attenuation, up to the
		// 0x3ff maximum. A rate of 0 holds the level, so D2R = 0 sustains.
		int const step = rate ? inc : 0;
		slot.eg_level = std::min(prev + step, 0x3ff);

		// decay 2 takes over from the next sample once the upper 5 bits of
		// the attenuation match DL
		if ((slot.eg_state == EG_DECAY1) && ((prev >> 5) == slot.dl))
			slot.eg_state = EG_DECAY2;
	}

	// the slot stops playing once the attenuation reaches 0x3c0, in any phase
	if (slot.eg_level >= 0x3c0)
		slot.active = false;

	// EGHOLD keeps the output at full level during the attack, which still runs
	if ((slot.eg_state == EG_ATTACK) && slot.eghold)
		return 0;
	return slot.eg_level;
}

// Advances a slot's LFO by one sample. It runs all the time, whether the
// slot is playing or not (key on doesn't reset it).
void scsp_device::lfo_step(slot_state &slot)
{
	// samples per phase step for each LFOF value; a cycle is 256 steps, so
	// this runs from 0.17 Hz up to 172.3 Hz
	static constexpr u16 LFO_PERIOD[32] = {
		1020, 892, 764, 636, 508, 444, 380, 316, 252, 220, 188, 156, 124, 108, 92, 76,
		60, 52, 44, 36, 28, 24, 20, 16, 12, 10, 8, 6, 4, 3, 2, 1 };

	// The prescaler wraps every LFO_PERIOD samples and the phase steps when
	// it does. It keeps counting while LFORE holds the phase at the start of
	// the cycle.
	int const count = slot.lfo_prescale + 1;
	slot.lfo_prescale = (count < LFO_PERIOD[slot.lfof]) ? count : 0;
	if (slot.lfore)
		slot.lfo_phase = 0;
	else if (!slot.lfo_prescale)
		++slot.lfo_phase;
}

// Pitch LFO (PLFOS != 0): signed offset added to the frequency number
s32 scsp_device::plfo_value(slot_state const &slot) const
{
	u8 const p = slot.lfo_phase;
	s32 v;
	switch (slot.plfows)
	{
	case 0: // saw
		v = s8(p & 0xfe);
		break;
	case 1: // square
		v = BIT(p, 7) ? -0x80 : 0x7e;
		break;
	case 2: // triangle, starting from 0 going up
	{
		int const t = (BIT(p, 6) ? ~p : p) & 0x3f;
		v = BIT(p, 7) ? (-2 - (t << 1)) : (t << 1);
		break;
	}
	default: // noise
		v = s8(m_lfsr & 0xfe);
		break;
	}

	// PLFOS scales it by 2^(PLFOS - 7), it's then scaled with the frequency
	// number so the deviation is about +/- v/1024 of the pitch whatever FNS is
	v >>= 7 - slot.plfos;
	return (v * s32((slot.fns ^ 0x400) >> 4)) >> 6;
}

// Amplitude LFO: unsigned attenuation (same units as the envelope) to add
u32 scsp_device::alfo_value(slot_state const &slot) const
{
	if (!slot.alfos)
		return 0;

	u8 const p = slot.lfo_phase;
	u32 v;
	switch (slot.alfows)
	{
	case 0: // saw
		v = p & 0xfe;
		break;
	case 1: // square
		v = BIT(p, 7) ? 0xfe : 0x00;
		break;
	case 2: // triangle, starting from 0 going up
		v = ((BIT(p, 7) ? ~p : p) & 0x7f) << 1;
		break;
	default: // noise
		v = m_lfsr & 0xfe;
		break;
	}

	// ALFOS 7 gives up to 254 steps of 3/32 dB (about 24 dB)
	return v >> (7 - slot.alfos);
}

// Reads the sound memory at the play position, interpolated with 6
// fractional bits
s32 scsp_device::wave_sample(slot_state const &slot, slot_state const &next)
{
	// FM: the two sound stack inputs are summed, scaled by 2^(MDL - 16) and
	// added to the position in 1/64 sample units (MDL = 0xf modulates by up
	// to +/- 64 pi); the whole sample offset wraps at 11 bits
	s32 mod = 0;
	if (slot.mdl >= 5) // MDL 0-4 is no modulation
	{
		s32 const in = m_sound_stack[(m_stack_ptr + slot.mdxsl) & 0x3f] + m_sound_stack[(m_stack_ptr + slot.mdysl) & 0x3f];
		mod = ((in << 6) >> (16 - slot.mdl)) & ~1;
	}

	// The second sample is the one after the play position in memory, also
	// at a loop point (the manual has the LSA and LEA samples hold the same
	// value). It's read in the next slot's turn, so the fraction carried
	// into its modulated address comes from the next slot's phase, as in
	// Mednafen and Ymir. Without modulation there's no carry either way.
	s32 const pos1 = mod + ((slot.cur_addr >> (PHASE_SHIFT - 6)) & 0x3f);
	s32 const pos2 = mod + ((next.cur_addr >> (PHASE_SHIFT - 6)) & 0x3f);
	u32 const base = slot.cur_addr >> PHASE_SHIFT;
	u32 const addr1 = base + util::sext(pos1 >> 6, 11);
	u32 const addr2 = base + 1 + util::sext(pos2 >> 6, 11);

	s32 s1, s2;
	if (slot.pcm8b)
	{
		s1 = s16(u16(read_byte(slot.sa + addr1) << 8) ^ slot.sb_xor);
		s2 = s16(u16(read_byte(slot.sa + addr2) << 8) ^ slot.sb_xor);
	}
	else
	{
		s1 = s16(read_word((slot.sa & ~1) + (addr1 << 1)) ^ slot.sb_xor);
		s2 = s16(read_word((slot.sa & ~1) + (addr2 << 1)) ^ slot.sb_xor);
	}
	return s1 + (((s2 - s1) * (pos1 & 0x3f)) >> 6);
}

// Moves the play position on by a step and applies the loop mode. Playing
// backwards, the position can go below 0.
void scsp_device::advance_slot(slot_state &slot, u32 step)
{
	u32 &a = slot.cur_addr;
	if (slot.backwards)
		a -= step;
	else
		a += step;

	u32 const smp = a >> PHASE_SHIFT;
	u32 const lsa = u32(slot.lsa) << PHASE_SHIFT;
	u32 const lea = u32(slot.lea) << PHASE_SHIFT;
	bool const below_start = slot.backwards && ((smp < slot.lsa) || BIT(a, 31));

	if ((smp >= slot.lsa) && !slot.backwards && slot.lpslnk && (slot.eg_state == EG_ATTACK))
		slot.eg_state = EG_DECAY1;

	switch (slot.lpctl)
	{
	case 0: // no loop: playback stops at the end, the envelope carries on
		if ((smp >= slot.lsa) && (smp >= slot.lea))
			slot.active = false;
		break;
	case 1: // normal loop
		if (smp >= slot.lea)
			a = lsa + (a - lea);
		break;
	case 2: // reverse loop: forwards to the loop start, then backwards from the end
		if (below_start)
		{
			a = lea - (lsa - a);
		}
		else if (!slot.backwards && (smp >= slot.lsa))
		{
			a = lea - (a - lsa);
			slot.backwards = true;
		}
		break;
	case 3: // ping-pong
		if (below_start)
		{
			a = lsa + (lsa - a);
			slot.backwards = false;
		}
		else if (!slot.backwards && (smp >= slot.lea))
		{
			a = lea - (a - lea);
			slot.backwards = true;
		}
		break;
	}
}

s32 scsp_device::update_slot(slot_state &slot, slot_state const &next)
{
	u32 step = slot.step;
	if (slot.plfos)
		step = pitch_step(slot, plfo_value(slot));

	// Sound memory isn't read any more once playback has stopped (at the end
	// without a loop, or at the envelope cutoff). The noise and zero sources
	// keep going, and with SDIR, which bypasses the envelope, they still
	// reach the outputs.
	s32 sample;
	if (slot.ssctl == 0) // sound memory
		sample = slot.active ? wave_sample(slot, next) : 0;
	else if (slot.ssctl == 1) // noise
		sample = s16(u16((m_lfsr & 0xff) << 8) ^ slot.sb_xor);
	else // no sound
		sample = s16(slot.sb_xor);

	// the LFO and the noise generator step between the sample (and pitch LFO)
	// fetch and the amplitude LFO fetch, whether the slot is playing or not
	lfo_step(slot);
	m_lfsr = next_lfsr(m_lfsr);

	if (slot.active)
		advance_slot(slot, step);

	// the envelope keeps running when playback has stopped (it's visible
	// through the MSLC monitor) and when SDIR bypasses it
	int const eg = eg_update(slot);
	if (!slot.sdir)
	{
		// envelope, total level and amplitude LFO add up to one attenuation
		// in 3/32 dB steps (0x40 = 6 dB), applied as a piecewise linear
		// exponential
		int const att = std::min<int>(eg + (slot.tl << 2) + alfo_value(slot), 0x3ff);
		sample = (sample * ((att & 0x3f) ^ 0x7f)) >> ((att >> 6) + 7);
	}

	return sample;
}

// Adds a sample to the stereo mix. The send level attenuates both sides in
// 6 dB steps (7 is 0 dB, 0 is off). The pan attenuates one side further in
// 3 dB steps (0x0f is off), and PAN bit 4 picks that side.
void scsp_device::add_output(s32 (&mix)[2], s32 sample, u8 level, u8 pan)
{
	if (!level)
		return;

	u32 const send_steps = (7 - level) * 2;
	u32 const pan_steps = pan & 0x0f;
	int const panned_side = BIT(pan, 4);
	mix[panned_side ^ 1] += attenuate_3db(sample, send_steps) >> 14;
	if (pan_steps != 0x0f)
		mix[panned_side] += attenuate_3db(sample, send_steps + pan_steps) >> 14;
}

void scsp_device::do_master_samples(sound_stream &stream)
{
	// master volume in 3 dB steps, 0 is mute
	static constexpr u16 MVOL_GAIN[16] = { 0, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256 };

	for (int s = 0; s < stream.samples(); ++s)
	{
		s32 mix[2] = { 0, 0 };

		++m_eg_counter;

		// The DSP processes the MIXS accumulated by the slots during the
		// previous sample, so the effect path lags the direct path by one
		// sample. Its EFREG output is mixed into this sample below.
		m_dsp.step();

		for (int i = 0; i < std::size(m_slots); i++)
		{
			// with SDIR the raw sample goes everywhere, past EG, TL and ALFO
			// (Flash Beats keys its SFX with SDIR=1 and TL=0xff, and routes
			// its in-game/"Voice" SFX only through the DSP)
			slot_state &slot = m_slots[i];
			s32 const out = update_slot(slot, m_slots[(i + 1) % std::size(m_slots)]);
			if (slot.imxl)
				m_dsp.mixs[slot.isel] += (out << 4) >> (slot.imxl ^ 7);
			add_output(mix, out, slot.disdl, slot.dipan);

			// What this slot sends to the sound stack; with STWINH its stack
			// entry is left as it is
			m_delay_buf[m_delay_ptr] = s16(out);
			m_delay_inhibit[m_delay_ptr] = slot.stwinh;

			// the output of the slot processed FM_DELAY - 1 slots ago reaches
			// the stack now, so the newest output a slot can modulate with
			// comes from FM_DELAY slots before it
			u8 const oldest = (m_delay_ptr + 1) % FM_DELAY;
			if (!m_delay_inhibit[oldest])
				m_sound_stack[(m_stack_ptr - (FM_DELAY - 1)) & 0x3f] = m_delay_buf[oldest];
			m_stack_ptr = (m_stack_ptr + 1) & 0x3f;
			m_delay_ptr = (m_delay_ptr + 1) % FM_DELAY;
		}

		for (int i = 0; i < std::size(m_dsp.efreg); ++i)
			add_output(mix, m_dsp.efreg[i], m_slots[i].efsdl, m_slots[i].efpan);

		// EXTS0/1 (CD-DA) use the effect send level and pan of slots 16/17
		for (int i = 0; i < std::size(m_dsp.exts); ++i)
		{
			slot_state const &slot = m_slots[16 + i];
			m_dsp.exts[i] = s16(std::clamp<s32>(s32(stream.get(i, s) * 32768.0), -32768, 32767));
			// !EFSDL case testable in saturn Multiplayer with Audio CD with default values.
			if (slot.efsdl)
				add_output(mix, m_dsp.exts[i], slot.efsdl, slot.efpan);
			else
				add_output(mix, m_dsp.exts[i], slot.disdl, slot.dipan);
		}

		// the master volume applies before the 16-bit clamp
		for (int ch = 0; ch < 2; ch++)
			stream.put_int_clamp(ch, s, (mix[ch] * MVOL_GAIN[m_mvol]) >> 8, 32768);
	}
}


//**************************************************************************
//  DMA
//**************************************************************************

// TODO: this needs to be timer-ized
// Very likely this is burst too.
// - darius2j uses this at startup with DGATE enabled
void scsp_device::exec_dma()
{
	LOGMASKED(LOG_DMA, "%s: DMA DMEA %05x DRGA %03x DTLG %03x DGATE %d DDIR %d\n",
			machine().describe_context(), m_dma_dmea, m_dma_drga, m_dma_dtlg, m_dma_dgate ? 1 : 0, m_dma_ddir ? 1 : 0);

	// the transfer can overwrite a playing waveform or read what the DSP
	// writes to sound memory, so bring the output up to date first
	m_stream->update();

	// The parameters are kept as they are, even if the transfer writes over
	// the DMA registers, as Mednafen does. Ymir advances DMEA and DRGA and
	// counts DTLG down to 0 instead; which the hardware does is unknown.
	u32 const dmea = m_dma_dmea;
	u16 const drga = m_dma_drga;
	u16 const dtlg = m_dma_dtlg;
	bool const dgate = m_dma_dgate;
	bool const ddir = m_dma_ddir;

	u32 mem = dmea;
	u16 reg = drga;
	for (int i = 0; i < dtlg; i += 2)
	{
		if (ddir) // registers to memory
		{
			space().write_word(mem, dgate ? 0 : read((reg & 0xffe) >> 1));
			if (!dgate)
				reg += 2;
			mem += 2;
		}
		else // memory to registers
		{
			write((reg & 0xffe) >> 1, dgate ? 0 : read_word(mem));
			if (!dgate)
				mem += 2;
			reg += 2;
		}
	}

	m_dma_dmea = dmea;
	m_dma_drga = drga;
	m_dma_dtlg = dtlg;
	m_dma_dgate = dgate;
	m_dma_ddir = ddir;

	// DMA end interrupt, pending for both CPUs
	m_scipd |= 1 << SCI_DMA;
	check_pending_irq();
	main_check_pending_irq(1 << SCI_DMA);
}


//**************************************************************************
//  MIDI
//**************************************************************************

void scsp_device::tra_callback()
{
	m_midi_out_cb(transmit_register_get_data_bit());
}

void scsp_device::tra_complete()
{
	// start on the next byte waiting in the output FIFO
	if (m_midi_out_count)
	{
		transmit_register_setup(m_midi_out_fifo[m_midi_out_r]);
		m_midi_out_r = (m_midi_out_r + 1) % MIDI_FIFO_SIZE;
		--m_midi_out_count;
	}
}

void scsp_device::rcv_complete()
{
	receive_register_extract();
	if (m_midi_in_count == MIDI_FIFO_SIZE)
	{
		// input FIFO full: the byte is lost
		m_midi_in_overflow = true;
		logerror("MIDI input overflow, %02x lost\n", get_received_char());
	}
	else
	{
		m_midi_in_fifo[(m_midi_in_r + m_midi_in_count) % MIDI_FIFO_SIZE] = get_received_char();
		++m_midi_in_count;
	}

	check_pending_irq();
}
