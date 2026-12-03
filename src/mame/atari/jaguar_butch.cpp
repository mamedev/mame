// license:BSD-3-Clause
// copyright-holders: Angelo Salese
/**************************************************************************************************

Jaguar CD "Butch"

- [CDMICRO SCH] 83C654 MCU (80C51 derivative)
- [DECODER SCH] SAA7345 "CMOS digital decoding IC with RAM for Compact Disc"
- [DRIVERS SCH] 2x TDA7073A "Dual BTL power driver"
- [DROPOUT SCH]
- [SERVO SCH] TDA1301T "Digital servo processor (DSIC2)", attached to a TP400 "(DALAS)" (nosic?)
- [Connector] Jaguar cart down, Alpine Daughter Card on top (and a cart connector passthrough),
  page is mostly unreadable ...

TODO:
- workbench HLE stub;
- I2S connects to Jerry, which implies a roundtrip around external SMODEs;

**************************************************************************************************/

#include "emu.h"
#include "jaguar_butch.h"

#define LOG_COMMAND (1 << 1)

#define VERBOSE (LOG_GENERAL | LOG_COMMAND)
#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"

DEFINE_DEVICE_TYPE(JAGCD_BUTCH, jagcd_butch_device, "jagcd_butch", "Atari Jaguar CD Butch")


jagcd_butch_device::jagcd_butch_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, JAGCD_BUTCH, tag, owner, clock)
	, device_memory_interface(mconfig, *this)
	, m_space_config("regs", ENDIANNESS_BIG, 32, 6, 0, address_map_constructor(FUNC(jagcd_butch_device::regs_map), this))
	, m_cdrom(*this, "cdrom")
	, m_eeprom(*this, "eeprom")
{
}

void jagcd_butch_device::device_add_mconfig(machine_config &config)
{
	CDROM(config, "cdrom").set_interface("cdrom");

	// NM93C14
	EEPROM_93C46_16BIT(config, m_eeprom);
}


void jagcd_butch_device::device_start()
{
	save_item(NAME(m_irq_status));
	save_item(NAME(m_irq_enable));
	save_item(NAME(m_ds_control));
	save_item(NAME(m_ds_data));
	save_item(NAME(m_response_data));
	save_item(NAME(m_head));
	save_item(NAME(m_tail));

	m_command_timer = timer_alloc(FUNC(jagcd_butch_device::command_execute_cb), this);
}

void jagcd_butch_device::device_reset()
{
	m_irq_status = m_irq_enable = 0;
	m_head = 0;
	m_tail = 0;
	m_ds_control = 0;
	m_command_timer->adjust(attotime::never);
}

device_memory_interface::space_config_vector jagcd_butch_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(0, &m_space_config)
	};
}

// Host interface
uint32_t jagcd_butch_device::iobus_r(offs_t offset, uint32_t mem_mask)
{
	return space().read_dword(offset * 4, mem_mask);
}

void jagcd_butch_device::iobus_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	space().write_dword(offset * 4, data, mem_mask);
}

void jagcd_butch_device::regs_map(address_map &map)
{
	map(0x00, 0x03).rw(FUNC(jagcd_butch_device::irq_status_r), FUNC(jagcd_butch_device::irq_enable_w));
	map(0x04, 0x07).rw(FUNC(jagcd_butch_device::ds_control_r), FUNC(jagcd_butch_device::ds_control_w));
	map(0x08, 0x0b).rw(FUNC(jagcd_butch_device::ds_data_r), FUNC(jagcd_butch_device::ds_data_w));
	map(0x10, 0x13).rw(FUNC(jagcd_butch_device::i2s_control_r), FUNC(jagcd_butch_device::i2s_control_w));
	// [0x14]: CD subcode control register
	// [0x18]: Subcode data register A
	// [0x1C]: Subcode data register B
	// [0x20]: Subcode time and compare enable
	// [0x24]: I2S FIFO data
	// [0x28]: I2S FIFO data (old)
	// [0x2c]: EEPROM access, splash screen changes depending on what's there
	map(0x2c, 0x2f).lrw32(
		NAME([this] (offs_t offset, uint32_t mem_mask) {
			// TODO: access bit 4 at startup, pinpoint for what
			return (m_eeprom->do_read() << 3);
		}),
		NAME([this] (offs_t offset, uint32_t data, uint32_t mem_mask) {
			if (ACCESSING_BITS_0_7)
			{
				m_eeprom->di_write(BIT(data, 2));
				m_eeprom->clk_write(BIT(data, 1));
				m_eeprom->cs_write(BIT(data, 0));
			}
		})
	);
}

