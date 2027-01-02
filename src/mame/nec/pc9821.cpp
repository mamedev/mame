// license:BSD-3-Clause
// copyright-holders:Angelo Salese,Carl
/**************************************************************************************************

NEC PC-9821

follow-up to PC-9801 for the consumer market

References:
- https://www.satotomi.com/sl9821/sl9821_tec5.html for PEGC MMIO
- Mate-R_bible.pdf for late machine HW pics and info
- https://retrostuff.org/2017/04/11/nec-pc-9821-bios-translation/
- http://ookumaneko.s1005.xrea.com/pcibios.htm (Ra266 PCI Config Space at the end)

TODO (pc9821):
- non-fatal "cache error" at POST for all machines listed here (I/O $43d bit 2 reads);
- partial dump, has undumped IDE ROM and no setup bank, kludged to work;
- further state machine breakdowns;

TODO (pc9821ap2):
- To enter setup mode, unmap F3 or move MAME soft reset out of F3 then hold HELP key.
\- alternative: bp 0xf8a32,1,{esi|=40;g} to simulate holding HELP key at power-on/reset;
\- alternative 2: enable autofire plugin (~14 Hz seems enough);
- optional VGA core (S3 86C928 or )
\- cfr. io_wab.txt, interfaces with VGA core thru local bus via address-data ports at $fa2-3

TODO (pc9821as):
- keeps throwing "SET THE SOFTWARE DIP-SWITCH" at every start, discarding external SDIP contents;
- HELP key doesn't get recognized at boot, keyboard sends an 0xff when key held PC=f8918
  (need to mash the key until it finally kicks in, has an incredibly narrow acceptance window);
- derive pc9821ce style sound PnP access (doesn't access the EEPROM addresses);
- turbocpp: throws a color mess with the editor (ext SDIP setting misbehaving?)

TODO (pc9821ce):
- Throws random TIMER errors at POST (soft reset to bypass);
- Takes forever to load a floppy, throws (A)bort / (R)etry / (F)ail on DOS;
- 3.5" floppies won't load without changing SDIP floppy to Fixed Mode,
  while 5.25" floppies want specifically Auto-Detect instead;

TODO (pc9821cx3):
- Incomplete bank mapping, keeps looping over the same routine when hopping to PnP BIOS after
  soft reset thru 0x0000:04fa program flow;
- Hangs normally with "Set the SDIP" message, on soft reset tries to r/w I/Os
  $b00-$b03, kanji RAM $a9 and $f0 (mostly bit 5, built-in 27 inches HDD check?) then keeps
  looping;
- 0xfa2c8 contains ITF test routines, to access it's supposedly CTRL+CAPS+KANA,
  which currently doesn't work. It also never returns a valid processor or CPU clock,
  is it a debug side-effect or supposed to be read somehow?
- Entering into setup mode (fd26a ax|=80), de-quiet splash screen (first menu, 3rd option)
  then exit will have following mutually exclusive effects:
\- MAME hardlocks (?)
\- fatal TIMER ERROR (often)
\- non-fatal SIMM and 2nd cache errors (allows boot for a bit, will crash in
   msdos62 with an error code 21)

TODO (pc9821xa16/pc9821xv13):
- PARITY ERROR 00000000

TODO (pc9821ra20/pc9821ra266/pc9821ra333):
- "MICON ERROR" at POST (processor microcode detection fails, basically down to a more
  involved bankswitch with Pentium based machines);

TODO (pc9821nr15/pc9821nr166/pc9821nw150):
- Keeps looping on SET THE SOFTWARE DIP (wants extended UPD4993A mode?)
- Tests conventional RAM then keeps polling $03c4 (should be base VGA regs read);
- Skipping that will eventually error out with a "MEMORY ERROR" (never reads extended memory);

**************************************************************************************************/

#include "emu.h"
#include "pc9821.h"

#include "bus/pc98_61simm/options.h"
#include "bus/pc98_61simm/slot.h"
#include "bus/pc98_cbus/options.h"
#include "machine/pci.h"

#include "endianness.h"

// TODO: remove me, cfr. pc9801.cpp; verify that 9801 clocks are correct for 9821 series as well
#define BASE_CLOCK      XTAL(31'948'800)    // verified for PC-9801RS/FA
#define MAIN_CLOCK_X1   (BASE_CLOCK / 16)   // 1.9968 MHz
#define MAIN_CLOCK_X2   (BASE_CLOCK / 13)   // 2.4576 MHz

uint32_t pc9821_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(m_palette->pen(0), cliprect);

	if (m_video_ff[DISPLAY_REG] != 0)
	{
		if (m_ex_video_ff[ANALOG_256_MODE])
		{
			rgb_t const *const palette = m_palette->palette()->entry_list_raw();
			auto const ext_gvram = util::little_endian_cast<u8 const>(m_ext_gvram.target());
			int base_y = cliprect.min_y;
			u32 base_address;
			u16 pitch;
			u8 im;
			// 0x68: VRAM 800/480 line mode (os2warp3)
			const u32 vram_base = BIT(m_ex_video_ff[0x68 >> 1], 0) ? 0 : m_vram_disp * 0x40000;

			for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
			{
				const int rel_y = y - base_y;

				std::tie(base_address, pitch, im) = m_hgdc[1]->get_area_partition_props(rel_y);
				// aitd sets PITCH=40 (320), guess: assume im == 0 doing the trick
				const u8 pitch_shift = im ^ 1;

				for (int x = cliprect.min_x; x <= cliprect.max_x; x += 8)
				{
					// Mask is confirmed by flashb:
					// does double buffering at SAD $38fc and $fffc, except when
					// it goes single on title, drawing on current bank displayed.
					u32 address = (((base_address << 1) + (rel_y) * (pitch << pitch_shift) + (x >> 3)) & 0xffff) << 3;
					for (int xi = 0; xi < 8; xi ++)
					{
						int res_x = x + xi;
						int res_y = y;

						u16 pen = ext_gvram[((address + xi) + vram_base) & 0x7ffff];

						bitmap.pix(res_y, res_x) = palette[(pen & 0xff) + 0x20];
					}
				}
			}
		}
		else
			m_hgdc[1]->screen_update(screen, bitmap, cliprect);
		m_hgdc[0]->screen_update(screen, bitmap, cliprect);
	}

	return 0;
}

// old code, for consultation
#if 0
UPD7220_DISPLAY_PIXELS_MEMBER( pc9821_state::pegc_display_pixels )
{
	if (m_ex_video_ff[ANALOG_256_MODE])
	{
		rgb_t const *const palette = m_palette->palette()->entry_list_raw();
		auto const ext_gvram = util::little_endian_cast<u16 const>(m_ext_gvram.target());

		for (int xi = 0; xi < 8; xi += 2)
		{
			int res_x = (x >> 1) + xi;
			int res_y = y;

			u16 pen = ext_gvram[(address << 2) + (xi >> 1) + (m_vram_disp*0x20000)];

			bitmap.pix(res_y, res_x) = palette[(pen & 0xff) + 0x20];
			bitmap.pix(res_y, res_x+1) = palette[(pen >> 8) + 0x20];
		}
	}
	else
		pc9801_state::hgdc_display_pixels(bitmap, y, x, address);
}
#endif

void pc9821_state::pc9821_egc_w(offs_t offset, u16 data, u16 mem_mask)
{
	if (!m_ex_video_ff[2])
		return;

	egc_w(offset, data, mem_mask);
}

void pc9821_state::pc9821_video_ff_w(offs_t offset, uint8_t data)
{
	if (offset == 1)
	{
		if (((data & 0xfe) == 4) && !m_ex_video_ff[3]) // TODO: many other settings are protected
			return;
		m_ex_video_ff[(data & 0xfe) >> 1] = data & 1;

		if ((data & 0xfe) == 0x20)
		{
			if (data & 1)
				m_pegc_mmio_view.select(0);
			else
				m_pegc_mmio_view.disable();
		}
	}

	/* Intentional fall-through */
	pc9801rs_video_ff_w(offset,data);
}

uint8_t pc9821_state::pc9821_a0_r(offs_t offset)
{
	if ((offset & 1) == 0 && offset & 8)
	{
		if (m_ex_video_ff[ANALOG_256_MODE])
		{
			logerror("256 color mode [%02x] R\n",offset);
			return 0;
		}
		else if (m_ex_video_ff[ANALOG_16_MODE]) //16 color mode, readback possible there
		{
			uint8_t res = 0;

			switch(offset)
			{
				case 0x08: res = m_analog16.pal_entry & 0xf; break;
				case 0x0a: res = m_analog16.g[m_analog16.pal_entry] & 0xf; break;
				case 0x0c: res = m_analog16.r[m_analog16.pal_entry] & 0xf; break;
				case 0x0e: res = m_analog16.b[m_analog16.pal_entry] & 0xf; break;
			}

			return res;
		}
	}

	return pc9801_a0_r(offset);
}

void pc9821_state::pc9821_a0_w(offs_t offset, uint8_t data)
{
	if ((offset & 1) == 0 && offset & 8 && m_ex_video_ff[ANALOG_256_MODE])
	{
		switch(offset)
		{
			case 0x08: m_pegc.pal_entry = data & 0xff; break;
			case 0x0a: m_pegc.g[m_pegc.pal_entry] = data & 0xff; break;
			case 0x0c: m_pegc.r[m_pegc.pal_entry] = data & 0xff; break;
			case 0x0e: m_pegc.b[m_pegc.pal_entry] = data & 0xff; break;
		}

		m_palette->set_pen_color(
			m_pegc.pal_entry + 0x20,
			m_pegc.r[m_pegc.pal_entry],
			m_pegc.g[m_pegc.pal_entry],
			m_pegc.b[m_pegc.pal_entry]
		);
		return;
	}

	pc9801rs_a0_w(offset,data);
}

uint8_t pc9821_state::window_bank_r(offs_t offset)
{
	if (offset == 1)
		return m_pc9821_window_bank & 0xfe;

	return 0xff;
}

void pc9821_state::window_bank_w(offs_t offset, uint8_t data)
{
	if (offset == 1)
		m_pc9821_window_bank = data & 0xfe;
	else
		logerror("PC-9821 $f0000 window bank %02x\n",data);
}

/* basically a read-back of various registers */
// bit 1: GDC clock select (port 0x6a, selects with 0x84 & bit 0)
// bit 0: current setting
uint8_t pc9821_state::ext2_video_ff_r()
{
	uint8_t res;

	res = 0;

	switch(m_ext2_ff)
	{
//      case 0x00: ?
//      case 0x01: 200 line color / b&w mode (i/o 0x68 -> 0x02)
//      case 0x02: Odd-numbered raster mask  (i/o 0x68 -> 0x08)
		case 0x03: res = m_video_ff[DISPLAY_REG]; break; // display reg
		case 0x04: res = m_ex_video_ff[ANALOG_16_MODE]; break; // palette mode (i/o 0x6a -> 0x00)
//      case 0x05: GDC sync mode (i/o 0x6a -> 0x40)
//      case 0x06: unknown (i/o 0x6a -> 0x44)
//      case 0x07: EGC compatibility mode (i/o 0x6a -> 0x04)
		case 0x08: res = m_ex_video_ff[6 >> 1]; break; // Protected mode f/f (i/o 0x6a -> 0x06)
		case 0x09: res = m_ex_video_ff[0x82 >> 1]; break; // GDC clock #0 (i/o 0x6a -> 0x82)
		case 0x0a: res = m_ex_video_ff[ANALOG_256_MODE]; break; // 256 color mode
//      case 0x0b: VRAM access mode (i/o 0x6a -> 0x62)
//      case 0x0c: unknown
		case 0x0d: res = m_ex_video_ff[0x68 >> 1]; break; // VRAM boundary mode (i/o 0x6a -> 0x68)
//      case 0x0e: 65,536 color GFX mode (i/o 0x6a -> 0x22)
//      case 0x0f: 65,536 color palette mode (i/o 0x6a -> 0x24)
//      case 0x10: unknown (i/o 0x6a -> 0x6a)
//      case 0x11: Reverse mode related (i/o 0x6a -> 0x26)
//      case 0x12: 256 color overscan color (i/o 0x6a -> 0x2c)
//      case 0x13: Reverse mode related (i/o 0x6a -> 0x28)
//      case 0x14: AGDC Drawing processor selection (i/o 0x6a -> 0x66)
//      case 0x15: unknown (i/o 0x6a -> 0x60)
//      case 0x16: unknown (i/o 0x6a -> 0xc2)
//      case 0x17: bitmap config direction (i/o 0x6a -> 0x6c)
//      case 0x18: High speed palette write (i/o 0x6a -> 0x2a)
//      case 0x19: unknown (i/o 0x6a -> 0x48)
//      case 0x1a: unknown (i/o 0x6a -> 0xc8)
//      case 0x1b: unknown (i/o 0x6a -> 0x2e)
//      case 0x1c: unknown (i/o 0x6a -> 0x6e)
//      case 0x1d: unknown (i/o 0x6a -> 0xc0)
//      case 0x1e: unknown (i/o 0x6a -> 0x80 or 0x46?)
//      case 0x1f: unknown (i/o 0x6a -> 0x08)
		default:
			if (m_ext2_ff < 0x20)
				popmessage("PC-9821: read ext2 f/f with value %02x",m_ext2_ff);
			break;
	}

	res |= (m_ex_video_ff[GDC_IS_5MHz] << 1);

	return res;
}

void pc9821_state::ext2_video_ff_w(uint8_t data)
{
	m_ext2_ff = data;
}

// TODO: rename ANALOG_256 refs to pegc
// (it's seemingly the official NEC naming)
uint16_t pc9821_state::pc9821_grcg_gvram_r(offs_t offset, uint16_t mem_mask)
{
	if (m_ex_video_ff[ANALOG_256_MODE])
	{
		int bank_idx = offset >> 14;
		if (bank_idx > 1)
			return 0xffff;

		auto const ext_gvram = util::little_endian_cast<u8 const>(m_ext_gvram.target());

		if (m_pegc.packed_mode)
		{
			// Packed Mode Read
			//logerror("Packed Mode R Used\n");
			auto const ext_gvram16 = util::little_endian_cast<u16 const>(m_ext_gvram.target());
			return ext_gvram16[(m_pegc.bank[bank_idx] * 0x4000) + (offset & 0x3fff)];
		}
		else
		{
			// Planar Mode Read
			//logerror("Planar Mode R Used\n");
			u32 addr = (offset * 16);
			u16 ret = 0;
			u8 plane_mask = m_pegc.regs[0x04];
			u8 pal1 = m_pegc.regs[0x14];
			u16 rop = m_pegc.regs[0x08] | (m_pegc.regs[0x09] << 8);
			bool cpu_data = BIT(rop, 8);
			bool shift_dir = BIT(rop, 9);
			bool pat_update = BIT(rop, 13);

			for (int i = 0; i < 16; i++)
			{
				u32 tmp = (shift_dir ? (addr + 15 - i) : (addr + i)) & 0x7ffff;
				u8 pixel_data = ext_gvram[tmp];

				if (!((pixel_data ^ pal1) & ~plane_mask))
					ret |= (1 << i);

				if (pat_update && !machine().side_effects_disabled())
					m_pegc.pattern[tmp & m_pegc.pattern_mask] = pixel_data;
			}

			// VRAM to VRAM
			if (!cpu_data && !machine().side_effects_disabled())
			{
				m_pegc.latch_valid = false;
				if (m_pegc.remain == 0)
				{
					m_pegc.remain = ((m_pegc.regs[0x10] | (m_pegc.regs[0x11] << 8)) & 0x0fff) + 1;
					m_pegc.first_process_w = true;
					m_pegc.first_process_r = true;
					m_pegc.shift_cnt = 0;
				}

				u32 src_shift = m_pegc.first_process_r ? (m_pegc.regs[0x12] & 0x1f) : 0;
				int read_count = m_pegc.first_process_r ? (16 - src_shift) : 16;

				for (int i = 0; i < read_count; i++)
				{
					u32 tmp = (shift_dir ? (addr + 15 - src_shift - i) : (addr + src_shift + i)) & 0x7ffff;
					u8 pixel_data = ext_gvram[tmp];

					if (m_pegc.shift_cnt < std::size(m_pegc.shift_buffer))
						m_pegc.shift_buffer[m_pegc.shift_cnt++] = pixel_data;
				}
				m_pegc.first_process_r = false;
			}
			return ret;
		}
	}

	return grcg_gvram_r(offset, mem_mask);
}

