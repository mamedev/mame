// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Templated execution core for z80_device and derived CPUs (z80n, r800, nsc800, t6a84, kc82).
// Included by z80.cpp and any derived CPU .cpp that calls init_exec_fn<Derived>().
#ifndef MAME_CPU_Z80_Z80_IPP
#define MAME_CPU_Z80_Z80_IPP

#pragma once

#include "z80.h"

#include <array>

// On an NMOS Z80, if LD A,I or LD A,R is interrupted, P/V flag gets reset, even if IFF2 was set
// before this instruction. This issue was fixed on the CMOS Z80, so until knowing (most) Z80 types
// on hardware, it's disabled. Kept selectable: a model difference to expose as a configuration later.
#define HAS_LDAIR_QUIRK 0

// flag register bits
#define CF  0x01
#define NF  0x02
#define PF  0x04
#define HF  0x10
#define YXF 0x28
#define ZF  0x40
#define SF  0x80

// the Z80 registers; refresh = (r & 127) | (r2 & 128)
#define PRVPC m_prvpc.w // previous program counter
#define PC    m_pc.w
#define SP    m_sp.w
#define Q     m_f.q
#define QT    m_f.qtemp
#define I     m_i
#define R     m_r
#define R2    m_r2
#define AF    m_af.w
#define A     m_af.b.h
#define F     m_af.b.l
#define BC    m_bc.w
#define B     m_bc.b.h
#define C     m_bc.b.l
#define DE    m_de.w
#define D     m_de.b.h
#define E     m_de.b.l
#define HL    m_hl.w
#define H     m_hl.b.h
#define L     m_hl.b.l
#define IX    m_ix.w
#define IY    m_iy.w
#define AF2   m_af2.w
#define BC2   m_bc2.w
#define DE2   m_de2.w
#define HL2   m_hl2.w
#define WZ    m_wz.w
#define WZ_H  m_wz.b.h
#define WZ_L  m_wz.b.l

// 16-bit input (if used as second parameter) or output in steps
#define TDAT   m_shared_data.w
#define TDAT_H m_shared_data.b.h
#define TDAT_L m_shared_data.b.l
#define TDAT8  m_shared_data.b.l // value on the data pins: 8-bit input or output in steps
#define TDAT2  m_shared_data2.w

// step sequences are Duff devices: each case falls through into the next step. A step macro expands to its
// label and the step, so it is written as `case MACRO(...)`; the [[fallthrough]]; that continues into the
// next label follows it. The *_STEP macros are the bodies without a label: the composites are built from
// them, and a step taken conditionally inside a plain label writes its resume label. Statements that must
// run ahead of a step get a plain label of their own.

#define IR_ADDR ((I << 8) | (R2 & 0x80) | (R & 0x7f))

// n T-states without a bus cycle; a step ending at the timeslice resumes at label next
#define TICK_STEP(n, next) \
	m_icount -= (n); \
	if (UNEXPECTED(m_icount <= 0)) { m_mode = MODE; m_op = op; m_step = (next); return true; }
#define TICK(k, n) (k): TICK_STEP((n), (k) + 1)

// n T-states followed by the bus cycle; one deferred by the timeslice is repeated on reentry
#define ACC_STEP(k, n, access) \
	access; \
	m_icount -= (n); \
	if (UNEXPECTED(m_icount <= 0)) { \
		m_mode = MODE; m_op = op; \
		if (access_to_be_redone()) { m_icount += (n); m_step = (k); } \
		else { m_step = (k) + 1; } \
		return true; }
#define ACC(k, n, access) (k): ACC_STEP((k), (n), access)

// one T-state with a non memory address on the bus
#define NOMREQ_STEP(addr, next) \
	if constexpr (NOMREQ_EN) m_nomreq_cb((addr), 0x00, 0xff); \
	TICK_STEP(1, next)
#define NOMREQ(k, addr) (k): NOMREQ_STEP((addr), (k) + 1)

// N consecutive NOMREQ T-states starting at label k; without nomreq_cb on the fast path,
// subtract N in one check while yielding at the exact same 1-T-state boundary if m_icount <= N.
// One label per T-state: reentry jumps into the middle of the chain.
#define NOMREQ_B1(k, a)  NOMREQ_STEP((a), (k) + 1)
#define NOMREQ_B2(k, a)  NOMREQ_B1(k, a) [[fallthrough]]; case (k) + 1: NOMREQ_STEP((a), (k) + 2)
#define NOMREQ_B3(k, a)  NOMREQ_B2(k, a) [[fallthrough]]; case (k) + 2: NOMREQ_STEP((a), (k) + 3)
#define NOMREQ_B4(k, a)  NOMREQ_B3(k, a) [[fallthrough]]; case (k) + 3: NOMREQ_STEP((a), (k) + 4)
#define NOMREQ_B5(k, a)  NOMREQ_B4(k, a) [[fallthrough]]; case (k) + 4: NOMREQ_STEP((a), (k) + 5)
#define NOMREQ_B7(k, a)  NOMREQ_B5(k, a) [[fallthrough]]; case (k) + 5: NOMREQ_STEP((a), (k) + 6); [[fallthrough]]; case (k) + 6: NOMREQ_STEP((a), (k) + 7)

#define NOMREQ_BODY(k, n, a) \
	if (!REENTER && !NOMREQ_EN) { \
		if (EXPECTED(m_icount > (n))) { \
			m_icount -= (n); \
		} else { \
			const int taken = (m_icount > 0) ? m_icount : 1; \
			m_icount -= taken; \
			m_mode = MODE; m_op = op; m_step = (k) + taken; \
			return true; \
		} \
	} else { NOMREQ_B##n(k, a) }

#define NOMREQ2(k, a)  (k): NOMREQ_BODY(k, 2, a)
#define NOMREQ4(k, a)  (k): NOMREQ_BODY(k, 4, a)
#define NOMREQ5(k, a)  (k): NOMREQ_BODY(k, 5, a)
#define NOMREQ7(k, a)  (k): NOMREQ_BODY(k, 7, a)

// The composites start at label k and end on the last of their labels; the sequence continues with a
// [[fallthrough]]; in front of the next label.
// RD16 / RM16 assemble 16-bit results from local bytes on the fast path so they avoid writing
// TDAT_L/TDAT_H and immediately reading 16-bit TDAT (an x86 store-to-load forwarding stall).
#define ARG8(k)       (k): ACC_STEP((k), m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::arg_read()); [[fallthrough]]; case (k) + 1: PC++;
#define RD16(k, dst, r1, inc1, r2, inc2) \
	(k): { \
		const u8 v = (r1); \
		m_icount -= m_mreq_cycles; \
		if (UNEXPECTED(m_icount <= 0)) { \
			m_mode = MODE; m_op = op; \
			if (access_to_be_redone()) { m_icount += m_mreq_cycles; m_step = (k); } \
			else { TDAT_L = v; m_step = (k) + 1; } \
			return true; \
		} \
		if constexpr (REENTER) TDAT_L = v; \
		rd_lo = v; \
	} \
	[[fallthrough]]; \
	case (k) + 1: inc1; \
	[[fallthrough]]; \
	case (k) + 2: { \
		const u8 v = (r2); \
		m_icount -= m_mreq_cycles; \
		if (UNEXPECTED(m_icount <= 0)) { \
			m_mode = MODE; m_op = op; \
			if constexpr (!REENTER) TDAT_L = rd_lo; \
			if (access_to_be_redone()) { m_icount += m_mreq_cycles; m_step = (k) + 2; } \
			else { TDAT_H = v; m_step = (k) + 3; } \
			return true; \
		} \
		if constexpr (REENTER) TDAT_H = v; \
		rd_hi = v; \
	} \
	[[fallthrough]]; \
	case (k) + 3: inc2; \
		(dst) = REENTER ? (u16(TDAT_L) | (u16(TDAT_H) << 8)) : (u16(rd_lo) | (u16(rd_hi) << 8));
#define ARG16(k, dst) RD16(k, dst, static_cast<Derived *>(this)->Derived::arg_read(), PC++, static_cast<Derived *>(this)->Derived::arg_read(), PC++)
#define POP(k, dst)   RD16(k, dst, read_stack<Derived>(SP), SP++, read_stack<Derived>(SP), SP++)
#define WM16_SP(k, v) \
	(k): SP--; \
	[[fallthrough]]; \
	case (k) + 1: ACC_STEP((k) + 1, m_mreq_cycles, write_stack<Derived>(SP, (v) >> 8)); \
	[[fallthrough]]; \
	case (k) + 2: SP--; \
	[[fallthrough]]; \
	case (k) + 3: ACC_STEP((k) + 3, m_mreq_cycles, write_stack<Derived>(SP, (v)));
#define PUSH(k, v) (k): NOMREQ_STEP(IR_ADDR, (k) + 1); [[fallthrough]]; case WM16_SP((k) + 1, v)
#define RM16(k, a, dst) \
	(k): { \
		const u8 v = static_cast<Derived *>(this)->Derived::data_read(a); \
		m_icount -= m_mreq_cycles; \
		if (UNEXPECTED(m_icount <= 0)) { \
			m_mode = MODE; m_op = op; \
			if (access_to_be_redone()) { m_icount += m_mreq_cycles; m_step = (k); } \
			else { TDAT_L = v; m_step = (k) + 1; } \
			return true; \
		} \
		if constexpr (REENTER) TDAT_L = v; \
		rd_lo = v; \
	} \
	[[fallthrough]]; \
	case (k) + 1: { \
		const u8 v = static_cast<Derived *>(this)->Derived::data_read((a) + 1); \
		m_icount -= m_mreq_cycles; \
		if (UNEXPECTED(m_icount <= 0)) { \
			m_mode = MODE; m_op = op; \
			if constexpr (!REENTER) TDAT_L = rd_lo; \
			if (access_to_be_redone()) { m_icount += m_mreq_cycles; m_step = (k) + 1; } \
			else { TDAT_H = v; m_step = (k) + 2; } \
			return true; \
		} \
		if constexpr (REENTER) TDAT_H = v; \
		rd_hi = v; \
	} \
	[[fallthrough]]; \
	case (k) + 2: \
		(dst) = REENTER ? (u16(TDAT_L) | (u16(TDAT_H) << 8)) : (u16(rd_lo) | (u16(rd_hi) << 8));
#define WM16(k, a)    (k): ACC_STEP((k), m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(a, TDAT_L)); [[fallthrough]]; case (k) + 1: ACC_STEP((k) + 1, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write((a) + 1, TDAT_H));
// displacement of (XY+d); the 5 T-states of the address calculation go with PC-1 on the bus
#define XY_DISP(k)    ARG8(k) [[fallthrough]]; case (k) + 2: m_ea = R16(2).w + s8(TDAT8); WZ = m_ea; NOMREQ_BODY((k) + 2, 5, PC - 1)

#define R8(i)  (*m_reg[(i)])
#define R16(p) (*m_rp[(p)])
#define BLOCK(fn) ((y & 2) ? ((y & 1) ? fn<Derived, REENTER, true, true, NOMREQ_EN>(op, step) : fn<Derived, REENTER, false, true, NOMREQ_EN>(op, step)) \
						   : ((y & 1) ? fn<Derived, REENTER, true, false, NOMREQ_EN>(op, step) : fn<Derived, REENTER, false, false, NOMREQ_EN>(op, step)))


