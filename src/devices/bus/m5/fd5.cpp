// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Curt Coder, Ales Dlabac
/***********************************************************************************************************

    M5 FD-5 floppy disk unit

    An intelligent unit with its own Z80, ROM, RAM and uPD765, connected to the m.5 only through the
    PI-5 parallel interface cart. Typical setup: an EB-5 or EC-5 expansion in the m.5 slot, with
    BASIC-F and the PI-5 (and possibly the EM-5 RAM expansion).

    https://web.archive.org/web/20250516192317if_/http://m5.arigato.cz/cs_fd5.html
    https://dlabi.cz/data/imgs/schemata/PCB-schema-FD-5-A2-Zeravsky.png
    https://dlabi.cz/data/imgs/schemata/PCB-schema-FD-5-A4half.png

    Discs can be loaded with OLD command, e.g. in `fd5gen` you can load `OLD "init"` or `OLD "chatr"`
    and then `RUN`.

    FIXME:
    - the uPD765 IRQ fires sooner than the FD-5 polling routine expects (the reason of the different
      timing is unknown); the driver used to patch the RST 18h routine of the ROM to work around it

 ***********************************************************************************************************/

#include "emu.h"
#include "fd5.h"

#include "formats/m5_dsk.h"

#define VERBOSE (0)
#include "logmacro.h"


//-------------------------------------------------
//  GLOBAL VARIABLES
//-------------------------------------------------

DEFINE_DEVICE_TYPE(M5_FD5, m5_fd5_device, "m5_fd5", "M5 FD-5 Floppy Disk Unit")


//-------------------------------------------------
//  ROM( m5_fd5 )
//-------------------------------------------------

ROM_START( m5_fd5 )
	ROM_REGION( 0x4000, "fd5cpu", 0 )
	ROM_LOAD( "sordfd5.rom", 0x0000, 0x4000, CRC(7263bbc5) SHA1(b729500d3d2b2e807d384d44b76ea5ad23996f4a) )

	//rom patch which fixes case where IRQ fireups sooner than polling rutine expects. don't know real reason why timings is so different
	// RST 18 rutine
	ROM_FILL(0x0018, 1, 0xf3)     //di added this to avoid premature IRQ
	ROM_FILL(0x0019, 1, 0xed)     // ld de,($c3df)
	ROM_FILL(0x001a, 1, 0x5b)
	ROM_FILL(0x001b, 1, 0xdf)
	ROM_FILL(0x001c, 1, 0xc3)
	ROM_FILL(0x001d, 1, 0xc9)     //ret
	//patch to jump to rst 18
	ROM_FILL(0x1fef, 1, 0xdf)     // replace ld de,($c3df) by rst 18h where above subrutine is located
	ROM_FILL(0x1ff0, 3, 0x00)     // replace rest of ld instruction by nops
ROM_END

const tiny_rom_entry *m5_fd5_device::device_rom_region() const
{
	return ROM_NAME( m5_fd5 );
}


//-------------------------------------------------
//  m5_fd5_device - constructor
//-------------------------------------------------

m5_fd5_device::m5_fd5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, M5_FD5, tag, owner, clock)
	, device_m5_pi5_interface(mconfig, *this)
	, m_cpu(*this, "fd5cpu")
	, m_fdc(*this, "upd765")
	, m_floppy(*this, "upd765:0")
	, m_motor_timer(nullptr)
	, m_data(0)
	, m_com(0)
{
}


//-------------------------------------------------
//  ADDRESS_MAP( fd5_mem )
//-------------------------------------------------

void m5_fd5_device::fd5_mem(address_map &map)
{
	map(0x0000, 0x3fff).rom().region("fd5cpu", 0);
	map(0x4000, 0xffff).ram();
}


//-------------------------------------------------
//  ADDRESS_MAP( fd5_io )
//-------------------------------------------------

void m5_fd5_device::fd5_io(address_map &map)
{
	map.global_mask(0xff);
	map(0x00, 0x01).m(m_fdc, FUNC(upd765a_device::map));
	map(0x10, 0x10).rw(FUNC(m5_fd5_device::data_r), FUNC(m5_fd5_device::data_w));
	map(0x20, 0x20).w(FUNC(m5_fd5_device::com_w));
	map(0x30, 0x30).r(FUNC(m5_fd5_device::com_r));
	map(0x40, 0x40).w(FUNC(m5_fd5_device::ctrl_w));
	map(0x50, 0x50).w(FUNC(m5_fd5_device::tc_w));
}


//-------------------------------------------------
//  device_add_mconfig
//-------------------------------------------------

void m5_fd5_device::floppy_formats(format_registration &fr)
{
	fr.add_mfm_containers();
	fr.add(FLOPPY_FD5_FORMAT);
}

static void fd5_floppies(device_slot_interface &device)
{
	device.option_add("3ssdd", FLOPPY_3_SSDD);
}

