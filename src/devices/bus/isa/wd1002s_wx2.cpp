// license:BSD-3-Clause
// copyright-holders:Mark Garlanger, Curt Coder
/***************************************************************************

  Western Digital WD1002S-WX2 Winchester Disk Controller

  An 8-bit PC/XT controller for two ST-506/412 (MFM) drives. The WD1002S-WX2
  is the half height version of the WD1002-WX2, the WD1002S-WX2A is a later
  full height one.

  Main parts
    WD11C00-17  host interface
    WD1015      buffer manager, a masked 8049
    WD1010A-05  Winchester disk controller
    WD10C20     data separator
    2K x 8 RAM  sector buffer
    10 MHz crystal

  The BIOS ROM is at U14, or at U10 on other versions of the board.

  SW1 is a block of eight jumpers, an installed one reads as 0. Jumpers 1 and 2
  select the BIOS's drive table for drive 1, jumpers 3 and 4 for drive 0. With
  62-000094-031 it is the other way round.

              62-000042-013      62-000094-031      same, jumper 5 installed
    Table   cylinders  heads   cylinders  heads   cylinders  heads
      0        612       4        612       4        981       5
      1        310       4        306       4        987       7
      2        612       8        615       2        612       4
      3        615       4        615       4        615       4

  Only 62-000094-031 uses the other jumpers
    5  turns off Auto-Config, which takes the drive's parameters from its first
       sector if the format program stored them there
    6  26 sectors per track, for RLL controllers
    7  IRQ2, together with W7
    8  AT, enables the DMA controller's cascade channel
  The OEM manual has jumper 5 as the interrupt select (IRQ5 or IRQ2) with the
  62-000042 BIOSes, but 62-000042-013 only looks at jumpers 1 to 4.

  The WD1015 is high level emulated, there is no dump of either version used
  on this board (WD1015-14 and WD1015-24).

  References
    WD1002S-WX2 Winchester Disk Controller OEM Manual
    WD1002S-WX2 Winchester Disk Controller User's Guide (Auto-Config)

  TODO
    - jumpers W3 (BIOS disable), W4 (I/O ports 0x324 - 0x327) and W7 (IRQ2)
    - SW1 jumpers 6 - 8
    - the status port's request bit stays set while the disk is read or written,
      it should only be set when a byte can be transferred
    - a transfer that runs past the end of the drive is rejected before it starts,
      it should transfer the sectors up to the end and then fail with error 21 and
      the address of the failing sector
    - after VERIFY SECTORS without an error, the sense data should have the
      address one sector beyond the last track checked
    - READ LONG and WRITE LONG, they are rejected as invalid commands
    - FORMAT BAD TRACK doesn't mark the track, reading it should fail with error 19
    - the drive diagnostic only checks that there is a drive, it should also seek
      to each track and read its first sector

****************************************************************************/

#include "emu.h"

#include "wd1002s_wx2.h"

#include "imagedev/harddriv.h"
#include "machine/wd1010.h"
#include "machine/wd1015.h"
#include "machine/wd11c00_17.h"


namespace {

class isa8_wd1002s_wx2_device : public device_t, public device_isa8_card_interface
{
public:
	isa8_wd1002s_wx2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

	// device_isa8_card_interface implementation
	virtual u8 dack_r(int line) override;
	virtual void dack_w(int line, u8 data) override;

private:
	u8 host_r(offs_t offset);

	std::error_condition load_hd(device_image_interface &image);

	void irq5_w(int state) { m_isa->irq5_w(state); }
	void drq3_w(int state) { m_isa->drq3_w(state); }

	required_device<wd11c00_17_device> m_host;
	required_device<wd1015_14_device> m_mcu;
	required_device<wd1010_device> m_hdc;
	required_ioport m_sw1;
};


isa8_wd1002s_wx2_device::isa8_wd1002s_wx2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, ISA8_WD1002S_WX2, tag, owner, clock),
	device_isa8_card_interface(mconfig, *this),
	m_host(*this, "host"),
	m_mcu(*this, "mcu"),
	m_hdc(*this, "hdc"),
	m_sw1(*this, "SW1")
{
}

u8 isa8_wd1002s_wx2_device::host_r(offs_t offset)
{
	u8 data = m_host->io_r(offset);

	// status bits 6 and 7 are not used (OEM manual, table 5-3). They are assumed to be
	// undriven and read as 1, some of the Micronics WIN89's software relies on that.
	if (offset == 1)
		data |= 0xc0;

	return data;
}

std::error_condition isa8_wd1002s_wx2_device::load_hd(device_image_interface &image)
{
	// the board only does 512 bytes per sector
	u32 const sectorbytes = downcast<harddisk_image_device &>(image).get_info().sectorbytes;
	if (sectorbytes != 512)
	{
		osd_printf_error("%s: the image has %u bytes per sector, this controller needs 512\n", image.device().tag(), sectorbytes);
		return image_error::UNSUPPORTED;
	}

	return std::error_condition();
}

