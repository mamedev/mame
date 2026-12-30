// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*************************************************************************

    Driver for Midway Zeus games

**************************************************************************/

#include "emu.h"
#include "midzeus.h"

#include "input.h" // for video debug keys
#include "endianness.h"

#include <algorithm>
#include <bit>


#define LOG_ZEUS    (1U << 1)
#define LOG_PTR     (1U << 2)
#define LOG_REGS    (1U << 3)
#define LOG_CMD     (1U << 4)
#define LOG_MODEL   (1U << 5)
#define LOG_QUAD    (1U << 6)
#define LOG_FIFO    (1U << 7)
#define LOG_WAVE    (1U << 8)

#define LOG_ALL     (LOG_ZEUS | LOG_PTR | LOG_REGS | LOG_CMD | LOG_MODEL | LOG_QUAD | LOG_FIFO | LOG_WAVE)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGZEUS(...)   LOGMASKED(LOG_ZEUS, __VA_ARGS__)
#define LOGPTR(...)    LOGMASKED(LOG_PTR, __VA_ARGS__)
#define LOGREGS(...)   LOGMASKED(LOG_REGS, __VA_ARGS__)
#define LOGCMD(...)    LOGMASKED(LOG_CMD, __VA_ARGS__)
#define LOGMODEL(...)  LOGMASKED(LOG_MODEL, __VA_ARGS__)
#define LOGQUAD(...)   LOGMASKED(LOG_QUAD, __VA_ARGS__)
#define LOGFIFO(...)   LOGMASKED(LOG_FIFO, __VA_ARGS__)
#define LOGWAVE(...)   LOGMASKED(LOG_WAVE, __VA_ARGS__)


/*************************************
 *
 *  Constants
 *
 *************************************/

#define DUMP_WAVE_RAM       0

// turn on for hardcoded video debugging inputs
static constexpr bool DEBUG_KEYS = false;

static constexpr uint32_t WAVERAM0_WIDTH  = 512;
static constexpr uint32_t WAVERAM0_HEIGHT = 2048;

static constexpr uint32_t WAVERAM1_WIDTH  = 512;
static constexpr uint32_t WAVERAM1_HEIGHT = 512;

// registers 0x6c and 0x6e hold powers of two with this added
static constexpr int SCALE_BIAS = 34;

// factors of the blend mode's steps; any other value means none
static constexpr uint8_t BLEND_ALPHA    = 0x08;
static constexpr uint8_t BLEND_ALPHA2   = 0x09;
static constexpr uint8_t BLEND_LIGHT    = 0x0b;
static constexpr uint8_t BLEND_FOG      = 0x1d;


/*************************************
 *
 *  Function prototypes
 *
 *************************************/

static inline uint8_t get_texel(const void *waveram, uint32_t base, int32_t y, uint32_t x, uint32_t width, uint8_t type, uint8_t shift);


/*************************************
 *
 *  Macros
 *
 *************************************/

#define WAVERAM_BLOCK0(blocknum)                ((void *)((uint8_t *)m_waveram[0].get() + 8 * (blocknum)))
#define WAVERAM_BLOCK1(blocknum)                ((void *)((uint8_t *)m_waveram[1].get() + 8 * (blocknum)))

#define WAVERAM_PTR8(base, bytenum)             ((uint8_t *)(base) + BYTE4_XOR_LE(bytenum))
#define WAVERAM_READ8(base, bytenum)            (*WAVERAM_PTR8(base, bytenum))
#define WAVERAM_WRITE8(base, bytenum, data)     do { *WAVERAM_PTR8(base, bytenum) = (data); } while (0)

#define WAVERAM_PTR16(base, wordnum)            ((uint16_t *)(base) + BYTE_XOR_LE(wordnum))
#define WAVERAM_READ16(base, wordnum)           (*WAVERAM_PTR16(base, wordnum))
#define WAVERAM_WRITE16(base, wordnum, data)    do { *WAVERAM_PTR16(base, wordnum) = (data); } while (0)

#define WAVERAM_PTR32(base, dwordnum)           ((uint32_t *)(base) + (dwordnum))
#define WAVERAM_READ32(base, dwordnum)          (*WAVERAM_PTR32(base, dwordnum))
#define WAVERAM_WRITE32(base, dwordnum, data)   do { *WAVERAM_PTR32(base, dwordnum) = (data); } while (0)

#define PIXYX_TO_WORDNUM(y, x)                  (((y) << 10) | (((x) & 0x1fe) << 1) | ((x) & 1))
#define DEPTHYX_TO_WORDNUM(y, x)                (PIXYX_TO_WORDNUM(y, x) | 2)

#define WAVERAM_PTRPIX(base, y, x)              WAVERAM_PTR16(base, PIXYX_TO_WORDNUM(y, x))
#define WAVERAM_READPIX(base, y, x)             (*WAVERAM_PTRPIX(base, y, x))
#define WAVERAM_WRITEPIX(base, y, x, color)     do { *WAVERAM_PTRPIX(base, y, x) = (color);  } while (0)

#define WAVERAM_PTRDEPTH(base, y, x)            WAVERAM_PTR16(base, DEPTHYX_TO_WORDNUM(y, x))
#define WAVERAM_READDEPTH(base, y, x)           (*WAVERAM_PTRDEPTH(base, y, x))
#define WAVERAM_WRITEDEPTH(base, y, x, color)   do { *WAVERAM_PTRDEPTH(base, y, x) = (color);  } while (0)



/*************************************
 *
 *  Inlines for block addressing
 *
 *************************************/

inline void *midzeus_state::waveram0_ptr_from_block_addr(uint32_t addr)
{
	uint32_t const blocknum = (addr % WAVERAM0_WIDTH) + ((addr >> 12) % WAVERAM0_HEIGHT) * WAVERAM0_WIDTH;
	return WAVERAM_BLOCK0(blocknum);
}

inline void *midzeus_state::waveram0_ptr_from_expanded_addr(uint32_t addr)
{
	uint32_t const blocknum = (addr % WAVERAM0_WIDTH) + ((addr >> 16) % WAVERAM0_HEIGHT) * WAVERAM0_WIDTH;
	return WAVERAM_BLOCK0(blocknum);
}

inline void *midzeus_state::waveram1_ptr_from_expanded_addr(uint32_t addr)
{
	uint32_t const blocknum = (addr % WAVERAM1_WIDTH) + ((addr >> 16) % WAVERAM1_HEIGHT) * WAVERAM1_WIDTH;
	return WAVERAM_BLOCK1(blocknum);
}


/*************************************
 *
 *  Inlines for texel accesses
 *
 *************************************/

// type 1 has blocks of 4x2 bytes, type 2 of 2x4 bytes
// shift: 0 = 8 bits per texel, 1 = 4 bits, 2 = 2 bits
// y can be negative; the address wraps at the end of the wave RAM
static inline uint8_t get_texel(const void *waveram, uint32_t base, int32_t y, uint32_t x, uint32_t width, uint8_t type, uint8_t shift)
{
	uint32_t const column = x >> shift;
	if (type == 1)
		base += (y >> 1) * (width * 2) + ((column >> 2) << 3) + ((y & 1) << 2) + (column & 3);
	else
		base += (y >> 2) * (width * 4) + ((column >> 1) << 3) + ((y & 3) << 1) + (column & 1);

	uint8_t const data = WAVERAM_READ8(waveram, base % (WAVERAM0_WIDTH * WAVERAM0_HEIGHT * 8));
	return (data >> ((x & ((1 << shift) - 1)) * (8 >> shift))) & ((1 << (8 >> shift)) - 1);
}


/*************************************
 *
 *  Video startup
 *
 *************************************/

midzeus_renderer::midzeus_renderer(midzeus_state &state)
	: poly_manager<int64_t, mz_poly_extra_data, 4>(state.machine()),
		m_state(state)
{
	register_poly_array(m_palettes);
}

