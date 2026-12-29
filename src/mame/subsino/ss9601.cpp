// license:BSD-3-Clause
// copyright-holders:Luca Elia, Peter Wilhelmsen
/***************************************************************************

    Subsino SS9601 / SG002 / SG001 tilemap chips

    Two 1024x512 tilemaps, 256 color 8x8 tiles, with line scroll and a table of
    map coordinates for each 8x16 window of the map, used for the reels.

    SS9601: QFP160 gate array, die label (M) NEC, 65650-302. Used by most of the games
    in subsino2.cpp.

    SG002: QFP160, found together with the SG003 RAMDAC on the later PCBs in
    subsino2.cpp (sportchl, wildeagl, wwwest). It seems to be a replacement for SS9601,
    with no known differences. "SS9601 games" below includes these ones.

    SG001: QFP160, used by the games in subsino_kr_h8.cpp. The registers in common
    have the same function (the games write the same values to most of them) and
    the VRAM layout is the same. These games also use tile banks, four sprites and
    a blitter. It's unknown if SS9601 and SG002 have these features too: none of
    their games uses them.

    Each chip seems to use two external 32Kx8 SRAMs.

    None of this comes from a datasheet: everything is deduced from the behaviour
    of the games.


    Registers. (S) = only used by the SG001 games:

    00-1b  CRTC. Windows are two 12-bit values: high nibbles (start in bits 4-7, end in bits 0-3), then the
           start and end low bytes:
           00-02 = horizontal display, 03-05 = horizontal sync, 08-0a = vertical display, 0b-0d = vertical sync
           (the order of the two sync values gives the polarity: Formosa has them swapped compared to the 15 kHz games)
           06-07 = horizontal total, as 0x400 - total (low byte, high byte), 0e-0f = vertical total, same format
           10-1b = other windows, unknown
    1c     (S) unknown
    1f     layer disable. Bit 0 = layer 0, bit 1 = layer 1, others unknown (not sprites)
    20-22  layer 0 scroll: X low, Y low, Y high (bits 4-7) / X high (bits 0-3)
    23-25  layer 1 scroll
    26     CRTC enable / reset? Always 08 or 0c in the SS9601 games, 88 in the SG001 games. Cool-Bi Cool-Bi writes 0, then
           88 to both its chips, right after setting the totals
    27     unknown. Always 0c in the SS9601 games, c0 (Formosa) or cc (Cool-Bi Cool-Bi) in the SG001 games
    2d     scroll control, active low:
           bit 0 = layer 1 coordinate table
           bit 1 = layer 0 coordinate table
           bit 2 = layer 1 line scroll, every line
           bit 3 = layer 0 line scroll, every line
           bit 4 = layer 1 line scroll, every 8 lines
           bit 5 = unknown, layer 1 line scroll every 32 lines?
           bit 6 = layer 0 line scroll, every 32 lines
           bit 7 = layer 0 line scroll, every 8 lines
    2e     tile size, high nibble = layer 0, low nibble = layer 1. 0 = 8x8, 4 = 8x32, 7 = 64x32. Always 0 on SG001
    2f     latch with the low byte for 16-bit VRAM writes, or VRAM bank (bits 0-2) and byte select (bit 3)
    30-31  unknown, always 0
    32-34  interrupt line? Usually 0xfb, 0xff, 0x22, a window like the CRTC ones, but with the high nibbles last.
           0x2fb is the start of the vertical sync on SS9601. Some games that don't use the interrupt write 0x20 to 34
    35     interrupt acknowledge? 0x02 at start up, then 0 at every interrupt on the SS9601 games that use it
    36-37  unknown
    3b,3f  (S) unknown
    42-4d  (S) position of the four sprites, same format as layer scroll
    4f     (S) bit 7 = sprite disable? Others unknown
    50-57  (S) tile banks
    58-5f  (S) unknown
    80-85  (S) unknown
    94-96  (S) external RAMDAC (index, data, mask)
    9a-9b  (S) unknown, always 0x0a and 0x18
    9e     (S) status, bits 5-7 used for handshake
    c0-da  (S) blitter parameters. e0-fa = alternate set
    dc     (S) bit 0 = blitter parameters set to use
    dd     (S) blitter trigger

    The boards with an SS9803 (memory controller) have some functions in another area, with a register every
    0x20 bytes: 20 = second latch, 40 = scroll control, 60 = external RAMDAC, 80 = tile size, a0 = first latch, c0 and
    e0 = unknown, always 0x0a and 0x18 like 9a-9b in the SG001 games. Modern Cart, with two SG001s, doesn't have an SS9803.
    It might only be a matter of address decoding, not a difference between the video chips.
    The boards with an SS9602 have a different order (or the latch at 2f) and don't write c0 and e0.


    CRTC and nearby registers, as set up by the games at boot. Only strain changes them later (09-0a = 0e fd at times):

        00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f  10 11 12 13 14 15 16 17 18 19 1a 1b  26 27  30 31 32 33 34

    [1] 13 20 20 33 dc a0 fa 00 33 16 f6 22 fe fb f8 02  13 10 62 13 80 80 13 42 42 13 20 42  0c 0c  00 00 00 00 00
    [2] 13 20 20 33 dc a0 fa 00 33 16 f5 22 fe fb f8 02  13 10 62 13 80 80 13 42 42 13 20 42  0c 0c  00 00 00 00 00
    [3] 13 20 20 33 dc a0 fa 00 33 0e fd 22 fe fb f8 02  13 00 82 33 0e fd 13 42 42 13 20 62  08 0c  00 00 fb ff 20
    [4] 13 20 20 33 dc a0 fa 00 33 0e fd 22 fe fb f8 02  13 00 82 33 0e fd 13 42 42 13 20 62  08 0c  00 00 fb ff 22
    [5] 03 a0 20 33 d6 8c 5b 00 33 0e fe 22 fe fb f8 02  03 80 82 33 0e fe 03 c4 43 03 a0 62  08 0c  00 00 fb ff 22
    [6] 13 50 50 33 dc a5 43 01 33 0e fd 22 fe fb f8 02  33 e0 aa 33 0e fd 13 72 72 13 50 8d  08 0c  00 00 fb ff 22
    [7] 13 50 50 33 dc a5 43 01 33 0e fd 22 fe fb f8 02  33 e0 aa 33 0e fd 13 72 73 13 50 8d  08 0c  00 00 fb ff 22
    [8] 23 10 90 33 f7 cf 04 02 33 0e fe 32 02 fe f8 02  23 08 ff 33 0e fd 23 36 b6 23 10 f8  88 cc  00 00 fb ff 22
    [9] 13 20 a0 31 d0 10 e0 00 23 15 f7 33 fd ff f3 01  11 14 0c 23 14 f4 13 45 c6 11 20 00  88 c0  00 00 fb ff 22

    [1] mtrain, strain
    [2] wtrnymph, trsocean121s, trsocean206c, tbonusal (written by the SS-9600 internal ROM)
    [3] saklove, expcard, ntrecity, treacity, jgaoshou
    [4] xtrain, ptrain, xplan, trea2000, humlan, xreel, goldenti and all the Queen Bee sets
    [5] new2001, bigboss, dongshiz212, dongshizw200, skillgam, sportchl, wildeagl, wwwest
    [6] bishjan, xiaoao
    [7] treamary
    [8] coolbi (SG001)
    [9] formosa (SG001)


    VRAM, in 16-bit words. At boot, the games test the coordinate and line scroll tables as separate blocks of exactly
    these sizes:

    0000-1fff  layer 1 map (128x64)
    2000-2fff  layer 1 coordinate table (128x32): xxxxxxxy yyyyyyyy
    3000-31ff  layer 1 line scroll
    3800-3fff  sprite map (64x32), tile codes (S)
    4000-5fff  layer 0 map (128x64)
    6000-6fff  layer 0 coordinate table
    7000-71ff  layer 0 line scroll
    7800-7fff  sprite map, colors (S)

    In the SS9601 games, VRAM is mapped three times, 0x10000 apart: low byte, high byte, and both (the low one comes from
    the first latch). On the boards that write c0 and e0, writes to the first area also set both bytes, with the second
    latch. The HD647180 boards have a 4 KiB window instead, banked by register 2f.


    Scroll control (2d) and tile size (2e) in the SS9601 games. The boards with an SS9602 only use the low nibble of the
    scroll control, and bit 0 of the tile size for 8x32 tiles in layer 0. The driver converts them to the format used by
    the others, but the scroll control values below are those written by the games:

    mtrain:

    2e = 00     2d = -      L0 = 8x8    L1 = 8x8    ; title screen
    2e = 40     2d = -      L0 = REEL   L1 = 8x8    ; gameplay (center reel)
    2e = 40     2d = -      L0 = REEL   L1 = 8x8    ; girl slot (top, bottom reels)

    xtrain:

    2e = 00     2d = FD     L0 = -      L1 = 8x8    ; ram test (disable = 01 -> L0 disabled)
    2e = 40     2d = FD     L0 = REEL   L1 = 8x8    ; game play (center reel) as well as "BONUS" screen (top reel)
    2e = 40     2d = FD     L0 = REEL   L1 = 8x8    ; lose/treasure slot (center reel)
    2e = 00     2d = BF     L0 = 8x8    L1 = 8x8    ; car screen [L0 line scroll every 32]
    2e = 00     2d = EF     L0 = 8x8    L1 = 8x8    ; title screen, L0 normal scroll (scrollram is 0) [L1 line scroll every 8]
    2e = 40     2d = 00     L0 = 8x32   L1 = 8x8    ; girl dancing [both coordinate tables]
    2e = 00     2d = FF     L0 = 8x8    L1 = 8x8    ; soft dsw screen

    ptrain:

    2e = 00     2d = 7F     L0 = 8x8    L1 = 8x8    ; race screens [L0 line scroll every 8]

    xplan:

    2e = 00     2d = FD     L0 = -      L1 = 8x8    ; ram test (disable = 01 -> L0 disabled)
    2e = 40     2d = BF     L0 = 8x32   L1 = 8x8    ; title screen [L0 line scroll every 32, L1 line scroll disabled?] / 3 planes with scrolling clouds (before title screen)
    2e = 00     2d = EF     L0 = 8x8    L1 = 8x8    ; parachutist and cars demo [L1 line scroll every 8]
    2e = 70     2d = FF     L0 = 64x32  L1 = 8x8    ; shoot'em up demo / gambling demo
    2e = 00     2d = FF     L0 = 8x8    L1 = 8x8    ; test mode and stat screens

    bishjan:

    2e = 00     2d = FD     L0 = -      L1 = 8x8    ; ram test (disable = 01 -> L0 disabled)
    2e = 00     2d = 0F     L0 = 8x8    L1 = 8x8    ; soft dsw screen
    2e = 00     2d = 0x     L0 = 8x8    L1 = 8x8    ; stat screens and gameplay (2d = 07/0d, seems a don't care)

    trea2000:

    2e = 00     2d = 0F     L0 = 8x8    L1 = 8x8    ; title screen [L1 line scroll every 8]

    saklove:

    2e = 00     2d = 0D     L0 = -      L1 = 8x8    ; ram test (disable = 01 -> L0 disabled)
    2e = 00     2d = 0D     L0 = 8x8    L1 = 8x8    ; gameplay / square of tiles screen
    2e = 00     2d = 0F     L0 = 8x8    L1 = 8x8    ; title screen / instructions / double up screen
    2e = 00     2d = 07     L0 = 8x8    L1 = 8x8    ; pool [L0 line scroll]

    ntrecity:

    2e = 00     2d = 0B     L0 = 8x8    L1 = 8x8    ; car at the bottom of the screen [L1 line scroll]
    2e = 40     2d = 0D     L0 = REEL   L1 = 8x8    ; gameplay demo, L1 line scroll disabled (scrollram isn't cleared)
    2e = 00     2d = 0F     L0 = 8x8    L1 = 8x8    ; text screen after the demo, same as above


    TODO:
    - decode the remaining registers.
    - layer 1 is on top of layer 0 on SS9601 and SG002, below it on SG001. Pen 0xff is opaque on SS9601 (see the outlines in
      saklove), transparent on SG001 (see the fish at the top of Formosa's screen). They might depend on a register (27?)
      instead of the chip.
    - verify if SS9601 and SG002 have the additional features of SG001. The two devices could be merged in that case.
    - set the screen parameters from the CRTC registers.
    - SG001: sprite enable, blitter timing (it's currently instantaneous).

***************************************************************************/

