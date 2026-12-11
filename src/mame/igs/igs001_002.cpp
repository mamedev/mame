// license:BSD-3-Clause
// copyright-holders:David Haywood, Mirko Buffoni
/***************************************************************************

    IGS001 (AMT001) + IGS002 video, the IGS033 single-chip replacement
    and the IGS009 (video and I/O)

    Two QFP80 custom chips, always found together. AMT001 is the same chip
    as IGS001 (the same PCB has either). There is no documentation and
    which of the two chips does what is unknown, so they are emulated as a
    single device. Everything below is derived from the games.

    Text layer
    - 8x8 tiles, 64x32 map, pen 0 transparent, drawn over the reels
    - tile RAM (0x800 bytes): tile number bits 0-7
    - colour RAM (0x800 bytes): tile number bits 8-12, bits 13-15 select
      the colour (palette entries 0x40-0x7f of each 0x80 block)
    - other boards split the entry differently (14-bit tile number, or a
      different colour mapping with 4bpp tiles): the driver supplies the
      split with a callback. It looks like board wiring: on the 6bpp boards
      the 14-bit split always comes with 27C020 text ROMs and the 13-bit
      one with 27C010s, and iqblock and grndtour (13 and 14 bits) write
      the same values to the same ports, so no register selects it

    Reels
    - three 64x8 maps of 8x32 tiles (0x200 bytes each), drawn opaque
    - the tile number is the RAM byte plus 0x100 * ((column + 1) & 3), so
      four columns in a row show the four quarters of a 32x32 symbol;
      boards with small ROMs just don't decode the extra bits
    - a scroll RAM (0x40 bytes per reel) holds the Y scroll of each column
    - a select RAM holds, for each screen line, which reel is shown there
      (3 or more: none)
    - the RAM has room for a fourth reel (tile RAM 0x600-0x7ff, scroll
      0xc0-0xff), the games fill it but never select it

    IGS033
    Single chip found instead of the IGS001 + IGS002 pair on later boards
    (jinhulu2101is and huahuas2a, same games as IGS001 + IGS002 boards)
    and on the IGS027A boards (igs_m027_033vid.cpp). Known to match the
    pair, from the games' code and from running them:
    - text layer RAM at the same relative addresses (0x7000 / 0x7800)
    - palette RAM at the same relative addresses as the 4bpp boards
      (0x2000 / 0x3000, 0x100 entries)
    - same text layer entry format as the 4bpp IGS001 + IGS002 boards
    - jinhulu2101is and huahuas2a run the same code as the IGS001 + IGS002
      sets of the same games
    Assumed: the reels, their scroll and the line select. None of the
    known IGS033 games writes to those areas, so nothing tells whether the
    chip has them.

    IGS009
    Same layers and same tile / colour rules, with a different geometry.
    Known from the games' code and from running them (Jingle Bell exists
    on both IGS001 + IGS002 and IGS009 boards):
    - the maps are 128 tiles wide in RAM (only 64 are visible, the games
      never write the other half): text RAM 0x1000 bytes, 0x400 per reel,
      0x80 scroll bytes per reel
    - the reel scroll is in units of 2 lines: the same game writes 0x24,
      0x28, 0x2c here and 0x48, 0x50, 0x58 on IGS001 + IGS002
    - each reel select entry covers 2 lines: the games write 0x80 entries
      instead of 0x100, with the same bands
    Like the other boards the games select a fourth reel only in a band
    covered by the text layer, so whether it exists is unknown either.
    The Romtec gp98 board does the same in an FPGA, with the reel tiles
    in a different order in the ROMs.

    IGS009 I/O
    The games also drive an I/O block with the same registers as the
    IGS003: the CPU writes an index, then reads or writes the data port.

    index  read        write
    00-02  port A-C    port A-C output latch
    03-05  -           port A-C direction (1 = input)

    Known from the games' code and from running them:
    - every game sets the directions at boot, then reads the DIP switches
      on port A after selecting one bank (active low) on port B
    - jinhuang2 and xjinhuang also bit-bang a 93C66 serial EEPROM on port
      C (bit 3 CS, bit 2 DI, bit 1 CLK, bit 0 DO)
    That I/O is inside the IGS009 is deduced from the boards: the Jingle
    Bell, animalhjb and spk102u boards have no IGS003 and read the DIP
    switches through it, and jinhuang2 has a real IGS003e mapped at
    another address besides this block. The gp98 FPGA and the xjinhuang
    Altera CPLD replace it together with the video.

    The graphics are decoded by the driver: gfx entry 0 must be the text
    layer tiles and gfx entry 1 the reel tiles (boards without reel ROMs
    can leave it out). The palette RAM is on the board.

    TODO:
    - is there a fourth reel? (IGS001 + IGS002: selecting it shows garbage
      in spec8way, so probably not)
    - does the IGS033 have the reels?
    - IGS009 I/O: what reading a port returns on bits set as outputs, and
      whether the other IGS003 indices (protection, tables) exist

***************************************************************************/