void midzeus_state::video_start()
{
	// allocate memory for "wave" RAM
	m_waveram[0] = std::make_unique<uint32_t[]>(WAVERAM0_WIDTH * WAVERAM0_HEIGHT * 8/4);
	m_waveram[1] = std::make_unique<uint32_t[]>(WAVERAM1_WIDTH * WAVERAM1_HEIGHT * 8/4);
	m_green_lsb = std::make_unique<uint8_t[]>(WAVERAM1_WIDTH * WAVERAM1_HEIGHT * 2);

	// initialize polygon engine
	m_poly = std::make_unique<midzeus_renderer>(*this);

	// we need to cleanup on exit
	machine().add_notifier(MACHINE_NOTIFY_EXIT, machine_notify_delegate(&midzeus_state::exit_handler, this));

	m_yoffs = 0;
	m_texel_width = 256;

	// state saving
	save_item(NAME(m_zeus_fifo));
	save_item(NAME(m_zeus_fifo_words));
	save_item(NAME(m_zeus_matrix));
	save_item(NAME(m_zeus_point));
	save_item(NAME(m_zeus_light));
	save_item(NAME(m_zeus_depth_scale));
	save_item(NAME(m_zeus_palette));
	save_item(NAME(m_zeus_clear));
	save_item(NAME(m_zeus_step));
	save_item(NAME(m_zeus_objdata));
	save_item(NAME(m_zeus_cliprect.min_x));
	save_item(NAME(m_zeus_cliprect.max_x));
	save_item(NAME(m_zeus_cliprect.min_y));
	save_item(NAME(m_zeus_cliprect.max_y));
	save_pointer(NAME(m_waveram[0]), WAVERAM0_WIDTH * WAVERAM0_HEIGHT * 8 / sizeof(m_waveram[0][0]));
	save_pointer(NAME(m_waveram[1]), WAVERAM1_WIDTH * WAVERAM1_HEIGHT * 8 / sizeof(m_waveram[1][0]));
	save_pointer(NAME(m_green_lsb), WAVERAM1_WIDTH * WAVERAM1_HEIGHT * 2);
	machine().save().register_presave(save_prepost_delegate(FUNC(midzeus_renderer::before_save), m_poly.get()));
	machine().save().register_postload(save_prepost_delegate(FUNC(midzeus_renderer::after_load), m_poly.get()));
}


void midzeus_state::exit_handler()
{
#if DUMP_WAVE_RAM
	FILE *f = fopen("waveram.dmp", "w");
	int i;

	for (i = 0; i < WAVERAM0_WIDTH * WAVERAM0_HEIGHT; i++)
	{
		if (i % 4 == 0) fprintf(f, "%03X%03X: ", i / WAVERAM0_WIDTH, i % WAVERAM0_WIDTH);
		fprintf(f, " %08X %08X ",
			WAVERAM_READ32(waveram[0], i*2+0),
			WAVERAM_READ32(waveram[0], i*2+1));
		if (i % 4 == 3) fprintf(f, "\n");
	}
	fclose(f);
#endif
}



/*************************************
 *
 *  Video update
 *
 *************************************/

uint32_t midzeus_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	m_poly->wait("VIDEO_UPDATE");

	if (DEBUG_KEYS && machine().input().code_pressed(KEYCODE_V)) // waveram drawing case
	{
		if (machine().input().code_pressed(KEYCODE_DOWN)) m_yoffs += machine().input().code_pressed(KEYCODE_LSHIFT) ? 0x40 : 1;
		if (machine().input().code_pressed(KEYCODE_UP)) m_yoffs -= machine().input().code_pressed(KEYCODE_LSHIFT) ? 0x40 : 1;
		if (machine().input().code_pressed(KEYCODE_LEFT) && m_texel_width > 4) { m_texel_width >>= 1; while (machine().input().code_pressed(KEYCODE_LEFT)) ; }
		if (machine().input().code_pressed(KEYCODE_RIGHT) && m_texel_width < 512) { m_texel_width <<= 1; while (machine().input().code_pressed(KEYCODE_RIGHT)) ; }

		if (m_yoffs < 0) m_yoffs = 0;

		for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
		{
			uint16_t *const dest = &bitmap.pix(y);
			for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
			{
				uint8_t const tex = get_texel(m_waveram[0].get(), m_yoffs * WAVERAM0_WIDTH * 8, y, x, m_texel_width, 1, 0);
				dest[x] = (tex << 8) | tex;
			}
		}

		popmessage("offs = %06X", m_yoffs << 12);
	}
	else // normal update case
	{
		const void *base = waveram1_ptr_from_expanded_addr(m_zeusbase[0xcc]);
		int const xoffs = screen.visible_area().min_x;
		for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
		{
			uint16_t *const dest = &bitmap.pix(y);
			for (int x = cliprect.min_x; x <= cliprect.max_x; x++)
				dest[x] = WAVERAM_READPIX(base, y, x - xoffs) & 0x7fff;
		}
	}


	return 0;
}



/*************************************
 *
 *  Registers 0xb0-0xb6: access to the
 *  wave RAM, one block at a time
 *
 *************************************/

// the data register whose access starts a transfer
offs_t midzeus_state::zeus_port_start() const
{
	return 0xb0 + BIT(m_zeusbase[0xb6], 25, 2) * 2;
}


void midzeus_state::zeus_port_fetch()
{
	const uint32_t *src;

	if (m_zeusbase[0xb6] & 0x80000000)
		src = (const uint32_t *)waveram1_ptr_from_expanded_addr(m_zeusbase[0xb4]);
	else
		src = (const uint32_t *)waveram0_ptr_from_expanded_addr(m_zeusbase[0xb4]);

	m_poly->finish("vram_read");
	m_zeusbase[0xb0] = WAVERAM_READ32(src, 0);
	m_zeusbase[0xb2] = WAVERAM_READ32(src, 1);
}


void midzeus_state::zeus_port_step()
{
	if (m_zeusbase[0xb6] & 0x00020000)
		m_zeusbase[0xb4] += m_zeusbase[0xb6] & 0xffff;
}



/*************************************
 *
 *  Core read handler
 *
 *************************************/

uint32_t midzeus_state::zeus_r(offs_t offset)
{
	bool logit = !machine().side_effects_disabled() && ((offset < 0xb0) || (offset > 0xb7));
	if ((offset & ~7) == 0x50) // see zeus_register16_w
		offset += 0x60;

	// the games write the address once and then read one block after the other
	if (!machine().side_effects_disabled() && (offset == 0xb0 || offset == 0xb2) && offset == zeus_port_start() && BIT(m_zeusbase[0xb6], 16))
	{
		zeus_port_fetch();
		zeus_port_step();
	}

	uint32_t result = m_zeusbase[offset & ~1];

	switch (offset & ~1)
	{
		case 0xf0:
			result = m_screen->hpos();
			logit = false;
			break;

		case 0xf2:
			result = m_screen->vpos();
			logit = false;
			break;

		case 0xf4:
			result = 6;
			if (m_screen->vblank())
				result |= 0x800;
			logit = false;
			break;

		case 0xf6:      // status -- they wait for this & 9 == 0
			// value & $9600 must == $9600 to pass Zeus system test
			result = 0x9600;
			if (m_zeusbase[0xb6] == 0x80040000)
				result |= 1;
			logit = false;
			break;
	}

	if (m_zeusbase[0x80] & 0x00020000)
	{
		// 32-bit mode
		if (offset & 1)
			result >>= 16;
		if (logit)
		{
			if (offset & 1)
				LOGZEUS("%06X:zeus32_r(%02X) = %08X -- unexpected in 32-bit mode\n", m_maincpu->pc(), offset, result);
			else if (offset != 0xe0)
				LOGZEUS("%06X:zeus32_r(%02X) = %08X\n", m_maincpu->pc(), offset, result);
			else
				LOGZEUS("%06X:zeus32_r(%02X) = %08X\n", m_maincpu->pc(), offset, result);
		}
	}
	else
	{
		// 16-bit mode
		if (offset & 1)
			result >>= 16;
		else
			result &= 0xffff;
		if (logit)
			LOGZEUS("%06X:zeus16_r(%02X) = %04X\n", m_maincpu->pc(), offset, result);
	}
	return result;
}



/*************************************
 *
 *  Core write handler
 *
 *************************************/

void midzeus_state::zeus_w(offs_t offset, uint32_t data)
{
	bool logit = m_zeus_enable_logging || ((offset < 0xb0 || offset > 0xb7) && (offset < 0xe0 || offset > 0xe1));

	if (logit)
		LOGZEUS("%06X:zeus_w", m_maincpu->pc());

	if (m_zeusbase[0x80] & 0x00020000)
		zeus_register32_w(offset, data, logit); // 32-bit mode
	else
		zeus_register16_w(offset, data, logit); // 16-bit mode
}



/*************************************
 *
 *  Load a block: palette, microcode,
 *  light table or the address of a
 *  model
 *
 *************************************/

