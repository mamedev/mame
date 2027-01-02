// license:BSD-3-Clause
// copyright-holders:
/*
    Athlon 64 X2 legacy-mode dynamic recompiler.

    Decode bounded, page-local x86 sequences. MAME's UML backends own
    instruction selection, executable memory and dispatch. A rejected
    translation or a potentially observable memory access returns to
    the interpreter before the affected instruction.
*/

#include "cpu/drcuml.h"
#include "cpu/drcumlsh.h"

#include <atomic>

class athlon64_x2_device::recompiler
{
public:
	explicit recompiler(athlon64_x2_device &cpu)
		: m_cpu(cpu)
		, m_uml(cpu, 256 * 1024 * 1024)
		, m_blocks(std::make_unique<block[]>(SLOTS + SPARES))
	{
		m_uml.initialize(0, 2, 32, 0, MAX_BYTES);
		m_state = m_uml.cache_alloc_near<core_state>();
		if (!m_state)
			throw emu_fatalerror("K8: insufficient UML state space");
		m_entry = m_uml.handle_alloc("entry");
		m_missing = m_uml.handle_alloc("missing");
		reset();
	}

	void update_memory_map();
	bool run();
	void report();

private:
	static constexpr unsigned SLOT_BITS = 18;
	static constexpr u32 SLOT_MULTIPLIER = 0x9e3779b1U;
	static constexpr unsigned SLOTS = 1U << SLOT_BITS;
	static constexpr u32 SPARE_MULTIPLIER = 0x85ebca6bU;
	static constexpr unsigned SPARE_BITS = 15;
	static constexpr unsigned SPARES = 1U << SPARE_BITS;
	static constexpr unsigned MAX_OPS = 48;
	static constexpr unsigned MAX_BYTES = 128;
	static constexpr unsigned HOT = 32;

	enum class op : u8
	{
		MOV, MOVZX, MOVSX, LEA, ADD, OR, ADC, SBB, AND, SUB, XOR, CMP, TEST, INC, DEC,
		MUL, IMUL, IMUL_LO, NOT, NEG, SETCC, XCHG, CMPXCHG, XADD, BT, BTS, BTR, BTC,
		SHL, SHR, SAR, NOP, RDTSC, PUSH, POP, LEAVE, CALL, RET, JMP, JCC,
		CLI, STI, DIRECTION, READ_CR, X87, MOVQ, EMMS, MOVXMM, POR, PXOR, MOVSS
	};
	// The interpreter stores each flag separately. Track which writes
	// can still be observed by a branch, a fault or the next block.
	enum : u8 { CARRY = 1, K8OVERFLOW = 2, SIGN = 4, ZERO = 8, PARITY = 16, AUX = 32, ALL_FLAGS = 63 };

	static constexpr int MEMORY = -1;
	static constexpr int IMMEDIATE = -2;
	static constexpr int NONE = -3;

	struct instruction
	{
		op kind = op::NOP;
		u8 opcode = 0;
		u8 width = 4;
		u8 length = 0;
		int dst = NONE, src = NONE;
		int base = NONE, index = NONE;
		u8 scale = 0;
		bool fs = false;
		u32 disp = 0, imm = 0;
		u8 cycles = 0, taken = 0, flags = 0;

		bool branch() const { return kind == op::JMP || kind == op::JCC || kind == op::CALL || kind == op::RET; }
		bool indirect() const { return kind == op::RET || (opcode == 0xff && (kind == op::CALL || kind == op::JMP)); }
		bool memory() const { return (src == MEMORY || dst == MEMORY) && kind != op::LEA; }
		bool writes() const { return dst == MEMORY && kind != op::TEST && kind != op::CMP; }
	};
	struct block
	{
		u32 pc = 0, id = 0;
		u16 budget = 0;
		u8 length = 0, heat = 0, skip = 0, resume = 0;
		bool user = false, code = false;
		u8 bytes[MAX_BYTES];

		void invalidate()
		{
			code = false;
			heat = 0;
		}
	};

	struct core_state
	{
		u64 epoch, timestamp;
		u32 direction, interrupts, delayed;
		u32 fs_enabled, fs_base, fs_last;
		u32 atomic_offset, desired, expected, observed;
		u32 sse_enabled, x87_enabled, x87_pc, x87_instruction, x87_address, x87_offset;
		u32 r[8];
		u32 cf, of, zf, sf, pf, af;
		u32 mode, pc, cycles, page, code, count, links;
		u32 previous, opcode, branch, resume;
	};

	block &slot(u32 pc) const
	{
		block &first = m_blocks[(pc * SLOT_MULTIPLIER) >> (32 - SLOT_BITS)];
		if (first.pc == pc || !first.heat)
			return first;
		return m_blocks[SLOTS + ((pc * SPARE_MULTIPLIER) >> (32 - SPARE_BITS))];
	}

	template <op Kind> static void locked_operation(recompiler &drc);
	static void execute_x87(recompiler &drc);
	bool decode(instruction &ins, const u8 *ptr, unsigned available) const;
	bool compile(block &b, const u8 *ptr);
	void generate(drcuml_block &block, const struct block &b, const instruction *ops, unsigned count);
	void reset();

	athlon64_x2_device &m_cpu;
	drcuml_state m_uml;
	core_state *m_state;
	uml::code_handle *m_entry, *m_missing;
	std::unique_ptr<block[]> m_blocks;
	// Indexed by generated block, independent of front-end slot reuse.
	std::unique_ptr<u64[]> m_validated = std::make_unique<u64[]>(SLOTS);
	unsigned m_next_id = 0;
	const u8 *m_ram = nullptr;
	std::array<u32, 4> m_layout{};
	u64 m_followed = 0, m_x87_blocks = 0;
	u64 m_compiled = 0, m_entries = 0, m_executed = 0, m_changed = 0, m_rejected = 0, m_flushes = 0;
};

void athlon64_x2_device::recompiler::report()
{
	m_cpu.logerror("K8 DRC: %llu blocks compiled, %llu entries, %llu guest instructions in UML, %llu code changes, %llu rejected entries, %llu cache flushes, %llu returns to dispatcher, %llu linked blocks, %llu blocks using x87\n",
		m_compiled, m_entries, m_executed, m_changed, m_rejected, m_flushes, m_entries - m_rejected, m_followed, m_x87_blocks);
}

void athlon64_x2_device::recompiler::reset()
{
	using namespace uml;
	for (unsigned i = 0; i < SLOTS + SPARES; ++i)
		m_blocks[i].invalidate();
	m_next_id = 0;
	m_uml.reset();
	drcuml_block &block(m_uml.begin_block(64));
	auto &s = *m_state;
	UML_HANDLE(block, *m_entry);
	// Keep the stack pointer in a low-numbered UML register across
	// hash jumps. Other guest registers live in the near state.
	UML_MOV(block, I4, mem(&s.r[ESP]));
	UML_HASHJMP(block, mem(&s.mode), mem(&s.pc), *m_missing);
	UML_HANDLE(block, *m_missing);
	UML_MOV(block, mem(&s.r[ESP]), I4);
	UML_EXIT(block, mem(&s.links));
	block.end();
}

void athlon64_x2_device::recompiler::update_memory_map()
{
	// A mapping change first disables entry by clearing m_fetch_size.
	// Recompile any block whose embedded RAM bounds are no longer valid.
	std::array<u32, 4> const layout{ m_cpu.m_fetch_base, m_cpu.m_fetch_size, m_cpu.m_slow_write_base, m_cpu.m_slow_write_size };
	if (m_ram != m_cpu.m_fetch_ram || m_layout != layout)
	{
		if (m_compiled)
		{
			reset();
			++m_flushes;
		}
		m_ram = m_cpu.m_fetch_ram;
		m_layout = layout;
	}
}

