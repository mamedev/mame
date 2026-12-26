// license:BSD-3-Clause
// copyright-holders:Angelo Salese, AJR
/***************************************************************************

    Zenith Z-100

    The Z-100 was the assembled version of the Heath H-100, which came
    in kit form. There were two main versions of the computer, a low-profile,
    without a CRT monitor, and the "all-in-one", with a monochome CRT.

    Initially model numbers had standardized numbering with a two or three
    letter prefix, a 3 digit base, and a two digit suffix. The first letter
    of the prefix was either Z for Zenith (assembled) or H for Heath (kit).
    The second letter specified the disk drives: F for 48 tpi DS floppy or
    W for Winchester (hard-drive). An early version of the service manual
    specified 3 more letters, but not sure if they were ever sold: X for
    Customer OEM System, H for 96 tpi DS floppy, and E for 48 tpi SS Floppy.
    There are 4 base numbers: 100 for low-profile with monochome video board,
    110 for low-profile with color video board, 120 for all-in-one with
    monochome video, and 130 for all-in-one with color video board (for
    use with an external color monitor). For the suffix, the first number
    is the number of 64k memory banks, and the second number is the number
    of disk drives. Once new versions of the motherboard, which supported
    higher CPU speeds(8 MHz for the 8088), and higher capacity memory chips,
    model numbers deviated from the format specified above.

    15/07/2011 Skeleton driver.

    Commands:
    Press DELETE to abort boot, then press H to list all the commands.

    TODO:
    - implement S-100 bus features;
        - Move floppy controller to a card
    - add 8" drives and 96 tpi 5.25" drives to the floppy controller
    - memory test hangs on the first pass;
    - add winchester (hard drive)/controller option

============================================================================

Z207A       EQU 0B0H    ; Z-207 disk controller base port
                        ; (See DEFZ207 to program controller)
Z217A       EQU 0AEH    ; Z-217 disk controller base port
                        ; (See DEFZ217 to program controller)
ZGRNSEG     EQU 0E000H  ; Segment of green video plane
ZREDSEG     EQU 0D000H  ; Segment of red video plane
ZBLUSEG     EQU 0C000H  ; Segment of blue video plane
ZVIDEO      EQU 0D8H    ; Video 68A21 port
                        ; PA0 -> enable red display
                        ; PA1 -> enable green display
                        ; PA2 -> enable blue display
                        ; PA3 -> not flash screen
                        ; PA4 -> not write multiple red
                        ; PA5 -> not write multiple green
                        ; PA6 -> not write multiple blue
                        ; PA7 -> disable video RAM
                        ; PB7-PB0 -> LA15-LA8
                        ; CA1 - not used
                        ; CA2 -> clear screen
                        ; CB1 - not used
                        ; CB2 -> value to write (0 or 1) on clear screen
                        ; (see DEF6821 to program the 6821)
ZCRTC       EQU 0DCH    ; Video 6845 CRT-C port
                        ; (see DEF6845 to program the 6845)
ZLPEN       EQU 0DEH    ; Light pen latch
  ZLPEN_BIT   EQU 00000111B   ; Bit hit by pen
  ZLPEN_ROW   EQU 11110000B   ; Row hit by pen
ZPIA        EQU 0E0H    ; Parallel printer plus light pen and
                        ;  video vertical retrace 68A21 port
                        ; PA0 -> PDATA1
                        ; PA1 -> PDATA2
                        ; PA2 -> not STROBE
                        ; PA3 -> not INIT
                        ; PA4 <- VSYNC
                        ; PA5 -> clear VSYNC flip flop
                        ; PA6 <- light pen switch
                        ; PA7 -> clear light pen flip flop
                        ; PB0 <- BUSY
                        ; PB1 <- not ERROR
                        ; PB2 -> PDATA3
                        ; PB3 -> PDATA4
                        ; PB4 -> PDATA5
                        ; PB5 -> PDATA6
                        ; PB6 -> PDATA7
                        ; PB7 -> PDATA8
                        ; CA1 <- light pen hit (from flip flop)
                        ; CA2 <- VSYNC (from flip flop)
                        ; CB1 <- not ACKNLG
                        ; CB2 <- BUSY
                        ; (See DEF6821 to program the PIA)
ZTIMER      EQU 0E4H    ; Timer 8253 port
  ZTIMEVAL    EQU 2500  ; 100ms divide by N value
                        ; (See DEF8253 to program the 8253)
ZTIMERS     EQU 0FBH    ; Timer interrupt status port
  ZTIMERS0    EQU 001H  ; Timer 0 interrupt
  ZTIMERS2    EQU 002H  ; Timer 2 interrupt
ZSERA       EQU 0E8H    ; First 2661-2 serial port
ZSERB       EQU 0ECH    ; Second 2661-2 serial port
                        ; (See DEFEP2 to program 2661-2)
ZM8259A     EQU 0F2H    ; Master 8259A interrupt controller port
  ZINTEI      EQU 0     ; Parity error or S-100 pin 98 interrupt
  ZINTPS      EQU 1     ; Processor swap interrupt
  ZINTTIM     EQU 2     ; Timer interrupt
  ZINTSLV     EQU 3     ; Slave 8259A interrupt
  ZINTSA      EQU 4     ; Serial port A interrupt
  ZINTSB      EQU 5     ; Serial port B interrupt
  ZINTKD      EQU 6     ; Keyboard, Display, or Light pen interrupt
  ZINTPP      EQU 7     ; Parallel port interrupt
                        ; (See DEF8259A to program the 8259A)
  ZM8259AI    EQU 64    ; Base interrupt number for master
ZS8259A     EQU 0F0H    ; Secondary 8259A interrupt controller port
  ZS8259AI    EQU 72    ; Base interrupt number for slave
  BIOSAI      EQU ZS8259AI+8  ; Base of BIOS generated interrupts
ZKEYBRD     EQU 0F4H    ; Keyboard port
  ZKEYBRDD    EQU ZKEYBRD+0   ; Keyboard data port
  ZKEYBRDC    EQU ZKEYBRD+1   ; Keyboard command port
    ZKEYRES     EQU 0   ; Reset command
    ZKEYARD     EQU 1   ; Autorepeat on command
    ZKEYARF     EQU 2   ; Autorepeat off command
    ZKEYKCO     EQU 3   ; Key click on command
    ZKEYKCF     EQU 4   ; Key click off command
    ZKEYCF      EQU 5   ; Clear keyboard FIFO command
    ZKEYCLK     EQU 6   ; Generate a click sound command
    ZKEYBEP     EQU 7   ; Generate a beep sound command
    ZKEYEK      EQU 8   ; Enable keyboard command
    ZKEYDK      EQU 9   ; Disable keyboard command
    ZKEYUDM     EQU 10  ; Enter UP/DOWN mode command
    ZKEYNSM     EQU 11  ; Enter normal scan mode command
    ZKEYEI      EQU 12  ; Enable keyboard interrupts command
    ZKEYDI      EQU 13  ; Disable keyboard interrupts command
  ZKEYBRDS    EQU ZKEYBRD+1   ; Keyboard status port
    ZKEYOBF     EQU 01H ; Output buffer not empty
    ZKEYIBF     EQU 02H ; Input buffer full
ZMCL        EQU 0FCH    ; Memory control latch
  ZMCLMS      EQU 00000011B   ; Map select mask
    ZSM0        EQU 0   ; Map select 0
    ZSM1        EQU 1   ; Map select 1
    ZSM2        EQU 2   ; Map select 2
    ZSM3        EQU 3   ; Map select 3
  ZMCLRM      EQU 00001100B   ; Monitor ROM mapping mask
    ZRM0        EQU 0*4 ; Power up mode - ROM everywhere on reads
    ZRM1        EQU 1*4 ; ROM at top of every 64K page
    ZRM2        EQU 2*4 ; ROM at top of 8088's addr space
    ZRM3        EQU 3*4 ; Disable ROM
  ZMCLPZ      EQU 00010000B   ; 0=Set Parity to the zero state
  ZMCLPK      EQU 00100000B   ; 0=Disable parity checking circuity
  ZMCLPF      EQU 01000000B   ; 0=Disable parity error flag
Z205BA      EQU 098H    ; Base address for Z-205 boards
  Z205BMC     EQU 8     ; Maximum of 8 Z-205 boards installed
ZHAL        EQU 0FDH    ; Hi-address latch
  ZHAL85      EQU 0FFH  ; 8085 Mask
  ZHAL88      EQU 0F0H  ; 8088 Mask
ZPSP        EQU 0FEH    ; Processor swap port
  ZPSPPS      EQU 10000000B   ; Processor select (0=8085, 1=8088)
  ZPSPPS5     EQU 00000000B   ; Select 8085
  ZPSPPS8     EQU 10000000B   ; Select 8088
  ZPSPSI      EQU 00000010B   ; Generate interrupt on swapping
  ZPSPI8      EQU 00000001B   ; 8088 processes all interrupts
ZDIPSW      EQU 0FFH    ; Configuration dip switches
  ZDIPSWBOOT  EQU 00000111B   ; Boot device field
  ZDIPSWAB    EQU 00001000B   ; 1=Auto boot(0=Manual boot)
  ZDIPSWRES   EQU 01110000B   ; Reserved
  ZDIPSWHZ    EQU 10000000B   ; 1=50Hz(0=60HZ)

Motherboard Jumpers

  J101/J102  MTR-100 ROM size
    0   0        8K
    0   1       16K
    1   1       32K
  J103  Ligt pen transistion to cause interrupt
    on negative-going edge (default)
    on positive-going edge
  J104 NMI for 8085 when power fail signal (PWRFAIL*) is active
    No Jumper or left jumper  - disabled (default)
    foil cut and right jumper - enabled
  J105 Test input to 8088
    jumper    - Test input is grounded
    No jumper - Test input is high (default)
  J106 Factory test use only
  J107 Mainboard driving S-100 MWRT signal
    No jumper      - Yes (deafault)
    Foil trace cut - No
  J108 Serial port B transmitter is empty interrupt
    No jumper      - No interrupt
    Jumper         - TXEMT active causes interrupts in addition to normal interrupts
  J109 Serial port A DCD input tied to
    Position 1 - DCD to RTS
    Position 2 - DCD to ground
  J110 Serial port A transmitter is empty interrupt
    No jumper      - No interrupt
    Jumper         - TXEMT active causes interrupts in addition to normal interrupts
  J111 Serial port A CTS
    Position 1 - CTS to RTS
    Position 2 - CTS to ground

  ****************************************************************************/

