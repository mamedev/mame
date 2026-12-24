// license:BSD-3-Clause
// copyright-holders:David Haywood, Andrea Bogazzi

/*  MCU simulation code for IREM's Beyond Kung Fu

    The MCU is fully in charge of the tilemap layer, copying text strings
    and background data from a partially encrypted external ROM

    The exact MCU type is not confirmed

    TODO:

    - determine the purpose of the optional fifth/sixth level composition pointers
    - background draw timing isn't 100% correct, although this has no impact on overall game timing
    - does the hardware really have twice the VRAM as the other boards?
    - test mode doesn't work (there are strings for it in the MCU data ROM, is the MCU involved, or is it incomplete)

    NOTES:

    Command 0x01 at offset 0x00 uses the table at 0x200

    The Z80 parameter is the direct table index and advances modulo eight in the
    order 1,2,3,4,5,6,7,0.  Consequently slot 0 below is gameplay stage 8, slots
    1-7 are gameplay stages 1-7, and redraw slots 8-15 have the same ordering.
    Older notes below use "Stage 1-8" as shorthand for table slots 0-7.

    Table for levels
    These point to tilemap structures in their initial state, before objects at
    the start of each stage have been animated.

    0200  4D 18 | 184d
    0202  DD 17 | 17dd
    0204  6D 17 | 176d
    0206  FD 16 | 16fd
    0208  8D 16 | 168d
    020A  1D 16 | 161d
    020C  AD 15 | 15ad
    020E  3D 15 | 153d

    2nd Tables for levels
    These point to tilemap structures with moving objects (doors, trapdoors) in
    their post-animated state, used to redraw the level when the level name text
    needs to be removed without resetting the moving pieces to their original state.

    0210  4D 18 | 184d
    0212  DD 17 | 17dd
    0214  6D 17 | 176d
    0216  7D 1A | 1a7d
    0218  0D 1A | 1a0d
    021A  9D 19 | 199d
    021C  2D 19 | 192d
    021E  BD 18 | 18bd

    This initial / redraw after animation table use can be confirmed by looking at the pairs.

    0200  4D 18 | 184d / 0210  4D 18 | 184d  - identical in both states (Stage 1 data)
    0202  DD 17 | 17dd / 0212  DD 17 | 17dd  - identical in both states (Stage 2 data)
    0204  6D 17 | 176d / 0214  6D 17 | 176d  - identical in both states (Stage 3 data)
    0206  FD 16 | 16fd / 0216  7D 1A | 1a7d  - different (Stage 4 data)
    0208  8D 16 | 168d / 0218  0D 1A | 1a0d  - different (Stage 5 data)
    020A  1D 16 | 161d / 021A  9D 19 | 199d  - different (Stage 6 data)
    020C  AD 15 | 15ad / 021C  2D 19 | 192d  - different (Stage 7 data)
    020E  3D 15 | 153d / 021E  BD 18 | 18bd  - different (Stage 8 data)

    The game has 8 stages, the first 3 stages do not contain animated objects.
    The remaining stages have animated objects (animated with different commands)
    that close behind the player when they first enter the stage.

    Stage 4 contains a door on the very right of the tilemap
    Stage 5 contains a trap door on the very left of the tilemap
    Stage 6 contains a trap door on the very right of the tilemap
    Stage 7 contains a trap door on the very left of the tilemap
    Stage 8 contains a trap door on the very right of the tilemap

    if you sort by address pointed to you get

    020E  3D 15 | 153d
    020C  AD 15 | 15ad
    020A  1D 16 | 161d
    0208  8D 16 | 168d
    0206  FD 16 | 16fd
    0204  6D 17 | 176d / 0214  6D 17 | 176d
    0202  DD 17 | 17dd / 0212  DD 17 | 17dd
    0200  4D 18 | 184d / 0210  4D 18 | 184d
    021E  BD 18 | 18bd
    021C  2D 19 | 192d
    021A  9D 19 | 199d
    0218  0D 1A | 1a0d
    0216  7D 1A | 1a7d

    so each of these blocks is 0x70 bytes long giving the following ranges

    153d - 15ac
    15ad - 161c
    161d - 168c
    168d - 16fc
    16fd - 176c
    176d - 17dc
    17dd - 184c
    184d - 18bc
    18bd - 192c
    192d - 199c
    199d - 1a0d
    1a0d - 1a7d
    1a7d - 1aec

    data from 1aed - 7fff is referenced by these tables, see further notes below

    When the levels are drawn they're drawn in 4 tile wide strips, from top to
    bottom, left to right each screen has 8 of these strips each level is 7 screens
    wide.  This drawing is not instant, the draw-in can be seen on hardware footage.


    All multi-byte values described below are little-endian.  Bytes at ROM offsets
    0000-153c are plaintext.  Starting at 153d, each byte is independently decoded
    with a 256-byte key table K.  For ROM address A:

        s = (A_low + A_high) & ff
        first = (s & 1) ? (K[s] - cipher) : (cipher ^ K[s])

    This transform is address-local: it has no feedback from preceding bytes and
    can be performed as data is read.  No shorter generator for K is known.

    Level/object payload bytes and the pointers stored inside those payloads use a
    second address-dependent transform after the first one:

        if (s & 1)
            value = 60 - first
        else
            value = ((first & 20) ? a0 : 60) - first
                    - ((first & 1) ? 0 : 2)

    All arithmetic is modulo 256.  Structure tokens are recognised at the stage
    used by their format, rather than blindly applying the payload transform to
    every byte.

    The level directory at 0200 contains sixteen pointers.  Each points to a
    70-byte block of 56 two-byte entry pointers.  Consecutive entry pairs describe
    two adjacent four-tile-wide columns: the even entry supplies the upper ten
    tile rows and the odd entry supplies the lower sixteen rows.  Each entry points
    to a 0000-terminated list of payload-encoded pointers.  The first four select
    the tile streams; optional fifth and sixth pointers select unresolved seven-
    byte records associated with the six boundaries between the seven screens.
    Each main stream supplies two adjacent tiles per row; four streams therefore
    form the eight tiles across the column pair.  Upper streams contain 20 literal
    cells and lower streams contain 32.  In a level stream, 00 terminates the
    stream, 01 followed by a payload byte changes the current attribute, and all
    other payload bytes are tile codes.  The current attribute is written beside
    every tile code in tilemap RAM.

    Object IDs 80-90 select seventeen pointers in the table at 0100.  The selected
    five-byte record is:

        width, destination_low, destination_high, stream_low, stream_high

    The object stream is row-major and wraps after the record's width.  Token 5f
    is followed by a payload-encoded attribute; 5e or 60 terminates the stream;
    other bytes are payload-encoded tile codes.  This same format describes both
    title dragons, both flame animation frames and the later-stage moving objects.

    ROM text commands use a two-byte pointer table indexed by the command's text
    number.  Text streams use 00 as terminator, 01 followed by an attribute, 02
    followed by a little-endian tilemap position, and literal tile bytes otherwise.
    The fixed HUD uses the same grammar through the pointer at 0140.  Command 0c
    uses an equivalent stream prepared by the Z80 in shared RAM.  Text positions
    advance by two bytes per character and wrap within a 64-tile (0x80-byte) row.

    The data format contains the tile codes and palette attributes.  In tilemap
    RAM they are emitted as adjacent bytes, tile first and attribute second.  The
    tile byte supplies code bits 0-7; attribute bits 5-7 supply code bits 8-10 and
    attribute bits 0-4 select the palette.  The separate background-bank latch
    supplies code bit 11.  The solid-colour low tile codes 04-0b in each bank are
    ordinary tiles aligned with the palette colours; they do not require a special
    fill opcode.

*/

