// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    ISDN network termination (NT1)

***************************************************************************/

#ifndef MAME_MACHINE_ISDN_NT1_H
#define MAME_MACHINE_ISDN_NT1_H

#pragma once

#include "imagedev/bitbngr.h"

#include <deque>


class isdn_nt1_device : public device_t
{
public:
	// signals on the S interface (I.430 table 4)
	enum : u8
	{
		INFO_0 = 0,     // no signal
		INFO_1 = 1,     // TE to NT: request for activation
		INFO_2 = 2,     // NT to TE: frames with B, D, E and A bits set to 0
		INFO_3 = 3,     // TE to NT: synchronized frames
		INFO_4 = 4,     // NT to TE: frames with A bit set to 1
		INFO_UNFRAMED = 5 // a signal without valid framing
	};

	isdn_nt1_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto info_callback() { return m_info_callback.bind(); } // signal sent to the S interface

	void info_w(u8 info);
	u8 dch_r(); // D-channel bit in bit 0, E-channel bit in bit 1
	void dch_w(u8 data); // D-channel bit
	u8 bch_r(offs_t offset); // B-channel byte (offset 0 = B1, 1 = B2)
	void bch_w(offs_t offset, u8 data);
	u8 mf_r(); // FA bit in bit 0, M bit in bit 1, S bit in bit 2 of the next frame
	void fa_w(int state); // FA bit

protected:
	// device_t implementation
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override;

private:
	static constexpr unsigned FRAME_OCTETS = 4;
	static constexpr unsigned BLOCK_FRAMES = 80;

	// activation states of the PEB 2081 in NT mode
	enum : u8
	{
		STATE_RESET = 0,
		STATE_TEST,         // sending a test signal
		STATE_G1,           // deactivated
		STATE_G1_REQUEST,   // deactivated, signal from the TE
		STATE_G2,           // pending activation
		STATE_G2_WAIT,      // pending activation, INFO 3 received
		STATE_G3,           // activated
		STATE_G2_LOST,      // INFO 3 lost
		STATE_G3_LOST,      // synchronization to the network lost
		STATE_G4,           // pending deactivation, waiting for INFO 0
		STATE_G4_WAIT       // pending deactivation, waiting for the network
	};

	// monitor channel registers
	enum : u8
	{
		REG_ID = 0,
		REG_CONFIG,
		REG_LOOP,
		REG_CHANNEL,
		REG_SM_CI,
		REG_MAI,
		REG_COUNT
	};

	// states of the monitor channel receiver and transmitter
	enum : u8
	{
		MON_IDLE = 0,
		MON_BYTE,
		MON_GAP,
		MON_END
	};

	TIMER_CALLBACK_MEMBER(frame);

	void set_state(u8 state);
	void update_state();
	void receive();
	void transmit();
	void reset_registers();
	bool ard() const;
	bool aid() const;
	bool loop2() const;
	void d_to_network(u8 bit);
	void mon_receive(u8 data, bool mx);
	void mon_command(u8 data);
	u8 mon_register(u8 reg) const;
	u8 mon_transmit(bool mr, u8 &data);

	required_device<bitbanger_device> m_bitbanger;

	devcb_write8 m_info_callback;

	emu_timer *m_frame_timer;

	u8 m_state;
	u8 m_info_in;
	u8 m_info_out;
	u16 m_g4_frames;        // time in state G4
	bool m_arl;             // loop 2 closed by AR with loop
	u8 m_ci_in;             // indication from the network
	u8 m_ci_last;           // indication in the last frame
	u8 m_ci_out;            // command to the network
	u8 m_b_in[2];
	u8 m_b_out[2];
	u8 m_b_loop[2];         // looped back to the TE
	u8 m_d_in;              // D-channel bits from the network not sent yet
	u8 m_d_in_count;
	u8 m_d_out;             // D-channel bits from the TE not sent yet
	u8 m_d_out_count;
	u8 m_e;                 // last D-channel bit from the TE
	u8 m_regs[REG_COUNT];
	u8 m_mf_frame;
	u8 m_s1, m_s2;
	u8 m_s1_next, m_s2_next;
	u8 m_q_shift;
	u8 m_q;                 // last Q bits
	u8 m_mon_last;          // last octet of the monitor channel
	u8 m_mon_rx_state;
	u8 m_mon_rx_count;
	u8 m_mon_rx_data;
	u8 m_mon_rx_gap;
	bool m_mon_tx_acknowledge;
	bool m_mr_in;
	u8 m_mon_tx_state;
	u8 m_mon_tx_data[2];
	u8 m_mon_tx_count;
	u8 m_mon_tx_index;
	u8 m_mon_tx_frames;
	u8 m_mon_mr_off;
	bool m_q_pending;
	bool m_response_pending;
	u8 m_response;
	u16 m_silence;          // frames since the last one from the network

	std::deque<u32> m_rx;
	bool m_started;
	u32 m_rx_shift;
	u8 m_rx_count;
	u8 m_tx[BLOCK_FRAMES * FRAME_OCTETS];
	u8 m_tx_frame;
};


DECLARE_DEVICE_TYPE(ISDN_NT1, isdn_nt1_device)

#endif // MAME_MACHINE_ISDN_NT1_H