#include "emu.h"

#include "cpu/i86/i86.h"
#include "cpu/i8085/i8085.h"
#include "cpu/mcs48/mcs48.h"
#include "bus/centronics/ctronics.h"
//#include "bus/rs232/rs232.h"
//#include "bus/s100/s100.h"
#include "imagedev/floppy.h"
#include "machine/74123.h"
#include "machine/6821pia.h"
#include "machine/input_merger.h"
#include "machine/pit8253.h"
#include "machine/pic8259.h"
#include "machine/rescap.h"
#include "machine/scn_pci.h"
#include "machine/wd_fdc.h"
#include "sound/beep.h"
#include "video/mc6845.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include <algorithm>
#include <bit>


// Single Step
#define LOG_KBD    (1U << 1)
#define LOG_INTR   (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"

#define LOGKBD(...)    LOGMASKED(LOG_KBD,    __VA_ARGS__)
#define LOGINTR(...)   LOGMASKED(LOG_INTR,   __VA_ARGS__)

#ifdef _MSC_VER
#define FUNCNAME __func__
#else
#define FUNCNAME __PRETTY_FUNCTION__
#endif


namespace {

class z100_state : public driver_device, public device_memory_interface
{
public:
	z100_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, device_memory_interface(mconfig, *this)
		, m_sysbus_config("sysbus", ENDIANNESS_LITTLE, 8, 24, 0, address_map_constructor(FUNC(z100_state::sysbus_mem), this))
		, m_maincpu(*this, "maincpu")
		, m_sec_cpu(*this, "sec_cpu")
		, m_rom_view(*this, "rom_view")
		, m_ram(*this, "ram")
		, m_memdec(*this, "memdec")
		, m_pia(*this, "pia%u", 0U)
		, m_picm(*this, "pic8259_master")
		, m_pics(*this, "pic8259_slave")
		, m_pit(*this, "pit")
		, m_fdc(*this, "z207_fdc")
		, m_floppies(*this, "z207_fdc:%u", 0U)
		, m_epci(*this, "epci%u", 0U)
		, m_keyclick(*this, "keyclick")
		, m_keybeep(*this, "keybeep")
		, m_beeper(*this, "beeper")
		, m_crtc(*this, "crtc")
		, m_palette(*this, "palette")
		, m_vrmm(*this, "vrmm")
		, m_vram_config(*this, "VRAM")
		, m_kbdc(*this, "kbdc")
		, m_keys(*this, "COL%u", 0U)
		, m_ctrl(*this, "CTRL")
	{ }

	void z100(machine_config &config);

	DECLARE_INPUT_CHANGED_MEMBER(kbd_reset);

private:
	// Z-207 one-shot (U15), "about 18 seconds" according to the service manual
	static constexpr attotime MOTOR_DELAY = attotime::from_seconds(18);

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;

	virtual space_config_vector memory_space_config() const override ATTR_COLD;

	u8 i8088_mem_r(offs_t offset);
	void i8088_mem_w(offs_t offset, u8 data);
	u8 i8085_mem_r(offs_t offset);
	void i8085_mem_w(offs_t offset, u8 data);
	offs_t ram_map(offs_t offset) const;
	u8 ram_r(offs_t offset);
	void ram_w(offs_t offset, u8 data);
	void memory_ctrl_w(u8 data);
	void high_addr_w(u8 data);
	void cpu_swap_w(u8 data);
	void pic_int_w(int state);
	void update_cpus();
	offs_t vram_map(offs_t offset) const;
	u8 z100_vram_r(offs_t offset);
	void z100_vram_w(offs_t offset, u8 data);
	void kbd_col_w(u8 data);
	u8 kbd_rows_r();
	int kbd_shift_row_r();
	void beep_update(int state);
	bool fdc_wait();
	void fdc_ready_w(int state);
	u8 fdc_data_r();
	void fdc_data_w(u8 data);
	void floppy_ctrl_w(u8 data);
	u8 floppy_status_r();
	void floppy_motor_update();
	TIMER_CALLBACK_MEMBER(floppy_motor_delay);
	u8 tmr_status_r();
	void tmr_status_w(u8 data);
	void timer_flipflop0_w(int state);
	void timer_flipflop1_w(int state);
	void vidint_w(int state);
	void vidint_enable_w(int state);

