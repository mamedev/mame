// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Oliver Lehmann
/***************************************************************************

    P8000 (VEB Elektro-Apparate-Werke Berlin-Treptow, GDR)

    Author of the current driver: Oliver Lehmann <lehmann@ans-netz.de>
    Original skeleton: 09/2009 Fabio Priuli, based on Matt Knoth's emulator.
    P8000emu (http://knothusa.net/Home.php) has been a great source of info.
    Other info from
      * https://www.pofo.de/P8000/ (hardware manual "Hardwarehandbuch" and the
        other books, schematics of the 8 bit board P8000/8.1, Ms 889 254-2,
        with parts list and layout)
    How to start and use the machines in MAME, and where to find the disks:
      * https://www.pofo.de/P8000/mame.php

    Machines
      * p8000  : 8 bit board (U880 = Z80) with monitor MON8 3.1 "NUR8BIT"
                   (separate EPROMs, no attempt to start a 16 bit board)
      * p8000_16 : 8 bit board plus 16 bit board (U8001 = Z8001, three
                   U8010 = Z8010 MMUs, monitor MON16).  The boards are coupled
                   through PIOs (see the "coupling" section below); the Winchester
                   disk controller (p8k_wdc) hangs on PIO2 of the 16 bit board and
                   the quartz clock module U130 (p8k_u130) sits in the 16 bit
                   board's I/O space.
                   Operating systems: OS/M (a CP/M clone) and UDOS (a Z80-RIO
                   clone) run on the 8 bit board; WEGA (a Zilog ZEUS clone,
                   System III UNIX) runs on the 16 bit board only.

    Emulated board revisions (P8000 Hardwarehandbuch, version marking "V: ...")
      * 8 bit board:  Index 3 ("V: x3xx", monitor MON8 3.1). Chapter 4 of the
                      hardware manual.  The memory control (chapter 3.3 / 4.3)
                      is identical on Index 1 ("V: x1xx").
      * 16 bit board: Index 4 ("V: 4xxx", monitor MON16 3.1). Chapter 7 of the
                      hardware manual.  An 8 bit board Index >= 3 may only be
                      coupled with a 16 bit board Index >= 4.
      The hardware manual (chapter 6) lists the SBR register (FFC9) only for
      the Index 0 (development, "GLE") board.  It is nevertheless kept as a
      plain read/write register: MON16 3.1 tests it unconditionally in its
      hardware test (error 84 if the read back differs, no check of the board
      index), later test steps load it, and WEGA writes it.

    P8000 8 bit board memory layout (hardware manual 3.3 / 4.3)
      * three memory banks, each switched in steps of 4K:
          EPROM (8 KiB, 2 x 2732, repeating), SRAM (2 KiB, A11 not decoded so
          it appears twice in the selected 4K window), DRAM (64 KiB).
      * the selection is stored in the write-only address port ADP
        (16 words x 4 bit, addressed by A12..A15), written with OUT (C),r
        to I/O 00H; register B holds the address of the 4K slice and r the
        control word: 0 = nothing selected, 1 = EPROM, 2 = SRAM, 4 = DRAM.
      * after reset the reset flip-flop RFF is set: only the EPROM is active
        and the ADP is blocked.  A dummy IN/OUT to RES_RFF (I/O 04H) releases
        the ADP (once after reset).

    8 bit board I/O decoding and clocks (schematic sheet 1, two 74138)
      * 00-1F: ADP (00), RES_RFF (04), CTC0 (08), PIO0 (0C), latch L1 (10) and
               L2 (14) towards the 16 bit board, PIO1 (18), PIO2 (1C)
      * 20-3F: FDC (20), SIO0 (24), SIO1 (28), CTC1 (2C), three spare enables
               RES1-3 (30, 34, 38), DMA (3C)
      * Clocks: 16 MHz quartz (CPU 4 MHz, FDC), 9.832 MHz quartz (parts list
        "MQ 02-9832,0k") divided by eight (7493, manual 3.3 baud rate generator)
        = 1.229 MHz trigger input of the baud rate CTC channels.
        CTC1 channels 0-2 and CTC0 channel 0 each drive a divide by two
        flip-flop that clocks one SIO channel (SIO0 A/B, SIO1 A, SIO1 B).
      * Interrupt priority chain: DMA, PIO2, CTC0, SIO0, SIO1, PIO0 (coupling),
        PIO1 (X3 parallel port), CTC1.
      * Floppy controller (i8272a, external data separator, DMA driven),
        PIO2 pin assignment as used by the firmware (FDINIT.S):
        - port A 0-3 motor on /LCK0-3 (drives 0 and 1 are modelled)
        - A4 clock T: 1 = 4 MHz / 250 kbit/s (5.25"), 0 = 8 MHz / 500 kbit/s (8")
        - A5 head load (no effect, the drives have no head load solenoid)
        - A6 TC, ORed with the inverted DMA interrupt (gates 1D2/7D4)
        - A7 input RESI: high after power-on reset, low after operator reset
          (manual 3.2.2); the monitor takes the warm start path on low.  The
          "Hardware Test" DIP switch stands in for it.
        - port B 0-3 select /DS0-3 (the FDC US lines decide here, the drive
          select is not modelled separately), B4 input FDC INT (also reaches
          the CPU through the DMA chain buffer 2D3), B5/B6 write
          precompensation (not modelled), B7 reset FDC (RFDC)
        Drives 2 and 3 and 8" drives are not present.

    16 bit board memory: 16 KiB EPROM (0000-3FFF) and 2 KiB static RAM
    (4000-47FF, mirrored up to 5FFF) of segment 0 while the on-board memory is
    active, translated by the three MMUs (code, data, stack); the main memory
    (1 MiB by default, up to 8 MiB with -ram) starts at 8000.

    Console and boot
      * The console is serial channel tty1 (SIO0 channel B, labelled CONSOLE on
        the 8 bit board).  Slot "rs232" holds the ADM-31 terminal by default
        ("-rs232 terminal" selects the generic terminal, "-rs232 null_modem"
        with "-bitb" socket connects a host program).  tty0 is the modem channel;
        tty2 and tty3 are further serial ports (slots "tty0", "tty2", "tty3").
        The 16 bit board adds tty4-tty7 (slots "tty4", "u_rs232" = tty5,
        "tty6", "tty7").
      * Power on: the 8 bit monitor MON8 runs its self test (only after a
        power-on reset: PIO2 port A bit 7 = 1, see the DSW input), prints
        "Press RETURN" and then the prompt ">".  RETURN boots the floppy disk
        (on p8000_16 the boot floppy starts the 16 bit side; on p8000 a UDOS
        system floppy runs on the Z80 alone).
      * p8000_16 : the 16 bit software monitor asks "Press NMI"; the NMI key
        (Pause) starts the 16 bit hardware check, after which the system boots
        (WEGA from the Winchester disk).  All input must be in uppercase.
      * The terminal takes every key while the keyboard is active (F3 is its
        VIDEO key, not the emulator reset); the RESET button of the computer is
        mapped to Ctrl+Pause.

    Memory size (16 bit board)
      * MAME's standard RAM option sets the main memory of the memory cards:
        "-ram 1m" (default), 2m, 4m or 8m.  The monitor reports it as
        "MAXSEG=<xx>", the number of the highest 64 KiB segment: 1m = 0F,
        4m = 3F, 8m = 7E.  WEGA reports the rest as "user memory size".
      * 8 MiB is the maximum.  The segmented Z8001 names 128 segments (7 bit
        segment number) of 64 KiB, i.e. 8 MiB, and the Z8010 MMUs deliver 24
        physical address bits (16 MiB).  16 MiB was tried: the WEGA kernel hangs
        in the memory sizing loop of main() (it writes 0x19 to each 256 byte
        click and stops at the first one that does not read back).
      * The last segment (127, physical 7F0000-7FFFFF) is not populated, also
        with 8 MiB.  The 16 MiB memory card leaves it out too ("8 MB minus
        64 KB can be used").  Test step 70 of MON16 (p.test.s, "Test auf
        externen Speicher") walks the segments upwards from 0, writes the
        segment number to offsets 8000 and FFFE of each one, reads it back, and
        stops at the first segment where neither address reads back; the
        segment before it is the highest (MAX_SEGNR).  If every segment up to
        the end of the address range reads back, the segment number wraps
        around to the start and the scan never ends: the firmware hangs in its
        memory test.  The hole also ends the WEGA sizing loop.

    Installing WEGA 3.1 on an empty hard disk (software list "p8000_flop")
      * The image needs 1024 cylinders, 5 heads and 18 sectors of 512 bytes:
        "chdman createhd -o wega.chd -chs 1024,5,18 -ss 512".
      * The machine is started with the WEGA start floppy in the first drive
        and the second one empty.  Once sa.install is loaded (it asks for the
        date), the start floppy has to be taken out before the input file system
        fd(1,0) is confirmed; the installation floppies go into the second drive.
      * At "Press NMI" type " O U" instead: the hardware test fails on an
        unformatted disk.  Then "boot", and "ud(0,0)sa.format" (disk type 4),
        sa.verify, sa.mkfs and sa.install (root and usr) at "Boot :".
      * Console input at the WEGA login and in the shell needs 7E1.

****************************************************************************/

#include "emu.h"

#include "p8k_term.h"
#include "p8k_u130.h"
#include "p8k_wdc.h"

