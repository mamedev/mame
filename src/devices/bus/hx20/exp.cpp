// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Epson HX-20 expansion unit interface (CN7)

**********************************************************************/

#include "emu.h"
#include "exp.h"

#include "h20eu.h"


DEFINE_DEVICE_TYPE(HX20_EXPANSION_SLOT, hx20_expansion_slot_device, "hx20_exp", "Epson HX-20 expansion unit interface")


hx20_expansion_slot_device::hx20_expansion_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, HX20_EXPANSION_SLOT, tag, owner, clock),
	device_single_card_slot_interface<device_hx20_expansion_interface>(mconfig, *this),
	m_space(*this, finder_base::DUMMY_TAG, -1),
	m_view(nullptr),
	m_card(nullptr)
{
}

void hx20_expansion_slot_device::device_start()
{
	if (!m_view)
		throw emu_fatalerror("%s: memory view not configured\n", tag());

	m_card = get_card_device();
}

void hx20_expansion_slot_device::install_memory()
{
	if (m_card)
		m_card->install_memory();
}


device_hx20_expansion_interface::device_hx20_expansion_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "hx20exp")
{
	m_slot = dynamic_cast<hx20_expansion_slot_device *>(device.owner());
}


void hx20_expansion_cards(device_slot_interface &device)
{
	device.option_add("h20eu", HX20_H20EU);
}
