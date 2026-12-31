// license:BSD-3-Clause
// copyright-holders: Peter Wilhelmsen

/*
Games running on the custom chip marked IAM2 on the I.A.M. PCBs (the chip on the Shyh-Yuan PCB has not been
identified, but behaves the same)

Notes (derived from the program code and from PCB photos, nothing verified on hardware):
- luckyvl never uses Z180-specific opcodes nor accesses the Z180 internal I/O, MMU or IL register,
  so a plain Z80 core is enough for now (the I.A.M. games run fine on it, too);
- the three programs share the same low level routines (page flip, blitter wait, interrupt entry / exit);
- memory-mapped registers at 0xfff0-0xffff (RAM is cleared only up to 0xffef):
  0xfff0-0xfff9 blitter, started by writing 0xfff9:
                0xfff0      width - 1, in gfx ROM words (3 pixels each)
                0xfff1      height - 1
                0xfff2-0xfff4 source address in gfx ROM words
                0xfff5      bits 0-2 palette slot, bit 3 opaque, bit 4 fill (only used for clearing with pen 0,
                            e.g. the whole screen with 0xaa / 0xef, i.e. 513 x 240 pixels)
                0xfff6      X low
                0xfff7      bits 0-2 X high, bits 3-4 Y high, bits 5-7 always a copy of the Y sign (see 0x0c2c
                            in luckyvl)
                0xfff8      Y low
  0xfffa        w: bit 0 framebuffer page select, bit 1 / bit 2 / bit 3 IRQ enable for vector 0x42 / 0x46 / 0x40
                   (cleared at ISR entry and set again on exit, which acknowledges the request)
                r: bit 4 currently displayed page (code waits for it to match bit 0 after a flip)
  0xfffb        bits 0-3 select what appears at 0x8000-0xdfff (0-n ROM, 0xe RAM), bits 4-7 unknown
                (0xc0 or 0xd0 written at boot, preserved by the far call / ISR code)
  0xfffc        bit 0 enables RAM at 0x0100-0x017f, only visible to opcode fetches (bank call trampolines for
                the I.A.M. games, which checksum the ROM underneath). luckyvl writes 0xff, but has no code there.
                Bit 1 moves it to 0x0300-0x037f, only mgjinpai sets it (its trampolines are there)
  0xfffd        r: bit 0 polled before page flip (display active?), bit 1 blitter busy
- far call helper at 0x0206 (luckyvl): bank = L & 0x0f, function index = ~H, jump table at 0x8000 of the bank.
  Only banks 1 and 2 are used, and ROM 0x10000 / 0x18000 begin with such tables;
- vector 0x40 is the serial receive interrupt, not used by luckyvl. Only the szjl PCB has the serial port;
- vector 0x46 ISR counts frames, uploads the palette and reads the inputs, so it's most probably vblank;
- 0xe000-0xffef is checked against signatures and checksums at boot and cleared if they don't match,
  so it's probably battery backed;
- gfx ROMs: 16-bit words, each holding 3 pixels of 5 bits, address and data lines scrambled differently on
  each PCB. Sprites are stored linearly, w * h words each;
- palette: 8 slots x 32 colours xBGR555 in bank 0xe RAM at 0x8000-0x81ff, copied by the vblank ISR from a
  work copy (0xe04a in luckyvl);
- framebuffer: 2 x 128K x 8 SRAM = 2 pages of 512x256 at 8 bpp (palette slot << 5 | pen),
  pen 0 transparent unless the opaque bit is set;
- luckyvl outputs (from the program code and from their behaviour in game):
  0x4280  bits 0-2 key in / coin A / coin B counters, bit 3 set on coin errors and hopper / ticket timeouts
          and cleared when the error is reset, bit 4 set on wins of 100 or more, bit 5 hopper motor,
          bit 6 ticket dispenser motor
  0x4300  button lamps following the IN2 bit order (start, bet, take, -, ticket payout, hopper payout)
          and bits 3 / 6 / 7 key out / ticket / hopper counters
  0x4380  button lamps following the IN0 bit order (stop 1-5, small, double up, big)
  0x4400  bit 0 set once right after the OKI init;
- the I.A.M. games support a MicroTouch-compatible 9600 baud 8N1 touch controller on an i8251. The calibration is
  saved in the 93C46 (szjl) or in the battery backed RAM (zhonggmj). The only zhonggmj PCB seen doesn't have the
  i8251, its clock and the RS-232 parts populated and has the DIP switches set to use buttons, so they aren't
  hooked up there. With the same hookup as szjl the touch screen works.

TODO:
- fill value, blitter busy / timing, IRQ priority;
- what triggers vector 0x42 (see timer42_cb);
- luckyvl: 0x4280 bits 3 / 4 (error / big win lamp, bell or light tower?) and 0x4400 bit 0;
- zhonggmj: blits from gfx ROM addresses with A21 high, i.e. from the unpopulated U5 position, are assumed to read pen 0;
- I.A.M. games: identify the touch controller, the remaining DIP switches and the cabinet outputs;
- verify clock dividers and OKI pin 7.
*/


#include "emu.h"

#include "mahjong.h"

#include "cpu/z80/z80.h"
#include "machine/clock.h"
#include "machine/eepromser.h"
#include "machine/i8251.h"
#include "machine/microtch.h"
#include "machine/nvram.h"
#include "machine/ticket.h"
#include "machine/timer.h"
#include "sound/okim6295.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "multibyte.h"

#include <vector>

#define LOG_BLITTER (1U << 1)
#define LOG_OUTPUTS (1U << 2)
#define LOG_BANK    (1U << 3)

//#define VERBOSE (LOG_GENERAL | LOG_BLITTER | LOG_BANK)

#include "logmacro.h"

#define LOGBLITTER(...) LOGMASKED(LOG_BLITTER, __VA_ARGS__)
#define LOGOUTPUTS(...) LOGMASKED(LOG_OUTPUTS, __VA_ARGS__)
#define LOGBANK(...)    LOGMASKED(LOG_BANK,    __VA_ARGS__)


namespace {

class syvg_state : public driver_device
{
protected:
	syvg_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_screen(*this, "screen"),
		m_mainrom(*this, "maincpu"),
		m_gfx(*this, "gfx"),
		m_palette(*this, "palette"),
		m_bankview(*this, "bankview"),
		m_rombank(*this, "rombank"),
		m_opcode_ram(*this, "opcode_ram", 0x80, ENDIANNESS_LITTLE),
		m_fb(*this, "fb", 2 * FB_WIDTH * FB_HEIGHT, ENDIANNESS_LITTLE)
	{ }

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	TIMER_DEVICE_CALLBACK_MEMBER(timer42_cb);
	void serial_irq_w(int state);

	void syvg_base(machine_config &config, const XTAL &clock, int htotal) ATTR_COLD;

	required_device<cpu_device> m_maincpu;
	required_device<screen_device> m_screen;

	required_region_ptr<uint8_t> m_mainrom;
	required_region_ptr<uint16_t> m_gfx;

	bool m_opcode_ram_movable = false;

private:
	required_device<palette_device> m_palette;

	memory_view m_bankview;
	required_memory_bank m_rombank;
	memory_share_creator<uint8_t> m_opcode_ram;
	memory_share_creator<uint8_t> m_fb;

	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::specific m_program;

	static constexpr int FB_WIDTH = 512;
	static constexpr int FB_HEIGHT = 256;

	uint8_t m_blitter_regs[0x0a] = {};
	uint8_t m_ctrl = 0;
	uint8_t m_displayed_page = 0;
	uint8_t m_bank = 0;
	uint8_t m_opcode_ctrl = 0;
	uint8_t m_irq_pending = 0;
	uint8_t m_serial_irq = 0;

	void do_blit();

	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void vblank_w(int state);
	uint8_t active_irqs() const { return (m_irq_pending | (m_serial_irq << 3)) & m_ctrl & 0x0e; }
	void update_irq();
	IRQ_CALLBACK_MEMBER(irq_ack);

