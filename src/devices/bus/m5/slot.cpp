// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************

    M5 cart emulation
    (through slot devices)

    The m.5 has a single cartridge slot. The system memory map gives the slot a view entry covering the
    whole address space (with the monitor ROM and the internal RAM in it), and the card maps itself there
    once its contents are loaded (initialize_cartridge). Slot expansions (EB-5, EC-5) pass the same entry
    on to the cards plugged into them, so the cards are layered in loading order.

    TODO:
    - verify what happens with card replaced at runtime

 ***********************************************************************************************************/

#include "emu.h"
#include "slot.h"


//**************************************************************************
//  GLOBAL VARIABLES
//**************************************************************************

DEFINE_DEVICE_TYPE(M5_CART_SLOT, m5_cart_slot_device, "m5_cart_slot", "M5 Cartridge Slot")


//**************************************************************************
//    M5 Cartridges Interface
//**************************************************************************

//-------------------------------------------------
//  device_m5_cart_interface - constructor
//-------------------------------------------------

device_m5_cart_interface::device_m5_cart_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "m5cart"),
	m_rom(nullptr),
	m_rom_size(0),
	m_slot(dynamic_cast<m5_cart_slot_device *>(device.owner())),
	m_page(nullptr)
{
}


//-------------------------------------------------
//  ~device_m5_cart_interface - destructor
//-------------------------------------------------

device_m5_cart_interface::~device_m5_cart_interface()
{
}


//-------------------------------------------------
//  bus access
//-------------------------------------------------

address_space *device_m5_cart_interface::io_space() const
{
	return m_slot ? m_slot->io_space() : nullptr;
}

u8 *device_m5_cart_interface::monitor() const
{
	return m_slot ? m_slot->monitor() : nullptr;
}


//-------------------------------------------------
//  rom_alloc - alloc the space for the cart
//-------------------------------------------------

void device_m5_cart_interface::rom_alloc(u32 size)
{
	if (m_rom == nullptr)
	{
		m_rom = device().machine().memory().region_alloc(device().subtag("rom"), size, 1, ENDIANNESS_LITTLE)->base();
		m_rom_size = size;
	}
}


//-------------------------------------------------
//  ram_alloc - alloc the space for the ram
//  (memory expansions allocate and save their RAM
//  at start, so it is never shrunk or moved here)
//-------------------------------------------------

void device_m5_cart_interface::ram_alloc(u32 size)
{
	if (m_ram.size() < size)
		m_ram.resize(size);
}


//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  m5_cart_slot_device - constructor
//-------------------------------------------------

m5_cart_slot_device::m5_cart_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, M5_CART_SLOT, tag, owner, clock),
	device_cartrom_image_interface(mconfig, *this),
	device_single_card_slot_interface(mconfig, *this),
	m_io(*this, finder_base::DUMMY_TAG, -1),
	m_monitor(*this, finder_base::DUMMY_TAG),
	m_cart(nullptr),
	m_page(nullptr)
{
}


//-------------------------------------------------
//  m5_cart_slot_device - destructor
//-------------------------------------------------

m5_cart_slot_device::~m5_cart_slot_device()
{
}


//-------------------------------------------------
//  configure_subslot - for slot expansions
//-------------------------------------------------

void m5_cart_slot_device::configure_subslot(m5_cart_slot_device &subslot)
{
	subslot.m_io.set_tag(m_io);
	subslot.m_monitor.set_tag(m_monitor);
}


//-------------------------------------------------
//  device_resolve_objects - pass the view entry on
//  to the card (the slot is resolved before it)
//-------------------------------------------------

void m5_cart_slot_device::device_resolve_objects()
{
	m_cart = get_card_device();
	if (m_cart)
		m_cart->m_page = m_page;
}


/*-------------------------------------------------
 call load
 -------------------------------------------------*/

std::pair<std::error_condition, std::string> m5_cart_slot_device::call_load()
{
	if (m_cart)
	{
		u32 const size = !loaded_through_softlist() ? length() : get_software_region_length("rom");

		// files outside the software list are plain ROM carts
		if (!loaded_through_softlist() && size > MAX_ROM_SIZE)
			return std::make_pair(image_error::INVALIDLENGTH, util::string_format("Image file exceeds the expected size for an M5 cart (%uK)", MAX_ROM_SIZE / 1024));

		if (size)
		{
			if (loaded_through_softlist())
			{
				m_cart->set_rom_base(get_software_region("rom"));
				m_cart->set_rom_size(size);
			}
			else
			{
				m_cart->rom_alloc(size);
				fread(m_cart->get_rom_base(), size);
			}
		}

		// even ROM carts can have RAM (BASIC-G, BASIC-F)
		if (loaded_through_softlist() && get_software_region("ram"))
			m_cart->ram_alloc(get_software_region_length("ram"));

		std::string message;
		std::error_condition const result = m_cart->initialize_cartridge(message);
		if (result)
			return std::make_pair(result, message);
	}

	return std::make_pair(std::error_condition(), std::string());
}


/*-------------------------------------------------
 get default card software
 -------------------------------------------------*/

std::string m5_cart_slot_device::get_default_card_software(get_default_card_software_hook &hook) const
{
	// files outside the software list are plain ROM carts; for the software list, the card is the
	// "slot" feature of the entry
	if (hook.image_file())
		return "std";

	return software_get_default_slot("std");
}
