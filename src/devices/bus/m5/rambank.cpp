// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Ales Dlabac
/***********************************************************************************************************

    M5 carts with banked RAM (homebrew 64KB memory expansions)

    Each cart maps itself on the bus with its own views and banks, and only where it can answer:
    when a mode leaves an area to the rest of the system (monitor ROM, another cart in an expansion)
    the corresponding view is disabled, so that what is below shows through.

    TODO:
    - 64KBI: with no ROM cart below, mode 0 leaves 0x2000-0x6fff unmapped (the old driver showed
      the cart RAM there)
    - 64KBF: in mode 6 (another ROM cart replacing BASIC-F) the writes to 0x0000-0x6fff, which
      should go to the cart RAM, are not emulated
    - 64KRX: ramdisk, windows ROM version with cpm & ramdisk support (Stuchlik S.E.I. version)

 ***********************************************************************************************************/
/*

Controlling (paging) of homebrew 64KB RAM carts
================================================

Used ports:
EM-64, 64KBI:   OUT 6CH,00H - enables ROM
                OUT 6CH,01H - enables RAM
64KBF:          OUT 30H,00000xxxB   - enables RAM or ROM, see below
64KRD, 64KRX:   OUT 7FH,00000000B   - enables RAM
                OUT 7FH,11111111B   - enables ROM
                OUT 7FH,xxxxxxxxB   - enables RAM and ROM, see below

===========================================================================================================================

RAM/ROM modes of EM-64/64KBI cart
------------------------------------------
mode 0: 0x0000-0x6fff ROM 0x7000-0xffff RAM (it is possible to limit actual ROM size by DIP switch only to 32kb)
mode 1: 0x0000-0xffff RAM

===========================================================================================================================

RAM/ROM modes of 64KBF version 2C cart
------------------------------------------
Memory paging is done by using "OUT &30,mod".

MODE    READ                            WRITE
----------------------------------------------------------------------
 00 8 KB MON + 20 KB BF + 36 KB RAM     28 KB DIS + 36 KB RAM
 01 64 KB RAM                           64 KB RAM
 02 8 KB MON + 56 KB RAM                64 KB RAM
 03 64 KB RAM                           28 KB DIS + 36 KB RAM
 04 64 KB RAM                           16 KB DIS + 48 KB RAM
 05 8 KB MON + 20 KB BF + 36 KB RAM     64 KB RAM
 06 8 KB MON + 20 KB DIS + 36 KB RAM    64 KB RAM
 07 64 KB DIS                           64 KB DIS

Version LZR ( 2C )
================

+------------+
|////////////|  READ ONLY AREA
+------------+
|\\\\\\\\\\\\|  WRITE ONLY AREA
+------------+
|XXXXXXXXXXXX|  R&W AREA
+------------+
|            |  DISABLED R&W
+------------+

      0   0   0   1   1   2   2   2   3   3   4   4   4   5   5   6   6
kB    0   4   8   2   6   0   4   8   2   6   0   4   8   2   6   0   4
      +-------+-------------------+
ROM   |MONITOR|      BASIC-F      |
      +-------+-------+-------+---+---+-------+-------+-------+-------+
RAM   |       |       |       |       |       |       |       |       |
      +-------+-------+-------+-------+-------+-------+-------+-------+
CART  |       |       |       |       |       |       |       |       |
      +-------+-------+-------+-------+-------+-------+-------+-------+


Mode
    +-------+-------------------+
    |///////|///////////////////|
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M0  |       |       |       |   |XXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |       |                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M1  |XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |///////|                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M2  |\\\\\\\|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |       |                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M3  |///////|///////|///////|///|XXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |       |                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M4  |///////|///////|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |///////|///////////////////|
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M5  |\\\\\\\|\\\\\\\|\\\\\\\|\\\|XXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+-------+-------+-------+-------+-------+

    +-------+-------------------+
    |///////|                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M6  |\\\\\\\|\\\\\\\|\\\\\\\|\\\|XXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +-------+-------+-------+---+---+-------+-------+-------+-------+
            |///////|///////|///|
            +-------+-------+---+

    +-------+-------------------+
    |       |                   |
    +-------+-------+-------+---+---+-------+-------+-------+-------+
M7  |       |       |       |       |       |       |       |       |
    +-------+-------+-------+-------+-------+-------+-------+-------+
    |XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|XXXXXXX|
    +---------------------------------------------------------------+

===========================================================================================================

Memory map of ROM and RAM in configuration SORD M5 + 64 KRX memory cart
-----------------------------------------------------------------------

         cart     inside Sord   inside Sord     cart        cart
FFFF +----------+ +----------+ +----------+ +----------+ +----------+
     |          |                           |          | |          |
     |          |                           | EPROM 16K| | EPROM 16K|
     |          |                           |        5 | |        7 |
C000 |   DRAM   |                           +----------+ +----------+
     |          |                           |          | |          |
     |          |                           | EPROM 16K| | EPROM 16K|
     |          |                           |        4 | |        6 |
7FFF +----------+ +----------+              +----------+ +----------+
                  |   SRAM   |
7000 +----------+ +----------+
     |          |
6000 |          |                           +----------+
     |          |                           |          |
5000 |          |                           | EPROM 8K |
     |          |                           |        3 |
4000 |          |              +----------+ +----------+
     |          |              |          |
3000 |   DRAM   |              | EPROM 8K |
     |          |              |        2 |
2000 |          |              +----------+
     |          |              |          |
1000 |          |              | EPROM 8K |
     |          |              |        1 |
0000 +----------+ +----------+ +----------+ +----------+ +----------+

1 - MONITOR ROM
2 - WINDOWS + BASIC-F 3rd part
3 - BASIC-I
4 - 2nd part of BASIC-F + 1st part of BASIC-F
5 - 1st part of BASIC-G + 2nd part of BASIC-G
6 - 1st part of MSX 1.C
7 - 2nd part of MSX 1.C

Note: position 3 could be replaced with SRAM 8KB with battery power backup!

Upon powering up either SRAM + 1,2,3,4,5 or SRAM + 1,2,3,6,7 are selected.
Switching between 4,5 and 6,7 is provided by hw switch, selecting ROM/RAM mode happens
using OUT (7FH),A, where each bit of A means 8KB memory chunk ( state: 0=RAM,
1=ROM, bit: 0=1, 1=2, 2=3, 3=always SRAM, 4=4, 5=5, 6=6, 7=7 ).


*/


