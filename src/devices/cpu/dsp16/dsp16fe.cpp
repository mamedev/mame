// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series instruction analyser

***************************************************************************/

#include "emu.h"
#include "dsp16fe.h"

#include "cpu/drcfe.ipp"

#include <iostream>
#include <utility>


/***********************************************************************
    logging helpers
***********************************************************************/

void dsp16_device_base::opcode_desc::log_flags(std::ostream &stream) const
{
	// branches and branch targets
	stream << (is_unconditional_branch() ? 'U' : is_conditional_branch() ? 'C' : '.');
	stream << (intrablock_branch() ? 'i' : '.');
	stream << (is_branch_target() ? 'B' : '.');

	// modes
	stream << (can_change_modes() ? 'M' : '.');

	// memory access
	stream << (reads_memory() ? (writes_memory() ? '+' : 'R') : writes_memory() ? 'W' : '.');

	// TLB validation
	stream << (validate_tlb() ? 'V' : '.');

	// re-dispatch
	stream << (redispatch() ? 'R' : '.');
}

void dsp16_device_base::opcode_desc::log_registers_used(std::ostream &stream) const
{
	stream << "[use:";
	log_register_list(stream, regin, nullptr);
	stream << ']';
}

void dsp16_device_base::opcode_desc::log_registers_modified(std::ostream &stream) const
{
	stream << "[mod:";
	log_register_list(stream, regout, &regreq);
	stream << ']';
}

void dsp16_device_base::opcode_desc::log_register_list(std::ostream &stream, regmask const &regs, regmask const *nostar)
{
	static constexpr std::pair<u8, char const *> REG_MAP[] = {
			{ REG_BIT_XAAU_PT,     "pt"   },
			{ REG_BIT_XAAU_PR,     "pr"   },
			{ REG_BIT_XAAU_PI,     "pi"   },
			{ REG_BIT_XAAU_I,      "i"    },
			{ REG_BIT_YAAU_R0,     "r0"   },
			{ REG_BIT_YAAU_R1,     "r1"   },
			{ REG_BIT_YAAU_R2,     "r2"   },
			{ REG_BIT_YAAU_R3,     "r3"   },
			{ REG_BIT_YAAU_RB,     "rb"   },
			{ REG_BIT_YAAU_RE,     "re"   },
			{ REG_BIT_YAAU_J,      "j"    },
			{ REG_BIT_YAAU_K,      "k"    },
			{ REG_BIT_DAU_X,       "x"    },
			{ REG_BIT_DAU_Y,       "y"    },
			{ REG_BIT_DAU_P,       "p"    },
			{ REG_BIT_DAU_A0,      "a0"   },
			{ REG_BIT_DAU_A1,      "a1"   },
			{ REG_BIT_DAU_C0,      "c0"   },
			{ REG_BIT_DAU_C1,      "c1"   },
			{ REG_BIT_DAU_C2,      "c2"   },
			{ REG_BIT_DAU_AUC,     "auc"  },
			{ REG_BIT_DAU_PSW_LMI, "lmi"  },
			{ REG_BIT_DAU_PSW_LEQ, "leq"  },
			{ REG_BIT_DAU_PSW_LLV, "llv"  },
			{ REG_BIT_DAU_PSW_LMV, "lmv"  },
			{ REG_BIT_PIO_PIOC,    "pioc" } };

	bool first(true);
	for (auto [bit, name] : REG_MAP)
	{
		if (regs[bit])
		{
			if (!first)
				stream << ' ';
			first = false;
			stream << name;
			if (nostar && !(*nostar)[bit])
				stream << '*';
		}
	}
}

/***********************************************************************
    flag manipulation helpers
***********************************************************************/

