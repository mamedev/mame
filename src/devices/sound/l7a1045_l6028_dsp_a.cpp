// license:BSD-3-Clause
// copyright-holders:R. Belmont, O. Galibert
/**************************************************************************************************

    L7A1045 L6028 DSP-A (called just "L6028" on the Akai schematics)
    (QFP120 package)
    Emulation by R. Belmont and O. Galibert
    Thanks to Happy for invaluable reverse-engineering assistance.
    Thanks also to original authors David Haywood, Angelo Salese, and ElSemi.

    This is the audio chip used in the following:
    * SNK Hyper NeoGeo 64 (arcade platform)
    * AKAI MPC2000 Classic (sampler/synth)
    * AKAI MPC2000XL (sampler/synth)
    * AKAI MPC3000 (sampler/synth)
    * AKAI S2000 (rack mount sampler)
    * AKAI S3000 / CD3000 (rack mount samplers)
    * AKAI S3000XL / CD3000XL (rack mount samplers)
    * AKAI S3200 (rack mount sampler)

    Paired with an NEC V53 CPU in all cases.

    The chip has a total of 10 unique outputs, 8 individual outputs and a stereo pair.  Each voice
    can be sent to an individual output, the stereo pair, or both.

    Companion chips include
    L7A0906 L6029 DFL - "second digital filter"
    L7A1414 L6038 DFX - digital multi-effects processor (S3200, optional add-on for S2000 and S3000)

    The chip uses 8-point windowed sinc interpolation (up from 4 on the S1000).  A good read about
    how that works is at https://www.dsprelated.com/freebooks/pasp/Windowed_Sinc_Interpolation.html

    The DSP takes 16 bytes of space (8 16-bit words) in the CPU memory map
    0  ---- rrrr ---v vvvv
        v = voice (0-31)
        r = register in the channel

    1  xxxx xxxx xxxx xxxx
    2  xxxx xxxx xxxx xxxx
    3  xxxx xxxx xxxx xxxx
        Currently selected voice register contents (see below)

    4  ---- ---k -??? ????
        k = key on the selected voice (and pending voices on the MPC2000XL)
        V53 writes 0x004f here to cause a DMA request,
        which will then send the key on command to this register.

    5  ---- ---- ---- ----
        Master output level on the Akai MPC2000 (V53 I/O port 0x008a).
        OS 1.72 writes 0-15.  It displays 1-15 in 6 dB steps from -72 to
        +12 dB (13 = 0 dB) and handles 0 separately.  The exact hardware
        gain curve has not been measured.
        HNG64 also writes this when F1 0x commands are received from the MIPS.

    6  ---- ---- ---- ----
        Performs an atomic update where all 48 bits of the current voice's
        current register are zeroed all at once.  (Are they zeroed or are 3
        copies of what's written here put into them?)


    Voice register format (thanks to Happy for reverse-engineering assistance):
       offset 2           offset 1           offset 0
       fedcba9876543210 | fedcba9876543210 | fedcba9876543210

    0  ffffffffssssaaaa   aaaaaaaaaaaaaaaa   aaaa------------
        f = flags?  always 01
        s = 0 for RAM address space, 1 for ROM address space
        a = sample start address (24 bits, 16 MiB addressable)

        For DMA, this is set to the DMA start address on channel 0
        and it's expected to increment for each word transferred.
        Setting the sample format field to 8 bit apparently causes
        the

    1  ffffffff----aaaa   aaaaaaaaaaaaaaaa   rrrrrrrrrrrrrrrr
        f = flags.  0 for loop encoded by distance from sample end, 1 for loop encoded as an absolute address (see register 2)
        a = sample end address, bits 23-4
        r = sample rate in 4.12 fixed point relative to 44100 Hz (0x1000 = 44100 Hz)

        For DMA, this register on channel 0 appears to be an inverted address mask?
        Given a DMA of 0x1000 words, this is typically set to 0xfffff1000.

    If the flags field of register 1 is 0, register 2 is encoded like this:
    2  ----------------   mmmmmmmmmmmmmmmm   bbbbbbbbbbbbbbbb
        b = loop length.  Loop start = sample end - loop length.
        m = 2's complement negative of the loop length multiplier, in the same
            4.12 fixed point format as the sample rate.
            A multiplier of 0x1000 means b is exactly the loop length, whereas
            a multiplier of 0x0800 means b is double the loop length so you must
            divide it by 2 to get the actual loop length.

    If the flags field of register 1 is 1, register 2 is encoded like this:
    2  ----------------   aaaaaaaaaaaaaaaa   aaaa--------AAAA
        a = loop start address, bits 19-0
        A = loop start address, bits 23-20

    3  ----------------   vvvvvvvvvvvvvvvv   ----------------
        v = volume envelope starting value (16 bit unsigned)

    4  ----------------   vvvvvvvvvvvvvvvv   rrrrrrrrrrrrrrrr
        v = volume envelope target value
        r = volume envelope rate in 8.8 fixed point (0x100 = change the
            volume by 1 sample per sample)

    5  ----------------   cccccccccccccccc   ----------------
        c = lowpass filter cutoff frequency (16 bit, 0xffff = the Nyquist frequency)

    6  ----------------   ccccccccccccRRRR   rrrrrrrrrrrrrrrr]
        c = filter cutoff frequency target bits 15-4
        R = filter resonance (4 bits, 0 = 1.0, 0xf = 0.0)
        r = filter cutoff frequency envelope rate in 8.8 fixed point

    7  ----------------   vvvvvvvveeeedddd   llllllllrrrrrrrr left/right volume
        e = delay effect parameters, unknown encoding
        d = routing destination
            0xf means "send to delay effect"
            0-7 sends to one of the individual outputs as follows:
            5, 1, 4, 0, 7, 3, 6, 2 maps to outputs 0-7 in order.
        l = left volume (8 bit, 0-255)
        r = right volume (8 bit, 0-255)
        v = destination send volume (8 bit, 0-255)

    8  ----------------   ----------------   ---------------- (written as an atomic update)

    9  ----------------   ----------------   ---------------- (written as an atomic update)

    a  ----------------   aaaaaaaaaaaaaaaa   vvvvvvvvvvvvvvdd
        a is sample address in 0x10000 sample buffer
        v is volume level
        d is destination, 00 left channel, 01 right channel, 10 ??, 11 feedback to delay buffer

    TODO:
    - How does the delay effect work?
    - Verify interpolation coefficients, precision, and start/loop padding against hardware.

    Delay effect notes from the S3000's editor page.
    All of these writes are register A, the voice number seems to be
    the function select.
    1 & 2 are the first stage volume and routing
    5 is first stage feedback amount
    12 & 13 are the second stage volume and routing
    16 is second stage feedback amount
    18 & 19 are the third stage volume and routing
    20 & 21 are the final output volume and routing
    22 is third stage feedback amount

**************************************************************************************************/

