// license:BSD-3-Clause
// copyright-holders:Mark Garlanger, Paul Galbraith
/***************************************************************************

  Heathkit H-17 Floppy controller

    This was an option for both the Heathkit H8 and H89 computer systems.
    The bus attachments are h89/h17_fdc.cpp (H-88-1) and h8/h_8_17.cpp
    (H-8-17).

  TODO
    - writing to disk images

****************************************************************************/

#include "emu.h"
#include "h17_fdc_base.h"

#include "formats/h17disk.h"


#define LOG_REG   (1U << 1) // Register setup
#define LOG_LINES (1U << 2) // Control lines
#define LOG_DRIVE (1U << 3) // Drive select
#define LOG_FUNC  (1U << 4) // Function calls
#define LOG_SETUP (1U << 5)

//#define VERBOSE (LOG_GENERAL | LOG_REG | LOG_LINES | LOG_DRIVE | LOG_FUNC)

#include "logmacro.h"

#define LOGREG(...)        LOGMASKED(LOG_REG, __VA_ARGS__)
#define LOGLINES(...)      LOGMASKED(LOG_LINES, __VA_ARGS__)
#define LOGDRIVE(...)      LOGMASKED(LOG_DRIVE, __VA_ARGS__)
#define LOGFUNC(...)       LOGMASKED(LOG_FUNC, __VA_ARGS__)
#define LOGSETUP(...)      LOGMASKED(LOG_SETUP, __VA_ARGS__)

#ifdef _MSC_VER
#define FUNCNAME __func__
#else
#define FUNCNAME __PRETTY_FUNCTION__
#endif


heath_h17_fdc_base_device::heath_h17_fdc_base_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, type, tag, owner, clock)
	, m_s2350(*this, "s2350")
	, m_floppies(*this, "floppy%u", 0U)
	, m_tx_timer(*this, "tx_timer")
	, m_rx_timer(nullptr)
	, m_floppy(nullptr)
{
}

void heath_h17_fdc_base_device::write(offs_t offset, u8 data)
{
	LOGFUNC("%s: reg: %d val: 0x%02x\n", FUNCNAME, offset, data);

	switch (offset)
	{
		case 0: // data port
			m_s2350->transmitter_holding_reg_w(data);
			break;
		case 1: // fill character
			m_s2350->transmit_fill_reg_w(data);
			break;
		case 2: // sync port
			m_s2350->receiver_sync_reg_w(data);
			break;
		case 3: // control port
			ctrl_w(data);
			break;
	}
}

// Returns the drive if its select bit is set and a drive is fitted.
floppy_image_device *heath_h17_fdc_base_device::selected_floppy(int drive)
{
	return BIT(m_drive_select, drive) ? m_floppies[drive]->get_device() : nullptr;
}

floppy_image_device *heath_h17_fdc_base_device::first_selected_floppy()
{
	for (int i = 0; i < MAX_FLOPPY_DRIVES; i++)
	{
		if (BIT(m_drive_select, i))
		{
			return m_floppies[i]->get_device();
		}
	}

	return nullptr;
}

void heath_h17_fdc_base_device::set_floppy(floppy_image_device *floppy)
{
	if (m_floppy == floppy)
	{
		return;
	}

	LOGDRIVE("%s: selecting new drive\n", FUNCNAME);

	m_floppy = floppy;

	// set any latched signals
	if (m_floppy)
	{
		m_floppy->ss_w(m_side);
	}

	reset_rx_separator();
}

void heath_h17_fdc_base_device::side_select_w(int state)
{
	m_side = BIT(state, 0);

	if (m_floppy)
	{
		m_floppy->ss_w(m_side);
		reset_rx_separator();
	}
}

// The direction and step lines go to every drive, and each selected drive
// acts on them.

void heath_h17_fdc_base_device::dir_w(int state)
{
	LOGFUNC("%s: step dir: 0x%02x\n", FUNCNAME, state);

	for (int i = 0; i < MAX_FLOPPY_DRIVES; i++)
	{
		if (floppy_image_device *const floppy = selected_floppy(i))
		{
			floppy->dir_w(state);
		}
	}
}

void heath_h17_fdc_base_device::step_w(int state)
{
	LOGFUNC("%s: step: 0x%02x\n", FUNCNAME, state);

	// the drives take STEP active low
	for (int i = 0; i < MAX_FLOPPY_DRIVES; i++)
	{
		if (floppy_image_device *const floppy = selected_floppy(i))
		{
			floppy->stp_w(state ? 0 : 1);
		}
	}

	// Every write to the control port comes here, most of them with the
	// step bit unchanged.  Only a change of the bit resets the data
	// separator.  Resetting it on every write could drop a bit cell that
	// is half received.
	if (bool(state) != m_step)
	{
		m_step = bool(state);

		if (m_floppy)
		{
			reset_rx_separator();
		}
	}
}

