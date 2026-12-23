// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series recompiler

    There are a number of easy optimisations:
    * The RAM space is entirely internal, so the memory system can be
      bypassed if debugging is not enabled.
    * The DSP16A has 16-bit YAAU registers, so sign extension can be
      elided.
    * The same code rarely runs with IACK asserted and clear, allowing
      optimisation of PI register accesses and interrupt checks.
    * The PSW is rarely accessed directly, so the accumulator guard bits
      don't need to be kept in sync (interpreter already does this).
    * The DAU flags are used infrequently, so it's far cheaper to
      calculate them on-demand rather than preemptively.
    * The same code will rarely be run with different AUC modes, so it's
      cheaper to make assumptions and recompile if they break.
    * The SIO and PIO modes are rarely changed, so we can invalidate the
      entire cache when this happens.

    There are some more complex optimisations that give good gains:
    * Multiplication is free with F1, so code will sometimes multiply
      when it doesn't need to - this can be elided.
    * Address register accesses can be elided in many cases as the
      values can be computed at translation time.

    TODO:
    * Implement PC wrapping at page boundaries properly.
    * Handle non-interruptible instructions properly.
    * Implement remaining instructions.
    * Support running from external ROM.
    * Do more testing.
    * Come up with a way to support changing AUC in cached loops.
    * Allow more fine-grained returning to scheduler.
    * Saved state compatibility with the interpreter.

***************************************************************************/

#include "emu.h"
#include "dsp16rc.h"
#include "dsp16core.h"

#include "cpu/drcumlsh.h"

#include "vecstream.h"

#include <algorithm>
#include <locale>
#include <optional>


namespace {

constexpr bool DSP16_PROPAGATE_CONST    = true;
constexpr bool DSP16_ELIDE_POSTMODIFY   = true;
constexpr bool DSP16_ELIDE_MULTIPLY     = true;
constexpr bool DSP16_ELIDE_FLAGS        = true;

} // anonymous namespace


class dsp16_device_base::recompiler::compiler_state
{
private:
	u8 const            m_mode;
	uml::code_label     m_label;
	uml::code_handle    *m_loop_entry;

	u8                  m_auc_value;
	std::optional<u16>  m_yaau_r_val[4];
	std::optional<s16>  m_yaau_j_val;
	std::optional<s16>  m_yaau_k_val;

	bool                m_update_int_enable;
	bool                m_check_int_enable[2];
	std::optional<u16>  m_pending_int_enable;

public:
	compiler_state(compiler_state const &) = delete;
	compiler_state &operator=(compiler_state const &) = delete;

	compiler_state(u8 mode, u8 auc_value)
		: m_mode(mode)
		, m_label(1U)
		, m_loop_entry(nullptr)
		, m_auc_value(auc_value)
		, m_update_int_enable(false)
		, m_check_int_enable{ false, false }
	{
	}

	u8 mode() const { return m_mode; }
	bool pi_shadow() const { return m_mode != 0U; }
	bool servicing_interrupt() const { return m_mode == 0U; }
	bool check_interrupts() const { return m_mode == 2U; }

	uml::code_handle *loop_entry() const { return m_loop_entry; }
	void set_loop_entry(uml::code_handle &loop_entry) { m_loop_entry = &loop_entry; }
	void clear_loop_entry() { m_loop_entry = nullptr; }

	uml::code_label next_label() { return m_label++; }

	u8 auc_value() const { return m_auc_value; }
	bool auc_clr(u16 a) const { return bool(BIT(m_auc_value, 4 + a)); }
	bool auc_sat(u16 a) const { return bool(BIT(m_auc_value, 2 + a)); }
	u16 auc_align() const { return m_auc_value & 0x0003U; }
	std::optional<u16> const &yaau_r_value(unsigned n) const { return m_yaau_r_val[n]; }
	std::optional<s16> const &yaau_j_value() const { return m_yaau_j_val; }
	std::optional<s16> const &yaau_k_value() const { return m_yaau_k_val; }

	void set_auc_value(u8 value) { m_auc_value = value; }
	void set_yaau_r_value(unsigned n, u16 value) { if (DSP16_PROPAGATE_CONST) m_yaau_r_val[n] = value; }
	void set_yaau_j_value(s16 value) { if (DSP16_PROPAGATE_CONST) m_yaau_j_val = value; }
	void set_yaau_k_value(s16 value) { if (DSP16_PROPAGATE_CONST) m_yaau_k_val = value; }

	void set_yaau_r_unknown(unsigned n) { m_yaau_r_val[n] = std::nullopt; }
	void set_yaau_j_unknown() { m_yaau_j_val = std::nullopt; }
	void set_yaau_k_unknown() { m_yaau_k_val = std::nullopt; }

	bool update_int_enable() const { return m_update_int_enable; }
	bool check_int_enable() const { return !servicing_interrupt() && m_check_int_enable[0]; }
	std::optional<u16> const &pending_int_enable() const { return m_pending_int_enable; }

	void set_update_int_enable(std::optional<u16> const &value)
	{
		m_update_int_enable = true;
		if (!value || (*value ? !check_interrupts() : check_interrupts()))
			m_check_int_enable[1] = true;
		m_pending_int_enable = value;
	}
	void set_check_int_enable()
	{
		m_check_int_enable[0] = true;
	}
	void int_enable_updated()
	{
		m_update_int_enable = false;
		m_check_int_enable[0] = std::exchange(m_check_int_enable[1], false);
		m_pending_int_enable = std::nullopt;
	}

	void set_registers_unknown()
	{
		for (auto &r_val : m_yaau_r_val)
			r_val = std::nullopt;
		m_yaau_j_val = std::nullopt;
		m_yaau_k_val = std::nullopt;
	}
};


class dsp16_device_base::recompiler::loop_info
{
public:
	loop_info(compiler_state const &compiler, u16 pcbase, std::span<u16 const> opcodes)
		: loop_info(compiler.servicing_interrupt() ? 0U : 1U, compiler.auc_value(), pcbase, opcodes)
	{
	}

	loop_info(u8 mode, u8 auc_value, u16 pcbase, std::span<u16 const> opcodes)
		: m_direct_entry(nullptr)
		, m_dispatch_entry(nullptr)
		, m_mode(mode)
		, m_auc_value(auc_value)
		, m_pcbase(pcbase)
		, m_limit(opcodes.size())
	{
		assert(std::size(m_opcodes) >= m_limit);
		std::fill(std::copy(opcodes.begin(), opcodes.end(), std::begin(m_opcodes)), std::end(m_opcodes), 0U);
	}

	uml::code_handle *direct_entry() const { return m_direct_entry; }
	uml::code_handle *dispatch_entry() const { return m_dispatch_entry; }

	u8 mode() const { return m_mode; }
	u8 auc_value() const { return m_auc_value; }

	void set_entry_points(uml::code_handle *direct_entry, uml::code_handle *dispatch_entry)
	{
		m_direct_entry = direct_entry;
		m_dispatch_entry = dispatch_entry;
	}

	bool operator<(loop_info const &that) const
	{
		if (m_mode < that.m_mode) return true;
		else if (m_mode > that.m_mode) return false;
		else if (m_auc_value < that.m_auc_value) return true;
		else if (m_auc_value > that.m_auc_value) return false;
		else if (m_pcbase < that.m_pcbase) return true;
		else if (m_pcbase > that.m_pcbase) return false;
		else if (m_limit < that.m_limit) return true;
		else if (m_limit > that.m_limit) return false;
		else return std::lexicographical_compare(m_opcodes, m_opcodes + m_limit, that.m_opcodes, that.m_opcodes + that.m_limit);
	}

private:
	uml::code_handle *m_direct_entry;
	uml::code_handle *m_dispatch_entry;
	u8               m_mode;
	u8               m_auc_value;
	u16              m_pcbase;
	u8               m_limit;
	u16              m_opcodes[15];
};


inline void dsp16_device_base::recompiler::core_destructer::operator()(core_state *obj) const noexcept
{
	if (obj)
		obj->~core_state();
}


/***********************************************************************
    construction/destruction
***********************************************************************/

dsp16_device_base::recompiler::recompiler(dsp16_device_base &host, u32 flags)
	: m_host(host)
	, m_frontend(host, COMPILE_BACKWARDS_BYTES, COMPILE_FORWARDS_BYTES, COMPILE_MAX_SEQUENCE)
	, m_uml(host, CACHE_SIZE)
	, m_core()
	, m_cache_dirty(true)
	, m_no_code(nullptr)
	, m_entry(nullptr)
	, m_out_of_cycles(nullptr)
	, m_status_exit(nullptr)
	, m_step_peripherals(nullptr)
	, m_check_interrupts(nullptr)
	, m_disassembler()
	, m_loops()
	, m_free_handles()
{
	m_uml.initialize(flags, 3, 16, 0, COMPILE_FORWARDS_BYTES);
	m_core.reset(m_uml.cache_alloc_near<core_state>(host.m_yaau_bits));

	m_uml.symbol_add(&m_core->icount, sizeof(m_core->icount), "icount");
	m_uml.symbol_add(&m_core->cache_mode, sizeof(m_core->cache_mode), "cache_mode");
	m_uml.symbol_add(&m_core->exec_phase, sizeof(m_core->exec_phase), "phase");
	m_uml.symbol_add(&m_core->int_enable, sizeof(m_core->int_enable), "int_enable");
	m_uml.symbol_add(&m_core->exec_flags, sizeof(m_core->exec_flags), "flags");
	m_uml.symbol_add(&m_core->cache_ptr, sizeof(m_core->cache_ptr), "cache_ptr");
	m_uml.symbol_add(&m_core->cache_limit, sizeof(m_core->cache_limit), "cache_limit");
	m_uml.symbol_add(&m_core->cache_iterations, sizeof(m_core->cache_iterations), "cache_iterations");
	m_uml.symbol_add(&m_core->loop_cache, sizeof(m_core->loop_cache), "cache");
	m_uml.symbol_add(&m_core->rom_data, sizeof(m_core->rom_data), "rom_data");

	m_uml.symbol_add(&m_core->int_in, sizeof(m_core->int_in), "int_in");
	m_uml.symbol_add(&m_core->iack_out, sizeof(m_core->iack_out), "iack_out");

	m_uml.symbol_add(&m_core->xaau_pc, sizeof(m_core->xaau_pc), "pc");
	m_uml.symbol_add(&m_core->xaau_pt, sizeof(m_core->xaau_pt), "pt");
	m_uml.symbol_add(&m_core->xaau_pr, sizeof(m_core->xaau_pr), "pr");
	m_uml.symbol_add(&m_core->xaau_pi, sizeof(m_core->xaau_pi), "pi");
	m_uml.symbol_add(&m_core->xaau_i, sizeof(m_core->xaau_i), "i");

	m_uml.symbol_add(&m_core->yaau_r[0], sizeof(m_core->yaau_r[0]), "r0");
	m_uml.symbol_add(&m_core->yaau_r[1], sizeof(m_core->yaau_r[1]), "r1");
	m_uml.symbol_add(&m_core->yaau_r[2], sizeof(m_core->yaau_r[2]), "r2");
	m_uml.symbol_add(&m_core->yaau_r[3], sizeof(m_core->yaau_r[3]), "r3");
	m_uml.symbol_add(&m_core->yaau_rb, sizeof(m_core->yaau_rb), "rb");
	m_uml.symbol_add(&m_core->yaau_re, sizeof(m_core->yaau_re), "re");
	m_uml.symbol_add(&m_core->yaau_j, sizeof(m_core->yaau_j), "j");
	m_uml.symbol_add(&m_core->yaau_k, sizeof(m_core->yaau_k), "k");

	m_uml.symbol_add(&m_core->dau_x, sizeof(m_core->dau_x), "x");
	m_uml.symbol_add(&m_core->dau_y, sizeof(m_core->dau_y), "y");
	m_uml.symbol_add(&m_core->dau_p, sizeof(m_core->dau_p), "p");
	m_uml.symbol_add(&m_core->dau_a[0], sizeof(m_core->dau_a[0]), "a0");
	m_uml.symbol_add(&m_core->dau_a[1], sizeof(m_core->dau_a[1]), "a1");
	m_uml.symbol_add(&m_core->dau_c[0], sizeof(m_core->dau_c[0]), "c0");
	m_uml.symbol_add(&m_core->dau_c[1], sizeof(m_core->dau_c[1]), "c1");
	m_uml.symbol_add(&m_core->dau_c[2], sizeof(m_core->dau_c[2]), "c2");
	m_uml.symbol_add(&m_core->dau_auc, sizeof(m_core->dau_auc), "auc");
	m_uml.symbol_add(&m_core->dau_psw, sizeof(m_core->dau_psw), "psw");
	m_uml.symbol_add(&m_core->dau_temp, sizeof(m_core->dau_temp), "temp");

	m_uml.symbol_add(&m_core->sio_sioc, sizeof(m_core->sio_sioc), "sioc");
	m_uml.symbol_add(&m_core->sio_clk, sizeof(m_core->sio_clk), "sio_clk");
	m_uml.symbol_add(&m_core->sio_clk_div, sizeof(m_core->sio_clk_div), "sio_clk_div");
	m_uml.symbol_add(&m_core->sio_clk_res, sizeof(m_core->sio_clk_res), "sio_clk_res");

	m_uml.symbol_add(&m_core->pio_pioc, sizeof(m_core->pio_pioc), "pioc");
	m_uml.symbol_add(&m_core->pio_pids_cnt, sizeof(m_core->pio_pids_cnt), "pio_pids_cnt");
	m_uml.symbol_add(&m_core->pio_pods_cnt, sizeof(m_core->pio_pods_cnt), "pio_pods_cnt");

	m_uml.symbol_add(&m_core->cache_pcbase, sizeof(m_core->cache_pcbase), "cache_pcbase");
	m_uml.symbol_add(&m_core->st_pcbase, sizeof(m_core->st_pcbase), "st_pcbase");

	m_uml.symbol_add(&m_core->cb_param, sizeof(m_core->cb_param), "cb_param");

	m_uml.symbol_add(&m_host.m_workram[0], m_host.m_workram.bytes(), "workram");

	compile_static_helpers();
}