#include "emu.h"
#include "l7a1045_l6028_dsp_a.h"
#include "debugger.h"

#include <array>
#include <bit>
#include <cmath>
#include <numbers>

#define LOG_REGISTERS           (1U << 1)
#define LOG_READBACK_POSITION   (1U << 2)
#define LOG_READBACK_VOL        (1U << 3)
#define LOG_READBACK_FILTER     (1U << 4)
#define LOG_KEYON               (1U << 5)
#define LOG_DMA                 (1U << 6)

#define VERBOSE (0)

#define LOG_OUTPUT_FUNC osd_printf_info
#include "logmacro.h"

enum
{
	L6028_Start = 0,
	L6028_End,
	L6028_Loop_Start,
	L6028_Volume_Env,
	L6028_Volume_Env_Target,
	L6028_Filter_Env,
	L6028_Filter_Env_Target,
	L6028_Mixer_Params
};

static constexpr int CONTROL_DMA_START      = 6;
static constexpr int CONTROL_KEY_ON         = 8;

DEFINE_DEVICE_TYPE(L7A1045, l7a1045_sound_device, "l7a1045", "L7A1045 L6028 DSP-A")

// channel mapping is weird
static constexpr int channel_remap[8] = { 3, 1, 7, 5, 2, 0, 6, 4 };