/*
	10/11/2026 - Steve Ellenoff
	Modified behavior of both clear screen blitter & load level commands to (more) accurately
	display the "wipe" effects seen on the real pcb via YouTube video: https://www.youtube.com/watch?v=vw55No8b4Wc&t=16s.

	"Clear Command"
	Previously the clear screen command completed instantly thus never displaying the top->bottom
	transistion where the rows are cleared with the new color over the course of ~6 YouTube frames.
	M62 refresh rate of 56.338028 (17750us) / 30 FPS YouTube = 1.878 x 6 Frames = 11.26 => 12 M62 Frames.
	The clear command clears 64x32 tiles in vram @ 2 bytes per tile but also written @ 2 bytes per tile.
	Thus 64x32*(2/2) = 2048 write commands to clear all tilemap vram.
	12 Frames => 213,000us / 2048 bytes of vram = 104us - 2us overhead = 102us timer interval.

	"Load Level Command"
	The load level changes are more involved as although the previous code attempted to simulate the
	left->right wipe effect correctly, two issues were not accurate compared to the video.
	The most obvious issue was sprites appearing and game play continuing during the transistion, rather
	than at its completion. To address this, I removed the call to complete(0) for command 1 and placed
	it at the completion of all load_next timer callback calls. The main cpu is in a spin loop after calling
	the command and immediately draws sprites and begins the level, thus the hardware's actual delay is not
	respected. Forcing the completion status to the end of actual timed drawing resolves this.

	The other issue was the timing of the left->right wipe as the background tiles replace the cleared
	black screen compared to the video. I observed the following timing by single stepping the video.
	After the screen is cleared to black, the HUD is drawn first.
	1) From HUD first appearance to first full BG Tile Column:   4 YT Frames =  7.5 =>  8 M62 Frames
	2) From 1st BG Tile Column to Player Sprite taking 1st step: 8 YT Frames = 15.0 => 15 M62 Frames
	3) Total Transition Time: 23 M62 Frames

	To improve the transition, I modified the behavior of decoding and drawing the tilemaps.
	The first obvious issue was that there was a long delay before the BG tiles appeared.
	The real pcb displays tiles in just 8 M62 frames. To resolve this, I had to modify how the
	tiles are decoded and displayed. Rather than decode and display sequentially using the timed event,
	I added a private array which stores all the decoded level data immediately upon load level command 1.
	This was done to avoid modifying the original decode handling.

	The timed callback handler now writes tilemap data from the stored data but instead of starting at
	column 0 and drawing to the last column in the row, it begins at a column near the right most section
	of the full tilemap since that is what is shown when the level is first drawn. Through trial and error
	a starting column value was chosen that mimics the 8 frame delay timing we need to recreate the
	hardware's perceived timing as seen in the video. This repeats for all rows, thus only drawing the
	"visible" tiles and tiles to the right of it offscreen. Once all rows have completed, the complete(0)
	method is called to inform the main cpu the mcu is done drawing the level data. The main cpu breaks out
	of its spin loop and then sends blitter command 2 and begins drawing sprites. 

	Bitter command 2 handling was modified to immediately populate the columns we didn't copy to tilemap ram
	in the timer callback to ensure the full 256x32 tilemap has all the level data it needs before the
	level begins.

	Last but not least the timed tilemap callback now draws 2 columns at a time instead of the original 4.
	YT video clearly draws 4 BG tile columns each frame, but YT frames are rougly double M62 Frames, so
	in reality each M62 frame should only draw 2 columns at a time.
*/

