// license:BSD-3-Clause
// copyright-holders:AJR, vdmkenny
/****************************************************************************

    AMD Am79C30A Digital Subscriber Controller (DSC)

*****************************************************************************

                                    LS2
              EAR1  --------------+  |  +--------------  LS1
              EAR2  -----------+  |  |  |  +-----------  AREF
              AINA  --------+  |  |  |  |  |  +--------  LIN1
              AINB  -----+  |  |  |  |  |  |  |  +-----  LIN2
              AVss  --+  |  |  |  |  |  |  |  |  |  +--  HSW
                     _|__|__|__|__|__|__|__|__|__|__|_
                    / 6  5  4  3  2  1 44 43 42 41 40 \
                   /----------------------------------|
            CAP1 --|  7              *             39 |-- LOUT1
            CAP2 --|  8                            38 |-- LOUT2
            AVcc --|  9                            37 |-- AVss
            DVcc --| 10                            36 |-- DVss
           RESET --| 11                            35 |-- _INT
             _CS --| 12          Am79C30A          34 |-- XTAL1
             _RD --| 13       (not to scale)       33 |-- XTAL2
             _WR --| 14                            32 |-- MCLK
            DVss --| 15                            31 |-- SFS
              A2 --| 16                            30 |-- SCLK
              A1 --| 17                            29 |-- SBOUT
                   |----------------------------------|
                   \ 18 19 20 21 22 23 24 25 26 27 28 /
                    --|--|--|--|--|--|--|--|--|--|--|-
                 A0 --+  |  |  |  |  |  |  |  |  |  +--  SBIN
                 D7 -----+  |  |  |  |  |  |  |  +-----  D0
                 D6 --------+  |  |  |  |  |  +--------  D1
                 D5 -----------+  |  |  |  +-----------  D2
                 D4 --------------+  |  +--------------  D3
                                BCL/CH2STRB

        Pins 2–8 are reserved (not to be connected) on the Am79C32A.

****************************************************************************/

#ifndef MAME_MACHINE_AM79C30_H
#define MAME_MACHINE_AM79C30_H

#pragma once

#include "machine/sdlc.h"

//**************************************************************************
//  TYPE DEFINITIONS
//**************************************************************************

// ======================> am79c30a_device

class am79c30a_device : public device_t, public device_sdlc_consumer_interface, public device_sound_interface
{
public:
	// signals on the S interface (I.430 table 4), as given to info_w and info_callback
	enum : u8
	{
		INFO_0 = 0,         // no signal
		INFO_1 = 1,         // TE to NT: request for activation
		INFO_2 = 2,         // NT to TE: frames with B, D, E and A bits set to 0
		INFO_3 = 3,         // TE to NT: synchronized frames
		INFO_4 = 4,         // NT to TE: frames with A bit set to 1
		INFO_UNFRAMED = 5   // a signal without valid framing
	};

	// sound inputs (full scale is 1.25 V peak) and outputs (full scale is 2.5 V peak)
	enum : int
	{
		INPUT_AINA = 0,
		INPUT_AINB = 1,

		OUTPUT_EAR = 0,
		OUTPUT_LS = 1,
		OUTPUT_LS_RINGER = 2    // secondary tone ringer, when it drives the LS pins
	};

	// device type constructor
	am79c30a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// callback configuration
	auto int_callback() { return m_int_callback.bind(); }
	auto mclk_callback() { return m_mclk_callback.bind(); } // MCLK frequency in Hz (0 if stopped)
	auto info_callback() { return m_info_callback.bind(); } // signal sent to the S interface
	auto dch_in_callback() { return m_dch_in_callback.bind(); } // D-channel bit in bit 0, E-channel bit in bit 1
	auto dch_out_callback() { return m_dch_out_callback.bind(); } // D-channel bit
	auto mf_in_callback() { return m_mf_in_callback.bind(); } // FA bit in bit 0, M bit in bit 1, S bit in bit 2
	auto fa_out_callback() { return m_fa_out_callback.bind(); } // FA bit
	auto bch_in_callback() { return m_bch_in_callback.bind(); } // B-channel byte (offset 0 = B1, 1 = B2)
	auto bch_out_callback() { return m_bch_out_callback.bind(); } // B-channel byte (offset 0 = B1, 1 = B2)
	auto sbin_in_callback() { return m_sbin_in_callback.bind(); } // octet driven onto SBIN by other devices (offset = place in frame)
	auto sbin_out_callback() { return m_sbin_out_callback.bind(); } // octet driven onto SBIN (IOM-2 slave mode)
	auto sbout_in_callback() { return m_sbout_in_callback.bind(); } // octet driven onto SBOUT by other devices (IOM-2 slave mode)
	auto sbout_out_callback() { return m_sbout_out_callback.bind(); } // octet driven onto SBOUT
	auto sclk_callback() { return m_sclk_callback.bind(); } // whether the clocks run (SBP and IOM-2 master modes)
	auto sbin_low_callback() { return m_sbin_low_callback.bind(); } // whether SBIN is held low (IOM-2 slave mode)