void midzeus_state::zeus_pointer_w(uint32_t which, uint32_t data, bool logit)
{
	const void *const base = waveram0_ptr_from_block_addr(data);
	int const count = (data >> 24) + 1;

	if ((which & 0xc000) == 0x8000)
	{
		if (logit)
			LOGPTR(" -- setptr(objdata)\n");
		m_zeus_objdata = data;
	}
	else if ((which & 0xffff) == 0xc040)
	{
		// four colors per block; a short palette leaves the rest of the old one
		if (logit)
			LOGPTR(" -- load palette\n");
		for (int i = 0; i < std::min<int>(count * 4, std::size(m_zeus_palette)); i++)
			m_zeus_palette[i] = WAVERAM_READ16(base, i);
		m_poly->palette_changed();
	}
	else
	{
		// internal blocks 0x80-0xff hold the microcode and the light table; the CPU sees them as registers 0x200-0x3ff
		if (logit)
			LOGPTR(" -- load(%06X)\n", which & 0xffffff);
		for (int src = 0, dest = which & 0xff; dest >= 0x80 && dest < 0x100 && src < count; src++, dest++)
		{
			m_zeusbase[dest * 4 + 0] = WAVERAM_READ32(base, src * 2 + 0);
			m_zeusbase[dest * 4 + 2] = WAVERAM_READ32(base, src * 2 + 1);
		}
	}

	if (logit)
		log_waveram(data);
}



/*************************************
 *
 *  Handle register writes
 *
 *************************************/

void midzeus_state::zeus_register16_w(offs_t offset, uint16_t data, bool logit)
{
	// FIFO commands and microcode can only reach registers 0x00-0x7f, so they see 0xb0-0xb7 as 0x50-0x57
	if ((offset & ~7) == 0x50)
		offset += 0x60;

	// writes to register $CC need to force a partial update
	if ((offset & ~1) == 0xcc)
		m_screen->update_partial(m_screen->vpos());

	// write to high part on odd addresses
	if (offset & 1)
		m_zeusbase[offset & ~1] = (m_zeusbase[offset & ~1] & 0x0000ffff) | (data << 16);

	// write to low part on event addresses
	else
		m_zeusbase[offset & ~1] = (m_zeusbase[offset & ~1] & 0xffff0000) | (data & 0xffff);

	// log appropriately
	if (logit)
		LOGREGS("(%02X) = %04X [%08X]\n", offset, data & 0xffff, m_zeusbase[offset & ~1]);

	// handle the update
	if ((offset & 1) == 0)
		zeus_register_update(offset);
}


void midzeus_state::zeus_register32_w(offs_t offset, uint32_t data, bool logit)
{
	if ((offset & ~7) == 0x50) // see zeus_register16_w
		offset += 0x60;

	// writes to register $CC need to force a partial update
	if ((offset & ~1) == 0xcc)
		m_screen->update_partial(m_screen->vpos());

	// always write to low word?
	m_zeusbase[offset & ~1] = data;

	// log appropriately
	if (logit)
	{
		if (offset & 1)
			LOGREGS("(%02X) = %08X -- unexpected in 32-bit mode\n", offset, data);
		else if (offset != 0xe0)
			LOGREGS("(%02X) = %08X\n", offset, data);
		else
			LOGREGS("(%02X) = %08X\n", offset, data);
	}

	// handle the update
	if ((offset & 1) == 0)
		zeus_register_update(offset);
}



/*************************************
 *
 *  Update state after a register write
 *
 *************************************/

void midzeus_state::zeus_register_update(offs_t offset)
{
	// handle the writes; only trigger on low accesses
	switch (offset)
	{
		case 0x48:
			// right end (exclusive) and last line of the area that is drawn to
			m_zeus_cliprect.set(0, std::min<int>(m_zeusbase[0x48] & 0xffff, WAVERAM1_WIDTH) - 1, 0, std::min<int>(m_zeusbase[0x48] >> 16, WAVERAM1_HEIGHT - 1));
			break;

		case 0x58:
			// block load started by the CPU: mk4 brings in its first microcode this way
			zeus_pointer_w(m_zeusbase[0x5a], m_zeusbase[0x58], false);
			break;

		case 0x5c:
			m_poly->blend_mode_changed();
			break;

		case 0x60:
			// draw the quad that is in the registers: mk4 and invasn only fill the screen this way
			if (m_zeusbase[0x60] & 1)
				m_poly->zeus_fill_screen();
			break;

		case 0x70:
		case 0x72:
		case 0x74:
			// the 16-bit value goes to both halves
			m_zeus_point[(offset - 0x70) / 2] = (m_zeusbase[offset] & 0xffff) * 0x10001;
			break;

		case 0x80:
			/* this bit enables the "FIFO empty" IRQ; since our virtual FIFO is always empty,
			    we simply assert immediately if this is enabled. invasn needs this for proper
			    operations */
			if (m_zeusbase[0x80] & 0x02000000)
				m_maincpu->set_input_line(2, ASSERT_LINE);
			else
				m_maincpu->set_input_line(2, CLEAR_LINE);
			break;

		case 0x8e:
			// this command loads the color register of the memory chips, which a clear writes
			if (m_zeusbase[0x8e] == 0x0207f440)
			{
				m_zeus_clear[0] = m_zeusbase[0xb0];
				m_zeus_clear[1] = m_zeusbase[0xb2];
			}
			break;

		case 0xb0:
		case 0xb2:
			if ((m_zeusbase[0xb6] >> 16) != 0)
			{
				if (offset == zeus_port_start())
				{
					void *dest;

					m_poly->finish("vram_write");
					if (m_zeusbase[0xb6] & 0x80000000)
						dest = waveram1_ptr_from_expanded_addr(m_zeusbase[0xb4]);
					else
						dest = waveram0_ptr_from_expanded_addr(m_zeusbase[0xb4]);

					if (m_zeusbase[0xb6] & 0x00100000)
						WAVERAM_WRITE16(dest, 0, m_zeusbase[0xb0]);
					if (m_zeusbase[0xb6] & 0x00200000)
						WAVERAM_WRITE16(dest, 1, m_zeusbase[0xb0] >> 16);
					if (m_zeusbase[0xb6] & 0x00400000)
						WAVERAM_WRITE16(dest, 2, m_zeusbase[0xb2]);
					if (m_zeusbase[0xb6] & 0x00800000)
						WAVERAM_WRITE16(dest, 3, m_zeusbase[0xb2] >> 16);
					zeus_port_step();
				}
			}
			break;

		case 0xb4:
			if (m_zeusbase[0xb6] & 0x00010000)
				zeus_port_fetch();
			break;

		case 0xc0:
		case 0xc2:
		case 0xc4:
		case 0xc6:
		case 0xc8:
		case 0xca:
			m_screen->update_partial(m_screen->vpos());
			{
				// these registers hold the last row and the last column, counted from 0
				int const vtotal = (m_zeusbase[0xca] >> 16) + 1;
				int const htotal = (m_zeusbase[0xc6] >> 16) + 1;

				// register 0xce holds the visible width in pairs of pixels; it is written before these
				int const minx = m_zeusbase[0xc6] & 0xffff;
				rectangle const visarea(minx, minx + (m_zeusbase[0xce] >> 16) * 2 - 1, 0, m_zeusbase[0xc8] & 0xffff);
				if (htotal > 1 && vtotal > 1 && visarea.min_x < visarea.max_x && visarea.max_x < htotal && visarea.max_y < vtotal)
					m_screen->configure(htotal, vtotal, visarea, attotime::from_ticks(htotal * vtotal, MIDZEUS_VIDEO_CLOCK / 8));
			}
			// re-time vertical sync against the mode just programmed
			rearm_vsync();
			break;

		case 0xcc:
			m_poly->finish_quad(); // the last quad of the picture that this write shows
			m_screen->update_partial(m_screen->vpos());

			if (DEBUG_KEYS)
				m_log_fifo = machine().input().code_pressed(KEYCODE_L);
			else
				m_log_fifo = 0;

			break;

		case 0xe0:
			m_zeus_fifo[m_zeus_fifo_words++] = m_zeusbase[0xe0];
			if (zeus_fifo_process(m_zeus_fifo, m_zeus_fifo_words))
				m_zeus_fifo_words = 0;
			break;
	}
}



/*************************************
 *
 *  Find out what a command does
 *
 *************************************/