void dsp16_device_base::opcode_desc::flag_r(regmask &flags, u16 op)
{
	u8 const r(op_r(op));
	switch (r)
	{
	case 0x00: // r0 (u)
	case 0x01: // r1 (u)
	case 0x02: // r2 (u)
	case 0x03: // r3 (u)
	case 0x04: // j (s)
	case 0x05: // k (s)
	case 0x06: // rb (u)
	case 0x07: // re (u)
	case 0x08: // pt
	case 0x09: // pr
	case 0x0b: // i (s)
	case 0x10: // x
	case 0x11: // y
	case 0x13: // auc (u)
	case 0x15: // c0 (s)
	case 0x16: // c1 (s)
	case 0x17: // c2 (s)
	case 0x1c: // pioc
		flag_reg(flags, r);
		break;
	case 0x0a: // pi
		// FIXME: mode-sensitive and resets PRNG on write
		flag_reg(flags, REG_BIT_XAAU_PI);
		break;
	case 0x12: // yl
		flag_reg(flags, REG_BIT_DAU_Y);
		break;
	case 0x14: // psw
		flag_reg(flags, REG_BIT_DAU_A0, REG_BIT_DAU_A1, REG_BIT_DAU_PSW_LMI, REG_BIT_DAU_PSW_LEQ, REG_BIT_DAU_PSW_LLV, REG_BIT_DAU_PSW_LMV);
		break;
	case 0x18: // sioc
	case 0x19: // srta
	case 0x1a: // sdx
	case 0x1b: // tdms
	case 0x1d: // pdx0
	case 0x1e: // pdx1
		break;
	default:
		set_invalid_opcode();
	}
}

/***********************************************************************
    construction/destruction
***********************************************************************/

dsp16_device_base::frontend::frontend(dsp16_device_base &host, u32 window_start, u32 window_end, u32 max_sequence)
	: drc_frontend_base(host.space_config(AS_PROGRAM)->page_shift(), window_start, window_end, max_sequence)
	, m_host(host)
{
}

dsp16_device_base::frontend::~frontend()
{
}

/***********************************************************************
    drc_frontend implementation
***********************************************************************/

dsp16_device_base::opcode_desc const *dsp16_device_base::frontend::describe_code(offs_t startpc)
{
	return do_describe_code(
			[this] (opcode_desc &desc, opcode_desc const *prev) { return describe(desc, prev); },
			startpc);
}

bool dsp16_device_base::frontend::describe_cache_loop(std::span<opcode_desc> descs, u16 pcbase, std::span<u16 const> opcodes)
{
	return describe_cache_loop(descs, pcbase, [&opcodes] (opcode_desc &desc, u16 i) { return opcodes[i]; });
}