// (R) 15-8
// -x-- ---- CD uncorrectable data error pending
// --x- ---- Response from CD drive pending
// ---x ---- Command to CD drive pending
// ---- x--- Subcode data pending
// ---- -x-- Frame pending
// ---- --x- CD data FIFO half-full flag pending
uint32_t jagcd_butch_device::irq_status_r(offs_t offset)
{
	return m_irq_status;
}

// (W) 16-23
// -x-- ---- CIRC failure irq
// --x- ---- CD module command RX buffer full irq
// ---x ---- CD module command TX buffer empty irq
// ---- x--- Enable pre-set subcode time-match found irq
// ---- -x-- Enable CD subcode frame-time irq
// ---- --x- Enable CD data FIFO half full irq
// ---- ---x set to enable irq
void jagcd_butch_device::irq_enable_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (ACCESSING_BITS_16_23)
	{
		COMBINE_DATA(&m_irq_enable);
		m_irq_enable &= 0x7f << 16;
		LOG("irq_enable_w: %08x & %08x\n", data, mem_mask);
	}
}

// TODO: no clue yet about what this register does, verbose on reads
uint32_t jagcd_butch_device::ds_control_r(offs_t offset, uint32_t mem_mask)
{
//  if (!machine().side_effects_disabled())
//      LOG("ds_control_r: read\n", mem_mask);
	return m_ds_control;
}

void jagcd_butch_device::ds_control_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	COMBINE_DATA(&m_ds_control);
	LOG("ds_control_w: %08x & %08x\n", data, mem_mask);
}

uint32_t jagcd_butch_device::ds_data_r(offs_t offset, uint32_t mem_mask)
{
	if (machine().side_effects_disabled())
		return 0xffff;
	if (m_head <= m_tail)
	{
		LOG("ds_data_r: underflow! (%d == %d)\n", m_head, m_tail);
		return 0xffff;
	}

	uint32_t res = 0;

	if (ACCESSING_BITS_0_15)
	{
		res |= m_response_data[m_tail++];
		m_tail %= RESPONSE_SIZE;
	}

	return res;
}

void jagcd_butch_device::ds_data_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	if (m_irq_status & IRQ_COMMAND)
	{
		LOG("Warning: ds_data_w spurious command written %08x & %08x\n", data, mem_mask);
		return;
	}
	if (ACCESSING_BITS_0_15)
	{
		m_ds_data = data & 0xffff;
		m_irq_status |= IRQ_COMMAND;
		m_irq_status &= ~IRQ_RESPONSE;
		// TODO: stub
		// 12 MHz connected near 83C654, 1024 cycles is an extremely optimistic time particularly
		// for some commands.
		m_command_timer->adjust(attotime::from_ticks(1024, XTAL(12'000'000) / 4));
	}
}

/*
 * ---x ---- FIFO not empty
 * ---- x--- Host bus width (1 = 16-bit, 0 = 32-bit)
 * ---- -?-- <unknown>, used at startup
 * ---- --x- I2S path to Jerry enabled
 * ---- ---x I2S data from drive enabled
 */
uint32_t jagcd_butch_device::i2s_control_r(offs_t offset)
{
	const bool fifo_empty = m_head == m_tail;
	return (!fifo_empty << 4) | (m_i2s_control & 3);
}

void jagcd_butch_device::i2s_control_w(offs_t offset, uint32_t data, uint32_t mem_mask)
{
	LOG("i2s_control_w: %08x %08x\n", data, mem_mask);
	if (ACCESSING_BITS_0_7)
		m_i2s_control = data & 3;
}

/*
 *  0x01 Play Title
 *  0x02 Stop
 *  0x03 Read TOC
 *  0x04 Pause
 *  0x05 Unpause
 *  0x09 Get Title Len
 *  0x0a Open Tray
 *  0x0b Close Tray
 *  0x0d Get Comp Time
 *  0x10 Goto ABS Min
 *  0x11 Goto ABS Sec
 *  0x12 Goto ABS Frame
 *  0x14 Read Long TOC
 *  0x15 Set Mode
 *  0x16 Get Error
 *  0x17 Clear Error
 *  0x18 Spin Up
 *  0x20 Play AB Min
 *  0x21 Play AB Sec
 *  0x22 Play AB Frame
 *  0x23 Stop AB Min
 *  0x24 Stop AB Sec
 *  0x25 Stop AB Frame
 *  0x26 AB Release
 *  0x50 Get Disc Status
 *  0x51 Set Volume
 *  0x54 Get Maxsession
 *  0x70 Set DAC mode (?)
 *  0xa0-0xaf User Define (???)
 *  0xf0 Service
 *  0xf1 Sledge
 *  0xf2 Focus
 *  0xf3 Turntable
 *  0xf4 Radial
 */
