// license:BSD-3-Clause
// copyright-holders: Nathan Woods, Raphael Nabet, R. Belmont, O. Galibert
/****************************************************************************

    macii.cpp
    Macintosh II ("Becks, Cabernet, Ikki, Little Big Mac, Paris, Reno, Uzi, Milwaukee")
    Macintosh II FDHD (Codenames not known)
    Macintosh IIx ("Spock, Stratos")
    Macintosh IIcx ("Atlantic, Cobra, Aurora")
    Macintosh SE/30 ("Fafnir, Green Jade")

    Driver by R. Belmont and O. Galibert, based on work by Nathan Woods, Ernesto Corvi, and Raphael Nabet

****************************************************************************/

#include "emu.h"

#include "adbmodem.h"
#include "macrtc.h"
#include "macscsi.h"
#include "mactoolbox.h"

#include "bus/adb/adb.h"
#include "bus/adb/cards.h"
#include "bus/nscsi/cd.h"
#include "bus/nscsi/devices.h"
#include "bus/macpds/macpds.h"
#include "bus/nubus/nubus.h"
#include "bus/nubus/cards.h"
#include "bus/rs232/rs232.h"
#include "cpu/m68000/m68020.h"
#include "cpu/m68000/m68030.h"
#include "cpu/m68000/m68kmusashi.h"
#include "machine/6522via.h"
#include "machine/applefdintf.h"
#include "machine/iwm.h"
#include "machine/ncr5380.h"
#include "machine/nscsi_bus.h"
#include "machine/ram.h"
#include "machine/swim1.h"
#include "machine/timer.h"
#include "machine/z80scc.h"
#include "sound/asc.h"

#include "emupal.h"
#include "screen.h"
#include "softlist_dev.h"
#include "speaker.h"

#include "formats/ap_dsk35.h"

#include "endianness.h"

//#define VERBOSE 1
#include "logmacro.h"

namespace {

#define C15M (15.6672_MHz_XTAL)
#define C7M  (C15M/2)

// video parameters for classic Macs
constexpr int MAC_H_VIS   = 512;
constexpr int MAC_V_VIS   = 342;
constexpr int MAC_H_TOTAL = 704;  // (512+192)
constexpr int MAC_V_TOTAL = 370; // (342+28)

// Mac driver data

class macii_state:public driver_device
{
public:
	macii_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_via1(*this, "via6522_0"),
		m_via2(*this, "via6522_1"),
		m_asc(*this, "asc"),
		m_adbmodem(*this, "adbmodem"),
		m_adbbus(*this, "adb"),
		m_ram(*this, RAM_TAG),
		m_scc(*this, "scc"),
		m_ncr5380(*this, "ncr5380"),
		m_scsihelp(*this, "scsihelp"),
		m_fdc(*this, "fdc"),
		m_floppy(*this, "fdc:%d", 0U),
		m_rtc(*this, "rtc"),
		m_vram(*this,"vram"),
		m_screen(*this, "screen"),
		m_overlay(0),
		m_via2_vbl(0),
		m_se30_vbl_enable(0),
		m_nubus_irq_state(0),
		m_glue_ram_size(0),
		m_is_original_ii(false),
		m_adb_irq_pending(0),
		m_screen_buffer(0),
		m_scc_interrupt(false),
		m_via_interrupt(false),
		m_via2_interrupt(false),
		m_scsi_interrupt(false),
		m_last_taken_interrupt(0),
		m_via2_ca1_hack(0),
		m_rom_size(0),
		m_rom_ptr(nullptr),
		m_scanline_timer(nullptr),
		m_cur_floppy(nullptr)
	{
	}

	void macii(machine_config &config) ATTR_COLD;
	void maciihmu(machine_config &config) ATTR_COLD;
	void maciihd(machine_config &config) ATTR_COLD;
	void maciix(machine_config &config) ATTR_COLD;
	void maciicx(machine_config &config) ATTR_COLD;
	void macse30(machine_config &config) ATTR_COLD;

	void macii_init() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	void set_memory_overlay(int overlay);
	void map_ram();
	void scc_mouse_irq(int x, int y);
	void nubus_slot_interrupt(u8 slot, u32 state);
	void set_scc_interrupt(int state);
	void set_via_interrupt(int value);
	void set_via2_interrupt(int value);
	void field_interrupts();
	void vblank_irq();
	void update_volume();

	void via_sync();
	u16 via_r(offs_t offset);
	void via_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u16 via2_r(offs_t offset);
	void via2_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u16 iwm_r(offs_t offset, u16 mem_mask = ~0);
	void iwm_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u16 scc_r(offs_t offset);
	void scc_w(offs_t offset, u16 data);
	u16 scsi_r(offs_t offset, u16 mem_mask = ~0);
	void scsi_w(offs_t offset, u16 data, u16 mem_mask = ~0);
	u32 scsi_drq_r(offs_t offset, u32 mem_mask = ~0);
	void scsi_drq_w(offs_t offset, u32 data, u32 mem_mask = ~0);
	void scsi_berr_w(u8 data);

	template <int Slot> void nubus_irq_w(int state);

	void scsi_irq(int state);
	void mac_asc_irq(int state);
	void adb_irq_w(int state) { m_adb_irq_pending = state; }

	void macii_map(address_map &map) ATTR_COLD;
	void macse30_map(address_map &map) ATTR_COLD;

	void phases_w(u8 phases);
	void devsel_w(u8 devsel);

	u32 screen_update_macse30(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);

	TIMER_CALLBACK_MEMBER(scanline_tick);
	u8 via_in_a();
	u8 iicx_via_in_a();
	u8 via_in_b();
	void via_out_a(u8 data);
	void via_out_b(u8 data);
	void se30_via_out_b(u8 data);
	u8 via2_in_a();
	u8 via2_in_b();
	u8 iix_via2_in_b();
	void via2_out_a(u8 data);
	void via2_out_b(u8 data);
	void hmmu_via2_out_b(u8 data);
	void cpu_reset_w(int state);
	void state_load();
	void via_irq(int state);
	void via2_irq(int state);