namespace {

// Windowed sinc interpolator.  Coefficients are textbook; they may differ on the
// L6028 but would likely require a decap to recover.
// Tap k is sinc(f-k) * (1 + cos(pi*(f-k)/4))/2, k = -3..4, normalized per phase.
const std::array<std::array<int32_t, 8>, 0x1000> interpolation_coefficients = []
{
	std::array<std::array<int32_t, 8>, 0x1000> result{};
	result[0][3] = 1 << 30;
	for (int phase = 1; phase <= 0x800; phase++)
	{
		std::array<double, 8> weights;
		double total = 0;
		for (int tap = 0; tap < 8; tap++)
		{
			const double x = std::numbers::pi * (double(phase) / 0x1000 - (tap - 3));
			weights[tap] = (std::sin(x) / x) * (1.0 + std::cos(x / 4.0)) / 2.0;
			total += weights[tap];
		}

		int32_t residual = 1 << 30;
		for (int tap = 0; tap < 8; tap++)
		{
			result[phase][tap] = (phase == 0x800 && tap >= 4)
				? result[phase][7 - tap]
				: int32_t(std::lround(weights[tap] * (1 << 30) / total));
			residual -= result[phase][tap];
		}

		if (phase == 0x800)
		{
			result[phase][3] += residual / 2;
			result[phase][4] += residual / 2;
		}
		else
		{
			result[phase][3] += residual;
			for (int tap = 0; tap < 8; tap++)
				result[0x1000 - phase][7 - tap] = result[phase][tap];
		}
	}
	return result;
}();

} // anonymous namespace

l7a1045_sound_device::l7a1045_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, L7A1045, tag, owner, clock),
	  device_sound_interface(mconfig, *this),
	  device_memory_interface(mconfig, *this),
	  m_drq_handler(*this),
	  m_stream(nullptr),
	  m_key(0),
	  m_control(0),
	  m_dma_timer(nullptr),
	  m_cur_channel(0),
	  m_cur_register(0),
	  m_sample_rate(44100.0),
	  m_mem_config("l6028", ENDIANNESS_LITTLE, 16, 25),
	  m_rom_config("l6028_rom", ENDIANNESS_LITTLE, 16, 25)
{
}

void l7a1045_sound_device::map(address_map &map)
{
	map(0x0000, 0x0001).w(FUNC(l7a1045_sound_device::voice_select_w));
	map(0x0002, 0x0007).rw(FUNC(l7a1045_sound_device::voiceregs_r), FUNC(l7a1045_sound_device::voiceregs_w));
	map(0x0008, 0x0009).rw(FUNC(l7a1045_sound_device::control_r), FUNC(l7a1045_sound_device::control_w));
	map(0x000c, 0x000d).w(FUNC(l7a1045_sound_device::atomic_w));
}

device_memory_interface::space_config_vector l7a1045_sound_device::memory_space_config() const
{
	return space_config_vector
	{
		std::make_pair(AS_DATA, &m_mem_config),
		std::make_pair(AS_IO, &m_rom_config)
	};
}

void l7a1045_sound_device::device_start()
{
	space(AS_DATA).cache(m_cache);
	space(AS_IO).cache(m_rom_cache);

	// Allocate the stream
	m_sample_rate = clock() / 768.0f;
	m_stream = stream_alloc(0, 10, m_sample_rate);

	m_dma_timer = timer_alloc(FUNC(l7a1045_sound_device::dma_timer_callback), this);

	save_item(STRUCT_MEMBER(m_voice, loop_start));
	save_item(STRUCT_MEMBER(m_voice, start));
	save_item(STRUCT_MEMBER(m_voice, end));
	save_item(STRUCT_MEMBER(m_voice, step));
	save_item(STRUCT_MEMBER(m_voice, pos));
	save_item(STRUCT_MEMBER(m_voice, frac));
	save_item(STRUCT_MEMBER(m_voice, sample_history));
	save_item(STRUCT_MEMBER(m_voice, history_count));
	save_item(STRUCT_MEMBER(m_voice, l_volume));
	save_item(STRUCT_MEMBER(m_voice, r_volume));
	save_item(STRUCT_MEMBER(m_voice, env_volume));
	save_item(STRUCT_MEMBER(m_voice, env_target));
	save_item(STRUCT_MEMBER(m_voice, env_step));
	save_item(STRUCT_MEMBER(m_voice, env_pos));
	save_item(STRUCT_MEMBER(m_voice, flt_freq));
	save_item(STRUCT_MEMBER(m_voice, flt_target));
	save_item(STRUCT_MEMBER(m_voice, flt_step));
	save_item(STRUCT_MEMBER(m_voice, flt_pos));
	save_item(STRUCT_MEMBER(m_voice, flt_resonance));
	save_item(STRUCT_MEMBER(m_voice, b));
	save_item(STRUCT_MEMBER(m_voice, l));
	save_item(STRUCT_MEMBER(m_voice, send_dest));
	save_item(STRUCT_MEMBER(m_voice, send_level));
	save_item(STRUCT_MEMBER(m_voice, sample_type));
	save_item(NAME(m_key));
	save_item(NAME(m_pending_key));
	save_item(NAME(m_env_cleared));
	save_item(NAME(m_cur_channel));
	save_item(NAME(m_cur_register));
	save_item(NAME(m_regs));
}