TIMER_CALLBACK_MEMBER(jagcd_butch_device::command_execute_cb)
{
	if (!(m_irq_status & IRQ_COMMAND))
	{
		LOG("Warning: command timer tick while status bit is off!\n");
		return;
	}

	switch(m_ds_data >> 8)
	{
		case 0x01:
		{
			const uint8_t param = m_ds_data & 0xff;
			LOGMASKED(LOG_COMMAND, "01h: Play Title %d\n", param);
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0100 | param;
			// TODO: actually prepare to playback, underflows
			break;
		}
		case 0x02:
		{
			LOGMASKED(LOG_COMMAND, "02h: Stop %02x\n", m_ds_data & 0xff);
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0200;
			// TODO: actually stop CD drive
			break;
		}

		case 0x03:
		{
			const uint8_t param = m_ds_data & 0xff;
			LOGMASKED(LOG_COMMAND, "03h: Read TOC (session %02d)\n", param + 1);
			if(!m_cdrom->exists())
			{
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;
				LOGMASKED(LOG_COMMAND, "\tNo Disc\n");
				break;
			}
			// TODO: punt on multisession for now
			if(param >= 1)
			{
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;
				LOGMASKED(LOG_COMMAND, "\tUnhandled session %02x\n", param);
				break;
			}

			const uint8_t first = 1;
			const uint8_t last = m_cdrom->get_last_track(); //param == 1 ? m_cdrom->get_last_track() : m_cdrom->get_last_session();

			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x2000 | first;
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x2100 | last;

			const uint32_t msf = cdrom_file::lba_to_msf_alt(m_cdrom->get_track_start(0xaa) + 150);
			const uint8_t minutes = (msf >> 16) & 0xff;
			const uint8_t seconds = (msf >> 8) & 0xff;
			const uint8_t frames = msf & 0xff;

			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x2200 | minutes;
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x2300 | seconds;
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x2400 | frames;
			// NULL terminate
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;
			LOGMASKED(LOG_COMMAND, "\tfirst %d last %d MSF %02d:%02d:%02d\n", first, last, minutes, seconds, frames);
			break;
		}

		case 0x14:
		{
			const uint8_t param = m_ds_data & 0xff;
			LOGMASKED(LOG_COMMAND, "14h: Read Long TOC (session: %02d)\n", param);

			if(!m_cdrom->exists())
			{
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;
				LOGMASKED(LOG_COMMAND, "\tNo Disc\n");
				break;
			}

			const int num_tracks = m_cdrom->get_last_track();

			for(int track = 0; track < num_tracks; track++)
			{
				const uint8_t adr = m_cdrom->get_adr_control(track);
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x6000 | (track + 1);
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x6100 | (track + 1);

				const uint32_t msf = cdrom_file::lba_to_msf_alt(m_cdrom->get_track_start(track) + 150);
				const uint8_t minutes = (msf >> 16) & 0xff;
				const uint8_t seconds = (msf >> 8) & 0xff;
				const uint8_t frames = msf & 0xff;

				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x6200 | minutes;
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x6300 | seconds;
				m_response_data[(m_head++) % RESPONSE_SIZE] = 0x6400 | frames;
				LOGMASKED(LOG_COMMAND, "\ttrack %02d adr %02x MSF %02d:%02d:%02d\n", track + 1, adr, minutes, seconds, frames);
			}
			// NULL terminate
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;

			break;
		}

		case 0x15:
			LOGMASKED(LOG_COMMAND, "15h: Set CD mode %02x\n", m_ds_data & 0xff);
			// TODO: should probably set drive operational flags
			// TODO: DSP goes here after 68k sent the initial 0x70 -> 0x15 bootstrap commands.
			// Needs to NULL terminate?
			//machine().debug_break();
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x1700 | (m_ds_data & 0xff);
			//m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;

			m_head %= RESPONSE_SIZE;
			break;

		case 0x70:
			LOGMASKED(LOG_COMMAND, "70h: Set DAC data %02x\n", m_ds_data & 0xff);
			// TODO: just pass the same data back
			m_response_data[(m_head++) % RESPONSE_SIZE] = m_ds_data;
			break;

		default:
			LOGMASKED(LOG_COMMAND, "Unhandled command %04x\n", m_ds_data);
			// vestigial, won't stop BIOS into underflowing anyway
			m_response_data[(m_head++) % RESPONSE_SIZE] = 0x0400;
			machine().debug_break();
			break;
	}
	m_irq_status &= ~IRQ_COMMAND;
	m_irq_status |= IRQ_RESPONSE;
}
