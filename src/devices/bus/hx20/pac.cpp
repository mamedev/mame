// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 microcassette/ROM cartridge interface (CN8)

**********************************************************************/

#include "emu.h"
#include "pac.h"

#include "mcass.h"
#include "romcart.h"


DEFINE_DEVICE_TYPE(HX20_PAC_SLOT, hx20_pac_slot_device, "hx20_pac", "Epson HX-20 microcassette/ROM cartridge interface")


hx20_pac_slot_device::hx20_pac_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_PAC_SLOT, tag, owner, clock),
	device_single_card_slot_interface<device_hx20_pac_interface>(mconfig, *this),
	m_write_si1(*this),
	m_card(nullptr)
{
}

void hx20_pac_slot_device::device_start()
{
	m_card = get_card_device();
}

void hx20_pac_slot_device::mo1_w(int state)
{
	if (m_card)
		m_card->mo1_w(state);
}

void hx20_pac_slot_device::mo2_w(int state)
{
	if (m_card)
		m_card->mo2_w(state);
}

void hx20_pac_slot_device::so1_w(int state)
{
	if (m_card)
		m_card->so1_w(state);
}

void hx20_pac_slot_device::sio2_w(int state)
{
	if (m_card)
		m_card->sio2_w(state);
}

void hx20_pac_slot_device::sio3_w(int state)
{
	if (m_card)
		m_card->sio3_w(state);
}

void hx20_pac_slot_device::sio4_w(int state)
{
	if (m_card)
		m_card->sio4_w(state);
}

int hx20_pac_slot_device::mi1_r() { return m_card ? m_card->mi1_r() : 0; }
int hx20_pac_slot_device::si1_r() { return m_card ? m_card->si1_r() : 1; }
int hx20_pac_slot_device::sio1_r() { return m_card ? m_card->sio1_r() : 0; }


device_hx20_pac_interface::device_hx20_pac_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "hx20pac")
{
	m_slot = dynamic_cast<hx20_pac_slot_device *>(device.owner());
}


void hx20_pac_cards(device_slot_interface &device)
{
	device.option_add("mcass", HX20_MCASS);
	device.option_add("romcart", HX20_ROMCART);
}