	// external signals
	void hsw_w(int state);
	void info_w(u8 info);
	void sbin_w(int state); // level of SBIN while the IOM-2 clocks are stopped (master mode)
	void sclk_w(int state); // whether the clocks run (IOM-2 slave mode)

	// microprocessor interface
	u8 read(offs_t offset);
	void write(offs_t offset, u8 data);
	u8 ir_r();
	void dctb_w(u8 data);
	u8 dcrb_r();
	u8 dsr1_r();
	u8 dsr2_r();
	u8 der_r();
	void cr_w(u8 data);
	u8 dr_r();
	void dr_w(u8 data);
	u8 bbrb_r();
	void bbtb_w(u8 data);
	u8 bcrb_r();
	void bctb_w(u8 data);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_clock_changed() override;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	// INIT operating modes
	enum : u8
	{
		MODE_IDLE = 0,
		MODE_ACTIVE_VOICE_DATA = 1,
		MODE_ACTIVE_DATA = 2,
		MODE_POWER_DOWN = 3
	};

	// LIU states, as encoded in LSR
	enum : u8
	{
		STATE_F2 = 0,   // sensing
		STATE_F3,       // deactivated
		STATE_F4,       // awaiting signal
		STATE_F5,       // identifying input
		STATE_F6,       // synchronized
		STATE_F7,       // activated
		STATE_F8        // lost framing
	};

	// MUX channels
	enum : u8
	{
		CHANNEL_NONE = 0,
		CHANNEL_B1,
		CHANNEL_B2,
		CHANNEL_BA,
		CHANNEL_BB,
		CHANNEL_BC,
		CHANNEL_BD,
		CHANNEL_BE,
		CHANNEL_BF
	};

	// frame rate of the B channels and of the MAP, and clock of the secondary tone ringer
	static constexpr u32 FRAME_DIVIDER = 1536;
	static constexpr u32 STR_DIVIDER = 64;

	// D-channel transmitter states
	enum : u8
	{
		TX_IDLE = 0,
		TX_OPENING_FLAG,
		TX_DATA,
		TX_FCS,
		TX_CLOSING_FLAG,
		TX_ABORT,
		TX_IDLE_FLAG
	};

	// peripheral port modes
	enum : u8
	{
		PORT_DISABLED = 0,
		PORT_SBP,
		PORT_IOM_SLAVE,
		PORT_IOM_MASTER
	};

	// monitor channel transmitter states
	enum : u8
	{
		MON_TX_IDLE = 0,
		MON_TX_FIRST,   // waiting for the first byte to be acknowledged
		MON_TX_NEW,     // MX is inactive for one frame
		MON_TX_BYTE,    // waiting for the byte to be acknowledged
		MON_TX_READY,   // acknowledged, waiting for the next byte
		MON_TX_END      // MX is inactive
	};

	// monitor channel receiver states
	enum : u8
	{
		MON_RX_IDLE = 0,
		MON_RX_BYTE,
		MON_RX_GAP,     // MX is inactive
		MON_RX_ABORT    // until the end of the message
	};

	// TIC bus states
	enum : u8
	{
		TIC_IDLE = 0,
		TIC_CLAIM,      // address matched once
		TIC_OWNER
	};

