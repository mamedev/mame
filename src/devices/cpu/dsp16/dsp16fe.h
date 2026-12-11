// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series instruction analyser

***************************************************************************/
#ifndef MAME_CPU_DSP16_DSP16FE_H
#define MAME_CPU_DSP16_DSP16FE_H

#pragma once

#include "dsp16.h"

#include "cpu/drcfe.h"

#include <algorithm>
#include <iosfwd>
#include <span>
#include <vector>


class dsp16_device_base::opcode_desc : public opcode_desc_base<opcode_desc, 32>
{
public:
	u16 opcode[2];
	std::vector<opcode_desc> cache_descriptions;

	void set_can_change_modes() { m_can_change_modes = true; }
	void set_reads_memory() { m_reads_memory = true; }
	void set_writes_memory() { m_writes_memory = true; }
	void set_last_loop_instruction() { m_last_loop_instruction = true; }
	void set_overlap_rom_data_read() { m_overlap_rom_data_read = true; }

	u16 next_pc() const { return (pc & XAAU_I_EXT) | ((pc + length) & XAAU_I_MASK); }
	bool can_change_modes() const { return m_can_change_modes; }
	bool reads_memory() const { return m_reads_memory; }
	bool writes_memory() const { return m_writes_memory; }
	bool last_loop_instruction() const { return m_last_loop_instruction; }
	bool overlap_rom_data_read() const { return m_overlap_rom_data_read; }

	void reset(offs_t curpc, bool in_delay_slot)
	{
		opcode_desc_base::reset(curpc, in_delay_slot);

		std::fill(std::begin(opcode), std::end(opcode), 0U);
		cache_descriptions.clear();
		m_can_change_modes = false;
		m_reads_memory = false;
		m_writes_memory = false;
		m_last_loop_instruction = false;
		m_overlap_rom_data_read = false;
	}

	// check whether registers are used
	bool xaau_pt_used() const { return regin[REG_BIT_XAAU_PT]; }
	bool xaau_pr_used() const { return regin[REG_BIT_XAAU_PR]; }
	bool xaau_pi_used() const { return regin[REG_BIT_XAAU_PI]; }
	bool xaau_i_used() const { return regin[REG_BIT_XAAU_I]; }
	bool yaau_r_used(unsigned n) const { return regin[REG_BIT_YAAU_R0 + n]; }
	bool yaau_rb_used() const { return regin[REG_BIT_YAAU_RB]; }
	bool yaau_re_used() const { return regin[REG_BIT_YAAU_RE]; }
	bool yaau_j_used() const { return regin[REG_BIT_YAAU_J]; }
	bool yaau_k_used() const { return regin[REG_BIT_YAAU_K]; }
	bool dau_x_used() const { return regin[REG_BIT_DAU_X]; }
	bool dau_y_used() const { return regin[REG_BIT_DAU_Y]; }
	bool dau_p_used() const { return regin[REG_BIT_DAU_P]; }
	bool dau_a_used(unsigned n) const { return regin[REG_BIT_DAU_A0 + n]; }
	bool dau_c_used(unsigned n) const { return regin[REG_BIT_DAU_C0 + n]; }
	bool dau_auc_used() const { return regin[REG_BIT_DAU_AUC]; }
	bool dau_psw_lmi_used() const { return regin[REG_BIT_DAU_PSW_LMI]; }
	bool dau_psw_leq_used() const { return regin[REG_BIT_DAU_PSW_LEQ]; }
	bool dau_psw_llv_used() const { return regin[REG_BIT_DAU_PSW_LLV]; }
	bool dau_psw_lmv_used() const { return regin[REG_BIT_DAU_PSW_LMV]; }
	bool dau_psw_flags_used() const { return regin[REG_BIT_DAU_PSW_LMI] || regin[REG_BIT_DAU_PSW_LEQ] || regin[REG_BIT_DAU_PSW_LLV] || regin[REG_BIT_DAU_PSW_LMV]; }
	bool pio_pioc_used() const { return regin[REG_BIT_PIO_PIOC]; }

