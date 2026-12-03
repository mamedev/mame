// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Star NL-10 Dot Matrix Printer

**********************************************************************/

/*

Parallel Interface Cartridge PCB Layout
---------------------------------------

HCN-24
8093 1531-1
NL-10 I/F-P

|--|----------------------|--|
|  |---------CN1----------|  |
|                            |
|                            |
|                27256       |
|                            |
|                            |
|         M54610P            |
|                            |
|     |-------CN2------|     |
|-----|----------------|-----|

Notes: (all IC's shown)
      27256   - Mitsubishi MSL27256K-20 32k x8 EPROM (DIP28) labelled 'NLP 1.7'
      M54610P - Mitsubishi M54610P 8-Bit Parallel Data Interface for Printer (DIP36)
      CN1     - 2x22-pin IDC connector
      CN2     - 36-pin Centronics connector

*/

#include "emu.h"
#include "nl10.h"

#include <algorithm>



//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************
DEFINE_DEVICE_TYPE(STAR_NL10_COMMODORE, star_nl10_commodore_device, "nl10c", "Star NL-10 Dot Matrix Printer (Commodore interface)")
DEFINE_DEVICE_TYPE(STAR_NL10_PARALLEL, star_nl10_parallel_device, "nl10p", "Star NL-10 Dot Matrix Printer (parallel interface)")


//**************************************************************************
//  MACROS / CONSTANTS
//**************************************************************************

namespace {

constexpr s16 CR_LEFT_STOP = 0xc0;
constexpr s16 CR_HOME_EDGE = 0xf1;
constexpr s16 CR_RIGHT_STOP = 0x340;
constexpr s16 CR_POWER_ON = 0x180;
constexpr int CR_PAPER_LEFT = 0xe0;

constexpr int PAPER_HDPI = 240;
constexpr int PAPER_VDPI = 216;
constexpr int PAPER_WIDTH = 85 * PAPER_HDPI / 10;
constexpr int PAPER_HEIGHT = 11 * PAPER_VDPI;
constexpr int CR_PIXELS_PER_STEP = PAPER_HDPI / 60;
constexpr int CR_LAG = CR_PIXELS_PER_STEP * 3 / 2;
constexpr int NEEDLE_PITCH = PAPER_VDPI / 72;
constexpr int DOT_WIDTH = PAPER_HDPI / 72;

} // anonymous namespace


//-------------------------------------------------
//  ROM( nl10c )
//-------------------------------------------------

ROM_START( nl10c )
	ROM_REGION( 0x8000, "rom", 0 )
	ROM_DEFAULT_BIOS("nlc15")
	ROM_SYSTEM_BIOS( 0, "nlc11", "v1.1" )
	ROMX_LOAD( "nlc 1.1.ic2", 0x0000, 0x8000, CRC(be5ef7bd) SHA1(bc2189547e47f6bfaaa115c31dc8a35c353a384e), ROM_BIOS(0) )
	ROM_SYSTEM_BIOS( 1, "nlc15", "v1.5" )
	ROMX_LOAD( "nlc 1.5.ic2", 0x0000, 0x8000, CRC(748840b6) SHA1(5b3b9e8a93d5d77a49160b3d0c2489ba7be99c9a), ROM_BIOS(1) )
ROM_END


//-------------------------------------------------
//  ROM( nl10p )
//-------------------------------------------------

ROM_START( nl10p )
	ROM_REGION( 0x8000, "rom", 0 )
	ROM_LOAD( "nlp 1.7.ic1", 0x0000, 0x8000, CRC(817304ac) SHA1(4b51941e66bc0265a6d4b90f4b8d538d5b4ef3c2) )
ROM_END


//-------------------------------------------------
//  rom_region - device-specific ROM region
//-------------------------------------------------

const tiny_rom_entry *star_nl10_commodore_device::device_rom_region() const
{
	return ROM_NAME( nl10c );
}

const tiny_rom_entry *star_nl10_parallel_device::device_rom_region() const
{
	return ROM_NAME( nl10p );
}


//-------------------------------------------------
//  mem_map - CPU memory map
//-------------------------------------------------

