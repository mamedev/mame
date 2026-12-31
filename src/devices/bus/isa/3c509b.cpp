// license:BSD-3-Clause
// copyright-holders:Dmitry Mikhalchenkov

/*
 * 3Com EtherLink III 3C509B-TPO Ethernet adapter.
 *
 * A jumperless ISA card built around 3Com's Parallel Tasking ASIC, with a
 * 10BASE-T transceiver, 32 KiB of packet buffer RAM and a 64 word
 * configuration EEPROM.  The card stays off the bus until a driver activates
 * it through the ID port, either with the I/O base stored in the EEPROM or
 * with one of the driver's choosing.
 *
 * The 3C509B works in 8-bit slots as well as 16-bit ones.  This emulates it
 * as seen from an 8-bit slot: word registers are accessed as a low byte
 * followed by a high byte, and the FIFOs are accessed a byte at a time.
 *
 * The operating registers occupy a 16 byte I/O window.  The command and status
 * register is always at offset 0x0e, the rest of the window is switched
 * between eight register sets by the Select Window command:
 *
 *   window 0  setup: configuration and EEPROM access
 *   window 1  operation: FIFOs, RX and TX status, timer
 *   window 2  station address
 *   window 3  FIFO management
 *   window 4  diagnostics and media status
 *   window 5  command results: thresholds, filter and masks
 *   window 6  statistics
 *
 * Sources:
 *  - EtherLink III Parallel Tasking ISA, EISA, Micro Channel, and PCMCIA
 *    Adapter Drivers Technical Reference, 3Com, manual part number
 *    09-0398-002B.  Section numbers in the comments refer to this manual.
 *
 * TODO:
 *  - EEPROM contents are not saved between sessions; the I/O base and IRQ set
 *    by 3Com's configuration utility come from the machine configuration
 *  - the ID port is fixed at 0x110, the card accepts any of 0x100-0x1f0
 *  - cards do not share the ID port, only one of several is found
 *  - Plug and Play isolation and configuration
 *  - 16-bit slots: IRQ10 and above are not connected, word FIFO access is
 *    untested
 *  - boot ROM socket
 *  - collisions, carrier and CRC errors and the statistics that count them
 */

#include "emu.h"
#include "3c509b.h"

#include "dinetwork.h"

#include "multibyte.h"

#include <algorithm>
#include <array>
#include <iterator>

#define LOG_ID  (1U << 1)
#define LOG_IO  (1U << 2)
#define LOG_CMD (1U << 3)
#define LOG_NET (1U << 4)
#define LOG_IRQ (1U << 5)

//#define VERBOSE (LOG_GENERAL|LOG_ID|LOG_CMD)
#include "logmacro.h"

#define LOGID(...)  LOGMASKED(LOG_ID, __VA_ARGS__)
#define LOGIO(...)  LOGMASKED(LOG_IO, __VA_ARGS__)
#define LOGCMD(...) LOGMASKED(LOG_CMD, __VA_ARGS__)
#define LOGNET(...) LOGMASKED(LOG_NET, __VA_ARGS__)
#define LOGIRQ(...) LOGMASKED(LOG_IRQ, __VA_ARGS__)

namespace {

constexpr u16 ID_PORT = 0x0110;

// status register (offset 0x0e in every window)
constexpr u16 ST_INT_LATCH       = 0x0001;
constexpr u16 ST_ADAPTER_FAILURE = 0x0002;
constexpr u16 ST_TX_COMPLETE     = 0x0004;
constexpr u16 ST_TX_AVAILABLE    = 0x0008;
constexpr u16 ST_RX_COMPLETE     = 0x0010;
constexpr u16 ST_RX_EARLY        = 0x0020;
constexpr u16 ST_INT_REQUESTED   = 0x0040;
constexpr u16 ST_STATS_FULL      = 0x0080;
constexpr u16 ST_CMD_IN_PROGRESS = 0x1000;
constexpr u16 ST_ACK_MASK        = 0x0069; // bits cleared by Acknowledge Interrupt
constexpr u16 ST_ZERO_MASKABLE   = 0x07fe; // bits hidden by the read zero mask

// thresholds above the longest packet never trigger, this is the reset value
constexpr u16 THRESH_DISABLED = 2044;

// FIFO diagnostic register (window 4, offset 0x04)
constexpr u16 FD_RX_RECEIVING = 0x8000;
constexpr u16 FD_RX_UNDERRUN  = 0x2000; // held until RX Reset
constexpr u16 FD_RX_OVERRUN   = 0x0800;
constexpr u16 FD_TX_OVERRUN   = 0x0400; // held until TX Reset
constexpr u16 FD_STICKY       = FD_RX_UNDERRUN | FD_TX_OVERRUN;

// TX status register (window 1, offset 0x0b)
constexpr u8 TXS_COMPLETE = 0x80;
constexpr u8 TXS_INT_REQ  = 0x40;
constexpr u8 TXS_JABBER   = 0x20;
constexpr u8 TXS_UNDERRUN = 0x10;
constexpr u8 TXS_OVERFLOW = 0x04;

// RX filter
constexpr u8 RXF_INDIVIDUAL = 0x01;
constexpr u8 RXF_GROUP      = 0x02;
constexpr u8 RXF_BROADCAST  = 0x04;
constexpr u8 RXF_PROMISC    = 0x08;

// command register opcodes
enum : u8
{
	CMD_GLOBAL_RESET   = 0,
	CMD_SELECT_WINDOW  = 1,
	CMD_START_COAX     = 2,
	CMD_RX_DISABLE     = 3,
	CMD_RX_ENABLE      = 4,
	CMD_RX_RESET       = 5,
	CMD_RX_DISCARD     = 8,
	CMD_TX_ENABLE      = 9,
	CMD_TX_DISABLE     = 10,
	CMD_TX_RESET       = 11,
	CMD_FAKE_INTR      = 12,
	CMD_ACK_INTR       = 13,
	CMD_SET_INTR_ENB   = 14,
	CMD_SET_STATUS_ENB = 15,
	CMD_SET_RX_FILTER  = 16,
	CMD_SET_RX_THRESH  = 17,
	CMD_SET_TX_THRESH  = 18,
	CMD_SET_TX_START   = 19,
	CMD_STATS_ENABLE   = 21,
	CMD_STATS_DISABLE  = 22,
	CMD_STOP_COAX      = 23
};

// EEPROM of a 3C509B-TPO, assembly 03-0020-002 revision 3, without the station
// address, the resource configuration and the checksums that depend on them
constexpr std::array<u16, 0x40> DEFAULT_EEPROM =
{
	0x0000, 0x0000, 0x0000, 0x9550, 0xb434, 0x0041, 0x4a41, 0x6d50,
	0x0010, 0x3000, 0x0000, 0x0000, 0x0000, 0x1310, 0x0000, 0x0000,
	0x2083, 0x0000, 0x0000, 0x0004, 0x0001, 0x0000, 0x0000, 0x0000,
	0x6d50, 0x9550, 0x0000, 0x0000, 0x0a00, 0x1010, 0x1982, 0x3300,
	0x6f43, 0x206d, 0x4333, 0x3035, 0x4239, 0x4520, 0x6874, 0x7265,
	0x694c, 0x6b6e, 0x4920, 0x4949, 0x5015, 0x506d, 0x0295, 0x411c,
	0x80d0, 0x22f7, 0x9ea8, 0x0147, 0x0210, 0x03e0, 0x1010, 0x3779,
	0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
};

class el3_3c509b_device : public device_t, public device_isa8_card_interface, public device_network_interface
{
public:
	el3_3c509b_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

	// device_isa8_card_interface implementation
	virtual void remap(int space_id, offs_t start, offs_t end) override;

	// device_network_interface implementation
	virtual int recv_start_cb(u8 *buf, int length) override;
	virtual void recv_complete_cb(int result) override;
	virtual void send_complete_cb(int result) override;

private:
	enum id_state : u8 { ID_IDLE, ID_ARMED, ID_SEQ, ID_CMD };

	enum pending_op : u8 { OP_NONE, OP_GLOBAL_RESET, OP_RX_DISCARD, OP_RX_RESET, OP_TX_RESET };

	enum eeprom_op : u8 { EE_NONE, EE_READ, EE_WRITE, EE_ERASE, EE_ERASE_ALL, EE_EWEN, EE_EWDS };