// the stack lives in its own address space on the t6a84
template <typename Derived>
Z80_INLINE u8 z80_device::read_stack(u16 addr)
{
	if constexpr (Derived::HAS_CUSTOM_STACK)
		return static_cast<Derived *>(this)->Derived::stack_read(addr);
	else
		return static_cast<Derived *>(this)->Derived::data_read(addr);
}

template <typename Derived>
Z80_INLINE void z80_device::write_stack(u16 addr, u8 value)
{
	if constexpr (Derived::HAS_CUSTOM_STACK)
		static_cast<Derived *>(this)->Derived::stack_write(addr, value);
	else
		static_cast<Derived *>(this)->Derived::data_write(addr, value);
}

namespace z80_detail {

// opcodes using HL, H, L or (HL): the ones a DD/FD prefix turns into their index register form
constexpr bool is_xy_opcode(u8 op)
{
	const u8 x = op >> 6;
	const u8 y = (op >> 3) & 7;
	const u8 z = op & 7;
	switch (x)
	{
	case 0:
		switch (z)
		{
		case 1:     return (y & 1) || y == 4;            // LD HL,nn, ADD HL,rp
		case 2:
		case 3:     return y == 4 || y == 5;            // LD (nn),HL, LD HL,(nn), INC/DEC HL
		case 4:
		case 5:
		case 6:     return y >= 4 && y <= 6;            // H, L, (HL)
		default:    return false;
		}
	case 1:     return op != 0x76 && (y == 6 || z == 6 || (y & 6) == 4 || (z & 6) == 4);
	case 2:     return z >= 4 && z <= 6;
	default:
		switch (z)
		{
		case 1:     return y == 4 || y == 5 || y == 7;  // POP HL, JP (HL), LD SP,HL
		case 3:     return y == 1 || y == 4;            // DD CB, EX (SP),HL
		case 5:     return y == 4;                      // PUSH HL
		default:    return false;
		}
	}
}

constexpr std::array<bool, 256> make_xy_opcode_table()
{
	std::array<bool, 256> t{};
	for (int i = 0; i < 256; i++)
		t[i] = is_xy_opcode(u8(i));
	return t;
}

inline constexpr auto s_xy_opcode = make_xy_opcode_table();

} // namespace z80_detail


Z80_INLINE void z80_device::set_xy(u8 xy)
{
	m_xy = xy;
	set_service_attention<SA_XY, 1>();
	PAIR16 &ixy = (xy == 1) ? m_ix : m_iy;
	m_reg[4] = &ixy.b.h;
	m_reg[5] = &ixy.b.l;
	m_rp[2] = &ixy;
}

Z80_INLINE void z80_device::clear_xy()
{
	m_xy = 0;
	set_service_attention<SA_XY, 0>();
	m_reg[4] = &H;
	m_reg[5] = &L;
	m_rp[2] = &m_hl;
}


// DD/FD before an opcode that does not use HL: logged on every model, run unprefixed on all but the R800
template <typename Derived>
Z80_INLINE bool z80_device::xy_opcode_skipped(u8 op)
{
	if (z80_detail::s_xy_opcode[op])
		return false;
	illegal_1(op);
	clear_xy();
	return Derived::IS_R800;
}

Z80_INLINE u8 z80_device::get_f() const
{
	u8 f = 0;
	f |= m_f.s();
	f |= m_f.z();
	f |= m_f.yx();
	f |= m_f.h();
	f |= m_f.pv();
	f |= m_f.n ? NF : 0;
	f |= m_f.c ? CF : 0;
	return f;
}

Z80_INLINE void z80_device::set_f(u8 f)
{
	m_f.s_val  = f;
	m_f.z_val  = !(f & ZF);
	m_f.yx_val = f;
	m_f.h_val  = f;
	m_f.pv_val = !(f & PF);
	m_f.n      = f & NF;
	m_f.c      = f & CF;
}

Z80_INLINE void z80_device::inc(u8 &r)
{
	const u8 v = ++r;
	{
		QT = 0;
		// keep C
		m_f.s_val = m_f.z_val = m_f.yx_val = v;
		m_f.pv_val = v != 0x80;
		m_f.h_val = (v & 0x0f) == 0x00 ? HF : 0;
		m_f.n = 0;
	}
}

Z80_INLINE void z80_device::dec(u8 &r)
{
	const u8 v = --r;
	{
		QT = 0;
		// keep C
		m_f.s_val = m_f.z_val = m_f.yx_val = v;
		m_f.pv_val = v != 0x7f;
		m_f.h_val = (v & 0x0f) == 0x0f ? HF : 0;
		m_f.n = 1;
	}
}

Z80_INLINE void z80_device::rlca()
{
	A = (A << 1) | (A >> 7);
	{
		QT = 0;
		// keep SZP
		m_f.yx_val = A;
		m_f.h_val = m_f.n = 0;
		m_f.c = A & 0x01;
	}
}

Z80_INLINE void z80_device::rrca()
{
	const u8 a0 = A;
	A = (a0 >> 1) | (a0 << 7);
	{
		QT = 0;
		// keep SZP
		m_f.yx_val = A;
		m_f.h_val = m_f.n = 0;
		m_f.c = a0 & 0x01;
	}
}

Z80_INLINE void z80_device::rla()
{
	const u8 res = (A << 1) + m_f.c;
	{
		QT = 0;
		// keep SZP
		m_f.yx_val = res;
		m_f.h_val = m_f.n = 0;
		m_f.c = A & 0x80;
	}
	A = res;
}

Z80_INLINE void z80_device::rra()
{
	const u8 res = (m_f.c << 7) | (A >> 1);
	{
		QT = 0;
		// keep SZP
		m_f.yx_val = res;
		m_f.h_val = m_f.n = 0;
		m_f.c = A & 0x01;
	}
	A = res;
}

Z80_INLINE void z80_device::neg()
{
	const u8 value = A;
	const u16 res = u16(0) - value;
	{
		QT = 0;
		m_f.s_val = m_f.z_val = m_f.yx_val = res;
		m_f.c = res & 0x100;
		m_f.h_val = -(value & 0x0f);
		m_f.pv_val = !(value & res & 0x80);
		m_f.n = 1;
	}
	A = res;
}

Z80_INLINE void z80_device::exx()
{
	std::swap(BC, BC2);
	std::swap(DE, DE2);
	std::swap(HL, HL2);
}

Z80_INLINE void z80_device::ei()
{
	m_iff1 = m_iff2 = 1;
	set_service_attention<SA_AFTER_EI, 1>();
}

Z80_INLINE void z80_device::bit(int bit, u8 value)
{
	{
		QT = 0;
		m_f.s_val = m_f.z_val = m_f.pv_val = value & (1 << bit);
		m_f.h_val = HF;
		m_f.n = 0;
		m_f.yx_val = value;
	}
}

Z80_INLINE void z80_device::bit_hl(int bit, u8 value)
{
	{
		QT = 0;
		m_f.s_val = m_f.z_val = m_f.pv_val = value & (1 << bit);
		m_f.h_val = HF;
		m_f.n = 0;
		m_f.yx_val = WZ_H;
	}
}

Z80_INLINE void z80_device::bit_xy(int bit, u8 value)
{
	{
		QT = 0;
		m_f.s_val = m_f.z_val = m_f.pv_val = value & (1 << bit);
		m_f.h_val = HF;
		m_f.n = 0;
		m_f.yx_val = m_ea >> 8;
	}
}

Z80_INLINE bool z80_device::cond(u8 cc) const
{
	bool r;
	switch (cc >> 1)
	{
	default:    r = !m_f.s();    break;
	case 0:     r = m_f.z_val;   break; // zero result means Z set
	case 1:     r = !m_f.c;      break;
	case 2:     r = !m_f.pv();   break;
	}
	return (cc & 1) ? !r : r;
}