	required_device<m68000_musashi_device> m_maincpu;
	required_device<via6522_device> m_via1;
	required_device<via6522_device> m_via2;
	required_device<asc_device> m_asc;
	optional_device<adbmodem_device> m_adbmodem;
	required_device<adb_bus_device> m_adbbus;
	required_device<ram_device> m_ram;
	required_device<z80scc_device> m_scc;
	required_device<ncr53c80_device> m_ncr5380;
	required_device<mac_scsi_helper_device> m_scsihelp;
	required_device<applefdintf_device> m_fdc;
	required_device_array<floppy_connector, 2> m_floppy;
	required_device<rtc3430042_device> m_rtc;
	optional_shared_ptr<u32> m_vram;
	optional_device<screen_device> m_screen;

	u32 m_overlay;
	u32 m_via2_vbl;
	u32 m_se30_vbl_enable;
	u8 m_nubus_irq_state = 0x3f;
	u8 m_glue_ram_size;
	bool m_is_original_ii;

	int m_adb_irq_pending;
	int m_screen_buffer;

	// interrupts
	int m_scc_interrupt, m_via_interrupt, m_via2_interrupt, m_scsi_interrupt, m_last_taken_interrupt;

	int m_via2_ca1_hack;
	u32 m_rom_size;
	u32 *m_rom_ptr;

	emu_timer *m_scanline_timer;