#include "emu.h"
#include "m62_bkungfu_mcu.h"

DEFINE_DEVICE_TYPE(BKUNGFU_MCU, bkungfu_mcu_device, "bkungfu_mcu", "Irem Beyond Kung-Fu MCU")

bkungfu_mcu_device::bkungfu_mcu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, BKUNGFU_MCU, tag, owner, clock)
	, m_tilemap_ram_w(*this)
	, m_mailbox_out_w(*this)
	, m_mailbox_mask(0)
	, m_data_rom_mask(0)
	, m_timer(0)
	, m_p1score(0)
	, m_topscore(0)
	, m_p2score(0)
	, m_lives(0)
	, m_player_energy(0)
	, m_boss_energy(0)
	, m_floorcount(0)
	, m_floorcount_state(0)
	, m_valid(0)
	, m_initialized(false)
	, m_running(false)
	, m_leveldraw_row(0)
	, m_leveldraw_column(0)
	, m_leveldraw_number(0)
	, m_leveldraw_timer(nullptr)
	, m_data_rom(*this, "blitterdat")
{
}

void bkungfu_mcu_device::device_start()
{
	assert(std::has_single_bit(std::size(m_mailbox)));
	assert(std::has_single_bit(m_data_rom.bytes()));
	m_mailbox_mask = std::size(m_mailbox) - 1;
	m_data_rom_mask = m_data_rom.bytes() - 1;

	save_item(NAME(m_mailbox));
	save_item(NAME(m_timer));
	save_item(NAME(m_p1score));
	save_item(NAME(m_topscore));
	save_item(NAME(m_p2score));
	save_item(NAME(m_lives));
	save_item(NAME(m_player_energy));
	save_item(NAME(m_boss_energy));
	save_item(NAME(m_floorcount));
	save_item(NAME(m_floorcount_state));
	save_item(NAME(m_valid));
	save_item(NAME(m_initialized));
	save_item(NAME(m_running));
	save_item(NAME(m_leveldraw_row));
	save_item(NAME(m_leveldraw_column));
	save_item(NAME(m_leveldraw_number));
	m_leveldraw_timer = timer_alloc(FUNC(bkungfu_mcu_device::leveldraw_next), this);
	save_item(NAME(m_clear_position));
	m_clear_timer = timer_alloc(FUNC(bkungfu_mcu_device::clear_tilemap_next), this);
	save_item(NAME(m_tilemap_data));
}

