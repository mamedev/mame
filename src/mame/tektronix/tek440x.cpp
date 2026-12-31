// license:BSD-3-Clause
// copyright-holders:R. Belmont, AJR, Adam Billyard
/***************************************************************************

    Tektronix 440x "AI Workstations"

    skeleton by R. Belmont

    Hardware overview:
        * 68010 (4404) or 68020 (4405) with custom MMU
        * Intelligent floppy subsystem with 6502 driving a uPD765 controller
        * NS32081 FPU
        * AMD LANCE Ethernet controller
        * 6551 debug console AICA
        * SN76496 PSG for sound
        * MC146818 RTC
        * MC68681 DUART / timer (3.6864 MHz clock) (serial channel A = keyboard, channel B = RS-232 port)
        * AM9513 timer (source of timer IRQ)
        * NCR5385 SCSI controller
        * 8255 Centronics printer interface
        * X2210 NVRAM

        Video is a 640x480 1bpp window on a 1024x1024 VRAM area; smooth panning around that area
        is possible as is flat-out changing the scanout address.

    IRQ levels: (see Figure 2.1-8)
        7 = Debug (NMI)
        6 = VBL
        5 = UART
        4 = Spare (exp slots)
        3 = SCSI
        2 = DMA (ethernet)
        1 = Timer   (and Printer)
        0 = Unused

    MMU info:
        Map control register (location 0x780000): bit 5 = Wenable, bit 4 = VMenable, bits3-0 process ID

        Map entries:
            bit 15 = dirty
            bit 14 = write enable
            bit 13-11 = process ID
            bits 10-0 = address bits 22-12 in the final address

***************************************************************************/

#include "emu.h"

#include "tek410x_kbd.h"
#include "tek_msu_fdc.h"

#include "bus/nscsi/hd.h"
#include "bus/rs232/rs232.h"
#include "cpu/m68000/m68010.h"
#include "machine/am79c90.h"
#include "machine/am9513.h"
#include "machine/bankdev.h"
#include "machine/i8255.h"
#include "machine/input_merger.h"
#include "machine/mc146818.h"
#include "machine/mc68681.h"
#include "machine/mos6551.h"    // debug tty
#include "machine/ncr5385.h"
#include "machine/ns32081.h"
#include "machine/nscsi_bus.h"
#include "machine/ram.h"
#include "machine/x2212.h"
#include "sound/sn76496.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "tek4404.lh"

#define LOG_MMU         (1U << 1)
#define LOG_FPU_FINISH  (1U << 2)
#define LOG_FPU_RD      (1U << 3)
#define LOG_FPU_WR      (1U << 4)
#define LOG_SCSI        (1U << 5)
#define LOG_IRQ         (1U << 6)
#define LOG_TIMER_RD    (1U << 7)
#define LOG_TIMER_WR    (1U << 8)
#define LOG_VIDEO       (1U << 9)
#define LOG_LANCE       (1U << 10)

//#define VERBOSE (LOG_GENERAL)
#include "logmacro.h"


// mapcntl bits
constexpr int MAP_VM_ENABLE = 4;
constexpr int MAP_SYS_WR_ENABLE = 5;
// mapcntrl result bits
constexpr int MAP_BLOCK_ACCESS = 6;
constexpr int MAP_CPU_WR = 7;

constexpr offs_t OFF8_TO_OFF16(offs_t x) { return x >> 1; }
constexpr offs_t OFF16_TO_OFF8(offs_t x) { return x << 1; }

constexpr offs_t MAXRAM = 0x400000; // +3MB

// do MMU translation inside memory_r / memory_w
#define USE_MMU_INLINE

DECLARE_DEVICE_TYPE(M68010_TEKMMU, m68010_tekmmu_device)

class m68010_tekmmu_device : public m68010_device
{
public:
	m68010_tekmmu_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
		m68010_device::m68010_device(mconfig, M68010_TEKMMU, tag, owner, clock)
	{
	}

	void device_start() override
	{
		//we need to override init_cpu_m68010 so replacing call to m68010_device::device_start();
		m68000_musashi_device::device_start();
		init_cpu_m68010();
	}
	void device_reset() override
	{
		m68000_musashi_device::device_reset();
		LOG("m68010_tekmmu_device::device_reset: setting emmu\n");
		set_emmu_enable(true);      // sets m_instruction_restart=true
	}
};

DEFINE_DEVICE_TYPE(M68010_TEKMMU, m68010_tekmmu_device, "mc68010_tekmmu", "MC68010 with Tek4404 custom MMU")


// tek4404 MSU expects 1.2MBps transfer rate
DECLARE_DEVICE_TYPE(NSCSI_ADAPTEC, nscsi_adaptec_device)

class nscsi_adaptec_device : public nscsi_harddisk_device
{
public:
	nscsi_adaptec_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
		nscsi_harddisk_device(mconfig, NSCSI_ADAPTEC, tag, owner, clock)
	{
	}

	// experiment for slowing target device (based on 1.2MBps)
	virtual attotime scsi_data_byte_period() override { return attotime::from_nsec(820); }

	static constexpr feature_type imperfect_features() { return feature::DISK; }    // ncr5385 timing lockup
};

DEFINE_DEVICE_TYPE(NSCSI_ADAPTEC, nscsi_adaptec_device, "scsi_adaptec", "Adaptec 4000 5.25 Inch Winchester Disk Controller")


#define RS232_A_TAG     "rs232a"
#define RS232_B_TAG     "rs232b"

namespace {

class tek440x_state : public driver_device
{
public:
	tek440x_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_vm(*this, "vm"),
		m_duart(*this, "duart"),
		m_keyboard(*this, "keyboard"),
		m_snsnd(*this, "snsnd"),
		m_timer(*this, "timer"),
		m_rtc(*this, "rtc"),
		m_scsi(*this, "ncr5385"),
		m_screen(*this, "screen"),
		m_acia(*this, "acia"),
		m_fpu(*this, "fpu"),
		m_lance(*this, "lance"),
		m_novram(*this, "novram"),
		m_printer(*this, "printer"),
		m_prom(*this, "bootrom"),
		m_ram(*this, RAM_TAG),
		m_vram(*this, "vram"),
		m_map(*this, "map", 0x1000, ENDIANNESS_BIG),        // 2k 16-bit entries
		m_map_view(*this, "map"),
		m_mousex(*this, "MOUSEX"),
		m_mousey(*this, "MOUSEY"),
		m_mousebtn(*this, "MOUSEBTN"),
		m_leds(*this, "led%u", 0U),
		m_led_disk(*this, "led_disk"),
		m_boot(false),
		m_map_control(0),
		m_latched_map_control(0),
		m_printer_pc(0),
		m_kb_rdata(true),
		m_kb_tdata(true),
		m_kb_rclamp(false),
		m_kb_loop(false),
		m_fpu_finished(false),
		m_videocntl(0),
		m_mouse(0),
		m_mouse_btns(0),
		m_mouse_x(0),
		m_mouse_y(0),
		m_old_mouse_x(0),
		m_old_mouse_y(0),
		m_mouse_px(PHASE_STATIC),
		m_mouse_py(PHASE_STATIC),
		m_mouse_pc(0)

	{ }

