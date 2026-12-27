// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen

/*
Subsino H8-based SG001 video hardware


Kiddie rides (Modern Cart, Cool-Bi Cool-Bi):

CS186P190 main PCB with CS186P409 riser PCB

Main components of the main PCB (Modern Cart, main PCB dated 0608, riser PCB dated 0648):
SUBSINO SS9689 6433044A22F CPU
32.000 MHz XTAL
MX27C2000PC-70 program ROM (bad, reads all 0xff)
4x W24257AK-15 SRAM
2x Subsino SG001 S0550 JPAX3 customs (video, one for each group of GFX ROMs)
4x 27C801 or equivalent GFX ROMs (U22-U25)
4x 27C401 or equivalent GFX ROMs (U26-U29)
Subsino SS9802-6 0616 custom (I/O)
Subsino SS9804 0420 custom (sound)
MX29F1610MC-12 sound ROM (bad, won't read)
MX29F1610MC-10 sound ROM (bad, won't read)
S-1 (some kind of audio DAC, according to other driver)

bank of 8 switches (DS1)
push-button (SW1)
battery holder

The riser board has a Subsino SG003 custom (RAMDAC, according to other driver)
and a good number of capacitors and resistors.

The SG001 at 0x400000 uses U22-U25, the one at 0xa00000 uses U26-U29 and is drawn on top.

Cool-Bi Cool-Bi: the push-button enters the service menu (BOOK, then GAME SETUP). The steering wheel moves the
cursor, Start selects.


Slots (Formosa):

Formosa uses one SG001, three banked graphics flash ROMs, an SS9804 sound
device, a 93C66 EEPROM and a serial RTC (provisionally DS1302).
The metal oscillator is marked TXC 50.350MHz / 4AE 0448X; clock routing is unverified.

Formosa clock/password setup:
The program compares the RTC against a timestamp in the 93C66 and stops at a
black screen if the difference is negative or exceeds 200 hours. Years outside
2005-2020 are clamped to 2005 by the program, not by the emulated RTC.
To reactivate, press and release 1 Line + Forza together, then enter the
six-digit S/N: 1 Line moves the cursor, 3 Lines changes a digit, Start confirms.
After "OK!!", release Start and press it again to return to the game.
The supplied reconstructed SRAM uses password 000000; its initial S/N screen
already contains these digits. The game itself then writes a new 93C66 timestamp.
The original password is unknown and the physical battery-backed SRAM is undumped.
Normal RAM initialisation leaves the password at 0x200431-0x200436 unchanged.

Operator settings: in Test, press/release Forza, then 3 Lines + 5 Lines together,
then 7 Lines, promptly. 1 Line selects, 9 Lines changes, Start exits. These settings
live in SRAM, not the 93C66. Reconstructed defaults enable DEMO MUSIC, DEMO SHOW,
RECORD and TITEL, with GAME NAME set to FORMOSA; credit/payout options are unchanged.


TODO:
- SG001: decode the remaining registers (see below), line scroll, sprite enable and blitter timing (it's currently
  instantaneous). It is an evolution of SS9601 (see subsino2.cpp), consider a common device.
- Dump the original DS2430As, the current ones are handcrafted.
- Measure CPU, sound and video clocks.
- Modern Cart: inputs and outputs, needs the program ROM.
- Cool-Bi Cool-Bi: the second page of the service menu is skipped if Start / Select is held for more than two frames.
- Formosa: measure ROM banking handshake timing, confirm the RTC part, dump the original battery-backed SRAM.
*/


#include "emu.h"

#include "ss9904.h"
#include "subsino_io.h"

#include "cpu/h8/h83048.h"
#include "machine/ds1302.h"
#include "machine/ds2430a.h"
#include "machine/eepromser.h"
#include "machine/nvram.h"
#include "machine/ticket.h"
#include "video/ramdac.h"

#include "dirom.h"
#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "multibyte.h"

#include <algorithm>
#include <iterator>

#define LOG_BLIT  (1U << 1)

#define VERBOSE (0)

#include "logmacro.h"


/***************************************************************************
                                SG001 video

Registers, from the behaviour of Formosa and Cool-Bi Cool-Bi. (*) = same as SS9601 in subsino2.cpp.

00-1c  CRTC (*). Windows are two 12-bit values: high nibbles (start in bits 4-7, end in bits 0-3), then the
       start and end low bytes:
       00-02 = horizontal display, 03-05 = horizontal sync, 08-0a = vertical display, 0b-0d = vertical sync
       (the order of the two sync values gives the polarity: Formosa has them swapped compared to the 15 kHz games)
       06-07 = horizontal total, as 0x400 - total (low byte, high byte), 0e-0f = vertical total, same format
       10-1b = other windows, unknown. 1c = unknown, not present on SS9601
1f     layer disable (*). Bit 0 = layer 0, bit 1 = layer 1, others unknown (not sprites)
20-22  layer 0 scroll (*): X low, Y low, Y high (bits 4-7) / X high (bits 0-3)
23-25  layer 1 scroll (*)
26-27  unknown (*)
2d     scroll control (*), active low. Bit 0 = layer 1 coordinate table?, bit 1 = layer 0 coordinate table.
       Line scroll on SS9601 (not implemented here): bit 2 = layer 1, bit 3 = layer 0, bit 4 = layer 1 every 8 lines,
       bit 6 = layer 0 every 32 lines. Bits 5 and 7 unknown
2e     always 0, tile size?
30-31  unknown (*), always 0
32-34  interrupt line (*)? Always 0xfb, 0xff, 0x22, a window like the CRTC ones, but with the high nibbles last.
       0x2fb is the start of the vertical sync on SS9601. Some games that don't use the interrupt write 0x20 to 34
35     interrupt acknowledge (*)? 0x02 at start up, then 0 at every interrupt on the SS9601 games that use it
36-37  unknown (*)
3b,3f  unknown
42-4d  position of the four sprites, same format as layer scroll
4f     bit 7 = sprite disable? Others unknown
50-57  tile banks
58-5f  unknown
80-85  unknown
94-96  external RAMDAC (index, data, mask)
9a-9b  unknown, always 0x0a and 0x18 like $c0 and $e0 on SS9601
9e     status, bits 5-7 used for handshake
c0-da  blitter parameters. e0-fa = alternate set
dc     bit 0 = blitter parameters set to use
dd     blitter trigger

VRAM (*), in 32-bit words:

0000-1fff  layer 1 map (128x64)
2000-2fff  layer 1 coordinate table
3000-37ff  layer 1 line scroll
3800-3fff  sprite map (64x32)
4000-5fff  layer 0 map (128x64)
6000-6fff  layer 0 coordinate table
7000-77ff  layer 0 line scroll

***************************************************************************/