	static constexpr unsigned RX_SLOTS = 256;
	static constexpr unsigned MAX_PACKET_BYTES = 1792;
	static constexpr unsigned TX_STATUS_DEPTH = 31;
	static constexpr unsigned SRAM_PARTITION_BYTES = 16384;
	static constexpr u32 TIMER_CLOCK = 10'000'000;

	TIMER_CALLBACK_MEMBER(cmd_timer_done);
	TIMER_CALLBACK_MEMBER(eeprom_timer_done);
	TIMER_CALLBACK_MEMBER(txkick_timer_done);

	u8 id_r();
	void id_w(u8 data);
	void id_command(u8 cmd);
	static u8 id_lfsr_next(u8 v);

	u8 op_r(offs_t offset);
	void op_w(offs_t offset, u8 data);
	u16 reg_read(u8 reg);
	void reg_write(u8 reg, u16 data);
	void do_command(u16 cmd);
	void eeprom_command(u16 cmd);
	void start_cip(pending_op op, attotime const &delay);
	void start_eeprom(eeprom_op op, u8 addr, attotime const &delay);

	// the packet buffer is split evenly between the transmit and receive FIFOs
	u8 &tx_ram(u32 offset) { return m_ram[offset % SRAM_PARTITION_BYTES]; }
	u8 &rx_ram(u32 offset) { return m_ram[SRAM_PARTITION_BYTES + (offset % SRAM_PARTITION_BYTES)]; }

	u16 tx_used_bytes() const;
	bool rx_fifo_full() const;
	void bump_stat(u8 index);
	void bump_stat_word(u16 &counter, u16 amount);
	void stats_full_recheck();
	void update_tx_available();
	u16 read_stat_word(u16 &counter);

	u8 timer_value() const;
	void timer_restart();

	void invalidate_latches();
	u8 fifo_read_byte();
	void fifo_write_byte(u8 data);
	void tx_kick();
	void push_tx_status(u8 status);
	void pop_tx_status();
	void rx_discard();
	void rx_reset();
	void tx_reset();
	void adapter_failure(u16 diag_bit);
	bool accept_filter(u8 const *buf) const;

	static u8 pnp_serial_checksum(std::array<u16, 0x40> const &eeprom);
	bool eeprom_busy() const;

	void build_eeprom(u8 config);
	bool tpo_selected() const;
	void activate();
	void deactivate();
	void update_io_window();
	void global_reset();
	void global_reset_finish();

	u16 masked_status() const;
	void update_irq();
	void release_irq();
	void irq_out(int state);

	required_ioport m_config;
	memory_share_creator<u8> m_ram;
	emu_timer *m_cmd_timer;
	emu_timer *m_eeprom_timer;
	emu_timer *m_txkick_timer;

	std::array<u16, 0x40> m_eeprom;
	u16 m_eeprom_data;
	u8 m_eeprom_op;
	u8 m_eeprom_addr;
	bool m_eeprom_wren;
	bool m_eeprom_initialized;
	bool m_auto_activate;

	u8 m_id_state;
	u8 m_id_lfsr;
	u16 m_id_pos;
	u8 m_id_tag;

	bool m_rd_latch_valid;
	u8 m_rd_latch_off;
	u8 m_rd_latch_hi;
	bool m_wr_latch_valid;
	u8 m_wr_latch_off;
	u8 m_wr_latch_lo;

	u8 m_pending_op;

	u8 m_window;
	u16 m_config_control;
	u16 m_addr_config;
	u16 m_resource_config;
	bool m_activated;
	u16 m_iobase;
	u16 m_mapped_iobase; // not saved, follows what is installed on the bus
	u8 m_irq;
	bool m_irq_line_state;

	u16 m_status;
	u16 m_int_mask;
	u16 m_read_zero_mask;
	u8 m_rx_filter;
	u16 m_rx_early_thresh;
	u16 m_tx_avail_thresh;
	u16 m_tx_start_thresh;
	bool m_rx_enabled;
	bool m_tx_enabled;
	u32 m_internal_config;

	u64 m_timer_base;

	// packet being written to the transmit FIFO
	u16 m_tx_fill;
	u16 m_tx_len;
	u16 m_tx_expected;
	u8 m_tx_error;

	// complete packets waiting in the transmit FIFO
	u16 m_txq_head;
	u16 m_txq_used;
	bool m_tx_pending;
	u16 m_tx_pending_len;
	bool m_tx_pending_notify;
	bool m_tx_reset_required;
	bool m_tx_status_overflow;

	u8 m_tx_status_stack[TX_STATUS_DEPTH];
	u8 m_tx_status_count;

	// complete packets waiting in the receive FIFO
	u16 m_rxq_head;
	u16 m_rxq_used;
	u16 m_rx_len[RX_SLOTS];
	u16 m_rx_status[RX_SLOTS];
	u16 m_rx_head;
	u16 m_rx_count;
	u16 m_rx_cursor;

	// packet being received
	bool m_rx_receiving;
	u16 m_rx_stage_len;
	u16 m_rx_stage_status;

	u8 m_station[6];

	u16 m_fifo_diag;
	u16 m_net_diag;
	u16 m_media_status;

	u8 m_stat_byte[9];
	u16 m_stat_tx_bytes;
	u16 m_stat_rx_bytes;
	bool m_stats_enabled;
};

el3_3c509b_device::el3_3c509b_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock)
	: device_t(mconfig, EL3_3C509B, tag, owner, clock)
	, device_isa8_card_interface(mconfig, *this)
	, device_network_interface(mconfig, *this, 10)
	, m_config(*this, "CONFIG")
	, m_ram(*this, "ram", 2 * SRAM_PARTITION_BYTES, ENDIANNESS_LITTLE)
	, m_cmd_timer(nullptr)
	, m_eeprom_timer(nullptr)
	, m_txkick_timer(nullptr)
	, m_eeprom{}
	, m_eeprom_data(0)
	, m_eeprom_op(EE_NONE)
	, m_eeprom_addr(0)
	, m_eeprom_wren(false)
	, m_eeprom_initialized(false)
	, m_auto_activate(false)
	, m_id_state(ID_IDLE)
	, m_id_lfsr(0xff)
	, m_id_pos(0)
	, m_id_tag(0)
	, m_rd_latch_valid(false)
	, m_rd_latch_off(0)
	, m_rd_latch_hi(0)
	, m_wr_latch_valid(false)
	, m_wr_latch_off(0)
	, m_wr_latch_lo(0)
	, m_pending_op(OP_NONE)
	, m_window(0)
	, m_config_control(0)
	, m_addr_config(0)
	, m_resource_config(0)
	, m_activated(false)
	, m_iobase(0)
	, m_mapped_iobase(0)
	, m_irq(3)
	, m_irq_line_state(false)
	, m_status(0)
	, m_int_mask(0)
	, m_read_zero_mask(0)
	, m_rx_filter(0)
	, m_rx_early_thresh(THRESH_DISABLED)
	, m_tx_avail_thresh(THRESH_DISABLED)
	, m_tx_start_thresh(THRESH_DISABLED)
	, m_rx_enabled(false)
	, m_tx_enabled(false)
	, m_internal_config(0)
	, m_timer_base(0)
	, m_tx_fill(0)
	, m_tx_len(0)
	, m_tx_expected(0)
	, m_tx_error(0)
	, m_txq_head(0)
	, m_txq_used(0)
	, m_tx_pending(false)
	, m_tx_pending_len(0)
	, m_tx_pending_notify(false)
	, m_tx_reset_required(false)
	, m_tx_status_overflow(false)
	, m_tx_status_stack{}
	, m_tx_status_count(0)
	, m_rxq_head(0)
	, m_rxq_used(0)
	, m_rx_len{}
	, m_rx_status{}
	, m_rx_head(0)
	, m_rx_count(0)
	, m_rx_cursor(0)
	, m_rx_receiving(false)
	, m_rx_stage_len(0)
	, m_rx_stage_status(0)
	, m_station{}
	, m_fifo_diag(0)
	, m_net_diag(0)
	, m_media_status(0)
	, m_stat_byte{}
	, m_stat_tx_bytes(0)
	, m_stat_rx_bytes(0)
	, m_stats_enabled(false)
{
}