void l7a1045_sound_device::device_reset()
{
	m_key = 0;
	m_pending_key = 0;
	m_env_cleared = 0;
	for (auto &voice : m_voice)
	{
		voice.history_count = 0;
	}
}

void l7a1045_sound_device::advance_history(l7a1045_voice &voice, uint32_t address, uint32_t count)
{
	// Record source samples crossed, not the previous output samples.  Only the
	// final three addresses matter even when the pitch skips many source samples.
	if (count >= 3)
	{
		for (int i = 0; i < 3; i++)
		{
			voice.sample_history[i] = address + count - 1 - i;
		}
		voice.history_count = 3;
	}
	else
	{
		for (uint32_t i = 0; i < count; i++)
		{
			voice.sample_history[2] = voice.sample_history[1];
			voice.sample_history[1] = voice.sample_history[0];
			voice.sample_history[0] = address + i;
			voice.history_count = std::min<int>(voice.history_count + 1, 3);
		}
	}
}

int32_t l7a1045_sound_device::read_sample(uint8_t sample_type, uint32_t address)
{
	if (sample_type == 0) // 16-bit linear, little-endian RAM
	{
		return int16_t(m_cache.read_word(address << 1));
	}

	// 12-bit non-linear ROM, encoded into 8 bits.  Expand before interpolation.
	const uint8_t data = m_rom_cache.read_byte(address);
	const int32_t mantissa = (data >> 2) - (BIT(data, 7) ? 0x40 : 0);
	return mantissa * (1 << (4 + 2 * (~data & 3)));
}

int32_t l7a1045_sound_device::interpolated_sample(const l7a1045_voice &voice, uint32_t address, uint32_t frac)
{
	if (voice.sample_type > 1)
	{
		logerror("l7a1045: unknown sample type %d\n", voice.sample_type);
		return 0;
	}

	const int32_t sample = read_sample(voice.sample_type, address);
	if (!frac)
	{
		return sample;
	}

	// loop_start actually holds a length.
	const uint32_t loop_length = voice.loop_start;
	const bool valid_loop = (voice.end > voice.start) && loop_length && (loop_length <= voice.end - voice.start);
	if (address < voice.start || address >= voice.end || (!valid_loop && (voice.end - address <= 4)))
	{
		return sample;
	}

	const auto &coefficients = interpolation_coefficients[frac];
	int64_t result = int64_t(sample) * coefficients[3];
	for (int i = 0; i < voice.history_count; i++)
	{
		result += int64_t(read_sample(voice.sample_type, voice.sample_history[i])) * coefficients[2 - i];
	}

	// Missing history at a restart is zero.  Lookahead follows the logical loop;
	// whether the chip instead reads firmware-supplied guard samples needs testing.
	for (int i = 4; i < 8; i++)
	{
		if (++address == voice.end)
		{
			address = voice.end - loop_length;
		}
		result += int64_t(read_sample(voice.sample_type, address)) * coefficients[i];
	}

	// Round symmetrically, with headroom for sinc overshoot at the filter input.
	return (result < 0) ? -((-result + (int64_t(1) << 29)) >> 30) : ((result + (int64_t(1) << 29)) >> 30);
}