namespace {

class subsino_sg001_device : public device_t, public device_rom_interface<24>
{
public:
	static constexpr feature_type imperfect_features() { return feature::GRAPHICS; }

	subsino_sg001_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	// TODO: convert to address_map once we have a better grasp of this
	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);
	void draw(bitmap_ind16 &bitmap, const rectangle &cliprect);
	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	u8 m_regs[0x100];
	memory_share_creator<u32> m_vram;

	u8 tile_r(u16 code, u32 offset);
	void blitter_exec();
};

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(SUBSINO_SG001, subsino_sg001_device, subsino_sg001_device, "subsino_sg001", "Subsino SG001 custom video chip")

namespace {

subsino_sg001_device::subsino_sg001_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, SUBSINO_SG001, tag, owner, clock)
	, device_rom_interface(mconfig, *this)
	, m_vram(*this, "vram", 0x40000, ENDIANNESS_BIG)
{
}

void subsino_sg001_device::device_start()
{
	save_item(NAME(m_regs));
}

void subsino_sg001_device::device_reset()
{
	std::fill(std::begin(m_regs), std::end(m_regs), 0);
}

u8 subsino_sg001_device::tile_r(u16 code, u32 offset)
{
	// Eight banks of 0x2000 tiles, in 128 KiB units. Formosa also sets bits 5 and 6, which are ignored by its ROM banking.
	// Bit 7 seems to select no ROM: the games only set it in the last bank, making code 0xe37e a blank tile.
	const u8 bank = m_regs[0x50 | (code >> 13)];

	return BIT(bank, 7) ? 0 : read_byte((u32(bank) << 17) | ((code & 0x1fff) << 6) | offset);
}

u8 subsino_sg001_device::read(offs_t offset)
{
	// bit 7: blitter busy (TODO: never set, as the blitter is instantaneous)
	if (offset == 0xd0 || offset == 0xf0)
		return 0;

	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_BLIT, "%s video register read at %02x\n", machine().describe_context(), offset);

	return m_regs[offset];
}

void subsino_sg001_device::write(offs_t offset, u8 data)
{
	const u8 prev = m_regs[offset];

	m_regs[offset] = data;

	// -x-- ---- 0 -> 1 blitter trigger
	// ---- ---x fill (1) / copy tilemap from ROM (0)
	if (offset == 0xdd && !BIT(prev, 6) && BIT(data, 6))
	{
		LOGMASKED(LOG_BLIT, "%s blitter exec: %02x\n", this->tag(), data);
		blitter_exec();
	}
}

// The games write $dc, then $c0-$c8 (destination), $d0-$d4 (fill) or $d5-$da (copy) and finally trigger at $dd.
// The low nibble of $c8 and $da is the width of the map (1 << n). The high nibble of $c8 seems to select which part of
// the 32-bit VRAM words is written: f = all, others are treated as the upper half.
// TODO: 2 (line scroll), 5 (coordinate tables) and 6 (tilemaps) must select different parts. High nibble of $da.
void subsino_sg001_device::blitter_exec()
{
	const u8 *const r = &m_regs[BIT(m_regs[0xdc], 0) ? 0xe0 : 0xc0];
	const u32 dest = get_u16le(&r[6]);
	const u32 source = get_u24le(&r[0x17]);
	const u32 fill = get_u32le(&r[0x10]);

	LOGMASKED(LOG_BLIT, "%s blit %02x dst %04x (%u,%u) %ux%u stride %02x src %06x (%u,%u) stride %02x mode %02x fill %08x\n", machine().describe_context(), m_regs[0xdd], dest, r[0], r[1], r[4] + 1, r[5] + 1, r[8], source, r[0x15], r[0x16], r[0x1a], r[0x14], fill);

	for (u32 y = 0; y <= r[5]; y++)
	{
		for (u32 x = 0; x <= r[4]; x++)
		{
			// destination wraps on both axes
			const u32 column = (r[0] + x * r[2]) & util::make_bitmask<u32>(r[8] & 15);
			const u32 row = (r[1] + y * r[3]) & 0x3f;
			const u32 dst = (row << (r[8] & 15)) + column;
			u32 value = fill;

			if (BIT(m_regs[0xdd], 0) && (r[0x14] == 0xc2 || r[0x14] == 0xd2))
			{
				const u16 coordinate = get_u16le(&r[0x12]) + x * (u16(r[0x11]) << 8) + y * r[0x10];
				value = u32(coordinate) << 16;
			}
			if (!BIT(m_regs[0xdd], 0))
			{
				const u32 src = (source * 2 + (((u32(r[0x16]) + y) << (r[0x1a] & 15)) + r[0x15] + x) * 2) ^ 2;
				value = u32(read_word(src)) << 16;
			}
			if ((r[8] >> 4) == 0xf)
			{
				// 32-bit entries, X and width are in 16-bit units
				const u32 cell = (dest + (dst >> 1)) & 0xffff;

				if (BIT(column, 0))
					m_vram[cell] = (m_vram[cell] & 0xffff0000) | (value >> 16);
				else
					m_vram[cell] = (m_vram[cell] & 0x0000ffff) | (value & 0xffff0000);
			}
			else
			{
				m_vram[(dest + dst) & 0xffff] = value;
			}
		}
	}
}

