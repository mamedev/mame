// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************

    M5 EB-5 (3 slots) and EC-5 (2 slots) expansions

    The slots are wired in parallel on the m.5 bus: the expansion just passes the view entry of its
    slot on to the cards plugged into it, which map themselves there in loading order.

    TODO:
    - memory expansions have to be loaded after the ROM carts they may page out
    - two memory expansions in the same unit: the last loaded one currently takes over

 ***********************************************************************************************************/

#include "emu.h"
#include "expander.h"

#include "carts.h"


//-------------------------------------------------
//  GLOBAL VARIABLES
//-------------------------------------------------

DEFINE_DEVICE_TYPE(M5_ROM_EB5, m5_eb5_device, "m5_eb5", "M5 EB-5 Slot Expansion (3 slots)")
DEFINE_DEVICE_TYPE(M5_ROM_EC5, m5_ec5_device, "m5_ec5", "M5 EC-5 Slot Expansion (2 slots)")


//-------------------------------------------------
//  m5_expander_device - constructor
//-------------------------------------------------

m5_expander_device::m5_expander_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock, u32 slots)
	: device_t(mconfig, type, tag, owner, clock)
	, device_m5_cart_interface(mconfig, *this)
	, m_slot(*this, "slot%u", 1U)
	, m_slots(slots)
{
}

m5_eb5_device::m5_eb5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_expander_device(mconfig, M5_ROM_EB5, tag, owner, clock, 3)
{
}

m5_ec5_device::m5_ec5_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: m5_expander_device(mconfig, M5_ROM_EC5, tag, owner, clock, 2)
{
}


//-------------------------------------------------
//  device_add_mconfig
//-------------------------------------------------

void m5_expander_device::device_add_mconfig(machine_config &config)
{
	for (u32 i = 0; i < m_slots; i++)
	{
		M5_CART_SLOT(config, m_slot[i], m5_subslot_cards, nullptr);
		if (i == 0)
			m_slot[i]->set_must_be_loaded(true);
		if (parent_slot())
			parent_slot()->configure_subslot(*m_slot[i]);
	}
}


//-------------------------------------------------
//  device_resolve_objects - pass the view entry on
//  to the slots (resolved before them)
//-------------------------------------------------

void m5_expander_device::device_resolve_objects()
{
	for (u32 i = 0; i < m_slots; i++)
		m_slot[i]->install(page());
}