	void tek4404(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	void delayed_irq3(int state);
	void raise_irq3(int state);
	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);

	u16 memory_r(offs_t offset, u16 mem_mask);
	void memory_w(offs_t offset, u16 data, u16 mem_mask);
	u16 map_r(offs_t offset);
	void map_w(offs_t offset, u16 data, u16 mem_mask);
	u8 mapcntl_r();
	void mapcntl_w(u8 data);
	void sound_w(u8 data);
	u8 diag_r();
	void diag_w(u8 data);

	int mouseupdate();
	u8 mouse_r(offs_t offset);
	void mouse_w(u8 data);

	void fpu_finished(int v);
	u16 fpu_r(offs_t offset);
	void fpu_w(offs_t offset, u16 data);

	u16 videoaddr_r(offs_t offset);
	void videoaddr_w(offs_t offset, u16 data);
	u8 videocntl_r();
	void videocntl_w(u8 data);

	u8 nvram_r(address_space &space, offs_t offset);
	void nvram_w(offs_t offset, u8 data);
	u8 recall_r();
	void recall_w(uint8_t data);
	u8 store_r();
	void store_w(uint8_t data);

	void palette(palette_device &palette) const;

	// cache SoundRdy
	void ready_sound(int state);

	// need to handle bit 8 reset
	void timer_irq(int state);
	u16 timer_r(offs_t offset);
	void timer_w(offs_t offset, u16 data);

	// need to handle loopback mode
	u8 duart_r(offs_t offset);
	void duart_w(offs_t offset, u8 data);

	void printer_pc_w(u8 data);


	void kb_rdata_w(int state);
	void kb_tdata_w(int state);
	void kb_rclamp_w(int state);

	void logical_map(address_map &map) ATTR_COLD;
	void physical_map(address_map &map) ATTR_COLD;

	required_device<m68010_tekmmu_device> m_maincpu;
	required_device<address_map_bank_device> m_vm;
	required_device<mc68681_device> m_duart;
	required_device<tek410x_keyboard_device> m_keyboard;
	required_device<sn76496_device> m_snsnd;
	required_device<am9513_device> m_timer;
	required_device<mc146818_device> m_rtc;
	required_device<ncr5385_device> m_scsi;
	required_device<screen_device> m_screen;
	required_device<mos6551_device> m_acia;
	required_device<ns32081_device> m_fpu;
	required_device<am7990_device> m_lance;
	required_device<x2210_device> m_novram;
	required_device<i8255_device> m_printer;

	required_region_ptr<u16> m_prom;
	required_device<ram_device> m_ram;
	required_shared_ptr<u16> m_vram;
	memory_share_creator<u16> m_map;
	memory_view m_map_view;

	required_ioport m_mousex;
	required_ioport m_mousey;
	required_ioport m_mousebtn;

	output_finder<4> m_leds;
	output_finder<> m_led_disk;

	bool m_inbuserr;
	uint16_t *m_ram_ptr;
	uint32_t m_ram_size,m_ram_size_words;

	bool m_u244latch;

	bool m_boot;
	u8 m_map_control;
	u8 m_latched_map_control;       // latched until user mode access (page 2.1-54)
	u8 m_vint_enable;               // VIntEn also used to hold U4438 in reset state

	u8 m_printer_pc;
	bool m_kb_rdata;
	bool m_kb_tdata;
	bool m_kb_rclamp;
	bool m_kb_loop;

	bool m_fpu_finished;

	u16 m_videobase_offset;
	u8 m_videocntl;
	u8 m_diag;

	enum
	{
		PHASE_STATIC = 0,
		PHASE_POSITIVE,
		PHASE_NEGATIVE
	};

	u8 m_mouse;
	u8 m_mouse_btns;
	u8 m_mouse_x;
	u8 m_mouse_y;
	u8 m_old_mouse_x;
	u8 m_old_mouse_y;
	u8 m_mouse_px;
	u8 m_mouse_py;
	u8 m_mouse_pc;

	u8 m_soundrdy;

	emu_timer *m_irq_delay_timer;
};



/*************************************
 *
 *  Machine start
 *
 *************************************/

void tek440x_state::machine_start()
{
	save_item(NAME(m_boot));
	save_item(NAME(m_map_control));
	save_item(NAME(m_latched_map_control));
	save_item(NAME(m_inbuserr));
	save_item(NAME(m_kb_rdata));
	save_item(NAME(m_kb_tdata));
	save_item(NAME(m_kb_rclamp));
	save_item(NAME(m_kb_loop));

	save_item(NAME(m_videobase_offset));
	save_item(NAME(m_videocntl));
	save_item(NAME(m_vint_enable));
	save_item(NAME(m_diag));

	save_item(NAME(m_fpu_finished));
	save_item(NAME(m_printer_pc));

	save_item(NAME(m_mouse));
	save_item(NAME(m_mouse_btns));
	save_item(NAME(m_mouse_x));
	save_item(NAME(m_mouse_y));
	save_item(NAME(m_old_mouse_x));
	save_item(NAME(m_old_mouse_y));


	m_inbuserr = false;

	m_ram_ptr = (uint16_t *)m_ram->pointer();
	m_ram_size = m_ram->size();

	m_ram_size_words = OFF8_TO_OFF16(m_ram_size);
	LOG("RAM config: 0x%08x bytes, 0x%08x words => %p\n",m_ram_size, m_ram_size_words, m_ram_ptr);

	address_space &space = m_vm->space(AS_PROGRAM);
	const u32 memory_end = m_ram_size - 1;
	void *memory_data = m_ram_ptr;
	offs_t memory_mirror = memory_end & ~memory_end;

	space.install_ram(0x00000000, memory_end & ~memory_mirror, memory_mirror, memory_data);

	m_maincpu->space(AS_PROGRAM).install_write_tap(0x7be002, 0x7be003, "led_tap", [this](offs_t offset, u16 &data, u16 mem_mask)
		{ m_led_disk = !(data & 0x18);});

	m_maincpu->space(AS_PROGRAM).install_write_tap(0x740000, 0x747fff, "leds_tap", [this](offs_t offset, u16 &data, u16 mem_mask)
		{   LOG("LED %c%c%c%c\n",data & 8 ? '*' : '-',data & 4 ? '*' : '-',data & 2 ? '*' : '-',data & 1 ? '*' : '-');
			m_leds[0] = BIT(data, 0); m_leds[1] = BIT(data, 1); m_leds[2] = BIT(data, 2); m_leds[3] = BIT(data, 3);
		});

	// AB is this needed for external MMU?
	m_maincpu->set_emmu_enable(true);

	m_irq_delay_timer = timer_alloc(FUNC(tek440x_state::raise_irq3), this);
}


/*************************************
 *
 *  Machine reset
 *
 *************************************/

void tek440x_state::machine_reset()
{
	m_boot = true;
	diag_w(0);
	m_u244latch = false;
	m_led_disk = 1;
	m_keyboard->kdo_w(1);
	mapcntl_w(0);
	videocntl_w(0);

	m_videobase_offset = 0;
	m_vint_enable = 0;

	m_novram->recall(ASSERT_LINE);
	m_novram->recall(CLEAR_LINE);
}

/*************************************
 *
 *  Video refresh
 *
 *************************************/

u32 tek440x_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	if (!BIT(m_videocntl, 5))
	{
		// screen off so fill with pen#1
		bitmap.fill(1, cliprect);
		return 0;
	}