void subsino_sg001_device::draw(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	for (int layer = 1; layer >= 0; layer--)
	{
		if (BIT(m_regs[0x1f], layer))
			continue;

		const u32 base = layer ? 0 : 0x4000;
		const u32 scroll_reg = 0x20 + layer * 3;
		const u32 scroll_x = m_regs[scroll_reg] | (u32(m_regs[scroll_reg + 2] & 15) << 8);
		const u32 scroll_y = (m_regs[scroll_reg + 1] | (u32(m_regs[scroll_reg + 2] >> 4) << 8)) + 1;

		for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
		{
			u16 *const dst = &bitmap.pix(y);
			const u32 wy = (y + scroll_y) & 511;

			for (int x = cliprect.left(); x <= cliprect.right(); x++)
			{
				const u32 wx = (x + scroll_x) & 1023;
				u32 sx = wx;
				u32 sy = wy;

				// Table with the map coordinates of each 8x16 window, same as reel RAM on SS9601: xxxxxxx yyyyyyyyy
				// Bit 1 = layer 0, as on SS9601. Bit 0 = layer 1 is assumed.
				if (!BIT(m_regs[0x2d], layer ^ 1))
				{
					const u32 coordinate = m_vram[base + 0x2000 + (wy / 16) * 128 + wx / 8] >> 16;
					sx = ((coordinate >> 9) * 8 + (wx & 7)) & 1023;
					sy = ((coordinate & 511) + (wy & 15)) & 511;
				}

				const u32 tile = m_vram[base + (sy / 8) * 128 + sx / 8] >> 16;
				const u8 pen = tile_r(tile, (sy & 7) * 8 + (sx & 7));

				if (pen && pen != 0xff) // TODO: verify 0xff, only seen in the fish at the top of Formosa's screen
					dst[x] = pen;
			}
		}
	}

	// Four sprites, each one a 128 pixel wide column of the sprite map. 4bpp 8x16 tiles:
	// tttttttt tttttttt -------- ----cccc
	// The X origin (23) comes from the clipping code in Cool-Bi Cool-Bi and matches pictures of the game.
	// TODO: only the last two sprites are known to be used. The disable bit is a guess: Formosa never sets up the
	// sprites and is the only one to set it.
	if (BIT(m_regs[0x4f], 7))
		return;

	for (int sprite = 0; sprite < 4; sprite++)
	{
		const u8 *const pos = &m_regs[0x42 + sprite * 3];
		const u32 start_x = pos[0] | (u32(pos[2] & 15) << 8);
		const u32 scroll_y = (pos[1] | (u32(pos[2] >> 4) << 8)) - 1;

		for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
		{
			u16 *const dst = &bitmap.pix(y);
			const u32 sy = (y + scroll_y) & 511;

			for (int x = cliprect.left(); x <= cliprect.right(); x++)
			{
				const u32 sx = (x + 23 - start_x) & 0xfff;

				if (sx >= 128)
					continue;

				const u32 entry = m_vram[0x3800 + (sy / 16) * 64 + sprite * 16 + sx / 8];
				const u8 pen = BIT(tile_r(entry >> 16, (sy & 15) * 4 + (sx & 7) / 2), BIT(sx, 0) ? 4 : 0, 4);

				if (pen)
					dst[x] = (BIT(entry, 0, 4) << 4) | pen;
			}
		}
	}
}

u32 subsino_sg001_device::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	draw(bitmap, cliprect);

	return 0;
}


/***************************************************************************
                                Driver classes
***************************************************************************/

class subsino_kr_h8_state : public driver_device
{
protected:
	subsino_kr_h8_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_sg001(*this, "sg001_0"),
		m_eeprom(*this, "eeprom"),
		m_sound(*this, "ss9804")
	{ }

	required_device<h83044_device> m_maincpu;
	required_device<subsino_sg001_device> m_sg001;
	required_device<ds2430a_device> m_eeprom;
	required_device<ss9804_device> m_sound;

	void base(machine_config &config) ATTR_COLD;

	void base_map(address_map &map) ATTR_COLD;

	void out_d_w(u8 data);

private:
	void ramdac_map(address_map &map) ATTR_COLD;
};

class kr_state : public subsino_kr_h8_state
{
public:
	kr_state(const machine_config &mconfig, device_type type, const char *tag) :
		subsino_kr_h8_state(mconfig, type, tag),
		m_sg001_1(*this, "sg001_1"),
		m_gfxdecode(*this, "gfxdecode")
	{ }

	void modcart(machine_config &config) ATTR_COLD;

private:
	required_device<subsino_sg001_device> m_sg001_1;
	required_device<gfxdecode_device> m_gfxdecode;

	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	void out_a_w(u8 data);
	void out_b_w(u8 data);
	void out_c_w(u8 data);

	void program_map(address_map &map) ATTR_COLD;
};

class coolbi_state : public kr_state
{
public:
	coolbi_state(const machine_config &mconfig, device_type type, const char *tag) :
		kr_state(mconfig, type, tag),
		m_wheel(*this, "WHEEL"),
		m_start_lamp(*this, "start_lamp"),
		m_ride_motor(*this, "ride_motor")
	{ }

	void coolbi(machine_config &config) ATTR_COLD;

