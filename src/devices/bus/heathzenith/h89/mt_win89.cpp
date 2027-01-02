// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  Micronics Technology WIN89

  A parallel port and hard drive interface in a left slot, with its own
  system ROM. The user moved the system ROM from the CPU board to the card;
  the card's ROM is selected at power on, and the software can switch to
  the other one.

  The hard drive interface is an 8-bit ISA slot for a PC/XT hard drive
  controller at its standard address (0x320 - 0x323). Only the data lines, A0,
  A1, the I/O strobes and reset reach the slot; the other address lines are
  hard wired, and there is no DMA or interrupt, so the software polls the
  status port and moves the data itself.

  The WIN89 came with a controller, an Everex EV-390, which was considered
  compatible with the Western Digital WD1002-WX2. The June 1989 catalogue also
  lists the WIN89i, without a drive or controller, for use with an ST-225 and
  an unspecified Western Digital controller.

  The software expects a Seagate ST-225 (615 cylinders, 4 heads, 17 sectors of
  512 bytes) as the first drive:
    chdman createhd -o win89.chd -chs 615,4,17 -ss 512

  I/O ports
    0x10 - 0x17  8255 printer port (A2 is not decoded, so 0x14 - 0x17 mirror 0x10 - 0x13)
    0x20 - 0x27  hard drive controller
      0x20  data
      0x21  status (read), controller reset (write)
      0x22  drive configuration (read), controller select (write)
      0x23  DMA and interrupt enable (write)
      0x24  reset line of the slot
      0x25  system ROM select, bit 0: 0 = card ROM, 1 = original ROM

  The controller's I/O strobes are active for all of 0x20 - 0x27 and A2 doesn't
  reach the slot, so an access to 0x24 - 0x27 also reaches the controller, as
  0x20 - 0x23. Selecting a system ROM resets the controller that way. The
  strobes for 0x24 and 0x25 don't depend on the direction either: a read of
  0x25 latches bit 0 of the controller's status.

  The manual says a write to 0x14 - 0x17 resets the 8255, but the schematic
  has its RESET pin tied to ground.

  The 8255 drives a Centronics printer through a 34 pin header, with no
  buffers between them
    PA0 - PA7  data
    PC0        data strobe
    PC1        input prime
    PC4        paper empty (the manual lists it as not used)
    PC5        busy, the only status the supplied BIOS code reads
    PC6        not connected to the printer
    PC7        fault

  TODO
    - the Everex controller, no ROM dump is known

****************************************************************************/

#include "emu.h"

#include "mt_win89.h"

#include "bus/centronics/ctronics.h"
#include "bus/isa/isa.h"
#include "bus/isa/wd1002s_wx2.h"
#include "machine/buffer.h"
#include "machine/i8255.h"
#include "machine/output_latch.h"


namespace {

class mt_win89_device : public device_t, public device_h89bus_left_card_interface
{
public:
	mt_win89_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// device_h89bus_left_card_interface implementation
	virtual u8 *sys_rom() override ATTR_COLD;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	// the slot's address lines above A1 are hard wired to this address
	static constexpr offs_t CONTROLLER_BASE = 0x320;

	u8 controller_r(offs_t offset);
	void controller_w(offs_t offset, u8 data);
	void control_strobe(offs_t offset, u8 data);

	required_region_ptr<u8> m_sys_rom;
	required_device<i8255_device> m_par;
	required_device<centronics_device> m_centronics;
	required_device<output_latch_device> m_cent_data_out;
	required_device<input_buffer_device> m_cent_status_in;
	required_device<isa8_device> m_isa_bus;
	required_device<isa8_slot_device> m_isa_slot;

	bool m_original_rom;
};


void controllers(device_slot_interface &device)
{
	device.option_add("wd1002s_wx2", ISA8_WD1002S_WX2);
}


mt_win89_device::mt_win89_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, H89BUS_MT_WIN89, tag, owner, clock),
	device_h89bus_left_card_interface(mconfig, *this),
	m_sys_rom(*this, "sys_rom"),
	m_par(*this, "parallel_port"),
	m_centronics(*this, "centronics"),
	m_cent_data_out(*this, "cent_data_out"),
	m_cent_status_in(*this, "cent_status_in"),
	m_isa_bus(*this, "isabus"),
	m_isa_slot(*this, "isa")
{
}