#include "emu.h"
#include "ss9601.h"

#include "multibyte.h"

#include <algorithm>
#include <iterator>

#define LOG_BLIT  (1U << 1)

#define VERBOSE (0)

#include "logmacro.h"


DEFINE_DEVICE_TYPE(SS9601, ss9601_device, "ss9601", "Subsino SS9601 tilemap generator")
DEFINE_DEVICE_TYPE(SG001,  sg001_device,  "sg001",  "Subsino SG001 custom video chip")


/***************************************************************************
                                   SS9601
***************************************************************************/

ss9601_device::ss9601_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: ss9601_device(mconfig, SS9601, tag, owner, clock)
{
}

ss9601_device::ss9601_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_rom_interface(mconfig, *this)
	, m_vram(*this, "vram", 0x10000, ENDIANNESS_BIG)
{
}

void ss9601_device::device_start()
{
	save_item(NAME(m_regs));
	save_item(NAME(m_latch2));
}

void ss9601_device::device_reset()
{
	std::fill(std::begin(m_regs), std::end(m_regs), 0);
	m_regs[0x2d] = 0xfd; // not written by mtrain, default to reels on. The SG001 games set it at boot

	m_latch2 = 0;
}

void ss9601_device::tile_size_w(u8 data)
{
	m_regs[0x2e] = data;

	for (int layer = 0; layer < 2; layer++)
	{
		const u8 size = BIT(data, layer ? 0 : 4, 4);

		if (size != 0 && size != 4 && size != 7)
		{
			logerror("%s: warning, layer %d unknown tilesize = %02x\n", machine().describe_context(), layer, data);
			popmessage("layer %d UNKNOWN TILESIZE %02X", layer, data);
		}
	}
}

