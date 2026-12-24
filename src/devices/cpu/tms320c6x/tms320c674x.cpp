// license:BSD-3-Clause
// copyright-holders:Carl Lom
/***************************************************************************

    Texas Instruments TMS320C674x fixed- and floating-point VLIW DSP core

    The C674x core joins the C64x+ fixed-point and C67x+ floating-point
    instruction sets: eight functional units (.L1 .S1 .M1 .D1 / .L2 .S2
    .M2 .D2) on two 32-register files, 256-bit fetch packets that may hold
    16-bit compact instructions (header-based fetch packets), delay slots
    and the SPLOOP software-pipelined loop buffer.

    References:
    - SPRUFE8B: TMS320C674x DSP CPU and Instruction Set Reference Guide
    - SPRA686: Reed Solomon Decoder: TMS320C64x Implementation (GMPY4 with
      fields smaller than GF(256))

    The core steps one cycle at a time. Each cycle runs one execute packet
    from program memory (or a cycle of a multi-cycle NOP) together with any
    loop buffer instructions due in that cycle. Results are queued and
    written after the instruction's delay slots, so code that relies on
    reading old values in delay slots behaves as on hardware. Branches take
    effect after their five delay slots.

    TODO:
    - floating-point rounding modes, FADCR/FAUCR/FMCR flags
    - circular addressing for the ADDA and SUBA instructions
    - SPLOOP reload with RILC = 0 (a skipped invocation)
    - SSR saturation flags
    - exceptions (SWE and SWENR are logged), supervisor and user modes
    - pipeline stalls and memory wait states

***************************************************************************/

#include "emu.h"
#include "tms320c674x.h"

#include "tms320c674xlb.ipp"

#include <algorithm>
#include <cmath>
#include <utility>

#define LOG_SPLOOP (1U << 1)
#define LOG_INT    (1U << 2)

#define VERBOSE (0)
#include "logmacro.h"


void tms320c674x_device::lb_decode(loop_buffer &lb)
{
	// the decoded instructions aren't saved
	for (u32 n = 0; n < lb.count; n++)
	{
		lb_entry const &e = lb.entry[n];
		if (e.size == 2)
			dasm::decode16(e.opcode, e.header, e.pce1, lb.decoded[n]);
		else
			dasm::decode32(e.opcode, e.header, e.pce1, lb.decoded[n]);
	}
}

// the interpreter's environment for the loop buffer
struct tms320c674x_device::lb_cpu_env
{
	tms320c674x_device &cpu;

	tms320c674x_device &device() { return cpu; } // for LOGMASKED
	template <typename... Params> void log(Params &&... args) { LOGMASKED(LOG_SPLOOP, std::forward<Params>(args)...); }
	template <typename... Params> void error(Params &&... args) { cpu.logerror(std::forward<Params>(args)...); }
	u32 ilc() const { return cpu.m_core->ilc; }

	bool splx() const { return BIT(cpu.m_core->tsr, 14); }
	void set_splx(bool state) { cpu.m_core->tsr = (cpu.m_core->tsr & ~(1U << 14)) | (state ? (1U << 14) : 0); }
	bool ilc_zero() const { return !cpu.m_core->ilc; }
	void ilc_decrement() { cpu.m_core->ilc--; }
	bool rilc_zero() const { return !cpu.m_core->rilc; }
	void ilc_from_rilc() { cpu.m_core->ilc = cpu.m_core->rilc - 1; }

	void cond_reset(loop_buffer &lb) { lb.cond_history = 0; }
	void cond_shift(loop_buffer &lb)
	{
		bool c = true;
		if (lb.creg)
		{
			bool const zero = !cpu.m_core->r[lb.creg - 1];
			c = lb.z ? zero : !zero;
		}
		lb.cond_history = (lb.cond_history << 1) | (c ? 1 : 0);
	}
	bool cond_bit(loop_buffer const &lb, u32 bit) const { return BIT(lb.cond_history, bit); }

	bool interrupt_takeable(bool check_ilc, u32 threshold) const
	{
		if (check_ilc && (cpu.m_core->ilc < threshold))
			return false;
		return cpu.pending_interrupt() >= 0;
	}
	void take_pending_interrupt(u32 address)
	{
		int const number = cpu.pending_interrupt();
		if (number >= 0)
			cpu.take_interrupt(number, address, true);
	}
};


tms320c674x_device::tms320c674x_device(machine_config const &mconfig, device_type type, char const *tag, device_t *owner, u32 clock, address_map_constructor internal_map, u32 istp_reset, u8 revision) :
	cpu_device(mconfig, type, tag, owner, clock),
	m_program_config("program", ENDIANNESS_LITTLE, 32, 32, 0, internal_map),
	m_istp_reset(istp_reset),
	m_revision(revision),
	m_int_lines(0),
	m_entry(nullptr),
	m_resume(nullptr),
	m_nocode(nullptr),
	m_read8(nullptr),
	m_read16(nullptr),
	m_read32(nullptr),
	m_read32u(nullptr),
	m_write8(nullptr),
	m_write16(nullptr),
	m_write32(nullptr),
	m_write32u(nullptr),
	m_drc_map_changed(false),
	m_drc_next_resume(0),
	m_store_count(0),
	m_ep_nops(0),
	m_ep_sploop(false)
{
}

device_memory_interface::space_config_vector tms320c674x_device::memory_space_config() const
{
	return space_config_vector{ std::make_pair(AS_PROGRAM, &m_program_config) };
}

u32 tms320c674x_device::execute_min_cycles() const noexcept
{
	return 1;
}

u32 tms320c674x_device::execute_max_cycles() const noexcept
{
	return 1;
}

bool tms320c674x_device::execute_input_edge_triggered(int inputnum) const noexcept
{
	return true;
}

std::unique_ptr<util::disasm_interface> tms320c674x_device::create_disassembler()
{
	return std::make_unique<tms320c6x_disassembler>();
}