bool athlon64_x2_device::recompiler::run()
{
	auto &cpu = m_cpu;
	// Count visits at branches and requested continuation points.
	// Each core owns a cache even when the code page is shared.
	const u32 pc = cpu.m_pc;
	const bool user = cpu.m_CPL == 3;
	block &b = slot(pc);
	if (b.pc != pc || b.user != user)
	{
		b.pc = pc;
		b.user = user;
		b.skip = b.resume = 0;
		b.invalidate();
	}
	if (b.skip)
	{
		// A hot interpreter-only entry can be followed by a useful
		// sequence. Recheck the live PC and all guards after the short
		// prefix. An unexpected branch still takes priority.
		cpu.m_drc_resume = b.code ? 1 : b.resume;
		--b.skip;
		return false;
	}
	if (!b.code && b.heat < HOT && ++b.heat != HOT)
		return false;

	if (!cpu.m_fetch_size || cpu.m_fetch_size > 0x80000000U || !cpu.m_sreg[SS].d
		|| !cpu.m_sreg[CS].d || cpu.m_pc != cpu.m_eip || cpu.m_sreg[CS].limit != ~0U
		|| (cpu.m_cr[0] & (CR0_PE | CR0_PG)) != (CR0_PE | CR0_PG) || cpu.m_a20_mask != ~0U
		|| (cpu.m_CPL != 0 && !user)
		|| cpu.m_VM || cpu.m_TF || cpu.m_RF || !cpu.m_auto_clear_RF || cpu.m_lock || cpu.m_delayed_interrupt_enable
		|| (cpu.m_dr[7] & 0xff) || (cpu.m_debugctl & 3) || cpu.m_smm || cpu.m_cycles <= 0)
		return false;

	// Restrict direct data accesses to writable flat, non-expand-down
	// data segments. An invalid or non-flat segment retains all x86 checks.
	for (int seg : { DS, SS })
	{
		auto const &s = cpu.m_sreg[seg];
		if (!s.valid || s.base || s.limit != ~0U || (s.flags & 0x1e) != 0x12)
			return false;
	}
	const u64 apic = cpu.m_apic_base & ADDRESS_MASK;
	if ((cpu.m_apic_base & APIC_ENABLE) && (apic - cpu.m_fetch_base < cpu.m_fetch_size))
		return false;

	const vtlb_entry *const table = cpu.vtlb_table();
	const u32 entry = table[pc >> 12];
	const u32 required = FLAG_VALID | (user ? USER_FETCH_ALLOWED : FETCH_ALLOWED);
	const u32 page = entry & ~0xfffU;
	const u32 offset = (page | (pc & 0xfff)) - cpu.m_fetch_base;
	if ((entry & required) != required || offset >= cpu.m_fetch_size)
		return false;

	const u8 *const ptr = cpu.m_fetch_ram + offset;
	if (!b.code)
	{
		if (m_next_id == SLOTS)
		{
			reset();
			++m_flushes;
		}
		if (!compile(b, ptr))
		{
			// A hot interpreter-only destination need not be decoded on
			// every branch. Always re-read its live bytes on a later try.
			cpu.m_drc_resume = b.resume;
			b.skip = 255;
			return false;
		}
	}
	else if (std::memcmp(ptr, b.bytes, b.length))
	{
		// Code may have changed through a CPU alias, another core, or DMA.
		// Require it to become hot again rather than thrashing the cache.
		++m_changed;
		b.invalidate();
		return false;
	}

	if (cpu.m_cycles < b.budget)
		return false;

	// An IRQ or SMI can already be pending on entry to the execute loop.
	// Do not defer its next poll in that case.
	if (cpu.m_smi || (cpu.m_irq_state && cpu.m_IF))
		return false;
	auto &s = *m_state;
	for (unsigned i = 0; i < 8; ++i)
		s.r[i] = cpu.m_reg.d[i];
	s.cf = cpu.m_CF;
	s.of = cpu.m_OF;
	s.zf = cpu.m_ZF;
	s.sf = cpu.m_SF;
	s.pf = cpu.m_PF;
	s.af = cpu.m_AF;
	s.mode = user;
	auto const &fs = cpu.m_sreg[FS];
	s.fs_enabled = fs.valid && (fs.flags & 0x1e) == 0x12 && fs.limit >= 3;
	s.fs_base = fs.base;
	s.fs_last = fs.limit - 3;
	s.sse_enabled = !(cpu.m_cr[0] & (CR0_TS | CR0_EM)) && (cpu.m_cr[4] & CR4_OSFXSR);
	s.x87_enabled = !(cpu.m_cr[0] & (CR0_TS | CR0_EM))
		&& !(cpu.m_x87_sw & 0x80) && (cpu.m_x87_cw & 0x3f) == 0x3f;
	s.direction = cpu.m_DF;
	s.interrupts = cpu.m_IF;
	s.delayed = 0;
	s.timestamp = cpu.m_tsc + cpu.m_base_cycles;
	s.pc = pc;
	s.page = pc & ~0xfffU;
	s.code = page;
	s.cycles = cpu.m_cycles;
	// The front end has just compared all bytes at the entry PC.
	m_validated[b.id] = ++s.epoch;
	s.count = s.links = 0;
	unsigned const links = m_uml.execute(*m_entry);
	++m_entries;
	if (!s.count)
	{
		// Avoid entering a block repeatedly when its first operand
		// needs a page walk, an I/O handler or an unaligned access.
		b.skip = 15;
		cpu.m_drc_resume = 1;
		++m_rejected;
		return false;
	}

	for (unsigned i = 0; i < 8; ++i)
		cpu.m_reg.d[i] = s.r[i];
	cpu.m_CF = s.cf;
	cpu.m_OF = s.of;
	cpu.m_ZF = s.zf;
	cpu.m_SF = s.sf;
	cpu.m_PF = s.pf;
	cpu.m_AF = s.af;
	cpu.m_DF = s.direction;
	cpu.m_IF = s.interrupts;
	cpu.m_delayed_interrupt_enable = s.delayed;
	cpu.m_pc = cpu.m_eip = s.pc;
	cpu.m_prev_eip = s.previous;
	cpu.m_opcode = s.opcode;
	cpu.m_branch_taken = s.branch;
	cpu.m_drc_resume = s.resume;
	cpu.m_cycles = s.cycles;
	cpu.m_ext = 1;
	m_executed += s.count;
	m_followed += links - 1;
	return true;
}