	ioport_value wheel_r();

private:
	required_ioport m_wheel;
	output_finder<> m_start_lamp;
	output_finder<> m_ride_motor;

	void coolbi_out_a_w(u8 data);
};

class slot_state : public subsino_kr_h8_state
{
public:
	slot_state(const machine_config &mconfig, device_type type, const char *tag) :
		subsino_kr_h8_state(mconfig, type, tag),
		m_rtc(*this, "rtc"),
		m_settings(*this, "settings"),
		m_hopper(*this, "hopper"),
		m_gfxrom(*this, "gfx"),
		m_gfxbank(*this, "gfxbank%u", 0U),
		m_lamps(*this, "lamp%u", 0U),
		m_coin_enable(*this, "coin_enable"),
		m_bill_enable(*this, "bill_enable")
	{ }

	void formosa(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<ds1302_device> m_rtc;
	required_device<eeprom_serial_93cxx_device> m_settings;
	required_device<hopper_device> m_hopper;

	required_region_ptr<u8> m_gfxrom;
	memory_bank_array_creator<8> m_gfxbank;

	output_finder<9> m_lamps;
	output_finder<> m_coin_enable;
	output_finder<> m_bill_enable;

	u8 m_outputs[2] = { };
	emu_timer *m_control_timer = nullptr;
	bool m_control_busy = false;

	u8 portb_r();
	void portb_w(u8 data);
	void control_w(u8 data);
	u8 gfx_r(offs_t offset);
	void output_a_w(u8 data);
	void output_b_w(u8 data);
	void output_c_w(u8 data);
	TIMER_CALLBACK_MEMBER(control_done);

	void program_map(address_map &map) ATTR_COLD;
	void sg001_map(address_map &map) ATTR_COLD;
};


/***************************************************************************
                                Machine start / reset
***************************************************************************/

void slot_state::machine_start()
{
	for (auto &bank : m_gfxbank)
		bank->configure_entries(0, m_gfxrom.bytes() / 0x40000, &m_gfxrom[0], 0x40000);

	m_control_timer = timer_alloc(FUNC(slot_state::control_done), this);

	save_item(NAME(m_outputs));
	save_item(NAME(m_control_busy));
}

void slot_state::machine_reset()
{
	m_control_busy = false;
	m_control_timer->adjust(attotime::never);

	std::fill(std::begin(m_outputs), std::end(m_outputs), 0);

	for (auto &bank : m_gfxbank)
		bank->set_entry(0);
}


/***************************************************************************
                                Video
***************************************************************************/

uint32_t kr_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	m_sg001->draw(bitmap, cliprect);
	m_sg001_1->draw(bitmap, cliprect);

	return 0;
}


/***************************************************************************
                                Input / Output
***************************************************************************/

void subsino_kr_h8_state::out_d_w(u8 data)
{
	// bit 6 = DS2430A, TODO: bit 3 = unknown output
	m_eeprom->data_w(!BIT(data, 6));
}

void kr_state::out_a_w(u8 data)
{
	logerror("%s output A write: %02x\n", machine().describe_context(), data);
}

void kr_state::out_b_w(u8 data)
{
	logerror("%s output B write: %02x\n", machine().describe_context(), data);
}

void kr_state::out_c_w(u8 data)
{
	logerror("%s output C write: %02x\n", machine().describe_context(), data);
}

void coolbi_state::coolbi_out_a_w(u8 data)
{
	machine().bookkeeping().coin_counter_w(0, BIT(data, 1));

	m_ride_motor = BIT(data, 2); // TODO: verify, on while playing

	m_start_lamp = BIT(data, 3); // blinks while waiting for start
}

ioport_value coolbi_state::wheel_r()
{
	// quadrature encoder
	const u8 position = m_wheel->read() & 3;

	return position ^ (position >> 1);
}

u8 slot_state::portb_r()
{
	return 0xd7 | (m_rtc->io_r() ? 0x20 : 0) | (m_settings->do_read() ? 0x08 : 0);
}

void slot_state::portb_w(u8 data)
{
	m_rtc->ce_w(BIT(data, 4));
	m_rtc->io_w(BIT(data, 5));
	m_rtc->sclk_w(BIT(data, 6));

	m_settings->cs_write(BIT(data, 0));
	m_settings->di_write(BIT(data, 2));
	m_settings->clk_write(BIT(data, 1));
}

void slot_state::output_a_w(u8 data)
{
	m_outputs[0] = data;

	m_lamps[0] = BIT(data, 6); // 1 line
	m_lamps[1] = BIT(data, 7); // 3 lines

	machine().bookkeeping().coin_counter_w(0, BIT(data, 1));
	machine().bookkeeping().coin_counter_w(1, BIT(data, 4));
	machine().bookkeeping().coin_counter_w(2, BIT(data, 2));
	machine().bookkeeping().coin_counter_w(3, BIT(data, 5));

	m_hopper->motor_w(BIT(data, 0) || BIT(m_outputs[1], 3));
}

void slot_state::output_b_w(u8 data)
{
	m_outputs[1] = data;

	for (int i = 0; i < 3; i++)
		m_lamps[i + 2] = BIT(data, i); // 5, 7, 9 lines

	for (int i = 0; i < 4; i++)
		m_lamps[i + 5] = BIT(data, i + 4); // Forza, max. Forza, start, help

	m_hopper->motor_w(BIT(m_outputs[0], 0) || BIT(data, 3));
}

void slot_state::output_c_w(u8 data)
{
	m_coin_enable = BIT(data, 4);
	m_bill_enable = BIT(data, 5);
}