// The Zeus chip has no commands of its own: the command number is the address of the microcode
// that carries it out, and the games load different microcode. Each instruction takes 64 bits,
// two registers here, and only a few of its fields are needed to tell the commands apart.
midzeus_state::zeus_command midzeus_state::zeus_read_microcode(uint8_t command) const
{
	zeus_command result;
	int corners = 0;
	uint8_t pc = command;

	for (int count = 0; count < 0x80; count++)
	{
		uint32_t const w0 = m_zeusbase[0x200 + (pc & 0x7f) * 4];
		uint32_t const w1 = m_zeusbase[0x202 + (pc & 0x7f) * 4];
		pc++;

		uint8_t const input = BIT(w0, 16, 4);   // what is loaded into the input memory
		uint8_t const row = BIT(w0, 14, 2);     // and where
		uint8_t const slot = BIT(w0, 12, 2);
		uint8_t const sequence = BIT(w0, 8, 4); // what comes after this instruction
		uint8_t const reg = BIT(w0, 0, 7);      // register that is written
		uint8_t const write = BIT(w1, 28, 4);   // and with what

		// fetching the next command ends this one
		if (input == 0x8)
		{
			result.next = BIT(w1, 12, 4) == 8 ? zeus_command::MODEL : zeus_command::FIFO;
			break;
		}

		// data taken: a block of model data, or a word from the FIFO
		bool const pair = (input & 7) == 3 && !BIT(slot, 0);
		if (input == 0xf || write == 0x4)
			result.model_blocks++;
		else if (pair || write == 0x9 || (BIT(w1, 20, 2) && BIT(w1, 12, 4) == 0))
			result.fifo_words++;

		if ((input == 0xf || (input == 0xb && pair)) && slot == 0 && corners < 4)
			result.corner[corners++] = row;

		// the depth scale is next to the second row of the matrix
		if (input == 0x1 && row == 1 && slot == 3)
			result.depth_scale = true;

		// registers written
		if (BIT(write, 3))
		{
			if (sequence == 0xf && BIT(w0, 26)) // the command word names the register
				result.job = write == 0xb ? zeus_command::REG16 : zeus_command::REG32;
			else switch (reg)
			{
				case 0x06:  result.texture = true;              break;
				case 0x52:  result.job = zeus_command::CLEAR;   break; // wave RAM data
				case 0x58:  result.load = true;                 break; // block load
				case 0x60:  result.job = zeus_command::QUAD;    break; // draw
				case 0x74:  result.job = zeus_command::MATRIX;  break; // translation vector
			}
		}
		else if (input == 0x3 && row == 3 && pair)
			result.job = zeus_command::LIGHT;

		if (sequence == 0x1) // stay here until nothing is being drawn
			result.wait = true;
		else if (sequence == 0xf) // end
			break;
		else if (sequence == 0xe) // jump
			pc = BIT(w0, 0, 7);
	}

	// stay within the buffers whatever has been loaded
	result.fifo_words = std::min<uint8_t>(result.fifo_words, std::size(m_zeus_fifo) - 1);
	result.model_blocks = std::min<uint8_t>(result.model_blocks, 15);
	return result;
}



/*************************************
 *
 *  Process the FIFO
 *
 *************************************/

int midzeus_state::zeus_fifo_process(const uint32_t *data, int numwords)
{
	zeus_command const command = zeus_read_microcode(data[0] >> 24);
	if (numwords <= command.fifo_words)
		return false;

	if (m_log_fifo)
		log_fifo_command(data, numwords, "\n");

	if (command.wait)
		m_poly->finish_quad();

	switch (command.job)
	{
		case zeus_command::NONE:
			break;

		case zeus_command::REG16:
			zeus_register16_w((data[0] >> 16) & 0x7f, data[0], m_log_fifo);
			break;

		case zeus_command::REG32:
			zeus_register32_w((data[0] >> 16) & 0x7f, data[1], m_log_fifo);
			break;

		case zeus_command::MATRIX:
			// single matrix form
			if (command.fifo_words <= 7)
			{
				if (m_log_fifo)
				{
					LOGCMD("\n\t\tmatrix ( %04X %04X %04X ) ( %04X %04X %04X ) ( %04X %04X %04X )\n\t\tvector %8.2f %8.2f %8.5f\n",
						data[2] & 0xffff,   data[2] >> 16,      data[0] & 0xffff,
						data[3] & 0xffff,   data[3] >> 16,      data[1] >> 16,
						data[4] & 0xffff,   data[4] >> 16,      data[1] & 0xffff,
						(double)(int32_t)data[5] * (1.0 / 65536.0),
						(double)(int32_t)data[6] * (1.0 / 65536.0),
						(double)(int32_t)data[7] * (1.0 / (65536.0 * 512.0)));
				}

				// extract the matrix from the raw data
				m_zeus_matrix[0][0] = data[2];    m_zeus_matrix[0][1] = data[2] >> 16;  m_zeus_matrix[0][2] = data[0];
				m_zeus_matrix[1][0] = data[3];    m_zeus_matrix[1][1] = data[3] >> 16;  m_zeus_matrix[1][2] = data[1] >> 16;
				m_zeus_matrix[2][0] = data[4];    m_zeus_matrix[2][1] = data[4] >> 16;  m_zeus_matrix[2][2] = data[1];

				// extract the translation point from the raw data
				m_zeus_point[0] = data[5];
				m_zeus_point[1] = data[6];
				m_zeus_point[2] = data[7];
			}

			// double matrix form
			else
			{
				int16_t matrix1[3][3];
				int16_t matrix2[3][3];

				if (m_log_fifo)
				{
					LOGCMD("\n\t\tmatrix ( %04X %04X %04X ) ( %04X %04X %04X ) ( %04X %04X %04X )\n\t\tmatrix ( %04X %04X %04X ) ( %04X %04X %04X ) ( %04X %04X %04X )\n\t\tvector %8.2f %8.2f %8.5f\n",
						data[4] & 0xffff,   data[4] >> 16,      data[5] >> 16,
						data[8] & 0xffff,   data[8] >> 16,      data[6] >> 16,
						data[9] & 0xffff,   data[9] >> 16,      data[7] >> 16,
						data[1] & 0xffff,   data[2] & 0xffff,   data[3] & 0xffff,
						data[1] >> 16,      data[2] >> 16,      data[3] >> 16,
						data[5] & 0xffff,   data[6] & 0xffff,   data[7] & 0xffff,
						(double)(int32_t)data[10] * (1.0 / 65536.0),
						(double)(int32_t)data[11] * (1.0 / 65536.0),
						(double)(int32_t)data[12] * (1.0 / (65536.0 * 512.0)));
				}

				// extract the first matrix from the raw data
				matrix1[0][0] = data[4];        matrix1[0][1] = data[4] >> 16;  matrix1[0][2] = data[5] >> 16;
				matrix1[1][0] = data[8];        matrix1[1][1] = data[8] >> 16;  matrix1[1][2] = data[6] >> 16;
				matrix1[2][0] = data[9];        matrix1[2][1] = data[9] >> 16;  matrix1[2][2] = data[7] >> 16;

				// extract the second matrix from the raw data
				matrix2[0][0] = data[1];        matrix2[0][1] = data[2];        matrix2[0][2] = data[3];
				matrix2[1][0] = data[1] >> 16;  matrix2[1][1] = data[2] >> 16;  matrix2[1][2] = data[3] >> 16;
				matrix2[2][0] = data[5];        matrix2[2][1] = data[6];        matrix2[2][2] = data[7];

				// multiply them together to get the final matrix
				m_zeus_matrix[0][0] = ((int64_t)(matrix1[0][0] * matrix2[0][0]) + (int64_t)(matrix1[0][1] * matrix2[1][0]) + (int64_t)(matrix1[0][2] * matrix2[2][0])) >> 16;
				m_zeus_matrix[0][1] = ((int64_t)(matrix1[0][0] * matrix2[0][1]) + (int64_t)(matrix1[0][1] * matrix2[1][1]) + (int64_t)(matrix1[0][2] * matrix2[2][1])) >> 16;
				m_zeus_matrix[0][2] = ((int64_t)(matrix1[0][0] * matrix2[0][2]) + (int64_t)(matrix1[0][1] * matrix2[1][2]) + (int64_t)(matrix1[0][2] * matrix2[2][2])) >> 16;
				m_zeus_matrix[1][0] = ((int64_t)(matrix1[1][0] * matrix2[0][0]) + (int64_t)(matrix1[1][1] * matrix2[1][0]) + (int64_t)(matrix1[1][2] * matrix2[2][0])) >> 16;
				m_zeus_matrix[1][1] = ((int64_t)(matrix1[1][0] * matrix2[0][1]) + (int64_t)(matrix1[1][1] * matrix2[1][1]) + (int64_t)(matrix1[1][2] * matrix2[2][1])) >> 16;
				m_zeus_matrix[1][2] = ((int64_t)(matrix1[1][0] * matrix2[0][2]) + (int64_t)(matrix1[1][1] * matrix2[1][2]) + (int64_t)(matrix1[1][2] * matrix2[2][2])) >> 16;
				m_zeus_matrix[2][0] = ((int64_t)(matrix1[2][0] * matrix2[0][0]) + (int64_t)(matrix1[2][1] * matrix2[1][0]) + (int64_t)(matrix1[2][2] * matrix2[2][0])) >> 16;
				m_zeus_matrix[2][1] = ((int64_t)(matrix1[2][0] * matrix2[0][1]) + (int64_t)(matrix1[2][1] * matrix2[1][1]) + (int64_t)(matrix1[2][2] * matrix2[2][1])) >> 16;
				m_zeus_matrix[2][2] = ((int64_t)(matrix1[2][0] * matrix2[0][2]) + (int64_t)(matrix1[2][1] * matrix2[1][2]) + (int64_t)(matrix1[2][2] * matrix2[2][2])) >> 16;

				// extract the translation point from the raw data
				m_zeus_point[0] = data[10];
				m_zeus_point[1] = data[11];
				m_zeus_point[2] = data[12];
			}
			break;

		case zeus_command::LIGHT:
			m_zeus_light[0] = (int16_t)(data[1] & 0xffff);
			m_zeus_light[1] = (int16_t)(data[1] >> 16);
			m_zeus_light[2] = (int16_t)(data[0] & 0xffff);
			if (m_log_fifo)
				LOGCMD(" -- light xyz = %d,%d,%d\n", m_zeus_light[0], m_zeus_light[1], m_zeus_light[2]);
			break;

		case zeus_command::QUAD:
			if (command.model_blocks)
				LOGCMD("Quad command for model data in the FIFO\n");
			else
				m_poly->zeus_draw_quad(false, data, command.corner, m_log_fifo);
			break;

		case zeus_command::CLEAR:
			zeus_clear(data);
			break;
	}

	if (command.load)
		zeus_pointer_w(data[0] & 0xffffff, data[1], m_log_fifo);
	if (command.depth_scale)
		m_zeus_depth_scale = data[0];
	if (command.texture)
	{
		zeus_register16_w(0x01, data[2], m_log_fifo);
		zeus_register16_w(0x06, data[2] >> 16, m_log_fifo);
	}
	if (command.next == zeus_command::MODEL)
		zeus_draw_model(m_log_fifo);
	return true;
}