void bkungfu_mcu_device::device_reset()
{
	std::fill(std::begin(m_mailbox), std::end(m_mailbox), 0);
	m_timer = 0;
	m_p1score = 0;
	m_topscore = 0;
	m_p2score = 0;
	m_lives = 0;
	m_player_energy = 0;
	m_boss_energy = 0;
	m_floorcount = 0;
	m_floorcount_state = 0;
	m_valid = 0;
	m_initialized = false;
	m_running = false;
	m_leveldraw_row = 0;
	m_leveldraw_column = 0;
	m_leveldraw_number = 0;
	m_leveldraw_timer->adjust(attotime::never);
	m_clear_position = 0;
	m_clear_timer->adjust(attotime::never);
	std::fill(std::begin(m_tilemap_data), std::end(m_tilemap_data), 0);
}

void bkungfu_mcu_device::clear()
{
	m_initialized = false;
}

uint8_t bkungfu_mcu_device::read_data(uint16_t address) const
{
	return m_data_rom[address & m_data_rom_mask];
}

void bkungfu_mcu_device::vram_page_w(offs_t offset, uint8_t data)
{
	// the tilemap needs to be 256 tiles wide for the backgrounds, which are copied in a single command
	// however the blitter commands seem to only have enough co-ordinates for the current 64 tile page
	// and the higher bits aren't communicated to the MCU, so assume they mirror across all pages for now
	//
	// It's also possible the tilemap is still 64 tiles wide, like kungfum and the MCU is loading in
	// backgrounds as needed, even if the command to draw the background is only sent at the start of
	// a level.  The draw-in time on the background might give clues to this.

	int xpart = offset & 0x7f;
	int ypart = offset & ~0x7f;

	for (int page = 0; page < 0x200; page += 0x80)
	{
		int realoffset = (ypart << 2) | xpart | page;
		m_tilemap_ram_w(realoffset, data);
	}
}


uint8_t bkungfu_mcu_device::decrypt_data(uint16_t address) const
{
	if (address >= 0x8000)
		return 0xff;

	uint8_t const cipher = read_data(address);
	uint8_t const index = uint8_t((address & 0xff) + (address >> 8));

	if (index & 1)
		return uint8_t(
			(index ^ ((index & 2) ? 0x7e : 0x12)) - 0x20 - cipher);

	return uint8_t(cipher ^ index ^ ((index & 2) ? 0x5e : 0xae));
}

void bkungfu_mcu_device::write_number(int x, int y, uint8_t number)
{
	vram_page_w(((y * 0x40 + x) << 1) & 0x0fff, (number & 0x0f) + 0x30);
}

void bkungfu_mcu_device::write_floor_dot(int which, bool lit)
{
	vram_page_w(((3 * 0x40 + 0x20 + which * 2) << 1) & 0x0fff, lit ? 0xd5 : 0xd6);
}

void bkungfu_mcu_device::write_lifebar(int xbase, int ybase, uint8_t energy, bool boss)
{
	int const full_segments = (energy & 0x78) >> 3;
	for (int segment = 0; segment < 8; segment++)
	{
		uint8_t const part = (segment < full_segments) ? 8 : (segment == full_segments) ? (energy & 7) : 0;
		uint8_t const tile = part ? uint8_t((boss ? 0xcc : 0xc4) + 8 - part) : 0xc2;
		vram_page_w(((ybase * 0x40 + xbase + segment) << 1) & 0x0fff, tile);
	}
}