void pc9821_state::pc9821_grcg_gvram_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	//logerror("PEGC_W: PC=%08x Off=%05x Data=%04x\n", m_maincpu->pc(), offset, data);
	if (m_ex_video_ff[ANALOG_256_MODE])
	{
		int bank_idx = offset >> 14;
		if (bank_idx > 1) return;

		auto const ext_gvram = util::little_endian_cast<u8>(m_ext_gvram.target());

		if (m_pegc.packed_mode)
		{
			// Packed Mode
			//logerror("Packed Mode W Used\n");
			auto const ext_gvram16 = util::little_endian_cast<u16>(m_ext_gvram.target());
			COMBINE_DATA(&ext_gvram16[(m_pegc.bank[bank_idx] * 0x4000) + (offset & 0x3fff)]);
		}
		else
		{
			// Planar Mode
			//logerror("Planar Mode W Used\n");
			u8 plane_mask = m_pegc.regs[0x04];
			u16 rop = m_pegc.regs[0x08] | (m_pegc.regs[0x09] << 8);
			u32 pixel_mask = m_pegc.regs[0x0c] | (m_pegc.regs[0x0d] << 8) | (m_pegc.regs[0x0e] << 16) | (m_pegc.regs[0x0f] << 24);

			bool cpu_data = BIT(rop, 8);
			bool shift_dir = BIT(rop, 9);
			u8 ropmethod = (rop >> 10) & 3;
			bool ropupdmode = BIT(rop, 12);
			u8 pal1 = m_pegc.regs[0x14];
			u8 pal2 = m_pegc.regs[0x18];

			if (m_pegc.remain == 0)
			{
				m_pegc.remain = ((m_pegc.regs[0x10] | (m_pegc.regs[0x11] << 8)) & 0x0fff) + 1;
				m_pegc.first_process_w = true;
				m_pegc.first_process_r = true;
				m_pegc.shift_cnt = 0;
			}

			u32 dst_shift = m_pegc.first_process_w ? (m_pegc.regs[0x13] & 0x1f) : 0;
			u32 addr = (offset * 16);

			if (cpu_data)
			{
				m_pegc.latch_valid = false;
				u32 src_shift = m_pegc.first_process_r ? (m_pegc.regs[0x12] & 0x1f) : 0;
				int push_count = m_pegc.first_process_r ? (16 - src_shift) : 16;

				for (int i = 0; i < push_count; i++)
				{
					int orig_i = i + src_shift;
					int bit_idx = ((orig_i / 8) * 8) + (7 - (orig_i % 8));

					if (m_pegc.shift_cnt < sizeof(m_pegc.shift_buffer))
						m_pegc.shift_buffer[m_pegc.shift_cnt++] = (data & (1 << bit_idx)) ? 0xff : 0x00;
				}
				m_pegc.first_process_r = false;
			}

			int process_count = m_pegc.first_process_w ? (16 - dst_shift) : 16;
			if (process_count > m_pegc.remain) process_count = m_pegc.remain;
			if (process_count > m_pegc.shift_cnt)
			{
				// An unshifted word can reuse the source latch without another read.
				if (!m_pegc.latch_valid || m_pegc.remain != 16 || dst_shift || (m_pegc.regs[0x12] & 0x1f))
					return;
				m_pegc.shift_cnt = 16;
			}

			// ROP
			for (int i = 0; i < process_count; i++)
			{
				u32 tmp = (shift_dir ? (addr + 15 - dst_shift - i) : (addr + dst_shift + i)) & 0x7ffff;

				int p_idx = i + dst_shift;
				u32 pixel_mask_pos = 1 << ((p_idx / 8) * 8 + (7 - (p_idx & 7)));

				if (pixel_mask & pixel_mask_pos)
				{
					u8 src = m_pegc.shift_buffer[i];
					u8 dst = ext_gvram[tmp];

					if (ropupdmode)
					{
						ext_gvram[tmp] &= plane_mask;

						u8 c4 = 0, c8 = 0;
						if (ropmethod == 0) { c4 = c8 = m_pegc.pattern[tmp & m_pegc.pattern_mask]; }
						else if (ropmethod == 1) { c4 = c8 = pal2; }
						else if (ropmethod == 2) { c4 = c8 = pal1; }
						else { c4 = pal1; c8 = pal2; }

						u8 res = 0;
						/*
						bit 7: S and D and C4
						bit 6: S and D and ~C4
						bit 5: S and ~D and C4
						bit 4: S and ~D and ~C4
						bit 3: ~S and D and C8
						bit 2: ~S and D and ~C8
						bit 1: ~S and ~D and C8
						bit 0: ~S and ~D and ~C8
						*/
						if (rop & 0x80) res |= (src & dst & c4);
						if (rop & 0x40) res |= (src & dst & ~c4);
						if (rop & 0x20) res |= (src & ~dst & c4);
						if (rop & 0x10) res |= (src & ~dst & ~c4);
						if (rop & 0x08) res |= (~src & dst & c8);
						if (rop & 0x04) res |= (~src & dst & ~c8);
						if (rop & 0x02) res |= (~src & ~dst & c8);
						if (rop & 0x01) res |= (~src & ~dst & ~c8);

						ext_gvram[tmp] |= (res & ~plane_mask);
					}
					else
					{
						u8 res = 0;
						for (int j = 0; j < 8; j++)
						{
							if (src & (1 << j)) res |= (~plane_mask | dst) & (1 << j);
							else                res |= (plane_mask & dst) & (1 << j);
						}
						ext_gvram[tmp] = res;
					}
				}
				m_pegc.remain--;
			}

			if (m_pegc.remain == 0)
			{
				m_pegc.latch_valid = (process_count == 16 && m_pegc.shift_cnt == 16);
				m_pegc.first_process_w = true;
				m_pegc.first_process_r = true;
				m_pegc.shift_cnt = 0;
			}
			else
			{
				m_pegc.first_process_w = false;

				int remaining_shift = m_pegc.shift_cnt - process_count;
				for (int i = 0; i < remaining_shift; i++)
					m_pegc.shift_buffer[i] = m_pegc.shift_buffer[i + process_count];
				m_pegc.shift_cnt = remaining_shift;
			}
			return;
		}
	}

	grcg_gvram_w(offset,data,mem_mask);
}


void pc9821_state::pc9821_mode_ff_w(u8 data)
{
	const u8 mode_ff = data & 0xfe;
	const u8 setting = BIT(data, 0);
	// 24/31 kHz Monitor setting
	// BA / BX / PC-H98 / PC-9821 / 98NOTE uses this f/f in place of 15/24 kHz switch
	// TODO: better compose
	// TODO: both frequencies needs to be verified
	// TODO: os2warp3 still runs at wrong clock, why?
	// 31 kHz from standard VGA clock (flashb)
	if (mode_ff == 0x20)
	{
		const XTAL screen_clock = (setting ? XTAL(25'175'000) : XTAL(21'052'600)) / 8;

		m_hgdc[0]->set_unscaled_clock(screen_clock);
		m_hgdc[1]->set_unscaled_clock(screen_clock);
	}
	else
		logerror("Mode f/f $0068: [%02x] -> %02x\n", mode_ff, setting);
}

// $e0000 base
void pc9821_state::pegc_mmio_map(address_map &map)
{
	map(0x004, 0x004).select(2).lrw8(
		NAME([this] (offs_t offset) {
			return m_pegc.bank[offset];
		}),
		NAME([this] (offs_t offset, u8 data) {
			m_pegc.bank[offset] = data & 0xf;
		})
	);
	map(0x100, 0x100).lw8(
		NAME([this] (u8 data) {
			m_pegc.packed_mode = !bool(BIT(data, 0));
			logerror("$e0100 packed mode %02x\n", data);
		})
	);
	map(0x102, 0x102).lw8(
		NAME([this] (u8 data) {
			logerror("$e0102 upper VRAM %s (%02x)\n", BIT(data, 0) ? "enable" : "disable", data);
			if (BIT(data, 0))
			{
				m_pegc_vram_view.select(0);
			}
			else
				m_pegc_vram_view.disable();
		})
	);
	map(0x104, 0x11f).lrw8(
		NAME([this] (offs_t offset) {
			return m_pegc.regs[4 + offset];
		}),
		NAME([this] (offs_t offset, u8 data) {
			m_pegc.regs[4 + offset] = data;
		})
	);
//  map(0x120, 0x19f) pattern register (relates to bit 15 of $108)
	map(0x120, 0x19f).lrw32(
		NAME([this] (offs_t offset, u32 mem_mask) -> u32 {
			u16 rop = m_pegc.regs[0x08] | (m_pegc.regs[0x09] << 8);
			u32 ret = 0;

			if (rop & 0x8000)
			{
				// Mode 1: 1 palette x 32 pixels
				int pix_idx = offset;
				if (pix_idx < 32 && ACCESSING_BITS_0_7)
					ret = m_pegc.pattern[pix_idx];
				return ret;
			}
			else
			{
				// Mode 0: 32 pixels x 8 planes
				int plane = offset;
				if (plane < 8)
				{
					for (int i = 0; i < 32; i++)
					{
						if (BIT(m_pegc.pattern[i], plane))
							ret |= (1U << i);
					}
				}
				return ret;
			}
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			u16 rop = m_pegc.regs[0x08] | (m_pegc.regs[0x09] << 8);

			if (rop & 0x8000)
			{
				// Mode 1: 1 palette x 32 pixels
				int pix_idx = offset;

				if (pix_idx < 32 && ACCESSING_BITS_0_7)
					m_pegc.pattern[pix_idx] = data & 0xff;
			}
			else
			{
				m_pegc.pattern_mask = (mem_mask == 0xffffffff) ? 31 : 15;
				// Mode 0: 32 pixels x 8 planes
				int plane = offset;
				if (plane < 8)
				{
					for (int i = 0; i < 32; i++)
					{
						if (BIT(mem_mask, i))
						{
							if (BIT(data, i)) m_pegc.pattern[i] |= (1 << plane);
							else              m_pegc.pattern[i] &= ~(1 << plane);
						}
					}
				}
			}
		})
	);
}

// make sure the latch read doesn't occur mid cycle, 8253 needs this?
void pc9821_state::pit_latch_delay(offs_t offset, uint8_t data)
{
	if ((offset == 3) && !(data & 0x30))
	{
		m_pit_delay->adjust(attotime::from_hz(MAIN_CLOCK_X1/2));
		m_maincpu->spin_until_time(attotime::from_hz(MAIN_CLOCK_X1/2));
		m_maincpu->abort_timeslice();
		m_pit_latch_cmd = data;
		return;
	}
	m_pit->write(offset, data);
}

TIMER_CALLBACK_MEMBER(pc9821_state::pit_delay)
{
	m_pit->write(3, m_pit_latch_cmd);
}

void pc9821_state::pc9821_map(address_map &map)
{
	pc9801vm_map(map);
	map(0x00000000, 0x0009ffff).rw("simm", FUNC(pc9801_61_simm_device::read), FUNC(pc9801_61_simm_device::write));

	map(0x000da000, 0x000dbfff).ram(); // ide ram

	map(0x000a8000, 0x000bffff).rw(FUNC(pc9821_state::pc9821_grcg_gvram_r), FUNC(pc9821_state::pc9821_grcg_gvram_w));
	map(0x000e0000, 0x000e7fff).rw(FUNC(pc9821_state::grcg_gvram0_r), FUNC(pc9821_state::grcg_gvram0_w));
	map(0x000e0000, 0x000e7fff).view(m_pegc_mmio_view);
	m_pegc_mmio_view[0](0x000e0000, 0x000e7fff).m(*this, FUNC(pc9821_state::pegc_mmio_map));
	map(0x000e8000, 0x000fffff).m(m_ipl, FUNC(address_map_bank_device::amap16));

	map(0x00100000, 0x00efffff).rw("simm", FUNC(pc9801_61_simm_device::read_ext), FUNC(pc9801_61_simm_device::write_ext));
	map(0x00f00000, 0x00f7ffff).rw("cbus", FUNC(pc98_cbus_root_device::mem_15m_r), FUNC(pc98_cbus_root_device::mem_15m_w));
	map(0x00f00000, 0xffffffff).view(m_pegc_vram_view);
	m_pegc_vram_view[0](0x00f00000, 0x00f7ffff).ram().share("ext_gvram");
	m_pegc_vram_view[0](0xfff00000, 0xfff7ffff).ram().share("ext_gvram");

	map(0xffee8000, 0xffefffff).m(m_ipl, FUNC(address_map_bank_device::amap16));
	map(0xfffe8000, 0xffffffff).m(m_ipl, FUNC(address_map_bank_device::amap16));
	map(0x00f00000, 0x00ffffff).view(m_hole_15M_view);
	m_hole_15M_view[0](0x00f00000, 0x00ffffff).rw("simm", FUNC(pc9801_61_simm_device::read_15m_ext), FUNC(pc9801_61_simm_device::write_15m_ext));
}