	bool opcode_ram_selected(offs_t address) const;
	uint8_t opcode_r(offs_t offset);
	void opcode_ram_w(offs_t offset, uint8_t data);
	void blitter_w(offs_t offset, uint8_t data);
	uint8_t ctrl_r();
	void ctrl_w(uint8_t data);
	uint8_t bank_r();
	void bank_w(uint8_t data);
	void opcode_ctrl_w(uint8_t data);
	uint8_t status_r();

	void program_map(address_map &map) ATTR_COLD;
	void opcodes_map(address_map &map) ATTR_COLD;
};


class luckyvl_state : public syvg_state
{
public:
	luckyvl_state(const machine_config &mconfig, device_type type, const char *tag) :
		syvg_state(mconfig, type, tag),
		m_hopper(*this, "hopper"),
		m_ticket(*this, "ticket"),
		m_lamps(*this, "lamp%u", 0U)
	{ }

	void luckyvl(machine_config &config) ATTR_COLD;

	void init_luckyvl() ATTR_COLD;

private:
	required_device<hopper_device> m_hopper;
	required_device<ticket_dispenser_device> m_ticket;

	output_finder<13> m_lamps;

	void outputs_w(uint8_t data);
	void lamps_counters_w(uint8_t data);
	void lamps_w(uint8_t data);
	void misc_w(uint8_t data);

	void io_map(address_map &map) ATTR_COLD;
};


class iam2_state : public syvg_state
{
protected:
	iam2_state(const machine_config &mconfig, device_type type, const char *tag) :
		syvg_state(mconfig, type, tag),
		m_oki(*this, "oki"),
		m_dsw(*this, "DSW%u", 1U),
		m_in2(*this, "IN2")
	{
		m_opcode_ram_movable = true;
	}

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	uint8_t dsw_r();

	void iam2_base(machine_config &config) ATTR_COLD;

	void iam2_io_map(address_map &map) ATTR_COLD;

	required_device<okim6295_device> m_oki;
	required_ioport_array<4> m_dsw;
	optional_ioport m_in2;

	uint8_t m_dsw_select = 0;
};


class zhonggmj_state : public iam2_state
{
public:
	zhonggmj_state(const machine_config &mconfig, device_type type, const char *tag) :
		iam2_state(mconfig, type, tag),
		m_hopper(*this, "hopper"),
		m_keys(*this, "KEY%u", 0U),
		m_keys_ext(*this, "IN3")
	{ }

	void mahjong(machine_config &config) ATTR_COLD;
	void zhonggmj(machine_config &config) ATTR_COLD;
	void mgjinpai(machine_config &config) ATTR_COLD;

	void init_zhonggmj() ATTR_COLD;
	void init_zhonggmj25cn() ATTR_COLD;
	void init_zhsihai() ATTR_COLD;
	void init_mgjinpai() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<hopper_device> m_hopper;
	required_ioport_array<5> m_keys;
	optional_ioport m_keys_ext;

	uint8_t m_key_select = 0;

	uint8_t keys_r();
	uint8_t zhonggmj_keys_r();
	uint8_t mgjinpai_keys_r();
	void outputs_w(uint8_t data);
	void key_select_w(uint8_t data);

	void decrypt_program() ATTR_COLD;
	void descramble_gfx() ATTR_COLD;

	void io_map(address_map &map) ATTR_COLD;
	void zhonggmj_io_map(address_map &map) ATTR_COLD;
	void mgjinpai_io_map(address_map &map) ATTR_COLD;
};


class szjl_state : public iam2_state
{
public:
	szjl_state(const machine_config &mconfig, device_type type, const char *tag) :
		iam2_state(mconfig, type, tag),
		m_eeprom(*this, "eeprom"),
		m_uart(*this, "uart")
	{ }

	void szjl(machine_config &config) ATTR_COLD;

	void init_szjl() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	required_device<eeprom_serial_93cxx_device> m_eeprom;
	required_device<i8251_device> m_uart;

	int touch_transform(int *touch_x, int *touch_y);

	void outputs_w(uint8_t data);
	void eeprom_w(uint8_t data);

	void io_map(address_map &map) ATTR_COLD;
};


uint32_t syvg_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	uint8_t const *const page = &m_fb[m_displayed_page * FB_WIDTH * FB_HEIGHT];
	pen_t const *const pens = m_palette->pens();

	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		uint8_t const *const src = &page[y * FB_WIDTH];
		uint32_t *const dst = &bitmap.pix(y);

		for (int x = cliprect.left(); x <= cliprect.right(); x++)
			dst[x] = pens[src[x]];
	}

	return 0;
}


void syvg_state::do_blit()
{
	uint8_t const *const r = m_blitter_regs;

	int const width = r[0] + 1; // in words, 3 pixels each
	int const height = r[1] + 1;
	uint32_t src = get_u24le(&r[2]);
	uint8_t const flags = r[5];
	int const x0 = util::sext(get_u16le(&r[6]), 11);
	int const y0 = util::sext(((r[7] & 0x18) << 5) | r[8], 10); // TODO: 0xfff9 is always 0, probably only starts the blit
	uint8_t const color = (flags & 0x07) << 5;

	// draws into the page not selected by 0xfffa bit 0
	uint8_t *const page = &m_fb[(BIT(m_ctrl, 0) ^ 1) * FB_WIDTH * FB_HEIGHT];

	if (flags & ~0x1f)
		LOG("blitter: unknown flags %02x\n", flags);

	if (BIT(flags, 4))
	{
		// the source registers still hold the previous blit's values here (e.g. the last luckyvl title screen
		// coin frame), so they're not used. TODO: fill value, width units only guessed from the screen clear
		for (int y = 0; y < height; y++)
		{
			int const dy = y0 + y;

			if (dy < 0 || dy >= FB_HEIGHT)
				continue;

			for (int x = 0; x < width * 3; x++)
			{
				int const dx = x0 + x;

				if (dx >= 0 && dx < FB_WIDTH)
					page[dy * FB_WIDTH + dx] = 0;
			}
		}
		return;
	}

	bool const opaque = BIT(flags, 3);

	for (int y = 0; y < height; y++)
	{
		int const dy = y0 + y;

		if (dy < 0 || dy >= FB_HEIGHT)
		{
			src += width;
			continue;
		}

		for (int x = 0; x < width; x++, src++)
		{
			// zhonggmj also asks for sprites beyond the only populated gfx ROM (U6), see the notes
			uint16_t pixels = (src < m_gfx.length()) ? m_gfx[src] : 0;

			for (int p = 0; p < 3; p++, pixels >>= 5)
			{
				int const dx = x0 + x * 3 + p;
				uint8_t const pen = pixels & 0x1f;

				if (dx >= 0 && dx < FB_WIDTH && (pen || opaque))
					page[dy * FB_WIDTH + dx] = color | pen;
			}
		}
	}
}


void syvg_state::blitter_w(offs_t offset, uint8_t data)
{
	m_blitter_regs[offset] = data;

	LOGBLITTER("%s: blitter reg %x = %02x\n", machine().describe_context(), offset, data);

	if (offset == 0x09)
	{
		LOGBLITTER("blitter: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
				m_blitter_regs[0], m_blitter_regs[1], m_blitter_regs[2], m_blitter_regs[3], m_blitter_regs[4],
				m_blitter_regs[5], m_blitter_regs[6], m_blitter_regs[7], m_blitter_regs[8], m_blitter_regs[9]);

		do_blit();
	}
}

uint8_t syvg_state::ctrl_r()
{
	// bit 4 = displayed page, the code waits for it to match the requested page (bit 0)
	return (m_ctrl & ~0x10) | (m_displayed_page << 4);
}

void syvg_state::ctrl_w(uint8_t data)
{
	if ((m_ctrl ^ data) & ~0x0f)
		LOG("%s: ctrl_w unknown bits %02x\n", machine().describe_context(), data);

	m_ctrl = data;

	// the ISRs clear their enable bit on entry and set it again on exit, which acknowledges the request
	m_irq_pending &= m_ctrl;

	update_irq();
}