	// check whether registers are modified
	bool xaau_pt_modified() const { return regout[REG_BIT_XAAU_PT]; }
	bool xaau_pr_modified() const { return regout[REG_BIT_XAAU_PR]; }
	bool xaau_pi_modified() const { return regout[REG_BIT_XAAU_PI]; }
	bool xaau_i_modified() const { return regout[REG_BIT_XAAU_I]; }
	bool yaau_r_modified(unsigned n) const { return regout[REG_BIT_YAAU_R0 + n]; }
	bool yaau_rb_modified() const { return regout[REG_BIT_YAAU_RB]; }
	bool yaau_re_modified() const { return regout[REG_BIT_YAAU_RE]; }
	bool yaau_j_modified() const { return regout[REG_BIT_YAAU_J]; }
	bool yaau_k_modified() const { return regout[REG_BIT_YAAU_K]; }
	bool dau_x_modified() const { return regout[REG_BIT_DAU_X]; }
	bool dau_y_modified() const { return regout[REG_BIT_DAU_Y]; }
	bool dau_p_modified() const { return regout[REG_BIT_DAU_P]; }
	bool dau_a_modified(unsigned n) const { return regout[REG_BIT_DAU_A0 + n]; }
	bool dau_c_modified(unsigned n) const { return regout[REG_BIT_DAU_C0 + n]; }
	bool dau_auc_modified() const { return regout[REG_BIT_DAU_AUC]; }
	bool dau_psw_lmi_modified() const { return regout[REG_BIT_DAU_PSW_LMI]; }
	bool dau_psw_leq_modified() const { return regout[REG_BIT_DAU_PSW_LEQ]; }
	bool dau_psw_llv_modified() const { return regout[REG_BIT_DAU_PSW_LLV]; }
	bool dau_psw_lmv_modified() const { return regout[REG_BIT_DAU_PSW_LMV]; }
	bool dau_psw_flags_modified() const { return regout[REG_BIT_DAU_PSW_LMI] || regout[REG_BIT_DAU_PSW_LEQ] || regout[REG_BIT_DAU_PSW_LLV] || regout[REG_BIT_DAU_PSW_LMV]; }
	bool pio_pioc_modified() const { return regout[REG_BIT_PIO_PIOC]; }

	// check whether register outputs are required
	bool xaau_pt_required() const { return regreq[REG_BIT_XAAU_PT]; }
	bool xaau_pr_required() const { return regreq[REG_BIT_XAAU_PR]; }
	bool xaau_pi_required() const { return regreq[REG_BIT_XAAU_PI]; }
	bool xaau_i_required() const { return regreq[REG_BIT_XAAU_I]; }
	bool yaau_r_required(unsigned n) const { return regreq[REG_BIT_YAAU_R0 + n]; }
	bool yaau_rb_required() const { return regreq[REG_BIT_YAAU_RB]; }
	bool yaau_re_required() const { return regreq[REG_BIT_YAAU_RE]; }
	bool yaau_j_required() const { return regreq[REG_BIT_YAAU_J]; }
	bool yaau_k_required() const { return regreq[REG_BIT_YAAU_K]; }
	bool dau_x_required() const { return regreq[REG_BIT_DAU_X]; }
	bool dau_y_required() const { return regreq[REG_BIT_DAU_Y]; }
	bool dau_p_required() const { return regreq[REG_BIT_DAU_P]; }
	bool dau_a_required(unsigned n) const { return regreq[REG_BIT_DAU_A0 + n]; }
	bool dau_c_required(unsigned n) const { return regreq[REG_BIT_DAU_C0 + n]; }
	bool dau_auc_required() const { return regreq[REG_BIT_DAU_AUC]; }
	bool dau_psw_lmi_required() const { return regreq[REG_BIT_DAU_PSW_LMI]; }
	bool dau_psw_leq_required() const { return regreq[REG_BIT_DAU_PSW_LEQ]; }
	bool dau_psw_llv_required() const { return regreq[REG_BIT_DAU_PSW_LLV]; }
	bool dau_psw_lmv_required() const { return regreq[REG_BIT_DAU_PSW_LMV]; }
	bool dau_psw_flags_required() const { return regreq[REG_BIT_DAU_PSW_LMI] || regreq[REG_BIT_DAU_PSW_LEQ] || regreq[REG_BIT_DAU_PSW_LLV] || regreq[REG_BIT_DAU_PSW_LMV]; }
	bool pio_pioc_required() const { return regreq[REG_BIT_PIO_PIOC]; }

