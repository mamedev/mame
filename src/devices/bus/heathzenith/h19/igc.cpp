// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  SigmaSoft Interactive Graphics Controller (IGC) for the Heath TLB

  The IGC uses the first six ports of the SigmaSoft Universal Parallel
  Interface Board, the two Centronics interfaces on the last two ports are
  part of that board.

  The light pen latches the address of the video memory byte under the pen.
  The delay through the real address counter isn't known, so the latched
  address may differ from the hardware by a byte or so.

  Not Currently Implemented
    - Interlace video support (with higher resolution)
    - Trackballs (needs the joystick emulation mode of the Atari and Wico trackballs)
    - Alternate Font ROM support (missing ROM image)

****************************************************************************/

#include "emu.h"
#include "igc.h"

#include "bus/vcs_ctrl/joystick.h"

#include <algorithm>

#define LOG_REG (1U << 1)    // Shows register setup

//#define VERBOSE (LOG_REG)

#include "logmacro.h"

#define LOGREG(...)        LOGMASKED(LOG_REG, __VA_ARGS__)


namespace bus::heathzenith::h19 {

// Automatic fill writes one byte per IGC memory cycle. The memory cycle rate is
// an estimate, not from the documentation: it fills a 64K bank in about 43 ms,
// and the manual gives about 50 ms.
static constexpr XTAL IGC_FILL_CLOCK = MASTER_CLOCK / 8;

namespace {

// The SigmaSoft Atari Adapter Cable connects an input device connector to a DB-9
// for digital Atari and Wico joysticks and trackballs.
void igc_input_devices(device_slot_interface &device)
{
	device.option_add("joy", VCS_JOYSTICK);
}

} // anonymous namespace

/**
 * SigmaSoft Interactive Graphics Controller (IGC)
 */
heath_igc_tlb_device::heath_igc_tlb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: heath_igc_tlb_device(mconfig, HEATH_IGC, tag, owner, clock)
{
}

heath_igc_tlb_device::heath_igc_tlb_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock)
	: heath_tlb_device(mconfig, type, tag, owner, clock)
	, m_input_device(*this, { "left_input", "right_input" })
	, m_lightpen(*this, "lightpen")
	, m_lpstb(true)
{
}

void heath_igc_tlb_device::device_add_mconfig(machine_config &config)
{
	heath_tlb_device::device_add_mconfig(config);

	m_crtc->set_update_row_callback(FUNC(heath_igc_tlb_device::crtc_update_row));
	m_crtc->out_vsync_callback().set(FUNC(heath_igc_tlb_device::igc_vsync_w));

	VCS_CONTROL_PORT(config, m_input_device[0], igc_input_devices, "joy");
	VCS_CONTROL_PORT(config, m_input_device[1], igc_input_devices, "joy");

	// add light pen last so that plugging in light pen doesn't renumber the joysticks
	HEATH_IGC_LIGHTPEN_PORT(config, m_lightpen, igc_lightpen_devices, nullptr);
	m_lightpen->set_screen_tag(m_screen);
	m_lightpen->lpstb_callback().set(FUNC(heath_igc_tlb_device::lpstb_w));

	// the light pen reads the picture, so draw it on skipped frames too
	m_screen->set_video_attributes(VIDEO_ALWAYS_UPDATE);
}

void heath_igc_tlb_device::device_start()
{
	heath_tlb_device::device_start();

	m_p_graphic_ram = make_unique_clear<u8[]>(0x40000);
	save_pointer(NAME(m_p_graphic_ram), 0x40000);

	save_item(NAME(m_data_reg));
	save_item(NAME(m_pixel_video_enabled));
	save_item(NAME(m_character_video_disabled));
	save_item(NAME(m_video_invert_enabled));
	save_item(NAME(m_alternate_character_set_enabled));
	save_item(NAME(m_video_fill_enabled));
	save_item(NAME(m_read_address_increment_disabled));
	save_item(NAME(m_memory_bank_select));
	save_item(NAME(m_io_address));
	save_item(NAME(m_window_address));
	save_item(NAME(m_fill_start));
	save_item(NAME(m_fill_count));
	save_item(NAME(m_pen_address));
	save_item(NAME(m_lpstb));

	m_video_fill_enabled = false;
	m_fill_start         = attotime::zero;
	m_fill_count         = 0;
	m_pen_address        = 0x0000;
}

void heath_igc_tlb_device::device_reset()
{
	heath_tlb_device::device_reset();

	// manual states a master reset clears the control, I/O address and window address
	// registers, stopping any fill in progress. The manual doesn't mention the data
	// register; it's assumed to be cleared too.
	m_video_fill_enabled = false;
	sigma_ctrl_w(0);
	m_data_reg       = 0x00;
	m_io_address     = 0x0000;
	m_window_address = 0x0000;
}

