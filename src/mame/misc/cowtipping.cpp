// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen

/*
    Cow Tipping - Shake Cattle & Roll (Cosmodog / Game Refuge / Team Play, 2004)
    Sputnik rev. 1.1 - Motorola MC68SZ328AVH66, Altera Cyclone EP1C6Q240C7,
    TDA8771AH video DAC, AMD Am29LV640MB, PIC12C508.
    Crystals: 80 MHz near the Cyclone, 32.768 kHz near the SoC and PIC.

    U5 contains the OS, assets, board identity and a log of adjustment and
    audit records. Both dumps have 0x100 bytes of trailing 0xff padding.
    Set 2 also has D5 errors in one OS sector. U6 is empty.
    The undumped PIC is simulated at the serial pins using U5's board ID.
    A board without it reportedly hangs when checking the ticket dispenser.

    Preliminary hardware model. The firmware configures the Cyclone via
    CSPI and submits draw lists via the 0x0700003c register pair.
    The boot logo, game screens and text are all landscape (320 x 240).
    The cabinet has one play button. The operator menus also use the
    Sputnik P1 right and P2 left/right lines for navigation and adjustment.

    The OS uses a bank of 32 PCM oscillators and three IMA ADPCM
    decoders (there is also a fourth address pair). All fetch from
    texture RAM. Register offsets relative to the FPGA base:
      80-9f  ADPCM start and inclusive end byte addresses
      a0-a7  ADPCM volume / gate
      a8-af  ADPCM clock dividers
      c0-d3  selected PCM oscillator
      e4     PCM oscillator select
      e6-e9  PCM active bits
      ee     PCM clock divider
      f0     ADPCM busy bits

    TODO:
    - Verify the configuration, video, blitter and interrupt timings.
    - Verify the sound mix, dividers and ADPCM control bits on hardware.
    - Dump the PIC and verify the protocol, output wiring and ticket timing.
    - Test Pattern sometimes leaves the menu visible. Compare the draw page and display X on a PCB.
    - Redump set 2. D5 errors affect the tty0 string terminator and
      both multimedia signatures in the OS, among other locations.
*/

#include "emu.h"

#include "machine/intelfsh.h"
#include "machine/mc68328.h"
#include "machine/ticket.h"
#include "sound/imaadpcm.h"

#include "screen.h"
#include "speaker.h"

#include <algorithm>
#include <iterator>

#include "logmacro.h"

namespace {

class cowtipping_state : public driver_device, public device_sound_interface
{
public:
	cowtipping_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, device_sound_interface(mconfig, *this)
		, m_maincpu(*this, "maincpu")
		, m_screen(*this, "screen")
		, m_ticket(*this, "ticket")
		, m_flash(*this, "flash")
		, m_board_id(*this, "flash")
		, m_counter(*this, "counter%u", 0U)
		, m_motor(*this, "ticket_motor")
		, m_regs(*this, "regs")
		, m_vram(*this, "vram")
		, m_texture(*this, "texture")
		, m_inputs(*this, "P%u", 1U)
		, m_system(*this, "SYSTEM")
	{ }

	void cowtipping(machine_config &config) ATTR_COLD;

protected:
	// driver_device implementation
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	static constexpr XTAL FPGA_CLOCK = 80_MHz_XTAL;

	static constexpr u16 IRQ_VBLANK = 0x01;
	static constexpr u16 IRQ_DRAW = 0x04;
	static constexpr u16 DRAW_BUSY = 0x10;

	// Word offsets in the FPGA register file
	static constexpr u32 REG_Y = 0x18 / 2;
	static constexpr u32 REG_X = 0x1a / 2;
	static constexpr u32 REG_IRQ_ENABLE = 0x20 / 2;
	static constexpr u32 REG_STATUS = 0x22 / 2;
	static constexpr u32 REG_LIST_HI = 0x3c / 2;
	static constexpr u32 REG_LIST_LO = 0x3e / 2;

	required_device<mc68sz328_device> m_maincpu;
	required_device<screen_device> m_screen;
	required_device<ticket_dispenser_device> m_ticket;
	required_device<amd_29lv640mb_device> m_flash;
	required_region_ptr<u16> m_board_id;
	output_finder<4> m_counter;
	output_finder<> m_motor;
	required_shared_ptr<u16> m_regs;
	required_shared_ptr<u16> m_vram;
	required_shared_ptr<u16> m_texture;
	required_ioport_array<2> m_inputs;
	required_ioport m_system;