#include "emu.h"

#include "igs001_002.h"


DEFINE_DEVICE_TYPE(IGS001_002, igs001_002_device, "igs001_002", "IGS001 + IGS002 video custom")
DEFINE_DEVICE_TYPE(IGS033,     igs033_device,     "igs033",     "IGS033 video custom")
DEFINE_DEVICE_TYPE(IGS009,     igs009_device,     "igs009",     "IGS009 video and I/O custom")


igs001_002_device::igs001_002_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: igs001_002_device(mconfig, IGS001_002, tag, owner, clock, 64, 0, 0)
{
}

igs001_002_device::igs001_002_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock, u8 columns, u8 scroll_shift, u8 select_shift)
	: device_t(mconfig, type, tag, owner, clock)
	, m_columns(columns)
	, m_scroll_shift(scroll_shift)
	, m_select_shift(select_shift)
	, m_gfxdecode(*this, finder_base::DUMMY_TAG)
	, m_fg_tile_ram(*this, "fg_tile_ram", 32 * columns, ENDIANNESS_LITTLE)
	, m_fg_color_ram(*this, "fg_color_ram", 32 * columns, ENDIANNESS_LITTLE)
	, m_reel_ram(*this, "reel_ram", 8 * columns * REEL_BLOCKS, ENDIANNESS_LITTLE)
	, m_reel_scroll(*this, "reel_scroll", columns * REEL_BLOCKS, ENDIANNESS_LITTLE)
	, m_reel_select(*this, "reel_select", 0x200, ENDIANNESS_LITTLE)
	, m_fg_tile_cb(*this)
	, m_reel_tile_cb(*this)
	, m_fg_tilemap(nullptr)
	, m_reel_tilemap{ }
{
}


igs033_device::igs033_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: igs001_002_device(mconfig, IGS033, tag, owner, clock, 64, 0, 0)
{
}


igs009_device::igs009_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: igs001_002_device(mconfig, IGS009, tag, owner, clock, 128, 1, 1)
	, m_in_port_cb(*this, 0xff)
	, m_out_port_cb(*this)
	, m_io_index(0)
	, m_port_latch{ 0, 0, 0 }
	, m_port_dir{ 0xff, 0xff, 0xff }
{
}


void igs001_002_device::device_start()
{
	if (!m_gfxdecode->started())
		throw device_missing_dependencies();

	m_fg_tile_cb.resolve();
	m_reel_tile_cb.resolve();

	m_fg_tilemap = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(igs001_002_device::get_fg_tile_info)), TILEMAP_SCAN_ROWS, 8, 8, m_columns, 32);
	m_fg_tilemap->set_transparent_pen(0);

	if (m_gfxdecode->gfx(1))
	{
		tilemap_get_info_delegate const reel_info[REELS] = {
				tilemap_get_info_delegate(*this, FUNC(igs001_002_device::get_reel_tile_info<0>)),
				tilemap_get_info_delegate(*this, FUNC(igs001_002_device::get_reel_tile_info<1>)),
				tilemap_get_info_delegate(*this, FUNC(igs001_002_device::get_reel_tile_info<2>)) };

		for (u8 reel = 0; reel < REELS; reel++)
		{
			m_reel_tilemap[reel] = &machine().tilemap().create(*m_gfxdecode, reel_info[reel], TILEMAP_SCAN_ROWS, 8, 32, m_columns, 8);
			m_reel_tilemap[reel]->set_scroll_cols(m_columns);
		}
	}
}