bool athlon64_x2_device::recompiler::decode(instruction &ins, const u8 *ptr, unsigned available) const
{
	// Fetch locally, and discard an incomplete instruction without
	// touching any guest page table or setting an accessed bit.
	unsigned pos = 0;
	auto read = [&](unsigned bytes) -> u32
	{
		u32 value = 0;
		for (unsigned j = 0; j < bytes; ++j, ++pos)
			if (pos < available)
				value |= u32(ptr[pos]) << (8 * j);
		return value;
	};
	auto modrm = [&](u32 mr) -> int
	{
		const unsigned mod = mr >> 6;
		if (mod == 3)
			return mr & 7;
		ins.base = mr & 7;
		if (ins.base == 4)
		{
			const u32 sib = read(1);
			ins.base = sib & 7;
			ins.index = (sib >> 3) & 7;
			ins.scale = sib >> 6;
			if (ins.index == 4)
				ins.index = NONE;
		}
		if (!mod && ins.base == 5)
		{
			ins.base = NONE;
			ins.disp = read(4);
		}
		else if (mod == 1)
			ins.disp = s8(read(1));
		else if (mod == 2)
			ins.disp = read(4);
		return MEMORY;
	};
	auto finish = [&](int cycles, int taken = -1)
	{
		ins.length = pos;
		if (ins.fs && !ins.memory())
			return false;
		ins.cycles = m_cpu.m_cycle_table_pm[cycles];
		if (ins.fs)
			ins.cycles += m_cpu.m_cycle_table_pm[1]; // i386_segment_FS
		ins.taken = taken < 0 ? ins.cycles : m_cpu.m_cycle_table_pm[taken];
		return pos <= available && ins.cycles && ins.taken;
	};

	u8 code = read(1);
	if (code == 0x64)
	{
		// Restrict segment overrides to simple moves with one explicit
		// address. FS base and limit are live state, not block constants.
		ins.fs = true;
		code = read(1);
		if (code != 0x8b && code != 0x89 && code != 0xa1 && code != 0xa3)
			return false;
	}
	if (code == 0xf0)
	{
		// Only the locked 32-bit memory forms. Do not elide the lock
		// on a fault, an unsupported prefix or a non-RAM operand.
		if (read(1) != 0x0f)
			return false;
		ins.opcode = read(1);
		const u32 mr = read(1);
		if (mr >= 0xc0 || (ins.opcode != 0xb1 && ins.opcode != 0xc1))
			return false;
		ins.kind = ins.opcode == 0xb1 ? op::CMPXCHG : op::XADD;
		ins.dst = modrm(mr);
		ins.src = (mr >> 3) & 7;
		ins.length = pos;
		const auto *const table = m_cpu.m_cycle_table_pm;
		ins.cycles = table[CYCLES_LOCK] + table[ins.kind == op::XADD ? CYCLES_XADD_REG_MEM : CYCLES_CMPXCHG_REG_MEM_T];
		ins.taken = ins.kind == op::XADD ? ins.cycles : table[CYCLES_LOCK] + table[CYCLES_CMPXCHG_REG_MEM_F];
		return pos <= available && ins.cycles && ins.taken >= ins.cycles;
	}
	const bool word = code == 0x66;
	if (word)
	{
		ins.width = 2;
		code = read(1);
	}
	ins.opcode = code;
	if (code < 0x40 && (code & 7) <= 5)
	{
		static constexpr op alu[] = { op::ADD, op::OR, op::ADC, op::SBB, op::AND, op::SUB, op::XOR, op::CMP };
		ins.kind = alu[code >> 3];
		if (!(code & 1))
			ins.width = 1;
		const bool cmp = ins.kind == op::CMP;
		if (code & 4)
		{
			ins.dst = 0;
			ins.src = IMMEDIATE;
			ins.imm = read(ins.width);
			return finish(cmp ? CYCLES_CMP_IMM_ACC : CYCLES_ALU_IMM_ACC);
		}
		const u32 mr = read(1);
		ins.src = (mr >> 3) & 7;
		ins.dst = modrm(mr);
		if (code & 2)
			std::swap(ins.src, ins.dst);
		if (ins.dst == MEMORY)
			return finish(cmp ? CYCLES_CMP_REG_MEM : CYCLES_ALU_REG_MEM);
		if (ins.src == MEMORY)
			return finish(cmp ? CYCLES_CMP_MEM_REG : CYCLES_ALU_MEM_REG);
		return finish(cmp ? CYCLES_CMP_REG_REG : CYCLES_ALU_REG_REG);
	}
	if (code >= 0x40 && code <= 0x4f)
	{
		ins.kind = (code & 8) ? op::DEC : op::INC;
		ins.dst = code & 7;
		return finish((code & 8) ? CYCLES_DEC_REG : CYCLES_INC_REG);
	}
	if (!word && (code & 0xf0) == 0x70)
	{
		ins.kind = op::JCC;
		ins.imm = s8(read(1));
		return finish(CYCLES_JCC_DISP8_NOBRANCH, CYCLES_JCC_DISP8);
	}
	if ((code & 0xf0) == 0xb0)
	{
		ins.kind = op::MOV;
		ins.dst = code & 7;
		ins.src = IMMEDIATE;
		if (!(code & 8))
			ins.width = 1;
		ins.imm = read(ins.width);
		return finish(CYCLES_MOV_IMM_REG);
	}
	switch (code)
	{
	case 0xf6:
	case 0xf7:
	case 0xfe:
	case 0xff:
	{
		const u32 mr = read(1);
		if (!word && code == 0xff && (mr & 0x30) && !(mr & 8))
		{
			// Group 5 near CALL, near JMP and PUSH r/m32. Far transfers
			// must retain the interpreter's descriptor and privilege checks.
			const unsigned group = (mr >> 3) & 7;
			ins.kind = group == 2 ? op::CALL : group == 4 ? op::JMP : op::PUSH;
			ins.src = modrm(mr);
			if (group == 4)
				return finish(ins.src == MEMORY ? CYCLES_JMP_MEM : CYCLES_JMP_REG);
			ins.dst = MEMORY;
			if (ins.src != MEMORY)
			{
				ins.base = ESP;
				ins.disp = -4;
			}
			if (group == 6)
				return finish(CYCLES_PUSH_RM);
			return finish(ins.src == MEMORY ? CYCLES_CALL_MEM : CYCLES_CALL_REG);
		}
		if (code < 0xfe && (mr & 0x30) == 0x10)
		{
			ins.kind = (mr & 8) ? op::NEG : op::NOT;
			ins.dst = modrm(mr);
			if (code == 0xf6)
				ins.width = 1;
			if (mr & 8)
				return finish(ins.memory() ? CYCLES_NEG_MEM : CYCLES_NEG_REG);
			return finish(ins.memory() ? CYCLES_NOT_MEM : CYCLES_NOT_REG);
		}
		if (!word && code == 0xf7 && (mr & 0x30) == 0x20)
		{
			ins.kind = (mr & 8) ? op::IMUL : op::MUL;
			ins.src = modrm(mr);
			ins.dst = EAX;
			if (mr & 8)
				return finish(ins.memory() ? CYCLES_IMUL32_ACC_MEM : CYCLES_IMUL32_ACC_REG);
			return finish(ins.memory() ? CYCLES_MUL32_ACC_MEM : CYCLES_MUL32_ACC_REG);
		}
		if ((mr & 0x30) || (code < 0xfe && (mr & 8)))
			return false;
		if (!(code & 1))
			ins.width = 1;
		ins.dst = modrm(mr);
		if (code < 0xfe)
		{
			ins.kind = op::TEST;
			ins.src = IMMEDIATE;
			ins.imm = read(ins.width);
			return finish(ins.memory() ? CYCLES_TEST_IMM_MEM : CYCLES_TEST_IMM_REG);
		}
		ins.kind = (mr & 8) ? op::DEC : op::INC;
		if (mr & 8)
			return finish(ins.memory() ? CYCLES_DEC_MEM : CYCLES_DEC_REG);
		return finish(ins.memory() ? CYCLES_INC_MEM : CYCLES_INC_REG);
	}
	case 0x80:
	case 0x81:
	case 0x83:
	{
		const u32 mr = read(1);
		const u32 group = (mr >> 3) & 7;
		static constexpr op alu[] = { op::ADD, op::OR, op::ADC, op::SBB, op::AND, op::SUB, op::XOR, op::CMP };
		ins.kind = alu[group];
		ins.dst = modrm(mr);
		ins.src = IMMEDIATE;
		if (code == 0x80)
			ins.width = 1;
		ins.imm = code == 0x83 ? u32(s32(s8(read(1)))) : read(ins.width);
		if (ins.kind == op::CMP)
			return finish(ins.memory() ? CYCLES_CMP_REG_MEM : CYCLES_CMP_REG_REG);
		return finish(ins.memory() ? CYCLES_ALU_REG_MEM : CYCLES_ALU_REG_REG);
	}
	case 0x84:
	case 0x85:
	case 0x88:
	case 0x89:
	case 0x8a:
	case 0x8b:
	{
		const u32 mr = read(1);
		ins.src = (mr >> 3) & 7;
		ins.dst = modrm(mr);
		if (!(code & 1))
			ins.width = 1;
		if (code < 0x88)
		{
			ins.kind = op::TEST;
			return finish(ins.memory() ? CYCLES_TEST_REG_MEM : CYCLES_TEST_REG_REG);
		}
		ins.kind = op::MOV;
		if (code & 2)
			std::swap(ins.src, ins.dst);
		return finish(!ins.memory() ? CYCLES_MOV_REG_REG : (code & 2) ? CYCLES_MOV_MEM_REG : CYCLES_MOV_REG_MEM);
	}
	case 0x8d:
	{
		const u32 mr = read(1);
		ins.kind = op::LEA;
		ins.dst = (mr >> 3) & 7;
		ins.src = modrm(mr);
		return ins.src == MEMORY && finish(CYCLES_LEA);
	}
	case 0x87:
	{
		if (word)
			return false;
		const u32 mr = read(1);
		ins.kind = op::XCHG;
		ins.dst = modrm(mr);
		ins.src = (mr >> 3) & 7;
		return finish(ins.memory() ? CYCLES_XCHG_REG_MEM : CYCLES_XCHG_REG_REG);
	}
	case 0x90:
		return finish(CYCLES_NOP);
	case 0xa0:
	case 0xa1:
	case 0xa2:
	case 0xa3:
		ins.kind = op::MOV;
		ins.disp = read(4);
		if (!(code & 1))
			ins.width = 1;
		ins.src = (code & 2) ? 0 : MEMORY;
		ins.dst = (code & 2) ? MEMORY : 0;
		if (!(code & 1))
			return finish((code & 2) ? CYCLES_MOV_MEM_ACC : CYCLES_MOV_IMM_MEM);
		return finish((code & 2) ? CYCLES_MOV_ACC_MEM : CYCLES_MOV_MEM_ACC);
	case 0xa8:
	case 0xa9:
		ins.kind = op::TEST;
		ins.dst = 0;
		ins.src = IMMEDIATE;
		if (code == 0xa8)
			ins.width = 1;
		ins.imm = read(ins.width);
		return finish(code == 0xa8 ? CYCLES_ALU_IMM_ACC : CYCLES_TEST_IMM_ACC);
	case 0xc6:
	case 0xc7:
	{
		const u32 mr = read(1);
		if (mr & 0x38)
			return false;
		ins.kind = op::MOV;
		ins.dst = modrm(mr);
		ins.src = IMMEDIATE;
		if (code == 0xc6)
			ins.width = 1;
		ins.imm = read(ins.width);
		return finish(ins.memory() ? CYCLES_MOV_IMM_MEM : CYCLES_MOV_IMM_REG);
	}
	default:
		break;
	}
	if (word && code == 0x0f)
	{
		code = ins.opcode = read(1);
		switch (code)
		{
		case 0x6f: case 0x7f: ins.kind = op::MOVXMM; break;
		case 0xeb: ins.kind = op::POR; break;
		case 0xef: ins.kind = op::PXOR; break;
		default: return false;
		}
		const u32 mr = read(1);
		ins.width = 16;
		ins.dst = (mr >> 3) & 7;
		ins.src = modrm(mr);
		if (code == 0x7f)
			std::swap(ins.src, ins.dst);
		return finish(1);
	}
	if (!word && (code == 0xd1 || code == 0xc1))
	{
		const u32 mr = read(1);
		if (!(mr & 0x20))
			return false;
		static constexpr op shift[] = { op::SHL, op::SHR, op::SHL, op::SAR };
		ins.kind = shift[(mr >> 3) & 3];
		ins.dst = modrm(mr);
		ins.imm = code == 0xc1 ? (read(1) & 31) : 1;
		return ins.imm && finish(ins.memory() ? CYCLES_ROTATE_MEM : CYCLES_ROTATE_REG);
	}
	if (word)
		return false;
	if ((code & 0xf0) == 0x50)
	{
		const bool pop = code & 8;
		ins.kind = pop ? op::POP : op::PUSH;
		ins.base = ESP;
		ins.disp = pop ? 0 : -4;
		ins.src = pop ? MEMORY : (code & 7);
		ins.dst = pop ? (code & 7) : MEMORY;
		return finish(pop ? CYCLES_POP_REG_SHORT : CYCLES_PUSH_REG_SHORT);
	}
	switch (code)
	{
	case 0xfa:
	case 0xfb:
		ins.kind = code == 0xfa ? op::CLI : op::STI;
		return finish(code == 0xfa ? CYCLES_CLI : CYCLES_STI);
	case 0xfc:
	case 0xfd:
		ins.kind = op::DIRECTION;
		return finish(code == 0xfc ? CYCLES_CLD : CYCLES_STD);
	case 0x69:
	case 0x6b:
	{
		const u32 mr = read(1);
		ins.kind = op::IMUL_LO;
		ins.dst = (mr >> 3) & 7;
		ins.src = modrm(mr);
		ins.imm = code == 0x6b ? u32(s32(s8(read(1)))) : read(4);
		return finish(ins.memory() ? CYCLES_IMUL32_MEM_IMM_REG : CYCLES_IMUL32_REG_IMM_REG);
	}
	case 0xf3:
		// PAUSE has the same timing as NOP in the i386 interpreter.
		code = read(1);
		if (code == 0x90)
			return finish(CYCLES_NOP);
		if (code != 0x0f)
			return false;
		ins.opcode = read(1);
		if (ins.opcode != 0x10 && ins.opcode != 0x11)
			return false;
		{
			const u32 mr = read(1);
			ins.kind = op::MOVSS;
			ins.dst = (mr >> 3) & 7;
			ins.src = modrm(mr);
			if (ins.opcode == 0x11)
				std::swap(ins.src, ins.dst);
			return finish(1);
		}
	case 0x68:
	case 0x6a:
	case 0xe8:
		ins.kind = code == 0xe8 ? op::CALL : op::PUSH;
		ins.base = ESP;
		ins.disp = -4;
		ins.src = IMMEDIATE;
		ins.dst = MEMORY;
		ins.imm = code == 0x6a ? u32(s32(s8(read(1)))) : read(4);
		return finish(code == 0xe8 ? CYCLES_CALL : CYCLES_PUSH_IMM);
	case 0xd8:
	case 0xd9:
	case 0xdb:
	case 0xdc:
	case 0xdd:
	case 0xde:
	case 0xdf:
	{
		const u32 mr = read(1);
		ins.kind = op::X87;
		ins.imm = mr;
		if (mr >= 0xc0)
		{
			if (code == 0xd9 && mr == 0xe0) // FCHS
				return finish(6);
			if (code == 0xd9 && (mr == 0xe8 || mr == 0xee)) // FLD1, FLDZ
				return finish(4);
			if (code == 0xdf && mr == 0xe0) // FNSTSW AX
			{
				ins.width = 2;
				ins.dst = EAX;
				return finish(3);
			}
			switch (((code << 8) | mr) & 0x7f8)
			{
			case 0x0c0: case 0x0e0: case 0x0e8:  // FADD, FSUB, FSUBR
			case 0x6c0: case 0x6e0: case 0x6e8:  // FADDP, FSUBRP, FSUBP
				return finish(8);
			case 0x0c8: case 0x6c8:              // FMUL, FMULP
				return finish(16);
			case 0x0d0: case 0x0d8:              // FCOM, FCOMP
			case 0x1c0: case 0x1c8:              // FLD, FXCH
				return finish(4);
			case 0x5d0: case 0x5d8:              // FST, FSTP
				return finish(3);
			default: return false;
			}
		}
		ins.src = modrm(mr);
		// Match the cycle-table indices in x87ops.hxx.
		switch (((code << 8) | mr) & 0x738)
		{
		case 0x128: return false; // FLDCW can unmask a pending exception.
		case 0x138: case 0x538: // FNSTCW, FNSTSW
			ins.width = 2;
			std::swap(ins.src, ins.dst);
			return finish(3);
		case 0x510: case 0x518: // FST, FSTP m64real
			ins.width = 8;
			std::swap(ins.src, ins.dst);
			return finish(8);
		case 0x100: return finish(3);  // FLD
		case 0x110: case 0x118:        // FST, FSTP
			std::swap(ins.src, ins.dst);
			return finish(7);
		case 0x300: return finish(9);  // FILD
		case 0x000: case 0x020:        // FADD, FSUB
			return finish(8);
		case 0x008: return finish(11); // FMUL
		case 0x010: case 0x018: return finish(4); // FCOM, FCOMP
		case 0x028: return finish(8); // FSUBR
		case 0x030: return finish(73); // FDIV
		case 0x400: ins.width = 8; return finish(8); // FADD
		case 0x408: ins.width = 8; return finish(14); // FMUL
		case 0x500: ins.width = 8; return finish(3); // FLD
		case 0x728: ins.width = 8; return finish(10); // FILD
		case 0x318: case 0x738: // FISTP
			ins.width = code == 0xdf ? 8 : 4;
			std::swap(ins.src, ins.dst);
			return finish(29);
		default: return false;
		}
	}
	case 0xc9:
		ins.kind = op::LEAVE;
		ins.src = MEMORY;
		ins.base = ins.dst = EBP;
		return finish(CYCLES_LEAVE);
	case 0xc2:
	case 0xc3:
		ins.kind = op::RET;
		ins.base = ESP;
		ins.src = MEMORY;
		ins.imm = code == 0xc2 ? s16(read(2)) : 0;
		return finish(code == 0xc2 ? CYCLES_RET_IMM : CYCLES_RET);
	case 0x0f:
	{
		code = ins.opcode = read(1);
		if (code == 0x77)
		{
			ins.kind = op::EMMS;
			return finish(1);
		}
		if (code == 0x6f || code == 0x7f || code == 0x10 || code == 0x11 ||
				code == 0x28 || code == 0x29 || code == 0x2b || code == 0x57)
		{
			const u32 mr = read(1);
			if (code == 0x2b && mr >= 0xc0)
				return false;
			const bool mmx = code == 0x6f || code == 0x7f;
			ins.kind = mmx ? op::MOVQ : code == 0x57 ? op::PXOR : op::MOVXMM;
			ins.width = mmx ? 8 : 16;
			ins.dst = (mr >> 3) & 7;
			ins.src = modrm(mr);
			if (code == 0x11 || code == 0x29 || code == 0x2b || code == 0x7f)
				std::swap(ins.src, ins.dst);
			return finish(1);
		}
		if (code == 0x20)
		{
			const u32 mr = read(1);
			ins.imm = (mr >> 3) & 7;
			if (mr < 0xc0 || ins.imm == 1 || ins.imm > 4)
				return false;
			ins.kind = op::READ_CR;
			ins.dst = mr & 7;
			return finish(CYCLES_MOV_CR_REG);
		}
		if (code == 0xba)
		{
			const u32 mr = read(1);
			if (mr < 0xe0)
				return false;
			static constexpr op bit[] = { op::BT, op::BTS, op::BTR, op::BTC };
			static constexpr int cost[] = { CYCLES_BT_IMM_REG, CYCLES_BTS_IMM_REG, CYCLES_BTR_IMM_REG, CYCLES_BTC_IMM_REG };
			const unsigned which = (mr >> 3) & 3;
			ins.kind = bit[which];
			ins.dst = mr & 7;
			ins.imm = read(1);
			return ins.imm < 32 && finish(cost[which]);
		}
		if (code == 0x31)
		{
			ins.kind = op::RDTSC;
			ins.dst = EAX;
			return finish(CYCLES_RDTSC);
		}
		if ((code & 0xf0) == 0x80)
		{
			ins.kind = op::JCC;
			ins.imm = read(4);
			return finish(CYCLES_JCC_FULL_DISP_NOBRANCH, CYCLES_JCC_FULL_DISP);
		}
		if ((code & 0xf0) == 0x90)
		{
			ins.kind = op::SETCC;
			ins.width = 1;
			ins.dst = modrm(read(1));
			return finish(ins.memory() ? CYCLES_SETCC_MEM : CYCLES_SETCC_REG);
		}
		if (code == 0xaf)
		{
			const u32 mr = read(1);
			ins.kind = op::IMUL_LO;
			ins.dst = (mr >> 3) & 7;
			ins.src = modrm(mr);
			// The interpreter charges the register timing for both forms.
			return finish(CYCLES_IMUL32_REG_REG);
		}
		if ((code & 0xf6) != 0xb6)
			return false;
		const u32 mr = read(1);
		ins.width = (code & 1) ? 2 : 1;
		ins.kind = (code & 8) ? op::MOVSX : op::MOVZX;
		ins.dst = (mr >> 3) & 7;
		ins.src = modrm(mr);
		if (code & 8)
			return finish(ins.memory() ? CYCLES_MOVSX_MEM_REG : CYCLES_MOVSX_REG_REG);
		return finish(ins.memory() ? CYCLES_MOVZX_MEM_REG : CYCLES_MOVZX_REG_REG);
	}
	case 0xe9:
	case 0xeb:
		ins.kind = op::JMP;
		ins.imm = code == 0xeb ? u32(s32(s8(read(1)))) : read(4);
		return finish(code == 0xeb ? CYCLES_JMP_SHORT : CYCLES_JMP);
	default:
		return false;
	}
}