void slot_state::control_w(u8 data)
{
	// External graphics ROM page selection; handshake timing is not measured.
	// Bits 7 and 2 select the ROM, 3, 1 and 0 the page.
	const u8 page = bitswap<5>(data, 7, 2, 3, 1, 0);

	if (page < m_gfxrom.bytes() / 0x40000)
		m_gfxbank[BIT(data, 4, 3)]->set_entry(page);
	else
		logerror("%s invalid graphics ROM bank %02x\n", machine().describe_context(), data);

	m_control_busy = true;
	m_control_timer->adjust(attotime::from_usec(20));
}

u8 slot_state::gfx_r(offs_t offset)
{
	// four 256 KiB pages for each 16-bit half of the graphics bus
	const u8 *const rom = static_cast<const u8 *>(m_gfxbank[BIT(offset, 19, 2) | (BIT(offset, 1) << 2)]->base());

	return rom[((offset & 0x7fffc) >> 1) | BIT(offset, 0)];
}

TIMER_CALLBACK_MEMBER(slot_state::control_done)
{
	m_control_busy = false;
}


/***************************************************************************
                                Address maps
***************************************************************************/

void subsino_kr_h8_state::base_map(address_map &map)
{
	map(0x000000, 0x007fff).rom();
	map(0x080000, 0x0bffff).rom();
	map(0x200000, 0x207fff).ram().share("nvram");
	map(0x400000, 0x4000ff).rw(m_sg001, FUNC(subsino_sg001_device::read), FUNC(subsino_sg001_device::write));
	map(0x400094, 0x400094).w("ramdac", FUNC(ramdac_device::index_w));
	map(0x400095, 0x400095).w("ramdac", FUNC(ramdac_device::pal_w));
	map(0x400096, 0x400096).w("ramdac", FUNC(ramdac_device::mask_w));
	// (res & 0xe0) == 0xc0 before setting palette and between sound commands
	map(0x40009e, 0x40009e).lr8(NAME([this] () -> u8 { return 0xc0 | (m_sound->busy_r() ? 0x20 : 0); }));
	map(0x600000, 0x60001f).rw("io", FUNC(ss9802_device::read), FUNC(ss9802_device::write));
	map(0x800000, 0x800000).rw(m_sound, FUNC(ss9804_device::read), FUNC(ss9804_device::write));
}

void kr_state::program_map(address_map &map)
{
	base_map(map);

	map(0x6000a0, 0x6000a1).nopw(); // 0x88 -> 0x08 -> 0x88 at boot
	map(0xa00000, 0xa000ff).rw(m_sg001_1, FUNC(subsino_sg001_device::read), FUNC(subsino_sg001_device::write));
}

void slot_state::program_map(address_map &map)
{
	base_map(map);

	map(0x6000a0, 0x6000a1).umask16(0xff00).lr8(NAME([this] () -> u8 { return (m_sound->busy_r() ? 0x10 : 0x00) | (m_control_busy ? 0x20 : 0x00); })).nopw();
	map(0xa00000, 0xa00000).w(FUNC(slot_state::control_w));
}

void slot_state::sg001_map(address_map &map)
{
	map(0x000000, 0x1fffff).mirror(0xe00000).r(FUNC(slot_state::gfx_r));
}

void subsino_kr_h8_state::ramdac_map(address_map &map)
{
	map(0x000, 0x3ff).rw("ramdac", FUNC(ramdac_device::ramdac_pal_r), FUNC(ramdac_device::ramdac_rgb666_w));
}


/***************************************************************************
                                Input ports
***************************************************************************/

static INPUT_PORTS_START( modcart )
	PORT_START("IN-A")
	PORT_DIPNAME( 0x01, 0x01, "IN-A0" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, "IN-A1" )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, "IN-A2" )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, "IN-A3" )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, "IN-A4" )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "IN-A5" )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "IN-A6" )
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "IN-A7" )
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("IN-B")
	PORT_DIPNAME( 0x01, 0x01, "IN-B0" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, "IN-B1" )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, "IN-B2" )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, "IN-B3" )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, "IN-B4" )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "IN-B5" )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "IN-B6" )
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "IN-B7" )
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("IN-C")
	PORT_DIPNAME( 0x01, 0x01, "IN-C0" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, "IN-C1" )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, "IN-C2" )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, "IN-C3" )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, "IN-C4" )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "IN-C5" )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "IN-C6" )
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "IN-C7" )
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )

	PORT_START("IN-D")
	PORT_DIPNAME( 0x01, 0x01, "IN-D0" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, "IN-D1" )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, "IN-D2" )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_UNUSED ) // output
	PORT_DIPNAME( 0x10, 0x10, "IN-D4" )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, "IN-D5" )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_UNUSED ) // output
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(ds2430a_device::data_r))

	PORT_START("DSW")
	PORT_DIPNAME( 0x01, 0x01, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:1")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:2")
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:4")
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:5")
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:6")
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:7")
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DS1:8")
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
INPUT_PORTS_END

static INPUT_PORTS_START( coolbi )
	PORT_START("IN-A")
	PORT_SERVICE_NO_TOGGLE( 0x01, IP_ACTIVE_LOW ) // SW1 on the PCB?
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN ) // never read
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) // TODO: verify, only read in one of the driving sections
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) // "
	PORT_BIT( 0x30, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_MEMBER(FUNC(coolbi_state::wheel_r))
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_COIN1 )

	PORT_START("IN-B")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )
	PORT_BIT( 0xfe, IP_ACTIVE_LOW, IPT_UNKNOWN ) // never read

	PORT_START("IN-C")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN ) // never read

	PORT_START("IN-D")
	PORT_BIT( 0x37, IP_ACTIVE_LOW, IPT_UNKNOWN ) // never read
	PORT_BIT( 0x48, IP_ACTIVE_HIGH, IPT_UNUSED ) // outputs
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(ds2430a_device::data_r))

	PORT_START("DSW") // never read
	PORT_DIPUNUSED_DIPLOC( 0x01, 0x01, "DS1:1" )
	PORT_DIPUNUSED_DIPLOC( 0x02, 0x02, "DS1:2" )
	PORT_DIPUNUSED_DIPLOC( 0x04, 0x04, "DS1:3" )
	PORT_DIPUNUSED_DIPLOC( 0x08, 0x08, "DS1:4" )
	PORT_DIPUNUSED_DIPLOC( 0x10, 0x10, "DS1:5" )
	PORT_DIPUNUSED_DIPLOC( 0x20, 0x20, "DS1:6" )
	PORT_DIPUNUSED_DIPLOC( 0x40, 0x40, "DS1:7" )
	PORT_DIPUNUSED_DIPLOC( 0x80, 0x80, "DS1:8" )

	PORT_START("WHEEL")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_NAME("Steering Wheel") PORT_SENSITIVITY(25) PORT_KEYDELTA(4)