Z80_INLINE void z80_device::alu(u8 op, u8 value)
{
	switch (op)
	{
	case 0: // ADD A,value
	{
		const u16 res = A + value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.yx_val = res;
			m_f.c = res & 0x100;
			m_f.h_val = (A & 0x0f) + (value & 0x0f);
			m_f.pv_val = !((A ^ res) & (value ^ res) & 0x80);
			m_f.n = 0;
		}
		A = res;
		break;
	}
	case 1: // ADC A,value
	{
		const int c = m_f.c;
		const u16 res = A + value + c;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.yx_val = res;
			m_f.c = res & 0x100;
			m_f.h_val = (A & 0x0f) + (value & 0x0f) + c;
			m_f.pv_val = !((A ^ res) & (value ^ res) & 0x80);
			m_f.n = 0;
		}
		A = res;
		break;
	}
	case 2: // SUB value
	{
		const u16 res = A - value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.yx_val = res;
			m_f.c = res & 0x100;
			m_f.h_val = (A & 0x0f) - (value & 0x0f);
			m_f.pv_val = !((A ^ value) & (A ^ res) & 0x80);
			m_f.n = 1;
		}
		A = res;
		break;
	}
	case 3: // SBC A,value
	{
		const int c = m_f.c;
		const u16 res = A - value - c;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.yx_val = res;
			m_f.c = res & 0x100;
			m_f.h_val = (A & 0x0f) - (value & 0x0f) - c;
			m_f.pv_val = !((A ^ value) & (A ^ res) & 0x80);
			m_f.n = 1;
		}
		A = res;
		break;
	}
	case 4: // AND value
		A &= value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.pv_val = m_f.yx_val = A;
			m_f.n = m_f.c = 0;
			m_f.h_val = HF;
		}
		break;
	case 5: // XOR value
		A ^= value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.pv_val = m_f.yx_val = A;
			m_f.h_val = m_f.n = m_f.c = 0;
		}
		break;
	case 6: // OR value
		A |= value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = m_f.pv_val = m_f.yx_val = A;
			m_f.h_val = m_f.n = m_f.c = 0;
		}
		break;
	default: // CP value
	{
		const u16 res = A - value;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = res;
			m_f.yx_val = value;
			m_f.c = res & 0x100;
			m_f.h_val = (A & 0x0f) - (value & 0x0f);
			m_f.pv_val = !((A ^ value) & (A ^ res) & 0x80);
			m_f.n = 1;
		}
		break;
	}
	}
}

template <typename Derived>
Z80_INLINE u8 z80_device::rot(u8 op, u8 value)
{
	u8 res;
	bool carry;
	switch (op)
	{
	case 0:  res = (value << 1) | (value >> 7);   carry = value & 0x80; break; // RLC
	case 1:  res = (value >> 1) | (value << 7);   carry = value & 0x01; break; // RRC
	case 2:  res = (value << 1) | u8(m_f.c);      carry = value & 0x80; break; // RL
	case 3:  res = (value >> 1) | (m_f.c << 7);   carry = value & 0x01; break; // RR
	case 4:  res = value << 1;                    carry = value & 0x80; break; // SLA
	case 5:  res = (value >> 1) | (value & 0x80); carry = value & 0x01; break; // SRA
	case 6:
		if constexpr (Derived::HAS_SLL_EXT)
			return static_cast<Derived *>(this)->Derived::rot_sll(value);
		res = (value << 1) | 0x01; carry = value & 0x80; break; // SLL
	default: res = value >> 1;                    carry = value & 0x01; break; // SRL
	}
	{
		QT = 0;
		m_f.s_val = m_f.z_val = m_f.pv_val = m_f.yx_val = res;
		m_f.h_val = m_f.n = 0;
		m_f.c = carry;
	}
	return res;
}


/*****************************************************************************
    execution
 *****************************************************************************/

template <typename Derived, bool NOMREQ_EN, bool REFRESH_EN>
void z80_device::execute_run_impl()
{
	u8 op = 0;

	// finish the interrupted instruction first; M1/HALT splits stay inline and feed the fast decode directly
	if (UNEXPECTED(m_step != 0))
	{
		const u8 mode = m_mode;
		if (mode == MODE_FETCH)
		{
			if (fetch<Derived, true, MODE_FETCH, REFRESH_EN>(op, m_step))
				return;
			m_step = 0;
			goto do_decode;
		}
		if (mode == MODE_HALT)
		{
			u8 dummy = 0;
			if (fetch<Derived, true, MODE_HALT, REFRESH_EN>(dummy, m_step))
				return;
			PC--;
			m_step = 0;
		}
		else if (mode == MODE_FETCH_XY)
		{
			if (fetch<Derived, true, MODE_FETCH_XY, REFRESH_EN>(op, m_step))
				return;
			m_step = 0;
			m_xy |= XY_DONE;
			if (!xy_opcode_skipped<Derived>(op))
				goto do_decode;
		}
		else if (resume_step<Derived, NOMREQ_EN>())
			return;
		// the interrupted NMI/IRQ entry ends straight in the next opcode fetch
		if (m_mode == MODE_NMI || m_mode == MODE_IRQ || (Derived::HAS_NSC800_IRQ && m_mode == MODE_NSC800_IRQ))
			goto do_fetch;
	}

	if (UNEXPECTED(m_icount <= 0))
		return;

	for (;;)
	{
		if (UNEXPECTED(m_icount <= 0))
			return;
		if (UNEXPECTED(m_service_attention))
		{
			if (get_service_attention<SA_XY>())
			{
				if (!(m_xy & XY_DONE))
				{
					if (fetch<Derived, false, MODE_FETCH_XY, REFRESH_EN>(op, 1))
						return;
					m_xy |= XY_DONE;
					if (!xy_opcode_skipped<Derived>(op))
						goto do_decode;
				}
				else
					clear_xy();
			}
			if (get_service_attention<SA_BUSREQ>()) // pin asserted or released since the last look
			{
				if (service_busreq())
					return;
			}
			if (get_service_attention<SA_NMI_PENDING>())
			{
				if (take_nmi<Derived, false>(1))
					return;
			}
			else if (Derived::HAS_NSC800_IRQ && get_service_attention<SA_NSC800_IRQ_ON>() && m_iff1 && !get_service_attention<SA_AFTER_EI>())
			{
				if (static_cast<Derived *>(this)->template take_nsc800_irq<false>(1))
					return;
			}
			else if (m_irq_state != CLEAR_LINE && m_iff1 && !get_service_attention<SA_AFTER_EI>()) // SA_IRQ_ON
			{
				if (take_interrupt<Derived, false>(1))
					return;
			}
			set_service_attention<SA_AFTER_EI, 0>();
			if (HAS_LDAIR_QUIRK)
				set_service_attention<SA_AFTER_LDAIR, 0>();
			if (m_halt) // SA_HALT
			{
				debugger_wait_hook();
				u8 dummy = 0;
				if (fetch<Derived, false, MODE_HALT, REFRESH_EN>(dummy, 1))
					return;
				PC--;
				continue;
			}
		}
	do_fetch:
		PRVPC = PC;
		debugger_instruction_hook(PC);
		if (UNEXPECTED((fetch<Derived, false, MODE_FETCH, REFRESH_EN>(op, 1))))
			return;
	do_decode:
		if (UNEXPECTED((decode_op<Derived, false, NOMREQ_EN, REFRESH_EN>(op, 1))))
			return;
	}
}

template <typename Derived, bool NOMREQ_EN>
Z80_NOINLINE bool z80_device::resume_step()
{
	u8 op = m_op;
	u8 step = m_step;
	bool interrupted = false;

	switch (m_mode)
	{
	case MODE_MAIN:
		interrupted = decode_op<Derived, true, NOMREQ_EN, false>(op, step);
		if (!interrupted && op != 0xdd && op != 0xfd && m_xy)
			clear_xy();
		break;

	case MODE_FETCH_CB:
		interrupted = fetch<Derived, true, MODE_FETCH_CB, true>(op, step);
		if (interrupted)
			break;
		step = 1;
		[[fallthrough]];
	case MODE_CB:
		interrupted = decode_cb<Derived, true, NOMREQ_EN>(op, step);
		break;

	case MODE_FETCH_ED:
		interrupted = fetch<Derived, true, MODE_FETCH_ED, true>(op, step);
		if (interrupted)
			break;
		step = 1;
		[[fallthrough]];
	case MODE_ED:
		interrupted = decode_ed<Derived, true, NOMREQ_EN>(op, step);
		break;

	case MODE_XYCB:
		interrupted = decode_xycb<Derived, true, NOMREQ_EN>(op, step);
		break;

	case MODE_NMI:
		interrupted = take_nmi<Derived, true>(step);
		if (!interrupted)
			set_service_attention<SA_AFTER_EI, 0>();
		break;

	case MODE_IRQ:
		interrupted = take_interrupt<Derived, true>(step);
		if (!interrupted)
			set_service_attention<SA_AFTER_EI, 0>();
		break;

	case MODE_NSC800_IRQ:
		if constexpr (Derived::HAS_NSC800_IRQ)
		{
			interrupted = static_cast<Derived *>(this)->template take_nsc800_irq<true>(step);
			if (!interrupted)
				set_service_attention<SA_AFTER_EI, 0>();
		}
		break;
	}

	if (!interrupted)
		m_step = 0;
	return interrupted;
}