dsp16_device_base::recompiler::~recompiler()
{
}

/***********************************************************************
    main execute loop
***********************************************************************/

void dsp16_device_base::recompiler::run()
{
	if (m_cache_dirty)
	{
		reset_cache();
		m_cache_dirty = false;
	}

	auto const get_mode =
			[this] () -> u8
			{
				if ((m_core->exec_flags & FLAGS_IACK_MASK) == FLAGS_IACK_SET)
					return 0U;
				else if ((m_core->exec_flags & FLAGS_IACK_MASK) == FLAGS_IACK_CLEAR)
					return m_core->int_enable[0] ? 2U : 1U;
				else if (!m_core->iack_out)
					return 0U;
				else
					return m_core->int_enable[0] ? 2U : 1U;
			};
	while (true)
	{
		int result;
		switch (m_core->cache_mode)
		{
		case cache::NONE:
			result = m_uml.execute(*m_entry);
			break;
		case cache::LOAD:
		case cache::EXECUTE:
			result = m_uml.execute(*compile_do_loop(!m_core->iack_out ? 0U : 1U, m_core->dau_auc, m_core->cache_pcbase, std::span(&m_core->loop_cache[1], m_core->cache_limit)).second);
			break;
		default:
			throw emu_fatalerror("%s(%s): unhandled cache mode %u", m_host.shortname(), m_host.tag(), u32(m_core->cache_mode));
		}

		switch (result)
		{
		case EXEC_CACHE_REDO:
			if (!m_core->icount_remaining())
				return;
			break;
		case EXEC_OUT_OF_CYCLES:
			return;
		case EXEC_MISSING_CODE:
			compile_block(get_mode(), m_core->xaau_pc);
			break;
		case EXEC_RESET_CACHE:
			reset_cache();
			if (!m_core->icount_remaining())
				return;
			break;
		case EXEC_INVALID_OPCODE:
			throw emu_fatalerror("%s(%s): executed invalid opcode (PC = %04X)\n", m_host.shortname(), m_host.tag(), m_core->xaau_pc);
		default:
			throw emu_fatalerror("%s(%s): unhandled status from generated code %d\n", m_host.shortname(), m_host.tag(), result);

		}
	}
}

/***********************************************************************
    recompiling functions
***********************************************************************/

void dsp16_device_base::recompiler::compile_block(u8 mode, u16 pc)
{
	auto profile = g_profiler.start(PROFILER_DRC_COMPILE);

	// describe and possibly log a sequence of instructions
	opcode_desc const *descriptions(m_frontend.describe_code(pc));
	if (m_uml.logging())
		log_descriptions(descriptions);

	bool override(false);
	bool succeeded(false);
	while (!succeeded)
	{
		try
		{
			compiler_state compiler(mode, m_core->dau_auc);
			drcuml_block &block(m_uml.begin_block(8192));

			// loop until we run out of instruction sequences
			opcode_desc const *last(nullptr);
			for (opcode_desc const *head = descriptions; head; head = last->next())
			{
				if (m_uml.logging())
					block.append_comment("-------------------------");

				// find the last instruction in this sequence
				std::optional<bool> check_auc;
				last = head;
				while (last && !last->end_sequence())
				{
					if (!check_auc)
					{
						if (last->dau_auc_used())
							check_auc = true;
						else if (last->dau_auc_modified())
							check_auc = (last->opcode[0] >> 11) != 0x0aU;
						else if (last->intrablock_branch() && (last->targetpc > last->pc))
							check_auc = true;
					}
					last = last->next();
				}
				assert(last);
				if (!check_auc)
					check_auc = false;

				if (override || !m_uml.hash_exists(mode, head->pc))
				{
					// overriding or no location for this mode/PC
					UML_HASH(block, mode, head->pc);
				}
				else if (head == descriptions)
				{
					// otherwise if this is the first sequence, assume existing code is stale
					override = true;
					UML_HASH(block, mode, head->pc);
				}
				else
				{
					// if not, jump to the existing code for this mode/PC
					UML_LABEL(block, head->pc | 0x8000'0000);
					UML_HASHJMP(block, mode, head->pc, *m_no_code);
					continue;
				}

				// FIXME: add validation check

				// handle a pending purge cycle
				uml::code_label const no_purge(compiler.next_label());
				UML_CMP(block, mem(&m_core->exec_phase), phase::PURGE);
				UML_JMPc(block, COND_NE, no_purge);
				UML_MOV(block, mem(&m_core->exec_phase), phase::OP1);
				generate_step_cycle(compiler, block, true);
				UML_LABEL(block, no_purge);

				// check AUC value
				if (*check_auc)
				{
					UML_LOAD(block, I0, &m_core->dau_auc, 0, SIZE_BYTE, SCALE_x1);
					UML_CMP(block, I0, compiler.auc_value());
					UML_CALLHc(block, COND_NE, *m_no_code);
				}

				// check if IACK needs updating
				UML_TEST(block, mem(&m_core->exec_flags), FLAGS_IACK_MASK);
				UML_CALLCc(block, COND_NZ, &callbacks::update_iack_out, &m_host);

				// compile each instruction in the sequence
				compiler.set_update_int_enable(std::nullopt);
				for (opcode_desc const *current = head; current != last->next(); current = current->next())
				{
					// label branch targets
					if (current->is_branch_target())
					{
						UML_LABEL(block, head->pc | 0x8000'0000);
						compiler.clear_loop_entry();
						compiler.set_registers_unknown();
					}

					// if appropriate, check interrupts and handled delayed interrupt enable update
					if (!compiler.servicing_interrupt() && (compiler.check_int_enable() || current->is_branch_target()))
					{
						uml::code_label const no_change(compiler.next_label());
						UML_AND(block, I0, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[0]));
						UML_JMPc(block, compiler.check_interrupts() ? COND_NZ : COND_Z, no_change);
						UML_HASHJMP(block, compiler.check_interrupts() ? 1 : 2, current->pc, *m_no_code);
						UML_LABEL(block, no_change);
					}
					if (compiler.check_interrupts())
						UML_CALLH(block, *m_check_interrupts);
					if (compiler.update_int_enable())
					{
						if (compiler.pending_int_enable())
							UML_MOV(block, mem(&m_core->int_enable[0]), *compiler.pending_int_enable());
						else
							UML_MOV(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[1]));
					}
					compiler.int_enable_updated();

					// compile the current instruction
					if (!current->invalid_opcode())
						compile_instruction(compiler, block, *current);
					else
						UML_EXH(block, *m_status_exit, EXEC_INVALID_OPCODE);
				}

				// dispatch to the following instruction if necessary
				if ((head == last) || !last->is_unconditional_branch())
				{
					u16 const next_pc(last->return_to_start() ? pc : last->next_pc());
					if (last->can_change_modes())
					{
						// FIXME: perform mode change
					}
					else if (!last->next() || (last->next()->pc != next_pc))
					{
						UML_HASHJMP(block, mode, next_pc, *m_no_code);
					}
				}
			}

			// end the code block
			block.end();
			succeeded = true;
		}
		catch (drcuml_block::abort_compilation const &)
		{
			reset_cache();
		}
	}
}

void dsp16_device_base::recompiler::compile_instruction(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	if (m_host.debugger_enabled())
	{
		UML_MOV(block, I0, description.pc);
		UML_STORE(block, &m_core->st_pcbase, 0, I0, SIZE_WORD, SCALE_x2);
		UML_DEBUG(block, I0);
	}

	switch (description.opcode[0] >> 11)
	{
	case 0x00: // goto JA
	case 0x01:
	case 0x10: // call JA
	case 0x11:
		compile_goto_call_ja(compiler, block, description);
		break;
	case 0x02: // R = M
	case 0x03:
		compile_set_r_m(compiler, block, description);
		break;
	case 0x04: // F1 ; Y = a1[l]
	case 0x1c: // F1 ; Y = a0[l]
		compile_f1_store_y_a(compiler, block, description);
		break;
	case 0x05: // F1 ; Z : aT[l]
		compile_f1_move_z_at(compiler, block, description);
		break;
	case 0x06: // F1 ; Y
		compile_f1_y(compiler, block, description);
		break;
	case 0x07: // F1 ; aT[l] = Y
		compile_f1_load_at_y(compiler, block, description);
		break;
	case 0x08: // aT = R
		compile_move_a_r(compiler, block, description);
		break;
	case 0x09: // R = a0
	case 0x0b: // R = a1
		compile_move_r_a(compiler, block, description);
		break;
	case 0x0a: // R = N
		compile_move_r_n(compiler, block, description);
		break;
	case 0x0c: // Y = R
		compile_store_y_r(compiler, block, description);
		break;
	case 0x0e: // do K { instr1...instrNI } # redo K
		compile_do(compiler, block, description);
		break;
	case 0x0f: // R = Y
		compile_load_r_y(compiler, block, description);
		break;
	case 0x13: // if CON F2
		compile_if_con_f2(compiler, block, description);
		break;
	case 0x14: // F1 : Y = y[l]
		compile_f1_store_y_y(compiler, block, description);
		break;
	case 0x15: // F1 ; Z : y[l]
		compile_f1_move_z_y(compiler, block, description);
		break;
	case 0x16: // F1 ; x = Y
		compile_f1_load_x_y(compiler, block, description);
		break;
	case 0x17: // F1 ; y[l] = Y
		compile_f1_load_y_y(compiler, block, description);
		break;
	case 0x18: // goto B
		compile_goto_b(compiler, block, description);
		break;
	case 0x19: // F1 ; y = a0 ; x = *pt++[i]
	case 0x1b: // F1 ; y = a1 ; x = *pt++[i]
		compile_f1_y_a_load_x_pt(compiler, block, description);
		break;
	case 0x1a: // if CON # icall
		compile_if_con_icall(compiler, block, description);
		break;
	case 0x1d: // F1 ; Z : y ; x = *pt++[i]
		compile_f1_move_z_y_load_x_pt(compiler, block, description);
		break;
	case 0x1f: // F1 ; y = Y ; x = *pt++[i]
		compile_f1_load_y_y_load_x_pt(compiler, block, description);
		break;
	default:
		throw emu_fatalerror("%s(%s): unimplemented instruction %04X (PC = %04X)", m_host.shortname(), m_host.tag(), description.opcode[0], description.pc);
	}
}

dsp16_device_base::recompiler::code_handle_pair dsp16_device_base::recompiler::compile_do_loop(u8 mode, u8 auc_value, u16 pcbase, std::span<u16 const> opcodes)
{
	loop_info info(mode, auc_value, pcbase, opcodes);
	auto const found(std::equal_range(m_loops.begin(), m_loops.end(), info));
	if (found.first != found.second)
	{
		return std::make_pair(found.first->direct_entry(), found.first->dispatch_entry());
	}
	else
	{
		opcode_desc descriptions[15];
		if (!m_frontend.describe_cache_loop(std::span(descriptions, opcodes.size()), pcbase, opcodes))
			throw emu_fatalerror("%s(%s): invalid instruction in cached loop (PC = %04X...%04X)", m_host.shortname(), m_host.tag(), pcbase, (pcbase & XAAU_I_EXT) | ((pcbase + (opcodes.size() - 1)) & XAAU_I_MASK));
		while (true)
		{
			try
			{
				code_handle_pair const result(compile_do_loop(info, std::span(descriptions, opcodes.size())));
				m_loops.emplace(found.first, std::move(info));
				return result;
			}
			catch (drcuml_block::abort_compilation const &)
			{
				reset_cache();
			}
		}
	}
}

dsp16_device_base::recompiler::code_handle_pair dsp16_device_base::recompiler::compile_do_loop(compiler_state &compiler, std::span<opcode_desc const> descriptions)
{
	// look for an existing compiled version
	u16 opcodes[15];
	for (unsigned i = 0U; descriptions.size() > i; ++i)
		opcodes[i] = descriptions[i].opcode[0];
	loop_info info(compiler, descriptions[0].pc, std::span(opcodes, descriptions.size()));
	auto const found(std::equal_range(m_loops.begin(), m_loops.end(), info));
	if (found.first != found.second)
	{
		return std::make_pair(found.first->direct_entry(), found.first->dispatch_entry());
	}
	else
	{
		code_handle_pair const result(compile_do_loop(info, descriptions));
		compiler.set_loop_entry(*result.first);
		m_loops.emplace(found.first, std::move(info));
		return result;
	}
}