uint8_t syvg_state::bank_r()
{
	return m_bank;
}

void syvg_state::bank_w(uint8_t data)
{
	if ((m_bank ^ data) & 0xf0)
		LOGBANK("%s: bank_w high nibble %02x\n", machine().describe_context(), data);

	m_bank = data;

	uint8_t const sel = data & 0x0f;

	if (sel < (m_mainrom.bytes() / 0x8000) - 1)
	{
		m_rombank->set_entry(sel);

		m_bankview.select(0);
	}
	else if (sel == 0x0e)
	{
		m_bankview.select(1);
	}
	else
	{
		LOGBANK("%s: unknown bank %x\n", machine().describe_context(), sel);
		m_bankview.disable();
	}
}

void syvg_state::opcode_ctrl_w(uint8_t data)
{
	// TODO: bits 1-7, only luckyvl sets them
	m_opcode_ctrl = data;
}

bool syvg_state::opcode_ram_selected(offs_t address) const
{
	// bit 1 moves the RAM to 0x0300-0x037f on the I.A.M. PCBs (only mgjinpai sets it, its trampolines are there).
	// TODO: luckyvl writes 0xff and has code at 0x0300, so its chip either ignores bit 1 or doesn't have the RAM
	offs_t const base = (m_opcode_ram_movable && BIT(m_opcode_ctrl, 1)) ? 0x0300 : 0x0100;

	return BIT(m_opcode_ctrl, 0) && ((address & ~0x7f) == base);
}

uint8_t syvg_state::opcode_r(offs_t offset)
{
	offs_t const address = 0x0100 + offset;

	return opcode_ram_selected(address) ? m_opcode_ram[address & 0x7f] : m_mainrom[address];
}

void syvg_state::opcode_ram_w(offs_t offset, uint8_t data)
{
	offs_t const address = 0x0100 + offset;

	if (opcode_ram_selected(address))
		m_opcode_ram[address & 0x7f] = data;
}

uint8_t syvg_state::status_r()
{
	// bit 0: polled (waits while set) before flipping page, guessed to be display active
	// bit 1: polled (waits while set) before writing to the blitter, so busy. TODO: blitter timing
	return m_screen->vblank() ? 0x00 : 0x01;
}


void luckyvl_state::outputs_w(uint8_t data)
{
	machine().bookkeeping().coin_counter_w(0, BIT(data, 0)); // key in
	machine().bookkeeping().coin_counter_w(1, BIT(data, 1)); // coin A
	machine().bookkeeping().coin_counter_w(2, BIT(data, 2)); // coin B

	// TODO: bit 3 set on errors, bit 4 set on wins of 100 or more
	if (data & 0x98)
		LOGOUTPUTS("%s: outputs_w %02x\n", machine().describe_context(), data);

	m_hopper->motor_w(BIT(data, 5));
	m_ticket->motor_w(BIT(data, 6));
}

void luckyvl_state::lamps_counters_w(uint8_t data)
{
	// lamps follow the IN2 bit order
	m_lamps[8] = BIT(data, 0); // start
	m_lamps[9] = BIT(data, 1); // bet
	m_lamps[10] = BIT(data, 2); // take
	m_lamps[11] = BIT(data, 4); // ticket payout
	m_lamps[12] = BIT(data, 5); // hopper payout

	machine().bookkeeping().coin_counter_w(3, BIT(data, 3)); // key out
	machine().bookkeeping().coin_counter_w(4, BIT(data, 6)); // tickets out
	machine().bookkeeping().coin_counter_w(5, BIT(data, 7)); // coins out
}

void luckyvl_state::lamps_w(uint8_t data)
{
	// lamps follow the IN0 bit order: stop 1-5, small, double up, big
	for (int i = 0; i < 8; i++)
		m_lamps[i] = BIT(data, i);
}

void luckyvl_state::misc_w(uint8_t data)
{
	// TODO: only bit 0 seems used, 1 written right after the OKI init
	LOGOUTPUTS("%s: misc_w %02x\n", machine().describe_context(), data);
}


uint8_t iam2_state::dsw_r()
{
	uint8_t data = 0xff;

	for (int i = 0; i < 4; i++)
	{
		if (!BIT(m_dsw_select, i))
			data &= m_dsw[i]->read();
	}

	return data;
}


uint8_t zhonggmj_state::keys_r()
{
	uint8_t data = 0xff;

	for (int i = 0; i < 5; i++)
	{
		if (!BIT(m_key_select, i))
			data &= m_keys[i]->read() | 0xc0;
	}

	// bits 6-7 aren't part of the matrix (mgjinpai has the hopper sensor there)
	return data & m_keys_ext.read_safe(0xff);
}

uint8_t zhonggmj_state::zhonggmj_keys_r()
{
	// the direct-button harness replaces the matrix in the Buttons setting
	if ((m_dsw[1]->read() & 0x03) == 0x02)
		return m_in2->read();

	return keys_r();
}

uint8_t zhonggmj_state::mgjinpai_keys_r()
{
	// in the joystick setting the program reads this directly, without scanning the matrix
	if (!BIT(m_dsw[1]->read(), 1))
		return m_in2->read() & m_keys_ext->read();

	return keys_r();
}

void zhonggmj_state::outputs_w(uint8_t data)
{
	machine().bookkeeping().coin_counter_w(0, BIT(data, 0));
	machine().bookkeeping().coin_counter_w(1, BIT(data, 1));

	m_hopper->motor_w(BIT(data, 2));

	m_dsw_select = data >> 4;
}

void zhonggmj_state::key_select_w(uint8_t data)
{
	m_key_select = data & 0x1f;

	m_oki->set_rom_bank(BIT(data, 5));
}


// The program calibrates the touch screen by itself, but it doesn't support negative offsets (see 0x21d4): if the left
// edge of the picture ends up even slightly below 0, X always reads 0. So the touch panel was presumably larger than the
// picture. TODO: the margin (1/8 on each side) is a guess
int szjl_state::touch_transform(int *touch_x, int *touch_y)
{
	*touch_x = 0x800 + *touch_x * 3 / 4;
	*touch_y = 0x800 + *touch_y * 3 / 4;

	return 1;
}

void szjl_state::outputs_w(uint8_t data)
{
	m_dsw_select = data & 0x0f;

	machine().bookkeeping().coin_counter_w(0, BIT(data, 6));
	machine().bookkeeping().coin_counter_w(1, BIT(data, 7));
}

void szjl_state::eeprom_w(uint8_t data)
{
	m_eeprom->di_write(BIT(data, 2));
	m_eeprom->cs_write(BIT(data, 0));
	m_eeprom->clk_write(BIT(data, 1));
}


void syvg_state::program_map(address_map &map)
{
	map(0x0000, 0x7fff).rom();
	map(0x0100, 0x037f).w(FUNC(syvg_state::opcode_ram_w));
	map(0x8000, 0xdfff).view(m_bankview);
	m_bankview[0](0x8000, 0xdfff).bankr(m_rombank);
	m_bankview[1](0x8000, 0x81ff).ram().w(m_palette, FUNC(palette_device::write8)).share("palette");
	m_bankview[1](0x8200, 0xdfff).ram(); // only 0x8000-0x8fff is cleared at boot, but the PCBs have a 32K SRAM
	map(0xe000, 0xffef).ram().share("nvram");
	map(0xfff0, 0xfff9).w(FUNC(syvg_state::blitter_w));
	map(0xfffa, 0xfffa).rw(FUNC(syvg_state::ctrl_r), FUNC(syvg_state::ctrl_w));
	map(0xfffb, 0xfffb).rw(FUNC(syvg_state::bank_r), FUNC(syvg_state::bank_w));
	map(0xfffc, 0xfffc).w(FUNC(syvg_state::opcode_ctrl_w));
	map(0xfffd, 0xfffd).r(FUNC(syvg_state::status_r));
}

void syvg_state::opcodes_map(address_map &map)
{
	map(0x0000, 0xffff).lr8(NAME([this] (offs_t offset) -> uint8_t { return m_program.read_byte(offset); }));
	map(0x0100, 0x037f).r(FUNC(syvg_state::opcode_r));
}


