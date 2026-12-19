// license:BSD-3-Clause
// copyright-holders:AJR,Wilbert Pol
/***************************************************************************

    ASCII R800 CPU

TODO:
- Internal configuration registers.
- External 24 bits address bus accessible through 9 memory mappers.
- DMA channels.
- Interrupt levels.
- Bits 3 and 5 of the flag register behave differently from the z80.
- Page break penalties.
- Refresh delays.

***************************************************************************/

#include "emu.h"
#include "r800.h"
#include "r800dasm.h"
#include "z80.ipp"


//**************************************************************************
//  GLOBAL VARIABLES
//**************************************************************************

// device type definition
DEFINE_DEVICE_TYPE(R800, r800_device, "r800", "ASCII R800")


//**************************************************************************
//  DEVICE IMPLEMENTATION
//**************************************************************************

//-------------------------------------------------
//  r800_device - constructor
//-------------------------------------------------

r800_device::r800_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: z80_device(mconfig, R800, tag, owner, clock)
{
	z80_set_m1_cycles(1);
	z80_set_mreq_cycles(1);
	z80_set_iorq_cycles(1);
}

std::unique_ptr<util::disasm_interface> r800_device::create_disassembler()
{
	return std::make_unique<r800_disassembler>();
}

void r800_device::device_validity_check(validity_checker &valid) const
{
	cpu_device::device_validity_check(valid);
}


/***************************************************************
 * SLL  r8
 ***************************************************************/
Z80_INLINE u8 r800_device::rot_sll(u8 value)
{
	const u8 res = u8(value << 1);
	{
		QT = 0;
		m_f.s_val = m_f.z_val = res;
		m_f.pv_val = !0;
		m_f.yx_val = res;
		m_f.h_val = m_f.n = 0;
		m_f.c = value & 0x80;
	}

	return res;
}

Z80_INLINE void r800_device::mulub(u8 value)
{
	HL = A * value;
	{
		QT = 0;
		// keep HN
		m_f.s_val = 0;
		m_f.z_val = HL != 0;
		m_f.pv_val = !0;
		m_f.yx_val = 0;
		m_f.c = H;
	}
}

Z80_INLINE void r800_device::muluw(u16 value)
{
	const u32 res = HL * value;
	DE = res >> 16;
	HL = res & 0xffff;
	{
		QT = 0;
		// keep HN
		m_f.s_val = 0;
		m_f.z_val = res != 0;
		m_f.pv_val = !0;
		m_f.yx_val = 0;
		m_f.c = DE;
	}
}

template <bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool r800_device::decode_ed_ext(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;

	switch (op)
	{
	case 0x46: // IM 0
	case 0x6e: // IM 0
		switch (step)
		{
		case 1:
			m_im = 0;
			[[fallthrough]];
		case TICK(2, 1)
		}
		return false;

	case 0x56: // IM 1
		switch (step)
		{
		case 1:
			m_im = 1;
			[[fallthrough]];
		case TICK(2, 1)
		}
		return false;

	case 0x5e: // IM 2
		switch (step)
		{
		case 1:
			m_im = 2;
			[[fallthrough]];
		case TICK(2, 1)
		}
		return false;

	case 0xc1: case 0xc9: case 0xd1: case 0xd9: // MULUB A,B/C/D/E
	case 0xe1: case 0xe9: case 0xf1: case 0xf9: // MULUB A,H/L/A/A (undoc)
		switch (step)
		{
		case 1:
			mulub(((op >> 3) & 7) == 6 ? A : R8((op >> 3) & 7));
			[[fallthrough]];
		case TICK(2, 12)
		}
		return false;

	case 0xc3: // MULUW HL,BC
		switch (step)
		{
		case 1:
			muluw(BC);
			[[fallthrough]];
		case TICK(2, 34)
		}
		return false;

	case 0xf3: // MULUW HL,SP
		switch (step)
		{
		case 1:
			muluw(SP);
			[[fallthrough]];
		case TICK(2, 34)
		}
		return false;

	default:
		illegal_2(0xed, op);
		return false;
	}
}

void r800_device::device_start()
{
	z80_device::device_start();
	init_exec_fn<r800_device>();
}