void heath_h17_fdc_base_device::set_motor(bool motor_on)
{
	if (m_motor_on == motor_on)
	{
		return;
	}

	m_motor_on = motor_on;

	for (auto &elem : m_floppies)
	{
		floppy_image_device *floppy = elem->get_device();
		if (floppy)
		{
			LOGFUNC("%s: motor: %d\n", FUNCNAME, motor_on);

			floppy->mon_w(!motor_on);
		}
	}

	reset_rx_separator();
}

// Receive data separator.  The board has no PLL, so the cell rate is fixed and
// each flux transition only moves the phase.  The first pulse in a cell is its
// clock; after that a pulse near the middle is a data 1, a later one is the
// next cell's clock, and an earlier one is dropped.

void heath_h17_fdc_base_device::schedule_rx_cell()
{
	if (!m_motor_on || !m_floppy)
	{
		m_rx_timer->adjust(attotime::never);
		return;
	}

	// Wake for whichever comes first, the next flux transition or the end of
	// the cell being assembled.
	attotime const cell_end = m_rx_cell_start + fm_bit_time();
	attotime const edge     = m_floppy->get_next_transition(m_rx_scan);
	attotime const next     = (!edge.is_never() && edge < cell_end) ? edge : cell_end;
	attotime const now      = machine().time();

	m_rx_timer->adjust(next > now ? next - now : attotime::zero);
}

void heath_h17_fdc_base_device::reset_rx_separator()
{
	m_rx_cell_start = machine().time();
	m_rx_scan       = m_rx_cell_start;
	m_rx_have_clock = false;
	m_rx_data       = false;

	schedule_rx_cell();
}

void heath_h17_fdc_base_device::rx_emit_cell()
{
	m_s2350->rx_w(m_rx_data ? 1 : 0);
	m_s2350->rcp_w();

	m_rx_have_clock = false;
	m_rx_data       = false;
}

TIMER_CALLBACK_MEMBER(heath_h17_fdc_base_device::rx_timer_cb)
{
	if (!m_motor_on || !m_floppy)
	{
		m_rx_timer->adjust(attotime::never);
		return;
	}

	attotime const now       = machine().time();
	attotime const half      = fm_cell_time();
	attotime const win_open  = (half * 3) / 4;
	attotime const win_close = (half * 5) / 4;

	while (true)
	{
		attotime const cell_end = m_rx_cell_start + fm_bit_time();
		attotime const edge     = m_floppy->get_next_transition(m_rx_scan);

		if (!edge.is_never() && edge < cell_end && edge <= now)
		{
			m_rx_scan = edge;

			attotime const in_cell = edge - m_rx_cell_start;
			if (!m_rx_have_clock)
			{
				// Before the data window: a phase half a cell out would
				// otherwise eat each clock as data and never recover.
				m_rx_cell_start = edge;
				m_rx_have_clock = true;
			}
			else if (in_cell >= win_open && in_cell < win_close)
			{
				m_rx_data = true;
			}
			else if (in_cell >= win_close)
			{
				// The next cell's clock, ending this cell early.
				rx_emit_cell();

				m_rx_cell_start = edge;
				m_rx_have_clock = true;
			}
			// Anything else is too early to be data, and must not move the
			// phase.
		}
		else if (cell_end <= now)
		{
			// No clock ended the cell; roll on to the next.  On the board
			// each clock pulse starts the 5.9 us data window, and the end of
			// the window clocks the bit into the USRT (595-2160-03, page
			// 23).  A cell that had no clock pulse gives the USRT nothing,
			// so an empty drive or an unwritten track sends it no bits.
			if (m_rx_have_clock)
			{
				rx_emit_cell();
			}
			m_rx_cell_start = cell_end;
		}
		else
		{
			break;
		}
	}

	schedule_rx_cell();
}

void heath_h17_fdc_base_device::ctrl_w(u8 val)
{
	m_write_gate = bool(BIT(val, CTRL_WRITE_GATE));

	set_motor(bool(BIT(val, CTRL_MOTOR_ON)));

	// Each drive has its own select bit, so more than one can be selected.
	m_drive_select =
		(BIT(val, CTRL_DRIVE_SELECT_0) << 0) |
		(BIT(val, CTRL_DRIVE_SELECT_1) << 1) |
		(BIT(val, CTRL_DRIVE_SELECT_2) << 2);

	LOGFUNC("%s: drive select: 0x%x\n", FUNCNAME, m_drive_select);

	set_floppy(first_selected_floppy());

	dir_w(!BIT(val, CTRL_DIRECTION));

	step_w(BIT(val, CTRL_STEP_COMMAND));

	set_ram_write_enable(BIT(val, CTRL_WRITE_ENABLE_RAM));
}

void heath_h17_fdc_base_device::clear_ctrl()
{
	ctrl_w(0x00);
}

