// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Dallas DS1302 Trickle-Charge Timekeeping Chip emulation

**********************************************************************/

#include "emu.h"
#include "ds1302.h"

#include <algorithm>

//#define VERBOSE 1
#include "logmacro.h"


//**************************************************************************
//  MACROS / CONSTANTS
//**************************************************************************

enum
{
	STATE_COMMAND,
	STATE_INPUT,
	STATE_OUTPUT,
	STATE_COMPLETE
};

enum
{
	REGISTER_SECONDS = 0,
	REGISTER_MINUTES,
	REGISTER_HOUR,
	REGISTER_DATE,
	REGISTER_MONTH,
	REGISTER_DAY,
	REGISTER_YEAR,
	REGISTER_CONTROL,
	REGISTER_TRICKLE
};


#define COMMAND_READ    (m_cmd & 0x01)
#define COMMAND_RAM     (m_cmd & 0x40)
#define COMMAND_VALID   (m_cmd & 0x80)
#define COMMAND_BURST   (((m_cmd >> 1) & 0x1f) == 0x1f)
#define CLOCK_HALT      (m_reg[REGISTER_SECONDS] & 0x80)
#define WRITE_PROTECT   (m_reg[REGISTER_CONTROL] & 0x80)
#define BURST_END       (COMMAND_RAM ? m_ram_size : (REGISTER_CONTROL + 1))



//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

// device type definition
DEFINE_DEVICE_TYPE(DS1202, ds1202_device, "ds1202", "Dallas DS1202 Serial Timekeeping Chip")
DEFINE_DEVICE_TYPE(DS1302, ds1302_device, "ds1302", "Dallas DS1302 Trickle-Charge Timekeeping Chip")


//-------------------------------------------------
//  ds1302_device - constructor
//-------------------------------------------------

ds1302_device::ds1302_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, uint8_t ram_size)
	: device_t(mconfig, type, tag, owner, clock),
		device_rtc_interface(mconfig, *this),
		device_nvram_interface(mconfig, *this),
		m_default_data(*this, DEVICE_SELF),
		m_ram_size(ram_size),
		m_clock_size((type == DS1302) ? (REGISTER_TRICKLE + 1) : (REGISTER_CONTROL + 1))
{
}

ds1302_device::ds1302_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: ds1302_device(mconfig, DS1302, tag, owner, clock, 0x1f)
{
}


//-------------------------------------------------
//  ds1202_device - constructor
//-------------------------------------------------

ds1202_device::ds1202_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: ds1302_device(mconfig, DS1202, tag, owner, clock, 0x18)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void ds1302_device::device_start()
{
	// allocate timers
	m_clock_timer = timer_alloc(FUNC(ds1302_device::clock_tick), this);
	m_clock_timer->adjust(attotime::from_hz(clock() / 32768), 0, attotime::from_hz(clock() / 32768));

	m_clk = 0;
	m_ce = 0;
	m_io = 0;
	m_data = 0;
	m_addr = 0;
	m_state = STATE_COMMAND;
	m_bits = 0;
	m_cmd = 0;

	std::fill(std::begin(m_reg), std::end(m_reg), 0);
	std::fill(std::begin(m_user), std::end(m_user), 0);

	// state saving
	save_item(NAME(m_ce));
	save_item(NAME(m_clk));
	save_item(NAME(m_io));
	save_item(NAME(m_state));
	save_item(NAME(m_bits));
	save_item(NAME(m_cmd));
	save_item(NAME(m_data));
	save_item(NAME(m_addr));
	save_item(NAME(m_reg));
	save_item(NAME(m_user));
	save_pointer(NAME(m_ram), m_ram_size);
}


//-------------------------------------------------
//  clock_tick - advance the clock if enabled
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(ds1302_device::clock_tick)
{
	if (!CLOCK_HALT)
	{
		advance_seconds();
	}
}


//-------------------------------------------------
//  nvram_default - called to initialize NVRAM to
//  its default state
//-------------------------------------------------

void ds1302_device::nvram_default()
{
	std::fill_n(&m_ram[0], m_ram_size, 0);

	if (m_default_data.found())
		std::copy_n(&m_default_data[0], std::min<std::size_t>(m_default_data.length(), m_ram_size), &m_ram[0]);
}


