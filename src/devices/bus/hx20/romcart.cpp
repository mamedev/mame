// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 ROM cartridge

    8K/16K/32K EPROM read sequentially through a 74HC393 address
    counter clocked by MO1 and a 74HC166 shift register (MO2 clock,
    MO1 shift/load) shifting out to MI1, MSB first.

**********************************************************************/

#include "emu.h"
#include "romcart.h"

#include "bus/generic/carts.h"


DEFINE_DEVICE_TYPE(HX20_ROMCART, hx20_romcart_device, "hx20_romcart", "Epson HX-20 ROM cartridge")


void hx20_romcart_device::device_add_mconfig(machine_config &config)
{
	GENERIC_CARTSLOT(config, m_rom, generic_plain_slot, "hx20_pac", "bin,rom");
	m_rom->set_device_load(FUNC(hx20_romcart_device::rom_load));
}


hx20_romcart_device::hx20_romcart_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_ROMCART, tag, owner, clock),
	device_hx20_pac_interface(mconfig, *this),
	m_rom(*this, "rom"),
	m_counter(0),
	m_sr(0),
	m_mo1(0),
	m_mo2(0),
	m_clear(0),
	m_srclr(0),
	m_power(0)
{
}


void hx20_romcart_device::device_start()
{
	save_item(NAME(m_counter));
	save_item(NAME(m_sr));
	save_item(NAME(m_mo1));
	save_item(NAME(m_mo2));
	save_item(NAME(m_clear));
	save_item(NAME(m_srclr));
	save_item(NAME(m_power));
}


DEVICE_IMAGE_LOAD_MEMBER(hx20_romcart_device::rom_load)
{
	uint32_t const size = m_rom->common_get_size("rom");

	if (size != 0x2000 && size != 0x4000 && size != 0x8000)
		return std::make_pair(image_error::INVALIDLENGTH, "Unsupported ROM size (must be 8K, 16K or 32K)");

	m_rom->rom_alloc(size, GENERIC_ROM8_WIDTH, ENDIANNESS_LITTLE);
	m_rom->common_load_rom(m_rom->get_rom_base(), size, "rom");

	return std::make_pair(std::error_condition(), std::string());
}


void hx20_romcart_device::mo1_w(int state)
{
	if (m_power && !m_clear && m_mo1 && !state)
		m_counter = (m_counter + 1) & 0x7fff;

	m_mo1 = state;
}


void hx20_romcart_device::mo2_w(int state)
{
	if (m_power && m_srclr && !m_mo2 && state)
	{
		if (m_mo1)
			m_sr <<= 1;
		else
			m_sr = m_rom->exists() ? m_rom->read_rom(m_counter & (m_rom->get_rom_size() - 1)) : 0xff;
	}

	m_mo2 = state;
}


void hx20_romcart_device::sio2_w(int state)
{
	m_clear = state;

	if (m_clear)
		m_counter = 0;
}


void hx20_romcart_device::sio3_w(int state)
{
	m_power = state;
}


void hx20_romcart_device::sio4_w(int state)
{
	m_srclr = state;

	if (!m_srclr)
		m_sr = 0;
}


int hx20_romcart_device::mi1_r()
{
	return m_power ? BIT(m_sr, 7) : 0;
}


int hx20_romcart_device::si1_r()
{
	return 0;
}


int hx20_romcart_device::sio1_r()
{
	return 0;
}