void star_nl10_device::mem_map(address_map &map)
{
	map(0x0000, 0x0000).nopw();
	map(0x2000, 0x2000).portr("DSW").lw8(NAME([this] (u8 data) { m_needles = data; }));
	map(0x2001, 0x2001).lr8(NAME([this] () { return (m_panel->read() & 0x2f) | (m_sensors->read() & 0xd0); }));
	map(0x6000, 0x7fff).ram();
	map(0x8000, 0xffff).rom().region("rom", 0);
}

void star_nl10_parallel_device::parallel_map(address_map &map)
{
	mem_map(map);
	map(0x4000, 0x4000).rw(FUNC(star_nl10_parallel_device::latch_r), FUNC(star_nl10_parallel_device::latch_w));
}


//-------------------------------------------------
//  device_add_mconfig - machine configuration
//-------------------------------------------------

void star_nl10_device::device_add_mconfig(machine_config &config)
{
	HD6303Y(config, m_maincpu, 4'915'200);
	m_maincpu->set_addrmap(AS_PROGRAM, &star_nl10_device::mem_map);
	m_maincpu->in_p2_cb().set(FUNC(star_nl10_device::p2_r));
	m_maincpu->out_p2_cb().set(FUNC(star_nl10_device::p2_w));
	m_maincpu->in_p5_cb().set(FUNC(star_nl10_device::p5_r));
	m_maincpu->out_p5_cb().set(FUNC(star_nl10_device::p5_w));
	m_maincpu->out_p6_cb().set(FUNC(star_nl10_device::p6_w));

	BITMAP_PRINTER(config, m_bitmap_printer, PAPER_WIDTH, PAPER_HEIGHT, PAPER_HDPI, PAPER_VDPI);
	m_bitmap_printer->set_continuous_feed(true);
	m_bitmap_printer->set_pf_stepper_ratio(1, 2);
}

void star_nl10_parallel_device::device_add_mconfig(machine_config &config)
{
	star_nl10_device::device_add_mconfig(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &star_nl10_parallel_device::parallel_map);
}


//-------------------------------------------------
//  INPUT_PORTS( nl10 )
//-------------------------------------------------

static INPUT_PORTS_START( nl10 )
	PORT_START("PANEL")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("On Line")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Paper Feed")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Bold")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Mode")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("TOF")
	PORT_BIT( 0xc0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("SENSORS")
	PORT_CONFNAME( 0x10, 0x00, "Cover" )
	PORT_CONFSETTING( 0x00, "Closed" )
	PORT_CONFSETTING( 0x10, "Open" )
	PORT_CONFNAME( 0xc0, 0xc0, "Release Lever" )
	PORT_CONFSETTING( 0x40, "Auto Feed" )
	PORT_CONFSETTING( 0xc0, "Single Sheet" )
	PORT_CONFSETTING( 0x80, "Sprocket Feed" )
	PORT_CONFSETTING( 0x00, "Release" )
	PORT_CONFNAME( 0x04, 0x04, "Paper" )
	PORT_CONFSETTING( 0x00, "Out" )
	PORT_CONFSETTING( 0x04, "Loaded" )
INPUT_PORTS_END


//-------------------------------------------------
//  INPUT_PORTS( nl10c )
//-------------------------------------------------

static INPUT_PORTS_START( nl10c )
	PORT_INCLUDE( nl10 )

	PORT_START("DSW")
	PORT_DIPNAME( 0x01, 0x00, "CR Code" )                   PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, "CR + LF" )
	PORT_DIPSETTING(    0x01, "CR only" )
	PORT_DIPNAME( 0x02, 0x00, "Paper Out Detector" )        PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x00, "Device Number" )             PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPSETTING(    0x04, "5" )
	PORT_DIPNAME( 0x08, 0x00, "Form Length" )               PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x00, "11\"" )
	PORT_DIPSETTING(    0x08, "12\"" )
	PORT_DIPNAME( 0x10, 0x00, "Character Mode" )            PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(    0x00, "Commodore" )
	PORT_DIPSETTING(    0x10, "ASCII" )
	PORT_DIPNAME( 0xe0, 0x00, "International Character Set" ) PORT_DIPLOCATION("SW1:6,7,8")
	PORT_DIPSETTING(    0x00, "Commodore" )
	PORT_DIPSETTING(    0x20, "U.S.A." )
	PORT_DIPSETTING(    0x40, "Germany" )
	PORT_DIPSETTING(    0x60, "Denmark" )
	PORT_DIPSETTING(    0x80, "France" )
	PORT_DIPSETTING(    0xa0, "Sweden" )
	PORT_DIPSETTING(    0xc0, "Italy" )
	PORT_DIPSETTING(    0xe0, "Spain" )