void el3_3c509b_device::device_start()
{
	set_isa_device();

	m_cmd_timer = timer_alloc(FUNC(el3_3c509b_device::cmd_timer_done), this);
	m_eeprom_timer = timer_alloc(FUNC(el3_3c509b_device::eeprom_timer_done), this);
	m_txkick_timer = timer_alloc(FUNC(el3_3c509b_device::txkick_timer_done), this);

	// create a MAC address by hashing the device tag
	u8 mac[6] = { 0x02, 0x60, 0x8c, 0x00, 0x00, 0x00 };
	u32 hash = 0x509b3c;
	for (char const *p = tag(); *p; p++)
		hash = (hash * 33) ^ u8(*p);
	put_u24be(&mac[3], hash);
	set_mac(mac);

	save_item(NAME(m_eeprom));
	save_item(NAME(m_eeprom_data));
	save_item(NAME(m_eeprom_op));
	save_item(NAME(m_eeprom_addr));
	save_item(NAME(m_eeprom_wren));
	save_item(NAME(m_eeprom_initialized));
	save_item(NAME(m_auto_activate));
	save_item(NAME(m_id_state));
	save_item(NAME(m_id_lfsr));
	save_item(NAME(m_id_pos));
	save_item(NAME(m_id_tag));
	save_item(NAME(m_rd_latch_valid));
	save_item(NAME(m_rd_latch_off));
	save_item(NAME(m_rd_latch_hi));
	save_item(NAME(m_wr_latch_valid));
	save_item(NAME(m_wr_latch_off));
	save_item(NAME(m_wr_latch_lo));
	save_item(NAME(m_pending_op));
	save_item(NAME(m_window));
	save_item(NAME(m_config_control));
	save_item(NAME(m_addr_config));
	save_item(NAME(m_resource_config));
	save_item(NAME(m_activated));
	save_item(NAME(m_iobase));
	save_item(NAME(m_irq));
	save_item(NAME(m_irq_line_state));
	save_item(NAME(m_status));
	save_item(NAME(m_int_mask));
	save_item(NAME(m_read_zero_mask));
	save_item(NAME(m_rx_filter));
	save_item(NAME(m_rx_early_thresh));
	save_item(NAME(m_tx_avail_thresh));
	save_item(NAME(m_tx_start_thresh));
	save_item(NAME(m_rx_enabled));
	save_item(NAME(m_tx_enabled));
	save_item(NAME(m_internal_config));
	save_item(NAME(m_timer_base));
	save_item(NAME(m_tx_fill));
	save_item(NAME(m_tx_len));
	save_item(NAME(m_tx_expected));
	save_item(NAME(m_tx_error));
	save_item(NAME(m_txq_head));
	save_item(NAME(m_txq_used));
	save_item(NAME(m_tx_pending));
	save_item(NAME(m_tx_pending_len));
	save_item(NAME(m_tx_pending_notify));
	save_item(NAME(m_tx_reset_required));
	save_item(NAME(m_tx_status_overflow));
	save_item(NAME(m_tx_status_stack));
	save_item(NAME(m_tx_status_count));
	save_item(NAME(m_rxq_head));
	save_item(NAME(m_rxq_used));
	save_item(NAME(m_rx_len));
	save_item(NAME(m_rx_status));
	save_item(NAME(m_rx_head));
	save_item(NAME(m_rx_count));
	save_item(NAME(m_rx_cursor));
	save_item(NAME(m_rx_receiving));
	save_item(NAME(m_rx_stage_len));
	save_item(NAME(m_rx_stage_status));
	save_item(NAME(m_station));
	save_item(NAME(m_fifo_diag));
	save_item(NAME(m_net_diag));
	save_item(NAME(m_media_status));
	save_item(NAME(m_stat_byte));
	save_item(NAME(m_stat_tx_bytes));
	save_item(NAME(m_stat_rx_bytes));
	save_item(NAME(m_stats_enabled));
}

void el3_3c509b_device::device_reset()
{
	m_cmd_timer->reset();
	m_pending_op = OP_NONE;

	// the machine configuration is only sampled at reset
	u8 const config = m_config->read();
	m_auto_activate = BIT(config, 7);

	// the EEPROM is programmed once, guest writes survive later resets
	if (!m_eeprom_initialized)
	{
		build_eeprom(config);
		m_eeprom_initialized = true;
	}

	global_reset_finish();

	remap(AS_IO, 0, 0x3ff);
}

void el3_3c509b_device::device_post_load()
{
	update_io_window();
}

void el3_3c509b_device::remap(int space_id, offs_t start, offs_t end)
{
	if (space_id == AS_IO)
	{
		m_isa->install_device(ID_PORT, ID_PORT,
				read8smo_delegate(*this, FUNC(el3_3c509b_device::id_r)),
				write8smo_delegate(*this, FUNC(el3_3c509b_device::id_w)));

		// the operating registers only appear once the card has been activated
		if (m_mapped_iobase)
		{
			m_isa->install_device(m_mapped_iobase, m_mapped_iobase | 0x0f,
					read8sm_delegate(*this, FUNC(el3_3c509b_device::op_r)),
					write8sm_delegate(*this, FUNC(el3_3c509b_device::op_w)));
		}
	}
}

void el3_3c509b_device::update_io_window()
{
	u16 const base = m_activated ? m_iobase : 0;

	if (m_mapped_iobase != base)
	{
		if (m_mapped_iobase)
			m_isa->unmap_device(m_mapped_iobase, m_mapped_iobase | 0x0f);

		m_mapped_iobase = base;

		remap(AS_IO, 0, 0x3ff);
	}
}

void el3_3c509b_device::build_eeprom(u8 config)
{
	m_eeprom = DEFAULT_EEPROM;

	auto const &mac = get_mac();
	for (unsigned i = 0; i < 3; i++)
		m_eeprom[i] = get_u16be(&mac[2 * i]);

	// address configuration selects the 10BASE-T transceiver and the I/O base
	static constexpr u8 IRQ_SELECT[4] = { 3, 5, 7, 9 };
	m_eeprom[0x08] = BIT(config, 0, 5);
	m_eeprom[0x09] = u16(IRQ_SELECT[BIT(config, 5, 2)]) << 12;

	// OEM node address
	m_eeprom[0x0a] = m_eeprom[0x00];
	m_eeprom[0x0b] = m_eeprom[0x01];
	m_eeprom[0x0c] = m_eeprom[0x02];

	// the Plug and Play serial number is taken from the station address
	m_eeprom[0x1a] = m_eeprom[0x02];
	m_eeprom[0x1b] = m_eeprom[0x01];
	m_eeprom[0x1c] = (m_eeprom[0x1c] & 0xff00) | pnp_serial_checksum(m_eeprom);

	auto const xor_words = [this] (unsigned first, unsigned last)
	{
		u8 result = 0;
		for (unsigned word = first; word <= last; word++)
			result ^= u8(m_eeprom[word]) ^ u8(m_eeprom[word] >> 8);
		return result;
	};

	u8 const primary_config = xor_words(0x08, 0x09) ^ xor_words(0x0d, 0x0d);
	m_eeprom[0x0f] = (u16(xor_words(0x00, 0x0e) ^ primary_config) << 8) | primary_config;
	m_eeprom[0x17] = (u16(xor_words(0x10, 0x12) ^ xor_words(0x18, 0x3f)) << 8) | xor_words(0x13, 0x16);
}

u8 el3_3c509b_device::pnp_serial_checksum(std::array<u16, 0x40> const &eeprom)
{
	// Plug and Play ISA Specification 1.0a, appendix B.2
	u8 lfsr = 0x6a;
	for (unsigned word = 0x18; word <= 0x1b; word++)
	{
		for (unsigned byte = 0; byte < 2; byte++)
		{
			u8 const data = u8(eeprom[word] >> (byte * 8));
			for (unsigned bit = 0; bit < 8; bit++)
			{
				u8 const feedback = BIT(lfsr, 1) ^ BIT(lfsr, 0) ^ BIT(data, bit);
				lfsr = (lfsr >> 1) | (feedback << 7);
			}
		}
	}
	return lfsr;
}

bool el3_3c509b_device::tpo_selected() const
{
	return ((m_addr_config >> 14) & 0x03) == 0;
}