#include "bus/rs232/rs232.h"
#include "cpu/z80/z80.h"
#include "cpu/z8000/z8000.h"
#include "imagedev/floppy.h"
#include "machine/ram.h"
#include "machine/upd765.h"
#include "machine/z8010.h"
#include "machine/z80ctc.h"
#include "machine/z80daisy.h"
#include "machine/z80dma.h"
#include "machine/z80pio.h"
#include "machine/z80sio.h"

#include <algorithm>

//#define VERBOSE 1
#include "logmacro.h"


namespace {

class p8k_16_daisy_device : public device_t, public z80_daisy_chain_interface
{
public:
	p8k_16_daisy_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
	uint16_t viack_r()
	{
		device_z80daisy_interface *intf = daisy_get_irq_device();
		return intf ? intf->z80daisy_irq_ack() : 0;
	}
	int update_irq_state() { return daisy_update_irq_state(); }
	auto int_cb() { return m_int_cb.bind(); }
	void reti_w(uint8_t data)
	{
		if (data == 0x4d)
		{
			// writes of ED,4D emulate Z80 RETI, which changes the daisy chain
			// state and may expose a lower priority request: update the VI line
			daisy_call_reti_device();
			m_int_cb(CLEAR_LINE);
		}
	}

protected:
	virtual void device_start() override ATTR_COLD;

private:
	devcb_write_line m_int_cb;
};

// The DMA controller of the 8 bit board reads back one less than the number of
// bytes transferred (needed by the monitor's hardware self-test).
class p8k_dma_device : public ua858d_device
{
public:
	p8k_dma_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	virtual u16 byte_counter() const override;
};

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(P8K_16_DAISY, p8k_16_daisy_device, p8k_16_daisy_device, "p8k_16_daisy", "P8000 16-bit daisy chain device")
DEFINE_DEVICE_TYPE_PRIVATE(P8K_DMA, ua858d_device, p8k_dma_device, "p8k_dma", "P8000 DMA controller")

p8k_16_daisy_device::p8k_16_daisy_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, P8K_16_DAISY, tag, owner, clock)
	, z80_daisy_chain_interface(mconfig, *this)
	, m_int_cb(*this)
{
}

void p8k_16_daisy_device::device_start()
{
}

p8k_dma_device::p8k_dma_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: ua858d_device(mconfig, P8K_DMA, tag, owner, clock)
{
}

u16 p8k_dma_device::byte_counter() const
{
	return m_byte_counter - 1;
}


namespace {

class p8k_state : public driver_device
{
public:
	p8k_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_cpu16(*this, "cpu16")
		, m_daisy(*this, "p8k_16_daisy")
		, m_pio0(*this, "pio0")
		, m_pio2(*this, "pio2")
		, m_ctc(*this, "u_ctc%u", 0U)
		, m_sio(*this, { "u_sio0", "u_sio1", "sio", "sio1" })
		, m_ctc8(*this, "ctc%u", 0U)
		, m_pio1(*this, "pio1")
		, m_dma(*this, "dma")
		, m_u_pio0(*this, "u_pio0")
		, m_u_pio1(*this, "u_pio1")
		, m_u_pio2(*this, "u_pio2")
		, m_wdc(*this, "wdc")
		, m_u130(*this, "u130")
		, m_i8272(*this, "i8272")
		, m_floppy(*this, "i8272:%u", 0U)
		, m_reset_key(*this, "RESETKEY")
		, m_ramdev(*this, RAM_TAG)
		, m_local_ram(*this, "local_ram", 0x800, ENDIANNESS_BIG)
		, m_adp_view{{*this, "adp0"}, {*this, "adp1"}, {*this, "adp2"}, {*this, "adp3"}, {*this, "adp4"}, {*this, "adp5"}, {*this, "adp6"}, {*this, "adp7"}, {*this, "adp8"}, {*this, "adp9"}, {*this, "adp10"}, {*this, "adp11"}, {*this, "adp12"}, {*this, "adp13"}, {*this, "adp14"}, {*this, "adp15"}}
		, m_dram8(*this, "dram8", 0x10000, ENDIANNESS_LITTLE)
		, m_view_code(*this, "view_code")
		, m_view_data(*this, "view_data")
		, m_view_stck(*this, "view_stck")
		, m_mmu_code(*this, "mmu_code")
		, m_mmu_data(*this, "mmu_data")
		, m_mmu_stck(*this, "mmu_stck")
		, m_run_led(*this, "run16")
	{ }

	void p8k(machine_config &config);
	void p8k_16(machine_config &config);

	DECLARE_INPUT_CHANGED_MEMBER(nmi_button);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	void adp_w(offs_t offset, uint8_t data);
	uint8_t res_rff_r();
	void res_rff_w(uint8_t data);
	void release_adp();
	void adp_update(int slice);
	void install_memory8();

	void fdc_irq(int state);
	void fdc_motor_w(uint8_t data);
	void fdc_reset_w(uint8_t data);
	void p8k_dma_irq_w(int state);
	void p8k_16_daisy_interrupt(int state);
	void vi_deliver();
	TIMER_CALLBACK_MEMBER(vi_timer_cb);
	void pio2_w(offs_t offset, uint8_t data);

	// coupling of the two boards
	void pio0_w(offs_t offset, uint8_t data);
	void u_pio0_w(offs_t offset, uint8_t data);
	void p16b_w(uint8_t data);
	uint8_t coupling_pio0_b_r();
	void coupling_ardy0_w(int state);   // 16 bit PIO0 A ready: data for the 8 bit board
	void coupling_ardy1_w(int state);   // 16 bit PIO1 A ready: 16 bit side can take data
	void coupling_update_8bit() { m_pio0->port_b_write(coupling_pio0_b_r()); }
	void u8000_reset(bool held);
	uint8_t dma_io_r(offs_t offset);
	void dma_io_w(offs_t offset, uint8_t data);

	// 16-bit board, a copy of the System 8000 CPU-A board (see s8k_cpu.h)

	void addrmap_program(address_map &map) ATTR_COLD { map.unmap_value_low(); }
	void addrmap_data(address_map &map) ATTR_COLD { map.unmap_value_low(); }
	void addrmap_stack(address_map &map) ATTR_COLD { map.unmap_value_low(); }
	void addrmap_io(address_map &map) ATTR_COLD;
	void addrmap_sio(address_map &map) ATTR_COLD;

	z8010_device &select_mmu(offs_t offset, bool code);

	bool translate_addr(int spacenum, bool write, offs_t &offset);
	bool ram_hole(offs_t offset) const;
	uint16_t ram16_r(offs_t offset);
	void ram16_w(offs_t offset, uint16_t data, uint16_t mask);
	uint16_t ram_r(address_space &space, offs_t offset, uint16_t mask);
	void ram_w(address_space &space, offs_t offset, uint16_t data, uint16_t mask);

	uint16_t nmiack_r();
	uint16_t segtack_r();
	uint16_t viack_r();
	uint16_t nviack_r();
	void mmu_instruction_end();

	void segt_interrupt(int state);

	void soft_reset_w(uint8_t dummy);

	void install_memory16();
	void invalidate_caches();

	TIMER_CALLBACK_MEMBER(baud_tick);
	void baud_wake(uint32_t channel);
	void baud_stop(uint32_t channel);
	void baud_ctc_w(uint32_t channel, uint8_t data);
	template <uint32_t N> void ctc8_w(offs_t offset, uint8_t data);
	template <uint32_t N> void ctc16_w(offs_t offset, uint8_t data);
	template <uint32_t N> void sio8_w(offs_t offset, uint8_t data);
	template <uint32_t N> void sio16_w(offs_t offset, uint8_t data);
	void add_tty(machine_config &config, const char *tag, uint32_t channel, void (*options)(device_slot_interface &) = default_rs232_devices, const char *dflt = nullptr);

	void stack_strobe() { m_ctc[0]->trg3(1); m_ctc[0]->trg3(0); }
	uint16_t stck_lram_r(offs_t offset, uint16_t mem_mask);
	void stck_lram_w(offs_t offset, uint16_t data, uint16_t mem_mask);

	void observe_bus_cycle(offs_t offset, bool if1);

	//helpers
	void out_ns_cb(int state);

	void reg_scr_w(uint8_t data);

	uint8_t mmu_cmd_r(offs_t offset);
	void mmu_cmd_w(offs_t offset, uint8_t data);

	void board16_reset();

	void p8k_iomap(address_map &map) ATTR_COLD;
	void p8k_memmap(address_map &map) ATTR_COLD;

	required_device<z80_device> m_maincpu;        // 8 bit board
	optional_device<z8001_device> m_cpu16;        // 16 bit board
	optional_device<p8k_16_daisy_device> m_daisy;
	required_device<z80pio_device> m_pio0;        // 8 bit board: coupling PIO
	optional_device<z80pio_device> m_pio2;        // 8 bit board
	optional_device_array<z80ctc_device, 2> m_ctc;
	optional_device_array<z80sio_device, 4> m_sio; // 0-1: 16 bit board, 2-3: 8 bit board
	required_device_array<z80ctc_device, 2> m_ctc8;
	required_device<z80pio_device> m_pio1;
	required_device<z80dma_device> m_dma;
	emu_timer *m_vi_timer = nullptr;              // fallback for the delayed VI request
	bool m_vi_pending = false;                    // VI request waits for the next instruction fetch
	bool m_vi_asserted = false;                   // VI line state seen by the CPU