void pc9821_state::pc9821_io(address_map &map)
{
	// later SW expects unmapped C-Bus accesses to return high for proper card detection
	// cfr. entax, amarankh, freebsd21, gods
	map.unmap_value_high();
	pc9801bx2_io(map);
	map(0x0000, 0x001f).rw(m_dmac, FUNC(am9517a_device::read), FUNC(am9517a_device::write)).umask32(0xff00ff00);
	map(0x0000, 0x001f).lr8(NAME([this] (offs_t o) { return BIT(o, 1) ? 0xff : pic_r(o); })).umask32(0x00ff00ff);
	map(0x0000, 0x001f).w(FUNC(pc9821_state::pic_w)).umask32(0x00ff00ff);  // i8259 PIC (bit 3 ON slave / master) / i8237 DMA
	map(0x0020, 0x0020).w(FUNC(pc9821_state::rtc_w));
	map(0x0022, 0x0022).lw8(NAME([this] (offs_t offset, u8 data) {
		// TODO: r/w to both ports, superset of uPD4990A
		// Reportedly buggy with DOS/Win95 off the bat, can use HRTIMER.SYS/BCKWHEAT.SYS as fallback
		if (BIT(data, 4))
			popmessage("rtc_w: extended uPD4993(A) mode enable %02x", data);
	}));
	map(0x0020, 0x002f).w(FUNC(pc9821_state::dmapg8_w)).umask32(0xff00ff00);
	map(0x0030, 0x0037).rw(m_ppi_sys, FUNC(i8255_device::read), FUNC(i8255_device::write)).umask32(0xff00ff00); //i8251 RS232c / i8255 system port
	map(0x0040, 0x0047).rw(m_ppi_prn, FUNC(i8255_device::read), FUNC(i8255_device::write)).umask32(0x00ff00ff);
	map(0x0040, 0x0043).rw(m_sio_kbd, FUNC(i8251_device::read), FUNC(i8251_device::write)).umask16(0xff00); //i8255 printer port / i8251 keyboard
//  map(0x0050, 0x0053).w(FUNC(pc9821_state::nmi_ctrl_w)).umask32(0x00ff00ff);
//  map(0x005c, 0x005f).r(FUNC(pc9821_state::timestamp_r)).nopw(); // artic
	map(0x005c, 0x005f).lw8([this](offs_t o) { m_maincpu->spin_until_time(attotime::from_hz(MAIN_CLOCK_X1/3)); m_maincpu->abort_timeslice();}, "bus delay"); // simulate bus delay
//  map(0x0060, 0x0063).rw(m_hgdc[0], FUNC(upd7220_device::read), FUNC(upd7220_device::write)).umask32(0x00ff00ff); //upd7220 character ports / <undefined>
//  map(0x0060, 0x0063).r(FUNC(pc9821_state::unk_r)).umask32(0xff00ff00); // mouse related (unmapped checking for AT keyb controller\PS/2 mouse?)
//  map(0x0064, 0x0064).w(FUNC(pc9821_state::vrtc_clear_w));
	map(0x0068, 0x006b).w(FUNC(pc9821_state::pc9821_video_ff_w)).umask32(0x00ff00ff); //mode FF / <undefined>
	map(0x006c, 0x006d).w(FUNC(pc9821_state::border_color_w)).umask16(0x00ff);
	map(0x006e, 0x006f).w(FUNC(pc9821_state::pc9821_mode_ff_w)).umask16(0x00ff);
	map(0x0070, 0x007f).r(m_pit, FUNC(pit8253_device::read)).umask16(0xff00);
	map(0x0070, 0x007f).w(FUNC(pc9821_state::pit_latch_delay)).umask16(0xff00);
//  map(0x0070, 0x007f).rw(FUNC(pc9821_state::grcg_r), FUNC(pc9821_state::grcg_w)).umask32(0x00ff00ff); //display registers "GRCG" / i8253 pit
	map(0x0090, 0x0093).m(m_fdc_2hd, FUNC(upd765a_device::map)).umask32(0x00ff00ff);
	map(0x0094, 0x0094).rw(FUNC(pc9821_state::fdc_2hd_2dd_ctrl_r<1>), FUNC(pc9821_state::fdc_2hd_2dd_ctrl_w<1>));
	map(0x00a0, 0x00af).rw(FUNC(pc9821_state::pc9821_a0_r), FUNC(pc9821_state::pc9821_a0_w)); //upd7220 bitmap ports / display registers
//  map(0x00b0, 0x00b3) PC9861k (serial port?)
//  map(0x00b9, 0x00b9) PC9861k
//  map(0x00bb, 0x00bb) PC9861k
//  map(0x00bc, 0x00bf).rw(FUNC(pc9821_state::fdc_mode_ctrl_r), FUNC(pc9821_state::fdc_mode_ctrl_w));
	map(0x00c8, 0x00cb).m(m_fdc_2hd, FUNC(upd765a_device::map)).umask32(0x00ff00ff);
	map(0x00cc, 0x00cc).rw(FUNC(pc9821_state::fdc_2hd_2dd_ctrl_r<0>), FUNC(pc9821_state::fdc_2hd_2dd_ctrl_w<0>));
//  map(0x00d8, 0x00df) AMD98 sound board, N/A for PC-9821
//  map(0x00f0, 0x00ff).rw(FUNC(pc9821_state::a20_ctrl_r), FUNC(pc9821_state::a20_ctrl_w)).umask32(0x00ff00ff);
//  map(0x0188, 0x018f).rw(FUNC(pc9821_state::pc9801_opn_r), FUNC(pc9821_state::pc9801_opn_w)); //ym2203 opn / <undefined>
//  map(0x018c, 0x018f) YM2203 OPN extended ports / <undefined>
//  map(0x0430, 0x0433).rw(FUNC(pc9821_state::ide_ctrl_r), FUNC(pc9821_state::ide_ctrl_w)).umask32(0x00ff00ff);
//  map(0x0438, 0x043b).rw(FUNC(pc9821_state::access_ctrl_r), FUNC(pc9821_state::access_ctrl_w));
//  map(0x043c, 0x043f).w(FUNC(pc9821_state::pc9801rs_bank_w)); //ROM/RAM bank (NEC)
//  map(0x043c, 0x043f) ROM/RAM bank (EPSON)
	map(0x0460, 0x0463).rw(FUNC(pc9821_state::window_bank_r), FUNC(pc9821_state::window_bank_w));
	map(0x04a0, 0x04af).w(FUNC(pc9821_state::pc9821_egc_w));
	map(0x04be, 0x04be).rw(FUNC(pc9821_state::fdc_3mode_r), FUNC(pc9821_state::fdc_3mode_w));
//  map(0x0640, 0x064f).rw(FUNC(pc9821_state::ide_cs0_r), FUNC(pc9821_state::ide_cs0_w));
//  map(0x0740, 0x074f).rw(FUNC(pc9821_state::ide_cs1_r), FUNC(pc9821_state::ide_cs1_w));
//  map(0x08e0, 0x08ea) <undefined> / EMM SIO registers
	map(0x09a0, 0x09a0).rw(FUNC(pc9821_state::ext2_video_ff_r), FUNC(pc9821_state::ext2_video_ff_w)); // GDC extended register r/w
//  map(0x09a8, 0x09a8) GDC 31KHz register r/w
//  map(0x0c07, 0x0c07) EPSON register w
//  map(0x0c03, 0x0c03) EPSON register 0 r
//  map(0x0c13, 0x0c14) EPSON register 1 r
//  map(0x0c24, 0x0c24) cs4231 PCM board register control
//  map(0x0c2b, 0x0c2b) cs4231 PCM board low byte control
//  map(0x0c2d, 0x0c2d) cs4231 PCM board hi byte control
	map(0x0ca0, 0x0ca0).lr8(NAME([] () { return 0xff; })); // high reso detection
//  map(0x0cc0, 0x0cc7) SCSI interface / <undefined>
//  map(0x0cfc, 0x0cff) PCI bus
	map(0x1e8c, 0x1e8f).noprw(); // TODO: IDE RAM switch
//  map(0x2*d2, 0x2*d2) default SB16 host access
	map(0x3fd8, 0x3fdf).r(m_pit, FUNC(pit8253_device::read)).umask16(0xff00);
	map(0x3fd8, 0x3fdf).w(FUNC(pc9821_state::pit_latch_delay)).umask16(0xff00);
//  map(0x7fd8, 0x7fdf).rw(m_ppi_mouse, FUNC(i8255_device::read), FUNC(i8255_device::write)).umask32(0xff00ff00);
//  map(0x841c, 0x8f1f).rw(FUNC(pc9821_state::sdip_r<0x0>), FUNC(pc9821_state::sdip_w<0x0>));
//  map(0xa460, 0xa46f) cs4231 PCM extended port / <undefined>
	map(0xbfdb, 0xbfdb).rw(FUNC(pc9821_state::mouse_freq_r), FUNC(pc9821_state::mouse_freq_w));
//  map(0xc0d0, 0xc0d3) MIDI port, option 0 / <undefined>
//  map(0xc4d0, 0xc4d3) MIDI port, option 1 / <undefined>
//  map(0xc8d0, 0xc8d3) MIDI port, option 2 / <undefined>
//  map(0xccd0, 0xccd3) MIDI port, option 3 / <undefined>
//  map(0xd0d0, 0xd0d3) MIDI port, option 4 / <undefined>
//  map(0xd4d0, 0xd4d3) MIDI port, option 5 / <undefined>
//  map(0xd8d0, 0xd8d3) MIDI port, option 6 / <undefined>
//  map(0xdcd0, 0xdcd3) MIDI port, option 7 / <undefined>
//  map(0xe0d0, 0xe0d3).r(FUNC(pc9821_state::midi_r)); // MIDI port, option 8 / <undefined>
//  map(0xe4d0, 0xe4d3) MIDI port, option 9 / <undefined>
//  map(0xe8d0, 0xe8d3) MIDI port, option A / <undefined>
//  map(0xecd0, 0xecd3) MIDI port, option B / <undefined>
//  map(0xf0d0, 0xf0d3) MIDI port, option C / <undefined>
//  map(0xf4d0, 0xf4d3) MIDI port, option D / <undefined>
//  map(0xf8d0, 0xf8d3) MIDI port, option E / <undefined>
//  map(0xfcd0, 0xfcd3) MIDI port, option F / <undefined>
}

/*
 * 98MATE A overrides
 */

void pc9821_mate_a_state::itf_43d_bank_w(offs_t offset, uint8_t data)
{
	// assume overlay disabled on writes to $43d
	m_bios_view.disable();
	pc9801vm_state::itf_43d_bank_w(offset, data);
}

void pc9821_mate_a_state::cbus_43f_bank_w(offs_t offset, uint8_t data)
{
	if ((data & 0xf8) == 0xe0)
	{
		logerror("C-Bus overlay set %02x\n", data);
		m_bios_view.select(data & 0x7);
		return;
	}

	// Exit setup mode disarms overlay with a 0xe8 write
	// (or writes are >> 1 and undocumented mem is wrong?)
	if ((data & 0xf8) == 0xe8)
	{
		logerror("C-Bus overlay disable (%02x)\n", data);
		m_bios_view.disable();
		return;
	}

	pc9801vm_state::cbus_43f_bank_w(offset, data);
}

// - os2warp3 expects a kanjiram flag to RAM $596 -> PCG offset 000ac429,
//   will otherwise moan for CPU not set High.
//   This traces back by POST routines setting that location with 0x80, then it successively
//   wipes out a good chunk of the area with KAC mode enabled.
// - pc98_cd:dstat_10 writes with KAC in dot access, for install screens and readme
uint8_t pc9821_mate_a_state::kanji_bank_r()
{
	return m_sdip->cg_access_r();
}

uint8_t pc9821as_state::kanji_bank_r()
{
	return m_ext_sdip->cg_access_r();
}

uint8_t pc9821_mate_a_state::kanji_r(offs_t offset)
{
	if (offset >= 0xad000 && offset <= 0xadfff)
		return m_nvram_ptr[offset - 0xad000];

	if (offset >= 0xaf000 && offset <= 0xaffff)
		return m_nvram_ptr[offset - 0xae000];

	return pc9821_state::kanji_r(offset);
}

void pc9821_mate_a_state::kanji_w(offs_t offset, uint8_t data)
{
	if (offset >= 0xad000 && offset <= 0xadfff)
		m_nvram_ptr[offset - 0xad000] = data;
	else if (offset >= 0xaf000 && offset <= 0xaffff)
		m_nvram_ptr[offset - 0xae000] = data;

	pc9821_state::kanji_w(offset, data);
}

void pc9821as_state::pc9821as_map(address_map &map)
{
	pc9821_map(map);
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	// TODO: remaining settings
	// pc9821as uses this
	m_bios_view[4](0x000f8000, 0x000fffff).rom().region("biosrom", 0x10000);
	// setup mode
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x18000);
}

void pc9821as_state::pc9821as_io(address_map &map)
{
	pc9821_io(map);
	// Ap, As, Ae and Af maps CPU mode bit 7 here (1) High/Low (0) Middle
	// Low selector is in $7fdd bit 2 (mouse PIO range) at least for As
	map(0x00f0, 0x00f0).lr8(NAME([] () { return 0x80; }));
	map(0x00f6, 0x00f6).lw8(NAME([this] (offs_t offset, u8 data) {
		a20_ctrl_w(3, data);
	}));

	map(0x0468, 0x0468).rw("ext_sdip", FUNC(pc98_ext_sdip_device::data_r), FUNC(pc98_ext_sdip_device::data_w));
	map(0x046a, 0x046a).w("ext_sdip", FUNC(pc98_ext_sdip_device::access_w));
	map(0x046c, 0x046c).w("ext_sdip", FUNC(pc98_ext_sdip_device::address_w));

	// disconnect regular SDIP access
	// should really go through C-Bus but don't expect anything mapping there.
	map(0x841c, 0x841f).select(0x300).unmaprw();
	map(0x881c, 0x881f).select(0x700).unmaprw();
	// TODO: specific MATE A local bus (overlays just like C-Bus?)
}

void pc9821_mate_a_state::pc9821ap2_map(address_map &map)
{
	pc9821_map(map);
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	// TODO: remaining settings
	m_bios_view[4](0x000f8000, 0x000fffff).rom().region("biosrom", 0x10000);
	// setup mode
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x18000);
	map(0x01000000, 0x04ffffff).rw("simm", FUNC(pc9801_61_simm_device::read_16m_ext), FUNC(pc9801_61_simm_device::write_16m_ext));
}

void pc9821_mate_a_state::pc9821ap2_io(address_map &map)
{
	pc9821_io(map);
	// TODO: we eventually need this override
	// $0535 specific access to begin with
}

/*
 * CanBe overrides
 */

void pc9821_canbe_state::itf_43d_bank_w(offs_t offset, uint8_t data)
{
	// assume overlay disabled on writes to $43d
	m_bios_view.disable();
	pc9801vm_state::itf_43d_bank_w(offset, data);
}

void pc9821_canbe_state::cbus_43f_bank_w(offs_t offset, uint8_t data)
{
	if ((data & 0xf8) == 0xe0)
	{
		logerror("C-Bus overlay set %02x\n", data);
		m_bios_view.select(data & 0x7);
		return;
	}

	// Exit setup mode disarms overlay with a 0xe8 write
	// (or writes are >> 1 and undocumented mem is wrong?)
	if ((data & 0xf8) == 0xe8)
	{
		logerror("C-Bus overlay disable (%02x)\n", data);
		m_bios_view.disable();
		return;
	}

	pc9801vm_state::cbus_43f_bank_w(offset, data);
}

void pc9821_canbe_state::hole_15m_control_w(offs_t offset, u8 data)
{
	// pc9821ce writes a 0x1f instead of the usual 0x04
	// will throw an extended GVRAM error if we don't remap it in the 15M range ...
	m_hole_15m = data;
	if (data == 0x1f)
		m_hole_15M_view.select(1);
	else if (BIT(data, 2))
		m_hole_15M_view.select(0);
	else
		m_hole_15M_view.disable();

	if (data & 0xfb && data != 0x1f)
		popmessage("hole_15m_control_w: undocumented trigger %02x", data);
}

void pc9821_canbe_state::pc9821ce_map(address_map &map)
{
	pc9821_map(map);
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x18000);

	m_hole_15M_view[1](0x00f00000, 0x00ffffff).rw("simm", FUNC(pc9801_61_simm_device::read_15m_ext), FUNC(pc9801_61_simm_device::write_15m_ext));
	m_hole_15M_view[1](0x00f00000, 0x00f7ffff).ram().share("ext_gvram");
}

void pc9821_canbe_state::pc9821ce_io(address_map &map)
{
	pc9821_io(map);
	map(0x00f6, 0x00f6).lw8(NAME([this] (offs_t offset, u8 data) {
		if (data == 0xa0 || data == 0xe0)
			m_sdip->bank_w(BIT(data, 6));
		else
			a20_ctrl_w(3, data);
	}));
}

void pc9821_canbe_state::pc9821cx3_map(address_map &map)
{
	pc9821_map(map);
	// TODO: overwritten by C-bus mapping, but definitely tested as RAM on POST
	// map(0x000c0000, 0x000dffff).ram();
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	// TODO: remaining settings
	// bp 0xfd25a,1,{eax |= 0x91;g}
	m_bios_view[4](0x000f8000, 0x000fffff).rom().region("biosrom", 0x38000);
//  m_bios_view[5](0x000f8000, 0x000fffff).rom().region("biosrom", 0x30000);
	// setup mode
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x40000);

	// NEC PC-9800 series logo (same place as view 4?)
	m_bios_view[8](0x000f8000, 0x000fffff).rom().region("biosrom", 0x38000);
	// Computer GFXs
	m_bios_view[14](0x000f8000, 0x000fffff).rom().region("biosrom", 0x20000);
}

