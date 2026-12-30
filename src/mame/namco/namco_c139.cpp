// license:BSD-3-Clause
// copyright-holders: John Bennett, Ariane Fugmann
/***************************************************************************

    Namco C139 - Serial I/F Controller

    (from assault schematics, page 5-18 and 5-19)
    Connected to M5M5179P RAM with a 13-bit address bus, and 9 bit data bus
    Connected to host cpu with a 14-bit address bus, and 13 bit data bus
    2 clock inputs - 16M and 12M
    uses 9-N-1 encoding, with 1 or 2 mbits

    RAM:$0000-$0FFF transmit,
        $1000-$1FFF receive.
        Bit 8 marks the last word of a message ("sync bit").

    Eight registers. See header file for bitfield descriptions.

    Registers ( determined from test rig and code analysis)
    *********************************************************

    reg 0 STATUS   (reset $0,       Reads $C): status flags (frame error, end of frame, TX empty, RX empty)
    reg 1 MODE     (reset $F):      Selects the interrupt condition
    reg 2 CONTROL  (reset $0):      Where RAM bit 8 (the end-of-frame marker) comes from on CPU writes
    reg 3 START    (reset $0):      Bit 0 holds transmission, bit 1 selects 2 Mbit/s
    reg 4 RXSIZE   (reset $0):      8-bit down-counter, decremented per word received
    reg 5 TXSIZE   (reset $0):      Words to send (max $FF); writing it starts sending unless START
                                    bit 0 holds it. Reads 0 once the words have gone.
    reg 6 RXOFFSET (reset $1000):   RX write pointer, $1000-$1FFF (wraps; bit 12 always reads 1)
    reg 7 TXOFFSET (reset $0):      TX read pointer; wraps within its half ($0FFF -> $0000), as the
                                    System 2 SCI loopback test expects. Can point into the RX half
                                    to send received data on.


    Each C139 has one transmitter and one receiver.
    A transmitter may be connected to several receivers (e.g. 3-monitor driving games).
    A receiver listens to only one transmitter.
    Received words are appended at RXOFFSET, which wraps within the RX half ($1FFF -> $1000),
    so several messages can sit in RX RAM one after another.
    To simulate the transmission, words are held in a head/tail FIFO (m_rx_fifo) until the frame has arrived,
    then copied into RX RAM.
    Timers simulate the delays, so the data appears at the same emulated time for every CPU.

    TODO:
    - Networking between MAME instances

***************************************************************************/

#include "emu.h"
#include "namco_c139.h"
#include <algorithm>

#define VERBOSE (0)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(NAMCO_C139, namco_c139_device, "namco_c139", "Namco C139 Serial")

void namco_c139_device::data_map(address_map &map)
{
	map(0x0000, 0x3fff).rw(FUNC(namco_c139_device::ram_r), FUNC(namco_c139_device::ram_w));
}

void namco_c139_device::regs_map(address_map &map)
{
	map(0x00, 0x0f).rw(FUNC(namco_c139_device::reg_r), FUNC(namco_c139_device::reg_w));
}

namco_c139_device::namco_c139_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, NAMCO_C139, tag, owner, clock)
	, m_irq_cb(*this)
{
}


void namco_c139_device::device_start()
{
	m_rx_timer = timer_alloc(FUNC(namco_c139_device::rx_timer_callback), this);
	m_tx_timer = timer_alloc(FUNC(namco_c139_device::tx_timer_callback), this);

	save_item(NAME(m_ram));
	save_item(NAME(m_reg));
	save_item(NAME(m_rx_fifo));
	save_item(NAME(m_rx_head));
	save_item(NAME(m_rx_tail));
	save_item(NAME(m_tx_state));
	save_item(NAME(m_irq_line));
}

void namco_c139_device::device_reset()
{
	std::fill(std::begin(m_ram), std::end(m_ram), 0);
	std::fill(std::begin(m_reg), std::end(m_reg), 0);
	m_reg[REG_MODE] = MODE_IDLE;
	m_reg[REG_RXOFFSET] = SRAM_BUFFER_SIZE;

	m_rx_head = m_rx_tail = 0;
	m_tx_state = TX_IDLE;
	set_irq(false);

	m_rx_timer->enable(false);
	m_tx_timer->enable(false);
}


//**************************************************************************
//  WIRING
//**************************************************************************

void namco_c139_device::receive_from(namco_c139_device &sender)
{
	// There can be only one RX input: unplug from any previous sender
	if (m_rx_source)
	{
		auto &old = m_rx_source->m_tx_cable.receivers;
		old.erase(std::remove(old.begin(), old.end(), this), old.end());
	}

	m_rx_source = &sender;
	sender.m_tx_cable.receivers.push_back(this);
}


//**************************************************************************
//  CPU Interface
//**************************************************************************

u16 namco_c139_device::ram_r(offs_t offset)
{
	return m_ram[offset & SRAM_MASK];
}