	sound_stream *m_stream;
	u32 m_audio_clock;
	u32 m_pcm_clock;
	u16 m_pcm[32][10];
	ima_adpcm_state m_adpcm[4];
	u32 m_adpcm_clock[4];
	u32 m_adpcm_pos[4];
	u8 m_adpcm_busy;

	u16 m_display_x;
	u16 m_display_y;
	emu_timer *m_origin_timer;
	emu_timer *m_draw_timer;

	bool m_nconfig;
	bool m_pic_clk;
	u8 m_pic_bit;
	u8 m_pic_address;
	u8 m_pic_response;
	u8 m_pic_parity;
	u32 m_config_bytes;
	u8 m_trailer;
	bool m_configured;

	u8 sample_byte(u32 address) const;
	void reset_playback();
	void sound_w(offs_t offset, u16 data, u16 mem_mask);
	u16 pcm_r(offs_t offset);
	void pcm_w(offs_t offset, u16 data, u16 mem_mask);
	u16 pcm_status_r(offs_t offset);
	u16 adpcm_status_r();
	void adpcm_volume_w(offs_t offset, u16 data, u16 mem_mask);
	void pcm_tick();

	TIMER_CALLBACK_MEMBER(latch_origin);
	TIMER_CALLBACK_MEMBER(draw_done);
	void reset_fpga();
	void nconfig_w(int state);
	u8 port_k_r();
	u8 port_p_r();
	void pic_w(u8 data);
	void ticket_w(int state);
	template <u32 N> void counter_w(int state);
	void spi_w(u16 data);
	void update_irq();
	u16 inputs_r();
	void origin_w(offs_t offset, u16 data, u16 mem_mask);
	void irq_enable_w(offs_t offset, u16 data, u16 mem_mask);
	void status_w(offs_t offset, u16 data, u16 mem_mask);
	void list_w(offs_t offset, u16 data, u16 mem_mask);
	void draw_reset_w(u16 data);
	void draw_sprite(u32 const *d, const rectangle &clip);
	rgb_t pixel_color(u16 pixel) const;
	void draw_list(u32 address);
	void vblank(int state);
	u16 color_bars(int x, int y) const;
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	void main_map(address_map &map) ATTR_COLD;
	void fpga_map(address_map &map) ATTR_COLD;
};

void cowtipping_state::machine_start()
{
	m_stream = stream_alloc(0, 1, 48'000);
	save_item(NAME(m_audio_clock));
	save_item(NAME(m_pcm_clock));
	save_item(NAME(m_pcm));
	save_item(NAME(m_adpcm_clock));
	save_item(NAME(m_adpcm_pos));
	save_item(NAME(m_adpcm_busy));
	save_item(STRUCT_MEMBER(m_adpcm, m_signal));
	save_item(STRUCT_MEMBER(m_adpcm, m_step));

	m_draw_timer = timer_alloc(FUNC(cowtipping_state::draw_done), this);
	m_origin_timer = timer_alloc(FUNC(cowtipping_state::latch_origin), this);
	save_item(NAME(m_display_x));
	save_item(NAME(m_display_y));
	save_item(NAME(m_nconfig));
	save_item(NAME(m_pic_clk));
	save_item(NAME(m_pic_bit));
	save_item(NAME(m_pic_address));
	save_item(NAME(m_pic_response));
	save_item(NAME(m_pic_parity));
	save_item(NAME(m_config_bytes));
	save_item(NAME(m_trailer));
	save_item(NAME(m_configured));
}

void cowtipping_state::machine_reset()
{
	reset_fpga();
	m_nconfig = false;
	m_pic_clk = false;
	m_pic_bit = m_pic_address = m_pic_response = m_pic_parity = 0;
}

void cowtipping_state::reset_fpga()
{
	reset_playback();
	std::fill_n(&m_regs[0], m_regs.length(), 0);
	m_config_bytes = m_trailer = 0;
	m_configured = false;
	m_draw_timer->enable(false);
	m_origin_timer->enable(false);
	m_display_x = m_display_y = 0;
	update_irq();
}

// The OS at 0xa90c clocks data out on port R bits 0 (clock) and 1
// (data), sampling its reply on bits 3 and 2. Simulate the six ID bytes
// stored during board provisioning. No PIC code is available.
void cowtipping_state::pic_w(u8 data)
{
	if (BIT(data, 0))
	{
		// 10 then 11 (clock, data) synchronises each transaction.
		if (!BIT(data, 1))
			m_pic_bit = m_pic_address = m_pic_parity = 0;
		m_pic_response = 2 | BIT(data, 1);
	}
	else if (m_pic_clk)
	{
		if (!m_pic_bit) // start
		{
			m_pic_response = 0;
		}
		else if (m_pic_bit <= 4) // address, most significant bit first
		{
			m_pic_response = BIT(data, 1);
			m_pic_address = (m_pic_address << 1) | m_pic_response;
		}
		else if (m_pic_bit <= 12)
		{
			// Requests 0-3 return the serial number and 4-5 the board type.
			u32 const index = (m_pic_address < 4) ? (m_pic_address + 2) : (m_pic_address - 4);
			u16 const word = (m_pic_address < 6) ? m_board_id[0x0a6a / 2 + index / 2] : 0xffff;
			m_pic_response = BIT(word, (BIT(index, 0) ? 0 : 8) + 12 - m_pic_bit);
			m_pic_parity ^= m_pic_response;
		}
		else
		{
			m_pic_response = m_pic_parity;
		}

		if (m_pic_bit < 14)
			++m_pic_bit;
	}
	m_pic_clk = BIT(data, 0);
}

void cowtipping_state::ticket_w(int state)
{
	m_motor = state;
	m_ticket->motor_w(state);
}

template <u32 N>
void cowtipping_state::counter_w(int state)
{
	// Outputs 0 and 1 are the common coin meter and the ticket meter.
	m_counter[N] = state;
	if constexpr (N == 0)
		machine().bookkeeping().coin_counter_w(0, state);
}

// Approximate passive serial configuration by detecting the run of
// idle clocks following the compressed bitstream. The exact point at
// which CONF_DONE rises on the board is unknown.
void cowtipping_state::spi_w(u16 data)
{
	if (!m_nconfig || m_configured)
		return;
	m_config_bytes += 2;
	m_trailer = (data == 0xffff) ? std::min<int>(m_trailer + 1, 12) : 0;
	if (m_config_bytes > 0x100 && m_trailer == 12)
	{
		m_configured = true;
		LOG("Cyclone CONF_DONE after %u bytes\n", m_config_bytes);
	}
}

void cowtipping_state::nconfig_w(int state)
{
	if (!state && m_nconfig)
	{
		m_stream->update();
		reset_fpga();
	}
	m_nconfig = state;
}

u8 cowtipping_state::port_k_r()
{
	// CONF_DONE, service, start buttons and test switch
	return u8(m_configured) | (m_system->read() & 0x90)
			| (BIT(m_inputs[0]->read(), 9) << 5) | (BIT(m_inputs[1]->read(), 9) << 6);
}

u8 cowtipping_state::port_p_r()
{
	return (BIT(m_inputs[1]->read(), 4, 5) << 1) | (m_ticket->line_r() << 6);
}

void cowtipping_state::update_irq()
{
	// Busy is a status bit. Only enabled pending events drive IRQ3.
	m_maincpu->irq3_w((m_regs[REG_IRQ_ENABLE] & m_regs[REG_STATUS] & (IRQ_VBLANK | IRQ_DRAW)) != 0);
}

void cowtipping_state::vblank(int state)
{
	if (state && m_configured)
	{
		m_regs[REG_STATUS] |= IRQ_VBLANK;
		update_irq();
	}
}

u16 cowtipping_state::inputs_r()
{
	return (m_inputs[0]->read() & 0x0f) | ((m_inputs[1]->read() & 0x0f) << 4);
}

// Assume the Cyclone reloads the display address near horizontal blank.
// CPU reads see the written origin immediately, scanout uses the latched copy.
TIMER_CALLBACK_MEMBER(cowtipping_state::latch_origin)
{
	if (!m_screen->vblank())
		m_screen->update_partial(m_screen->vpos());

	m_display_x = m_regs[REG_X] & 0x03ff;
	m_display_y = m_regs[REG_Y] & 0x01ff;
}

void cowtipping_state::origin_w(offs_t offset, u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_regs[REG_Y + offset]);
	// Both coordinates share a pending load until the next horizontal blank.
	if (m_configured && !m_origin_timer->enabled()
			&& (m_display_x != (m_regs[REG_X] & 0x03ff) || m_display_y != (m_regs[REG_Y] & 0x01ff)))
	{
		int const end = m_screen->visible_area().right() + 1;
		int const line = m_screen->vpos() + int(m_screen->hpos() >= end);
		m_origin_timer->adjust(m_screen->time_until_pos(line % m_screen->height(), end));
	}
}

void cowtipping_state::irq_enable_w(offs_t offset, u16 data, u16 mem_mask)
{
	mem_mask &= 0x00ff;
	COMBINE_DATA(&m_regs[REG_IRQ_ENABLE]);
	update_irq();
}

void cowtipping_state::status_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_regs[REG_STATUS] &= ~(data & mem_mask & (IRQ_VBLANK | IRQ_DRAW));
	update_irq();
}