	// octets of an IOM-2 frame, and bits of the last one
	static constexpr unsigned IOM_OCTETS = 12;
	static constexpr unsigned IOM_MON0 = 2;
	static constexpr unsigned IOM_DCI0 = 3;
	static constexpr unsigned IOM_IC1 = 4;
	static constexpr unsigned IOM_MON1 = 6;
	static constexpr unsigned IOM_CI1 = 7;
	static constexpr unsigned IOM_TIC = 11;
	static constexpr u8 TIC_BAC = 0x20;
	static constexpr u8 TIC_STOP = 0x20;

	// D-channel receive FIFO entries: data in bits 0 to 7, error bits in bits 9 to 15
	static constexpr u16 RX_LAST = 0x0100;

	// band limits of the codec: high-pass sections (the first one is of first order) and low-pass section
	struct filter_section
	{
		double b0, b1, b2, a1, a2;
	};
	static const filter_section s_high_pass[2];
	static const filter_section s_low_pass;

	// lookup tables
	static const char *const s_mcr_channels[16];
	static const u8 s_dch_slot[4];
	static const u8 s_rx_threshold[2][4];
	static const u8 s_tx_threshold[2][4];

	// device_sdlc_consumer_interface implementation
	virtual void frame_start() override;
	virtual void frame_end() override;
	virtual void frame_abort() override;
	virtual void data_bit(bool value) override;

	// timer callbacks
	TIMER_CALLBACK_MEMBER(int_update);
	TIMER_CALLBACK_MEMBER(power_down);
	TIMER_CALLBACK_MEMBER(hsw_debounce);
	TIMER_CALLBACK_MEMBER(dch_tick);
	TIMER_CALLBACK_MEMBER(frame_tick);

	// internal helpers
	bool dlc_active() const { return (m_init & 0x03) == MODE_ACTIVE_VOICE_DATA || (m_init & 0x03) == MODE_ACTIVE_DATA; }
	bool map_active() const { return (m_init & 0x03) == MODE_ACTIVE_VOICE_DATA; }
	bool str_active() const { return dlc_active() && BIT(m_mmr3, 0); }
	void update_mclk();
	void clock_speedup();
	void wake_up();
	void raise_ir(u8 mask);
	void update_int();
	void raise_lsr(u8 bits);
	void raise_dsr1(u8 bits);
	void raise_dsr2(u8 bits);
	void raise_der(u8 bits);
	void update_dch_timer();
	void liu_tick();
	void mf_tick();
	void raise_mfsb(u8 bits);
	void set_liu_state(u8 state);
	void update_info();
	void dlc_reset();
	unsigned rx_fifo_size() const { return BIT(m_efcr, 0) ? 32 : 8; }
	unsigned tx_fifo_size() const { return BIT(m_efcr, 0) ? 16 : 8; }
	unsigned rx_packets() const;
	void rx_idle_detect(bool bit);
	void rx_address();
	bool rx_push(u8 data);
	void rx_finish(u8 errors);
	void rx_report(unsigned n);
	void drcr_next();
	void tx_flush();
	void tx_abort();
	bool tx_clear() const;
	bool tx_busy() const { return m_tx_start || (m_tx_state != TX_IDLE && m_tx_state != TX_IDLE_FLAG); }
	bool tx_bit();
	bool tx_next_byte(u8 &data);
	attotime next_frame() const;
	void update_frame_timer();
	bool dlc_on_iom() const { return m_pp_enabled && (m_ppcr1 & 0x03) == PORT_IOM_SLAVE; }
	static double alaw_decode(u8 data);
	static u8 alaw_encode(double sample);
	static double ulaw_decode(u8 data);
	static u8 ulaw_encode(double sample);
	static double coefficient(unsigned nibble);
	static double fir_coefficient(u16 data);
	static double ger_gain(u16 data);
	static double tone_gain(u8 data);
	static double next_tone(double &phase, double frequency);
	double tone_frequency() const;
	double dtmf_frequency(unsigned n) const;
	unsigned str_half_period() const;
	static double filter(double (&state)[2], const filter_section &section, double sample);
	void map_update(sound_stream &stream);
	void str_update(sound_stream &stream);