	floppy_image_device *m_cur_floppy;
};

u32 macii_state::screen_update_macse30(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	u32 const video_base = (m_screen_buffer ? 0x8000 : 0) + (MAC_H_VIS / 8);
	auto const video_ram = util::big_endian_cast<const u16>(&m_vram[video_base / 4]);

	for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
	{
		u32 *const line = &bitmap.pix(y);

		for (int x = 0; x < MAC_H_VIS; x += 16)
		{
			u16 const word = video_ram[((y * MAC_H_VIS) / 16) + (x / 16)];
			for (int b = 0; b < 16; b++)
			{
				line[x + b] = BIT(word, 15 - b) ? 0 : 0xffffff;
			}
		}
	}
	return 0;
}

void macii_state::field_interrupts()
{
	int take_interrupt = -1;

	if (m_scc_interrupt)
	{
		take_interrupt = 4;
	}
	else if (m_via2_interrupt)
	{
		take_interrupt = 2;
	}
	else if (m_via_interrupt)
	{
		take_interrupt = 1;
	}

	if (m_last_taken_interrupt > -1)
	{
		m_maincpu->set_input_line(m_last_taken_interrupt, CLEAR_LINE);
		m_last_taken_interrupt = -1;
	}

	if (take_interrupt > -1)
	{
		m_maincpu->set_input_line(take_interrupt, ASSERT_LINE);
		m_last_taken_interrupt = take_interrupt;
	}
}

void macii_state::set_scc_interrupt(int state)
{
	m_scc_interrupt = state;
	this->field_interrupts();
}

void macii_state::set_via_interrupt(int value)
{
	m_via_interrupt = value;
	this->field_interrupts();
}

void macii_state::set_via2_interrupt(int value)
{
	m_via2_interrupt = value;
	this->field_interrupts();
}

void macii_state::mac_asc_irq(int state)
{
	m_via2->write_cb1(state ^ 1);
}

void macii_state::set_memory_overlay(int overlay)
{
	address_space &space = m_maincpu->space(AS_PROGRAM);

	if (overlay != m_overlay)
	{
		m_overlay = overlay;
		if (overlay)
		{
			// With the overlay on, $00000000-$3FFFFFFF all go to the ROM and
			// RAM can't be addressed at all (Guide pp. 131, 136; the power-up
			// steps on p. 244 give a smaller window)
			LOG("%s ROM overlay on\n", machine().describe_context());
			space.unmap_readwrite(0x00000000, 0x3fffffff);
			space.install_rom(0x00000000, m_rom_size - 1, 0x3fffffff & ~(m_rom_size - 1), m_rom_ptr);
		}
		else
		{
			map_ram();
		}
	}
}

u16 macii_state::scsi_r(offs_t offset, u16 mem_mask)
{
	int reg = (offset >> 3) & 0xf;

	bool pseudo_dma = (reg == 6) && (offset == 0x130);

	return m_scsihelp->read_wrapper(pseudo_dma, reg) << 8;
}

u32 macii_state::scsi_drq_r(offs_t offset, u32 mem_mask)
{
	switch (mem_mask)
	{
	case 0xff000000:
		return m_scsihelp->read_wrapper(true, 6) << 24;

	case 0xffff0000:
		return (m_scsihelp->read_wrapper(true, 6) << 24) | (m_scsihelp->read_wrapper(true, 6) << 16);

	case 0xffffffff:
		return (m_scsihelp->read_wrapper(true, 6) << 24) | (m_scsihelp->read_wrapper(true, 6) << 16) | (m_scsihelp->read_wrapper(true, 6) << 8) | m_scsihelp->read_wrapper(true, 6);

	default:
		logerror("scsi_drq_r: unknown mem_mask %08x\n", mem_mask);
	}

	return 0;
}

void macii_state::scsi_drq_w(offs_t offset, u32 data, u32 mem_mask)
{
	switch (mem_mask)
	{
	case 0xff000000:
		m_scsihelp->write_wrapper(true, 0, data >> 24);
		break;

	case 0xffff0000:
		m_scsihelp->write_wrapper(true, 0, data >> 24);
		m_scsihelp->write_wrapper(true, 0, data >> 16);
		break;

	case 0xffffffff:
		m_scsihelp->write_wrapper(true, 0, data >> 24);
		m_scsihelp->write_wrapper(true, 0, data >> 16);
		m_scsihelp->write_wrapper(true, 0, data >> 8);
		m_scsihelp->write_wrapper(true, 0, data & 0xff);
		break;

	default:
		logerror("scsi_drq_w: unknown mem_mask %08x\n", mem_mask);
		break;
	}
}

void macii_state::scsi_w(offs_t offset, u16 data, u16 mem_mask)
{
	int reg = (offset >> 3) & 0xf;

	//  logerror("scsi_w: data %x offset %x mask %x (PC=%x)\n", data, offset, mem_mask, m_maincpu->pc());

	bool pseudo_dma = (reg == 0) && (offset == 0x100);

	m_scsihelp->write_wrapper(pseudo_dma, reg, data >> 8);
}

void macii_state::scsi_irq(int state)
{
	m_via2->write_cb2(state ^ 1);
}

void macii_state::scsi_berr_w(u8 data)
{
	m_maincpu->pulse_input_line(M68K_LINE_BUSERROR, attotime::zero);
}

u16 macii_state::scc_r(offs_t offset)
{
	u16 result = m_scc->dc_ab_r(offset);
	return (result << 8) | result;
}

void macii_state::scc_w(offs_t offset, u16 data)
{
	m_scc->dc_ab_w(offset, data >> 8);
}

u16 macii_state::iwm_r(offs_t offset, u16 mem_mask)
{
	u16 result = m_fdc->read(offset >> 8);

	if (!machine().side_effects_disabled())
		m_maincpu->adjust_icount(-5);

	return (result << 8) | result;
}

void macii_state::iwm_w(offs_t offset, u16 data, u16 mem_mask)
{
	if (ACCESSING_BITS_0_7)
		m_fdc->write((offset >> 8), data & 0xff);
	else
		m_fdc->write((offset >> 8), data >> 8);

	if (!machine().side_effects_disabled())
		m_maincpu->adjust_icount(-5);
}

u8 macii_state::via_in_a()
{
	return 0x81;
}

u8 macii_state::iicx_via_in_a()
{
	return 0x81 | 0x40; // bit 6 set for IIcx and SE/30
}

u8 macii_state::via_in_b()
{
	u8 val = 0;

	if (!m_adb_irq_pending)
	{
		val |= 0x08;
	}

	val |= m_rtc->data_r();
	return val;
}

void macii_state::via_out_a(u8 data)
{
	m_screen_buffer = BIT(data, 6);
	if (m_cur_floppy)
		m_cur_floppy->ss_w(BIT(data, 5));
	set_memory_overlay(BIT(data, 4));
}

void macii_state::via_out_b(u8 data)
{
	m_adbmodem->set_via_state((data & 0x30) >> 4);

	m_rtc->ce_w(BIT(data, 2));
	m_rtc->data_w(BIT(data, 0));
	m_rtc->clk_w(BIT(data, 1));
}

void macii_state::se30_via_out_b(u8 data)
{
	// 0x40 = 0 means enable vblank on SE/30
	m_se30_vbl_enable = BIT(data, 6) ^ 1;

	// clear the interrupt if we disabled it
	if (!m_se30_vbl_enable)
	{
		nubus_slot_interrupt(0xe, 0);
	}

	via_out_b(data);
}

void macii_state::via_irq(int state)
{
	/* interrupt the 68k (level 1) */
	set_via_interrupt(state);
}

void macii_state::via_sync()
{
	// The via runs at 783.36KHz while the main cpu runs at 15MHz or
	// more, so we need to sync the access with the via clock.  Plus
	// the whole access takes half a (via) cycle and ends when synced
	// with the main cpu again.

	// Get the main cpu time
	u64 cycle = m_maincpu->total_cycles();

	// Get the number of the cycle the via is in at that time
	u64 via_cycle = cycle * m_via1->clock() / m_maincpu->clock();

	// The access is going to start at via_cycle+1 and end at
	// via_cycle+1.5, compute what that means in maincpu cycles (the
	// +1 rounds up, since the clocks are too different to ever be
	// synced).
	u64 main_cycle = (via_cycle * 2 + 3) * m_maincpu->clock() / (2 * m_via1->clock()) + 1;

	// Finally adjust the main cpu icount as needed.
	m_maincpu->adjust_icount(-int(main_cycle - cycle));
}

u16 macii_state::via_r(offs_t offset)
{
	if (!machine().side_effects_disabled())
		via_sync();

	u16 data;

	offset >>= 8;
	offset &= 0x0f;

	data = m_via1->read(offset);

	return (data & 0xff) | (data << 8);
}

void macii_state::via_w(offs_t offset, u16 data, u16 mem_mask)
{
	via_sync();

	offset >>= 8;
	offset &= 0x0f;

	if (ACCESSING_BITS_0_7)
		m_via1->write(offset, data & 0xff);
	if (ACCESSING_BITS_8_15)
		m_via1->write(offset, (data >> 8) & 0xff);
}

void macii_state::via2_irq(int state)
{
	set_via2_interrupt(state);
}

u16 macii_state::via2_r(offs_t offset)
{
	int data;

	if (!machine().side_effects_disabled())
		via_sync();

	offset >>= 8;
	offset &= 0x0f;

	data = m_via2->read(offset);

	return (data & 0xff) | (data << 8);
}

void macii_state::via2_w(offs_t offset, u16 data, u16 mem_mask)
{
	via_sync();

	offset >>= 8;
	offset &= 0x0f;

	if (ACCESSING_BITS_0_7)
		m_via2->write(offset, data & 0xff);
	if (ACCESSING_BITS_8_15)
		m_via2->write(offset, (data >> 8) & 0xff);
}

u8 macii_state::via2_in_a()
{
	return m_glue_ram_size | m_nubus_irq_state;
}

u8 macii_state::via2_in_b()
{
	// PB6 set for SE/30 and IIcx
	return 0xcf;
}

u8 macii_state::iix_via2_in_b()
{
	return 0x87;
}

void macii_state::via2_out_a(u8 data)
{
	// The RAM-size bits (v2RAM1/v2RAM0) give the size of bank A's RAM ICs
	// and so the address where the GLUE switches to bank B (Guide to the
	// Macintosh Family Hardware, 2nd ed., pp. 166-167, table 4-10).  The
	// RAM map doesn't depend on them: see map_ram().
	m_glue_ram_size = data & 0xc0;
}

void macii_state::map_ram()
{
	address_space &space = m_maincpu->space(AS_PROGRAM);
	u8 *const ram = m_ram->pointer();
	const u32 memsize = m_ram->size();
	u32 asize = (memsize >= 0x4000000) ? 0x4000000 : memsize;
	u32 bsize = 0;

	space.unmap_readwrite(0x00000000, 0x3fffffff);

	bool bNoMirroring = false;
	bool bMirrorB = false;
	switch (memsize / 0x100000)
	{
		case 1:
		case 16:
			bNoMirroring = true;
			break;

		case 2:
			asize = 0x100000;
			break;

		case 4:
			bNoMirroring = true;
			break;

		case 5:
			asize = 0x400000;
			bsize = 0x100000;
			bMirrorB = true;
			break;

		case 8:
			asize = 0x400000;
			break;

		case 17:
			asize = 0x01000000;
			bsize = 0x00100000;
			bMirrorB = true;
			break;

		case 20:
			asize = 0x01000000;
			bsize = 0x00400000;
			bMirrorB = true;
			break;

		case 65:
			bsize = 0x00100000;
			bMirrorB = true;
			break;

		case 68:
			bsize = 0x00400000;
			bMirrorB = true;
			break;

		case 80:
			bsize = 0x01000000;
			bMirrorB = true;
			break;
	}

	// Bank A is at 0 and bank B straight after it, where the RAM-size bits
	// the ROM sets put it; the GLUE moving bank B when software rewrites
	// the bits is not modelled.  The RAM repeats through the unused space
	// above it ("The contents of RAM and ROM are repeated throughout
	// unused address space assigned to memory", Guide p. 193); only the
	// copy just past the RAM is modelled, of bank A or bank B, which is
	// where the ROM's RAM test writes to check that the write lands at the
	// start of a bank.  The test skips 1, 4 and 16 MiB, which get no copy.
	const char *copy = "bank A copy above it";
	if (bNoMirroring)
		copy = "no copy above it";
	else if (bMirrorB)
		copy = "bank B copy above it";
	LOG("%s RAM at 0-%08x, %s\n", machine().describe_context(), memsize - 1, copy);
	space.install_ram(0x00000000, memsize - 1, ram);

	// Almost all supported sizes in the ROM need a bank A mirror afterward, but "non-power-of-2"
	// RAM sizes (ones where the size has more than 1 "1" bit, like 5 MiB or 68 MiB) need bank B
	// as the mirror instead.
	if (!bNoMirroring)
	{
		if (bMirrorB)
		{
			space.install_ram(memsize, memsize + bsize - 1, &ram[asize]);
		}
		else
		{
			space.install_ram(memsize, memsize + asize - 1, ram);
		}
	}
}

void macii_state::via2_out_b(u8 data)
{
	// chain 60.15 Hz to VIA1
	m_via1->write_ca1(data >> 7);
}

void macii_state::hmmu_via2_out_b(u8 data)
{
	m68000_musashi_device *m68k = downcast<m68000_musashi_device *>(m_maincpu.target());
	m68k->set_hmmu_enable((data & 0x8) ? M68K_HMMU_DISABLE : M68K_HMMU_ENABLE_II);
	via2_out_b(data);
}

void macii_state::machine_start()
{
	if (m_screen)
	{
		this->m_scanline_timer = timer_alloc(FUNC(macii_state::scanline_tick), this);
		this->m_scanline_timer->adjust(m_screen->time_until_pos(0, 0));
	}

	save_item(NAME(m_overlay));
	save_item(NAME(m_via2_vbl));
	save_item(NAME(m_se30_vbl_enable));
	save_item(NAME(m_nubus_irq_state));
	save_item(NAME(m_glue_ram_size));
	save_item(NAME(m_adb_irq_pending));
	save_item(NAME(m_screen_buffer));
	save_item(NAME(m_scc_interrupt));
	save_item(NAME(m_via_interrupt));
	save_item(NAME(m_via2_interrupt));
	save_item(NAME(m_scsi_interrupt));
	save_item(NAME(m_last_taken_interrupt));
	save_item(NAME(m_via2_ca1_hack));

	address_space &space = m_maincpu->space(AS_PROGRAM);
	const u32 rom_id = space.read_dword(0);

	if ((rom_id == 0x97851db6) || (rom_id == 0x9779d2c4))
	{
		m_is_original_ii = true;
	}
}

void macii_state::machine_reset()
{
	m_last_taken_interrupt = -1;

	/* setup the memory overlay */
	m_overlay = -1; // insure no match
	this->set_memory_overlay(1);

	/* setup videoram */
	this->m_screen_buffer = 1;

	m_via2_ca1_hack = 1;
	m_via2->write_ca1(1);
	m_via2->write_cb1(1);

	m_scsi_interrupt = 0;

	m_via2_vbl = 0;
	m_se30_vbl_enable = 0;
	m_nubus_irq_state = 0xff;
	m_last_taken_interrupt = 0;
}

// The RESET instruction drives the CPU's RESET pin, which is the board's
// /RESET: it brings "all of the internal devices" to their initial state
// (Guide to the Macintosh Family Hardware, 2nd ed., p. 244).  On the Mac II
// logic board (820-0228) the 68020's RESET shares a net with both VIAs, the
// IWM, the 5380 and the ADB modem (sheet 3, B13 pin 4), reset here, and with
// the ASC and the 68851, which are not; the later machines are assumed to
// match.  The IIcx (sheet 4, UL6 pin 4) and SE/30 (050-0253 sheet 4,
// UL11 pin 4) schematics show the ADB modem on /RESET too.  The SCC has no
// reset input.
void macii_state::cpu_reset_w(int state)
{
	if (!state)
		return;

	LOG("RESET from CPU\n");

	// VIA1's PA4 going high brings back the ROM overlay (p. 244)
	m_via1->reset();
	m_via2->reset();
	m_fdc->reset();
	m_ncr5380->reset();
	m_scsihelp->reset();
	m_adbmodem->reset();
}

void macii_state::state_load()
{
	int overlay = m_overlay;
	m_overlay = -1;
	set_memory_overlay(overlay);
}

void macii_state::macii_init()
{
	m_overlay = 1;
	m_scsi_interrupt = 0;
	m_scc_interrupt = 0;
	m_via_interrupt = 0;
	m_via2_interrupt = 0;

	m_rom_size = memregion("bootrom")->bytes();
	m_rom_ptr = reinterpret_cast<u32 *>(memregion("bootrom")->base());

	m_overlay = -1;
	set_memory_overlay(1);

	memset(m_ram->pointer(), 0, m_ram->size());

	/* save state stuff */
	machine().save().register_postload(save_prepost_delegate(FUNC(macii_state::state_load), this));
}

void macii_state::nubus_slot_interrupt(u8 slot, u32 state)
{
	constexpr u8 masks[8] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80};
	u8 mask = 0x3f;