bool dsp16_device_base::frontend::describe(opcode_desc &desc, opcode_desc const *prev)
{
	// most instructions are one word long and run in one machine cycle
	desc.length = 1U;

	u16 const op(m_host.m_pcache.read_word(desc.pc));
	desc.opcode[0] = op;
	switch (op >> 11)
	{
	case 0x00: // goto JA
	case 0x01:
	case 0x10: // call JA
	case 0x11:
		desc.targetpc = (desc.pc & XAAU_I_EXT) | (op_ja(op) & XAAU_I_MASK);
		desc.set_is_unconditional_branch();
		desc.set_end_sequence();
		if (BIT(op, 15))
			desc.set_xaau_pr_modified();
		return true;

	case 0x02: // R = M
	case 0x03:
		desc.set_yaau_r_modified(((op >> 9) & 0x0007U) ^ 0x0004U); // relies on order of values
		return true;

	case 0x04: // F1 ; Y = a1[l]
	case 0x1c: // F1 ; Y = a0[l]
		desc.set_dau_a_used(BIT(~op, 14));
		desc.set_dau_auc_used();
		describe_f1(desc, op);
		describe_y(desc, op, false, true);
		return true;

	case 0x05: // F1 ; Z : aT[l]
		desc.set_dau_a_used(op_d(op) ? 0 : 1);
		desc.set_dau_auc_used();
		desc.set_dau_a_modified(op_d(op) ? 0 : 1);
		describe_f1(desc, op);
		describe_z(desc, op);
		return true;

	case 0x06: // F1 ; Y
		describe_f1(desc, op);
		describe_y(desc, op, false, false);
		return true;

	case 0x07: // F1 ; aT[l] = Y
		desc.set_dau_a_used(op_d(op) ? 0 : 1);
		desc.set_dau_auc_used();
		desc.set_dau_a_modified(op_d(op) ? 0 : 1);
		describe_f1(desc, op);
		describe_y(desc, op, true, false);
		return true;

	case 0x08: // aT = R
		if (op & 0x000fU) // reserved field?
			desc.set_invalid_opcode();
		desc.set_r_used(op);
		desc.set_dau_a_modified(op_d(op) ? 0 : 1);
		return true;

	case 0x09: // R = a0
	case 0x0b: // R = a1
		if (op & 0x000fU) // reserved field?
			desc.set_invalid_opcode();
		desc.set_dau_a_used(BIT(op, 12));
		desc.set_dau_auc_used();
		desc.set_r_modified(op);
		return true;

	case 0x0a: // R = N
		desc.length = 2U;
		desc.opcode[1] = read_imm(desc);
		if (op & 0x000fU) // reserved field?
			desc.set_invalid_opcode();
		desc.set_r_modified(op);
		return true;

	case 0x0c: // Y = R
		if (op & 0x0400U) // reserved field?
			desc.set_invalid_opcode();
		desc.set_r_used(op);
		describe_y(desc, op, false, true);
		return true;

	case 0x0d: // Z : R
		desc.set_r_used(op);
		desc.set_r_modified(op);
		describe_z(desc, op);
		return true;

	case 0x0e: // do K { instre1...instrNI } # redo K
		if (op_ni(op))
			return describe_do(desc, op);
		else
			return describe_redo(desc, op);

	case 0x0f: // R = Y
		if (op & 0x0400U) // reserved field?
			desc.set_invalid_opcode();
		desc.set_r_modified(op);
		describe_y(desc, op, true, false);
		return true;

	case 0x12: // ifc CON F2
		desc.set_dau_a_used(op_d(op));
		desc.set_dau_c_used(1);
		desc.set_dau_psw_flags_used();
		desc.set_dau_c_modified(1);
		desc.set_dau_c_modified(2);
		describe_con(desc, op, false);
		describe_f2(desc, op);
		return true;

	case 0x13: // if CON F2
		if ((op_con(op) >> 1) != 0x7U)
		{
			desc.set_dau_a_used(op_d(op));
			desc.set_dau_psw_flags_used();
		}
		describe_con(desc, op, true);
		if (op_con(op) != 0x0fU)
			describe_f2(desc, op);
		return true;

	case 0x14: // F1 ; Y = y[l]
		desc.set_dau_y_used();
		describe_f1(desc, op);
		describe_y(desc, op, false, true);
		return true;

	case 0x15: // F1 ; Z : y[l]
		desc.set_dau_y_used();
		desc.set_dau_y_modified();
		if (op_x(op))
			desc.set_dau_auc_used();
		describe_f1(desc, op);
		describe_z(desc, op);
		return true;

	case 0x16: // F1 ; x = Y
		desc.set_dau_x_modified();
		describe_f1(desc, op);
		describe_y(desc, op, true, false);
		return true;

	case 0x17: // F1 ; y[l] = Y
		desc.set_dau_y_used();
		desc.set_dau_y_modified();
		if (op_x(op))
			desc.set_dau_auc_used();
		describe_f1(desc, op);
		describe_y(desc, op, true, false);
		return true;

	case 0x18: // goto B
		return describe_goto_b(desc, op);

	case 0x19: // F1 ; y = a0 ; x = *pt++[i]
	case 0x1b: // F1 ; y = a1 ; x = *pt++[i]
		if (op & 0x000fU)
			desc.set_invalid_opcode();
		desc.set_dau_a_used(BIT(op, 12));
		desc.set_dau_auc_used();
		desc.set_dau_y_modified();
		describe_f1(desc, op);
		describe_x(desc, op);
		return true;

	case 0x1a: // if CON # icall
		if (op & 0x03e0U) // reserved field?
			desc.set_invalid_opcode();
		if (BIT(op, 10))
			return describe_icall(desc, op);
		else
			return describe_if_con(desc, op);

	case 0x1d: // F1 ; Z : y ; x = *pt++[i]
		desc.set_dau_y_used();
		desc.set_dau_auc_used();
		desc.set_dau_y_modified();
		describe_f1(desc, op);
		describe_x(desc, op);
		describe_z(desc, op);
		return true;

	case 0x1e: // Reserved
		desc.set_invalid_opcode();
		return true;

	case 0x1f: // F1 ; y = Y ; x = *pt++[i]
		desc.set_dau_y_used();
		desc.set_dau_auc_used();
		desc.set_dau_y_modified();
		describe_f1(desc, op);
		describe_x(desc, op);
		describe_y(desc, op, true, false);
		return true;
	};

	return false;
}

/***********************************************************************
    program fetch helpers
***********************************************************************/

u16 dsp16_device_base::frontend::read_op(opcode_desc const &desc, u16 offset)
{
	return m_host.m_pcache.read_word((desc.pc & XAAU_I_EXT) | ((desc.pc + offset) & XAAU_I_MASK));
}