#include "emu.h"
#include "rambank.h"

#define VERBOSE (0)
#include "logmacro.h"


//-------------------------------------------------
//  GLOBAL VARIABLES
//-------------------------------------------------

DEFINE_DEVICE_TYPE(M5_ROM_64KBI, m5_64kbi_device, "m5_64kbi", "M5 EM-64 / 64KBI RAM Expansion Cart")
DEFINE_DEVICE_TYPE(M5_ROM_64KBF, m5_64kbf_device, "m5_64kbf", "M5 64KBF RAM Expansion Cart")
DEFINE_DEVICE_TYPE(M5_ROM_64KRX, m5_64krx_device, "m5_64krx", "M5 64KRX RAM Expansion Cart")


//-------------------------------------------------
//  m5_rambank_device
//-------------------------------------------------

m5_rambank_device::m5_rambank_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_m5_cart_interface(mconfig, *this)
	, m_cart_ram(*this, "ram", 0x10000, ENDIANNESS_LITTLE)
	, m_ram_mode(0)
	, m_installed(false)
{
}

void m5_rambank_device::device_start()
{
	save_item(NAME(m_ram_mode));
}

//-------------------------------------------------
//  initialize_cartridge - map the card once its
//  contents are loaded (or at the first reset, if
//  no media was given)
//-------------------------------------------------

std::error_condition m5_rambank_device::initialize_cartridge(std::string &message)
{
	if (!m_installed && page() && io_space())
	{
		install_memory(*page(), *io_space());
		m_installed = true;
	}
	return std::error_condition();
}