void l7a1045_sound_device::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < NUM_VOICES; i++)
	{
		if (m_key & (1 << i))
		{
			l7a1045_voice *vptr = &m_voice[i];

			uint32_t start = vptr->start;
			const uint32_t end = vptr->end;
			const uint32_t step  = vptr->step;

			uint32_t pos = vptr->pos;
			uint32_t frac = vptr->frac;

			for (int j = 0; j < stream.samples(); j++)
			{
				const uint32_t previous_address = start + pos;
				const uint32_t advance = frac >> 12;
				pos += advance;
				frac &= 0xfff;

				if ((end > start) && ((start + pos) >= end))
				{
					if (previous_address < end)
					{
						advance_history(*vptr, previous_address, end - previous_address);
					}
					else
					{
						vptr->history_count = 0;
					}

					// Preserve the existing transport's discarded integer overshoot.
					pos = (vptr->end - vptr->start) - vptr->loop_start;
				}
				else
				{
					advance_history(*vptr, previous_address, advance);
				}

				const int32_t sample = interpolated_sample(*vptr, start + pos, frac);
				frac += step;

				// volume envelope processing
				vptr->env_pos += vptr->env_step;
				const int steps = ((uint32_t)vptr->env_pos / 0x100);
				if (steps > 0)
				{
					if (vptr->env_volume < vptr->env_target)
					{
						vptr->env_volume += std::min(steps, (vptr->env_target - vptr->env_volume));
					}
					else if (vptr->env_volume > vptr->env_target)
					{
						vptr->env_volume -= std::min(steps, (vptr->env_volume - vptr->env_target));
					}
				}
				vptr->env_pos &= 0xff;

				// filter envelope processing
				vptr->flt_pos += vptr->flt_step;
				const int flt_steps = ((uint32_t)vptr->flt_pos / 0x100);
				if (flt_steps > 0)
				{
					if (vptr->flt_freq < vptr->flt_target)
					{
						vptr->flt_freq += std::min(flt_steps, (vptr->flt_target - vptr->flt_freq));
					}
					else if (vptr->flt_freq > vptr->flt_target)
					{
						vptr->flt_freq -= std::min(flt_steps, (vptr->flt_freq - vptr->flt_target));
					}
				}
				vptr->flt_pos &= 0xff;

				// low pass filter processing using a chamberlin configuration
				// q is 0..1 where 1 is normal and 0 is self-resonating
				// k is 0..2 where 2 is nyquist (2 * sin(pi * fc/fs))
				//    B(0) = L(0) = 0
				//    H' = x0 - L - B  (highpass)
				//    B' = B + k * H'  (bandpass)
				//    L' = L + k * B'  (lowpass)
				//    y0 = L'
				// (fwiw, if you want notch it's H' + L)

				const int64_t h = int64_t(sample) - vptr->l - vptr->b + ((int64_t(vptr->flt_resonance) * vptr->b) >> 4);
				vptr->b += (vptr->flt_freq * h) >> 15;
				vptr->l += (int64_t(vptr->flt_freq) * vptr->b) >> 15;

				const int32_t fout = vptr->l;
				const int64_t left = (fout * (uint64_t(vptr->l_volume) * uint64_t(vptr->env_volume))) >> 24;
				const int64_t right = (fout * (uint64_t(vptr->r_volume) * uint64_t(vptr->env_volume))) >> 24;
				stream.add_int(0, j, left, 32768);
				stream.add_int(1, j, right, 32768);

				if (vptr->send_level > 0)
				{
					const int dest = vptr->send_dest & 0xf;
					if (dest != 0xf)
					{
						const int64_t send = (fout * (uint64_t(vptr->send_level) * uint64_t(vptr->env_volume))) >> 24;
						stream.add_int(2 + channel_remap[dest], j, send, 32768);
					}
				}
			}

			vptr->pos = pos;
			vptr->frac = frac;
		}
	}
}

void l7a1045_sound_device::voice_select_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	// ---- rrrr 000c cccc
	// r = register
	// c = channel

	m_stream->update();

	if (ACCESSING_BITS_0_7)
	{
		m_cur_channel = data;
		if (m_cur_channel & 0xe0)
		{
			logerror("%s l7a1045_sound_select_w unknown channel %01x\n", machine().describe_context(), m_cur_channel & 0xff);
		}
		m_cur_channel &= 0x1f;
	}

	if (ACCESSING_BITS_8_15)
	{
		m_cur_register = (data >> 8);
		if (m_cur_register > 0x0a)
		{
			logerror("%s l7a1045_sound_select_w unknown register %01x\n", machine().describe_context(), m_cur_register & 0xff);
		}
		m_cur_register &= 0x0f;
	}
}