TILE_GET_INFO_MEMBER(igs001_002_device::get_fg_tile_info)
{
	u16 const data = m_fg_tile_ram[tile_index] | (m_fg_color_ram[tile_index] << 8);
	u32 code = data & 0x1fff;
	u32 color = ((data >> 13) << 1) | 1;

	if (!m_fg_tile_cb.isnull())
		m_fg_tile_cb(data, code, color);

	tileinfo.set(0, code, color, 0);
}

template <u8 Reel>
TILE_GET_INFO_MEMBER(igs001_002_device::get_reel_tile_info)
{
	u8 const data = m_reel_ram[Reel * 8 * m_columns + tile_index];
	u8 const column = tile_index % m_columns;
	u32 code = data + (((column + 1) & 3) << 8);
	u32 color = 0;

	if (!m_reel_tile_cb.isnull())
		m_reel_tile_cb(data, column, code, color);

	tileinfo.set(1, code, color, 0);
}


void igs001_002_device::fg_tile_w(offs_t offset, u8 data)
{
	m_fg_tile_ram[offset] = data;
	m_fg_tilemap->mark_tile_dirty(offset);
}

void igs001_002_device::fg_color_w(offs_t offset, u8 data)
{
	m_fg_color_ram[offset] = data;
	m_fg_tilemap->mark_tile_dirty(offset);
}

void igs001_002_device::reel_ram_w(offs_t offset, u8 data)
{
	m_reel_ram[offset] = data;

	u32 const reel = offset / (8 * m_columns);

	if ((reel < REELS) && m_reel_tilemap[reel])
		m_reel_tilemap[reel]->mark_tile_dirty(offset % (8 * m_columns));
}


void igs001_002_device::draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	if (!m_reel_tilemap[0])
		return;

	for (u8 reel = 0; reel < REELS; reel++)
	{
		for (u32 col = 0; col < m_columns; col++)
			m_reel_tilemap[reel]->set_scrolly(col, m_reel_scroll[reel * m_columns + col] << m_scroll_shift);
	}

	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		u8 const reel = m_reel_select[y >> m_select_shift];

		if (reel < REELS)
			m_reel_tilemap[reel]->draw(screen, bitmap, rectangle(cliprect.left(), cliprect.right(), y, y), 0, 0);
	}
}

void igs001_002_device::draw_fg(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, u32 flags)
{
	m_fg_tilemap->draw(screen, bitmap, cliprect, flags, 0);
}


void igs009_device::device_start()
{
	igs001_002_device::device_start();

	save_item(NAME(m_io_index));
	save_item(NAME(m_port_latch));
	save_item(NAME(m_port_dir));
}

void igs009_device::device_reset()
{
	// all games set the directions at boot, all inputs is a guess
	m_io_index = 0;

	for (u8 port = 0; port < 3; port++)
	{
		m_port_latch[port] = 0;
		m_port_dir[port] = 0xff;
	}
}


void igs009_device::port_w(u8 port, u8 data)
{
	m_port_latch[port] = data;

	if (u8(~m_port_dir[port]))
		m_out_port_cb[port](0, data, u8(~m_port_dir[port]));
}

void igs009_device::dir_w(u8 port, u8 data)
{
	m_port_dir[port] = data;

	if (u8(~data))
		m_out_port_cb[port](0, m_port_latch[port], u8(~data));
}

u8 igs009_device::io_data_r()
{
	// TODO: what bits set as outputs read back as is unknown, the input callback is read for all bits
	if (m_io_index < 0x03)
		return m_in_port_cb[m_io_index]();

	if (!machine().side_effects_disabled())
		logerror("%s: I/O read with unknown index %02x\n", machine().describe_context(), m_io_index);

	return 0xff;
}

void igs009_device::io_data_w(u8 data)
{
	if (m_io_index < 0x03)
		port_w(m_io_index, data);
	else if (m_io_index < 0x06)
		dir_w(m_io_index - 0x03, data);
	else
		logerror("%s: I/O write %02x with unknown index %02x\n", machine().describe_context(), data, m_io_index);
}
