// license:BSD-3-Clause
// copyright-holders:Peter Odelvall | pod63
/***************************************************************************

    Monroe OC8820 (Litton Monroe "Occupational Computer")

    Designed by Dataindustrier AB (DIAB), Sweden, c. 1981.
    Also sold in Argentina as Monroe MCA-200.

    Hardware (port names from MONTYIO.LIB and CBIOS.ASM on Monroe's CP/M 2.27
    system diskette, the rest from the boot PROMs and OS8):
      Z80, 128K/256K banked DRAM, 4K video RAM at 3000h
      2K boot PROM (TMS2516) at 0000h
      Z80 DART  A0h-A3h  (A: printer, B: keyboard)
      Z80 SIO   A4h-A7h  (A: communications, B: auxiliary RS-232C)
      Z80 CTC   A8h-ABh  (0: communications, 1: auxiliary and 2: printer baud rate, 3: real-time clock)
      Z80 DMA   ACh
      FD179x    B0h-B3h  (5.25" 80 track, 16 x 256 byte sectors)
      Z80 PIO   B4h-B7h
      MC6845    B8h/B9h, BBh non-zero on the EC 8800
      C0h       floppy external control
      C4h-C7h   program/DMA map base registers
      C8h       map and system control
      D4h       character video enable (bit 7), beeper (bit 0)
      Keyboard: 8748 MCU + 8243, 17x8 matrix, serial to DART B
      4680 bus: DataBoard 4105 SASI card with Xebec S1410 (hard disk)

    The software is shared with the educational model EC 8800, which has a
    SN76489 at CCh instead of the beeper and colour graphics (D4h, D8h).

    OS8 (MS8, MS9, MS10) and CP/M 2.27 boot and run from floppy, MS8 from hard disk.

    TODO:
    - thin graphics characters
    - bus interrupt should be disabled after reset, but MS8 does not boot directly from hard disk then
    - DIP switches (E0h), ID PROM (BFh), Gorman-Xebec interface (78h-7Dh)
    - port 80h, written by the boot PROMs
    - clock source of DART channel B (keyboard), dot clock and keyboard crystal
    - write precompensation (C0h bit 6)

***************************************************************************/

#include "emu.h"

#include "bus/abcbus/abcbus.h"
#include "bus/abcbus/db4105.h"
#include "bus/rs232/rs232.h"
#include "cpu/mcs48/mcs48.h"
#include "cpu/z80/z80.h"
#include "formats/hxchfe_dsk.h"
#include "formats/wd177x_dsk.h"
#include "imagedev/floppy.h"
#include "machine/clock.h"
#include "machine/i8243.h"
#include "machine/input_merger.h"
#include "machine/nscsi_bus.h"
#include "machine/ram.h"
#include "machine/wd_fdc.h"
#include "machine/z80ctc.h"
#include "machine/z80daisy.h"
#include "machine/z80dma.h"
#include "machine/z80pio.h"
#include "machine/z80sio.h"
#include "sound/beep.h"
#include "video/mc6845.h"

#include "emupal.h"
#include "screen.h"
#include "softlist_dev.h"
#include "speaker.h"

#define LOG_MAP     (1U << 1)
#define LOG_IO      (1U << 2)

#define VERBOSE     (0)
#include "logmacro.h"


DECLARE_DEVICE_TYPE(MONROE_8748_KEYBOARD, device_rs232_port_interface)


namespace {

/***************************************************************************
    FLOPPY FORMAT

    5.25" 80 tracks, 1 side, MFM, 16 sectors of 256 bytes numbered 1-16
    (from the boot PROM: sector register = (LBA & 0Fh) + 1, track = LBA >> 4).
    Raw images (.img) are 327 680 bytes in LBA order.
***************************************************************************/

class oc8820_format : public wd177x_format
{
public:
	oc8820_format() : wd177x_format(formats) { }

	virtual const char *name() const noexcept override { return "oc8820"; }
	virtual const char *description() const noexcept override { return "Monroe OC8820 disk image"; }
	virtual const char *extensions() const noexcept override { return "img"; }

private:
	static const format formats[];
};

const oc8820_format::format oc8820_format::formats[] =
{
	{
		floppy_image::FF_525, floppy_image::SSQD, floppy_image::MFM,
		2000, 16, 80, 1, 256, {}, 1, {}, 50, 22, 54
	},
	{}
};

const oc8820_format FLOPPY_OC8820_FORMAT;


class oc8820_state : public driver_device
{
public:
	oc8820_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_ram(*this, RAM_TAG),
		m_irqs(*this, "irqs"),
		m_bus(*this, "bus"),
		m_dart(*this, "dart"),
		m_sio(*this, "sio"),
		m_ctc(*this, "ctc"),
		m_pio(*this, "pio"),
		m_dma(*this, "dma"),
		m_fdc(*this, "fdc"),
		m_floppy(*this, "fdc:%u", 0U),
		m_crtc(*this, "crtc"),
		m_palette(*this, "palette"),
		m_screen(*this, "screen"),
		m_beep(*this, "beep"),
		m_boot_view(*this, "boot_view"),
		m_vram_view(*this, "vram_view"),
		m_vram(*this, "vram"),
		m_char_rom(*this, "chargen"),
		m_video_prom(*this, "video"),
		m_config(*this, "CONFIG")
	{ }

	void oc8820(machine_config &config);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;

private:
	required_device<z80_device> m_maincpu;
	required_device<ram_device> m_ram;
	required_device<input_merger_device> m_irqs;
	required_device<abcbus_slot_device> m_bus;
	required_device<z80dart_device> m_dart;
	required_device<z80sio_device> m_sio;
	required_device<z80ctc_device> m_ctc;
	required_device<z80pio_device> m_pio;
	required_device<z80dma_device> m_dma;
	required_device<fd1793_device> m_fdc;
	required_device_array<floppy_connector, 4> m_floppy;
	required_device<mc6845_device> m_crtc;
	required_device<palette_device> m_palette;
	required_device<screen_device> m_screen;
	required_device<beep_device> m_beep;
	memory_view m_boot_view;
	memory_view m_vram_view;
	required_shared_ptr<uint8_t> m_vram;
	required_region_ptr<uint8_t> m_char_rom;
	required_region_ptr<uint8_t> m_video_prom;
	required_ioport m_config;

	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::specific m_io;

	emu_timer *m_motor_off_timer = nullptr;

	uint8_t m_map[4] = { };       // C4h-C7h
	uint8_t m_ctrl = 0;           // C8h
	uint8_t m_drive = 0;          // C0h
	uint8_t m_video_ctrl = 0;     // D4h
	uint8_t m_bus_ctrl = 0;       // 07h
	bool m_fdc_intrq = false;
	bool m_fdc_drq = false;
	bool m_bus_irq = false;
	bool m_bus_int_enable = true;
	bool m_bus_trrq = true;       // active low

