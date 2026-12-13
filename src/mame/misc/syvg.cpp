// license:BSD-3-Clause
// copyright-holders:

/*
SYVG (Shyh-Yuan VideoGames / Shyh-Yuan Electronics - spelt Shih Yuan on some stickers)

Z80 or Z180 based MCU (164 pin, correct arch / model currently unknown);
CPLD (84 pin, model currently unknown);
UT6264CPCL-70LL SRAM;
UT61256JC-12 SRAM;
2x SB61H1024AS-12 SRAM;
U6295
21.0000 MHz XTAL

PCB has no evident marking. One sticker: 15.75KHz (CGA)

Notes (derived from the program code and from PCB photos, nothing verified on hardware):
- the program never uses Z180-specific opcodes nor accesses the Z180 internal I/O, MMU or IL register,
  so a plain Z80 core is enough for now;
- memory-mapped registers at 0xfff0-0xffff (RAM is cleared only up to 0xffef):
  0xfff0-0xfff9 blitter, started by writing 0xfff9:
                0xfff0      width - 1, in gfx ROM words (3 pixels each)
                0xfff1      height - 1
                0xfff2-0xfff4 source address in gfx ROM words
                0xfff5      bits 0-2 palette slot, bit 4 fill (only used for the screen clear with 0xaa / 0xef,
                            i.e. 513 x 240 pixels)
                0xfff6      X low
                0xfff7      bits 0-2 X high, bits 3-7 unknown
                0xfff8      Y
  0xfffa        w: bit 0 framebuffer page select, bit 1 / bit 2 IRQ enable for vector 0x42 / 0x46
                   (cleared at ISR entry and set again on exit, which acknowledges the request)
                r: bit 4 currently displayed page (code waits for it to match bit 0 after a flip)
  0xfffb        bits 0-3 select what appears at 0x8000-0xdfff (0-2 ROM, 0xe RAM), bits 4-7 unknown
                (0xc0 written at boot, preserved by the far call / ISR code)
  0xfffc        0xff written once at boot (0x047d), never read
  0xfffd        r: bit 0 polled before page flip (display active?), bit 1 blitter busy
- far call helper at 0x0206: bank = L & 0x0f, function index = ~H, jump table at 0x8000 of the bank.
  Only banks 1 and 2 are used, and ROM 0x10000 / 0x18000 begin with such tables;
- vector 0x46 ISR counts to 60 for the seconds counters, uploads the palette and reads the inputs,
  so it's most probably vblank;
- 0xe000-0xffef is checked against signatures and checksums at boot and cleared if they don't match,
  so it's probably battery backed;
- gfx ROMs: 16-bit words, each holding 3 pixels of 5 bits (bit 0 unused), address and data lines
  scrambled. Sprites are stored linearly, w * h words each;
- palette: 8 slots x 32 colours xBGR555 in bank 0xe RAM at 0x8000-0x81ff, copied by the vblank ISR
  from the work copy at 0xe04a. Scene palette tables at 0x34d4 (slot, ROM pointer), palette data at
  0x4100-0x44ff;
- framebuffer: 2 x 128K x 8 SRAM = 2 pages of 512x256 at 8 bpp (palette slot << 5 | pen),
  pen 0 transparent;
- outputs (from the program code and from their behaviour in game):
  0x4280  bits 0-2 key in / coin A / coin B counters, bit 3 set on coin errors and hopper / ticket timeouts
          and cleared when the error is reset, bit 4 set on wins of 100 or more, bit 5 hopper motor,
          bit 6 ticket dispenser motor
  0x4300  button lamps following the IN2 bit order (start, bet, take, -, ticket payout, hopper payout)
          and bits 3 / 6 / 7 key out / ticket / hopper counters
  0x4380  button lamps following the IN0 bit order (stop 1-5, small, double up, big)
  0x4400  bit 0 set once right after the OKI init.

TODO:
- 0xfff7 bits 3-7, fill width / value, blitter busy / timing;
- what triggers vector 0x42 and at which rate (see timer42_cb);
- 0x4280 bits 3 / 4 (error / big win lamp, bell or light tower?) and 0x4400 bit 0.
*/


