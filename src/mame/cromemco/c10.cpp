// license:BSD-3-Clause
// copyright-holders:Robbbert, friol
/*****************************************************************************************************

Cromemco C-10 Personal Computer

2010-08-30 Skeleton driver

Photos show: Intersil 74954-1, Mostek MK3880N-4 (Z80A), CROMEMCO 011-0082-01, CROMEMCO 011-0095,
             Intel P8275-2, AM92128BPC (16K ROM), NEC D8257C-5, CROMEMCO 011-0083, WDC FD1793B-02,
             2x 6551. Crystals: 8MHz, 13.028MHz (Cromemco C-10 Technical Reference Manual, page 265)

The C-10 Technical Reference Manual (023-4058) has the I/O ports and the schematics.

The display list built by CROS gives every character row its own DMA block, with a length that only
covers the used part of the row. The terminal count interrupt first enables the channel again, so that
the rest of the row (or the rest of the burst after an "end of row, stop DMA" code) is transferred, and
then sets the address and length of the next row.

At reset the ROM asks the keyboard for its self test result and halts if there is no valid reply.
Bytes sent to the keyboard are bit-banged through port 68 at 125 baud, the rate of the timer interrupt.

TODO:
- 8 inch drives (MAXI bit)
- printer and modem ports
- contents of 4000-7FFF when the ROM is enabled

*****************************************************************************************************/

#include "emu.h"

#include "c10_kbd.h"

#include "cpu/z80/z80.h"
#include "imagedev/floppy.h"
#include "machine/i8257.h"
#include "machine/mos6551.h"
#include "machine/timer.h"
#include "machine/wd_fdc.h"
#include "video/i8275.h"

#include "screen.h"


namespace {

class c10_state : public driver_device
{
public:
	c10_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_dmac(*this, "dmac")
		, m_crtc(*this, "crtc")
		, m_uart(*this, "uart%u", 0U)
		, m_keyboard(*this, "keyboard")
		, m_fdc(*this, "fdc")
		, m_floppy(*this, "fdc:%u", 0U)
		, m_ram(*this, "ram", 0x10000, ENDIANNESS_LITTLE)
		, m_rom(*this, "maincpu")
		, m_chargen(*this, "chargen")
		, m_jumpers(*this, "JUMPERS")
	{ }