u8 *mt_win89_device::sys_rom()
{
	return &m_sys_rom[0];
}

u8 mt_win89_device::controller_r(offs_t offset)
{
	u8 const data = m_isa_bus->io_r(CONTROLLER_BASE + (offset & 0x03));

	if (!machine().side_effects_disabled())
	{
		control_strobe(offset, data);
	}

	return data;
}

void mt_win89_device::controller_w(offs_t offset, u8 data)
{
	m_isa_bus->io_w(CONTROLLER_BASE + (offset & 0x03), data);

	control_strobe(offset, data);
}

// strobes the card decodes for itself, for a read or a write
void mt_win89_device::control_strobe(offs_t offset, u8 data)
{
	switch (offset)
	{
	case 0x04:
		m_isa_slot->reset();
		break;

	case 0x05:
		m_original_rom = BIT(data, 0);
		select_card_sys_rom(!m_original_rom);
		break;
	}
}

void mt_win89_device::device_start()
{
	// the left slots have no reset line, so only power on selects the card's ROM
	m_original_rom = false;

	save_item(NAME(m_original_rom));

	h89bus().install_io_device(0x10, 0x17,
			read8sm_delegate(*m_par, FUNC(i8255_device::read)),
			write8sm_delegate(*m_par, FUNC(i8255_device::write)));
	h89bus().install_io_device(0x20, 0x27,
			read8sm_delegate(*this, FUNC(mt_win89_device::controller_r)),
			write8sm_delegate(*this, FUNC(mt_win89_device::controller_w)));

	// nothing drives the data lines of an empty slot
	m_isa_bus->space(isa8_device::AS_ISA_IO).unmap_value_high();
}

void mt_win89_device::device_reset()
{
	// the memory map is built after the cards start
	select_card_sys_rom(!m_original_rom);
}

void mt_win89_device::device_add_mconfig(machine_config &config)
{
	I8255(config, m_par);
	m_par->out_pa_callback().set(m_cent_data_out, FUNC(output_latch_device::write));
	m_par->out_pc_callback().set(m_centronics, FUNC(centronics_device::write_strobe)).bit(0);
	m_par->out_pc_callback().append(m_centronics, FUNC(centronics_device::write_init)).bit(1);
	m_par->in_pc_callback().set(m_cent_status_in, FUNC(input_buffer_device::read));

	OUTPUT_LATCH(config, m_cent_data_out);
	INPUT_BUFFER(config, m_cent_status_in);

	CENTRONICS(config, m_centronics, centronics_devices, "printer");
	m_centronics->set_output_latch(*m_cent_data_out);
	m_centronics->perror_handler().set(m_cent_status_in, FUNC(input_buffer_device::write_bit4));
	m_centronics->busy_handler().set(m_cent_status_in, FUNC(input_buffer_device::write_bit5));
	m_centronics->fault_handler().set(m_cent_status_in, FUNC(input_buffer_device::write_bit7));

	ISA8(config, m_isa_bus);
	m_isa_bus->set_custom_spaces();

	ISA8_SLOT(config, m_isa_slot, 0, m_isa_bus, controllers, "wd1002s_wx2", false);
}

ROM_START(mt_win89)
	ROM_REGION(0x1000, "sys_rom", 0)
	// board has no IC numbers
	ROM_LOAD("2732_win89_2_3.bin", 0x0000, 0x1000, CRC(c54c0b3d) SHA1(f354d494794b0281b9cc074ce46362d3cd065350))
ROM_END

const tiny_rom_entry *mt_win89_device::device_rom_region() const
{
	return ROM_NAME(mt_win89);
}

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(H89BUS_MT_WIN89, device_h89bus_left_card_interface, mt_win89_device, "h89_mt_win89", "Micronics Technology WIN89")
