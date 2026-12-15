// license:BSD-3-Clause
// copyright-holders:Jon Guidry
/*********************************************************************

    Tomy Tutor/Pyuuta cartridge slot

*********************************************************************/

#include "emu.h"
#include "slot.h"

#include "rom.h"


DEFINE_DEVICE_TYPE(TUTOR_CART_SLOT, tutor_cart_slot_device, "tutor_cart_slot", "Tomy Tutor/Pyuuta Cartridge Slot")


device_tutor_cart_interface::device_tutor_cart_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "tutorcart"),
	m_slot(dynamic_cast<tutor_cart_slot_device *>(device.owner()))
{
}

memory_region *device_tutor_cart_interface::cart_rom_region()
{
	return m_slot ? m_slot->memregion("rom") : nullptr;
}


tutor_cart_slot_device::tutor_cart_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, TUTOR_CART_SLOT, tag, owner, clock),
	device_cartrom_image_interface(mconfig, *this),
	device_single_card_slot_interface<device_tutor_cart_interface>(mconfig, *this),
	m_cart(nullptr)
{
}

void tutor_cart_slot_device::device_start()
{
	m_cart = get_card_device();
}

std::pair<std::error_condition, std::string> tutor_cart_slot_device::call_load()
{
	if (!m_cart)
		return std::make_pair(std::error_condition(), std::string());

	if (!loaded_through_softlist())
	{
		u64 const len = length();
		if (!len || (len > 0x10000))
			return std::make_pair(image_error::INVALIDLENGTH, "Cartridge image must be no larger than 64K");

		memory_region *const region = machine().memory().region_alloc(subtag("rom"), len, 1, ENDIANNESS_BIG);
		if (fread(region->base(), len) != len)
			return std::make_pair(std::errc::io_error, "Error reading cartridge file");
	}

	return m_cart->load();
}

std::string tutor_cart_slot_device::get_default_card_software(get_default_card_software_hook &hook) const
{
	// a 64K image can only be for the ROM/RAM board; give -cartslot romram for a 32K one
	if (hook.image_file())
	{
		u64 len;
		if (!hook.image_file()->length(len) && (len > 0x8000))
			return "romram";
	}

	return software_get_default_slot("rom");
}


void tutor_cart(device_slot_interface &device)
{
	device.option_add_internal("rom", TUTOR_CART_ROM);
	device.option_add("romram", TUTOR_CART_ROMRAM);
}