void el3_3c509b_device::activate()
{
	if ((m_addr_config & 0x1f) == 0x1f)
	{
		LOGID("activate refused, address configuration selects EISA mode\n");
		return;
	}

	deactivate();

	m_iobase = 0x0200 | (BIT(m_addr_config, 0, 5) << 4);
	m_irq = BIT(m_resource_config, 12, 4);
	m_activated = true;

	update_io_window();
	update_irq();

	LOGID("activated io=%04x irq=%u\n", m_iobase, m_irq);
}

void el3_3c509b_device::deactivate()
{
	release_irq();

	m_activated = false;

	update_io_window();
}

void el3_3c509b_device::global_reset()
{
	// ignore operating-window and ID-port access during the 310 us EEPROM reread (section 7.4)
	deactivate();
	start_cip(OP_GLOBAL_RESET, attotime::from_usec(310));
}

void el3_3c509b_device::global_reset_finish()
{
	deactivate();

	m_window = 0;
	m_eeprom_timer->reset();
	m_eeprom_op = EE_NONE;
	m_eeprom_wren = false;
	// ENA is writable, RST is a trigger, and bits 13..8 describe TPO capabilities (section 7.15)
	m_config_control = 0x0f00;
	m_addr_config = m_eeprom[0x08];
	m_resource_config = m_eeprom[0x09];

	m_status = 0;
	m_int_mask = 0;
	// Read Zero mask defaults to zero (section 6.9)
	m_read_zero_mask = 0;
	m_rx_filter = 0;
	m_rx_early_thresh = THRESH_DISABLED;
	m_tx_avail_thresh = THRESH_DISABLED;
	m_tx_start_thresh = THRESH_DISABLED;
	m_rx_enabled = false;
	m_tx_enabled = false;
	// Internal Configuration is seeded from EEPROM words 0x12 and 0x13
	m_internal_config = u32(m_eeprom[0x12]) | (u32(m_eeprom[0x13]) << 16);

	timer_restart();

	m_tx_fill = 0;
	m_tx_len = 0;
	m_tx_expected = 0;
	m_tx_error = 0;
	m_txq_head = 0;
	m_txq_used = 0;
	cancel_send();
	m_txkick_timer->reset();
	m_tx_pending = false;
	m_tx_pending_len = 0;
	m_tx_pending_notify = false;
	m_tx_reset_required = false;
	m_tx_status_overflow = false;
	m_tx_status_count = 0;

	m_rxq_head = 0;
	m_rxq_used = 0;
	m_rx_head = 0;
	m_rx_count = 0;
	m_rx_cursor = 0;
	cancel_receive();
	m_rx_receiving = false;
	m_rx_stage_len = 0;

	// EEPROM words are big-endian; Window 2 exposes Address0 on the low byte
	for (unsigned i = 0; i < 3; i++)
		put_u16be(&m_station[2 * i], m_eeprom[i]);
	set_mac(m_station);

	m_fifo_diag = 0;
	m_net_diag = 0;
	// link beat and jabber detection default to disabled (section 6.27)
	m_media_status = 0;
	set_loopback(false);

	std::fill(std::begin(m_stat_byte), std::end(m_stat_byte), u8(0));
	m_stat_tx_bytes = 0;
	m_stat_rx_bytes = 0;
	m_stats_enabled = false;

	m_rd_latch_valid = false;
	m_wr_latch_valid = false;

	m_id_state = ID_IDLE;
	m_id_lfsr = 0xff;
	m_id_pos = 0;
	m_id_tag = 0;

	LOGID("global reset complete\n");

	if (m_auto_activate)
		activate();

	update_irq();
}

u16 el3_3c509b_device::masked_status() const
{
	// clear Read Zero bits hide status, except Interrupt Latch and CIP
	return m_status & ~(ST_ZERO_MASKABLE & ~m_read_zero_mask);
}

void el3_3c509b_device::update_irq()
{
	// apply Read Zero before the interrupt mask (section 6.9)
	bool const was_latched = (m_status & ST_INT_LATCH) != 0;
	u16 const triggers = masked_status() & m_int_mask & 0x00fe;
	if (triggers)
		m_status |= ST_INT_LATCH;

	if (!was_latched && (m_status & ST_INT_LATCH))
		timer_restart(); // the timer restarts whenever the interrupt becomes active

	bool const line = ((m_status & ST_INT_LATCH) != 0) && BIT(m_config_control, 0) && m_activated;
	if (line != m_irq_line_state)
	{
		m_irq_line_state = line;
		irq_out(line ? 1 : 0);
	}
}

void el3_3c509b_device::release_irq()
{
	if (m_irq_line_state)
	{
		m_irq_line_state = false;
		irq_out(0);
	}
}

void el3_3c509b_device::irq_out(int state)
{
	LOGIRQ("irq%u state=%d\n", m_irq, state);

	switch (m_irq)
	{
	case 2: case 9: m_isa->irq2_w(state); break;
	case 3:         m_isa->irq3_w(state); break;
	case 4:         m_isa->irq4_w(state); break;
	case 5:         m_isa->irq5_w(state); break;
	case 6:         m_isa->irq6_w(state); break;
	case 7:         m_isa->irq7_w(state); break;
	default: break; // IRQ10 and above are not available in an 8-bit slot
	}
}

u8 el3_3c509b_device::timer_value() const
{
	// free-running 10 MHz/32 timer saturating at 255 (section 6.22)
	u64 const now = machine().time().as_ticks(TIMER_CLOCK);
	u64 const elapsed = now - m_timer_base;
	return u8(std::min<u64>(elapsed / 32, 0xff));
}

void el3_3c509b_device::timer_restart()
{
	m_timer_base = machine().time().as_ticks(TIMER_CLOCK);
}

void el3_3c509b_device::start_cip(pending_op op, attotime const &delay)
{
	m_pending_op = op;
	m_status |= ST_CMD_IN_PROGRESS;
	m_cmd_timer->adjust(delay);
}

void el3_3c509b_device::start_eeprom(eeprom_op op, u8 addr, attotime const &delay)
{
	m_eeprom_op = op;
	m_eeprom_addr = addr;
	m_eeprom_timer->adjust(delay);
}

bool el3_3c509b_device::eeprom_busy() const
{
	return m_eeprom_op != EE_NONE;
}

TIMER_CALLBACK_MEMBER(el3_3c509b_device::cmd_timer_done)
{
	u8 const op = m_pending_op;
	m_pending_op = OP_NONE;
	m_status &= ~ST_CMD_IN_PROGRESS;

	switch (op)
	{
	case OP_GLOBAL_RESET:
		global_reset_finish();
		break;
	case OP_RX_RESET:
		rx_reset();
		break;
	case OP_TX_RESET:
		tx_reset();
		break;
	default:
		break;
	}

	update_irq();
}

TIMER_CALLBACK_MEMBER(el3_3c509b_device::eeprom_timer_done)
{
	u8 const op = m_eeprom_op;
	m_eeprom_op = EE_NONE;

	switch (op)
	{
	case EE_READ:
		m_eeprom_data = m_eeprom[m_eeprom_addr];
		break;
	case EE_WRITE:
		if (m_eeprom_wren)
			m_eeprom[m_eeprom_addr] &= m_eeprom_data;
		// write completion automatically disables further writes (section 7.22)
		m_eeprom_wren = false;
		break;
	case EE_ERASE:
		if (m_eeprom_wren)
			m_eeprom[m_eeprom_addr] = 0xffff;
		m_eeprom_wren = false;
		break;
	case EE_ERASE_ALL:
		if (m_eeprom_wren)
			std::fill(std::begin(m_eeprom), std::end(m_eeprom), u16(0xffff));
		m_eeprom_wren = false;
		break;
	case EE_EWEN:
		m_eeprom_wren = true;
		break;
	case EE_EWDS:
		m_eeprom_wren = false;
		break;
	default:
		break;
	}
}

u8 el3_3c509b_device::id_lfsr_next(u8 v)
{
	return BIT(v, 7) ? u8((v << 1) ^ 0xcf) : u8(v << 1);
}

u8 el3_3c509b_device::id_r()
{
	if ((m_pending_op == OP_GLOBAL_RESET) || (m_id_state != ID_CMD) || (m_id_tag != 0))
		return 0xff;

	// contention drives EEPROM Data bit 15 onto D0 and shifts, holding while a read is in flight
	u8 const result = 0xfe | BIT(m_eeprom_data, 15);
	if (eeprom_busy())
	{
		if (!machine().side_effects_disabled())
			LOGID("id port read while EEPROM busy, shifter held\n");
		return result;
	}
	if (!machine().side_effects_disabled())
		m_eeprom_data <<= 1;
	return result;
}