void pc9821_canbe_state::pc9821cx3_io(address_map &map)
{
	pc9821_io(map);
	// TODO: MBCFG index/data devices (as C-Bus option)
//  map(0x0411, 0x0411) index
//  map(0x0413, 0x0413) data
//  map(0x0b00, 0x0b00) index
//  map(0x0b02, 0x0b02) data
	map(0x043d, 0x043d).w(FUNC(pc9821_canbe_state::itf_43d_bank_w));
	// TODO: uses its own banking scheme to accomodate extra GFX ROM size
	map(0x043f, 0x043f).lw8(NAME([this] (offs_t offset, u8 data) {
		if ((data & 0xf8) == 0xe0)
		{
			logerror("C-Bus overlay set %02x\n", data);
			m_bios_view.select(data & 0x7);
			return;
		}

		if ((data & 0xf8) == 0xe8)
		{
			logerror("C-Bus overlay set %02x\n", data);
			m_bios_view.select((data & 0x7) | 8);
			return;
		}

		pc9801vm_state::cbus_43f_bank_w(offset, data);
	}));
}

/*
 * Mate X overrides
 */

void pc9821_mate_x_state::itf_43d_bank_w(offs_t offset, uint8_t data)
{
	m_bios_view.disable();
	pc9801vm_state::itf_43d_bank_w(offset, data);
}

void pc9821_mate_x_state::cbus_43f_bank_w(offs_t offset, uint8_t data)
{
	if ((data & 0xf8) == 0xe0)
	{
		logerror("C-Bus overlay set %02x\n", data);
		m_bios_view.select(data & 0x7);
		return;
	}

	// Exit setup mode disarms overlay with a 0xe8 write
	// (or writes are >> 1 and undocumented mem is wrong?)
	if ((data & 0xf8) == 0xe8)
	{
		logerror("C-Bus overlay disable (%02x)\n", data);
		m_bios_view.disable();
		return;
	}
	pc9801vm_state::cbus_43f_bank_w(offset, data);
}

void pc9821_mate_x_state::pc9821xe10_map(address_map &map)
{
	pc9821_map(map);
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	// TODO: remaining settings (banking to ACFG)
	m_bios_view[4](0x000f8000, 0x000fffff).rom().region("biosrom", 0x10000);
	// setup mode
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x18000);
	map(0x01000000, 0x04ffffff).rw("simm", FUNC(pc9801_61_simm_device::read_16m_ext), FUNC(pc9801_61_simm_device::write_16m_ext));
}

void pc9821_mate_x_state::pc9821xe10_io(address_map &map)
{
	pc9821_io(map);
	// TODO: $0534 bit 0 used for system wide soft reset here, exiting from setup mode
	// TODO: branches often on bit 6 at POST, xe10/bx4 identifier?
	map(0x063d, 0x063d).lr8(NAME([] () {
		return 0;
	}));
	// NOTE: bit 3 is used as a POR reset flag
	map(0x9894, 0x9894).lrw8(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				logerror("$9894: read\n");
			return m_port9894;
		}),
		NAME([this] (offs_t offset, u8 data) {
			logerror("$9894: write %02x\n", data);
			m_port9894 = data;
		})
	);
}

void pc9821_valuestar_state::pc9821v166_map(address_map &map)
{
	pc9821_map(map);
	map(0x000f8000, 0x000fffff).view(m_bios_view);
	// TODO: assumed to be in reverse order, trying to setup PnP looks natural in early stage.
	//m_bios_view[0](0x000f8000, 0x000fffff).rom().region("biosrom", 0x38000);
	//m_bios_view[2](0x000f8000, 0x000fffff).rom().region("biosrom", 0x28000);
	m_bios_view[6](0x000f8000, 0x000fffff).rom().region("biosrom", 0x08000);
	//m_bios_view[7](0x000f8000, 0x000fffff).rom().region("biosrom", 0x00000);
	map(0x01000000, 0x07ffffff).rw("simm", FUNC(pc9801_61_simm_device::read_16m_ext), FUNC(pc9801_61_simm_device::write_16m_ext));
}


static INPUT_PORTS_START( pc9821 )
	PORT_START("DSW1")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw1_r))

	// HACK: should read from SDIP dsw2_r
	// will break pc9821 for parity check, cfr. dump notes
	PORT_START("DSW2")
	PORT_DIPNAME( 0x01, 0x00, "DSW2" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x00, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x00, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x00, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, "GDC clock" )
	PORT_DIPSETTING(    0x80, "2.5 MHz" )
	PORT_DIPSETTING(    0x00, "5 MHz" )
	// PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw2_r))

	PORT_START("DSW3")
	PORT_BIT( 0x23, IP_ACTIVE_LOW, IPT_CUSTOM ) //PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw3_r))

	// TODO: make a mouse device, not unlike pc9801_epson.cpp
	PORT_START("MOUSE_X")
	PORT_BIT( 0xff, 0x00, IPT_MOUSE_X ) PORT_SENSITIVITY(30) PORT_KEYDELTA(30)

	PORT_START("MOUSE_Y")
	PORT_BIT( 0xff, 0x00, IPT_MOUSE_Y ) PORT_SENSITIVITY(30) PORT_KEYDELTA(30)

	PORT_START("MOUSE_B")
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_CODE(MOUSECODE_BUTTON2) PORT_NAME("Mouse Right Button")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_CODE(MOUSECODE_BUTTON3) PORT_NAME("Mouse Middle Button")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_CODE(MOUSECODE_BUTTON1) PORT_NAME("Mouse Left Button")

	PORT_START("BIOS_LOAD")
	PORT_BIT( 0x03, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_CONFNAME( 0x04, 0x00, "Load IDE BIOS" )
	PORT_CONFSETTING(    0x00, DEF_STR( Yes ) )
	PORT_CONFSETTING(    0x04, DEF_STR( No ) )
INPUT_PORTS_END

static INPUT_PORTS_START( pc9821as )
	PORT_INCLUDE( pc9821 )

	PORT_MODIFY("DSW1")
//  PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM )
	PORT_BIT( 0x73, IP_ACTIVE_LOW, IPT_CUSTOM )

	PORT_MODIFY("DSW2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM )

	PORT_MODIFY("DSW3")
	PORT_BIT( 0x23, IP_ACTIVE_LOW, IPT_CUSTOM ) //PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw3_r))
INPUT_PORTS_END

static INPUT_PORTS_START( pc9821ap2 )
	PORT_INCLUDE( pc9821 )

	PORT_MODIFY("DSW2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw2_r))

//  PORT_MODIFY("DSW3")
//  PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw3_r))
INPUT_PORTS_END

// works better without the SDIP hack
static INPUT_PORTS_START( pc9821ce )
	PORT_INCLUDE( pc9821 )

	PORT_MODIFY("DSW2")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw2_r))

	PORT_MODIFY("DSW3")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_CUSTOM_DEVICE_MEMBER("sdip", FUNC(pc98_sdip_device::dsw3_r))
INPUT_PORTS_END


MACHINE_START_MEMBER(pc9821_state,pc9821)
{
	MACHINE_START_CALL_MEMBER(pc9801bx2);

	m_pit_delay = timer_alloc(FUNC(pc9821_state::pit_delay), this);

	save_item(STRUCT_MEMBER(m_pegc, pal_entry));
	save_pointer(NAME(m_pegc.r), 0x100);
	save_pointer(NAME(m_pegc.g), 0x100);
	save_pointer(NAME(m_pegc.b), 0x100);
	save_item(STRUCT_MEMBER(m_pegc, bank), 2);
	save_item(STRUCT_MEMBER(m_pegc, packed_mode));
	save_pointer(NAME(m_pegc.regs), 0x100);
	save_pointer(NAME(m_pegc.lastdata), 64);
	save_pointer(NAME(m_pegc.pattern), 32);
	save_item(STRUCT_MEMBER(m_pegc, pattern_mask));
	save_item(STRUCT_MEMBER(m_pegc, lastdatalen));
	save_item(STRUCT_MEMBER(m_pegc, remain));
	save_item(STRUCT_MEMBER(m_pegc, first_process_w));
	save_item(STRUCT_MEMBER(m_pegc, first_process_r));
	save_item(STRUCT_MEMBER(m_pegc, latch_valid));
	save_pointer(NAME(m_pegc.shift_buffer), 64);
	save_item(STRUCT_MEMBER(m_pegc, shift_cnt));

	// ...
}

void pc9821_mate_a_state::sram_init()
{
	const u32 nvram_size = 0x2000;

	m_nvram_ptr = std::make_unique<uint8_t[]>(nvram_size);
	m_nvram->set_base(m_nvram_ptr.get(), nvram_size);
}

MACHINE_START_MEMBER(pc9821_mate_a_state,pc9821ap2)
{
	MACHINE_START_CALL_MEMBER(pc9821);

	sram_init();
	// ...
}

MACHINE_START_MEMBER(pc9821_canbe_state,pc9821_canbe)
{
	MACHINE_START_CALL_MEMBER(pc9821);

	// ...
}

MACHINE_START_MEMBER(pc9821_mate_x_state,pc9821xe10)
{
	MACHINE_START_CALL_MEMBER(pc9821);

	// TODO: needs identifier flag being set here
}


MACHINE_RESET_MEMBER(pc9821_state,pc9821)
{
	MACHINE_RESET_CALL_MEMBER(pc9801rs);

	m_pc9821_window_bank = 0x08;
	m_pegc.latch_valid = false;
	m_pegc_mmio_view.disable();
}

MACHINE_RESET_MEMBER(pc9821_mate_a_state,pc9821ap2)
{
	MACHINE_RESET_CALL_MEMBER(pc9821);

	m_bios_view.disable();
}

MACHINE_RESET_MEMBER(pc9821_canbe_state,pc9821_canbe)
{
	MACHINE_RESET_CALL_MEMBER(pc9821);

	m_bios_view.disable();
}

MACHINE_RESET_MEMBER(pc9821_mate_x_state,pc9821xe10)
{
	MACHINE_RESET_CALL_MEMBER(pc9821);

	m_bios_view.disable();
}

/*
 *
 * 98MULTi
 *
 */

void pc9821_state::pc9821(machine_config &config)
{
	// TODO: specs for a vanilla MULTi doesn't match
	// should be 386sx at 20 MHz, this may be "just" an hacked BX4 instead by judging at
	// what it access downstream
	pc9801rs(config);
	const auto xtal = BASE_CLOCK / 2;
	I486(config.replace(), m_maincpu, xtal); // unknown clock
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	m_pit->set_clk<0>(MAIN_CLOCK_X2);
	m_pit->set_clk<1>(MAIN_CLOCK_X2);
	m_pit->set_clk<2>(MAIN_CLOCK_X2);

	// FIXME: set clock to SCLK1 clock frequency
	PC98_CBUS_SLOT(config.replace(), "cbus:0", 0, "cbus", pc98_cbus_devices, "pc9801_86");

	MCFG_MACHINE_START_OVERRIDE(pc9821_state, pc9821)
	MCFG_MACHINE_RESET_OVERRIDE(pc9821_state, pc9821)

	m_dmac->set_clock(xtal); // unknown clock

	PALETTE(config.replace(), m_palette, FUNC(pc9821_state::palette_init), 16 + 16 + 256);

	// win95 expects to be A revision, otherwise it will overlay startup text prompts over desktop GFX
	// NOTE: possibly this bump happened around PC-9801BX series
	UPD7220A(config.replace(), m_hgdc[0], 21.0526_MHz_XTAL / 8, "screen");
	UPD7220A(config.replace(), m_hgdc[1], 21.0526_MHz_XTAL / 8, "screen");
	config_video(config);

	PC98_119_KBD(config.replace(), m_keyb, 0);
	m_keyb->rxd_callback().set("sio_kbd", FUNC(i8251_device::write_rxd));

//  m_hgdc[1]->set_display_pixels(FUNC(pc9821_state::pegc_display_pixels));

	PC98_SDIP(config, "sdip");

	// RAM 1.6MB (S1) / 3.6 (S2) ~ 15M (with dedicated 10MB module)
	config.device_remove("simm");
	PC9801_61_SIMM(config, "simm", pc9821_simm_options, "2mb");
//  m_ram->set_default_size("2M");
//  m_ram->set_extra_options("4M,8M,14M,15M");
}

/*
 *
 * 98 MATE A
 *
 */

void pc9821as_state::pc9821as(machine_config &config)
{
	pc9821(config);
	const XTAL xtal = XTAL(33'000'000);
	I486(config.replace(), m_maincpu, xtal); // i486dx
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821as_state::pc9821as_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821as_state::pc9821as_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// 9821Ap, As, Ae has no dips to port A but reads back written content
	m_ppi_sys->in_pa_callback().set(m_ppi_sys, FUNC(i8255_device::pa_r));

	MCFG_MACHINE_START_OVERRIDE(pc9821as_state, pc9821ap2)
	MCFG_MACHINE_RESET_OVERRIDE(pc9821as_state, pc9821ap2)

	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_1);

	// RAM 3.6 MB ~ 14.6 MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821_simm_options, "4mb");
//  m_ram->set_default_size("4M");
//  m_ram->set_extra_options("8M,14M,15M");

	// FIXME: set clock to SCLK1 clock frequency
	PC98_CBUS_SLOT(config.replace(), "cbus:0", 0, "cbus", pc98_cbus_devices, nullptr);
	PC98_CBUS_SLOT(config, "cbus:mb1", 0, "cbus", pc98_cbus_devices, "sound_pc9821ce", true);

	config.device_remove("sdip");
	PC98_EXT_SDIP(config, m_ext_sdip);

}

void pc9821_mate_a_state::pc9821ap2(machine_config &config)
{
	pc9821(config);
	const XTAL xtal = XTAL(66'000'000);
	I486(config.replace(), m_maincpu, xtal); // i486dx2
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_a_state::pc9821ap2_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_a_state::pc9821ap2_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	//pit_clock_config(config, xtal / 4); // unknown, fixes timer error at POST

	MCFG_MACHINE_START_OVERRIDE(pc9821_mate_a_state, pc9821ap2)
	MCFG_MACHINE_RESET_OVERRIDE(pc9821_mate_a_state, pc9821ap2)

	// 80486DX2 66MHz
	// DOS 5.0, Windows 3.1
	// minimum RAM 3.6MB (U2) / 7.6MB (C9T)
	// maximum RAM 71.6MB / 73.6MB (U8W / C9W)
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "4mb");
//  m_ram->set_default_size("4M");
//  m_ram->set_extra_options("8M,14M,32M,64M,72M,74M");

	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_1);

	// 340MB HD
	// Expansion slot C-BUS4 (4)
	// (optional) WAB Graphics controller S3 86C928 (1MB VRAM) or Matrox MGA-II (2MB VRAM)
}

/*
 *
 * 98 MULTi (CanBe)
 *
 */

void pc9821_canbe_state::pc9821ce(machine_config &config)
{
	pc9821(config);
	const XTAL xtal = XTAL(25'000'000);
	I486(config.replace(), m_maincpu, xtal); // i486sx
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_canbe_state::pc9821ce_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_canbe_state::pc9821ce_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// 1.6MB ~ 14.6MB model S1
	// 5.6MB ~ 14.6MB model S2
	PC9801_61_SIMM(config.replace(), "simm", pc9821_simm_options, "2mb");
//  m_ram->set_default_size("2M");
//  m_ram->set_extra_options("6M,8M,14M,15M");

	// pc9801-86 (built-in)
	// FIXME: set clock to SCLK1 clock frequency
	PC98_CBUS_SLOT(config.replace(), "cbus:0", 0, "cbus", pc98_cbus_devices, nullptr);
	PC98_CBUS_SLOT(config, "cbus:mb1", 0, "cbus", pc98_cbus_devices, "sound_pc9821ce", true);

	// 3.5 x2
	config_floppy_35hd(config);

	MCFG_MACHINE_START_OVERRIDE(pc9821_canbe_state, pc9821_canbe);
	MCFG_MACHINE_RESET_OVERRIDE(pc9821_canbe_state, pc9821_canbe);
}