void luckyvl_state::io_map(address_map &map)
{
	map.unmap_value_high();

	// all accesses are IN/OUT (C) with full 16-bit addresses, mirroring not known
	map(0x4000, 0x4000).portr("IN0");
	map(0x4080, 0x4080).portr("IN1");
	map(0x4100, 0x4100).portr("IN2");
	map(0x4180, 0x4180).portr("IN3");
	map(0x4200, 0x4200).rw("oki", FUNC(okim6295_device::read), FUNC(okim6295_device::write));
	map(0x4280, 0x4280).w(FUNC(luckyvl_state::outputs_w));
	map(0x4300, 0x4300).w(FUNC(luckyvl_state::lamps_counters_w));
	map(0x4380, 0x4380).w(FUNC(luckyvl_state::lamps_w));
	map(0x4400, 0x4400).w(FUNC(luckyvl_state::misc_w));
}

void iam2_state::iam2_io_map(address_map &map)
{
	map.unmap_value_high();

	map(0x4000, 0x4000).portr("IN0");
	map(0x4080, 0x4080).portr("IN1");
	map(0x4300, 0x4300).rw(m_oki, FUNC(okim6295_device::read), FUNC(okim6295_device::write));
}

void zhonggmj_state::io_map(address_map &map)
{
	iam2_io_map(map);

	map(0x4100, 0x4100).r(FUNC(zhonggmj_state::keys_r));
	map(0x4180, 0x4180).w(FUNC(zhonggmj_state::outputs_w));
	map(0x4200, 0x4200).w(FUNC(zhonggmj_state::key_select_w));
	map(0x4280, 0x4280).r(FUNC(zhonggmj_state::dsw_r));
}

void zhonggmj_state::zhonggmj_io_map(address_map &map)
{
	io_map(map);

	map(0x4100, 0x4100).r(FUNC(zhonggmj_state::zhonggmj_keys_r));
}

void zhonggmj_state::mgjinpai_io_map(address_map &map)
{
	io_map(map);

	map(0x4100, 0x4100).r(FUNC(zhonggmj_state::mgjinpai_keys_r));
}

void szjl_state::io_map(address_map &map)
{
	iam2_io_map(map);

	map(0x3000, 0x3001).rw(m_uart, FUNC(i8251_device::read), FUNC(i8251_device::write));
	map(0x4100, 0x4100).portr("IN2");
	map(0x4180, 0x4180).w(FUNC(szjl_state::outputs_w));
	map(0x4200, 0x4200).r(FUNC(szjl_state::dsw_r));
	map(0x4280, 0x4280).w(FUNC(szjl_state::eeprom_w));
}


static INPUT_PORTS_START( luckyvl )
	// all read through the same routine at 0x10a7, which inverts them
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_SLOT_STOP4 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_SLOT_STOP5 )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_SERVICE( 0x08, IP_ACTIVE_LOW ) // if pressed during boot
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK ) // enters book keeping / config. Default password is all Start
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_SERVICE1 ) PORT_NAME("Attendant") // 'current' in test mode, shows the current / last game records
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r)) // HPSW in test mode
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("ticket", FUNC(ticket_dispenser_device::line_r)) // TKSW in test mode

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Ticket Payout")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT ) // hopper payout
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no effect in test mode
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN ) // no effect in test mode

	PORT_START("IN3")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(4) // R_TEST1 in test mode
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER(4) // R_TEST2 in test mode
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER(4) // R_TEST3 in test mode
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER(4) // R_TEST4 in test mode
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER(4) // R_TEST5 in test mode
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER(4) // R_TEST6 in test mode
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_BUTTON7 ) PORT_PLAYER(4) // R_TEST7 in test mode
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON8 ) PORT_PLAYER(4) // R_TEST8 in test mode

	// no DSWs on PCB
INPUT_PORTS_END