#include "emu.h"

#include "cpu/z80/z80.h"
#include "machine/nvram.h"
#include "machine/ticket.h"
#include "machine/timer.h"
#include "sound/okim6295.h"

#include "emupal.h"
#include "multibyte.h"
#include "screen.h"
#include "speaker.h"

#include <memory>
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
public:
	syvg_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_screen(*this, "screen"),
		m_palette(*this, "palette"),
		m_hopper(*this, "hopper"),
		m_ticket(*this, "ticket"),
		m_bankview(*this, "bankview"),
		m_rombank(*this, "rombank"),
		m_gfx(*this, "gfx"),
		m_fb(*this, "fb", 2 * FB_WIDTH * FB_HEIGHT, ENDIANNESS_LITTLE),
		m_lamps(*this, "lamp%u", 0U)
	{ }

	void syvg(machine_config &config) ATTR_COLD;

	void init_luckyvl() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;
	required_device<screen_device> m_screen;
	required_device<palette_device> m_palette;
	required_device<hopper_device> m_hopper;
	required_device<ticket_dispenser_device> m_ticket;

	memory_view m_bankview;
	required_memory_bank m_rombank;
	required_region_ptr<uint16_t> m_gfx;
	memory_share_creator<uint8_t> m_fb;

	output_finder<13> m_lamps;

	static constexpr int FB_WIDTH = 512;
	static constexpr int FB_HEIGHT = 256;

	std::unique_ptr<uint8_t[]> m_pixels; // gfx ROMs decoded to 3 pixels per word

	uint8_t m_blitter_regs[0x0a] = {};
	uint8_t m_ctrl = 0;
	uint8_t m_displayed_page = 0;
	uint8_t m_bank = 0;
	uint8_t m_irq_pending = 0;

	void do_blit();

	uint32_t screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	void vblank_w(int state);
	TIMER_DEVICE_CALLBACK_MEMBER(timer42_cb);
	void update_irq();
	IRQ_CALLBACK_MEMBER(irq_ack);

	void blitter_w(offs_t offset, uint8_t data);
	uint8_t ctrl_r();
	void ctrl_w(uint8_t data);
	uint8_t bank_r();
	void bank_w(uint8_t data);
	void fffc_w(uint8_t data);
	uint8_t status_r();
	void outputs_w(uint8_t data);
	void lamps_counters_w(uint8_t data);
	void lamps_w(uint8_t data);
	void misc_w(uint8_t data);

	void program_map(address_map &map) ATTR_COLD;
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
	int const y0 = r[8]; // TODO: 0xfff9 is always 0, could be Y high or something else
	uint8_t const color = (flags & 0x07) << 5;

	// TODO: 0xfff7 bits 3-7. 0x0c37 puts an argument here, some coins on the title screen use 0xf8 / 0xf9 and
	// in the PCB photo a few coins look darker than the others, so it could be some shading attribute
	if (r[7] & 0xf8)
		LOGBLITTER("blitter: 0xfff7 upper bits %02x\n", r[7] & 0xf8);

	// draws into the page not selected by 0xfffa bit 0
	uint8_t *const page = &m_fb[(BIT(m_ctrl, 0) ^ 1) * FB_WIDTH * FB_HEIGHT];

	if (flags & ~0x17)
		LOG("blitter: unknown flags %02x\n", flags);

	if (BIT(flags, 4))
	{
		// the source registers still hold the previous blit's values here (e.g. the last title screen coin
		// frame), so they're not used. TODO: fill value, width units only guessed from the screen clear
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

	for (int y = 0; y < height; y++)
	{
		int const dy = y0 + y;

		for (int x = 0; x < width; x++, src++)
		{
			if (dy < 0 || dy >= FB_HEIGHT)
				continue;

			uint8_t const *const pix = &m_pixels[(src % m_gfx.length()) * 3];

			for (int p = 0; p < 3; p++)
			{
				int const dx = x0 + x * 3 + p;

				// pen 0 transparent: with it opaque the title screen coins get black boxes, unlike the PCB photo
				if (dx >= 0 && dx < FB_WIDTH && pix[p])
					page[dy * FB_WIDTH + dx] = color | pix[p];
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
	if ((m_ctrl ^ data) & ~0x07)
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

	if (sel < 3)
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

// only written once at boot (0xff at 0x047d) and never read
void syvg_state::fffc_w(uint8_t data)
{
	LOG("%s: 0xfffc = %02x\n", machine().describe_context(), data);
}

uint8_t syvg_state::status_r()
{
	// bit 0: polled (waits while set) before flipping page, guessed to be display active
	// bit 1: polled (waits while set) before writing to the blitter, so busy. TODO: blitter timing
	return m_screen->vblank() ? 0x00 : 0x01;
}

void syvg_state::outputs_w(uint8_t data)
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

void syvg_state::lamps_counters_w(uint8_t data)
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

void syvg_state::lamps_w(uint8_t data)
{
	// lamps follow the IN0 bit order: stop 1-5, small, double up, big
	for (int i = 0; i < 8; i++)
		m_lamps[i] = BIT(data, i);
}

void syvg_state::misc_w(uint8_t data)
{
	// TODO: only bit 0 seems used, 1 written right after the OKI init
	LOGOUTPUTS("%s: misc_w %02x\n", machine().describe_context(), data);
}


void syvg_state::program_map(address_map &map)
{
	map(0x0000, 0x7fff).rom();
	map(0x8000, 0xdfff).view(m_bankview);
	m_bankview[0](0x8000, 0xdfff).bankr(m_rombank);
	m_bankview[1](0x8000, 0x81ff).ram().w(m_palette, FUNC(palette_device::write8)).share("palette");
	m_bankview[1](0x8200, 0xdfff).ram(); // only 0x8000-0x8fff is cleared at boot, but the PCB has a 32K SRAM
	map(0xe000, 0xffef).ram().share("nvram");
	map(0xfff0, 0xfff9).w(FUNC(syvg_state::blitter_w));
	map(0xfffa, 0xfffa).rw(FUNC(syvg_state::ctrl_r), FUNC(syvg_state::ctrl_w));
	map(0xfffb, 0xfffb).rw(FUNC(syvg_state::bank_r), FUNC(syvg_state::bank_w));
	map(0xfffc, 0xfffc).w(FUNC(syvg_state::fffc_w));
	map(0xfffd, 0xfffd).r(FUNC(syvg_state::status_r));
}


void syvg_state::io_map(address_map &map)
{
	map.unmap_value_high();

	// all accesses are IN/OUT (C) with full 16-bit addresses, mirroring not known
	map(0x4000, 0x4000).portr("IN0");
	map(0x4080, 0x4080).portr("IN1");
	map(0x4100, 0x4100).portr("IN2");
	map(0x4180, 0x4180).portr("IN3");
	map(0x4200, 0x4200).rw("oki", FUNC(okim6295_device::read), FUNC(okim6295_device::write));
	map(0x4280, 0x4280).w(FUNC(syvg_state::outputs_w));
	map(0x4300, 0x4300).w(FUNC(syvg_state::lamps_counters_w));
	map(0x4380, 0x4380).w(FUNC(syvg_state::lamps_w));
	map(0x4400, 0x4400).w(FUNC(syvg_state::misc_w));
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


// 0xfffa bit 1 enables the IRQ with vector 0x42, bit 2 the one with vector 0x46
void syvg_state::update_irq()
{
	m_maincpu->set_input_line(0, (m_irq_pending & m_ctrl & 0x06) ? ASSERT_LINE : CLEAR_LINE);
}

IRQ_CALLBACK_MEMBER(syvg_state::irq_ack)
{
	// the requests are acknowledged by clearing their enable bit (see ctrl_w), not by the acknowledge cycle
	return BIT(m_irq_pending & m_ctrl, 2) ? 0x46 : 0x42; // TODO: priority unknown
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
		// The flip routine at 0x0bb5 waits for vblank, writes bit 0 and then waits for bit 4 to follow, so the
		// page selection is taken at the end of vblank (latching it at vblank start would make every redraw
		// last at least two frames). TODO: verify
		m_displayed_page = BIT(m_ctrl, 0);
	}
}

// TODO: source and rate unknown. Its ISR (0x027b) decrements the software timers at 0xe299-0xe2a4 and
// handles OKI / hopper / coins. The title screen redraws every 5 ticks (0xa3c4) and messages blink every
// 180 ticks (0xe016 = 0xb4): 300 Hz allows a 60 fps title and gives 0.6 s blinking, 60 Hz is far too slow.
TIMER_DEVICE_CALLBACK_MEMBER(syvg_state::timer42_cb)
{
	m_irq_pending |= 0x02;

	update_irq();
}


void syvg_state::machine_start()
{
	m_rombank->configure_entries(0, 3, memregion("maincpu")->base() + 0x8000, 0x8000);

	save_item(NAME(m_blitter_regs));
	save_item(NAME(m_ctrl));
	save_item(NAME(m_displayed_page));
	save_item(NAME(m_bank));
	save_item(NAME(m_irq_pending));
}

void syvg_state::machine_reset()
{
	m_ctrl = 0;
	m_displayed_page = 0;
	m_irq_pending = 0;
	bank_w(0);
}


void syvg_state::syvg(machine_config &config)
{
	Z80(config, m_maincpu, 21_MHz_XTAL / 4); // divider not verified
	m_maincpu->set_addrmap(AS_PROGRAM, &syvg_state::program_map);
	m_maincpu->set_addrmap(AS_IO, &syvg_state::io_map);
	m_maincpu->set_irq_acknowledge_callback(FUNC(syvg_state::irq_ack));

	TIMER(config, "timer42").configure_periodic(FUNC(syvg_state::timer42_cb), attotime::from_hz(300)); // TODO: guessed, see timer42_cb

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	HOPPER(config, m_hopper, attotime::from_msec(100)); // TODO: period not verified
	TICKET_DISPENSER(config, m_ticket, attotime::from_msec(100)); // TODO: period not verified

	SCREEN(config, m_screen);
	// TODO: timings not verified, chosen to give the 15.75 kHz on the sticker and ~60 Hz
	m_screen->set_raw(21_MHz_XTAL / 2, 667, 0, 512, 262, 0, 240);
	m_screen->set_screen_update(FUNC(syvg_state::screen_update));
	m_screen->screen_vblank().set(FUNC(syvg_state::vblank_w));

	PALETTE(config, m_palette).set_format(palette_device::xBGR_555, 0x100);

	// sound hardware
	SPEAKER(config, "mono").front_center();

	OKIM6295(config, "oki", 21_MHz_XTAL / 20, okim6295_device::PIN7_HIGH).add_route(ALL_OUTPUTS, "mono", 1.0); // TODO: divider and pin 7 not verified
}


ROM_START( luckyvl )
	ROM_REGION( 0x20000, "maincpu", 0 )
	ROM_LOAD( "lucky-v-line_202.u19", 0x00000, 0x20000, CRC(fe5aa9a6) SHA1(a64a5c2a74109595c5e37a6f12b7556a3a167d04) ) // encrypted

	ROM_REGION16_LE( 0x100000, "gfx", 0 )
	ROM_LOAD16_BYTE( "lucky-v-line.u5", 0x00000, 0x80000, CRC(06916190) SHA1(af172259058eb39df8e559e848236e312fe70af2) ) // FIXED BITS (xxxxxxx0)
	ROM_LOAD16_BYTE( "lucky-v-line.u6", 0x00001, 0x80000, CRC(48cf0795) SHA1(baabf1cb0b658bddf8f5dfbf7752dc7f41dcbc93) )

	ROM_REGION( 0x40000, "oki", 0 )
	ROM_LOAD( "lucky-v-line_sound.u17", 0x00000, 0x40000, CRC(dd548bf9) SHA1(7aa0a772b98dbfee27a4f437f5723075b44d3cb7) )
ROM_END


void syvg_state::init_luckyvl()
{
	// The CPLD XORs each data line with a function of the ROM address lines A0-A14 (A15/A16 don't
	// matter). No bitswap, no opcode/data split.
	uint8_t *rom = memregion("maincpu")->base();

	for (int i = 0; i < 0x20000; i++)
	{
		uint8_t x = 0xff;

		if (((i & 0x2800) == 0x0000) && ((i & 0x4080) != 0x4080))
			x ^= 0x01;

		if ((i & 0x4901) == 0x0900)
			x ^= 0x02;

		if (i & 0x1000)
		{
			if ((i & 0x044) == 0x044)
				x ^= 0x04;
		}
		else
		{
			if (((i & 0x244) == 0x244) != (((i & 0x2000) == 0x0000) && ((i & 0xc00) != 0x000)))
				x ^= 0x04;
		}

		if (((i & 0x1000) == 0x0000) || ((i & 0x0a0) == 0x000) || ((i & 0x240) == 0x240))
			x ^= 0x08;

		if ((i & 0x440e) == 0x4004)
			x ^= 0x10;

		if ((((i & 0x600) == 0x200) || ((i & 0x600) == 0x400)) && (((i & 0x048) == 0x040) || ((i & 0x048) == 0x008)))
			x ^= 0x20;

		if ((((i & 0x280) == 0x080) || ((i & 0x280) == 0x200)) && ((i & 0x006) != 0x006))
			x ^= 0x40;

		if ((i & 0x3000) == 0x0000) // A12 and A13 low
		{
			if (((i & 0xe14) == 0x214) || (((i & 0xe04) == 0xa04) && ((i & 0xb84) != 0xb84)) || ((i & 0x780) == 0x780) || ((i & 0xf84) == 0xb80))
				x ^= 0x80;
		}
		else
		{
			if (((i & 0xe14) == 0x214) || ((i & 0xe04) == 0xa04))
				x ^= 0x80;
		}

		rom[i] ^= x;
	}

	// gfx ROMs: address lines A0-A6 are on A5, A2, A3, A0, A6, A1, A4
	std::vector<uint16_t> buffer(m_gfx.target(), m_gfx.target() + m_gfx.length());

	for (uint32_t i = 0; i < m_gfx.length(); i++)
		m_gfx[i] = buffer[(i & ~0x7f) | bitswap<7>(i, 4, 0, 6, 2, 1, 5, 3)];

	// data lines: 3 pixels of 5 bits per word, left to right
	m_pixels = std::make_unique<uint8_t[]>(m_gfx.length() * 3);

	for (uint32_t i = 0; i < m_gfx.length(); i++)
	{
		uint16_t const word = m_gfx[i];

		m_pixels[i * 3 + 0] = bitswap<5>(word, 9, 15, 13, 3, 1);
		m_pixels[i * 3 + 1] = bitswap<5>(word, 14, 2, 5, 7, 11);
		m_pixels[i * 3 + 2] = bitswap<5>(word, 8, 4, 12, 6, 10);
	}
}

} // anonymous namespace


GAME( 2003, luckyvl, 0, syvg, luckyvl, syvg_state, init_luckyvl, ROT0, "Shyh-Yuan Electronics", "Lucky V Line (V202)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_TIMING | MACHINE_SUPPORTS_SAVE )