void heath_igc_tlb_device::sigma_w(u8 offset, u8 data)
{
	switch (offset)
	{
	case 0:
		sigma_video_mem_w(data);
		break;
	case 1:
		sigma_io_lo_addr_w(data);
		break;
	case 2:
		sigma_io_hi_addr_w(data);
		break;
	case 3:
		sigma_window_lo_addr_w(data);
		break;
	case 4:
		sigma_window_hi_addr_w(data);
		break;
	case 5:
		sigma_ctrl_w(data);
		break;
	}
}

u8 heath_igc_tlb_device::sigma_r(u8 offset)
{
	u8 val = 0;

	switch (offset)
	{
	case 0:
		val = sigma_video_mem_r();
		break;
	case 1:
		val = m_pen_address & 0xff;
		break;
	case 2:
		val = m_pen_address >> 8;
		break;
	case 3:
		val = input_device_r(0);
		break;
	case 4:
		val = input_device_r(1);
		break;
	case 5:
		val = sigma_ctrl_r();
		break;
	}

	return val;
}

/**
 * Left and Right Input Device registers
 *
 * Input device connector pinout:
 *   pin 1     data strobe, active low, about 1.5 us (not emulated)
 *   pins 2-9  data bits 0-7, pulled up through 4.7k
 *   pin 10    ground
 *   pin 11    Left: active low light pen strobe, Right: not connected
 *   pin 12    +5 volts
 *
 * Through the Atari Adapter Cable a joystick pulls the low five bits low:
 *   bit 0 - Up
 *   bit 1 - Down
 *   bit 2 - Left
 *   bit 3 - Right
 *   bit 4 - Fire
 *
 * The light pen shares the Left connector, its switch is on bit 7.
 */
u8 heath_igc_tlb_device::input_device_r(u32 n)
{
	u8 const joy = m_input_device[n]->read_joy();
	u8 data = 0xe0 | bitswap<5>(joy, 5, 3, 2, 1, 0);

	if (n == 0)
	{
		data &= m_lightpen->data_r();
	}

	return data;
}

/**
 * Light pen strobe
 *
 * The manual only says the strobe is active low, the falling edge is assumed to
 * latch the address of the video memory byte being displayed into the Light Pen
 * Address registers.
 */
void heath_igc_tlb_device::lpstb_w(int state)
{
	if (m_lpstb && !state)
	{
		m_pen_address = video_address(m_screen->vpos(), m_screen->hpos() / 8);
	}

	m_lpstb = bool(state);
}

void heath_igc_tlb_device::sigma_ctrl_w(u8 data)
{
	LOGREG("%s: ctrl_w %02x\n", machine().describe_context(), data);

	// finish any fill in progress with the current bank before it changes
	update_fill();

	bool const fill_was_enabled = m_video_fill_enabled;

	m_pixel_video_enabled             = bool(BIT(data, 0));
	m_character_video_disabled        = bool(BIT(data, 1));
	m_video_invert_enabled            = bool(BIT(data, 2));
	m_alternate_character_set_enabled = bool(BIT(data, 3));
	m_video_fill_enabled              = bool(BIT(data, 4));
	m_read_address_increment_disabled = bool(BIT(data, 5));

	m_memory_bank_select              = BIT(data, 6, 2);

	if (m_video_fill_enabled && !fill_was_enabled)
	{
		m_fill_start = machine().time();
		m_fill_count = 0;
	}
}

/**
 * Automatic video memory fill
 *
 * While the fill bit is set, every memory cycle writes the data register to the
 * selected bank at the I/O address and increments the I/O address. The writes
 * that have happened since the last update are applied here.
 */

// fill writes since the last update, only meaningful while the fill bit is set
u64 heath_igc_tlb_device::fill_writes_pending() const
{
	return (machine().time() - m_fill_start).as_ticks(IGC_FILL_CLOCK) - m_fill_count;
}

void heath_igc_tlb_device::update_fill()
{
	if (!m_video_fill_enabled)
	{
		return;
	}

	u64 const count = fill_writes_pending();
	u32 const bank  = m_memory_bank_select << 16;

	m_fill_count += count;

	if (count >= 0x10000)
	{
		// a full pass covers the whole bank
		std::fill_n(&m_p_graphic_ram[bank], 0x10000, m_data_reg);
		m_io_address += u16(count);
	}
	else
	{
		for (u32 i = 0; i < count; i++)
		{
			m_p_graphic_ram[bank | m_io_address++] = m_data_reg;
		}
	}
}

// the vertical sync drives the NMI, and also brings any fill in progress up to date
void heath_igc_tlb_device::igc_vsync_w(int val)
{
	crtc_vsync_w(val);

	if (val)
	{
		update_fill();
	}
}

