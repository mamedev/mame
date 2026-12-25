// license:BSD-3-Clause
// copyright-holders:Peter Odelvall | pod63
/**********************************************************************

    Luxor ABC 1600 floating point option slot

    81-5156 - NS32081 floating point unit, clocked by the 68008 clock

    PAL 1031 decodes supervisor data accesses at 80000h-87FFFh. A5 and A4
    drive the NS32081 status lines ST1 and ST0.

    A2-A0   read                    write
    100     high byte of a word
    101     low byte
    110     D0 = operation done     high byte of a word
    111                             low byte

**********************************************************************/

#include "emu.h"
#include "abc1600_fpu.h"

//#define VERBOSE 1
#include "logmacro.h"


DEFINE_DEVICE_TYPE(ABC1600_FPU_SLOT, abc1600_fpu_slot_device, "abc1600_fpu_slot", "ABC 1600 floating point option slot")
DEFINE_DEVICE_TYPE(ABC1600_FPU_5156, abc1600_fpu_5156_device, "abc1600_fpu_5156", "ABC 1600 floating point option 81-5156")


void abc1600_fpu_cards(device_slot_interface &device)
{
	device.option_add("5156", ABC1600_FPU_5156);
}


device_abc1600_fpu_interface::device_abc1600_fpu_interface(const machine_config &mconfig, device_t &device) :
	device_interface(device, "abc1600fpu")
{
}


abc1600_fpu_slot_device::abc1600_fpu_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ABC1600_FPU_SLOT, tag, owner, clock),
	device_single_card_slot_interface<device_abc1600_fpu_interface>(mconfig, *this),
	m_card(nullptr)
{
}

void abc1600_fpu_slot_device::device_start()
{
	m_card = get_card_device();
}


abc1600_fpu_5156_device::abc1600_fpu_5156_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ABC1600_FPU_5156, tag, owner, clock),
	device_abc1600_fpu_interface(mconfig, *this),
	m_fpu(*this, "ns32081"),
	m_done(false),
	m_hi(0),
	m_lo(0)
{
}

void abc1600_fpu_5156_device::device_add_mconfig(machine_config &config)
{
	NS32081(config, m_fpu, DERIVED_CLOCK(1, 1));
	m_fpu->out_spc().set(FUNC(abc1600_fpu_5156_device::spc_w));
}

void abc1600_fpu_5156_device::device_start()
{
	save_item(NAME(m_done));
	save_item(NAME(m_hi));
	save_item(NAME(m_lo));
}

void abc1600_fpu_5156_device::device_reset()
{
	m_done = false;
}

uint8_t abc1600_fpu_5156_device::fpu_r(offs_t offset)
{
	if (offset & 0x78000)
		return 0;

	switch (offset & 0x7)
	{
	case 0x4:
	{
		int const st = BIT(offset, 4, 2);
		uint16_t const data = (st == 2) ? m_fpu->slow_status() : m_fpu->slow_read();

		if (!machine().side_effects_disabled())
		{
			LOG("%s read ST%u %04x\n", machine().describe_context(), st, data);
			m_lo = data & 0xff;

			// done is held until the next read transfer
			m_done = false;
		}
		return data >> 8;
	}

	case 0x5:
		return m_lo;

	case 0x6:
		// set when the FPU pulses SPC at the end of an operation
		return m_done ? 0x01 : 0x00;

	default:
		return 0;
	}
}

void abc1600_fpu_5156_device::fpu_w(offs_t offset, uint8_t data)
{
	if (offset & 0x78000)
		return;

	switch (offset & 0x7)
	{
	case 0x6:
		m_hi = data;
		break;

	case 0x7:
	{
		uint16_t const word = (uint16_t(m_hi) << 8) | data;
		LOG("%s write ST%u %04x\n", machine().describe_context(), BIT(offset, 4, 2), word);
		m_fpu->slow_write(word);
		break;
	}
	}
}
