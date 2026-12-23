// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series recompiler

***************************************************************************/
#ifndef MAME_CPU_DSP16_DSP16RC_H
#define MAME_CPU_DSP16_DSP16RC_H

#pragma once

#include "dsp16.h"
#include "dsp16dis.h"
#include "dsp16fe.h"

#include "cpu/drcuml.h"

#include <memory>
#include <span>
#include <vector>
#include <utility>


class dsp16_device_base::recompiler
{
public:
	// construction/destruction
	recompiler(dsp16_device_base &host, u32 flags);
	~recompiler();

	core_state &core() { return *m_core; }

	void run();

private:
	// recompiler setup
	enum : size_t
	{
		CACHE_SIZE = 4U * 1024 * 1024
	};

	// compilation boundaries
	enum : u32
	{
		COMPILE_BACKWARDS_BYTES = 16,
		COMPILE_FORWARDS_BYTES = 64,
		COMPILE_MAX_INSTRUCTIONS = (COMPILE_BACKWARDS_BYTES / 2) + (COMPILE_FORWARDS_BYTES / 2),
		COMPILE_MAX_SEQUENCE = 32
	};

	// exit codes for recompiled blocks
	enum : int
	{
		EXEC_CACHE_REDO,
		EXEC_OUT_OF_CYCLES,
		EXEC_MISSING_CODE,
		EXEC_RESET_CACHE,
		EXEC_INVALID_OPCODE
	};

	class compiler_state;
	class loop_info;
	using loop_info_vector = std::vector<loop_info>;
	struct core_destructer { void operator()(core_state *obj) const noexcept; };
	using core_state_ptr = std::unique_ptr<core_state, core_destructer>;

	using code_handle_pair = std::pair<uml::code_handle *, uml::code_handle *>;
	using code_handle_vector = std::vector<code_handle_pair>;

	struct callbacks // implemented in dsp16.cpp so it can use inline member functions
	{
		static void get_r(dsp16_device_base &host);
		static void set_r(dsp16_device_base &host);
		static void update_iack_out(dsp16_device_base &host);
		static void sio_ick_active_edge(dsp16_device_base &host);
		static void sio_ock_active_edge(dsp16_device_base &host);
		static void pio_pids_active_edge(dsp16_device_base &host);
		static void pio_pods_active_edge(dsp16_device_base &host);
	};

	// recompiling functions
	void compile_block(u8 mode, u16 pc);
	code_handle_pair compile_do_loop(u8 mode, u8 auc_value, u16 pcbase, std::span<u16 const> opcodes);
	code_handle_pair compile_do_loop(compiler_state &compiler, std::span<opcode_desc const> descriptions);
	code_handle_pair compile_do_loop(loop_info &info, std::span<opcode_desc const> descriptions);
	void compile_instruction(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void reset_cache();
	void compile_static_helpers();

	// instruction compiling functions
	void compile_goto_call_ja(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_goto_b(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_if_con_icall(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_do(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_set_r_m(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_move_r_n(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_move_r_a(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_move_a_r(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_load_r_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_store_y_r(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_if_con_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_load_x_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_store_y_a(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_load_y_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_load_y_y_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_y_a_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_load_at_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_store_y_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_move_z_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_move_z_at(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void compile_f1_move_z_y_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);

	// common operations
	void generate_update_pc(compiler_state &compiler, drcuml_block &block, uml::parameter value);
	void generate_step_cycle(compiler_state &compiler, drcuml_block &block, bool check_cycles);
	void generate_overlapped_rom_data_read(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	uml::parameter generate_get_r(compiler_state &compiler, drcuml_block &block, u16 opcode);
	void generate_set_r(compiler_state &compiler, drcuml_block &block, u16 opcode);
	void generate_f1(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_if_con_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_dau_set_psw_flags(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_dau_set_psw_flags_36(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_dau_set_psw_flags_32(compiler_state &compiler, drcuml_block &block, opcode_desc const &description);
	void generate_xaau_postmodify(compiler_state &compiler, drcuml_block &block, u16 opcode, uml::parameter value, uml::parameter temp);
	void generate_yaau_postmodify(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode, bool load);
	void generate_yaau_postmodify_z(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode, bool load);
	void generate_yaau_read(compiler_state &compiler, drcuml_block &block, u16 opcode);
	void generate_yaau_write(compiler_state &compiler, drcuml_block &block, u16 opcode, uml::parameter value);
	void generate_yaau_write_r(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode);
	void generate_yaau_write_y(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode);

	// logging functions
	void log_descriptions(opcode_desc const *descriptions);

	// host CPU device, frontend to describe instructions, and UML engine
	dsp16_device_base   &m_host;
	frontend            m_frontend;
	drcuml_state        m_uml;
	core_state_ptr      m_core;

	// recompiler state
	bool                m_cache_dirty;

	// static subroutines
	uml::code_handle    *m_no_code;
	uml::code_handle    *m_entry;
	uml::code_handle    *m_out_of_cycles;
	uml::code_handle    *m_status_exit;
	uml::code_handle    *m_step_peripherals;
	uml::code_handle    *m_check_interrupts;

	// disassembler for logging
	dsp16_disassembler  m_disassembler;

	// compiled cached loops
	loop_info_vector    m_loops;
	code_handle_vector  m_free_handles;
};

#endif // MAME_CPU_DSP16_DSP16RC_H