	// flag registers used as inputs
	void set_xaau_pt_used() { flag_input_reg(REG_BIT_XAAU_PT); }
	void set_xaau_pr_used() { flag_input_reg(REG_BIT_XAAU_PR); }
	void set_xaau_pi_used() { flag_input_reg(REG_BIT_XAAU_PI); }
	void set_xaau_i_used() { flag_input_reg(REG_BIT_XAAU_I); }
	void set_yaau_r_used(unsigned n) { flag_input_reg(REG_BIT_YAAU_R0 + n); }
	void set_yaau_rb_used() { flag_input_reg(REG_BIT_YAAU_RB); }
	void set_yaau_re_used() { flag_input_reg(REG_BIT_YAAU_RE); }
	void set_yaau_j_used() { flag_input_reg(REG_BIT_YAAU_J); }
	void set_yaau_k_used() { flag_input_reg(REG_BIT_YAAU_K); }
	void set_dau_x_used() { flag_input_reg(REG_BIT_DAU_X); }
	void set_dau_y_used() { flag_input_reg(REG_BIT_DAU_Y); }
	void set_dau_p_used() { flag_input_reg(REG_BIT_DAU_P); }
	void set_dau_a_used(unsigned n) { flag_input_reg(REG_BIT_DAU_A0 + n); }
	void set_dau_c_used(unsigned n) { flag_input_reg(REG_BIT_DAU_C0 + n); }
	void set_dau_auc_used() { flag_input_reg(REG_BIT_DAU_AUC); }
	void set_dau_psw_lmi_used() { flag_input_reg(REG_BIT_DAU_PSW_LMI); }
	void set_dau_psw_leq_used() { flag_input_reg(REG_BIT_DAU_PSW_LEQ); }
	void set_dau_psw_llv_used() { flag_input_reg(REG_BIT_DAU_PSW_LLV); }
	void set_dau_psw_lmv_used() { flag_input_reg(REG_BIT_DAU_PSW_LMV); }
	void set_dau_psw_flags_used() { flag_input_reg(REG_BIT_DAU_PSW_LMI, REG_BIT_DAU_PSW_LEQ, REG_BIT_DAU_PSW_LLV, REG_BIT_DAU_PSW_LMV); }
	void set_pio_pioc_used() { flag_input_reg(REG_BIT_PIO_PIOC); }
	void set_r_used(u16 op) { flag_r(regin, op); }

	// flag registers modified
	void set_xaau_pt_modified() { flag_output_reg(REG_BIT_XAAU_PT); }
	void set_xaau_pr_modified() { flag_output_reg(REG_BIT_XAAU_PR); }
	void set_xaau_pi_modified() { flag_output_reg(REG_BIT_XAAU_PI); }
	void set_xaau_i_modified() { flag_output_reg(REG_BIT_XAAU_I); }
	void set_yaau_r_modified(unsigned n) { flag_output_reg(REG_BIT_YAAU_R0 + n); }
	void set_yaau_rb_modified() { flag_output_reg(REG_BIT_YAAU_RB); }
	void set_yaau_re_modified() { flag_output_reg(REG_BIT_YAAU_RE); }
	void set_yaau_j_modified() { flag_output_reg(REG_BIT_YAAU_J); }
	void set_yaau_k_modified() { flag_output_reg(REG_BIT_YAAU_K); }
	void set_dau_x_modified() { flag_output_reg(REG_BIT_DAU_X); }
	void set_dau_y_modified() { flag_output_reg(REG_BIT_DAU_Y); }
	void set_dau_p_modified() { flag_output_reg(REG_BIT_DAU_P); }
	void set_dau_a_modified(unsigned n) { flag_output_reg(REG_BIT_DAU_A0 + n); }
	void set_dau_c_modified(unsigned n) { flag_output_reg(REG_BIT_DAU_C0 + n); }
	void set_dau_auc_modified() { flag_output_reg(REG_BIT_DAU_AUC); }
	void set_dau_psw_lmi_modified() { flag_output_reg(REG_BIT_DAU_PSW_LMI); }
	void set_dau_psw_leq_modified() { flag_output_reg(REG_BIT_DAU_PSW_LEQ); }
	void set_dau_psw_llv_modified() { flag_output_reg(REG_BIT_DAU_PSW_LLV); }
	void set_dau_psw_lmv_modified() { flag_output_reg(REG_BIT_DAU_PSW_LMV); }
	void set_dau_psw_flags_modified() { flag_output_reg(REG_BIT_DAU_PSW_LMI, REG_BIT_DAU_PSW_LEQ, REG_BIT_DAU_PSW_LLV, REG_BIT_DAU_PSW_LMV); }
	void set_pio_pioc_modified() { flag_output_reg(REG_BIT_PIO_PIOC); }
	void set_r_modified(u16 op) { flag_r(regout, op); }

	// logging helpers
	void log_flags(std::ostream &stream) const;
	void log_registers_used(std::ostream &stream) const;
	void log_registers_modified(std::ostream &stream) const;

private:
	enum : u8
	{
		// in the same order as the R field for convenience
		// only include registers useful for dependency analysis here