//-------------------------------------------------
//  nvram_read - called to read NVRAM from the
//  .nv file
//-------------------------------------------------

bool ds1302_device::nvram_read(util::read_stream &file)
{
	auto const [err, actual] = read(file, &m_ram[0], m_ram_size);
	return !err && (actual == m_ram_size);
}


//-------------------------------------------------
//  nvram_write - called to write NVRAM to the
//  .nv file
//-------------------------------------------------

bool ds1302_device::nvram_write(util::write_stream &file)
{
	auto const [err, actual] = write(file, &m_ram[0], m_ram_size);
	return !err;
}


//-------------------------------------------------
//  rtc_clock_updated -
//-------------------------------------------------

void ds1302_device::rtc_clock_updated(int year, int month, int day, int day_of_week, int hour, int minute, int second)
{
	m_reg[REGISTER_YEAR] = convert_to_bcd(year);
	m_reg[REGISTER_DAY] = day_of_week;
	m_reg[REGISTER_MONTH] = convert_to_bcd(month);
	m_reg[REGISTER_DATE] = convert_to_bcd(day);
	if (BIT(m_reg[REGISTER_HOUR], 7))
	{
		int const hour12 = hour % 12;
		m_reg[REGISTER_HOUR] = 0x80 | (hour >= 12 ? 0x20 : 0) | convert_to_bcd(hour12 ? hour12 : 12);
	}
	else
	{
		m_reg[REGISTER_HOUR] = convert_to_bcd(hour);
	}
	m_reg[REGISTER_MINUTES] = convert_to_bcd(minute);
	m_reg[REGISTER_SECONDS] = (m_reg[REGISTER_SECONDS] & 0x80) | convert_to_bcd(second);
}


//-------------------------------------------------
//  ce_w - chip enable write
//-------------------------------------------------

void ds1302_device::ce_w(int state)
{
	if (state && !m_ce)
	{
		LOG("Data Transfer Initiated\n");

		// synchronize user buffers
		std::copy_n(m_reg, m_clock_size, m_user);
	}
	else if (!state && m_ce)
	{
		LOG("Data Transfer Terminated\n");

		// Calendar writes transfer when CE falls. An incomplete clock burst has no effect.
		if ((m_state == STATE_COMPLETE) && COMMAND_VALID && !COMMAND_RAM && (COMMAND_BURST || (m_addr < m_clock_size)))
		{
			if (!WRITE_PROTECT || (!COMMAND_BURST && (m_addr == REGISTER_CONTROL)))
				commit_clock_write();
		}

		// terminate data transfer
		m_state = STATE_COMMAND;
		m_bits = 0;
	}

	m_ce = state;
}


//-------------------------------------------------
//  load_shift_register -
//-------------------------------------------------

void ds1302_device::load_shift_register()
{
	if (COMMAND_READ)
	{
		if (COMMAND_RAM)
		{
			m_data = m_addr < m_ram_size ? m_ram[m_addr] : 0;

			LOG("Read RAM %u: %02x\n", m_addr, m_data);
		}
		else
		{
			m_data = m_addr < m_clock_size ? m_user[m_addr] : 0;

			LOG("Read Clock %u: %02x\n", m_addr, m_data);
		}
	}
	else
	{
		if (COMMAND_RAM)
		{
			LOG("Write RAM %u: %02x\n", m_addr, m_data);

			if (!WRITE_PROTECT && (m_addr < m_ram_size))
				m_ram[m_addr] = m_data;
		}
		else if (m_addr < m_clock_size)
		{
			LOG("Write Clock %u: %02x\n", m_addr, m_data);

			static constexpr u8 MASKS[] = { 0xff, 0x7f, 0xbf, 0x3f, 0x1f, 0x07, 0xff, 0x80, 0xff };
			m_user[m_addr] = m_data & MASKS[m_addr];
		}
	}
}


//-------------------------------------------------
//  commit_clock_write - transfer only the registers written
//-------------------------------------------------