static INPUT_PORTS_START( zhonggmj )
	PORT_INCLUDE(mahjong_matrix_1p_bet_wup)

	PORT_START("IN0")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_COIN1 ) PORT_IMPULSE(5) // key-in with SW3:1 on
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN ) // ignored by the program
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT ) // key-out with SW3:2 on
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN ) // read together with the payout button, no effect seen
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2") // read instead of the mahjong matrix when SW2:1,2 is set to Buttons
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_START1 )         PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )    PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )  PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT )  PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON1 )        PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02) PORT_NAME("Select / Discard") // S1 in book keeping
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_BET )    PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02)
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON3 )        PORT_CONDITION("DSW2", 0x03, EQUALS, 0x02) // S3 (clear) in book keeping, no effect seen in game

	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x01, "Touch Calibration" ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x06, 0x06, "Key-In Credits" ) PORT_DIPLOCATION("SW1:2,3")
	PORT_DIPSETTING(    0x06, "5" )
	PORT_DIPSETTING(    0x04, "10" )
	PORT_DIPSETTING(    0x02, "50" )
	PORT_DIPSETTING(    0x00, "100" )
	PORT_DIPNAME( 0x08, 0x08, "Maximum Credits" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x08, "100" )
	PORT_DIPSETTING(    0x00, "500" )
	PORT_DIPNAME( 0x30, 0x30, "Minimum Bet for Manguan Bonus" ) PORT_DIPLOCATION("SW1:5,6")
	PORT_DIPSETTING(    0x10, "10" )
	PORT_DIPSETTING(    0x20, "6" )
	PORT_DIPSETTING(    0x30, "3" )
	PORT_DIPSETTING(    0x00, "0" )
	PORT_DIPNAME( 0xc0, 0xc0, "Minimum Bet" ) PORT_DIPLOCATION("SW1:7,8")
	PORT_DIPSETTING(    0xc0, "1" )
	PORT_DIPSETTING(    0x80, "2" )
	PORT_DIPSETTING(    0x40, "3" )
	PORT_DIPSETTING(    0x00, "5" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x03, 0x02, "Controls" ) PORT_DIPLOCATION("SW2:1,2") // set to Buttons on the PCB, touch screen not populated
	PORT_DIPSETTING(    0x03, "Mahjong Panel" )
	PORT_DIPSETTING(    0x02, "Buttons" )
	PORT_DIPSETTING(    0x01, "Touch Screen" )
	PORT_DIPSETTING(    0x00, "Touch Screen (alternate)" )
	PORT_DIPNAME( 0x1c, 0x1c, DEF_STR( Coinage ) ) PORT_DIPLOCATION("SW2:3,4,5")
	PORT_DIPSETTING(    0x00, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x1c, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x18, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x14, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x10, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x0c, DEF_STR( 1C_6C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 1C_8C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_10C ) )
	PORT_DIPNAME( 0xe0, 0xe0, "Hopper Pulses per Coin" ) PORT_DIPLOCATION("SW2:6,7,8")
	PORT_DIPSETTING(    0xe0, "1" )
	PORT_DIPSETTING(    0xc0, "2" )
	PORT_DIPSETTING(    0xa0, "5" )
	PORT_DIPSETTING(    0x80, "6" )
	PORT_DIPSETTING(    0x60, "7" )
	PORT_DIPSETTING(    0x40, "8" )
	PORT_DIPSETTING(    0x20, "9" )
	PORT_DIPSETTING(    0x00, "10" )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x01, 0x01, "Credit Input" ) PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(    0x01, "Coin" )
	PORT_DIPSETTING(    0x00, "Key-In" )
	PORT_DIPNAME( 0x02, 0x02, "Payout Mode" ) PORT_DIPLOCATION("SW3:2")
	PORT_DIPSETTING(    0x02, "Hopper" )
	PORT_DIPSETTING(    0x00, "Key-Out" )
	PORT_DIPNAME( 0x04, 0x04, "Direct Double Up" ) PORT_DIPLOCATION("SW3:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, "Double Up Game" ) PORT_DIPLOCATION("SW3:4")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x08, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("SW3:5")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "Credits and Odds" ) PORT_DIPLOCATION("SW3:6")
	PORT_DIPSETTING(    0x20, "Shown" )
	PORT_DIPSETTING(    0x00, "Hidden" )
	PORT_DIPNAME( 0x40, 0x40, "Numbers Shown As" ) PORT_DIPLOCATION("SW3:7")
	PORT_DIPSETTING(    0x40, "Digits" )
	PORT_DIPSETTING(    0x00, "Mahjong Tiles" )
	PORT_DIPNAME( 0x80, 0x80, "Maximum Bet" ) PORT_DIPLOCATION("SW3:8")
	PORT_DIPSETTING(    0x80, "10" )
	PORT_DIPSETTING(    0x00, "20" )

	PORT_START("DSW4")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW4:8" )
INPUT_PORTS_END

static INPUT_PORTS_START( zhsihai )
	PORT_INCLUDE(mahjong_matrix_1p_bet_wup)

	PORT_START("IN0")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_COIN1 ) PORT_IMPULSE(5)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	// only DSW1 and DSW2 are shown on the DIP switch page
	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x01, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x06, 0x06, "Key-In Credits" ) PORT_DIPLOCATION("SW1:2,3")
	PORT_DIPSETTING(    0x00, "5" )
	PORT_DIPSETTING(    0x06, "10" )
	PORT_DIPSETTING(    0x04, "50" )
	PORT_DIPSETTING(    0x02, "100" )
	PORT_DIPNAME( 0x08, 0x08, "Maximum Credits" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x08, "100" )
	PORT_DIPSETTING(    0x00, "500" )
	PORT_DIPNAME( 0x30, 0x30, "Minimum Bet for Manguan Bonus" ) PORT_DIPLOCATION("SW1:5,6")
	PORT_DIPSETTING(    0x10, "10" )
	PORT_DIPSETTING(    0x20, "6" )
	PORT_DIPSETTING(    0x30, "3" )
	PORT_DIPSETTING(    0x00, "0" )
	PORT_DIPNAME( 0xc0, 0xc0, "Minimum Bet" ) PORT_DIPLOCATION("SW1:7,8")
	PORT_DIPSETTING(    0xc0, "1" )
	PORT_DIPSETTING(    0x80, "2" )
	PORT_DIPSETTING(    0x40, "3" )
	PORT_DIPSETTING(    0x00, "5" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x01, 0x01, "Continue" ) PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x0e, 0x0e, DEF_STR( Coinage ) ) PORT_DIPLOCATION("SW2:2,3,4")
	PORT_DIPSETTING(    0x00, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x0e, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x0c, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x0a, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 1C_6C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_8C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 1C_10C ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW2:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW2:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW2:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW2:8" )

	PORT_START("DSW3")
	// turns the exit item of the DIP switch page into a button, probably the touch screen setting
	PORT_DIPNAME( 0x01, 0x01, "Controls" ) PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(    0x01, "Mahjong Panel" )
	PORT_DIPSETTING(    0x00, "Touch Screen" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW3:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW3:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW3:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW3:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW3:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW3:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW3:8" )

	PORT_START("DSW4")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW4:8" )
INPUT_PORTS_END

static INPUT_PORTS_START( mgjinpai )
	PORT_INCLUDE(mahjong_matrix_1p_bet_wup)

	PORT_START("IN0") // names from the input test (hold service while booting)
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN ) // TK in the input test
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_COIN1 ) PORT_IMPULSE(5)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_START1 ) PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )    PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )  PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT )  PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0xf0, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2") // read instead of the mahjong matrix when SW2:2 is set to Joystick
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )     PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00) PORT_NAME("Draw / Discard")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_MAHJONG_BET ) PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON2 )     PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00) PORT_NAME("Confirm")
	PORT_BIT( 0x38, IP_ACTIVE_LOW, IPT_UNKNOWN )     PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNUSED ) // the hopper sensor still comes from IN3
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )     PORT_CONDITION("DSW2", 0x02, EQUALS, 0x00)

	PORT_START("IN3") // read together with the mahjong matrix
	PORT_BIT( 0x3f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r)) // HP in the input test
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	// DSW1 - DSW3 are shown on the DIP switch page together with the input test
	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x01, "Nudity" ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x06, 0x06, "Key-In Credits" ) PORT_DIPLOCATION("SW1:2,3")
	PORT_DIPSETTING(    0x06, "5" )
	PORT_DIPSETTING(    0x04, "10" )
	PORT_DIPSETTING(    0x02, "50" )
	PORT_DIPSETTING(    0x00, "100" )
	PORT_DIPNAME( 0x08, 0x08, "Maximum Credits" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x08, "100" )
	PORT_DIPSETTING(    0x00, "500" )
	PORT_DIPNAME( 0x30, 0x30, "Minimum Bet for Manguan Bonus" ) PORT_DIPLOCATION("SW1:5,6")
	PORT_DIPSETTING(    0x10, "10" )
	PORT_DIPSETTING(    0x20, "6" )
	PORT_DIPSETTING(    0x30, "3" )
	PORT_DIPSETTING(    0x00, "0" )
	PORT_DIPNAME( 0xc0, 0xc0, "Minimum Bet" ) PORT_DIPLOCATION("SW1:7,8")
	PORT_DIPSETTING(    0xc0, "1" )
	PORT_DIPSETTING(    0x80, "2" )
	PORT_DIPSETTING(    0x40, "3" )
	PORT_DIPSETTING(    0x00, "5" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x01, 0x01, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, "Controls" ) PORT_DIPLOCATION("SW2:2")
	PORT_DIPSETTING(    0x02, "Mahjong Panel" )
	PORT_DIPSETTING(    0x00, "Joystick" )
	PORT_DIPNAME( 0x04, 0x04, "Continue" ) PORT_DIPLOCATION("SW2:3")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x04, DEF_STR( On ) )
	PORT_DIPNAME( 0x18, 0x18, DEF_STR( Coinage ) ) PORT_DIPLOCATION("SW2:4,5")
	PORT_DIPSETTING(    0x00, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x18, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x10, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 1C_3C ) )
	PORT_DIPNAME( 0xe0, 0xe0, "Hopper Pulses per Coin" ) PORT_DIPLOCATION("SW2:6,7,8") // TK ratio on the DIP switch page
	PORT_DIPSETTING(    0xe0, "1" )
	PORT_DIPSETTING(    0xc0, "2" )
	PORT_DIPSETTING(    0xa0, "5" )
	PORT_DIPSETTING(    0x80, "6" )
	PORT_DIPSETTING(    0x60, "7" )
	PORT_DIPSETTING(    0x40, "8" )
	PORT_DIPSETTING(    0x20, "9" )
	PORT_DIPSETTING(    0x00, "10" )

	PORT_START("DSW3")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW3:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW3:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW3:3" )
	PORT_DIPNAME( 0x08, 0x08, "Fan Count Hint" ) PORT_DIPLOCATION("SW3:4")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x08, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, "Discard Hint" ) PORT_DIPLOCATION("SW3:5")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW3:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW3:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW3:8" ) // read as 10 / 20 like the zhonggmj maximum bet, not shown on the DIP switch page

	PORT_START("DSW4")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW4:8" )
INPUT_PORTS_END