void el3_3c509b_device::id_w(u8 data)
{
	if (m_pending_op == OP_GLOBAL_RESET)
		return; // not accepted while the EEPROM is being read after a reset

	invalidate_latches();

	if (data == 0x00)
	{
		if (m_id_state == ID_IDLE)
		{
			m_id_state = ID_ARMED;
			LOGID("ID port armed\n");
			return;
		}

		m_id_lfsr = 0xff;
		m_id_pos = 0;
		m_id_state = ID_SEQ;
		return;
	}

	switch (m_id_state)
	{
	case ID_SEQ:
		if (data == m_id_lfsr)
		{
			m_id_lfsr = id_lfsr_next(m_id_lfsr);
			m_id_pos++;
			if (m_id_pos >= 255)
			{
				m_id_state = ID_CMD;
				LOGID("id sequence complete, entering command mode\n");
			}
		}
		else
		{
			m_id_lfsr = 0xff;
			m_id_pos = 0;
		}
		break;

	case ID_CMD:
		id_command(data);
		break;

	default:
		break;
	}
}

void el3_3c509b_device::id_command(u8 cmd)
{
	if ((m_status & ST_CMD_IN_PROGRESS) || eeprom_busy())
	{
		LOGID("id command %02x ignored, busy\n", cmd);
		return;
	}

	LOGID("id command %02x\n", cmd);

	if (cmd <= 0x7f)
	{
		m_id_state = ID_SEQ;
		m_id_lfsr = 0xff;
		m_id_pos = 0;
	}
	else if (cmd <= 0xbf)
	{
		// reading a word into the EEPROM data register takes 162 us (section 7.22)
		start_eeprom(EE_READ, cmd & 0x3f, attotime::from_usec(162));
	}
	else if (cmd <= 0xcf)
	{
		global_reset();
	}
	else if (cmd <= 0xd7)
	{
		m_id_tag = cmd & 0x07;
	}
	else if (cmd <= 0xdf)
	{
		if ((cmd & 0x07) != m_id_tag)
			m_id_state = ID_IDLE; // a card with a different tag goes back to waiting
	}
	else
	{
		if (cmd != 0xff)
			m_addr_config = (m_addr_config & ~0x1f) | (cmd & 0x1f);
		activate();
		m_id_state = ID_IDLE;
	}
}

void el3_3c509b_device::invalidate_latches()
{
	m_rd_latch_valid = false;
	m_wr_latch_valid = false;
}

u8 el3_3c509b_device::op_r(offs_t offset)
{
	if (!m_activated)
		return 0xff;
	u8 const reg = u8(offset);
	bool const side_effects = !machine().side_effects_disabled();

	// byte-wide registers bypass the word latch
	switch ((m_window << 4) | reg)
	{
	case 0x10:
	case 0x11:
	case 0x12:
	case 0x13:
		if (side_effects)
			invalidate_latches();
		return fifo_read_byte();

	case 0x1a:
		if (side_effects)
			invalidate_latches();
		return timer_value();

	case 0x1b:
		if (side_effects)
			invalidate_latches();
		// reading peeks the head; Overflow remains set until a write clears it
		return (m_tx_status_count ? m_tx_status_stack[0] : 0x00) |
				(m_tx_status_overflow ? TXS_OVERFLOW : 0x00);

	case 0x35:
		if (side_effects)
			invalidate_latches();
		return 0x00; // ROM Control: no boot ROM fitted

	default:
		break;
	}

	if ((m_window == 6) && (reg <= 0x08))
	{
		if (side_effects)
			invalidate_latches();
		u8 const v = m_stat_byte[reg];
		if (side_effects)
		{
			m_stat_byte[reg] = 0;
			stats_full_recheck();
		}
		return v;
	}

	if (side_effects)
		LOGIO("read w%u reg=%02x\n", m_window, reg);

	if (!(reg & 1))
	{
		u16 const word = reg_read(reg);
		if (side_effects)
		{
			m_rd_latch_valid = true;
			m_rd_latch_off = reg;
			m_rd_latch_hi = u8(word >> 8);
		}
		return u8(word);
	}

	u8 const even = reg & ~1;
	if (side_effects && m_rd_latch_valid && (m_rd_latch_off == even))
	{
		m_rd_latch_valid = false;
		return m_rd_latch_hi;
	}
	return u8(reg_read(even) >> 8);
}

void el3_3c509b_device::op_w(offs_t offset, u8 data)
{
	if (!m_activated)
		return;
	u8 const reg = u8(offset);

	// a write ends any word read in progress
	m_rd_latch_valid = false;

	switch ((m_window << 4) | reg)
	{
	case 0x10:
	case 0x11:
	case 0x12:
	case 0x13:
		invalidate_latches();
		fifo_write_byte(data);
		return;

	case 0x1a:
	case 0x35:
		invalidate_latches();
		return;

	case 0x1b:
		invalidate_latches();
		pop_tx_status();
		return;

	default:
		break;
	}

	LOGIO("write w%u reg=%02x data=%02x\n", m_window, reg, data);

	if (!(reg & 1))
	{
		m_wr_latch_valid = true;
		m_wr_latch_off = reg;
		m_wr_latch_lo = data;
		return;
	}

	u8 const even = reg & ~1;
	u8 lo = 0;
	if (m_wr_latch_valid && (m_wr_latch_off == even))
		lo = m_wr_latch_lo;
	m_wr_latch_valid = false;

	u16 const word = lo | (u16(data) << 8);
	if (even == 0x0e)
		do_command(word);
	else
		reg_write(even, word);
}

u16 el3_3c509b_device::tx_used_bytes() const
{
	// include queued entries, the frame on the wire, and PIO-staged data
	u32 const used = u32(m_txq_used) + m_tx_fill;
	return u16(std::min<u32>(used, SRAM_PARTITION_BYTES));
}

bool el3_3c509b_device::rx_fifo_full() const
{
	// reserve space for one minimum frame and one descriptor (section 6.31)
	return (m_rx_count >= RX_SLOTS) || ((SRAM_PARTITION_BYTES - m_rxq_used) < 64);
}

u16 el3_3c509b_device::reg_read(u8 reg)
{
	if (reg == 0x0e)
		return masked_status() | (u16(m_window) << 13);

	switch (m_window)
	{
	case 0:
		switch (reg)
		{
		case 0x00: return m_eeprom[0x07];
		case 0x02: return m_eeprom[0x03];
		case 0x04: return m_config_control;
		case 0x06: return m_addr_config;
		case 0x08: return m_resource_config;
		case 0x0a: return eeprom_busy() ? 0x8000 : 0x0000; // EBY
		case 0x0c: return m_eeprom_data;
		}
		break;

	case 1:
		switch (reg)
		{
		case 0x08:
		{
			if (m_rx_count == 0)
				return 0x8000; // incomplete
			// RX Bytes continues negative into padding as 11-bit two's complement (section 6.18)
			s32 const remaining = s32(m_rx_len[m_rx_head]) - s32(m_rx_cursor);
			return (m_rx_status[m_rx_head] & 0xf800) | (u16(remaining) & 0x07ff);
		}
		case 0x0c:
			// TX Free, rounded down to a DWORD (Window 1 semantics)
			return (SRAM_PARTITION_BYTES - tx_used_bytes()) & ~u16(3);
		}
		break;

	case 2:
		switch (reg)
		{
		case 0x00:
		case 0x02:
		case 0x04: return get_u16le(&m_station[reg]);
		case 0x06: return 0x0000; // station address mask, unused
		}
		break;

	case 3:
		switch (reg)
		{
		case 0x00: return u16(m_internal_config);
		case 0x02: return u16(m_internal_config >> 16);
		case 0x0a: return SRAM_PARTITION_BYTES - m_rxq_used; // RX Free, exact byte count
		case 0x0c: return SRAM_PARTITION_BYTES - tx_used_bytes(); // TX Free, exact byte count
		}
		break;

	case 4:
		switch (reg)
		{
		case 0x04:
		{
			// RX Underrun and TX Overrun are sticky; other bits are derived
			u16 v = m_fifo_diag & FD_STICKY;
			if (m_rx_receiving)
				v |= FD_RX_RECEIVING;
			if (rx_fifo_full())
				v |= FD_RX_OVERRUN;
			return v;
		}
		case 0x06:
		{
			// bits 15..12 select loopback; bits 11..7 report state; bits 5..1 report revision 2
			u16 v = (m_net_diag & 0xf000) | (2 << 1);
			if (m_tx_enabled)
				v |= 0x0800; // TX enabled
			if (m_rx_enabled)
				v |= 0x0400; // RX enabled
			if (m_tx_pending)
				v |= 0x0200; // TX transmitting
			if (m_tx_reset_required)
				v |= 0x0100; // jabber/underrun: TX Reset required
			if (m_stats_enabled)
				v |= 0x0080; // statistics enabled
			return v;
		}
		case 0x08: return 0;
		case 0x0a:
		{
			// link beat requires TPO, the host enable bit, and a network backend
			u16 v = 0x2000;
			if (tpo_selected())
				v |= 0x8000;
			v |= m_media_status & 0x00cc;
			if (tpo_selected() && BIT(m_media_status, 7) && has_net_device())
				v |= 0x0800;
			return v;
		}
		}
		break;

	case 5:
		switch (reg)
		{
		case 0x00: return m_tx_start_thresh;
		case 0x02: return m_tx_avail_thresh;
		case 0x06: return m_rx_early_thresh;
		case 0x08: return m_rx_filter;
		case 0x0a: return m_int_mask;
		case 0x0c: return m_read_zero_mask;
		}
		break;

	case 6:
		switch (reg)
		{
		case 0x0a: return read_stat_word(m_stat_rx_bytes);
		case 0x0c: return read_stat_word(m_stat_tx_bytes);
		}
		break;
	}

	return 0xffff;
}