// M1 opcode fetch: the 2 T-states left by the caller, refresh, then PC++/R++
template <typename Derived, bool REENTER, u8 MODE, bool REFRESH_EN>
Z80_INLINE bool z80_device::fetch(u8 &out, u8 step_in)
{
	if constexpr (Derived::IS_R800)
	{
		constexpr u8 op = 0;
		const u8 step = REENTER ? step_in : 1;
		switch (step)
		{
		case ACC(1, m_m1_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::opcode_read())
			[[fallthrough]];
		case 2:
			out = TDAT8; PC++; R++; Q = QT; QT = YXF;
		}
		return false;
	}

	if constexpr (!REENTER && !REFRESH_EN)
	{
		const u8 v = static_cast<Derived *>(this)->Derived::opcode_read();
		m_icount -= m_m1_cycles;
		if (UNEXPECTED(m_icount <= 0))
		{
			m_mode = MODE;
			m_op = 0;
			if (access_to_be_redone())
			{
				m_icount += m_m1_cycles;
				m_step = 1;
			}
			else if (m_icount + 2 <= 0)
			{
				m_icount += 2;
				TDAT8 = v;
				m_step = 2;
			}
			else
			{
				TDAT8 = v;
				m_step = 3;
			}
			return true;
		}
		out = v;
		PC++;
		R++;
		Q = QT;
		QT = YXF;
		return false;
	}

	const u8 step = REENTER ? step_in : 1;
	switch (step)
	{
	case 1:
	{
		const u8 v = static_cast<Derived *>(this)->Derived::opcode_read();
		m_icount -= m_m1_cycles - 2;
		if (UNEXPECTED(m_icount <= 0))
		{
			m_mode = MODE;
			m_op = 0;
			if (access_to_be_redone())
			{
				m_icount += m_m1_cycles - 2;
				m_step = 1;
			}
			else
			{
				TDAT8 = v;
				m_step = 2;
			}
			return true;
		}
		if constexpr (REENTER)
			TDAT8 = v;
		out = v;
	}
		[[fallthrough]];
	case 2:
		if constexpr (REFRESH_EN)
		{
			if (!REENTER || (MODE != MODE_FETCH_CB && MODE != MODE_FETCH_ED) || !m_refresh_cb.isunset())
				m_refresh_cb(IR_ADDR, 0x00, 0xff);
		}
		m_icount -= 2;
		if (UNEXPECTED(m_icount <= 0))
		{
			if constexpr (!REENTER)
				TDAT8 = out;
			m_mode = MODE;
			m_op = 0;
			m_step = 3;
			return true;
		}
		[[fallthrough]];
	case 3:
		if constexpr (REENTER)
			out = TDAT8;
		PC++;
		R++;
		Q = QT;
		QT = YXF;
	}
	return false;
}

// M1 fetch of the byte following CB or ED, then its decode under that prefix (fast path only)
template <typename Derived, u8 MODE, bool NOMREQ_EN, bool REFRESH_EN>
Z80_INLINE bool z80_device::fetch_next()
{
	u8 op = 0;
	if (fetch<Derived, false, MODE, REFRESH_EN>(op, 1))
		return true;
	if constexpr (MODE == MODE_FETCH_CB)
		return decode_cb<Derived, false, NOMREQ_EN>(op, 1);
	else
		return decode_ed<Derived, false, NOMREQ_EN>(op, 1);
}

template <typename Derived, bool REENTER>
Z80_NOINLINE bool z80_device::take_nmi(u8 step_in)
{
	if constexpr (Derived::HAS_NMI_EXT)
		return static_cast<Derived *>(this)->template take_nmi_ext<REENTER>(step_in);

	constexpr u8 MODE = MODE_NMI;
	constexpr u8 op = 0;
	const u8 step = REENTER ? step_in : 1;
	switch (step)
	{
	case 1:
		leave_halt(); m_iff1 = 0; R++;
		[[fallthrough]];
	case TICK(2, 5)
		[[fallthrough]];
	case WM16_SP(3, PC)
		[[fallthrough]];
	case 7:
			PC = 0x0066; WZ = PC; set_service_attention<SA_NMI_PENDING, 0>();
			if (HAS_LDAIR_QUIRK)
				reset_pv_after_ldair();
	}
	return false;
}

template <typename Derived, bool REENTER>
Z80_NOINLINE bool z80_device::take_interrupt(u8 step_in)
{
	constexpr u8 MODE = MODE_IRQ;
	constexpr u8 op = 0;
	const u8 step = REENTER ? step_in : 1;
	switch (step)
	{
	case 1:
		leave_halt();
		// clear both interrupt flip flops
		m_iff1 = m_iff2 = 0;
		m_irqack_cb(1);
		R++;
		{
			// fetch the IRQ vector
			if constexpr (Derived::HAS_T6A84)
				static_cast<Derived *>(this)->Derived::paged_irqfetch();
			device_z80daisy_interface *const intf = daisy_get_irq_device();
			if (intf != nullptr)
			{
				m_tmp_irq_vector = intf->z80daisy_irq_ack();
				if (debugger_enabled())
					device_execute_interface::device().debug()->interrupt_hook(0, PC);
			}
			else
			{
				m_tmp_irq_vector = standard_irq_callback(0, PC);
			}
		}
		[[fallthrough]];
	case TICK(2, 2) // 'interrupt latency' cycles
		[[fallthrough]];
	case 3:
		if (m_im == 2)
		{
				// Zilog's datasheet claims that "the least-significant bit must be a zero."
				// However, experiments have confirmed that IM 2 vectors do not have to be
				// even, and all 8 bits will be used; even $FF is handled normally.
			case TICK(4, 5) // CALL opcode timing
				[[fallthrough]];
			case WM16_SP(5, PC)
				[[fallthrough]];
			case 9:
				m_tmp_irq_vector = (m_tmp_irq_vector & 0xff) | (I << 8);
				[[fallthrough]];
			case ACC(10, m_mreq_cycles, TDAT_L = static_cast<Derived *>(this)->Derived::data_read(m_tmp_irq_vector))
				[[fallthrough]];
			case ACC(11, m_mreq_cycles, TDAT_H = static_cast<Derived *>(this)->Derived::data_read(m_tmp_irq_vector + 1))
				[[fallthrough]];
			case 12:
				PC = u16(TDAT_L) | (u16(TDAT_H) << 8);
		}
		else if (m_im == 1)
		{
				// RST $38
			case TICK(13, 5)
				[[fallthrough]];
			case WM16_SP(14, PC)
				[[fallthrough]];
			case 18:
				PC = 0x0038;
		}
		else
		{
			// Interrupt mode 0. We check for CALL and JP instructions,
			// if neither of these were found we assume a 1 byte opcode
			// was placed on the databus
			if (m_tmp_irq_vector != 0x00)
			{
				if ((m_tmp_irq_vector & 0xff0000) == 0xcd0000)
				{
					case TICK(19, 11) // CALL $xxxx cycles
						[[fallthrough]];
					case WM16_SP(20, PC)
						[[fallthrough]];
					case 24:
						PC = m_tmp_irq_vector & 0xffff;
				}
				else if ((m_tmp_irq_vector & 0xff0000) == 0xc30000)
				{
					case TICK(25, 10) // JP $xxxx cycles
						[[fallthrough]];
					case 26:
						PC = m_tmp_irq_vector & 0xffff;
				}
				else if ((m_tmp_irq_vector & 0xc7) == 0xc7)
				{
					case TICK(27, 5) // RST $xx cycles
						[[fallthrough]];
					case WM16_SP(28, PC)
						[[fallthrough]];
					case 32:
						PC = m_tmp_irq_vector & 0x0038;
				}
				else if (m_tmp_irq_vector == 0xfb)
				{
					case TICK(33, 4) // EI cycles
						[[fallthrough]];
					case 34:
						ei();
				}
				else
				{
					logerror("take_interrupt: unexpected opcode in im0 mode: 0x%02x\n", m_tmp_irq_vector);
				}
			}
		}
		WZ = PC;
		if (HAS_LDAIR_QUIRK)
			reset_pv_after_ldair();
	}
	return false;
}


/*****************************************************************************
    main table (unprefixed, DD and FD)
 *****************************************************************************/

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::djnz(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case NOMREQ(1, IR_ADDR)
			[[fallthrough]];
		case 2:
			if (--B)
			{
					[[fallthrough]];
				case ARG8(3)
					[[fallthrough]];
				case TICK(5, 1)
					[[fallthrough]];
				case 6:
					PC += s8(TDAT8); WZ = PC;
			}
			else
			{
					[[fallthrough]];
				case ARG8(7)
			}
		}
		return false;
	}
	switch (step)
	{
	case NOMREQ(1, IR_ADDR)
		[[fallthrough]];
	case 2:
		if (--B)
		{
				[[fallthrough]];
			case ARG8(3)
				[[fallthrough]];
			case NOMREQ5(5, PC - 1)
				[[fallthrough]];
			case 10:
				PC += s8(TDAT8); WZ = PC; if constexpr (Derived::HAS_T6A84) static_cast<Derived *>(this)->Derived::paged_jump();
		}
		else
		{
				[[fallthrough]];
			case ARG8(11)
		}
	}
	return false;
}

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::jr(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case ARG8(1)
			[[fallthrough]];
		case TICK(3, 1)
			[[fallthrough]];
		case 4:
			PC += s8(TDAT8); WZ = PC;
		}
		return false;
	}
	switch (step)
	{
	case ARG8(1)
		[[fallthrough]];
	case NOMREQ5(3, PC - 1)
		[[fallthrough]];
	case 8:
		PC += s8(TDAT8); WZ = PC; if constexpr (Derived::HAS_T6A84) static_cast<Derived *>(this)->Derived::paged_jump();
	}
	return false;
}

template <typename Derived, bool REENTER>
Z80_INLINE bool z80_device::skip_imm8(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	switch (step)
	{
	case ARG8(1)
	}
	return false;
}

template <typename Derived, bool REENTER>
Z80_INLINE bool z80_device::skip_imm16(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	switch (step)
	{
	case ARG16(1, WZ)
	}
	return false;
}