dsp16_device_base::recompiler::code_handle_pair dsp16_device_base::recompiler::compile_do_loop(loop_info &info, std::span<opcode_desc const> descriptions)
{
	// get handles for two entry points
	uml::code_handle *direct_entry, *dispatch_entry;
	if (!m_free_handles.empty())
	{
		std::tie(direct_entry, dispatch_entry) = m_free_handles.back();
		m_free_handles.pop_back();
	}
	else
	{
		direct_entry = m_uml.handle_alloc("cache_do");
		dispatch_entry = m_uml.handle_alloc("cache_do_dispatch");
	}
	info.set_entry_points(direct_entry, dispatch_entry);

	try
	{
		// start a block for the compiled loop
		u16 const pcbase(descriptions[0].pc);
		compiler_state loop_compiler(info.mode(), info.auc_value());
		drcuml_block &block(m_uml.begin_block(8192));

		// reserve label numbers for key points
		uml::code_label const check_mode(loop_compiler.next_label());
		uml::code_label const first_iteration(loop_compiler.next_label());
		uml::code_label const prefetch(loop_compiler.next_label());
		uml::code_label const loop(loop_compiler.next_label());
		uml::code_label const final(loop_compiler.next_label());

		// generate depending on loop phase
		auto const generate_housekeeping =
				[this, &block, &loop] (bool redo, bool last, opcode_desc const &description)
				{
					UML_CALLH(block, *m_step_peripherals);
					UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), 1);
					if (redo && description.last_loop_instruction())
					{
						if (!last)
						{
							UML_JMPc(block, COND_G, loop);
							if (description.overlap_rom_data_read())
								UML_STORE(block, &m_core->rom_data, 0, I5, SIZE_WORD, SCALE_x2);
							UML_CALLH(block, *m_out_of_cycles);
						}
						else
						{
							UML_CALLHc(block, COND_LE, *m_out_of_cycles);
						}
					}
				};
		auto const generate =
				[this, &loop_compiler, &block, &generate_housekeeping] (bool redo, bool last, opcode_desc const &description)
				{
					if (description.invalid_opcode())
					{
						UML_EXH(block, *m_status_exit, EXEC_INVALID_OPCODE);
						return;
					}
					u16 const opcode(description.opcode[0]);
					switch (opcode >> 11)
					{
					case 0x04: // F1 ; Y = a1[l]
					case 0x1c: // F1 ; Y = a0[l]
						{
							if (redo && !last)
								generate_overlapped_rom_data_read(loop_compiler, block, description);
							generate_step_cycle(loop_compiler, block, false);
							u16 const a(BIT(~opcode, 14));
							if (loop_compiler.auc_sat(a))
							{
								if (op_x(opcode))
									UML_DSAR(block, I1, mem(&m_core->dau_a[a]), 16);
								else
									UML_DMOV(block, I1, mem(&m_core->dau_a[a]));
							}
							else
							{
								UML_DMOV(block, I1, mem(&m_core->dau_a[a]));
								UML_DCMP(block, I1, 0x0000'0000'7fff'ffff);
								UML_MOVc(block, COND_G, I1, 0x7fff'ffff);
								UML_DCMP(block, I1, 0xffff'ffff'8000'0000);
								UML_MOVc(block, COND_L, I1, 0x8000'0000);
								if (op_x(opcode))
									UML_SAR(block, I1, I1, 16);
							}
							generate_yaau_write(loop_compiler, block, opcode, uml::I1);
							generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
							generate_f1(loop_compiler, block, description);
							if (redo || !last)
								generate_housekeeping(redo, last, description);
						}
						break;
					case 0x06: // F1 ; Y
						generate_f1(loop_compiler, block, description);
						generate_yaau_postmodify(loop_compiler, block, &description, opcode, true);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						generate_housekeeping(redo, last, description);
						break;
					case 0x07: // F1 ; aT[l] = Y
						{
							generate_f1(loop_compiler, block, description);
							generate_yaau_read(loop_compiler, block, opcode);
							uml::parameter const at(uml::mem(&m_core->op_dau_at(opcode)));
							if (op_x(opcode))
							{
								bool const clear(!loop_compiler.auc_clr(op_d(~opcode)));
								if (clear)
									UML_DSHL(block, at, I1, 16);
								else
									UML_DROLINS(block, at, I1, 16, 0xffff'ffff'ffff'0000);
							}
							else
							{
								UML_DROLINS(block, at, I1, 0, 0x0000'0000'0000'ffff);
							}
							generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
							if (redo && !last)
								generate_overlapped_rom_data_read(loop_compiler, block, description);
							generate_housekeeping(redo, last, description);
						}
						break;
					case 0x0c: // Y = R
						generate_step_cycle(loop_compiler, block, false);
						generate_yaau_write_r(loop_compiler, block, &description, opcode);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						if (redo || !last)
							generate_housekeeping(redo, last, description);
						break;
					case 0x0f: // R = Y
						generate_yaau_read(loop_compiler, block, opcode);
						generate_set_r(loop_compiler, block, opcode);
						if (op_r(opcode) == 0x13U)
						{
							throw emu_fatalerror("%s(%s): setting AUC in cached loops is unimplemented (PC = %04X)", m_host.shortname(), m_host.tag(), description.pc);
						}
						else
						{
							if (((opcode >> 2) & 0x0003U) != op_r(opcode))
								generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
							if (redo && !last)
								generate_overlapped_rom_data_read(loop_compiler, block, description);
							generate_step_cycle(loop_compiler, block, false);
							if (redo || !last)
								generate_housekeeping(redo, last, description);
						}
						break;
					case 0x13: // if CON F2
						generate_if_con_f2(loop_compiler, block, description);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						generate_housekeeping(redo, last, description);
						break;
					case 0x14: // F1 : Y = y[l]
						generate_f1(loop_compiler, block, description);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						generate_step_cycle(loop_compiler, block, false);
						generate_yaau_write_y(loop_compiler, block, &description, opcode);
						if (redo || !last)
							generate_housekeeping(redo, last, description);
						break;
					case 0x16: // F1 ; x = Y
						generate_f1(loop_compiler, block, description);
						generate_yaau_read(loop_compiler, block, opcode);
						UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
						generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						generate_housekeeping(redo, last, description);
						break;
					case 0x17: // F1 ; y[l] = Y
						generate_f1(loop_compiler, block, description);
						generate_yaau_read(loop_compiler, block, opcode);
						if (op_x(opcode))
						{
							if (BIT(loop_compiler.auc_value(), 6))
								UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
							else
								UML_SHL(block, mem(&m_core->dau_y), I1, 16);
						}
						else
						{
							UML_ROLINS(block, mem(&m_core->dau_y), I1, 0, 0x0000'ffff);
						}
						generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						generate_housekeeping(redo, last, description);
						break;
					case 0x19: // F1 ; y = a0 ; x = *pt++[i]
					case 0x1b: // F1 ; y = a1 ; x = *pt++[i]
						// FIXME: is saturation applied when transferring a to y?
						UML_DMOV(block, I4, mem(&m_core->dau_a[BIT(opcode, 12)]));
						generate_f1(loop_compiler, block, description);
						UML_LOAD(block, (redo && !last) ? I0 : I2, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
						UML_MOV(block, mem(&m_core->dau_y), I4);
						if (!redo || last)
						{
							UML_READ(block, I1, I2, SIZE_WORD, SPACE_PROGRAM);
							generate_step_cycle(loop_compiler, block, false);
						}
						generate_xaau_postmodify(loop_compiler, block, opcode, (redo && !last) ? uml::I0 : uml::I2, (redo && !last) ? uml::I1 : uml::I0);
						UML_STORE(block, &m_core->dau_x, 0, (redo && !last) ? I5 : I1, SIZE_WORD, SCALE_x2);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						if (redo || !last)
							generate_housekeeping(redo, last, description);
						break;
					case 0x1f: // F1 ; y = Y ; x = *pt++[i]
						generate_f1(loop_compiler, block, description);
						generate_yaau_read(loop_compiler, block, opcode);
						UML_LOAD(block, I2, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
						if (BIT(loop_compiler.auc_value(), 6))
							UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
						else
							UML_SHL(block, mem(&m_core->dau_y), I1, 16);
						generate_yaau_postmodify(loop_compiler, block, &description, opcode, false);
						if (!redo || last)
						{
							UML_READ(block, I1, I2, SIZE_WORD, SPACE_PROGRAM);
							generate_step_cycle(loop_compiler, block, false);
						}
						generate_xaau_postmodify(loop_compiler, block, opcode, uml::I2, uml::I0);
						UML_STORE(block, &m_core->dau_x, 0, (redo && !last) ? I5 : I1, SIZE_WORD, SCALE_x2);
						if (redo && !last)
							generate_overlapped_rom_data_read(loop_compiler, block, description);
						if (redo || !last)
							generate_housekeeping(redo, last, description);
						break;
					default:
						throw emu_fatalerror("%s(%s): unimplemented instruction %04X in cached loop (PC = %04X)", m_host.shortname(), m_host.tag(), description.opcode[0], description.pc);
					}
				};

		// create the entry points
		UML_HANDLE(block, *dispatch_entry);
		UML_MOV(block, I9, 1);
		UML_JMP(block, check_mode);
		UML_HANDLE(block, *direct_entry);
		UML_MOV(block, I9, 0);
		UML_LABEL(block, check_mode);
		UML_CMP(block, mem(&m_core->cache_mode), cache::LOAD);
		UML_JMPc(block, COND_E, first_iteration);
		UML_CMP(block, mem(&m_core->exec_phase), phase::PREFETCH);
		if (descriptions.back().overlap_rom_data_read())
		{
			UML_MOV(block, mem(&m_core->exec_phase), phase::OP1);
			UML_JMPc(block, COND_E, prefetch);
			UML_LOAD(block, I5, &m_core->rom_data, 0, SIZE_WORD, SCALE_x2);
			UML_JMP(block, loop);
		}
		else
		{
			UML_JMPc(block, COND_NE, loop);
			UML_MOV(block, mem(&m_core->exec_phase), phase::OP1);
			UML_JMP(block, prefetch);
		}
		UML_LABEL(block, first_iteration);

		// compile the first iteration of a do loop
		if (descriptions.back().pio_pioc_modified())
			loop_compiler.set_update_int_enable(std::nullopt);
		for (opcode_desc const &description : descriptions)
		{
			if (m_host.debugger_enabled())
			{
				UML_MOV(block, I0, description.pc);
				UML_STORE(block, &m_core->st_pcbase, 0, I0, SIZE_WORD, SCALE_x2);
				UML_DEBUG(block, I0);
			}
			if (loop_compiler.update_int_enable())
			{
				if (loop_compiler.pending_int_enable())
					UML_MOV(block, mem(&m_core->int_enable[0]), *loop_compiler.pending_int_enable());
				else
					UML_MOV(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[1]));
			}
			loop_compiler.int_enable_updated();
			generate_update_pc(loop_compiler, block, description.next_pc());
			generate(false, description.last_loop_instruction(), description);
		}
		UML_SUB(block, mem(&m_core->cache_iterations), mem(&m_core->cache_iterations), 1);
		UML_MOV(block, mem(&m_core->cache_mode), cache::EXECUTE);

		// generate overlapped read for the first instruction
		UML_LABEL(block, prefetch);
		generate_overlapped_rom_data_read(loop_compiler, block, descriptions.back());
		UML_CALLH(block, *m_step_peripherals);
		UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), 1);
		if (descriptions.back().overlap_rom_data_read())
		{
			UML_JMPc(block, COND_G, loop);
			UML_STORE(block, &m_core->rom_data, 0, I5, SIZE_WORD, SCALE_x2);
			UML_CALLH(block, *m_out_of_cycles);
		}
		else
		{
			UML_CALLHc(block, COND_LE, *m_out_of_cycles);
		}

		// compile subsequent loop iterations
		loop_compiler.set_registers_unknown();
		if (descriptions.back().pio_pioc_modified())
			loop_compiler.set_update_int_enable(std::nullopt);
		UML_LABEL(block, loop);
		for (opcode_desc const &description : descriptions)
		{
			if (description.last_loop_instruction())
			{
				UML_SUB(block, mem(&m_core->cache_iterations), mem(&m_core->cache_iterations), 1);
				UML_JMPc(block, COND_Z, final);
			}
			if (m_host.debugger_enabled())
			{
				UML_MOV(block, I0, description.pc);
				UML_STORE(block, &m_core->st_pcbase, 0, I0, SIZE_WORD, SCALE_x2);
				UML_DEBUG(block, I0);
			}
			if (loop_compiler.update_int_enable())
			{
				if (loop_compiler.pending_int_enable())
					UML_MOV(block, mem(&m_core->int_enable[0]), *loop_compiler.pending_int_enable());
				else
					UML_MOV(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[1]));
			}
			loop_compiler.int_enable_updated();
			generate(true, false, description);
		}
		UML_LABEL(block, final);

		// compile the last instruction as though it's outside the loop
		if (m_host.debugger_enabled())
		{
			UML_MOV(block, I0, (pcbase & XAAU_I_EXT) | ((pcbase + descriptions.size() - 1) & XAAU_I_MASK));
			UML_STORE(block, &m_core->st_pcbase, 0, I0, SIZE_WORD, SCALE_x2);
			UML_DEBUG(block, I0);
		}
		if (loop_compiler.update_int_enable())
		{
			if (loop_compiler.pending_int_enable())
				UML_MOV(block, mem(&m_core->int_enable[0]), *loop_compiler.pending_int_enable());
			else
				UML_MOV(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[1]));
		}
		loop_compiler.int_enable_updated();
		UML_MOV(block, mem(&m_core->cache_mode), cache::NONE);
		generate(true, true, descriptions.back());

		// finish off the function
		UML_TEST(block, I9, I9);
		UML_RETc(block, COND_Z);
		if (loop_compiler.servicing_interrupt())
		{
			UML_LOAD(block, I0, &m_core->xaau_pc, 0, SIZE_WORD, SCALE_x2);
			UML_HASHJMP(block, loop_compiler.mode(), I0, *m_no_code);
		}
		else
		{
			UML_TEST(block, mem(&m_core->int_enable), mem(&m_core->int_enable));
			UML_LOAD(block, I1, &m_core->xaau_pc, 0, SIZE_WORD, SCALE_x2);
			UML_MOV(block, I0, 2);
			UML_MOVc(block, COND_Z, I0, 1);
			UML_HASHJMP(block, I0, I1, *m_no_code);
		}
		block.end();
		return std::make_pair(direct_entry, dispatch_entry);
	}
	catch (...)
	{
		m_free_handles.emplace_back(direct_entry, dispatch_entry);
		throw;
	}
}

void dsp16_device_base::recompiler::reset_cache()
{
	for (auto const &info : m_loops)
		m_free_handles.emplace_back(info.direct_entry(), info.dispatch_entry());
	m_loops.clear();
	m_uml.reset();
}

void dsp16_device_base::recompiler::compile_static_helpers()
{
	// use an invariant block as this never needs to change
	drcuml_block &block(m_uml.begin_invariant_block(512));
	uml::code_label next_label(1U);

	// no code handler
	m_no_code = m_uml.handle_alloc("no_code");
	UML_HANDLE(block, *m_no_code);
	UML_EXIT(block, EXEC_MISSING_CODE);

	// standard entry point
	m_entry = m_uml.handle_alloc("entry");
	UML_HANDLE(block, *m_entry);
	UML_MOV(block, I1, 2);
	UML_TEST(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[0]));
	UML_MOVc(block, COND_Z, I1, 1);
	UML_MOV(block, I0, 0);
	UML_TEST(block, mem(&m_core->iack_out), mem(&m_core->iack_out));
	UML_MOVc(block, COND_NZ, I0, I1);
	UML_AND(block, I2, mem(&m_core->exec_flags), FLAGS_IACK_MASK);
	UML_CMP(block, I2, FLAGS_IACK_SET);
	UML_MOVc(block, COND_E, I0, 0);
	UML_CMP(block, I2, FLAGS_IACK_CLEAR);
	UML_MOVc(block, COND_E, I0, I1);
	UML_LOAD(block, I1, &m_core->xaau_pc, 0, SIZE_WORD, SCALE_x2);
	UML_HASHJMP(block, I0, I1, *m_no_code);

	// out of cycles in time slice handler
	m_out_of_cycles = m_uml.handle_alloc("out_of_cycles");
	UML_HANDLE(block, *m_out_of_cycles);
	UML_EXIT(block, EXEC_OUT_OF_CYCLES);

	// exit with status code handler
	m_status_exit = m_uml.handle_alloc("status_exit");
	UML_HANDLE(block, *m_status_exit);
	UML_GETEXP(block, I0);
	UML_EXIT(block, I0);

	// step peripherals (clobbers I0)
	m_step_peripherals = m_uml.handle_alloc("step_peripherals");
	uml::code_label const sio_done(next_label++);
	UML_HANDLE(block, *m_step_peripherals);
	UML_SUB(block, I0, mem(&m_core->sio_clk_div), 1);
	UML_JMPc(block, COND_NS, sio_done);
	UML_XOR(block, mem(&m_core->sio_clk), mem(&m_core->sio_clk), 1);
	UML_MOV(block, I0, mem(&m_core->sio_sioc));
	UML_TEST(block, I0, 1 << 2);
	UML_CALLCc(block, COND_NZ, &callbacks::sio_ick_active_edge, &m_host);
	UML_TEST(block, I0, 1 << 3);
	UML_CALLCc(block, COND_NZ, &callbacks::sio_ock_active_edge, &m_host);
	UML_MOV(block, I0, mem(&m_core->sio_clk_res));
	UML_LABEL(block, sio_done);
	UML_MOV(block, mem(&m_core->sio_clk_div), I0);
	UML_SUB(block, I0, mem(&m_core->pio_pids_cnt), 1);
	UML_MOVc(block, COND_NS, mem(&m_core->pio_pids_cnt), I0);
	UML_CALLCc(block, COND_Z, &callbacks::pio_pids_active_edge, &m_host);
	UML_SUB(block, I0, mem(&m_core->pio_pods_cnt), 1);
	UML_MOVc(block, COND_NS, mem(&m_core->pio_pods_cnt), I0);
	UML_CALLCc(block, COND_Z, &callbacks::pio_pods_active_edge, &m_host);
	UML_RET(block);

	// check interrupts (clobbers I0 and I1)
	m_check_interrupts = m_uml.handle_alloc("check_interrupts");
	uml::code_label const check_internal(next_label++);
	uml::code_label const take_interrupt(next_label++);
	UML_HANDLE(block, *m_check_interrupts);
	UML_TEST(block, I0, 0x0001);
	UML_JMPc(block, COND_Z, check_internal);
	UML_TEST(block, mem(&m_core->int_in), mem(&m_core->int_in));
	UML_JMPc(block, COND_Z, check_internal);
	UML_LOAD(block, I0, &m_core->pio_pioc, 0, SIZE_WORD, SCALE_x2);
	UML_OR(block, I0, I0, 0x0001);
	UML_STORE(block, &m_core->pio_pioc, 0, I0, SIZE_WORD, SCALE_x2);
	UML_JMP(block, take_interrupt);
	UML_LABEL(block, check_internal);
	UML_LOAD(block, I1, &m_core->pio_pioc, 0, SIZE_WORD, SCALE_x2);
	UML_AND(block, I0, I0, I1);
	UML_TEST(block, I0, 0x001eU);
	UML_RETc(block, COND_Z);
	UML_LABEL(block, take_interrupt);
	UML_AND(block, I0, mem(&m_core->exec_flags), ~FLAGS_IACK_MASK);
	UML_MOV(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[1]));
	UML_STORE(block, &m_core->xaau_pc, 0, 0x0001, SIZE_WORD, SCALE_x2);
	UML_OR(block, mem(&m_core->exec_flags), I0, FLAGS_IACK_SET);
	UML_CALLH(block, *m_step_peripherals);
	UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), 1);
	UML_CALLH(block, *m_step_peripherals);
	UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), 1);
	UML_HASHJMP(block, 0, 0x0001, *m_no_code);

	block.end();
}