void el3_3c509b_device::reg_write(u8 reg, u16 data)
{
	switch (m_window)
	{
	case 0:
		switch (reg)
		{
		case 0x04:
			m_config_control = (m_config_control & ~0x0001) | (data & 0x0001); // only ENA is writable
			update_irq();
			if (BIT(data, 2))
				global_reset(); // RST: not stored, triggers AUTOINIT
			break;
		case 0x06:
			m_addr_config = data;
			if ((data & 0x1f) == 0x1f)
				deactivate();
			break;
		case 0x08:
			// the interrupt moves to the newly selected line
			release_irq();
			m_resource_config = data;
			m_irq = BIT(data, 12, 4);
			update_irq();
			break;
		case 0x0a:
			eeprom_command(data);
			break;
		case 0x0c:
			if (!eeprom_busy())
				m_eeprom_data = data;
			break;
		}
		break;

	case 2:
		switch (reg)
		{
		case 0x00:
		case 0x02:
		case 0x04:
			put_u16le(&m_station[reg], data);
			set_mac(m_station);
			break;
		}
		break;

	case 3:
		switch (reg)
		{
		case 0x00: m_internal_config = (m_internal_config & 0xffff0000) | data; break;
		case 0x02: m_internal_config = (m_internal_config & 0x0000ffff) | (u32(data) << 16); break;
		}
		break;

	case 4:
		switch (reg)
		{
		case 0x04:
			break; // FIFO Diagnostic: only the (B-revision reserved) BIST bits are writable
		case 0x06:
			// only loopback-select bits 15..12 are writable
			m_net_diag = data & 0xf000;
			// external loopback (bit 15) leaves the transceiver on the network
			set_loopback((data & 0x7000) != 0);
			break;
		case 0x0a:
			// writable: link beat, jabber, SQE statistics and CRC strip controls
			m_media_status = (m_media_status & ~0x00cc) | (data & 0x00cc);
			break;
		}
		break;

	default:
		break;
	}
}

void el3_3c509b_device::eeprom_command(u16 cmd)
{
	if (eeprom_busy())
		return;

	u8 const addr = cmd & 0x3f;

	// command durations are from section 7.22
	if ((cmd & 0xc0) == 0x80)
		start_eeprom(EE_READ, addr, attotime::from_usec(162));
	else if ((cmd & 0xc0) == 0x40)
		start_eeprom(EE_WRITE, addr, attotime::from_msec(11));
	else if ((cmd & 0xc0) == 0xc0)
		start_eeprom(EE_ERASE, addr, attotime::from_msec(11));
	else
	{
		switch (cmd & 0x30)
		{
		case 0x00: start_eeprom(EE_EWDS, 0, attotime::from_usec(60)); break;
		case 0x20: start_eeprom(EE_ERASE_ALL, 0, attotime::from_msec(11)); break;
		case 0x30: start_eeprom(EE_EWEN, 0, attotime::from_usec(60)); break;
		default: break; // write-all: not implemented, no driver depends on it
		}
	}
}

void el3_3c509b_device::do_command(u16 cmd)
{
	if (m_status & ST_CMD_IN_PROGRESS)
	{
		LOGCMD("command %04x ignored, CIP busy\n", cmd);
		return;
	}

	u8 const code = u8(cmd >> 11);
	u16 const param = cmd & 0x07ff;

	LOGCMD("command %u param=%03x\n", code, param);

	switch (code)
	{
	case CMD_GLOBAL_RESET:
		global_reset();
		return;
	case CMD_RX_DISCARD:
		if (m_rx_count == 0)
			return;
		// the packet goes at once, CIP covers the time the FIFO takes to skip it
		rx_discard();
		start_cip(OP_RX_DISCARD, attotime::from_usec(5));
		return;
	case CMD_RX_RESET:
		// apply RX state changes when the CIP interval ends
		start_cip(OP_RX_RESET, attotime::from_usec(10));
		return;
	case CMD_TX_RESET:
		start_cip(OP_TX_RESET, attotime::from_usec(10));
		return;
	case CMD_SELECT_WINDOW:
		m_window = param & 0x07;
		break;
	case CMD_START_COAX:
	case CMD_STOP_COAX:
		break; // TPO card: no coax transceiver
	case CMD_RX_DISABLE:
		m_rx_enabled = false;
		break;
	case CMD_RX_ENABLE:
		m_rx_enabled = true;
		break;
	case CMD_TX_ENABLE:
		// jabber and underrun require TX Reset before TX Enable (section 6.19)
		if (m_tx_reset_required)
		{
			LOGCMD("TxEnable refused, TX Reset required after jabber/underrun\n");
			break;
		}
		m_tx_enabled = true;
		tx_kick(); // resume any entries queued before a TxDisable
		break;
	case CMD_TX_DISABLE:
		m_tx_enabled = false;
		break;
	case CMD_FAKE_INTR:
		m_status |= ST_INT_REQUESTED;
		// FakeIntr starts the Window 1 Timer even when interrupts are masked (section 6.22)
		timer_restart();
		break;
	case CMD_ACK_INTR:
		m_status &= ~(param & ST_ACK_MASK);
		if (param & ST_TX_AVAILABLE)
		{
			// acknowledging TX Available disables its threshold (section 6.8)
			m_tx_avail_thresh = THRESH_DISABLED;
		}
		// the line drops with the latch and rises again if a source is still pending
		if (param & ST_INT_LATCH)
			release_irq();
		break;
	case CMD_SET_INTR_ENB:
		m_int_mask = param;
		break;
	case CMD_SET_STATUS_ENB:
		m_read_zero_mask = param;
		break;
	case CMD_SET_RX_FILTER:
		m_rx_filter = param & 0x0f;
		break;
	case CMD_SET_RX_THRESH:
		m_rx_early_thresh = param & 0x07fc;
		break;
	case CMD_SET_TX_THRESH:
		m_tx_avail_thresh = param & 0x07fc;
		// a driver may poll for TX Available before it has transmitted anything
		update_tx_available();
		break;
	case CMD_SET_TX_START:
		m_tx_start_thresh = param & 0x07fc;
		break;
	case CMD_STATS_ENABLE:
		m_stats_enabled = true;
		break;
	case CMD_STATS_DISABLE:
		m_stats_enabled = false;
		break;
	default:
		break;
	}

	// commands without published timing complete at once
	update_irq();
}