INPUT_PORTS_END


//-------------------------------------------------
//  INPUT_PORTS( nl10p )
//-------------------------------------------------

static INPUT_PORTS_START( nl10p )
	PORT_INCLUDE( nl10 )

	PORT_START("DSW")
	PORT_DIPNAME( 0x01, 0x00, "Input Buffer" )              PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x00, "5K" )
	PORT_DIPSETTING(    0x01, "1K + Download Characters" )
	PORT_DIPNAME( 0x02, 0x00, "Paper Out Detector" )        PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x00, "Auto LF on CR" )             PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x04, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x00, "Perforation Skip" )          PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x00, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x08, "1\"" )
	PORT_DIPNAME( 0x10, 0x00, "Form Length" )               PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(    0x00, "11\"" )
	PORT_DIPSETTING(    0x10, "12\"" )
	PORT_DIPNAME( 0xe0, 0x00, "International Character Set" ) PORT_DIPLOCATION("SW1:6,7,8")
	PORT_DIPSETTING(    0x00, "U.S.A." )
	PORT_DIPSETTING(    0x20, "France" )
	PORT_DIPSETTING(    0x40, "Germany" )
	PORT_DIPSETTING(    0x60, "England" )
	PORT_DIPSETTING(    0x80, "Denmark" )
	PORT_DIPSETTING(    0xa0, "Sweden" )
	PORT_DIPSETTING(    0xc0, "Italy" )
	PORT_DIPSETTING(    0xe0, "Spain" )
INPUT_PORTS_END


//-------------------------------------------------
//  input_ports - device-specific input ports
//-------------------------------------------------

ioport_constructor star_nl10_commodore_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( nl10c );
}

ioport_constructor star_nl10_parallel_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( nl10p );
}



//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  star_nl10_device - constructor
//-------------------------------------------------

star_nl10_device::star_nl10_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, type, tag, owner, clock),
	m_maincpu(*this, "maincpu"),
	m_bitmap_printer(*this, "bitmap_printer"),
	m_pf_stepper(*this, "bitmap_printer:pf_stepper"),
	m_panel(*this, "PANEL"),
	m_sensors(*this, "SENSORS"),
	m_leds(*this, "nl10_led%u", 0U),
	m_p2(0xff),
	m_p5(0xff),
	m_p6(0xff),
	m_needles(0),
	m_cr_pos(CR_POWER_ON),
	m_cr_dir(0)
{
}

star_nl10_commodore_device::star_nl10_commodore_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	star_nl10_device(mconfig, STAR_NL10_COMMODORE, tag, owner, clock),
	device_cbm_iec_interface(mconfig, *this)
{
}

star_nl10_parallel_device::star_nl10_parallel_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	star_nl10_device(mconfig, STAR_NL10_PARALLEL, tag, owner, clock),
	device_centronics_peripheral_interface(mconfig, *this),
	m_p24(1),
	m_data(0xff),
	m_latch(0xff),
	m_strobe(1)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void star_nl10_device::device_start()
{
	m_cr_step_time = attotime::zero;
	m_cr_step_period = attotime::never;

	save_item(NAME(m_p2));
	save_item(NAME(m_p5));
	save_item(NAME(m_p6));
	save_item(NAME(m_needles));
	save_item(NAME(m_cr_pos));
	save_item(NAME(m_cr_dir));
	save_item(NAME(m_cr_step_time));
	save_item(NAME(m_cr_step_period));
}

void star_nl10_parallel_device::device_start()
{
	star_nl10_device::device_start();

	save_item(NAME(m_p24));
	save_item(NAME(m_data));
	save_item(NAME(m_latch));
	save_item(NAME(m_strobe));
	save_item(NAME(m_full));
	save_item(NAME(m_busy));
	save_item(NAME(m_ack));
}