void cowtipping_state::list_w(offs_t offset, u16 data, u16 mem_mask)
{
	// Both halves require a word write while idle. Writing the low word starts the list.
	if ((mem_mask != 0xffff) || (m_regs[REG_STATUS] & DRAW_BUSY))
		return;

	m_regs[REG_LIST_HI + offset] = data;
	if (offset && m_configured)
		draw_list((u32(m_regs[REG_LIST_HI]) << 16) | m_regs[REG_LIST_LO]);
}

void cowtipping_state::draw_reset_w(u16 data)
{
	// The effect of the reset strobe on the draw and interrupt logic is provisional.
	m_draw_timer->enable(false);
	m_regs[REG_IRQ_ENABLE] = 0;
	m_regs[REG_STATUS] = 0;
	update_irq();
}

// The OS copies its wave data to the same 4 MiB RAM used by the blitter.
// The sound engine addresses individual bytes, high byte first on the 68k.
u8 cowtipping_state::sample_byte(u32 address) const
{
	u16 const word = m_texture[(address >> 1) & 0x1fffff];
	return BIT(address, 0) ? u8(word) : u8(word >> 8);
}

void cowtipping_state::reset_playback()
{
	m_audio_clock = 0;
	m_pcm_clock = 0;
	m_adpcm_busy = 0;
	for (auto &voice : m_pcm)
		std::fill(std::begin(voice), std::end(voice), 0);
	for (u32 i = 0; i < std::size(m_adpcm); ++i)
	{
		m_adpcm[i].reset();
		m_adpcm_clock[i] = 0;
		m_adpcm_pos[i] = 0;
	}
}