u8 heath_igc_tlb_device::sigma_ctrl_r()
{
	u8 ret_val = 0x00;

	ret_val |= m_pixel_video_enabled             ? 0x01 : 0x00;
	ret_val |= m_character_video_disabled        ? 0x02 : 0x00;
	ret_val |= m_video_invert_enabled            ? 0x04 : 0x00;
	ret_val |= m_alternate_character_set_enabled ? 0x08 : 0x00;
	ret_val |= m_video_fill_enabled              ? 0x10 : 0x00;
	ret_val |= m_read_address_increment_disabled ? 0x20 : 0x00;

	ret_val |= m_memory_bank_select << 6;

	if (!machine().side_effects_disabled())
	{
		LOGREG("%s: ctrl_r %02x\n", machine().describe_context(), ret_val);
	}

	return ret_val;
}

void heath_igc_tlb_device::sigma_video_mem_w(u8 data)
{
	LOGREG("%s: video_mem_w %02x\n", machine().describe_context(), data);

	update_fill();

	m_data_reg                                                     = data;

	m_p_graphic_ram[(m_memory_bank_select << 16) + m_io_address++] = data;
}

u8 heath_igc_tlb_device::sigma_video_mem_r()
{
	if (!machine().side_effects_disabled())
	{
		update_fill();
	}

	// control whether m_io_address is incremented during a read
	u32 addr = (m_read_address_increment_disabled || machine().side_effects_disabled()) ?
		((m_memory_bank_select << 16) + m_io_address) :
		((m_memory_bank_select << 16) + m_io_address++);

	return m_p_graphic_ram[addr];
}

void heath_igc_tlb_device::sigma_io_lo_addr_w(u8 data)
{
	LOGREG("%s: io_lo_addr_w %02x\n", machine().describe_context(), data);

	update_fill();

	m_io_address = (m_io_address & 0xff00) | data;
}

void heath_igc_tlb_device::sigma_io_hi_addr_w(u8 data)
{
	LOGREG("%s: io_hi_addr_w %02x\n", machine().describe_context(), data);

	update_fill();

	m_io_address = (data << 8) | (m_io_address & 0x00ff);
}

void heath_igc_tlb_device::sigma_window_lo_addr_w(u8 data)
{
	LOGREG("%s: window_lo_addr_w %02x\n", machine().describe_context(), data);

	m_window_address = (m_window_address & 0xff00) | data;
}

void heath_igc_tlb_device::sigma_window_hi_addr_w(u8 data)
{
	LOGREG("%s: window_hi_addr_w %02x\n", machine().describe_context(), data);

	m_window_address = (data << 8) | (m_window_address & 0x00ff);
}

MC6845_UPDATE_ROW(heath_igc_tlb_device::crtc_update_row)
{
	rgb_t const *const palette = m_palette->palette()->entry_list_raw();
	u32               *p       = &bitmap.pix(y);

	if (de)
	{
		u8 video_invert = m_video_invert_enabled ? 0xff : 0;

		// Fill writes to bank 0 that haven't been applied yet, starting at the I/O address.
		// Drawing works them out rather than bringing the fill up to date.
		u32 fill_pending = 0;

		if (m_pixel_video_enabled && m_video_fill_enabled && (m_memory_bank_select == 0))
		{
			fill_pending = u32(std::min<u64>(fill_writes_pending(), 0x10000));
		}

		for (int x = 0; x < x_count; x++)
		{
			u8 output = 0x00;

			if (!m_character_video_disabled)
			{
				u8 inv = (x == cursor_x) ? 0xff : 0;
				u8 chr = m_p_videoram[(ma + x) & 0x7ff];

				if (chr & 0x80)
				{
					inv ^= 0xff;
					chr &= 0x7f;
				}

				// TODO: handle alt font
				output |= m_p_chargen[(chr << 4) | ra] ^ inv;
			}

			// Pixel video is always from bank 0, the bank select bits only affect data I/O.
			// Bank 2 is also displayed in bank interlace mode, which is not implemented.
			if (m_pixel_video_enabled)
			{
				u16 const addr = video_address(y, x);

				output |= (u16(addr - m_io_address) < fill_pending) ? m_data_reg : m_p_graphic_ram[addr];
			}

			output ^= video_invert;

			for (int b = 0; 8 > b; ++b)
			{
				*p++ = palette[BIT(output, b)];
			}
		}
	}
	else
	{
		std::fill_n(p, x_count * 8, palette[0]);
	}
}

} // namespace bus::heathzenith::h19

DEFINE_DEVICE_TYPE_PRIVATE(HEATH_IGC, device_heath_tlb_card_interface, bus::heathzenith::h19::heath_igc_tlb_device, "heath_igc_tlb", "Heath Terminal Logic Board plus SigmaSoft Interactive Graphics Controller")