	offs_t ram_offset(offs_t offset, bool dma) const;
	uint8_t ram_r(offs_t offset) { return m_ram->pointer()[ram_offset(offset + 0x4000, false)]; }
	void ram_w(offs_t offset, uint8_t data) { m_ram->pointer()[ram_offset(offset + 0x4000, false)] = data; }
	uint8_t dma_mem_r(offs_t offset) { return m_ram->pointer()[ram_offset(offset, true)]; }
	void dma_mem_w(offs_t offset, uint8_t data) { m_ram->pointer()[ram_offset(offset, true)] = data; }
	uint8_t dma_io_r(offs_t offset) { return m_io.read_byte(offset); }
	void dma_io_w(offs_t offset, uint8_t data) { m_io.write_byte(offset, data); }
	void update_dma_rdy();

	void map_w(offs_t offset, uint8_t data);
	void ctrl_w(uint8_t data);
	void drive_w(uint8_t data);
	void video_ctrl_w(uint8_t data);
	void bus_ctrl_w(uint8_t data);
	uint8_t bus_vector_r();
	uint8_t bus_int_enable_r();
	uint8_t bus_int_disable_r();
	void update_bus_irq();
	void fdc_intrq_w(int state);
	void fdc_drq_w(int state);
	void bus_irq_w(int state);
	void bus_trrq_w(int state);
	floppy_image_device *selected_floppy();
	TIMER_CALLBACK_MEMBER(motor_off);

	MC6845_UPDATE_ROW(crtc_update_row);
	void palette_init(palette_device &palette) const;

	void mem_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;

	static void floppy_formats(format_registration &fr);
};


/***************************************************************************
    MEMORY
***************************************************************************/

offs_t oc8820_state::ram_offset(offs_t offset, bool dma) const
{
	// 0000h-3FFFh is not mapped
	if (offset < 0x4000)
		return offset;

	// The upper 48K are split in two windows. C8h bits 7-4 give the size of window B (C5h, DMA C7h)
	// in 4K units, counted down from FFFFh; the rest is window A (C4h, DMA C6h).
	bool const window_b = (offset >> 12) >= (16U - (m_ctrl >> 4));
	uint8_t const map = m_map[(dma ? 2 : 0) + (window_b ? 1 : 0)];

	// The map register is added to the logical address: bits 7-1 are A16-A10, bit 0 is A17.
	// The carry goes into A17: the CP/M memory disk uses base E0h at 4000h to reach 20000h.
	return (offset + (offs_t(map & 0xfe) << 9) + (offs_t(map & 0x01) << 17)) & m_ram->mask();
}

void oc8820_state::mem_map(address_map &map)
{
	map(0x0000, 0x3fff).lrw8(
			NAME([this] (offs_t offset) { return m_ram->pointer()[offset]; }),
			NAME([this] (offs_t offset, uint8_t data) { m_ram->pointer()[offset] = data; }));
	map(0x0000, 0x07ff).view(m_boot_view);
	m_boot_view[0](0x0000, 0x07ff).rom().region("boot", 0);
	map(0x3000, 0x3fff).view(m_vram_view);
	m_vram_view[0](0x3000, 0x3fff).ram().share(m_vram);
	map(0x4000, 0xffff).rw(FUNC(oc8820_state::ram_r), FUNC(oc8820_state::ram_w));
}


/***************************************************************************
    I/O
***************************************************************************/

void oc8820_state::map_w(offs_t offset, uint8_t data)
{
	LOGMASKED(LOG_MAP, "%s: map C%Xh = %02x\n", machine().describe_context(), 4 + offset, data);
	m_map[offset] = data;
}

void oc8820_state::ctrl_w(uint8_t data)
{
	/*

	    bit     description

	    0       boot PROM disable
	    1
	    2       video RAM enable
	    3
	    4-7     size of map window B in 4K units

	*/

	LOGMASKED(LOG_MAP, "%s: control C8h = %02x\n", machine().describe_context(), data);
	m_ctrl = data;

	if (BIT(data, 0))
		m_boot_view.disable();
	else
		m_boot_view.select(0);

	if (BIT(data, 2))
		m_vram_view.select(0);
	else
		m_vram_view.disable();
}

floppy_image_device *oc8820_state::selected_floppy()
{
	for (int i = 3; i >= 0; i--)
	{
		if (BIT(m_drive, i))
			return m_floppy[i]->get_device();
	}

	return nullptr;
}

void oc8820_state::drive_w(uint8_t data)
{
	/*

	    bit     description

	    0-3     drive select
	    4       side select
	    5       motor on
	    6       precompensation on
	    7       FD179x enable (master reset when 0)

	*/

	LOGMASKED(LOG_IO, "%s: floppy control C0h = %02x\n", machine().describe_context(), data);
	m_drive = data;

	for (auto &connector : m_floppy)
	{
		if (floppy_image_device *const floppy = connector->get_device())
		{
			if (BIT(data, 5))
				floppy->mon_w(0);
			floppy->ss_w(BIT(data, 4));
		}
	}

	// OS8 drops the motor bit for a few microseconds twice a second, while it reads the write protect
	// status of each drive to detect diskette changes, and expects the drives to stay ready
	if (BIT(data, 5))
		m_motor_off_timer->adjust(attotime::never);
	else if (!m_motor_off_timer->enabled())
		m_motor_off_timer->adjust(attotime::from_msec(10));

	m_fdc->set_floppy(selected_floppy());
	m_fdc->mr_w(BIT(data, 7));
}

TIMER_CALLBACK_MEMBER(oc8820_state::motor_off)
{
	for (auto &connector : m_floppy)
	{
		if (floppy_image_device *const floppy = connector->get_device())
			floppy->mon_w(1);
	}
}

void oc8820_state::video_ctrl_w(uint8_t data)
{
	LOGMASKED(LOG_IO, "%s: video control D4h = %02x\n", machine().describe_context(), data);
	m_video_ctrl = data;
	m_beep->set_state(BIT(data, 0));
}

void oc8820_state::update_dma_rdy()
{
	// READY comes from the FDC, or from the 4680 bus while OUT 7 bit 0 is set
	m_dma->rdy_w(BIT(m_bus_ctrl, 0) ? m_bus_trrq : m_fdc_drq);
}

void oc8820_state::bus_ctrl_w(uint8_t data)
{
	m_bus_ctrl = data;
	update_dma_rdy();
}

uint8_t oc8820_state::bus_vector_r()
{
	// 74LS148 on the DataBoard 5076 bus adapter: D3-D1 = interrupt level, D0 = 0 when active
	// the 4105 is fitted in a slot wired to level 6, OS8 masks the value with CEh
	return (m_bus_int_enable && m_bus_irq) ? (0xf0 | (6 << 1)) : 0xff;
}

uint8_t oc8820_state::bus_int_enable_r()
{
	if (!machine().side_effects_disabled())
	{
		m_bus_int_enable = true;
		update_bus_irq();
	}
	return 0xff;
}

uint8_t oc8820_state::bus_int_disable_r()
{
	if (!machine().side_effects_disabled())
	{
		m_bus_int_enable = false;
		update_bus_irq();
	}
	return 0xff;
}

void oc8820_state::update_bus_irq()
{
	// not in the daisy chain: the CPU reads vector FFh, and OS8 gets the interrupt level from IN 7
	m_irqs->in_w<5>(m_bus_int_enable && m_bus_irq);
}

void oc8820_state::fdc_intrq_w(int state)
{
	m_fdc_intrq = state;
	m_pio->port_a_write(m_fdc_intrq << 4);
}

void oc8820_state::fdc_drq_w(int state)
{
	m_fdc_drq = state;
	update_dma_rdy();
}

void oc8820_state::bus_irq_w(int state)
{
	m_bus_irq = !state;
	update_bus_irq();
}

void oc8820_state::bus_trrq_w(int state)
{
	m_bus_trrq = state;
	update_dma_rdy();
}

void oc8820_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map.unmap_value_high();