void ss9601_device::vram_banked_w(offs_t offset, u8 data)
{
	const offs_t address = (BIT(m_regs[0x2f], 0, 3) << 12) | offset;

	if (BIT(m_regs[0x2f], 3))
		vram_hi_w(address, data);
	else
		vram_lo_w(address, data);
}

void ss9601_device::tile_row_r(u16 code, u8 row, u8 (&pens)[8])
{
	const offs_t base = (offs_t(code) << 6) | (offs_t(row) << 3);

	// the two central bytes of each 32-bit word are swapped
	for (int x = 0; x < 8; x++)
		pens[x] = read_byte(base | bitswap<3>(x, 2, 0, 1));
}

void ss9601_device::draw_layer(bitmap_ind16 &bitmap, const rectangle &cliprect, int layer)
{
	const u8 control = m_regs[0x2d];
	const u8 tile_size = BIT(m_regs[0x2e], layer ? 0 : 4, 4);

	const u8 *const scroll = &m_regs[layer ? 0x23 : 0x20];
	const u32 scroll_x = scroll[0] | (u32(scroll[2] & 0x0f) << 8);
	const u32 scroll_y = (scroll[1] | (u32(scroll[2] & 0xf0) << 4)) + 1;

	const u16 *const map = &m_vram[layer ? 0x0000 : 0x4000];
	const u16 *const coordinates = &map[0x2000];
	const u16 *const line_scroll = &map[0x3000];

	// each entry of the coordinate table is 8x16 pixels, or 8x64 with the 32 pixel tall tiles (the other rows are unused)
	const bool use_coordinates = !BIT(control, layer ^ 1);
	const u32 window_mask = (tile_size == 4 || tile_size == 7) ? 0x3f : 0x0f;

	// TODO: it's unknown what happens when both the coordinate table and the line scroll are enabled
	u32 line_mask = 0;
	if (!use_coordinates)
	{
		if (!BIT(control, layer ? 2 : 3))
			line_mask = 0x1ff;
		else if (!BIT(control, layer ? 4 : 7))
			line_mask = 0x1f8;
		else if (!layer && !BIT(control, 6))
			line_mask = 0x1e0;
	}

	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		u16 *const dst = &bitmap.pix(y);
		const u32 wy = (y + scroll_y) & 0x1ff;
		const u32 line_x = scroll_x + (line_mask ? line_scroll[wy & line_mask] : 0);
		u8 pens[8];

		for (int x = cliprect.left(); x <= cliprect.right(); x++)
		{
			const u32 wx = (x + line_x) & 0x3ff;

			if (!(wx & 7) || x == cliprect.left())
			{
				u32 column = wx >> 3;
				u32 sy = wy;

				if (use_coordinates)
				{
					// the Y coordinate wraps around at half tilemap
					const u16 coordinate = coordinates[((wy & ~window_mask) << 3) | column];
					column = coordinate >> 9;
					sy = (coordinate & 0x100) | ((coordinate + (wy & window_mask)) & 0xff);
				}

				u32 row = sy >> 3;
				u16 offset = 0;
				if (tile_size == 4)
				{
					// 8x32
					offset = row & 3;
					row &= ~3;
				}
				else if (tile_size == 7)
				{
					// 64x32
					offset = (row & 3) | ((column & 7) << 2);
					row &= ~3;
					column &= ~7;
				}

				tile_row_r(map[(row << 7) | column] + offset, sy & 7, pens);
			}

			if (pens[wx & 7])
				dst[x] = pens[wx & 7];
		}
	}
}

