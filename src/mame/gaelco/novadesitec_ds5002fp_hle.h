// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote
#ifndef MAME_GAELCO_NOVADESITEC_DS5002FP_HLE_H
#define MAME_GAELCO_NOVADESITEC_DS5002FP_HLE_H

#pragma once

#include "machine/nvram.h"

#include "diserial.h"


class novadesitec_ds5002fp_hle_device_base : public device_t, public device_memory_interface
{
protected:
	static constexpr u32 SRAM_SIZE = 0x1000;

	novadesitec_ds5002fp_hle_device_base(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override ATTR_COLD;

	virtual void ready();
	virtual void poll() = 0;

	u8 shared_r(offs_t offset);
	void shared_w(offs_t offset, u8 data);
	u16 shared_word_r(offs_t offset);
	void shared_word_w(offs_t offset, u16 data);
	void save_area(offs_t sram_offset, u32 length);
	void load_area(offs_t sram_offset, u32 length);

private:
	static constexpr offs_t SHARED_BASE = 0x8000;

	TIMER_CALLBACK_MEMBER(tick);

	address_space_config const m_hostmem_config;
	required_device<nvram_device> m_nvram;
	memory_access<16, 0, 0, ENDIANNESS_BIG>::specific m_hostmem;
	emu_timer *m_tick_timer;
	u8 m_sram[SRAM_SIZE];
	bool m_running; // the program has finished its start-up
};

// the protocol of the dumped Play 2000 program, also used by luckyclrs and chmppool
class novadesitec_play2000_hle_device : public novadesitec_ds5002fp_hle_device_base, public device_serial_interface
{
public:
	novadesitec_play2000_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void set_request_offsets(offs_t save, offs_t load) { m_save_request = save; m_load_request = load; }

	auto txd_handler() { return m_txd_cb.bind(); }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_serial_interface implementation
	virtual void tra_callback() override;
	virtual void tra_complete() override;
	virtual void rcv_complete() override;

	// novadesitec_ds5002fp_hle_device_base implementation
	virtual void ready() override;
	virtual void poll() override;

private:
	TIMER_CALLBACK_MEMBER(rx_timeout);

	void serial_frame();
	void serial_setup();

	devcb_write_line m_txd_cb;
	emu_timer *m_rx_timer;
	offs_t m_save_request;
	offs_t m_load_request;
	bool m_ready_pending; // waiting for the 68000 to clear the ready flag
	u8 m_th1; // timer 1 reload value, sets the baud rate
	u8 m_serial_mode; // bit 0: 9-bit frames, bit 2: data bit 7 goes to the ninth bit
	bool m_tb8;
	bool m_tx_busy;
	bool m_rx_wait; // command 2 is waiting for a byte
	bool m_rx_full; // RI
	u8 m_rx_byte; // SBUF
	u8 m_line_ptr; // offset of the next received byte of a line
};

class novadesitec_srollnd_hle_device : public novadesitec_ds5002fp_hle_device_base
{
public:
	novadesitec_srollnd_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

protected:
	// novadesitec_ds5002fp_hle_device_base implementation
	virtual void poll() override;
};

class novadesitec_jungleani_hle_device : public novadesitec_ds5002fp_hle_device_base
{
public:
	novadesitec_jungleani_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// novadesitec_ds5002fp_hle_device_base implementation
	virtual void poll() override;

private:
	bool m_busy; // waiting for the 68000 to clear the command
};

DECLARE_DEVICE_TYPE(NOVADESITEC_PLAY2000_HLE, novadesitec_play2000_hle_device)
DECLARE_DEVICE_TYPE(NOVADESITEC_SROLLND_HLE, novadesitec_srollnd_hle_device)
DECLARE_DEVICE_TYPE(NOVADESITEC_JUNGLEANI_HLE, novadesitec_jungleani_hle_device)

#endif // MAME_GAELCO_NOVADESITEC_DS5002FP_HLE_H