/***********************************************************************
    non-trivial instruction helpers
***********************************************************************/

bool dsp16_device_base::frontend::describe_goto_b(opcode_desc &desc, u16 op)
{
	if (op & 0x00ffU)
		desc.set_invalid_opcode();
	desc.targetpc = BRANCH_TARGET_DYNAMIC;
	desc.set_is_unconditional_branch();
	desc.set_end_sequence();
	switch (op_b(op))
	{
	case 0x0: // return
		desc.set_xaau_pr_used();
		break;
	case 0x1: // ireturn
		desc.set_can_change_modes(); // FIXME: is this flag useful for a switch in/out of interrupt service mode?
		desc.set_xaau_pi_used();
		break;
	case 0x2: // goto pt
		desc.set_xaau_pt_used();
		break;
	case 0x3: // call pt
		desc.set_xaau_pt_used();
		desc.set_xaau_pr_modified();
		break;
	case 0x4: // Reserved
	case 0x5:
	case 0x6:
	case 0x7:
		desc.set_invalid_opcode();
		break;
	}
	return true;
}

bool dsp16_device_base::frontend::describe_if_con(opcode_desc &desc, u16 op)
{
	// look ahead and see if the next instruction can be predicated
	u16 const next(read_imm(desc));
	switch (next >> 11)
	{
	case 0x00: // goto JA
	case 0x01:
	case 0x10: // call JA
	case 0x11:
		desc.length = 2U;
		desc.opcode[1] = next;
		switch (op_con(op))
		{
		case 0xe: // true
			desc.targetpc = (desc.pc & XAAU_I_EXT) | (op_ja(next) & XAAU_I_MASK);
			desc.set_is_unconditional_branch();
			desc.set_end_sequence();
			if (BIT(next, 15))
				desc.set_xaau_pr_modified();
			break;
		case 0xf: // false
			break;
		default:
			desc.targetpc = (desc.pc & XAAU_I_EXT) | (op_ja(next) & XAAU_I_MASK);
			desc.set_is_conditional_branch();
			if (BIT(next, 15))
				desc.set_xaau_pr_modified();
		}
		break;

	case 0x18: // goto B
		desc.length = 2U;
		desc.opcode[1] = next;
		if (op_b(next) == 0x1)
		switch (op_b(next))
		{
		case 0x0: // return
		case 0x2: // goto pt
		case 0x3: // call pt
			break;
		case 0x1: // can't predicate ireturn?
		case 0x4: // Reserved
		case 0x5:
		case 0x6:
		case 0x7:
			desc.set_invalid_opcode();
			break;
		}
		if (op_b(next) == 0x1) // can't predicate ireturn?
		{
			desc.targetpc = BRANCH_TARGET_DYNAMIC;
			desc.set_is_unconditional_branch(); // FIXME: confirm appropriate flags
			desc.set_end_sequence();
			desc.set_can_change_modes();
			desc.set_xaau_pi_used();
		}
		else
		{
			switch (op_con(op))
			{
			case 0xe: // true
				desc.targetpc = BRANCH_TARGET_DYNAMIC;
				desc.set_is_unconditional_branch();
				desc.set_end_sequence();
				switch (op_b(next))
				{
				case 0x0: // return
					desc.set_xaau_pr_used();
					break;
				case 0x2: // goto pt
					desc.set_xaau_pt_used();
					break;
				case 0x3: // call pt
					desc.set_xaau_pt_used();
					desc.set_xaau_pr_modified();
					break;
				}
				break;
			case 0xf: // false
				break;
			default:
				desc.targetpc = BRANCH_TARGET_DYNAMIC;
				desc.set_is_conditional_branch();
				switch (op_b(next))
				{
				case 0x0: // return
					desc.set_xaau_pr_used();
					break;
				case 0x2: // goto pt
					desc.set_xaau_pt_used();
					break;
				case 0x3: // call pt
					desc.set_xaau_pt_used();
					desc.set_xaau_pr_modified();
					break;
				}
			}
		}
		break;

	default:
		desc.set_invalid_opcode(); // can't predicate things that aren't branches?
	}
	describe_con(desc, op, true);
	return true;
}