INPUT_PORTS_END

static INPUT_PORTS_START( formosa )
	PORT_START("IN-A")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("1 Line") PORT_CODE(KEYCODE_Z)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("3 Lines") PORT_CODE(KEYCODE_X)
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("5 Lines") PORT_CODE(KEYCODE_C)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("7 Lines") PORT_CODE(KEYCODE_V)
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("9 Lines") PORT_CODE(KEYCODE_B)
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_GAMBLE_BET ) PORT_NAME("Forza")
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Max. Forza") PORT_CODE(KEYCODE_N)
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_COIN1 )

	PORT_START("IN-B")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Payout 2") PORT_CODE(KEYCODE_A)
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Help") PORT_CODE(KEYCODE_D)
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BILL1 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_SERVICE1 ) PORT_NAME("Reset Error")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_DOOR ) PORT_TOGGLE
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )

	PORT_START("IN-C")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_SERVICE_NO_TOGGLE( 0x02, IP_ACTIVE_LOW )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0xf0, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN-D")
	PORT_BIT( 0x37, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x48, IP_ACTIVE_HIGH, IPT_UNUSED ) // outputs
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(ds2430a_device::data_r))

	PORT_START("DSW") // switch wiring unverified
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END


/***************************************************************************
                                Graphics layouts
***************************************************************************/

static const gfx_layout sprites_layout =
{
	8, 16,
	RGN_FRAC(1, 1),
	4,
	{ STEP4(0, 1) },
	{ 1*4, 0*4, 3*4, 2*4, 5*4, 4*4, 7*4, 6*4 },
	{ STEP16(0, 8*4) },
	16*8*4
};

// The ROMs also contain the tilemaps for the blitter, after the tiles
static GFXDECODE_START( gfx_modcart )
	GFXDECODE_ENTRY( "sg001_1", 0, sprites_layout, 0, 16 )
	GFXDECODE_ENTRY( "sg001_1", 0, gfx_8x8x8_raw, 0, 1 )
	GFXDECODE_ENTRY( "sg001_0", 0, sprites_layout, 0, 16 )
	GFXDECODE_ENTRY( "sg001_0", 0, gfx_8x8x8_raw, 0, 1 )
GFXDECODE_END


/***************************************************************************
                                Machine configs
***************************************************************************/

void subsino_kr_h8_state::base(machine_config &config)
{
	H83044(config, m_maincpu, 32_MHz_XTAL / 2);

	ss9802_device &io(SS9802(config, "io"));
	io.in_port_callback<1>().set_ioport("DSW"); // never read by Cool-Bi Cool-Bi
	io.in_port_callback<3>().set_ioport("IN-C");
	io.in_port_callback<4>().set_ioport("IN-B");
	io.in_port_callback<5>().set_ioport("IN-A");
	io.in_port_callback<6>().set_ioport("IN-D");
	io.out_port_callback<6>().set(FUNC(subsino_kr_h8_state::out_d_w));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	DS2430A(config, m_eeprom).set_timing_scale(0.32);

	SUBSINO_SG001(config, m_sg001, 0);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_palette("palette");
	screen.screen_vblank().set_inputline(m_maincpu, 0);

	PALETTE(config, "palette").set_entries(256);

	ramdac_device &ramdac(RAMDAC(config, "ramdac", "palette"));
	ramdac.set_addrmap(0, &subsino_kr_h8_state::ramdac_map);

	SPEAKER(config, "mono").front_center();

	SS9804(config, m_sound, 32_MHz_XTAL);
	m_sound->set_divider(2560); // 12.5 kHz, measured on a recording of a Cool-Bi Cool-Bi cabinet
	m_sound->add_route(ALL_OUTPUTS, "mono", 1.0);
}

void kr_state::modcart(machine_config &config)
{
	base(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &kr_state::program_map);

	ss9802_device &io(*subdevice<ss9802_device>("io"));
	io.in_port_callback<0>().set([this] () -> u8 { logerror("%s io port 0 read\n", machine().describe_context()); return 0xff; });
	io.out_port_callback<0>().set([this] (uint8_t data) { logerror("%s io port 0 write: %02x\n", machine().describe_context(), data); });
	io.out_port_callback<2>().set([this] (uint8_t data) { logerror("%s io port 2 write: %02x\n", machine().describe_context(), data); });
	io.out_port_callback<7>().set(FUNC(kr_state::out_c_w));
	io.out_port_callback<8>().set(FUNC(kr_state::out_b_w));
	io.out_port_callback<9>().set(FUNC(kr_state::out_a_w));

	SUBSINO_SG001(config, m_sg001_1, 0);

	screen_device &screen(*subdevice<screen_device>("screen"));
	screen.set_raw(32_MHz_XTAL / 4, 508, 0, 384, 264, 0, 240); // from the CRTC registers
	screen.set_screen_update(FUNC(kr_state::screen_update));

	GFXDECODE(config, m_gfxdecode, "palette", gfx_modcart);
}