void ss9601_device::draw(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	for (int layer = 0; layer < 2; layer++)
	{
		if (!BIT(m_regs[0x1f], layer))
			draw_layer(bitmap, cliprect, layer);
	}
}

u32 ss9601_device::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	draw(bitmap, cliprect);

	return 0;
}


/***************************************************************************
                                   SG001
***************************************************************************/

sg001_device::sg001_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: ss9601_device(mconfig, SG001, tag, owner, clock)
{
}

u8 sg001_device::rom_r(u16 code, u32 offset)
{
	// Eight banks of 0x2000 tiles, in 128 KiB units. Formosa also sets bits 5 and 6, which are ignored by its ROM banking.
	// Bit 7 seems to select no ROM: the games only set it in the last bank, making code 0xe37e a blank tile.
	const u8 bank = m_regs[0x50 | (code >> 13)];

	return BIT(bank, 7) ? 0 : read_byte((u32(bank) << 17) | ((code & 0x1fff) << 6) | offset);
}

void sg001_device::tile_row_r(u16 code, u8 row, u8 (&pens)[8])
{
	for (int x = 0; x < 8; x++)
	{
		const u8 pen = rom_r(code, (row << 3) | x);

		pens[x] = (pen == 0xff) ? 0 : pen; // TODO: verify 0xff
	}
}