void m5_rambank_device::device_reset()
{
	std::string message;
	initialize_cartridge(message);

	if (m_installed)
		reset_mode();
}


//**************************************************************************
//  64KBI (EM-64): OUT 6CH,00H enables ROM, OUT 6CH,01H enables RAM
//**************************************************************************

static INPUT_PORTS_START( m5_64kbi )
	PORT_START("DSW")
	PORT_DIPNAME(0x01, 0x00, "Autostart from tape") // pages out the cart and starts loading from tape
	PORT_DIPSETTING(   0x00, DEF_STR( Off ))
	PORT_DIPSETTING(   0x01, DEF_STR( On ))
	PORT_DIPNAME(0x02, 0x00, "32KB only (EM-5 compatible)")
	PORT_DIPSETTING(   0x00, DEF_STR( Off ))
	PORT_DIPSETTING(   0x02, DEF_STR( On ))
INPUT_PORTS_END

m5_64kbi_device::m5_64kbi_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_rambank_device(mconfig, M5_ROM_64KBI, tag, owner, clock)
	, m_dsw(*this, "DSW")
	, m_mon_view(*this, "mon")
	, m_low_view(*this, "low")
{
}

ioport_constructor m5_64kbi_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( m5_64kbi );
}

void m5_64kbi_device::install_memory(memory_view::memory_view_entry &page, address_space &io)
{
	// RAM in place of the monitor and of the ROM carts, when selected
	page.install_view(0x0000, 0x1fff, m_mon_view);
	m_mon_view[0].install_ram(0x0000, 0x1fff, &m_cart_ram[0x0000]);
	page.install_view(0x2000, 0x6fff, m_low_view);
	m_low_view[0].install_ram(0x2000, 0x6fff, &m_cart_ram[0x2000]);

	// upper 32KB, always RAM
	page.install_ram(0x8000, 0xffff, &m_cart_ram[0x8000]);

	io.install_readwrite_handler(0x6c, 0x6c, read8smo_delegate(*this, FUNC(m5_64kbi_device::mode_r)), write8smo_delegate(*this, FUNC(m5_64kbi_device::mode_w)));
}

void m5_64kbi_device::reset_mode()
{
	m_ram_mode = 0;
	update_map();
}

void m5_64kbi_device::update_map()
{
	if (!m_installed)
		return;

	bool const autostart = BIT(m_dsw->read(), 0);
	bool const ram32k_only = BIT(m_dsw->read(), 1);

	if (m_ram_mode && !ram32k_only)
	{
		// mode 1: 64KB of RAM
		m_mon_view.select(0);
		m_low_view.select(0);
	}
	else
	{
		// mode 0: monitor and ROM carts, unless the cart is paged out for tape autostart
		m_mon_view.disable();
		if (autostart && !ram32k_only)
			m_low_view.select(0);
		else
			m_low_view.disable();
	}
}

u8 m5_64kbi_device::mode_r()
{
	return BIT(m_ram_mode, 0);
}

void m5_64kbi_device::mode_w(u8 data)
{
	if (m_ram_mode == BIT(data, 0))
		return;

	m_ram_mode = BIT(data, 0);
	update_map();

	LOG("%s: ROM %s\n", machine().describe_context(), m_ram_mode ? "disabled" : "enabled");
}


//**************************************************************************
//  64KBF: OUT 30H,mode (see the table above)
//**************************************************************************

m5_64kbf_device::m5_64kbf_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_rambank_device(mconfig, M5_ROM_64KBF, tag, owner, clock)
	, m_low_view(*this, "low")
	, m_high_view(*this, "high")
{
}

std::error_condition m5_64kbf_device::initialize_cartridge(std::string &message)
{
	if (m_rom_size > 0x5000)
	{
		message = "Unsupported ROM size for the 64KBF cart (BASIC-F, 20KB)";
		return image_error::INVALIDLENGTH;
	}
	return m5_rambank_device::initialize_cartridge(message);
}