void bkungfu_mcu_device::update_slot(uint8_t slot)
{
	if (!m_initialized)
		return;

	switch (slot)
	{
	case 0x10:
		for (int i = 0; i < 6; i++) write_number(0x14 + i, 0, (m_p1score >> ((5 - i) * 4)) & 0x0f);
		break;
	case 0x14:
		for (int i = 0; i < 6; i++) write_number(0x29 + i, 0, (m_p2score >> ((5 - i) * 4)) & 0x0f);
		break;
	case 0x18:
		for (int i = 0; i < 6; i++) write_number(0x1f + i, 0, (m_topscore >> ((5 - i) * 4)) & 0x0f);
		break;
	case 0x1c:
		for (int i = 0; i < 4; i++) write_number(0x25 + i, 5, (m_timer >> ((3 - i) * 4)) & 0x0f);
		break;
	case 0x20:
		for (int i = 0; i < 8; i++) write_floor_dot(i, i <= (int(m_floorcount) - (m_floorcount_state == 0x02)));
		break;
	case 0x24:
		write_number(0x2d, 5, m_lives);
		break;
	case 0x28:
		if (m_player_energy <= 0x40) write_lifebar(0x17, 2, m_player_energy, false);
		break;
	case 0x2c:
		if (m_boss_energy <= 0x40) write_lifebar(0x17, 4, m_boss_energy, true);
		break;
	}
}

void bkungfu_mcu_device::complete(uint16_t offset)
{
	mailbox_out(offset, 0xfe);
}

void bkungfu_mcu_device::mailbox_out(uint16_t offset, uint8_t data)
{
	offset &= m_mailbox_mask;
	m_mailbox[offset] = data;
	m_mailbox_out_w(offset, data);
}

void bkungfu_mcu_device::draw_text(uint16_t table_offset, bool use_mailbox)
{
	if (!m_running)
		return;

	uint16_t data_address;
	const uint8_t *data;
	uint32_t data_mask;
	uint8_t position_low;
	uint8_t position_high;
	uint8_t attribute;
	if (use_mailbox)
	{
		data_address = 0x100;
		data = m_mailbox;
		data_mask = m_mailbox_mask;
		position_low = 3;
		position_high = 4;
		attribute = 5;
	}
	else
	{
		data_address = read_data(table_offset) | (uint16_t(read_data(table_offset + 1)) << 8);
		data = m_data_rom;
		data_mask = m_data_rom_mask;
		position_low = 2;
		position_high = 3;
		attribute = 4;
	}

	// Allow at most one full pass through the source, including command operands.
	int32_t remaining = data_mask + 1;
	while (remaining > 0)
	{
		uint8_t const value = data[data_address++ & data_mask];
		remaining--;
		if (value == 0)
			return;

		if (value == 0x01)
		{
			if (remaining < 1)
				break;
			remaining--;
			mailbox_out(attribute, data[data_address++ & data_mask]);
		}
		else if (value == 0x02)
		{
			if (remaining < 2)
				break;
			remaining -= 2;
			mailbox_out(position_low, data[data_address++ & data_mask]);
			mailbox_out(position_high, data[data_address++ & data_mask]);
		}
		else
		{
			uint16_t position = (uint16_t(m_mailbox[position_high]) << 8) | m_mailbox[position_low];
			vram_page_w(position & 0x0fff, value);
			vram_page_w((position + 1) & 0x0fff, m_mailbox[attribute]);
			position = (position & ~0x007f) | ((position + 2) & 0x007f);
			mailbox_out(position_low, position & 0xff);
			mailbox_out(position_high, position >> 8);
		}
	}
	logerror("%s: Invalid text stream (missing terminator or truncated command)\n", machine().describe_context());
}

void bkungfu_mcu_device::draw_credits_continue()
{
	if (!m_running)
		return;

	uint16_t const position = (uint16_t(m_mailbox[3]) << 8) | m_mailbox[2];
	uint8_t const attribute = m_mailbox[4];
	vram_page_w(position & 0x0fff, (m_mailbox[1] >> 4) | 0x30);
	vram_page_w((position + 1) & 0x0fff, attribute);
	vram_page_w((position + 2) & 0x0fff, (m_mailbox[1] & 0x0f) | 0x30);
	vram_page_w((position + 3) & 0x0fff, attribute);
}