u8 sg001_device::read(offs_t offset)
{
	// bit 7: blitter busy (TODO: never set, as the blitter is instantaneous)
	if (offset == 0xd0 || offset == 0xf0)
		return 0;

	if (!machine().side_effects_disabled())
		LOGMASKED(LOG_BLIT, "%s video register read at %02x\n", machine().describe_context(), offset);

	return m_regs[offset];
}

void sg001_device::write(offs_t offset, u8 data)
{
	const u8 prev = m_regs[offset];

	m_regs[offset] = data;

	// -x-- ---- 0 -> 1 blitter trigger
	// ---- ---x fill (1) / copy tilemap from ROM (0)
	if (offset == 0xdd && !BIT(prev, 6) && BIT(data, 6))
		blitter_exec();
}

// The games write $dc, then $c0-$c8 (destination), $d0-$d4 (fill) or $d5-$da (copy) and finally trigger at $dd.
// The low nibble of $c8 and $da is the width of the map (1 << n). The high nibble of $c8 is f for the sprite map, where
// each entry is a pair of words 0x4000 apart.
// TODO: meaning of the other values: 2 (line scroll), 5 (coordinate tables) and 6 (tilemaps). High nibble of $da.
void sg001_device::blitter_exec()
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
			u16 value = fill >> 16;

			if (BIT(m_regs[0xdd], 0) && (r[0x14] == 0xc2 || r[0x14] == 0xd2))
			{
				value = get_u16le(&r[0x12]) + x * (u16(r[0x11]) << 8) + y * r[0x10];
			}
			if (!BIT(m_regs[0xdd], 0))
			{
				const u32 src = (source * 2 + (((u32(r[0x16]) + y) << (r[0x1a] & 15)) + r[0x15] + x) * 2) ^ 2;
				value = read_word(src);
			}
			if ((r[8] >> 4) == 0xf)
			{
				// pairs of words, X and width are in words
				const u32 cell = (dest + (dst >> 1)) & 0x3fff;

				m_vram[cell | (BIT(column, 0) << 14)] = value;
			}
			else
			{
				m_vram[(dest + dst) & 0x7fff] = value;
			}
		}
	}
}

// Four sprites, each one a 128 pixel wide column of the sprite map. 4bpp 8x16 tiles, with code and color (bits 0-3) in
// two separate tables.
// The X origin (23) comes from the clipping code in Cool-Bi Cool-Bi and matches pictures of the game.
// TODO: only the last two sprites are known to be used. The disable bit is a guess: Formosa never sets up the
// sprites and is the only one to set it.
void sg001_device::draw_sprites(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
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

				const u32 entry = 0x3800 + (sy / 16) * 64 + sprite * 16 + sx / 8;
				const u8 pen = BIT(rom_r(m_vram[entry], (sy & 15) * 4 + (sx & 7) / 2), BIT(sx, 0) ? 4 : 0, 4);

				if (pen)
					dst[x] = (BIT(m_vram[entry | 0x4000], 0, 4) << 4) | pen;
			}
		}
	}
}

void sg001_device::draw(bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	for (int layer = 1; layer >= 0; layer--)
	{
		if (!BIT(m_regs[0x1f], layer))
			draw_layer(bitmap, cliprect, layer);
	}

	draw_sprites(bitmap, cliprect);
}