	void c10(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;

private:
	// interrupt sources
	enum : u8
	{
		IRQ_CRT,
		IRQ_DMA,
		IRQ_UART0,
		IRQ_UART1,
		IRQ_TIMER,
		IRQ_DISK
	};

	u8 mem_r(offs_t offset);
	void mem_w(offs_t offset, u8 data);

	void bank_w(u8 data);
	u8 jumpers_r();
	void control_w(u8 data);
	u8 status_r();
	void drive_w(u8 data);
	void timer_ack_w(u8 data);
	void level_w(offs_t offset, u8 data);
	void aux_w(u8 data);

	template <unsigned N> void irq_w(int state);
	void set_irq(unsigned line, int state);
	void update_irq();

	void hrq_w(int state);
	void tc_w(int state);
	IRQ_CALLBACK_MEMBER(irq_ack);
	TIMER_CALLBACK_MEMBER(bus_release);
	TIMER_DEVICE_CALLBACK_MEMBER(timer_tick);

	I8275_DRAW_CHARACTER_MEMBER(display_character);

	void mem_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;

	required_device<z80_device> m_maincpu;
	required_device<i8257_device> m_dmac;
	required_device<i8275_device> m_crtc;
	required_device_array<mos6551_device, 2> m_uart;
	required_device<cromemco_ckba_device> m_keyboard;
	required_device<fd1793_device> m_fdc;
	required_device_array<floppy_connector, 4> m_floppy;
	memory_share_creator<u8> m_ram;
	required_region_ptr<u8> m_rom;
	required_region_ptr<u8> m_chargen;
	required_ioport m_jumpers;

	emu_timer *m_bus_release_timer;

	bool m_boot;
	bool m_rom_enabled;
	u8 m_irq_state;
	u8 m_control;
	u8 m_drive;
	floppy_image_device *m_selected_floppy;
	u8 m_level[4];
};


//**************************************************************************
//  MEMORY
//**************************************************************************

u8 c10_state::mem_r(offs_t offset)
{
	if (BIT(offset, 14, 2) == 2)
	{
		// the first access to the ROM at its normal address ends the shadow at 0000
		if (!machine().side_effects_disabled())
			m_boot = false;

		if (m_rom_enabled)
			return m_rom[offset & 0x3fff];
	}
	else if (m_boot && offset < 0x4000)
	{
		return m_rom[offset];
	}

	return m_ram[offset];
}

void c10_state::mem_w(offs_t offset, u8 data)
{
	// writes always go to RAM
	m_ram[offset] = data;
}

void c10_state::bank_w(u8 data)
{
	m_rom_enabled = BIT(data, 0);
}

void c10_state::mem_map(address_map &map)
{
	map(0x0000, 0xffff).rw(FUNC(c10_state::mem_r), FUNC(c10_state::mem_w));
}


//**************************************************************************
//  I/O
//**************************************************************************

void c10_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map(0x00, 0x01).rw(m_crtc, FUNC(i8275_device::read), FUNC(i8275_device::write));
	map(0x10, 0x18).rw(m_dmac, FUNC(i8257_device::read), FUNC(i8257_device::write));
	map(0x20, 0x23).rw(m_fdc, FUNC(fd1793_device::read), FUNC(fd1793_device::write));
	map(0x30, 0x33).rw(m_uart[0], FUNC(mos6551_device::read), FUNC(mos6551_device::write));
	map(0x38, 0x3b).rw(m_uart[1], FUNC(mos6551_device::read), FUNC(mos6551_device::write));
	map(0x40, 0x40).w(FUNC(c10_state::bank_w));
	map(0x51, 0x51).rw(FUNC(c10_state::jumpers_r), FUNC(c10_state::control_w));
	map(0x52, 0x52).rw(FUNC(c10_state::status_r), FUNC(c10_state::drive_w));
	map(0x53, 0x53).w(FUNC(c10_state::timer_ack_w));
	map(0x60, 0x63).w(FUNC(c10_state::level_w));
	map(0x68, 0x68).w(FUNC(c10_state::aux_w));
}

u8 c10_state::jumpers_r()
{
	return m_jumpers->read();
}

void c10_state::control_w(u8 data)
{
	// 6: timer interrupt enable
	// 5: drive select override (active low)
	// 4: UART interrupt enable
	// 3: CRT interrupt enable
	// 2: DMA interrupt enable
	// 1: side select (active low)
	// 0: disk interrupt enable
	m_control = data;

	if (m_selected_floppy)
		m_selected_floppy->ss_w(BIT(~data, 1));

	update_irq();
}

u8 c10_state::status_r()
{
	// 7: disk DRQ
	// 6: timer interrupt
	// 5: head load
	// 4: UART interrupt
	// 3: motor on
	// 2: DMA interrupt
	// 1: CRT interrupt
	// 0: disk interrupt
	u8 data = 0;

	data |= BIT(m_irq_state, IRQ_DISK);
	data |= BIT(m_irq_state, IRQ_CRT) << 1;
	data |= BIT(m_irq_state, IRQ_DMA) << 2;
	data |= (BIT(m_irq_state, IRQ_UART0) | BIT(m_irq_state, IRQ_UART1)) << 4;
	data |= BIT(m_drive, 5) << 3;
	data |= m_fdc->hld_r() ? 0x20 : 0;
	data |= BIT(m_irq_state, IRQ_TIMER) << 6;
	data |= m_fdc->drq_r() ? 0x80 : 0;

	return data;
}

void c10_state::drive_w(u8 data)
{
	// 6: double density enable
	// 5: motor on
	// 4: 8 inch drive
	// 3-0: drive select
	m_drive = data;

	m_selected_floppy = nullptr;
	for (int i = 0; i < 4; i++)
	{
		floppy_image_device *const floppy = m_floppy[i]->get_device();
		if (!floppy)
			continue;

		floppy->mon_w(BIT(~data, 5));
		if (BIT(data, i) && !m_selected_floppy)
			m_selected_floppy = floppy;
	}

	m_fdc->set_floppy(m_selected_floppy);
	m_fdc->dden_w(BIT(~data, 6));

	if (m_selected_floppy)
		m_selected_floppy->ss_w(BIT(~m_control, 1));
}

void c10_state::timer_ack_w(u8 data)
{
	set_irq(IRQ_TIMER, 0);
}

void c10_state::level_w(offs_t offset, u8 data)
{
	// 0: background, 1: foreground, 2: half intensity background, 3: half intensity foreground
	m_level[offset] = data & 0x0f;
}

void c10_state::aux_w(u8 data)
{
	// 7-6: parallel port control outputs
	// 5: force modem DCD (active low)
	// 4: serial data to keyboard (inverted)
	m_keyboard->rxd_w(BIT(~data, 4));
}


//**************************************************************************
//  INTERRUPTS AND DMA
//**************************************************************************

template <unsigned N>
void c10_state::irq_w(int state)
{
	set_irq(N, state);
}

void c10_state::set_irq(unsigned line, int state)
{
	if (state)
		m_irq_state |= 1U << line;
	else
		m_irq_state &= ~(1U << line);

	update_irq();
}

void c10_state::update_irq()
{
	bool const crt = BIT(m_control, 3) && BIT(m_irq_state, IRQ_CRT);
	bool const dma = BIT(m_control, 2) && BIT(m_irq_state, IRQ_DMA);
	bool const uart = BIT(m_control, 4) && (BIT(m_irq_state, IRQ_UART0) || BIT(m_irq_state, IRQ_UART1));
	bool const disk = BIT(m_control, 0) && BIT(m_irq_state, IRQ_DISK);
	bool const timer = BIT(m_control, 6) && BIT(m_irq_state, IRQ_TIMER);

	m_maincpu->set_input_line(INPUT_LINE_IRQ0, (crt || dma || uart || disk || timer) ? ASSERT_LINE : CLEAR_LINE);
}

void c10_state::hrq_w(int state)
{
	if (state)
	{
		m_bus_release_timer->adjust(attotime::never);
		m_maincpu->set_input_line(INPUT_LINE_HALT, ASSERT_LINE);
	}
	else
	{
		// The 8275 device drops its request for a moment between the bytes of a burst,
		// the real one does not. Don't let the CPU run in the gaps.
		m_bus_release_timer->adjust(attotime::from_usec(2));
	}

	// no bus acknowledge from the CPU core, so grant the bus right away
	m_dmac->hlda_w(state);
}

TIMER_CALLBACK_MEMBER(c10_state::bus_release)
{
	m_maincpu->set_input_line(INPUT_LINE_HALT, CLEAR_LINE);
}

IRQ_CALLBACK_MEMBER(c10_state::irq_ack)
{
	// any interrupt acknowledge clears the terminal count flip-flop
	set_irq(IRQ_DMA, 0);

	return 0xff;
}

void c10_state::tc_w(int state)
{
	if (state)
		set_irq(IRQ_DMA, 1);
}

TIMER_DEVICE_CALLBACK_MEMBER(c10_state::timer_tick)
{
	set_irq(IRQ_TIMER, 1);
}


//**************************************************************************
//  VIDEO
//**************************************************************************

I8275_DRAW_CHARACTER_MEMBER(c10_state::display_character)
{
	using namespace i8275_attributes;

	// line attributes: vertical line, right half and left half of a horizontal line, aligned with the line graphics in the character ROM
	static constexpr u8 LINES[4] = { 0x00, 0x08, 0x0f, 0xf8 };

	// the general purpose attributes select one of four character sets
	u8 gfx = 0;
	if (BIT(attrcode, LA0, 2))
		gfx = LINES[BIT(attrcode, LA0, 2)];
	else if (!BIT(attrcode, VSP))
		gfx = m_chargen[(BIT(attrcode, GPA0, 2) << 11) | ((charcode & 0x7f) << 4) | (linecount & 0x0f)];
	if (BIT(attrcode, LTEN))
		gfx = 0xff;
	if (BIT(attrcode, RVV))
		gfx ^= 0xff;

	unsigned const half = BIT(attrcode, HLGT) << 1;
	rgb_t const bg = rgb_t(pal4bit(m_level[half]), pal4bit(m_level[half]), pal4bit(m_level[half]));
	rgb_t const fg = rgb_t(pal4bit(m_level[half | 1]), pal4bit(m_level[half | 1]), pal4bit(m_level[half | 1]));

	for (int i = 0; i < 8; i++)
		bitmap.pix(y, x + i) = BIT(gfx, 7 - i) ? fg : bg;
}


//**************************************************************************
//  INPUT PORTS
//**************************************************************************

static void c10_floppies(device_slot_interface &device)
{
	device.option_add("525dd", FLOPPY_525_DD);
}

static INPUT_PORTS_START( c10 )
	PORT_START("JUMPERS")
	PORT_CONFNAME( 0x01, 0x00, "Host system" )
	PORT_CONFSETTING(    0x00, "Cromemco" )
	PORT_CONFSETTING(    0x01, "Other" )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNUSED )  // reserved
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_UNUSED ) // modem ring indicator
	PORT_CONFNAME( 0x08, 0x08, "Self test" )
	PORT_CONFSETTING(    0x08, DEF_STR( Off ) )
	PORT_CONFSETTING(    0x00, DEF_STR( On ) )
	PORT_BIT( 0x30, IP_ACTIVE_LOW, IPT_UNUSED )  // monitor type
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_UNUSED )
INPUT_PORTS_END


