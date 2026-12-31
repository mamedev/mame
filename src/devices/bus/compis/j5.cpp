// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    TeleNova Compis J5 control and measurement port emulation

**********************************************************************/

#include "emu.h"
#include "j5.h"

#include "esselte_key.h"


DEFINE_DEVICE_TYPE(COMPIS_J5_SLOT, compis_j5_slot_device, "compis_j5_slot", "Compis J5 control and measurement port")


device_compis_j5_interface::device_compis_j5_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "compisj5"),
	m_slot(dynamic_cast<compis_j5_slot_device *>(device.owner()))
{
}


std::pair<std::error_condition, std::string> device_compis_j5_interface::load(device_image_interface &image)
{
	return std::make_pair(image_error::UNSUPPORTED, "The device connected to J5 does not support media images");
}


void device_compis_j5_interface::pin1_w(int state)
{
}


void device_compis_j5_interface::pin2_w(int state)
{
}


compis_j5_slot_device::compis_j5_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, COMPIS_J5_SLOT, tag, owner, clock),
	device_rom_image_interface(mconfig, *this),
	device_single_card_slot_interface<device_compis_j5_interface>(mconfig, *this),
	m_write_pin4(*this),
	m_write_pin5(*this),
	m_card(nullptr)
{
}


void compis_j5_slot_device::device_start()
{
	m_card = get_card_device();
}


std::pair<std::error_condition, std::string> compis_j5_slot_device::call_load()
{
	if (!m_card)
		return std::make_pair(image_error::UNSUPPORTED, "No device is connected to J5");

	return m_card->load(*this);
}


std::string compis_j5_slot_device::get_default_card_software(get_default_card_software_hook &hook) const
{
	return software_get_default_slot("esselte");
}


void compis_j5_devices(device_slot_interface &device)
{
	device.option_add("esselte", ESSELTE_KEY);
}