void m5_64kbf_device::install_memory(memory_view::memory_view_entry &page, address_space &io)
{
	u8 *const ram = &m_cart_ram[0];
	u8 *const mon = monitor();

	// 0x0000-0x6fff: one view entry per mode (modes 6 and 7 leave the area to the rest of the bus)
	page.install_view(0x0000, 0x6fff, m_low_view);
	auto rom_read = [&] (memory_view::memory_view_entry &e)
	{
		if (mon)
			e.install_rom(0x0000, 0x1fff, mon);
		if (m_rom_size)
			e.install_rom(0x2000, std::min<offs_t>(0x2000 + m_rom_size - 1, 0x6fff), m_rom);
	};

	// mode 0: MON + BASIC-F, writes disabled
	rom_read(m_low_view[0]);
	m_low_view[0].nop_write(0x0000, 0x6fff);
	// mode 1: RAM
	m_low_view[1].install_ram(0x0000, 0x6fff, ram);
	// mode 2: MON + RAM, writes to RAM
	if (mon)
		m_low_view[2].install_rom(0x0000, 0x1fff, mon);
	m_low_view[2].install_writeonly(0x0000, 0x1fff, ram);
	m_low_view[2].install_ram(0x2000, 0x6fff, ram + 0x2000);
	// mode 3: RAM, writes disabled
	m_low_view[3].install_rom(0x0000, 0x6fff, ram);
	m_low_view[3].nop_write(0x0000, 0x6fff);
	// mode 4: RAM, writes disabled below 0x4000
	m_low_view[4].install_rom(0x0000, 0x3fff, ram);
	m_low_view[4].nop_write(0x0000, 0x3fff);
	m_low_view[4].install_ram(0x4000, 0x6fff, ram + 0x4000);
	// mode 5: MON + BASIC-F, writes to RAM
	rom_read(m_low_view[5]);
	m_low_view[5].install_writeonly(0x0000, 0x6fff, ram);

	// 0x8000-0xffff: RAM, unless mode 7 leaves the whole space to other hardware
	page.install_view(0x8000, 0xffff, m_high_view);
	m_high_view[0].install_ram(0x8000, 0xffff, ram + 0x8000);

	io.install_write_handler(0x30, 0x30, 0, 0x08, 0, write8smo_delegate(*this, FUNC(m5_64kbf_device::mode_w)));
}

void m5_64kbf_device::reset_mode()
{
	m_ram_mode = 0;
	update_map();
}

void m5_64kbf_device::update_map()
{
	if (!m_installed)
		return;

	if (m_ram_mode < 6)
		m_low_view.select(m_ram_mode);
	else
		m_low_view.disable();

	if (m_ram_mode < 7)
		m_high_view.select(0);
	else
		m_high_view.disable();
}

void m5_64kbf_device::mode_w(u8 data)
{
	data &= 0x07;
	if (m_ram_mode == data)
		return;

	m_ram_mode = data;
	update_map();

	LOG("%s: RAM mode set to %d\n", machine().describe_context(), m_ram_mode);
}


//**************************************************************************
//  64KRX: OUT 7FH,mode, one bit per 8KB chunk (0 = RAM, 1 = ROM)
//**************************************************************************

static INPUT_PORTS_START( m5_64krx )
	PORT_START("DSW")
	PORT_DIPNAME(0x01, 0x01, "ROM set") // BASIC and MSX ROMs share the same address area
	PORT_DIPSETTING(   0x00, "MSX")
	PORT_DIPSETTING(   0x01, "BASIC-G/F")
INPUT_PORTS_END

namespace {

// address ranges of the six banks
constexpr offs_t KRX_START[6] = { 0x0000, 0x2000, 0x4000, 0x6000, 0x8000, 0xc000 };
constexpr offs_t KRX_END[6]   = { 0x1fff, 0x3fff, 0x5fff, 0x6fff, 0xbfff, 0xffff };

} // anonymous namespace