bool athlon64_x2_device::recompiler::compile(block &b, const u8 *ptr)
{
	instruction ops[MAX_OPS];
	const unsigned available = std::min(MAX_BYTES, 0x1000U - (b.pc & 0xfff));
	unsigned count = 0;
	b.length = 0;
	b.budget = 0;
	while (count < MAX_OPS && b.length < available && decode(ops[count], ptr + b.length, available - b.length))
	{
		auto const &ins = ops[count];
		const bool privileged = ins.kind == op::CLI || ins.kind == op::STI || ins.kind == op::READ_CR;
		if (b.user && privileged)
			break;
		if (ins.width != 4 && (ins.kind == op::ADC || ins.kind == op::SBB))
			break;
		if ((ins.kind == op::XADD || ins.kind == op::CMPXCHG || ins.kind == op::XCHG) && ins.memory()
				&& ((sizeof(u32) % std::atomic_ref<u32>::required_alignment)
					|| (uintptr_t(m_cpu.m_write_ram) % std::atomic_ref<u32>::required_alignment)))
			break;
		++count;
		b.length += ins.length;
		b.budget += std::max(ins.cycles, ins.taken);
		// STI enables interrupts after the next instruction. Let the
		// interpreter execute that instruction and poll pending lines.
		if (ins.kind == op::STI)
			break;
		// Keep forward fall-through paths in the sequence. A conditional
		// exit from a spin loop can also target earlier code. Keep its
		// PAUSE and back edge together without skipping any guest cycles.
		if (ins.branch())
		{
			if (ins.kind != op::JCC)
				break;
			if (s32(ins.imm) <= 0 && (b.length + 2U > available || ptr[b.length] != 0xf3 || ptr[b.length + 1] != 0x90))
				break;
		}
	}
	b.resume = 0;
	// A short jump thunk or a return is a complete control transfer.
	// Let hot single-instruction branches link to their destinations.
	// A one-instruction path must always consume guest cycles.
	const bool transfer = count == 1 && ops[0].branch() && ops[0].cycles && ops[0].taken;
	if ((count < 2 && !transfer) || !b.budget)
	{
		b.resume = count < 2 ? count + 1 : 0;
		return false;
	}

	// Walk backwards as in the ARM front end's register dependency
	// analysis. Every possible side exit needs all incoming flags.
	unsigned live = ALL_FLAGS;
	for (unsigned i = count; i--; )
	{
		auto &ins = ops[i];
		unsigned writes = 0;
		switch (ins.kind)
		{
		case op::CMPXCHG:
			writes = ZERO; // i486_cmpxchg_rm32_r32 updates just ZF
			break;
		case op::XADD:
		case op::ADD: case op::ADC: case op::SBB: case op::SUB: case op::CMP: case op::NEG:
			writes = ALL_FLAGS;
			break;
		case op::BT: case op::BTS: case op::BTR: case op::BTC:
			writes = CARRY;
			break;
		case op::INC: case op::DEC:
			writes = ALL_FLAGS & ~CARRY;
			break;
		case op::AND: case op::OR: case op::XOR: case op::TEST:
			// Only the group F6/F7 TEST handlers explicitly clear AF.
			writes = (ins.opcode == 0xf6 || ins.opcode == 0xf7) ? ALL_FLAGS : ALL_FLAGS & ~AUX;
			break;
		case op::MUL: case op::IMUL: case op::IMUL_LO:
			writes = CARRY | K8OVERFLOW;
			break;
		case op::SHL: case op::SHR: case op::SAR:
			writes = CARRY | ZERO | SIGN | PARITY;
			if (ins.imm == 1)
				writes |= K8OVERFLOW;
			break;
		default:
			break;
		}
		ins.flags = live & writes;
		live = (ins.memory() || ins.kind == op::JCC || ins.kind == op::SETCC)
				? ALL_FLAGS : live & ~writes;
		if (ins.kind == op::ADC || ins.kind == op::SBB)
			live |= CARRY;
	}

	// Retain the complete byte sequence, not a collision-prone checksum.
	std::memcpy(b.bytes, ptr, b.length);

	try
	{
		drcuml_block &code(m_uml.begin_block(4096));
		b.id = m_next_id++;
		generate(code, b, ops, count);
		code.end();
	}
	catch (drcuml_block::abort_compilation const &)
	{
		reset();
		++m_flushes;
		return false;
	}
	b.code = true;
	++m_compiled;
	m_x87_blocks += std::any_of(ops, ops + count, [](const auto &ins) { return ins.kind == op::X87; });
	return true;
}

