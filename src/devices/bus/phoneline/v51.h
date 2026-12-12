// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Telephone line on a V5.1 interface

***************************************************************************/
#ifndef MAME_BUS_PHONELINE_V51_H
#define MAME_BUS_PHONELINE_V51_H

#pragma once

#include "phoneline.h"

#include "imagedev/bitbngr.h"

#include <deque>
#include <vector>


class phoneline_v51_device : public device_t, public device_sound_interface, public device_phoneline_interface
{
public:
	phoneline_v51_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

	// device_phoneline_interface implementation
	virtual void line_loop(int state) override;

private:
	using octets = std::vector<uint8_t>;

	static constexpr unsigned SLOTS = 32;
	static constexpr unsigned BLOCK_FRAMES = 80; // 10 ms
	static constexpr unsigned MULTIFRAME = 16;

	// a timer of the protocol, checked every block
	class timeout
	{
	public:
		void start(const attotime &now, const attotime &length) { m_expiry = now + length; }
		void stop() { m_expiry = attotime::never; }
		bool running() const { return !m_expiry.is_never(); }
		bool expired(const attotime &now)
		{
			if (now < m_expiry)
				return false;
			stop();
			return true;
		}

	private:
		attotime m_expiry = attotime::never;
	};

	// LAPV5-DL
	enum class dl_state : uint8_t { AWAITING, ESTABLISHED, RECOVERY, RELEASED };

	struct datalink
	{
		uint16_t address;
		dl_state state;
		uint8_t vs, va, vr;
		unsigned retries;
		bool peer_busy, rejected, requested;
		std::deque<octets> queue;        // from V(A) on, those before V(S) are waiting for an acknowledge
		timeout t200, t203;
	};

	enum class pstn_state : uint8_t { OUT_OF_SERVICE, IDLE, INITIATED, ABORT, LINE_INFORMATION, ACTIVE, BLOCKED, DISCONNECT };
	enum class port_state : uint8_t { BLOCKED, LOCAL_UNBLOCK, REMOTE_UNBLOCK, OPERATIONAL };
	enum class system_state : uint8_t { STOPPED, STARTUP, WAIT_ID, ACTIVATE_PSTN, RESTART, IN_SERVICE };

	TIMER_CALLBACK_MEMBER(block);

	// layer 1
	void transmit();
	void receive();
	void receive_octet(uint8_t data);
	void receive_frame(const uint8_t *frame);
	void aligned(bool state);
	void layer1(bool up);

	// LAPV5-EF
	void send_frame(const octets &data);
	uint8_t next_signaling_octet();
	void signaling_octet(uint8_t data);
	void frame_received();

	// LAPV5-DL
	void dl_establish(datalink &link, bool requested);
	void dl_established(datalink &link);
	void dl_released(datalink &link);
	void dl_data(datalink &link, octets &&data);
	void dl_send(datalink &link);
	void dl_unnumbered(datalink &link, bool command, uint8_t control);
	void dl_supervisory(datalink &link, bool command, uint8_t control, bool pf);
	void dl_receive(const uint8_t *data, unsigned length);
	bool dl_acknowledge(datalink &link, uint8_t nr);
	void dl_retransmit(datalink &link, uint8_t nr);
	void dl_timers(datalink &link);

	// system management
	void startup();
	void system(system_state state);
	void start_restart();

	// control protocol
	void control_receive(const octets &data);
	void common_control(uint8_t id, octets &&elements = octets());
	void port_control(uint8_t element);
	void port_event(uint8_t element);
	void send_control();
	void unblock_port();

	// PSTN protocol
	void pstn_receive(const octets &data);
	void pstn_send(uint8_t type, octets &&elements = octets());
	void pstn_signal(octets &&elements);
	void pstn_status(uint8_t cause, uint8_t type);
	void pstn_null();
	void pstn_fail();
	void pstn_clear();
	void pstn_active();
	void pstn_establish();
	void pstn_restart();
	void pstn_restarted();
	bool pstn_elements(const octets &data, octets &signal, int &sequence);
	bool pstn_apply(const octets &signal);

	// the analogue port
	void reset_port();
	void set_ringing(bool state);
	void set_ring(int state);
	void set_polarity(int state);
	void set_charge(bool state);
	void pulse_step();
	void port_timers();
	bool bearer() const { return m_pstn == pstn_state::ACTIVE; }

	required_device<bitbanger_device> m_bitbanger;
	sound_stream *m_stream;
	emu_timer *m_block_timer;

	// layer 1
	uint8_t m_rx_octets[SLOTS];
	unsigned m_rx_count;
	bool m_rx_aligned;
	bool m_rx_odd;
	unsigned m_rx_search;
	std::deque<uint8_t> m_rx_history;
	unsigned m_rx_errors;
	bool m_rx_multiframe;
	unsigned m_rx_frame;
	uint8_t m_rx_si;
	uint8_t m_rx_crc[2];
	uint8_t m_rx_crc_received;
	bool m_rx_alarm;
	uint8_t m_tx_crc;
	uint8_t m_tx_crc_next;
	unsigned m_tx_frame;
	uint8_t m_tx_e;
	bool m_layer1;
	attotime m_last_input;
	timeout m_persistence;

	// LAPV5-EF
	std::deque<bool> m_tx_bits;
	unsigned m_rx_ones;
	unsigned m_rx_bits;
	uint8_t m_rx_shift;
	bool m_rx_in_frame;
	octets m_rx_data;

	datalink m_links[2];

	system_state m_system;
	timeout m_system_timer;
	timeout m_restart_timer;

	std::deque<octets> m_control_queue[2]; // port, common
	bool m_control_waiting[2];
	unsigned m_control_tries[2];
	timeout m_control_timer[2];
	port_state m_port;

	pstn_state m_pstn;
	uint8_t m_ss, m_sa, m_sr;
	unsigned m_t3_count;
	timeout m_t1, m_t3, m_tr, m_tt;

	bool m_loop;
	bool m_ringing;
	int m_ring;
	int m_polarity;
	bool m_charge;
	unsigned m_pulses_left;
	unsigned m_pulse_ack;
	unsigned m_dial_pulses;
	bool m_released;
	timeout m_ring_timer, m_pulse_timer, m_loop_timer;

	// audio
	std::deque<uint8_t> m_tx;
	std::deque<uint8_t> m_rx;
	bool m_started;
};

DECLARE_DEVICE_TYPE(PHONELINE_V51, phoneline_v51_device)

#endif // MAME_BUS_PHONELINE_V51_H