	u32 invert = BIT(m_videocntl, 4) ? 0 : -1;
	int pan = (m_videocntl & 15) ^ 15;

	// VadInc increments Vaddr 23 times before first pixel so m_videobase_offset starts at -23 (0xffe9) => we need adjust before using
	u16 woffset = m_videobase_offset + 23;

	u16 const *video_ram_last = m_vram + 0xffff;

	//LOG("screen_update: 0x%04x\n", woffset);
	for (int y = 0; y < 480; y++)
	{
		u16 *const line = &bitmap.pix(y);
		u16 const *video_ram = &m_vram[y * 64 + woffset];

		for (int x = 0; x < 640; x += 16)
		{
			u16 const word = *(video_ram++);
			u16 const word2 = video_ram < video_ram_last ? *(video_ram) : 0;
			u32 dword = ((word << 16) | word2) ^ invert;
			for (int b = 0; b < 16; b++)
			{
				line[x + b] = BIT(dword, 31 - pan - b);
			}
		}
	}

	return 0;
}

// this is masked into VideoControl reads
void tek440x_state::ready_sound(int state)
{
	LOGMASKED(LOG_IRQ, "ready_sound(%d)\n", state);
	m_soundrdy = state ? 0x08 : 0x00;
}


/*************************************
 *
 *  CPU memory handlers
 *
 *************************************/

u16 tek440x_state::memory_r(offs_t offset, u16 mem_mask)
{
	if (m_boot)
		return m_prom[offset & 0x3fff];

	if ((m_maincpu->get_fc() & 4) == 0)             // User mode access updates map_control from write latch
	{
			if ((m_latched_map_control & 0x3f) != (m_map_control & 0x3f))
			{
				LOGMASKED(LOG_MMU,"memory_r: m_map_control updated 0x%04x\n", m_latched_map_control);
			}
			if (!machine().side_effects_disabled())
			{
				m_map_control &= ~0x3f;
				m_map_control |= (m_latched_map_control & 0x3f);
			}
	}

	const offs_t offset0 = offset;

#ifdef USE_MMU_INLINE
	// not in buserr interrupt, only in User mode, and VM enabled
	if (!m_inbuserr && (m_maincpu->get_fc() & 4) == 0 && BIT(m_map_control, MAP_VM_ENABLE))
	{
		if (!machine().side_effects_disabled())
		{
			// is !cpuWr
			m_map_control &= ~(1 << MAP_CPU_WR);

			// skip guards in debug reads
			// selftest expects fail if page.pid != map_control.pid
			if (BIT(m_map[offset >> 11], 11, 3) != (m_map_control & 7))
			{
				m_map_control &= ~(1 << MAP_BLOCK_ACCESS);

				// FIXME: if this is a prefetch, it will be cancelled in src/devices/cpu/m68000/m68kcpu.h, but we've changed m_map_control..
				m_inbuserr = true;

				LOGMASKED(LOG_MMU,"memory_r: %06x: bus error: PTE_PID(%d) != mapcntl_PID(%d) fc(%d) pc(%08x) berr(%d) map_control(%02x) latch(%02x)\n", offset<<1,
					BIT(m_map[offset >> 11], 11, 3), (m_map_control & 7), m_maincpu->get_fc(), m_maincpu->pc(),
					m_inbuserr, m_map_control, m_latched_map_control);
				m_maincpu->set_buserror_details(OFF16_TO_OFF8(offset0), true, m_maincpu->get_fc(), true);

				mem_mask = 0;
				return 0;

			}
			else
			{
				m_map_control |= (1 << MAP_BLOCK_ACCESS);
			}
		}

		//LOG("memory_r: map %08x => paddr(%08x) fc(%d) pc(%08x)\n", OFF16_TO_OFF8(offset), OFF16_TO_OFF8(BIT(offset, 0, 11) | BIT(m_map[offset >> 11], 0, 11) << 11), m_maincpu->get_fc(), m_maincpu->pc());

		offset = BIT(offset, 0, 11) | BIT(m_map[offset >> 11], 0, 11) << 11;
	}
#endif

	if (!machine().side_effects_disabled())
	{
		// NB: byte memory limit, offset is *word* offset
		if (offset >= m_ram_size_words && offset < OFF8_TO_OFF16(0x600000))
		{
			LOGMASKED(LOG_MMU,"memory_r: %08x bus error: NOMEM fc(%d) pc(%08x)\n", OFF16_TO_OFF8(offset), m_maincpu->get_fc(), m_maincpu->pc());
			m_maincpu->set_buserror_details(OFF16_TO_OFF8(offset0), true, m_maincpu->get_fc(), true);
		}

		if (m_inbuserr && (m_maincpu->get_fc() & 4))
		{
			LOGMASKED(LOG_MMU,"berr reset(r) %06x\n", OFF16_TO_OFF8(offset));
			m_inbuserr = false;
		}
	}

	return m_vm->read16(offset, mem_mask);
}

