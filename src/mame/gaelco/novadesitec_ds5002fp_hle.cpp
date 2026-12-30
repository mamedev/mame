// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote
/***************************************************************************

    Nova Desitec DS5002FP simulation

    Only the Play 2000 DS5002FP is dumped. After reset its program sends a
    bitstream out of port 1, flags that it is ready and waits for the 68000
    to clear the flag. Then it polls a mailbox in the shared RAM: it saves
    and restores 4 KB of the 68000's RAM in its battery-backed SRAM and
    drives its serial port. The other games talk to their MCUs in the same
    way through other mailboxes.

    The program has a power-fail handler that sets 0x4006 and stops the
    MCU, but neither dump enables its interrupt (PCON is cleared and EPFW
    is never set), so it never runs.

    Offsets in the shared RAM (the MCU sees it at 0x8000):

    Play 2000 protocol (also chmppool and luckyclrs)
    0x4001       ping from the 68000, cleared by the MCU
    0x4006       set by the power-fail handler (disabled, see above)
    0x4008       save request (chmppool 0x400c, luckyclrs 0x400e)
    0x4009       load request (chmppool 0x400b, luckyclrs 0x400f)
    0x4020       serial command from the 68000:
                   1 = send 0x4021, 2 = receive into 0x4021,
                   5 = TH1 = 0x4021, 6 = mode = 0x4021
                 status from the MCU:
                   0 = done, 0x80 = receive timeout,
                   4 = line received at 0x4021 (ended by CR), 9 = ready
    0x4021-40ff  serial data

    srollnd
    0x4001       ping
    0x4004/4005  save/load 0x500 bytes (texts)
    0x4009/4010  save/load 0x300 bytes

    jungleani (words)
    0x400        0x4444 from the 68000 after reset, the MCU answers 0x1899
                 and puts its ID (0xc5) at 0x3ff
    0x402        command: 1 = check a play result (0x406 = 0 accepts it),
                 2 = save 0x000-0x3fe, 3 = load 0x000-0x3fe
    0x404        status: 2 when done, cleared by the 68000

    Before command 1 jungleani copies its game state to 0x1000, 0x2000,
    0x3000 and 0x4000 and reads it back from 0x3000 afterwards. The
    simulation accepts every result and leaves the state alone.

***************************************************************************/

#include "emu.h"
#include "novadesitec_ds5002fp_hle.h"

#include <utility>


DEFINE_DEVICE_TYPE(NOVADESITEC_PLAY2000_HLE, novadesitec_play2000_hle_device, "novadesitec_play2000_hle", "Nova Desitec Play 2000 DS5002FP (HLE)")
DEFINE_DEVICE_TYPE(NOVADESITEC_SROLLND_HLE, novadesitec_srollnd_hle_device, "novadesitec_srollnd_hle", "Nova Desitec Super Roller DS5002FP (HLE)")
DEFINE_DEVICE_TYPE(NOVADESITEC_JUNGLEANI_HLE, novadesitec_jungleani_hle_device, "novadesitec_jungleani_hle", "Nova Desitec Jungle's Animals DS5002FP (HLE)")


novadesitec_ds5002fp_hle_device_base::novadesitec_ds5002fp_hle_device_base(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, type, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_hostmem_config("hostmem", ENDIANNESS_BIG, 8, 16),
	m_nvram(*this, "sram")
{
}

void novadesitec_ds5002fp_hle_device_base::device_add_mconfig(machine_config &config)
{
	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_0);
}

void novadesitec_ds5002fp_hle_device_base::device_start()
{
	space(0).specific(m_hostmem);
	m_nvram->set_base(m_sram, SRAM_SIZE);

	m_tick_timer = timer_alloc(FUNC(novadesitec_ds5002fp_hle_device_base::tick), this);

	save_item(NAME(m_sram));
	save_item(NAME(m_running));
}

void novadesitec_ds5002fp_hle_device_base::device_reset()
{
	m_running = false;
	m_tick_timer->adjust(attotime::from_msec(500)); // shorter than the real bitstream, but after the 68000 has cleared the shared RAM
}

device_memory_interface::space_config_vector novadesitec_ds5002fp_hle_device_base::memory_space_config() const
{
	return space_config_vector{ std::make_pair(0, &m_hostmem_config) };
}

TIMER_CALLBACK_MEMBER(novadesitec_ds5002fp_hle_device_base::tick)
{
	if (m_running)
	{
		poll();
	}
	else
	{
		m_running = true;
		ready();
		m_tick_timer->adjust(attotime::from_usec(100), 0, attotime::from_usec(100));
	}
}