	u8 get_slave_ack(offs_t offset);
	void video_pia_A_w(u8 data);
	void video_pia_B_w(u8 data);
	void video_pia_CA2_w(int state);
	void video_pia_CB2_w(int state);

	MC6845_UPDATE_ROW(update_row);

	void z100_io(address_map &map) ATTR_COLD;
	void sysbus_mem(address_map &map) ATTR_COLD;
	void i8088_mem(address_map &map) ATTR_COLD;
	void i8085_mem(address_map &map) ATTR_COLD;

	address_space_config m_sysbus_config;
	memory_access<24, 0, 0, ENDIANNESS_LITTLE>::specific m_sysbus;

	required_device<i8088_cpu_device> m_maincpu;
	required_device<i8085a_cpu_device> m_sec_cpu;
	memory_view m_rom_view;
	required_shared_ptr<u8> m_ram;
	required_region_ptr<u8> m_memdec;
	required_device_array<pia6821_device, 2> m_pia;
	required_device<pic8259_device> m_picm;
	required_device<pic8259_device> m_pics;
	required_device<pit8253_device> m_pit;
	required_device<fd1797_device> m_fdc;
	required_device_array<floppy_connector, 4> m_floppies;
	required_device_array<scn2661b_device, 2> m_epci;
	required_device<ttl74123_device> m_keyclick;
	required_device<ttl74123_device> m_keybeep;
	required_device<beep_device> m_beeper;
	required_device<mc6845_device> m_crtc;
	required_device<palette_device> m_palette;
	required_region_ptr<u8> m_vrmm;
	required_ioport m_vram_config;
	required_device<i8041a_device> m_kbdc;
	required_ioport_array<16> m_keys;
	required_ioport m_ctrl;

	std::unique_ptr<u8[]> m_gvram;
	std::unique_ptr<u32[]> m_parity;
	u8 m_kbd_col;
	bool m_vram_enable;
	bool m_vram_64k;
	u8 m_gbank;
	u8 m_display_mask;
	bool m_flash;
	u8 m_clr_val;
	u8 m_tmr_status;
	u8 m_start_addr;
	bool m_vidint_enable;
	u8 m_memory_ctrl;
	u8 m_high_addr;
	bool m_i8088_selected;
	bool m_int_mask;
	bool m_pic_int;
	u8 m_floppy_ctrl;
	bool m_motor_delay_active;