void namco_c139_device::ram_w(offs_t offset, u16 data, u16 mem_mask)
{
	// The SRAM is 9-bits wide.
	// CONTROL bit 0 set: bit 8 set via CONTROL register bit 1
	// CONTROL bit 0 clear: bit 8 set by CPU data bus.
	u16 &w = m_ram[offset & SRAM_MASK];

	if (ACCESSING_BITS_0_7)
		w = (w & 0x100) | (data & 0xff);

	if (m_reg[REG_CONTROL] & CONTROL_BIT8_OVERRIDE)
		w = (w & 0xff) | ((m_reg[REG_CONTROL] & CONTROL_BIT8_VALUE) ? 0x100 : 0);
	else if (ACCESSING_BITS_8_15)
		w = (w & 0xff) | (data & 0x100);
}

u16 namco_c139_device::reg_r(offs_t offset)
{
	offset &= 0x07;

	switch (offset)
	{
		case REG_STATUS: // Events in bits 0-1, live bits 2-3
		{
			return (m_reg[REG_STATUS] & (STATUS_FRAME_ERROR | STATUS_RX_DONE)) // Get stored event flags
				| (m_reg[REG_TXSIZE] ? 0 : STATUS_TX_DONE)      // Get latest bit settings for TX and RX
				| (m_reg[REG_RXSIZE] ? 0 : STATUS_RX_FULL);
		}
		case REG_RXOFFSET:
		{
			return m_reg[REG_RXOFFSET] | SRAM_BUFFER_SIZE; // The RX pointer can't point below $1000
		}
		default:
		{
			return m_reg[offset];
		}
	}
}

void namco_c139_device::reg_w(offs_t offset, u16 data, u16 mem_mask)
{
	offset &= 0x07;

	if (offset == REG_STATUS)
	{
		m_reg[REG_STATUS] = 0;   // Any write acknowledges, and releases the interrupt output
		set_irq(false);
		return;
	}

	COMBINE_DATA(&m_reg[offset]);

	// Apply register mask before saving register (word widths vary across registers)
	m_reg[offset] &= REG_MASK[offset];

	switch (offset)
	{
		case REG_START:     // If start bit 0 is clear, we may start a pending transmission
		case REG_TXSIZE:    // Writing TXSIZE starts a send
			try_transmit();
			break;

		default:
			break;
	}

	check_irq();   // Changes to MODE, TXSIZE or RXSIZE registers can start an IRQ
}


//**************************************************************************
//  INTERRUPT
//**************************************************************************

/**
*   Raise the interrupt based on MODE register settings.
*   A one-shot interrupt system as the chip resets after firing.
*/
void namco_c139_device::check_irq()
{
	bool const tx_empty = (m_reg[REG_TXSIZE] == 0);
	bool const rx_empty = (m_reg[REG_RXSIZE] == 0);
	bool const rx_sync_bit = (m_reg[REG_STATUS] & STATUS_RX_DONE) != 0;

	u16 const mode = m_reg[REG_MODE];

	bool const irq_fire =
			(!(mode & MODE_NOT_TXEMPTY) && tx_empty) ||
			(!(mode & MODE_NOT_RXEMPTY) && rx_empty) ||
			((mode & MODE_NOT_TXEMPTY) && !(mode & MODE_NOT_RXSYNC) && rx_sync_bit);


	if (irq_fire)
	{
		// Chip goes to idle state as one shot IRQ system
		m_reg[REG_MODE] = MODE_IDLE;

		// Every interrupt is a new edge, even if the last one wasn't acknowledged
		if (m_irq_line)
		{
			m_irq_cb(CLEAR_LINE);
		}

		m_irq_line = false;
		set_irq(true);
	}
}

/**
*   Interrupt output control
*   The driver's callback called if the level changes
*/
void namco_c139_device::set_irq(bool state)
{
	// Exit if no change
	if (state == m_irq_line)
		return;

	// Save and run callback
	m_irq_line = state;
	m_irq_cb(state ? ASSERT_LINE : CLEAR_LINE);
}


/**
*  Transmit and receive sequence:
*
*    try_transmit()                           Has CPU set registers to start a transmission?
*      -- 1 word time (start delay)
*    tx_timer_callback() -> start_send()      words copied to interim buffer; call frame_arrived() on each receiver
*      -- n word times (on the wire)
*    tx_timer_callback()                      sender: TXSIZE = 0, interrupt check
*    rx_timer_callback()                      receiver: words into RAM, interrupt check
*/


/**
*    Attempt to transmit: returns without sending if the registers indicate not ready,
*    or a previous send is still in progress.
*/
void namco_c139_device::try_transmit()
{
	unsigned const count = m_reg[REG_TXSIZE];

	if ((m_tx_state != TX_IDLE) || (m_reg[REG_START] & START_HOLD) || (count == 0))
		return;

	// Start a one-shot timer of a small delay (one word time seems adequate)
	// When it expires, tx_timer_callback calls start_send().
	// We need this start delay to avoid race conditions, allowing an abort if required
	m_tx_state = TX_STARTING;
	m_tx_timer->adjust(word_time());
}