void tek440x_state::memory_w(offs_t offset, u16 data, u16 mem_mask)
{
	if ((m_maincpu->get_fc() & 4) == 0)     // User mode access updates map_control from write latch
	{
		if ((m_latched_map_control & 0x1f) != (m_map_control & 0x1f))
		{
			LOGMASKED(LOG_MMU,"memory_w: m_map_control updated 0x%04x\n", m_latched_map_control);
		}
		if (!machine().side_effects_disabled())
		{
			m_map_control &= ~0x1f;
			m_map_control |= m_latched_map_control & 0x1f;
		}
	}

	const offs_t offset0 = offset;

#ifdef USE_MMU_INLINE
	if (((m_maincpu->get_fc() & 4) == 0) && BIT(m_map_control, MAP_VM_ENABLE))  // only in User mode
	{
		//LOG("memory_w: m_map(0x%04x)\n", m_map[offset >> 11]);
		if (!machine().side_effects_disabled())
		{
			// is cpuWr
			if (!m_inbuserr)
				m_map_control |= (1 << MAP_CPU_WR);

			// matching pid?
			if ((BIT(m_map[offset >> 11], 11, 3) != (m_map_control & 7)))
			{
				if (!m_inbuserr)
				{
					// NB active low
					m_map_control &= ~(1 << MAP_BLOCK_ACCESS);

					LOGMASKED(LOG_MMU,"memory_w: %06x bus error: PTE_PID(%d) != mapcntl_PID(%d) fc(%d)\n", OFF16_TO_OFF8(offset), BIT(m_map[offset >> 11], 11, 3), (m_map_control & 7), m_maincpu->get_fc());
					m_maincpu->set_buserror_details(OFF16_TO_OFF8(offset0), false, m_maincpu->get_fc(), true);
				}

				m_inbuserr = true;
			}
			else if (!m_inbuserr)
			{
				m_map_control |= (1 << MAP_BLOCK_ACCESS);
			}

			if (m_inbuserr)
				mem_mask = 0;   // disable write

			// write-enabled page?
			if (mem_mask && (BIT(m_map[offset >> 11], 14) == 0))
			{
				m_map_control &= ~(1 << MAP_BLOCK_ACCESS);

				m_inbuserr = true;

				LOGMASKED(LOG_MMU,"memory_w:  %06x bus error: READONLY fc(%d) pc(%08x)\n", OFF16_TO_OFF8(offset), m_maincpu->get_fc(), m_maincpu->pc());
				m_maincpu->set_buserror_details(OFF16_TO_OFF8(offset0), false, m_maincpu->get_fc(), true);

				mem_mask = 0;   // disable write
				return;
			}

			// mark page dirty (NB before we overwrite offset)
			if (mem_mask)
			{
				if (!(m_map[offset >> 11] & 0x8000))
					LOGMASKED(LOG_MMU,"memory_w: DIRTY m_map(0x%04x) m_map_control(%02x) berr(%d) fc(%d)\n", m_map[offset >> 11], m_map_control, m_inbuserr, m_maincpu->get_fc());
				m_map[offset >> 11] |= 0x8000;
			}
		}

		//if (mem_mask)
		//  LOG("memory_w: map %08x => paddr(%08x) berr(%d) fc(%d) pc(%08x)\n",OFF16_TO_OFF8(offset), OFF16_TO_OFF8(BIT(offset, 0, 11) | BIT(m_map[offset >> 11], 0, 11) << 11), m_inbuserr, m_maincpu->get_fc(), m_maincpu->pc());

		offset = BIT(offset, 0, 11) | (BIT(m_map[offset >> 11], 0, 11) << 11);
	}
#endif

	if (!machine().side_effects_disabled())
	{
		// NB byte memory limit, offset is *word* offset
		if (offset >= m_ram_size_words && offset < OFF8_TO_OFF16(0x600000) && !machine().side_effects_disabled())
		{
			LOGMASKED(LOG_MMU,"memory_w: bus error: NOMEM %08x fc(%d)\n", OFF16_TO_OFF8(offset), m_maincpu->get_fc());
			m_maincpu->set_buserror_details(OFF16_TO_OFF8(offset0), false, m_maincpu->get_fc(), true);
		}

		if (m_inbuserr && (m_maincpu->get_fc() & 4))
		{
			LOGMASKED(LOG_MMU,"berr reset(w) %06x\n", OFF16_TO_OFF8(offset));
			m_inbuserr = false;
		}
	}

	m_vm->write16(offset, data, mem_mask);
}

u16 tek440x_state::map_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
	{
		if ((offset >> 11) < 0x20)
		{
			LOGMASKED(LOG_MMU, "map_r 0x%08x => %04x\n",offset>>11, m_map[offset >> 11]);
		}

		// selftest does a read and expects it to fail iff !MAP_SYS_WR_ENABLE; its not WR enable, its enable..
		// NB page 2.1-52 shows WrMapEn coming from latch
		if (!BIT(m_latched_map_control, MAP_SYS_WR_ENABLE))
		{
			LOGMASKED(LOG_MMU, "map_r: bus error: PID(%d) %08x fc(%d) pc(%08x)\n", BIT(m_map[offset >> 11], 11, 3), OFF16_TO_OFF8(offset), m_maincpu->get_fc(), m_maincpu->pc());
			m_maincpu->set_buserror_details(offset, true, m_maincpu->get_fc(), true);
			return 0;
		}
	}

	return m_map[offset >> 11];
}

void tek440x_state::map_w(offs_t offset, u16 data, u16 mem_mask)
{
	if ((offset >> 11) < 0x20)
	{
		LOGMASKED(LOG_MMU, "map_w: %08x  <= %04x paddr(%08x) PID(%d) dirty(%d) write_enable(%d)\n",
			offset >> 11, data,
			OFF16_TO_OFF8(BIT(data, 0, 11) << 11), BIT(data, 11, 3), data & 0x8000 ? 1 : 0, data & 0x4000 ? 1 : 0,
			m_maincpu->pc());
	}

	// NB page 2.1-52 shows WrMapEn coming from latch
	if (BIT(m_latched_map_control, MAP_SYS_WR_ENABLE))
	{
		COMBINE_DATA(&m_map[offset >> 11]);
	}
	else
	{
		LOGMASKED(LOG_MMU, "map_w: %08x  !MAP_SYS_WR_ENABLE\n", offset >> 11);
	}
}

u8 tek440x_state::mapcntl_r()
{
	if (!machine().side_effects_disabled())
	{
		// page 2.1-54 implies that this can only be read in user mode

		LOGMASKED(LOG_MMU,"mapcntl_r(%02x) cpuWr(%s) BlockAccess(%s) SysWrEn(%d) VMenable(%d) PID(%d) pc(%08x)\n",m_map_control,
			BIT(m_map_control, MAP_CPU_WR) ? "WRITE" : "READ",
			BIT(m_map_control, MAP_BLOCK_ACCESS) ? "NO" : "YES",
			BIT(m_map_control, MAP_SYS_WR_ENABLE) ? 1 : 0,
			BIT(m_map_control, MAP_VM_ENABLE) ? 1 : 0,
			m_map_control & 15,
			m_maincpu->pc());

	}

	u8 ans = m_map_control;

	// mask out 'SysWrEn'
	// 0xc0 means 'not blocked write' aka successful write
	if ((ans & 0xc0) != 0xc0)
		ans &= ~(1 << MAP_SYS_WR_ENABLE);

	return ans;
}

void tek440x_state::mapcntl_w(u8 data)
{
	// copied on user mode read/write
	m_latched_map_control = data & 0x3f;

	if ((m_map_control & 0x1f) != (m_latched_map_control & 0x1f))
	{
		LOGMASKED(LOG_MMU, "mapcntl_w(%02x) ", m_latched_map_control);
		if (BIT(m_latched_map_control, MAP_SYS_WR_ENABLE) != BIT(m_map_control, MAP_SYS_WR_ENABLE))
		{
			LOGMASKED(LOG_MMU, "SysWrEn(%d => %d) ", BIT(m_map_control, MAP_SYS_WR_ENABLE), BIT(m_latched_map_control, MAP_SYS_WR_ENABLE));
		}
		if (BIT(m_latched_map_control, MAP_VM_ENABLE) != BIT(m_map_control, MAP_VM_ENABLE))
		{
			LOGMASKED(LOG_MMU, "VMenable(%d => %d) ", BIT(m_map_control, MAP_VM_ENABLE), BIT(m_latched_map_control, MAP_VM_ENABLE));
		}
		if ((m_latched_map_control & 15) != (m_map_control & 15))
		{
			LOGMASKED(LOG_MMU, "PID(%d => %d) ", m_map_control & 15, m_latched_map_control & 15);
		}
		LOGMASKED(LOG_MMU, " pc(%08x)\n", m_maincpu->pc());

		if (0)
			if (BIT(data, MAP_VM_ENABLE) && (data & 15))
				for (uint32_t i = 0; i < 2048; i++)
				{
					if (m_map[i])
						LOGMASKED(LOG_MMU, "mapcntl_w: %08x -> paddr(%08x) PID(%d) dirty(%d) write_enable(%d)\n",
							OFF16_TO_OFF8(i << 11), OFF16_TO_OFF8(BIT(m_map[i], 0, 11) << 11),
							BIT(m_map[i], 11, 3), m_map[i] & 0x8000 ? 1 : 0, m_map[i] & 0x4000 ? 1 : 0);
				}
	}

	// NB bit 6 & 7 is not used

	// disable using latched state below
	//m_map_control &= 0xc0;
	//m_map_control |= m_latched_map_control;

}