//-------------------------------------------------
//  device_reset_after_children - device-specific
//  reset after children
//-------------------------------------------------

void star_nl10_device::device_reset_after_children()
{
	m_pf_stepper->set_absolute_position(m_bitmap_printer->get_top_margin() * 2);
}

void star_nl10_commodore_device::device_reset_after_children()
{
	star_nl10_device::device_reset_after_children();

	m_maincpu->set_input_line(M6801_TIN_LINE, m_bus->atn_r());
}

void star_nl10_parallel_device::device_reset_after_children()
{
	star_nl10_device::device_reset_after_children();

	m_full = 0;
	m_busy = 0;
	m_ack = 1;

	m_maincpu->set_input_line(M6801_TIN_LINE, m_strobe);
	output_ack(m_ack);
	output_busy(m_busy);
	output_fault(1);
	output_perror(0);
	output_select(1);
	update_busy();
}


//-------------------------------------------------
//  update_leds -
//-------------------------------------------------

void star_nl10_device::update_leds()
{
	int const mode = BIT(~m_p5, 6, 2);

	m_leds[LED_POWER] = BIT(m_p5, 3);
	m_leds[LED_BOLD] = !BIT(m_p5, 4);
	m_leds[LED_ONLINE] = !BIT(m_p5, 5);

	for (int i = 0; i < 4; i++)
		m_leds[LED_MODE + i] = (mode == i);
}


//-------------------------------------------------
//  fire - strike the paper with the selected
//  needles
//-------------------------------------------------

void star_nl10_device::fire()
{
	int x = (m_cr_pos - CR_PAPER_LEFT) * CR_PIXELS_PER_STEP;

	if (m_cr_step_period != attotime::never)
	{
		attotime const elapsed = machine().time() - m_cr_step_time;

		if (elapsed < m_cr_step_period)
			x -= m_cr_dir * (CR_LAG - int(elapsed.as_double() / m_cr_step_period.as_double() * CR_PIXELS_PER_STEP));
	}

	int const y = m_bitmap_printer->m_ypos;
	u16 const needles = (m_needles << 1) | (BIT(m_p5, 0) ? 0 : 1);

	if (x < 0 || x + DOT_WIDTH > PAPER_WIDTH)
		return;

	for (int i = 0; i < 9; i++)
		if (BIT(needles, 8 - i))
			for (int dy = 0; dy < NEEDLE_PITCH; dy++)
				for (int dx = 0; dx < DOT_WIDTH; dx++)
					m_bitmap_printer->draw_pixel(x + dx, y + i * NEEDLE_PITCH + dy, 0x000000);
}


//-------------------------------------------------
//  p2_r -
//-------------------------------------------------

u8 star_nl10_device::p2_r()
{
	u8 data = iface_p2_r();

	if (m_cr_pos <= CR_HOME_EDGE)
		data &= ~0x40;

	return data;
}


//-------------------------------------------------
//  p2_w -
//-------------------------------------------------

void star_nl10_device::p2_w(u8 data)
{
	u8 const old = m_p2;
	m_p2 = data;

	if (BIT(old, 5) && !BIT(data, 5))
		fire();

	iface_p2_w(data);
}


//-------------------------------------------------
//  p5_r -
//-------------------------------------------------

u8 star_nl10_device::p5_r()
{
	return 0xf9 | (m_sensors->read() & 0x04) | iface_p5_r();
}


//-------------------------------------------------
//  p5_w -
//-------------------------------------------------

void star_nl10_device::p5_w(u8 data)
{
	m_p5 = data;

	iface_p5_w(data);
	update_leds();
}


//-------------------------------------------------
//  p6_w -
//-------------------------------------------------