	emu_timer *m_motor_delay_timer;
};


void z100_state::machine_start()
{
	space(AS_PROGRAM).specific(m_sysbus);

	u32 parity_size = m_ram.bytes() / 32;

	m_parity = make_unique_clear<u32[]>(parity_size);

	m_pic_int = false;
	m_floppy_ctrl = 0;
	m_motor_delay_active = false;
	m_motor_delay_timer = timer_alloc(FUNC(z100_state::floppy_motor_delay), this);

	save_item(NAME(m_kbd_col));
	save_item(NAME(m_vram_enable));
	save_item(NAME(m_vram_64k));
	save_item(NAME(m_gbank));
	save_item(NAME(m_display_mask));
	save_item(NAME(m_flash));
	save_item(NAME(m_clr_val));
	save_item(NAME(m_tmr_status));
	save_item(NAME(m_start_addr));
	save_item(NAME(m_vidint_enable));
	save_item(NAME(m_memory_ctrl));
	save_item(NAME(m_high_addr));
	save_item(NAME(m_i8088_selected));
	save_item(NAME(m_int_mask));
	save_item(NAME(m_pic_int));
	save_item(NAME(m_floppy_ctrl));
	save_item(NAME(m_motor_delay_active));
	save_pointer(NAME(m_parity), parity_size);
}

void z100_state::device_post_load()
{
	// wd_fdc doesn't save its drive or clock; reconnect them from the floppy control latch
	floppy_ctrl_w(m_floppy_ctrl);
}

void z100_state::video_start()
{
	m_gvram = make_unique_clear<u8[]>(0x30000);

	save_pointer(NAME(m_gvram), 0x30000);

	m_vidint_enable = false;
}

device_memory_interface::space_config_vector z100_state::memory_space_config() const
{
	return space_config_vector{ std::make_pair(AS_PROGRAM, &m_sysbus_config) };
}

u8 z100_state::i8088_mem_r(offs_t offset)
{
	return m_sysbus.read_byte(BIT(m_high_addr, 4, 4) << 20 | offset);
}

void z100_state::i8088_mem_w(offs_t offset, u8 data)
{
	m_sysbus.write_byte(BIT(m_high_addr, 4, 4) << 20 | offset, data);
}

u8 z100_state::i8085_mem_r(offs_t offset)
{
	return m_sysbus.read_byte(m_high_addr << 16 | offset);
}

void z100_state::i8085_mem_w(offs_t offset, u8 data)
{
	m_sysbus.write_byte(m_high_addr << 16 | offset, data);
}

offs_t z100_state::ram_map(offs_t offset) const
{
	// The memory decoder PROM has an active low select for each of the three 64K banks on the main board.
	// None of them is selected from 192K to 256K, which is left to an expansion card.
	u8 const select = m_memdec[BIT(m_memory_ctrl, 0, 2) << 6 | BIT(offset, 12, 6)];

	return std::countr_one(u8(select & 7)) << 16 | BIT(offset, 0, 16);
}

u8 z100_state::ram_r(offs_t offset)
{
	offset = ram_map(offset);

	if (!machine().side_effects_disabled() && BIT(m_memory_ctrl, 5))
	{
		u32 parity = m_parity[offset >> 5];
		if (BIT(parity, offset & 31))
			m_picm->ir0_w(1);
	}

	return m_ram[offset];
}

void z100_state::ram_w(offs_t offset, u8 data)
{
	offset = ram_map(offset);

	u32 &parity = m_parity[offset >> 5];

	if (!BIT(m_memory_ctrl, 4) && BIT(std::popcount(data), 0))
		parity |= 1 << (offset & 31);
	else if (parity != 0)
		parity &= ~(1 << (offset & 31));

	m_ram[offset] = data;
}

void z100_state::memory_ctrl_w(u8 data)
{
	// 7654 3210
	// xx-- ---- -> not stored: the latch (U176) only holds D5-D0, though the software defines bit 6 as
	//              "0 = disable parity error flag" (ZMCLPF)
	// --x- ---- -> 0 = disable parity checking and clear the parity error
	// ---x ---- -> 0 = force the parity bits to zero
	// ---- xx-- -> ROM: 0 = all reads, 1 = top of every 64K, 2 = top of the first 1M, 3 = disabled
	// ---- --xx -> RAM: 0 = contiguous, 1 = swap first 48K of banks 0 and 1,
	//              2 = swap first 48K of banks 0 and 2, 3 = swap 4K-60K of banks 0 and 1

	m_memory_ctrl = data & 0x3f;

	if (BIT(data, 2, 2) == 3)
		m_rom_view.disable();
	else
		m_rom_view.select(BIT(data, 2, 2));

	if (!BIT(data, 5))
		m_picm->ir0_w(0);
}

void z100_state::high_addr_w(u8 data)
{
	// 7654 3210
	// xxxx ---- -> A23-A20
	// ---- xxxx -> A19-A16, only used by the 8085

	m_high_addr = data;
}

void z100_state::cpu_swap_w(u8 data)
{
	// 7654 3210
	// x--- ---- -> 0 = select the 8085, 1 = select the 8088
	// ---- --x- -> generate a swap interrupt
	// ---- ---x -> 0 = the selected CPU handles interrupts, 1 = interrupts select the 8088

	m_i8088_selected = BIT(data, 7);
	m_int_mask = BIT(data, 0);

	update_cpus();

	m_picm->ir1_w(BIT(data, 1));
}

void z100_state::pic_int_w(int state)
{
	if (m_pic_int != bool(state))
	{
		m_pic_int = bool(state);
		update_cpus();
	}
}

void z100_state::update_cpus()
{
	if (m_pic_int && m_int_mask)
		m_i8088_selected = true;

	m_maincpu->set_input_line(INPUT_LINE_IRQ0, (m_pic_int && m_i8088_selected) ? ASSERT_LINE : CLEAR_LINE);
	m_sec_cpu->set_input_line(I8085_INTR_LINE, (m_pic_int && !m_i8088_selected) ? ASSERT_LINE : CLEAR_LINE);

	// the CPU that isn't selected is held, and continues from where it was when it's selected again
	if (m_i8088_selected)
	{
		m_sec_cpu->suspend(SUSPEND_REASON_HALT, true);
		m_maincpu->resume(SUSPEND_REASON_HALT);
	}
	else
	{
		m_maincpu->suspend(SUSPEND_REASON_HALT, true);
		m_sec_cpu->resume(SUSPEND_REASON_HALT);
	}
}

MC6845_UPDATE_ROW(z100_state::update_row)
{
	u32 *const pix = &bitmap.pix(y);
	const u16 amask = m_vram_64k ? 0xfff : 0x7ff;

	for (int x = 0; x < x_count; x++)
	{
		for (int xi = 0; xi < 8; xi++)
		{
			int dot = 0;

			if (m_flash)
			{
				dot = m_display_mask;
			}
			else
			{
				for (int i = 0; i < 3; i++)
					dot |= ((m_gvram[((x + ma) & amask) << 4 | (ra & 0xf) | (0x10000 * i)] >> (7 - xi)) & 1) << i; // b, r, g

				if (x == cursor_x)
					dot ^= 7;

				dot &= m_display_mask;
			}

			pix[x * 8 + xi] = m_palette->pen(dot);
		}
	}
}

offs_t z100_state::vram_map(offs_t offset) const
{
	// Translate logical address to physical address
	return BIT(offset, 16, 2) << 16 | BIT(offset, 0, 4) << 4 | BIT(offset, 7, 4)
		| ((m_vrmm[BIT(offset, 11, 5) << 3 | BIT(offset, 4, 3)] + m_start_addr) & (m_vram_64k ? 0xff : 0x7f)) << 8;
}

u8 z100_state::z100_vram_r(offs_t offset)
{
	return m_gvram[vram_map(offset)];
}

void z100_state::z100_vram_w(offs_t offset, u8 data)
{
	if(m_vram_enable)
	{
		offset = vram_map(offset);
		m_gvram[offset] = data;

		offset &= 0xffff;

		for (int i = 0; i < 3; i++)
		{
			if (BIT(m_gbank, i))
			{
				m_gvram[offset + 0x10000 * i] = data;
			}
		}
	}
}

void z100_state::sysbus_mem(address_map &map)
{
	map.unmap_value_high();
	map(0x000000, 0x03ffff).rw(FUNC(z100_state::ram_r), FUNC(z100_state::ram_w)).share("ram"); // 192 KB on the main board, plus a 64 KB expansion card
//  map(0x0b0000, 0x0bffff).rom(); // expansion ROM
	map(0x0c0000, 0x0effff).rw(FUNC(z100_state::z100_vram_r), FUNC(z100_state::z100_vram_w)); // Blue / Red / Green
//  map(0x0f0000, 0x0f0fff) // network card (NET-100)
//  map(0x0f4000, 0x0f7fff) // MTRET-100 Firmware I expansion ROM
//  map(0x0f8000, 0x0fbfff) // MTRET-100 Firmware II expansion ROM check ID 0x4550

	// The top 32K selector PAL (444-129-1) enables the ROM for reads only, writes go to the RAM.
	// J101 disconnects A14 from 8K and 16K ROMs.
	map(0x000000, 0xffffff).view(m_rom_view);
	m_rom_view[0](0x000000, 0x003fff).mirror(0xffc000).rom().region("ipl", 0);
	m_rom_view[1](0x008000, 0x00bfff).mirror(0xff4000).rom().region("ipl", 0);
	m_rom_view[2](0x0f8000, 0x0fbfff).mirror(0x004000).rom().region("ipl", 0);
}

void z100_state::i8088_mem(address_map &map)
{
	map(0x00000, 0xfffff).rw(FUNC(z100_state::i8088_mem_r), FUNC(z100_state::i8088_mem_w));
}

void z100_state::i8085_mem(address_map &map)
{
	map(0x0000, 0xffff).rw(FUNC(z100_state::i8085_mem_r), FUNC(z100_state::i8085_mem_w));
}

void z100_state::kbd_col_w(u8 data)
{
	LOGKBD("%s: 0x%02x\n", FUNCNAME, data);

	m_kbd_col = BIT(data, 0, 4);

	m_keyclick->b_w(BIT(data, 7));
	m_keybeep->a_w((data & 0x82) == 0);
}

u8 z100_state::kbd_rows_r()
{
	if (m_kbd_col < 0x0c)
	{
		u8 val = m_keys[m_kbd_col]->read();

		LOGKBD("%s: 0x%02x\n", FUNCNAME, val);

		return val;
	}

	return 0xff;
}

int z100_state::kbd_shift_row_r()
{
	if ((m_kbd_col & 0x0c) == 0x0c)
	{
		u8 val = m_keys[m_kbd_col]->read();

		LOGKBD("%s: 0x%02x\n", FUNCNAME, val);

		return val;
	}

	return 1;
}

void z100_state::beep_update(int state)
{
	m_beeper->set_state(m_keyclick->q_r() | m_keybeep->q_r());
}

bool z100_state::fdc_wait()
{
	// when WAITEN is set, data register accesses are stretched until the 1797 raises DRQ or INTRQ
	if (!BIT(m_floppy_ctrl, 6) || m_fdc->drq_r() || m_fdc->intrq_r())
		return false;

	if (m_i8088_selected)
	{
		// TODO: hold the 8088 with READY too, once the i86 core has a READY input
		m_maincpu->defer_access();
	}
	else
	{
		m_sec_cpu->set_input_line(I8085_READY_LINE, CLEAR_LINE);
		m_sec_cpu->retry_access();
	}
	return true;
}

void z100_state::fdc_ready_w(int state)
{
	// DRQ or INTRQ ends the wait
	if (state)
		m_sec_cpu->set_input_line(I8085_READY_LINE, ASSERT_LINE);
}

u8 z100_state::fdc_data_r()
{
	if (!machine().side_effects_disabled() && fdc_wait())
		return 0xff;

	return m_fdc->data_r();
}

void z100_state::fdc_data_w(u8 data)
{
	if (fdc_wait())
		return;

	m_fdc->data_w(data);
}

void z100_state::floppy_ctrl_w(u8 data)
{
	// 7654 3210
	// x--- ---- -> single density
	// -x-- ---- -> enable wait states for data register accesses
	// --x- ---- -> run the 1797 at 8" speed, for fast stepping 5.25" drives
	// ---x ---- -> write precompensation (5.25": disable, 8": tracks 44-76 only)
	// ---- x--- -> enable the drive selected by bits 0-2
	// ---- -x-- -> 0 = 5.25" drives, 1 = 8" drives
	// ---- --xx -> drive select

	bool const prev_selected = BIT(m_floppy_ctrl, 2, 2) == 2;
	bool const selected = BIT(data, 2, 2) == 2;

	// clearing WAITEN ends any wait
	if (BIT(m_floppy_ctrl, 6) && !BIT(data, 6))
		m_sec_cpu->set_input_line(I8085_READY_LINE, ASSERT_LINE);

	m_floppy_ctrl = data;

	m_fdc->dden_w(BIT(data, 7));
	m_fdc->set_unscaled_clock((BIT(data, 2) || BIT(data, 5)) ? 4_MHz_XTAL / 2 : 4_MHz_XTAL / 4);

	// only the 8" drive interface has a READY signal
	m_fdc->set_force_ready(!BIT(data, 2));

	// TODO: 8" drives
	m_fdc->set_floppy(selected ? m_floppies[BIT(data, 0, 2)]->get_device() : nullptr);

	// the 5.25" motors are kept running for a while after the drives are deselected
	if (prev_selected && !selected)
	{
		m_motor_delay_active = true;
		m_motor_delay_timer->adjust(MOTOR_DELAY);
	}

	floppy_motor_update();
}

u8 z100_state::floppy_status_r()
{
	// 7654 3210
	// x--- ---- -> 1797 DRQ
	// -x-- ---- -> 8" diskette is two-sided
	// ---x ---- -> DIP switch section 1 (5.25" drives need write precompensation)
	// ---- x--- -> DIP switch section 0 (5.25" drives are 96 tpi)
	// ---- --x- -> 5.25" motor on delay is active
	// ---- ---x -> 1797 INTRQ

	return (m_fdc->drq_r() ? 0x80 : 0x00)
		| (m_motor_delay_active ? 0x02 : 0x00)
		| (m_fdc->intrq_r() ? 0x01 : 0x00);
}

void z100_state::floppy_motor_update()
{
	bool const motor_on = (BIT(m_floppy_ctrl, 2, 2) == 2) || m_motor_delay_active;

	for (auto &connector : m_floppies)
	{
		floppy_image_device *const floppy = connector->get_device();
		if (floppy)
			floppy->mon_w(!motor_on);
	}
}

TIMER_CALLBACK_MEMBER(z100_state::floppy_motor_delay)
{
	m_motor_delay_active = false;
	floppy_motor_update();
}

u8 z100_state::tmr_status_r()
{
	return m_tmr_status;
}

void z100_state::tmr_status_w(u8 data)
{
	m_tmr_status &= BIT(data, 0, 2);

	if (m_tmr_status == 0)
		m_picm->ir2_w(0);
}

void z100_state::timer_flipflop0_w(int state)
{
	if (state)
	{
		m_tmr_status |= 1;
		m_picm->ir2_w(1);
	}
}

void z100_state::timer_flipflop1_w(int state)
{
	if (state)
	{
		m_tmr_status |= 2;
		m_picm->ir2_w(1);
	}
}

void z100_state::vidint_w(int state)
{
	m_pia[1]->pa4_w(state);

	if (state && m_vidint_enable)
		m_pia[1]->ca2_w(1);
}

void z100_state::vidint_enable_w(int state)
{
	m_vidint_enable = bool(state);

	if (!m_vidint_enable)
		m_pia[1]->ca2_w(0);
}

void z100_state::z100_io(address_map &map)
{
	map.unmap_value_high();
	map.global_mask(0xff);
//  map(0x00, 0x3f) reserved for non-ZDS vendors
//  map(0x40, 0x5f) secondary Multiport card (Z-204)
//  map(0x60, 0x7f) primary Multiport card (Z-204)
//  map(0x80, 0x83) development board
//  map(0x98, 0x9f) Z-205 expansion memory boards
//  map(0xa0, 0xa3) network card (NET-100)
//  map(0xa4, 0xa7) gateway (reserved)
//  map(0xac, 0xad) Z-217 secondary disk controller (winchester)
//  map(0xae, 0xaf) Z-217 primary disk controller (winchester)
	map(0xb0, 0xb2).rw(m_fdc, FUNC(fd1797_device::read), FUNC(fd1797_device::write)); // Z-207 primary disk controller
	map(0xb3, 0xb3).rw(FUNC(z100_state::fdc_data_r), FUNC(z100_state::fdc_data_w));
	map(0xb4, 0xb4).w(FUNC(z100_state::floppy_ctrl_w));
	map(0xb5, 0xb5).r(FUNC(z100_state::floppy_status_r));
//  z-207 secondary disk controller (wd1797)
//  map(0xcd, 0xce) ET-100 CRT Controller
//  map(0xd4, 0xd7) ET-100 Trainer Parallel I/O
	map(0xd8, 0xdb).rw(m_pia[0], FUNC(pia6821_device::read), FUNC(pia6821_device::write)); //video board
	map(0xdc, 0xdc).w(m_crtc, FUNC(mc6845_device::address_w));
	map(0xdd, 0xdd).w(m_crtc, FUNC(mc6845_device::register_w));
//  map(0xde, 0xde) light pen
	map(0xe0, 0xe3).rw(m_pia[1], FUNC(pia6821_device::read), FUNC(pia6821_device::write)); //main board
	map(0xe4, 0xe7).rw(m_pit, FUNC(pit8253_device::read), FUNC(pit8253_device::write));
	map(0xe8, 0xeb).rw(m_epci[0], FUNC(scn2661b_device::read), FUNC(scn2661b_device::write));
	map(0xec, 0xef).rw(m_epci[1], FUNC(scn2661b_device::read), FUNC(scn2661b_device::write));
	map(0xf0, 0xf1).rw(m_pics, FUNC(pic8259_device::read), FUNC(pic8259_device::write));
	map(0xf2, 0xf3).rw(m_picm, FUNC(pic8259_device::read), FUNC(pic8259_device::write));
	map(0xf4, 0xf5).rw(m_kbdc, FUNC(i8041a_device::upi41_master_r), FUNC(i8041a_device::upi41_master_w));
//  map(0xf6, 0xf6) expansion ROM is present (bit 0, active low)
	map(0xfb, 0xfb).rw(FUNC(z100_state::tmr_status_r), FUNC(z100_state::tmr_status_w));
	map(0xfc, 0xfc).w(FUNC(z100_state::memory_ctrl_w));
	map(0xfd, 0xfd).w(FUNC(z100_state::high_addr_w));
	map(0xfe, 0xfe).w(FUNC(z100_state::cpu_swap_w));
	map(0xff, 0xff).portr("S101");
}

INPUT_CHANGED_MEMBER(z100_state::kbd_reset)
{
	if (m_ctrl->read() == 0)
		reset();
}

// Input ports
INPUT_PORTS_START( z100 )
	PORT_START("COL0") // 15
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('a') PORT_CHAR('A') PORT_CODE(KEYCODE_A)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('s') PORT_CHAR('S') PORT_CODE(KEYCODE_S)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('d') PORT_CHAR('D') PORT_CODE(KEYCODE_D)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('f') PORT_CHAR('F') PORT_CODE(KEYCODE_F)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('g') PORT_CHAR('G') PORT_CODE(KEYCODE_G)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('h') PORT_CHAR('H') PORT_CODE(KEYCODE_H)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('j') PORT_CHAR('J') PORT_CODE(KEYCODE_J)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('k') PORT_CHAR('K') PORT_CODE(KEYCODE_K)