	slot -= 9;

	if (state)
	{
		m_nubus_irq_state &= ~masks[slot];
	}
	else
	{
		m_nubus_irq_state |= masks[slot];
	}

	if ((m_nubus_irq_state & mask) != mask)
	{
		// HACK: sometimes we miss an ack (possible misbehavior in the VIA?)
		if (m_via2_ca1_hack == 0)
		{
			m_via2->write_ca1(1);
		}
		m_via2_ca1_hack = 0;
		m_via2->write_ca1(0);
	}
	else
	{
		m_via2_ca1_hack = 1;
		m_via2->write_ca1(1);
	}
}

void macii_state::vblank_irq()
{
	// handle SE/30 vblank IRQ
	if (m_se30_vbl_enable)
	{
		m_via2_vbl ^= 1;
		if (!m_via2_vbl)
		{
			this->nubus_slot_interrupt(0xe, 1);
		}
	}
}

TIMER_CALLBACK_MEMBER(macii_state::scanline_tick)
{
	const int scanline = m_screen->vpos();
	if (scanline == 0)
	{
		vblank_irq();
	}
	const int next_scanline = (scanline + 1) % MAC_V_TOTAL;
	m_scanline_timer->adjust(m_screen->time_until_pos(next_scanline), next_scanline);
}