bool dsp16_device_base::frontend::describe_icall(opcode_desc &desc, u16 op)
{
	if (0x000eU != op_con(op)) // CON must be true for icall?
		desc.set_invalid_opcode();
	switch (op_con(op))
	{
	case 0xe: // true
		desc.targetpc = 0x0002U;
		desc.set_is_unconditional_branch(); // FIXME: confirm appropriate flags
		desc.set_end_sequence();
		desc.set_can_change_modes();
		break;
	case 0xf: // false
		break;
	default:
		desc.targetpc = 0x0002U;
		desc.set_is_unconditional_branch(); // FIXME: confirm appropriate flags
		desc.set_end_sequence();
		desc.set_can_change_modes();
	}
	describe_con(desc, op, true);
	return true;
}

bool dsp16_device_base::frontend::describe_do(opcode_desc &desc, u16 op)
{
	u16 const ni(op_ni(op)), k(op_k(op));
	if (2U > k) // p3-25: "The iteration count can be between 2 and 127, inclusive"
		desc.set_invalid_opcode();
	desc.length = ni + 1;
	desc.cache_descriptions.resize(ni);
	if (!describe_cache_loop(desc.cache_descriptions, (desc.pc & XAAU_I_EXT) | ((desc.pc + 1) & XAAU_I_MASK), [this] (opcode_desc &desc, u16 i) { return read_op(desc); }))
	{
		desc.set_invalid_opcode();
		m_cache_valid = false;
		return false; // not going to get into what happens if you cache ineligible instructions
	}

	for (u16 i = ni; 0U < i--; )
	{
		opcode_desc &next(desc.cache_descriptions[i]);
		desc.regin &= ~next.regout;
		desc.regin |= next.regin;
		desc.regout |= next.regout;
		if (next.reads_memory())
			desc.set_reads_memory();
		if (next.writes_memory())
			desc.set_writes_memory();
	}

	m_cache_regin = desc.regin;
	m_cache_regout = desc.regout;
	m_cache_reads_memory = desc.reads_memory();
	m_cache_writes_memory = desc.writes_memory();
	m_cache_valid = true;

	return true;
}

bool dsp16_device_base::frontend::describe_redo(opcode_desc &desc, u16 op)
{
	u16 const k(op_k(op));
	if (2U > k) // p3-25: "The iteration count can be between 2 and 127, inclusive"
		desc.set_invalid_opcode();

	// assume this uses and changes everything possible
	desc.set_xaau_pt_used();
	desc.set_xaau_pr_used();
	desc.set_xaau_pi_used();
	desc.set_xaau_i_used();
	for (unsigned n = 0U; 4U > n; ++n)
		desc.set_yaau_r_used(n);
	desc.set_yaau_rb_used();
	desc.set_yaau_re_used();
	desc.set_yaau_j_used();
	desc.set_yaau_k_used();
	desc.set_dau_x_used();
	desc.set_dau_y_used();
	desc.set_dau_p_used();
	desc.set_dau_a_used(0);
	desc.set_dau_a_used(1);
	desc.set_dau_c_used(0);
	desc.set_dau_c_used(1);
	desc.set_dau_c_used(2);
	desc.set_dau_auc_used();
	desc.set_dau_psw_lmi_used();
	desc.set_dau_psw_leq_used();
	desc.set_dau_psw_llv_used();
	desc.set_dau_psw_lmv_used();
	desc.set_xaau_pt_modified();
	desc.set_xaau_pr_modified();
	desc.set_xaau_pi_modified();
	desc.set_xaau_i_modified();
	for (unsigned n = 0U; 4U > n; ++n)
		desc.set_yaau_r_modified(n);
	desc.set_yaau_rb_modified();
	desc.set_yaau_re_modified();
	desc.set_yaau_j_modified();
	desc.set_yaau_k_modified();
	desc.set_dau_x_modified();
	desc.set_dau_y_modified();
	desc.set_dau_p_modified();
	desc.set_dau_a_modified(0);
	desc.set_dau_a_modified(1);
	desc.set_dau_c_modified(0);
	desc.set_dau_c_modified(1);
	desc.set_dau_c_modified(2);
	desc.set_dau_auc_modified();
	desc.set_dau_psw_lmi_modified();
	desc.set_dau_psw_leq_modified();
	desc.set_dau_psw_llv_modified();
	desc.set_dau_psw_lmv_modified();
	return true;
}

/***********************************************************************
    cache loop helpers
***********************************************************************/