/**
*   A one word delay
*/
attotime namco_c139_device::word_time() const
{
	// 11 bits per word (start, 9 data, stop) at 1 Mbps or 2 Mbps
	return attotime::from_nsec((m_reg[REG_START] & START_BAUD) ? 5500 : 11000);
}

/**
*   Called from the transmit timer callback
*   Called after one word duration.
*   We will now begin to send the full frame of words, or abort it.
*/
void namco_c139_device::start_send()
{
	unsigned const count = m_reg[REG_TXSIZE];

	// If the start has been intercepted by the CPU setting the start_hold bit,
	// then don't transmit
	if ((m_reg[REG_START] & START_HOLD) || (count == 0))
	{
		m_tx_state = TX_IDLE;
		return;
	}

	// Transmit (to our interim buffer)
	// TXOFFSET counts up within its own half,
	// like RXOFFSET: bit 12 stays as written and the low 12 bits wrap ($0FFF -> $0000)
	u16 offset = m_reg[REG_TXOFFSET];
	u16 const half = offset & SRAM_BUFFER_SIZE;
	for (unsigned i = 0; i < count; i++)
	{
		m_tx_cable.words[i] = m_ram[half | (offset & BUFFER_MASK)];
		offset = half | ((offset + 1) & BUFFER_MASK);
	}


	m_tx_cable.count = count;

	m_reg[REG_TXOFFSET] = offset;

	// Transmission duration
	m_tx_cable.duration = word_time() * count;

	// Prod every chip listening to our cable (none if nothing is plugged in)
	for (namco_c139_device *rx : m_tx_cable.receivers)
		rx->frame_arrived(m_tx_cable);

	// Now start the transmission delay.
	// Receivers cannot use data until this delay has elapsed.
	// This also keeps data in sync with MAME scheduler
	// TXSIZE reads non-zero until the words have gone
	m_tx_state = TX_SENDING;
	m_tx_timer->adjust(m_tx_cable.duration);
}


/*
    Start delay over (start the send), or send complete
*/
TIMER_CALLBACK_MEMBER(namco_c139_device::tx_timer_callback)
{
	if (m_tx_state == TX_STARTING)
	{
		start_send();
		return;
	}

	m_tx_state = TX_IDLE;
	m_reg[REG_TXSIZE] = 0;
	check_irq();
}


/**
*   Called on each receiving device when a frame starts sending.
*   The words go into the interim RX FIFO rather than straight into RAM and registers, and
*   rx_timer_callback delivers them when the last word has arrived.
*   Being a timer, it runs once MAME's scheduler has brought every CPU up to that moment,
*   so m_ram[] and m_reg[] change at the same emulated time for all CPUs.
*   Copying the words here also frees the sender's cable (internal_link_t) for its next frame.
*/
void namco_c139_device::frame_arrived(const internal_link_t &link)
{
	for (unsigned i = 0; i < link.count; i++)
	{
		u16 const next = (m_rx_head + 1) % RX_FIFO_SIZE;

		if (next == m_rx_tail)
		{
			logerror(" RX FIFO overflow, %d words lost\n", link.count - i);
			break;
		}
		m_rx_fifo[m_rx_head] = link.words[i];
		m_rx_head = next;
	}

	// Deliver when the last word has arrived (if a frame is already waiting, these words follow it)
	if (!m_rx_timer->enabled())
		m_rx_timer->adjust(link.duration);
}


/**
*    Follows frame_arrived().
*    Runs when the last word of the frame has arrived (after the simulated delay).
*    The words are copied to the receiver's RAM and the registers and IRQ updated.
*/
TIMER_CALLBACK_MEMBER(namco_c139_device::rx_timer_callback)
{
	while (m_rx_tail != m_rx_head)
	{
		u16 const word = m_rx_fifo[m_rx_tail];
		m_rx_tail = (m_rx_tail + 1) % RX_FIFO_SIZE;

		// Update RAM and registers as each word arrives
		u16 const ofs = m_reg[REG_RXOFFSET];
		m_ram[SRAM_BUFFER_SIZE | (ofs & BUFFER_MASK)] = word & 0x1ff;
		m_reg[REG_RXOFFSET] = SRAM_BUFFER_SIZE | ((ofs + 1) & BUFFER_MASK);

		// Count down the RXSIZE register
		m_reg[REG_RXSIZE] = (m_reg[REG_RXSIZE] - 1) & 0xff;

		if (BIT(word, 8))
		{
			m_reg[REG_STATUS] |= STATUS_RX_DONE;
		}

		check_irq();
	}
}
