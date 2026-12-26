// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    TDK / Teridian 73K222AL V.22, V.21, Bell 212A, 103 single-chip modem

***************************************************************************/
#ifndef MAME_MACHINE_73K222AL_H
#define MAME_MACHINE_73K222AL_H

#pragma once

#include <complex>


class tdk73k222al_device : public device_t, public device_sound_interface
{
public:
	tdk73k222al_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	auto int_callback() { return m_int_cb.bind(); } // open drain, 0 = active
	auto rxd_callback() { return m_rxd_cb.bind(); }

	auto txclk_callback() { return m_txclk_cb.bind(); }
	auto rxclk_callback() { return m_rxclk_cb.bind(); }
	auto clk_callback() { return m_clk_cb.bind(); } // frequency

	// microprocessor interface
	uint8_t read(offs_t offset);
	void write(offs_t offset, uint8_t data);

	// serial command interface, the chip's ALE high and CS low
	void address_w(uint8_t data) { m_address = data; } // A0 to A2
	void rd_w(int state);
	void wr_w(int state);
	void data_w(int state) { m_data = state; }
	int data_r() { return BIT(m_shift, 0); } // valid while RD is low

	void reset_w(int state);
	void txd_w(int state);
	void exclk_w(int state);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	static constexpr uint32_t SYMBOL_SAMPLES = 32;                   // at 600 baud
	static constexpr uint32_t PULSE_SAMPLES = 6 * SYMBOL_SAMPLES;
	static constexpr uint32_t DELAY_SAMPLES = 672;                   // 35 ms, 40 ms from RXA to RXD with the filter
	static constexpr uint32_t BLOCK_SAMPLES = 160;                   // tone detectors, 8.3 ms

	enum : uint32_t
	{
		DETECT_CALL_PROGRESS,
		DETECT_ANSWER_TONE,
		DETECT_CARRIER,
		DETECT_COUNT
	};

	static constexpr uint32_t TX_BITS_LIMIT = 64;
	static constexpr uint32_t RX_BITS_LIMIT = 64;
	static constexpr uint32_t LOOP_LIMIT = 4096;

	struct out_bit
	{
		uint8_t data = 0;
		double samples = 0.0;
	};

	// a complex value that can be saved
	struct phasor
	{
		double re = 0.0;
		double im = 0.0;

		phasor &operator=(const std::complex<double> &value) { re = value.real(); im = value.imag(); return *this; }
		operator std::complex<double>() const { return std::complex<double>(re, im); }
	};

	template <typename T, uint32_t Limit>
	struct fifo
	{
		bool empty() const { return !count; }
		bool full() const { return count == Limit; }
		const T &front() const { return data[first]; }
		void clear() { first = count = 0; }
		void pop_front() { first = (first + 1) % Limit; count--; }
		void push_back(const T &value) { data[(first + count) % Limit] = value; count++; }

		T data[Limit]{};
		uint32_t first = 0;
		uint32_t count = 0;
	};

	bool powered() const;
	bool fsk() const;
	bool overspeed() const;
	bool analog_loopback() const;
	bool transmitting_data() const;
	bool transmit_high() const;
	bool receive_high() const;
	uint32_t bit_samples() const;
	uint32_t character_bits() const;
	uint32_t synchronous() const;
	bool remote_loopback() const;
	uint8_t detect_mask() const;

	void clear_registers();
	void update_streams();
	void update_detect();
	void update_int();
	void update_rxd();
	void update_rxclk();
	void update_clk();

	// transmitter
	void transmit(sound_stream &stream);
	void sample_txd();
	void queue_bit(int data);
	void txclk(int state);
	int transmit_bit();
	void transmit_symbol();

	// receiver
	void receive(sound_stream &stream);
	void receive_block();
	std::complex<double> receive_filter() const;
	void receive_dpsk(std::complex<double> value);
	void receive_bit(int data);
	void convert_bit(int data);
	void output_bit(int data, bool stop);
	void reset_receiver();

	TIMER_CALLBACK_MEMBER(tick);
	TIMER_CALLBACK_MEMBER(internal_txclk);
	template <uint32_t Detect> TIMER_CALLBACK_MEMBER(detected);

	devcb_write_line m_int_cb;
	devcb_write_line m_rxd_cb;
	devcb_write_line m_txclk_cb;
	devcb_write_line m_rxclk_cb;
	devcb_write32 m_clk_cb;

	sound_stream *m_tx_stream;
	sound_stream *m_rx_stream;
	emu_timer *m_tick_timer;
	emu_timer *m_txclk_timer;
	emu_timer *m_detect_timer[DETECT_COUNT];

	double m_pulse[PULSE_SAMPLES + 1];

	uint8_t m_cr0;
	uint8_t m_cr1;
	uint8_t m_tr;
	uint8_t m_dr;

	uint8_t m_target;
	bool m_int_pending;
	uint8_t m_int;
	uint8_t m_rxd;
	uint8_t m_txd;
	uint8_t m_reset;
	uint8_t m_exclk;
	uint8_t m_address;
	uint8_t m_shift;
	uint8_t m_rd;
	uint8_t m_wr;
	uint8_t m_data;
	uint8_t m_txclk;
	uint8_t m_rxclk;
	uint32_t m_clk;

	// transmitter
	double m_phase[2];
	double m_carrier_phase;
	phasor m_symbols[PULSE_SAMPLES / SYMBOL_SAMPLES + 1];
	uint32_t m_symbol_sample;
	uint32_t m_symbol_phase;
	uint32_t m_scrambler;
	uint32_t m_scrambler_ones;
	uint8_t m_pattern;
	fifo<uint8_t, TX_BITS_LIMIT> m_tx_bits;
	uint32_t m_tx_character;
	uint32_t m_tx_sample;       // in the character from TXD, 0 = between characters
	bool m_tx_break;
	uint32_t m_tx_kept;         // stop bits since one was deleted
	uint8_t m_tx_last;
	uint8_t m_tx_bit;
	fifo<double, LOOP_LIMIT> m_loop;

	// receiver
	phasor m_history[PULSE_SAMPLES + 1];
	uint32_t m_history_pos;
	double m_rx_phase;
	double m_energy[4];
	uint32_t m_energy_pos;
	bool m_carrier_level;
	int32_t m_strobe;
	double m_timing;
	phasor m_middle;
	phasor m_previous;
	uint32_t m_descrambler;
	uint32_t m_mark_count;
	uint32_t m_rx_count;        // bits of the character, 0 = between characters
	uint32_t m_rx_held;         // spaces after a character of only spaces
	bool m_rx_spaces;
	bool m_rx_break;
	fifo<out_bit, RX_BITS_LIMIT> m_rx_bits;
	double m_rx_samples;
	uint8_t m_rx_out;
	uint8_t m_rx_delay[DELAY_SAMPLES];
	uint32_t m_rx_delay_pos;
	double m_rx_half;
	uint8_t m_rx_clock;
	int32_t m_symbol_length;
	bool m_long_loop;
	uint8_t m_rx_data;

	double m_block[BLOCK_SAMPLES];
	uint32_t m_block_pos;
	double m_filter[2][2];
	double m_filter_energy;
	bool m_call_progress;
	bool m_answer_tone;
};

DECLARE_DEVICE_TYPE(TDK73K222AL, tdk73k222al_device)

#endif // MAME_MACHINE_73K222AL_H