/*************************************
 *
 *  Clear a frame buffer
 *
 *************************************/

void midzeus_state::zeus_clear(const uint32_t *data)
{
	// each row of the wave RAM holds two lines
	int const rows = BIT(data[1], 16, 9) + 1;
	int const blocks = (BIT(data[1], 0, 5) + 1) * 8;

	m_poly->finish("Clear");
	for (int row = 0; row < rows; row++)
	{
		void *const dest = waveram1_ptr_from_expanded_addr((data[0] + row) << 16);
		uint8_t *const green = &m_green_lsb[((data[0] + row) % WAVERAM1_HEIGHT) * WAVERAM1_WIDTH * 2];
		for (int line = 0; line < 2; line++)
		{
			for (int block = line * 256; block < line * 256 + blocks; block++)
			{
				WAVERAM_WRITE32(dest, block * 2 + 0, m_zeus_clear[0] & 0x7fff7fff);
				WAVERAM_WRITE32(dest, block * 2 + 1, m_zeus_clear[1]);
			}
			std::fill_n(&green[line * 512], blocks * 2, 0);
		}
	}
}



/*************************************
 *
 *  Draw a model in waveram
 *
 *************************************/

void midzeus_state::zeus_draw_model(bool logit)
{
	uint32_t databuffer[32];
	int databufcount = 0;
	zeus_command command;
	bool model_done = false;

	if (logit)
		LOGMODEL(" -- model @ %08X\n", m_zeus_objdata);

	while (m_zeus_objdata != 0 && !model_done)
	{
		const void *base = waveram0_ptr_from_block_addr(m_zeus_objdata);
		int const count = m_zeus_objdata >> 24;

		// reset the objdata address
		m_zeus_objdata = 0;

		// loop until we run out of data
		for (int curoffs = 0; curoffs <= count; curoffs++)
		{
			// accumulate 2 words of data
			databuffer[databufcount++] = WAVERAM_READ32(base, curoffs * 2 + 0);
			databuffer[databufcount++] = WAVERAM_READ32(base, curoffs * 2 + 1);

			// if this is enough, process the command
			if (databufcount == 2)
				command = zeus_read_microcode(databuffer[0] >> 24);
			if (databufcount == 2 + command.model_blocks * 2)
			{
				// handle logging of the command
				if (logit)
				{
					LOGMODEL("\t");
					for (int offs = 0; offs < databufcount; offs++)
						LOGMODEL("%08X ", databuffer[offs]);
					LOGMODEL("\n");
				}

				// handle the command
				if (command.wait)
					m_poly->finish_quad();
				if (command.job == zeus_command::REG16)
					zeus_register16_w((databuffer[0] >> 16) & 0x7f, databuffer[0], logit);
				else if (command.job == zeus_command::REG32)
					zeus_register32_w((databuffer[0] >> 16) & 0x7f, databuffer[1], logit);
				else if (command.job == zeus_command::QUAD && command.model_blocks)
					m_poly->zeus_draw_quad(true, databuffer, command.corner, logit);
				else if (command.job != zeus_command::NONE)
					LOGMODEL("Command not expected in model data\n");

				if (command.load)
					zeus_pointer_w(databuffer[0] & 0xffffff, databuffer[1], logit);
				if (command.next == zeus_command::FIFO)
					model_done = true;

				// reset the count
				databufcount = 0;
			}
		}
	}
	m_poly->model_finished();
}



/*************************************
 *
 *  Arithmetic
 *
 *************************************/

// 1 / value = result / 2^shift, with the small errors of the Zeus chip: it interpolates between
// 65 table entries, except for the first interval, where 1 / (1 + n) is taken as 1 - n
static uint32_t zeus_reciprocal(uint64_t value, int &shift)
{
	int const bits = std::bit_width(value);
	uint32_t const mantissa = (bits > 16) ? (value >> (bits - 16)) : (value << (16 - bits)); // 0x8000-0xffff
	uint32_t const index = mantissa >> 9; // 0x40-0x7f

	shift = 15 + bits;
	if (index == 0x40)
		return 0x20000 - 2 * mantissa;

	uint32_t const entry = 0x100000 / index;
	uint32_t const next = 0x100000 / (index + 1);
	return 4 * entry - (((entry - next) * BIT(mantissa, 3, 6)) >> 4);
}



/*************************************
 *
 *  Draw a quad
 *
 *************************************/

// the light level of a vertex, from its normal
int64_t midzeus_renderer::zeus_light_level(uint32_t normal) const
{
	int64_t dot = 0;
	for (int i = 0; i < 3; i++)
	{
		int16_t const *const matrix = m_state.m_zeus_matrix[i];
		int32_t const rotated =
				util::sext(normal >>  0, 10) * matrix[0] +
				util::sext(normal >> 10, 10) * matrix[1] +
				util::sext(normal >> 20, 10) * matrix[2];
		dot += (rotated >> 10) * m_state.m_zeus_light[i];
	}

	// Light that is too strong continues at the other end of the table.
	// TODO: Find out why the chip skips the even entries.
	int const index = ((dot >> 16) & 0x7f) | 1;

	// the light table is in internal blocks 0xf0-0xff
	return BIT(m_state.m_zeusbase[0x3c0 + (index >> 2) * 2], (index & 3) * 8, 8);
}


void midzeus_renderer::set_solid_color(mz_poly_extra_data &extra) const
{
	// each channel is multiplied by its byte of register 0x4c; green keeps one more bit than the others
	uint32_t const color = m_state.m_zeusbase[0x00];
	uint32_t const scale = m_state.m_zeusbase[0x4c];

	extra.solid = true;
	extra.solidcolor[0] = ((BIT(color, 10, 5) * BIT(scale, 16, 8)) >> 8) << 4;
	extra.solidcolor[1] = ((BIT(color, 5, 5) * 2 * BIT(scale, 8, 8)) >> 8) << 3;
	extra.solidcolor[2] = ((BIT(color, 0, 5) * BIT(scale, 0, 8)) >> 8) << 4;
}