	// baud rate generators, see baud_tick()
	struct baud_generator
	{
		emu_timer *timer = nullptr;
		uint8_t control = 0;        // last CTC control word, bit 2 = waits for the time constant
		uint16_t tconst = 0;        // 0 = channel is stopped
		uint16_t idle = 0;          // edges left until the clock is stopped
		bool ff = false;            // divide by two flip-flop behind the zero count output
	};
	baud_generator m_baud[8];
	optional_device<z80pio_device> m_u_pio0;      // 16 bit board: coupling PIO (to 8 bit)
	optional_device<z80pio_device> m_u_pio1;      // 16 bit board: coupling PIO (from 8 bit)
	optional_device<z80pio_device> m_u_pio2;      // 16 bit board: WDC
	optional_device<p8k_wdc_device> m_wdc;
	optional_device<p8k_u130_device> m_u130;
	required_device<i8272a_device> m_i8272;
	required_device_array<floppy_connector, 2> m_floppy;
	required_ioport m_reset_key;
	bool m_dma_int = false;
	bool m_fdc_tc = false;

	// 16-bit board
	optional_device<ram_device> m_ramdev;         // external memory (default 1 MiB, "-ram" up to 8 MiB)
	memory_share_creator<uint16_t> m_local_ram;   // on-board static RAM, 2 KiB at 4000-47FF (mirrored up to 5FFF)
	// 8 bit board memory control (ADP + reset flip-flop), one view per 4K slice
	memory_view m_adp_view[16];
	memory_share_creator<uint8_t> m_dram8; // 64 KiB dynamic RAM
	uint8_t m_sram8[0x800];               // 2 KiB static RAM
	uint8_t m_adp[16];                    // address port: 16 words of 4 bit
	bool m_rff;                           // reset flip-flop
	memory_view m_view_code;
	memory_view m_view_data;
	memory_view m_view_stck;
	optional_device<z8010_device> m_mmu_code;
	optional_device<z8010_device> m_mmu_data;
	optional_device<z8010_device> m_mmu_stck;
	output_finder<> m_run_led;                    // RUN lamp of the 16 bit board
	// coupling state
	uint8_t m_p16a = 0;               // 8 -> 16 bit data latch
	uint8_t m_p16b = 0;               // 8 -> 16 bit status latch (bit 7 = STB, bit 0 = INT16)
	bool m_ardy0 = false;
	bool m_ardy1 = false;
	bool m_u_pio0_writing = false;
	uint8_t m_u_pio0_a_bus = 0;
	bool m_u8000_held = true;

	// Board registers
	uint8_t m_reg_scr   = 0xf0; // System Configuration Register (bits 4-7: switches)
	uint8_t m_reg_sbr   = 0; // System Break Register (not used by the MMU selection: the OS is always segmented)
	uint8_t m_reg_nbr   = 0; // Normal Break Register
	uint8_t m_reg_trpl  = 0; // Segment trap memory address low-byte
	uint8_t m_reg_if1l  = 0; // Segment trap instruction low-byte

	// Running bus-side latches and the SEGT- line state
	uint8_t m_lad_low   = 0; // low address byte of the current memory cycle
	uint8_t m_if1_low   = 0; // low address byte of the last IFETCH1 cycle
	bool m_segt_state   = false;
	offs_t m_bus_a8_a23 = 0; // A8-A23 of the memory bus, held while no MMU drives them

	bool m_is_seg_user = false;
	bool m_normal_mode = false;
};

/***************************************************************************

    P8000 8bit

****************************************************************************/

void p8k_state::p8k_memmap(address_map &map)
{
	// the 8 bit board memory is installed in install_memory8() (16 views of 4K)
}

void p8k_state::p8k_iomap(address_map &map)
{
	map(0x00, 0x00).mirror(0x0003).select(0xff00).w(FUNC(p8k_state::adp_w)); // MH7489
	map(0x04, 0x04).mirror(0xff03).rw(FUNC(p8k_state::res_rff_r), FUNC(p8k_state::res_rff_w));
	map(0x08, 0x0b).mirror(0xff00).r(m_ctc8[0], FUNC(z80ctc_device::read)).w(FUNC(p8k_state::ctc8_w<0>));
	map(0x0c, 0x0f).mirror(0xff00).r(m_pio0, FUNC(z80pio_device::read_alt)).w(FUNC(p8k_state::pio0_w));
	map(0x10, 0x10).mirror(0xff00).lw8(NAME([this] (uint8_t data) { m_p16a = data; }));   // data to the 16 bit board
	map(0x14, 0x14).mirror(0xff00).w(FUNC(p8k_state::p16b_w));   // status/strobe/INT to the 16 bit board
	map(0x18, 0x1b).mirror(0xff00).rw(m_pio1, FUNC(z80pio_device::read_alt), FUNC(z80pio_device::write_alt));
	map(0x1c, 0x1f).mirror(0xff00).rw(m_pio2, FUNC(z80pio_device::read_alt), FUNC(z80pio_device::write_alt));
	map(0x20, 0x21).mirror(0xff00).m(m_i8272, FUNC(i8272a_device::map));
	map(0x24, 0x27).mirror(0xff00).r(m_sio[2], FUNC(z80sio_device::ba_cd_r)).w(FUNC(p8k_state::sio8_w<2>));
	map(0x28, 0x2b).mirror(0xff00).r(m_sio[3], FUNC(z80sio_device::ba_cd_r)).w(FUNC(p8k_state::sio8_w<3>));
	map(0x2c, 0x2f).mirror(0xff00).r(m_ctc8[1], FUNC(z80ctc_device::read)).w(FUNC(p8k_state::ctc8_w<1>));
	map(0x3c, 0x3c).mirror(0xff00).rw(m_dma, FUNC(z80dma_device::read), FUNC(z80dma_device::write));
}



// any access to RES_RFF (04H) resets the reset flip-flop and releases the ADP (only possible once after reset)
void p8k_state::release_adp()
{
	if (m_rff)
	{
		m_rff = false;
		for (int i = 0; i < 16; i++)
			adp_update(i);
	}
}

uint8_t p8k_state::res_rff_r()
{
	if (!machine().side_effects_disabled())
		release_adp();
	return 0;
}

void p8k_state::res_rff_w(uint8_t data)
{
	release_adp();
}

// see memory explanation above
void p8k_state::adp_w(offs_t offset, uint8_t data)
{
	// WEADP: the slice is selected by A12-A15 (register B of OUT (C),r)
	int const slice = offset >> 12;
	data &= 7;
	if (data > 4 || data == 3)
		logerror("Invalid ADP control word %X for slice %d\n", data, slice);
	m_adp[slice] = data;
	adp_update(slice);
}

void p8k_state::adp_update(int slice)
{
	// 0 = nothing selected, 1 = EPROM, 2 = SRAM, 4 = DRAM
	// while the reset flip-flop is set, the ADP is blocked and only the EPROM is active
	int sel = 0;
	if (m_rff || m_adp[slice] == 1)
		sel = 1;
	else if (m_adp[slice] == 2)
		sel = 2;
	else if (m_adp[slice] == 4)
		sel = 3;
	m_adp_view[slice].select(sel);
}

void p8k_state::install_memory8()
{
	address_space &space = m_maincpu->space(AS_PROGRAM);
	uint8_t *rom = memregion("maincpu")->base();

	std::fill(std::begin(m_sram8), std::end(m_sram8), 0);
	std::fill(std::begin(m_adp), std::end(m_adp), 0);
	m_rff = true;

	for (int i = 0; i < 16; i++)
	{
		const offs_t start = i * 0x1000;
		const offs_t end = start + 0xfff;

		space.install_view(start, end, m_adp_view[i]);

		// no select signal active: nothing responds
		m_adp_view[i][0].nop_readwrite(start, end);
		// EPROM: 8 KiB (2 x 2732), A12 only decoded, repeating through the address space
		// (the monitor copies the coupling code from 0DB00h)
		m_adp_view[i][1].install_rom(start, end, &rom[(i & 1) * 0x1000]);
		// SRAM: 2 KiB, A11 not decoded, so it appears twice in the 4K window
		m_adp_view[i][2].install_ram(start, start + 0x7ff, 0x800, m_sram8);
		// DRAM: 64 KiB
		m_adp_view[i][3].install_ram(start, end, &m_dram8[start]);

		m_adp_view[i].select(1);
	}

	save_item(NAME(m_sram8));
	save_item(NAME(m_adp));
	save_item(NAME(m_rff));
}


/***************************************************************************

    P8000 8bit Peripherals

****************************************************************************/

/* Z80 DMA */

void p8k_state::p8k_dma_irq_w(int state)
{
	m_dma_int = state;
	m_i8272->tc_w(m_dma_int || m_fdc_tc);
	m_maincpu->set_input_line(INPUT_LINE_IRQ0, state);
}

// the DMA accesses the FDC data register with DACK, which is not the CPU access to the FIFO
uint8_t p8k_state::dma_io_r(offs_t offset)
{
	return (offset == 0x21) ? m_i8272->dma_r() : m_maincpu->space(AS_IO).read_byte(offset);
}

void p8k_state::dma_io_w(offs_t offset, uint8_t data)
{
	if (offset == 0x21)
		m_i8272->dma_w(data);
	else
		m_maincpu->space(AS_IO).write_byte(offset, data);
}


/* Z80 Daisy Chain */

static const z80_daisy_config p8k_daisy_chain[] =
{
	{ "dma" },   /* FDC related */
	{ "pio2" },
	{ "ctc0" },
	{ "sio" },
	{ "sio1" },
	{ "pio0" },
	{ "pio1" },
	{ "ctc1" },
	{ nullptr }
};

/* Intel 8272 Interface */

// PIO2 port B bit 7: RFDC, resets the FDC while high
void p8k_state::fdc_reset_w(uint8_t data)
{
	m_i8272->reset_w(BIT(data, 7));
}

void p8k_state::fdc_irq(int state)
{
	m_pio2->port_b_write(state ? 0x10 : 0x00);
}

// PIO2 port A bits 0-3: /LCK0../LCK3, motor of drive 0-3 (low = on)
// bit 4: clock/data rate (1 = 4 MHz, 5.25 inch, 250 kbit/s; 0 = 8 MHz, 8 inch, 500 kbit/s)
// bit 6: TC, ORed with the inverted DMA interrupt (gates 1D2/7D4)
void p8k_state::fdc_motor_w(uint8_t data)
{
	m_i8272->set_rate(BIT(data, 4) ? 250000 : 500000);
	m_fdc_tc = BIT(data, 6);
	m_i8272->tc_w(m_dma_int || m_fdc_tc);
	for (int i = 0; i < 2; i++)
	{
		if (floppy_image_device *const floppy = m_floppy[i]->get_device())
			floppy->mon_w(BIT(data, i));
	}
}

void p8k_floppies(device_slot_interface &device)
{
	device.option_add("525qd", FLOPPY_525_QD);   // 5.25 inch, double sided, double density, 96 tpi (hardware manual 3.1)
	device.option_add("525hd", FLOPPY_525_HD);
}

/* Input ports */
static INPUT_PORTS_START( p8k )
	PORT_START("DSW")
	PORT_BIT( 0x7f, 0x7f, IPT_UNUSED )
	PORT_DIPNAME( 0x80, 0x00, "Hardware Test")
	PORT_DIPSETTING(    0x00, DEF_STR(Off))
	PORT_DIPSETTING(    0x80, DEF_STR(On))