uint16_t l7a1045_sound_device::voiceregs_r(offs_t offset)
{
	const l7a1045_voice *vptr = &m_voice[m_cur_channel];

	m_stream->update();

	// refresh the register shadow from the current voice status if necessary
	switch (m_cur_register)
	{
	case L6028_Start:
	{
		const uint32_t current_addr = vptr->start + vptr->pos;

		// Reads back the current playback position in the original register 0 format.
		// (roadedge at 0x9DA0)
		m_regs[0][m_cur_channel] &= 0xfff0'0000'0000;
		m_regs[0][m_cur_channel] |= (uint64_t(current_addr) << 12);
		m_regs[0][m_cur_channel] |= vptr->frac & 0x0fff;

		LOGMASKED(LOG_READBACK_POSITION, "ch %d cur pos %08x final %012llx (%s)\n", m_cur_channel, current_addr, m_regs[L6028_Start][m_cur_channel], machine().describe_context());
	}
	break;

	case L6028_Volume_Env:
		m_regs[L6028_Volume_Env][m_cur_channel] &= 0xffff'0000'ffff;
		m_regs[L6028_Volume_Env][m_cur_channel] |= (uint64_t(vptr->env_volume) << 16);
		LOGMASKED(LOG_READBACK_VOL, "ch %d read env vol %x => %012llx (%s)\n", m_cur_channel, vptr->env_volume, m_regs[L6028_Volume_Env][m_cur_channel], machine().describe_context());
		break;

	case L6028_Filter_Env:
		m_regs[L6028_Filter_Env][m_cur_channel] &= 0xffff'0000'ffff;
		m_regs[L6028_Filter_Env][m_cur_channel] |= (uint64_t(vptr->flt_freq) << 16);
		LOGMASKED(LOG_READBACK_FILTER, "ch %d read filter cutoff %x => %012llx\n", m_cur_channel, vptr->flt_freq, m_regs[L6028_Filter_Env][m_cur_channel]);
		break;
	}

	return (m_regs[m_cur_register][m_cur_channel] >> (offset * 16)) & 0xffff;
}

