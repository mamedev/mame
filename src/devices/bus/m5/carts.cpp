// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***********************************************************************************************************

    M5 cards

 ***********************************************************************************************************/

#include "emu.h"
#include "carts.h"

#include "expander.h"
#include "pi5.h"
#include "rambank.h"
#include "rom.h"


void m5_subslot_cards(device_slot_interface &device)
{
	device.option_add_internal("std",   M5_ROM_STD);
	device.option_add_internal("em5",   M5_ROM_EM5);
	device.option_add_internal("64kbi", M5_ROM_64KBI);
	device.option_add_internal("64kbf", M5_ROM_64KBF);
	device.option_add_internal("64krx", M5_ROM_64KRX);
	device.option_add("pi5",            M5_ROM_PI5);
}

void m5_cart_cards(device_slot_interface &device)
{
	m5_subslot_cards(device);
	device.option_add("eb5",            M5_ROM_EB5);
	device.option_add("ec5",            M5_ROM_EC5);
}