TIMER_CALLBACK_MEMBER(bkungfu_mcu_device::clear_tilemap_next)
{
	vram_page_w(m_clear_position, m_mailbox[2]);
	vram_page_w(m_clear_position + 1, m_mailbox[1]);
	m_clear_position += 2;

	if (m_clear_position < 0x1000)
	{
		m_clear_timer->adjust(attotime::from_usec(CLEAR_TILEMAP_STEP_USEC));
	}
	else
	{
		m_clear_timer->adjust(attotime::never);
		complete(0);
		clear();
	}
}

void bkungfu_mcu_device::clear_tilemap()
{
	if (!m_running)
		return;

	m_clear_position = 0;
	m_clear_timer->adjust(attotime::from_usec(CLEAR_TILEMAP_STEP_USEC));
}

void bkungfu_mcu_device::execute_slot(uint8_t slot)
{
	uint8_t const trigger = m_mailbox[slot];
	uint8_t const p1 = m_mailbox[slot + 1];
	uint8_t const p2 = m_mailbox[slot + 2];
	uint8_t const p3 = m_mailbox[slot + 3];
	switch (slot)
	{
	case 0x10:
		m_p1score = (uint32_t(p1) << 16) | (uint32_t(p2) << 8) | p3;
		break;
	case 0x14:
		m_p2score = (uint32_t(p1) << 16) | (uint32_t(p2) << 8) | p3;
		break;
	case 0x18:
		m_topscore = (uint32_t(p1) << 16) | (uint32_t(p2) << 8) | p3;
		break;
	case 0x1c:
		m_timer = (uint16_t(p1) << 8) | p2;
		break;
	case 0x20:
		m_floorcount = p1;
		m_floorcount_state = trigger;
		break;
	case 0x24:
		m_lives = p1;
		break;
	case 0x28:
		m_player_energy = p1;
		break;
	case 0x2c:
		m_boss_energy = p1;
		break;
	default:
		return;
	}
	m_valid |= uint8_t(1U << ((slot - 0x10) >> 2));
	update_slot(slot);
	complete(slot);
}

u8 bkungfu_mcu_device::mailbox_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
		logerror("%s: mailbox_r %04x\n", machine().describe_context(), offset);

	return m_mailbox[offset & m_mailbox_mask];
}

void bkungfu_mcu_device::mailbox_from_main_w(offs_t offset, uint8_t data)
{
	if (offset < 0x800)
		mailbox_w(offset, data);

	if (offset == 0x00)
		command_w(data);
}

void bkungfu_mcu_device::mailbox_w(offs_t offset, uint8_t data)
{
	if (offset >= std::size(m_mailbox))
		return;

	m_mailbox[offset] = data;
	if (m_running && offset >= 0x10 && offset < 0x30 && !(offset & 3))
		execute_slot(offset);
}

uint8_t bkungfu_mcu_device::decode_payload(uint16_t address) const
{
	uint8_t const value = decrypt_data(address);
	uint8_t const sum = uint8_t((address & 0xff) + (address >> 8));
	if (sum & 1)
		return uint8_t(0x60 - value);

	uint8_t const base = (value & 0x20) ? 0xa0 : 0x60;
	return uint8_t(base - value - ((value & 1) ? 0 : 2));
}

uint16_t bkungfu_mcu_device::decode_payload_word(uint16_t address) const
{
	return decode_payload(address) | (uint16_t(decode_payload(address + 1)) << 8);
}

void bkungfu_mcu_device::draw_object(uint8_t id)
{
	if (id < 0x80 || id > 0x90)
		return;

	uint16_t const recaddr = read_data(0x100 + 2 * (id - 0x80)) | (uint16_t(read_data(0x100 + 2 * (id - 0x80) + 1)) << 8);
	if (recaddr == 0 || recaddr >= 0x8000 - 5)
		return;

	uint8_t const width = read_data(recaddr);
	uint16_t const pos = (read_data(recaddr + 1) | (uint16_t(read_data(recaddr + 2)) << 8)) & 0xfff;
	uint16_t dataptr = read_data(recaddr + 3) | (uint16_t(read_data(recaddr + 4)) << 8);
	if (width == 0 || width > 0x20 || dataptr >= 0x8000)
		return;

	uint8_t attrs[512], tiles[512];
	int count = 0;
	uint8_t attr = 0;
	while (dataptr < 0x8000 && count < 512)
	{
		uint16_t const address = dataptr;
		uint8_t const value = decrypt_data(dataptr++);
		if (value == 0x5f)
		{
			if (dataptr >= 0x8000)
				break;
			attr = decode_payload(dataptr++);
			continue;
		}
		if (value == 0x5e || value == 0x60)
			break;
		tiles[count] = decode_payload(address);
		attrs[count] = attr;
		count++;
	}

	for (int cell = 0; cell < count; cell++)
	{
		int const column = cell % width;
		int const row = cell / width;
		uint16_t const destination = (pos + row * 0x80 + column * 2) & 0xfff;
		vram_page_w(destination, tiles[cell]);
		vram_page_w(destination + 1, attrs[cell]);
	}
}