template <typename T>
bool dsp16_device_base::frontend::describe_cache_loop(std::span<opcode_desc> descs, u16 pcbase, T &&read)
{
	for (u16 i = 0; descs.size() > i; ++i)
	{
		opcode_desc &next(descs[i]);
		next.reset((pcbase & XAAU_I_EXT) | ((pcbase + i) & XAAU_I_MASK), false);
		next.length = 1U;
		if ((i + 1) == descs.size())
			next.set_last_loop_instruction();

		u16 const next_op(read(next, i));
		next.opcode[0] = next_op;
		switch (next_op >> 11)
		{
		case 0x02: // R = M
		case 0x03:
			next.set_yaau_r_modified(((next_op >> 9) & 0x0007U) ^ 0x0004U); // relies on order of values
			break;

		case 0x04: // F1 ; Y = a1[l]
		case 0x1c: // F1 ; Y = a0[l]
			next.set_dau_a_used(BIT(~next_op, 14));
			next.set_dau_auc_used();
			describe_f1(next, next_op);
			describe_y(next, next_op, false, true);
			break;

		case 0x05: // F1 ; Z : aT[l]
			next.set_dau_a_used(op_d(next_op) ? 0 : 1);
			next.set_dau_auc_used();
			next.set_dau_a_modified(op_d(next_op) ? 0 : 1);
			describe_f1(next, next_op);
			describe_z(next, next_op);
			break;

		case 0x06: // F1 ; Y
			describe_f1(next, next_op);
			describe_y(next, next_op, false, false);
			break;

		case 0x07: // F1 ; aT[l] = Y
			next.set_dau_a_used(op_d(next_op) ? 0 : 1);
			next.set_dau_auc_used();
			next.set_dau_a_modified(op_d(next_op) ? 0 : 1);
			describe_f1(next, next_op);
			describe_y(next, next_op, true, false);
			break;

		case 0x08: // aT = R
			if (next_op & 0x000fU) // reserved field?
				next.set_invalid_opcode();
			next.set_r_used(next_op);
			next.set_dau_a_modified(op_d(next_op) ? 0 : 1);
			break;

		case 0x09: // R = a0
		case 0x0b: // R = a1
			if (next_op & 0x000fU) // reserved field?
				next.set_invalid_opcode();
			next.set_dau_a_used(BIT(next_op, 12));
			next.set_dau_auc_used();
			next.set_r_modified(next_op);
			break;

		case 0x0c: // Y = R
			if (next_op & 0x0400U) // reserved field?
				next.set_invalid_opcode();
			next.set_r_used(next_op);
			describe_y(next, next_op, false, true);
			break;

		case 0x0d: // Z : R
			next.set_r_used(next_op);
			next.set_r_modified(next_op);
			describe_z(next, next_op);
			break;

		case 0x0f: // R = Y
			if (next_op & 0x0400U) // reserved field?
				next.set_invalid_opcode();
			next.set_r_modified(next_op);
			describe_y(next, next_op, true, false);
			break;

		case 0x12: // ifc CON F2
			next.set_dau_a_used(op_d(next_op));
			next.set_dau_c_used(1);
			next.set_dau_psw_flags_used();
			next.set_dau_c_modified(1);
			next.set_dau_c_modified(2);
			describe_con(next, next_op, false);
			describe_f2(next, next_op);
			break;

		case 0x13: // if CON F2
			if ((op_con(next_op) >> 1) != 0x7U)
			{
				next.set_dau_a_used(op_d(next_op));
				next.set_dau_psw_flags_used();
			}
			describe_con(next, next_op, true);
			if (op_con(next_op) != 0x0fU)
				describe_f2(next, next_op);
			break;

		case 0x14: // F1 ; Y = y[l]
			next.set_dau_y_used();
			describe_f1(next, next_op);
			describe_y(next, next_op, false, true);
			break;

		case 0x15: // F1 ; Z : y[l]
			next.set_dau_y_used();
			next.set_dau_y_modified();
			if (op_x(next_op))
				next.set_dau_auc_used();
			describe_f1(next, next_op);
			describe_z(next, next_op);
			break;

		case 0x16: // F1 ; x = Y
			next.set_dau_x_modified();
			describe_f1(next, next_op);
			describe_y(next, next_op, true, false);
			break;

		case 0x17: // F1 ; y[l] = Y
			next.set_dau_y_used();
			next.set_dau_y_modified();
			if (op_x(next_op))
				next.set_dau_auc_used();
			describe_f1(next, next_op);
			describe_y(next, next_op, true, false);
			break;

		case 0x19: // F1 ; y = a0 ; x = *pt++[i]
		case 0x1b: // F1 ; y = a1 ; x = *pt++[i]
			if (0U < i)
				descs[i - 1].set_overlap_rom_data_read();
			if (next_op & 0x000fU)
				next.set_invalid_opcode();
			next.set_dau_a_used(BIT(next_op, 12));
			next.set_dau_auc_used();
			next.set_dau_y_modified();
			describe_f1(next, next_op);
			describe_x(next, next_op);
			break;

		case 0x1d: // F1 ; Z : y ; x = *pt++[i]
			next.set_dau_y_used();
			next.set_dau_auc_used();
			next.set_dau_y_modified();
			describe_f1(next, next_op);
			describe_x(next, next_op);
			describe_z(next, next_op);
			break;

		case 0x1f: // F1 ; y = Y ; x = *pt++[i]
			if (0U < i)
				descs[i - 1].set_overlap_rom_data_read();
			next.set_dau_y_used();
			next.set_dau_auc_used();
			next.set_dau_y_modified();
			describe_f1(next, next_op);
			describe_x(next, next_op);
			describe_y(next, next_op, true, false);
			break;

		case 0x00: // goto JA
		case 0x01:
		case 0x10: // call JA
		case 0x11:
		case 0x0a: // R = N
		case 0x0e: // do K { instre1...instrNI } # redo K
		case 0x18: // goto B
		case 0x1a: // if CON # icall
		case 0x1e: // Reserved
			return false; // not going to get into what happens if you cache ineligible instructions
		}
	}

	switch (descs[0].opcode[0] >> 11)
	{
	case 0x19: // F1 ; y = a0 ; x = *pt++[i]
	case 0x1b: // F1 ; y = a1 ; x = *pt++[i]
	case 0x1f: // F1 ; y = Y ; x = *pt++[i]
		descs.back().set_overlap_rom_data_read();
		break;
	}

	opcode_desc::regmask reqmask;
	reqmask.set();
	for (u16 i = descs.size(); 0U < i--; )
	{
		opcode_desc &next(descs[i]);
		next.regreq = next.regout & reqmask;
		reqmask &= ~next.regout;
		reqmask |= next.regin;
	}

	return true;
}