void coolbi_state::coolbi(machine_config &config)
{
	modcart(config);

	subdevice<ss9802_device>("io")->out_port_callback<9>().set(FUNC(coolbi_state::coolbi_out_a_w));
}

void slot_state::formosa(machine_config &config)
{
	base(config);

	m_maincpu->set_clock(16'000'000); // TODO: verify
	m_maincpu->set_addrmap(AS_PROGRAM, &slot_state::program_map);
	m_maincpu->read_portb().set(FUNC(slot_state::portb_r));
	m_maincpu->write_portb().set(FUNC(slot_state::portb_w));

	DS1302(config, m_rtc, 32.768_kHz_XTAL);

	EEPROM_93C66_16BIT(config, m_settings); // Atmel 93C66A, marking confirmed on PCB

	HOPPER(config, m_hopper, attotime::from_msec(100)); // TODO: measure payout pulse timing

	ss9802_device &io(*subdevice<ss9802_device>("io"));
	io.in_port_callback<0>().set_constant(0xff);
	io.in_port_callback<2>().set_constant(0xff);
	io.out_port_callback<3>().set(FUNC(slot_state::output_c_w));
	io.out_port_callback<8>().set(FUNC(slot_state::output_b_w));
	io.out_port_callback<9>().set(FUNC(slot_state::output_a_w));

	m_sg001->set_map(&slot_state::sg001_map);

	screen_device &screen(*subdevice<screen_device>("screen"));
	screen.set_raw(50.350_MHz_XTAL / 2, 800, 0, 640, 525, 0, 480); // from the CRTC registers
	screen.set_screen_update(m_sg001, FUNC(subsino_sg001_device::screen_update));

	// PCB oscillator marking confirmed. The resulting sample rate matches a sound in common with Sport Challenge (subsino2.cpp)
	m_sound->set_clock(50.350_MHz_XTAL);
}


/***************************************************************************
                                ROMs loading
***************************************************************************/

ROM_START( modcart )
	ROM_REGION( 0x180000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "ss9689_6433044a22f.u31",   0x000000, 0x008000, CRC(ece09075) SHA1(a8bc3aa44f30a6f919f4151c6093fb52e5da2f40) ) // wasn't dumped for this set, but part number matches
	ROM_LOAD( "modern_cart_std_v112.u35", 0x080000, 0x100000, NO_DUMP )

	ROM_REGION( 0x200000, "sg001_1", 0 )
	ROM_LOAD32_BYTE( "modern_cart_v100.u26", 0x000000, 0x80000, CRC(f2910fbf) SHA1(dd06fc160a09333a15f2d753ac0c4ef267a422ee) )
	ROM_LOAD32_BYTE( "modern_cart_v100.u27", 0x000001, 0x80000, CRC(2aacf7e3) SHA1(6edf3d7e047aa02e6438dd33c5e44b94b29510dd) )
	ROM_LOAD32_BYTE( "modern_cart_v100.u28", 0x000002, 0x80000, CRC(1d24fb35) SHA1(b063e9f2c84d6904bc7633d75e7dfcc881923fac) )
	ROM_LOAD32_BYTE( "modern_cart_v100.u29", 0x000003, 0x80000, CRC(6fa9f574) SHA1(68afac743b72be30b63eda53cf917c8f2568381a) )

	ROM_REGION( 0x400000, "sg001_0", 0 )
	ROM_LOAD32_BYTE( "u22", 0x000000, 0x100000, CRC(af7cd652) SHA1(f0532fdb75296e6c03b52d0e35331a3b930ca490) )
	ROM_LOAD32_BYTE( "u23", 0x000001, 0x100000, CRC(c69f7f90) SHA1(a594bf299fd94cf3be61b9c7af163d9d9eb15da3) )
	ROM_LOAD32_BYTE( "u24", 0x000002, 0x100000, CRC(174934ec) SHA1(ca55199e5071ffc9282cea1c7fb6cb4b244ddaf9) BAD_DUMP ) // FIXED BITS (xxxxxx1x)
	ROM_LOAD32_BYTE( "u25", 0x000003, 0x100000, CRC(64560184) SHA1(85f4a5b328f19d3630159c82f8a8af0826622afc) BAD_DUMP ) // FIXED BITS (xxx1xxxx)

	ROM_REGION( 0x400000, "ss9804", ROMREGION_ERASE00 )
	ROM_LOAD( "u19", 0x000000, 0x200000, NO_DUMP )
	ROM_LOAD( "u18", 0x200000, 0x200000, NO_DUMP )
ROM_END