// the blend mode is a list of up to four steps
void midzeus_renderer::set_blend_mode(mz_poly_extra_data &extra) const
{
	auto const &regs = m_state.m_zeusbase;

	uint16_t const steps[4] = { uint16_t(regs[0x5c]), uint16_t(regs[0x5c] >> 16), uint16_t(regs[0x5e]), uint16_t(regs[0x5e] >> 16) };
	extra.steps = 0;
	do
	{
		uint16_t const step = steps[extra.steps];
		mz_poly_extra_data::blend_step &dest = extra.step[extra.steps];
		dest.doubled = BIT(step, 14);
		dest.factor = BIT(step, 8, 5);
		dest.color = BIT(step, 6, 2);
		dest.operand = BIT(step, 4, 2);
		dest.operation = BIT(step, 0, 4);
	} while (BIT(steps[extra.steps++], 15) && extra.steps < 4);
}

// blend mode, brightness and depth settings
void midzeus_renderer::set_draw_mode(mz_poly_extra_data &extra) const
{
	auto const &regs = m_state.m_zeusbase;

	set_blend_mode(extra);
	extra.alpha = regs[0x4e];
	extra.brightness = BIT(regs[0x04], 0, 2);
	extra.depth_test_enable = !BIT(regs[0x04], 11);
	extra.depth_write_enable = BIT(regs[0x04], 9);
}


// texture or solid color. For quads the control word is in their data, for the screen fill in register 0x02
bool midzeus_renderer::set_source(uint32_t ctrl_word, mz_poly_extra_data &extra)
{
	auto const &regs = m_state.m_zeusbase;

	if (BIT(ctrl_word, 24) && (ctrl_word & 0x000c0000) != 0x000c0000)
	{
		uint32_t const texdata = (regs[0x06] << 16) | (regs[0x00] >> 16);

		extra.textype = BIT(texdata, 16, 2);
		if (extra.textype != 1 && extra.textype != 2)
		{
#if (VERBOSE & LOG_QUAD)
			m_state.logerror("Unknown texture type: %d\n", extra.textype);
#endif
			return false;
		}
		extra.texshift = BIT(texdata, 21) ? 0 : BIT(texdata, 20) ? 1 : 2;
		extra.texwidth = 512 >> BIT(texdata, 22, 3);
		extra.texbase = ((((texdata >> 10) & 0x3f0000) | (texdata & 0xfffe)) * extra.texwidth) & ~7;
		// the column wraps at the width of the texture and at the end of the coordinate
		extra.umask = (BIT(regs[0x06], 16, 8) >> BIT(regs[0x04], 4, 2)) & ((extra.texwidth << extra.texshift) - 1);
		extra.voffset = ctrl_word & 0xffff;
		extra.transparent = BIT(ctrl_word, 16);

		if (m_palette_dirty)
		{
			std::copy_n(m_state.m_zeus_palette, 256, m_palettes.next().begin());
			m_palette_dirty = false;
		}
		extra.palette = m_palettes.last().data();
	}
	else
	{
		set_solid_color(extra);
	}
	return true;
}


void midzeus_renderer::zeus_draw_quad(bool long_fmt, const uint32_t *databuffer, const uint8_t *corner, bool logit)
{
	finish_quad();

	auto const &regs = m_state.m_zeusbase;
	int16_t const (*const matrix)[3] = m_state.m_zeus_matrix;
	int32_t const *const point = m_state.m_zeus_point;

	uint32_t const ctrl_word = databuffer[long_fmt ? 1 : 9];
	int const xy_offset = long_fmt ? 2 : 1;

	// quads that are turned too far away from the viewer are left out
	int32_t const rotnormal =
			int8_t(databuffer[0] >>  0) * matrix[2][0] +
			int8_t(databuffer[0] >>  8) * matrix[2][1] +
			int8_t(databuffer[0] >> 16) * matrix[2][2];
	if (int64_t(rotnormal) * 256 + int32_t(regs[0x76]) >= 0)
		return;

	mz_poly_extra_data extra;
	set_draw_mode(extra);

	// texture coordinates have up to three fraction bits; with any, the chip reads between the centers of the texels
	int const ubits = BIT(regs[0x04], 4, 2);
	int const vbits = BIT(regs[0x04], 6, 2);
	int32_t const ucenter = ubits ? 0x8000 : 0;
	int32_t const vcenter = vbits ? 0x8000 : 0;

	int const xscale = std::clamp<int>((regs[0x6c] & 0xffff) - SCALE_BIAS, 0, 25);
	int const yscale = std::clamp<int>((regs[0x6c] >> 16) - SCALE_BIAS, 0, 25);

	vertex_t vert[4];
	for (int i = 0; i < 4; i++)
	{
		uint32_t const ixy = databuffer[xy_offset + i*2];
		uint32_t const iuvz = databuffer[xy_offset + 1 + i*2];
		int32_t const xo = (int16_t)ixy;
		int32_t const yo = (int16_t)(ixy >> 16);
		int32_t const zo = (int16_t)iuvz;

		int64_t const x = (int64_t)(xo * matrix[0][0]) + (int64_t)(yo * matrix[0][1]) + (int64_t)(zo * matrix[0][2]) + point[0];
		int64_t const y = (int64_t)(xo * matrix[1][0]) + (int64_t)(yo * matrix[1][1]) + (int64_t)(zo * matrix[1][2]) + point[1];
		int64_t const z = (int64_t)(xo * matrix[2][0]) + (int64_t)(yo * matrix[2][1]) + (int64_t)(zo * matrix[2][2]) + point[2];

		// nothing is clipped: the whole quad is left out if a vertex is too near or too far away
		int64_t const depth = z >> 16;
		if (depth + int32_t(regs[0x7c]) < 0 || depth <= 0 || depth > 0x7fff)
			return;

		int shift;
		int64_t const recip = zeus_reciprocal(z, shift);

		vertex_t &dest = vert[corner[i]];
		dest.x = int16_t(((x * recip) >> (shift - xscale)) + int32_t(regs[0x78])); // wraps far outside the screen
		dest.y = (((y * recip) >> (shift - yscale)) + int32_t(regs[0x7a])) >> 16;
		dest.p[0] = (int32_t(regs[0x7e]) + 2 * depth * m_state.m_zeus_depth_scale) & ~int64_t(0xffff);
		dest.p[1] = int32_t(BIT(iuvz, 16, 8) << (16 - ubits)) - ucenter;
		dest.p[2] = int32_t(BIT(iuvz, 24, 8) << (16 - vbits)) - vcenter;
		// needed even if the blend mode does not use the light: the next model can still change the mode
		dest.p[3] = (long_fmt ? zeus_light_level(databuffer[10 + i]) : 0x80) << 16;

#if (VERBOSE & LOG_QUAD)
		if (logit)
		{
			m_state.logerror("\t\t(%f,%f,%f) UV:(%02X,%02X) (%03X,%03X,%03X) screen=(%f,%d) light=%02X\n",
					(double) x * (1.0 / 65536.0), (double) y * (1.0 / 65536.0), (double) z * (1.0 / 65536.0),
					(iuvz >> 16) & 0xff, (iuvz >> 24) & 0xff,
					(databuffer[10 + i] >> 20) & 0x3ff, (databuffer[10 + i] >> 10) & 0x3ff, (databuffer[10 + i] >> 0) & 0x3ff,
					(double) dest.x * (BIT(regs[0x04], 2) ? 1.0 / 16.0 : 1.0), (int) dest.y, (int) (dest.p[3] >> 16));
		}
#endif
	}

	if (!set_source(ctrl_word, extra))
		return;
	extra.depth_max = 0x7fff;

	zeus_draw_polygon(vert, extra);
}


// a quad with its corners straight from the registers
void midzeus_renderer::zeus_fill_screen()
{
	finish_quad();

	auto const &regs = m_state.m_zeusbase;

	vertex_t vert[4];
	for (int i = 0; i < 4; i++)
	{
		vert[i].x = int16_t(regs[0x08 + i*2]);
		vert[i].y = int16_t(regs[0x08 + i*2] >> 16);
		vert[i].p = { regs[0x18 + i*2] }; // depth
	}

	mz_poly_extra_data extra;
	set_draw_mode(extra);
	if (!set_source(regs[0x02], extra))
		return;
	extra.depth_max = 0xffff;

	zeus_draw_polygon(vert, extra);
	finish_quad();
}



/*************************************
 *
 *  Rasterizers
 *
 *************************************/

// The chip goes on to the next commands while it draws a quad. The last quad of a model still takes the blend mode that
// the next model sets, unless a command in between waits for it. A change within a model does not affect the quads before it.
void midzeus_renderer::blend_mode_changed()
{
	if (m_model_finished)
		set_blend_mode(m_held);
}