void m5_fd5_device::device_add_mconfig(machine_config &config)
{
	Z80(config, m_cpu, 16_MHz_XTAL / 4);
	m_cpu->set_addrmap(AS_PROGRAM, &m5_fd5_device::fd5_mem);
	m_cpu->set_addrmap(AS_IO, &m5_fd5_device::fd5_io);

	UPD765A(config, m_fdc, 16_MHz_XTAL / 4, true, true); // clocked by SED9420C
	m_fdc->intrq_wr_callback().set_inputline(m_cpu, INPUT_LINE_IRQ0);

	FLOPPY_CONNECTOR(config, m_floppy, fd5_floppies, "3ssdd", m5_fd5_device::floppy_formats).enable_sound(true);
}


//-------------------------------------------------
//  device_start / device_reset
//-------------------------------------------------

void m5_fd5_device::device_start()
{
	m_motor_timer = timer_alloc(FUNC(m5_fd5_device::motor_timeout), this); // SED9420 trigger-in

	save_item(NAME(m_data));
	save_item(NAME(m_com));
}

void m5_fd5_device::device_reset()
{
	m_data = 0;
	m_com = 0;
}


//**************************************************************************
//  PI-5 side (8255 ports of the m.5)
//**************************************************************************

// port A: data
u8 m5_fd5_device::pa_r()
{
	return m_data;
}

void m5_fd5_device::pa_w(u8 data)
{
	m_data = data;
}

// port B
void m5_fd5_device::pb_w(u8 data)
{
	/*
	    bit     description

	    0   AD0 \
	    1   AD1  > only zeroes will work here, as the FD5 expects
	    2   AD2 /
	    3   PIO/Peripherial SWITCH 1 = DEFAULT, 0 = INTELIGENT Interface
	    4
	    5
	    6   !NMI
	    7   !RTY
	*/

	if (!BIT(data, 6))
		LOG("%s: PB = %02X, resetting the FD5 CPU\n", machine().describe_context(), data);

	m_cpu->set_input_line(INPUT_LINE_NMI, BIT(data, 6) ? CLEAR_LINE : ASSERT_LINE);
}

// port C
u8 m5_fd5_device::pc_r()
{
	/*
	    bit     description

	    0       CMD/STATUS
	    1       DTO
	    2       !RFD
	    3       ?
	    4       STB
	    5       IBF
	    6       !ACK
	    7       !OBF
	*/

	return
		bitswap<3>(m_com, 0, 2, 1) |    // FD5 bit 1 -> M5 bit 0, FD5 bit 2 -> M5 bit 1, FD5 bit 0 -> M5 bit 2
		(BIT(m_com, 3) << 4) |          // FD5 bit 3 -> M5 bit 4
		(BIT(m_com, 4) << 6);           // FD5 bit 4 -> M5 bit 6
}


//**************************************************************************
//  FD-5 side
//**************************************************************************

// 0x10
u8 m5_fd5_device::data_r()
{
	if (!machine().side_effects_disabled())
	{
		ppi().pc6_w(0); // ACK
		ppi().pc6_w(1);
	}
	return m_data;
}

void m5_fd5_device::data_w(u8 data)
{
	m_data = data;
	ppi().pc4_w(0); // STB
	ppi().pc4_w(1);
}

// 0x30
u8 m5_fd5_device::com_r()
{
	/*
	    bit     description

	    0       DEVICE NUMBER, needs to be 0 and this is only if PB0-PB3=0
	    1       /RTY Sequence reset, needs to be 1
	    2       IBF
	    3       !OBF
	    4
	    5
	    6
	    7
	*/

	u8 const pc = ppi().read(2);
	u8 const pb = ppi().pb_r();
	u8 const dev = BIT(pb, 0) | BIT(pb, 1) | BIT(pb, 2) | BIT(pb, 3);
	u8 const rty = BIT(pb, 7) << 1;

	return BIT(pc, 7) << 3 | BIT(pc, 5) << 2 | rty | dev;
}

// 0x20
void m5_fd5_device::com_w(u8 data)
{
	/*
	    bit     description

	    0       PPI PC2/RFD
	    1       PPI PC0/CMD
	    2       PPI PC1/DTO
	    3       PPI PC4/STB
	    4       PPI PC5/ACK
	    5
	    6
	    7
	*/

	m_com = data;
}

// 0x40
void m5_fd5_device::ctrl_w(u8 data)
{
	// data aren't used at all, writing to this port just prolongs the time the motor is running
	floppy_image_device *const floppy = m_floppy->get_device();
	if (floppy && floppy->mon_r())
	{
		LOG("FD5 motor on\n");
		floppy->mon_w(0);
	}

	m_motor_timer->adjust(attotime::from_seconds(MOTOR_TIMEOUT));
}

TIMER_CALLBACK_MEMBER(m5_fd5_device::motor_timeout)
{
	LOG("FD5 motor off\n");
	if (floppy_image_device *const floppy = m_floppy->get_device())
		floppy->mon_w(1);
}

// 0x50
void m5_fd5_device::tc_w(u8 data)
{
	LOG("TC pulse\n");
	m_fdc->tc_w(true);
	m_fdc->tc_w(false);
}