//void pc9821_canbe_state::pc9821ce2(machine_config &config)
//{
//  pc9821ce(config);
//  m_cbus[0]->set_default_option("pc9801_118");
//}

void pc9821_canbe_state::pc9821cx3(machine_config &config)
{
	pc9821(config);
	const XTAL xtal = XTAL(100'000'000); // Pentium, 512 kB second cache option RAM
	PENTIUM(config.replace(), m_maincpu, xtal);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_canbe_state::pc9821cx3_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_canbe_state::pc9821cx3_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	//pit_clock_config(config, xtal / 4); // unknown, fixes timer error at POST

//  m_cbus[0]->set_default_option(nullptr);
	// FIXME: set clock to SCLK1 clock frequency
	PC98_CBUS_SLOT(config.replace(), "cbus:0", 0, "cbus", pc98_cbus_devices, nullptr);
	PC98_CBUS_SLOT(config, "cbus:mb1", 0, "cbus", pc98_cbus_devices, "sound_pc9821cx3", true);

	MCFG_MACHINE_START_OVERRIDE(pc9821_canbe_state, pc9821_canbe);
	MCFG_MACHINE_RESET_OVERRIDE(pc9821_canbe_state, pc9821_canbe);

	// RAM 16MB ~ 128MB
	// TODO: really regular SIMM over PCI
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");
//  RAM(config.replace(), m_ram).set_default_size("16M").set_extra_options("32M,64M,128M");

	// VLSI Supercore594 (Wildcat) PCI 2.0
	// GD5440
	// built-in 3.5 floppy x 1
	// file bay with built-in CD-Rom (4x)
	// HDD with pre-installed software (850MB, 1.2GB)

	// "general purpose slot" x 3, 1 fitted (all C-Bus apparently, so no PCI slot)
	// PC-9821CB-B04, on dedicated bus (Fax/Modem 14'400 bps) and IrDA board (115'200 bps)
	// Optional PC-9821C3-B02 MIDI board, on dedicated bus

	// TODO: config space not really provided, assume same as 3rd gen PCI
	// Inited with 00 -> 06 -> 07 -> 05 order, which would match this arrangement
	PCI_ROOT(config, "pci");
//  WILDCAT_HOST(config, "pci:00.0", 0, "maincpu", 128*1024*1024);
	// set_ids_host(0x10040007, xx, 0x00000000);

	// 内蔵ｱｸｾﾗﾚｰﾀﾌﾞﾘｯﾁﾞ / built-in accelerator bridge according to undocumented mem
//  PC98_VLBRIDGE(config, "pci:05.0", 0);
	// set_ids(0x10330016, xx, 0x068000 or 0x030002, 0x10330016);

	// Cバスブリッヂ
//  PC98_CBUS_BRIDGE(config, "pci:06.0", 0);
	// set_ids(0x10330001, xx, 0x068000, 0x10330001);

	// 98ｸﾞﾗﾌｨｯｸｽ
//  PC98_COREGRAPH(config, "pci:07.0", 0);
	// set_ids(0x10330009, xx, 0x038000, 0x10330009);

	// PCI slot(s) starts at 0xb
}

void pc9821_canbe_state::pc9821cx2(machine_config &config)
{
	pc9821cx3(config);
	m_maincpu->set_clock(75'000'000);

	// same as above except for:
	// - minimum RAM (8MB here)
	// - both FAX and MIDI boards are optionals
}

/*
 *
 * CEREB
 *
 */

// ...

/*
 *
 * 98 MATE B
 *
 */

// ...

/*
 *
 * 98 MATE X
 *
 */

//void pc9821_mate_x_state::pc9821xs(machine_config &config)
//{
//  pc9821(config);
//  const XTAL xtal = XTAL(66'000'000);
//  I486(config.replace(), m_maincpu, xtal); // i486dx2
//  m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_x_state::pc9821_map);
//  m_maincpu->set_addrmap(AS_IO, &pc9821_mate_x_state::pc9821_io);
//  m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));
//}

void pc9821_mate_x_state::pc9821xa16(machine_config &config)
{
	pc9821(config);
	PENTIUM(config.replace(), m_maincpu, 166'000'000); // Pentium P54C, secondary cache 256KB/512KB
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_x_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_x_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// Xa16/R specs
	// 16MB ~ 128MB F.P.DRAM
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");
//  RAM(config.replace(), m_ram).set_default_size("16M").set_extra_options("32M,64M,128M");

	// VLSI Supercore594 (PCI rev 2.0)
	// S3 manufactured Trident TGUI9680XGi with 2MB VRAM (on board PCI)
	// 3.5" floppy x1
	// 3 C-Bus slots (one occupied by "K12")
	// 2 PCI slots
	// 1.2GB HDD
	// CD-Rom x4

	PCI_ROOT(config, "pci");
	// ...

	// Xa16/W specs (same as above except)
	// Intel I430HX (PCI rev 2.1)
	// 32MB ~ 256MB ECC compatible EDO DRAM
	// S3 manufactured Trident TGUI9682XGi with 2MB VRAM (on board PCI)
	// 100Base-TX / 10Base-T ethernet (on board PCI)
	// 1.6GB HDD
	// CD-Rom x6 or x8
}

void pc9821_mate_x_state::pc9821xa7(machine_config &config)
{
	pc9821xa16(config);
	m_maincpu->set_clock(75'000'000);

	// uses Wildcat specs
}

void pc9821_mate_x_state::pc9821xv13(machine_config &config)
{
	pc9821(config);
	PENTIUM(config.replace(), m_maincpu, 133'000'000); // Pentium, secondary cache 256KB/512KB
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_x_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_x_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// RAM 16MB ~ 128MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");
//  RAM(config.replace(), m_ram).set_default_size("16M").set_extra_options("32M,64M,128M");

	// Xv13/R identical to Xa16/R specs with an extra C-Bus slot

	// Xv13/W identical to Xa16/W specs with MGA-2064W as PCI GFX card
	// PCI rev 2.0 (VLSI Supercore596 Wildcat) or 2.1 (Intel 430HX)
	// assume same as 3rd gen PCI specs
	PCI_ROOT(config, "pci");
	// ...
}

void pc9821_mate_x_state::pc9801bx4(machine_config &config)
{
	pc9821(config);
	// Intel or AMD 486DX2
	// or Pentium Overdrive at 63 MHz on BX4/U2-P variant
	I486(config.replace(), m_maincpu, 66'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_x_state::pc9821xe10_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_x_state::pc9821xe10_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// RAM 2MB ~ 64MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");

	config_floppy_35hd(config);

	MCFG_MACHINE_START_OVERRIDE(pc9821_mate_x_state, pc9821xe10);
	MCFG_MACHINE_RESET_OVERRIDE(pc9821_mate_x_state, pc9821xe10);

	// WAB: GD5430
}

// pc9821xe10: 100 MHz Intel or AMD DX4, 1 x 3.5" floppy drive
// or Pentium Overdrive at 83 MHz on variant

/*
 *
 * 98 MATE VALUESTAR
 *
 */

void pc9821_valuestar_state::pc9821v166(machine_config &config)
{
	pc9821(config);
	// Pentium MMX, secondary cache 256KB
	PENTIUM_MMX(config.replace(), m_maincpu, 166'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_valuestar_state::pc9821v166_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_valuestar_state::pc9821xe10_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// RAM 32MB ~ 64MB, SDRAM
	// DIMM slot x1 / SIMM slot x 2
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "32mb");

	// 3.5" x1 floppy
	config_floppy_35hd(config);

//  MCFG_MACHINE_START_OVERRIDE(pc9821_valuestar_state, pc9821xe10);
//  MCFG_MACHINE_RESET_OVERRIDE(pc9821_valuestar_state, pc9821xe10);

	PCI_ROOT(config, "pci");
	// Intel 430VX Triton VX, PCI rev 2.1

	// WAB MGA-1064SG Mystique with 2 MB VRAM (built in main body, fitting 1 PCI slot)
	// built-in hard disk 2GB
	// built-in CD-ROM 8x, in file-bay
	// USB x2 (TODO: which type?)
	// 1x empty PCI slot
	// 2x C-Bus slots, 1 occupied by a FAX/modem board (33600 bps)
}

void pc9821_valuestar_state::pc9821v200(machine_config &config)
{
	pc9821v166(config);
	m_maincpu->set_clock(200'000'000);

	// hard disk 3GB
	// 16x CD-ROM
	// upper RAM limit bumped to 128MB
}

/*
 *
 * 98 MATE R / MATE SERVER
 *
 */

void pc9821_mate_r_state::pc9821ra20(machine_config &config)
{
	pc9821(config);
	PENTIUM_PRO(config.replace(), m_maincpu, 200'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_r_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_r_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// 16MB ~ 128MB F.P.DRAM for /N12 or 32MB ~ 256MB ECC compatible EDO DRAM for /N30
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");
//  RAM(config.replace(), m_ram).set_default_size("16M").set_extra_options("32M,64M,128M");

	// Intel 440FX
	PCI_ROOT(config, "pci");
	// ...

	// S3 manufactured Trident TGUI9682XGi with 2MB VRAM (on board PCI)
	// 1.2GB HDD for /N12 or 3GB for /N30
	// CD-Rom x6 or x8
	// 100Base-TX / 10Base-T ethernet (on board PCI)
}

void pc9821_mate_r_state::pc9821ra266(machine_config &config)
{
	pc9821(config);
	const double xtal = 266'000'000;
	PENTIUM2(config.replace(), m_maincpu, xtal);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_r_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_r_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));
	// 512KB CPU cache RAM

	// 32MB, max 256 MB (ECC EDO RAM)
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "32mb");
//  RAM(config.replace(), m_ram).set_default_size("32M").set_extra_options("64M,128M,192M,256M");

	// Intel 440FX
	PCI_ROOT(config, "pci");
	// ...

	// Trident TGUI9682XGi + integrated 98 gfx card
	// 3x cbus + 2x PCI slots
	// 3GB HDD
	// 16x CD-ROM
	// 3.5" floppy x 1
	// built-in ethernet 100BASE-TX/10BASE-T

	// PC-9821Ra266/M30R has been re-released in 1998,
	// unknown differences other than having Win98 pre-installed
}

void pc9821_mate_r_state::pc9821ra333(machine_config &config)
{
	pc9821(config);
	const double xtal = 333'000'000;

	PENTIUM2(config.replace(), m_maincpu, xtal); // actually Celeron
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_r_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_r_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));
	// 128KB CPU cache RAM

	// ECC EDO RAM 32MB ~ 256 MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "64mb");
//  RAM(config.replace(), m_ram).set_default_size("32M").set_extra_options("64M,128M,192M,256M");

	// Trident TGUI9682XGi + integrated 98 gfx card
	// 3x cbus + 2x PCI slots
	// 6GB HDD
	// 3.5"x1, 24xCD-ROM
	// built-in ethernet 100BASE-TX/10BASE-T

	PCI_ROOT(config, "pci");
	// ...
}

void pc9821_mate_r_state::pc9821ra40(machine_config &config)
{
	pc9821(config);
	const double xtal = 400'000'000;

	// 128KB CPU cache RAM
	PENTIUM2(config.replace(), m_maincpu, xtal); // actually Celeron
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_mate_r_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_mate_r_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// ECC EDO DRAM 32MB ~ 256 MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "64mb");
//  RAM(config.replace(), m_ram).set_default_size("32M").set_extra_options("64M,128M,192M,256M");

	// Trident TGUI9682XGi + integrated 98 gfx card
	// 3x cbus + 2x PCI slots
	// 8GB HDD
	// 3.5"x1, CD-ROM with undisclosed speed (TBD)
	// built-in ethernet 100BASE-TX/10BASE-T

	// Intel 440FX "Natoma"
	PCI_ROOT(config, "pci");
	// ...
}


/*
 *
 * 9821 NOTE machine configs
 *
 */

void pc9821_note_lavie_state::pc9821nr15(machine_config &config)
{
	pc9821(config);
//  const XTAL xtal = XTAL(150'000'000);
	const double xtal = 150000000;
	PENTIUM_PRO(config.replace(), m_maincpu, xtal); // unsure if normal or pro, clock and cache size suggests latter
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_note_lavie_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_note_lavie_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));
	// 256KB CPU cache RAM

	// EDO RAM 16MB ~ 256MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "16mb");
//  RAM(config.replace(), m_ram).set_default_size("16M").set_extra_options("32M,64M,128M");

	// TFT 12.1 screen with 800x600 max resolution
	// Trident Cyber9385 Flat Panel Controller (SVGA, PCI?)
	// -86 board
	// PCI TypeII x 2 (Type III x 1)
	// C-Bus x 1 or ZV port (?)
	// 1GB or 1.4GB HDD
	// 8x/11x CD-ROM
	// Optional FAX
}

void pc9821_note_lavie_state::pc9821nr166(machine_config &config)
{
	pc9821(config);
	const double xtal = 166000000;
	// 256KB CPU cache RAM
	PENTIUM_MMX(config.replace(), m_maincpu, xtal);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_note_lavie_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_note_lavie_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	// EDO RAM 32MB ~ 256MB
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "32mb");
//  RAM(config.replace(), m_ram).set_default_size("32M").set_extra_options("64M,128M");

	// TFT 13.3 screen with 1024x768 resolution
	// Trident Cyber9385 Flat Panel Controller (SVGA, PCI?)
	// PCI TypeII x 2 (Type III x 1)
	// C-Bus x 1 or ZV port (?)
	// 3GB HDD
	// Has FAX or ethernet 100BASE-TX/10BASE-T (depending on submodel type)
}

void pc9821_note_lavie_state::pc9821nw150(machine_config &config)
{
	pc9821(config);
	const double xtal = 150000000;
	PENTIUM_MMX(config.replace(), m_maincpu, xtal);
	m_maincpu->set_addrmap(AS_PROGRAM, &pc9821_note_lavie_state::pc9821_map);
	m_maincpu->set_addrmap(AS_IO, &pc9821_note_lavie_state::pc9821_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));
	// 256KB CPU cache RAM

	// EDO RAM 32MB ~ 64M
	PC9801_61_SIMM(config.replace(), "simm", pc9821ap2_simm_options, "32mb");
//  RAM(config.replace(), m_ram).set_default_size("32M").set_extra_options("64M");

	// TFT 12.1 screen with 800x600 resolution & true color
	// Trident Cyber9385-1 Flat Panel Controller (SVGA, PCI?)
	// built-in CD-Rom x16
	// equivalent sound board -86 built-in
	// PCI TypeII x 2 (Type III x 1)
	// C-Bus x 1 or ZV port (?)
	// 2GB HDD (max 31.51GB)
	// has composite video output
	// Has 33.6Kbps FAX
	// Ni-cd (?) battery with 1.5 ~ 2.3 hours of duration
}

// TODO: this shouldn't be necessary for any 9821
// They all have one form or another of internal IDE BIOS instead.
#define LOAD_IDE_ROM \
	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) ) \
	ROM_LOAD( "d8000.rom", 0x0000, 0x2000, BAD_DUMP CRC(5dda57cc) SHA1(d0dead41c5b763008a4d777aedddce651eb6dcbb) ) \
	ROM_IGNORE( 0x2000 ) \
	ROM_IGNORE( 0x2000 ) \
	ROM_IGNORE( 0x2000 )