	u8 port_mode() const { return m_pp_enabled ? (m_ppcr1 & 0x03) : PORT_DISABLED; }
	bool iom_running() const;
	bool tic_master() const { return port_mode() == PORT_IOM_MASTER && BIT(m_ppcr3, 3) && iom_running(); }
	void update_port();
	void port_reset();
	void raise_ppsr(u8 bits);
	u8 port_read(unsigned octet, bool sbin);
	void port_write(unsigned octet, u8 data, bool sbin);
	void iom_receive(u8 (&from)[CHANNEL_BF + 1]);
	void iom_transmit(const u8 (&to)[CHANNEL_BF + 1]);
	bool iom_up(unsigned octet) const;
	void ci_receive(unsigned n, u8 data);
	void mon_receive(u8 data, bool mx, bool mr);
	void mon_load(u8 data);
	void mon_transmit();
	bool mon_next();
	void mon_reset();
	void tic_tick();

	// indirect read/write helpers
	void set_init(u8 data);
	void set_init2(u8 data);
	u8 get_lsr();
	u8 get_mfsb();
	void set_lpr(u8 data);
	void set_lmr1(u8 data);
	void set_lmr2(u8 data);
	void set_mf(u8 data);
	void set_mfqb(u8 data);
	void set_mcr(unsigned n, u8 data);
	void set_mcr4(u8 data);
	void set_x_coeff(unsigned n, u8 data, bool msb);
	void set_r_coeff(unsigned n, u8 data, bool msb);
	void set_gx_coeff(u8 data, bool msb);
	void set_gr_coeff(u8 data, bool msb);
	void set_ger_coeff(u8 data, bool msb);
	void set_stgr(u8 data, bool msb);
	void set_ftgr(unsigned n, u8 data);
	void set_atgr(unsigned n, u8 data);
	void set_mmr1(u8 data);
	void set_mmr2(u8 data);
	void set_mmr3(u8 data);
	void set_stra(u8 data);
	void set_strf(u8 data);
	void set_tar(u8 data, bool msb);
	void set_frar(unsigned n, u8 data);
	void set_srar(unsigned n, u8 data);
	void set_drlr(u8 data, bool msb);
	void set_dtcr(u8 data, bool msb);
	void set_rngr(u8 data, bool msb);
	void set_dmr1(u8 data);
	void set_dmr2(u8 data);
	void set_dmr3(u8 data);
	void set_dmr4(u8 data);
	void set_efcr(u8 data);
	void set_ppcr1(u8 data);
	u8 get_ppsr();
	void set_ppier(u8 data);
	void set_mtdr(u8 data);
	u8 get_mrdr();
	u8 get_cirdr(unsigned n);
	void set_citdr0(u8 data);
	void set_citdr1(u8 data);
	void set_ppcr2(u8 data);
	void set_ppcr3(u8 data);

	// callback objects
	devcb_write_line m_int_callback;
	devcb_write32 m_mclk_callback;
	devcb_write8 m_info_callback;
	devcb_read8 m_dch_in_callback;
	devcb_write_line m_dch_out_callback;
	devcb_read8 m_mf_in_callback;
	devcb_write_line m_fa_out_callback;
	devcb_read8 m_bch_in_callback;
	devcb_write8 m_bch_out_callback;
	devcb_read8 m_sbin_in_callback;
	devcb_write8 m_sbin_out_callback;
	devcb_read8 m_sbout_in_callback;
	devcb_write8 m_sbout_out_callback;
	devcb_write_line m_sclk_callback;
	devcb_write_line m_sbin_low_callback;

	// sound streams
	sound_stream *m_map_stream;
	sound_stream *m_str_stream;

	// timers
	emu_timer *m_int_timer;
	emu_timer *m_power_down_timer;
	emu_timer *m_hsw_timer;
	emu_timer *m_dch_timer;
	emu_timer *m_frame_timer;

	// init registers
	u8 m_init;
	u8 m_init2;
	u8 m_init2_seq;
	bool m_powered_down;
	u32 m_mclk;

	// interrupt register
	u8 m_ir;
	bool m_int;

	// LIU registers
	u8 m_lsr;
	u8 m_lpr;
	u8 m_lmr1;
	u8 m_lmr2;
	u8 m_mf;
	u8 m_mfsb;
	u8 m_mfqb;

	// LIU state
	u8 m_hsw;
	bool m_hsw_report;
	u8 m_info_in;
	u8 m_info_frames;
	bool m_synced;
	u8 m_info_out;
	u8 m_slot;
	u8 m_e_ones;
	bool m_low_priority;