u8 heath_h17_fdc_base_device::read(offs_t offset)
{
	u8 val = 0;

	switch (offset)
	{
		case 0: // data port
			val = m_s2350->receiver_output_reg_r();
			break;
		case 1: // status port
			val = m_s2350->status_word_r();
			break;
		case 2: // sync port
			val = m_s2350->receiver_sync_search();

			// the same read strobe resets the sync latch
			if (!machine().side_effects_disabled())
			{
				m_sync_char_received = false;
			}
			break;
		case 3: // floppy status port
			val = floppy_status_r();
			break;
	}

	LOGREG("%s: reg: %d val: 0x%02x\n", FUNCNAME, offset, val);

	return val;
}

u8 heath_h17_fdc_base_device::floppy_status_r()
{
	u8 val = 0;

	// statuses from the floppy drive
	if (m_floppy)
	{
		// index/sector hole
		val |= m_floppy->idx_r() ? 0x01 : 0x00;

		// track 0
		val |= m_floppy->trk00_r() ? 0x00 : 0x02;

		// disk is write-protected
		val |= m_floppy->wpt_r() ? 0x04 : 0x00;
	}
	else
	{
		LOGREG("%s: no drive selected\n", FUNCNAME);
	}

	// status from USRT
	val |= m_sync_char_received ? 0x08 : 0x00;

	LOGFUNC("%s: val: 0x%02x\n", FUNCNAME, val);

	return val;
}

void heath_h17_fdc_base_device::device_start()
{
	m_rx_timer = timer_alloc(FUNC(heath_h17_fdc_base_device::rx_timer_cb), this);

	m_motor_on           = false;
	m_write_gate         = false;
	m_sync_char_received = false;

	// The H-17-1 drives are single-sided, so nothing drives side select.
	m_side = 0;

	m_drive_select = 0;
	m_step         = false;

	save_item(NAME(m_motor_on));
	save_item(NAME(m_write_gate));
	save_item(NAME(m_sync_char_received));
	save_item(NAME(m_rx_cell_start));
	save_item(NAME(m_rx_scan));
	save_item(NAME(m_rx_have_clock));
	save_item(NAME(m_rx_data));
	save_item(NAME(m_side));
	save_item(NAME(m_drive_select));
	save_item(NAME(m_step));
}

void heath_h17_fdc_base_device::device_post_load()
{
	// Set the pointer directly.  set_floppy() would also reset the data
	// separator, losing the state that was just loaded.
	m_floppy = first_selected_floppy();
}

void heath_h17_fdc_base_device::device_reset()
{
	m_sync_char_received = false;

	clear_ctrl();

	start_tx_clock();
	reset_rx_separator();
}

void heath_h17_fdc_base_device::start_tx_clock()
{
	attotime const period = fm_bit_time();

	m_tx_timer->adjust(period, 0, period);
}

static void h17_floppies(device_slot_interface &device)
{
	// H-17-1
	device.option_add("ssdd", FLOPPY_525_SSDD);

	// Future plans - test and verify higher capacity drives with LLC's BIOS-80 for CP/M and an HUG's enhanced HDOS driver
	//  - FLOPPY_525_SSQD
	//  - FLOPPY_525_DD
	//  - FLOPPY_525_QD (H-17-4)
}

TIMER_DEVICE_CALLBACK_MEMBER(heath_h17_fdc_base_device::tx_timer_cb)
{
	m_s2350->tcp_w();
}

void heath_h17_fdc_base_device::floppy_formats(format_registration &fr)
{
	fr.add(FLOPPY_H17D_FORMAT);
}

void heath_h17_fdc_base_device::device_add_mconfig(machine_config &config)
{
	S2350(config, m_s2350);
	m_s2350->sync_character_received_cb().set(FUNC(heath_h17_fdc_base_device::sync_character_received));

	for (int i = 0; i < MAX_FLOPPY_DRIVES; i++)
	{
		FLOPPY_CONNECTOR(config, m_floppies[i], h17_floppies, "ssdd", heath_h17_fdc_base_device::floppy_formats);
		m_floppies[i]->enable_sound(true);
	}

	TIMER(config, m_tx_timer).configure_generic(FUNC(heath_h17_fdc_base_device::tx_timer_cb));
}

void heath_h17_fdc_base_device::sync_character_received(int state)
{
	LOGFUNC("%s: state: %d\n", FUNCNAME, state);

	// Bit 3 of the floppy status port comes from a latch, not straight from
	// the USRT.  SCR sets the latch, and the port 176 read strobe resets it,
	// the same strobe that restarts the USRT's sync search.  So the bit
	// stays set after a status read at port 175 clears SCR.
	//
	//   H-8-17 (595-2195-01): SCR is U15 pin 8, the latch is U5A and U5B,
	//                         set through U5C and reset on U5A pin 2
	//   H-88-1:               SCR is U802 pin 8, the latch is U809A and
	//                         U809B, set through U809D and reset from
	//                         U801 pin 6
	if (state)
	{
		m_sync_char_received = true;
	}
}