void cowtipping_state::sound_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&m_regs[0x80 / 2 + offset]);
}

// The oscillator registers are banked, but status covers all 32 voices.
u16 cowtipping_state::pcm_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
		m_stream->update();
	return m_pcm[m_regs[0xe4 / 2] & 31][offset];
}

void cowtipping_state::pcm_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	COMBINE_DATA(&m_pcm[m_regs[0xe4 / 2] & 31][offset]);
}

u16 cowtipping_state::pcm_status_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
		m_stream->update();

	u16 result = 0;
	u32 const start = offset ? 0 : 16;
	for (u32 i = 0; i < 16; ++i)
		result |= BIT(m_pcm[start + i][9], 0) << i;
	return result;
}

u16 cowtipping_state::adpcm_status_r()
{
	if (!machine().side_effects_disabled())
		m_stream->update();
	return m_adpcm_busy;
}

void cowtipping_state::adpcm_volume_w(offs_t offset, u16 data, u16 mem_mask)
{
	m_stream->update();
	u16 &volume = m_regs[0xa0 / 2 + offset];
	u16 const old = volume;
	COMBINE_DATA(&volume);

	// Zero volume stops the decoder. A rising gate starts it at the
	// programmed byte address, with the high nibble first.
	if (!(volume & 0x3f))
	{
		m_adpcm_busy &= ~(1U << offset);
	}
	else if (!(old & 0x3f))
	{
		u16 const *const reg = &m_regs[0x80 / 2 + 4 * offset];
		u32 const start = (u32(reg[0]) << 16) | reg[1];
		u32 const end = (u32(reg[2]) << 16) | reg[3];
		if (start <= end && end < m_texture.bytes())
		{
			m_adpcm[offset].reset();
			m_adpcm_clock[offset] = 0;
			m_adpcm_pos[offset] = 2 * start;
			m_adpcm[offset].clock(sample_byte(start) >> 4);
			m_adpcm_busy |= 1U << offset;
		}
	}
}

// Advance the signed 8-bit PCM oscillators. Each channel has a 22.10
// byte index, loop start/end, wave end, pitch increment and control word.
void cowtipping_state::pcm_tick()
{
	for (auto &reg : m_pcm)
	{
		if (!BIT(reg[9], 0))
			continue;

		u64 index = (u32(reg[0]) << 16) | reg[1];
		index += reg[8];
		u32 const end = (u32(reg[6]) << 16) | reg[7];
		if (BIT(reg[9], 1)) // sustain
		{
			u32 const loop_start = (u32(reg[2]) << 16) | reg[3];
			u32 const loop_end = (u32(reg[4]) << 16) | reg[5];
			if (loop_start <= loop_end && loop_end <= end && (index >> 10) > loop_end)
			{
				u64 const first = u64(loop_start) << 10;
				u64 const length = (u64(loop_end) + 1 - loop_start) << 10;
				index = first + (index - first) % length;
			}
		}
		if ((index >> 10) > end || (index >> 10) >= m_texture.bytes())
			reg[9] &= ~1;
		reg[0] = index >> 16;
		reg[1] = index;
	}
}