void l7a1045_sound_device::voiceregs_w(offs_t offset, uint16_t data)
{
	l7a1045_voice* const vptr = &m_voice[m_cur_channel];
	const uint64_t offset_mask[3] = { 0xffff'ffff'0000ULL, 0xffff'0000'ffffULL, 0x0000'ffff'ffffULL };

	m_stream->update();

	m_regs[m_cur_register][m_cur_channel] &= offset_mask[offset];
	m_regs[m_cur_register][m_cur_channel] |= (uint64_t(data) << (offset * 16));

	LOGMASKED(LOG_REGISTERS, "ch %d reg %x: write %04x offset %d = %012llx\n", m_cur_channel, m_cur_register, data, offset, m_regs[m_cur_register][m_cur_channel]);

	switch (m_cur_register)
	{
		// sample start address
		case L6028_Start:
			vptr->start = (m_regs[L6028_Start][m_cur_channel] >> 12) & 0x00ff'ffff;
			vptr->sample_type = (m_regs[L6028_Start][m_cur_channel] >> 36) & 0xf;

			// clear the pos on start writes (required for DMA tests on MPC3000, and HNG64 likes to leave voices keyed on and just write new parameters)
			vptr->pos = 0;
			vptr->frac = 0;
			vptr->history_count = 0;
			vptr->env_pos = 0;
			// clear the filter state too
			vptr->flt_pos = 0;
			vptr->l = vptr->b = 0;

			if (offset == 2)
			{
				m_regs[L6028_Loop_Start][m_cur_channel] = 0;
				m_pending_key &= ~(1U << m_cur_channel);
				m_env_cleared &= ~(1U << m_cur_channel);
			}
			break;

		// loop end address and pitch step
		case L6028_End:
			vptr->end = (m_regs[L6028_End][m_cur_channel] >> 12) & 0x00ff'fff0;

			vptr->step = m_regs[1][m_cur_channel] & 0xffff;
			if (offset == 2)
			{
				recalc_loop_start(m_cur_channel);
			}
			break;

		// loop start
		case L6028_Loop_Start:
			recalc_loop_start(m_cur_channel);
			break;

		// starting envelope volume
		case L6028_Volume_Env:
			m_pending_key &= ~(1U << m_cur_channel);
			m_env_cleared &= ~(1U << m_cur_channel);
			vptr->env_volume = (m_regs[L6028_Volume_Env][m_cur_channel] & 0xffff'0000) >> 16;
			vptr->env_pos = 0;

			// MPC3000 writes timed 0 to offset 0 to silence
			if (offset == 0 && data == 0)
			{
				m_key &= ~(1U << m_cur_channel);
			}
			break;

		// envelope target volumes plus step rate
		case L6028_Volume_Env_Target:
			vptr->env_target = (m_regs[L6028_Volume_Env_Target][m_cur_channel] & 0xffff'0000) >> 16;
			vptr->env_step = m_regs[L6028_Volume_Env_Target][m_cur_channel] & 0xffff;
			if (m_grouped_key_on && offset == 1)
			{
				// Infer a new attack from an atomic clear followed by a
				// target with bit 15 set. Live envelope updates must not
				// retrigger a voice at the next unrelated key-on.
				uint32_t const bit = 1U << m_cur_channel;
				if (!BIT(data, 15))
					m_pending_key &= ~bit;
				else if (m_env_cleared & bit)
					m_pending_key |= bit;
				m_env_cleared &= ~bit;
			}
			break;

		// reg 5 = starting lowpass cutoff frequency
		case L6028_Filter_Env:
			if (vptr->flt_pos == 0)
			{
				vptr->flt_freq = (m_regs[L6028_Filter_Env][m_cur_channel] & 0xffff'0000) >> 16;
			}
			break;

		// reg 6 = lowpass cutoff target, resonance, and step rate
		case L6028_Filter_Env_Target:
			vptr->flt_target = (m_regs[L6028_Filter_Env_Target][m_cur_channel] & 0xfff0'0000) >> 16;
			vptr->flt_resonance = (m_regs[L6028_Filter_Env_Target][m_cur_channel] & 0x000f'0000) >> 16;
			vptr->flt_step = m_regs[6][m_cur_channel] & 0xffff;
			break;

		// voice main volume plus effects routing
		case L6028_Mixer_Params:
			vptr->r_volume = (m_regs[L6028_Mixer_Params][m_cur_channel] & 0xff);
			vptr->l_volume = (m_regs[L6028_Mixer_Params][m_cur_channel] >> 8) & 0xff;
			vptr->send_dest = (m_regs[L6028_Mixer_Params][m_cur_channel] >> 16) & 0xff;
			vptr->send_level = (m_regs[L6028_Mixer_Params][m_cur_channel] >> 24) & 0xff;
			break;
	}
}

void l7a1045_sound_device::recalc_loop_start(unsigned channel)
{
	l7a1045_voice *const vptr = &m_voice[channel];

	if (BIT(m_regs[L6028_End][channel], 8 + 32))
	{
		const uint32_t length = vptr->end - vptr->start;

		vptr->loop_start = (m_regs[L6028_Loop_Start][channel] & 0xffff'f000) >> 12;
		vptr->loop_start |= (m_regs[L6028_Loop_Start][channel] & 0x000f) << 20;

		vptr->loop_start = vptr->end - vptr->loop_start;
		if (vptr->loop_start > length)
		{
			vptr->loop_start = length;
		}
	}
	else
	{
		const uint32_t multiplier = (((m_regs[L6028_Loop_Start][channel] & 0xffff'0000) >> 16) ^ 0xffff) + 1;
		const uint32_t base = m_regs[L6028_Loop_Start][channel] & 0xffff;
		vptr->loop_start = (base * multiplier) >> 12;
	}
}

uint16_t l7a1045_sound_device::control_r()
{
	return m_control;
}

void l7a1045_sound_device::key_on(unsigned channel)
{
	l7a1045_voice *const vptr = &m_voice[channel];

	vptr->frac = 0;
	vptr->pos = 0;
	vptr->history_count = 0;
	vptr->flt_pos = 0;
	vptr->l = vptr->b = 0;
	vptr->env_pos = 0;
	m_key |= 1U << channel;

	recalc_loop_start(channel);

	LOGMASKED(LOG_KEYON, "ch %d key on start %08x end %08x loop %08x mixer %016llx\n", channel, vptr->start, vptr->end, vptr->loop_start, m_regs[L6028_Mixer_Params][channel]);
	LOGMASKED(LOG_KEYON, "      raw 0 %012llx 1 %012llx 2 %012llx\n", m_regs[0][channel], m_regs[1][channel], m_regs[2][channel]);
	LOGMASKED(LOG_KEYON, "      raw 3 %012llx 4 %012llx 5 %012llx\n", m_regs[3][channel], m_regs[4][channel], m_regs[5][channel]);
	LOGMASKED(LOG_KEYON, "      raw 6 %012llx 7 %012llx\n", m_regs[6][channel], m_regs[7][channel]);
}

// bit 0 = set for wave DMA transfers
// bit 1 = set for wave DMA transfers
// bit 2 = set for wave DMA transfers
// bit 3 = set for stereo recording and wave DMA transfers
// bit 4 = set for stereo recording
// bit 5 = DMA direction (0 = write, 1 = read)
// bit 6 = DMA start
// bit 7 = set when DMA complete?
// bit 8 = key on current channel and any pending channels
// bit 15 = busy flag (possibly DMA specifically?)
void l7a1045_sound_device::control_w(uint16_t data)
{
	m_stream->update();

	LOGMASKED(LOG_REGISTERS, "%s: %04x to control (ch %d)\n", tag(), data, m_cur_channel);

	m_control = data;

	if (BIT(data, CONTROL_KEY_ON))
	{
		// MPC2000XL OS 1.20 prepares both halves of a stereo sound before
		// a single key-on. Keep the selected-channel path for ordinary starts.
		uint32_t pending = m_pending_key | (1U << m_cur_channel);
		m_env_cleared = 0;
		m_pending_key = 0;
		while (pending)
		{
			unsigned const channel = std::countr_zero(pending);
			key_on(channel);
			pending &= ~(1U << channel);
		}
	}

	if (BIT(m_control, CONTROL_DMA_START))
	{
		// 8x the sample period
		const auto time = attotime::from_ticks(64, clock());
		m_dma_timer->adjust(time, 0, time);
	}
	else
	{
		m_dma_timer->adjust(attotime::never);
	}
}

void l7a1045_sound_device::atomic_w(uint16_t data)
{
	LOGMASKED(LOG_REGISTERS, "%s atomic write %04x to reg %x\n", tag(), data, m_cur_register);
	if (m_grouped_key_on && m_cur_register == L6028_Volume_Env)
	{
		m_stream->update();
		m_voice[m_cur_channel].env_volume = 0;
		m_voice[m_cur_channel].env_pos = 0;

		// The MPC2000XL clears register 3 before programming the attack. Hold
		// recycled voices here too, so one side cannot start a frame early.
		m_key &= ~(1U << m_cur_channel);
		m_env_cleared |= 1U << m_cur_channel;
		m_pending_key &= ~(1U << m_cur_channel);
	}
	m_regs[m_cur_register][m_cur_channel] = 0;
}

uint16_t l7a1045_sound_device::dma_r16_cb()
{
	const offs_t byteoffs = (m_voice[0].start << 1) + (m_voice[0].pos << 1);

	m_drq_handler(CLEAR_LINE);

	m_voice[0].pos++;
	// DMA shares voice 0's cursor, but obviously is not interpolated
	m_voice[0].history_count = 0;
	if (m_voice[0].sample_type == 1)
	{
		LOGMASKED(LOG_DMA, "%s DMA read ROM @ %08x\n", tag(), byteoffs);
		return m_rom_cache.read_word(byteoffs);
	}

	LOGMASKED(LOG_DMA, "%s DMA read RAM @ %08x\n", tag(), byteoffs);
	return m_cache.read_word(byteoffs);
}

void l7a1045_sound_device::dma_w16_cb(uint16_t data)
{
	const offs_t byteoffs = (m_voice[0].start << 1) + (m_voice[0].pos << 1);

	m_drq_handler(CLEAR_LINE);

	if (m_voice[0].sample_type == 1)
	{
		m_rom_cache.write_word(byteoffs, data);
		LOGMASKED(LOG_DMA, "%s DMA ROM write %04x to %08x\n", tag(), data, byteoffs);
	}
	else
	{
		m_cache.write_word(byteoffs, data);
		LOGMASKED(LOG_DMA, "%s DMA RAM write %04x to %08x\n", tag(), data, byteoffs);
	}

	m_voice[0].pos++;
	m_voice[0].history_count = 0;
}

TIMER_CALLBACK_MEMBER(l7a1045_sound_device::dma_timer_callback)
{
	m_drq_handler(ASSERT_LINE);
}
