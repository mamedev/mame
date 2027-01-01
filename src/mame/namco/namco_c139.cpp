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

    reg 0 STATUS   (reset $C):      Status flags (frame error, end of frame, TX empty, RX empty)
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
	map(0x00, 0x01).rw(FUNC(namco_c139_device::status_r), FUNC(namco_c139_device::status_w));
	map(0x02, 0x03).rw(FUNC(namco_c139_device::mode_r), FUNC(namco_c139_device::mode_w));
	map(0x04, 0x05).rw(FUNC(namco_c139_device::control_r), FUNC(namco_c139_device::control_w));
	map(0x06, 0x07).rw(FUNC(namco_c139_device::start_r), FUNC(namco_c139_device::start_w));
	map(0x08, 0x09).rw(FUNC(namco_c139_device::rx_size_r), FUNC(namco_c139_device::rx_size_w));
	map(0x0a, 0x0b).rw(FUNC(namco_c139_device::tx_size_r), FUNC(namco_c139_device::tx_size_w));
	map(0x0c, 0x0d).rw(FUNC(namco_c139_device::rx_offset_r), FUNC(namco_c139_device::rx_offset_w));
	map(0x0e, 0x0f).rw(FUNC(namco_c139_device::tx_offset_r), FUNC(namco_c139_device::tx_offset_w));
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
	save_item(NAME(m_status));
	save_item(NAME(m_mode));
	save_item(NAME(m_control));
	save_item(NAME(m_start));
	save_item(NAME(m_rx_size));
	save_item(NAME(m_tx_size));
	save_item(NAME(m_rx_offset));
	save_item(NAME(m_tx_offset));

	save_item(NAME(m_rx_fifo));
	save_item(NAME(m_rx_head));
	save_item(NAME(m_rx_tail));
	save_item(NAME(m_tx_state));
	save_item(NAME(m_irq_line));
}

void namco_c139_device::device_reset()
{
	//SRAM
	std::fill(std::begin(m_ram), std::end(m_ram), 0);

	//Register defaults
	m_status = 0;
	m_mode = MODE_IDLE;
	m_control = 0;
	m_start = 0;
	m_rx_size = 0;
	m_tx_size = 0;
	m_rx_offset = SRAM_BUFFER_SIZE;
	m_tx_offset = 0;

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
	// control register bit 0 set: bit 8 is set via control register bit 1
	// control register bit 0 clear: bit 8 is set by CPU data bus.
	u16 &w = m_ram[offset & SRAM_MASK];

	if (ACCESSING_BITS_0_7)
		w = (w & 0x100) | (data & 0xff);

	if (m_control & CONTROL_BIT8_OVERRIDE)
		w = (w & 0xff) | ((m_control & CONTROL_BIT8_VALUE) ? 0x100 : 0);
	else if (ACCESSING_BITS_8_15)
		w = (w & 0xff) | (data & 0x100);
}


// reg 0: STATUS
u16 namco_c139_device::status_r()
{
	return (m_status & (STATUS_FRAME_ERROR | STATUS_RX_DONE)) // Get stored event flags
		| (m_tx_size ? 0 : STATUS_TX_DONE)      // Get latest bit settings for TX and RX
		| (m_rx_size ? 0 : STATUS_RX_FULL);
}

void namco_c139_device::status_w(u16 data)
{
	m_status = 0;   // Any write acknowledges, and releases the interrupt output
	LOG("%s: status_w %04x\n", machine().describe_context(), data);
	set_irq(false);
}


// reg 1: MODE
u16 namco_c139_device::mode_r()
{
	return m_mode;
}

void namco_c139_device::mode_w(u16 data)
{
	m_mode = data & 0xf;
	LOG("%s: mode_w %04x\n", machine().describe_context(), m_mode);
	check_irq();
}


// reg 2: CONTROL
u16 namco_c139_device::control_r()
{
	return m_control;
}

void namco_c139_device::control_w(u16 data)
{
	m_control = data & 0x3;
	LOG("%s: control_w %04x\n", machine().describe_context(), m_control);
	check_irq();
}


// reg 3: START
u16 namco_c139_device::start_r()
{
	return m_start;
}

void namco_c139_device::start_w(u16 data)
{
	m_start = data & 0x3;
	LOG("%s: start_w %04x\n", machine().describe_context(), m_start);
	try_transmit();
	check_irq();
}


// reg 4: RXSIZE
u16 namco_c139_device::rx_size_r()
{
	return m_rx_size;
}

void namco_c139_device::rx_size_w(u16 data)
{
	m_rx_size = data & 0xff;
	LOG("%s: rx_size_w %04x\n", machine().describe_context(), m_rx_size);
	check_irq();
}