void tek440x_state::fpu_finished(int val)
{
	// active low
	if (val == 0)
	{
		LOGMASKED(LOG_FPU_FINISH, "fpu_finished\n");
		m_fpu_finished = true;
	}
}

void tek440x_state::fpu_w(offs_t offset, u16 data)
{
	LOGMASKED(LOG_FPU_WR, "fpu_w:  %08x <= 0x%04x\n", offset, data);

	// page 2.1-72  AD.02,AD.03 drive ST0,ST1 of 32081
	switch (offset)
	{
		// latches opcode.w, arg1.l, arg2.l
		case 2:
		case 3:
			m_fpu->slow_write(data);
			break;

		// broadcast slave id  (0xbe or 0x3e)
		case 6:
			LOGMASKED(LOG_FPU_WR, "fpu_w: broadcast slave 0x%04x\n", data);
			m_fpu_finished = false;
			m_fpu->slow_write(data);
			break;
		case 7:
			break;
		default:
			break;
	}
}

u16 tek440x_state::fpu_r(offs_t offset)
{
	u16 result = 0;
	switch (offset)
	{
		case 2:
		case 3:
			if (!machine().side_effects_disabled())
			{
				result = m_fpu->slow_read();
			}
			else
			{
				// page 2.1.72   FPC.pal:   IF (/Wr*FPSel) /D.15 = /FP.15*/Busy
				result = 0x8000;
			}
			break;

		case 4:
			if (!machine().side_effects_disabled() && m_fpu_finished)
			{
				result = m_fpu->slow_status();
				LOGMASKED(LOG_FPU_RD, "fpu_r: status = 0x%04x\n", result);
			}
			else
			{
				LOGMASKED(LOG_FPU_RD, "fpu_r: status = BUSY\n");

				// page 2.1.72   FPC.pal:   IF (/Wr*FPSel) /D.15 = /FP.15*/Busy
				result = 0x8000;
			}
			break;
		default:
			break;
	}

	return result;
}

u16 tek440x_state::videoaddr_r(offs_t offset)
{
	LOGMASKED(LOG_VIDEO, "videoaddr_r %08x\n", offset);
	return m_videobase_offset;
}

void tek440x_state::videoaddr_w(offs_t offset, u16 data)
{
	LOGMASKED(LOG_VIDEO, "videoaddr_w %08x <= %04x\n", offset, data);
	m_videobase_offset = data;
}

u8 tek440x_state::videocntl_r()
{
	u8 ans = m_videocntl & 0x07;

	// SoundRdy
	ans |= m_soundrdy;

	// page 2.1-92
	if (m_screen->vblank())
	{
		ans |= 0x20;
	}
	else
	{
		// VadInc increments Vaddr 23 times before first pixel so m_videobase_offset starts at -23 (0xffe9)
		ans |= BIT(m_videobase_offset + 23 + m_screen->hpos() / 16, 4) << 4;
	}

	if (!m_screen->hblank())
	{
		ans |= 0x40;
	}
	
	// reading out from valid location
	if ((m_videobase_offset + 23) >= 0)
	{
		// not in vblank AND reading data
		// all the selftests indicate VideoData is expected to toggle fast; presumably at BC/4 as shown on p2.1-85 ??
		if ((m_screen->vblank() == 0) && (m_screen->hblank() == 0))
		{
			// ok fetch actual data.. ish
			u16 inverted = BIT(m_videocntl, 4) ? 0xffff : 0x0000;

			u16 woffset = m_videobase_offset + 23 + (m_screen->hpos() - m_screen->visible_area().left()) / 16;
			if (m_vram[(m_screen->vpos() - m_screen->visible_area().top()) * 64 + woffset] ^ inverted)
				ans |= 0x80;
		}
	}

	return ans;
}

void tek440x_state::videocntl_w(u8 data)
{

	if (m_videocntl != data)
	{
		LOGMASKED(LOG_VIDEO, "m_videocntl %02x\n", data);
		LOGMASKED(LOG_VIDEO, "m_videocntl VBenable   %2d\n", BIT(data, 6));
		LOGMASKED(LOG_VIDEO, "m_videocntl ScreenOn   %2d\n", BIT(data, 5));
		LOGMASKED(LOG_VIDEO, "m_videocntl ScreenInv  %2d\n", BIT(data, 4));
		LOGMASKED(LOG_VIDEO, "m_videocntl ScreenPan  %2d\n", data & 15);
	}

	m_vint_enable = BIT(data, 6);
	if (!m_vint_enable)
	{
		// VIntEn resets U4438 pulling VSyncInt high
		m_maincpu->set_input_line(M68K_IRQ_6, CLEAR_LINE);
	}

	m_videocntl = data;
}

void tek440x_state::sound_w(u8 data)
{
	if (m_boot)
		LOG("BOOT PROM disabled\n");

	m_snsnd->write(data);
	m_boot = false;
}

u8 tek440x_state::diag_r()
{
	return m_diag;
}

void tek440x_state::diag_w(u8 data)
{
	if (!m_kb_rclamp && m_kb_loop != BIT(data, 7))
		m_keyboard->kdo_w(!BIT(data, 7) || m_kb_tdata);

	m_kb_loop = BIT(data, 7);
	m_diag = data;
}

// copied from stkbd.cpp
int tek440x_state::mouseupdate()
{
constexpr int mouse_xya[3][4] = { { 0, 0, 0, 0 }, { 1, 1, 0, 0 }, { 0, 1, 1, 0 } };
constexpr int mouse_xyb[3][4] = { { 0, 0, 0, 0 }, { 0, 1, 1, 0 }, { 1, 1, 0, 0 } };

	uint8_t x = m_mousex->read();
	uint8_t y = m_mousey->read();

	if (m_mouse_pc == 0)
	{
		if (x == m_mouse_x)
			m_mouse_px = PHASE_STATIC;
		else if ((x > m_mouse_x) || (x == 0 && m_mouse_x == 0xff))
			m_mouse_px = PHASE_POSITIVE;
		else if ((x < m_mouse_x) || (x == 0xff && m_mouse_x == 0))
			m_mouse_px = PHASE_NEGATIVE;

		if (y == m_mouse_y)
			m_mouse_py = PHASE_STATIC;
		else if ((y > m_mouse_y) || (y == 0 && m_mouse_y == 0xff))
			m_mouse_py = PHASE_POSITIVE;
		else if ((y < m_mouse_y) || (y == 0xff && m_mouse_y == 0))
			m_mouse_py = PHASE_NEGATIVE;

		m_mouse_x = x;
		m_mouse_y = y;
	}

	m_mouse <<= 4;
	m_mouse &= ~15;

	m_mouse |= mouse_xyb[m_mouse_px][m_mouse_pc];      // XB
	m_mouse |= mouse_xya[m_mouse_px][m_mouse_pc] << 1; // XA
	m_mouse |= mouse_xyb[m_mouse_py][m_mouse_pc] << 2; // YA
	m_mouse |= mouse_xya[m_mouse_py][m_mouse_pc] << 3; // YB

	m_mouse_pc++;
	m_mouse_pc &= 0x03;

	return m_mouse;
}