void cowtipping_state::sound_stream_update(sound_stream &stream)
{
	// The firmware derives the dividers from the DragonBall system clock.
	// PCM has a common sample clock. Each ADPCM decoder has its own divider.
	for (int i = 0; i < stream.samples(); ++i)
	{
		m_audio_clock += m_maincpu->clock();
		u32 const elapsed = m_audio_clock / stream.sample_rate();
		m_audio_clock %= stream.sample_rate();

		s32 mix = 0;
		for (auto const &reg : m_pcm)
		{
			if (BIT(reg[9], 0))
			{
				u32 const index = (u32(reg[0]) << 16) | reg[1];
				mix += s32(s8(sample_byte(index >> 10))) * 256 * int(BIT(reg[9], 8, 6));
			}
		}

		u16 const period = m_regs[0xee / 2];
		if (period)
		{
			m_pcm_clock += elapsed;
			while (m_pcm_clock >= period)
			{
				m_pcm_clock -= period;
				pcm_tick();
			}
		}

		for (u32 ch = 0; ch < std::size(m_adpcm); ++ch)
		{
			if (!BIT(m_adpcm_busy, ch))
				continue;

			u16 const divider = m_regs[0xa8 / 2 + ch];
			if (!divider)
				continue;
			mix += m_adpcm[ch].output() * (m_regs[0xa0 / 2 + ch] & 0x3f);
			u16 const *const reg = &m_regs[0x80 / 2 + 4 * ch];
			u32 const end = (u32(reg[2]) << 16) | reg[3];

			m_adpcm_clock[ch] += elapsed;
			while (m_adpcm_clock[ch] >= divider)
			{
				m_adpcm_clock[ch] -= divider;
				u32 const pos = ++m_adpcm_pos[ch];
				if ((pos >> 1) > end)
				{
					m_adpcm_busy &= ~(1U << ch);
					break;
				}
				u8 const byte = sample_byte(pos >> 1);
				m_adpcm[ch].clock(BIT(pos, 0) ? (byte & 15) : (byte >> 4));
			}
		}

		// Six-bit volume, with provisional headroom for simultaneous voices.
		stream.put_int_clamp(0, i, mix, 32768 * 128);
	}
}

void cowtipping_state::draw_list(u32 address)
{
	// Each sprite consists of 17 big-endian longs. Coordinates and texture
	// addresses have ten fractional bits. The first word links to the next sprite.
	address &= 0x0fffffff;
	u32 clocks = 0;
	// Bound traversal in case the list is circular or corrupt.
	for (int n = 0; n < 2048 && address >= 0x07200000 && address <= 0x072fffbc; ++n)
	{
		u32 const base = (address - 0x07200000) / 2;
		u32 d[17];
		for (u32 i = 0; i < std::size(d); ++i)
			d[i] = (u32(m_vram[base + 2 * i]) << 16) | m_vram[base + 2 * i + 1];

		rectangle clip(s32(d[4]) >> 10, s32(d[13]) >> 10, s32(d[3]) >> 10, s32(d[12]) >> 10);
		clip &= rectangle(0, 1023, 0, 511);
		clocks += 34;
		if (!clip.empty())
		{
			clocks += clip.width() * clip.height();
			draw_sprite(d, clip);
		}
		address = d[0] & 0x0fffffff;
	}
	// Draw synchronously, but keep the engine busy until the estimated
	// transfer finishes. Assume two clocks of the 80 MHz crystal per pixel.
	m_regs[REG_STATUS] |= DRAW_BUSY;
	m_draw_timer->adjust(attotime::from_ticks(clocks, (FPGA_CLOCK / 2).value()));
}