/***********************************************************************
    sub-operation helpers
***********************************************************************/

void dsp16_device_base::frontend::describe_con(opcode_desc &desc, u16 op, bool inc)
{
	u16 const con(op_con(op));
	switch (con >> 1)
	{
	case 0x0: // mi/pl
		desc.set_dau_psw_lmi_used();
		break;
	case 0x1: // eq/ne
		desc.set_dau_psw_leq_used();
		break;
	case 0x2: // lvs/lvc
		desc.set_dau_psw_llv_used();
		break;
	case 0x3: // mvs/mvc
		desc.set_dau_psw_lmv_used();
		break;
	case 0x8: // gt/le
		desc.set_dau_psw_lmi_used();
		desc.set_dau_psw_leq_used();
		break;
	case 0x4: // heads/tails
		throw emu_fatalerror("%s(%s): unimplemented CON value %02X (PC = %04X)", m_host.shortname(), m_host.tag(), con, desc.pc);
	case 0x5: // c0ge/c0lt
	case 0x6: // c1ge/c1lt
		{

			u8 const c((con >> 1) - 0x05);
			desc.set_dau_c_used(c);
			if (inc)
				desc.set_dau_c_modified(c);
		}
		break;
	case 0x7: // true/false
		break;
	default:
		desc.set_invalid_opcode();
	}
}