u8 tek440x_state::mouse_r(offs_t offset)
{
	u8 ans = 0;

	switch (offset)
	{
		case 0:
			ans = ~(m_old_mouse_x - m_mouse_x);
			if (!machine().side_effects_disabled())
			{
				m_old_mouse_x = m_mouse_x;
			}
			break;
		case 2:
			ans = ~(m_old_mouse_y - m_mouse_y);
			if (!machine().side_effects_disabled())
			{
				m_old_mouse_y = m_mouse_y;
			}
			ans ^= (m_diag & 15);
			break;
		case 4:
			if (!machine().side_effects_disabled())
			{
				m_mouse_btns <<= 3;
				m_mouse_btns |=  m_mousebtn->read() & 7;        // selftest xor diag register with it
			}
			ans = m_mouse_btns & 0x1f;
			ans ^= (m_diag & 15) << 3;
			ans |= 0x80;                                    // VCC from calender(?)
			break;
		case 6:
			if (!machine().side_effects_disabled())
			{
				mouseupdate();
			}
			break;

		default:
			if (!machine().side_effects_disabled())
			{
				m_old_mouse_x = m_old_mouse_y = 0;
			}
			break;
	}

	return ans;
}

void tek440x_state::mouse_w(u8 data)
{
	m_mouse = data;
	LOG("mouse select(%x)\n", m_mouse);
}

void tek440x_state::printer_pc_w(u8 data)
{
	LOG("printer_pc_w(%02x)\n", data);

	if (!m_kb_rclamp && BIT(m_printer_pc, 2) != BIT(data, 2))
		m_keyboard->kdo_w(!BIT(data, 2) || m_kb_tdata);

	m_printer_pc = data;
}


void tek440x_state::kb_rdata_w(int state)
{
	m_kb_rdata = state;
	if (!m_kb_rclamp)
		m_duart->rx_a_w(state);
}

void tek440x_state::kb_rclamp_w(int state)
{
	if (m_kb_rclamp != !state)
	{
		m_kb_rclamp = !state;

		// Clamp RXDA to 1 and KBRDATA to 0 when DUART asserts RxRDYA
		if (m_kb_tdata || !m_kb_loop)
			m_keyboard->kdo_w(state);
		m_duart->rx_a_w(state ? m_kb_rdata : 1);
	}
}

void tek440x_state::kb_tdata_w(int state)
{
	if (m_kb_tdata != state)
	{
		m_kb_tdata = state;

		m_duart->ip4_w(!state);
		if (m_kb_loop && m_kb_rdata && !m_kb_rclamp)
			m_keyboard->kdo_w(state);
	}
}

void tek440x_state::timer_irq(int state)
{
	LOGMASKED(LOG_IRQ,"%10s: timer IRQ_1 state(%d)\n", machine().time().as_string(8), state);

	if (!machine().side_effects_disabled())
	{
		if (state == 0)
		{
			m_maincpu->set_input_line(M68K_IRQ_1, ASSERT_LINE);

			m_u244latch = true;
		}
		else
		if (m_u244latch)
		{
			m_maincpu->set_input_line(M68K_IRQ_1, CLEAR_LINE);
		}
	}
}

// to handle offset 0x1xx reads resetting TPInt...
u16 tek440x_state::timer_r(offs_t offset)
{
	LOGMASKED(LOG_TIMER_RD,"%10s: timer_r %08x pc(%08x)\n", machine().time().as_string(8), offset, m_maincpu->pc());

	if (!machine().side_effects_disabled())
	{
		if (m_u244latch)
		{
			LOGMASKED(LOG_IRQ,"timer_r: IRQ_1 clear\n");
			m_maincpu->set_input_line(M68K_IRQ_1, CLEAR_LINE);
			m_u244latch = false;
		}
	}

	return m_timer->read16(offset);
}

// to handle offset 0x1xx writes resetting TPInt...
void tek440x_state::timer_w(offs_t offset, u16 data)
{
	LOGMASKED(LOG_TIMER_WR, "timer_w %08x %04x pc(%08x)\n", OFF16_TO_OFF8(offset), data, m_maincpu->pc());
	m_timer->write16(offset, data);

	if (!machine().side_effects_disabled())
	{
		//if (m_u244latch)
		{
			LOGMASKED(LOG_IRQ,"timer_w: M68K_IRQ_1 clear\n");
			m_maincpu->set_input_line(M68K_IRQ_1, CLEAR_LINE);
			m_u244latch = false;
		}
	}
}

u8 tek440x_state::duart_r(offs_t offset)
{
	return m_duart->read(offset);
}

void tek440x_state::duart_w(offs_t offset, u8 data)
{
	// Transmit Buffer?
	if (offset == 3)
	{
		if (m_kb_loop)
		{
			m_duart->write(0x0, 0x80);
		}
	}

	m_duart->write(offset, data);
}

u8 tek440x_state::nvram_r(address_space &space, offs_t offset)
{
	u8 data = m_novram->read(space, offset);

	LOG("%s: nvram_r(0x%x) => 0x%02x\n", machine().describe_context(), offset, data);

	// kick it up to top 4 bits
	return data << 4;
}

void tek440x_state::nvram_w(offs_t offset, u8 data)
{
	LOG("%s: nvram_w(0x%x) <= %02x\n", machine().describe_context(), offset, data);

	m_novram->write(offset, data >> 4);
}

u8 tek440x_state::recall_r()
{
	if (!machine().side_effects_disabled())
	{
		LOG("%s: recall_r\n", machine().describe_context());
		m_novram->recall(1);
		m_novram->recall(0);
	}

	return 0xff;
}

void tek440x_state::recall_w(u8 data)
{
	LOG("%s: recall_w\n", machine().describe_context());
	m_novram->recall(1);
	m_novram->recall(0);
}

u8 tek440x_state::store_r()
{
	if (!machine().side_effects_disabled())
	{
		LOG("%s: store_r\n", machine().describe_context());
		m_novram->store(1);
		m_novram->store(0);
	}

	return 0xff;
}

void tek440x_state::store_w(u8 data)
{
	LOG("%s: store_w\n", machine().describe_context());
	m_novram->store(1);
	m_novram->store(0);
}

void tek440x_state::palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(0xba, 0xe5, 0xff));   // 2 color framebuffer  P4 phosphor
	palette.set_pen_color(1, rgb_t(0x00, 0x00, 0x00));
}

void tek440x_state::logical_map(address_map &map)
{
	map(0x000000, 0x7fffff).rw(FUNC(tek440x_state::memory_r), FUNC(tek440x_state::memory_w));

#ifdef USE_MMU_INLINE
	map(0x800000, 0xffffff).rw(FUNC(tek440x_state::map_r), FUNC(tek440x_state::map_w));
#endif
}