void midzeus_renderer::finish_quad()
{
	for (int span = 0; span < 2; span++)
	{
		int const rows = std::exchange(m_held_rows[span], 0);
		if (rows)
		{
			mz_poly_extra_data &object = object_data().next();
			object = m_held;
			if (!object.solid)
				object.palette = m_palettes.last().data(); // wait() moves the last palette
			render_extents<4>(m_state.m_zeus_cliprect, render_delegate(&midzeus_renderer::render_poly, this), m_held_top, rows, m_extents[span]);
		}
	}
}


// Walks down the edges of a quad and draws the rows between them. Its vertices are on whole lines, with x
// in the precision that register 0x04 selects; all other values have 16 fraction bits. Every division uses
// zeus_reciprocal. Single pixels depend on which bits are cut off, and at which step.
void midzeus_renderer::zeus_draw_polygon(vertex_t *vert, mz_poly_extra_data &extra)
{
	enum { Z, U, V, LIGHT, X };

	struct edge
	{
		const vertex_t *top = nullptr, *bottom = nullptr;
		int64_t rows = 0;                   // 0: both vertices are on the same line
		const edge *previous = nullptr;     // the edge that ends on the line where this one starts
		bool right = false;
		int64_t step[5];

		int64_t start(int which) const { return which == X ? top->x : top->p[which]; }
		int64_t end(int which) const { return which == X ? bottom->x : bottom->p[which]; }
	};

	// x is in 1/16 pixel, or in whole pixels, which stand for the middle of a pixel
	int const xshift = BIT(m_state.m_zeusbase[0x04], 2) ? 12 : 16;
	auto const wrap = [xshift] (int64_t x) { return util::sext(x, xshift + 16); }; // everything about x has 16 bits
	for (int i = 0; i < 4; i++)
		vert[i].x = vert[i].x * (1 << xshift) + (xshift == 16 ? 0x8000 : 0);

	// the steps keep more bits than the values themselves
	int const zbits = std::clamp<int>((m_state.m_zeusbase[0x6e] >> 16) - SCALE_BIAS - 15, 0, 10);
	int const lbits = std::clamp<int>((m_state.m_zeusbase[0x6e] & 0xffff) - SCALE_BIAS - 15, 0, 10);
	int const ubits = BIT(m_state.m_zeusbase[0x04], 4, 2);
	int const vbits = BIT(m_state.m_zeusbase[0x04], 6, 2);
	int const stepbits[5] = { zbits, lbits + ubits, lbits + vbits, lbits, zbits + 16 - xshift };

	edge edges[4];
	int64_t firstline = vert[0].y, lastline = vert[0].y;
	for (int i = 0; i < 4; i++)
	{
		const vertex_t &a = vert[i], &b = vert[(i + 1) & 3];
		edge &e = edges[i];

		firstline = std::min(firstline, a.y);
		lastline = std::max(lastline, a.y);
		if (a.y == b.y)
			continue;

		// the vertices go around clockwise, so right edges run down the screen. Quads that face away
		// have them on the left; their rows come out with a negative width and are not drawn
		e.right = a.y < b.y;
		e.top = e.right ? &a : &b;
		e.bottom = e.right ? &b : &a;
		e.rows = e.bottom->y - e.top->y;

		int shift;
		int64_t const recip = zeus_reciprocal(e.rows, shift);
		for (int which = 0; which < 5; which++)
		{
			// rounded towards the inside
			int64_t const difference = e.end(which) - e.start(which);
			int64_t const range = (which == X ? wrap(difference) : difference) * recip;
			int const drop = shift + 1 - stepbits[which];
			e.step[which] = e.right ? -(-range >> drop) : (range >> drop);
		}
	}

	auto const walk = [&stepbits] (const edge &e, int64_t row, int which)
	{
		return e.start(which) + ((row * e.step[which] * 2) >> stepbits[which]);
	};

	for (int i = 0; i < 4; i++)
	{
		edge &e = edges[i];
		if (!e.rows)
			continue;

		// go around the quad from the top vertex, away from this edge, past other vertices on the same line
		int const direction = e.right ? 3 : 1;
		int current = e.right ? i : ((i + 1) & 3), next = (current + direction) & 3;
		for (int count = 0; count < 4 && vert[next].y == e.top->y; count++)
		{
			current = next;
			next = (current + direction) & 3;
		}
		if (vert[next].y < e.top->y)
			e.previous = &edges[e.right ? next : current];
	}

	// a quad that reaches beyond the left side of the screen is drawn from right to left
	extra.right_to_left = std::any_of(vert, vert + 4, [] (const vertex_t &v) { return v.x < 0; });

	// where an edge meets a line
	struct crossing
	{
		const edge *e;
		int64_t row;            // lines below the top of the edge
		int64_t x;              // for the outline
		const edge *walked;     // at the start of an edge, the other values still come from the previous one
		int64_t walkedrow;
		int64_t walkedx;
	};

	rectangle const &cliprect = m_state.m_zeus_cliprect;
	int const top = std::max<int64_t>(firstline, cliprect.top());
	int const bottom = std::min<int64_t>(lastline, cliprect.bottom());
	int drawn[2] = { 0, 0 };
	bool done = false;

	for (int64_t y = firstline; y <= bottom && !done; y++)
	{
		if (y >= top)
			for (auto &extents : m_extents)
				extents[y - top].startx = extents[y - top].stopx = 0;

		// find the crossings and sort them from left to right
		crossing crossings[4];
		int count = 0;
		for (const edge &e : edges)
		{
			if (!e.rows || y < e.top->y || y > e.bottom->y || (y == e.bottom->y && y != lastline))
				continue;

			crossing c;
			c.e = c.walked = &e;
			c.row = c.walkedrow = y - e.top->y;
			if (c.row == 0 && e.previous)
			{
				c.walked = e.previous;
				c.walkedrow = e.previous->rows;
			}
			c.walkedx = wrap(walk(*c.walked, c.walkedrow, X));
			c.x = (c.row == 0) ? e.top->x : (c.row == e.rows) ? e.bottom->x : c.walkedx;

			// where two edges meet, the right one is first: it can end one span while the other begins the next
			int pos = count++;
			for ( ; pos > 0 && (crossings[pos - 1].x > c.x || (crossings[pos - 1].x == c.x && e.right)); pos--)
				crossings[pos] = crossings[pos - 1];
			crossings[pos] = c;
		}

		// quads that cross themselves can have two spans on a line
		for (int span = 0; span * 2 + 1 < count; span++)
		{
			crossing *left = &crossings[span * 2], *right = left + 1;
			if (left->e->right)
				std::swap(left, right);

			// the width of the line wraps as well: both ends are counted from the left one
			int64_t const walkedwidth = wrap(right->walkedx - right->x);
			left->walkedx = left->x + wrap(left->walkedx - left->x);
			right->x = left->x + wrap(right->x - left->x);
			right->walkedx = right->x + walkedwidth;

			// inside out by a pixel or more: nothing more of the quad is drawn
			if ((left->x >> 16) > (right->x >> 16))
			{
				done = true;
				break;
			}

			// both ends move inwards by a quarter of a pixel
			int64_t const leftx = (left->x >> 13) + 2;
			int64_t const rightx = (right->x >> 13) - 2;
			if (leftx > rightx || y < top)
				continue;
			int const startx = std::max<int64_t>(leftx >> 3, cliprect.left());
			int const stopx = std::min<int64_t>(rightx >> 3, cliprect.right()) + 1;
			if (startx >= stopx)
				continue;

			extent_t &extent = m_extents[span][y - top];
			extent.startx = startx;
			extent.stopx = stopx;
			drawn[span] = y - top + 1;

			// the first pixel, and where in it the edge is, seen from its middle. The texture coordinates are corrected
			// by this distance, but not if x is in whole pixels
			const crossing &begin = extra.right_to_left ? *right : *left;
			int64_t const firstx = (extra.right_to_left ? begin.walkedx : begin.x) >> 16;
			int const middle = int(BIT(begin.walkedx, 8, 8)) - 0x80;
			int const fraction = (xshift == 16) ? 0 : extra.right_to_left ? ~middle : middle;

			// a row that is one pixel wide has no steps of its own and keeps the last ones
			bool const single = (left->walkedx >> 16) == (right->walkedx >> 16);
			// the width counts in units of x
			int64_t const width = ((right->walkedx >> xshift) - (left->walkedx >> xshift)) * (1 << xshift);
			int shift;
			int64_t const recip = zeus_reciprocal(std::max<int64_t>(width >> 12, 1), shift);

			for (int which = 0; which < 4; which++)
			{
				int64_t &step = m_state.m_zeus_step[which];
				if (!single)
				{
					// the ends lose their lowest bits before they are subtracted
					int const drop = (which == Z) ? 16 : 9;
					int64_t range = ((walk(*right->walked, right->walkedrow, which) >> drop) - (walk(*left->walked, left->walkedrow, which) >> drop)) * (1 << drop);
					if (extra.right_to_left)
						range = -range;
					step = ((range * 16 * recip) >> (shift + 1)) * 2;
				}

				int64_t start = (begin.row == 0) ? begin.e->start(which) : (begin.row == begin.e->rows) ? begin.e->end(which) : walk(*begin.e, begin.row, which);
				if (!single && (which == U || which == V))
					start -= ((fraction * (step >> 9)) >> 8) * 512;

				extent.param[which].dpdx = extra.right_to_left ? -step : step;
				extent.param[which].start = start + (startx - firstx) * extent.param[which].dpdx;
			}
		}
	}

	uint32_t const base = ((m_state.m_zeusbase[0x84] % WAVERAM1_HEIGHT) * WAVERAM1_WIDTH);
	extra.renderbase = &m_state.m_waveram[1][base * 2];
	extra.greenbase = &m_state.m_green_lsb[base * 2];

	m_held = extra;
	m_held_top = top;
	std::copy_n(drawn, 2, m_held_rows);
	m_model_finished = false;
}