// all of these are half size :/
#define LOAD_KANJI_ROMS(_ram_fill_) \
	ROM_REGION( 0x80000, "raw_kanji", ROMREGION_ERASEFF ) \
	ROM_LOAD16_BYTE( "24256c-x01.bin", 0x00000, 0x4000, BAD_DUMP CRC(28ec1375) SHA1(9d8e98e703ce0f483df17c79f7e841c5c5cd1692) ) \
	ROM_CONTINUE(                      0x20000, 0x4000  ) \
	ROM_LOAD16_BYTE( "24256c-x02.bin", 0x00001, 0x4000, BAD_DUMP CRC(90985158) SHA1(78fb106131a3f4eb054e87e00fe4f41193416d65) ) \
	ROM_CONTINUE(                      0x20001, 0x4000  ) \
	ROM_LOAD16_BYTE( "24256c-x03.bin", 0x40000, 0x4000, BAD_DUMP CRC(d4893543) SHA1(eb8c1bee0f694e1e0c145a24152222d4e444e86f) ) \
	ROM_CONTINUE(                      0x60000, 0x4000  ) \
	ROM_LOAD16_BYTE( "24256c-x04.bin", 0x40001, 0x4000, BAD_DUMP CRC(5dec0fc2) SHA1(41000da14d0805ed0801b31eb60623552e50e41c) ) \
	ROM_CONTINUE(                      0x60001, 0x4000  ) \
	ROM_REGION( 0x100000, "kanji", _ram_fill_ ) \
	ROM_REGION( 0x80000, "new_chargen", ROMREGION_ERASEFF )

/*
98MATE A - 80486SX 25

TODO: should access SDIP from $00f6, most likely a partial A Mate dump instead

Retire not yet done because we depend on this as a base for this driver.

*/

ROM_START( pc9821 )
	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// baddump: has no code for setup mode
	ROM_LOAD( "itf.rom",  0x10000, 0x08000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
	ROM_LOAD( "bios.rom", 0x18000, 0x18000, BAD_DUMP CRC(34a19a59) SHA1(2e92346727b0355bc1ec9a7ded1b444a4917f2b9) )
	ROM_FILL(0x24c40, 4, 0) // hide the _32_ marker until we have a 32-bit clean IDE bios otherwise windows tries to
							// make a 32-bit call into 16-bit code
	ROM_FILL(0x27ffe, 1, 0x92)
	ROM_FILL(0x27fff, 1, 0xd7)

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)
	LOAD_IDE_ROM
ROM_END

/*
As - 80486DX 33
*/

ROM_START( pc9821as )
	ROM_REGION( 0x80000, "biosrom", ROMREGION_ERASEFF )
//  ROM_LOAD( "itf.rom",     0x10000, 0x08000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
//  ROM_LOAD( "bios_as.rom", 0x18000, 0x18000, BAD_DUMP CRC(0a682b93) SHA1(76a7360502fa0296ea93b4c537174610a834d367) )
	ROM_SYSTEM_BIOS(0, "nec", "MVS0100-1 (original)")
	ROMX_LOAD( "mvs0100-1.bin", 0x00000, 0x80000, CRC(ca37b631) SHA1(8c481dd0608d6c27235bc88bd77e345628dc28a1), ROM_BIOS(0) )
	// common QoL DIY patch: s1005 IDE + sampson English translated setup menu patches
	// http://ookumaneko.s1005.xrea.com/d27c4000.htm
	ROM_SYSTEM_BIOS(1, "diy",  "MVS0100-1 (DIY IDE & English Setup menu)")
	ROMX_LOAD( "mvs0100-1-ide-t-en.bin", 0x00000, 0x80000, CRC(66520e3b) SHA1(fd073bd2749559d95d38539e4f9b034472bf10ae), ROM_BIOS(1) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// 0x00000-0x04fff KBCRT X47 891105
	// 0x0c000-0x0ffff sound BIOS
	// 0x10000-0x13fff ^ mirror
	// 0x14000-0x16fff <unknown>
	// 0x17000-0x17fff SCSI disk BIOS? does a $dc000 copy like -55 based cards
	// 0x18000-0x19fff IDE BIOS
	// 0x1a000-0x1ffff setup menu
	ROM_COPY( "biosrom", 0x20000, 0x10000, 0x08000 ) // ITF
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x18000 ) // BIOS
	// 0x50000-0x57fff ? (copies stuff from $e4000, jumps there)

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font_as.rom",     0x000000, 0x046800, BAD_DUMP CRC(456d9fc7) SHA1(78ba9960f135372825ab7244b5e4e73a810002ff) )

	ROM_REGION( 0x4000, "cbus:mb1:sound_pc9821ce:bios", ROMREGION_ERASE00 )
	ROM_COPY( "biosrom", 0x0c000, 0x00000, 0x04000 )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END

/*

Ap2/U8W

*/