void tek440x_state::physical_map(address_map &map)
{
	map(0x600000, 0x61ffff).ram().share("vram");

	// 700000-71ffff spare 0
	// 720000-720fff spare 1 (ethernet)
	map(0x720000, 0x720007).rw(m_lance, FUNC(am79c90_device::regs_r), FUNC(am79c90_device::regs_w));

	// maps 128 address range to nvram (see p2.8-3)
	// 721000-72107f net ram (A0 ignored, uses A1-A6)
	map(0x721000, 0x72107f).umask16(0xff00).cswidth(16).rw(FUNC(tek440x_state::nvram_r), FUNC(tek440x_state::nvram_w));
	// 722000-722fff nvram nybbles
	map(0x722000, 0x722fff).rw(FUNC(tek440x_state::recall_r), FUNC(tek440x_state::recall_w));
	map(0x723000, 0x723fff).rw(FUNC(tek440x_state::store_r), FUNC(tek440x_state::store_w));

	map(0x740000, 0x747fff).rom().mirror(0x8000).region("bootrom", 0);

	map(0x760000, 0x760fff).ram().mirror(0xf000); // debug RAM

	// 780000-79ffff processor board I/O
	map(0x780000, 0x780000).rw(FUNC(tek440x_state::mapcntl_r), FUNC(tek440x_state::mapcntl_w));
	// 782000-783fff: video address registers
	map(0x782000, 0x782003).rw(FUNC(tek440x_state::videoaddr_r),FUNC(tek440x_state::videoaddr_w));
	// 784000-785fff: video control registers
	map(0x784000, 0x784000).rw(FUNC(tek440x_state::videocntl_r),FUNC(tek440x_state::videocntl_w));
	// 786000-787fff: spare
	map(0x788000, 0x788000).w(FUNC(tek440x_state::sound_w));
	map(0x78a000, 0x78bfff).rw(FUNC(tek440x_state::fpu_r),FUNC(tek440x_state::fpu_w));
	// this is the DEBUG serial port
	map(0x78c000, 0x78c007).rw(m_acia, FUNC(mos6551_device::read), FUNC(mos6551_device::write)).umask16(0xff00);
	// 78e000-78ffff: spare

	// 7a0000-7bffff peripheral board I/O
	// 7a0000-7affff: reserved
	map(0x7b0000, 0x7b0000).rw(FUNC(tek440x_state::diag_r),FUNC(tek440x_state::diag_w));
	// 7b1000-7b1fff: diagnostic registers
	// 7b2000-7b3fff: Centronics printer data
	map(0x7b2000, 0x7b3fff).rw(m_printer, FUNC(i8255_device::read), FUNC(i8255_device::write));

	map(0x7b4000, 0x7b401f).rw(FUNC(tek440x_state::duart_r), FUNC(tek440x_state::duart_w)).umask16(0xff00);
	// 7b6000-7b7fff: Mouse
	map(0x7b6000, 0x7b6fff).rw(FUNC(tek440x_state::mouse_r),FUNC(tek440x_state::mouse_w));

	map(0x7b8000, 0x7b8003).rw(m_timer, FUNC(am9513_device::read16), FUNC(am9513_device::write16));
	map(0x7b8100, 0x7b8103).rw(FUNC(tek440x_state::timer_r), FUNC(tek440x_state::timer_w));

	// 7ba000-7bbfff: MC146818 RTC
	map(0x7ba000, 0x7ba03f).rw(m_rtc, FUNC(mc146818_device::read_direct), FUNC(mc146818_device::write_direct));


	map(0x7bc000, 0x7bc000).lw8(
		[this](u8 data)
		{
			m_scsi->set_own_id(data & 7);

			// TODO: bit 7 -> SCSI bus reset
			LOG("scsi bus reset %d\n", BIT(data, 7));
			if (BIT(data, 7))
			{
				//m_scsi->cmd_w(0);
			}

		}, "scsi_addr"); // 7bc000-7bdfff: SCSI bus address registers
	map(0x7be000, 0x7be01f).m(m_scsi, FUNC(ncr5385_device::map)).umask16(0xff00); //.mirror(0x1fe0) .cswidth(16);

	// 7c0000-7fffff EPROM application space
	map(0x7c0000, 0x7fffff).nopr();
}

/*************************************
 *
 *  Port definitions
 *
 *************************************/

static INPUT_PORTS_START( tek4404 )
	PORT_START("MOUSEX")
	PORT_BIT( 0x00ff, 0, IPT_MOUSE_X ) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_MINMAX(0, 255) PORT_PLAYER(1)

	PORT_START("MOUSEY")
	PORT_BIT( 0x00ff, 0, IPT_MOUSE_Y ) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_MINMAX(0, 255) PORT_PLAYER(1)

	PORT_START("MOUSEBTN")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("Mouse Button 1")      // left
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("Mouse Button 2")      // right
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_NAME("Mouse Button 3")      // middle
INPUT_PORTS_END

/*************************************
 *
 *  Machine driver
 *
 *************************************/

static void scsi_devices(device_slot_interface &device)
{
	device.option_add("harddisk", NSCSI_ADAPTEC);
	device.option_add("tek_msu_fdc", TEK_MSU_FDC);
}


// ncr5385 emulation raises IRQ3 on last byte written where 68000 relies on there being time after last write to clear
// internal flags before waiting for IRQ, so IRQ processed then CPU continues clearing flags and waits forever.
TIMER_CALLBACK_MEMBER(tek440x_state::raise_irq3)
{
	m_maincpu->set_input_line(M68K_IRQ_3, ASSERT_LINE);
}

void tek440x_state::delayed_irq3(int state)
{
	LOGMASKED(LOG_IRQ, "%s: \033[31mdelayed_irq3 state(%d)\033[0m\n", machine().time().as_string(8), state);

	if (state)
	{
		// give target some time
		m_irq_delay_timer->adjust(attotime::from_usec(30));
	}
	else
	{
		m_irq_delay_timer->adjust(attotime::never);
		m_maincpu->set_input_line(M68K_IRQ_3, CLEAR_LINE);
	}
}

// interrupts
// 7 debug
// 6 vsync
// 5 uart
// 4 spare
// 3 scsi
// 2 dma (network?)
// 1 timer/printer