// UML has no atomic read-modify-write operation. Use one host atomic
// after checking both permissions and alignment on plain RAM.
template <athlon64_x2_device::recompiler::op Kind>
void athlon64_x2_device::recompiler::locked_operation(recompiler &drc)
{
	auto &s = *drc.m_state;
	std::atomic_ref<u32> word(*reinterpret_cast<u32 *>(drc.m_cpu.m_write_ram + s.atomic_offset));
	if constexpr (Kind == op::CMPXCHG)
	{
		s.observed = s.expected;
		word.compare_exchange_strong(s.observed, s.desired);
	}
	else if constexpr (Kind == op::XADD)
		s.observed = word.fetch_add(s.desired);
	else
		s.observed = word.exchange(s.desired);
}

// Only masked operations on the x87 stack and previously checked RAM
// reach this helper. The enclosing UML sequence accounts for cycles.
void athlon64_x2_device::recompiler::execute_x87(recompiler &drc)
{
	auto &cpu = drc.m_cpu;
	auto const &s = *drc.m_state;
	cpu.m_prev_eip = s.x87_pc;
	cpu.m_opcode = u8(s.x87_instruction >> 8);
	const u8 mr = s.x87_instruction;
	if (mr < 0xc0)
	{
		cpu.x87_drc_memory(s.x87_instruction, s.x87_address, cpu.m_write_ram + s.x87_offset);
		return;
	}

	const int before = cpu.m_cycles;
	switch (cpu.m_opcode)
	{
	case 0xd8: (cpu.*cpu.m_opcode_table_x87_d8[mr])(mr); break;
	case 0xd9: (cpu.*cpu.m_opcode_table_x87_d9[mr])(mr); break;
	case 0xdd: (cpu.*cpu.m_opcode_table_x87_dd[mr])(mr); break;
	case 0xde: (cpu.*cpu.m_opcode_table_x87_de[mr])(mr); break;
	default: throw emu_fatalerror("K8: unhandled x87 opcode %02x", cpu.m_opcode);
	}
	cpu.m_cycles = before;
}

