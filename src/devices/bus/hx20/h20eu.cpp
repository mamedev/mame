// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson H20EU expansion unit

    16K battery backed RAM (8x 2K) at 4000-7fff, two 8K/16K ROM
    sockets (ROM 0 at 14B, ROM 1 at 13B), and a bank latch set by
    an access to 0030 and reset by an access to 0032. The unit pulls
    ROM E low to inhibit the HX-20 internal ROMs at 6000-ffff
    whenever it decodes an address.

    A cold start (CTRL+@) is required after changing SW2/J1/J2.

**********************************************************************/

#include "emu.h"
#include "h20eu.h"

#include "bus/generic/carts.h"


DEFINE_DEVICE_TYPE(HX20_H20EU, hx20_h20eu_device, "hx20_h20eu", "Epson H20EU expansion unit")


static INPUT_PORTS_START( h20eu )
	PORT_START("SW2")
	PORT_DIPNAME( 0x01, 0x00, "RAM 4000-7FFF" ) PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPNAME( 0x02, 0x02, "RAM 4000-5FFF" ) PORT_DIPLOCATION("SW2:2")
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPNAME( 0x04, 0x04, "ROM 1 outside RAM" ) PORT_DIPLOCATION("SW2:3")
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPNAME( 0x08, 0x00, "ROM 1 at A13 high" ) PORT_DIPLOCATION("SW2:4")
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )

	PORT_START("J")
	PORT_CONFNAME( 0x01, 0x01, "J1 (ROM 1)" )
	PORT_CONFSETTING(    0x00, "A: 4000-7FFF" )
	PORT_CONFSETTING(    0x01, "B: 8000-BFFF" )
	PORT_CONFNAME( 0x02, 0x02, "J2 (ROM 0)" )
	PORT_CONFSETTING(    0x00, "A: 16K" )
	PORT_CONFSETTING(    0x02, "B: 8K" )
INPUT_PORTS_END

ioport_constructor hx20_h20eu_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( h20eu );
}


void hx20_h20eu_device::device_add_mconfig(machine_config &config)
{
	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_0);

	GENERIC_SOCKET(config, m_rom[0], generic_plain_slot, "hx20_exp_rom", "bin,rom");
	m_rom[0]->set_device_load(FUNC(hx20_h20eu_device::rom0_load));
	GENERIC_SOCKET(config, m_rom[1], generic_plain_slot, "hx20_exp_rom", "bin,rom");
	m_rom[1]->set_device_load(FUNC(hx20_h20eu_device::rom1_load));
}


hx20_h20eu_device::hx20_h20eu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_H20EU, tag, owner, clock),
	device_hx20_expansion_interface(mconfig, *this),
	m_nvram(*this, "nvram"),
	m_rom(*this, { "14b", "13b" }),
	m_sw2(*this, "SW2"),
	m_jumpers(*this, "J"),
	m_ram(*this, "ram", 0x4000, ENDIANNESS_LITTLE),
	m_latch(0)
{
}


void hx20_h20eu_device::device_start()
{
	m_nvram->set_base(m_ram, m_ram.bytes());

	m_latch_tap = m_slot->space().install_readwrite_tap(0x0030, 0x0033, "h20eu_latch",
			[this] (offs_t offset, uint8_t &data, uint8_t mem_mask) { latch_w(offset); },
			[this] (offs_t offset, uint8_t &data, uint8_t mem_mask) { latch_w(offset); },
			&m_latch_tap);

	save_item(NAME(m_latch));
}


void hx20_h20eu_device::device_reset()
{
	m_latch = 0;
	m_slot->view().select(0);
}


std::pair<std::error_condition, std::string> hx20_h20eu_device::load_rom(generic_slot_device &slot)
{
	uint32_t size = slot.common_get_size("rom");

	if (size != 0x2000 && size != 0x4000)
		return std::make_pair(image_error::INVALIDLENGTH, "Unsupported ROM size (must be 8K or 16K)");

	slot.rom_alloc(size, GENERIC_ROM8_WIDTH, ENDIANNESS_LITTLE);
	slot.common_load_rom(slot.get_rom_base(), size, "rom");

	return std::make_pair(std::error_condition(), std::string());
}


uint8_t hx20_h20eu_device::rom_r(int socket, offs_t offset)
{
	if (!m_rom[socket]->exists())
		return m_slot->space().unmap();

	return m_rom[socket]->read_rom(offset & (m_rom[socket]->get_rom_size() - 1));
}


void hx20_h20eu_device::latch_w(offs_t offset)
{
	if (machine().side_effects_disabled())
		return;

	m_latch = BIT(~offset, 1);
	m_slot->view().select(m_latch);
}


void hx20_h20eu_device::install_memory()
{
	uint8_t const sw2 = m_sw2->read();
	uint8_t const j = m_jumpers->read();
	bool const sw[4] = { !BIT(sw2, 0), !BIT(sw2, 1), !BIT(sw2, 2), !BIT(sw2, 3) };
	bool const j1b = BIT(j, 0);
	bool const j2b = BIT(j, 1);

	for (offs_t start = 0x4000; start < 0xc000; start += 0x2000)
	{
		offs_t const end = start + 0x1fff;
		bool const a15 = BIT(start, 15);
		bool const a14 = BIT(start, 14);
		bool const a13 = BIT(start, 13);

		bool const ramen_sw12 = sw[0] ? false : sw[1] ? a13 : true;
		bool const rom1en = sw[3] ? a13 : sw[2] ? ramen_sw12 : true;
		bool const ramen = sw[0] ? false : sw[1] ? a13 : sw[2] ? rom1en : true;

		bool const ram = !a15 && a14 && !ramen;
		bool const rom1 = (j1b ? (a15 && !a14) : (!a15 && a14)) && rom1en;
		bool const rom0 = a15 && !a14 && (!j2b || !a13);

		for (int entry = 0; entry < 2; entry++)
		{
			memory_view::memory_view_entry &view = m_slot->view()[entry];

			if (entry && rom0)
				view.install_read_handler(start, end, read8sm_delegate(*this, [this, start] (offs_t offset) -> uint8_t { return rom_r(0, start + offset); }, "rom0_r"));
			else if (entry && rom1)
				view.install_read_handler(start, end, read8sm_delegate(*this, [this, start] (offs_t offset) -> uint8_t { return rom_r(1, start + offset); }, "rom1_r"));
			else if (ram)
				view.install_ram(start, end, &m_ram[start & 0x3fff]);
			else
				continue;

			if (entry && (rom0 || rom1))
				view.nop_write(start, end);
		}
	}
}