	PORT_START("NMI")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("NMI / RESET (with Ctrl)") PORT_CODE(KEYCODE_PAUSE) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(p8k_state::nmi_button), 0)

	PORT_START("RESETKEY")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Hold for RESET instead of NMI") PORT_CODE(KEYCODE_LCONTROL) PORT_CODE(KEYCODE_RCONTROL)
INPUT_PORTS_END

INPUT_CHANGED_MEMBER(p8k_state::nmi_button)
{
	// Ctrl+Pause is the RESET button; the keyboard of the console terminal takes all keys,
	// so the reset key of the emulator (F3) does not reach MAME
	if (newval && BIT(m_reset_key->read(), 0))
	{
		machine().schedule_soft_reset();
		return;
	}

	// with a 16 bit board the NMI key goes to the board that is currently released
	// (PIO0 B7 of the 8 bit board = /NMI_UM)
	cpu_device &cpu = (m_cpu16 && !m_u8000_held) ? static_cast<cpu_device &>(*m_cpu16) : *m_maincpu;
	cpu.set_input_line(INPUT_LINE_NMI, newval ? ASSERT_LINE : CLEAR_LINE);
}


void p8k_state::machine_reset()
{
	for (uint32_t i = 0; i < 8; i++)
		baud_stop(i);
	if (m_cpu16)
		board16_reset();

	m_rff = true;
	std::fill(std::begin(m_adp), std::end(m_adp), 0);
	for (int i = 0; i < 16; i++)
		adp_update(i);
}

/***************************************************************************

    P8000 16bit

    The 16 bit board is a copy of the System 8000 CPU-A board
    (src/devices/bus/zbi/s8k_cpu.cpp) with minimal changes: there is no ZBI
    bus, the memory sits on the board, and the peripherals are two SIOs,
    two CTCs and three PIOs. The names and the order of the functions follow
    that file.

***************************************************************************/

constexpr XTAL CLK_CPU = 16_MHz_XTAL / 4;
constexpr XTAL CLK_CTC = 9.832_MHz_XTAL / 8;   // 1.229 MHz: CTC trigger input (baud rate generators, real-time clock)

// System Configuration Register control bits 0-3
constexpr uint8_t SCR_BD_MEMON   = 0x01;    // Use off-board memory (disable monitor ROM and local RAM)
constexpr uint8_t SCR_MMU_ONH    = 0x02;    // Enable MMUs (disable linear memory)
constexpr uint8_t SCR_SEG_USER   = 0x04;    // Segmented user space
// SCR bit 3 (0x08) enables the NMI from parity or ECC errors (not emulated)

// Baud rate generators: the baud rate oscillator is the trigger input of the CTC channels,
// each zero count output toggles a flip-flop whose output is the transmit and receive clock
// of one SIO channel (hardware manual, "Teilerkette zur Baud-Raten Generierung").
// 0-3: 16 bit board SIO0 A/B, SIO1 A/B; 4-7: 8 bit board SIO0 A/B, SIO1 A/B
//
// Seven lines at 9600 baud would need 4.3 million timer events per second.  The edges are
// therefore generated here, and they stop while a line is idle.  The CTC channels are not
// clocked in counter mode; no known software reads the count or uses the interrupt there.

// enough for three characters of 12 bits with the x64 clock, two edges per clock
constexpr uint16_t BAUD_IDLE_EDGES = 3 * 12 * 64 * 2;

TIMER_CALLBACK_MEMBER(p8k_state::baud_tick)
{
	baud_generator &baud = m_baud[param];
	z80sio_device &sio = *m_sio[param >> 1];

	baud.ff = !baud.ff;
	if (BIT(param, 0))
	{
		sio.rxcb_w(baud.ff);
		sio.txcb_w(baud.ff);
	}
	else
	{
		sio.rxca_w(baud.ff);
		sio.txca_w(baud.ff);
	}

	if (--baud.idle == 0)
		baud.timer->enable(false);
}

// called for every write to the SIO channel and every change of its inputs
void p8k_state::baud_wake(uint32_t channel)
{
	baud_generator &baud = m_baud[channel];
	if (!baud.tconst)
		return;

	baud.idle = BAUD_IDLE_EDGES;
	if (!baud.timer->enabled())
	{
		attotime const period = attotime::from_ticks(baud.tconst, CLK_CTC.value());
		baud.timer->adjust(period, channel, period);
	}
}

void p8k_state::baud_stop(uint32_t channel)
{
	m_baud[channel].control = 0;
	m_baud[channel].tconst = 0;
	m_baud[channel].timer->enable(false);
}

void p8k_state::baud_ctc_w(uint32_t channel, uint8_t data)
{
	baud_generator &baud = m_baud[channel];
	if (BIT(baud.control, 2))
	{
		// time constant, only the counter mode (bit 6) is used for baud rates
		uint8_t const control = baud.control & ~0x04;
		baud_stop(channel);
		baud.control = control;
		if (BIT(control, 6))
			baud.tconst = data ? data : 0x100;
		baud_wake(channel);
	}
	else if (BIT(data, 0))
	{
		if (BIT(data, 1) || !BIT(data, 6))
			baud_stop(channel);
		baud.control = data;
	}
}

template <uint32_t N> void p8k_state::ctc8_w(offs_t offset, uint8_t data)
{
	m_ctc8[N]->write(offset, data);
	if (offset < (N ? 3 : 1))
		baud_ctc_w(N ? (4 + offset) : 7, data);
}

template <uint32_t N> void p8k_state::ctc16_w(offs_t offset, uint8_t data)
{
	m_ctc[N]->write(offset, data);
	if (offset < (N ? 1 : 3))
		baud_ctc_w(N ? 3 : offset, data);
}

template <uint32_t N> void p8k_state::sio8_w(offs_t offset, uint8_t data)
{
	m_sio[N]->ba_cd_w(offset, data);
	baud_wake(N * 2 + BIT(offset, 1));
}

template <uint32_t N> void p8k_state::sio16_w(offs_t offset, uint8_t data)
{
	m_sio[N]->cd_ba_w(offset, data);
	baud_wake(N * 2 + BIT(offset, 0));
}

void p8k_state::machine_start()
{
	install_memory8();
	for (int i = 0; i < 8; i++)
		m_baud[i].timer = timer_alloc(FUNC(p8k_state::baud_tick), this);
	save_item(STRUCT_MEMBER(m_baud, control));
	save_item(STRUCT_MEMBER(m_baud, tconst));
	save_item(STRUCT_MEMBER(m_baud, idle));
	save_item(STRUCT_MEMBER(m_baud, ff));
	save_item(NAME(m_dma_int));
	save_item(NAME(m_fdc_tc));

	if (m_mmu_code)
	{
		install_memory16();

		m_vi_timer = timer_alloc(FUNC(p8k_state::vi_timer_cb), this);
		save_item(NAME(m_vi_pending));
		save_item(NAME(m_vi_asserted));
		save_item(NAME(m_reg_scr));
		save_item(NAME(m_reg_sbr));
		save_item(NAME(m_reg_nbr));
		save_item(NAME(m_reg_trpl));
		save_item(NAME(m_reg_if1l));
		save_item(NAME(m_lad_low));
		save_item(NAME(m_if1_low));
		save_item(NAME(m_segt_state));
		save_item(NAME(m_bus_a8_a23));
		save_item(NAME(m_normal_mode));
		save_item(NAME(m_is_seg_user));
		save_item(NAME(m_p16a));
		save_item(NAME(m_p16b));
		save_item(NAME(m_ardy0));
		save_item(NAME(m_ardy1));
		save_item(NAME(m_u_pio0_writing));
		save_item(NAME(m_u_pio0_a_bus));
		save_item(NAME(m_u8000_held));
	}
}