template <int Slot> void macii_state::nubus_irq_w(int state)
{
	nubus_slot_interrupt(Slot, state);
}

template void macii_state::nubus_irq_w<9>(int state);
template void macii_state::nubus_irq_w<0xa>(int state);
template void macii_state::nubus_irq_w<0xb>(int state);
template void macii_state::nubus_irq_w<0xc>(int state);
template void macii_state::nubus_irq_w<0xd>(int state);
template void macii_state::nubus_irq_w<0xe>(int state);

void macii_state::phases_w(u8 phases)
{
	if (m_cur_floppy)
		m_cur_floppy->seek_phase_w(phases);
}

void macii_state::devsel_w(u8 devsel)
{
	if (devsel == 1)
		m_cur_floppy = m_floppy[0]->get_device();
	else if (devsel == 2)
		m_cur_floppy = m_floppy[1]->get_device();
	else
		m_cur_floppy = nullptr;
	m_fdc->set_floppy(m_cur_floppy);
	if (m_cur_floppy)
		m_cur_floppy->ss_w((m_via1->read_pa() & 0x20) >> 5);
}

/***************************************************************************
    ADDRESS MAPS
***************************************************************************/

void macii_state::macii_map(address_map &map)
{
	map(0x40000000, 0x4003ffff).rom().region("bootrom", 0).mirror(0x0ffc0000);

	// MMU remaps I/O without the F
	map(0x50000000, 0x50001fff).rw(FUNC(macii_state::via_r), FUNC(macii_state::via_w)).mirror(0x00f00000);
	map(0x50002000, 0x50003fff).rw(FUNC(macii_state::via2_r), FUNC(macii_state::via2_w)).mirror(0x00f00000);
	map(0x50004000, 0x50005fff).rw(FUNC(macii_state::scc_r), FUNC(macii_state::scc_w)).mirror(0x00f00000);
	map(0x50006000, 0x50006003).rw(FUNC(macii_state::scsi_drq_r), FUNC(macii_state::scsi_drq_w)).mirror(0x00f00000);
	map(0x50006060, 0x50006063).rw(FUNC(macii_state::scsi_drq_r), FUNC(macii_state::scsi_drq_w)).mirror(0x00f00000);
	map(0x50010000, 0x50011fff).rw(FUNC(macii_state::scsi_r), FUNC(macii_state::scsi_w)).mirror(0x00f00000);
	map(0x50012000, 0x50013fff).rw(FUNC(macii_state::scsi_drq_r), FUNC(macii_state::scsi_drq_w)).mirror(0x00f00000);
	map(0x50014000, 0x50015fff).rw(m_asc, FUNC(asc_device::read), FUNC(asc_device::write)).mirror(0x00f00000);
	map(0x50016000, 0x50017fff).rw(FUNC(macii_state::iwm_r), FUNC(macii_state::iwm_w)).mirror(0x00f00000);
	map(0x50040000, 0x50041fff).rw(FUNC(macii_state::via_r), FUNC(macii_state::via_w)).mirror(0x00f00000);
}

void macii_state::macse30_map(address_map &map)
{
	macii_map(map);

	map(0xfe000000, 0xfe00ffff).ram().share("vram");
	map(0xfee00000, 0xfee0ffff).ram().share("vram").mirror(0x000f0000);
	map(0xfeffe000, 0xfeffffff).rom().region("se30vrom", 0x0);
}

/***************************************************************************
    MACHINE DRIVERS
***************************************************************************/