	// DataBoard 4680 bus
	map(0x00, 0x00).rw(m_bus, FUNC(abcbus_slot_device::inp_r), FUNC(abcbus_slot_device::out_w));
	map(0x01, 0x01).rw(m_bus, FUNC(abcbus_slot_device::stat_r), FUNC(abcbus_slot_device::cs_w));
	map(0x02, 0x02).w(m_bus, FUNC(abcbus_slot_device::c1_w));
	map(0x03, 0x03).r(FUNC(oc8820_state::bus_int_enable_r)).w(m_bus, FUNC(abcbus_slot_device::c2_w));
	map(0x04, 0x04).r(FUNC(oc8820_state::bus_int_disable_r)).w(m_bus, FUNC(abcbus_slot_device::c3_w));
	map(0x05, 0x05).w(m_bus, FUNC(abcbus_slot_device::c4_w));
	map(0x06, 0x06).rw(m_bus, FUNC(abcbus_slot_device::inp_r), FUNC(abcbus_slot_device::out_w)); // DMA data
	map(0x07, 0x07).rw(FUNC(oc8820_state::bus_vector_r), FUNC(oc8820_state::bus_ctrl_w));

	map(0x80, 0x80).nopw(); // TODO: unknown
	map(0xa0, 0xa3).rw(m_dart, FUNC(z80dart_device::ba_cd_r), FUNC(z80dart_device::ba_cd_w));
	map(0xa4, 0xa7).rw(m_sio, FUNC(z80sio_device::ba_cd_r), FUNC(z80sio_device::ba_cd_w));
	map(0xa8, 0xab).rw(m_ctc, FUNC(z80ctc_device::read), FUNC(z80ctc_device::write));
	map(0xac, 0xac).rw(m_dma, FUNC(z80dma_device::read), FUNC(z80dma_device::write));
	map(0xb0, 0xb3).rw(m_fdc, FUNC(fd1793_device::read), FUNC(fd1793_device::write));
	map(0xb4, 0xb7).rw(m_pio, FUNC(z80pio_device::read_alt), FUNC(z80pio_device::write_alt));
	map(0xb8, 0xb8).w(m_crtc, FUNC(mc6845_device::address_w));
	map(0xb9, 0xb9).rw(m_crtc, FUNC(mc6845_device::register_r), FUNC(mc6845_device::register_w));
	map(0xbb, 0xbb).lr8(NAME([] () { return uint8_t(0x00); })); // non-zero on the EC 8800
	map(0xc0, 0xc0).w(FUNC(oc8820_state::drive_w));
	map(0xc4, 0xc7).w(FUNC(oc8820_state::map_w));
	map(0xc8, 0xc8).w(FUNC(oc8820_state::ctrl_w));
	map(0xcc, 0xcc).nopw(); // SN76489 on the EC 8800
	map(0xd4, 0xd4).w(FUNC(oc8820_state::video_ctrl_w));
	map(0xd8, 0xd8).nopw(); // hi-res start on the EC 8800
}


/***************************************************************************
    VIDEO
***************************************************************************/

void oc8820_state::palette_init(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t::black());
	palette.set_pen_color(1, rgb_t(0x00, 0x80, 0x00)); // dim
	palette.set_pen_color(2, rgb_t(0x00, 0xff, 0x00)); // normal
}

MC6845_UPDATE_ROW(oc8820_state::crtc_update_row)
{
	/*

	    attribute byte (even address)

	    bit     description

	    0-1     0 = normal, 1 = double height bottom, 2 = double height top, 3 = graphics
	    2       blink (graphics: blank if bit 3 is clear)
	    3       underline (graphics: 0 = thin, 1 = wide)
	    4       reverse video
	    5       double width
	    6       dim
	    7

	    video PROM (A0-A3 = raster line, A4-A7 = attribute bits 0-3)

	    bit     description

	    0-3     character line
	    4-5     0 = wide graphics, 2 = thin graphics, 3 = alphanumeric
	    6       underline
	    7       blank

	*/

	rgb_t const *const pen = m_palette->palette()->entry_list_raw();
	uint32_t *pix = &bitmap.pix(y);
	bool const video_on = BIT(m_video_ctrl, 7);
	bool const blink_phase = (m_screen->frame_number() & 0x18) == 0x18; // 1.875 Hz, 75% on
	uint8_t const charset = BIT(m_config->read(), 0) ? 0x80 : 0x00;
	bool right_half = false;
	uint8_t attr = 0;
	uint8_t cell = 0;

	for (int column = 0; column < x_count; column++)
	{
		uint8_t data;

		if (right_half)
		{
			data = bitswap<8>(cell, 3, 3, 2, 2, 1, 1, 0, 0);
			right_half = false;
		}
		else
		{
			offs_t const addr = ((ma + column) << 1) & 0x0fff;
			attr = m_vram[addr];

			uint8_t const chr = m_vram[addr | 1];
			uint8_t const ctrl = m_video_prom[((attr & 0x0f) << 4) | (ra & 0x0f)];
			uint8_t const line = ctrl & 0x0f;
			switch (BIT(ctrl, 4, 2))
			{
			case 0: // wide graphics, 2 x 4 blocks (bits 0-3 = left, 4-7 = right, from the customer confidence test)
				{
					int const block = 3 - std::min(line / 3, 3);
					cell = (BIT(chr, block) ? 0xf8 : 0x00) | (BIT(chr, 4 + block) ? 0x07 : 0x00);
				}
				break;
			case 2: // thin graphics (TODO)
				cell = 0x00;
				break;
			default: // 00h-7Fh US ASCII, 80h-FFh national character set
				cell = m_char_rom[((chr | charset) << 4) | line];
				break;
			}

			if (BIT(ctrl, 6) && line == 11)
				cell = 0xff;
			if (BIT(ctrl, 7))
				cell = 0x00;
			if (BIT(attr, 2) && blink_phase)
				cell = 0x00;

			right_half = BIT(attr, 5);
			data = right_half ? bitswap<8>(cell, 7, 7, 6, 6, 5, 5, 4, 4) : cell;
		}

		if (BIT(attr, 4))
			data ^= 0xff;
		if (column == cursor_x)
			data ^= 0xff;
		if (!video_on)
			data = 0;

		rgb_t const fg = pen[BIT(attr, 6) ? 1 : 2];
		for (int bit = 7; bit >= 0; bit--)
			*pix++ = BIT(data, bit) ? fg : pen[0];
	}
}