/***********************************************************************
    instruction compiling functions
***********************************************************************/

void dsp16_device_base::recompiler::compile_goto_call_ja(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// FIXME: check predicate if this is the first instruction in a sequence
	if (BIT(description.opcode[0], 15))
		UML_STORE(block, &m_core->xaau_pr, 0, description.next_pc(), SIZE_WORD, SCALE_x2);
	UML_MOV(block, I0, description.targetpc);
	generate_update_pc(compiler, block, uml::I0);
	generate_step_cycle(compiler, block, false);
	generate_step_cycle(compiler, block, true);
	if (description.intrablock_branch())
		UML_JMP(block, description.targetpc | 0x8000'0000U);
	else
		UML_HASHJMP(block, compiler.mode(), description.targetpc, *m_no_code);
}

void dsp16_device_base::recompiler::compile_goto_b(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// FIXME: check predicate if this is the first instruction in a sequence
	u16 const b(op_b(description.opcode[0]));
	switch (b)
	{
	case 0x0: // return
		UML_LOAD(block, I1, &m_core->xaau_pr, 0, SIZE_WORD, SCALE_x2);
		generate_update_pc(compiler, block, uml::I1);
		break;
	case 0x1: // ireturn
		if (compiler.servicing_interrupt())
		{
			UML_AND(block, I0, mem(&m_core->exec_flags), ~FLAGS_IACK_MASK);
			UML_LOAD(block, I1, &m_core->xaau_pi, 0, SIZE_WORD, SCALE_x2);
			UML_OR(block, mem(&m_core->exec_flags), I0, FLAGS_IACK_CLEAR);
			generate_update_pc(compiler, block, uml::I1);
			generate_step_cycle(compiler, block, false);
			generate_step_cycle(compiler, block, true);
			UML_MOV(block, I0, 2);
			UML_TEST(block, mem(&m_core->int_enable[0]), mem(&m_core->int_enable[0]));
			UML_MOVc(block, COND_Z, I0, 1);
			UML_HASHJMP(block, I0, I1, *m_no_code);
			return;
		}
		else
		{
			UML_LOAD(block, I1, &m_core->xaau_pi, 0, SIZE_WORD, SCALE_x2);
			generate_update_pc(compiler, block, uml::I1);
		}
		break;
	case 0x2: // goto pt
	case 0x3: // call pt
		if (BIT(b, 0))
			UML_STORE(block, &m_core->xaau_pr, 0, description.next_pc(), SIZE_WORD, SCALE_x2);
		UML_LOAD(block, I1, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
		generate_update_pc(compiler, block, uml::I1);
		break;
	default:
		throw emu_fatalerror("%s(%s): reserved B value %01X (PC = %04X)", m_host.shortname(), m_host.tag(), b, description.pc);
	}
	generate_step_cycle(compiler, block, false);
	generate_step_cycle(compiler, block, true);
	UML_HASHJMP(block, compiler.mode(), I1, *m_no_code);
}

void dsp16_device_base::recompiler::compile_if_con_icall(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	if (BIT(description.opcode[0], 10))
	{
		UML_AND(block, I0, mem(&m_core->exec_flags), ~FLAGS_IACK_MASK);
		UML_STORE(block, &m_core->xaau_pc, 0, description.targetpc, SIZE_WORD, SCALE_x2);
		if (compiler.pi_shadow())
			UML_STORE(block, &m_core->xaau_pi, 0, description.next_pc(), SIZE_WORD, SCALE_x2);
		UML_OR(block, mem(&m_core->exec_flags), I0, FLAGS_IACK_SET);
		generate_step_cycle(compiler, block, false);
		generate_step_cycle(compiler, block, true);
		if (description.intrablock_branch() && compiler.servicing_interrupt())
			UML_JMP(block, description.targetpc | 0x8000'0000U);
		else
			UML_HASHJMP(block, 0, description.targetpc, *m_no_code);
	}
	else
	{
		generate_step_cycle(compiler, block, false);

		u16 const con(op_con(description.opcode[0]));
		if (0x0fU == con)
		{
			// false
			generate_step_cycle(compiler, block, false);
			generate_step_cycle(compiler, block, true);
		}
		else
		{
			bool const call((0x8U == (description.opcode[1] >> 12)) || (0xc300U == description.opcode[1]));
			uml::parameter target;
			if (BRANCH_TARGET_DYNAMIC != description.targetpc)
			{
				target = description.targetpc;
			}
			else
			{
				assert((description.opcode[1] >> 11) == 0x18U); // goto B
				u16 const b(op_b(description.opcode[1]));
				switch (b)
				{
				case 0x0: // return
					target = uml::I3;
					UML_LOAD(block, target, &m_core->xaau_pr, 0, SIZE_WORD, SCALE_x2);
					break;
				case 0x2: // goto pt
				case 0x3: // call pt
					target = uml::I3;
					UML_LOAD(block, target, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
					break;
				default:
					throw emu_fatalerror("Unimplemented if CON goto B\n");
				}
			}
			if (0x0eU == con)
			{
				UML_MOV(block, I1, target);
				generate_step_cycle(compiler, block, false);
				if (call)
					UML_STORE(block, &m_core->xaau_pr, 0, description.next_pc(), SIZE_WORD, SCALE_x2);
				generate_update_pc(compiler, block, uml::I0);
				generate_step_cycle(compiler, block, true);
				if (description.intrablock_branch())
					UML_JMP(block, description.targetpc | 0x8000'0000U);
				else
					UML_HASHJMP(block, compiler.mode(), target, *m_no_code);
			}
			else
			{
				UML_MOV(block, I1, description.next_pc());
				auto const generate =
						[this, &compiler, &block, &description, &con, &call, &target] (u16 mask, u16 invert)
						{
							UML_LOAD(block, I2, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
							generate_step_cycle(compiler, block, false);
							UML_TEST(block, I2, mask);
							if (call)
							{
								uml::code_label const skip(compiler.next_label());
								UML_JMPc(block, (BIT(con, 0) ^ invert) ? COND_NZ : COND_Z, skip);
								UML_STORE(block, &m_core->xaau_pr, 0, description.next_pc(), SIZE_WORD, SCALE_x2);
								UML_MOV(block, I1, target);
								UML_LABEL(block, skip);
							}
							else
							{
								UML_MOVc(block, (BIT(con, 0) ^ invert) ? COND_Z : COND_NZ, I1, target);
							}
							generate_update_pc(compiler, block, uml::I1);
							generate_step_cycle(compiler, block, true);
							UML_TEST(block, I2, mask);
							if (description.intrablock_branch())
							{
								UML_JMPc(block, (BIT(con, 0) ^ invert) ? COND_Z : COND_NZ, description.targetpc | 0x8000'0000U);
							}
							else
							{
								uml::code_label const skip(compiler.next_label());
								UML_JMPc(block, (BIT(con, 0) ^ invert) ? COND_NZ : COND_Z, skip);
								UML_HASHJMP(block, compiler.mode(), I1, *m_no_code);
								UML_LABEL(block, skip);
							}
						};
				switch (con)
				{
				case 0x00: // mi
				case 0x01: // pl
					generate(0x8000U, 0x0U);
					break;
				case 0x02: // eq
				case 0x03: // ne
					generate(0x4000U, 0x0U);
					break;
				case 0x04: // lvs
				case 0x05: // lvc
					generate(0x2000U, 0x0U);
					break;
				case 0x06: // mvs
				case 0x07: // mvc
					generate(0x1000U, 0x0U);
					break;
				case 0x10: // gt
				case 0x11: // le
					generate(0xc000U, 0x1U);
					break;
				default:
					throw emu_fatalerror("Unimplemented CON\n");
				}
			}
		}
	}
}

void dsp16_device_base::recompiler::compile_do(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	u16 const next_pc((description.pc & XAAU_I_EXT) | ((description.pc + 1) & XAAU_I_MASK));
	generate_update_pc(compiler, block, next_pc);

	u16 const ni(op_ni(description.opcode[0]));
	UML_MOV(block, mem(&m_core->cache_ptr), 1);
	UML_MOV(block, mem(&m_core->cache_iterations), op_k(description.opcode[0]));
	if (ni)
	{
		UML_MOV(block, mem(&m_core->cache_mode), cache::LOAD);
		for (unsigned i = 0U; ni > i; ++i)
			UML_STORE(block, &m_core->loop_cache[i + 1], 0, description.cache_descriptions[i].opcode[0], SIZE_WORD, SCALE_x2);
		UML_STORE(block, &m_core->cache_pcbase, 0, next_pc, SIZE_WORD, SCALE_x1);
		uml::code_handle *const loop_entry(compile_do_loop(compiler, description.cache_descriptions).first);
		UML_MOV(block, mem(&m_core->cache_limit), ni);
		generate_step_cycle(compiler, block, true);
		UML_CALLH(block, *loop_entry);
		if (description.cache_descriptions.back().pio_pioc_modified())
		{
			compiler.set_update_int_enable(std::nullopt);
			if (1U == ni)
				compiler.set_check_int_enable();
		}
		if ((1U < ni) && (description.cache_descriptions[ni - 2].pio_pioc_modified()))
			compiler.set_check_int_enable();
	}
	else
	{
		UML_MOV(block, mem(&m_core->cache_mode), cache::EXECUTE);
		UML_MOV(block, mem(&m_core->exec_phase), phase::PREFETCH);
		generate_step_cycle(compiler, block, true);
		if (compiler.loop_entry())
			UML_CALLH(block, *compiler.loop_entry());
		else
			UML_EXH(block, *m_status_exit, EXEC_CACHE_REDO);
		compiler.set_update_int_enable(std::nullopt);
		compiler.set_check_int_enable();
	}

	compiler.set_registers_unknown();
}

void dsp16_device_base::recompiler::compile_set_r_m(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());

	u16 const r((description.opcode[0] >> 9) & 0x0007U);
	u16 const m(description.opcode[0] & 0x01ff);
	switch (r)
	{
	case 0x0: // j
		UML_STORE(block, &m_core->yaau_j, 0, m | ((m & 0x0100) ? 0xfe00U : 0U), SIZE_WORD, SCALE_x2);
		compiler.set_yaau_j_value(util::sext(m, 9));
		break;
	case 0x1: // k
		UML_STORE(block, &m_core->yaau_k, 0, m | ((m & 0x0100) ? 0xfe00U : 0U), SIZE_WORD, SCALE_x2);
		compiler.set_yaau_k_value(util::sext(m, 9));
		break;
	case 0x2: // rb
		UML_STORE(block, &m_core->yaau_rb, 0, m, SIZE_WORD, SCALE_x2);
		break;
	case 0x3: // re
		UML_STORE(block, &m_core->yaau_re, 0, m, SIZE_WORD, SCALE_x2);
		break;
	case 0x4: // r0
	case 0x5: // r1
	case 0x6: // r2
	case 0x7: // r3
		UML_STORE(block, &m_core->yaau_r[r & 0x0003U], 0, m, SIZE_WORD, SCALE_x2);
		compiler.set_yaau_r_value(r & 0x0003U, m);
		break;
	}
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_move_r_n(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_step_cycle(compiler, block, false);

	u16 const r(op_r(description.opcode[0]));
	u16 const n(description.opcode[1]);
	switch (r)
	{
	case 0x00: // r0 (u)
	case 0x01: // r1 (u)
	case 0x02: // r2 (u)
	case 0x03: // r3 (u)
		UML_STORE(block, &m_core->yaau_r[r], 0, n & m_core->yaau_mask, SIZE_WORD, SCALE_x2);
		compiler.set_yaau_r_value(r, n & m_core->yaau_mask);
		break;
	case 0x04: // j (s)
		UML_STORE(block, &m_core->yaau_j, 0, m_core->yaau_extend(n), SIZE_WORD, SCALE_x2);
		compiler.set_yaau_j_value(m_core->yaau_extend(n));
		break;
	case 0x05: // k (s)
		UML_STORE(block, &m_core->yaau_k, 0, m_core->yaau_extend(n), SIZE_WORD, SCALE_x2);
		compiler.set_yaau_k_value(m_core->yaau_extend(n));
		break;
	case 0x06: // rb (u)
		UML_STORE(block, &m_core->yaau_rb, 0, n & m_core->yaau_mask, SIZE_WORD, SCALE_x2);
		break;
	case 0x07: // re (u)
		UML_STORE(block, &m_core->yaau_re, 0, n & m_core->yaau_mask, SIZE_WORD, SCALE_x2);
		break;
	case 0x08: // pt
		UML_STORE(block, &m_core->xaau_pt, 0, n, SIZE_WORD, SCALE_x2);
		break;
	case 0x09: // pr
		UML_STORE(block, &m_core->xaau_pr, 0, n, SIZE_WORD, SCALE_x2);
		break;
	case 0x0a: // pi
		// FIXME: reset PRNG
		if (!compiler.pi_shadow())
			UML_STORE(block, &m_core->xaau_pi, 0, n, SIZE_WORD, SCALE_x2);
		break;
	case 0x0b: // i (s)
		UML_STORE(block, &m_core->xaau_i, 0, util::sext(n, 12), SIZE_WORD, SCALE_x2);
		break;
	case 0x10: // x
		UML_STORE(block, &m_core->dau_x, 0, n, SIZE_WORD, SCALE_x2);
		break;
	case 0x11: // y
		if (BIT(compiler.auc_value(), 6))
			UML_ROLINS(block, mem(&m_core->dau_y), u32(n) << 16, 0, 0xffff'0000);
		else
			UML_MOV(block, mem(&m_core->dau_y), u32(n) << 16);
		break;
	case 0x12: // yl
		UML_ROLINS(block, mem(&m_core->dau_y), n, 0, 0x0000'ffff);
		break;
	case 0x13: // auc (u)
		UML_STORE(block, &m_core->dau_auc, 0, n & 0x007fU, SIZE_BYTE, SCALE_x1);
		compiler.set_auc_value(n & 0x007fU);
		break;
	case 0x14: // psw
		UML_STORE(block, &m_core->dau_psw, 0, n, SIZE_WORD, SCALE_x2);
		UML_DROLINS(block, mem(&m_core->dau_a[0]), util::sext(u64(n & 0x000fU) << 32, 36), 0, 0xffff'ffff'0000'0000);
		UML_DROLINS(block, mem(&m_core->dau_a[1]), util::sext(u64(n & 0x01e0U) << 27, 36), 0, 0xffff'ffff'0000'0000);
		break;
	case 0x15: // c0 (s)
	case 0x16: // c1 (s)
	case 0x17: // c2 (s)
		UML_STORE(block, &m_core->dau_c[r - 0x15], 0, u8(n), SIZE_BYTE, SCALE_x1);
		break;
	case 0x1c: // pioc
		UML_MOV(block, mem(&m_core->cb_param), (u32(description.opcode[0]) << 16) | n);
		UML_CALLC(block, &callbacks::set_r, &m_host);
		compiler.set_update_int_enable((n >> 5) & 0x001fU);
		break;
	default:
		UML_MOV(block, mem(&m_core->cb_param), (u32(description.opcode[0]) << 16) | n);
		UML_CALLC(block, &callbacks::set_r, &m_host);
	}
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_move_r_a(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());

	u16 const a(BIT(description.opcode[0], 12));
	if (compiler.auc_sat(a))
	{
		UML_DSAR(block, I1, mem(&m_core->dau_a[a]), 16);
	}
	else
	{
		UML_DMOV(block, I1, mem(&m_core->dau_a[a]));
		UML_DCMP(block, I1, 0x0000'0000'7fff'ffff);
		UML_MOVc(block, COND_G, I1, 0x7fff'ffff);
		UML_DCMP(block, I1, 0xffff'ffff'8000'0000);
		UML_MOVc(block, COND_L, I1, 0x8000'0000);
		UML_SAR(block, I1, I1, 16);
	}
	generate_set_r(compiler, block, description.opcode[0]);
	generate_step_cycle(compiler, block, false);
	generate_step_cycle(compiler, block, true);
	if (op_r(description.opcode[0]) == 0x13U)
	{
		uml::code_label const done(compiler.next_label());
		UML_CMP(block, I2, compiler.auc_value());
		UML_JMPc(block, COND_E, done);
		UML_HASHJMP(block, compiler.mode(), description.next_pc(), *m_no_code);
		UML_LABEL(block, done);
	}
}

void dsp16_device_base::recompiler::compile_move_a_r(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	bool const clear(!compiler.auc_clr(op_d(~description.opcode[0])));
	uml::parameter const at(uml::mem(&m_core->op_dau_at(description.opcode[0])));
	uml::parameter const value(generate_get_r(compiler, block, description.opcode[0]));
	UML_DSEXT(block, I0, value, SIZE_WORD);
	if (clear)
		UML_DSHL(block, at, I0, 16);
	else
		UML_DROLINS(block, at, I0, 16, 0xffff'ffff'ffff'0000);
	generate_step_cycle(compiler, block, false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_load_r_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_yaau_read(compiler, block, description.opcode[0]);
	generate_set_r(compiler, block, description.opcode[0]);
	if (((description.opcode[0] >> 2) & 0x0003U) != op_r(description.opcode[0]))
		generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, false);
	generate_step_cycle(compiler, block, true);
	if (op_r(description.opcode[0]) == 0x13U)
	{
		uml::code_label const done(compiler.next_label());
		UML_CMP(block, I2, compiler.auc_value());
		UML_JMPc(block, COND_E, done);
		UML_HASHJMP(block, compiler.mode(), description.next_pc(), *m_no_code);
		UML_LABEL(block, done);
	}
}

void dsp16_device_base::recompiler::compile_store_y_r(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_step_cycle(compiler, block, false);
	generate_yaau_write_r(compiler, block, &description, description.opcode[0]);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_if_con_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_if_con_f2(compiler, block, description);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], true);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_load_x_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_yaau_read(compiler, block, description.opcode[0]);
	UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_store_y_a(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_step_cycle(compiler, block, false);
	u16 const a(BIT(~description.opcode[0], 14));
	if (compiler.auc_sat(a))
	{
		if (op_x(description.opcode[0]))
			UML_DSAR(block, I1, mem(&m_core->dau_a[a]), 16);
		else
			UML_DMOV(block, I1, mem(&m_core->dau_a[a]));
	}
	else
	{
		UML_DMOV(block, I1, mem(&m_core->dau_a[a]));
		UML_DCMP(block, I1, 0x0000'0000'7fff'ffff);
		UML_MOVc(block, COND_G, I1, 0x7fff'ffff);
		UML_DCMP(block, I1, 0xffff'ffff'8000'0000);
		UML_MOVc(block, COND_L, I1, 0x8000'0000);
		if (op_x(description.opcode[0]))
			UML_SAR(block, I1, I1, 16);
	}
	generate_yaau_write(compiler, block, description.opcode[0], uml::I1);
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	generate_f1(compiler, block, description);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_load_y_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_yaau_read(compiler, block, description.opcode[0]);
	if (op_x(description.opcode[0]))
	{
		if (BIT(compiler.auc_value(), 6))
			UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
		else
			UML_SHL(block, mem(&m_core->dau_y), I1, 16);
	}
	else
	{
		UML_ROLINS(block, mem(&m_core->dau_y), I1, 0, 0x0000'ffff);
	}
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_load_y_y_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_yaau_read(compiler, block, description.opcode[0]);
	UML_LOAD(block, I2, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
	if (BIT(compiler.auc_value(), 6))
		UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
	else
		UML_SHL(block, mem(&m_core->dau_y), I1, 16);
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	UML_READ(block, I1, I2, SIZE_WORD, SPACE_PROGRAM);
	generate_step_cycle(compiler, block, false);
	generate_xaau_postmodify(compiler, block, description.opcode[0], uml::I2, uml::I0);
	UML_STORE(block, &m_core->xaau_pt, 0, I2, SIZE_WORD, SCALE_x2);
	UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_y_a_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	// FIXME: is saturation applied when transferring a to y?
	UML_DMOV(block, I4, mem(&m_core->dau_a[BIT(description.opcode[0], 12)]));
	generate_f1(compiler, block, description);
	UML_LOAD(block, I2, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
	UML_MOV(block, mem(&m_core->dau_y), I4);
	UML_READ(block, I1, I2, SIZE_WORD, SPACE_PROGRAM);
	generate_step_cycle(compiler, block, false);
	generate_xaau_postmodify(compiler, block, description.opcode[0], uml::I2, uml::I0);
	UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_load_at_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_yaau_read(compiler, block, description.opcode[0]);
	uml::parameter const at(uml::mem(&m_core->op_dau_at(description.opcode[0])));
	if (op_x(description.opcode[0]))
	{
		bool const clear(!compiler.auc_clr(op_d(~description.opcode[0])));
		if (clear)
			UML_DSHL(block, at, I1, 16);
		else
			UML_DROLINS(block, at, I1, 16, 0xffff'ffff'ffff'0000);
	}
	else
	{
		UML_DROLINS(block, at, I1, 0, 0x0000'0000'0000'ffff);
	}
	generate_yaau_postmodify(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_store_y_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	generate_step_cycle(compiler, block, false);
	generate_yaau_write_y(compiler, block, &description, description.opcode[0]);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_move_z_y(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	if (op_x(description.opcode[0]))
		UML_SAR(block, I3, mem(&m_core->dau_y), 16);
	else
		UML_MOV(block, I3, mem(&m_core->dau_y));
	generate_yaau_read(compiler, block, description.opcode[0]);
	if (op_x(description.opcode[0]))
	{
		if (BIT(compiler.auc_value(), 6))
			UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
		else
			UML_SHL(block, mem(&m_core->dau_y), I1, 16);
	}
	else
	{
		UML_ROLINS(block, mem(&m_core->dau_y), I1, 0, 0x0000'ffff);
	}
	generate_yaau_postmodify(compiler, block, nullptr, description.opcode[0], false); // can't elide postmodify
	generate_step_cycle(compiler, block, false);
	generate_yaau_write(compiler, block, description.opcode[0], uml::I3);
	generate_yaau_postmodify_z(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_move_z_at(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	uml::parameter const at(uml::mem(&m_core->op_dau_at(description.opcode[0])));
	if (compiler.auc_sat(op_d(~description.opcode[0])))
	{
		if (op_x(description.opcode[0]))
			UML_DSAR(block, I3, at, 16);
		else
			UML_DMOV(block, I3, at);
	}
	else
	{
		UML_DMOV(block, I3, at);
		UML_DCMP(block, I3, 0x0000'0000'7fff'ffff);
		UML_MOVc(block, COND_G, I3, 0x7fff'ffff);
		UML_DCMP(block, I3, 0xffff'ffff'8000'0000);
		UML_MOVc(block, COND_L, I3, 0x8000'0000);
		if (op_x(description.opcode[0]))
			UML_SAR(block, I3, I3, 16);
	}
	generate_yaau_read(compiler, block, description.opcode[0]);
	if (op_x(description.opcode[0]))
	{
		bool const clear(!compiler.auc_clr(op_d(~description.opcode[0])));
		if (clear)
			UML_DSHL(block, at, I1, 16);
		else
			UML_DROLINS(block, at, I1, 16, 0xffff'ffff'ffff'0000);
	}
	else
	{
		UML_DROLINS(block, at, I1, 0, 0x0000'0000'0000'ffff);
	}
	generate_yaau_postmodify(compiler, block, nullptr, description.opcode[0], false); // can't elide postmodify
	generate_step_cycle(compiler, block, false);
	generate_yaau_write(compiler, block, description.opcode[0], uml::I3);
	generate_yaau_postmodify_z(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

void dsp16_device_base::recompiler::compile_f1_move_z_y_load_x_pt(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	generate_update_pc(compiler, block, description.next_pc());
	generate_f1(compiler, block, description);
	UML_SAR(block, I3, mem(&m_core->dau_y), 16);
	generate_yaau_read(compiler, block, description.opcode[0]);
	UML_LOAD(block, I2, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
	if (BIT(compiler.auc_value(), 6))
		UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
	else
		UML_SHL(block, mem(&m_core->dau_y), I1, 16);
	generate_yaau_postmodify(compiler, block, nullptr, description.opcode[0], false); // can't elide postmodify
	UML_READ(block, I1, I2, SIZE_WORD, SPACE_PROGRAM);
	generate_step_cycle(compiler, block, false);
	generate_xaau_postmodify(compiler, block, description.opcode[0], uml::I2, uml::I0);
	UML_STORE(block, &m_core->xaau_pt, 0, I2, SIZE_WORD, SCALE_x2);
	generate_yaau_write(compiler, block, description.opcode[0], uml::I3);
	UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
	generate_yaau_postmodify_z(compiler, block, &description, description.opcode[0], false);
	generate_step_cycle(compiler, block, true);
}

/***********************************************************************
    common operations
***********************************************************************/

void dsp16_device_base::recompiler::generate_update_pc(compiler_state &compiler, drcuml_block &block, uml::parameter value)
{
	UML_STORE(block, &m_core->xaau_pc, 0, value, SIZE_WORD, SCALE_x2);
	if (compiler.pi_shadow())
		UML_STORE(block, &m_core->xaau_pi, 0, value, SIZE_WORD, SCALE_x2);
}

void dsp16_device_base::recompiler::generate_step_cycle(compiler_state &compiler, drcuml_block &block, bool check_cycles)
{
	UML_CALLH(block, *m_step_peripherals);
	UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), 1);
	if (check_cycles)
		UML_CALLHc(block, COND_LE, *m_out_of_cycles);
}

void dsp16_device_base::recompiler::generate_overlapped_rom_data_read(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	if (description.overlap_rom_data_read())
	{
		UML_LOAD(block, I0, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
		UML_READ(block, I5, I0, SIZE_WORD, SPACE_PROGRAM);
	}
}

uml::parameter dsp16_device_base::recompiler::generate_get_r(compiler_state &compiler, drcuml_block &block, u16 opcode)
{
	u16 const r(op_r(opcode));
	uml::parameter value(uml::I1);
	switch (r)
	{
	case 0x00: // r0 (u)
	case 0x01: // r1 (u)
	case 0x02: // r2 (u)
	case 0x03: // r3 (u)
		if (compiler.yaau_r_value(r))
			value = *compiler.yaau_r_value(r);
		else
			UML_LOAD(block, value, &m_core->yaau_r[r], 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x04: // j (s)
		if (compiler.yaau_j_value())
			value = *compiler.yaau_j_value();
		else
			UML_LOADS(block, value, &m_core->yaau_j, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x05: // k (s)
		if (compiler.yaau_k_value())
			value = *compiler.yaau_k_value();
		else
			UML_LOADS(block, value, &m_core->yaau_k, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x06: // rb (u)
		UML_LOAD(block, value, &m_core->yaau_rb, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x07: // re (u)
		UML_LOAD(block, value, &m_core->yaau_re, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x08: // pt
		UML_LOAD(block, value, &m_core->xaau_pt, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x09: // pr
		UML_LOAD(block, value, &m_core->xaau_pr, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x0a: // pi
		UML_LOAD(block, value, &m_core->xaau_pi, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x0b: // i (s)
		UML_LOADS(block, value, &m_core->xaau_i, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x10: // x
		UML_LOAD(block, value, &m_core->dau_x, 0, SIZE_WORD, SCALE_x2);
		break;
	case 0x11: // y
		UML_SAR(block, value, mem(&m_core->dau_y), 16);
		break;
	case 0x12: // yl
		value = uml::mem(&m_core->dau_y);
		break;
	case 0x13: // auc (u)
		UML_MOV(block, value, compiler.auc_value());
		break;
	case 0x14: // psw
		UML_LOAD(block, value, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DROLINS(block, value, mem(&m_core->dau_a[0]), 64 - 32, 0x000f);
		UML_DROLINS(block, value, mem(&m_core->dau_a[1]), 64 - 27, 0x01e0);
		break;
	case 0x15: // c0 (s)
	case 0x16: // c1 (s)
	case 0x17: // c2 (s)
		UML_LOADS(block, value, &m_core->dau_c[r - 0x15], 0, SIZE_BYTE, SCALE_x1);
		break;
	default:
		UML_MOV(block, mem(&m_core->cb_param), u32(opcode) << 16);
		UML_CALLC(block, &callbacks::get_r, &m_host);
		UML_MOV(block, value, mem(&m_core->cb_param));
	}
	return value;
}

void dsp16_device_base::recompiler::generate_set_r(compiler_state &compiler, drcuml_block &block, u16 opcode)
{
	// expects value in I1, puts updated AUC values in I2, clobbers I1 and I2
	u16 const r(op_r(opcode));
	switch (r)
	{
	case 0x00: // r0 (u)
	case 0x01: // r1 (u)
	case 0x02: // r2 (u)
	case 0x03: // r3 (u)
		if (0xffffU != m_core->yaau_mask)
			UML_AND(block, I1, I1, m_core->yaau_mask);
		UML_STORE(block, &m_core->yaau_r[r], 0, I1, SIZE_WORD, SCALE_x2);
		compiler.set_yaau_r_unknown(r);
		break;
	case 0x04: // j (s)
		if (0xffffU != m_core->yaau_mask)
			UML_BFXS(block, I1, I1, 0, m_host.m_yaau_bits);
		UML_STORE(block, &m_core->yaau_j, 0, I1, SIZE_WORD, SCALE_x2);
		compiler.set_yaau_j_unknown();
		break;
	case 0x05: // k (s)
		if (0xffffU != m_core->yaau_mask)
			UML_BFXS(block, I1, I1, 0, m_host.m_yaau_bits);
		UML_STORE(block, &m_core->yaau_k, 0, I1, SIZE_WORD, SCALE_x2);
		compiler.set_yaau_k_unknown();
		break;
	case 0x06: // rb (u)
		if (0xffffU != m_core->yaau_mask)
			UML_AND(block, I1, I1, m_core->yaau_mask);
		UML_STORE(block, &m_core->yaau_rb, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x07: // re (u)
		if (0xffffU != m_core->yaau_mask)
			UML_AND(block, I1, I1, m_core->yaau_mask);
		UML_STORE(block, &m_core->yaau_re, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x08: // pt
		UML_STORE(block, &m_core->xaau_pt, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x09: // pr
		UML_STORE(block, &m_core->xaau_pr, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x0a: // pi
		// FIXME: reset PRNG
		if (!compiler.pi_shadow())
			UML_STORE(block, &m_core->xaau_pi, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x0b: // i (s)
		UML_BFXS(block, I1, I1, 0, 12);
		UML_STORE(block, &m_core->xaau_i, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x10: // x
		UML_STORE(block, &m_core->dau_x, 0, I1, SIZE_WORD, SCALE_x2);
		break;
	case 0x11: // y
		if (BIT(compiler.auc_value(), 6))
			UML_ROLINS(block, mem(&m_core->dau_y), I1, 16, 0xffff'0000);
		else
			UML_SHL(block, mem(&m_core->dau_y), I1, 16);
		break;
	case 0x12: // yl
		UML_ROLINS(block, mem(&m_core->dau_y), I1, 0, 0x0000'ffff);
		break;
	case 0x13: // auc (u)
		UML_AND(block, I2, I1, 0x007fU);
		UML_STORE(block, &m_core->dau_auc, 0, I2, SIZE_BYTE, SCALE_x1);
		break;
	case 0x14: // psw
		UML_STORE(block, &m_core->dau_psw, 0, I1, SIZE_WORD, SCALE_x2);
		UML_DBFXS(block, I2, I1, 0, 4);
		UML_DROLINS(block, mem(&m_core->dau_a[0]), I2, 32, 0xffff'ffff'0000'0000);
		UML_DBFXS(block, I2, I1, 5, 4);
		UML_DROLINS(block, mem(&m_core->dau_a[1]), I2, 32, 0xffff'ffff'0000'0000);
		break;
	case 0x15: // c0 (s)
	case 0x16: // c1 (s)
	case 0x17: // c2 (s)
		UML_STORE(block, &m_core->dau_c[r - 0x15], 0, I1, SIZE_BYTE, SCALE_x1);
		break;
	case 0x1c: // pioc
		UML_ROLINS(block, I1, u32(opcode) << 16, 0, 0xffff'0000);
		UML_MOV(block, mem(&m_core->cb_param), I1);
		UML_CALLC(block, &callbacks::set_r, &m_host);
		compiler.set_update_int_enable(std::nullopt);
		break;
	default:
		UML_ROLINS(block, I1, u32(opcode) << 16, 0, 0xffff'0000);
		UML_MOV(block, mem(&m_core->cb_param), I1);
		UML_CALLC(block, &callbacks::set_r, &m_host);
	}
}

void dsp16_device_base::recompiler::generate_f1(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// clobbers I0, I1, I2 and I3
	uml::parameter const s(uml::mem(&m_core->op_dau_as(description.opcode[0])));
	uml::parameter const d(uml::mem(&m_core->op_dau_ad(description.opcode[0])));
	u16 const f1(op_f1(description.opcode[0]));
	auto const generate_get_p =
			[this, &block, &compiler, &description] ()
			{
				UML_DLOADS(block, I0, &m_core->dau_p, 0, SIZE_DWORD, SCALE_x4);
				switch (compiler.auc_align())
				{
				case 0x0:
					break;
				case 0x1:
					UML_DSAR(block, I0, I0, 2);
					break;
				case 0x2:
					UML_DSHL(block, I0, I0, 2);
					break;
				case 0x3:
				default:
					throw emu_fatalerror("%s(%s): reserved ALIGN value %01X (PC = %04X)", m_host.shortname(), m_host.tag(), compiler.auc_align(), description.pc);
				}
			};
	auto const generate_mul =
			[this, &block, &description, &f1] ()
			{
				if (!BIT(f1, 2) && (!DSP16_ELIDE_MULTIPLY || description.dau_p_required()))
				{
					UML_LOADS(block, I0, &m_core->dau_x, 0, SIZE_WORD, SCALE_x2);
					UML_SAR(block, I1, mem(&m_core->dau_y), 16);
					UML_MULSLW(block, mem(&m_core->dau_p), I0, I1);
				}
			};
	switch (f1)
	{
	case 0x0: // aD = p ; p = x*y
	case 0x4: // aD = p
		UML_DLOADS(block, I0, &m_core->dau_p, 0, SIZE_DWORD, SCALE_x4);
		switch (compiler.auc_align())
		{
		case 0x0:
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_32(compiler, block, description);
			break;
		case 0x1:
			UML_DSAR(block, I0, I0, 2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_32(compiler, block, description);
			break;
		case 0x2:
			UML_DSHL(block, I0, I0, 2);
			generate_dau_set_psw_flags(compiler, block, description);
			UML_DMOV(block, d, I3);
			break;
		case 0x3:
		default:
			throw emu_fatalerror("%s(%s): reserved ALIGN value %01X (PC = %04X)", m_host.shortname(), m_host.tag(), compiler.auc_align(), description.pc);
		}
		generate_mul();
		break;
	case 0x1: // aD = aS + p ; p = x*y
	case 0x5: // aD = aS + p
		generate_get_p();
		UML_DADD(block, I0, s, I0);
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		generate_mul();
		break;
	case 0x2: // p = x*y
	case 0x6: // NOP
		generate_mul();
		break;
	case 0x3: // aD = aS - p ; p = x*y
	case 0x7: // aD = aS - p
		generate_get_p();
		UML_DSUB(block, I0, s, I0);
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		generate_mul();
		break;
	case 0x8: // aD = aS | y
		UML_DLOADS(block, I0, &m_core->dau_y, 0, SIZE_DWORD, SCALE_x4);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DOR(block, I0, s, I0);
		generate_dau_set_psw_flags_36(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	case 0x9: // aD = aS ^ y
		UML_DLOADS(block, I0, &m_core->dau_y, 0, SIZE_DWORD, SCALE_x4);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DXOR(block, I0, s, I0);
		generate_dau_set_psw_flags_36(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	case 0xa: // aS & y
	case 0xe: // aD = aS & y
		UML_DLOADS(block, I0, &m_core->dau_y, 0, SIZE_DWORD, SCALE_x4);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DAND(block, I0, s, I0);
		if (BIT(f1, 2))
			UML_DMOV(block, d, I0);
		generate_dau_set_psw_flags_36(compiler, block, description);
		break;
	case 0xb: // aS - y
	case 0xf: // aD = aS - y
		UML_DLOADS(block, I0, &m_core->dau_y, 0, SIZE_DWORD, SCALE_x4);
		UML_DSUB(block, I0, s, I0);
		generate_dau_set_psw_flags(compiler, block, description);
		if (BIT(f1, 2))
			UML_DMOV(block, d, I3);
		break;
	case 0xc: // aD = y
		UML_MOV(block, I0, mem(&m_core->dau_y));
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0xd: // aD = aS + y
		UML_DLOADS(block, I0, &m_core->dau_y, 0, SIZE_DWORD, SCALE_x4);
		UML_DADD(block, I0, s, I0);
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	}
}

void dsp16_device_base::recompiler::generate_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	uml::parameter const s(uml::mem(&m_core->op_dau_as(description.opcode[0])));
	uml::parameter const d(uml::mem(&m_core->op_dau_ad(description.opcode[0])));
	switch (op_f2(description.opcode[0]))
	{
	case 0x0: // aD = aS >> 1
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		{
			UML_DSAR(block, I0, s, 1);
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_36(compiler, block, description);
		}
		else
		{
			UML_DSAR(block, d, s, 1);
		}
		break;
	case 0x1: // aD = aS << 1
		UML_DMOV(block, I0, s);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_SHL(block, I0, I0, 1);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0x2: // aD = aS >> 4
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		{
			UML_DSAR(block, I0, s, 4);
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_36(compiler, block, description);
		}
		else
		{
			UML_DSAR(block, d, s, 4);
		}
		break;
	case 0x3: // aD = aS << 4
		UML_DMOV(block, I0, s);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_SHL(block, I0, I0, 4);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0x4: // aD = aS >> 8
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		{
			UML_DSAR(block, I0, s, 8);
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_36(compiler, block, description);
		}
		else
		{
			UML_DSAR(block, d, s, 8);
		}
		break;
	case 0x5: // aD = aS << 8
		UML_DMOV(block, I0, s);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_SHL(block, I0, I0, 8);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0x6: // aD = aS >> 16
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		{
			UML_DSAR(block, I0, s, 16);
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_36(compiler, block, description);
		}
		else
		{
			UML_DSAR(block, d, s, 16);
		}
		break;
	case 0x7: // aD = aS << 16
		UML_DMOV(block, I0, s);
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_SHL(block, I0, I0, 16);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0x8: // aD = p
		UML_DLOADS(block, I0, &m_core->dau_p, 0, SIZE_DWORD, SCALE_x4);
		switch (compiler.auc_align())
		{
		case 0x0:
			if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
				UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_32(compiler, block, description);
			break;
		case 0x1:
			if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
				UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DSAR(block, I0, I0, 2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_32(compiler, block, description);
			break;
		case 0x2:
			UML_DSHL(block, I0, I0, 2);
			generate_dau_set_psw_flags(compiler, block, description);
			UML_DMOV(block, d, I3);
			break;
		case 0x3:
		default:
			throw emu_fatalerror("%s(%s): reserved ALIGN value %01X (PC = %04X)", m_host.shortname(), m_host.tag(), compiler.auc_align(), description.pc);
		}
		break;
	case 0x9: // aDh = aSh + 1
		UML_DADD(block, I0, s, 1 << 16);
		UML_DAND(block, I0, I0, ~((s64(1) << 16) - 1));
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	case 0xb: // aD = rnd(aS)
		// FIXME: behaviour is not clear
		// p 3-13: "Round upper 20 bits of accumulator."
		// p 3-14: "The contents of the source accumulator, aS, are rounded to 16 bits, and the sign-extended result is placed in aD[35 - 16] with zeroes in aD[15 - 0]."
		// It presumably rounds to nearest, but does it yield a 16-bit or 20-bit result, and what does it do about overflow?
		UML_MOV(block, I1, 1 << 15);
		UML_DAND(block, I0, s, s);
		UML_MOVc(block, COND_S, I1, (1 << 15) - 1);
		UML_DADD(block, I0, I0, I1);
		UML_DAND(block, I0, I0, ~((u64(1) << 16) - 1));
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DMOV(block, d, I0);
		generate_dau_set_psw_flags_36(compiler, block, description);
		break;
	case 0xc: // aD = y
		UML_MOV(block, I0, mem(&m_core->dau_y));
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
		UML_DSEXT(block, d, I0, SIZE_DWORD);
		generate_dau_set_psw_flags_32(compiler, block, description);
		break;
	case 0xd: // aD = aS + 1
		UML_DADD(block, I0, s, 1);
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	case 0xe: // aD = aS
		if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		{
			UML_DMOV(block, I0, s);
			UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_DMOV(block, d, I0);
			generate_dau_set_psw_flags_36(compiler, block, description);
		}
		else
		{
			UML_DMOV(block, d, s);
		}
		break;
	case 0xf: // aD = -aS
		// FIXME: does this detect negation of largest negative number as overflow?
		UML_DSUB(block, I0, 0, s);
		generate_dau_set_psw_flags(compiler, block, description);
		UML_DMOV(block, d, I3);
		break;
	default:
		throw emu_fatalerror("Unimplemented F2 %01X\n", op_f2(description.opcode[0]));
	}
}

void dsp16_device_base::recompiler::generate_if_con_f2(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	u16 const con(op_con(description.opcode[0]));
	if (0x0eU == con)
	{
		// true
		generate_f2(compiler, block, description);
	}
	else if (0x0fU == con)
	{
		// false
	}
	else
	{
		uml::code_label const skip(compiler.next_label());
		switch (con)
		{
		case 0x00: // mi
		case 0x01: // pl
			UML_LOAD(block, I0, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_TEST(block, I0, 0x8000);
			UML_JMPc(block, BIT(con, 0) ? COND_NZ : COND_Z, skip);
			break;
		case 0x02: // eq
		case 0x03: // ne
			UML_LOAD(block, I0, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_TEST(block, I0, 0x4000);
			UML_JMPc(block, BIT(con, 0) ? COND_NZ : COND_Z, skip);
			break;
		case 0x04: // lvs
		case 0x05: // lvc
			UML_LOAD(block, I0, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_TEST(block, I0, 0x2000);
			UML_JMPc(block, BIT(con, 0) ? COND_NZ : COND_Z, skip);
			break;
		case 0x06: // mvs
		case 0x07: // mvc
			UML_LOAD(block, I0, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_TEST(block, I0, 0x1000);
			UML_JMPc(block, BIT(con, 0) ? COND_NZ : COND_Z, skip);
			break;
		case 0x10: // gt
		case 0x11: // le
			UML_LOAD(block, I0, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
			UML_TEST(block, I0, 0xc000);
			UML_JMPc(block, BIT(con, 0) ? COND_Z : COND_NZ, skip);
			break;
		default:
			throw emu_fatalerror("Unimplemented CON\n");
		}
		generate_f2(compiler, block, description);
		UML_LABEL(block, skip);
	}
}


void dsp16_device_base::recompiler::generate_dau_set_psw_flags(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// expects result in I0, leaves sign-extended result in I3, clobbers I1 and I2
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		UML_LOAD(block, I1, &m_core->dau_psw, 0, SIZE_WORD, SCALE_x2);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_lmi_required())
		UML_DROLINS(block, I1, I0, 64 - (35 - 15), 0x8000);
	UML_DBFXS(block, I3, I0, 0, 36);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_leq_required())
	{
		UML_SETc(block, COND_Z, I2);
		UML_ROLINS(block, I1, I2, 14, 0x4000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_llv_required())
	{
		UML_DCMP(block, I0, I3);
		UML_SETc(block, COND_NE, I2);
		UML_ROLINS(block, I1, I2, 13, 0x2000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_lmv_required())
	{
		UML_DSEXT(block, I2, I0, SIZE_DWORD);
		UML_DXOR(block, I2, I2, I0);
		UML_DTEST(block, I2, 0x0000'000f'0000'0000);
		UML_SETc(block, COND_NZ, I2);
		UML_ROLINS(block, I1, I2, 12, 0x1000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		UML_STORE(block, &m_core->dau_psw, 0, I1, SIZE_WORD, SCALE_x2);
}

void dsp16_device_base::recompiler::generate_dau_set_psw_flags_36(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// expects result in I0 and PSW in I1, clobbers I1 and I2
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_llv_required())
		UML_AND(block, I1, I1, 0x0fff);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_lmi_required())
		UML_ROLINS(block, I1, I0, 32 - (31 - 15), 0x8000);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_leq_required())
	{
		UML_DTEST(block, I0, I0);
		UML_SETc(block, COND_Z, I2);
		UML_ROLINS(block, I1, I2, 14, 0x4000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_lmv_required())
	{
		UML_DSEXT(block, I2, I0, SIZE_DWORD);
		UML_DXOR(block, I2, I2, I0);
		UML_DTEST(block, I2, 0x0000'000f'0000'0000);
		UML_SETc(block, COND_NZ, I2);
		UML_ROLINS(block, I1, I2, 12, 0x1000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		UML_STORE(block, &m_core->dau_psw, 0, I1, SIZE_WORD, SCALE_x2);
}

void dsp16_device_base::recompiler::generate_dau_set_psw_flags_32(compiler_state &compiler, drcuml_block &block, opcode_desc const &description)
{
	// expects result in I0 and PSW in I1, clobbers I1 and I2
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_llv_required() || description.dau_psw_lmv_required())
		UML_AND(block, I1, I1, 0x0fff);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_lmi_required())
		UML_ROLINS(block, I1, I0, 32 - (31 - 15), 0x8000);
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_leq_required())
	{
		UML_TEST(block, I0, I0);
		UML_SETc(block, COND_Z, I2);
		UML_ROLINS(block, I1, I2, 14, 0x4000);
	}
	if (!DSP16_ELIDE_FLAGS || description.dau_psw_flags_required())
		UML_STORE(block, &m_core->dau_psw, 0, I1, SIZE_WORD, SCALE_x2);
}

void dsp16_device_base::recompiler::generate_xaau_postmodify(compiler_state &compiler, drcuml_block &block, u16 opcode, uml::parameter value, uml::parameter temp)
{
	if (op_x(opcode))
	{
		UML_LOADS(block, temp, &m_core->xaau_i, 0, SIZE_WORD, SCALE_x2);
		UML_ADD(block, temp, value, temp);
	}
	else
	{
		UML_ADD(block, temp, value, 1);
	}
	UML_ROLINS(block, value, temp, 0, XAAU_I_MASK);
	UML_STORE(block, &m_core->xaau_pt, 0, value, SIZE_WORD, SCALE_x2);
}

void dsp16_device_base::recompiler::generate_yaau_postmodify(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode, bool load)
{
	// expects rN in I0, clobbers I0 and I1
	if (DSP16_ELIDE_POSTMODIFY && description && !description->yaau_r_required((opcode >> 2) & 0x0003U))
		return;
	std::optional<u16> const &r_value(compiler.yaau_r_value((opcode >> 2) & 0x0003U));
	switch (opcode & 0x0003U)
	{
	case 0x0: // *rN
		break;
	case 0x1: // *rN++
		{
			uml::code_label const increment(compiler.next_label());
			uml::code_label const store(compiler.next_label());
			UML_LOAD(block, I1, &m_core->yaau_re, 0, SIZE_WORD, SCALE_x2);
			if (r_value)
			{
				UML_TEST(block, I1, I1);
				UML_JMPc(block, COND_Z, increment);
				UML_CMP(block, I1, *r_value);
				UML_JMPc(block, COND_NE, increment);
				UML_LOAD(block, I0, &m_core->yaau_rb, 0, SIZE_WORD, SCALE_x2);
				UML_JMP(block, store);
				UML_LABEL(block, increment);
				UML_MOV(block, I0, (*r_value + 1) & m_core->yaau_mask);
			}
			else
			{
				if (load)
					UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
				UML_TEST(block, I1, I1);
				UML_JMPc(block, COND_Z, increment);
				UML_CMP(block, I0, I1);
				UML_JMPc(block, COND_NE, increment);
				UML_LOAD(block, I0, &m_core->yaau_rb, 0, SIZE_WORD, SCALE_x2);
				UML_JMP(block, store);
				UML_LABEL(block, increment);
				UML_ADD(block, I0, I0, 1);
				if (0xffffU != m_core->yaau_mask)
					UML_AND(block, I0, I0, m_core->yaau_mask);
			}
			UML_LABEL(block, store);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_unknown((opcode >> 2) & 0x0003U);
		}
		break;
	case 0x2: // *rN--
		if (r_value)
		{
			u16 const updated((*r_value - 1) & m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, updated, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_value((opcode >> 2) & 0x0003U, updated);
		}
		else
		{
			if (load)
				UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
			UML_SUB(block, I0, I0, 1);
			if (0xffffU != m_core->yaau_mask)
				UML_AND(block, I0, I0, m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
		}
		break;
	case 0x3: // *rN++j
		if (r_value && compiler.yaau_j_value())
		{
			u16 const updated((*r_value + *compiler.yaau_j_value()) & m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, updated, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_value((opcode >> 2) & 0x0003U, updated);
		}
		else
		{
			if (load)
				UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
			UML_LOADS(block, I1, &m_core->yaau_j, 0, SIZE_WORD, SCALE_x2);
			UML_ADD(block, I0, I0, I1);
			if (0xffffU != m_core->yaau_mask)
				UML_AND(block, I0, I0, m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
		}
		break;
	}
}

void dsp16_device_base::recompiler::generate_yaau_postmodify_z(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode, bool load)
{
	// expects rN in I0, clobbers I0 and I1
	if (DSP16_ELIDE_POSTMODIFY && description && !description->yaau_r_required((opcode >> 2) & 0x0003U))
		return;
	std::optional<u16> const &r_value(compiler.yaau_r_value((opcode >> 2) & 0x0003U));
	switch (opcode & 0x0003U)
	{
	case 0x0: // *rNzp
		{
			uml::code_label const increment(compiler.next_label());
			uml::code_label const store(compiler.next_label());
			UML_LOAD(block, I1, &m_core->yaau_re, 0, SIZE_WORD, SCALE_x2);
			if (r_value)
			{
				UML_TEST(block, I1, I1);
				UML_JMPc(block, COND_Z, increment);
				UML_CMP(block, I1, *r_value);
				UML_JMPc(block, COND_NE, increment);
				UML_LOAD(block, I0, &m_core->yaau_rb, 0, SIZE_WORD, SCALE_x2);
				UML_JMP(block, store);
				UML_LABEL(block, increment);
				UML_MOV(block, I0, (*r_value + 1) & m_core->yaau_mask);
			}
			else
			{
				if (load)
					UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
				UML_TEST(block, I1, I1);
				UML_JMPc(block, COND_Z, increment);
				UML_CMP(block, I0, I1);
				UML_JMPc(block, COND_NE, increment);
				UML_LOAD(block, I0, &m_core->yaau_rb, 0, SIZE_WORD, SCALE_x2);
				UML_JMP(block, store);
				UML_LABEL(block, increment);
				UML_ADD(block, I0, I0, 1);
				if (0xffffU != m_core->yaau_mask)
					UML_AND(block, I0, I0, m_core->yaau_mask);
			}
			UML_LABEL(block, store);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_unknown((opcode >> 2) & 0x0003U);
		}
		break;
	case 0x1: // *rNpz
		break;
	case 0x2: // *rNm2
		if (r_value)
		{
			u16 const updated((*r_value + 2) & m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, updated, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_value((opcode >> 2) & 0x0003U, updated);
		}
		else
		{
			if (load)
				UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
			UML_ADD(block, I0, I0, 2);
			if (0xffffU != m_core->yaau_mask)
				UML_AND(block, I0, I0, m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
		}
		break;
	case 0x3: // *rNjk
		if (r_value && compiler.yaau_k_value())
		{
			u16 const updated((*r_value + *compiler.yaau_k_value()) & m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, updated, SIZE_WORD, SCALE_x2);
			compiler.set_yaau_r_value((opcode >> 2) & 0x0003U, updated);
		}
		else
		{
			if (load)
				UML_LOAD(block, I0, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
			UML_LOADS(block, I1, &m_core->yaau_k, 0, SIZE_WORD, SCALE_x2);
			UML_ADD(block, I0, I0, I1);
			if (0xffffU != m_core->yaau_mask)
				UML_AND(block, I0, I0, m_core->yaau_mask);
			UML_STORE(block, &m_core->op_yaau_r(opcode), 0, I0, SIZE_WORD, SCALE_x2);
		}
		break;
	}
}

void dsp16_device_base::recompiler::generate_yaau_read(compiler_state &compiler, drcuml_block &block, u16 opcode)
{
	// places rN in I0 if not known and the result in I1, does not perform postmodify step
	std::optional<u16> const &r_value(compiler.yaau_r_value((opcode >> 2) & 0x0003U));
	uml::parameter address;
	if (!r_value)
	{
		address = uml::I0;
		UML_LOAD(block, address, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
	}
	else if (m_host.debugger_enabled())
	{
		address = *r_value;
	}
	else
	{
		address = *r_value & m_host.m_workram_mask;
	}
	if (m_host.debugger_enabled())
	{
		UML_READ(block, I1, address, SIZE_WORD, SPACE_DATA);
		UML_DSEXT(block, I1, I1, SIZE_WORD);
	}
	else
	{
		if (!r_value)
		{
			UML_AND(block, I1, address, m_host.m_workram_mask);
			address = uml::I1;
		}
		UML_DLOADS(block, I1, &m_host.m_workram[0], address, SIZE_WORD, SCALE_x2);
	}
}

void dsp16_device_base::recompiler::generate_yaau_write(compiler_state &compiler, drcuml_block &block, u16 opcode, uml::parameter value)
{
	// places rN in I0 if not known, clobbers I2, does not perform postmodify step
	std::optional<u16> const &r_value(compiler.yaau_r_value((opcode >> 2) & 0x0003U));
	uml::parameter address;
	if (!r_value)
	{
		address = uml::I0;
		UML_LOAD(block, address, &m_core->op_yaau_r(opcode), 0, SIZE_WORD, SCALE_x2);
	}
	else if (m_host.debugger_enabled())
	{
		address = *r_value;
	}
	else
	{
		address = *r_value & m_host.m_workram_mask;
	}
	if (m_host.debugger_enabled())
	{
		UML_WRITE(block, address, value, SIZE_WORD, SPACE_DATA);
	}
	else
	{
		if (!r_value)
		{
			UML_AND(block, I2, address, m_host.m_workram_mask);
			address = uml::I2;
		}
		UML_STORE(block, &m_host.m_workram[0], address, value, SIZE_WORD, SCALE_x2);
	}
}

void dsp16_device_base::recompiler::generate_yaau_write_r(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode)
{
	uml::parameter const value(generate_get_r(compiler, block, opcode));
	generate_yaau_write(compiler, block, opcode, value);
	generate_yaau_postmodify(compiler, block, description, opcode, false);
}

void dsp16_device_base::recompiler::generate_yaau_write_y(compiler_state &compiler, drcuml_block &block, opcode_desc const *description, u16 opcode)
{
	if (op_x(opcode))
	{
		UML_SAR(block, I1, mem(&m_core->dau_y), 16);
		generate_yaau_write(compiler, block, opcode, uml::I1);
	}
	else
	{
		generate_yaau_write(compiler, block, opcode, uml::mem(&m_core->dau_y));
	}
	generate_yaau_postmodify(compiler, block, description, opcode, false);
}

/***********************************************************************
    logging functions
***********************************************************************/

void dsp16_device_base::recompiler::log_descriptions(opcode_desc const *descriptions)
{
	util::ovectorstream buffer;
	buffer.imbue(std::locale::classic());

	m_uml.log_printf("\nDescriptor list @%04X\n", descriptions->pc);
	for ( ; descriptions; descriptions = descriptions->next())
	{
		// log PC, target PC for branches and flags
		buffer.clear();
		buffer.seekp(0);
		descriptions->log_flags(buffer);
		buffer.put('\0');
		m_uml.log_printf("%04X t:%08X f:%s: ", descriptions->pc, descriptions->targetpc, &buffer.vec()[0]);

		// disassemble the current instruction
		buffer.clear();
		buffer.seekp(0);
		m_disassembler.disassemble_one(buffer, descriptions->pc, descriptions->opcode);
		buffer.put('\0');
		m_uml.log_printf(
				descriptions->regin.any() || descriptions->regout.any() ? "%-40s" : "%s",
				&buffer.vec()[0]);

		// log register dependencies
		buffer.clear();
		buffer.seekp(0);
		if (descriptions->regin.any())
		{
			descriptions->log_registers_used(buffer);
			if (descriptions->regout.any())
				buffer << ' ';
		}
		if (descriptions->regout.any())
			descriptions->log_registers_modified(buffer);
		buffer.put('\0');
		m_uml.log_printf("%s\n", &buffer.vec()[0]);

		// disassemble content of do blocks
		if (!descriptions->invalid_opcode() && ((descriptions->opcode[0] >> 11) == 0x0e) && op_ni(descriptions->opcode[0]))
		{
			for (unsigned i = 0U; op_ni(descriptions->opcode[0]) > i; ++i)
			{
				opcode_desc const &next(descriptions->cache_descriptions[i]);

				buffer.clear();
				buffer.seekp(0);
				next.log_flags(buffer);
				buffer.put('\0');
				m_uml.log_printf("%04X t:         f:%s:     ", next.pc, &buffer.vec()[0]);

				buffer.clear();
				buffer.seekp(0);
				m_disassembler.disassemble_one(buffer, next.pc, &next.opcode[0]);
				buffer.put('\0');
				m_uml.log_printf(
						next.regin.any() || next.regout.any() ? "%-36s" : "%s",
						&buffer.vec()[0]);

				buffer.clear();
				buffer.seekp(0);
				if (next.regin.any())
				{
					next.log_registers_used(buffer);
					if (next.regout.any())
						buffer << ' ';
				}
				if (next.regout.any())
					next.log_registers_modified(buffer);
				buffer.put('\0');
				m_uml.log_printf("%s\n", &buffer.vec()[0]);
			}
		}

		// put a dividing line at the end of each sequence
		if (descriptions->end_sequence())
			m_uml.log_printf("-----\n");
	}
}