void novadesitec_ds5002fp_hle_device_base::ready()
{
}

u8 novadesitec_ds5002fp_hle_device_base::shared_r(offs_t offset)
{
	return m_hostmem.read_byte(SHARED_BASE + offset);
}

void novadesitec_ds5002fp_hle_device_base::shared_w(offs_t offset, u8 data)
{
	m_hostmem.write_byte(SHARED_BASE + offset, data);
}

u16 novadesitec_ds5002fp_hle_device_base::shared_word_r(offs_t offset)
{
	return m_hostmem.read_word(SHARED_BASE + offset);
}

void novadesitec_ds5002fp_hle_device_base::shared_word_w(offs_t offset, u16 data)
{
	m_hostmem.write_word(SHARED_BASE + offset, data);
}

void novadesitec_ds5002fp_hle_device_base::save_area(offs_t sram_offset, u32 length)
{
	for (offs_t i = 0; i < length; i++)
		m_sram[sram_offset + i] = shared_r(i);
}

void novadesitec_ds5002fp_hle_device_base::load_area(offs_t sram_offset, u32 length)
{
	for (offs_t i = 0; i < length; i++)
		shared_w(i, m_sram[sram_offset + i]);
}


novadesitec_play2000_hle_device::novadesitec_play2000_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	novadesitec_ds5002fp_hle_device_base(mconfig, NOVADESITEC_PLAY2000_HLE, tag, owner, clock),
	device_serial_interface(mconfig, *this),
	m_txd_cb(*this),
	m_save_request(0x4008),
	m_load_request(0x4009)
{
	rx_w(1);
}

void novadesitec_play2000_hle_device::device_start()
{
	novadesitec_ds5002fp_hle_device_base::device_start();

	m_rx_timer = timer_alloc(FUNC(novadesitec_play2000_hle_device::rx_timeout), this);

	m_rx_byte = 0;

	save_item(NAME(m_ready_pending));
	save_item(NAME(m_th1));
	save_item(NAME(m_serial_mode));
	save_item(NAME(m_tb8));
	save_item(NAME(m_tx_busy));
	save_item(NAME(m_rx_wait));
	save_item(NAME(m_rx_full));
	save_item(NAME(m_rx_byte));
	save_item(NAME(m_line_ptr));
}

void novadesitec_play2000_hle_device::device_reset()
{
	novadesitec_ds5002fp_hle_device_base::device_reset();

	m_ready_pending = false;
	m_th1 = 0xf4;
	m_serial_mode = 0;
	m_tb8 = false;
	m_tx_busy = false;
	m_rx_wait = false;
	m_rx_full = false;
	m_line_ptr = 0x21;
	serial_setup();

	m_rx_timer->adjust(attotime::never);
}

void novadesitec_play2000_hle_device::ready()
{
	shared_w(0x4020, 0x09);
	m_ready_pending = true;
}

void novadesitec_play2000_hle_device::poll()
{
	if (m_ready_pending)
	{
		if (shared_r(0x4020))
			return;
		m_ready_pending = false;
	}

	// the program waits for TI or RI inside these commands
	if (m_tx_busy)
		return;

	if (m_rx_wait)
	{
		if (m_rx_full)
		{
			m_rx_full = false;
			m_rx_wait = false;
			m_rx_timer->adjust(attotime::never);
			shared_w(0x4021, m_rx_byte);
			shared_w(0x4020, 0x00);
		}
		return;
	}

	if (shared_r(0x4001) == 1)
		shared_w(0x4001, 0x00);

	if (shared_r(m_save_request) == 1)
	{
		save_area(0, SRAM_SIZE);
		shared_w(m_save_request, 0x00);
	}

	if (shared_r(m_load_request) == 1)
	{
		load_area(0, SRAM_SIZE);
		shared_w(m_load_request, 0x00);
	}

	switch (shared_r(0x4020))
	{
	case 1:
		{
			u8 data = shared_r(0x4021);
			if (BIT(m_serial_mode, 2))
			{
				m_tb8 = BIT(data, 7);
				data &= 0x7f;
				serial_frame();
			}
			m_tx_busy = true;
			transmit_register_setup(data);
		}
		break;

	case 2:
		// RI is polled 255 times per loop (5 machine cycles each, 4 more per loop), 128 loops
		m_rx_wait = true;
		m_rx_timer->adjust(clocks_to_attotime(128 * (255 * 5 + 4) * 12));
		break;

	case 5:
		m_th1 = shared_r(0x4021);
		serial_setup();
		shared_w(0x4020, 0x00);
		break;

	case 6:
		// writes SCON, which clears RI and TB8
		m_serial_mode = shared_r(0x4021);
		m_tb8 = false;
		m_rx_full = false;
		serial_setup();
		shared_w(0x4020, 0x00);
		break;
	}

	if (m_rx_full)
	{
		m_rx_full = false;
		shared_w(0x4000 + m_line_ptr, m_rx_byte);
		if ((m_rx_byte & 0x7f) == 0x0d)
		{
			m_line_ptr = 0x21;
			shared_w(0x4020, 0x04);
		}
		else if (!++m_line_ptr)
		{
			m_line_ptr = 0x21;
		}
	}
}