void cowtipping_state::draw_sprite(u32 const *d, const rectangle &clip)
{
	int const left = s32(d[4]) >> 10;
	int const top = s32(d[3]) >> 10;
	int const stride = (s32(d[13]) >> 10) - left + 1;

	// Static RLE textures use pairs of control bytes followed by the
	// corresponding runs. Each run contains 1-128 literal or repeated pixels.
	u32 tex = d[9] >> 10;
	// The firmware supplies the address of the first sample, including
	// the initial U and integer V offsets. Recover the texture origin.
	u32 const width = (d[11] >> 10) + 1;
	u32 const origin = ((d[9] - d[2]) >> 10) - (s32(d[1]) >> 10) * width;
	u16 control = 0;
	u16 color = 0;
	bool high = true;
	bool repeated = false;
	u32 remaining = 0;
	// Runs span scanlines. Consume clipped pixels, including the right
	// margin of the preceding row, before fetching the next visible pixel.
	u64 skip = u64(clip.top() - top) * stride + (clip.left() - left);
	auto const next_word = [this, &tex] () -> u16 { return m_texture[tex++ & 0x1fffff]; };
	for (int y = clip.top(); y <= clip.bottom(); ++y)
	{
		u16 *const dst = &m_vram[1024 * y];
		for (int x = clip.left(); x <= clip.right(); ++x)
		{
			u16 pixel;
			if (BIT(d[0], 30))
			{
				while (skip >= remaining)
				{
					skip -= remaining;
					if (!repeated)
						tex += remaining;
					// Limit traversal of malformed lists to one pass through texture RAM.
					if ((tex - (d[9] >> 10)) >= m_texture.length())
						return;

					if (high)
						control = next_word();
					u8 const code = high ? (control >> 8) : control;
					high = !high;
					remaining = (code & 0x7f) + 1;
					repeated = BIT(code, 7);
					if (repeated)
						color = next_word();
				}
				if (!repeated)
					tex += u32(skip);
				remaining -= u32(skip);
				skip = 0;
				pixel = repeated ? color : next_word();
				--remaining;
			}
			else
			{
				u32 const u = d[2] + (x - left) * d[5] + (y - top) * d[7];
				u32 const v = d[1] + (x - left) * d[6] + (y - top) * d[8];
				if ((v >> 10) > (d[10] >> 10) || (u >> 10) > (d[11] >> 10))
					continue;
				u32 const src = origin + (v >> 10) * width + (u >> 10);
				pixel = m_texture[src & 0x1fffff];
			}
			if (BIT(pixel, 15))
			{
				// Signed RGB offsets select the highlighted diagnostic
				// menu entry and tint the background tile.
				if (d[16])
				{
					int const r = std::clamp(int(BIT(pixel, 10, 5)) + s8(d[16] >> 16), 0, 31);
					int const g = std::clamp(int(BIT(pixel, 5, 5)) + s8(d[16] >> 8), 0, 31);
					int const b = std::clamp(int(BIT(pixel, 0, 5)) + s8(d[16]), 0, 31);
					pixel = 0x8000 | (r << 10) | (g << 5) | b;
				}
				dst[x] = pixel;
			}
		}
		skip = stride - clip.width();
	}
}

TIMER_CALLBACK_MEMBER(cowtipping_state::draw_done)
{
	m_regs[REG_STATUS] &= ~DRAW_BUSY;
	m_regs[REG_STATUS] |= IRQ_DRAW;
	update_irq();
}

// The OS at 0x164aa supplies the horizontal and vertical boundaries
// of the internal SMPTE generator. The analogue levels are approximate.
u16 cowtipping_state::color_bars(int x, int y) const
{
	static constexpr u16 UPPER[] = { 0x5ef7, 0x5ee0, 0x02f7, 0x02e0, 0x5c17, 0x5c00, 0x0017 };
	static constexpr u16 MIDDLE[] = { 0x0017, 0, 0x5c17, 0, 0x02f7, 0, 0x5ef7 };
	static constexpr u16 LOWER[] = { 0x010d, 0x7fff, 0x240e, 0x0842 };
	static constexpr u16 PLUGE[] = { 0x0421, 0x0842, 0x0c63, 0x0842 };

	int const stripe = std::min(x / std::max<int>(1, u8(m_regs[0x30 / 2])), 6);
	if (y < m_regs[0x34 / 2])
		return UPPER[stripe];
	if (y < m_regs[0x36 / 2])
		return MIDDLE[stripe];

	int const step = std::max<int>(1, m_regs[0x30 / 2] >> 8);
	if (x < 4 * step)
		return LOWER[x / step];
	return PLUGE[std::min((x - 4 * step) / std::max<int>(1, m_regs[0x32 / 2]), 3)];
}

rgb_t cowtipping_state::pixel_color(u16 pixel) const
{
	u16 const r = m_regs[0x40 / 2 + BIT(pixel, 10, 5)];
	u16 const g = m_regs[0x40 / 2 + BIT(pixel, 5, 5)];
	u16 const b = m_regs[0x40 / 2 + BIT(pixel, 0, 5)];
	return rgb_t(pal5bit(r >> 10), pal5bit(g >> 5), pal5bit(b));
}

