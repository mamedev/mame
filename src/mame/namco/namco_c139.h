// license:BSD-3-Clause
// copyright-holders:John Bennett, Ariane Fugmann
/***************************************************************************

    Namco C139 - Serial I/F Controller
    (serial links between PCBs inside one machine)

***************************************************************************/
#ifndef MAME_NAMCO_C139_H
#define MAME_NAMCO_C139_H

#pragma once

#include <vector>


class namco_c139_device : public device_t
{
public:
	// Registers. See enums below for more info on bitfields
	enum
	{
		REG_STATUS = 0,    // Event and live status bits, any write acknowledges
		REG_MODE,          // Interrupt condition, see the MODE bits below; $F = idle
		REG_CONTROL,       // Where RAM bit 8 comes from on CPU writes
		REG_START,         // Hold transmission, set baud rate
		REG_RXSIZE,        // 8-bit down-counter, decremented per word received
		REG_TXSIZE,        // Words to send, written to start; reads 0 when the send has finished
		REG_RXOFFSET,      // RX write pointer, word address $1000-$1FFF (bit 12 always reads 1)
		REG_TXOFFSET       // TX read pointer, word address; counts within its half ($0FFF -> $0000)
	};

	/* REG_STATUS
	    bits 0-1: events (any write clears them),
	    bits 2-3: live updates
	    bits 4-7: unknown/unused
	*/
	enum : u16
	{
		STATUS_RESET = 0x0,
		STATUS_ACK = 0x0,

		STATUS_FRAME_ERROR = 0x01,  // Frame error
		STATUS_RX_DONE = 0x02,      // A word with bit 8 (end of message / sync) was received
		STATUS_TX_DONE = 0x04,      // TXSIZE is 0 (nothing being sent)
		STATUS_RX_FULL = 0x08       // RXSIZE is 0
	};

	/* REG_MODE
	    Interrupt control
	*/
	enum : u16
	{
		MODE_NOT_FRAME_ERROR = 0x01,    // When clear, interrupt on frame error (never raised here; Ridge Racer clears it and handles it)
		MODE_NOT_RXSYNC = 0x02,         // When clear, interrupt on bit 8 received (only if MODE_NOT_TXEMPTY is set)
		MODE_NOT_TXEMPTY = 0x04,        // When clear, interrupt on TXSIZE = 0
		MODE_NOT_RXEMPTY = 0x08,        // When clear, interrupt on RXSIZE = 0
		MODE_IDLE = 0x0f                // Reset value, and set by the chip when it raises an interrupt
	};


	/*
	    REG_CONTROL
	    Bit 8 (frame end-marker) settings
	*/
	enum : u16
	{
		CONTROL_BIT8_OVERRIDE = 0x01,    // When clear, CPU Data bus sets bit 8. When set, CONTROL_BIT8_VALUE sets bit 8
		CONTROL_BIT8_VALUE = 0x02,       // Value to set bit 8 to
	};

	/*
	    REG_START
	    Blocks transmissions
	    Also sets the bit rate (see the SCI loopback test in System 2 test mode)
	*/
	enum : u16
	{
		START_HOLD = 0x1, // Set, don't transmit
		START_BAUD = 0x2  // Clear = 1 Mbit/s, set = 2 Mbit/s
	};


	// SRAM: 8K 9-bit words, split into a 4K TX half ($0000-$0FFF)
	// and a 4K RX half ($1000-$1FFF)
	static constexpr u16 SRAM_BUFFER_SIZE = 0x1000;    // Size of one half
	static constexpr u16 BUFFER_MASK = 0x0fff;
	static constexpr u16 SRAM_MASK = 0x1fff;

	// Max frame size / RX FIFO size - arbitrary but unlikely to be the entire 4k buffer
	static constexpr unsigned RX_FIFO_SIZE = 0x400;


	/*
	    Each C139 has one transmitter and one receiver.
	    A transmitter may be connected to several receivers (e.g. 3-monitor driving games).
	    A receiver listens to only one transmitter.
	    The sender fills in the words and immediately prods every receiver, which then takes its own interim copy.
	    Each receiver then delivers the words (RAM, registers, IRQ) when the frame has finished arriving.

	    This interim stage schedules each delivery for the frame's arrival time, so every CPU is up to date before
	    the data appears. Response time is then deterministic, rather than depending on CPU timeslices or a polling rate.
	*/

	struct internal_link_t
	{
		u16 words[RX_FIFO_SIZE] = {};                  // 9-bit words: data in bits 0-7, end-of-message in bit 8
		u16 count = 0;                                 // No. words in this frame
		attotime duration;                             // Time from the start of sending until the last word has arrived
		std::vector<namco_c139_device *> receivers;    // Devices listening to this cable
	};

	namco_c139_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	auto irq_cb() { return m_irq_cb.bind(); }

	void data_map(address_map &map) ATTR_COLD;
	void regs_map(address_map &map) ATTR_COLD;

	u16 ram_r(offs_t offset);
	void ram_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u16 reg_r(offs_t offset);
	void reg_w(offs_t offset, u16 data, u16 mem_mask = ~0);

	// Connect this chip's RX input into another chip's TX output.
	// Call after the devices have started (e.g. in machine_start).
	void receive_from(namco_c139_device &sender);


protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(rx_timer_callback);
	TIMER_CALLBACK_MEMBER(tx_timer_callback);

	void check_irq();
	void set_irq(bool state);
	void try_transmit();
	void start_send();
	attotime word_time() const;

	// Called by the sending device from inside its send
	void frame_arrived(const internal_link_t &link);

	devcb_write_line m_irq_cb;

	internal_link_t m_tx_cable;                  // This chip's outgoing cable
	namco_c139_device *m_rx_source = nullptr;    // The chip whose cable feeds our RX input

	emu_timer *m_rx_timer = nullptr;
	emu_timer *m_tx_timer = nullptr;

	u16 m_ram[2 * SRAM_BUFFER_SIZE];    // 9-bit SRAM, 8K split in half: $0000-$0FFF = TX, $1000-$1FFF = RX
	u16 m_reg[0x10];

	// The wire: words sent to us but not yet delivered to RAM
	u16 m_rx_fifo[RX_FIFO_SIZE];
	u16 m_rx_head = 0;
	u16 m_rx_tail = 0;

	enum : u8 { TX_IDLE, TX_STARTING, TX_SENDING };
	u8 m_tx_state = TX_IDLE;    // TX_STARTING: the one-word start delay; TX_SENDING: words on the wire
	bool m_irq_line = false;    // Interrupt output, asserted until a STATUS write

	static constexpr u16 REG_MASK[8] = { 0x000f, 0x000f, 0x0003, 0x0003, 0x00ff, 0x00ff, 0x1fff, 0x1fff };    // Register write masks
};


DECLARE_DEVICE_TYPE(NAMCO_C139, namco_c139_device)

#endif // MAME_NAMCO_C139_H