//**************************************************************************
//  MACHINE
//**************************************************************************

void c10_state::machine_start()
{
	m_bus_release_timer = timer_alloc(FUNC(c10_state::bus_release), this);

	m_irq_state = 0;
	m_selected_floppy = nullptr;

	save_item(NAME(m_boot));
	save_item(NAME(m_rom_enabled));
	save_item(NAME(m_irq_state));
	save_item(NAME(m_control));
	save_item(NAME(m_drive));
	save_item(NAME(m_level));
}

void c10_state::device_post_load()
{
	// the selected drive is not saved, but follows from the registers
	drive_w(m_drive);
}

void c10_state::machine_reset()
{
	m_boot = true;
	m_rom_enabled = true;
	m_control = 0;
	drive_w(0);
	std::fill(std::begin(m_level), std::end(m_level), 0);

	// device outputs keep their own state, only the latches are reset here
	m_irq_state &= ~((1U << IRQ_DMA) | (1U << IRQ_TIMER));
	update_irq();

	m_keyboard->rxd_w(1);
}

void c10_state::c10(machine_config &config)
{
	// basic machine hardware
	Z80(config, m_maincpu, 8_MHz_XTAL / 2);
	m_maincpu->set_addrmap(AS_PROGRAM, &c10_state::mem_map);
	m_maincpu->set_addrmap(AS_IO, &c10_state::io_map);
	m_maincpu->set_irq_acknowledge_callback(FUNC(c10_state::irq_ack));

	// the DMA controller has to stop the CPU before the interrupt handler loads the next row
	config.set_perfect_quantum(m_maincpu);

	TIMER(config, "timer").configure_periodic(FUNC(c10_state::timer_tick), attotime::from_hz(125));

	// Workaround for a possible bug in MAME's 8257/8275 DMA emulation: the real clock is 2 MHz (schematic, page 275),
	// with 4 clocks per byte. The emulated 8275 drops its request after every byte of a burst, so the emulated 8257
	// releases the bus and has to request it again, which costs 2 more clocks per byte. Run it at 3 MHz to make up
	// for it, or else a timer interrupt can delay the setup of the next row until its DMA has already started, and
	// the display flickers.
	I8257(config, m_dmac, 8_MHz_XTAL * 3 / 8);
	m_dmac->out_hrq_cb().set(FUNC(c10_state::hrq_w));
	m_dmac->out_tc_cb().set(FUNC(c10_state::tc_w));
	m_dmac->in_memr_cb().set([this] (offs_t offset) { return mem_r(offset); });
	m_dmac->out_memw_cb().set([this] (offs_t offset, u8 data) { mem_w(offset, data); });
	m_dmac->in_ior_cb<0>().set(m_fdc, FUNC(fd1793_device::data_r));
	m_dmac->out_iow_cb<0>().set(m_fdc, FUNC(fd1793_device::data_w));
	m_dmac->out_iow_cb<2>().set(m_crtc, FUNC(i8275_device::dack_w));

	// floppy disk
	FD1793(config, m_fdc, 8_MHz_XTAL / 8);
	m_fdc->set_force_ready(true);
	m_fdc->intrq_wr_callback().set(FUNC(c10_state::irq_w<IRQ_DISK>));
	m_fdc->drq_wr_callback().set(m_dmac, FUNC(i8257_device::dreq0_w));

	FLOPPY_CONNECTOR(config, m_floppy[0], c10_floppies, "525dd", floppy_image_device::default_mfm_floppy_formats).enable_sound(true);
	FLOPPY_CONNECTOR(config, m_floppy[1], c10_floppies, nullptr, floppy_image_device::default_mfm_floppy_formats).enable_sound(true);
	FLOPPY_CONNECTOR(config, m_floppy[2], c10_floppies, nullptr, floppy_image_device::default_mfm_floppy_formats).enable_sound(true);
	FLOPPY_CONNECTOR(config, m_floppy[3], c10_floppies, nullptr, floppy_image_device::default_mfm_floppy_formats).enable_sound(true);

	// video hardware
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(13.028_MHz_XTAL, 104 * 8, 0, 80 * 8, 29 * 9, 0, 25 * 9);
	screen.set_screen_update(m_crtc, FUNC(i8275_device::screen_update));

	I8275(config, m_crtc, 13.028_MHz_XTAL / 8);
	m_crtc->set_character_width(8);
	m_crtc->set_display_callback(FUNC(c10_state::display_character));
	m_crtc->drq_wr_callback().set(m_dmac, FUNC(i8257_device::dreq2_w));
	m_crtc->irq_wr_callback().set(FUNC(c10_state::irq_w<IRQ_CRT>));
	m_crtc->set_screen("screen");

	// serial ports
	MOS6551(config, m_uart[0], 0); // keyboard and serial printer
	m_uart[0]->set_xtal(1.8432_MHz_XTAL);
	m_uart[0]->irq_handler().set(FUNC(c10_state::irq_w<IRQ_UART0>));

	MOS6551(config, m_uart[1], 0); // modem
	m_uart[1]->set_xtal(1.8432_MHz_XTAL);
	m_uart[1]->irq_handler().set(FUNC(c10_state::irq_w<IRQ_UART1>));

	// keyboard
	CROMEMCO_CKBA(config, m_keyboard);
	m_keyboard->txd_callback().set(m_uart[0], FUNC(mos6551_device::write_rxd));
}


//**************************************************************************
//  ROM DEFINITIONS
//**************************************************************************

ROM_START( c10 )
	ROM_REGION( 0x4000, "maincpu", 0 )
	ROM_LOAD( "502-0055.ic16", 0x0000, 0x4000, CRC(2ccf5983) SHA1(52f7c497f5284bf5df9eb0d6e9142bb1869d8c24))

	ROM_REGION( 0x2000, "chargen", 0 )
	ROM_LOAD( "c10_char.ic9", 0x0000, 0x2000, CRC(cb530b6f) SHA1(95590bbb433db9c4317f535723b29516b9b9fcbf))
ROM_END

} // anonymous namespace


//    YEAR  NAME  PARENT  COMPAT  MACHINE  INPUT  CLASS      INIT        COMPANY     FULLNAME  FLAGS
COMP( 1982, c10,  0,      0,      c10,     c10,   c10_state, empty_init, "Cromemco", "C-10",   MACHINE_IMPERFECT_SOUND | MACHINE_SUPPORTS_SAVE )