u32 cowtipping_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	switch (m_regs[0x1c / 2] >> 14)
	{
	case 1:
		for (int y = cliprect.top(); y <= cliprect.bottom(); ++y)
		{
			u32 *const dst = &bitmap.pix(y);
			for (int x = cliprect.left(); x <= cliprect.right(); ++x)
				dst[x] = pixel_color(color_bars(x, y));
		}
		break;
	case 2:
		bitmap.fill(pixel_color(m_regs[0x1e / 2]), cliprect);
		break;
	default:
		for (int y = cliprect.top(); y <= cliprect.bottom(); ++y)
		{
			u32 *const dst = &bitmap.pix(y);
			u16 const *const src = &m_vram[((m_display_y + y) & 511) * 1024];
			for (int x = cliprect.left(); x <= cliprect.right(); ++x)
				dst[x] = pixel_color(src[(m_display_x + x) & 1023]);
		}
		break;
	}
	return 0;
}

void cowtipping_state::fpga_map(address_map &map)
{
	// Unhandled registers read back the last value written.
	map(0x00, 0xff).ram().share(m_regs);
	map(0x18, 0x1b).w(FUNC(cowtipping_state::origin_w));
	map(0x20, 0x21).w(FUNC(cowtipping_state::irq_enable_w));
	map(0x22, 0x23).w(FUNC(cowtipping_state::status_w));
	map(0x2c, 0x2d).r(FUNC(cowtipping_state::inputs_r));
	map(0x2e, 0x2f).nopr(); // unused quadrature counters
	map(0x38, 0x39).nopr();
	map(0x3c, 0x3f).w(FUNC(cowtipping_state::list_w));

	map(0x80, 0xfd).w(FUNC(cowtipping_state::sound_w));
	map(0xa0, 0xa7).w(FUNC(cowtipping_state::adpcm_volume_w));
	map(0xc0, 0xd3).rw(FUNC(cowtipping_state::pcm_r), FUNC(cowtipping_state::pcm_w));
	map(0xe6, 0xe9).r(FUNC(cowtipping_state::pcm_status_r));
	map(0xf0, 0xf1).r(FUNC(cowtipping_state::adpcm_status_r));
	map(0xfe, 0xff).w(FUNC(cowtipping_state::draw_reset_w));
}

void cowtipping_state::main_map(address_map &map)
{
	map(0x00000000, 0x007fffff).rw(m_flash, FUNC(intelfsh16_device::read), FUNC(intelfsh16_device::write));
	map(0x00800000, 0x00ffffff).noprw(); // U6
	map(0x06000000, 0x060fffff).ram();
	map(0x07000000, 0x070000ff).m(*this, FUNC(cowtipping_state::fpga_map));
	map(0x07200000, 0x072fffff).ram().share(m_vram);
	map(0x07400000, 0x077fffff).ram().share(m_texture);
}

// Only the large play button is used in the game. The switch test also
// reports unused inputs from the general-purpose Sputnik connector.
static INPUT_PORTS_START( cowtipping )
	PORT_START("P1")
	PORT_BIT(0x0003, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Menu Next")
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x03e0, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0xf800, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("P2")
	PORT_BIT(0x0003, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_SERVICE4) PORT_NAME("Menu Increase")
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_SERVICE3) PORT_NAME("Menu Decrease")
	PORT_BIT(0x03f0, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0xf800, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("SYSTEM")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_TILT)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_VOLUME_UP)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_VOLUME_DOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x60, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_SERVICE_NO_TOGGLE(0x80, IP_ACTIVE_LOW)
INPUT_PORTS_END

