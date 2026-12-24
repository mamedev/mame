// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 bar code reader port

**********************************************************************/

#include "emu.h"
#include "bcr.h"

#include "wand.h"


DEFINE_DEVICE_TYPE(HX20_BCR_SLOT, hx20_bcr_slot_device, "hx20_bcr", "Epson HX-20 bar code reader port")


hx20_bcr_slot_device::hx20_bcr_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_BCR_SLOT, tag, owner, clock),
	device_single_card_slot_interface<device_hx20_bcr_interface>(mconfig, *this),
	m_write_data(*this),
	m_card(nullptr)
{
}

void hx20_bcr_slot_device::device_start()
{
	m_card = get_card_device();
}

void hx20_bcr_slot_device::power_w(int state)
{
	if (m_card)
		m_card->power_w(state);
}


device_hx20_bcr_interface::device_hx20_bcr_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "hx20bcr")
{
	m_slot = dynamic_cast<hx20_bcr_slot_device *>(device.owner());
}


void hx20_bcr_cards(device_slot_interface &device)
{
	device.option_add("wand", HX20_WAND);
}