template <typename Derived, bool REENTER>
Z80_INLINE bool z80_device::jp_nn(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;
	switch (step)
	{
	case ARG16(1, val)
		PC = val;
		WZ = val;
		if constexpr (Derived::HAS_T6A84)
			static_cast<Derived *>(this)->Derived::paged_jump();
	}
	return false;
}

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::call_nn(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	switch (step)
	{
	case ARG16(1, m_ea)
		[[fallthrough]];
	case NOMREQ(5, PC - 1)
		[[fallthrough]];
	case 6:
		WZ = m_ea;
		[[fallthrough]];
	case WM16_SP(7, PC)
		[[fallthrough]];
	case 11:
		PC = m_ea;
	}
	return false;
}

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::ret_cc(u8 op, u8 step_in, u8 cc)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;
	switch (step)
	{
	case NOMREQ(1, IR_ADDR)
		[[fallthrough]];
	case 2:
		if (cond(cc))
		{
				[[fallthrough]];
			case POP(3, val)
				PC = val;
				WZ = val;
		}
	}
	return false;
}

template <typename Derived, bool REENTER>
Z80_INLINE bool z80_device::reti_retn(u8 op, u8 step_in, bool reti)
{
	if constexpr (Derived::HAS_RETN_EXT)
	{
		if (!reti)
			return static_cast<Derived *>(this)->template retn_ext<REENTER>(op, step_in);
	}
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;
	switch (step)
	{
	case POP(1, val)
		PC = val;
		WZ = val;
		m_iff1 = m_iff2;
		if (reti)
		{
			if constexpr (Derived::HAS_T6A84)
				static_cast<Derived *>(this)->Derived::paged_reti();
			daisy_call_reti_device();
		}
	}
	return false;
}

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::add_hl_rp(u8 op, u8 step_in, u8 p)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		const u16 hl = R16(2).w;
		const u16 rp = R16(p).w;
		const u32 res = hl + rp;
		WZ = hl + 1;
		{
			QT = 0;
			m_f.yx_val = res >> 8;
			m_f.h_val = (hl ^ res ^ rp) >> 8;
			m_f.n = 0;
			m_f.c = res & 0x10000;
		}
		R16(2).w = u16(res);
		return false;
	}
	switch (step)
	{
	case NOMREQ7(1, IR_ADDR)
		[[fallthrough]];
	case 8:
	{
		const u16 hl = R16(2).w;
		const u16 rp = R16(p).w;
		const u32 res = hl + rp;
		WZ = hl + 1;
		{
			QT = 0;
			// keep szv
			m_f.yx_val = res >> 8;
			m_f.h_val = (hl ^ res ^ rp) >> 8;
			m_f.n = 0;
			m_f.c = res & 0x10000;
		}
		R16(2).w = u16(res);
	}
	}
	return false;
}

template <typename Derived, bool REENTER, bool ADC, bool NOMREQ_EN>
Z80_INLINE bool z80_device::adc_sbc_hl_rp(u8 op, u8 step_in, u8 p)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		const u16 hl = HL;
		const u16 rp = R16(p).w;
		const u32 res = ADC ? hl + rp + m_f.c : hl - rp - m_f.c;
		WZ = hl + 1;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = ((res & 0x8000) >> 8) | (u16(res) != 0);
			m_f.yx_val = res >> 8;
			m_f.h_val = (hl ^ res ^ rp) >> 8;
			if constexpr (ADC)
				m_f.pv_val = !((rp ^ hl ^ 0x8000) & (rp ^ res) & 0x8000);
			else
				m_f.pv_val = !((rp ^ hl) & (hl ^ res) & 0x8000);
			m_f.n = !ADC;
			m_f.c = res & 0x10000;
		}
		HL = u16(res);
		return false;
	}
	switch (step)
	{
	case NOMREQ7(1, IR_ADDR)
		[[fallthrough]];
	case 8:
	{
		const u16 hl = HL;
		const u16 rp = R16(p).w;
		const u32 res = ADC ? hl + rp + m_f.c : hl - rp - m_f.c;
		WZ = hl + 1;
		{
			QT = 0;
			m_f.s_val = m_f.z_val = ((res & 0x8000) >> 8) | (u16(res) != 0);
			m_f.yx_val = res >> 8;
			m_f.h_val = (hl ^ res ^ rp) >> 8;
			if constexpr (ADC)
				m_f.pv_val = !((rp ^ hl ^ 0x8000) & (rp ^ res) & 0x8000);
			else
				m_f.pv_val = !((rp ^ hl) & (hl ^ res) & 0x8000);
			m_f.n = !ADC;
			m_f.c = res & 0x10000;
		}
		HL = u16(res);
	}
	}
	return false;
}

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::ex_sp(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;
	switch (step)
	{
	case POP(1, val)
		TDAT = val;
		[[fallthrough]];
	case NOMREQ(5, SP - 1)
		[[fallthrough]];
	case WM16_SP(6, R16(2).w)
		[[fallthrough]];
	case 10:
		R16(2).w = TDAT;
		[[fallthrough]];
	case NOMREQ2(11, SP)
		[[fallthrough]];
	case 13:
		WZ = TDAT;
	}
	return false;
}

template <typename Derived, bool REENTER, u8 MODE>
Z80_INLINE bool z80_device::ld_nn_rp(u8 op, u8 step_in, PAIR16 &r)
{
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	switch (step)
	{
	case ARG16(1, m_ea)
		TDAT = r.w;
		[[fallthrough]];
	case WM16(5, m_ea)
		[[fallthrough]];
	case 7:
		WZ = m_ea + 1;
	}
	return false;
}

template <typename Derived, bool REENTER, u8 MODE>
Z80_INLINE bool z80_device::ld_rp_nn(u8 op, u8 step_in, PAIR16 &r)
{
	const u8 step = REENTER ? step_in : 1;
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;
	switch (step)
	{
	case ARG16(1, m_ea)
		[[fallthrough]];
	case RM16(5, m_ea, val)
		r.w = val;
		WZ = m_ea + 1;
	}
	return false;
}

template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN>
Z80_INLINE bool z80_device::ldi(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
			[[fallthrough]];
		case ACC(2, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(DE, TDAT8))
			[[fallthrough]];
		case NOMREQ(3, DE)
			[[fallthrough]];
		case 4:
			HL += DEC ? -1 : 1;
			DE += DEC ? -1 : 1;
			BC--;
			{
				QT = 0;
				m_f.yx_val = ((A + TDAT8) << 4) | ((A + TDAT8) & 0x0f);
				m_f.h_val = m_f.n = 0;
				m_f.pv_val = !BC;
			}
			if constexpr (!REPEAT)
				return false;
			if (BC != 0)
			{
				case NOMREQ(5, DE)
					[[fallthrough]];
				case 6:
					PC -= 2; WZ = PC + 1; m_f.yx_val = PC >> 8;
			}
		}
		return false;
	}
	switch (step)
	{
	case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
		[[fallthrough]];
	case ACC(2, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(DE, TDAT8))
		[[fallthrough]];
	case NOMREQ2(3, DE)
		[[fallthrough]];
	case 5:
		HL += DEC ? -1 : 1;
		DE += DEC ? -1 : 1;
		BC--;
		{
			QT = 0;
			// keep SZC
			m_f.yx_val = ((A + TDAT8) << 4) | ((A + TDAT8) & 0x0f);
			m_f.h_val = m_f.n = 0;
			m_f.pv_val = !BC;
		}
		if constexpr (!REPEAT)
			return false;
		if (BC != 0)
		{
			case NOMREQ5(6, DE)
				[[fallthrough]];
			case 11:
				PC -= 2; WZ = PC + 1; m_f.yx_val = PC >> 8;
		}
	}
	return false;
}

template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN>
Z80_INLINE bool z80_device::cpi(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
			[[fallthrough]];
		case NOMREQ(2, HL)
			[[fallthrough]];
		case 3:
			WZ += DEC ? -1 : 1;
			HL += DEC ? -1 : 1;
			BC--;
			{
				u8 res = A - TDAT8;
				QT = 0;
				// keep C
				m_f.s_val = m_f.z_val = res;
				m_f.h_val = A ^ TDAT8 ^ res;
				if (m_f.h())
					res -= 1;
				m_f.yx_val = (res << 4) | (res & 0x0f);
				m_f.pv_val = !BC;
				m_f.n = 1;
			}
			if constexpr (!REPEAT)
				return false;
			if (REPEAT)
			{
				[[fallthrough]];
			case NOMREQ(4, HL)
				[[fallthrough]];
			case 5:
				if (BC != 0 && !m_f.z())
				{
					PC -= 2; WZ = PC + 1; m_f.yx_val = PC >> 8;
				}
			}
		}
		return false;
	}
	switch (step)
	{
	case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
		[[fallthrough]];
	case NOMREQ5(2, HL)
		[[fallthrough]];
	case 7:
		WZ += DEC ? -1 : 1;
		HL += DEC ? -1 : 1;
		BC--;
		{
			u8 res = A - TDAT8;
			QT = 0;
			// keep C
			m_f.s_val = m_f.z_val = res;
			m_f.h_val = A ^ TDAT8 ^ res;
			if (m_f.h())
				res -= 1;
			m_f.yx_val = (res << 4) | (res & 0x0f);
			m_f.pv_val = !BC;
			m_f.n = 1;
		}
		if constexpr (!REPEAT)
			return false;
		if (BC != 0 && !m_f.z())
		{
			case NOMREQ5(8, HL)
				[[fallthrough]];
			case 13:
				PC -= 2; WZ = PC + 1; m_f.yx_val = PC >> 8;
		}
	}
	return false;
}