/***************************************************************************
    MACHINE
***************************************************************************/

const z80_daisy_config daisy_chain[] =
{
	{ "ctc" },
	{ "dart" },
	{ "sio" },
	{ "pio" },
	{ nullptr }
};

void oc8820_state::floppy_formats(format_registration &fr)
{
	fr.add_mfm_containers();
	fr.add(FLOPPY_HFE_FORMAT);
	fr.add(FLOPPY_OC8820_FORMAT);
}

void oc8820_floppies(device_slot_interface &device)
{
	device.option_add("525qd", FLOPPY_525_QD);
}

void oc8820_state::machine_start()
{
	m_maincpu->space(AS_IO).specific(m_io);
	m_motor_off_timer = timer_alloc(FUNC(oc8820_state::motor_off), this);

	save_item(NAME(m_map));
	save_item(NAME(m_ctrl));
	save_item(NAME(m_drive));
	save_item(NAME(m_video_ctrl));
	save_item(NAME(m_bus_ctrl));
	save_item(NAME(m_fdc_intrq));
	save_item(NAME(m_fdc_drq));
	save_item(NAME(m_bus_irq));
	save_item(NAME(m_bus_int_enable));
	save_item(NAME(m_bus_trrq));
}

void oc8820_state::machine_reset()
{
	std::fill(std::begin(m_map), std::end(m_map), 0);
	ctrl_w(0);
	drive_w(0);
	video_ctrl_w(0);
	bus_ctrl_w(0);
	// TODO: according to the 5076 schematic, BUSRST disables the bus interrupt until IN 3. MS8 only reads IN 3
	// on return from another interrupt, so with the Monty XBC boot PROM the first hard disk access would time out
	m_bus_int_enable = true;
	update_bus_irq();

	// the DMA is not in the interrupt daisy chain
	m_dma->iei_w(1);
}

void oc8820_state::device_post_load()
{
	driver_device::device_post_load();

	// the FDC does not save its selected drive
	m_fdc->set_floppy(selected_floppy());
}


// Monroe OC 8820 keyboard with its own 8748 (Swedish, English and German ROM versions).
// Read out of the 8748 program (Swedish ROM):
//  - matrix of 17 columns x 8 rows. Columns 0-15 via an 8243 (MOVD P4,A = column number) while P2.6 is low,
//    column 16 with P2.4 low. Rows on P1, a pressed key reads as 1 (the rows are inverted on the board).
//  - a row of single keys with P2.5 low: bit 0 SHIFT, 1 SHIFT LOCK, 2 ALPHA LOCK (toggle), 3 CTRL,
//    4 INSRT LOCK (sends CAh), 5 RUN (D0h, with shift D1h), 6 CONT (C0h, with shift D2h).
//  - key index = (16 - column) * 8 + row. Page 2 holds a type byte per key (bit 7 = repeat, bits 6-4 = how
//    shift and ctrl change the code), page 3 the codes (300h-387h) and the shifted/ctrl variants (388h-).
//  - serial output on BUS bit 0, 8N1, one bit per timer interrupt: timer reload F6h = 10 ticks of 32 machine
//    cycles, i.e. a bit every 4800 clocks. The crystal is not known; 6 MHz gives 1250 baud, and the DART
//    channel B clock below is set to match.
//  - LEDs: BUS bit 5 SHIFT LOCK, bit 6 ALPHA LOCK (low = lit).
class monroe_8748_keyboard_device : public device_t, public device_rs232_port_interface
{
public:
	monroe_8748_keyboard_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	static constexpr feature_type imperfect_features() { return feature::KEYBOARD; }

protected:
	virtual void device_start() override ATTR_COLD
	{
		save_item(NAME(m_p2));
		save_item(NAME(m_sel));
	}
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD
	{
		I8748(config, m_mcu, 6'000'000); // crystal value not known
		m_mcu->p1_in_cb().set(FUNC(monroe_8748_keyboard_device::p1_r));
		m_mcu->p2_out_cb().set(FUNC(monroe_8748_keyboard_device::p2_w));
		m_mcu->bus_out_cb().set(FUNC(monroe_8748_keyboard_device::bus_w));
		m_mcu->prog_out_cb().set(m_i8243, FUNC(i8243_device::prog_w));
		I8243(config, m_i8243);
		m_i8243->p4_out_cb().set([this] (uint8_t data) { m_sel = data & 0x0f; });
	}
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;

private:
	uint8_t p1_r()
	{
		uint8_t data = 0;
		if (!BIT(m_p2, 5))
			data |= m_mod->read();
		if (!BIT(m_p2, 4))
			data |= m_col[16]->read();
		if (!BIT(m_p2, 6))
			data |= m_col[m_sel]->read();
		return data;
	}
	void p2_w(uint8_t data) { m_p2 = data; m_i8243->p2_w(data & 0x0f); }
	void bus_w(uint8_t data)
	{
		output_rxd(BIT(data, 0));
		m_leds[0] = !BIT(data, 5);
		m_leds[1] = !BIT(data, 6);
	}

	required_device<i8748_device> m_mcu;
	required_device<i8243_device> m_i8243;
	required_ioport_array<17> m_col;
	required_ioport m_mod;
	output_finder<2> m_leds;
	uint8_t m_p2 = 0xff;
	uint8_t m_sel = 0;
};

ROM_START( monroe_8748_kbd )
	ROM_REGION( 0x400, "mcu", 0 )
	ROM_DEFAULT_BIOS("swedish")
	ROM_SYSTEM_BIOS( 0, "swedish", "Swedish" )
	ROMX_LOAD( "monroe_oc8820_keyboard_d8748_swedish_caae49e8.bin", 0x000, 0x400, CRC(caae49e8) SHA1(a100587d1cc72bca56f82c1c29e50a462745f7fb), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "english", "English" )
	ROMX_LOAD( "monroe_oc8820_keyboard_d8748_english_bebd3805.bin", 0x000, 0x400, CRC(bebd3805) SHA1(33a2ca8597f40796d4536d616da8e4c0976782c1), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "german", "German" )
	ROMX_LOAD( "monroe_oc8820_keyboard_d8748_german_11fdb2d7.bin", 0x000, 0x400, CRC(11fdb2d7) SHA1(2f0d95efd1c76d8c32b24ccc4e10f1e88062e6f8), ROM_BIOS(2) )