//**************************************************************************
//  INTERRUPT HANDLING
//**************************************************************************

void p8k_state::segt_interrupt(int state)
{
	if (state && !m_segt_state)
	{
		// The address low bytes -- which the Z8010s cannot record --
		// are captured at the moment the segment trap is raised.  A trap
		// handler combines them with the high bytes latched inside the MMUs.
		m_reg_trpl = m_lad_low;
		m_reg_if1l = m_if1_low;
	}
	m_segt_state = (state != 0);
	m_cpu16->set_input_line(z8001_device::SEGT_LINE, state ? ASSERT_LINE : CLEAR_LINE);
}

void p8k_state::observe_bus_cycle(offs_t offset, bool if1)
{
	m_lad_low = uint8_t(offset);
	if (if1)
	{
		m_if1_low = uint8_t(offset);
		// Every MMU sits on the CPU's address/data bus and snoops each
		// IFETCH1 cycle, whether or not it translates it.
		m_mmu_code->ifetch1_observed(offset);
		m_mmu_data->ifetch1_observed(offset);
		m_mmu_stck->ifetch1_observed(offset);
	}
}

uint16_t p8k_state::segtack_r()
{
	uint16_t code = (m_mmu_code->segtack_r() |
					 m_mmu_data->segtack_r() |
					 m_mmu_stck->segtack_r());

	// Locally triggered?
	if (code == 0)
	{
		segt_interrupt(0);
	}

	LOG("%s SEGTRAP: %d\n", machine().describe_context(), code);

	return code;
}

void p8k_state::mmu_instruction_end()
{
	m_mmu_code->instruction_end();
	m_mmu_data->instruction_end();
	m_mmu_stck->instruction_end();
}

uint16_t p8k_state::viack_r()
{
	mmu_instruction_end();
	uint16_t vec = m_daisy->viack_r();
	// The ack changed the acked device's daisy state (INT -> IEO), so the VI
	// request line must be re-evaluated
	m_vi_asserted = false;
	p8k_16_daisy_interrupt(CLEAR_LINE);
	return vec;
}

uint16_t p8k_state::nviack_r()
{
	mmu_instruction_end();
	return 0xffff;
}

uint16_t p8k_state::nmiack_r()
{
	mmu_instruction_end();
	// NMI identifier (low nibble of the low byte, hardware manual table 3.7-4):
	// the NMI key is the only source that is emulated, no parity errors or power fail
	return 0x0001;
}

void p8k_state::soft_reset_w(uint8_t dummy)
{
	// resets the 16 bit board only, the 8 bit board keeps running
	if (m_cpu16)
	{
		// the devices are not reset by the machine here
		m_ctc[0]->reset();
		m_ctc[1]->reset();
		m_sio[0]->reset();
		m_sio[1]->reset();
		for (uint32_t i = 0; i < 4; i++)
			baud_stop(i);
		m_u_pio0->reset();
		m_u_pio1->reset();
		m_u_pio2->reset();
		board16_reset();
		u8000_reset(false);
	}
}

/*
    Memory access of the 16-bit board.

    The on-board ROM (0000-3FFF) and RAM (4000-7FFF) of segment 0 are decoded
    on the CPU bus (switched by SCR bit 0).  Everything else goes to the memory
    bus, whose address is either the CPU address or, with SCR bit 1 set, the
    output of one of the three Z8010 MMUs.  The selection of the MMU follows
    the "special logic" described in the hardware manual (index 4 board):

      system mode               : code MMU for everything
      normal mode, SEG USR = 1  : segments 0-63 -> data MMU, 64-127 -> stack MMU
      normal mode, SEG USR = 0  : code fetch -> code MMU, data/stack split by
                                  comparing address bits 8-15 with the NBR
*/

z8010_device &p8k_state::select_mmu(offs_t offset, bool code)
{
	bool low;
	if (m_normal_mode && m_is_seg_user)
		low = !BIT(offset, 22);
	else if (m_normal_mode && !code)
		low = uint8_t(offset >> 8) < m_reg_nbr;
	else
		return *m_mmu_code;

	return low ? *m_mmu_data : *m_mmu_stck;
}

// Segment 127, the last 64 KiB block (7F0000-7FFFFF) of the 8 MiB a segmented CPU can address,
// has no memory.  The 16 MiB memory card of the P8000 leaves it out as well (its address
// decoder gates 7FH, "8 MB minus 64 KB can be used"), so that the memory scan of MON16 (test
// step 70) finds the end of the memory instead of running around the segment numbers forever,
// and so that the WEGA kernel's sizing loop (main.c) stops there.
bool p8k_state::ram_hole(offs_t offset) const
{
	return offset >= 0x7f'0000 && offset < 0x80'0000;
}

uint16_t p8k_state::ram16_r(offs_t offset)
{
	// offset is the byte address of the memory bus
	if (offset >= m_ramdev->size() || ram_hole(offset))
		return 0xffff;
	uint8_t const *const p = m_ramdev->pointer() + (offset & ~1);
	return (p[0] << 8) | p[1];
}

void p8k_state::ram16_w(offs_t offset, uint16_t data, uint16_t mask)
{
	if (offset >= m_ramdev->size() || ram_hole(offset))
		return;
	uint8_t *const p = m_ramdev->pointer() + (offset & ~1);
	uint16_t const old = (p[0] << 8) | p[1];
	uint16_t const val = (old & ~mask) | (data & mask);
	p[0] = val >> 8;
	p[1] = val & 0xff;
}

uint16_t p8k_state::ram_r(address_space &space, offs_t offset, uint16_t mask)
{
	uint16_t data = 0;
	if (translate_addr(space.spacenum(), false, offset))
		data = ram16_r(offset);
	else if (space.spacenum() == AS_PROGRAM)
		data = 0x8d07;  // NOP instruction

	return data;
}

void p8k_state::ram_w(address_space &space, offs_t offset, uint16_t data, uint16_t mask)
{
	if (translate_addr(space.spacenum(), true, offset))
		ram16_w(offset, data, mask);
}

void p8k_state::install_memory16()
{
	void *const lrom = memregion("cpu16")->base();
	void *const lram = m_local_ram.target();

	struct { int space; memory_view &view; } const spaces[] = {
			{ AS_PROGRAM, m_view_code }, { AS_DATA, m_view_data }, { z8001_device::AS_STACK, m_view_stck } };
	for (auto const &[spacenum, view] : spaces)
	{
		address_space &space = m_cpu16->space(spacenum);
		space.install_readwrite_handler(0x00'0000, 0x7f'ffff,
				read16_delegate(*this, FUNC(p8k_state::ram_r)), write16_delegate(*this, FUNC(p8k_state::ram_w)));
		space.install_view(0x0000, 0x7fff, view);

		// The static RAM is built from four 2114 (1K x 4), i.e. 2 KiB; the chip select
		// decodes 8 KiB, so the RAM repeats up to 5FFF and nothing answers at 6000-7FFF.
		if (spacenum != z8001_device::AS_STACK)
		{
			view[0].install_rom(0x0000, 0x3fff, lrom);
			view[0].install_ram(0x4000, 0x47ff, 0x1800, lram);
		}
		else
		{
			// every stack memory request, in the local RAM too, is counted by CTC0
			view[0].install_readwrite_handler(0x4000, 0x47ff, 0, 0x1800, 0,
					read16s_delegate(*this, FUNC(p8k_state::stck_lram_r)), write16s_delegate(*this, FUNC(p8k_state::stck_lram_w)));
		}
		view[0].nop_readwrite(0x6000, 0x7fff);
	}
}

uint16_t p8k_state::stck_lram_r(offs_t offset, uint16_t mem_mask)
{
	if (!machine().side_effects_disabled())
		stack_strobe();
	return m_local_ram[offset];
}

void p8k_state::stck_lram_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	stack_strobe();
	COMBINE_DATA(&m_local_ram[offset]);
}

void p8k_state::out_ns_cb(int state)
{
	LOG("%s NORMAL/SYSTEM MODE CHANGE: %d\n", machine().describe_context(), state);

	m_normal_mode = bool(state);
}

//**************************************************************************
//  ADDRESS MAPS
//**************************************************************************

void p8k_state::invalidate_caches()
{
	for (int space : { int(AS_PROGRAM), int(AS_DATA), int(z8001_device::AS_STACK) })
		m_cpu16->space(space).invalidate_caches(read_or_write::READWRITE);
}

void p8k_state::reg_scr_w(uint8_t data)
{
	uint8_t diff = data ^ m_reg_scr;

	LOG("%s reg_scr_w: %02x\n", machine().describe_context(), data);

	if (diff & SCR_BD_MEMON)
	{
		if (data & SCR_BD_MEMON)
		{
			m_view_code.disable();
			m_view_data.disable();
			m_view_stck.disable();
		}
		else
		{
			m_view_code.select(0);
			m_view_data.select(0);
			m_view_stck.select(0);
		}
	}

	if (diff & SCR_MMU_ONH)
		invalidate_caches();

	m_is_seg_user = bool(data & SCR_SEG_USER);
	m_reg_scr = (m_reg_scr & 0xf0) | ( data & 0x0f );   // Mask off read-only nibble
}