m5_64krx_device::m5_64krx_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_rambank_device(mconfig, M5_ROM_64KRX, tag, owner, clock)
	, m_dsw(*this, "DSW")
	, m_bank(*this, "bank%u", 0U)
{
}

void m5_64krx_device::device_start()
{
	m5_rambank_device::device_start();

	// for the ROM chunks missing from the image (none, with the software list item)
	m_blank = std::make_unique<u8 []>(0x4000);
	std::fill_n(&m_blank[0], 0x4000, 0xff);
}

std::error_condition m5_64krx_device::initialize_cartridge(std::string &message)
{
	if (m_rom_size && (m_rom_size != 0x16000))
	{
		message = "Unsupported ROM size for the 64KRX cart (expected 88KB)";
		return image_error::INVALIDLENGTH;
	}
	return m5_rambank_device::initialize_cartridge(message);
}

ioport_constructor m5_64krx_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( m5_64krx );
}

void m5_64krx_device::install_memory(memory_view::memory_view_entry &page, address_space &io)
{
	auto rom = [this] (offs_t offset, offs_t length) { return (m_rom && (offset + length <= m_rom_size)) ? (m_rom + offset) : &m_blank[0]; };

	for (int i = 0; i < 6; i++)
	{
		// whatever is selected for reading, writes always go to RAM
		page.install_read_bank(KRX_START[i], KRX_END[i], m_bank[i]);
		page.install_writeonly(KRX_START[i], KRX_END[i], &m_cart_ram[KRX_START[i]]);
		m_bank[i]->configure_entry(0, &m_cart_ram[KRX_START[i]]);
	}

	// ROM entries: monitor, windows + BASIC-F 3rd part, BASIC-I, (unused), BASIC-F, BASIC-G
	m_bank[0]->configure_entry(1, monitor() ? monitor() : &m_blank[0]);
	m_bank[1]->configure_entry(1, rom(0x0000, 0x2000));
	m_bank[2]->configure_entry(1, rom(0x2000, 0x2000));
	m_bank[3]->configure_entry(1, rom(0x4000, 0x1000));
	m_bank[4]->configure_entry(1, rom(0x6000, 0x4000));
	m_bank[5]->configure_entry(1, rom(0xa000, 0x4000));

	// MSX ROM, in place of BASIC-F and BASIC-G
	m_bank[4]->configure_entry(2, rom(0xe000, 0x4000));
	m_bank[5]->configure_entry(2, rom(0x12000, 0x4000));

	io.install_write_handler(0x7f, 0x7f, write8smo_delegate(*this, FUNC(m5_64krx_device::mode_w)));
}

void m5_64krx_device::reset_mode()
{
	// at power up, SRAM + 1,2,3,4,5 (BASIC) or SRAM + 1,2,3,6,7 (MSX) are selected
	m_ram_mode = BIT(m_dsw->read(), 0) ? 0x37 : 0xc7;
	update_map();
}

void m5_64krx_device::update_map()
{
	if (!m_installed)
		return;

	m_bank[0]->set_entry(BIT(m_ram_mode, 0));
	m_bank[1]->set_entry(BIT(m_ram_mode, 1));
	m_bank[2]->set_entry(BIT(m_ram_mode, 2));
	m_bank[3]->set_entry(0); // always SRAM

	if (BIT(m_dsw->read(), 0))
	{
		m_bank[4]->set_entry(BIT(m_ram_mode, 4));
		m_bank[5]->set_entry(BIT(m_ram_mode, 5));
	}
	else
	{
		m_bank[4]->set_entry(BIT(m_ram_mode, 6) ? 2 : 0);
		m_bank[5]->set_entry(BIT(m_ram_mode, 7) ? 2 : 0);
	}
}

void m5_64krx_device::mode_w(u8 data)
{
	if (m_ram_mode == data)
		return;

	m_ram_mode = data;
	update_map();

	LOG("%s: RAM mode set to %02x\n", machine().describe_context(), m_ram_mode);
}