static INPUT_PORTS_START( szjl )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("Select / Confirm")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON3 )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_BUTTON4 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_COIN1 ) PORT_IMPULSE(5)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_COIN2 ) PORT_IMPULSE(5)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_SERVICE_NO_TOGGLE( 0x10, IP_ACTIVE_LOW ) // DIP switch test and book keeping
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_SERVICE1 ) PORT_NAME("Service Credit / Clear")
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	PORT_START("DSW1")
	PORT_DIPNAME( 0x01, 0x01, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x01, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x00, "Controls" ) PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x02, "Buttons" )
	PORT_DIPSETTING(    0x00, "Touch Screen" )
	PORT_DIPNAME( 0x0c, 0x0c, "Initial Score" ) PORT_DIPLOCATION("SW1:3,4")
	PORT_DIPSETTING(    0x0c, "2000" )
	PORT_DIPSETTING(    0x08, "3000" )
	PORT_DIPSETTING(    0x04, "5000" )
	PORT_DIPSETTING(    0x00, "6000" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW1:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW1:6" )
	PORT_DIPNAME( 0xc0, 0xc0, "Time Setting" ) PORT_DIPLOCATION("SW1:7,8")
	PORT_DIPSETTING(    0x00, "90" )
	PORT_DIPSETTING(    0x40, "120" )
	PORT_DIPSETTING(    0x80, "150" )
	PORT_DIPSETTING(    0xc0, "180" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x01, 0x01, "Touch Calibration" ) PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, DEF_STR( Language ) ) PORT_DIPLOCATION("SW2:2")
	PORT_DIPSETTING(    0x02, DEF_STR( Chinese ) )
	PORT_DIPSETTING(    0x00, DEF_STR( English ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW2:3" )
	PORT_DIPNAME( 0x08, 0x08, DEF_STR( Free_Play ) ) PORT_DIPLOCATION("SW2:4")
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x30, 0x30, "Coin 1 Credits" ) PORT_DIPLOCATION("SW2:5,6")
	PORT_DIPSETTING(    0x30, "1" )
	PORT_DIPSETTING(    0x20, "2" )
	PORT_DIPSETTING(    0x10, "3" )
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPNAME( 0xc0, 0xc0, "Coin 1 Coins" ) PORT_DIPLOCATION("SW2:7,8")
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPSETTING(    0x40, "3" )
	PORT_DIPSETTING(    0x80, "2" )
	PORT_DIPSETTING(    0xc0, "1" )

	PORT_START("DSW3")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW3:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW3:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW3:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW3:4" )
	PORT_DIPNAME( 0x30, 0x30, "Coin 2 Credits" ) PORT_DIPLOCATION("SW3:5,6")
	PORT_DIPSETTING(    0x30, "1" )
	PORT_DIPSETTING(    0x20, "2" )
	PORT_DIPSETTING(    0x10, "3" )
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPNAME( 0xc0, 0xc0, "Coin 2 Coins" ) PORT_DIPLOCATION("SW3:7,8")
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPSETTING(    0x40, "3" )
	PORT_DIPSETTING(    0x80, "2" )
	PORT_DIPSETTING(    0xc0, "1" )

	PORT_START("DSW4")
	PORT_DIPUNKNOWN_DIPLOC( 0x01, 0x01, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x02, 0x02, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW4:8" )
INPUT_PORTS_END


// 0xfffa bit 1 enables the IRQ with vector 0x42, bit 2 the one with vector 0x46, bit 3 the one with vector 0x40
void syvg_state::update_irq()
{
	m_maincpu->set_input_line(0, active_irqs() ? ASSERT_LINE : CLEAR_LINE);
}

IRQ_CALLBACK_MEMBER(syvg_state::irq_ack)
{
	// the requests are acknowledged by clearing their enable bit (see ctrl_w), not by the acknowledge cycle
	// TODO: priority unknown
	uint8_t const active = active_irqs();

	if (BIT(active, 3))
		return 0x40;
	else
		return BIT(active, 2) ? 0x46 : 0x42;
}

// level from the serial receiver, only goes away when the data is read
void syvg_state::serial_irq_w(int state)
{
	m_serial_irq = state ? 1 : 0;

	update_irq();
}

void syvg_state::vblank_w(int state)
{
	if (state)
	{
		m_irq_pending |= 0x04;
		update_irq();
	}
	else
	{
		// The flip routine (0x0bb5 in luckyvl) waits for vblank, writes bit 0 and then waits for bit 4 to follow, so the
		// page selection is taken at the end of vblank (latching it at vblank start would make every redraw
		// last at least two frames). TODO: verify
		m_displayed_page = BIT(m_ctrl, 0);
	}
}

// zhonggmj needs exactly 4 of these per frame: it scans the first 4 rows of the mahjong matrix here (0x0d74, the row
// counter is ANDed with 3), while its vblank ISR (0x0aee) reads the last one and restarts the scan. With any other rate it
// loses or mixes up rows.
// In luckyvl the software timers at 0xe299-0xe2a4 are only decremented by this ISR (0x027b). The long delays loaded there are
// all multiples of 125 (mostly 250, 750 and 1250), so round numbers of seconds at 250 Hz: 4 per frame fits there too.
// All games also handle OKI / hopper / coins here.
// TODO: source unknown
TIMER_DEVICE_CALLBACK_MEMBER(syvg_state::timer42_cb)
{
	m_irq_pending |= 0x02;

	update_irq();
}


void syvg_state::machine_start()
{
	m_rombank->configure_entries(0, (m_mainrom.bytes() / 0x8000) - 1, &m_mainrom[0x8000], 0x8000);

	m_maincpu->space(AS_PROGRAM).specific(m_program);

	save_item(NAME(m_blitter_regs));
	save_item(NAME(m_ctrl));
	save_item(NAME(m_displayed_page));
	save_item(NAME(m_bank));
	save_item(NAME(m_opcode_ctrl));
	save_item(NAME(m_irq_pending));
	save_item(NAME(m_serial_irq));
}

void syvg_state::machine_reset()
{
	m_ctrl = 0;
	m_displayed_page = 0;
	m_opcode_ctrl = 0;
	m_irq_pending = 0;
	bank_w(0);
}

void iam2_state::machine_start()
{
	syvg_state::machine_start();

	save_item(NAME(m_dsw_select));
}

void iam2_state::machine_reset()
{
	syvg_state::machine_reset();

	m_dsw_select = 0x0f;
}

void zhonggmj_state::machine_start()
{
	iam2_state::machine_start();

	save_item(NAME(m_key_select));
}

void zhonggmj_state::machine_reset()
{
	iam2_state::machine_reset();

	m_key_select = 0x1f;
}

void szjl_state::machine_start()
{
	iam2_state::machine_start();

	m_uart->write_cts(0); // tied active
}


void syvg_state::syvg_base(machine_config &config, const XTAL &clock, int htotal)
{
	// divider not verified: with / 4 and / 3 szjl can't redraw even its static disclaimer in one frame, so the screens
	// timed by counting page flips (750 for the disclaimer, see 0x9e63 in bank 2) last up to twice as long
	Z80(config, m_maincpu, clock / 2);
	m_maincpu->set_addrmap(AS_PROGRAM, &syvg_state::program_map);
	m_maincpu->set_addrmap(AS_OPCODES, &syvg_state::opcodes_map);
	m_maincpu->set_irq_acknowledge_callback(FUNC(syvg_state::irq_ack));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	SCREEN(config, m_screen);
	// TODO: timings not verified, chosen to give the 15.75 kHz on the luckyvl sticker and ~60 Hz
	m_screen->set_raw(clock / 2, htotal, 0, 512, 262, 0, 240);
	m_screen->set_screen_update(FUNC(syvg_state::screen_update));
	m_screen->screen_vblank().set(FUNC(syvg_state::vblank_w));

	TIMER(config, "timer42").configure_scanline(FUNC(syvg_state::timer42_cb), "screen", 30, 60); // 4 per frame, see timer42_cb. TODO: guessed scanlines

	PALETTE(config, m_palette).set_format(palette_device::xBGR_555, 0x100);

	SPEAKER(config, "mono").front_center();
}

void luckyvl_state::luckyvl(machine_config &config)
{
	syvg_base(config, 21_MHz_XTAL, 667);

	m_maincpu->set_addrmap(AS_IO, &luckyvl_state::io_map);

	HOPPER(config, m_hopper, attotime::from_msec(100)); // TODO: period not verified
	TICKET_DISPENSER(config, m_ticket, attotime::from_msec(100)); // TODO: period not verified

	OKIM6295(config, "oki", 21_MHz_XTAL / 20, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0); // TODO: divider and pin 7 not verified
}

void iam2_state::iam2_base(machine_config &config)
{
	syvg_base(config, 24_MHz_XTAL, 762);

	OKIM6295(config, m_oki, 24_MHz_XTAL / 24, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0); // TODO: divider and pin 7 not verified
}

void zhonggmj_state::mahjong(machine_config &config)
{
	iam2_base(config);

	m_maincpu->set_addrmap(AS_IO, &zhonggmj_state::io_map);

	HOPPER(config, m_hopper, attotime::from_msec(100)); // TODO: period not verified
}

void zhonggmj_state::zhonggmj(machine_config &config)
{
	mahjong(config);

	m_maincpu->set_addrmap(AS_IO, &zhonggmj_state::zhonggmj_io_map);
}

void zhonggmj_state::mgjinpai(machine_config &config)
{
	mahjong(config);

	m_maincpu->set_addrmap(AS_IO, &zhonggmj_state::mgjinpai_io_map);
}

void szjl_state::szjl(machine_config &config)
{
	iam2_base(config);

	m_maincpu->set_addrmap(AS_IO, &szjl_state::io_map);

	EEPROM_93C46_16BIT(config, m_eeprom);

	// the program sets mode 0x4f (8N1, x64)
	I8251(config, m_uart);
	m_uart->txd_handler().set("microtouch", FUNC(microtouch_device::rx));
	m_uart->rxrdy_handler().set(FUNC(szjl_state::serial_irq_w));

	clock_device &uart_clock(CLOCK(config, "uart_clock", 12.288_MHz_XTAL / 20)); // divider not verified
	uart_clock.signal_handler().set(m_uart, FUNC(i8251_device::write_txc));
	uart_clock.signal_handler().append(m_uart, FUNC(i8251_device::write_rxc));

	microtouch_device &microtouch(MICROTOUCH(config, "microtouch", 9600)); // controller model unknown
	microtouch.stx().set(m_uart, FUNC(i8251_device::write_rxd));
	microtouch.set_touch_callback(FUNC(szjl_state::touch_transform));
}

/*
SYVG (Shyh-Yuan VideoGames / Shyh-Yuan Electronics - spelt Shih Yuan on some stickers) PCB

Z80 or Z180 based MCU (164 pin, correct arch / model currently unknown);
CPLD (84 pin, model currently unknown);
UT6264CPCL-70LL SRAM;
UT61256JC-12 SRAM;
2x SB61H1024AS-12 SRAM;
U6295
21.0000 MHz XTAL

PCB has no evident marking. One sticker: 15.75KHz (CGA)
*/
ROM_START( luckyvl )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "lucky-v-line_202.u19", 0x00000, 0x20000, CRC(fe5aa9a6) SHA1(a64a5c2a74109595c5e37a6f12b7556a3a167d04) ) // encrypted

	ROM_REGION16_LE( 0x100000, "gfx", 0 )
	ROM_LOAD16_BYTE( "lucky-v-line.u5", 0x00000, 0x80000, CRC(06916190) SHA1(af172259058eb39df8e559e848236e312fe70af2) ) // FIXED BITS (xxxxxxx0)
	ROM_LOAD16_BYTE( "lucky-v-line.u6", 0x00001, 0x80000, CRC(48cf0795) SHA1(baabf1cb0b658bddf8f5dfbf7752dc7f41dcbc93) )

	ROM_REGION( 0x40000, "oki", 0 )
	ROM_LOAD( "lucky-v-line_sound.u17", 0x00000, 0x40000, CRC(dd548bf9) SHA1(7aa0a772b98dbfee27a4f437f5723075b44d3cb7) )
ROM_END

/*
I.A.M. IAMPCB0007-02 1184003B PCB

IAM2 F99130265 custom chip;
UT6264PC-70LL SRAM;
N3412256P-15 SRAM (near IAM2);
2x IS61C1024-20K SRAM (near IAM2);
U6295
24 MHz XTAL (near IAM2)
4 banks of 8 DIP switches
Unpopulated 42 pin position (U5) next to the gfx ROM and unpopulated 28 pin position, probably for an i8251
*/
ROM_START( zhonggmj )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "zhonggmjmajiang_p28f020.u21", 0x00000, 0x40000, CRC(b6dda141) SHA1(bdaa88d5802226a252bbb222ae37cbc1a9bf0461) ) // encrypted

	ROM_REGION16_LE( 0x400000, "gfx", 0 )
	ROM_LOAD( "zhonggmjmajiang_p28f020.u6", 0x000000, 0x400000, CRC(156eca53) SHA1(7b044048b23b3472a27e32aa05a604a3a4bacd7b) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "zhonggmjmajiang_data.u15", 0x00000, 0x80000, CRC(99cb835d) SHA1(3f74e9dcfb9dfcc798fb9abb93afd865a1c6e200) )