void bkungfu_mcu_device::store_level_tilemap_data()
{
	m_leveldraw_row = 0;
	m_leveldraw_column = 0;
	while (m_leveldraw_column < TILEMAP_COLS / 4)	// 4 tiles generated each call below
	{
		draw_level_strip(m_leveldraw_column, m_leveldraw_row);
		if (++m_leveldraw_row == TILEMAP_ROWS)
		{
			m_leveldraw_row = 0;
			m_leveldraw_column++;
		}
	}
}

void bkungfu_mcu_device::write_data_to_tilemap(int column, int row)
{
	int const offset = ((row + 6) * 256 + column * DRAW_TILEMAP_COLS) * 2;
	for (int x = 0; x < DRAW_TILEMAP_COLS; x++)
	{
		m_tilemap_ram_w(offset + x * 2,     m_tilemap_data[offset + x * 2]);
		m_tilemap_ram_w(offset + x * 2 + 1, m_tilemap_data[offset + x * 2 + 1]);
	}
}

void bkungfu_mcu_device::draw_level_column_row(int column, int row, uint8_t tile, uint8_t attr)
{
	int const offset = ((row + 6) * 256 + column * 4) * 2;
	for (int x = 0; x < 4; x++)
	{
		// Store to tilemap data rather than immediately to tilemap ram write handler
		m_tilemap_data[offset + x * 2] = tile;
		m_tilemap_data[offset + x * 2 + 1] = attr;
	}
}

void bkungfu_mcu_device::draw_level_strip(int column, int row)
{
	draw_level_column_row(column, row, 0x05, 0x19);
	int const source_entry = (column & ~1) + ((row >= 10) ? 1 : 0);
	int const source_row = (row < 10)
		? row + ((column & 1) ? 10 : 0)
		: row - 10 + ((column & 1) ? 16 : 0);
	uint16_t const table = 0x200 + ((m_leveldraw_number & 0x0f) << 1);
	uint16_t const block = read_data(table) | (uint16_t(read_data(table + 1)) << 8);
	uint16_t const entry = block + source_entry * 2;
	if (block < 0x153d || entry >= 0x8000 - 1)
		return;

	uint16_t const record = decode_payload_word(entry);
	if (record < 0x1aed || record >= 0x8000 - 8)
		return;

	uint8_t tiles[4][64];
	uint8_t attrs[4][64];
	int count = -1;
	for (int stream = 0; stream < 4; stream++)
	{
		uint16_t dataptr = decode_payload_word(record + stream * 2);
		if (dataptr < 0x2349 || dataptr >= 0x8000)
			return;

		uint8_t attr = 0;
		int streamcount = 0;
		while (dataptr < 0x8000 && streamcount < 64)
		{
			uint8_t const value = decode_payload(dataptr++);
			if (value == 0x00)
				break;
			if (value == 0x01)
			{
				if (dataptr >= 0x8000)
					return;
				attr = decode_payload(dataptr++);
				continue;
			}
			tiles[stream][streamcount] = value;
			attrs[stream][streamcount] = attr;
			streamcount++;
		}

		if (count < 0)
			count = streamcount;
		else if (count != streamcount)
			return;
	}

	int const expected_count = (source_entry & 1) ? 32 : 20;
	if (count != expected_count)
		return;

	int const halfheight = count / 2;
	int const band = source_row / halfheight;
	int const bandrow = source_row % halfheight;
	int const offset = ((row + 6) * 256 + column * 4) * 2;
	for (int x = 0; x < 4; x++)
	{
		int const stream = band * 2 + x / 2;
		int const index = bandrow * 2 + x % 2;
		// Store to tilemap data rather than immediately to tilemap ram write handler
		m_tilemap_data[offset + x * 2] = tiles[stream][index];
		m_tilemap_data[offset + x * 2 + 1] = attrs[stream][index];
	}
}