ROM_START( coolbi )
	ROM_REGION( 0xc0000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "ss9689_6433044a22f.u31",    0x00000, 0x08000, CRC(ece09075) SHA1(a8bc3aa44f30a6f919f4151c6093fb52e5da2f40) ) // wasn't dumped for this set, but part number matches
	ROM_LOAD( "cool_bi std u35 v1.06.u35", 0x80000, 0x40000, CRC(51e66960) SHA1(faa754e1ca7e44b902de4093b47982cb717f89a3) )

	ROM_REGION( 0x200000, "sg001_1", 0 )
	ROM_LOAD32_BYTE( "cool_bi std u26 v100.u26", 0x000000, 0x80000, CRC(f0fead44) SHA1(9a37762f03bea0f87bf82018b01a4cc7d57be644) )
	ROM_LOAD32_BYTE( "cool_bi std u27 v100.u27", 0x000001, 0x80000, CRC(f334a774) SHA1(d4c82d6163fe9c99a7112dc848b8950422ae6bdf) )
	ROM_LOAD32_BYTE( "cool_bi std u28 v100.u28", 0x000002, 0x80000, CRC(0f70527c) SHA1(df980ebe8913c49e2f1b9978f65333217124c1bf) )
	ROM_LOAD32_BYTE( "cool_bi std u29 v100.u29", 0x000003, 0x80000, CRC(9b974d8d) SHA1(3d4e4ce6d99019a5aff7bd34afd9ea7c2e9ba3f8) )

	ROM_REGION( 0x400000, "sg001_0", 0 )
	ROM_LOAD32_BYTE( "cool_bi std u22 v100.u22", 0x000000, 0x100000, CRC(61f20b6e) SHA1(9ae69553c8b450ef72825b8955d6f547cb73d65a) )
	ROM_LOAD32_BYTE( "cool_bi std u23 v100.u23", 0x000001, 0x100000, CRC(b25aee87) SHA1(7e86a4cd7957fc2309854a52352d23e9798f9f58) )
	ROM_LOAD32_BYTE( "cool_bi std u24 v100.u24", 0x000002, 0x100000, CRC(bb8c4f86) SHA1(4f69f14e5d33cd7df1d7956953127ecf81261715) )
	ROM_LOAD32_BYTE( "cool_bi std u25 v100.u25", 0x000003, 0x100000, CRC(0cd41da8) SHA1(cba678d0be79da7c7079fe9cbfd929a78a5b946b) )

	ROM_REGION( 0x400000, "ss9804", 0 )
	ROM_LOAD( "u19", 0x000000, 0x200000, CRC(62f8da86) SHA1(ee01ddf05a2469b1dad7aef3c98d9d07d5cbc096) )
	ROM_LOAD( "u18", 0x200000, 0x200000, CRC(f92030de) SHA1(1faf49973617de53630b9f9f568f55578a4554c2) )

	ROM_REGION( 0x28, "eeprom", 0 )
	ROM_LOAD( "ds2430a.bin", 0x00, 0x28, BAD_DUMP CRC(e91bcd9e) SHA1(8bce26a95d8294f6616ce2dd716a98ef1a20d624) ) // handcrafted to pass protection check

	ROM_REGION16_BE( 0x8000, "nvram", 0 )
	ROM_LOAD( "coolbi_nvram.bin", 0x0000, 0x8000, BAD_DUMP CRC(3ddb898b) SHA1(9c2870701ca73a0e19a76633bdfc92ea6b31c244) ) // handcrafted, values from the game's unused defaults routine (0x0982bc)
ROM_END

ROM_START( formosa )
	ROM_REGION( 0xc0000, "maincpu", ROMREGION_ERASE00 )
	ROM_LOAD( "ss2000_6433044a54f.u16",           0x00000, 0x08000, CRC(9d84197c) SHA1(5a9c1e3163861c5190ebdbd88624bc54ff329d48) ) // dumped from Queen Bee U16, matching MCU marking
	ROM_LOAD( "formosa_t_it_1_v210_am27c202.u35", 0x80000, 0x40000, CRC(11bda781) SHA1(f6ac8a3a40f656fc18fb585bf0e19d2206f67cf3) )

	ROM_REGION( 0x600000, "gfx", 0 )
	ROM_LOAD( "mx29f1610.u46", 0x000000, 0x200000, CRC(6651cba9) SHA1(d911cc0ce765498c5b6ff66ab3e3b9fd2815f4a2) )
	ROM_LOAD( "mx29f1610.u47", 0x200000, 0x200000, CRC(407647d4) SHA1(ed127f018b69cce9df25a40d293c67564d3ae9c9) )
	ROM_LOAD( "mx29f1601.u48", 0x400000, 0x200000, CRC(0a685a80) SHA1(2ceb72414e1334162f9558133a7a01533406e443) )

	ROM_REGION( 0x200000, "ss9804", 0 )
	ROM_LOAD( "mx29f1610.u18", 0, 0x200000, CRC(d5c13fe6) SHA1(6ae499ae592558be76f8b1feec8596d4641c2bdf) )

	// Reconstructed SRAM: game-initialised data, password 000000, idle startup and presentation settings above.
	ROM_REGION16_BE( 0x8000, "nvram", 0 )
	ROM_LOAD( "formosa_nvram.bin", 0, 0x8000, BAD_DUMP CRC(36186fe6) SHA1(5c3fab19082961b51756c1f9d8c360d9fe94348a) )

	// Original AT93C66.U5: CRC(2c1da283) SHA1(4aed1e0fe02ac42056d6dc558d521e4d21a4cdea).
	// Reconstructed EEPROM: seven timestamp words refreshed by the native S/N reactivation routine.
	ROM_REGION16_LE( 0x200, "settings", 0 )
	ROM_LOAD( "formosa_93c66.u5", 0, 0x200, BAD_DUMP CRC(99757141) SHA1(be16ec86b86687ebe79a1779ecb2919b0244f59b) )

	// Synthetic DS2430A: game ID reconstructed from the program, synthetic device identity; original is undumped.
	ROM_REGION( 0x28, "eeprom", 0 )
	ROM_LOAD( "formosa_ds2430a.bin", 0, 0x28, BAD_DUMP CRC(81170459) SHA1(e9f2117f4921bbf55c42d9161a3286cdecb78911) )
ROM_END

} // anonymous namespace


GAME( 2002, modcart, 0, modcart, modcart, kr_state,     empty_init, ROT0, "Subsino", "Modern Cart",                MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
GAME( 200?, coolbi,  0, coolbi,  coolbi,  coolbi_state, empty_init, ROT0, "Subsino", "Cool-Bi Cool-Bi (Ver 1.06)", MACHINE_NOT_WORKING )

GAME( 200?, formosa, 0, formosa, formosa, slot_state,   empty_init, ROT0, "Subsino", "Formosa (Italy, V2.10)",     MACHINE_NOT_WORKING )