void tms320c674x_device::device_start()
{
	// the generated code reads register pairs and memory as little-endian host words
	m_enable_drc = allow_drc() && (ENDIANNESS_NATIVE == ENDIANNESS_LITTLE);
	if (m_enable_drc)
		drc_find_fast_ram();

	install_code_tap();
	if (m_enable_drc)
		m_drc_map_subscription = space(AS_PROGRAM).add_change_notifier([this] (read_or_write mode) { m_drc_map_changed = true; });

	space(AS_PROGRAM).cache(m_cache);
	space(AS_PROGRAM).specific(m_program);

	// the recompiler keeps the CPU state in its near cache
	if (m_enable_drc)
	{
		m_drcuml = std::make_unique<drcuml_state>(*this, DRC_CACHE_SIZE + sizeof(internal_state));
		m_drcuml->initialize(0, 2, 32, 1, 4096);
		m_core = m_drcuml->cache_alloc_near<internal_state>();
		drc_generate_invariant();
	}
	else
	{
		m_core = &m_local_core;
	}

	set_icountptr(m_core->icount);

	m_ep_cache = std::make_unique<ep_cache_entry []>(EP_CACHE_SIZE);
	flush_ep_cache();

	state_add(STATE_GENPC, "GENPC", m_core->pc).noshow();
	state_add(STATE_GENPCBASE, "CURPC", m_core->pc).noshow();
	state_add(C6X_PC, "PC", m_core->pc);
	for (u32 i = 0; i < 32; i++)
		state_add(C6X_A0 + i, util::string_format("A%u", i).c_str(), m_core->r[i]);
	for (u32 i = 0; i < 32; i++)
		state_add(C6X_B0 + i, util::string_format("B%u", i).c_str(), m_core->r[32 + i]);
	state_add(C6X_AMR, "AMR", m_core->amr);
	state_add(C6X_CSR, "CSR", m_core->csr);
	state_add(C6X_IFR, "IFR", m_core->ifr);
	state_add(C6X_IER, "IER", m_core->ier);
	state_add(C6X_ISTP, "ISTP", m_core->istp);
	state_add(C6X_IRP, "IRP", m_core->irp);
	state_add(C6X_NRP, "NRP", m_core->nrp);
	state_add<u32>(C6X_TSR, "TSR",
			[this] () { return (m_core->tsr & ~1U) | BIT(m_core->csr, 0); },
			[this] (u32 value) { m_core->tsr = value & 0xc6de; m_core->csr = (m_core->csr & ~1U) | (value & 1); });
	state_add<u32>(C6X_ITSR, "ITSR",
			[this] () { return (m_core->itsr & ~1U) | BIT(m_core->csr, 1); },
			[this] (u32 value) { m_core->itsr = value & 0xc6de; m_core->csr = (m_core->csr & ~2U) | ((value & 1) << 1); });
	state_add(C6X_NTSR, "NTSR", m_core->ntsr).mask(0x1'c6df).formatstr("%08X");
	state_add(C6X_EFR, "EFR", m_core->efr);
	state_add(C6X_IERR, "IERR", m_core->ierr);
	state_add(C6X_ILC, "ILC", m_core->ilc);
	state_add(C6X_RILC, "RILC", m_core->rilc);
	state_add(C6X_REP, "REP", m_core->rep);
	state_add(C6X_SSR, "SSR", m_core->ssr);
	state_add(C6X_GFPGFR, "GFPGFR", m_core->gfpgfr);
	state_add(C6X_GPLYA, "GPLYA", m_core->gplya);
	state_add(C6X_GPLYB, "GPLYB", m_core->gplyb);
	state_add(C6X_FADCR, "FADCR", m_core->fadcr);
	state_add(C6X_FAUCR, "FAUCR", m_core->faucr);
	state_add(C6X_FMCR, "FMCR", m_core->fmcr);

	save_item(NAME(m_core->pc));
	save_item(NAME(m_core->r));
	save_item(NAME(m_core->amr));
	save_item(NAME(m_core->csr));
	save_item(NAME(m_core->ifr));
	save_item(NAME(m_core->ier));
	save_item(NAME(m_core->istp));
	save_item(NAME(m_core->irp));
	save_item(NAME(m_core->nrp));
	save_item(NAME(m_core->tsr));
	save_item(NAME(m_core->itsr));
	save_item(NAME(m_core->ntsr));
	save_item(NAME(m_core->efr));
	save_item(NAME(m_core->ierr));
	save_item(NAME(m_core->ilc));
	save_item(NAME(m_core->rilc));
	save_item(NAME(m_core->rep));
	save_item(NAME(m_core->ssr));
	save_item(NAME(m_core->gfpgfr));
	save_item(NAME(m_core->gplya));
	save_item(NAME(m_core->gplyb));
	save_item(NAME(m_tsc_start));
	save_item(NAME(m_tsch));
	save_item(NAME(m_tsc_running));
	save_item(NAME(m_core->fadcr));
	save_item(NAME(m_core->faucr));
	save_item(NAME(m_core->fmcr));
	save_item(NAME(m_core->cycle));
	save_item(NAME(m_core->wb_reg));
	save_item(NAME(m_core->wb_value));
	save_item(NAME(m_core->wb_count));
	save_item(NAME(m_core->wb_total));
	save_item(NAME(m_core->branch_when));
	save_item(NAME(m_core->branch_target));
	save_item(NAME(m_core->branches));
	save_item(NAME(m_core->int_block));
	save_item(NAME(m_core->nop_cycles));
	save_item(NAME(m_core->idle));
	save_item(NAME(m_core->irq_poll));
	save_item(NAME(m_int_lines));
	save_item(STRUCT_MEMBER(m_lb.entry, opcode));
	save_item(STRUCT_MEMBER(m_lb.entry, header));
	save_item(STRUCT_MEMBER(m_lb.entry, pce1));
	save_item(STRUCT_MEMBER(m_lb.entry, size));
	save_item(STRUCT_MEMBER(m_lb.entry, slot));
	save_item(STRUCT_MEMBER(m_lb.entry, loadcnt));
	save_item(STRUCT_MEMBER(m_lb.entry, valid));
	save_item(STRUCT_MEMBER(m_lb.entry, old_valid));
	save_item(NAME(m_lb.count));
	save_item(NAME(m_lb.active));
	save_item(NAME(m_lb.loading));
	save_item(NAME(m_lb.draining));
	save_item(NAME(m_lb.fetch));
	save_item(NAME(m_lb.kind));
	save_item(NAME(m_lb.ii));
	save_item(NAME(m_lb.lbc));
	save_item(NAME(m_lb.loadcnt));
	save_item(NAME(m_lb.dynlen));
	save_item(NAME(m_lb.drain));
	save_item(NAME(m_lb.delay));
	save_item(NAME(m_lb.stgcyc));
	save_item(NAME(m_lb.cycles));
	save_item(NAME(m_lb.kernel));
	save_item(NAME(m_lb.initial_term));
	save_item(NAME(m_lb.creg));
	save_item(NAME(m_lb.z));
	save_item(NAME(m_lb.cond_history));
	save_item(NAME(m_lb.address));
	save_item(NAME(m_lb.int_drain));
	save_item(NAME(m_lb.restart));
	save_item(NAME(m_lb.kernelr));
	save_item(NAME(m_lb.reload_test));
	save_item(NAME(m_lb.reload_pending));
	save_item(NAME(m_lb.reload_start));
	save_item(NAME(m_lb.reload_branch));
	save_item(NAME(m_lb.reloading));
	save_item(NAME(m_lb.reloadcnt));
	save_item(NAME(m_lb.old_active));
	save_item(NAME(m_lb.old_lbc));
	save_item(NAME(m_lb.old_drain));
}

void tms320c674x_device::device_reset()
{
	// SPRUFE8B 5.3.4.1: CPU state after reset
	m_core->amr = 0;
	m_core->ifr = 0;
	m_core->ier = 1;
	m_core->istp = m_istp_reset;
	m_core->csr = (u32(0x14) << 24) | (u32(m_revision) << 16) | 0x0100; // C674x CPU ID, little-endian
	m_core->tsr = 0;
	m_core->itsr = 0;
	m_core->ntsr = 0;
	m_core->gfpgfr = 0x0700'001d; // GF(256), x^8 + x^4 + x^3 + x^2 + 1
	m_core->gplya = 0;
	m_core->gplyb = 0;
	m_core->efr = 0;
	m_core->ierr = 0;
	m_core->ilc = 0;
	m_core->rilc = 0;
	m_core->ssr = 0;
	m_core->fadcr = 0;
	m_core->faucr = 0;
	m_core->fmcr = 0;
	m_tsc_running = false;
	m_tsc_start = 0;
	m_tsch = 0;

	std::fill(std::begin(m_core->wb_count), std::end(m_core->wb_count), 0);
	m_core->wb_total = 0;
	m_core->branches = 0;
	m_core->int_block = 0;
	m_core->nop_cycles = 0;
	m_core->idle = false;
	m_core->irq_poll = 1;
	lb_cpu_env env{ *this };
	sploop_stop(m_lb, env);
	m_drc_suspended = nullptr;

	// execution begins at the ISTB field of ISTP
	m_core->pc = m_core->istp & 0xffff'fc00;
}

void tms320c674x_device::device_post_load()
{
	// memory was restored without going through the write tap
	flush_ep_cache();
	drc_flush_cache();
	m_core->irq_poll = 1;

	lb_decode(m_lb);
}


//**************************************************************************
//  INTERRUPTS
//**************************************************************************

void tms320c674x_device::execute_set_input(int inputnum, int state)
{
	if ((inputnum != INPUT_LINE_NMI) && ((inputnum < 4) || (inputnum > 15)))
		return;
	int const bit = (inputnum == INPUT_LINE_NMI) ? 1 : inputnum;

	if (state && !BIT(m_int_lines, bit))
	{
		m_core->ifr |= 1U << bit;
		m_core->irq_poll = 1;
	}
	if (state)
		m_int_lines |= 1 << bit;
	else
		m_int_lines &= ~(1 << bit);
}

void tms320c674x_device::interrupt_pulse(u32 line)
{
	if ((line >= 4) && (line <= 15))
	{
		m_core->ifr |= 1U << line;
		m_core->irq_poll = 1;
	}
}

int tms320c674x_device::pending_interrupt() const
{
	// not in the delay slots of a branch, taken or not
	if (m_core->branches || (m_core->cycle < m_core->int_block) || !BIT(m_core->ier, 1))
		return -1;

	if (BIT(m_core->ifr, 1))
		return 1;

	u32 const pending = m_core->ifr & m_core->ier & 0xfff0;
	if (pending && BIT(m_core->csr, 0))
		return std::countr_zero(pending);
	return -1;
}

void tms320c674x_device::check_interrupts()
{
	// the loop buffer takes interrupts at stage boundaries (sploop_end_cycle)
	if (m_lb.active)
		return;

	int const number = pending_interrupt();
	if (number >= 0)
		take_interrupt(number, m_core->pc, false);
}

void tms320c674x_device::take_interrupt(int number, u32 return_pc, bool splx)
{
	LOGMASKED(LOG_INT, "interrupt %d at %08x\n", number, return_pc);

	// in-flight instructions complete before the service routine starts
	flush_writes();
	m_core->idle = false;
	m_core->nop_cycles = 0;
	m_core->ifr &= ~(1U << number);

	// SPRUFE8B tables 5-3 and 5-4; an interrupted SPLOOP returns to its execute packet with SPLX set
	// TSR.GIE is held in CSR.GIE and ITSR.GIE in CSR.PGIE, which are the same bits
	u32 const tsr = (m_core->tsr & ~1U) | BIT(m_core->csr, 0) | (splx ? (1U << 14) : 0);
	if (number == 1)
	{
		// GIE and PGIE are unchanged
		m_core->nrp = return_pc;
		m_core->ntsr = tsr;
		m_core->ier &= ~2U; // NMIE
	}
	else
	{
		m_core->irp = return_pc;
		m_core->itsr = tsr & ~1U;
		m_core->csr = (m_core->csr & ~3U) | (BIT(m_core->csr, 0) << 1); // PGIE = GIE, GIE = 0
	}
	m_core->tsr = (m_core->tsr & ~0x44caU) | (1U << 9); // SGIE, XEN, CXM, EXC and SPLX cleared, INT set
	m_core->irq_poll = 1;

	standard_irq_callback((number == 1) ? INPUT_LINE_NMI : number, return_pc);
	m_core->pc = (m_core->istp & 0xffff'fc00) | (number << 5);
}


//**************************************************************************
//  PIPELINE
//**************************************************************************

void tms320c674x_device::write(u32 r, u32 value, u32 delay)
{
	u32 const slot = (m_core->cycle + delay + 1) % WB_SLOTS;
	u32 const n = m_core->wb_count[slot];
	if (n >= WB_DEPTH)
	{
		logerror("write queue overflow at %08x\n", m_core->pc);
		return;
	}
	m_core->wb_reg[slot * WB_DEPTH + n] = r;
	m_core->wb_value[slot * WB_DEPTH + n] = value;
	m_core->wb_count[slot] = n + 1;
	m_core->wb_total++;
}

void tms320c674x_device::write_pair(u32 r, u64 value, u32 delay)
{
	write(r & ~1U, u32(value), delay);
	write(r | 1U, u32(value >> 32), delay);
}

// a double-precision result: the low word is written a cycle before the high word
void tms320c674x_device::write_dp(u32 r, u64 value, u32 delay)
{
	write(r & ~1U, u32(value), delay - 1);
	write(r | 1U, u32(value >> 32), delay);
}

// a source read a number of cycles after E1 sees the results written by then
u32 tms320c674x_device::late_read(u32 r, u32 cycles) const
{
	u32 value = m_core->r[r];
	for (u32 d = 1; m_core->wb_total && (d <= cycles); d++)
	{
		u32 const slot = (m_core->cycle + d) % WB_SLOTS;
		for (u32 n = 0; n < m_core->wb_count[slot]; n++)
		{
			if (m_core->wb_reg[slot * WB_DEPTH + n] == r)
				value = m_core->wb_value[slot * WB_DEPTH + n];
		}
	}
	return value;
}

void tms320c674x_device::commit_writes(u32 slot)
{
	u32 const count = m_core->wb_count[slot];
	for (u32 n = 0; n < count; n++)
	{
		u8 const r = m_core->wb_reg[slot * WB_DEPTH + n];
		u32 const v = m_core->wb_value[slot * WB_DEPTH + n];
		if (r < 64)
			m_core->r[r] = v;
		else if (r == REG_ILC)
			m_core->ilc = v;
		else if (r == REG_RILC)
			m_core->rilc = v;
	}
	m_core->wb_count[slot] = 0;
	m_core->wb_total -= count;
}

void tms320c674x_device::flush_writes()
{
	for (u32 d = 1; m_core->wb_total && (d <= WB_SLOTS); d++)
		commit_writes((m_core->cycle + d) % WB_SLOTS);
}

void tms320c674x_device::branch(u32 target)
{
	if (m_core->branches >= BRANCH_SLOTS)
	{
		logerror("too many branches in flight at %08x\n", m_core->pc);
		return;
	}
	m_core->branch_when[m_core->branches] = m_core->cycle + 6;
	m_core->branch_target[m_core->branches] = target;
	m_core->branches++;
}

void tms320c674x_device::tick()
{
	m_core->cycle++;
	m_core->icount--;

	commit_writes(m_core->cycle % WB_SLOTS);

	for (u32 n = 0; n < m_core->branches; )
	{
		if (m_core->branch_when[n] == m_core->cycle)
		{
			m_core->pc = m_core->branch_target[n];
			m_core->nop_cycles = 0;
			m_core->idle = false;
			if (m_lb.active)
			{
				lb_cpu_env env{ *this };
				lb_branch_landed(m_lb, env);
			}
			m_core->branches--;
			m_core->branch_when[n] = m_core->branch_when[m_core->branches];
			m_core->branch_target[n] = m_core->branch_target[m_core->branches];
		}
		else
		{
			n++;
		}
	}
}

bool tms320c674x_device::condition(insn const &i) const
{
	if (!i.creg)
		return true;
	bool const zero = !m_core->r[i.creg - 1];
	return i.z ? zero : !zero;
}

u32 const *tms320c674x_device::code_gen(u32 address)
{
	std::unique_ptr<u32 []> &gen = m_code_gen[code_region(address)];
	if (!gen)
		gen = make_unique_clear<u32 []>(CODE_PAGES);
	return &gen[BIT(address, CODE_PAGE_SHIFT, 24 - CODE_PAGE_SHIFT)];
}

void tms320c674x_device::install_code_tap()
{
	// every write (CPU, DMA, debugger) marks its code page so decoded code is redone
	m_code_tap = space(AS_PROGRAM).install_write_tap(
			0x0000'0000, 0xffff'ffff,
			"code",
			[this] (offs_t offset, u32 &data, u32 mem_mask) { code_written(offset); },
			&m_code_tap);
}

void tms320c674x_device::code_written(offs_t address)
{
	u32 *const gen = m_code_gen[code_region(address)].get();
	if (gen)
		gen[BIT(address, CODE_PAGE_SHIFT, 24 - CODE_PAGE_SHIFT)]++;
}

void tms320c674x_device::flush_ep_cache()
{
	for (u32 n = 0; n < EP_CACHE_SIZE; n++)
		m_ep_cache[n].count = 0;
}

u32 tms320c674x_device::decode_ep(u32 pc, ep_cache_entry &e)
{
	u32 count = 0;
	u32 last = pc;
	e.pc = pc;
	for (;;)
	{
		u32 const fp = pc & ~u32(31);
		u32 const header = m_cache.read_dword(fp + 28);
		bool const header_fp = dasm::is_header(header);
		bool p;

		if (header_fp && ((pc & 31) == 28))
		{
			pc = fp + 32;
			continue;
		}

		insn &i = e.ep[count];
		if (header_fp && BIT(header, 21 + ((pc & 31) >> 2)))
		{
			pc &= ~u32(1);
			u16 const op = m_cache.read_word(pc);
			dasm::decode16(op, header, fp, i);
			p = BIT(header, ((pc & 31) >> 1));
			last = pc;
			e.raw[count] = op;
			pc += 2;
		}
		else
		{
			pc &= ~u32(3);
			u32 const op = m_cache.read_dword(pc);
			dasm::decode32(op, header_fp ? header : 0, fp, i);
			p = BIT(op, 0);
			last = pc;
			e.raw[count] = op;
			pc += 4;
		}
		e.hdr[count] = header_fp ? header : 0;
		e.pce1[count] = fp;
		count++;

		if (!p || (count >= MAX_EP))
			break;
	}

	// skip a header word at the end of the packet
	if (((pc & 31) == 28) && dasm::is_header(m_cache.read_dword(pc)))
		pc += 4;

	// a packet spans less than a code page, so at most two of them
	e.gen[0] = code_gen(e.pc);
	e.gen[1] = code_gen(last);
	e.gen_value[0] = *e.gen[0];
	e.gen_value[1] = *e.gen[1];

	e.next = pc;
	e.count = count;
	return count;
}

tms320c674x_device::ep_cache_entry const &tms320c674x_device::fetch_ep(u32 pc)
{
	// code may have been rewritten since it was decoded
	ep_cache_entry &e = m_ep_cache[ep_index(pc)];
	if (!e.count || (e.pc != pc) || (*e.gen[0] != e.gen_value[0]) || (*e.gen[1] != e.gen_value[1]))
		decode_ep(pc, e);
	return e;
}

void tms320c674x_device::step()
{
	static constexpr ep_cache_entry NONE{};
	ep_cache_entry const *e = &NONE;
	u32 next = m_core->pc;

	m_store_count = 0;
	m_ep_nops = 0;
	m_ep_sploop = false;

	if (m_core->idle)
	{
		check_interrupts();
		if (m_core->idle)
		{
			// with nothing in flight, the rest of the time slice passes at once
			if (!m_core->branches && (m_core->cycle >= m_core->int_block) && !m_core->wb_total && !m_lb.active && (m_core->icount > 1))
			{
				m_core->cycle += m_core->icount - 1;
				m_core->icount = 1;
			}
			tick();
			return;
		}
	}

	lb_cpu_env env{ *this };

	// reload begins the cycle after SPMASKR or the last kernel stage boundary (SPKERNELR)
	if (m_lb.reload_start)
		sploop_reload(m_lb, env);

	bool fetched = false;
	if (m_core->nop_cycles)
	{
		m_core->nop_cycles--;
	}
	else if (!m_lb.active || m_lb.fetch)
	{
		check_interrupts();
		debugger_instruction_hook(m_core->pc);
		e = &fetch_ep(m_core->pc);
		next = e->next;
		fetched = true;
	}
	u32 const count = e->count;
	insn const *const ep = e->ep;
	u32 const *const pce1 = e->pce1;

	u32 mask;
	bool kernel, restart;
	lb_packet(m_lb, env, ep, count, mask, kernel, restart);

	u8 lb_exec[LB_SIZE];
	u32 lb_count = 0;
	bool const lb_was_active = m_lb.active;
	bool const loading = m_lb.active && m_lb.loading;
	bool const resuming = loading && m_lb.restart;
	if (m_lb.active)
		lb_count = lb_select(m_lb, mask, resuming, lb_exec);

	// program memory instructions
	for (u32 n = 0; n < count; n++)
	{
		insn const &i = ep[n];
		int const action = lb_pm_action(m_lb, i, mask, restart, loading, resuming);
		if (action == PM_SKIP)
			continue;
		if (action == PM_SKIP_NOPS)
		{
			m_ep_nops = std::max(m_ep_nops, insn_nops(i));
			continue;
		}
		bool const is_sploop = (i.op == dasm::OP_SPLOOPD) || (i.op == dasm::OP_SPLOOP) || (i.op == dasm::OP_SPLOOPW);
		if (condition(i))
		{
			execute(i, pce1[n], next);
		}
		else if (!is_sploop)
		{
			m_ep_nops = std::max(m_ep_nops, insn_nops(i)); // BNOP and protected loads keep their NOP cycles when the condition is false
			if (is_branch(i))
				m_core->int_block = m_core->cycle + 6;
		}
		else
		{
			execute(i, pce1[n], next); // the condition only matters for reload or termination
		}
	}

	// loop buffer instructions; their NOP counts (protected loads, BNOP) don't hold up program fetch
	u32 const pm_nops = m_ep_nops;
	for (u32 n = 0; n < lb_count; n++)
	{
		insn const &i = m_lb.decoded[lb_exec[n]];
		if (condition(i))
			execute(i, m_lb.entry[lb_exec[n]].pce1, next);
		else if (is_branch(i))
			m_core->int_block = m_core->cycle + 6;
	}
	m_ep_nops = pm_nops;

	// load the loop buffer
	if (loading && fetched && !m_ep_sploop)
		sploop_load(m_lb, env, ep, e->raw, e->hdr, pce1, count, mask, m_core->pc);

	// stores happen after the loads in the same cycle
	for (u32 n = 0; n < m_store_count; n++)
	{
		store const &s = m_stores[n];
		switch (s.size)
		{
		case 1:
			m_program.write_byte(s.address, u8(s.data));
			break;
		case 2:
			m_program.write_word(s.address & ~1U, u16(s.data));
			break;
		case 4:
			if (s.unaligned)
				m_program.write_dword_unaligned(s.address, u32(s.data));
			else
				m_program.write_dword(s.address & ~3U, u32(s.data));
			break;
		case 8:
			if (s.unaligned)
				m_program.write_qword_unaligned(s.address, s.data);
			else
				m_program.write_qword(s.address & ~7U, s.data);
			break;
		}
	}

	if (fetched)
	{
		// SPLX from B IRP/B NRP only resumes a SPLOOP at the branch target
		if (!m_lb.active && !m_core->branches && !restart)
			m_core->tsr &= ~(1U << 14);
		m_core->pc = next;
		m_core->nop_cycles = m_ep_nops;
	}

	if (lb_was_active && m_lb.active)
		lb_end_packet(m_lb, env, kernel);

	tick();
}

void tms320c674x_device::execute_run()
{
	// the debugger sees every execute packet in the interpreter
	if (m_enable_drc && !(machine().debug_flags & DEBUG_FLAG_ENABLED))
	{
		execute_run_drc();
	}
	else
	{
		while (m_core->icount > 0)
			step();
	}
}


//**************************************************************************
//  CONTROL REGISTERS
//**************************************************************************

u32 tms320c674x_device::read_control(u32 crlo, u32 pce1)
{
	switch (crlo)
	{
	case 0x00: return m_core->amr;
	case 0x01: return m_core->csr;
	case 0x02: return m_core->ifr;
	case 0x04: return m_core->ier | 1;
	case 0x05:
		{
			// HPEINT: highest priority enabled pending interrupt
			u32 const pending = m_core->ifr & m_core->ier & 0xfff2;
			u32 const hpeint = pending ? std::countr_zero(pending) : 0;
			return (m_core->istp & 0xffff'fc00) | (hpeint << 5);
		}
	case 0x06: return m_core->irp;
	case 0x07: return m_core->nrp;
	case 0x0a:
		{
			u64 const tsc = m_tsc_running ? (m_core->cycle - m_tsc_start) : 0;
			m_tsch = u32(tsc >> 32);
			return u32(tsc);
		}
	case 0x0b: return m_tsch;
	case 0x0d: return m_core->ilc;
	case 0x0e: return m_core->rilc;
	case 0x0f: return m_core->rep;
	case 0x10: return pce1;
	case 0x11: return 0; // DNUM
	case 0x12: return m_core->fadcr;
	case 0x13: return m_core->faucr;
	case 0x14: return m_core->fmcr;
	case 0x15: return m_core->ssr;
	case 0x16: return m_core->gplya;
	case 0x17: return m_core->gplyb;
	case 0x18: return m_core->gfpgfr;
	case 0x1a: return (m_core->tsr & ~1U) | BIT(m_core->csr, 0);
	case 0x1b: return (m_core->itsr & ~1U) | BIT(m_core->csr, 1);
	case 0x1c: return m_core->ntsr;
	case 0x1d: return m_core->efr;
	case 0x1f: return m_core->ierr;
	default:
		logerror("read of control register %02x at %08x\n", crlo, m_core->pc);
		return 0;
	}
}

void tms320c674x_device::write_control(u32 crlo, u32 value)
{
	m_core->irq_poll = 1;
	switch (crlo)
	{
	case 0x00: m_core->amr = value & 0x03ff'ffff; break;
	case 0x01: m_core->csr = (m_core->csr & 0xffff'0100) | (value & 0x0000'fcff) | (m_core->csr & value & 0x0000'0200); break; // SAT can only be cleared
	case 0x02: m_core->ifr |= value & 0xfff0; break;      // ISR
	case 0x03: m_core->ifr &= ~(value & 0xfff0); break;   // ICR
	case 0x04: m_core->ier = (value & 0xfff2) | (m_core->ier & 0x0002) | 1; break; // NMIE can only be set
	case 0x05: m_core->istp = value & 0xffff'fc00; break;
	case 0x06: m_core->irp = value; break;
	case 0x07: m_core->nrp = value; break;
	case 0x0a: // writing TSCL starts the counter
		if (!m_tsc_running)
		{
			m_tsc_running = true;
			m_tsc_start = m_core->cycle + 1; // counting begins in the next cycle
		}
		break;
	case 0x0d: write(REG_ILC, value, 3); break;
	case 0x0e: write(REG_RILC, value, 3); break;
	case 0x0f: m_core->rep = value; break;
	case 0x12: m_core->fadcr = value & 0x07ff'07ff; break;
	case 0x13: m_core->faucr = value & 0x07ff'07ff; break;
	case 0x14: m_core->fmcr = value & 0x07ff'07ff; break;
	case 0x15: m_core->ssr = value & 0x3f; break;
	case 0x16: m_core->gplya = value; break;
	case 0x17: m_core->gplyb = value; break;
	case 0x18: m_core->gfpgfr = value & 0x0700'00ff; break;
	case 0x1a:
		m_core->tsr = (m_core->tsr & ~0x1bU) | (value & 0x1e); // GEE can only be set
		m_core->csr = (m_core->csr & ~1U) | (value & 1);
		break;
	case 0x1b:
		m_core->itsr = value & 0xc6de; // reserved bits read as 0
		m_core->csr = (m_core->csr & ~2U) | ((value & 1) << 1);
		break;
	case 0x1c: m_core->ntsr = value & 0x1'c6df; break;
	case 0x1d: m_core->efr &= ~value; break; // ECR
	case 0x1f: m_core->ierr = value; break;
	default:
		logerror("write of %08x to control register %02x at %08x\n", value, crlo, m_core->pc);
		break;
	}
}


//**************************************************************************
//  MEMORY
//**************************************************************************

u32 tms320c674x_device::address(insn const &i, u32 shift, u32 &base)
{
	// returns the address, and the new base register value in base
	base = m_core->r[i.base];
	u32 offset = i.offset_reg ? m_core->r[i.a] : u32(i.cst);
	if (i.scaled)
		offset <<= shift;

	// circular addressing for A4-A7 and B4-B7
	u32 const n = i.base & 31;
	u32 mode = 0;
	if ((n >= 4) && (n <= 7))
		mode = BIT(m_core->amr, ((i.base & 32) ? 8 : 0) + (n - 4) * 2, 2);
	auto const modify = [this, b = base, mode] (u32 result) -> u32
	{
		if (!mode || (mode == 3))
			return result;
		u32 const bk = BIT(m_core->amr, (mode == 1) ? 16 : 21, 5);
		u32 const size_mask = make_bitmask<u32>(bk + 1);
		return (b & ~size_mask) | (result & size_mask);
	};

	u32 const old = base;
	switch (i.mode)
	{
	case dasm::AM_NEG_OFFSET:
		return modify(old - offset);
	case dasm::AM_POS_OFFSET:
		return modify(old + offset);
	case dasm::AM_PREDEC:
		base = modify(old - offset);
		return base;
	case dasm::AM_PREINC:
		base = modify(old + offset);
		return base;
	case dasm::AM_POSTDEC:
		base = modify(old - offset);
		return old;
	case dasm::AM_POSTINC:
		base = modify(old + offset);
		return old;
	default:
		return old;
	}
}

u32 tms320c674x_device::address(insn const &i, u32 shift)
{
	u32 base;
	u32 const result = address(i, shift, base);
	if (i.mode >= dasm::AM_PREDEC)
		write(i.base, base);
	return result;
}

u64 tms320c674x_device::load(insn const &i, u32 addr)
{
	switch (i.op)
	{
	case dasm::OP_LDB: return u32(s32(s8(m_program.read_byte(addr))));
	case dasm::OP_LDBU: return m_program.read_byte(addr);
	case dasm::OP_LDH: return u32(s32(s16(m_program.read_word(addr & ~1U))));
	case dasm::OP_LDHU: return m_program.read_word(addr & ~1U);
	case dasm::OP_LDW: return m_program.read_dword(addr & ~3U);
	case dasm::OP_LDNW: return m_program.read_dword_unaligned(addr);
	case dasm::OP_LDDW: return m_program.read_qword(addr & ~7U);
	case dasm::OP_LDNDW: return m_program.read_qword_unaligned(addr);
	default:
		return 0;
	}
}


//**************************************************************************
//  FLOATING POINT
//**************************************************************************

// denormal operands count as zero
// denormal results become zero, NaN results are all ones
u32 tms320c674x_device::sp_result(float value)
{
	u32 v = std::bit_cast<u32>(value);
	if (std::isnan(value))
		return 0x7fff'ffff;
	if (!(v & 0x7f80'0000))
		v &= 0x8000'0000;
	return v;
}

u64 tms320c674x_device::dp_result(double value)
{
	u64 v = std::bit_cast<u64>(value);
	if (std::isnan(value))
		return 0x7fff'ffff'ffff'ffffU;
	if (!(v & 0x7ff0'0000'0000'0000U))
		v &= 0x8000'0000'0000'0000U;
	return v;
}

// MPYDP forms one partial product per cycle and reads the operand words each
// one needs in that cycle: E1 src1_l x src2_l, E2 src1_l x src2_h, E3 src1_h
// x src2_l, E4 src1_h x src2_h.  w holds the words in that order, so a write
// landing during E1..E4 only reaches the later partial products.
u64 tms320c674x_device::mpydp(u32 const (&w)[8])
{
	if ((w[0] == w[2]) && (w[1] == w[5]) && (w[3] == w[7]) && (w[4] == w[6]))
		return dp_result(dp_in((u64(w[6]) << 32) | w[0]) * dp_in((u64(w[7]) << 32) | w[1]));

	// signs and exponents come with the last high words
	u32 const ea = BIT(w[6], 20, 11), eb = BIT(w[7], 20, 11);
	if (!ea || !eb || (ea == 0x7ff) || (eb == 0x7ff))
		return dp_result(dp_in((u64(w[6]) << 32) | w[2]) * dp_in((u64(w[7]) << 32) | w[5]));

	// sum the partial products of the 53-bit mantissas into hi:lo
	auto const mant_h = [] (u32 h) { return u64(BIT(h, 0, 20) | (1U << 20)); };
	u64 const mid = (u64(w[2]) * mant_h(w[3])) + (mant_h(w[4]) * w[5]);
	u64 hi = mant_h(w[6]) * mant_h(w[7]);
	u64 lo = u64(w[0]) * w[1];
	lo += mid << 32;
	hi += (mid >> 32) + ((lo < (mid << 32)) ? 1 : 0);

	// round to nearest even
	u32 const shift = BIT(hi, 41) ? 53 : 52;
	u64 mant = (hi << (64 - shift)) | (lo >> shift);
	u64 const rest = lo & make_bitmask<u64>(shift), half = u64(1) << (shift - 1);
	if ((rest > half) || ((rest == half) && BIT(mant, 0)))
		mant++;
	s32 exp = s32(ea + eb) - 1023 + s32(shift - 52);
	if (BIT(mant, 53))
	{
		mant >>= 1;
		exp++;
	}

	u64 const sign = u64(BIT(w[6] ^ w[7], 31)) << 63;
	if (exp >= 0x7ff)
		return sign | 0x7ff0'0000'0000'0000U;
	if (exp <= 0)
		return sign; // denormal results become zero
	return sign | (u64(exp) << 52) | (mant & make_bitmask<u64>(52));
}


//**************************************************************************
//  INSTRUCTIONS
//**************************************************************************

namespace {

constexpr s32 saturate32(s64 v, bool &sat)
{
	if ((v > 0x7fff'ffffLL) || (v < -0x8000'0000LL))
	{
		sat = true;
		return (v < 0) ? s32(0x8000'0000) : 0x7fff'ffff;
	}
	return s32(v);
}

constexpr s64 saturate40(s64 v, bool &sat)
{
	constexpr s64 MAX = (s64(1) << 39) - 1;
	constexpr s64 MIN = -(s64(1) << 39);
	if ((v > MAX) || (v < MIN))
	{
		sat = true;
		return (v < 0) ? MIN : MAX;
	}
	return v;
}

constexpr s32 sat16(s32 v) { return std::clamp<s32>(v, -0x8000, 0x7fff); }
constexpr u32 lo16(u32 v) { return v & 0xffff; }
constexpr u32 hi16(u32 v) { return v >> 16; }
constexpr s32 slo16(u32 v) { return s16(v); }
constexpr s32 shi16(u32 v) { return s16(v >> 16); }

template <typename F>
constexpr u32 lanes16(u32 a, u32 b, F f)
{
	return (u32(f(a >> 16, b >> 16) & 0xffff) << 16) | (f(a & 0xffff, b & 0xffff) & 0xffff);
}

template <typename F>
constexpr u32 lanes8(u32 a, u32 b, F f)
{
	u32 r = 0;
	for (u32 n = 0; n < 4; n++)
		r |= u32(f((a >> (n * 8)) & 0xff, (b >> (n * 8)) & 0xff) & 0xff) << (n * 8);
	return r;
}

s32 float_to_int(double v, bool truncate)
{
	if (std::isnan(v))
		return 0x7fff'ffff;
	if (!truncate)
		v = std::nearbyint(v);
	else
		v = std::trunc(v);
	if (v >= 2'147'483'648.0)
		return 0x7fff'ffff;
	if (v < -2'147'483'648.0)
		return s32(0x8000'0000);
	return s32(v);
}

constexpr u32 norm32(u32 v)
{
	u32 const x = v ^ u32(s32(v) >> 31);
	return std::countl_zero(x) - 1;
}

// sum of the products of the signed halfwords
constexpr s64 dot2(u32 a, u32 b) { return s64(shi16(a) * shi16(b)) + (slo16(a) * slo16(b)); }

// round to the upper halfword
constexpr u32 round_hi16(s64 v, bool &sat) { return hi16(saturate32(v + 0x8000, sat)); }

// Galois field multiply by the given number of bits of b, starting from bit top;
// poly is added when a bit is shifted out of msb
constexpr u32 gf_multiply(u32 a, u32 b, u32 top, u32 bits, u32 msb, u32 poly)
{
	u32 r = 0;
	for (u32 n = 0; n < bits; n++)
	{
		r = (r << 1) ^ (BIT(r, msb) ? poly : 0);
		if (BIT(b, top - n))
			r ^= a;
	}
	return r;
}

} // anonymous namespace

void tms320c674x_device::execute(insn const &i, u32 pce1, u32 next_pc)
{
	u32 const d = i.dst;
	bool sat = false;

	switch (i.op)
	{
	// no unit
	case dasm::OP_NOP:
		m_ep_nops = std::max<u32>(m_ep_nops, i.cst - 1);
		break;
	case dasm::OP_IDLE:
		m_core->idle = true;
		break;
	case dasm::OP_DINT:
		m_core->tsr = (m_core->tsr & ~2U) | (BIT(m_core->csr, 0) << 1);
		m_core->csr &= ~1U;
		m_core->irq_poll = 1;
		break;
	case dasm::OP_RINT:
		m_core->csr = (m_core->csr & ~1U) | BIT(m_core->tsr, 1);
		m_core->tsr &= ~2U;
		m_core->irq_poll = 1;
		break;
	case dasm::OP_SPLOOP: case dasm::OP_SPLOOPD: case dasm::OP_SPLOOPW:
		{
			lb_cpu_env env{ *this };
			sploop_start(m_lb, env, i, m_core->pc); // the execute packet, the return address if interrupted
			m_ep_sploop = true;
		}
		break;
	case dasm::OP_SPKERNEL: case dasm::OP_SPKERNELR: case dasm::OP_SPMASK: case dasm::OP_SPMASKR:
		break;

	// branches
	case dasm::OP_B:
		branch(i.cst);
		break;
	case dasm::OP_B_REG:
		branch(m_core->r[i.b]);
		break;
	case dasm::OP_BNOP:
		branch(i.cst);
		m_ep_nops = std::max<u32>(m_ep_nops, i.cst2);
		break;
	case dasm::OP_BNOP_REG:
		branch(m_core->r[i.b]);
		m_ep_nops = std::max<u32>(m_ep_nops, i.cst2);
		break;
	case dasm::OP_B_IRP:
		branch(m_core->irp);
		m_core->csr = (m_core->csr & ~1U) | BIT(m_core->csr, 1);
		m_core->tsr = m_core->itsr;
		m_core->irq_poll = 1;
		break;
	case dasm::OP_B_NRP:
		branch(m_core->nrp);
		m_core->ier |= 2; // NMIE
		m_core->csr = (m_core->csr & ~1U) | BIT(m_core->ntsr, 0);
		m_core->tsr = m_core->ntsr & ~1U;
		m_core->irq_poll = 1;
		break;
	case dasm::OP_CALLP:
		branch(i.cst);
		write(d, next_pc);
		m_ep_nops = std::max<u32>(m_ep_nops, 5);
		break;
	case dasm::OP_ADDKPC:
		write(d, i.cst);
		m_ep_nops = std::max<u32>(m_ep_nops, i.cst2);
		break;
	case dasm::OP_BDEC:
		if (s32(m_core->r[d]) >= 0)
		{
			branch(i.cst);
			write(d, m_core->r[d] - 1);
		}
		else
		{
			m_core->int_block = m_core->cycle + 6;
		}
		break;
	case dasm::OP_BPOS:
		if (s32(m_core->r[d]) >= 0)
			branch(i.cst);
		else
			m_core->int_block = m_core->cycle + 6;
		break;

	// moves
	case dasm::OP_MV: write(d, m_core->r[i.b]); break;
	case dasm::OP_MVK: write(d, i.cst); break;
	case dasm::OP_MVKH: write(d, (m_core->r[d] & 0xffff) | (u32(i.cst) & 0xffff'0000)); break;
	case dasm::OP_ADDK: write(d, m_core->r[d] + i.cst); break;
	case dasm::OP_MVD: write(d, m_core->r[i.b], 3); break;
	case dasm::OP_DMV: write(d | 1, src_a(i)); write(d & ~1U, src_b(i)); break;
	case dasm::OP_MVC_TO: write_control(i.cst, m_core->r[i.b]); break;
	case dasm::OP_MVC_FROM: write(d, read_control(i.cst, pce1)); break;

	// integer arithmetic
	case dasm::OP_ADD: write(d, src_a(i) + src_b(i)); break;
	case dasm::OP_SUB: write(d, src_a(i) - src_b(i)); break;
	case dasm::OP_ADD_IIL: write_long(d, s64(s32(src_a(i))) + s32(src_b(i))); break;
	case dasm::OP_ADD_IL: write_long(d, s64(s32(src_a(i))) + long40(i.b)); break;
	case dasm::OP_ADDU_IIL: write_long(d, u64(src_a(i)) + src_b(i)); break;
	case dasm::OP_ADDU_IL: write_long(d, u64(src_a(i)) + ulong40(i.b)); break;
	case dasm::OP_SUB_IIL: write_long(d, s64(s32(src_a(i))) - s32(src_b(i))); break;
	case dasm::OP_SUB_IL: write_long(d, s64(s32(src_a(i))) - long40(i.b)); break;
	case dasm::OP_SUBU_IIL: write_long(d, u64(src_a(i)) - src_b(i)); break;
	case dasm::OP_SADD: write(d, saturate32(s64(s32(src_a(i))) + s32(src_b(i)), sat)); break;
	case dasm::OP_SADD_L: write_long(d, saturate40(s64(s32(src_a(i))) + long40(i.b), sat)); break;
	case dasm::OP_SSUB: write(d, saturate32(s64(s32(src_a(i))) - s32(src_b(i)), sat)); break;
	case dasm::OP_SSUB_L: write_long(d, saturate40(s64(s32(src_a(i))) - long40(i.b), sat)); break;
	case dasm::OP_ABS:
		{
			s32 const v = s32(m_core->r[i.b]);
			write(d, (v == s32(0x8000'0000)) ? 0x7fff'ffff : std::abs(v));
		}
		break;
	case dasm::OP_ABS_L:
		{
			s64 const v = long40(i.b);
			write_long(d, (v == -(s64(1) << 39)) ? ((s64(1) << 39) - 1) : std::abs(v));
		}
		break;
	case dasm::OP_SAT:
		write(d, saturate32(long40(i.b), sat));
		break;
	case dasm::OP_NORM: write(d, norm32(m_core->r[i.b])); break;
	case dasm::OP_NORM_L:
		{
			u64 const v = ulong40(i.b);
			u64 const x = (v ^ (BIT(v, 39) ? 0xff'ffff'ffffU : 0)) & 0xff'ffff'ffffU;
			write(d, (x ? (std::countl_zero(x) - 24) : 40) - 1);
		}
		break;
	case dasm::OP_LMBD:
		{
			u32 const v = BIT(src_a(i), 0) ? m_core->r[i.b] : ~m_core->r[i.b];
			write(d, std::countl_zero(v));
		}
		break;
	case dasm::OP_SUBC:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d, (a >= b) ? (((a - b) << 1) + 1) : (a << 1));
		}
		break;
	case dasm::OP_ADDAB: write(d, src_a(i) + src_b(i)); break;
	case dasm::OP_ADDAH: write(d, src_a(i) + (src_b(i) << 1)); break;
	case dasm::OP_ADDAW: write(d, src_a(i) + (src_b(i) << 2)); break;
	case dasm::OP_ADDAD: write(d, src_a(i) + (src_b(i) << 3)); break;
	case dasm::OP_SUBAB: write(d, src_a(i) - src_b(i)); break;
	case dasm::OP_SUBAH: write(d, src_a(i) - (src_b(i) << 1)); break;
	case dasm::OP_SUBAW: write(d, src_a(i) - (src_b(i) << 2)); break;

	// logical
	case dasm::OP_AND: write(d, src_a(i) & src_b(i)); break;
	case dasm::OP_ANDN: write(d, src_a(i) & ~src_b(i)); break;
	case dasm::OP_OR: write(d, src_a(i) | src_b(i)); break;
	case dasm::OP_XOR: write(d, src_a(i) ^ src_b(i)); break;

	// compares
	case dasm::OP_CMPEQ: write(d, src_a(i) == src_b(i)); break;
	case dasm::OP_CMPGT: write(d, s32(src_a(i)) > s32(src_b(i))); break;
	case dasm::OP_CMPGTU: write(d, src_a(i) > src_b(i)); break;
	case dasm::OP_CMPLT: write(d, s32(src_a(i)) < s32(src_b(i))); break;
	case dasm::OP_CMPLTU: write(d, src_a(i) < src_b(i)); break;
	case dasm::OP_CMPEQ_L: write(d, s64(s32(src_a(i))) == long40(i.b)); break;
	case dasm::OP_CMPGT_L: write(d, s64(s32(src_a(i))) > long40(i.b)); break;
	case dasm::OP_CMPLT_L: write(d, s64(s32(src_a(i))) < long40(i.b)); break;
	case dasm::OP_CMPGTU_L: write(d, u64(src_a(i)) > ulong40(i.b)); break;
	case dasm::OP_CMPLTU_L: write(d, u64(src_a(i)) < ulong40(i.b)); break;

	// shifts and fields
	case dasm::OP_SHL:
		{
			u32 const n = src_b(i) & 0x3f;
			write(d, (n >= 32) ? 0 : (src_a(i) << n));
		}
		break;
	case dasm::OP_SHL_L:
		{
			u32 const n = src_b(i) & 0x3f;
			write_long(d, (n >= 40) ? 0 : (ulong40(i.a) << n));
		}
		break;
	case dasm::OP_SHL_UL:
		{
			u32 const n = src_b(i) & 0x3f;
			write_long(d, (n >= 40) ? 0 : (u64(src_a(i)) << n));
		}
		break;
	case dasm::OP_SHR:
		{
			u32 const n = std::min<u32>(src_b(i) & 0x3f, 31);
			write(d, u32(s32(src_a(i)) >> n));
		}
		break;
	case dasm::OP_SHR_L:
		{
			u32 const n = std::min<u32>(src_b(i) & 0x3f, 39);
			write_long(d, u64(long40(i.a) >> n));
		}
		break;
	case dasm::OP_SHRU:
		{
			u32 const n = src_b(i) & 0x3f;
			write(d, (n >= 32) ? 0 : (src_a(i) >> n));
		}
		break;
	case dasm::OP_SHRU_L:
		{
			u32 const n = src_b(i) & 0x3f;
			write_long(d, (n >= 40) ? 0 : (ulong40(i.a) >> n));
		}
		break;
	case dasm::OP_SSHL:
		{
			u32 const n = src_b(i) & 0x3f;
			s32 const v = s32(src_a(i));
			s64 const r = (n >= 32) ? (v ? ((v < 0) ? INT64_MIN : INT64_MAX) : 0) : (s64(v) << n);
			write(d, saturate32(r, sat));
		}
		break;
	case dasm::OP_ROTL:
		write(d, std::rotl(src_a(i), src_b(i) & 0x1f), 1);
		break;
	case dasm::OP_EXT: case dasm::OP_EXTU:
		{
			u32 csta, cstb;
			if (i.flags & dasm::F_B_CST)
			{
				csta = i.cst;
				cstb = i.cst2;
			}
			else
			{
				csta = BIT(m_core->r[i.b], 5, 5);
				cstb = BIT(m_core->r[i.b], 0, 5);
			}
			u32 const v = m_core->r[i.a] << csta;
			write(d, (i.op == dasm::OP_EXT) ? u32(s32(v) >> cstb) : (v >> cstb));
		}
		break;
	case dasm::OP_SET: case dasm::OP_CLR:
		{
			u32 csta, cstb;
			if (i.flags & dasm::F_B_CST)
			{
				csta = i.cst;
				cstb = i.cst2;
			}
			else
			{
				csta = BIT(m_core->r[i.b], 5, 5);
				cstb = BIT(m_core->r[i.b], 0, 5);
			}
			u32 mask = 0;
			if (cstb >= csta)
				mask = make_bitmask<u32>(cstb - csta + 1) << csta;
			write(d, (i.op == dasm::OP_SET) ? (m_core->r[i.a] | mask) : (m_core->r[i.a] & ~mask));
		}
		break;

	// packed data
	case dasm::OP_ADD2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return x + y; })); break;
	case dasm::OP_SUB2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return x - y; })); break;
	case dasm::OP_ADD4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return x + y; })); break;
	case dasm::OP_SUB4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return x - y; })); break;
	case dasm::OP_MAX2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(std::max<s32>(s16(x), s16(y))); })); break;
	case dasm::OP_MIN2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(std::min<s32>(s16(x), s16(y))); })); break;
	case dasm::OP_MAXU4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return std::max(x, y); })); break;
	case dasm::OP_MINU4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return std::min(x, y); })); break;
	case dasm::OP_SADD2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(sat16(s16(x) + s16(y))); })); break;
	case dasm::OP_SADDU4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return std::min<u32>(x + y, 0xff); })); break;
	case dasm::OP_SADDUS2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(std::clamp<s32>(s32(x) + s16(y), 0, 0xffff)); })); break;
	case dasm::OP_SSUB2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(sat16(s16(x) - s16(y))); })); break;
	case dasm::OP_SUBABS4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return (x > y) ? (x - y) : (y - x); })); break;
	case dasm::OP_AVG2: write(d, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32((s32(s16(x)) + s16(y) + 1) >> 1); }), 1); break;
	case dasm::OP_AVGU4: write(d, lanes8(src_a(i), src_b(i), [] (u32 x, u32 y) { return (x + y + 1) >> 1; }), 1); break;
	case dasm::OP_SHR2:
		{
			u32 const n = std::min<u32>(src_b(i) & 0x1f, 15);
			write(d, lanes16(src_a(i), 0, [n] (u32 x, u32) { return u32(s32(s16(x)) >> n); }));
		}
		break;
	case dasm::OP_SHRU2:
		{
			u32 const n = src_b(i) & 0x1f;
			write(d, lanes16(src_a(i), 0, [n] (u32 x, u32) { return (n >= 16) ? 0 : (x >> n); }));
		}
		break;
	case dasm::OP_CMPEQ2:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d, ((lo16(a) == lo16(b)) ? 1 : 0) | ((hi16(a) == hi16(b)) ? 2 : 0));
		}
		break;
	case dasm::OP_CMPGT2:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d, ((slo16(a) > slo16(b)) ? 1 : 0) | ((shi16(a) > shi16(b)) ? 2 : 0));
		}
		break;
	case dasm::OP_CMPEQ4: case dasm::OP_CMPGTU4:
		{
			u32 const a = src_a(i), b = src_b(i);
			u32 r = 0;
			for (u32 n = 0; n < 4; n++)
			{
				u32 const x = (a >> (n * 8)) & 0xff, y = (b >> (n * 8)) & 0xff;
				if ((i.op == dasm::OP_CMPEQ4) ? (x == y) : (x > y))
					r |= 1 << n;
			}
			write(d, r);
		}
		break;
	case dasm::OP_PACK2: write(d, (lo16(src_a(i)) << 16) | lo16(src_b(i))); break;
	case dasm::OP_PACKH2: write(d, (hi16(src_a(i)) << 16) | hi16(src_b(i))); break;
	case dasm::OP_PACKHL2: write(d, (hi16(src_a(i)) << 16) | lo16(src_b(i))); break;
	case dasm::OP_PACKLH2: write(d, (lo16(src_a(i)) << 16) | hi16(src_b(i))); break;
	case dasm::OP_PACKL4:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d, (BIT(a, 16, 8) << 24) | (BIT(a, 0, 8) << 16) | (BIT(b, 16, 8) << 8) | BIT(b, 0, 8));
		}
		break;
	case dasm::OP_PACKH4:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d, (BIT(a, 24, 8) << 24) | (BIT(a, 8, 8) << 16) | (BIT(b, 24, 8) << 8) | BIT(b, 8, 8));
		}
		break;
	case dasm::OP_SPACK2:
		write(d, (u32(sat16(s32(src_a(i))) & 0xffff) << 16) | (u32(sat16(s32(src_b(i)))) & 0xffff));
		break;
	case dasm::OP_SPACKU4:
		{
			u32 const a = src_a(i), b = src_b(i);
			auto const u8sat = [] (s32 v) -> u32 { return std::clamp<s32>(v, 0, 0xff); };
			write(d, (u8sat(shi16(a)) << 24) | (u8sat(slo16(a)) << 16) | (u8sat(shi16(b)) << 8) | u8sat(slo16(b)));
		}
		break;
	case dasm::OP_SWAP4:
		{
			u32 const v = m_core->r[i.b];
			write(d, ((v & 0x00ff'00ff) << 8) | ((v >> 8) & 0x00ff'00ff));
		}
		break;
	case dasm::OP_UNPKLU4:
		{
			u32 const v = m_core->r[i.b];
			write(d, (BIT(v, 8, 8) << 16) | BIT(v, 0, 8));
		}
		break;
	case dasm::OP_UNPKHU4:
		{
			u32 const v = m_core->r[i.b];
			write(d, (BIT(v, 24, 8) << 16) | BIT(v, 16, 8));
		}
		break;
	case dasm::OP_ABS2:
		write(d, lanes16(m_core->r[i.b], 0, [] (u32 x, u32) { s32 const v = s16(x); return u32((v == -0x8000) ? 0x7fff : std::abs(v)); }));
		break;
	case dasm::OP_SHLMB: write(d, (src_b(i) << 8) | (src_a(i) >> 24)); break;
	case dasm::OP_SHRMB: write(d, (src_b(i) >> 8) | (src_a(i) << 24)); break;
	case dasm::OP_BITC4:
		{
			u32 const v = m_core->r[i.b];
			u32 r = 0;
			for (u32 n = 0; n < 4; n++)
				r |= u32(std::popcount((v >> (n * 8)) & 0xff)) << (n * 8);
			write(d, r, 1);
		}
		break;
	case dasm::OP_BITR:
		{
			u32 const v = m_core->r[i.b];
			u32 r = 0;
			for (u32 n = 0; n < 32; n++)
				r |= BIT(v, n) << (31 - n);
			write(d, r, 1);
		}
		break;
	case dasm::OP_SHFL:
		{
			u32 const v = m_core->r[i.b];
			u32 r = 0;
			for (u32 n = 0; n < 16; n++)
				r |= (BIT(v, n) << (n * 2)) | (BIT(v, n + 16) << (n * 2 + 1));
			write(d, r, 1);
		}
		break;
	case dasm::OP_DEAL:
		{
			u32 const v = m_core->r[i.b];
			u32 r = 0;
			for (u32 n = 0; n < 16; n++)
				r |= (BIT(v, n * 2) << n) | (BIT(v, n * 2 + 1) << (n + 16));
			write(d, r, 1);
		}
		break;
	case dasm::OP_SHFL3:
		{
			u32 const a = src_a(i), b = src_b(i);
			u64 r = 0;
			for (u32 n = 0; n < 16; n++)
				r |= u64(BIT(b, n) | (BIT(a, n) << 1) | (BIT(a, n + 16) << 2)) << (n * 3);
			write_pair(d, r);
		}
		break;
	case dasm::OP_XPND2:
		write(d, (BIT(m_core->r[i.b], 1) ? 0xffff'0000 : 0) | (BIT(m_core->r[i.b], 0) ? 0x0000'ffff : 0), 1);
		break;
	case dasm::OP_XPND4:
		{
			u32 r = 0;
			for (u32 n = 0; n < 4; n++)
			{
				if (BIT(m_core->r[i.b], n))
					r |= 0xffU << (n * 8);
			}
			write(d, r, 1);
		}
		break;
	case dasm::OP_ADDSUB:
		write(d | 1, src_a(i) + src_b(i));
		write(d & ~1U, src_a(i) - src_b(i));
		break;
	case dasm::OP_ADDSUB2:
		write(d | 1, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return x + y; }));
		write(d & ~1U, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return x - y; }));
		break;
	case dasm::OP_SADDSUB:
		write(d | 1, saturate32(s64(s32(src_a(i))) + s32(src_b(i)), sat));
		write(d & ~1U, saturate32(s64(s32(src_a(i))) - s32(src_b(i)), sat));
		break;
	case dasm::OP_SADDSUB2: // doesn't set SAT
		write(d | 1, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(sat16(s16(x) + s16(y))); }));
		write(d & ~1U, lanes16(src_a(i), src_b(i), [] (u32 x, u32 y) { return u32(sat16(s16(x) - s16(y))); }));
		break;
	case dasm::OP_DPACK2:
		write(d | 1, (hi16(src_a(i)) << 16) | hi16(src_b(i)));
		write(d & ~1U, (lo16(src_a(i)) << 16) | lo16(src_b(i)));
		break;
	case dasm::OP_DPACKX2:
		write(d | 1, (lo16(src_b(i)) << 16) | hi16(src_a(i)));
		write(d & ~1U, (lo16(src_a(i)) << 16) | hi16(src_b(i)));
		break;
	case dasm::OP_RPACK2:
		{
			u32 const a = saturate32(s64(s32(src_a(i))) << 1, sat);
			u32 const b = saturate32(s64(s32(src_b(i))) << 1, sat);
			write(d, (hi16(a) << 16) | hi16(b));
		}
		break;

	// multiplies
	case dasm::OP_MPY: write(d, slo16(src_a(i)) * slo16(src_b(i)), 1); break;
	case dasm::OP_MPYU: write(d, lo16(src_a(i)) * lo16(src_b(i)), 1); break;
	case dasm::OP_MPYUS: write(d, s32(lo16(src_a(i))) * slo16(src_b(i)), 1); break;
	case dasm::OP_MPYSU: write(d, slo16(src_a(i)) * s32(lo16(src_b(i))), 1); break;
	case dasm::OP_MPYH: write(d, shi16(src_a(i)) * shi16(src_b(i)), 1); break;
	case dasm::OP_MPYHU: write(d, hi16(src_a(i)) * hi16(src_b(i)), 1); break;
	case dasm::OP_MPYHUS: write(d, s32(hi16(src_a(i))) * shi16(src_b(i)), 1); break;
	case dasm::OP_MPYHSU: write(d, shi16(src_a(i)) * s32(hi16(src_b(i))), 1); break;
	case dasm::OP_MPYHL: write(d, shi16(src_a(i)) * slo16(src_b(i)), 1); break;
	case dasm::OP_MPYHLU: write(d, hi16(src_a(i)) * lo16(src_b(i)), 1); break;
	case dasm::OP_MPYHSLU: write(d, shi16(src_a(i)) * s32(lo16(src_b(i))), 1); break;
	case dasm::OP_MPYHULS: write(d, s32(hi16(src_a(i))) * slo16(src_b(i)), 1); break;
	case dasm::OP_MPYLH: write(d, slo16(src_a(i)) * shi16(src_b(i)), 1); break;
	case dasm::OP_MPYLHU: write(d, lo16(src_a(i)) * hi16(src_b(i)), 1); break;
	case dasm::OP_MPYLSHU: write(d, slo16(src_a(i)) * s32(hi16(src_b(i))), 1); break;
	case dasm::OP_MPYLUHS: write(d, s32(lo16(src_a(i))) * shi16(src_b(i)), 1); break;
	case dasm::OP_SMPY: case dasm::OP_SMPYH: case dasm::OP_SMPYHL: case dasm::OP_SMPYLH:
		{
			u32 const a = src_a(i), b = src_b(i);
			s32 x, y;
			switch (i.op)
			{
			case dasm::OP_SMPY: x = slo16(a); y = slo16(b); break;
			case dasm::OP_SMPYH: x = shi16(a); y = shi16(b); break;
			case dasm::OP_SMPYHL: x = shi16(a); y = slo16(b); break;
			default: x = slo16(a); y = shi16(b); break;
			}
			s32 r = (x * y) << 1;
			if (r == s32(0x8000'0000))
			{
				r = 0x7fff'ffff;
				sat = true;
			}
			write(d, r, 1);
		}
		break;
	case dasm::OP_MPYI: write(d, src_a(i) * src_b(i), 8); break;
	case dasm::OP_MPYID: write_dp(d, u64(s64(s32(src_a(i))) * s32(src_b(i))), 9); break;
	case dasm::OP_MPY32: write(d, src_a(i) * src_b(i), 3); break;
	case dasm::OP_MPY32_64: write_pair(d, u64(s64(s32(src_a(i))) * s32(src_b(i))), 3); break;
	case dasm::OP_MPY32U: write_pair(d, u64(src_a(i)) * src_b(i), 3); break;
	case dasm::OP_MPY32US: write_pair(d, u64(s64(src_a(i)) * s32(src_b(i))), 3); break;
	case dasm::OP_MPY32SU: write_pair(d, u64(s64(s32(src_a(i))) * s64(src_b(i))), 3); break;
	case dasm::OP_MPYLI: write_pair(d, u64(s64(slo16(src_a(i))) * s32(src_b(i))), 3); break;
	case dasm::OP_MPYHI: write_pair(d, u64(s64(shi16(src_a(i))) * s32(src_b(i))), 3); break;
	case dasm::OP_MPYLIR: write(d, u32((s64(slo16(src_a(i))) * s32(src_b(i)) + 0x4000) >> 15), 3); break;
	case dasm::OP_MPYHIR: write(d, u32((s64(shi16(src_a(i))) * s32(src_b(i)) + 0x4000) >> 15), 3); break;
	case dasm::OP_SMPY32:
		{
			s32 const a = src_a(i), b = src_b(i);
			if ((a == s32(0x8000'0000)) && (b == s32(0x8000'0000)))
			{
				write(d, 0x7fff'ffff, 3);
				sat = true;
			}
			else
			{
				write(d, u32((s64(a) * b) >> 31), 3);
			}
		}
		break;
	case dasm::OP_MPY2:
		write_pair(d, (u64(u32(shi16(src_a(i)) * shi16(src_b(i)))) << 32) | u32(slo16(src_a(i)) * slo16(src_b(i))), 3);
		break;
	case dasm::OP_SMPY2:
		write(d | 1, saturate32(s64(shi16(src_a(i)) * shi16(src_b(i))) << 1, sat), 3);
		write(d & ~1U, saturate32(s64(slo16(src_a(i)) * slo16(src_b(i))) << 1, sat), 3);
		break;
	case dasm::OP_MPY2IR:
		write(d | 1, saturate32((s64(shi16(src_a(i))) * s32(src_b(i)) + 0x4000) >> 15, sat), 3);
		write(d & ~1U, saturate32((s64(slo16(src_a(i))) * s32(src_b(i)) + 0x4000) >> 15, sat), 3);
		break;
	case dasm::OP_CMPY: case dasm::OP_CMPYR: case dasm::OP_CMPYR1:
		{
			// the upper halfwords are the real parts
			u32 const a = src_a(i), b = src_b(i);
			s64 const re = s64(shi16(a) * shi16(b)) - (slo16(a) * slo16(b));
			s64 const im = s64(shi16(a) * slo16(b)) + (slo16(a) * shi16(b));
			if (i.op == dasm::OP_CMPY)
			{
				write(d | 1, saturate32(re, sat), 3);
				write(d & ~1U, saturate32(im, sat), 3);
			}
			else
			{
				u32 const shift = (i.op == dasm::OP_CMPYR1) ? 1 : 0;
				write(d, (round_hi16(re << shift, sat) << 16) | round_hi16(im << shift, sat), 3);
			}
		}
		break;
	case dasm::OP_MPYU4: case dasm::OP_MPYSU4:
		{
			u32 const a = src_a(i), b = src_b(i);
			u32 p[4];
			for (u32 n = 0; n < 4; n++)
			{
				s32 const x = (i.op == dasm::OP_MPYSU4) ? s32(s8(a >> (n * 8))) : s32((a >> (n * 8)) & 0xff);
				p[n] = u32(x * s32((b >> (n * 8)) & 0xff)) & 0xffff;
			}
			write_pair(d, (u64((p[3] << 16) | p[2]) << 32) | ((p[1] << 16) | p[0]), 3);
		}
		break;
	case dasm::OP_DOTP2: write(d, u32(shi16(src_a(i)) * shi16(src_b(i))) + u32(slo16(src_a(i)) * slo16(src_b(i))), 3); break;
	case dasm::OP_DOTP2_LL: write_pair(d, u64(s64(shi16(src_a(i)) * shi16(src_b(i))) + s64(slo16(src_a(i)) * slo16(src_b(i)))), 3); break;
	case dasm::OP_DOTPN2: write(d, shi16(src_a(i)) * shi16(src_b(i)) - slo16(src_a(i)) * slo16(src_b(i)), 3); break;
	case dasm::OP_DOTPRSU2:
		write(d, u32((s64(shi16(src_a(i))) * hi16(src_b(i)) + s64(slo16(src_a(i))) * lo16(src_b(i)) + 0x8000) >> 16), 3);
		break;
	case dasm::OP_DOTPNRSU2:
		write(d, u32((s64(shi16(src_a(i))) * hi16(src_b(i)) - s64(slo16(src_a(i))) * lo16(src_b(i)) + 0x8000) >> 16), 3);
		break;
	case dasm::OP_DOTPU4: case dasm::OP_DOTPSU4:
		{
			u32 const a = src_a(i), b = src_b(i);
			s32 r = 0;
			for (u32 n = 0; n < 4; n++)
			{
				s32 const x = (i.op == dasm::OP_DOTPSU4) ? s32(s8(a >> (n * 8))) : s32((a >> (n * 8)) & 0xff);
				r += x * s32((b >> (n * 8)) & 0xff);
			}
			write(d, r, 3);
		}
		break;
	case dasm::OP_DDOTP4:
		{
			u32 const a = src_a(i), b = src_b(i);
			write(d | 1, shi16(a) * s8(b >> 24) + slo16(a) * s8(b >> 16), 3);
			write(d & ~1U, shi16(a) * s8(b >> 8) + slo16(a) * s8(b), 3);
		}
		break;
	case dasm::OP_DDOTPH2: case dasm::OP_DDOTPH2R:
	case dasm::OP_DDOTPL2: case dasm::OP_DDOTPL2R:
		{
			// two of the three overlapping words in the source pair
			u64 const a = pair(i.a);
			u32 const b = src_b(i);
			u32 const low = ((i.op == dasm::OP_DDOTPH2) || (i.op == dasm::OP_DDOTPH2R)) ? 16 : 0;
			s64 const odd = dot2(u32(a >> (low + 16)), b);
			s64 const even = dot2(u32(a >> low), b);
			if ((i.op == dasm::OP_DDOTPH2) || (i.op == dasm::OP_DDOTPL2))
			{
				write(d | 1, saturate32(odd, sat), 3);
				write(d & ~1U, saturate32(even, sat), 3);
			}
			else
			{
				write(d, (round_hi16(odd, sat) << 16) | round_hi16(even, sat), 3);
			}
		}
		break;
	case dasm::OP_GMPY:
		write(d, gf_multiply(src_a(i), src_b(i), 8, 9, 31, (i.unit == dasm::UNIT_M2) ? m_core->gplyb : m_core->gplya), 3);
		break;
	case dasm::OP_XORMPY:
		write(d, gf_multiply(src_a(i), src_b(i), 8, 9, 31, 0), 3);
		break;
	case dasm::OP_GMPY4:
		{
			// elements of fields smaller than GF(256) are left-justified, and so is the polynomial
			u32 const bits = BIT(m_core->gfpgfr, 24, 3) + 1;
			u32 const poly = BIT(m_core->gfpgfr, 0, 8);
			write(d, lanes8(src_a(i), src_b(i), [bits, poly] (u32 x, u32 y) { return gf_multiply(x, y, 7, bits, 7, poly); }), 3);
		}
		break;
	case dasm::OP_SSHVL: case dasm::OP_SSHVR:
		{
			s32 n = std::clamp<s32>(s32(src_a(i)), -31, 31);
			if (i.op == dasm::OP_SSHVR)
				n = -n;
			s32 const v = s32(src_b(i));
			s64 r;
			if (n >= 0)
				r = s64(v) << n;
			else
				r = s64(v) >> -n;
			write(d, saturate32(r, sat), 1);
		}
		break;

	// floating point
	case dasm::OP_ADDSP: write(d, sp_result(sp_in(src_a(i)) + sp_in(src_b(i))), 3); break;
	case dasm::OP_SUBSP: write(d, sp_result(sp_in(src_a(i)) - sp_in(src_b(i))), 3); break;
	case dasm::OP_MPYSP: write(d, sp_result(sp_in(src_a(i)) * sp_in(src_b(i))), 3); break;
	case dasm::OP_ADDDP: write_dp(d, dp_result(dp_in(late_pair(i.a, 0, 1)) + dp_in(late_pair(i.b, 0, 1))), 6); break;
	case dasm::OP_SUBDP: write_dp(d, dp_result(dp_in(late_pair(i.a, 0, 1)) - dp_in(late_pair(i.b, 0, 1))), 6); break;
	case dasm::OP_MPYDP:
		{
			u32 const a = i.a & ~1U, b = i.b & ~1U;
			u32 const w[8] = {
					late_read(a, 0), late_read(b, 0), late_read(a, 1), late_read(b | 1, 1),
					late_read(a | 1, 2), late_read(b, 2), late_read(a | 1, 3), late_read(b | 1, 3) };
			write_dp(d, mpydp(w), 9);
		}
		break;
	case dasm::OP_MPYSPDP: write_dp(d, dp_result(double(sp_in(src_a(i))) * dp_in(late_pair(i.b, 0, 1))), 6); break;
	case dasm::OP_MPYSP2DP: write_dp(d, dp_result(double(sp_in(src_a(i))) * double(sp_in(src_b(i)))), 4); break;
	case dasm::OP_ABSSP: write(d, sp_result(std::fabs(sp_in(m_core->r[i.b])))); break;
	case dasm::OP_ABSDP: write_dp(d, dp_result(std::fabs(dp_in(pair(i.b)))), 1); break;
	case dasm::OP_CMPEQSP: write(d, sp_in(src_a(i)) == sp_in(src_b(i))); break;
	case dasm::OP_CMPGTSP: write(d, sp_in(src_a(i)) > sp_in(src_b(i))); break;
	case dasm::OP_CMPLTSP: write(d, sp_in(src_a(i)) < sp_in(src_b(i))); break;
	case dasm::OP_CMPEQDP: write(d, dp_in(late_pair(i.a, 0, 1)) == dp_in(late_pair(i.b, 0, 1)), 1); break;
	case dasm::OP_CMPGTDP: write(d, dp_in(late_pair(i.a, 0, 1)) > dp_in(late_pair(i.b, 0, 1)), 1); break;
	case dasm::OP_CMPLTDP: write(d, dp_in(late_pair(i.a, 0, 1)) < dp_in(late_pair(i.b, 0, 1)), 1); break;
	case dasm::OP_INTSP: write(d, sp_result(float(s32(m_core->r[i.b]))), 3); break;
	case dasm::OP_INTSPU: write(d, sp_result(float(m_core->r[i.b])), 3); break;
	case dasm::OP_INTDP: write_dp(d, dp_result(double(s32(m_core->r[i.b]))), 4); break;
	case dasm::OP_INTDPU: write_dp(d, dp_result(double(m_core->r[i.b])), 4); break;
	case dasm::OP_SPINT: write(d, float_to_int(sp_in(m_core->r[i.b]), false), 3); break;
	case dasm::OP_SPTRUNC: write(d, float_to_int(sp_in(m_core->r[i.b]), true), 3); break;
	case dasm::OP_DPINT: write(d, float_to_int(dp_in(pair(i.b)), false), 3); break;
	case dasm::OP_DPTRUNC: write(d, float_to_int(dp_in(pair(i.b)), true), 3); break;
	case dasm::OP_DPSP: write(d, sp_result(float(dp_in(pair(i.b)))), 3); break;
	case dasm::OP_SPDP: write_dp(d, dp_result(double(sp_in(m_core->r[i.b]))), 1); break;
	case dasm::OP_RCPSP: case dasm::OP_RSQRSP:
		{
			float const x = sp_in(m_core->r[i.b]);
			float const r = (i.op == dasm::OP_RCPSP) ? (1.0f / x) : (1.0f / std::sqrt(x));
			u32 v = sp_result(r);
			if ((v & 0x7f80'0000) != 0x7f80'0000)
				v &= 0xffff'8000; // the mantissa is accurate to 8 bits
			write(d, v);
		}
		break;
	case dasm::OP_RCPDP: case dasm::OP_RSQRDP:
		{
			double const x = dp_in(pair(i.b));
			double const r = (i.op == dasm::OP_RCPDP) ? (1.0 / x) : (1.0 / std::sqrt(x));
			u64 v = dp_result(r);
			if ((v & 0x7ff0'0000'0000'0000U) != 0x7ff0'0000'0000'0000U)
				v &= 0xffff'f000'0000'0000U;
			write_dp(d, v, 1);
		}
		break;

	// loads and stores
	case dasm::OP_LDB: case dasm::OP_LDBU:
	case dasm::OP_LDH: case dasm::OP_LDHU:
	case dasm::OP_LDW: case dasm::OP_LDNW:
	case dasm::OP_LDDW: case dasm::OP_LDNDW:
		{
			u32 const shift =
					((i.op == dasm::OP_LDB) || (i.op == dasm::OP_LDBU)) ? 0 :
					((i.op == dasm::OP_LDH) || (i.op == dasm::OP_LDHU)) ? 1 :
					((i.op == dasm::OP_LDDW) || (i.op == dasm::OP_LDNDW)) ? 3 : 2;
			u32 const addr = address(i, shift);
			u64 const v = load(i, addr);
			if (shift == 3)
				write_pair(d, v, 4);
			else
				write(d, u32(v), 4);
			if (i.flags & dasm::F_PROT)
				m_ep_nops = std::max<u32>(m_ep_nops, 4);
		}
		break;
	case dasm::OP_STB: case dasm::OP_STH:
	case dasm::OP_STW: case dasm::OP_STNW:
	case dasm::OP_STDW: case dasm::OP_STNDW:
		{
			u32 const shift =
					(i.op == dasm::OP_STB) ? 0 :
					(i.op == dasm::OP_STH) ? 1 :
					((i.op == dasm::OP_STDW) || (i.op == dasm::OP_STNDW)) ? 3 : 2;
			u32 const addr = address(i, shift);
			if (m_store_count < std::size(m_stores))
			{
				store &s = m_stores[m_store_count++];
				s.address = addr;
				s.size = 1 << shift;
				s.unaligned = (i.op == dasm::OP_STNW) || (i.op == dasm::OP_STNDW);
				s.data = (shift == 3) ? pair(d) : m_core->r[d];
			}
		}
		break;

	default:
		logerror("unimplemented %s at %08x\n", dasm::mnemonic(i.op), m_core->pc);
		break;
	}

	if (sat)
		set_sat();
}