u8 isa8_wd1002s_wx2_device::dack_r(int line)
{
	return m_host->dack_r();
}

void isa8_wd1002s_wx2_device::dack_w(int line, u8 data)
{
	m_host->dack_w(data);
}

void isa8_wd1002s_wx2_device::device_start()
{
	set_isa_device();

	m_isa->install_rom(this, 0xc8000, 0xc9fff, "bios");
	m_isa->install_device(0x0320, 0x0323,
			read8sm_delegate(*this, FUNC(isa8_wd1002s_wx2_device::host_r)),
			write8sm_delegate(*m_host, FUNC(wd11c00_17_device::io_w)));
	m_isa->set_dma_channel(3, this, false);
}

void isa8_wd1002s_wx2_device::device_add_mconfig(machine_config &config)
{
	WD11C00_17(config, m_host, 10_MHz_XTAL / 2);
	m_host->out_irq5_callback().set(FUNC(isa8_wd1002s_wx2_device::irq5_w));
	m_host->out_drq3_callback().set(FUNC(isa8_wd1002s_wx2_device::drq3_w));
	m_host->out_mr_callback().set(m_mcu, FUNC(wd1015_device::mr_w));
	m_host->out_mr_callback().append(m_hdc, FUNC(wd1010_device::mr_w));
	m_host->out_busy_callback().set(m_mcu, FUNC(wd1015_device::busy_w));
	m_host->in_rd322_callback().set_ioport(m_sw1);
	m_host->in_ramcs_callback().set(m_mcu, FUNC(wd1015_device::ram_r));
	m_host->out_ramwr_callback().set(m_mcu, FUNC(wd1015_device::ram_w));

	WD1010(config, m_hdc, 10_MHz_XTAL / 2);
	m_hdc->out_intrq_callback().set(m_mcu, FUNC(wd1015_device::hdc_intrq_w));
	m_hdc->in_data_callback().set(m_mcu, FUNC(wd1015_device::hdc_data_r));
	m_hdc->out_data_callback().set(m_mcu, FUNC(wd1015_device::hdc_data_w));

	HARDDISK(config, "hdc:0", "st_hdd").set_device_load(FUNC(isa8_wd1002s_wx2_device::load_hd));
	HARDDISK(config, "hdc:1", "st_hdd").set_device_load(FUNC(isa8_wd1002s_wx2_device::load_hd));

	WD1015_14(config, m_mcu);
	m_mcu->set_host(*m_host);
	m_mcu->set_hdc(*m_hdc);
}

INPUT_PORTS_START(wd1002s_wx2)
	PORT_START("SW1")
	PORT_CONFNAME(0x03, 0x03, "Drive 1 BIOS Table, 1986 BIOS: Drive 0 (SW1 1-2)")
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x01, "1")
	PORT_CONFSETTING(   0x02, "2")
	PORT_CONFSETTING(   0x03, "3")
	PORT_CONFNAME(0x0c, 0x0c, "Drive 0 BIOS Table, 1986 BIOS: Drive 1 (SW1 3-4)")
	PORT_CONFSETTING(   0x00, "0")
	PORT_CONFSETTING(   0x04, "1")
	PORT_CONFSETTING(   0x08, "2")
	PORT_CONFSETTING(   0x0c, "3")
	PORT_CONFNAME(0x10, 0x10, "Auto-Config, 1986 BIOS (SW1 5)")
	PORT_CONFSETTING(   0x00, DEF_STR( No ))
	PORT_CONFSETTING(   0x10, DEF_STR( Yes ))
	PORT_BIT(0xe0, IP_ACTIVE_LOW, IPT_UNUSED) // SW1 6-8
INPUT_PORTS_END

ioport_constructor isa8_wd1002s_wx2_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(wd1002s_wx2);
}

ROM_START(wd1002s_wx2)
	ROM_REGION(0x2000, "bios", 0)
	ROM_DEFAULT_BIOS("1985")

	ROM_SYSTEM_BIOS(0, "1985", "62-000042-013 (02/07/85)")
	ROMX_LOAD("62-000042-013.u14", 0x0000, 0x2000, CRC(84346156) SHA1(ee228e3894f3d43d6a26895fe716f0bd73e246c3), ROM_BIOS(0))

	// from a WD1002S-WX2A
	ROM_SYSTEM_BIOS(1, "1986", "62-000094-031 (07/15/86)")
	ROMX_LOAD("62-000094-031.u14", 0x0000, 0x2000, CRC(2f799fbf) SHA1(60ad8da1032dc09998edb27388e7693c070566ae), ROM_BIOS(1))
ROM_END

const tiny_rom_entry *isa8_wd1002s_wx2_device::device_rom_region() const
{
	return ROM_NAME(wd1002s_wx2);
}

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(ISA8_WD1002S_WX2, device_isa8_card_interface, isa8_wd1002s_wx2_device, "wd1002s_wx2", "Western Digital WD1002S-WX2 Winchester Disk Controller")