		REG_BIT_YAAU_R0     = 0b0000'00U,
		REG_BIT_YAAU_R1,
		REG_BIT_YAAU_R2,
		REG_BIT_YAAU_R3,
		REG_BIT_YAAU_J      = 0b0001'00U,
		REG_BIT_YAAU_K,
		REG_BIT_YAAU_RB,
		REG_BIT_YAAU_RE,

		REG_BIT_XAAU_PT     = 0b0010'00U,
		REG_BIT_XAAU_PR,
		REG_BIT_XAAU_PI, // handled specially
		REG_BIT_XAAU_I,

		// 0b0011'xx block reserved

		REG_BIT_DAU_X       = 0b0100'00U,
		REG_BIT_DAU_Y,
		// yl isn't an independent register
		REG_BIT_DAU_AUC     = 0b0100'11U,
		// psw fields are handled independently
		REG_BIT_DAU_C0      = 0b0101'01U,
		REG_BIT_DAU_C1,
		REG_BIT_DAU_C2,

		// sioc has externally visible effects
		// srta has externally visible effects
		// sdx has externally visible effects
		// tdms has externally visible effects
		REG_BIT_PIO_PIOC    = 0b111'00U,
		// pdx0 has externally visible effects
		// pdx1 has externally visible effects

		// registers not accessible via the R field in gaps
		REG_BIT_DAU_P       = 0b0011'00U,
		REG_BIT_DAU_A0,
		REG_BIT_DAU_A1,

		// flags
		REG_BIT_DAU_PSW_LMI = 0b0110'00,
		REG_BIT_DAU_PSW_LEQ,
		REG_BIT_DAU_PSW_LLV,
		REG_BIT_DAU_PSW_LMV
	};

	// flag manipulation helpers
	static void flag_reg(regmask &flags) { }
	template <typename... T> static void flag_reg(regmask &flags, u8 reg0, T... regn)
	{
		flags.set(reg0);
		flag_reg(flags, regn...);
	}
	template <typename... T> void flag_input_reg(T... reg) { flag_reg(regin, reg...); }
	template <typename... T> void flag_output_reg(T... reg) { flag_reg(regout, reg...); }
	void flag_r(regmask &flags, u16 op);

	static void log_register_list(std::ostream &stream, regmask const &regs, regmask const *nostar);

	bool m_can_change_modes;
	bool m_reads_memory;
	bool m_writes_memory;
	bool m_last_loop_instruction;
	bool m_overlap_rom_data_read;
};


class dsp16_device_base::frontend : public drc_frontend_base<opcode_desc>
{
public:
	// construction/destruction
	frontend(dsp16_device_base &host, u32 window_start, u32 window_end, u32 max_sequence);
	~frontend();

	opcode_desc const *describe_code(offs_t startpc);
	bool describe_cache_loop(std::span<opcode_desc> descs, u16 pcbase, std::span<u16 const> opcodes);

private:
	bool describe(opcode_desc &desc, opcode_desc const *prev);

	// program fetch helpers
	u16 read_op(opcode_desc const &desc, u16 offset);
	u16 read_op(opcode_desc const &desc) { return read_op(desc, 0U); }
	u16 read_imm(opcode_desc const &desc) { return read_op(desc, 1U); }

	// non-trivial instruction helpers
	bool describe_goto_b(opcode_desc &desc, u16 op);
	bool describe_if_con(opcode_desc &desc, u16 op);
	bool describe_icall(opcode_desc &desc, u16 op);
	bool describe_do(opcode_desc &desc, u16 op);
	bool describe_redo(opcode_desc &desc, u16 op);

	// cache loop helpers
	template <typename T> bool describe_cache_loop(std::span<opcode_desc> descs, u16 pcbase, T &&read);

	// sub-operation helpers
	void describe_con(opcode_desc &desc, u16 op, bool inc);
	void describe_f1(opcode_desc &desc, u16 op);
	void describe_f2(opcode_desc &desc, u16 op);
	void describe_x(opcode_desc &desc, u16 op);
	void describe_y(opcode_desc &desc, u16 op, bool read, bool write);
	void describe_z(opcode_desc &desc, u16 op);

	// need access to host device for program fetch
	dsp16_device_base &m_host;

	// for making sweeping assumptions
	opcode_desc::regmask m_cache_regin, m_cache_regout;
	bool m_cache_reads_memory = false, m_cache_writes_memory = false;
	bool m_cache_valid = false;
};

#endif // MAME_CPU_DSP16_DSP16FE_H