void athlon64_x2_device::recompiler::generate(drcuml_block &block, const struct block &b, const instruction *ops, unsigned count)
{
	using namespace uml;
	auto &s = *m_state;
	const unsigned mode = b.user ? 1 : 0;
	constexpr unsigned bail = 1;
	constexpr unsigned fault = 2;
	unsigned label = fault + MAX_OPS;
	auto size = [](unsigned width) { return width == 4 ? SIZE_DWORD : width == 2 ? SIZE_WORD : SIZE_BYTE; };
	auto reg = [&](int id) { return id == ESP ? I4 : mem(&s.r[id]); };

	// While executing on a page, no store can modify that page, even
	// through an alias. Validate every target once per visit. A change
	// of linear page requires a fresh VTLB check and starts a new visit.
	UML_HASH(block, mode, b.pc);
	if (std::any_of(ops, ops + count, [](const auto &ins) { return ins.kind >= op::MOVXMM; }))
	{
		UML_CMP(block, mem(&s.sse_enabled), 0);
		UML_JMPc(block, COND_E, bail);
	}
	if (std::any_of(ops, ops + count, [](const auto &ins) { return ins.kind == op::X87 || ins.kind == op::MOVQ || ins.kind == op::EMMS; }))
	{
		UML_CMP(block, mem(&s.x87_enabled), 0);
		UML_JMPc(block, COND_E, bail);
	}
	UML_CMP(block, mem(&s.cycles), b.budget);
	UML_JMPc(block, COND_L, bail);
	unsigned const same_page = label++;
	unsigned const validated = label++;
	UML_CMP(block, mem(&s.page), b.pc & ~0xfffU);
	UML_JMPc(block, COND_E, same_page);
	u32 const required = FLAG_VALID | (b.user ? USER_FETCH_ALLOWED : FETCH_ALLOWED);
	UML_LOAD(block, I0, m_cpu.vtlb_table(), b.pc >> 12, SIZE_DWORD, SCALE_x4);
	UML_AND(block, I1, I0, required);
	UML_CMP(block, I1, required);
	UML_JMPc(block, COND_NE, bail);
	UML_AND(block, I0, I0, ~0xfffU);
	UML_SUB(block, I1, I0, m_cpu.m_fetch_base);
	UML_CMP(block, I1, m_cpu.m_fetch_size);
	UML_JMPc(block, COND_AE, bail);
	UML_MOV(block, mem(&s.code), I0);
	UML_MOV(block, mem(&s.page), b.pc & ~0xfffU);
	UML_DADD(block, mem(&s.epoch), mem(&s.epoch), 1);
	UML_LABEL(block, same_page);
	UML_DLOAD(block, I0, m_validated.get(), b.id, SIZE_QWORD, SCALE_x8);
	UML_DCMP(block, I0, mem(&s.epoch));
	UML_JMPc(block, COND_E, validated);
	UML_ADD(block, I1, mem(&s.code), (b.pc & 0xfff) - m_cpu.m_fetch_base);
	for (unsigned i = 0; i < b.length; )
	{
		unsigned const remain = b.length - i;
		unsigned const width = remain >= 4 && !((b.pc + i) & 3) ? 4 : remain >= 2 && !((b.pc + i) & 1) ? 2 : 1;
		u32 const expected = width == 4 ? get_u32le(b.bytes + i) : width == 2 ? get_u16le(b.bytes + i) : b.bytes[i];
		UML_LOAD(block, I0, m_cpu.m_fetch_ram, I1, size(width), SCALE_x1);
		UML_CMP(block, I0, expected);
		UML_JMPc(block, COND_NE, bail);
		i += width;
		if (i < b.length)
			UML_ADD(block, I1, I1, width);
	}
	UML_DSTORE(block, m_validated.get(), b.id, mem(&s.epoch), SIZE_QWORD, SCALE_x8);
	UML_LABEL(block, validated);
	UML_ADD(block, mem(&s.links), mem(&s.links), 1);

	// Generate only normal RAM accesses with a live translation.
	// The interpreter owns all side effects, faults and first writes.
	auto translate = [&](unsigned fail, unsigned width, bool read, bool write)
	{
		if (width != 1)
		{
			UML_TEST(block, I2, width - 1);
			UML_JMPc(block, COND_NZ, fail);
		}
		u32 required = FLAG_VALID;
		if (read)
			required |= b.user ? USER_READ_ALLOWED : READ_ALLOWED;
		if (write)
			required |= FLAG_DIRTY | (b.user ? USER_WRITE_ALLOWED : WRITE_ALLOWED);
		UML_SHR(block, I3, I2, 12);
		UML_LOAD(block, I3, m_cpu.vtlb_table(), I3, SIZE_DWORD, SCALE_x4);
		UML_AND(block, I1, I3, required);
		UML_CMP(block, I1, required);
		UML_JMPc(block, COND_NE, fail);
		UML_AND(block, I3, I3, ~0xfffU);
		if (write)
		{
			UML_CMP(block, I3, mem(&s.code));
			UML_JMPc(block, COND_E, fail);
		}
		UML_ROLINS(block, I2, I3, 0, ~0xfffU);
		if (write && m_cpu.m_slow_write_size)
		{
			UML_SUB(block, I1, I2, m_cpu.m_slow_write_base);
			UML_CMP(block, I1, m_cpu.m_slow_write_size);
			UML_JMPc(block, COND_B, fail);
		}
		UML_SUB(block, I2, I2, m_cpu.m_fetch_base);
		UML_CMP(block, I2, m_cpu.m_fetch_size);
		UML_JMPc(block, COND_AE, fail);
	};

	auto address = [&](const instruction &ins)
	{
		if (ins.base >= 0)
			UML_ADD(block, I2, reg(ins.base), ins.disp);
		else
			UML_MOV(block, I2, ins.disp);
		if (ins.index >= 0)
		{
			UML_SHL(block, I3, reg(ins.index), ins.scale);
			UML_ADD(block, I2, I2, I3);
		}
	};
	auto load = [&](uml::parameter dst, int src, const instruction &ins)
	{
		if (src == MEMORY)
			UML_LOAD(block, dst, m_cpu.m_fetch_ram, I2, size(ins.width), SCALE_x1);
		else if (src == IMMEDIATE)
			UML_MOV(block, dst, ins.imm);
		else if (ins.width == 4)
			UML_MOV(block, dst, reg(src));
		else if (ins.width == 1 && src >= 4)
			UML_ROLAND(block, dst, reg(src - 4), 24, 0xff);
		else
			UML_AND(block, dst, reg(src), ins.width == 1 ? 0xff : 0xffff);
	};
	auto store = [&](int dst, uml::parameter value, unsigned width)
	{
		if (dst == MEMORY)
			UML_STORE(block, m_cpu.m_write_ram, I2, value, size(width), SCALE_x1);
		else if (width == 4)
			UML_MOV(block, reg(dst), value);
		else if (width == 1 && dst >= 4)
			UML_ROLINS(block, reg(dst - 4), value, 8, 0xff00);
		else
			UML_ROLINS(block, reg(dst), value, 0, width == 1 ? 0xff : 0xffff);
	};

	// The low bit inverts each pair of x86 conditions.
	auto condition = [&](u8 cc)
	{
		switch ((cc >> 1) & 7)
		{
		case 0: UML_MOV(block, I0, mem(&s.of)); break;
		case 1: UML_MOV(block, I0, mem(&s.cf)); break;
		case 2: UML_MOV(block, I0, mem(&s.zf)); break;
		case 3: UML_OR(block, I0, mem(&s.cf), mem(&s.zf)); break;
		case 4: UML_MOV(block, I0, mem(&s.sf)); break;
		case 5: UML_MOV(block, I0, mem(&s.pf)); break;
		case 6: UML_XOR(block, I0, mem(&s.sf), mem(&s.of)); break;
		case 7:
			UML_XOR(block, I0, mem(&s.sf), mem(&s.of));
			UML_OR(block, I0, I0, mem(&s.zf));
			break;
		}
		UML_CMP(block, I0, 0);
	};
	auto finish = [&](uml::parameter target, unsigned done, u32 previous, unsigned cost, bool branch, bool dispatch)
	{
		UML_MOV(block, mem(&s.pc), target);
		UML_MOV(block, mem(&s.previous), previous);
		UML_MOV(block, mem(&s.opcode), ops[done - 1].opcode);
		UML_MOV(block, mem(&s.branch), branch ? 1 : 0);
		UML_MOV(block, mem(&s.resume), branch ? 0 : dispatch ? 1 : 2);
		UML_ADD(block, mem(&s.count), mem(&s.count), done);
		UML_SUB(block, mem(&s.cycles), mem(&s.cycles), cost);
		if (dispatch)
			UML_HASHJMP(block, mode, target, *m_missing);
		else
			UML_JMP(block, bail);
	};

	u32 pc = b.pc;
	unsigned cycles = 0;
	for (unsigned i = 0; i < count; ++i)
	{
		const auto &ins = ops[i];
		const auto kind = ins.kind;
		const u32 next = pc + ins.length;
		const bool push = kind == op::PUSH || kind == op::CALL;
		if (ins.memory() && (!push || ins.src == MEMORY))
		{
			address(ins);
			if (ins.fs)
			{
				UML_CMP(block, mem(&s.fs_enabled), 0);
				UML_JMPc(block, COND_E, fault + i);
				UML_CMP(block, I2, mem(&s.fs_last));
				UML_JMPc(block, COND_A, fault + i);
				UML_ADD(block, I2, I2, mem(&s.fs_base));
			}
			if (kind == op::X87)
				UML_MOV(block, mem(&s.x87_address), I2);
			bool const read = ins.src == MEMORY || (kind != op::MOV && kind != op::SETCC && kind != op::X87
					&& kind != op::MOVQ && kind != op::MOVXMM && kind != op::MOVSS);
			translate(fault + i, ins.width, read, !push && ins.writes());
		}
		switch (kind)
		{
		case op::NOP:
			break;
		case op::EMMS:
			UML_STORE(block, &m_cpu.m_x87_tw, 0, 0xffff, SIZE_WORD, SCALE_x1);
			break;
		case op::MOVQ:
			// MMX aliases the significands of the physical x87 registers.
			UML_LOAD(block, I0, &m_cpu.m_x87_sw, 0, SIZE_WORD, SCALE_x1);
			UML_AND(block, I0, I0, 0xc7ff);
			UML_STORE(block, &m_cpu.m_x87_sw, 0, I0, SIZE_WORD, SCALE_x1);
			UML_STORE(block, &m_cpu.m_x87_tw, 0, 0, SIZE_WORD, SCALE_x1);
			if (ins.src == MEMORY)
				UML_DLOAD(block, I0, m_cpu.m_fetch_ram, I2, SIZE_QWORD, SCALE_x1);
			else
				UML_DLOAD(block, I0, &m_cpu.m_x87_reg[ins.src].signif, 0, SIZE_QWORD, SCALE_x1);
			if (ins.dst == MEMORY)
				UML_DSTORE(block, m_cpu.m_write_ram, I2, I0, SIZE_QWORD, SCALE_x1);
			else
				UML_DSTORE(block, &m_cpu.m_x87_reg[ins.dst].signif, 0, I0, SIZE_QWORD, SCALE_x1);
			break;
		case op::MOVSS:
			// Match pentops.hxx, preserving the other three lanes.
			if (ins.src == MEMORY)
				UML_LOAD(block, I0, m_cpu.m_fetch_ram, I2, SIZE_DWORD, SCALE_x1);
			else
				UML_LOAD(block, I0, &m_cpu.m_sse_reg[ins.src], 0, SIZE_DWORD, SCALE_x1);
			if (ins.dst == MEMORY)
				UML_STORE(block, m_cpu.m_write_ram, I2, I0, SIZE_DWORD, SCALE_x1);
			else
				UML_STORE(block, &m_cpu.m_sse_reg[ins.dst], 0, I0, SIZE_DWORD, SCALE_x1);
			break;
		case op::MOVXMM:
		case op::PXOR:
		case op::POR:
			// The memory guard checked the entire aligned 16-byte operand.
			for (unsigned half = 0; half < 2; ++half)
			{
				if (half && ins.memory())
					UML_ADD(block, I2, I2, 8);
				if (ins.src == MEMORY)
					UML_DLOAD(block, I0, m_cpu.m_fetch_ram, I2, SIZE_QWORD, SCALE_x1);
				else
					UML_DLOAD(block, I0, &m_cpu.m_sse_reg[ins.src], half, SIZE_QWORD, SCALE_x8);
				if (kind != op::MOVXMM)
				{
					UML_DLOAD(block, I1, &m_cpu.m_sse_reg[ins.dst], half, SIZE_QWORD, SCALE_x8);
					if (kind == op::POR)
						UML_DOR(block, I0, I0, I1);
					else
						UML_DXOR(block, I0, I0, I1);
				}
				if (ins.dst == MEMORY)
					UML_DSTORE(block, m_cpu.m_write_ram, I2, I0, SIZE_QWORD, SCALE_x1);
				else
					UML_DSTORE(block, &m_cpu.m_sse_reg[ins.dst], half, I0, SIZE_QWORD, SCALE_x8);
			}
			break;
		case op::X87:
		{
			// Non-waiting status and control stores do not update the
			// x87 instruction, opcode or data pointers.
			if (ins.opcode == 0xdf && ins.imm == 0xe0)
			{
				UML_LOAD(block, I0, &m_cpu.m_x87_sw, 0, SIZE_WORD, SCALE_x1);
				store(EAX, I0, 2);
				break;
			}
			if (ins.memory() && (ins.opcode == 0xd9 || ins.opcode == 0xdd) && (ins.imm & 0x38) == 0x38)
			{
				UML_LOAD(block, I0, ins.opcode == 0xd9 ? &m_cpu.m_x87_cw : &m_cpu.m_x87_sw, 0, SIZE_WORD, SCALE_x1);
				store(MEMORY, I0, 2);
				break;
			}
			const unsigned segment = ins.base == ESP || ins.base == EBP ? SS : DS;
			UML_MOV(block, mem(&s.x87_pc), pc);
			UML_MOV(block, mem(&s.x87_instruction), (segment << 16) | (ins.opcode << 8) | ins.imm);
			if (ins.memory())
				UML_MOV(block, mem(&s.x87_offset), I2);
			UML_CALLC(block, &recompiler::execute_x87, this);
			break;
		}
		case op::CLI:
			UML_MOV(block, mem(&s.interrupts), 0);
			break;
		case op::STI:
			UML_MOV(block, mem(&s.delayed), 1);
			break;
		case op::DIRECTION:
			UML_MOV(block, mem(&s.direction), ins.opcode & 1);
			break;
		case op::READ_CR:
			UML_LOAD(block, reg(ins.dst), m_cpu.m_cr, ins.imm, SIZE_DWORD, SCALE_x4);
			break;
		case op::RDTSC:
			// timestamp is the TSC at the end of the current time slice.
			UML_MOV(block, I0, mem(&s.cycles));
			UML_DAND(block, I0, I0, 0xffffffffU);
			UML_DSUB(block, I0, mem(&s.timestamp), I0);
			UML_DADD(block, I0, I0, cycles);
			UML_MOV(block, reg(EAX), I0);
			UML_DSHR(block, I0, I0, 32);
			UML_MOV(block, reg(EDX), I0);
			break;
		case op::XCHG:
		case op::CMPXCHG:
			if (!ins.memory())
			{
				UML_MOV(block, I0, reg(ins.src));
				UML_MOV(block, reg(ins.src), reg(ins.dst));
				UML_MOV(block, reg(ins.dst), I0);
			}
			else
			{
				UML_MOV(block, mem(&s.atomic_offset), I2);
				UML_MOV(block, mem(&s.desired), reg(ins.src));
				if (kind == op::XCHG)
				{
					UML_CALLC(block, &recompiler::locked_operation<op::XCHG>, this);
					UML_MOV(block, reg(ins.src), mem(&s.observed));
				}
				else
				{
					UML_MOV(block, mem(&s.expected), reg(EAX));
					UML_CALLC(block, &recompiler::locked_operation<op::CMPXCHG>, this);
					UML_CMP(block, reg(EAX), mem(&s.observed));
					UML_SETc(block, COND_E, mem(&s.zf));
					UML_MOV(block, reg(EAX), mem(&s.observed));
					if (ins.taken > ins.cycles)
					{
						UML_CMP(block, mem(&s.zf), 0);
						UML_JMPc(block, COND_NZ, label);
						UML_SUB(block, mem(&s.cycles), mem(&s.cycles), ins.taken - ins.cycles);
						UML_LABEL(block, label);
						++label;
					}
				}
			}
			break;
		case op::MUL:
		case op::IMUL:
		case op::IMUL_LO:
			load(I1, ins.src, ins);
			if (kind == op::IMUL_LO && ins.opcode != 0xaf)
				UML_MOV(block, I0, ins.imm);
			else
				UML_MOV(block, I0, reg(ins.dst));
			if (kind == op::MUL)
				UML_MULU(block, I3, I2, I0, I1);
			else
				UML_MULS(block, I3, I2, I0, I1);
			if (ins.flags)
			{
				if (kind == op::MUL)
					UML_CMP(block, I2, 0);
				else
				{
					UML_SAR(block, I1, I3, 31);
					UML_CMP(block, I2, I1);
				}
				if (ins.flags & CARRY)
					UML_SETc(block, COND_NE, mem(&s.cf));
				if (ins.flags & K8OVERFLOW)
					UML_SETc(block, COND_NE, mem(&s.of));
			}
			if (kind != op::IMUL_LO)
				UML_MOV(block, reg(EDX), I2);
			UML_MOV(block, reg(ins.dst), I3);
			break;
		case op::BT:
		case op::BTR:
		case op::BTS:
		case op::BTC:
			if (ins.flags & CARRY)
				UML_ROLAND(block, mem(&s.cf), reg(ins.dst), (32 - ins.imm) & 31, 1);
			if (kind == op::BTR)
				UML_AND(block, reg(ins.dst), reg(ins.dst), ~(1U << ins.imm));
			else if (kind == op::BTS)
				UML_OR(block, reg(ins.dst), reg(ins.dst), 1U << ins.imm);
			else if (kind == op::BTC)
				UML_XOR(block, reg(ins.dst), reg(ins.dst), 1U << ins.imm);
			break;
		case op::MOV:
		case op::MOVSX:
		case op::MOVZX:
			load(I0, ins.src, ins);
			if (kind == op::MOVSX)
				UML_SEXT(block, I0, I0, size(ins.width));
			store(ins.dst, I0, kind == op::MOV ? ins.width : 4);
			break;
		case op::LEA:
			address(ins);
			store(ins.dst, I2, ins.width);
			break;
		case op::SETCC:
			condition(ins.opcode);
			UML_SETc(block, (ins.opcode & 1) ? COND_Z : COND_NZ, I0);
			store(ins.dst, I0, 1);
			break;
		case op::PUSH:
		case op::CALL:
			load(I0, ins.src, ins);
			UML_SUB(block, I2, I4, 4);
			translate(fault + i, 4, false, true);
			store(MEMORY, kind == op::CALL ? uml::parameter(next) : I0, 4);
			UML_SUB(block, I4, I4, 4);
			if (kind == op::CALL)
				finish(ins.indirect() ? I0 : uml::parameter(next + ins.imm), i + 1, pc, cycles + ins.taken, true, true);
			break;
		case op::POP:
		case op::RET:
		case op::LEAVE:
			load(I0, MEMORY, ins);
			UML_ADD(block, I4, kind == op::LEAVE ? reg(EBP) : I4, 4 + ins.imm);
			if (kind == op::RET)
				finish(I0, i + 1, pc, cycles + ins.taken, true, true);
			else
				store(ins.dst, I0, 4);
			break;
		case op::JMP:
			if (ins.indirect())
				load(I0, ins.src, ins);
			finish(ins.indirect() ? I0 : uml::parameter(next + ins.imm), i + 1, pc, cycles + ins.taken, true, true);
			break;
		case op::JCC:
			condition(ins.opcode);
			UML_JMPc(block, (ins.opcode & 1) ? COND_NZ : COND_Z, label);
			finish(next + ins.imm, i + 1, pc, cycles + ins.taken, true, true);
			UML_LABEL(block, label);
			++label;
			break;
		default:
		{
			bool const shift = kind == op::SHL || kind == op::SHR || kind == op::SAR;
			bool const logic = kind == op::TEST || kind == op::AND || kind == op::XOR || kind == op::OR;
			if (kind == op::XADD)
			{
				UML_MOV(block, mem(&s.atomic_offset), I2);
				UML_MOV(block, mem(&s.desired), reg(ins.src));
				UML_CALLC(block, &recompiler::locked_operation<op::XADD>, this);
				UML_MOV(block, I0, mem(&s.observed));
				UML_MOV(block, I1, mem(&s.desired));
			}
			else if (kind == op::NEG)
			{
				UML_MOV(block, I0, 0);
				load(I1, ins.dst, ins);
			}
			else
			{
				load(I0, ins.dst, ins);
				if (kind == op::INC || kind == op::DEC)
					UML_MOV(block, I1, 1);
				else if (kind != op::NOT && !shift)
					load(I1, ins.src, ins);
			}
			// Align the guest sign bit with the UML sign bit. For byte
			// and word operations this also produces the proper carry.
			const unsigned align = 32 - 8 * ins.width;
			if (align)
			{
				UML_SHL(block, I0, I0, align);
				if (kind != op::NOT)
					UML_SHL(block, I1, I1, align);
			}
			switch (kind)
			{
			case op::SHL: UML_SHL(block, I3, I0, ins.imm); break;
			case op::SHR: UML_SHR(block, I3, I0, ins.imm); break;
			case op::SAR: UML_SAR(block, I3, I0, ins.imm); break;
			case op::NOT: UML_XOR(block, I3, I0, ~0U); break;
			case op::INC:
			case op::XADD:
			case op::ADD: UML_ADD(block, I3, I0, I1); break;
			case op::NEG:
			case op::DEC:
			case op::CMP:
			case op::SUB: UML_SUB(block, I3, I0, I1); break;
			case op::ADC:
				UML_CARRY(block, mem(&s.cf), 0);
				UML_ADDC(block, I3, I0, I1);
				break;
			case op::SBB:
				UML_CARRY(block, mem(&s.cf), 0);
				UML_SUBB(block, I3, I0, I1);
				break;
			case op::OR: UML_OR(block, I3, I0, I1); break;
			case op::XOR: UML_XOR(block, I3, I0, I1); break;
			case op::TEST:
			case op::AND: UML_AND(block, I3, I0, I1); break;
			default: throw emu_fatalerror("K8: unhandled UML opcode %02x", ins.opcode);
			}
			if (ins.flags & SIGN)
				UML_SETc(block, COND_S, mem(&s.sf));
			if (ins.flags & ZERO)
				UML_SETc(block, COND_Z, mem(&s.zf));
			if (logic)
			{
				if (ins.flags & CARRY)
					UML_MOV(block, mem(&s.cf), 0);
				if (ins.flags & K8OVERFLOW)
					UML_MOV(block, mem(&s.of), 0);
				if (ins.flags & AUX)
					UML_MOV(block, mem(&s.af), 0);
			}
			else
			{
				if (ins.flags & CARRY)
					UML_SETc(block, COND_C, mem(&s.cf));
				if (ins.flags & K8OVERFLOW)
				{
					if (shift)
					{
						UML_XOR(block, I1, I0, I3);
						UML_SHR(block, mem(&s.of), I1, 31);
					}
					else
						UML_SETc(block, COND_V, mem(&s.of));
				}
				if (ins.flags & AUX)
				{
					UML_XOR(block, I1, I0, I1);
					UML_XOR(block, I1, I1, I3);
					UML_ROLAND(block, mem(&s.af), I1, 28 - align, 1);
				}
			}
			if (align)
				UML_SHR(block, I3, I3, align);
			if (ins.flags & PARITY)
			{
				UML_AND(block, I1, I3, 0xff);
				UML_LOAD(block, mem(&s.pf), i386_parity_table, I1, SIZE_DWORD, SCALE_x4);
			}
			if (kind == op::XADD)
				UML_MOV(block, reg(ins.src), I0);
			else if (kind != op::TEST && kind != op::CMP)
				store(ins.dst, I3, ins.width);
			break;
		}
		}

		cycles += ins.cycles;
		if (i + 1 == count && (!ins.branch() || kind == op::JCC))
			finish(next, count, pc, cycles, false, kind != op::STI && (kind == op::JCC || count == MAX_OPS));
		pc = next;
	}

	// Side exits retire just the completed prefix. A failed first
	// operand leaves the core exactly as it was at the entry point.
	pc = b.pc;
	cycles = 0;
	for (unsigned i = 0; i < count; ++i)
	{
		if (ops[i].memory())
		{
			UML_LABEL(block, fault + i);
			if (i)
				finish(pc, i, pc - ops[i - 1].length, cycles, false, false);
			else
				UML_JMP(block, bail);
		}
		cycles += ops[i].cycles;
		pc += ops[i].length;
	}
	UML_LABEL(block, bail);
	UML_MOV(block, mem(&s.r[ESP]), I4);
	UML_EXIT(block, mem(&s.links));
}