ROM_END

const tiny_rom_entry *monroe_8748_keyboard_device::device_rom_region() const { return ROM_NAME( monroe_8748_kbd ); }

// key names and PC keys follow the Swedish ROM (codes in the comments); { | } ` ~ are a-umlaut, o-umlaut,
// a-ring, e-acute and u-umlaut in the national character set. Keys without a known label are named by their code.
INPUT_PORTS_START( monroe_8748_kbd )
	PORT_START("COL0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Down") PORT_CODE(KEYCODE_DOWN) PORT_CHAR(UCHAR_MAMEKEY(DOWN))  // 129: C6h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D4h D3h") PORT_CODE(KEYCODE_END) PORT_CHAR(UCHAR_MAMEKEY(END))  // 130: D4h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Clear Home") PORT_CODE(KEYCODE_HOME) PORT_CHAR(UCHAR_MAMEKEY(HOME))  // 131: C7h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Up") PORT_CODE(KEYCODE_UP) PORT_CHAR(UCHAR_MAMEKEY(UP))  // 132: C5h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Right") PORT_CODE(KEYCODE_RIGHT) PORT_CHAR(UCHAR_MAMEKEY(RIGHT))  // 133: C4h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Left") PORT_CODE(KEYCODE_LEFT) PORT_CHAR(UCHAR_MAMEKEY(LEFT))  // 134: C3h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("CDh")  // 135: CDh
	PORT_START("COL1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DEh")  // 120: DEh
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DFh")  // 121: DFh
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Delete (FFh)") PORT_CODE(KEYCODE_DEL) PORT_CHAR(UCHAR_MAMEKEY(DEL))  // 122: FFh
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Esc") PORT_CODE(KEYCODE_ESC) PORT_CHAR(27)  // 123: 1Bh
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DCh")  // 124: DCh
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DDh")  // 125: DDh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E6h")  // 126: E6h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A7h")  // 127: A7h
	PORT_START("COL2")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Space") PORT_CODE(KEYCODE_SPACE) PORT_CHAR(32)  // 112: 20h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DFh")  // 113: DFh
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A0h")  // 114: A0h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_1) PORT_CHAR('1') PORT_CHAR('!')  // 115: 31h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Tab") PORT_CODE(KEYCODE_TAB) PORT_CHAR(9)  // 116: 09h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad +") PORT_CODE(KEYCODE_PLUS_PAD) PORT_CHAR(UCHAR_MAMEKEY(PLUS_PAD))  // 117: 2Bh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E5h")  // 118: E5h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("AAh")  // 119: AAh
	PORT_START("COL3")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Z) PORT_CHAR('z') PORT_CHAR('Z')  // 104: 7Ah
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_A) PORT_CHAR('a') PORT_CHAR('A')  // 105: 61h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F1 F9") PORT_CODE(KEYCODE_F1) PORT_CHAR(UCHAR_MAMEKEY(F1))  // 106: 80h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_2) PORT_CHAR('2') PORT_CHAR('"')  // 107: 32h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Q) PORT_CHAR('q') PORT_CHAR('Q')  // 108: 71h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad .") PORT_CODE(KEYCODE_DEL_PAD) PORT_CHAR(UCHAR_MAMEKEY(DEL_PAD))  // 109: 2Eh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E4h")  // 110: E4h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("ABh")  // 111: ABh
	PORT_START("COL4")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_X) PORT_CHAR('x') PORT_CHAR('X')  //  96: 78h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_S) PORT_CHAR('s') PORT_CHAR('S')  //  97: 73h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A1h")  //  98: A1h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_3) PORT_CHAR('3') PORT_CHAR('#')  //  99: 33h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_W) PORT_CHAR('w') PORT_CHAR('W')  // 100: 77h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("DAh")  // 101: DAh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E3h")  // 102: E3h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("ACh")  // 103: ACh
	PORT_START("COL5")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Return") PORT_CODE(KEYCODE_ENTER) PORT_CHAR(13)  //  89: 0Dh
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F8 F16") PORT_CODE(KEYCODE_F8) PORT_CHAR(UCHAR_MAMEKEY(F8))  //  90: 87h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Backspace") PORT_CODE(KEYCODE_BACKSPACE) PORT_CHAR(8)  //  91: 08h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Line Feed") PORT_CODE(KEYCODE_PGDN) PORT_CHAR(10)  //  92: 0Ah
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BEh")  //  93: BEh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 7") PORT_CODE(KEYCODE_7_PAD) PORT_CHAR(UCHAR_MAMEKEY(7_PAD))  //  94: 37h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BCh")  //  95: BCh
	PORT_START("COL6")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("C1h C2h") PORT_CODE(KEYCODE_PGUP) PORT_CHAR(UCHAR_MAMEKEY(PGUP))  //  80: C1h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_BACKSLASH) PORT_CHAR('\'') PORT_CHAR('*')  //  81: 27h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A5h")  //  82: A5h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_BACKSLASH2) PORT_CHAR('<') PORT_CHAR('>')  //  83: 3Ch
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_CLOSEBRACE) PORT_CHAR(U'ü') PORT_CHAR(U'Ü')  //  84: 7Eh
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BFh")  //  85: BFh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 8") PORT_CODE(KEYCODE_8_PAD) PORT_CHAR(UCHAR_MAMEKEY(8_PAD))  //  86: 38h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BBh")  //  87: BBh
	PORT_START("COL7")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_QUOTE) PORT_CHAR(U'ä') PORT_CHAR(U'Ä')  //  73: 7Bh
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F7 F15") PORT_CODE(KEYCODE_F7) PORT_CHAR(UCHAR_MAMEKEY(F7))  //  74: 86h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_EQUALS) PORT_CHAR(U'é') PORT_CHAR(U'É')  //  75: 60h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_OPENBRACE) PORT_CHAR(U'å') PORT_CHAR(U'Å')  //  76: 7Dh
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("C9h")  //  77: C9h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 9") PORT_CODE(KEYCODE_9_PAD) PORT_CHAR(UCHAR_MAMEKEY(9_PAD))  //  78: 39h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BAh")  //  79: BAh
	PORT_START("COL8")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_C) PORT_CHAR('c') PORT_CHAR('C')  //  64: 63h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_D) PORT_CHAR('d') PORT_CHAR('D')  //  65: 64h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F2 F10") PORT_CODE(KEYCODE_F2) PORT_CHAR(UCHAR_MAMEKEY(F2))  //  66: 81h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_4) PORT_CHAR('4') PORT_CHAR('$')  //  67: 34h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_E) PORT_CHAR('e') PORT_CHAR('E')  //  68: 65h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 0") PORT_CODE(KEYCODE_0_PAD) PORT_CHAR(UCHAR_MAMEKEY(0_PAD))  //  69: 30h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E2h")  //  70: E2h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("AEh")  //  71: AEh
	PORT_START("COL9")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_V) PORT_CHAR('v') PORT_CHAR('V')  //  56: 76h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_F) PORT_CHAR('f') PORT_CHAR('F')  //  57: 66h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F3 F11") PORT_CODE(KEYCODE_F3) PORT_CHAR(UCHAR_MAMEKEY(F3))  //  58: 82h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_5) PORT_CHAR('5') PORT_CHAR('%')  //  59: 35h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_R) PORT_CHAR('r') PORT_CHAR('R')  //  60: 72h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D6h")  //  61: D6h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D8h")  //  62: D8h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("AFh")  //  63: AFh
	PORT_START("COL10")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_B) PORT_CHAR('b') PORT_CHAR('B')  //  48: 62h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_G) PORT_CHAR('g') PORT_CHAR('G')  //  49: 67h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A2h")  //  50: A2h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_6) PORT_CHAR('6') PORT_CHAR('&')  //  51: 36h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_T) PORT_CHAR('t') PORT_CHAR('T')  //  52: 74h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad *") PORT_CODE(KEYCODE_ASTERISK) PORT_CHAR(UCHAR_MAMEKEY(ASTERISK))  //  53: 2Ah
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad -") PORT_CODE(KEYCODE_MINUS_PAD) PORT_CHAR(UCHAR_MAMEKEY(MINUS_PAD))  //  54: 2Dh
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B0h")  //  55: B0h
	PORT_START("COL11")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_SLASH) PORT_CHAR('-') PORT_CHAR('_')  //  40: 2Dh
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COLON) PORT_CHAR(U'ö') PORT_CHAR(U'Ö')  //  41: 7Ch
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F6 F14") PORT_CODE(KEYCODE_F6) PORT_CHAR(UCHAR_MAMEKEY(F6))  //  42: 85h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_MINUS) PORT_CHAR('+') PORT_CHAR('?')  //  43: 2Bh
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_P) PORT_CHAR('p') PORT_CHAR('P')  //  44: 70h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("CBh")  //  45: CBh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad /") PORT_CODE(KEYCODE_SLASH_PAD) PORT_CHAR(UCHAR_MAMEKEY(SLASH_PAD))  //  46: 2Fh
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B9h")  //  47: B9h
	PORT_START("COL12")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_STOP) PORT_CHAR('.') PORT_CHAR(':')  //  32: 2Eh
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_L) PORT_CHAR('l') PORT_CHAR('L')  //  33: 6Ch
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A4h")  //  34: A4h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_0) PORT_CHAR('0') PORT_CHAR('=')  //  35: 30h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_O) PORT_CHAR('o') PORT_CHAR('O')  //  36: 6Fh
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("CCh")  //  37: CCh
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("CFh")  //  38: CFh
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B8h")  //  39: B8h
	PORT_START("COL13")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_COMMA) PORT_CHAR(',') PORT_CHAR(';')  //  24: 2Ch
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_K) PORT_CHAR('k') PORT_CHAR('K')  //  25: 6Bh
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F5 F13") PORT_CODE(KEYCODE_F5) PORT_CHAR(UCHAR_MAMEKEY(F5))  //  26: 84h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_9) PORT_CHAR('9') PORT_CHAR(')')  //  27: 39h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_I) PORT_CHAR('i') PORT_CHAR('I')  //  28: 69h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 4") PORT_CODE(KEYCODE_4_PAD) PORT_CHAR(UCHAR_MAMEKEY(4_PAD))  //  29: 34h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 1") PORT_CODE(KEYCODE_1_PAD) PORT_CHAR(UCHAR_MAMEKEY(1_PAD))  //  30: 31h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B7h")  //  31: B7h
	PORT_START("COL14")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_M) PORT_CHAR('m') PORT_CHAR('M')  //  16: 6Dh
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_J) PORT_CHAR('j') PORT_CHAR('J')  //  17: 6Ah
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A3h")  //  18: A3h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_8) PORT_CHAR('8') PORT_CHAR('(')  //  19: 38h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_U) PORT_CHAR('u') PORT_CHAR('U')  //  20: 75h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 5") PORT_CODE(KEYCODE_5_PAD) PORT_CHAR(UCHAR_MAMEKEY(5_PAD))  //  21: 35h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 2") PORT_CODE(KEYCODE_2_PAD) PORT_CHAR(UCHAR_MAMEKEY(2_PAD))  //  22: 32h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B2h")  //  23: B2h
	PORT_START("COL15")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_N) PORT_CHAR('n') PORT_CHAR('N')  //   8: 6Eh
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_H) PORT_CHAR('h') PORT_CHAR('H')  //   9: 68h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("F4 F12") PORT_CODE(KEYCODE_F4) PORT_CHAR(UCHAR_MAMEKEY(F4))  //  10: 83h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_7) PORT_CHAR('7') PORT_CHAR('/')  //  11: 37h
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_CODE(KEYCODE_Y) PORT_CHAR('y') PORT_CHAR('Y')  //  12: 79h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 6") PORT_CODE(KEYCODE_6_PAD) PORT_CHAR(UCHAR_MAMEKEY(6_PAD))  //  13: 36h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Keypad 3") PORT_CODE(KEYCODE_3_PAD) PORT_CHAR(UCHAR_MAMEKEY(3_PAD))  //  14: 33h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("B1h")  //  15: B1h
	PORT_START("COL16")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D9h")  //   0: D9h
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D7h")  //   1: D7h
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("A6h")  //   2: A6h
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("CEh")  //   3: CEh
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("D5h")  //   4: D5h
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E0h")  //   5: E0h
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("E1h")  //   6: E1h
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("BDh")  //   7: BDh

	PORT_START("MOD")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Shift") PORT_CODE(KEYCODE_LSHIFT) PORT_CODE(KEYCODE_RSHIFT) PORT_CHAR(UCHAR_SHIFT_1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Shift Lock") PORT_CODE(KEYCODE_CAPSLOCK)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Alpha Lock") PORT_CODE(KEYCODE_SCRLOCK)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Ctrl") PORT_CODE(KEYCODE_LCONTROL) PORT_CODE(KEYCODE_RCONTROL) PORT_CHAR(UCHAR_SHIFT_2)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Insrt Lock (CAh)") PORT_CODE(KEYCODE_INSERT) PORT_CHAR(UCHAR_MAMEKEY(INSERT))
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Run / Load (D0h D1h)") PORT_CODE(KEYCODE_F11) PORT_CHAR(UCHAR_MAMEKEY(F11))
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD ) PORT_NAME("Cont / Print (C0h D2h)") PORT_CODE(KEYCODE_F12) PORT_CHAR(UCHAR_MAMEKEY(F12))
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