// MMU commands in the special I/O space; address bits 1-3 select the MMU (active low),
// bits 8-15 the MMU register
uint8_t p8k_state::mmu_cmd_r(offs_t offset)
{
	if (!BIT(offset, 0))
	{
		uint8_t reg = uint8_t(offset >> 8);

		if (!BIT(offset, 1)) return m_mmu_code->read(reg);
		if (!BIT(offset, 2)) return m_mmu_data->read(reg);
		if (!BIT(offset, 3)) return m_mmu_stck->read(reg);
	}

	return 0xff;
}

void p8k_state::mmu_cmd_w(offs_t offset, uint8_t data)
{
	if (!BIT(offset, 0))
	{
		uint8_t reg = uint8_t(offset >> 8);

		if (!BIT(offset, 1)) m_mmu_code->write(reg, data);
		if (!BIT(offset, 2)) m_mmu_data->write(reg, data);
		if (!BIT(offset, 3)) m_mmu_stck->write(reg, data);

		invalidate_caches();
	}
}

void p8k_state::addrmap_sio(address_map &map)
{
	map.unmap_value_high();
	map(0x00f0, 0x20fc).rw(FUNC(p8k_state::mmu_cmd_r), FUNC(p8k_state::mmu_cmd_w));
}

bool p8k_state::translate_addr(int spacenum, bool write, offs_t &offset)
{
	bool const stack_access = (spacenum == z8001_device::AS_STACK);
	bool const side_effects = !machine().side_effects_disabled();

	offset <<= 1;

	// every stack memory request with data strobe pulses CLK/TRG3 of CTC0
	// (IDS- OR STACKMEMREQ-); WEGA counts these for single stepping
	if (side_effects && stack_access)
		stack_strobe();

	bool const code_access = (spacenum == AS_PROGRAM);
	if (side_effects && code_access && m_vi_pending && m_cpu16->is_ifetch1())
		vi_deliver();

	int const st = code_access ?
				(m_cpu16->is_ifetch1() ?
					z8002_device::ST_IFETCH_1 :
					z8002_device::ST_IFETCH_N) :
				(stack_access ?
					z8002_device::ST_REQ_STACK :
					z8002_device::ST_REQ_DATA);

	if (side_effects)
		observe_bus_cycle(offset, st == z8002_device::ST_IFETCH_1);
	// SUP is shared by all three MMUs, not just the selected address driver.
	if (side_effects &&
		(m_mmu_code->cpu_suppressed() || m_mmu_data->cpu_suppressed() || m_mmu_stck->cpu_suppressed()))
		return false;

	auto const result = select_mmu(offset, code_access).translate(offset & 0x3f'ffff, write, true, false, st);
	if (result.suppress)
		return false;
	if (m_reg_scr & SCR_MMU_ONH)
	{
		// with no MMU driving A8-A23 the lines keep the value of the last memory cycle
		// that drove them; A0-A7 always come from the CPU (measured on the real board)
		offset = result.address_driven ? result.address : (m_bus_a8_a23 | (offset & 0xff));
	}
	if (side_effects)
		m_bus_a8_a23 = offset & 0xff'ff00;

	return true;
}

/***************************************************************************

    Coupling of the 8 bit and the 16 bit board

    16 -> 8 : 16 bit PIO0 port A (output, mode 0) -> 8 bit PIO0 port A (input, mode 1)
              The ready line of each PIO strobes the other one.
              PIO0 B bit 0 = INT8, bits 1-4 = status
    8 -> 16 : two output latches on the 8 bit board (P16A = data, P16B = status)
              feed 16 bit PIO1 (A: input mode 1, B: bit control).
              P16B bit 7 = strobe, bit 0 = INT16, bits 1-6 = status
    The ready lines are visible to the other side as bits 5 and 6 of PIO0 B:
              8 bit : bit 5 = data from the 16 bit side pending (ARDY0),
                      bit 6 = 16 bit side can take data (ARDY1)
              16 bit: bit 5 = ARDY1, bit 6 = ARDY0
    8 bit PIO0 B bit 7 holds the 16 bit board in reset.

***************************************************************************/

void p8k_state::pio0_w(offs_t offset, uint8_t data)
{
	m_pio0->write_alt(offset, data);

	// port B bit 7 controls /RESET_U8000; a latch change is not reported when only the mode changes
	if (m_cpu16 && (offset == 2 || offset == 3))
		u8000_reset(BIT(m_pio0->port_b_read(), 7));
}

void p8k_state::board16_reset()
{
	m_is_seg_user = false;

	m_reg_scr = 0xf0;
	m_reg_sbr = 0;
	m_reg_nbr = 0;
	m_reg_trpl = 0;
	m_reg_if1l = 0;
	m_lad_low = 0;
	m_if1_low = 0;
	m_normal_mode = false;
	m_segt_state = false;
	m_p16a = m_p16b = 0;
	m_u_pio0_a_bus = 0;
	m_ardy0 = m_ardy1 = false;
	// a PIO drops its interrupt request on a reset without reporting it
	m_vi_pending = false;
	m_vi_asserted = false;
	m_vi_timer->reset();
	m_cpu16->set_input_line(z8001_device::VI_LINE, CLEAR_LINE);
	m_view_code.select(0);
	m_view_data.select(0);
	m_view_stck.select(0);
	m_u8000_held = false;   // force the transition in u8000_reset()
	u8000_reset(true);
}

void p8k_state::u8000_reset(bool held)
{
	bool const was_held = m_u8000_held;
	m_u8000_held = held;

	if (held)
	{
		m_cpu16->set_input_line(INPUT_LINE_RESET, ASSERT_LINE);
		if (!was_held)
		{
			// the coupling logic is reset together with the 16 bit board
			m_u_pio0->reset();
			m_u_pio1->reset();
			m_p16a = m_p16b = 0;
			m_ardy0 = m_ardy1 = false;
			coupling_update_8bit();
		}
	}
	else
	{
		m_cpu16->set_input_line(INPUT_LINE_RESET, CLEAR_LINE);
	}
}

void p8k_state::u_pio0_w(offs_t offset, uint8_t data)
{
	m_u_pio0_writing = true;
	m_u_pio0->write(offset, data);
	m_u_pio0_writing = false;

	if (offset == 0)
	{
		// data for the 8 bit board: present it, then strobe its PIO (ARDY0 -> ASTB-)
		m_ardy0 = true;
		m_pio0->strobe_a(0);
		m_pio0->strobe_a(1);
		coupling_update_8bit();
	}
	else if (offset == 1 || offset == 3)
	{
		// PIO0 B bits 0-4 are visible on the 8 bit board
		coupling_update_8bit();
	}
}

void p8k_state::p16b_w(uint8_t data)
{
	m_p16b = data;
	if (!m_cpu16 || m_u8000_held)
		return;

	m_u_pio1->port_b_write(data & 0x7f);
	m_u_pio1->strobe_a(BIT(data, 7));
}

uint8_t p8k_state::coupling_pio0_b_r()
{
	return (m_u_pio0->port_b_read() & 0x1f) | (m_ardy0 ? 0x20 : 0) | (m_ardy1 ? 0x40 : 0);
}

void p8k_state::coupling_ardy0_w(int state)
{
	// the PIO pulses RDY while data is written (before the output latch is valid);
	// the data transfer to the 8 bit board is done in u_pio0_w. Here only the
	// acknowledge (RDY low after the 8 bit side took the data) is of interest.
	if (m_u_pio0_writing || state)
		return;

	m_ardy0 = false;
	coupling_update_8bit();
}

void p8k_state::coupling_ardy1_w(int state)
{
	m_ardy1 = state;
	coupling_update_8bit();
}

void p8k_state::pio2_w(offs_t offset, uint8_t data)
{
	m_u_pio2->write(offset, data);

	// PIO2 port A data register: the WDC sees only real data writes
	if (offset == 0)
		m_wdc->data_w(data);

	// port B drives RESET and TE: the PIO does not report latch changes when its mode changes
	if (offset == 1 || offset == 3)
		m_wdc->control_w(m_u_pio2->port_b_read());
}

void p8k_state::addrmap_io(address_map &map)
{
	map(0x0fef0, 0x0fefe + 1).rw(m_u130, FUNC(p8k_u130_device::read), FUNC(p8k_u130_device::write)).umask16(0x00ff);   // U130 clock module
	map(0x0ff80, 0x0ff87).r(m_sio[0], FUNC(z80sio_device::cd_ba_r)).w(FUNC(p8k_state::sio16_w<0>)).umask16(0x00ff);
	map(0x0ff88, 0x0ff8f).r(m_sio[1], FUNC(z80sio_device::cd_ba_r)).w(FUNC(p8k_state::sio16_w<1>)).umask16(0x00ff);
	map(0x0ff90, 0x0ff97).r(m_u_pio0, FUNC(z80pio_device::read)).w(FUNC(p8k_state::u_pio0_w)).umask16(0x00ff);
	map(0x0ff98, 0x0ff9f).rw(m_u_pio1, FUNC(z80pio_device::read), FUNC(z80pio_device::write)).umask16(0x00ff);
	map(0x0ffa0, 0x0ffa7).r(m_u_pio2, FUNC(z80pio_device::read)).w(FUNC(p8k_state::pio2_w)).umask16(0x00ff);
	map(0x0ffa8, 0x0ffaf).r(m_ctc[0], FUNC(z80ctc_device::read)).w(FUNC(p8k_state::ctc16_w<0>)).umask16(0x00ff);
	map(0x0ffb0, 0x0ffb7).r(m_ctc[1], FUNC(z80ctc_device::read)).w(FUNC(p8k_state::ctc16_w<1>)).umask16(0x00ff);
	map(0x0ffb8, 0x0ffb9).lw8(NAME([this] (uint8_t data) { m_run_led = 0; })).umask16(0x00ff);   // LEDAUS: RUN lamp off
	map(0x0ffc0, 0x0ffc1).lr8(NAME([this] () { return m_reg_scr; })).w(FUNC(p8k_state::reg_scr_w)).umask16(0x00ff);
	map(0x0ffc8, 0x0ffc9).lrw8(NAME([this] () { return m_reg_sbr; }), NAME([this] (uint8_t data) { m_reg_sbr = data; })).umask16(0x00ff);
	map(0x0ffd0, 0x0ffd1).lrw8(NAME([this] () { return m_reg_nbr; }), NAME([this] (uint8_t data) { m_reg_nbr = data; })).umask16(0x00ff);
	map(0x0ffd8, 0x0ffd9).lw8(NAME([this] (uint8_t data) { m_run_led = 1; })).umask16(0x00ff);   // LEDEIN: RUN lamp on
	map(0x0ffe0, 0x0ffe1).w(m_daisy, FUNC(p8k_16_daisy_device::reti_w)).umask16(0x00ff);
	map(0x0ffe8, 0x0ffe9).w(FUNC(p8k_state::soft_reset_w)).umask16(0x00ff);
	map(0x0fff0, 0x0fff1).lr8(NAME([this] () { return m_reg_trpl; })).umask16(0x00ff);
	map(0x0fff8, 0x0fff9).lr8(NAME([this] () { return m_reg_if1l; })).umask16(0x00ff);
}


/***************************************************************************

    P8000 16bit Peripherals

****************************************************************************/

void p8k_state::p8k_16_daisy_interrupt(int state)
{
	// Ignore the sent device state and forward the daisy chain state instead.
	// A request that arrives while an instruction runs is only seen by the CPU
	// once the next instruction has started: the single step logic relies on
	// that (CTC0 channel 3 expires during the IRET that enters the program, and
	// the program's first instruction must still be executed). A timer covers
	// a CPU that sits in HALT and fetches nothing.
	if (m_daisy->update_irq_state())
	{
		if (!m_vi_asserted && !m_vi_pending)
		{
			m_vi_pending = true;
			m_vi_timer->adjust(attotime::from_ticks(64, CLK_CPU));
		}
	}
	else
	{
		m_vi_pending = false;
		m_vi_asserted = false;
		m_vi_timer->reset();
		m_cpu16->set_input_line(z8001_device::VI_LINE, CLEAR_LINE);
	}
}

void p8k_state::vi_deliver()
{
	m_vi_pending = false;
	m_vi_asserted = true;
	m_vi_timer->reset();
	m_cpu16->set_input_line(z8001_device::VI_LINE, ASSERT_LINE);
}

TIMER_CALLBACK_MEMBER(p8k_state::vi_timer_cb)
{
	if (m_vi_pending)
		vi_deliver();
}


/* Z80 Daisy Chain */

static const z80_daisy_config p8k_16_daisy_chain[] =
{
	{ "u_ctc0" },
	{ "u_ctc1" },
	{ "u_sio0" },
	{ "u_sio1" },
	{ "u_pio0" },
	{ "u_pio1" },
	{ "u_pio2" },
	{ nullptr }
};



/***************************************************************************

    Machine Drivers

****************************************************************************/

// the console runs in ADM-31 mode, as the terminal of the P8000 does after power on
void p8k_console_devices(device_slot_interface &device)
{
	default_rs232_devices(device);
	device.option_add("adm31", P8K_TERMINAL);
}

// One serial port; channel as in baud_tick()
void p8k_state::add_tty(machine_config &config, const char *tag, uint32_t channel, void (*options)(device_slot_interface &), const char *dflt)
{
	auto &sio = m_sio[channel >> 1];
	bool const dcd = channel != 1 && channel != 5;   // not connected on the console and on tty5

	rs232_port_device &tty(RS232_PORT(config, tag, options, dflt));
	if (BIT(channel, 0))
	{
		tty.rxd_handler().set(sio, FUNC(z80sio_device::rxb_w));
		tty.cts_handler().set(sio, FUNC(z80sio_device::ctsb_w));
		if (dcd)
			tty.dcd_handler().set(sio, FUNC(z80sio_device::dcdb_w));
		sio->out_txdb_callback().set(tty, FUNC(rs232_port_device::write_txd));
		sio->out_dtrb_callback().set(tty, FUNC(rs232_port_device::write_dtr));
		sio->out_rtsb_callback().set(tty, FUNC(rs232_port_device::write_rts));
	}
	else
	{
		tty.rxd_handler().set(sio, FUNC(z80sio_device::rxa_w));
		tty.cts_handler().set(sio, FUNC(z80sio_device::ctsa_w));
		if (dcd)
			tty.dcd_handler().set(sio, FUNC(z80sio_device::dcda_w));
		sio->out_txda_callback().set(tty, FUNC(rs232_port_device::write_txd));
		sio->out_dtra_callback().set(tty, FUNC(rs232_port_device::write_dtr));
		sio->out_rtsa_callback().set(tty, FUNC(rs232_port_device::write_rts));
	}
	tty.rxd_handler().append([this, channel] (int state) { baud_wake(channel); });
	tty.cts_handler().append([this, channel] (int state) { baud_wake(channel); });
}

void p8k_state::p8k(machine_config &config)
{
	/* basic machine hardware */
	z80_device& maincpu(Z80(config, "maincpu", 16_MHz_XTAL / 4));
	maincpu.set_daisy_config(p8k_daisy_chain);
	maincpu.set_addrmap(AS_PROGRAM, &p8k_state::p8k_memmap);
	maincpu.set_addrmap(AS_IO, &p8k_state::p8k_iomap);

	/* peripheral hardware */
	ua858d_device &dma(P8K_DMA(config, m_dma, 16_MHz_XTAL / 4));
	// DMA BUSREQ drives the Z80 BUSREQ, Z80 BUSACK returns to the DMA's BAI
	dma.out_busreq_callback().set_inputline(m_maincpu, Z80_INPUT_LINE_BUSREQ);
	maincpu.busack_cb().set(m_dma, FUNC(z80dma_device::bai_w));
	dma.out_int_callback().set(FUNC(p8k_state::p8k_dma_irq_w));
	dma.in_mreq_callback().set([this] (offs_t offset) { return m_maincpu->space(AS_PROGRAM).read_byte(offset); });
	dma.out_mreq_callback().set([this] (offs_t offset, uint8_t data) { m_maincpu->space(AS_PROGRAM).write_byte(offset, data); });
	dma.in_iorq_callback().set(FUNC(p8k_state::dma_io_r));
	dma.out_iorq_callback().set(FUNC(p8k_state::dma_io_w));

	z80ctc_device &ctc0(Z80CTC(config, m_ctc8[0], 1229000));    /* 1.22MHz clock */
	// Baud rate generators: the baud rate oscillator is the trigger input of the CTC
	// channels, their zero count outputs clock the SIO channels (WEGA sio.h):
	//   CTC1 ch0 = SIO0 A (tty0), ch1 = SIO0 B (tty1, console), ch2 = SIO1 A (tty2)
	//   CTC0 ch0 = SIO1 B (tty3); CTC0 also has the FDC and the system channel
	ctc0.intr_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	ctc0.set_reload_on_reset(true); // required by the monitor's hardware self-test

	z80ctc_device &ctc1(Z80CTC(config, m_ctc8[1], 1229000));    /* 1.22MHz clock */
	ctc1.intr_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	ctc1.set_reload_on_reset(true);

	for (uint32_t i = 2; i < 4; i++)
		Z80SIO(config, m_sio[i], 16_MHz_XTAL / 4).out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	add_tty(config, "tty0", 4);
	add_tty(config, "rs232", 5, p8k_console_devices, "adm31");   // tty1, the system console
	add_tty(config, "tty2", 6);
	add_tty(config, "tty3", 7);

	Z80PIO(config, m_pio0, 1229000);
	m_pio0->out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);

	z80pio_device &pio1(Z80PIO(config, m_pio1, 1229000));
	pio1.out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);

	Z80PIO(config, m_pio2, 1229000);
	m_pio2->out_int_callback().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	m_pio2->in_pa_callback().set_ioport("DSW");
	m_pio2->out_pa_callback().set(FUNC(p8k_state::fdc_motor_w));
	m_pio2->out_pb_callback().set(FUNC(p8k_state::fdc_reset_w));

	I8272A(config, m_i8272, 16_MHz_XTAL / 2, true);
	m_i8272->drq_wr_callback().set(m_dma, FUNC(z80dma_device::rdy_w));
	m_i8272->intrq_wr_callback().set(FUNC(p8k_state::fdc_irq));
	FLOPPY_CONNECTOR(config, "i8272:0", p8k_floppies, "525qd", floppy_image_device::default_mfm_floppy_formats);
	FLOPPY_CONNECTOR(config, "i8272:1", p8k_floppies, "525qd", floppy_image_device::default_mfm_floppy_formats);

	SOFTWARE_LIST(config, "flop_list").set_original("p8000_flop");
}