	// multiframing state
	u8 m_mf_frame;
	u8 m_mf_count;
	bool m_mf_bad;
	u8 m_mf_s;
	u8 m_mf_q;
	bool m_mfqb_full;

	// MUX registers
	u8 m_mcr[3];
	u8 m_mcr4;

	// B-channel buffers
	u8 m_mpi_rx[2];
	u8 m_mpi_tx[2];
	u8 m_ba_rx;
	u8 m_ba_tx;
	bool m_ba_connected;

	// MAP state
	double m_x_delay[8];
	double m_r_delay[8];
	double m_hp_state[2][2];
	double m_lp_state[2][2];
	double m_map_out;
	double m_tone_phase[2];
	u32 m_str_count;
	bool m_str_out;

	// MAP registers
	u16 m_x_coeff[8];
	u16 m_r_coeff[8];
	u16 m_gx_coeff;
	u16 m_gr_coeff;
	u16 m_ger_coeff;
	u16 m_stgr;
	u8 m_ftgr[2];
	u8 m_atgr[2];
	u8 m_mmr1;
	u8 m_mmr2;
	u8 m_mmr3;
	u8 m_stra;
	u8 m_strf;
	u8 m_peakx;
	u8 m_peakr;

	// DLC registers
	u16 m_tar;
	u8 m_frar[4];
	u8 m_srar[4];
	u16 m_drlr;
	u16 m_dtcr;
	u16 m_rngr;
	bool m_rng_running;
	u8 m_dmr1;
	u8 m_dmr2;
	u8 m_dmr3;
	u8 m_dmr4;
	u8 m_dsr1;
	u8 m_dsr2;
	u8 m_der;
	u8 m_efcr;

	// DLC receiver
	u16 m_rx_fifo[32];
	u8 m_rx_count;
	u8 m_rx_hold[3];
	u8 m_rx_held;
	u8 m_rx_shift;
	u32 m_rx_bits;
	u16 m_rx_stored;
	bool m_rx_in_packet;
	u8 m_rx_queued;
	u16 m_rx_drcr[2];
	u8 m_rx_asr[2];
	u8 m_rx_status[2];
	u8 m_rx_ones;
	u8 m_rx_flags;
	u8 m_rx_flag_shift;
	u8 m_rx_flag_bits;

	// DLC transmitter
	u8 m_tx_fifo[16];
	u8 m_tx_count;
	u8 m_tx_state;
	bool m_tx_start;
	u16 m_tx_shift;
	u8 m_tx_left;
	u8 m_tx_ones;
	u8 m_tx_address;
	bool m_tx_end;
	u16 m_tx_fcs;
	u8 m_tx_last;
	bool m_tx_check;

	// PP registers
	u8 m_ppcr1;
	u8 m_ppsr;
	u8 m_ppier;
	u8 m_mtdr;
	u8 m_mrdr;
	u8 m_citdr0;
	u8 m_citdr1;
	u8 m_cirdr[2];
	u8 m_ppcr2;
	u8 m_ppcr3;

	// PP state
	bool m_pp_enabled;
	bool m_sclk_in;
	bool m_sclk_out;
	bool m_sbin_in;
	bool m_sbin_low;
	u8 m_iom_in[IOM_OCTETS];
	u8 m_ci_last[2];
	bool m_mtdr_full;
	u8 m_mon_tx_state;
	u8 m_mon_tx_data;
	u8 m_mon_tx_frames;
	u8 m_mon_mr_off;
	u8 m_mon_rx_state;
	u8 m_mon_rx_next;
	bool m_mon_rx_first;
	bool m_mon_rx_full;
	bool m_mon_rx_acknowledge;
	u8 m_mon_rx_frames;
	u8 m_mon_rx_gap;
	u8 m_tic_state;
	u8 m_tic_free;
	bool m_tic_again;
	bool m_stop;
	u8 m_iom_d_down;
	u8 m_iom_d_up;

	// MPI registers
	u8 m_cr;
	u8 m_byte_seq;
};

// device type declarations
DECLARE_DEVICE_TYPE(AM79C30A, am79c30a_device)

#endif // MAME_MACHINE_AM79C30_H