TIMER_CALLBACK_MEMBER(novadesitec_play2000_hle_device::rx_timeout)
{
	m_rx_wait = false;
	shared_w(0x4020, 0x80);
}

void novadesitec_play2000_hle_device::serial_frame()
{
	// UART mode 1, or mode 3 with TB8 as the ninth bit
	parity_t const ninth = !BIT(m_serial_mode, 0) ? PARITY_NONE : m_tb8 ? PARITY_MARK : PARITY_SPACE;
	set_data_frame(1, 8, ninth, STOP_BITS_1);
}

void novadesitec_play2000_hle_device::serial_setup()
{
	serial_frame();
	set_rate(clock(), 384 * (256 - m_th1)); // timer 1 in mode 2, SMOD = 0
}

void novadesitec_play2000_hle_device::tra_callback()
{
	m_txd_cb(transmit_register_get_data_bit());
}

void novadesitec_play2000_hle_device::tra_complete()
{
	m_tx_busy = false;
	shared_w(0x4020, 0x00);
}

void novadesitec_play2000_hle_device::rcv_complete()
{
	receive_register_extract();

	// a byte received while RI is set is lost
	if (!m_rx_full)
	{
		m_rx_byte = get_received_char();
		m_rx_full = true;
	}
}


novadesitec_srollnd_hle_device::novadesitec_srollnd_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	novadesitec_ds5002fp_hle_device_base(mconfig, NOVADESITEC_SROLLND_HLE, tag, owner, clock)
{
}

void novadesitec_srollnd_hle_device::poll()
{
	if (shared_r(0x4001) == 1)
		shared_w(0x4001, 0x00);

	if (shared_r(0x4009) == 1)
	{
		save_area(0x000, 0x300);
		shared_w(0x4009, 0x00);
	}

	if (shared_r(0x4010) == 1)
	{
		load_area(0x000, 0x300);
		shared_w(0x4010, 0x00);
	}

	if (shared_r(0x4004) == 1)
	{
		save_area(0x300, 0x500);
		shared_w(0x4004, 0x00);
	}

	if (shared_r(0x4005) == 1)
	{
		load_area(0x300, 0x500);
		shared_w(0x4005, 0x00);
	}
}


novadesitec_jungleani_hle_device::novadesitec_jungleani_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	novadesitec_ds5002fp_hle_device_base(mconfig, NOVADESITEC_JUNGLEANI_HLE, tag, owner, clock)
{
}

void novadesitec_jungleani_hle_device::device_start()
{
	novadesitec_ds5002fp_hle_device_base::device_start();

	save_item(NAME(m_busy));
}

void novadesitec_jungleani_hle_device::device_reset()
{
	novadesitec_ds5002fp_hle_device_base::device_reset();

	m_busy = false;
}

void novadesitec_jungleani_hle_device::poll()
{
	if (shared_word_r(0x400) == 0x4444)
	{
		shared_w(0x3ff, 0xc5);
		shared_word_w(0x400, 0x1899);
	}

	// the 68000 clears the status before the command, so wait for the command to go too
	if (m_busy)
	{
		if (shared_word_r(0x402))
			return;
		m_busy = false;
	}

	u16 const command = shared_word_r(0x402);
	if (command && !shared_word_r(0x404))
	{
		switch (command)
		{
		case 1: shared_word_w(0x406, 0); break;
		case 2: save_area(0x000, 0x3ff); break;
		case 3: load_area(0x000, 0x3ff); break;
		}
		shared_word_w(0x404, 2);
		m_busy = true;
	}
}