void p8k_state::p8k_16(machine_config &config)
{
	// the 16 bit system always consists of an 8 bit board and a 16 bit board
	// that are coupled through two PIOs
	p8k(config);

	// main memory of the memory cards: 1 MiB by default, "-ram 2m|4m|8m" for more (see the memory size notes above)
	RAM(config, m_ramdev).set_default_size("1M").set_extra_options("2M,4M,8M");

	/* 16 bit board: CPU and memory management */
	Z8001(config, m_cpu16, CLK_CPU);
	m_cpu16->set_addrmap(AS_PROGRAM, &p8k_state::addrmap_program);
	m_cpu16->set_addrmap(AS_DATA, &p8k_state::addrmap_data);
	m_cpu16->set_addrmap(z8001_device::AS_STACK, &p8k_state::addrmap_stack);
	m_cpu16->set_addrmap(AS_IO, &p8k_state::addrmap_io);
	m_cpu16->set_addrmap(z8001_device::AS_SIO, &p8k_state::addrmap_sio);
	m_cpu16->viack().set(FUNC(p8k_state::viack_r));
	m_cpu16->nviack().set(FUNC(p8k_state::nviack_r));
	m_cpu16->segtack().set(FUNC(p8k_state::segtack_r));
	m_cpu16->nmiack().set(FUNC(p8k_state::nmiack_r));
	m_cpu16->ns().set(FUNC(p8k_state::out_ns_cb));

	Z8010(config, m_mmu_code, CLK_CPU);
	m_mmu_code->out_segt_cb().set(FUNC(p8k_state::segt_interrupt));
	Z8010(config, m_mmu_data, CLK_CPU);
	m_mmu_data->out_segt_cb().set(FUNC(p8k_state::segt_interrupt));
	Z8010(config, m_mmu_stck, CLK_CPU);
	m_mmu_stck->out_segt_cb().set(FUNC(p8k_state::segt_interrupt));

	P8K_16_DAISY(config, m_daisy);
	m_daisy->set_daisy_config(p8k_16_daisy_chain);
	m_daisy->int_cb().set(FUNC(p8k_state::p8k_16_daisy_interrupt));

	/* peripheral hardware */
	// Baud rate generators (as on the System 8000 CPU board): the baud rate
	// oscillator is the trigger input of the CTC channels, their zero count
	// outputs clock the SIO channels.
	//   CTC0 ch0 = SIO0 A (tty4), ch1 = SIO0 B (tty5), ch2 = SIO1 A (tty6), CTC1 ch0 = SIO1 B (tty7)
	Z80CTC(config, m_ctc[0], CLK_CPU).intr_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));

	Z80CTC(config, m_ctc[1], CLK_CPU).intr_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));
	m_ctc[1]->zc_callback<2>().set(m_ctc[1], FUNC(z80ctc_device::trg3));

	// Real-time (line) clock: CTC 1 channels 2 & 3 are cascaded and run in
	// COUNTER mode, counting the oscillator fed to the CTC trigger input.
	// WEGA programs ch2 /256 and ch3 /80 (event.s) -> a 60 Hz jiffy interrupt.
	// The CTC derives the zero count from the clock rate.  Do not clock trg2 edge
	// by edge instead: 2.5 million timer events per second cost most of the speed.
	m_ctc[1]->set_clk<2>(CLK_CTC);

	for (uint32_t i = 0; i < 2; i++)
		Z80SIO(config, m_sio[i], CLK_CPU).out_int_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));
	add_tty(config, "tty4", 0);
	add_tty(config, "u_rs232", 1);   // tty5, the terminal of the 16 bit monitor when the 8 bit part is inactive
	add_tty(config, "tty6", 2);
	add_tty(config, "tty7", 3);

	// coupling PIOs: PIO0 sends to the 8 bit board, PIO1 receives from it
	Z80PIO(config, m_u_pio0, CLK_CPU);
	m_u_pio0->out_int_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));
	m_u_pio0->out_pb_callback().set([this] (uint8_t data) { coupling_update_8bit(); });
	m_u_pio0->in_pb_callback().set([this] () -> uint8_t { return (m_ardy1 ? 0x20 : 0) | (m_ardy0 ? 0x40 : 0); });
	m_u_pio0->out_ardy_callback().set(FUNC(p8k_state::coupling_ardy0_w));
	m_u_pio0->out_pa_callback().set([this] (uint8_t data) { m_u_pio0_a_bus = data; });

	Z80PIO(config, m_u_pio1, CLK_CPU);
	m_u_pio1->out_int_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));
	m_u_pio1->in_pa_callback().set([this] () { return m_p16a; });
	m_u_pio1->in_pb_callback().set([this] () -> uint8_t { return m_p16b & 0x7f; });
	m_u_pio1->out_ardy_callback().set(FUNC(p8k_state::coupling_ardy1_w));

	Z80PIO(config, m_u_pio2, CLK_CPU);
	m_u_pio2->out_int_callback().set(FUNC(p8k_state::p8k_16_daisy_interrupt));

	// Winchester controller (software emulation) on PIO2
	P8K_U130(config, m_u130, 0);
	P8K_WDC(config, m_wdc, 0);
	m_u_pio2->in_pa_callback().set(m_wdc, FUNC(p8k_wdc_device::data_r));
	m_u_pio2->in_pb_callback().set(m_wdc, FUNC(p8k_wdc_device::status_r));
	m_u_pio2->out_pb_callback().set(m_wdc, FUNC(p8k_wdc_device::control_w));
	m_wdc->status_cb().set(m_u_pio2, FUNC(z80pio_device::port_b_write));   // /ST0 = interrupt request

	// 8 bit side of the coupling
	m_pio0->in_pa_callback().set([this] () { return m_u_pio0_a_bus; });
	m_pio0->in_pb_callback().set(FUNC(p8k_state::coupling_pio0_b_r));
	m_pio0->out_ardy_callback().set(m_u_pio0, FUNC(z80pio_device::strobe_a));
}