ioport_constructor monroe_8748_keyboard_device::device_input_ports() const { return INPUT_PORTS_NAME( monroe_8748_kbd ); }

monroe_8748_keyboard_device::monroe_8748_keyboard_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, MONROE_8748_KEYBOARD, tag, owner, clock),
	device_rs232_port_interface(mconfig, *this),
	m_mcu(*this, "mcu"),
	m_i8243(*this, "i8243"),
	m_col(*this, "COL%u", 0U),
	m_mod(*this, "MOD"),
	m_leds(*this, "kbd_led%u", 0U)
{
}


void oc8820_keyboards(device_slot_interface &device)
{
	device.option_add("monroe8748", MONROE_8748_KEYBOARD);
	default_rs232_devices(device);
}

INPUT_PORTS_START( oc8820 )
	PORT_START("CONFIG")
	PORT_CONFNAME( 0x01, 0x01, "Character set" )
	PORT_CONFSETTING(    0x00, "US" )
	PORT_CONFSETTING(    0x01, "National (Swedish)" )
INPUT_PORTS_END

DEVICE_INPUT_DEFAULTS_START( oc8820_keyboard )
	DEVICE_INPUT_DEFAULTS( "RS232_TXBAUD", 0xff, RS232_BAUD_1200 )
	DEVICE_INPUT_DEFAULTS( "RS232_DATABITS", 0xff, RS232_DATABITS_8 )
	DEVICE_INPUT_DEFAULTS( "RS232_PARITY", 0xff, RS232_PARITY_NONE )
	DEVICE_INPUT_DEFAULTS( "RS232_STOPBITS", 0xff, RS232_STOPBITS_1 )