// reg 5: TXSIZE
u16 namco_c139_device::tx_size_r()
{
	return m_tx_size;
}

void namco_c139_device::tx_size_w(u16 data)
{
	m_tx_size = data & 0xff;
	LOG("%s: tx_size_w %04x\n", machine().describe_context(), m_tx_size);

	try_transmit();

	check_irq();
}


// reg 6: RXOFFSET
u16 namco_c139_device::rx_offset_r()
{
	return m_rx_offset | SRAM_BUFFER_SIZE; // The RX pointer can't point below $1000
}

void namco_c139_device::rx_offset_w(offs_t offset, u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_rx_offset);

	m_rx_offset &= 0x1fff;
	LOG("%s: rx_offset_w %04x\n", machine().describe_context(), m_rx_offset);

	check_irq();
}


// reg 7: TXOFFSET
u16 namco_c139_device::tx_offset_r()
{
	return m_tx_offset;
}

void namco_c139_device::tx_offset_w(offs_t offset, u16 data, u16 mem_mask)
{
	COMBINE_DATA(&m_tx_offset);

	m_tx_offset &= 0x1fff;
	LOG("%s: tx_offset_w %04x\n", machine().describe_context(), m_tx_offset);

	check_irq();
}


//**************************************************************************
//  INTERRUPT
//**************************************************************************

/**
*   Raise the interrupt based on MODE register settings.
*   A one-shot interrupt system as the chip resets after firing.
*   Changes to MODE, TXSIZE or RXSIZE registers can start an IRQ
*/
void namco_c139_device::check_irq()
{
	bool const tx_empty = (m_tx_size == 0);
	bool const rx_empty = (m_rx_size == 0);
	bool const rx_sync_bit = (m_status & STATUS_RX_DONE) != 0;

	bool const irq_fire =
			(!(m_mode & MODE_NOT_TXEMPTY) && tx_empty) ||
			(!(m_mode & MODE_NOT_RXEMPTY) && rx_empty) ||
			((m_mode & MODE_NOT_TXEMPTY) && !(m_mode & MODE_NOT_RXSYNC) && rx_sync_bit);


	if (irq_fire)
	{
		// Chip goes to idle state as one shot IRQ system
		m_mode = MODE_IDLE;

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

	if ((m_tx_state != TX_IDLE) || (m_start & START_HOLD) || (m_tx_size == 0))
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
	return attotime::from_nsec((m_start & START_BAUD) ? 5500 : 11000);
}

/**
*   Called from the transmit timer callback
*   Called after one word duration.
*   We will now begin to send the full frame of words, or abort it.
*/
void namco_c139_device::start_send()
{
	unsigned const count = m_tx_size;

	// If the start has been intercepted by the CPU setting the start_hold bit,
	// then don't transmit
	if ((m_start & START_HOLD) || (count == 0))
	{
		m_tx_state = TX_IDLE;
		return;
	}

	// Transmit (to our interim buffer)
	// TXOFFSET counts up within its own half,
	// like RXOFFSET: bit 12 stays as written and the low 12 bits wrap ($0FFF -> $0000)
	u16 offset = m_tx_offset;
	u16 const half = offset & SRAM_BUFFER_SIZE;
	for (unsigned i = 0; i < count; i++)
	{
		m_tx_cable.words[i] = m_ram[half | (offset & BUFFER_MASK)];
		offset = half | ((offset + 1) & BUFFER_MASK);
	}


	m_tx_cable.count = count;

	m_tx_offset = offset;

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


/**
*   Start delay over (start the send), or send complete
*/
TIMER_CALLBACK_MEMBER(namco_c139_device::tx_timer_callback)
{
	if (m_tx_state == TX_STARTING)
	{
		start_send();
		return;
	}

	m_tx_state = TX_IDLE;
	m_tx_size = 0;
	check_irq();
}


/**
*   Called on each receiving device when a frame starts sending.
*   The words go into the interim RX FIFO rather than straight into RAM and registers, and
*   rx_timer_callback delivers them when the last word has arrived.
*   Being a timer, it runs once MAME's scheduler has brought every CPU up to that moment,
*   so m_ram[] and registers change at the same emulated time for all CPUs.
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
		m_ram[SRAM_BUFFER_SIZE | (m_rx_offset & BUFFER_MASK)] = word & 0x1ff;
		m_rx_offset = SRAM_BUFFER_SIZE | ((m_rx_offset + 1) & BUFFER_MASK);

		// Count down the RXSIZE register
		m_rx_size = (m_rx_size - 1) & 0xff;

		if (BIT(word, 8))
		{
			m_status |= STATUS_RX_DONE;
		}

		check_irq();
	}
}