void ds1302_device::commit_clock_write()
{
	int const first = COMMAND_BURST ? REGISTER_SECONDS : m_addr;
	int const last = COMMAND_BURST ? (REGISTER_CONTROL + 1) : (m_addr + 1);
	std::copy(m_user + first, m_user + last, m_reg + first);
	if (first > REGISTER_YEAR)
		return;

	// Invalid calendar values are unspecified. Keep the shared RTC's counters in range.
	u8 const hour_reg = m_reg[REGISTER_HOUR];
	int const hour = BIT(hour_reg, 7)
			? (bcd_to_integer(hour_reg & 0x1f) % 12) + (BIT(hour_reg, 5) ? 12 : 0)
			: std::min(bcd_to_integer(hour_reg), 23);
	set_time(false, std::min(bcd_to_integer(m_reg[REGISTER_YEAR]), 99),
			std::clamp(bcd_to_integer(m_reg[REGISTER_MONTH]), 1, 12),
			std::clamp(bcd_to_integer(m_reg[REGISTER_DATE]), 1, 31),
			std::clamp<int>(m_reg[REGISTER_DAY], 1, 7), hour,
			std::min(bcd_to_integer(m_reg[REGISTER_MINUTES]), 59),
			std::min(bcd_to_integer(m_reg[REGISTER_SECONDS] & 0x7f), 59));

	if (first == REGISTER_SECONDS)
	{
		// Writing seconds restarts the divider at the end of the transfer.
		attotime const period = m_clock_timer->period();
		m_clock_timer->adjust(period, 0, period);
	}
}


//-------------------------------------------------
//  input_bit -
//-------------------------------------------------

void ds1302_device::input_bit()
{
	switch (m_state)
	{
	case STATE_COMMAND:
		m_cmd >>= 1;
		m_cmd |= (m_io << 7);
		m_bits++;

		LOG("Serial Input Bit: %u\n", m_io);

		if (m_bits == 8)
		{
			LOG("Command Received: %02x\n", m_cmd);

			m_bits = 0;
			m_addr = (m_cmd >> 1) & 0x1f;

			if (COMMAND_VALID)
			{
				if (COMMAND_BURST)
				{
					m_addr = 0;
				}

				if (COMMAND_READ)
				{
					load_shift_register();

					m_state = STATE_OUTPUT;
				}
				else
				{
					m_state = STATE_INPUT;
				}
			}
			else
			{
				m_state = STATE_COMPLETE;
			}
		}
		break;

	case STATE_INPUT:
		m_data >>= 1;
		m_data |= (m_io << 7);
		m_bits++;

		LOG("Serial Input Bit: %u\n", m_io);

		if (m_bits == 8)
		{
			LOG("Data Received: %02x\n", m_data);

			m_bits = 0;

			load_shift_register();

			if (COMMAND_BURST)
			{
				m_addr++;

				if (m_addr == BURST_END)
					m_state = STATE_COMPLETE;
			}
			else
			{
				m_state = STATE_COMPLETE;
			}
		}
		break;
	}
}


//-------------------------------------------------
//  output_bit -
//-------------------------------------------------

void ds1302_device::output_bit()
{
	if (m_state != STATE_OUTPUT) return;

	m_io = BIT(m_data, 0);
	m_data >>= 1;
	m_bits++;

	if (m_bits == 8)
	{
		m_bits = 0;

		// Further clocks repeat the single byte or the whole burst until CE falls.
		if (COMMAND_BURST && (++m_addr == BURST_END))
			m_addr = 0;
		load_shift_register();
	}

	LOG("Serial Output Bit: %u\n", m_io);
}


//-------------------------------------------------
//  sclk_w - serial clock write
//-------------------------------------------------

void ds1302_device::sclk_w(int state)
{
	//LOG("Serial CLK: %u\n", state);

	if (m_ce)
	{
		if (!m_clk && state) // rising edge
			input_bit();
		else if (m_clk && !state) // falling edge
			output_bit();
	}

	m_clk = state;
}


//-------------------------------------------------
//  io_w - I/O write
//-------------------------------------------------

void ds1302_device::io_w(int state)
{
	//LOG("Serial I/O: %u\n", state);

	m_io = state;
}


//-------------------------------------------------
//  io_r - I/O read
//-------------------------------------------------

int ds1302_device::io_r()
{
	return m_io;
}