template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN>
Z80_INLINE bool z80_device::ini(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case 1:
			if constexpr (REPEAT)
			{
				if (B == 1) { TICK_STEP(1, 2); }
			}
			[[fallthrough]];
		case ACC(2, m_iorq_cycles, TDAT8 = m_io.read_interruptible(BC))
			[[fallthrough]];
		case 3:
			WZ = BC + (DEC ? -1 : 1);
			B--;
			[[fallthrough]];
		case ACC(4, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
			[[fallthrough]];
		case 5:
			HL += DEC ? -1 : 1;
			{
				const u16 t = ((C + (DEC ? -1 : 1)) & 0xff) + TDAT8;
				QT = 0;
				m_f.s_val = m_f.z_val = B;
				m_f.yx_val = B;
				m_f.h_val = t >> 4;
				m_f.pv_val = (t & 0x07) ^ B;
				m_f.n = TDAT8 & SF;
				m_f.c = t & 0x100;
			}
			if constexpr (REPEAT)
			{
				if (B != 0) { PC -= 2; block_io_interrupted_flags(); }
			}
		}
		return false;
	}
	switch (step)
	{
	case NOMREQ(1, IR_ADDR)
		[[fallthrough]];
	case ACC(2, m_iorq_cycles, TDAT8 = m_io.read_interruptible(BC))
		[[fallthrough]];
	case 3:
		WZ = BC + (DEC ? -1 : 1);
		B--;
		[[fallthrough]];
	case ACC(4, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
		[[fallthrough]];
	case 5:
		HL += DEC ? -1 : 1;
		{
			const u16 t = ((C + (DEC ? -1 : 1)) & 0xff) + TDAT8;
			QT = 0;
			m_f.s_val = m_f.z_val = B;
			m_f.yx_val = B;
			m_f.h_val = t >> 4;
			m_f.pv_val = (t & 0x07) ^ B;
			m_f.n = TDAT8 & SF;
			m_f.c = t & 0x100;
		}
		if constexpr (!REPEAT)
			return false;
		if (B != 0)
		{
			case NOMREQ5(6, HL)
				[[fallthrough]];
			case 11:
				PC -= 2; block_io_interrupted_flags();
		}
	}
	return false;
}