void dsp16_device_base::frontend::describe_f1(opcode_desc &desc, u16 op)
{
	u16 const s(op_s(op));
	u16 const d(op_d(op));
	u16 const f1(op_f1(op));
	switch (f1)
	{
	case 0x0: // aD = p ; p = x*y
	case 0x1: // aD = aS + p ; p = x*y
	case 0x3: // aD = aS - p ; p = x*y
	case 0x4: // aD = p
	case 0x5: // aD = aS + p
	case 0x7: // aD = aS - p
		if (f1 & 0x3U)
			desc.set_dau_a_used(s);
		desc.set_dau_p_used();
		desc.set_dau_auc_used();
		desc.set_dau_a_modified(d);
		desc.set_dau_psw_flags_modified();
		if (!(f1 & 0x4U))
		{
			desc.set_dau_x_used();
			desc.set_dau_y_used();
			desc.set_dau_p_modified();
		}
		break;
	case 0x2: // p = x*y
		desc.set_dau_x_used();
		desc.set_dau_y_used();
		desc.set_dau_p_modified();
		break;
	case 0x6: // NOP
		break;
	case 0x8: // aD = aS | y
	case 0x9: // aD = aS ^ y
	case 0xd: // aD = aS + y
	case 0xe: // aD = aS & y
	case 0xf: // aD = aS - y
		desc.set_dau_a_used(s);
		desc.set_dau_y_used();
		desc.set_dau_a_modified(d);
		desc.set_dau_psw_flags_modified();
		break;
	case 0xa: // aS & y
	case 0xb: // aS - y
	case 0xc: // aD = y
		desc.set_dau_a_used(s);
		desc.set_dau_y_used();
		desc.set_dau_psw_flags_modified();
		break;
	}
}

void dsp16_device_base::frontend::describe_f2(opcode_desc &desc, u16 op)
{
	u16 const s(op_s(op));
	u16 const d(op_d(op));
	switch (op_f2(op))
	{
	case 0x0: // aD = aS >> 1
	case 0x1: // aD = aS << 1
	case 0x2: // aD = aS >> 4
	case 0x3: // aD = aS << 4
	case 0x4: // aD = aS >> 8
	case 0x5: // aD = aS << 8
	case 0x6: // aD = aS >> 16
	case 0x7: // aD = aS << 16
	case 0x9: // aDh = aSh + 1
	case 0xb: // aD = rnd(aS)
	case 0xd: // aD = aS + 1
	case 0xe: // aD = aS
	case 0xf: // aD = -aS
		desc.set_dau_a_used(s);
		desc.set_dau_a_modified(d);
		desc.set_dau_psw_flags_modified();
		break;
	case 0x8: // aD = p
		desc.set_dau_p_used();
		desc.set_dau_auc_used();
		desc.set_dau_a_modified(d);
		desc.set_dau_psw_flags_modified();
		break;
	case 0xa: // Reserved
		desc.set_invalid_opcode();
		break;
	case 0xc: // aD = y
		desc.set_dau_y_used();
		desc.set_dau_a_modified(d);
		desc.set_dau_psw_flags_modified();
		break;
	}
}

void dsp16_device_base::frontend::describe_x(opcode_desc &desc, u16 op)
{
	desc.set_reads_memory(); // TODO: is reading ROM the same as memory for dependency purposes?
	desc.set_xaau_pt_used();
	if (op_x(op))
		desc.set_xaau_i_used();
	desc.set_xaau_pt_modified();
	desc.set_dau_x_modified();
}

void dsp16_device_base::frontend::describe_y(opcode_desc &desc, u16 op, bool read, bool write)
{
	u32 const r((op >> 2) & 0x0003U);
	if (read)
		desc.set_reads_memory();
	if (write)
		desc.set_writes_memory();
	switch (op & 0x0003U)
	{
	case 0x0: // *rN
		if (read || write)
			desc.set_yaau_r_used(r);
		break;
	case 0x1: // *rN++
		desc.set_yaau_r_used(r);
		desc.set_yaau_rb_used();
		desc.set_yaau_re_used();
		desc.set_yaau_r_modified(r);
		break;
	case 0x2: // *rN--
		desc.set_yaau_r_used(r);
		desc.set_yaau_r_modified(r);
		break;
	case 0x3: // *rN++j
		desc.set_yaau_r_used(r);
		desc.set_yaau_j_used();
		desc.set_yaau_r_modified(r);
		break;
	}
}

void dsp16_device_base::frontend::describe_z(opcode_desc &desc, u16 op)
{
	u32 const r((op >> 2) & 0x0003U);
	desc.set_reads_memory();
	desc.set_writes_memory();
	desc.set_yaau_r_used(r);
	switch (op & 0x0003U)
	{
	case 0x0: // *rNzp
	case 0x1: // *rNpz
		desc.set_yaau_rb_used();
		desc.set_yaau_re_used();
		break;
	case 0x2: // *rNm2
		break;
	case 0x3: // *rNjk
		desc.set_yaau_j_used();
		desc.set_yaau_k_used();
		break;
	}
	desc.set_yaau_r_modified(r);
}