void tek440x_state::tek4404(machine_config &config)
{
	/* basic machine hardware */
	M68010_TEKMMU(config, m_maincpu, 40_MHz_XTAL / 4); // MC68010L10
	// TODO: Use 20MHz CPU rather than using -speed 2 which breaks RTC, audio etc etc

	RAM(config, RAM_TAG).set_default_size("4M").set_extra_options("1M,2M,4M");

	m_maincpu->set_addrmap(AS_PROGRAM, &tek440x_state::logical_map);

	ADDRESS_MAP_BANK(config, m_vm);
	m_vm->set_addrmap(0, &tek440x_state::physical_map);
	m_vm->set_data_width(16);
	m_vm->set_addr_width(23);
	m_vm->set_endianness(ENDIANNESS_BIG);

	/* video hardware */
	SCREEN(config, m_screen);
	m_screen->set_video_attributes(VIDEO_UPDATE_BEFORE_VBLANK);
	m_screen->set_raw(25.2_MHz_XTAL, 800, 0, 640, 525, 0, 480); // 31.5 kHz horizontal (guessed), 60 Hz vertical
	m_screen->set_screen_update(FUNC(tek440x_state::screen_update));
	m_screen->set_palette("palette");
	m_screen->screen_vblank().set([this](int state)
	{
		LOGMASKED(LOG_IRQ,"%10s: vblank(%d) vint(%d)\n", machine().time().as_string(8), state, m_vint_enable);
		if (state && m_vint_enable)
		{
			m_maincpu->set_input_line(M68K_IRQ_6, ASSERT_LINE);
		}
	});
	PALETTE(config, "palette", FUNC(tek440x_state::palette),2);

	I8255A(config, m_printer);
	m_printer->in_pb_callback().set_constant(0x30);
	// HACK:  vblank always checks if printer status < 0
	m_printer->in_pb_callback().set_constant(0xb0);
	m_printer->out_pc_callback().set(FUNC(tek440x_state::printer_pc_w));

	NS32081(config, m_fpu, 20_MHz_XTAL / 2);
	m_fpu->out_spc().set(FUNC(tek440x_state::fpu_finished));

	// ethernet
	AM7990(config, m_lance, 40_MHz_XTAL / 4);
	m_lance->intr_out().set_inputline(m_maincpu, M68K_IRQ_2).invert();


	m_lance->dma_in().set([this](offs_t offset) {
		u16 data = m_vm->read16(OFF8_TO_OFF16(offset));
		LOGMASKED(LOG_LANCE, "dma_in 0x%08x => %04x\n",offset,data);
		return data;
	});
	m_lance->dma_out().set([this](offs_t offset, u16 data, u16 mem_mask) {
		LOGMASKED(LOG_LANCE, "dma_out 0x%08x <= %04x\n",offset, data);
		return m_vm->write16(OFF8_TO_OFF16(offset),data, mem_mask);
	});

	X2210(config, m_novram);

	// primary rs232 connection /dev/comm  (tagging as "terminal" makes mame open double-width window)
	rs232_port_device &rs232a(RS232_PORT(config, RS232_A_TAG, default_rs232_devices, nullptr));
	rs232a.rxd_handler().set("duart", FUNC(mc68681_device::rx_b_w));
	rs232a.cts_handler().set("duart", FUNC(mc68681_device::ip0_w));

	// DEBUG serial port
	MOS6551(config, m_acia, 40_MHz_XTAL / 4 / 10);
	m_acia->set_xtal(1.8432_MHz_XTAL);
	m_acia->txd_handler().set(RS232_B_TAG, FUNC(rs232_port_device::write_txd));
	m_acia->irq_handler().set_inputline(m_maincpu, M68K_IRQ_7);

	rs232_port_device &rs232b(RS232_PORT(config, RS232_B_TAG, default_rs232_devices, nullptr));
	rs232b.rxd_handler().set(m_acia, FUNC(mos6551_device::write_rxd));
	rs232b.dcd_handler().set(m_acia, FUNC(mos6551_device::write_dcd));
	rs232b.dsr_handler().set(m_acia, FUNC(mos6551_device::write_dsr));
	rs232b.cts_handler().set(m_acia, FUNC(mos6551_device::write_cts));

	MC68681(config, m_duart, 14.7456_MHz_XTAL / 4);
	// CHAN A: keyboard
	m_duart->irq_cb().set_inputline(m_maincpu, M68K_IRQ_5); // auto-vectored
	m_duart->outport_cb().set(FUNC(tek440x_state::kb_rclamp_w)).bit(4);
	m_duart->outport_cb().append(m_keyboard, FUNC(tek410x_keyboard_device::reset_w)).bit(3);
	m_duart->a_tx_cb().set(m_keyboard, FUNC(tek410x_keyboard_device::kdi_w));
	// CHAN B: /dev/comm
	m_duart->outport_cb().append(RS232_A_TAG, FUNC(rs232_port_device::write_rts)).bit(0);
	m_duart->b_tx_cb().set(RS232_A_TAG, FUNC(rs232_port_device::write_txd));

	TEK410X_KEYBOARD(config, m_keyboard);
	m_keyboard->tdata_callback().set(FUNC(tek440x_state::kb_tdata_w));
	m_keyboard->rdata_callback().set(FUNC(tek440x_state::kb_rdata_w));

	AM9513(config, m_timer, 40_MHz_XTAL / 4 / 10 ); // from CPU E output

	// see diagram page 2.2-6
	INPUT_MERGER_ALL_HIGH(config, "irq1").output_handler().set(FUNC(tek440x_state::timer_irq));
	m_timer->out1_cb().set("irq1", FUNC(input_merger_device::in_w<0>));
	m_timer->out2_cb().set("irq1", FUNC(input_merger_device::in_w<1>));

	MC146818(config, m_rtc, 32.768_kHz_XTAL);

	auto &scsi(NSCSI_BUS(config, "scsi"));
	// hard disk is a Micropolis 1304 (https://www.micropolis.com/support/hard-drives/1304)
	// with an Adaptec 4000 chipset inside the Mass Storage Unit
	NSCSI_CONNECTOR(config, "scsi:0", scsi_devices, "harddisk");
	NSCSI_CONNECTOR(config, "scsi:1", scsi_devices, "tek_msu_fdc");
	NSCSI_CONNECTOR(config, "scsi:2", scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:3", scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:4", scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:5", scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:6", scsi_devices, nullptr);
	// clock crystal p2.2-25
	NCR5385(config, m_scsi, 40_MHz_XTAL / 4);
	scsi.set_external_device(7, m_scsi);
	m_scsi->irq().set(FUNC(tek440x_state::delayed_irq3));

	SPEAKER(config, "mono").front_center();

	SN76496(config, m_snsnd, 25.2_MHz_XTAL / 8).add_route(ALL_OUTPUTS, "mono", 0.80);
	m_snsnd->ready_cb().set(FUNC(tek440x_state::ready_sound));

	config.set_default_layout(layout_tek4404);
}



/*************************************
 *
 *  ROM definition(s)
 *
 *************************************/

ROM_START( tek4404 )
	ROM_REGION16_BE( 0x8000, "bootrom", 0 )
	ROM_LOAD16_BYTE( "tek_u158.bin", 0x000000, 0x004000, CRC(9939e660) SHA1(66b4309e93e4ff20c1295dc2ec2a8d6389b2578c) )
	ROM_LOAD16_BYTE( "tek_u163.bin", 0x000001, 0x004000, CRC(a82dcbb1) SHA1(a7e4545e9ea57619faacc1556fa346b18f870084) )

	ROM_REGION( 0x2000, "scsimfm", 0 )
	ROM_LOAD( "scsi_mfm.bin", 0x000000, 0x002000, CRC(b4293435) SHA1(5e2b96c19c4f5c63a5afa2de504d29fe64a4c908) )
ROM_END

} // anonymous namespace


/*************************************
 *
 *  Game driver(s)
 *
 *************************************/
//    YEAR  NAME     PARENT  COMPAT  MACHINE  INPUT    CLASS          INIT        COMPANY      FULLNAME                               FLAGS
COMP( 1984, tek4404, 0,      0,      tek4404, tek4404, tek440x_state, empty_init, "Tektronix", "4404 Artificial Intelligence System", MACHINE_IMPERFECT_CONTROLS | MACHINE_IMPERFECT_TIMING )