void el3_3c509b_device::fifo_write_byte(u8 data)
{
	// FIFO data is accepted while the transmitter is disabled (section 6.19)
	if ((u32(m_txq_used) + m_tx_fill) < SRAM_PARTITION_BYTES)
	{
		tx_ram(u32(m_txq_head) + m_txq_used + m_tx_fill) = data;
	}
	else if (!(m_tx_error & TXS_UNDERRUN))
	{
		// writing past TX Free is a TX overrun and requires TX Reset
		m_tx_error |= TXS_UNDERRUN;
		m_tx_enabled = false;
		m_tx_reset_required = true;
		adapter_failure(FD_TX_OVERRUN);
	}

	// the preamble is a length and flags word followed by a reserved word
	if (m_tx_fill == 0)
		m_tx_len = data;
	else if (m_tx_fill == 1)
		m_tx_len |= u16(data) << 8;

	// keep counting so that an overrun packet still reaches its end
	m_tx_fill++;

	if (m_tx_fill == 4)
	{
		// the packet data is padded to a doubleword boundary
		u16 const len = m_tx_len & 0x07ff;
		m_tx_expected = 4 + ((len + 3) & ~u16(3));
		if (len > 1514)
		{
			// oversize packets report jabber and require TX Reset
			m_tx_error |= TXS_JABBER;
			m_tx_enabled = false;
			m_tx_reset_required = true;
		}
	}

	if (m_tx_expected && (m_tx_fill >= m_tx_expected))
	{
		if (m_tx_error)
		{
			// errors are reported whether or not completion status was requested
			LOGNET("tx aborted, error=%02x\n", m_tx_error);
			push_tx_status(TXS_COMPLETE | (BIT(m_tx_len, 15) ? TXS_INT_REQ : 0) | m_tx_error);
			m_tx_error = 0;
		}
		else
		{
			m_txq_used += m_tx_fill;
		}

		m_tx_fill = 0;
		m_tx_len = 0;
		m_tx_expected = 0;
		tx_kick();
	}
}

void el3_3c509b_device::tx_kick()
{
	if (m_tx_pending || !m_tx_enabled || (m_txq_used < 4))
		return;

	u16 const len_word = tx_ram(m_txq_head) | (u16(tx_ram(m_txq_head + 1)) << 8);
	u16 const len = len_word & 0x07ff;
	bool const notify = BIT(len_word, 15);

	u8 frame[2048];
	u16 const frame_len = std::max<u16>(len, 60);
	for (u16 i = 0; i < len; i++)
		frame[i] = tx_ram(u32(m_txq_head) + 4 + i);
	std::fill(frame + len, frame + frame_len, u8(0x00));

	LOGNET("tx launch len=%u (padded=%u) notify=%d queued=%u\n", len, frame_len, notify, m_txq_used);

	m_tx_pending = true;
	m_tx_pending_len = frame_len;
	m_tx_pending_notify = notify;
	send(frame, frame_len);
}

TIMER_CALLBACK_MEMBER(el3_3c509b_device::txkick_timer_done)
{
	tx_kick();
}

void el3_3c509b_device::send_complete_cb(int)
{
	if (!m_tx_pending)
		return;
	m_tx_pending = false;

	// pop the transmitted entry from the TX queue ring
	u16 const len_word = tx_ram(m_txq_head) | (u16(tx_ram(m_txq_head + 1)) << 8);
	u16 const entry = 4 + (((len_word & 0x07ff) + 3) & ~u16(3));
	u16 const pop = std::min<u16>(entry, m_txq_used);
	m_txq_head = (m_txq_head + pop) % SRAM_PARTITION_BYTES;
	m_txq_used -= pop;

	// successful completion is reported only when requested in the preamble (section 6.19)
	if (m_tx_pending_notify)
		push_tx_status(TXS_COMPLETE | TXS_INT_REQ);

	bump_stat(6); // frames transmitted OK
	bump_stat_word(m_stat_tx_bytes, m_tx_pending_len);

	update_tx_available();
	update_irq();

	// standard 10 Mbps interframe gap: 96 bit times
	if (m_txq_used)
		m_txkick_timer->adjust(attotime::from_nsec(9600));
}

void el3_3c509b_device::push_tx_status(u8 status)
{
	if (m_tx_status_count < TX_STATUS_DEPTH)
		m_tx_status_stack[m_tx_status_count++] = status;

	if (m_tx_status_count >= TX_STATUS_DEPTH)
	{
		// a full stack disables the transmitter until an entry is popped (section 6.18)
		m_tx_status_overflow = true;
		m_tx_enabled = false;
	}

	m_status |= ST_TX_COMPLETE;
	update_irq();
}

void el3_3c509b_device::pop_tx_status()
{
	// TX Status: a write pops exactly one (already-read) head entry
	if (m_tx_status_count == 0)
		return;

	m_tx_status_count--;
	std::copy_n(&m_tx_status_stack[1], m_tx_status_count, &m_tx_status_stack[0]);
	if (m_tx_status_count == 0)
		m_status &= ~ST_TX_COMPLETE;

	if (m_tx_status_overflow)
	{
		// re-enable unless jabber or underrun still requires TX Reset
		m_tx_status_overflow = false;
		if (!m_tx_reset_required)
		{
			m_tx_enabled = true;
			tx_kick();
		}
	}

	update_irq();
}

void el3_3c509b_device::tx_reset()
{
	// abort transmission and restore TX FIFO and thresholds (section 6.7)
	m_tx_enabled = false;
	m_tx_fill = 0;
	m_tx_len = 0;
	m_tx_expected = 0;
	m_tx_error = 0;
	m_txq_head = 0;
	m_txq_used = 0;
	cancel_send();
	m_txkick_timer->reset();
	m_tx_pending = false;
	m_tx_pending_len = 0;
	m_tx_pending_notify = false;
	m_tx_reset_required = false;
	m_tx_status_overflow = false;
	m_tx_status_count = 0;
	m_tx_avail_thresh = THRESH_DISABLED;
	m_tx_start_thresh = THRESH_DISABLED;
	m_status &= ~(ST_TX_COMPLETE | ST_TX_AVAILABLE);

	m_fifo_diag &= ~FD_TX_OVERRUN;
	if (!(m_fifo_diag & FD_STICKY))
		m_status &= ~ST_ADAPTER_FAILURE;

	LOGCMD("tx reset complete\n");
}

void el3_3c509b_device::update_tx_available()
{
	// TX Available remains latched until acknowledged
	if (m_tx_avail_thresh > MAX_PACKET_BYTES)
		return; // threshold disabled
	u16 const free = (SRAM_PARTITION_BYTES - tx_used_bytes()) & ~u16(3);
	if (free > m_tx_avail_thresh)
	{
		m_status |= ST_TX_AVAILABLE;
		update_irq();
	}
}

void el3_3c509b_device::bump_stat(u8 index)
{
	if (!m_stats_enabled)
		return;
	if (m_stat_byte[index] != 0xff)
		m_stat_byte[index]++;
	// Statistics Full asserts when a counter reaches half its range (section 6.15)
	if (m_stat_byte[index] >= 0x80)
	{
		m_status |= ST_STATS_FULL;
		update_irq();
	}
}

void el3_3c509b_device::bump_stat_word(u16 &counter, u16 amount)
{
	if (!m_stats_enabled)
		return;
	u32 const total = u32(counter) + amount;
	counter = u16(std::min<u32>(total, 0xffff));
	if (counter >= 0x8000)
	{
		m_status |= ST_STATS_FULL;
		update_irq();
	}
}

u16 el3_3c509b_device::read_stat_word(u16 &counter)
{
	u16 const value = counter;
	if (!machine().side_effects_disabled())
	{
		counter = 0;
		stats_full_recheck();
	}
	return value;
}

void el3_3c509b_device::stats_full_recheck()
{
	// Statistics Full clears after all counters below the threshold are read
	if (!(m_status & ST_STATS_FULL))
		return;
	for (u8 v : m_stat_byte)
		if (v >= 0x80)
			return;
	if ((m_stat_tx_bytes >= 0x8000) || (m_stat_rx_bytes >= 0x8000))
		return;
	m_status &= ~ST_STATS_FULL;
	update_irq();
}

void el3_3c509b_device::adapter_failure(u16 diag_bit)
{
	// Adapter Failure remains set until the corresponding reset (section 6.14)
	m_fifo_diag |= diag_bit;
	m_status |= ST_ADAPTER_FAILURE;
	update_irq();
}