ROM_END

// 中國麻將 (Zhōngguó Májiàng), older version
// This set came as LZHUF compressed files, no PCB info / ROM labels / ROM locations
ROM_START( zhonggmj25cn )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "chmj.cin", 0x00000, 0x40000, CRC(f6109846) SHA1(09ddb699ce06d6e235a900fbcd32ea0f1bb98684) ) // encrypted

	ROM_REGION16_LE( 0x400000, "gfx", 0 )
	ROM_LOAD( "chmj.cmg", 0x000000, 0x400000, CRC(2efb84a5) SHA1(f87a0f0d74e15c5bebec8f56e023c2a65a792ea7) ) // FIXED BITS (0xxxxxxxxxxxxxxx)

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "chmj.cce", 0x00000, 0x80000, CRC(99cb835d) SHA1(3f74e9dcfb9dfcc798fb9abb93afd865a1c6e200) )
ROM_END

// 縱橫四海 (Zònghéng Sìhǎi). The program ROM identifies itself as DHSH 2.02
// This set came as LZHUF compressed files, no PCB info / ROM labels / ROM locations
ROM_START( zhsihai )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "dhsh.bxp", 0x00000, 0x40000, CRC(6cc40015) SHA1(fcf87178d1e6ed1d6eb39493634366c40def4c03) ) // encrypted

	// 4M + 128K, the last 128K are used (A21 high), probably from the U5 position unpopulated on the zhonggmj PCB
	ROM_REGION16_LE( 0x420000, "gfx", 0 )
	ROM_LOAD( "dhsh.exp", 0x000000, 0x420000, CRC(76e5340b) SHA1(2568708f3e54eeaf9e6c4104f4ef8bc518a8512c) ) // FIXED BITS (0xxxxxxxxxxxxxxx)

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "dhsh.cce", 0x00000, 0x80000, CRC(946e54d3) SHA1(3aa58f1e1a313502757472b20156cb847265fec0) )
ROM_END

// 滿貫金牌 (Mǎnguàn Jīnpái). The program ROM identifies itself as IAM MG-26-TW and also contains the string
// "YUE TA CO., LTD.", the title screen shows Copyright by I.T.F. Co., Ltd.
// This set came as LZHUF compressed files, no PCB info / ROM labels / ROM locations
ROM_START( mgjinpai )
	ROM_REGION( 0x40000, "maincpu", 0 )
	ROM_LOAD( "mgin.cin", 0x00000, 0x40000, CRC(ddfdaa33) SHA1(6b08d51ef5425ba92dfcc24860fafdf9715af1b9) ) // encrypted

	ROM_REGION16_LE( 0x400000, "gfx", 0 )
	ROM_LOAD( "mgin.cmg", 0x000000, 0x400000, CRC(6ab02b4b) SHA1(fe5883ba20fa459cec942e04ca138948fbc54768) ) // FIXED BITS (0xxxxxxxxxxxxxxx)

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "mgin.cce", 0x00000, 0x80000, CRC(8418f9e5) SHA1(1de28be4d995675dd9b470b349733ae31e8caf53) )
ROM_END