void cowtipping_state::cowtipping(machine_config &config)
{
	// MPFSR0 = 0x7af0, MPFSR1 = 0x1bfd. The OS selects a predivider of
	// four, divides the MCU PLL by two for DMA and uses that clock for SYSCLK.
	MC68SZ328(config, m_maincpu, 32.768_kHz_XTAL * 512 * 2 * (15 + 752.0 / 1022) / 4 / 2);
	// Assume external pull-downs hold the active-high drivers off while the pins float.
	m_maincpu->set_port_c_pulldowns(0x2e);
	m_maincpu->set_port_d_pulldowns(0x20);
	m_maincpu->set_addrmap(AS_PROGRAM, &cowtipping_state::main_map);
	m_maincpu->in_port_c<0>().set_ioport(m_system).bit(2);
	m_maincpu->out_port_c<5>().set(FUNC(cowtipping_state::counter_w<0>));
	m_maincpu->out_port_c<3>().set(FUNC(cowtipping_state::counter_w<1>));
	m_maincpu->out_port_c<2>().set(FUNC(cowtipping_state::counter_w<2>));
	m_maincpu->out_port_c<1>().set(FUNC(cowtipping_state::counter_w<3>));
	m_maincpu->in_port_d<4>().set_ioport(m_system).bit(0);
	m_maincpu->out_port_d<5>().set(FUNC(cowtipping_state::ticket_w));
	m_maincpu->in_port_f<0>().set_ioport(m_system).bit(1);
	m_maincpu->in_port_g<3>().set_ioport(m_inputs[0]).bit(10);
	m_maincpu->in_port_g<4>().set_ioport(m_inputs[1]).bit(10);
	m_maincpu->in_port_g<7>().set([this] () -> int { return m_flash->is_ready(); }); // RY/BY#
	m_maincpu->in_port<mc68sz328_device::PORT_J>().set([this] () -> u8 { return m_nconfig ? 0x02 : 0x00; }); // nSTATUS
	m_maincpu->out_port<mc68sz328_device::PORT_J>().set(FUNC(cowtipping_state::nconfig_w)).bit(3);
	m_maincpu->in_port<mc68sz328_device::PORT_K>().set(FUNC(cowtipping_state::port_k_r));
	m_maincpu->in_port<mc68sz328_device::PORT_M>().set_ioport(m_inputs[0]).rshift(3).mask(0x3e);
	m_maincpu->out_port<mc68sz328_device::PORT_M>().set_output("status_led").bit(7);
	m_maincpu->in_port<mc68sz328_device::PORT_P>().set(FUNC(cowtipping_state::port_p_r));
	m_maincpu->in_port<mc68sz328_device::PORT_R>().set([this] () -> u8 { return m_pic_response << 2; });
	m_maincpu->out_port<mc68sz328_device::PORT_R>().set(FUNC(cowtipping_state::pic_w));
	m_maincpu->cspi_tx().set(FUNC(cowtipping_state::spi_w));

	AMD_29LV640MB(config, m_flash);

	TICKET_DISPENSER(config, m_ticket, attotime::from_msec(50));

	SCREEN(config, m_screen);
	// Timing table at 0x27ec, programmed by the OS during video setup.
	m_screen->set_raw(FPGA_CLOCK / 12, 424, 0, 320, 262, 0, 240);
	m_screen->set_screen_update(FUNC(cowtipping_state::screen_update));
	m_screen->screen_vblank().set(FUNC(cowtipping_state::vblank));

	SPEAKER(config, "speaker").front_center();
	add_route(0, "speaker", 1.0);
}

ROM_START( cowtipp )
	ROM_REGION16_BE( 0x800000, "flash", 0 )
	ROM_LOAD16_WORD_SWAP( "am29lv640mb-u5-3287.u5", 0x000000, 0x800000, CRC(5aa4ac7c) SHA1(4b882008e13e581c0131875a1845c7e78696087e) )
	ROM_IGNORE( 0x100 )

	ROM_REGION( 0x400, "pic", 0 )
	ROM_LOAD( "56_pic12c508-04p.u3", 0x000, 0x400, NO_DUMP )
ROM_END

// TODO: remove this if it's just a bad dump of the above, not a unique set
ROM_START( cowtippa )
	ROM_REGION16_BE( 0x800000, "flash", 0 )
	ROM_LOAD16_WORD_SWAP( "am29lv640mb-u5-3276.u5", 0x000000, 0x800000, BAD_DUMP CRC(05ce9f7f) SHA1(c27772c9a6a1feaf4d83ae0902759fa25642ad65) )
	ROM_IGNORE( 0x100 )

	ROM_REGION( 0x400, "pic", 0 )
	ROM_LOAD( "54_pic12c508-04p.u3", 0x000, 0x400, NO_DUMP )
ROM_END

} // anonymous namespace


GAME( 2004, cowtipp,  0,       cowtipping, cowtipping, cowtipping_state, empty_init, ROT0, "Cosmodog / Game Refuge / Team Play", "Cow Tipping - Shake Cattle & Roll (set 1)", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND | MACHINE_IMPERFECT_TIMING )
GAME( 2004, cowtippa, cowtipp, cowtipping, cowtipping, cowtipping_state, empty_init, ROT0, "Cosmodog / Game Refuge / Team Play", "Cow Tipping - Shake Cattle & Roll (set 2)", MACHINE_NOT_WORKING )