u8 el3_3c509b_device::fifo_read_byte()
{
	if (m_rx_count == 0)
	{
		// reading unavailable data reports RX underrun
		if (!machine().side_effects_disabled())
			adapter_failure(FD_RX_UNDERRUN);
		return 0x00;
	}

	u16 const slot = m_rx_head;
	u16 const len = m_rx_len[slot];
	// padding reads as zero; only RX_DISCARD advances the packet ring
	u16 const padded = (len + 3) & ~u16(3);
	if (m_rx_cursor >= padded)
	{
		if (!machine().side_effects_disabled())
			adapter_failure(FD_RX_UNDERRUN);
		return 0x00;
	}

	u8 const v = (m_rx_cursor < len) ? rx_ram(u32(m_rxq_head) + m_rx_cursor) : 0x00;
	if (!machine().side_effects_disabled())
		m_rx_cursor++;
	return v;
}

void el3_3c509b_device::rx_discard()
{
	if (m_rx_count == 0)
		return;

	u16 const padded = (m_rx_len[m_rx_head] + 3) & ~u16(3);
	m_rxq_head = u16((u32(m_rxq_head) + padded) % SRAM_PARTITION_BYTES);
	m_rxq_used -= std::min<u16>(padded, m_rxq_used);

	m_rx_head = (m_rx_head + 1) % RX_SLOTS;
	m_rx_count--;
	m_rx_cursor = 0;

	if (m_rx_count == 0)
		m_status &= ~ST_RX_COMPLETE;
	else
		m_status |= ST_RX_COMPLETE; // next packet is now visible as head

	update_irq();
}

void el3_3c509b_device::rx_reset()
{
	// abort reception and restore RX FIFO, filter and threshold (section 6.6)
	m_rx_enabled = false;
	m_rx_filter = 0;
	m_rx_early_thresh = THRESH_DISABLED;
	m_rxq_head = 0;
	m_rxq_used = 0;
	m_rx_head = 0;
	m_rx_count = 0;
	m_rx_cursor = 0;
	cancel_receive();
	m_rx_receiving = false;
	m_rx_stage_len = 0;
	m_status &= ~(ST_RX_COMPLETE | ST_RX_EARLY);

	m_fifo_diag &= ~FD_RX_UNDERRUN;
	if (!(m_fifo_diag & FD_STICKY))
		m_status &= ~ST_ADAPTER_FAILURE;

	LOGCMD("rx reset complete\n");
}

bool el3_3c509b_device::accept_filter(u8 const *buf) const
{
	if (m_rx_filter & RXF_PROMISC)
		return true;

	if (std::all_of(buf, buf + 6, [] (u8 byte) { return byte == 0xff; }))
		return (m_rx_filter & (RXF_BROADCAST | RXF_GROUP)) != 0; // group also accepts broadcast

	if (buf[0] & 0x01)
		return (m_rx_filter & RXF_GROUP) != 0;

	if (m_rx_filter & RXF_INDIVIDUAL)
		return std::equal(buf, buf + 6, m_station);

	return false;
}

int el3_3c509b_device::recv_start_cb(u8 *buf, int length)
{
	if (!m_activated || !m_rx_enabled || m_rx_receiving || (length < 6))
		return 0;
	if (!accept_filter(buf))
		return 0;

	// frames from the network end with the FCS, internal loopback has none
	int const wire_length = m_loopback_control ? length : (length - 4);
	bool const strip_fcs = !BIT(m_media_status, 2);

	// oversize frames are truncated at 1,792 bytes (section 6.17)
	u16 const keep = u16(std::min(strip_fcs ? wire_length : length, int(MAX_PACKET_BYTES)));
	u16 const padded = (keep + 3) & ~u16(3);
	if ((m_rx_count >= RX_SLOTS) ||
			((u32(m_rxq_used) + padded) > SRAM_PARTITION_BYTES))
	{
		bump_stat(5); // RX overruns
		// FIFO Diagnostic reports RX Overrun while the partition is full
		return 0;
	}

	// the packet only becomes visible to the host once it has been received
	u32 const tail = u32(m_rxq_head) + m_rxq_used;
	for (u16 i = 0; i < padded; i++)
		rx_ram(tail + i) = (i < keep) ? buf[i] : 0x00;
	m_rx_stage_len = keep;

	u16 status = keep & 0x07ff;
	if (wire_length < 60)
		status |= 0x5800; // Error + Runt Packet Error
	else if (wire_length > 1514)
		status |= 0x4800; // Error + Oversize Packet Error
	m_rx_stage_status = status;

	m_rx_receiving = true;

	// RX Early fires when the in-flight byte count passes its threshold
	if ((m_rx_early_thresh <= MAX_PACKET_BYTES) && (keep > m_rx_early_thresh))
	{
		m_status |= ST_RX_EARLY;
		update_irq();
	}

	LOGNET("rx staged len=%d\n", length);
	return length;
}

void el3_3c509b_device::recv_complete_cb(int result)
{
	m_rx_receiving = false;

	if ((result <= 0) || !m_rx_enabled)
		return;

	u16 const slot = (m_rx_head + m_rx_count) % RX_SLOTS;
	m_rxq_used += (m_rx_stage_len + 3) & ~u16(3);

	m_rx_len[slot] = m_rx_stage_len;
	m_rx_status[slot] = m_rx_stage_status;
	m_rx_count++;
	m_rx_stage_len = 0;

	bump_stat(7); // frames received OK
	bump_stat_word(m_stat_rx_bytes, m_rx_len[slot]);

	// RX Complete masks RX Early (section 6.10)
	m_status |= ST_RX_COMPLETE;
	m_status &= ~ST_RX_EARLY;

	update_irq();

	LOGNET("rx committed len=%u slot=%u\n", m_rx_len[slot], slot);
}

INPUT_PORTS_START(3c509b)
	PORT_START("CONFIG")
	PORT_CONFNAME(0x1f, 0x10, "I/O Base Address")
	PORT_CONFSETTING(0x00, "0x200")
	PORT_CONFSETTING(0x01, "0x210")
	PORT_CONFSETTING(0x02, "0x220")
	PORT_CONFSETTING(0x03, "0x230")
	PORT_CONFSETTING(0x04, "0x240")
	PORT_CONFSETTING(0x05, "0x250")
	PORT_CONFSETTING(0x06, "0x260")
	PORT_CONFSETTING(0x07, "0x270")
	PORT_CONFSETTING(0x08, "0x280")
	PORT_CONFSETTING(0x09, "0x290")
	PORT_CONFSETTING(0x0a, "0x2A0")
	PORT_CONFSETTING(0x0b, "0x2B0")
	PORT_CONFSETTING(0x0c, "0x2C0")
	PORT_CONFSETTING(0x0d, "0x2D0")
	PORT_CONFSETTING(0x0e, "0x2E0")
	PORT_CONFSETTING(0x0f, "0x2F0")
	PORT_CONFSETTING(0x10, "0x300")
	PORT_CONFSETTING(0x11, "0x310")
	PORT_CONFSETTING(0x12, "0x320")
	PORT_CONFSETTING(0x13, "0x330")
	PORT_CONFSETTING(0x14, "0x340")
	PORT_CONFSETTING(0x15, "0x350")
	PORT_CONFSETTING(0x16, "0x360")
	PORT_CONFSETTING(0x17, "0x370")
	PORT_CONFSETTING(0x18, "0x380")
	PORT_CONFSETTING(0x19, "0x390")
	PORT_CONFSETTING(0x1a, "0x3A0")
	PORT_CONFSETTING(0x1b, "0x3B0")
	PORT_CONFSETTING(0x1c, "0x3C0")
	PORT_CONFSETTING(0x1d, "0x3D0")
	PORT_CONFSETTING(0x1e, "0x3E0")
	PORT_CONFNAME(0x60, 0x00, "Interrupt")
	PORT_CONFSETTING(0x00, "IRQ3")
	PORT_CONFSETTING(0x20, "IRQ5")
	PORT_CONFSETTING(0x40, "IRQ7")
	PORT_CONFSETTING(0x60, "IRQ2/9")
	PORT_CONFNAME(0x80, 0x00, "Activation")
	PORT_CONFSETTING(0x00, "ID sequence")
	PORT_CONFSETTING(0x80, "Automatic at reset")
INPUT_PORTS_END

ioport_constructor el3_3c509b_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(3c509b);
}

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(EL3_3C509B, device_isa8_card_interface, el3_3c509b_device, "el3_3c509b", "3Com EtherLink III 3C509B-TPO Network Adapter")