// One color channel through the steps of the blend mode. Values are 0-255, only a solid color can be higher.
// With 0xc9b78800 in register 0x5c (seen in invasn), the third step (0x4076 in register 0x5e) is assumed
// to add the product of the second one.
static uint32_t zeus_blend(const mz_poly_extra_data &object, uint32_t source, uint32_t dest, uint32_t alpha, uint32_t light, uint32_t fog)
{
	uint32_t result = source;
	uint32_t kept = 0;

	for (int i = 0; i < object.steps; i++)
	{
		mz_poly_extra_data::blend_step const &step = object.step[i];
		auto const multiply = [&step] (uint32_t a, uint32_t b) { return (((a >> 1) * b) >> 8) << (step.doubled ? 1 : 0); };

		uint32_t factor = 0x100;
		switch (step.factor)
		{
			case BLEND_ALPHA:   factor = object.alpha & 0xff;           break;
			case BLEND_ALPHA2:  factor = (object.alpha >> 8) & 0xff;    break;
			case BLEND_LIGHT:   factor = light;                         break;
			case BLEND_FOG:     factor = fog;                           break;
		}

		uint32_t color = 0;
		switch (step.color)
		{
			case 1: color = kept;   break;
			case 2: color = dest;   break;
			case 3: color = alpha;  break;
		}

		switch (step.operation)
		{
			case 6:     result += multiply(color, factor);  break;
			case 7:     kept = multiply(color, factor);     break;
			default:    result = multiply(result, BIT(step.operand, 0) ? color : factor); break;
		}
	}

	return std::min<uint32_t>(result << object.brightness, 0xff);
}


void midzeus_renderer::render_poly(int32_t scanline, const extent_t& extent, const mz_poly_extra_data& object, int threadid)
{
	const void *const texram = m_state.m_waveram[0].get();
	int64_t curz = extent.param[0].start;
	int64_t curu = extent.param[1].start;
	int64_t curv = extent.param[2].start;
	int64_t curi = extent.param[3].start;
	int64_t const dzdx = extent.param[0].dpdx;
	int64_t const dudx = extent.param[1].dpdx;
	int64_t const dvdx = extent.param[2].dpdx;
	int64_t const didx = extent.param[3].dpdx;

	for (int x = extent.startx; x < extent.stopx; x++, curz += dzdx, curu += dudx, curv += dvdx, curi += didx)
	{
		// from right to left, each pixel gets the depth and light level of the other one in its pair;
		// the last pixel gets those of the pixel to its left if it has no partner (the clip limits are even)
		int const partner = !object.right_to_left ? 0 : (BIT(x, 0) || x == extent.stopx - 1) ? -1 : 1;

		uint16_t *const depthptr = WAVERAM_PTRDEPTH(object.renderbase, scanline, x);
		int32_t const depth = std::min<int32_t>((curz + partner * dzdx) >> 16, object.depth_max);
		if (object.depth_test_enable && (depth < 0 || depth > *depthptr))
			continue;

		uint32_t src[3];
		if (object.solid)
			std::copy_n(object.solidcolor, 3, src);
		else
		{
			uint32_t const u0 = (curu >> 16) & object.umask;
			uint32_t const u1 = (u0 + 1) & object.umask;
			int32_t const v0 = int32_t(curv >> 16) + object.voffset;
			uint32_t const ufrac = BIT(curu, 12, 4);
			uint32_t const vfrac = BIT(curv, 12, 4);

			uint8_t const texels[4] =
			{
				get_texel(texram, object.texbase, v0,     u0, object.texwidth, object.textype, object.texshift),
				get_texel(texram, object.texbase, v0,     u1, object.texwidth, object.textype, object.texshift),
				get_texel(texram, object.texbase, v0 + 1, u0, object.texwidth, object.textype, object.texshift),
				get_texel(texram, object.texbase, v0 + 1, u1, object.texwidth, object.textype, object.texshift)
			};

			// the nearest texel decides whether the pixel is transparent
			if (object.transparent && !texels[(BIT(vfrac, 3) << 1) | BIT(ufrac, 3)])
				continue;

			uint32_t const weights[4] =
			{
				((16 - ufrac) * (16 - vfrac)) >> 1,
				(ufrac * (16 - vfrac)) >> 1,
				((16 - ufrac) * vfrac) >> 1,
				(ufrac * vfrac) >> 1
			};

			for (int channel = 0; channel < 3; channel++)
			{
				uint32_t sum = 0;
				for (int i = 0; i < 4; i++)
					sum += (BIT(object.palette[texels[i]], 10 - channel * 5, 5) * weights[i]) >> 3;
				src[channel] = sum >> 1;
			}
		}

		uint32_t const light = std::max<int32_t>((curi + partner * didx + 0x8000) >> 16, 0);
		uint32_t const fog = 0xff - (std::max(depth, 0) >> 7);

		// green has six bits for the next quad that is blended with this one
		uint16_t *const destptr = WAVERAM_PTRPIX(object.renderbase, scanline, x);
		uint8_t *const greenptr = &object.greenbase[scanline * 512 + x];
		uint32_t const dst[3] =
		{
			uint32_t(BIT(*destptr, 10, 5)) << 3,
			(uint32_t(BIT(*destptr, 5, 5)) << 3) | (*greenptr << 2),
			uint32_t(BIT(*destptr, 0, 5)) << 3
		};

		uint32_t out[3];
		for (int channel = 0; channel < 3; channel++)
			out[channel] = zeus_blend(object, src[channel], dst[channel], BIT(object.alpha, 16 - channel * 8, 8), light, fog);

		*destptr = ((out[0] >> 3) << 10) | ((out[1] >> 3) << 5) | (out[2] >> 3);
		*greenptr = BIT(out[1], 2);
		if (object.depth_write_enable)
			*depthptr = depth;
	}
}



/*************************************
 *
 *  Debugging tools
 *
 *************************************/

void midzeus_state::log_fifo_command(const uint32_t *data, int numwords, const char *suffix)
{
	LOGFIFO("Zeus cmd %02X :", data[0] >> 24);
	for (int wordnum = 0; wordnum < numwords; wordnum++)
		LOGFIFO(" %08X", data[wordnum]);
	LOGFIFO("%s", suffix);
}


void midzeus_state::log_waveram(uint32_t length_and_base)
{
	static struct
	{
		uint32_t lab;
		uint32_t checksum;
	} recent_entries[100];

	uint32_t const numoctets = (length_and_base >> 24) + 1;
	const uint32_t *ptr = (const uint32_t *)waveram0_ptr_from_block_addr(length_and_base);
	uint32_t checksum = length_and_base;
	bool foundit = false;
	int i;

	for (i = 0; i < numoctets; i++)
		checksum += ptr[i*2] + ptr[i*2+1];

	for (i = 0; i < std::size(recent_entries); i++)
		if (recent_entries[i].lab == length_and_base && recent_entries[i].checksum == checksum)
		{
			foundit = true;
			break;
		}

	if (i == std::size(recent_entries))
		i--;
	if (i != 0)
	{
		memmove(&recent_entries[1], &recent_entries[0], i * sizeof(recent_entries[0]));
		recent_entries[0].lab = length_and_base;
		recent_entries[0].checksum = checksum;
	}
	if (foundit)
		return;

	for (i = 0; i < numoctets; i++)
		LOGWAVE("\t%02X: %08X %08X\n", i, ptr[i*2], ptr[i*2+1]);
}