	PORT_START("COL1") // 11
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('q') PORT_CHAR('Q') PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('w') PORT_CHAR('W') PORT_CODE(KEYCODE_W)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('e') PORT_CHAR('E') PORT_CODE(KEYCODE_E)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('r') PORT_CHAR('R') PORT_CODE(KEYCODE_R)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('t') PORT_CHAR('T') PORT_CODE(KEYCODE_T)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('y') PORT_CHAR('Y') PORT_CODE(KEYCODE_Y)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('u') PORT_CHAR('U') PORT_CODE(KEYCODE_U)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('i') PORT_CHAR('I') PORT_CODE(KEYCODE_I)

	PORT_START("COL2") // 16
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('z') PORT_CHAR('Z') PORT_CODE(KEYCODE_Z)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('x') PORT_CHAR('X') PORT_CODE(KEYCODE_X)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('c') PORT_CHAR('C') PORT_CODE(KEYCODE_C)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('v') PORT_CHAR('V') PORT_CODE(KEYCODE_V)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('b') PORT_CHAR('B') PORT_CODE(KEYCODE_B)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('n') PORT_CHAR('N') PORT_CODE(KEYCODE_N)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('m') PORT_CHAR('M') PORT_CODE(KEYCODE_M)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('l') PORT_CHAR('L') PORT_CODE(KEYCODE_L)