template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN>
Z80_INLINE bool z80_device::outi(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	if constexpr (Derived::IS_R800)
	{
		switch (step)
		{
		case 1:
			if constexpr (REPEAT)
			{
				if (B == 1) { TICK_STEP(1, 2); }
			}
			[[fallthrough]];
		case ACC(2, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
			[[fallthrough]];
		case 3:
			B--;
			WZ = BC + (DEC ? -1 : 1);
			[[fallthrough]];
		case ACC(4, m_iorq_cycles, m_io.write_interruptible(BC, TDAT8))
			[[fallthrough]];
		case 5:
			HL += DEC ? -1 : 1;
			{
				const u16 t = L + TDAT8;
				QT = 0;
				m_f.s_val = m_f.z_val = B;
				m_f.yx_val = B;
				m_f.h_val = t >> 4;
				m_f.pv_val = (t & 0x07) ^ B;
				m_f.n = TDAT8 & SF;
				m_f.c = t & 0x100;
			}
			if constexpr (!REPEAT)
				return false;
			if (B != 0)
			{
				case NOMREQ5(6, BC)
					[[fallthrough]];
				case 11:
					PC -= 2; block_io_interrupted_flags();
			}
		}
		return false;
	}
	switch (step)
	{
	case NOMREQ(1, IR_ADDR)
		[[fallthrough]];
	case ACC(2, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
		[[fallthrough]];
	case 3:
		B--;
		WZ = BC + (DEC ? -1 : 1);
		[[fallthrough]];
	case ACC(4, m_iorq_cycles, m_io.write_interruptible(BC, TDAT8))
		[[fallthrough]];
	case 5:
		HL += DEC ? -1 : 1;
		{
			const u16 t = L + TDAT8;
			QT = 0;
			m_f.s_val = m_f.z_val = B;
			m_f.yx_val = B;
			m_f.h_val = t >> 4;
			m_f.pv_val = (t & 0x07) ^ B;
			m_f.n = TDAT8 & SF;
			m_f.c = t & 0x100;
		}
		if constexpr (!REPEAT)
			return false;
		if (B != 0)
		{
			case NOMREQ5(6, BC)
				[[fallthrough]];
			case 11:
				PC -= 2; block_io_interrupted_flags();
		}
	}
	return false;
}


/*****************************************************************************
    decode: x = op[7:6], y = op[5:3], z = op[2:0]
 *****************************************************************************/

template <typename Derived, bool REENTER, bool NOMREQ_EN, bool REFRESH_EN>
Z80_INLINE bool z80_device::decode_op(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_MAIN;
	const u8 step = REENTER ? step_in : 1;
	auto op_y = [op]() { return u8((op >> 3) & 7); };
	auto op_z = [op]() { return u8(op & 7); };
	auto op_p = [op]() { return u8((op >> 4) & 3); };
	u8 rd_lo = 0, rd_hi = 0;
	u16 val = 0;

	// one jump table for the whole unprefixed/DD/FD opcode; handlers take y, z from op
	switch (op)
	{
	case 0x00: // NOP
		break;
	case 0x08: // EX AF,AF'
		F = get_f();
		std::swap(AF, AF2);
		set_f(F);
		break;
	case 0x10: // DJNZ d
		return djnz<Derived, REENTER, NOMREQ_EN>(op, step);
	case 0x18: // JR d
		return jr<Derived, REENTER, NOMREQ_EN>(op, step);
	case 0x20: case 0x28: case 0x30: case 0x38: // JR cc,d
		return cond((op >> 3) & 3) ? jr<Derived, REENTER, NOMREQ_EN>(op, step) : skip_imm8<Derived, REENTER>(op, step);

	case 0x01: case 0x11: case 0x21: case 0x31: // LD rp,nn
		switch (step)
		{
		case ARG16(1, R16(op_p()).w)
		}
		return false;
	case 0x09: case 0x19: case 0x29: case 0x39: // ADD HL/XY,rp
		return add_hl_rp<Derived, REENTER, NOMREQ_EN>(op, step, op_p());

	case 0x02: case 0x12: // LD (BC),A / LD (DE),A
		switch (step)
		{
		case 1:
			TDAT8 = A;
			[[fallthrough]];
		case ACC(2, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(R16(op_p()).w, TDAT8))
			[[fallthrough]];
		case 3:
			WZ_L = u8(R16(op_p()).w + 1); WZ_H = A;
		}
		return false;
	case 0x0a: case 0x1a: // LD A,(BC) / LD A,(DE)
		switch (step)
		{
		case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(R16(op_p()).w))
			[[fallthrough]];
		case 2:
			A = TDAT8; WZ = R16(op_p()).w + 1;
		}
		return false;
	case 0x22: // LD (nn),HL/XY
		return ld_nn_rp<Derived, REENTER, MODE_MAIN>(op, step, R16(2));
	case 0x2a: // LD HL/XY,(nn)
		return ld_rp_nn<Derived, REENTER, MODE_MAIN>(op, step, R16(2));
	case 0x32: // LD (nn),A
		switch (step)
		{
		case ARG16(1, m_ea)
			TDAT8 = A;
			[[fallthrough]];
		case ACC(5, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(m_ea, TDAT8))
			[[fallthrough]];
		case 6:
			WZ_L = u8(m_ea + 1); WZ_H = A;
		}
		return false;
	case 0x3a: // LD A,(nn)
		switch (step)
		{
		case ARG16(1, m_ea)
			[[fallthrough]];
		case ACC(5, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(m_ea))
			[[fallthrough]];
		case 6:
			A = TDAT8; WZ = m_ea + 1;
		}
		return false;

	case 0x03: case 0x13: case 0x23: case 0x33: // INC rp
		switch (step)
		{
		case NOMREQ2(1, IR_ADDR)
			[[fallthrough]];
		case 3:
			R16(op_p()).w++;
		}
		return false;
	case 0x0b: case 0x1b: case 0x2b: case 0x3b: // DEC rp
		switch (step)
		{
		case NOMREQ2(1, IR_ADDR)
			[[fallthrough]];
		case 3:
			R16(op_p()).w--;
		}
		return false;

	case 0x04: case 0x0c: case 0x14: case 0x1c: case 0x24: case 0x2c: case 0x3c: // INC r
		inc(R8(op_y()));
		return false;
	case 0x05: case 0x0d: case 0x15: case 0x1d: case 0x25: case 0x2d: case 0x3d: // DEC r
		dec(R8(op_y()));
		return false;
	case 0x34: case 0x35: // INC/DEC (HL/XY+d)
		if (EXPECTED(m_xy == 0))
		{
			switch (step)
			{
			case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
				[[fallthrough]];
			case NOMREQ(2, HL)
				[[fallthrough]];
			case 3:
				if (!(op & 1)) inc(TDAT8); else dec(TDAT8);
				[[fallthrough]];
			case ACC(4, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
			}
		}
		else
		{
			switch (step)
			{
			case XY_DISP(1)
				[[fallthrough]];
			case ACC(8, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(m_ea))
				[[fallthrough]];
			case NOMREQ(9, m_ea)
				[[fallthrough]];
			case 10:
				if (!(op & 1)) inc(TDAT8); else dec(TDAT8);
				[[fallthrough]];
			case ACC(11, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(m_ea, TDAT8))
			}
		}
		return false;

	case 0x06: case 0x0e: case 0x16: case 0x1e: case 0x26: case 0x2e: case 0x3e: // LD r,n
		switch (step)
		{
		case ARG8(1)
			R8(op_y()) = TDAT8;
		}
		return false;
	case 0x36: // LD (HL/XY+d),n
		if (EXPECTED(m_xy == 0))
		{
			switch (step)
			{
			case ARG8(1)
				[[fallthrough]];
			case ACC(3, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
			}
		}
		else
		{
			switch (step)
			{
			case ARG8(1)
				[[fallthrough]];
			case 3:
				m_ea = R16(2).w + s8(TDAT8); WZ = m_ea;
				[[fallthrough]];
			case ARG8(4)
				[[fallthrough]];
			case NOMREQ2(6, PC - 1)
				[[fallthrough]];
			case ACC(8, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(m_ea, TDAT8))
			}
		}
		return false;

	case 0x07: // RLCA
		rlca();
		break;
	case 0x0f: // RRCA
		rrca();
		break;
	case 0x17: // RLA
		rla();
		break;
	case 0x1f: // RRA
		rra();
		break;
	case 0x27: // DAA
		daa();
		break;
	case 0x2f: // CPL
		A ^= 0xff;
		{
			// keep SZPC
			m_f.yx_val = A;
			m_f.h_val = HF;
			m_f.n = 1;
		}
		break;
	case 0x37: // SCF
		{
			QT = 0;
			// keep SZP
			m_f.yx_val = (m_f.yx_val & Q) | A;
			m_f.h_val = m_f.n = 0;
			m_f.c = 1;
		}
		break;
	case 0x3f: // CCF
		{
			QT = 0;
			// keep SZP
			m_f.yx_val = (m_f.yx_val & Q) | A;
			m_f.h_val = m_f.c << 4;
			m_f.n = 0;
			m_f.c = !m_f.c;
		}
		break;

	case 0x76: // HALT (DD 76 already cleared m_xy via !z80_detail::s_xy_opcode[0x76])
		halt();
		return m_icount <= 0;

	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x77: // LD (HL/XY+d),r
		if (EXPECTED(m_xy == 0))
		{
			switch (step)
			{
			case 1:
				TDAT8 = R8(op_z());
				[[fallthrough]];
			case ACC(2, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
			}
		}
		else
		{
			switch (step)
			{
			case XY_DISP(1)
				[[fallthrough]];
			case 8:
				TDAT8 = *m_reg_plain[op_z()];
				[[fallthrough]];
			case ACC(9, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(m_ea, TDAT8)) // H, L stay plain next to (XY+d)
			}
		}
		return false;

	case 0x46: case 0x4e: case 0x56: case 0x5e: case 0x66: case 0x6e: case 0x7e: // LD r,(HL/XY+d)
		if (EXPECTED(m_xy == 0))
		{
			switch (step)
			{
			case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
				[[fallthrough]];
			case 2:
				R8(op_y()) = TDAT8;
			}
		}
		else
		{
			switch (step)
			{
			case XY_DISP(1)
				[[fallthrough]];
			case ACC(8, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(m_ea))
				[[fallthrough]];
			case 9:
				*m_reg_plain[op_y()] = TDAT8;
			}
		}
		return false;

	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x47: // LD B,r'
	case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4f: // LD C,r'
	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x57: // LD D,r'
	case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5f: // LD E,r'
	case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x67: // LD H,r'
	case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6f: // LD L,r'
	case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7f: // LD A,r'
		R8(op_y()) = R8(op_z());
		return false;

	case 0x86: case 0x8e: case 0x96: case 0x9e: case 0xa6: case 0xae: case 0xb6: case 0xbe: // alu A,(HL/XY+d)
		if (EXPECTED(m_xy == 0))
		{
			switch (step)
			{
			case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
				[[fallthrough]];
			case 2:
				alu(op_y(), TDAT8);
			}
		}
		else
		{
			switch (step)
			{
			case XY_DISP(1)
				[[fallthrough]];
			case ACC(8, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(m_ea))
				[[fallthrough]];
			case 9:
				alu(op_y(), TDAT8);
			}
		}
		return false;

	case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85: case 0x87: // ADD A,r
	case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8f: // ADC A,r
	case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x97: // SUB r
	case 0x98: case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9f: // SBC A,r
	case 0xa0: case 0xa1: case 0xa2: case 0xa3: case 0xa4: case 0xa5: case 0xa7: // AND r
	case 0xa8: case 0xa9: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xaf: // XOR r
	case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb7: // OR r
	case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbf: // CP r
		alu(op_y(), R8(op_z()));
		return false;

	case 0xc0: case 0xc8: case 0xd0: case 0xd8: case 0xe0: case 0xe8: case 0xf0: case 0xf8: // RET cc
		return ret_cc<Derived, REENTER, NOMREQ_EN>(op, step, op_y());

	case 0xc1: case 0xd1: case 0xe1: // POP BC / POP DE / POP HL/XY
		switch (step)
		{
		case POP(1, R16(op_p()).w)
		}
		return false;
	case 0xc9: // RET
		switch (step)
		{
		case POP(1, val)
			PC = val;
			WZ = val;
		}
		return false;
	case 0xd9: // EXX
		exx();
		return false;
	case 0xe9: // JP (HL/XY)
		PC = R16(2).w;
		return false;
	case 0xf1: // POP AF
		switch (step)
		{
		case POP(1, val)
			A = val >> 8;
			set_f(val);
		}
		return false;
	case 0xf9: // LD SP,HL/XY
		switch (step)
		{
		case NOMREQ2(1, IR_ADDR)
			[[fallthrough]];
		case 3:
			SP = R16(2).w;
		}
		return false;

	case 0xc3: // JP nn
		return jp_nn<Derived, REENTER>(op, step);
	case 0xc2: case 0xca: case 0xd2: case 0xda: case 0xe2: case 0xea: case 0xf2: case 0xfa: // JP cc,nn
		return cond(op_y()) ? jp_nn<Derived, REENTER>(op, step) : skip_imm16<Derived, REENTER>(op, step);

	case 0xcb: // CB / DD CB / FD CB prefix
		if constexpr (!REENTER)
		{
			if (EXPECTED(m_xy == 0))
				return fetch_next<Derived, MODE_FETCH_CB, NOMREQ_EN, REFRESH_EN>();
		}
		switch (step)
		{
		case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::arg_read())
			[[fallthrough]];
		case 2:
			PC++; m_ea = R16(2).w + s8(TDAT8); WZ = m_ea;
			[[fallthrough]];
		case ACC(3, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::arg_read())
			[[fallthrough]];
		case 4:
			PC++;
			[[fallthrough]];
		case NOMREQ2(5, PC - 1)
			[[fallthrough]];
		case 7:
			clear_xy(); return decode_xycb<Derived, false, NOMREQ_EN>(TDAT8, 1);
		}
		return false;
	case 0xd3: // OUT (n),A
		switch (step)
		{
		case ARG8(1)
			[[fallthrough]];
		case 3:
			TDAT2 = TDAT8 | (A << 8); TDAT8 = A;
			[[fallthrough]];
		case ACC(4, m_iorq_cycles, m_io.write_interruptible(TDAT2, TDAT8))
			[[fallthrough]];
		case 5:
			WZ_L = u8(TDAT2 + 1); WZ_H = A;
		}
		return false;
	case 0xdb: // IN A,(n)
		switch (step)
		{
		case ARG8(1)
			[[fallthrough]];
		case 3:
			TDAT2 = TDAT8 | (A << 8);
			[[fallthrough]];
		case ACC(4, m_iorq_cycles, TDAT8 = m_io.read_interruptible(TDAT2))
			[[fallthrough]];
		case 5:
			A = TDAT8; WZ = TDAT2 + 1;
		}
		return false;
	case 0xe3: // EX (SP),HL/XY
		return ex_sp<Derived, REENTER, NOMREQ_EN>(op, step);
	case 0xeb: // EX DE,HL
		std::swap(DE, HL);
		return false;
	case 0xf3: // DI
		if constexpr (Derived::IS_R800)
		{
			switch (step)
			{
			case 1:
				m_iff1 = m_iff2 = 0;
				[[fallthrough]];
			case TICK(2, 1)
			}
			return false;
		}
		m_iff1 = m_iff2 = 0;
		return false;
	case 0xfb: // EI
		ei();
		return false;

	case 0xc4: case 0xcc: case 0xd4: case 0xdc: case 0xe4: case 0xec: case 0xf4: case 0xfc: // CALL cc,nn
		return cond(op_y()) ? call_nn<Derived, REENTER, NOMREQ_EN>(op, step) : skip_imm16<Derived, REENTER>(op, step);
	case 0xcd: // CALL nn
		return call_nn<Derived, REENTER, NOMREQ_EN>(op, step);

	case 0xdd: // DD prefix (IX)
		set_xy(1);
		return false;
	case 0xed: // ED prefix
		if constexpr (!REENTER)
			return fetch_next<Derived, MODE_FETCH_ED, NOMREQ_EN, REFRESH_EN>();
		return false;
	case 0xfd: // FD prefix (IY)
		set_xy(2);
		return false;

	case 0xc5: case 0xd5: case 0xe5: // PUSH BC / PUSH DE / PUSH HL/XY
		switch (step)
		{
		case PUSH(1, R16(op_p()).w)
		}
		return false;
	case 0xf5: // PUSH AF
		switch (step)
		{
		case PUSH(1, (A << 8) | get_f())
		}
		return false;

	case 0xc6: case 0xce: case 0xd6: case 0xde: case 0xe6: case 0xee: case 0xf6: case 0xfe: // alu A,n
		switch (step)
		{
		case ARG8(1)
			alu(op_y(), TDAT8);
		}
		return false;

	case 0xc7: case 0xcf: case 0xd7: case 0xdf: case 0xe7: case 0xef: case 0xf7: case 0xff: // RST p
		switch (step)
		{
		case PUSH(1, PC)
			[[fallthrough]];
		case 6:
			PC = op & 0x38; WZ = PC;
		}
		return false;
	}
	return false;
}


/*****************************************************************************
    CB prefix: rot/shift, BIT, RES, SET
 *****************************************************************************/

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::decode_cb(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_CB;
	const u8 step = REENTER ? step_in : 1;
	const u8 x = op >> 6;
	const u8 y = (op >> 3) & 7;
	const u8 z = op & 7;

	if (z != 6)
	{
		switch (x)
		{
		default: R8(z) |= 1 << y; break;
		case 0:  R8(z) = rot<Derived>(y, R8(z)); break;
		case 1:  bit(y, R8(z)); break;
		case 2:  R8(z) &= ~(1 << y); break;
		}
		return false;
	}
	if (x == 1) // BIT b,(HL)
	{
		switch (step)
		{
		case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
			[[fallthrough]];
		case NOMREQ(2, HL)
			[[fallthrough]];
		case 3:
			bit_hl(y, TDAT8);
		}
		return false;
	}
	switch (step) // rot/res/set b,(HL)
	{
	case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
		[[fallthrough]];
	case NOMREQ(2, HL)
		[[fallthrough]];
	case 3:
		TDAT8 = (x == 0) ? rot<Derived>(y, TDAT8) : (x == 2) ? (TDAT8 & ~(1 << y)) : (TDAT8 | (1 << y));
		[[fallthrough]];
	case ACC(4, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
	}
	return false;
}


/*****************************************************************************
    DD CB / FD CB prefix: rot/shift, BIT, RES, SET on (XY+d)
 *****************************************************************************/

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::decode_xycb(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_XYCB;
	const u8 step = REENTER ? step_in : 1;
	const u8 x = op >> 6;
	const u8 y = (op >> 3) & 7;
	const u8 z = op & 7;

	if constexpr (Derived::IS_R800)
	{
		if (z != 6) // the register targets do not exist there: fetched, then nothing
		{
			illegal_1(op);
			return false;
		}
	}

	switch (step)
	{
	case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(m_ea))
		[[fallthrough]];
	case NOMREQ(2, m_ea)
		[[fallthrough]];
	case 3:
		if (x == 1) // BIT b,(XY+d)
		{
			bit_xy(y, TDAT8);
			break;
		}
		TDAT8 = (x == 0) ? rot<Derived>(y, TDAT8) : (x == 2) ? (TDAT8 & ~(1 << y)) : (TDAT8 | (1 << y));
		if (z != 6) // undocumented: the result also lands in the plain register
			*m_reg_plain[z] = TDAT8;
		[[fallthrough]];
	case ACC(4, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(m_ea, TDAT8))
	}
	return false;
}


/*****************************************************************************
    ED prefix
 *****************************************************************************/

template <typename Derived, bool REENTER, bool NOMREQ_EN>
Z80_INLINE bool z80_device::decode_ed(u8 op, u8 step_in)
{
	constexpr u8 MODE = MODE_ED;
	const u8 step = REENTER ? step_in : 1;
	const u8 x = op >> 6;
	const u8 y = (op >> 3) & 7;
	const u8 z = op & 7;

	switch (x)
	{
	default:
		if constexpr (Derived::HAS_ED_EXT)
			return static_cast<Derived *>(this)->template decode_ed_ext<REENTER, NOMREQ_EN>(op, step);
		illegal_2(0xed, op);
		return false;

	case 1:
		switch (z)
		{
		case 0: // IN r,(C)
			switch (step)
			{
			case ACC(1, m_iorq_cycles, TDAT8 = m_io.read_interruptible(BC))
				[[fallthrough]];
			case 2:
				{
					QT = 0;
					// keep C
					m_f.s_val = m_f.z_val = m_f.pv_val = TDAT8;
					m_f.yx_val = TDAT8;
					m_f.h_val = m_f.n = 0;
				}
				if (y != 6)
					R8(y) = TDAT8;
				WZ = BC + 1;
			}
			return false;

		case 1: // OUT (C),r
			if constexpr (Derived::IS_R800)
			{
				if (y == 6) { illegal_2(0xed, op); return false; }
			}
			switch (step)
			{
			case 1:
				TDAT8 = (y == 6) ? 0 : R8(y);
				[[fallthrough]];
			case ACC(2, m_iorq_cycles, m_io.write_interruptible(BC, TDAT8))
				[[fallthrough]];
			case 3:
				WZ = BC + 1;
			}
			return false;

		case 2: // SBC/ADC HL,rp
			return (y & 1) ? adc_sbc_hl_rp<Derived, REENTER, true, NOMREQ_EN>(op, step, y >> 1) : adc_sbc_hl_rp<Derived, REENTER, false, NOMREQ_EN>(op, step, y >> 1);

		case 3: // LD (nn),rp / LD rp,(nn)
			return (y & 1) ? ld_rp_nn<Derived, REENTER, MODE_ED>(op, step, R16(y >> 1)) : ld_nn_rp<Derived, REENTER, MODE_ED>(op, step, R16(y >> 1));

		case 4: // NEG
			if constexpr (Derived::IS_R800)
			{
				if (y != 0) { illegal_2(0xed, op); return false; }
			}
			neg();
			return false;

		case 5: // RETI / RETN
			if constexpr (Derived::IS_R800)
			{
				if (y > 1) { illegal_2(0xed, op); return false; }
			}
			return reti_retn<Derived, REENTER>(op, step, y & 1);

		case 6: // IM 0/1/2
			if constexpr (Derived::IS_R800)
				return static_cast<Derived *>(this)->template decode_ed_ext<REENTER, NOMREQ_EN>(op, step);
			switch (y & 3)
			{
			default: m_im = 2; break;
			case 0:
			case 1:  m_im = 0; break;
			case 2:  m_im = 1; break;
			}
			return false;

		default: // z = 7
			switch (y)
			{
			case 0: // LD I,A
			case 1: // LD R,A
				if constexpr (Derived::IS_R800)
				{
					if (y == 0) I = A; else { R = A; R2 = A & 0x80; }
					return false;
				}
				switch (step)
				{
				case NOMREQ(1, IR_ADDR)
					[[fallthrough]];
				case 2:
					if (y == 0) I = A; else { R = A; R2 = A & 0x80; }
				}
				return false;

			case 2: // LD A,I
			case 3: // LD A,R
				if constexpr (Derived::IS_R800)
				{
					A = (y == 2) ? I : ((R & 0x7f) | R2);
					{
						QT = 0;
						m_f.s_val = m_f.z_val = A;
						m_f.yx_val = A;
						m_f.h_val = m_f.n = 0;
						m_f.pv_val = !m_iff2;
					}
					if (HAS_LDAIR_QUIRK)
						set_service_attention<SA_AFTER_LDAIR, 1>();
					return false;
				}
				switch (step)
				{
				case NOMREQ(1, IR_ADDR)
					[[fallthrough]];
				case 2:
					A = (y == 2) ? I : ((R & 0x7f) | R2);
					{
						QT = 0;
						// keep C
						m_f.s_val = m_f.z_val = A;
						m_f.yx_val = A;
						m_f.h_val = m_f.n = 0;
						m_f.pv_val = !m_iff2;
					}
					if (HAS_LDAIR_QUIRK)
						set_service_attention<SA_AFTER_LDAIR, 1>();
				}
				return false;

			case 4: // RRD
			case 5: // RLD
				switch (step)
				{
				case ACC(1, m_mreq_cycles, TDAT8 = static_cast<Derived *>(this)->Derived::data_read(HL))
					[[fallthrough]];
				case 2:
					WZ = HL + 1;
					[[fallthrough]];
				case NOMREQ4(3, HL)
					[[fallthrough]];
				case 7:
					TDAT_H = TDAT8;
					if (y == 4) TDAT8 = (TDAT8 >> 4) | (A << 4);
					else        TDAT8 = (TDAT8 << 4) | (A & 0x0f);
					[[fallthrough]];
				case ACC(8, m_mreq_cycles, static_cast<Derived *>(this)->Derived::data_write(HL, TDAT8))
					[[fallthrough]];
				case 9:
					A = (y == 4) ? ((A & 0xf0) | (TDAT_H & 0x0f)) : ((A & 0xf0) | (TDAT_H >> 4));
					{
						QT = 0;
						// keep C
						m_f.s_val = m_f.z_val = m_f.pv_val = A;
						m_f.yx_val = A;
						m_f.h_val = m_f.n = 0;
					}
				}
				return false;

			default:
				if constexpr (Derived::HAS_ED_EXT)
					return static_cast<Derived *>(this)->template decode_ed_ext<REENTER, NOMREQ_EN>(op, step);
				illegal_2(0xed, op);
				return false;
			}
		}

	case 2: // block instructions
		if (y < 4 || z > 3)
		{
			if constexpr (Derived::HAS_ED_EXT)
				return static_cast<Derived *>(this)->template decode_ed_ext<REENTER, NOMREQ_EN>(op, step);
			illegal_2(0xed, op);
			return false;
		}
		switch (z)
		{
		default: return BLOCK(outi);
		case 0:  return BLOCK(ldi);
		case 1:  return BLOCK(cpi);
		case 2:  return BLOCK(ini);
		}
	}
}

template <typename Derived>
void z80_device::init_exec_fn()
{
	if (!m_nomreq_cb.isunset())
		m_exec_fn = m_refresh_cb.isunset() ? &z80_device::execute_run_impl<Derived, true, false> : &z80_device::execute_run_impl<Derived, true, true>;
	else
		m_exec_fn = m_refresh_cb.isunset() ? &z80_device::execute_run_impl<Derived, false, false> : &z80_device::execute_run_impl<Derived, false, true>;
}

#endif // MAME_CPU_Z80_Z80_IPP