void macii_state::macii(machine_config &config)
{
	M68020PMMU(config, m_maincpu, C15M);
	m_maincpu->reset_cb().set(FUNC(macii_state::cpu_reset_w));
	m_maincpu->set_addrmap(AS_PROGRAM, &macii_state::macii_map);
	m_maincpu->set_dasm_override(std::function(&mac68k_dasm_override), "mac68k_dasm_override");

	SPEAKER(config, "speaker", 2).front();
	ASC(config, m_asc, C15M);
	m_asc->irqf_callback().set(FUNC(macii_state::mac_asc_irq));
	m_asc->add_route(0, "speaker", 1.0, 0);
	m_asc->add_route(1, "speaker", 1.0, 1);

	RTC3430042(config, m_rtc, XTAL(32'768));
	m_rtc->cko_cb().set(m_via1, FUNC(via6522_device::write_ca2));

	IWM(config, m_fdc, C15M);
	m_fdc->devsel_cb().set(FUNC(macii_state::devsel_w));
	m_fdc->phases_cb().set(FUNC(macii_state::phases_w));
	applefdintf_device::add_35(config, m_floppy[0]);
	applefdintf_device::add_35_nc(config, m_floppy[1]);

	SCC85C30(config, m_scc, C7M);
	m_scc->configure_channels(3'686'400, 3'686'400, 3'686'400, 3'686'400);
	m_scc->out_int_callback().set(FUNC(macii_state::set_scc_interrupt));
	m_scc->out_txda_callback().set("modem", FUNC(rs232_port_device::write_txd));
	m_scc->out_txdb_callback().set("printer", FUNC(rs232_port_device::write_txd));
	// mini-DIN-8 serial ports: HSKo (pin 1) is driven from the SCC's /DTR
	// through a 26LS30 line driver; GPi (pin 7) reaches /DCD
	m_scc->out_dtra_callback().set("modem", FUNC(rs232_port_device::write_dtr));
	m_scc->out_dtrb_callback().set("printer", FUNC(rs232_port_device::write_dtr));

	rs232_port_device &rs232a(RS232_PORT(config, "modem", default_rs232_devices, nullptr));
	rs232a.rxd_handler().set(m_scc, FUNC(z80scc_device::rxa_w));
	rs232a.dcd_handler().set(m_scc, FUNC(z80scc_device::dcda_w));
	rs232a.cts_handler().set(m_scc, FUNC(z80scc_device::ctsa_w));

	rs232_port_device &rs232b(RS232_PORT(config, "printer", default_rs232_devices, nullptr));
	rs232b.rxd_handler().set(m_scc, FUNC(z80scc_device::rxb_w));
	rs232b.dcd_handler().set(m_scc, FUNC(z80scc_device::dcdb_w));
	rs232b.cts_handler().set(m_scc, FUNC(z80scc_device::ctsb_w));

	auto &scsi(NSCSI_BUS(config, "scsi"));
	NSCSI_CONNECTOR(config, "scsi:0", mac_scsi_devices, "harddisk");
	NSCSI_CONNECTOR(config, "scsi:1", mac_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:2", mac_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:3").option_set("cdrom", NSCSI_CDROM_APPLE).machine_config([](device_t *device)
																							{
			device->subdevice<cdda_device>("cdda")->add_route(0, "^^speaker", 1.0, 0);
			device->subdevice<cdda_device>("cdda")->add_route(1, "^^speaker", 1.0, 1); });
	NSCSI_CONNECTOR(config, "scsi:4", mac_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:5", mac_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:6", mac_scsi_devices, nullptr);
	NCR53C80(config, m_ncr5380);
	scsi.set_external_device(7, m_ncr5380);
	m_ncr5380->irq_handler().set(DEVICE_SELF, FUNC(macii_state::scsi_irq));
	m_ncr5380->drq_handler().set(m_scsihelp, FUNC(mac_scsi_helper_device::drq_w));

	MAC_SCSI_HELPER(config, m_scsihelp);
	m_scsihelp->scsi_read_callback().set(m_ncr5380, FUNC(ncr53c80_device::read));
	m_scsihelp->scsi_write_callback().set(m_ncr5380, FUNC(ncr53c80_device::write));
	m_scsihelp->scsi_dma_read_callback().set(m_ncr5380, FUNC(ncr53c80_device::dma_r));
	m_scsihelp->scsi_dma_write_callback().set(m_ncr5380, FUNC(ncr53c80_device::dma_w));
	m_scsihelp->cpu_halt_callback().set_inputline(m_maincpu, INPUT_LINE_HALT);
	m_scsihelp->timeout_error_callback().set(FUNC(macii_state::scsi_berr_w));

	SOFTWARE_LIST(config, "hdd_list").set_original("mac_hdd").set_filter("MC68020");
	SOFTWARE_LIST(config, "cd_list").set_original("mac_cdrom").set_filter("MC68020");

	nubus_device &nubus(NUBUS(config, "nubus"));
	nubus.set_space(m_maincpu, AS_PROGRAM);
	nubus.out_irq9_callback().set(FUNC(macii_state::nubus_irq_w<9>));
	nubus.out_irqa_callback().set(FUNC(macii_state::nubus_irq_w<0xa>));
	nubus.out_irqb_callback().set(FUNC(macii_state::nubus_irq_w<0xb>));
	nubus.out_irqc_callback().set(FUNC(macii_state::nubus_irq_w<0xc>));
	nubus.out_irqd_callback().set(FUNC(macii_state::nubus_irq_w<0xd>));
	nubus.out_irqe_callback().set(FUNC(macii_state::nubus_irq_w<0xe>));
	NUBUS_SLOT(config, "nb9", "nubus", mac_nubus_cards, "mdc824");
	NUBUS_SLOT(config, "nba", "nubus", mac_nubus_cards, nullptr);
	NUBUS_SLOT(config, "nbb", "nubus", mac_nubus_cards, nullptr);
	NUBUS_SLOT(config, "nbc", "nubus", mac_nubus_cards, nullptr);
	NUBUS_SLOT(config, "nbd", "nubus", mac_nubus_cards, nullptr);
	NUBUS_SLOT(config, "nbe", "nubus", mac_nubus_cards, nullptr);

	R65NC22(config, m_via1, C7M/10);
	m_via1->readpa_handler().set(FUNC(macii_state::via_in_a));
	m_via1->readpb_handler().set(FUNC(macii_state::via_in_b));
	m_via1->writepa_handler().set(FUNC(macii_state::via_out_a));
	m_via1->writepb_handler().set(FUNC(macii_state::via_out_b));
	m_via1->irq_handler().set(FUNC(macii_state::via_irq));

	R65NC22(config, m_via2, C7M/10);
	m_via2->readpa_handler().set(FUNC(macii_state::via2_in_a));
	m_via2->readpb_handler().set(FUNC(macii_state::via2_in_b));
	m_via2->writepa_handler().set(FUNC(macii_state::via2_out_a));
	m_via2->writepb_handler().set(FUNC(macii_state::via2_out_b));
	m_via2->irq_handler().set(FUNC(macii_state::via2_irq));

	ADBMODEM(config, m_adbmodem, C7M);
	m_adbmodem->via_clock_callback().set(m_via1, FUNC(via6522_device::write_cb1));
	m_adbmodem->via_data_callback().set(m_via1, FUNC(via6522_device::write_cb2));
	m_adbmodem->linechange_callback().set(m_adbbus, FUNC(adb_bus_device::adb_host_line_w));
	m_adbmodem->irq_callback().set(FUNC(macii_state::adb_irq_w));
	m_via1->cb2_handler().set(m_adbmodem, FUNC(adbmodem_device::set_via_data));
	config.set_perfect_quantum(m_maincpu);

	ADB_BUS(config, m_adbbus);
	m_adbbus->out_adb_callback().set(m_adbmodem, FUNC(adbmodem_device::set_adb_line));
	ADB_CONNECTOR(config, "adb:0", adb_devices, "hle_keyboard");
	ADB_CONNECTOR(config, "adb:1", adb_devices, "hle_mouse");

	RAM(config, m_ram);
	m_ram->set_default_size("2M");
	// The original Mac II will go off the rails if it sees RAM greater than 8MB.
	// This was fixed for the II FDHD/IIx/IIcx/SE30 ROM.
	m_ram->set_extra_options("1M,4M,5M,8M");

	SOFTWARE_LIST(config, "flop_mac35_orig").set_original("mac_flop_orig").set_filter("MC68020");
	SOFTWARE_LIST(config, "flop_mac35_clean").set_original("mac_flop_clcracked").set_filter("MC68020");
	SOFTWARE_LIST(config, "flop35_list").set_original("mac_flop").set_filter("MC68020");
}

void macii_state::maciihmu(machine_config &config)
{
	macii(config);

	M68020HMMU(config.replace(), m_maincpu, C15M);
	m_maincpu->reset_cb().set(FUNC(macii_state::cpu_reset_w));
	m_maincpu->set_addrmap(AS_PROGRAM, &macii_state::macii_map);
	m_maincpu->set_dasm_override(std::function(&mac68k_dasm_override), "mac68k_dasm_override");

	m_via2->writepb_handler().set(FUNC(macii_state::hmmu_via2_out_b));
}

void macii_state::maciihd(machine_config &config)
{
	macii(config);

	// Mac II FDHD = Mac II with a SWIM1 instead of IWM
	SWIM1(config.replace(), m_fdc, C15M);
	m_fdc->phases_cb().set(FUNC(macii_state::phases_w));
	m_fdc->devsel_cb().set(FUNC(macii_state::devsel_w));

	applefdintf_device::add_35_hd(config, m_floppy[0]);
	applefdintf_device::add_35_hd(config, m_floppy[1]);
	SOFTWARE_LIST(config, "flop35hd_list").set_original("mac_hdflop").set_filter("MC68020");

	// The table of valid RAM sizes is at 0x4080366E in the 97221136 ROM (II FDHD, IIx, IIcx, SE/30).
	// Shift each byte left by 20 bits to get the size in bytes.  0x01 => 0x00100000 (1 MiB) and so on.
	m_ram->set_extra_options("1M,4M,5M,8M,16M,17M,20M,32M,64M,65M,68M,80M,128M");
}

void macii_state::maciix(machine_config &config)
{
	maciihd(config);

	// IIx = Mac II FDHD with a 68030 instead of the 020
	M68030(config.replace(), m_maincpu, C15M);
	m_maincpu->reset_cb().set(FUNC(macii_state::cpu_reset_w));
	m_maincpu->set_addrmap(AS_PROGRAM, &macii_state::macii_map);
	m_maincpu->set_dasm_override(std::function(&mac68k_dasm_override), "mac68k_dasm_override");

	m_via2->readpb_handler().set(FUNC(macii_state::iix_via2_in_b));

	subdevice<software_list_device>("hdd_list")->set_filter("MC68030");
	subdevice<software_list_device>("cd_list")->set_filter("MC68030");
	subdevice<software_list_device>("flop_mac35_orig")->set_filter("MC68030");
	subdevice<software_list_device>("flop_mac35_clean")->set_filter("MC68030");
	subdevice<software_list_device>("flop35_list")->set_filter("MC68030");
}

void macii_state::maciicx(machine_config &config)
{
	maciix(config);

	// IIcx = IIx with 3 fewer slots
	config.device_remove("nbc");
	config.device_remove("nbd");
	config.device_remove("nbe");

	m_via1->readpa_handler().set(FUNC(macii_state::iicx_via_in_a));
	m_via2->readpb_handler().set(FUNC(macii_state::via2_in_b));
}

void macii_state::macse30(machine_config &config)
{
	maciicx(config);

	// SE/30 = IIx with no slots and built-in video
	m_maincpu->set_addrmap(AS_PROGRAM, &macii_state::macse30_map);
	m_maincpu->set_dasm_override(std::function(&mac68k_dasm_override), "mac68k_dasm_override");

	m_via1->writepb_handler().set(FUNC(macii_state::se30_via_out_b));
	m_via1->readpa_handler().set(FUNC(macii_state::iicx_via_in_a));
	m_via2->readpb_handler().set(FUNC(macii_state::iix_via2_in_b));

	/* video hardware */
	SCREEN(config, m_screen);
	m_screen->set_video_attributes(VIDEO_UPDATE_BEFORE_VBLANK);
	m_screen->set_raw(15.6672_MHz_XTAL, MAC_H_TOTAL, 0, MAC_H_VIS, MAC_V_TOTAL, 0, MAC_V_VIS);
	m_screen->set_screen_update(FUNC(macii_state::screen_update_macse30));

	config.device_remove("nb9");
	config.device_remove("nba");
	config.device_remove("nbb");
	config.device_remove("nubus");

	se30_pds_bus_device &se30bus(MACSE30_PDS_BUS(config, "pds"));
	se30bus.set_space(m_maincpu, AS_PROGRAM);
	se30bus.set_bus_mode(nubus_device::nubus_mode_t::SE30);
	se30bus.set_screen_tag("screen");
	se30bus.out_irq9_callback().set(FUNC(macii_state::nubus_irq_w<9>));
	se30bus.out_irqa_callback().set(FUNC(macii_state::nubus_irq_w<0xa>));
	se30bus.out_irqb_callback().set(FUNC(macii_state::nubus_irq_w<0xb>));
	se30bus.out_irqc_callback().set(FUNC(macii_state::nubus_irq_w<0xc>));
	se30bus.out_irqd_callback().set(FUNC(macii_state::nubus_irq_w<0xd>));
	se30bus.out_irqe_callback().set(FUNC(macii_state::nubus_irq_w<0xe>));
	NUBUS_SLOT(config, "pds030", "pds", mac_pds030_cards, nullptr);
}

static INPUT_PORTS_START( macii )
INPUT_PORTS_END

ROM_START( macii )
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_SYSTEM_BIOS(0, "default", "rev. B")
	ROMX_LOAD( "9779d2c4.rom", 0x000000, 0x040000, CRC(4df6d054) SHA1(db6b504744281369794e26ba71a6e385cf6227fa), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS(1, "original", "rev. A")
	ROMX_LOAD( "97851db6.rom", 0x000000, 0x040000, CRC(8c8b9d03) SHA1(5c264fe976f1e8495d364947c932a5e8309b4300), ROM_BIOS(1) )
ROM_END

ROM_START( maciihmu )
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_SYSTEM_BIOS(0, "default", "rev. B")
	ROMX_LOAD( "9779d2c4.rom", 0x000000, 0x040000, CRC(4df6d054) SHA1(db6b504744281369794e26ba71a6e385cf6227fa), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS(1, "original", "rev. A")
	ROMX_LOAD( "97851db6.rom", 0x000000, 0x040000, CRC(8c8b9d03) SHA1(5c264fe976f1e8495d364947c932a5e8309b4300), ROM_BIOS(1) )
ROM_END

ROM_START( mac2fdhd )   // same ROM for II FDHD, IIx, IIcx, and SE/30
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_LOAD( "97221136.rom", 0x000000, 0x040000, CRC(ce3b966f) SHA1(753b94351d94c369616c2c87b19d568dc5e2764e) )
ROM_END

ROM_START( maciix )
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_LOAD( "97221136.rom", 0x000000, 0x040000, CRC(ce3b966f) SHA1(753b94351d94c369616c2c87b19d568dc5e2764e) )
ROM_END

ROM_START( maciicx )
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_LOAD( "97221136.rom", 0x000000, 0x040000, CRC(ce3b966f) SHA1(753b94351d94c369616c2c87b19d568dc5e2764e) )
ROM_END

ROM_START( macse30 )
	ROM_REGION32_BE(0x40000, "bootrom", 0)
	ROM_LOAD( "97221136.rom", 0x000000, 0x040000, CRC(ce3b966f) SHA1(753b94351d94c369616c2c87b19d568dc5e2764e) )

	ROM_REGION32_BE(0x2000, "se30vrom", 0)
	ROM_LOAD( "se30vrom.uk6", 0x000000, 0x002000, CRC(b74c3463) SHA1(584201cc67d9452b2488f7aaaf91619ed8ce8f03) )
ROM_END

} // anonymous namespace

//    YEAR  NAME       PARENT    COMPAT  MACHINE   INPUT    CLASS        INIT        COMPANY           FULLNAME
COMP( 1987, macii,     0,        0,      macii,    macii,   macii_state, macii_init, "Apple Computer", "Macintosh II",                 MACHINE_SUPPORTS_SAVE )
COMP( 1987, maciihmu,  macii,    0,      maciihmu, macii,   macii_state, macii_init, "Apple Computer", "Macintosh II (w/o 68851 MMU)", MACHINE_SUPPORTS_SAVE )
COMP( 1988, mac2fdhd,  0,        0,      maciihd,  macii,   macii_state, macii_init, "Apple Computer", "Macintosh II (FDHD)",          MACHINE_SUPPORTS_SAVE )
COMP( 1988, maciix,    mac2fdhd, 0,      maciix,   macii,   macii_state, macii_init, "Apple Computer", "Macintosh IIx",                MACHINE_SUPPORTS_SAVE )
COMP( 1989, macse30,   mac2fdhd, 0,      macse30,  macii,   macii_state, macii_init, "Apple Computer", "Macintosh SE/30",              MACHINE_SUPPORTS_SAVE )
COMP( 1989, maciicx,   mac2fdhd, 0,      maciicx,  macii,   macii_state, macii_init, "Apple Computer", "Macintosh IIcx",               MACHINE_SUPPORTS_SAVE )