// 神州接龙 (Shénzhōu Jiēlóng)
// this is on a different PCB with very similar components, adding a 93C46N EEPROM and a serial port for the touch screen (Mitsubishi
// M5L825x, probably M5L8251, ICL232, DB9 connector). There's also a 12.2880 XTAL next to a 74LS163 and a 74F74, probably
// for the serial port (12.288 MHz / 20 = 9600 x 64)
// the IAM2 PCB has number F99040223
ROM_START( szjl )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "gltk-17cn.u19", 0x00000, 0x20000, CRC(bc5fcea0) SHA1(1ba496fe9fcbfc3b24048b12ce11d5a6ec3651ef) ) // encrypted

	ROM_REGION16_LE( 0x100000, "gfx", 0 )
	ROM_LOAD( "gltk-dtwo.u20", 0x000000, 0x100000, CRC(672649fd) SHA1(5780ebd73277540d82adff41bb6e272c9b461afc) ) // FIXED BITS (xxxxxxxx0xxxxxxx)

	ROM_REGION( 0x40000, "oki", 0 )
	ROM_LOAD( "gltk-dath1.u21", 0x00000, 0x40000, CRC(a8b8ae92) SHA1(d73223922a0212988db191fb6d1f83251d37aef0) )
ROM_END


// All the games XOR each program ROM data line with the same function of the (logical) address lines A0-A14
// (A15 and up don't matter). No opcode / data split.
constexpr uint8_t program_xor(offs_t offset)
{
	uint8_t x = 0x7b;

	if (((offset & 0x2800) == 0x0000) && ((offset & 0x4080) != 0x4080))
		x ^= 0x01;

	if ((offset & 0x4901) == 0x0900)
		x ^= 0x02;

	if (((offset & 0x1044) == 0x1044) || ((offset & 0x0244) == 0x0244))
		x ^= 0x04;

	if (((offset & 0x1000) == 0x0000) || ((offset & 0x00a0) == 0x0000) || ((offset & 0x0240) == 0x0240))
		x ^= 0x08;

	if ((offset & 0x440e) == 0x4004)
		x ^= 0x10;

	if ((((offset & 0x0600) == 0x0200) || ((offset & 0x0600) == 0x0400)) && (((offset & 0x0048) == 0x0040) || ((offset & 0x0048) == 0x0008)))
		x ^= 0x20;

	if ((((offset & 0x0280) == 0x0080) || ((offset & 0x0280) == 0x0200)) && ((offset & 0x0006) != 0x0006))
		x ^= 0x40;

	if (((offset & 0x0614) == 0x0214) || ((offset & 0x0e04) == 0x0a04))
		x ^= 0x80;

	return x;
}

void luckyvl_state::init_luckyvl()
{
	// same XOR as the I.A.M. games, with D2 and D7 inverted and some more inversions when A12 and A13 are low.
	// Address and data lines are straight
	for (offs_t i = 0; i < m_mainrom.bytes(); i++)
	{
		uint8_t x = program_xor(i) ^ 0x84;

		if (((i & 0x3000) == 0x0000) && ((i & 0x0c00) != 0x0000))
		{
			x ^= 0x04;

			if ((i & 0x0380) == 0x0380)
				x ^= 0x80;
		}

		m_mainrom[i] ^= x;
	}

	// gfx ROMs: address lines A0-A6 are on A5, A2, A3, A0, A6, A1, A4, data lines are rearranged to have the 3 pixels
	// of 5 bits, left to right, in bits 0-4, 5-9 and 10-14
	std::vector<uint16_t> const gfx(m_gfx.target(), m_gfx.target() + m_gfx.length());

	for (offs_t i = 0; i < gfx.size(); i++)
		m_gfx[i] = bitswap<15>(gfx[(i & ~0x7f) | bitswap<7>(i, 4, 0, 6, 2, 1, 5, 3)], 8, 4, 12, 6, 10, 14, 2, 5, 7, 11, 9, 15, 13, 3, 1);
}

void zhonggmj_state::decrypt_program()
{
	std::vector<uint8_t> const rom(m_mainrom.target(), m_mainrom.target() + m_mainrom.bytes());

	for (offs_t i = 0; i < rom.size(); i++)
		m_mainrom[i] = bitswap<8>(rom[bitswap<18>(i, 17, 16, 15, 14, 3, 2, 1, 0, 9, 8, 7, 6, 5, 4, 13, 12, 11, 10)], 3, 2, 1, 0, 7, 6, 5, 4) ^ program_xor(i);
}

void zhonggmj_state::descramble_gfx()
{
	// same pixel arrangement as luckyvl
	std::vector<uint16_t> const gfx(m_gfx.target(), m_gfx.target() + m_gfx.length());

	for (offs_t i = 0; i < gfx.size(); i++)
		m_gfx[i] = bitswap<15>(gfx[bitswap<22>(i, 21, 20, 19, 18, 17, 16, 5, 4, 13, 12, 1, 0, 9, 8, 7, 6, 15, 14, 3, 2, 11, 10)], 11, 10, 9, 8, 14, 13, 12, 3, 2, 1, 0, 7, 6, 5, 4);
}

void zhonggmj_state::init_zhonggmj()
{
	decrypt_program();
	descramble_gfx();
}

void zhonggmj_state::init_zhonggmj25cn()
{
	decrypt_program();

	// the gfx ROM data isn't scrambled for this set
}

void zhonggmj_state::init_zhsihai()
{
	decrypt_program();

	// on top of the zhonggmj encryption
	for (offs_t i = 0; i < m_mainrom.bytes(); i++)
		m_mainrom[i] ^= bitswap<8>(i, 13, 12, 11, 10, 7, 6, 5, 4);

	descramble_gfx();
}

void zhonggmj_state::init_mgjinpai()
{
	// only the address based XOR, neither address nor data lines are swapped. The gfx ROM data isn't scrambled either
	for (offs_t i = 0; i < m_mainrom.bytes(); i++)
		m_mainrom[i] ^= program_xor(i);
}

void szjl_state::init_szjl()
{
	std::vector<uint8_t> const rom(m_mainrom.target(), m_mainrom.target() + m_mainrom.bytes());

	for (offs_t i = 0; i < rom.size(); i++)
		m_mainrom[i] = bitswap<8>(rom[bitswap<17>(i, 16, 15, 14, 0, 2, 3, 11, 10, 9, 8, 7, 1, 13, 12, 6, 5, 4)], 4, 3, 0, 2, 6, 1, 5, 7) ^ program_xor(i);

	// same pixel arrangement as luckyvl
	std::vector<uint16_t> const gfx(m_gfx.target(), m_gfx.target() + m_gfx.length());

	for (offs_t i = 0; i < gfx.size(); i++)
		m_gfx[i] = bitswap<15>(gfx[bitswap<19>(i, 18, 17, 16, 7, 6, 15, 12, 9, 2, 11, 10, 1, 14, 3, 8, 5, 4, 13, 0)], 5, 4, 12, 11, 7, 8, 14, 3, 2, 1, 10, 6, 13, 9, 0);
}

} // anonymous namespace


GAME( 2003,  luckyvl,      0,        luckyvl,  luckyvl,  luckyvl_state,  init_luckyvl,      ROT0, "Shyh-Yuan Electronics",     "Lucky V Line (V202)",                            MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
GAME( 1999?, zhonggmj,     0,        zhonggmj, zhonggmj, zhonggmj_state, init_zhonggmj,     ROT0, "I.A.M.",                    "Zhongguo Majiang (CMJ-32CN)",                    MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
GAME( 1999?, zhonggmj25cn, zhonggmj, zhonggmj, zhonggmj, zhonggmj_state, init_zhonggmj25cn, ROT0, "I.A.M.",                    "Zhongguo Majiang (CMJ-25CN)",                    MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
GAME( 199?,  zhsihai,      0,        mahjong,  zhsihai,  zhonggmj_state, init_zhsihai,      ROT0, "I.A.M. / Gauss Enterprise", "Zongheng Sihai (GSE-596, V2.02)",                MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
GAME( 199?,  mgjinpai,     0,        mgjinpai, mgjinpai, zhonggmj_state, init_mgjinpai,     ROT0, "I.T.F.",                    "Manguan Jinpai (MG-26-TW)",                      MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
GAME( 2000?, szjl,         0,        szjl,     szjl,     szjl_state,     init_szjl,         ROT0, "I.A.M.",                    "Shenzhou Jielong (GLPK-15CN)",                   MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