DEVICE_INPUT_DEFAULTS_END

void oc8820_bus_cards(device_slot_interface &device)
{
	device.option_add("4105", DATABOARD_4105_00); // SASI hard disk interface (Xebec S1410)
}

void oc8820_state::oc8820(machine_config &config)
{
	// 3 MHz according to the PCW Benchtest (April 1982). It also fits the CP/M BIOS: the CTC gives
	// 20 ms from 60000 clocks, and 1200 baud from its trigger inputs / 16 / 78 (half the CPU clock).
	constexpr uint32_t CPU_CLOCK = 3'000'000;

	Z80(config, m_maincpu, CPU_CLOCK);
	m_maincpu->set_addrmap(AS_PROGRAM, &oc8820_state::mem_map);
	m_maincpu->set_addrmap(AS_IO, &oc8820_state::io_map);
	m_maincpu->set_daisy_config(daisy_chain);
	m_maincpu->busack_cb().set(m_dma, FUNC(z80dma_device::bai_w));

	RAM(config, m_ram).set_default_size("128K").set_extra_options("256K"); // MS8 R3-15 only starts with 128K

	INPUT_MERGER_ANY_HIGH(config, m_irqs).output_handler().set_inputline(m_maincpu, INPUT_LINE_IRQ0);

	Z80CTC(config, m_ctc, CPU_CLOCK);
	m_ctc->intr_callback().set("irqs", FUNC(input_merger_device::in_w<0>));
	m_ctc->set_clk<0>(CPU_CLOCK / 2);
	m_ctc->set_clk<1>(CPU_CLOCK / 2);
	m_ctc->set_clk<2>(CPU_CLOCK / 2);
	m_ctc->zc_callback<0>().set(m_sio, FUNC(z80sio_device::rxca_w));
	m_ctc->zc_callback<0>().append(m_sio, FUNC(z80sio_device::txca_w));
	m_ctc->zc_callback<1>().set(m_sio, FUNC(z80sio_device::rxtxcb_w));
	m_ctc->zc_callback<2>().set(m_dart, FUNC(z80dart_device::rxca_w));
	m_ctc->zc_callback<2>().append(m_dart, FUNC(z80dart_device::txca_w));

	Z80DART(config, m_dart, CPU_CLOCK);
	m_dart->out_int_callback().set("irqs", FUNC(input_merger_device::in_w<1>));
	m_dart->out_txda_callback().set("printer", FUNC(rs232_port_device::write_txd));
	m_dart->out_dtra_callback().set("printer", FUNC(rs232_port_device::write_dtr));
	m_dart->out_rtsa_callback().set("printer", FUNC(rs232_port_device::write_rts));

	rs232_port_device &printer(RS232_PORT(config, "printer", default_rs232_devices, nullptr));
	printer.rxd_handler().set(m_dart, FUNC(z80dart_device::rxa_w));
	printer.dcd_handler().set(m_dart, FUNC(z80dart_device::dcda_w));
	printer.cts_handler().set(m_dart, FUNC(z80dart_device::ctsa_w));

	// the clock source of channel B is not known: 16 times the bit rate of the 8748 keyboard
	clock_device &kbclk(CLOCK(config, "kbclk", 1250 * 16));
	kbclk.signal_handler().set(m_dart, FUNC(z80dart_device::rxtxcb_w));

	rs232_port_device &kb(RS232_PORT(config, "keyboard", oc8820_keyboards, "monroe8748"));
	kb.set_option_device_input_defaults("keyboard", DEVICE_INPUT_DEFAULTS_NAME(oc8820_keyboard));
	kb.rxd_handler().set(m_dart, FUNC(z80dart_device::rxb_w));

	Z80SIO(config, m_sio, CPU_CLOCK);
	m_sio->out_int_callback().set("irqs", FUNC(input_merger_device::in_w<2>));
	m_sio->out_txda_callback().set("comm", FUNC(rs232_port_device::write_txd));
	m_sio->out_dtra_callback().set("comm", FUNC(rs232_port_device::write_dtr));
	m_sio->out_rtsa_callback().set("comm", FUNC(rs232_port_device::write_rts));
	m_sio->out_txdb_callback().set("aux", FUNC(rs232_port_device::write_txd));
	m_sio->out_dtrb_callback().set("aux", FUNC(rs232_port_device::write_dtr));
	m_sio->out_rtsb_callback().set("aux", FUNC(rs232_port_device::write_rts));

	rs232_port_device &comm(RS232_PORT(config, "comm", default_rs232_devices, nullptr));
	comm.rxd_handler().set(m_sio, FUNC(z80sio_device::rxa_w));
	comm.dcd_handler().set(m_sio, FUNC(z80sio_device::dcda_w));
	comm.cts_handler().set(m_sio, FUNC(z80sio_device::ctsa_w));

	rs232_port_device &aux(RS232_PORT(config, "aux", default_rs232_devices, nullptr));
	aux.rxd_handler().set(m_sio, FUNC(z80sio_device::rxb_w));
	aux.dcd_handler().set(m_sio, FUNC(z80sio_device::dcdb_w));
	aux.cts_handler().set(m_sio, FUNC(z80sio_device::ctsb_w));

	Z80PIO(config, m_pio, CPU_CLOCK);
	m_pio->out_int_callback().set("irqs", FUNC(input_merger_device::in_w<3>));
	m_pio->in_pa_callback().set([this] () { return uint8_t(m_fdc_intrq << 4); });

	Z80DMA(config, m_dma, CPU_CLOCK);
	m_dma->out_busreq_callback().set_inputline(m_maincpu, Z80_INPUT_LINE_BUSREQ);
	m_dma->out_int_callback().set("irqs", FUNC(input_merger_device::in_w<4>));
	m_dma->in_mreq_callback().set(FUNC(oc8820_state::dma_mem_r));
	m_dma->out_mreq_callback().set(FUNC(oc8820_state::dma_mem_w));
	m_dma->in_iorq_callback().set(FUNC(oc8820_state::dma_io_r));
	m_dma->out_iorq_callback().set(FUNC(oc8820_state::dma_io_w));

	FD1793(config, m_fdc, 1'000'000);
	m_fdc->intrq_wr_callback().set(FUNC(oc8820_state::fdc_intrq_w));
	m_fdc->drq_wr_callback().set(FUNC(oc8820_state::fdc_drq_w));
	for (int i = 0; i < 4; i++)
		FLOPPY_CONNECTOR(config, m_floppy[i], oc8820_floppies, i < 2 ? "525qd" : nullptr, oc8820_state::floppy_formats).enable_sound(true);

	SOFTWARE_LIST(config, "flop_list").set_original("oc8820_flop");

	// dot clock not known
	constexpr uint32_t DOT_CLOCK = 13'300'000;

	SCREEN(config, m_screen).set_color(rgb_t::green());
	m_screen->set_raw(DOT_CLOCK, 106 * 8, 0, 80 * 8, 314, 0, 24 * 12);
	m_screen->set_screen_update(m_crtc, FUNC(mc6845_device::screen_update));

	PALETTE(config, m_palette, FUNC(oc8820_state::palette_init), 3);

	MC6845(config, m_crtc, DOT_CLOCK / 8);
	m_crtc->set_screen(m_screen);
	m_crtc->set_show_border_area(false);
	m_crtc->set_char_width(8);
	m_crtc->set_update_row_callback(FUNC(oc8820_state::crtc_update_row));

	// hard disk controller is optional: with a card but no disk, the boot PROMs wait for the disk
	ABCBUS_SLOT(config, m_bus, CPU_CLOCK, oc8820_bus_cards, nullptr);
	m_bus->set_option_machine_config("4105", [] (device_t *device) {
		// ROM version of the Monroe hard disk controller
		device->subdevice<nscsi_connector>("sasi:0")->set_option_machine_config("s1410", [] (device_t *xebec) {
			xebec->set_default_bios_tag("104521d");
		});
	});
	m_bus->irq_callback().set(FUNC(oc8820_state::bus_irq_w));
	m_bus->trrq_callback().set(FUNC(oc8820_state::bus_trrq_w));
	m_dma->out_ieo_callback().set(m_bus, FUNC(abcbus_slot_device::prac_w)).exor(1);

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beep, 1000).add_route(ALL_OUTPUTS, "mono", 0.25); // frequency not known
}