/* ROM definition */
ROM_START( p8000 )
	// MON8 3.1 of an 8 bit only P8000 (it does not try to talk to a 16 bit board): dumped from the EPROMs of a real machine,
	// there is no release of these on the EAW floppies
	ROM_REGION( 0x2000, "maincpu", 0 )
	ROM_LOAD("mon8_1_3.1_nur8bit",  0x0000, 0x1000, CRC(a8e97c26) SHA1(ff98f97308e5d6bea002600a8c0703642abbf0d8))
	ROM_LOAD("mon8_2_3.1_nur8bit",  0x1000, 0x1000, CRC(060bb1b7) SHA1(123222076615cddad945afea37471af2806446b5))
ROM_END

ROM_START( p8000_16 )
	// MON8 3.1 for the 8 bit board coupled with a 16 bit board (starts it): file names as on the EAW UDOS and WEGA start floppies
	// (MON8_1_3.1, MON8_2_3.1); MON16 is MON16_*_3.1_UDOS on the WEGA start floppy
	ROM_REGION( 0x2000, "maincpu", 0 )
	ROM_LOAD("mon8_1_3.1",  0x0000, 0x1000, CRC(ad1bb118) SHA1(2332963acd74d5d1a009d9bce8a2b108de01d2a5))
	ROM_LOAD("mon8_2_3.1",  0x1000, 0x1000, CRC(daced7c2) SHA1(f1f778e72568961b448020fc543ed6e81bbe81b1))

	ROM_REGION16_BE( 0x4000, "cpu16", 0 )
	ROM_LOAD16_BYTE("mon16_1h_3.1", 0x0000, 0x1000, CRC(0c3c28da) SHA1(0cd35444c615b404ebb9cf80da788593e573ddb5))
	ROM_LOAD16_BYTE("mon16_1l_3.1", 0x0001, 0x1000, CRC(e8857bdc) SHA1(f89c65cbc479101130c71806fd3ddc28e6383f12))
	ROM_LOAD16_BYTE("mon16_2h_3.1", 0x2000, 0x1000, CRC(cddf58d5) SHA1(588bad8df75b99580459c7a8e898a3396907e3a4))
	ROM_LOAD16_BYTE("mon16_2l_3.1", 0x2001, 0x1000, CRC(395ee7aa) SHA1(d72fadb1608cd0915cd5ce6440897303ac5a12a6))
ROM_END

} // anonymous namespace


/* Driver */

//    YEAR  NAME      PARENT COMPAT MACHINE INPUT CLASS      INIT        COMPANY                                            FULLNAME                        FLAGS
COMP( 1989, p8000,    0,     0,     p8k,    p8k,  p8k_state, empty_init, "VEB Elektro-Apparate-Werke Berlin-Treptow (EAW)", "P8000 (8bit Board)",           MACHINE_SUPPORTS_SAVE)
COMP( 1989, p8000_16, p8000, 0,     p8k_16, p8k,  p8k_state, empty_init, "VEB Elektro-Apparate-Werke Berlin-Treptow (EAW)", "P8000 (8bit and 16bit Board)", MACHINE_SUPPORTS_SAVE)