ROM_START( pc9821ap2 )
	ROM_REGION( 0x80000, "biosrom", ROMREGION_ERASEFF )
	ROM_DEFAULT_BIOS("phd0104")
	ROM_SYSTEM_BIOS(0, "phd0104",  "PHD0104")
	ROMX_LOAD( "phd0104.rom",     0x000000, 0x80000, CRC(da73b372) SHA1(2c15b63a0869b81ef7f04972dbb0975f4e77d384), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS(1, "phd0102",  "PHD0102")
	ROMX_LOAD( "phd0102.rom",     0x000000, 0x80000, CRC(3036774c) SHA1(59856a348f156adf5eca06326f967aca54ff871c), ROM_BIOS(1) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// 0x00000-0x04ff0 <unknown>
	// 0x0c000-0x0ffff internal sound BIOS?
	// 0x10000-0x13fff ^ mirror of above?
	// 0x14000-0x14ff0 <unknown>
	// 0x16000-0x19fff contains refs to 765 and HDDs "Conner Peripherals", IDE BIOS?
	// 0x1a000-0x1ffff setup menu
	ROM_COPY( "biosrom", 0x20000, 0x10000, 0x08000 ) // ITF
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x18000 ) // BIOS
	// 0x40000-0x4ffff empty
	// 0x50000-0x57fff extended BIOS check?
	// 0x58000-0x65fff empty
	// 0x66000-0x77fff mirrors of IDE or sound BIOS (left-overs?)
	// 0x78000-0x7ffff Has a (c) 1986, more left-over?

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END


/*
98NOTE - i486SX 33

NOTE: regular Ne shouldn't have Pico|Power Redwood PT86C768, and bios_ne.rom accesses one.
Incomplete dump, will require on-board C-Bus slot out of interactions with PMC so removed.

cfr. https://github.com/angelosa/mame_scratch/blob/main/src/redwood1.cpp

*/

//ROM_START( pc9821ne )
//  ROM_LOAD( "itf.rom",     0x10000, 0x08000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
//  ROM_LOAD( "bios_ne.rom", 0x18000, 0x18000, BAD_DUMP CRC(2ae070c4) SHA1(d7963942042bfd84ed5fc9b7ba8f1c327c094172) )
//  ROM_LOAD( "font_ne.rom", 0x00000, 0x46800, BAD_DUMP CRC(fb213757) SHA1(61525826d62fb6e99377b23812faefa291d78c2e) )

/*
98MULTi Ce - 80486SX @ 25
*/

ROM_START( pc9821ce )
	ROM_REGION16_LE( 0x80000, "biosrom", ROMREGION_ERASEFF )
	// second half blank
	ROM_LOAD( "nyf5200_d27c4000d-15.bin", 0x000000, 0x080000, CRC(4c2fa623) SHA1(3acc1da7e32711a7579575b1520b44f6b2c3c2f8) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// 0x00000 KBCRT X47 891105
	// 0x0c000 sound BIOS
	// 0x10000 sound BIOS copy
	// 0x16000 <to be identified>
	// 0x18000 IDE BIOS
	// 0x1a000 setup menu
	ROM_COPY( "biosrom", 0x38000, 0x28000, 0x08000 )
	ROM_COPY( "biosrom", 0x30000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x08000 )
	ROM_COPY( "biosrom", 0x20000, 0x10000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font_ce2.rom", 0x00000, 0x046800, BAD_DUMP CRC(d1c2702a) SHA1(e7781e9d35b6511d12631641d029ad2ba3f7daef) )

	ROM_REGION( 0x4000, "cbus:mb1:sound_pc9821ce:bios", ROMREGION_ERASE00 )
	ROM_COPY( "biosrom", 0x0c000, 0x00000, 0x04000 )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END


/*
98MULTi Ce2 - 80486SX 25

Retired: missing setup menu bank
getitf98 dump known to exist, in case anyone bothers to assemble a franken def ...
*/

//ROM_START( pc9821ce2 )
//  ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
//  ROM_LOAD( "itf_ce2.rom",  0x10000, 0x008000, BAD_DUMP CRC(273e9e88) SHA1(9bca7d5116788776ed0f297bccb4dfc485379b41) )
//  ROM_LOAD( "bios_ce2.rom", 0x18000, 0x018000, BAD_DUMP CRC(76affd90) SHA1(910fae6763c0cd59b3957b6cde479c72e21f33c1) )

ROM_START( pc9821cx2 )
	ROM_REGION16_LE( 0x80000, "biosrom", ROMREGION_ERASEFF )
	ROM_SYSTEM_BIOS(0, "nec",  "pc9821cx2 (getitf98)")
//  0.bin                                   [0x8000] CRC(c520b4b8) SHA1(001fd8f10a40ee97d0369b5ff8c5f53a4a984392) SUM(a900)
//  1.bin                                   [0x8000] CRC(190b448b) SHA1(01d555cb1044ea280759c5fb724b24ca38ba67f7) SUM(8000)
//  2.bin                                   [0x8000] CRC(41a4af89) SHA1(e6612549c12a22efd919346aacfc7cadf2ee95d3) SUM(3800)
//  3.bin                                   [0x8000] CRC(9fe19d7f) SHA1(b8f6acfb3097e7bd9e7015390943e0b93b0eed0e) SUM(f200)
//  4.bin                                   [0x8000] CRC(3ff34dc1) SHA1(e2b06115e941ae867ef9fb433b9b03f2560023ab) SUM(f300)
//  5.bin                                   [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
//  6.bin                                   [0x8000] CRC(677f9e1a) SHA1(2240c3bb3b28984fef26a6b881e37841a632800f) SUM(7600)
//  7.bin                                   [0x8000] CRC(9646f1a1) SHA1(4d553528a5815c791d9eab477ff7fd55fba88b25) SUM(ee00)
//  8.bin                                   [0x8000] CRC(41263c3a) SHA1(fa415639882b266e663f36b22a8f6336258b7f93) SUM(4800)
//                                          FIXED BITS (0xx0xx0x0xxxxxxx)
//                                          BADADDR         -----------xxxx
//  9.bin                                   [0x8000] CRC(37fb8f86) SHA1(37d52644fdb5b6e65a312c6ef69bfb7a2670dd11) SUM(b900)
//  a.bin                                   [0x8000] CRC(1b43eabd) SHA1(ca711c69165e1fa5be72993b9a7870ef6d485249) SUM(8000)
//                                          FIXED BITS (11111111)
//  b.bin                                   [0x8000] CRC(2ec7b657) SHA1(34b9ba199b13c71d4facc4215931574d59afd928) SUM(eb00)
//  c.bin                                   [0x8000] CRC(52e43d22) SHA1(e481df0269811c0b3ec8ed4efacd573540fbf4c8) SUM(3500)
//  d.bin                                   [0x8000] CRC(9bc44372) SHA1(baa917086edd578d88b730ab1dca1899beb0525d) SUM(ab00)
//  e.bin                                   [0x8000] CRC(911003f4) SHA1(a35b72130b2c3c3822a1648d1f470a6973262c73) SUM(b000)
//  f.bin                                   [0x8000] CRC(77f6a5c7) SHA1(b8fbf104dd8a8e00855be18f0c3b71da79b6a841) SUM(2100)
	ROMX_LOAD( "getitf98_cx2.bin", 0x00000, 0x80000, CRC(f7055cd3) SHA1(8a5c5ae71670278b7cde6e4aa74fc61c3cf1a13d), ROM_BIOS(0) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// cfr. cx3 for mapping
	ROM_COPY( "biosrom", 0x78000, 0x10000, 0x08000 ) // ITF?
	ROM_COPY( "biosrom", 0x70000, 0x18000, 0x08000 ) // BIOS?
	ROM_COPY( "biosrom", 0x68000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x60000, 0x28000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font_ce2.rom", 0x00000, 0x046800, BAD_DUMP CRC(d1c2702a) SHA1(e7781e9d35b6511d12631641d029ad2ba3f7daef) )

	// NOTE: needs 0-fill erase for initialization
	// cfr. $afe00 and $ad400 range
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)

	ROM_REGION( 0x4000, "cbus:mb1:sound_pc9821cx3:bios", 0)
	ROM_COPY( "biosrom", 0x54000, 0x00000, 0x04000 )

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x40000, 0x00000, 0x02000 )
ROM_END


/*

PC-9821Cx3

*/

ROM_START( pc9821cx3 )
	ROM_REGION16_LE( 0x80000, "biosrom", ROMREGION_ERASEFF )
	// ROM BIOS rev. 0.13
	ROM_SYSTEM_BIOS(0, "nec",  "chip dump (rev. 0.13)")
	ROMX_LOAD( "pc-9821cx3.bin", 0x000000, 0x080000, CRC(0360ed78) SHA1(2e4fe059d001d980add1656816bda97cd11ef331), ROM_BIOS(0) )
//  ROM_LOAD( "bank0.bin",    0x000000, 0x008000, CRC(bccc5233) SHA1(1246203bebf9f04e3bac2df7fc64719304f9f1bd) )
//  ROM_LOAD( "bank1.bin",    0x008000, 0x008000, CRC(190b448b) SHA1(01d555cb1044ea280759c5fb724b24ca38ba67f7) )
//  ROM_LOAD( "bank2.bin",    0x010000, 0x008000, CRC(2a73461c) SHA1(745d48a33766b7f4dab84faa87014fd6f4c8ce34) )
//  ROM_LOAD( "bank3.bin",    0x018000, 0x008000, CRC(13ffa799) SHA1(dba02689de02d4c2d6bbf10efe86a37653f3aa86) )
//  ROM_LOAD( "bank4.bin",    0x020000, 0x008000, CRC(b5fa9408) SHA1(fd94a0da767b5de2c10da154ae336c14a1d70e4f) )
//  ROM_LOAD( "bank5.bin",    0x028000, 0x008000, CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) )
//  ROM_LOAD( "bank6.bin",    0x030000, 0x008000, CRC(1021ccca) SHA1(2154b03c8650e66700a9ea83f1eb2bb32a2bad46) )
//  ROM_LOAD( "bank7.bin",    0x038000, 0x008000, CRC(d339d36f) SHA1(fdb5e2d8bfcc723a86d4706c7c00e3adb1bc421b) )
//  ROM_LOAD( "bank8.bin",    0x040000, 0x008000, CRC(41263c3a) SHA1(fa415639882b266e663f36b22a8f6336258b7f93) )
//  ROM_LOAD( "bank9.bin",    0x048000, 0x008000, CRC(28ccca78) SHA1(44b10f0cfae71b34221306db5d93d5d5aaec3cd3) )
//  ROM_LOAD( "banka.bin",    0x050000, 0x008000, CRC(1b43eabd) SHA1(ca711c69165e1fa5be72993b9a7870ef6d485249) )
//  ROM_LOAD( "bankb.bin",    0x058000, 0x008000, CRC(2ec7b657) SHA1(34b9ba199b13c71d4facc4215931574d59afd928) )
//  ROM_LOAD( "bankc.bin",    0x060000, 0x008000, CRC(b3559c78) SHA1(d8f177b75e96ad22393933534b0432bc0018eae5) )
//  ROM_LOAD( "bankd.bin",    0x068000, 0x008000, CRC(9bc44372) SHA1(baa917086edd578d88b730ab1dca1899beb0525d) )
//  ROM_LOAD( "banke.bin",    0x070000, 0x008000, CRC(911003f4) SHA1(a35b72130b2c3c3822a1648d1f470a6973262c73) )
//  ROM_LOAD( "bankf.bin",    0x078000, 0x008000, CRC(77f6a5c7) SHA1(b8fbf104dd8a8e00855be18f0c3b71da79b6a841) )
	// cat b.bin a.bin 9.bin 8.bin f.bin e.bin d.bin c.bin 3.bin 2.bin 1.bin 0.bin 7.bin 6.bin 5.bin 4.bin > getitf98_cx3.bin
	// getitf98_cx3.bin            pc-9821cx3.bin            IDENTICAL
//  ROM_SYSTEM_BIOS(1, "alt",  "getitf98 dump")
//  ROMX_LOAD( "getitf98_cx3.bin", 0x000000, 0x080000, CRC(0360ed78) SHA1(2e4fe059d001d980add1656816bda97cd11ef331), ROM_BIOS(1))

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 512k space seems valid
	// all GFXs are 1bpp packed with different pitches
	// 0 - 0x56xx: CanBe mascot GFX animations
	// 0x08000 - 0x0ffff: empty (no checksum)
	// 0x10000 - 0x104df: small x86 snippet
	// 0x18000 - 0x1ffff: AJANIME4 (empty)
	// 0x20000 - 0x2458f: monitor GFXs
	// 0x24590 - 0x36xxx: more CanBe mascot GFX animations
	// 0x38000: PnP bootblock?
	// 0x3c000: NEC & CanBe logo GFXs
	// 0x40000: IDE BIOS (NEC D3766 / Caviar CP30344 / WDC AC2340H)
	// 0x42000: setup menu
	// 0x54000: sound BIOS
	// 0x58000: PCI refs + ACFG, unknown
	ROM_COPY( "biosrom", 0x78000, 0x10000, 0x08000 ) // ITF?
	ROM_COPY( "biosrom", 0x70000, 0x18000, 0x08000 ) // BIOS?
	ROM_COPY( "biosrom", 0x68000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x60000, 0x28000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font_ce2.rom", 0x00000, 0x046800, BAD_DUMP CRC(d1c2702a) SHA1(e7781e9d35b6511d12631641d029ad2ba3f7daef) )

	// NOTE: needs 0-fill erase for initialization
	// cfr. $afe00 and $ad400 range
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)

	ROM_REGION( 0x4000, "cbus:mb1:sound_pc9821cx3:bios", 0)
	ROM_COPY( "biosrom", 0x54000, 0x00000, 0x04000 )

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x40000, 0x00000, 0x02000 )
ROM_END

/*
98MATE X - 486/Pentium based

Retired: not very useful without actual code
*/

//ROM_START( pc9821xs )
//  ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
//  // "ROM SUM ERROR"
//  ROM_LOAD( "itf.rom",         0x10000, 0x008000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
//  ROM_LOAD( "bios_xs.rom",     0x18000, 0x018000, BAD_DUMP CRC(0a682b93) SHA1(76a7360502fa0296ea93b4c537174610a834d367) )
//  // tested in RAM at PC=0 onward (specifically PC=1c)
//  ROM_FILL( 0x2fffe, 1, 0x0d )

//  ROM_REGION( 0x80000, "chargen", 0 )
//  ROM_LOAD( "font_xs.rom",     0x00000, 0x046800, BAD_DUMP CRC(c9a77d8f) SHA1(deb8563712eb2a634a157289838b95098ba0c7f2) )

/*
Xa16 - Pentium P54C @ 166
*/

ROM_START( pc9821xa16 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "pc-9821xa16_g8yewa_a1_wsg8b01_ab28f200b5-t.bin", 0x00000, 0x040000, CRC(f99c8ce2) SHA1(2bc328d2c496046f6f4f39b0637e90b713a63155) ) // SOP44

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	// 0x00000: IDE BIOS (NEC D3766 / Caviar CP30344 / WDC AC2340H)
	// 0x04000: setup mode
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x20000, 0x28000, 0x08000 )
	ROM_COPY( "biosrom", 0x18000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x10000, 0x18000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// keeps throwing PASSWORD DESTROYED with 1-fill
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x00000, 0x00000, 0x02000 )
ROM_END

ROM_START( pc9821xa7 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
// 0.bin                          [0x8000] CRC(dbdc6403) SHA1(7bebe0f1ebd16f499e62b6a912a5190bb48a7292) SUM(ef00)
// 1.bin                          [0x8000] CRC(bfd100cc) SHA1(cf8e6a5679cca7761481abef0ba4b35ead39efdb) SUM(3a00)
// 2.bin                          [0x8000] CRC(00c2a92b) SHA1(0dc64e73fbda7eec58c9517aa7926dea0f89d04d) SUM(6000)
// 3.bin                          [0x8000] CRC(2a68b027) SHA1(df43a0d3edf7877e4fa4fad067b6d6a1f850a931) SUM(6200)
// 4.bin                          [0x8000] CRC(fa094bfe) SHA1(383b03de5c5ece58891fb377c81e6ed97693af8b) SUM(b900)
// 5.bin                          [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
// 6.bin                          [0x8000] CRC(6999bc9e) SHA1(5d02a3b9f15f2d9657ccca8d5d98203808d325d9) SUM(3300)
// 7.bin                          [0x8000] CRC(7b775107) SHA1(3cf23d27b133314146568bede3d061cc7336a380) SUM(c000)
	ROM_LOAD( "getitf98_xa7.bin", 0x00000, 0x040000, CRC(501d58d0) SHA1(aa3718a53004f6e3aae3dde84fcf93cd49590ac9) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x20000, 0x28000, 0x08000 )
	ROM_COPY( "biosrom", 0x18000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x10000, 0x18000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// unchecked
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x00000, 0x00000, 0x02000 )
ROM_END


/*
Xv13 - Pentium @ 133
*/

ROM_START( pc9821xv13 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "wth4g01_bios.bin", 0x00000, 0x040000, CRC(4c5019e9) SHA1(1a30744d5583c5f05c134b385a8074bfc0fe4d10) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	// 0x00000: IDE BIOS (NEC D3766 / Caviar CP30344 / WDC AC2340H)
	// 0x04000: setup mode
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x20000, 0x28000, 0x08000 )
	ROM_COPY( "biosrom", 0x18000, 0x20000, 0x08000 )
	ROM_COPY( "biosrom", 0x10000, 0x18000, 0x08000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// keeps throwing PASSWORD DESTROYED with 1-fill
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	ROM_COPY( "biosrom", 0x00000, 0x00000, 0x02000 )
ROM_END


/*
Ra20 - Pentium Pro @ 200
*/

ROM_START( pc9821ra20 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "g8wtp_a13_wtp8b01_ab28f200b5-t.bin", 0x00000, 0x040000, CRC(cd3acc5c) SHA1(746490d7f3d8d0e8df865315adaaae65f3fd0425) ) // SOP44

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)
	LOAD_IDE_ROM
ROM_END

/*
Ra266 - Pentium II @ 266 MHz
*/

ROM_START( pc9821ra266 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "g8ykkw.bin", 0x000000, 0x040000, CRC(d73a2795) SHA1(65d4e1e438e91c1646bcc06a9868aa474faf0ccf) ) // SOP44

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)
	LOAD_IDE_ROM
ROM_END

/*
Ra333 (98MATE R)
*/

ROM_START( pc9821ra333 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "g8ykkw.bin", 0x00000, 0x040000, CRC(c605ef31) SHA1(3779aed757f21eb75093c1bfcbf18a232c198ee6) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)
	LOAD_IDE_ROM
ROM_END

/*
Ra333 (98MATE R)
*/

ROM_START( pc9821ra40 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
//  0.bin                         [0x8000] CRC(023306ae) SHA1(a6ae7dbc55e58271fd038066a5d3d79e001cf1f6) SUM(8500)
//  1.bin                         [0x8000] CRC(b24d13d8) SHA1(70e0021be2588c7f1386825fd8662db86ccc6479) SUM(8f00)
//  2.bin                         [0x8000] CRC(cd344ad1) SHA1(6362e2d16981a368e7002c3727f2b6f8cc8085d0) SUM(0800)
//  3.bin                         [0x8000] CRC(cc4b7aff) SHA1(317adedd8729e2468c366debc32e91e7e58ebbf7) SUM(2900)
//  4.bin                         [0x8000] CRC(950a848f) SHA1(ecb3f60588aa0782c1304686544ca7f3a554254e) SUM(f900)
//  5.bin                         [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
//  6.bin                         [0x8000] CRC(5b6d8dbd) SHA1(835afbe31bd68f3807af778f2676e213d3e927cc) SUM(5d00)
//  7.bin                         [0x8000] CRC(4a431ba0) SHA1(f40399c28cfed9f91dac9d963a436afae319b29b) SUM(5b00)
	// cat 3.bin 2.bin 1.bin 0.bin 7.bin 6.bin 5.bin 4.bin > getitf98_ra40.bin
	// TODO: actual ROM label
	ROM_LOAD( "getitf98_ra40.bin", 0x00000, 0x040000, CRC(1ba265c9) SHA1(7d0915ec4a7691fe3f6dcdc3a61ed05349e971d3) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)
	LOAD_IDE_ROM
ROM_END


/*
 * PC-9801BX4
 *
 * The odd one out, essentially a PC-9821Xe10 rebranded with a slower clocked CPU, BIOS is
 * reportedly the same ...
 * https://takerun.my.coocan.jp/mypc/9801bx4.htm
 * ... or very similar, With98 reports an internal 420 MB HDD but this reports a 340MB BIOS?
 *
 * https://www.pc-9800.net/db_98/data/pc-9801bx4.htm
 * https://www.pc-9800.net/db_98/data/pc-9821xe10.htm
 */
ROM_START( pc9801bx4 )
	ROM_REGION( 0x40000, "biosrom", ROMREGION_ERASEFF )
//  pc98BANK0.BIN                                   [0x8000] CRC(5a5ba8b1) SHA1(eddbf7f8ee8e8b87eb757097ec2cce910b05b70e) SUM(4d00)
//  pc98BANK1.BIN                                   [0x8000] CRC(bfd100cc) SHA1(cf8e6a5679cca7761481abef0ba4b35ead39efdb) SUM(3a00)
//  pc98BANK2.BIN                                   [0x8000] CRC(9f641f1a) SHA1(eabc51307a848f7a3ed2344dd2a456ca5e4ee90d) SUM(a500)
//                                                           11xxxxxxxxxxxxx = 0xFF
//  pc98BANK3.BIN                                   [0x8000] CRC(ffc52615) SHA1(1558daca6166d7a5f868c10e012955a67f9ce611) SUM(3d00)
//  pc98BANK4.BIN                                   [0x8000] CRC(484146b0) SHA1(1f8760326b79a4d85408d7e0df493f52f7b031ab) SUM(6e00)
//  pc98BANK5.BIN                                   [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
//  pc98BANK6.BIN                                   [0x8000] CRC(273d9664) SHA1(16cf4d947063585820505db6243a1a8db1f038d0) SUM(8400)
//  pc98BANK7.BIN                                   [0x8000] CRC(549ea4f4) SHA1(44a1f8fb60870a1f7ffd5b661ea32b2fab532d56) SUM(9100)
	// TODO: ROM label, verify with actual chip level dump
	ROM_SYSTEM_BIOS(0, "nec",  "pc9801bx4 (getitf98)")
	ROMX_LOAD( "getitf98_bx4.bin", 0x00000, 0x40000, CRC(52e192e6) SHA1(baa67d3351af626f5e4db8c27e34cfcb61a5bc68), ROM_BIOS(0) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// 0x00000-... ACFG refs
	// 0x08000-... KBCRT X47 891105
	// 0x1a000-0x1ffff setup menu
	ROM_COPY( "biosrom", 0x20000, 0x10000, 0x08000 ) // ITF
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x18000 ) // BIOS

	ROM_REGION( 0x80000, "chargen", 0 )
	// comes with "pc98font.bin", that matches this one:
	ROM_LOAD( "font_as.rom",     0x000000, 0x046800, BAD_DUMP CRC(456d9fc7) SHA1(78ba9960f135372825ab7244b5e4e73a810002ff) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	// TODO: unconfirmed
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END

// TODO: this is allegedly a Valuestar dump, pinpoint which one ...
// pc98bank0.bin                                   [0x8000] CRC(c520b4b8) SHA1(001fd8f10a40ee97d0369b5ff8c5f53a4a984392) SUM(a900)
// pc98bank1.bin                                   [0x8000] CRC(190b448b) SHA1(01d555cb1044ea280759c5fb724b24ca38ba67f7) SUM(8000)
// pc98bank2.bin                                   [0x8000] CRC(41a4af89) SHA1(e6612549c12a22efd919346aacfc7cadf2ee95d3) SUM(3800)
// pc98bank3.bin                                   [0x8000] CRC(9fe19d7f) SHA1(b8f6acfb3097e7bd9e7015390943e0b93b0eed0e) SUM(f200)
// pc98bank4.bin                                   [0x8000] CRC(7f775a53) SHA1(8db304e098c9b357a22a10de4e091c9b91fabfe8) SUM(c500)
// pc98bank5.bin                                   [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
// pc98bank6.bin                                   [0x8000] CRC(677f9e1a) SHA1(2240c3bb3b28984fef26a6b881e37841a632800f) SUM(7600)
// pc98bank7.bin                                   [0x8000] CRC(9646f1a1) SHA1(4d553528a5815c791d9eab477ff7fd55fba88b25) SUM(ee00)
//  ROM_SYSTEM_BIOS(1, "qemu", "pc9821v (getitf98, QEMU/9821)")
//  ROMX_LOAD( "getitf98_bx4_qemu.bin", 0x00000, 0x40000, CRC(9ee2dd62) SHA1(805c3234b2283586c8523fc96428188f328c2f94), ROM_BIOS(1) )


/*
98MATE VALUESTAR - Pentium based
*/

// bad dump
//ROM_START( pc9821v13 )
//  "ROM SUM ERROR"
//  ROM_LOAD( "itf.rom",      0x10000, 0x08000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
//  ROM_LOAD( "bios_v13.rom", 0x18000, 0x18000, BAD_DUMP CRC(0a682b93) SHA1(76a7360502fa0296ea93b4c537174610a834d367) )

// bad dump
//ROM_START( pc9821v20 )
//  ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
//  "ROM SUM ERROR"
//  ROM_LOAD( "itf.rom",      0x10000, 0x08000, BAD_DUMP CRC(dd4c7bb8) SHA1(cf3aa193df2722899066246bccbed03f2e79a74a) )
//  Not an ITF ROM
//  ROM_LOAD( "itf_v20.rom",  0x10000, 0x08000, CRC(10e52302) SHA1(f95b8648e3f5a23e507a9fbda8ab2e317d8e5151) )
//  ROM_LOAD( "bios_v20.rom", 0x18000, 0x18000, BAD_DUMP CRC(d5d1f13b) SHA1(bf44b5f4e138e036f1b848d6616fbd41b5549764) )

ROM_START( pc9821v166 )
	ROM_REGION( 0x40000, "biosrom", ROMREGION_ERASEFF )
//  BANK0.BIN                       [0x8000] CRC(e818023f) SHA1(693c85714ac3929a6f18b01b137cf7cb73fd1e14) SUM(c000)
//  BANK1.BIN                       [0x8000] CRC(e8858501) SHA1(44f0cc9879305467314dbc96bfdbdc59102b68d5) SUM(0800)
//  BANK2.BIN                       [0x8000] CRC(cd344ad1) SHA1(6362e2d16981a368e7002c3727f2b6f8cc8085d0) SUM(0800)
//  BANK3.BIN                       [0x8000] CRC(ee5eda6d) SHA1(b26b52714be3e973980547ad86af924c61615f51) SUM(0b00)
//  BANK4.BIN                       [0x8000] CRC(0bdf91e3) SHA1(cf3a0e7542e10c1c4bb6026bae6022b4d19c6946) SUM(2d00)
//  BANK5.BIN                       [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
//  BANK6.BIN                       [0x8000] CRC(e749ed04) SHA1(c8917cc8b54c46e9e9f230e4a400e69f92836b26) SUM(6100)
//  BANK7.BIN                       [0x8000] CRC(a533f62d) SHA1(51e2a649838f4b5386e65488a6392a2fd0b1a102) SUM(5700)
	// TODO: ROM label, verify with actual chip level dump
	ROM_SYSTEM_BIOS(0, "nec",  "pc9801bx4 (getitf98)")
	ROMX_LOAD( "getitf98_v166.bin", 0x00000, 0x40000, CRC(01d85b1c) SHA1(8442ba9d9dba2c5aa8dece20b4e76df8aad28e5c), ROM_BIOS(0) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	ROM_COPY( "biosrom", 0x38000, 0x10000, 0x08000 ) // ITF
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x18000 ) // BIOS

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	// TODO: unconfirmed
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END

ROM_START( pc9821v200 )
	ROM_REGION( 0x40000, "biosrom", ROMREGION_ERASEFF )
//  0.bin                          [0x8000] CRC(e818023f) SHA1(693c85714ac3929a6f18b01b137cf7cb73fd1e14) SUM(c000)
//  1.bin                          [0x8000] CRC(e8858501) SHA1(44f0cc9879305467314dbc96bfdbdc59102b68d5) SUM(0800)
//  2.bin                          [0x8000] CRC(cd344ad1) SHA1(6362e2d16981a368e7002c3727f2b6f8cc8085d0) SUM(0800)
//  3.bin                          [0x8000] CRC(ee5eda6d) SHA1(b26b52714be3e973980547ad86af924c61615f51) SUM(0b00)
//  4.bin                          [0x8000] CRC(0bdf91e3) SHA1(cf3a0e7542e10c1c4bb6026bae6022b4d19c6946) SUM(2d00)
//  5.bin                          [0x8000] CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) SUM(6800)
//  6.bin                          [0x8000] CRC(e749ed04) SHA1(c8917cc8b54c46e9e9f230e4a400e69f92836b26) SUM(6100)
//  7.bin                          [0x8000] CRC(a533f62d) SHA1(51e2a649838f4b5386e65488a6392a2fd0b1a102) SUM(5700)
	// TODO: ROM label, verify with actual chip level dump
	ROM_SYSTEM_BIOS(0, "nec",  "pc9821v200 (getitf98)")
	ROMX_LOAD( "getitf98_v200.bin", 0x00000, 0x40000, CRC(01d85b1c) SHA1(8442ba9d9dba2c5aa8dece20b4e76df8aad28e5c), ROM_BIOS(0) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	ROM_COPY( "biosrom", 0x38000, 0x10000, 0x08000 ) // ITF
	ROM_COPY( "biosrom", 0x28000, 0x18000, 0x18000 ) // BIOS

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	LOAD_KANJI_ROMS(ROMREGION_ERASEFF)

	ROM_REGION( 0x4000, "ide", ROMREGION_ERASEVAL(0xcb) )
	// TODO: unconfirmed
	ROM_COPY( "biosrom", 0x18000, 0x00000, 0x02000 )
ROM_END


/*
PC-9821Nr15

Pentium [Pro?] @ 150 MHz
16MB, max 128 MB
3.5x1, 8xCD-ROM
Trident Cyber9385
TFT 12.1 inches @ 800x600

Nr15/S14F has:
11xCD-ROM
FAX
*/

ROM_START( pc9821nr15 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "g8xwa_xwa00_ab28f200bx-t.bin", 0x000000, 0x040000, CRC(17b91850) SHA1(755eb8767c08980d0f1b6e32638e9fdd616a1b26) ) // SOP44

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// keeps throwing PASSWORD DESTROYED with 1-fill
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)
	LOAD_IDE_ROM
ROM_END

/*
PC-9821Nr166

Pentium MMX @ 166 MHz
32MB, max 128 MB
3.5x1, 11xCD-ROM
Trident Cyber9385
TFT 13.3 inches, 1024x768
Optional FAX or LAN (depending on model sub-type)
*/

ROM_START( pc9821nr166 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "pc-9821nr166.bin", 0x000000, 0x040000, CRC(6a137f51) SHA1(1b8264ff525cfda5b367bf85570ff53a6ad42cd4) )

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	// "microcode" memory dump, probably identical to above but shuffled
	// left for consultation
	ROM_REGION16_LE( 0x40000, "memory", ROMREGION_ERASEFF )
	ROM_LOAD( "bank0.bin",    0x000000, 0x008000, CRC(c08b4f76) SHA1(bc352826e33566b0e9f5e54c391d7690b6d8fff0) )
	ROM_LOAD( "bank1.bin",    0x008000, 0x008000, CRC(62dfab8b) SHA1(e95cd8e6f385a8074fc311dcfc982b42ce1f1a7c) )
	ROM_LOAD( "bank2.bin",    0x010000, 0x008000, CRC(1df9ebcb) SHA1(91db85ac60ab7c9100aa95c945f50564f4933776) )
	ROM_LOAD( "bank3.bin",    0x018000, 0x008000, CRC(e2b44219) SHA1(f02449f37a2b3d7a22551c3c4fd018d426059829) )
	ROM_LOAD( "bank4.bin",    0x020000, 0x008000, CRC(507d66df) SHA1(f29434ce472ea49b87a17f195fef7d31b7f9ba67) )
	ROM_LOAD( "bank5.bin",    0x028000, 0x008000, CRC(4e32081e) SHA1(e23571273b7cad01aa116cb7414c5115a1093f85) )
	ROM_LOAD( "bank6.bin",    0x030000, 0x008000, CRC(c0f0495b) SHA1(5fd9db08f61faadc8d5b004e41005f113c480ee5) )
	ROM_LOAD( "bank7.bin",    0x038000, 0x008000, CRC(cf92cf6b) SHA1(880350ce71fcf5a039155062d6065566f0c8fa46) )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// keeps throwing PASSWORD DESTROYED with 1-fill
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)
	LOAD_IDE_ROM
ROM_END

ROM_START( pc9821nw150 )
	ROM_REGION16_LE( 0x40000, "biosrom", ROMREGION_ERASEFF )
	ROM_LOAD( "g8yxb_b7a_yxb00_ab28f200bx-t.bin", 0x000000, 0x040000, CRC(75f547f6) SHA1(5ff610f3796a3742b674151e4e5a750ded48c951) ) // SOP44

	ROM_REGION16_LE( 0x30000, "ipl", ROMREGION_ERASEFF )
	// TODO: all of the 256k space seems valid
	ROM_COPY( "biosrom", 0x28000, 0x00000, 0x18000 )
	ROM_COPY( "biosrom", 0x00000, 0x18000, 0x18000 )

	ROM_REGION( 0x80000, "chargen", 0 )
	ROM_LOAD( "font.rom", 0x00000, 0x46800, BAD_DUMP CRC(a61c0649) SHA1(554b87377d176830d21bd03964dc71f8e98676b1) )

	// keeps throwing PASSWORD DESTROYED with 1-fill
	LOAD_KANJI_ROMS(ROMREGION_ERASE00)
	LOAD_IDE_ROM
ROM_END


// PC9821 [desktop] class
// NOTE: early sub-models don't have the final letter in the original flyers but present in later docs as an afterthought.
// To mark this we intentionally add square brackets here as optional omission notation.

// 98MULTi (i386, desktop)
COMP( 1992, pc9821,      0,             0, pc9821,        pc9821,    pc9821_state,        init_pc9801_kanji,   "NEC",   "PC-9821 (98MULTi)",             MACHINE_NOT_WORKING )

// 98MATE [A] (i486, desktop, has 98 MATE local bus "ML", with optional RL-like high-reso)
COMP( 1993, pc9821as,    0,          0, pc9821as,      pc9821as,  pc9821as_state,      init_pc9801_kanji,   "NEC",   "PC-9821As (98MATE A)",          MACHINE_NOT_WORKING )
COMP( 1993, pc9821ap2,   0,          0, pc9821ap2,     pc9821ap2, pc9821_mate_a_state, init_pc9801_kanji,   "NEC",   "PC-9821Ap2/U8W (98MATE A)",     0 )

// SC-9821A (rebranded MATE A machines with minor differences such as SW power control)
// ...

// 98MATE [B] (i486, desktop, has GD5428 and no built-in sound)
// ...

// 98MULTi CanBe (i486/Pentium, desktop & tower, Multimedia PC with optional TV Tuner & remote control function, Fax, Modem, MPEG-2, FX-98IF for PC-FX compatibility etc. etc.)
COMP( 1993, pc9821ce,   0,         0, pc9821ce,     pc9821ce, pc9821_canbe_state, init_pc9801_kanji,   "NEC",   "PC-9821Ce (98MULTi CanBe)",    MACHINE_NOT_WORKING )
//COMP( 1994, pc9821ce2,  pc9821ce,  0, pc9821ce2,    pc9821,   pc9821_canbe_state, init_pc9801_kanji,   "NEC",   "PC-9821Ce2 (98MULTi CanBe)",    MACHINE_NOT_WORKING )
COMP( 1995, pc9821cx2,  pc9821cx3, 0, pc9821cx3,    pc9821,   pc9821_canbe_state, init_pc9801_kanji,   "NEC",   "PC-9821Cx2 (98MULTi CanBe)",    MACHINE_NOT_WORKING )
COMP( 1995, pc9821cx3,  0,         0, pc9821cx3,    pc9821,   pc9821_canbe_state, init_pc9801_kanji,   "NEC",   "PC-9821Cx3 (98MULTi CanBe)",    MACHINE_NOT_WORKING )

// 98MULTi CanBe Jam (Pentium Pro equipped, laptop, Multimedia PC as above + JEIDA 4.2/PCMCIA 2.1)
// ...

// CEREB (Pentium MMX based CanBe follow-up. Multimedia PC with a Sony DDU100E DVD-ROM drive as most notable addition.
//        Form factor is way more akin of a DVD player than a PC)
// ...

// 98MATE X (i486sx/Pentium/Pentium Pro, has PCI, comes with various SVGA cards)
//COMP( 1994, pc9821xs,    0,           0, pc9821xs,     pc9821,   pc9821_mate_x_state, init_pc9801_kanji,   "NEC",   "PC-9821Xs (98MATE X)",          MACHINE_NOT_WORKING )
COMP( 1995, pc9821xa7,   pc9821xa16,    0, pc9821xa7,    pc9821,   pc9821_mate_x_state, init_pc9801_kanji,   "NEC",   "PC-9821Xa7 (98MATE X)",         MACHINE_NOT_WORKING )
COMP( 1996, pc9821xa16,  0,             0, pc9821xa16,   pc9821,   pc9821_mate_x_state, init_pc9801_kanji,   "NEC",   "PC-9821Xa16 (98MATE X)",        MACHINE_NOT_WORKING )
COMP( 1996, pc9821xv13,  pc9821xa16,    0, pc9821xv13,   pc9821,   pc9821_mate_x_state, init_pc9801_kanji,   "NEC",   "PC-9821Xv13/W16 (98MATE X)",    MACHINE_NOT_WORKING )

COMP( 1995, pc9801bx4,   0,             0, pc9801bx4,    pc9821,   pc9821_mate_x_state, init_pc9801_kanji,   "NEC",   "PC-9801BX4 (98 FELLOW)",                 MACHINE_NOT_WORKING )

// 98MATE VALUESTAR (Pentium, comes with Windows 95 and several programs pre-installed)
//COMP( 1996, pc9821v13,   0,           0, pc9821v13,    pc9821,   pc9821_valuestar_state, init_pc9801_kanji,   "NEC",   "PC-9821V13 (98MATE VALUESTAR)", MACHINE_NOT_WORKING )
//COMP( 1996, pc9821v20,   pc9821v13,   0, pc9821v20,    pc9821,   pc9821_valuestar_state, init_pc9801_kanji,   "NEC",   "PC-9821V20 (98MATE VALUESTAR)", MACHINE_NOT_WORKING )
COMP( 1997, pc9821v166,  0,           0, pc9821v166,   pc9821,   pc9821_valuestar_state, init_pc9801_kanji,   "NEC",   "PC-9821V166 (98MATE VALUESTAR)", MACHINE_NOT_WORKING )
COMP( 1997, pc9821v200,  pc9821v166,  0, pc9821v200,   pc9821,   pc9821_valuestar_state, init_pc9801_kanji,   "NEC",   "PC-9821V200 (98MATE VALUESTAR)", MACHINE_NOT_WORKING )

// 98MATE R (Pentium Pro, otherwise same as 98MATE X?)
COMP( 1996, pc9821ra20,  0,            0, pc9821ra20,  pc9821,   pc9821_mate_r_state, init_pc9801_kanji,   "NEC",   "PC-9821Ra20 (98MATE R)",        MACHINE_NOT_WORKING )
COMP( 1997, pc9821ra266, pc9821ra20,   0, pc9821ra266, pc9821,   pc9821_mate_r_state, init_pc9801_kanji,   "NEC",   "PC-9821Ra266 (98MATE R)",       MACHINE_NOT_WORKING )
COMP( 1998, pc9821ra333, pc9821ra20,   0, pc9821ra333, pc9821,   pc9821_mate_r_state, init_pc9801_kanji,   "NEC",   "PC-9821Ra333 (98MATE R)",       MACHINE_NOT_WORKING )
COMP( 1999, pc9821ra40,  pc9821ra20,   0, pc9821ra40,  pc9821,   pc9821_mate_r_state, init_pc9801_kanji,   "NEC",   "PC-9821Ra40 (98MATE R)",        MACHINE_NOT_WORKING )

// pc9821rvII26: Pentium II 266 MHz / ReliantComputer Champion 1.0 (i440bx clone?) / MGA-2064W
// Beefiest known desktop PC-98, can be DIY to mount AGP cards thru PCI bridge
// cfr. http://pc.ni-land.com/bunshitsu/mate-r/rv26upg04.htm

// 98MATE SERVER, pc9821rs* (Server variant of 98MATE R. Inherits concepts from SV-H98 98SERVER)
// ...

// PC-9821 NOTE[book] class
// 98NOTE
//COMP( 1994, pc9821ne,    0,            0, pc9821ne,    pc9821,   pc9821_note_state,       init_pc9801_kanji,   "NEC",   "PC-9821Ne (98NOTE)",              MACHINE_NOT_WORKING )

// 98NOTE Lavie
COMP( 1996, pc9821nr15,  0,            0, pc9821nr15,  pc9821,   pc9821_note_lavie_state, init_pc9801_kanji,   "NEC",   "PC-9821Nr15 (98NOTE Lavie)",    MACHINE_NOT_WORKING )
COMP( 1997, pc9821nr166, pc9821nr15,   0, pc9821nr166, pc9821,   pc9821_note_lavie_state, init_pc9801_kanji,   "NEC",   "PC-9821Nr166 (98NOTE Lavie)",   MACHINE_NOT_WORKING )
COMP( 1997, pc9821nw150, pc9821nr15,   0, pc9821nw150, pc9821,   pc9821_note_lavie_state, init_pc9801_kanji,   "NEC",   "PC-9821Nw150 (98NOTE Lavie)",   MACHINE_NOT_WORKING )

// 98NOTE Light
// ...

// 98NOTE Aile
// ...

// 98FiNE
// ...

// PS-98 (client-server system based on late PC-9821s)
