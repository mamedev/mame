// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller
/*

    National Semiconductor NSC800

*/

#include "emu.h"
#include "nsc800.h"
#include "z80.ipp"


// device type definition
DEFINE_DEVICE_TYPE(NSC800, nsc800_device, "nsc800", "National Semiconductor NSC800")

nsc800_device::nsc800_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: z80_device(mconfig, NSC800, tag, owner, clock)
{
}


//-------------------------------------------------
//  initialization
//-------------------------------------------------

void nsc800_device::device_reset()
{
	z80_device::device_reset();
	memset(m_nsc800_irq_state, 0, sizeof(m_nsc800_irq_state));
}


//-------------------------------------------------
//  execute
//-------------------------------------------------

template <bool REENTER>
Z80_INLINE bool nsc800_device::take_nsc800_irq(u8 step_in)
{
	using Derived = nsc800_device;
	constexpr u8 MODE = MODE_NSC800_IRQ;
	constexpr u8 op = 0;
	const u8 step = REENTER ? step_in : 1;
	switch (step)
	{
	case 1:
		leave_halt();
		m_iff1 = m_iff2 = 0;
		[[fallthrough]];
	case TICK(2, 7)
		[[fallthrough]];
	case 3:
		if (m_nsc800_irq_state[0])
		{
			[[fallthrough]];
			case WM16_SP(4, PC)
				[[fallthrough]];
			case 8:
				PC = 0x003c;
		}
		else if (m_nsc800_irq_state[1])
		{
			[[fallthrough]];
			case WM16_SP(9, PC)
				[[fallthrough]];
			case 13:
				PC = 0x0034;
		}
		else if (m_nsc800_irq_state[2])
		{
			[[fallthrough]];
			case WM16_SP(14, PC)
				[[fallthrough]];
			case 18:
				PC = 0x002c;
		}
		else
		{
			[[fallthrough]];
			case TICK(19, 2 * m_mreq_cycles)
		}
		[[fallthrough]];
	case 20:
		WZ = PC;
		if (HAS_LDAIR_QUIRK)
			reset_pv_after_ldair();
	}
	return false;
}

void nsc800_device::device_start()
{
	z80_device::device_start();

	save_item(NAME(m_nsc800_irq_state));
	init_exec_fn<nsc800_device>();
}

void nsc800_device::execute_set_input(int inputnum, int state)
{
	bool update_irq_attention = false;
	switch (inputnum)
	{
	case NSC800_RSTA:
		update_irq_attention = true;
		m_nsc800_irq_state[0] = state;
		break;

	case NSC800_RSTB:
		update_irq_attention = true;
		m_nsc800_irq_state[1] = state;
		break;

	case NSC800_RSTC:
		update_irq_attention = true;
		m_nsc800_irq_state[2] = state;
		break;

	default:
		z80_device::execute_set_input(inputnum, state);
		break;
	}

	if (update_irq_attention)
	{
		if (m_nsc800_irq_state[0] != CLEAR_LINE || m_nsc800_irq_state[1] != CLEAR_LINE || m_nsc800_irq_state[2] != CLEAR_LINE)
			set_service_attention<SA_NSC800_IRQ_ON, 1>();
		else
			set_service_attention<SA_NSC800_IRQ_ON, 0>();
	}
}