void star_nl10_device::p6_w(u8 data)
{
	static constexpr int PHASE[4] = { 0, 1, 3, 2 };

	int const delta = (PHASE[data & 3] - PHASE[m_p6 & 3]) & 3;

	if (delta == 1 || delta == 3)
	{
		attotime const now = machine().time();

		m_cr_dir = (delta == 1) ? -1 : 1;
		m_cr_step_period = now - m_cr_step_time;
		m_cr_step_time = now;
		m_cr_pos = std::clamp<s16>(m_cr_pos + m_cr_dir, CR_LEFT_STOP, CR_RIGHT_STOP);

		m_bitmap_printer->setheadpos((m_cr_pos - CR_PAPER_LEFT) * CR_PIXELS_PER_STEP, m_bitmap_printer->m_ypos);
	}

	m_p6 = data;

	m_bitmap_printer->update_pf_stepper(bitswap<4>(~data >> 4, 0, 1, 2, 3));
}


//-------------------------------------------------
//  iface_p2_r -
//-------------------------------------------------

u8 star_nl10_commodore_device::iface_p2_r()
{
	u8 data = 0xff;

	data &= ~0x01 | m_bus->atn_r();
	data &= ~0x04 | (m_bus->clk_r() << 2);
	data &= ~0x08 | (m_bus->data_r() << 3);

	return data;
}


//-------------------------------------------------
//  iface_p2_w -
//-------------------------------------------------

void star_nl10_commodore_device::iface_p2_w(u8 data)
{
	m_bus->data_w(this, !BIT(data, 7));
}


//-------------------------------------------------
//  iface_p5_r -
//-------------------------------------------------

u8 star_nl10_commodore_device::iface_p5_r()
{
	return m_bus->atn_r() << 1;
}


//-------------------------------------------------
//  iface_p5_w -
//-------------------------------------------------

void star_nl10_commodore_device::iface_p5_w(u8 data)
{
}


//-------------------------------------------------
//  cbm_iec_atn -
//-------------------------------------------------

void star_nl10_commodore_device::cbm_iec_atn(int state)
{
	m_maincpu->set_input_line(M6801_TIN_LINE, state);
}


//-------------------------------------------------
//  cbm_iec_reset -
//-------------------------------------------------

void star_nl10_commodore_device::cbm_iec_reset(int state)
{
	m_maincpu->set_input_line(INPUT_LINE_RESET, state ? CLEAR_LINE : ASSERT_LINE);
}


//-------------------------------------------------
//  update_busy -
//-------------------------------------------------

void star_nl10_parallel_device::update_busy()
{
	u8 const busy = m_full || m_p24;

	if (busy != m_busy)
	{
		m_busy = busy;
		output_busy(m_busy);
	}
}


//-------------------------------------------------
//  iface_p2_r -
//-------------------------------------------------

u8 star_nl10_parallel_device::iface_p2_r()
{
	return m_full ? 0xfe : 0xff;
}


//-------------------------------------------------
//  iface_p2_w -
//-------------------------------------------------

void star_nl10_parallel_device::iface_p2_w(u8 data)
{
	m_p24 = BIT(data, 4);
	update_busy();
}


//-------------------------------------------------
//  iface_p5_r -
//-------------------------------------------------

u8 star_nl10_parallel_device::iface_p5_r()
{
	return 0x02;
}


//-------------------------------------------------
//  iface_p5_w -
//-------------------------------------------------

void star_nl10_parallel_device::iface_p5_w(u8 data)
{
	u8 const ack = BIT(data, 1);

	if (ack != m_ack)
	{
		m_ack = ack;
		output_ack(m_ack);
	}
}


//-------------------------------------------------
//  latch_r - read the M54610P data latch
//-------------------------------------------------

u8 star_nl10_parallel_device::latch_r()
{
	return m_latch;
}


//-------------------------------------------------
//  latch_w - release the M54610P data latch
//-------------------------------------------------

void star_nl10_parallel_device::latch_w(u8 data)
{
	m_full = 0;
	update_busy();
}


//-------------------------------------------------
//  input_strobe -
//-------------------------------------------------

void star_nl10_parallel_device::input_strobe(int state)
{
	if (m_strobe && !state)
	{
		m_latch = m_data;
		m_full = 1;
		update_busy();
	}

	m_strobe = state;
	m_maincpu->set_input_line(M6801_TIN_LINE, state);
}


//-------------------------------------------------
//  input_init -
//-------------------------------------------------

void star_nl10_parallel_device::input_init(int state)
{
	m_maincpu->set_input_line(INPUT_LINE_RESET, state ? CLEAR_LINE : ASSERT_LINE);
}