TIMER_CALLBACK_MEMBER(bkungfu_mcu_device::leveldraw_next)
{
	// Copy current row & column from tilemap data to tilemap ram write handler
	write_data_to_tilemap(m_leveldraw_column, m_leveldraw_row);

	if (++m_leveldraw_row == TILEMAP_ROWS)
	{
		m_leveldraw_row = 0;
		m_leveldraw_column++;
	}

	if (m_leveldraw_column < TILEMAP_COLS / DRAW_TILEMAP_COLS)
		m_leveldraw_timer->adjust(attotime::from_usec(LEVEL_DRAW_STEP_USEC * DRAW_TILEMAP_COLS));
	else
		complete(0);
}

void bkungfu_mcu_device::command_w(uint8_t command)
{
	int start_col = START_DRAW_COL / DRAW_TILEMAP_COLS;
	switch (command)
	{
	// Begin level drawing, cpu will poll for 0xfe completion status before drawing sprites and continuing on
	case 0x01:
		m_leveldraw_number = m_mailbox[1];

		// Write entire level tilemap data to preserve existing decoding logic
		store_level_tilemap_data();

		// Use timer to copy from tilemap data to tilemap ram write handler at starting column
		m_leveldraw_row = 0;
		m_leveldraw_column = start_col;
		m_leveldraw_timer->adjust(attotime::zero);
		break;

	// Called after 0x01 completes, but cpu doesn't read any response from mcu so behavior unknown
	case 0x02:
		// Copy the remaining tilemap data to tilemap ram write handler
		m_leveldraw_row = 0;
		m_leveldraw_column = 0;
		while (m_leveldraw_column < start_col)
		{
			write_data_to_tilemap(m_leveldraw_column, m_leveldraw_row);
			if (++m_leveldraw_row == TILEMAP_ROWS)
			{
				m_leveldraw_row = 0;
				m_leveldraw_column++;
			}
		}
		break;

	case 0x05:
		// Observed after command 0x0f for later-stage animation objects.
		// Its additional effect, if any, is not known yet.
		complete(0);
		break;

	case 0x08:
		clear_tilemap();
		break;

	case 0x0a:
	{
		uint16_t stream = m_data_rom[0x140] | (uint16_t(m_data_rom[0x141]) << 8);
		uint16_t position = 0;
		uint8_t attribute = 0;
		int32_t remaining = m_data_rom_mask + 1;
		bool terminated = false;
		while (remaining > 0)
		{
			uint8_t const value = read_data(stream++);
			remaining--;
			if (value == 0x00)
			{
				terminated = true;
				break;
			}
			if (value == 0x01)
			{
				if (remaining < 1)
					break;
				remaining--;
				attribute = read_data(stream++);
				continue;
			}
			if (value == 0x02)
			{
				if (remaining < 2)
					break;
				remaining -= 2;
				uint8_t const low = read_data(stream++);
				uint8_t const high = read_data(stream++);
				position = low | (uint16_t(high) << 8);
				continue;
			}
			vram_page_w(position & 0x0fff, value);
			vram_page_w((position + 1) & 0x0fff, attribute);
			position = (position & ~0x007f) | ((position + 2) & 0x007f);
		}
		if (!terminated)
		{
			logerror("%s: Invalid initialization stream (missing terminator or truncated command)\n", machine().describe_context());
			complete(0);
			break;
		}

		m_initialized = true;
		for (uint8_t slot = 0x10; slot <= 0x2c; slot += 4)
		{
			if (m_valid & (1U << ((slot - 0x10) >> 2)))
				update_slot(slot);
		}
		complete(0);
		break;
	}

	case 0x0c:
		draw_text(0, true);
		complete(0);
		break;

	case 0x0d:
	case 0x14:
		draw_text(uint16_t(m_mailbox[1]) << 1, false);
		complete(0);
		break;

	case 0x0f:
		draw_object(m_mailbox[1]);
		complete(0);
		break;

	case 0x10:
		draw_credits_continue();
		complete(0);
		break;

	case 0xfe:
		m_running = true;
		for (uint8_t slot = 0x10; slot <= 0x2c; slot += 4)
			complete(slot);
		complete(0x102);
		complete(0x106);
		complete(0x118);
		complete(0x11c);
		complete(0);
		break;
	}
}