/***************************************************************************
    ROMS
***************************************************************************/

ROM_START( oc8820 )
	ROM_REGION( 0x800, "boot", 0 )
	ROM_DEFAULT_BIOS("r401")
	ROM_SYSTEM_BIOS( 0, "r401", "R4.01 (256K)" )
	ROMX_LOAD( "monroe_oc8820_boot_prom_r4_01_256k_8f2976cc.bin", 0x000, 0x800, CRC(8f2976cc) SHA1(dcfec96143b377d40d6ee3e4a11bc5e8018fd0a2), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "r300c", "R3.00C" )
	ROMX_LOAD( "monroe_oc8820_boot_prom_r3_00c_tms2516_ea751e22.bin", 0x000, 0x800, CRC(ea751e22) SHA1(6fdb1c911ff0dba7f8e173d3835a8baf327c46b1), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "r200c", "R2.00C" )
	ROMX_LOAD( "monroe_oc8820_boot_prom_r2_00c_tms2516_ebfe5146.bin", 0x000, 0x800, CRC(ebfe5146) SHA1(fc79f54cf1c5dfe62ff2791ca3f58bddc70b48eb), ROM_BIOS(2) )
	ROM_SYSTEM_BIOS( 3, "r103", "R1.03" )
	ROMX_LOAD( "monroe_oc88x0_boot_prom_r1-03_tms2516_8227a4a3.bin", 0x000, 0x800, CRC(8227a4a3) SHA1(dc860400dfdf43c1e6fcc6ca70935970ff179cb5), ROM_BIOS(3) )
	ROM_SYSTEM_BIOS( 4, "xbc", "Monty XBC (Xebec hard disk boot)" )
	ROMX_LOAD( "monroe_oc8820_boot_prom_monty_xbc_boot_tms2516_99b0585c.bin", 0x000, 0x800, CRC(99b0585c) SHA1(7062dfa7cbb5f63ef2879fe1681791233b4f56fd), ROM_BIOS(4) )

	ROM_REGION( 0x1000, "chargen", 0 )
	ROM_LOAD( "monroe_oc8820_char_prom_swedish_b6af4089.bin", 0x0000, 0x1000, CRC(b6af4089) SHA1(17e4ce46767f481f5ae1fccf73ea286ea8098f6d) )

	ROM_REGION( 0x200, "video", 0 )
	ROM_LOAD( "m3-7649.e4", 0x000, 0x200, CRC(a288a0e7) SHA1(f7f59d864c1832230f98c354f5b618676da0afbd) )
ROM_END

} // anonymous namespace


DEFINE_DEVICE_TYPE_PRIVATE(MONROE_8748_KEYBOARD, device_rs232_port_interface, monroe_8748_keyboard_device, "monroe_8748_kbd", "Monroe OC 8820 keyboard (8748)")


//    YEAR  NAME    PARENT  COMPAT  MACHINE  INPUT   CLASS         INIT        COMPANY   FULLNAME  FLAGS
COMP( 1981, oc8820, 0,      0,      oc8820,  oc8820, oc8820_state, empty_init, "Monroe", "OC8820", MACHINE_IMPERFECT_GRAPHICS | MACHINE_SUPPORTS_SAVE )