	PORT_START("COL3") // 13
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('p') PORT_CHAR('P') PORT_CODE(KEYCODE_P)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('o') PORT_CHAR('O') PORT_CODE(KEYCODE_O)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("COL4") // 9
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("F0")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F1)) PORT_CODE(KEYCODE_F1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F2)) PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F3)) PORT_CODE(KEYCODE_F3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F4)) PORT_CODE(KEYCODE_F4)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F5)) PORT_CODE(KEYCODE_F5)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F6)) PORT_CODE(KEYCODE_F6)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F7)) PORT_CODE(KEYCODE_F7)

	PORT_START("COL5") // 12
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Del/Ins Char") PORT_CODE(KEYCODE_F14)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Del/Ins Line") PORT_CODE(KEYCODE_F13)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F12)) PORT_CODE(KEYCODE_F12)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F11)) PORT_CODE(KEYCODE_F11)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F10)) PORT_CODE(KEYCODE_F10)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F9)) PORT_CODE(KEYCODE_F9)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(F8)) PORT_CODE(KEYCODE_F8)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("COL6") // 17
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(HOME)) PORT_CODE(KEYCODE_HOME)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(7_PAD)) PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(4_PAD)) PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(1_PAD)) PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(RIGHT)) PORT_CODE(KEYCODE_RIGHT)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(9_PAD)) PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(6_PAD)) PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(3_PAD)) PORT_CODE(KEYCODE_3_PAD)

	PORT_START("COL7") // 18
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(LEFT)) PORT_CODE(KEYCODE_LEFT)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(8_PAD)) PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(5_PAD)) PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(2_PAD)) PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(UP)) PORT_CODE(KEYCODE_UP)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(DOWN)) PORT_CODE(KEYCODE_DOWN)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(MINUS_PAD)) PORT_CODE(KEYCODE_MINUS_PAD)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(ENTER_PAD)) PORT_CODE(KEYCODE_ENTER_PAD)

	PORT_START("COL8") // 3
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Break")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Help")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(' ') PORT_CODE(KEYCODE_SPACE)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(0x0a) PORT_CODE(KEYCODE_RALT) PORT_NAME("Line Feed")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('\\') PORT_CHAR('|') PORT_CODE(KEYCODE_BACKSLASH)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(DEL)) PORT_CODE(KEYCODE_DEL) PORT_NAME("Delete")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(0_PAD)) PORT_CODE(KEYCODE_0_PAD)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(DEL_PAD)) PORT_CODE(KEYCODE_DEL_PAD)

	PORT_START("COL9") // 7
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(0x1b) PORT_CODE(KEYCODE_ESC)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(0x09) PORT_CODE(KEYCODE_TAB)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(',') PORT_CHAR('<') PORT_CODE(KEYCODE_COMMA)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(0x0d) PORT_CODE(KEYCODE_ENTER) PORT_NAME("Return")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('/') PORT_CHAR('?') PORT_CODE(KEYCODE_SLASH)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('.') PORT_CHAR('>') PORT_CODE(KEYCODE_STOP)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(';') PORT_CHAR(':') PORT_CODE(KEYCODE_COLON)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('\'') PORT_CHAR('"') PORT_CODE(KEYCODE_QUOTE)

	PORT_START("COL10") // 10
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('1') PORT_CHAR('!') PORT_CODE(KEYCODE_1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('2') PORT_CHAR('@') PORT_CODE(KEYCODE_2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('3') PORT_CHAR('#') PORT_CODE(KEYCODE_3)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('4') PORT_CHAR('$') PORT_CODE(KEYCODE_4)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('5') PORT_CHAR('%') PORT_CODE(KEYCODE_5)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('6') PORT_CHAR('^') PORT_CODE(KEYCODE_6)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('7') PORT_CHAR('&') PORT_CODE(KEYCODE_7)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('8') PORT_CHAR('*') PORT_CODE(KEYCODE_8)

	PORT_START("COL11") // 14
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(0x08) PORT_CODE(KEYCODE_BACKSPACE) PORT_NAME("Back Space")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('`') PORT_CHAR('~') PORT_CODE(KEYCODE_TILDE) // ~ key is between BS and =
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('=') PORT_CHAR('+') PORT_CODE(KEYCODE_EQUALS)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('-') PORT_CHAR('_') PORT_CODE(KEYCODE_MINUS)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('0') PORT_CHAR(')') PORT_CODE(KEYCODE_0)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('9') PORT_CHAR('(') PORT_CODE(KEYCODE_9)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR('[') PORT_CHAR('{') PORT_CODE(KEYCODE_OPENBRACE)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(']') PORT_CHAR('}') PORT_CODE(KEYCODE_CLOSEBRACE)

	PORT_START("COL12") // 5
	PORT_BIT(1, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_SHIFT_1) PORT_CODE(KEYCODE_LSHIFT) PORT_NAME("Shift Left")

	PORT_START("COL13") // 8
	PORT_BIT(1, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_RSHIFT) PORT_NAME("Shift Right")

	PORT_START("COL14") // 6
	PORT_BIT(1, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CHAR(UCHAR_MAMEKEY(CAPSLOCK)) PORT_CODE(KEYCODE_CAPSLOCK)

	PORT_START("COL15") // 1
	PORT_BIT(1, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_LALT) PORT_NAME("Fast Repeat")

	PORT_START("CTRL") // 2 & 4
	PORT_BIT(1, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_LCONTROL) PORT_NAME("Ctrl") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(z100_state::kbd_reset), 0)
	PORT_BIT(2, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Reset") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(z100_state::kbd_reset), 0)

	PORT_START("S101")
	PORT_DIPNAME( 0x07, 0x00, "Default boot device" )
	PORT_DIPSETTING(    0x00, "5 1/4\" floppy disk drive (internal)" )
	PORT_DIPSETTING(    0x01, "8\" floppy disk drive(external)" )
	PORT_DIPSETTING(    0x02, "5\" Winchester disk (internal)" )
	PORT_DIPSETTING(    0x03, "3 - undefined" )
	PORT_DIPSETTING(    0x04, "4 - undefined" )
	PORT_DIPSETTING(    0x05, "5 - undefined" )
	PORT_DIPSETTING(    0x06, "6 - undefined" )
	PORT_DIPSETTING(    0x07, "7 - undefined" )
	PORT_DIPNAME( 0x08, 0x00, "Auto-boot" )
	PORT_DIPSETTING(    0x00, DEF_STR( No ) )
	PORT_DIPSETTING(    0x08, DEF_STR( Yes ) )
	PORT_DIPNAME( 0x10, 0x00, DEF_STR( Unused ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x10, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x00, DEF_STR( Unused ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x20, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x00, DEF_STR( Unused ) )
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x40, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x00, "Video vertical scan frequency" )
	PORT_DIPSETTING(    0x00, "NTSC 60 Hz" )
	PORT_DIPSETTING(    0x80, "PAL 50 Hz" )

	PORT_START("CONFIG")
	PORT_CONFNAME( 0x01, 0x01, "Video Board" )
	PORT_CONFSETTING( 0x00, "Monochrome" )
	PORT_CONFSETTING( 0x01, "Color" )

	PORT_START("VRAM")
	PORT_DIPNAME( 0x01, 0x01, "Video Memory" ) PORT_DIPLOCATION("J307:1")
	PORT_DIPSETTING( 0x00, "32K" )
	PORT_DIPSETTING( 0x01, "64K" )
INPUT_PORTS_END

u8 z100_state::get_slave_ack(offs_t offset)
{
	LOGINTR("%s: offset: 0x%02x\n", FUNCNAME, offset);

	if (offset == 7) // IRQ = 7
	{
		LOGINTR("%s: m_pics->acknowledge()\n", FUNCNAME);

		return m_pics->acknowledge();
	}

	return 0;
}

void z100_state::video_pia_A_w(u8 data)
{
	// all bits are active low
	// 7654 3210
	// x--- ---- -> disable video RAM
	// -x-- ---- -> not write multiple blue
	// --x- ---- -> not write multiple green
	// ---x ---- -> not write multiple red
	// ---- x--- -> not flash screen
	// ---- -x-- -> enable blue display
	// ---- --x- -> enable green display
	// ---- ---x -> enable red display

	m_vram_enable = !bool(BIT(data, 7));
	m_gbank = bitswap<3>(BIT(data, 4, 3), 1, 0, 2) ^ 0x7;
	m_flash = !bool(BIT(data, 3));
	m_display_mask = bitswap<3>(BIT(data, 0, 3), 1, 0, 2) ^ 0x7;
}

void z100_state::video_pia_B_w(u8 data)
{
	m_start_addr = data;
}

// clear screen
void z100_state::video_pia_CA2_w(int state)
{
	std::fill_n(&m_gvram[0], 0x30000, m_clr_val);
}

void z100_state::video_pia_CB2_w(int state)
{
	m_clr_val = (state & 1) ? 0x00 : 0xff;
}

void z100_state::machine_reset()
{
	m_vram_64k = bool(BIT(m_vram_config->read(), 0));

	if(BIT(ioport("CONFIG")->read(), 0))
	{
		for(int i = 0; i < 8; i++)
			m_palette->set_pen_color(i, pal1bit(BIT(i, 1)), pal1bit(BIT(i, 2)), pal1bit(BIT(i, 0)));
	}
	else
	{
		for(int i = 0; i < 8; i++)
			m_palette->set_pen_color(i, pal3bit(0), pal3bit(i), pal3bit(0));
	}

	memory_ctrl_w(0);
	high_addr_w(0);
	cpu_swap_w(0);
	floppy_ctrl_w(0);
}

static void z100_floppies(device_slot_interface &device)
{
	device.option_add("dd", FLOPPY_525_DD);
}

void z100_state::z100(machine_config &config)
{
	// basic machine hardware
	I8088(config, m_maincpu, 15_MHz_XTAL / 3); // 5 MHz or 8 MHz depending on XTAL
	m_maincpu->set_addrmap(AS_PROGRAM, &z100_state::i8088_mem);
	m_maincpu->set_addrmap(AS_IO, &z100_state::z100_io);
	m_maincpu->set_irq_acknowledge_callback("pic8259_master", FUNC(pic8259_device::inta_cb));

	I8085A(config, m_sec_cpu, 10_MHz_XTAL);
	m_sec_cpu->set_addrmap(AS_PROGRAM, &z100_state::i8085_mem);
	m_sec_cpu->set_addrmap(AS_IO, &z100_state::z100_io);
	m_sec_cpu->in_inta_func().set(m_picm, FUNC(pic8259_device::acknowledge));

	I8041A(config, m_kbdc, 6_MHz_XTAL);
	m_kbdc->p1_in_cb().set(FUNC(z100_state::kbd_rows_r));
	m_kbdc->p2_out_cb().set(FUNC(z100_state::kbd_col_w));
	m_kbdc->p2_out_cb().append("keydspyint", FUNC(input_merger_device::in_w<0>)).bit(4);
	m_kbdc->t0_in_cb().set_ioport("CTRL").bit(0);
	m_kbdc->t1_in_cb().set(FUNC(z100_state::kbd_shift_row_r));

	TTL74123(config, m_keyclick, RES_K(150), CAP_U(.1));
	m_keyclick->set_connection_type(TTL74123_NOT_GROUNDED_NO_DIODE);
	m_keyclick->set_a_pin_value(0);
	m_keyclick->set_b_pin_value(1);
	m_keyclick->set_clear_pin_value(1);
	m_keyclick->out_cb().set(FUNC(z100_state::beep_update));

	TTL74123(config, m_keybeep, RES_K(220), CAP_U(2.2));
	m_keybeep->set_connection_type(TTL74123_NOT_GROUNDED_NO_DIODE);
	m_keybeep->set_b_pin_value(1);
	m_keybeep->set_clear_pin_value(1);
	m_keybeep->out_cb().set(FUNC(z100_state::beep_update));

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beeper, 1'000'000'000 / PERIOD_OF_555_ASTABLE_NSEC(RES_K(470), RES_K(470), CAP_U(.001)));
	m_beeper->add_route(ALL_OUTPUTS, "mono", 0.50);

	// video hardware
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(14.112_MHz_XTAL, 912, 0, 640, 258, 0, 216);
	screen.set_screen_update("crtc", FUNC(mc6845_device::screen_update));

	PALETTE(config, m_palette).set_entries(8);

	// devices
	MC6845(config, m_crtc, 14.112_MHz_XTAL / 8); // 68A45
	m_crtc->set_screen("screen");
	m_crtc->set_show_border_area(false);
	m_crtc->set_char_width(8);
	m_crtc->set_update_row_callback(FUNC(z100_state::update_row));
	m_crtc->out_vsync_callback().set(FUNC(z100_state::vidint_w));

	PIC8259(config, m_picm);
	m_picm->out_int_callback().set(FUNC(z100_state::pic_int_w));
	m_picm->in_sp_callback().set_constant(1);
	m_picm->read_slave_ack_callback().set(FUNC(z100_state::get_slave_ack));

	PIC8259(config, m_pics);
	m_pics->out_int_callback().set(m_picm, FUNC(pic8259_device::ir3_w));
	m_pics->in_sp_callback().set_constant(0);

	PIT8253(config, m_pit);
	m_pit->set_clk<0>(4_MHz_XTAL / 16);
	m_pit->out_handler<0>().set(FUNC(z100_state::timer_flipflop0_w));
	m_pit->out_handler<0>().append(m_pit, FUNC(pit8253_device::write_clk1));
	m_pit->set_clk<2>(4_MHz_XTAL / 16);
	m_pit->out_handler<2>().set(FUNC(z100_state::timer_flipflop1_w));

	PIA6821(config, m_pia[0]);
	m_pia[0]->writepa_handler().set(FUNC(z100_state::video_pia_A_w));
	m_pia[0]->writepb_handler().set(FUNC(z100_state::video_pia_B_w));
	m_pia[0]->ca2_handler().set(FUNC(z100_state::video_pia_CA2_w));
	m_pia[0]->cb2_handler().set(FUNC(z100_state::video_pia_CB2_w));

	PIA6821(config, m_pia[1]);
	m_pia[1]->irqa_handler().set("keydspyint", FUNC(input_merger_device::in_w<1>));
	m_pia[1]->irqb_handler().set(m_picm, FUNC(pic8259_device::ir7_w));
	m_pia[1]->writepa_handler().set("centronics", FUNC(centronics_device::write_strobe)).bit(2);
	m_pia[1]->writepa_handler().append("centronics", FUNC(centronics_device::write_data0)).bit(0);
	m_pia[1]->writepa_handler().append("centronics", FUNC(centronics_device::write_data1)).bit(1);
	m_pia[1]->writepa_handler().append("centronics", FUNC(centronics_device::write_init)).bit(3);
	m_pia[1]->writepa_handler().append(FUNC(z100_state::vidint_enable_w)).bit(5);
	m_pia[1]->writepb_handler().set("centronics", FUNC(centronics_device::write_data2)).bit(2);
	m_pia[1]->writepb_handler().append("centronics", FUNC(centronics_device::write_data3)).bit(3);
	m_pia[1]->writepb_handler().append("centronics", FUNC(centronics_device::write_data4)).bit(4);
	m_pia[1]->writepb_handler().append("centronics", FUNC(centronics_device::write_data5)).bit(5);
	m_pia[1]->writepb_handler().append("centronics", FUNC(centronics_device::write_data6)).bit(6);
	m_pia[1]->writepb_handler().append("centronics", FUNC(centronics_device::write_data7)).bit(7);

	centronics_device &centronics(CENTRONICS(config, "centronics", centronics_devices, nullptr));
	centronics.ack_handler().set(m_pia[1], FUNC(pia6821_device::cb1_w)).invert();
	centronics.busy_handler().set(m_pia[1], FUNC(pia6821_device::cb2_w));
	centronics.busy_handler().append(m_pia[1], FUNC(pia6821_device::pb0_w));
	centronics.perror_handler().set(m_pia[1], FUNC(pia6821_device::pb1_w));

	input_merger_device &keydspyint(INPUT_MERGER_ANY_HIGH(config, "keydspyint"));
	keydspyint.output_handler().set(m_picm, FUNC(pic8259_device::ir6_w));

	FD1797(config, m_fdc, 4_MHz_XTAL / 4);
	m_fdc->drq_wr_callback().set(FUNC(z100_state::fdc_ready_w));
	m_fdc->intrq_wr_callback().set(FUNC(z100_state::fdc_ready_w));

	FLOPPY_CONNECTOR(config, m_floppies[0], z100_floppies, "dd", floppy_image_device::default_mfm_floppy_formats);
	FLOPPY_CONNECTOR(config, m_floppies[1], z100_floppies, "dd", floppy_image_device::default_mfm_floppy_formats);
	FLOPPY_CONNECTOR(config, m_floppies[2], z100_floppies, nullptr, floppy_image_device::default_mfm_floppy_formats);
	FLOPPY_CONNECTOR(config, m_floppies[3], z100_floppies, nullptr, floppy_image_device::default_mfm_floppy_formats);

	SCN2661B(config, m_epci[0], 4.9152_MHz_XTAL); // First 2661-2 serial port (printer)
	m_epci[0]->txrdy_handler().set("epci0int", FUNC(input_merger_device::in_w<0>));
	m_epci[0]->rxrdy_handler().set("epci0int", FUNC(input_merger_device::in_w<1>));

	SCN2661B(config, m_epci[1], 4.9152_MHz_XTAL); // Second 2661-2 serial port (modem)
	m_epci[1]->txrdy_handler().set("epci1int", FUNC(input_merger_device::in_w<0>));
	m_epci[1]->rxrdy_handler().set("epci1int", FUNC(input_merger_device::in_w<1>));

	input_merger_device &epci0int(INPUT_MERGER_ANY_HIGH(config, "epci0int"));
	epci0int.output_handler().set(m_picm, FUNC(pic8259_device::ir4_w));

	input_merger_device &epci1int(INPUT_MERGER_ANY_HIGH(config, "epci1int"));
	epci1int.output_handler().set(m_picm, FUNC(pic8259_device::ir5_w));
}

// ROM definition
ROM_START( z100 )
	ROM_REGION(0x4000, "ipl", 0)
	ROM_LOAD("intel-d27128-1.bin", 0x0000, 0x4000, CRC(b21f0392) SHA1(69e492891cceb143a685315efe0752981a2d8143))

	ROM_REGION(0x0400, "kbdc", 0) // 8041A keyboard controller
	ROM_LOAD("444-109.u204", 0x0000, 0x0400, CRC(45181029) SHA1(0e89649364d25cf2d8669d2a293ee162e274cb64))

	ROM_REGION(0x0100, "iodec", 0) // 82S129 I/O Decoder PROM
	ROM_LOAD("444-101.u179", 0x0000, 0x0100, CRC(c952be82) SHA1(0edf9265d302f8478a310858eb6a9352f0cda17b))

	ROM_REGION(0x0100, "memdec", 0) // 82S129 Memory Decoder PROM
	ROM_LOAD("444-104.u111", 0x0000, 0x0100, CRC(46edd69d) SHA1(5d4bafeaa4593e419bf94dba9e44c8b2be58727b))

	ROM_REGION(0x0020, "status", 0) // 82S123 CPU Status Decode PROM
	ROM_LOAD("444-105.u226", 0x0000, 0x0020, CRC(98b084e9) SHA1(d968b9a1b1d2ba3ed40036c2192c9960a6c15e99))

	ROM_REGION(0x0100, "vramsel", 0) // 82S129 Video RAM Select PROM
	ROM_LOAD("444-102.u371", 0x0000, 0x0100, CRC(4558f540) SHA1(55c9bad87b111537a6d386a6eb405169fb47304c))

	ROM_REGION(0x0100, "viosel", 0) // 82S129 Video I/O Select PROM
	ROM_LOAD("444-103.u369", 0x0000, 0x0100, CRC(854cef15) SHA1(836b244dac0085bcfe8006fde0c5f19982969236))

	ROM_REGION(0x0100, "vrmm", 0) // TBP18S22 Video RAM Mapping Module
	ROM_LOAD("444-127.u370", 0x0000, 0x0100, CRC(4163da5b) SHA1(217673d679d5b12ab9e8b5fd302585b58a44aca1))
ROM_END

} // anonymous namespace


//    YEAR  NAME  PARENT  COMPAT  MACHINE  INPUT  STATE       INIT        COMPANY                FULLNAME  FLAGS
COMP( 1982, z100, 0,      0,      z100,    z100,  z100_state, empty_init, "Zenith Data Systems", "Z-100",  MACHINE_NOT_WORKING )
