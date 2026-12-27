// license:BSD-3-Clause
// copyright-holders:Aaron Giles, R. Belmont
/***************************************************************************

    ppcdrc.cpp

    Universal machine language-based PowerPC emulator.

****************************************************************************

    Future improvements/changes:

    * crxor a,a,a / creqv a,a,a / cror a,a,a

***************************************************************************/

#include "emu.h"
#include "ppc.h"

#include "ppccom.h"
#include "ppcfe.h"

#include "cpu/drcuml.h"
#include "cpu/drcumlsh.h"

#include "util/endianness.h"
#include "util/vecstream.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <locale>



/***************************************************************************
    CONSTANTS
***************************************************************************/

// map variables
#define MAPVAR_PC                       M0
#define MAPVAR_CYCLES                   M1
#define MAPVAR_DSISR                    M2

// mode bits
#define MODE_LITTLE_ENDIAN              0x01
#define MODE_DATA_TRANSLATION           0x02        // OEA
#define MODE_PROTECTION                 0x02        // 4XX
#define MODE_USER                       0x04

// Mask for the actual part of a vTLB entry that needs to cause a recompile
#define VTLB_MAPPING_MASK               (~vtlb_entry(POWERPC_MIN_PAGE_MASK) | FLAG_VALID)   // physical page and valid bit only; the 603 tag bits above FLAGS_MASK may change without remapping

// exit codes
#define EXECUTE_OUT_OF_CYCLES           0
#define EXECUTE_MISSING_CODE            1
#define EXECUTE_UNMAPPED_CODE           2
#define EXECUTE_RESET_CACHE             3



/***************************************************************************
    MACROS
***************************************************************************/

#define R32(reg)                m_regmap[reg]
#define R32Z(reg)               (((reg) == 0) ? uml::parameter(0) : m_regmap[reg])
#define F64(reg)                m_fdregmap[reg]
#define CR32(reg)               uml::mem(&m_core->cr[reg])
#define FPSCR32                 uml::mem(&m_core->fpscr)
#define MSR32                   uml::mem(&m_core->msr)
#define XERSO32                 uml::mem(&m_core->xerso)
#define SR32(reg)               uml::mem(&m_core->sr[reg])
#define SPR32(reg)              uml::mem(&m_core->spr[reg])

#define CRMASK(reg)             (0xf0000000 >> ((reg) * 4))

/* DSISR values for various addressing types */
#define DSISR_IMM(op)   ((0) |                                      /* bits 15-16: cleared */           \
							((((op) >> (31- 5)) & 0x01) << (31-17)) |   /* bit  17:    opcode bit 5 */      \
							((((op) >> (31- 4)) & 0x0f) << (31-21)) |   /* bits 18-21: opcode bits 1-4 */   \
							((((op) >> (31-10)) & 0x1f) << (31-26)) |   /* bits 22-26: opcode bits 6-10 */  \
							(0))                                        /* bits 27-31: undefined */

#define DSISR_IMMU(op)  ((0) |                                      /* bits 15-16: cleared */           \
							((((op) >> (31- 5)) & 0x01) << (31-17)) |   /* bit  17:    opcode bit 5 */      \
							((((op) >> (31- 4)) & 0x0f) << (31-21)) |   /* bits 18-21: opcode bits 1-4 */   \
							((((op) >> (31-10)) & 0x1f) << (31-26)) |   /* bits 22-26: opcode bits 6-10 */  \
							((((op) >> (31-15)) & 0x1f) << (31-31)))    /* bits 27-31: opcode bits 11-15 */

#define DSISR_IDX(op)   (((((op) >> (31-30)) & 0x03) << (31-16)) |  /* bits 15-16: opcode bits 29-30 */ \
							((((op) >> (31-25)) & 0x01) << (31-17)) |   /* bit  17:    opcode bit 25 */     \
							((((op) >> (31-24)) & 0x0f) << (31-21)) |   /* bits 18-21: opcode bits 21-24 */ \
							((((op) >> (31-10)) & 0x1f) << (31-26)) |   /* bits 22-26: opcode bits 6-10 */  \
							(0))                                        /* bits 27-31: undefined */

#define DSISR_IDXU(op)  (((((op) >> (31-30)) & 0x03) << (31-16)) |  /* bits 15-16: opcode bits 29-30 */ \
							((((op) >> (31-25)) & 0x01) << (31-17)) |   /* bit  17:    opcode bit 25 */     \
							((((op) >> (31-24)) & 0x0f) << (31-21)) |   /* bits 18-21: opcode bits 21-24 */ \
							((((op) >> (31-10)) & 0x1f) << (31-26)) |   /* bits 22-26: opcode bits 6-10 */  \
							((((op) >> (31-15)) & 0x1f) << (31-31)))    /* bits 27-31: opcode bits 11-15 */



/***************************************************************************
    INLINE FUNCTIONS
***************************************************************************/

/*-------------------------------------------------
    alloc_handle - allocate a handle if not
    already allocated
-------------------------------------------------*/

inline void ppc_device::alloc_handle(uml::code_handle **handleptr, const char *name)
{
	if (*handleptr == nullptr)
		*handleptr = m_drcuml.handle_alloc(name);
}


/*-------------------------------------------------
    load_fast_iregs - load any fast integer
    registers
-------------------------------------------------*/

inline void ppc_device::load_fast_iregs(drcuml_block &block)
{
	int regnum;

	for (regnum = 0; regnum < std::size(m_regmap); regnum++)
	{
		if (m_regmap[regnum].is_int_register())
		{
			UML_MOV(block, ireg(m_regmap[regnum].ireg() - REG_I0), mem(&m_core->r[regnum]));
		}
	}
}


/*-------------------------------------------------
    save_fast_iregs - save any fast integer
    registers
-------------------------------------------------*/

void ppc_device::save_fast_iregs(drcuml_block &block)
{
	int regnum;

	for (regnum = 0; regnum < std::size(m_regmap); regnum++)
	{
		if (m_regmap[regnum].is_int_register())
		{
			UML_MOV(block, mem(&m_core->r[regnum]), ireg(m_regmap[regnum].ireg() - REG_I0));
		}
	}
}


inline void ppc_device::load_fast_fregs(drcuml_block &block)
{
	for (int regnum = 0; regnum < std::size(m_fdregmap); regnum++)
	{
		if (m_fdregmap[regnum].is_float_register())
		{
			UML_FDMOV(block, freg(m_fdregmap[regnum].freg() - REG_F0), mem(&m_core->f[regnum]));
		}
	}
}

void ppc_device::save_fast_fregs(drcuml_block &block)
{
	for (int regnum = 0; regnum < std::size(m_fdregmap); regnum++)
	{
		if (m_fdregmap[regnum].is_float_register())
		{
			UML_FDMOV(block, mem(&m_core->f[regnum]), freg(m_fdregmap[regnum].freg() - REG_F0));
		}
	}
}

/*-------------------------------------------------
    compute_rlw_mask - compute the 32-bit mask
    for an rlw* instruction
-------------------------------------------------*/

inline uint32_t ppc_device::compute_rlw_mask(uint8_t mb, uint8_t me)
{
	if (mb <= me)
		return (0xffffffff >> mb) & (0xffffffff << (31 - me));
	else
		return (0xffffffff >> mb) | (0xffffffff << (31 - me));
}


/*-------------------------------------------------
    compute_crf_mask - compute the 32-bit mask
    for a mtcrf/mfcrf instruction
-------------------------------------------------*/

inline uint32_t ppc_device::compute_crf_mask(uint8_t crm)
{
	uint32_t mask = 0;
	if (crm & 0x80) mask |= 0xf0000000;
	if (crm & 0x40) mask |= 0x0f000000;
	if (crm & 0x20) mask |= 0x00f00000;
	if (crm & 0x10) mask |= 0x000f0000;
	if (crm & 0x08) mask |= 0x0000f000;
	if (crm & 0x04) mask |= 0x00000f00;
	if (crm & 0x02) mask |= 0x000000f0;
	if (crm & 0x01) mask |= 0x0000000f;
	return mask;
}


/*-------------------------------------------------
    compute_spr - compute the SPR index from the
    SPR field of an opcode
-------------------------------------------------*/

inline uint32_t ppc_device::compute_spr(uint32_t spr)
{
	return ((spr >> 5) | (spr << 5)) & 0x3ff;
}



/***************************************************************************
    CORE CALLBACKS
***************************************************************************/

/*-------------------------------------------------
    ppcdrc_execute - execute the CPU for the
    specified number of cycles
-------------------------------------------------*/

void ppc_device::execute_run()
{
	int execute_result;

	// reset the cache if dirty
	if (m_cache_dirty)
		code_flush_cache();
	m_cache_dirty = false;

	// execute
	do
	{
		// run as much as we can
		execute_result = m_drcuml.execute(*m_entry);

		// if we need to recompile, do it
		if (execute_result == EXECUTE_MISSING_CODE)
			code_compile_block(m_core->mode, m_core->pc);
		else if (execute_result == EXECUTE_UNMAPPED_CODE)
			fatalerror("Attempted to execute unmapped code at PC=%08X\n", m_core->pc);
		else if (execute_result == EXECUTE_RESET_CACHE)
			code_flush_cache();

	} while (execute_result != EXECUTE_OUT_OF_CYCLES);
}


/*-------------------------------------------------
    ppcdrc_set_options - configure DRC options
-------------------------------------------------*/

void ppc_device::ppcdrc_set_options(uint32_t options)
{
	m_drcoptions = options;
}


/*-------------------------------------------------
    ppcdrc_add_fastram - add a new fastram
    region
-------------------------------------------------*/

void ppc_device::ppcdrc_add_fastram(offs_t start, offs_t end, uint8_t readonly, void *base)
{
	if (m_fastram_select < std::size(m_fastram))
	{
		m_fastram[m_fastram_select].start = start;
		m_fastram[m_fastram_select].end = end;
		m_fastram[m_fastram_select].readonly = readonly;
		m_fastram[m_fastram_select].base = base;
		m_fastram_select++;
	}
}


/*-------------------------------------------------
    ppcdrc_add_hotspot - add a new hotspot
-------------------------------------------------*/

void ppc_device::ppcdrc_add_hotspot(offs_t pc, uint32_t opcode, uint32_t cycles)
{
	if (m_hotspot_select < std::size(m_hotspot))
	{
		m_hotspot[m_hotspot_select].pc = pc;
		m_hotspot[m_hotspot_select].opcode = opcode;
		m_hotspot[m_hotspot_select].cycles = cycles;
		m_hotspot_select++;
	}
}



/***************************************************************************
    CACHE MANAGEMENT
***************************************************************************/

/*-------------------------------------------------
    code_flush_cache - flush the cache and
    regenerate static code
-------------------------------------------------*/

void ppc_device::code_flush_cache()
{
	// empty the transient cache contents
	m_drcuml.reset();

	// no compiled code remains, so forget which pages held it
	std::fill(m_codepage_bits.begin(), m_codepage_bits.end(), 0);
	m_core->m_codepage_any = false;
	m_code_snapshots.clear();
	std::fill(m_physpage_bits.begin(), m_physpage_bits.end(), 0);
	m_physpage_logical.clear();

	// the generated code is gone, so the reuse entries pointing to it can be flushed
	m_reuse_cache.clear();
	m_last_reuse = ~uint64_t(0);

	// also release the per-block translation checks
	for (ppc_entry_check *chk : m_entry_checks)
	{
		m_drcuml.cache_dealloc(chk, sizeof(*chk));
	}
	m_entry_checks.clear();
}


/*-------------------------------------------------
    signal_external_write - another bus master
    wrote this physical range
-------------------------------------------------*/

void ppc_device::signal_external_write(offs_t physical_address, u32 length)
{
	if (!length)
	{
		return;
	}

	// a write anywhere in the reservation granule cancels the reservation
	const offs_t last = physical_address + std::min<offs_t>(length - 1, ~physical_address);
	if (m_core->reserve && ((physical_address & m_reservation_mask) <= m_core->reserve_address) && ((last & m_reservation_mask) >= m_core->reserve_address))
	{
		m_core->reserve = 0;
	}

	// Physical pages are only tracked from the first report on, so drop everything
	// compiled before then.
	if (!m_track_physical_code)
	{
		m_track_physical_code = true;
		m_cache_dirty = true;
		return;
	}

	// recompile every block that was compiled from a written page
	for (uint32_t page = physical_address >> 12; page <= (last >> 12); page++)
	{
		if (BIT(m_physpage_bits[page >> 3], page & 7))
		{
			m_physpage_bits[page >> 3] &= ~(1 << (page & 7));
			const auto found = m_physpage_logical.find(page);
			if (found != m_physpage_logical.end())
			{
				for (const uint32_t logical : found->second)
				{
					m_drcuml.hash_invalidate_range(logical << 12, (logical << 12) | 0xfff);
				}
				m_physpage_logical.erase(found);
			}
		}
	}
}


/*-------------------------------------------------
    note_physical_code - record the physical pages
    a block was compiled from against every logical
    page it can be entered at
-------------------------------------------------*/

void ppc_device::note_physical_code(const opcode_desc *desclist)
{
	if (!m_track_physical_code)
	{
		return;
	}

	// the compile window can only span two pages
	static_assert((COMPILE_BACKWARDS_BYTES + COMPILE_FORWARDS_BYTES) <= 4096);
	uint32_t logical[2];
	uint32_t physical[2];
	uint32_t logcount = 0;
	uint32_t physcount = 0;
	for (const opcode_desc *desc = desclist; desc != nullptr; desc = desc->next())
	{
		if (desc->compiler_page_fault())
		{
			continue;
		}

		const uint32_t logpage = desc->pc >> 12;
		const uint32_t physpage = desc->physpc >> 12;
		if ((std::find(logical, logical + logcount, logpage) == (logical + logcount)) && (logcount < std::size(logical)))
		{
			logical[logcount++] = logpage;
		}
		if ((std::find(physical, physical + physcount, physpage) == (physical + physcount)) && (physcount < std::size(physical)))
		{
			physical[physcount++] = physpage;
		}
	}

	for (uint32_t p = 0; p < physcount; p++)
	{
		m_physpage_bits[physical[p] >> 3] |= 1 << (physical[p] & 7);
		std::vector<uint32_t> &pages = m_physpage_logical[physical[p]];
		for (uint32_t l = 0; l < logcount; l++)
		{
			if (std::find(pages.begin(), pages.end(), logical[l]) == pages.end())
			{
				pages.push_back(logical[l]);
			}
		}
	}
}


/*-------------------------------------------------
    note_sequence_pages - mark every effective
    page an instruction sequence was compiled
    from as holding compiled code
-------------------------------------------------*/

void ppc_device::note_sequence_pages(const opcode_desc *first, const opcode_desc *last)
{
	uint32_t lastpage = ~uint32_t(0);
	for (const opcode_desc *desc = first; ; desc = desc->next())
	{
		if ((desc->pc >> 12) != lastpage)
		{
			lastpage = desc->pc >> 12;
			note_code_page(lastpage);
		}
		if (desc == last)
			break;
	}
}


/*-------------------------------------------------
    reuse_entry_checks - re-verify the entry checks
    a block about to be reused was generated with,
    and put them in the same state as a fresh compile
-------------------------------------------------*/

bool ppc_device::reuse_entry_checks(uint32_t first, uint32_t count)
{
	if ((first + count) > m_entry_checks.size())
		return false;

	// A fresh compile stamps the current generation into the check unconditionally, so
	// it always passes at least once.  A reused block needs to have that updated so it
	// doesn't immediately cause a recompile.
	for (uint32_t i = 0; i < count; i++)
	{
		ppc_entry_check *const chk = m_entry_checks[first + i];
		offs_t addr = chk->pc;
		if ((ppccom_translate_address_internal(ppccom_fetch_intention(), false, addr) > 1) || (addr != chk->physpc))
			return false;

		chk->generation = m_core->m_translation_generation;
	}
	return true;
}


/*-------------------------------------------------
    code_compile_block - compile a block of the
    given mode at the specified pc
-------------------------------------------------*/

void ppc_device::code_compile_block(uint8_t mode, offs_t pc)
{
	compiler_state compiler = { 0 };
	const opcode_desc *seqhead, *seqlast;
	const opcode_desc *desclist;
	bool override = false;

	auto profile = g_profiler.start(PROFILER_DRC_COMPILE);

	// get a description of this sequence
	desclist = m_drcfe->describe_code(pc, (mode & MODE_LITTLE_ENDIAN) != 0);
	if (m_drcuml.logging() || m_drcuml.logging_native())
		log_opcode_desc(desclist, 0);

	// Do a signature over every word of the sequence, so the reuse check below is exact.
	// Also find the last descriptor.
	uint32_t seqsig = 0;
	const opcode_desc *desclast = nullptr;
	for (const opcode_desc *desc = desclist; desc != nullptr; desc = desc->next())
	{
		seqsig = (seqsig * 31u) ^ desc->opptr;
		desclast = desc;
	}

	const uint64_t reusekey = (uint64_t(mode) << 32) | pc;

	// A reused block has to make forward progress.  If the previous compile handed this
	// same block back and we are being asked for it again, it exited straight to the
	// nocode handler, so generate it for real rather than handing back the same code
	// forever.
	const uint64_t lastreuse = m_last_reuse;
	m_last_reuse = ~uint64_t(0);

	// If code was already generated for this (mode, pc) pair, from these exact words,
	// at this exact physical address, and the cache has not been flushed since, just
	// point the hash back at it to avoid the overhead of a recompile.
	if ((desclist != nullptr) && (reusekey != lastreuse))
	{
		auto const reuse = m_reuse_cache.find(reusekey);
		if ((reuse != m_reuse_cache.end())
				&& (reuse->second.sig == seqsig)
				&& (reuse->second.physpc == desclist->physpc)
				&& reuse_entry_checks(reuse->second.checkfirst, reuse->second.checkcount)
				&& m_drcuml.hash_set_codeptr(mode, pc, reuse->second.code))
		{
			// The reused code is the whole block generated for this window, so
			// mark the pages of every sequence in it as having valid code again,
			// as a fresh compile does
			note_sequence_pages(desclist, desclast);
			note_physical_code(desclist);

			// and snapshot them, so a later icache flash invalidate still
			// notices if any of this code is replaced
			snapshot_sequence_pages(desclist, desclast);
			m_codewrite_skip_page = ~uint32_t(0);
			m_last_reuse = reusekey;
			return;
		}
	}

	bool succeeded = false;
	size_t checkbase = 0;
	while (!succeeded)
	{
		try
		{
			// the entry checks this attempt generates start here
			checkbase = m_entry_checks.size();

			// start the block
			drcuml_block &block(m_drcuml.begin_block(4096));

			if (desclist != nullptr)
			{
				// remember which effective pages hold compiled code: icbi, the 601
				// write watch and ICFI only invalidate code on those pages, and
				// tlbie/tlbia only bump the translation generation for them
				note_sequence_pages(desclist, desclast);

				// and what those pages held, so an icache flash invalidate can tell
				// whether the code was replaced behind the DRC's back
				snapshot_sequence_pages(desclist, desclast);
			}

			// loop until we get through all instruction sequences
			for (seqhead = desclist; seqhead != nullptr; seqhead = seqlast->next())
			{
				const opcode_desc *curdesc;
				uint32_t nextpc;

				// add a code log entry
				if (m_drcuml.logging())
					block.append_comment("-------------------------");                         // comment

				// determine the last instruction in this sequence
				for (seqlast = seqhead; seqlast; seqlast = seqlast->next())
				{
					if (seqlast->end_sequence())
						break;
				}
				assert(seqlast != nullptr);

				// a page that could not be translated is not compiled into this block; leave it to the code compiled there
				if ((seqhead != desclist) && seqhead->compiler_page_fault())
				{
					UML_LABEL(block, seqhead->pc | 0x80000000);                                     // label   seqhead->pc | 0x80000000
					UML_HASHJMP(block, m_core->mode, seqhead->pc, *m_nocode);                       // hashjmp <mode>,seqhead->pc,nocode
					continue;
				}
				const bool unmapped_tail = (seqlast != desclist) && seqlast->compiler_page_fault();

				// if we don't have a hash for this mode/pc, or if we are overriding all, add one
				if (override || !m_drcuml.hash_exists(mode, seqhead->pc))
					UML_HASH(block, mode, seqhead->pc);                                             // hash    mode,pc

				// if we already have a hash, and this is the first sequence, assume that we
				// are recompiling due to being out of sync and allow future overrides
				else if (seqhead == desclist)
				{
					override = true;
					UML_HASH(block, mode, seqhead->pc);                                             // hash    mode,pc
				}

				// otherwise, redispatch to that fixed PC and skip the rest of the processing
				else
				{
					UML_LABEL(block, seqhead->pc | 0x80000000);                                     // label   seqhead->pc | 0x80000000
					UML_HASHJMP(block, m_core->mode, seqhead->pc, *m_nocode);
																									// hashjmp <mode>,seqhead->pc,nocode
					continue;
				}

				// validate that the mapping this code was compiled under still holds
				if ((m_cap & PPCCAP_OEA) && !(m_cap & PPCCAP_4XX))
				{
					generate_translation_check(block, &compiler, seqhead, mode);       // <translation check>
				}
				// validate this code block if we're not pointing into ROM
				if (m_program->get_write_ptr(seqhead->physpc) != nullptr)
				{
					// Triforce hack: with the instruction cache enabled, only icbi and
					// HID0[ICFI] invalidate compiled code
					if (m_drcoptions & PPCDRC_ICACHE_HACK)
					{
						const uml::code_label cached = compiler.labelnum++;
						UML_TEST(block, SPR32(SPR603_HID0), 0x8000);                                // test    [hid0],ICE
						UML_JMPc(block, COND_NZ, cached);                                           // jmp     cached,nz
						generate_checksum_block(block, &compiler, seqhead, seqlast);
						UML_LABEL(block, cached);                                                   // cached:
					}
					else
					{
						generate_checksum_block(block, &compiler, seqhead, seqlast);
					}
				}
				// label this instruction, if it may be jumped to locally
				if (seqhead->is_branch_target())
				{
					UML_LABEL(block, seqhead->pc | 0x80000000);                                     // label   seqhead->pc | 0x80000000
				}
				compiler.checked = fp_check::NONE;

				// iterate over instructions in the sequence and compile them
				for (curdesc = seqhead; curdesc != (unmapped_tail ? seqlast : seqlast->next()); curdesc = curdesc->next())
				{
					generate_sequence_instruction(block, &compiler, curdesc);                  // <instruction>
				}
				// if we need to return to the start, do it
				if (seqlast->return_to_start())
				{
					nextpc = pc;
				}
				// stop in front of a page that could not be translated
				else if (unmapped_tail)
				{
					nextpc = seqlast->pc;
				}
				// otherwise we just go to the next instruction
				else
				{
					nextpc = seqlast->pc + (seqlast->skipslots + 1) * 4;
				}
				// count off cycles and go there
				generate_update_cycles(block, &compiler, nextpc, true);                    // <subtract cycles>

				// if the last instruction can change modes, use a variable mode; otherwise, assume the same mode
				if (seqlast->can_change_modes())
				{
					UML_HASHJMP(block, mem(&m_core->mode), nextpc, *m_nocode);// hashjmp <mode>,nextpc,nocode
				}
				else if (seqlast->next() == nullptr || seqlast->next()->pc != nextpc)
				{
					UML_HASHJMP(block, m_core->mode, nextpc, *m_nocode);// hashjmp <mode>,nextpc,nocode
				}
			}

			// end the sequence
			block.end();
			succeeded = true;
		}
		catch (drcuml_block::abort_compilation &)
		{
			// flush the cache and try again
			code_flush_cache();
		}
	}

	// remember what was generated so an identical recompile can reuse it
	if (desclist != nullptr)
	{
		note_physical_code(desclist);

		auto const code = m_drcuml.hash_get_codeptr(mode, pc);
		if (code)
		{
			m_reuse_cache[reusekey] = reuse_entry{
					code, desclist->physpc, seqsig,
					uint32_t(checkbase), uint32_t(m_entry_checks.size() - checkbase) };
		}
	}

	// The 601 write watcher holds one page's code bit clear across exactly this
	// recompile, so clear it.
	m_codewrite_skip_page = ~uint32_t(0);
}



/***************************************************************************
    C FUNCTION CALLBACKS
***************************************************************************/

/*-------------------------------------------------
    cfunc_printf_exception - log any exceptions that
    aren't interrupts
-------------------------------------------------*/

static void cfunc_printf_exception(ppc_device &ppc)
{
	ppc.ppc_cfunc_printf_exception();
}

void ppc_device::ppc_cfunc_printf_exception()
{
	printf("Exception: type=%2d EPC=%08X MSR=%08X\n", m_core->param0, m_core->spr[SPROEA_SRR0], m_core->spr[SPROEA_SRR1]);
	ppc_cfunc_printf_probe();
}


/*-------------------------------------------------
    cfunc_printf_debug - generic printf for
    debugging
-------------------------------------------------*/

static void cfunc_printf_debug(ppc_device &ppc)
{
	ppc.ppc_cfunc_printf_debug();
}

void ppc_device::ppc_cfunc_printf_debug()
{
	printf(m_core->format, m_core->arg0, m_arg1);
}


/*-------------------------------------------------
    cfunc_printf_probe - print the current CPU
    state and return
-------------------------------------------------*/

static void cfunc_printf_probe(ppc_device &ppc)
{
	ppc.ppc_cfunc_printf_probe();
}

void ppc_device::ppc_cfunc_printf_probe()
{
	printf(" PC=%08X\n", m_core->pc);
	printf(" LR=%08X\n", m_core->spr[SPR_LR]);
	printf(" r0=%08X  r1=%08X  r2=%08X  r3=%08X\n",
		m_core->r[0], m_core->r[1], m_core->r[2], m_core->r[3]);
	printf(" r4=%08X  r5=%08X  r6=%08X  r7=%08X\n",
		m_core->r[4], m_core->r[5], m_core->r[6], m_core->r[7]);
	printf(" r8=%08X  r9=%08X r10=%08X r11=%08X\n",
		m_core->r[8], m_core->r[9], m_core->r[10], m_core->r[11]);
	printf("r12=%08X r13=%08X r14=%08X r15=%08X\n",
		m_core->r[12], m_core->r[13], m_core->r[14], m_core->r[15]);
	printf("r16=%08X r17=%08X r18=%08X r19=%08X\n",
		m_core->r[16], m_core->r[17], m_core->r[18], m_core->r[19]);
	printf("r20=%08X r21=%08X r22=%08X r23=%08X\n",
		m_core->r[20], m_core->r[21], m_core->r[22], m_core->r[23]);
	printf("r24=%08X r25=%08X r26=%08X r27=%08X\n",
		m_core->r[24], m_core->r[25], m_core->r[26], m_core->r[27]);
	printf("r28=%08X r29=%08X r30=%08X r31=%08X\n",
		m_core->r[28], m_core->r[29], m_core->r[30], m_core->r[31]);
}

/*-------------------------------------------------
    cfunc_unimplemented - handler for
    unimplemented opcdes
-------------------------------------------------*/

/*-------------------------------------------------
    is_floating_point_op - does this instruction
    need the floating point unit enabled?
-------------------------------------------------*/

static bool is_floating_point_op(uint32_t op)
{
	switch (op >> 26)
	{
		case 0x04:
			return G_XO(op) != 0x3f6; // DCBZ_L doesn't require MSR[FP]

		case 0x38:  case 0x39:  case 0x3c:  case 0x3d:  // Gekko paired singles
		case 0x30:  case 0x31:  case 0x32:  case 0x33:  // lfs, lfsu, lfd, lfdu
		case 0x34:  case 0x35:  case 0x36:  case 0x37:  // stfs, stfsu, stfd, stfdu
		case 0x3b:                                      // single precision arithmetic
		case 0x3f:                                      // double precision arithmetic, FPSCR
			return true;

		case 0x1f:
			switch ((op >> 1) & 0x3ff)
			{
				case 0x217: case 0x237:                 // lfsx, lfsux
				case 0x257: case 0x277:                 // lfdx, lfdux
				case 0x297: case 0x2b7:                 // stfsx, stfsux
				case 0x2d7: case 0x2f7:                 // stfdx, stfdux
				case 0x3d7:                             // stfiwx
					return true;
			}
			break;
	}
	return false;
}


static void cfunc_unimplemented(ppc_device &ppc)
{
	ppc.ppc_cfunc_unimplemented();
}

void ppc_device::ppc_cfunc_unimplemented()
{
	uint32_t opcode = m_core->arg0;
	fatalerror("PC=%08X: Unimplemented op %08X\n", m_core->pc, opcode);
}

static void cfunc_ppccom_mismatch(ppc_device &ppc)
{
	ppc.ppc_cfunc_ppccom_mismatch();
}

void ppc_device::ppc_cfunc_ppccom_mismatch()
{
//  printf("cfunc_ppccom_mismatch %08X\n", m_core->pc);
}

static void cfunc_ppccom_tlb_fill(ppc_device &ppc)
{
	ppc.ppccom_tlb_fill();
}

static void cfunc_ppccom_fcmp_vx(ppc_device &ppc)
{
	ppc.ppccom_fcmp_vx();
}

static void cfunc_ppccom_dcstore_callback(ppc_device &ppc)
{
	ppc.ppccom_dcstore_callback();
}

static void cfunc_ppccom_dcbz_check(ppc_device &ppc)
{
	ppc.ppccom_dcbz_check();
}

static void cfunc_ppccom_execute_tlbie(ppc_device &ppc)
{
	ppc.ppccom_execute_tlbie();
}

static void cfunc_ppccom_execute_tlbia(ppc_device &ppc)
{
	ppc.ppccom_execute_tlbia();
}

static void cfunc_ppccom_execute_tlbl(ppc_device &ppc)
{
	ppc.ppccom_execute_tlbl();
}

static void cfunc_ppccom_execute_mfspr(ppc_device &ppc)
{
	ppc.ppccom_execute_mfspr();
}

static void cfunc_ppccom_execute_mftb(ppc_device &ppc)
{
	ppc.ppccom_execute_mftb();
}

static void cfunc_ppccom_execute_mtspr(ppc_device &ppc)
{
	ppc.ppccom_execute_mtspr();
}

static void cfunc_ppccom_execute_mtsr(ppc_device &ppc)
{
	ppc.ppccom_execute_mtsr();
}

static void cfunc_ppccom_invalidate_codepage(ppc_device &ppc)
{
	ppc.ppccom_invalidate_codepage();
}

static void cfunc_ppccom_execute_icbi(ppc_device &ppc)
{
	ppc.ppccom_execute_icbi();
}

static void cfunc_ppc_check_translation(void *param)
{
	auto *chk = reinterpret_cast<ppc_device::ppc_entry_check *>(param);
	chk->ppc->ppc_check_translation(chk);
}

static void cfunc_ppccom_execute_mfdcr(ppc_device &ppc)
{
	ppc.ppccom_execute_mfdcr();
}

static void cfunc_ppccom_execute_mtdcr(ppc_device &ppc)
{
	ppc.ppccom_execute_mtdcr();
}

static void cfunc_ppccom_get_dsisr(ppc_device &ppc)
{
	ppc.ppccom_get_dsisr();
}

/***************************************************************************
    STATIC CODEGEN
***************************************************************************/

/*-------------------------------------------------
    static_generate_entry_point - generate a
    static entry point
-------------------------------------------------*/

void ppc_device::static_generate_entry_point()
{
	uml::code_label skip = 1;

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(32));

	// forward references
	alloc_handle(&m_nocode, "nocode");
	alloc_handle(&m_exception_norecover[EXCEPTION_EI], "exception_ei_norecover");

	alloc_handle(&m_entry, "entry");
	UML_HANDLE(block, *m_entry);                                                // handle  entry

	// reset the FPU mode
	generate_set_fmod(block);

	// load fast integer registers
	load_fast_iregs(block);                                                     // <load fastregs>
	load_fast_fregs(block);

	// check for interrupts
	UML_TEST(block, mem(&m_core->irq_pending), ~0);                             // test    [irq_pending],0
	UML_JMPc(block, COND_Z, skip);                                              // jmp     skip,Z
	UML_TEST(block, MSR32, MSR_EE);                                             // test    msr,MSR_EE
	UML_JMPc(block, COND_Z, skip);                                              // jmp     skip,Z
	UML_MOV(block, I0, mem(&m_core->pc));                                       // mov     i0,pc
	UML_MOV(block, I1, 0);                                                      // mov     i1,0
	UML_CALLH(block, *m_exception_norecover[EXCEPTION_EI]);                     // callh   exception_norecover
	UML_LABEL(block, skip);                                                     // skip:

	if (m_cap & PPCCAP_OEA)
	{
		// Keep the CPU asleep between slices until an enabled interrupt is taken.
		// The saved PC is already the instruction after the MTMSR that set POW.
		uml::code_label const awake = 2;
		UML_TEST(block, MSR32, MSROEA_POW);
		UML_JMPc(block, COND_Z, awake);
		UML_MOV(block, mem(&m_core->icount), 0);
		UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);
		UML_LABEL(block, awake);
	}

	if (m_drcoptions & PPCDRC_BUS_ERROR)
	{
		uml::code_label const running = 3;
		UML_LOAD(block, I0, &m_checkstop, 0, SIZE_BYTE, SCALE_x1);
		UML_TEST(block, I0, 1);
		UML_JMPc(block, COND_Z, running);
		UML_MOV(block, mem(&m_core->icount), 0);
		UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);
		UML_LABEL(block, running);
	}

	// generate a hash jump via the current mode and PC
	UML_HASHJMP(block, mem(&m_core->mode), mem(&m_core->pc), *m_nocode);        // hashjmp <mode>,<pc>,nocode

	block.end();
}


/*-------------------------------------------------
    static_generate_nocode_handler - generate an
    exception handler for "out of code"
-------------------------------------------------*/

void ppc_device::static_generate_nocode_handler()
{
	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(10));

	// generate a hash jump via the current mode and PC
	alloc_handle(&m_nocode, "nocode");
	UML_HANDLE(block, *m_nocode);                                          // handle  nocode
	UML_GETEXP(block, I0);                                                 // getexp  i0
	UML_MOV(block, mem(&m_core->pc), I0);                                  // mov     [pc],i0
	save_fast_iregs(block);                                                // <save fastregs>
	save_fast_fregs(block);
	UML_EXIT(block, EXECUTE_MISSING_CODE);                                 // exit    EXECUTE_MISSING_CODE

	block.end();
}


/*-------------------------------------------------
    static_generate_code_write_reset - handler
    reached (via EXH) when a store lands on a page
    holding compiled code.

    On the 601 (only!) self-modification is legal
    without icbi, so invalidate the page's compiled
    code then re-execute the store so it recompiles
    from the new bytes.
-------------------------------------------------*/

void ppc_device::static_generate_code_write_reset()
{
	drcuml_block &block(m_drcuml.begin_invariant_block(20));

	alloc_handle(&m_code_write_reset, "code_write_reset");
	UML_HANDLE(block, *m_code_write_reset);                                // handle  code_write_reset
	UML_GETEXP(block, I0);                                                 // getexp  i0 (effective store address)
	UML_MOV(block, mem(&m_core->param0), I0);                              // mov     [param0],i0
	UML_RECOVER(block, I0, MAPVAR_PC);                                     // recover i0,PC (the store instruction)
	UML_MOV(block, mem(&m_core->param1), I0);                              // mov     [param1],i0

	// Invalidate the page and resume at the store's own PC (re-execute it,
	// preserving update/multi-store side effects).  With the page's code
	// bit now clear the store completes instead of re-triggering the watcher.
	UML_CALLC(block, cfunc_ppccom_invalidate_codepage, this);              // callc   invalidate_codepage,ppc
	UML_MOV(block, I0, mem(&m_core->param1));                              // mov     i0,[param1] (resume PC)
	UML_MOV(block, mem(&m_core->pc), I0);                                  // mov     [pc],i0
	save_fast_iregs(block);                                                // <save fastregs>
	save_fast_fregs(block);
	UML_EXIT(block, EXECUTE_MISSING_CODE);                                 // exit    EXECUTE_MISSING_CODE

	block.end();
}


/*-------------------------------------------------
    static_generate_out_of_cycles - generate an
    out of cycles exception handler
-------------------------------------------------*/

void ppc_device::static_generate_out_of_cycles()
{
	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(10));

	// generate a hash jump via the current mode and PC
	alloc_handle(&m_out_of_cycles, "out_of_cycles");
	UML_HANDLE(block, *m_out_of_cycles);                                       // handle  out_of_cycles
	UML_GETEXP(block, I0);                                                              // getexp  i0
	UML_MOV(block, mem(&m_core->pc), I0);                                                  // mov     <pc>,i0
	save_fast_iregs(block);                                                            // <save fastregs>
	save_fast_fregs(block);
	UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);                                         // exit    EXECUTE_OUT_OF_CYCLES

	block.end();
}


/*-------------------------------------------------
    static_generate_bus_retry - abandon the stalled
    load/store and exit so the instruction re-runs
-------------------------------------------------*/

void ppc_device::static_generate_bus_retry()
{
	drcuml_block &block(m_drcuml.begin_invariant_block(16));
	alloc_handle(&m_bus_retry, "bus_retry");
	UML_HANDLE(block, *m_bus_retry);
	UML_RECOVER(block, I0, MAPVAR_PC);
	UML_RECOVER(block, I1, MAPVAR_CYCLES);
	UML_MOV(block, mem(&m_core->pc), I0);
	UML_STORE(block, access_to_be_redone_ptr(), 0, 0, SIZE_BYTE, SCALE_x1);
	UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), I1);
	save_fast_iregs(block);
	save_fast_fregs(block);
	UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);
	block.end();
}


/*-------------------------------------------------
    static_generate_tlb_mismatch - generate a
    TLB mismatch handler
-------------------------------------------------*/

void ppc_device::static_generate_tlb_mismatch()
{
	int isi, exit, itlbmiss;
	uml::code_label label = 1;

	// forward references
	alloc_handle(&m_exception[EXCEPTION_ISI], "exception_isi");
	if (m_cap & PPCCAP_603_MMU)
		alloc_handle(&m_exception[EXCEPTION_ITLBMISS], "exception_itlb_miss");

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(20));

	// generate a hash jump via the current mode and PC
	alloc_handle(&m_tlb_mismatch, "tlb_mismatch");
	UML_HANDLE(block, *m_tlb_mismatch);                                     // handle  tlb_mismatch
	UML_RECOVER(block, I0, MAPVAR_PC);                                      // recover i0,PC
	UML_SHR(block, I1, I0, 12);                                             // shr     i1,i0,12
	UML_LOAD(block, I2, (void *)vtlb_table(), I1, SIZE_DWORD, SCALE_x4);    // load    i2,[vtlb],i1,dword
	UML_MOV(block, mem(&m_core->param0), I0);                               // mov     [param0],i0

	// the fetch is checked with the permissions of the current privilege level (MSR[PR] is bit 2 of the mode)
	UML_MOV(block, I3, TR_FETCH);                                           // mov     i3,TR_FETCH
	UML_TEST(block, mem(&m_core->mode), MODE_USER);                         // test    [mode],MODE_USER
	UML_MOVc(block, COND_NZ, I3, TR_UFETCH);                                // mov     i3,TR_UFETCH,nz
	UML_MOV(block, mem(&m_core->param1), I3);                               // mov     [param1],i3
	UML_CALLC(block, cfunc_ppccom_mismatch, this);
	UML_CALLC(block, cfunc_ppccom_tlb_fill, this);                          // callc   tlbfill,ppc
	UML_LOAD(block, I1, (void *)vtlb_table(), I1, SIZE_DWORD, SCALE_x4);    // load    i1,[vtlb],i1,dword
	UML_SHL(block, I3, 1, I3);                                              // shl     i3,1,i3
	UML_TEST(block, I1, I3);                                                // test    i1,i3   ; (USER_)FETCH_ALLOWED
	UML_JMPc(block, COND_Z, isi = label++);                                 // jmp     isi,z
	// If the stale entry didn't allow fetches in this mode (flushed, or only filled
	// by data accesses so far), the block itself may still be valid: re-enter it and
	// let its TLB check decide.  Only recompile if a fetchable mapping was replaced.
	UML_TEST(block, I2, I3);                                                // test    i2,i3   ; (USER_)FETCH_ALLOWED
	UML_JMPc(block, COND_NZ, exit = label++);                               // jmp     exit,nz
	UML_HASHJMP(block, mem(&m_core->mode), I0, *m_nocode);                  // hashjmp <mode>,i0,nocode
	UML_LABEL(block, exit);                                                 // exit:
	UML_MOV(block, mem(&m_core->pc), I0);                                   // mov     <pc>,i0
	save_fast_iregs(block);                                                 // <save fastregs>
	save_fast_fregs(block);
	UML_EXIT(block, EXECUTE_MISSING_CODE);                                  // exit    EXECUTE_MISSING_CODE
	UML_LABEL(block, isi);                                                  // isi:

	// an ISI reports its fault reason in SRR1 (passed as the exception parameter)
	UML_MOV(block, mem(&m_core->param1), TR_FETCH);                         // this was an instruction fetch (get_dsisr adds the privilege level)
	UML_CALLC(block, cfunc_ppccom_get_dsisr, this);                         // get reason to param1
	UML_MOV(block, I1, mem(&m_core->param1));                               // mov     i1,[param1]
	UML_AND(block, I1, I1, DSISR_NOT_FOUND | DSISR_PROTECTED | DSISR_NOEXEC);   // keep the SRR1 ISI reason bits
	if (!(m_cap & PPCCAP_603_MMU))
	{
		UML_MOV(block, I0, I1);                                             // mov     i0,i1
		UML_EXH(block, *m_exception[EXCEPTION_ISI], I0);                    // exh     isi,i0
	}
	else
	{
		// The 603 takes the ISI itself when a BAT, the segment or a loaded TLB entry refuses the fetch.
		// Only a page with no TLB entry is left to the software table search (Table 5-3 of the MPC603e User's Manual).
		UML_TEST(block, I1, DSISR_PROTECTED | DSISR_NOEXEC);                // test    i1,protected|noexec
		UML_JMPc(block, COND_Z, itlbmiss = label++);                        // jmp     itlbmiss,z
		UML_MOV(block, I0, I1);                                             // mov     i0,i1
		UML_EXH(block, *m_exception[EXCEPTION_ISI], I0);                    // exh     isi,i0
		UML_LABEL(block, itlbmiss);                                         // itlbmiss:
		UML_MOV(block, SPR32(SPR603_IMISS), I0);                            // mov     [imiss],i0
		UML_MOV(block, SPR32(SPR603_ICMP), mem(&m_core->mmu603_cmp));       // mov     [icmp],[mmu603_cmp]
		UML_MOV(block, SPR32(SPR603_HASH1), mem(&m_core->mmu603_hash[0]));  // mov     [hash1],[mmu603_hash][0]
		UML_MOV(block, SPR32(SPR603_HASH2), mem(&m_core->mmu603_hash[1]));  // mov     [hash2],[mmu603_hash][1]
		UML_EXH(block, *m_exception[EXCEPTION_ITLBMISS], I0);               // exh     itlbmiss,i0
	}

	block.end();
}


/*-------------------------------------------------
    static_generate_exception - generate a static
    exception handler
-------------------------------------------------*/

void ppc_device::static_generate_exception(uint8_t exception, int recover, const char *name)
{
	uml::code_handle *&exception_handle = recover ? m_exception[exception] : m_exception_norecover[exception];
	uint32_t vector = exception << 8;
	uml::code_label label = 1;

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(1024));

	// add a global entry for this
	alloc_handle(&exception_handle, name);
	UML_HANDLE(block, *exception_handle);                                               // handle  name

	// DSIs and alignment exceptions report the faulting data address in DAR, DEAR on the 4xx (ISIs uses SRR0/SRR1 instead)
	if (exception == EXCEPTION_DSI || exception == EXCEPTION_ALIGN)
	{
		UML_GETEXP(block, I0);                                                          // getexp  i0
		UML_MOV(block, SPR32((m_cap & PPCCAP_4XX) ? SPR4XX_DEAR : SPROEA_DAR), I0);     // mov     [dar/dear],i0
	}

	// fetch the PC and uncounted cycles
	if (recover)
	{
		UML_RECOVER(block, I0, MAPVAR_PC);                                              // recover i0,PC
		UML_RECOVER(block, I1, MAPVAR_CYCLES);                                          // recover i1,CYCLES
	}

	// charge the cycles before exception setup and mode generation reuse I1
	UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), I1);

	// OEA handling of SRR exceptions
	if (m_cap & PPCCAP_OEA)
	{
		uint32_t msrandmask = MSROEA_POW | MSR_EE | MSR_PR | MSROEA_FP | MSROEA_FE0 | MSROEA_SE | MSROEA_BE | MSROEA_FE1 | MSROEA_IR | MSROEA_DR | MSROEA_RI | MSR_LE;
		uint32_t msrormask = 0;

		// check registers to see the real source of our exception (EI exceptions only)
		UML_MOV(block, I3, vector);                                             // mov     i3,vector
		if (exception == EXCEPTION_EI)
		{
			uml::code_label not_decrementer;
			uml::code_label const selected = label++;

			// 603-family SMI is level-sensitive and takes priority over INT
			// and the decrementer. The common entry already tests MSR[EE].
			if (m_cap & PPCCAP_603_MMU)
			{
				uml::code_label const not_smi = label++;
				UML_TEST(block, mem(&m_core->irq_pending), 0x04);
				UML_JMPc(block, COND_Z, not_smi);
				UML_MOV(block, I3, EXCEPTION_SMI << 8);
				UML_JMP(block, selected);
				UML_LABEL(block, not_smi);
			}

			UML_TEST(block, mem(&m_core->irq_pending), 0x01);                              // test    [irq_pending],0x01
			UML_JMPc(block, COND_NZ, not_decrementer = label++);                                // jmp     not_decrementer,nz
			UML_MOV(block, I3, EXCEPTION_DECREMENT << 8);                           // mov     i3,EXCEPTION_DECREMENT << 8
			UML_AND(block, mem(&m_core->irq_pending), mem(&m_core->irq_pending), ~0x02);      // and     [irq_pending],[irq_pending],~0x02
			UML_LABEL(block, not_decrementer);                                          // not_decrementer:
			UML_LABEL(block, selected);
		}

		// exception PC goes into SRR0
		UML_MOV(block, SPR32(SPROEA_SRR0), I0);                                     // mov     [srr0],i0

		// MSR bits go into SRR1, along with some exception-specific data
		UML_AND(block, SPR32(SPROEA_SRR1), MSR32, 0x87c0ffff);                          // and     [srr1],[msr],0x87c0ffff
		if (exception == EXCEPTION_EI && (m_cap & PPCCAP_603_MMU))
		{
			uml::code_label const not_smi = label++;
			UML_CMP(block, I3, EXCEPTION_SMI << 8);
			UML_JMPc(block, COND_NE, not_smi);
			UML_AND(block, SPR32(SPROEA_SRR1), SPR32(SPROEA_SRR1), 0x0000ffff);
			UML_LABEL(block, not_smi);
		}

		if (exception == EXCEPTION_MACHCHECK)
		{
			UML_AND(block, SPR32(SPROEA_SRR1), MSR32, 0x0000fffd);
			UML_OR(block, SPR32(SPROEA_SRR1), SPR32(SPROEA_SRR1), 0x00040000);
		}

		// an ISI (reason flags) and a PROGRAM exception both carry their SRR1 status in the exception parameter
		if (exception == EXCEPTION_ISI || exception == EXCEPTION_PROGRAM)
		{
			UML_GETEXP(block, I1);                                                      // getexp  i1
			UML_OR(block, SPR32(SPROEA_SRR1), SPR32(SPROEA_SRR1), I1);                  // or      [srr1],[srr1],i1
		}
		if (m_cap & PPCCAP_603_MMU)
		{
			if (exception == EXCEPTION_ITLBMISS)
				UML_OR(block, SPR32(SPROEA_SRR1), SPR32(SPROEA_SRR1), 0x00040000);      // or      [srr1],0x00040000
			else if (exception == EXCEPTION_DTLBMISSS)
				UML_OR(block, SPR32(SPROEA_SRR1), SPR32(SPROEA_SRR1), 0x00010000);      // or      [srr1],0x00010000
			if (exception == EXCEPTION_ITLBMISS || exception == EXCEPTION_DTLBMISSL || exception == EXCEPTION_DTLBMISSS)
			{
				UML_ROLINS(block, SPR32(SPROEA_SRR1), mem(&m_core->mmu603_key), 19, 0x00080000);    // rolins  [srr1],[mmu603_key],19,0x00080000 ; SRR1[KEY]
				UML_ROLINS(block, SPR32(SPROEA_SRR1), CR32(0), 28, CRMASK(0));                      // rolins  [srr1],[cr0],28,crmask(0)
			}
		}

		// update MSR
		if (m_cap & PPCCAP_603_MMU)
		{
			if (exception == EXCEPTION_ITLBMISS || exception == EXCEPTION_DTLBMISSL || exception == EXCEPTION_DTLBMISSS)
				msrormask |= MSR603_TGPR;
			else
				msrandmask |= MSR603_TGPR;
			UML_MOV(block, I0, MSR32);                                                  // mov     i0,[msr]
		}
		UML_AND(block, I2, MSR32, ~msrandmask);                                 // and     i2,[msr],~andmask
		UML_OR(block, I2, I2, msrormask);                                   // or      i2,i2,ormask
		UML_ROLINS(block, I2, I2, 16, MSR_LE);                          // rolins  i2,u2,16,MSR_LE
		UML_MOV(block, MSR32, I2);                                                      // mov     [msr],i2
		if (m_cap & PPCCAP_603_MMU)
		{
			UML_XOR(block, I0, I0, I2);                                     // xor     i0,i0,i2
			UML_TEST(block, I0, MSR603_TGPR);                                       // test    i0,tgpr
			UML_CALLHc(block, COND_NZ, *m_swap_tgpr);                              // callh   swap_tgpr,nz
		}
		generate_update_mode(block);                                                   // <update mode>

		// determine our target PC
		if (m_flavor == PPC_MODEL_602)
			UML_MOV(block, I0, SPR32(SPR602_IBR));                                      // mov     i0,[ibr]
		else
			UML_MOV(block, I0, 0x00000000);                                     // mov     i0,0x00000000
		UML_TEST(block, MSR32, MSROEA_IP);                                              // test    [msr],IP
		UML_MOVc(block, COND_NZ, I0, 0xfff00000);                                   // mov     i0,0xfff00000,nz
		UML_OR(block, I0, I0, I3);                                          // or      i0,i0,i3
	}

	// 4XX handling of exceptions
	if (m_cap & PPCCAP_4XX)
	{
		// check registers to see the real source of our exception (EI exceptions only)
		UML_MOV(block, I3, vector);                                             // mov     i3,vector
		if (exception == EXCEPTION_EI)
		{
			uml::code_label notwdog, common;

			UML_TEST(block, SPR32(SPR4XX_TSR), PPC4XX_TSR_PIS);                     // test    [tsr],PIS
			UML_MOVc(block, COND_NZ, I3, 0x1000);                                   // mov     i3,0x1000,NZ
			UML_TEST(block, SPR32(SPR4XX_TSR), PPC4XX_TSR_FIS);                     // test    [tsr],FIS
			UML_MOVc(block, COND_NZ, I3, 0x1010);                                   // mov     i3,0x1010,NZ
			UML_TEST(block, SPR32(DCR4XX_EXISR), SPR32(DCR4XX_EXIER));                      // test    [exisr],[exier]
			UML_MOVc(block, COND_NZ, I3, vector);                                   // mov     i3,vector,NZ
			UML_TEST(block, SPR32(SPR4XX_TSR), PPC4XX_TSR_WIS);                     // test    [tsr],WIS
			UML_JMPc(block, COND_Z, notwdog = label++);                                     // jz      notwdog
			UML_MOV(block, I3, 0x1020);                                         // mov     i3,0x1020

			// exception PC goes into SRR2, MSR goes to SRR3
			UML_MOV(block, SPR32(SPR4XX_SRR2), I0);                                 // mov     [srr2],i0
			UML_MOV(block, SPR32(SPR4XX_SRR3), MSR32);                                      // mov     [srr3],[msr]
			UML_AND(block, I2, MSR32, ~(MSR4XX_WE | MSR_PR | MSR4XX_CE | MSR_EE | MSR4XX_DE | MSR4XX_PE));
			UML_JMP(block, common = label++);                                               // jmp     common

			// exception PC goes into SRR0, MSR goes to SRR1
			UML_LABEL(block, notwdog);                                                  // notwdog:
			UML_MOV(block, SPR32(SPR4XX_SRR0), I0);                                 // mov     [srr0],i0
			UML_MOV(block, SPR32(SPR4XX_SRR1), MSR32);                                      // mov     [srr1],[msr]
			UML_AND(block, I2, MSR32, ~(MSR4XX_WE | MSR_PR | MSR_EE | MSR4XX_PE));// and     i2,[msr],~(bunch-o-flags)
			UML_LABEL(block, common);                                                   // common:
		}
		else
		{
			// exception PC goes into SRR0, MSR goes to SRR1
			UML_MOV(block, SPR32(SPR4XX_SRR0), I0);                                 // mov     [srr0],i0
			UML_MOV(block, SPR32(SPR4XX_SRR1), MSR32);                                      // mov     [srr1],[msr]
			UML_AND(block, I2, MSR32, ~(MSR4XX_WE | MSR_PR | MSR_EE | MSR4XX_PE));// and     i2,[msr],~(bunch-o-flags)
		}

		// finish updating MSR
		UML_ROLINS(block, I2, I2, 16, MSR_LE);                          // rolins  i2,u2,16,MSR_LE
		UML_MOV(block, MSR32, I2);                                                      // mov     [msr],i2
		generate_update_mode(block);                                                   // <update mode>

		// program exception flags go to ESR
		if (exception == EXCEPTION_PROGRAM)
		{
			UML_GETEXP(block, I1);                                                      // getexp  i1
			UML_SHL(block, SPR32(SPR4XX_ESR), I1, 8);                               // shl     [esr],i1,8
		}

		// determine our target PC
		UML_ROLINS(block, I3, SPR32(SPR4XX_EVPR), 0, 0xffff0000);           // rolins  i3,[evpr],0,0xffff0000
		UML_MOV(block, I0, I3);                                                 // mov     i0,i3
	}

	// optionally print exceptions
	if ((PRINTF_EXCEPTIONS && exception != EXCEPTION_EI && exception != EXCEPTION_SYSCALL) ||
		(PRINTF_MMU && (exception == EXCEPTION_ISI || exception == EXCEPTION_DSI)))
	{
		UML_MOV(block, mem(&m_core->param0), exception);                                   // mov     [param0],exception
		UML_CALLC(block, cfunc_printf_exception, this);                                      // callc   cfunc_printf_exception,ppc
	}

	// exit the timeslice after completing the exception state
	UML_CMP(block, mem(&m_core->icount), 0);                                 // cmp     icount,0
	UML_EXHc(block, COND_S, *m_out_of_cycles, I0);                         // exh     out_of_cycles,i0
	UML_HASHJMP(block, mem(&m_core->mode), I0, *m_nocode);          // hashjmp <mode>,i0,nocode

	block.end();
}


/*------------------------------------------------------------------
    static_generate_memory_accessor
------------------------------------------------------------------*/

void ppc_device::static_generate_memory_accessor(
		int mode,
		int size,
		bool iswrite,
		bool ismasked,
		bool isreserve,
		const char *name,
		uml::code_handle *&handleptr,
		uml::code_handle *masked)
{
	// on entry, address is in I0; data for writes is in I1; masks are in I2
	// on exit, read result is in I0
	// routine trashes I0-I3
	int fastxor = BYTE8_XOR_BE(0) >> (int)(space_config(AS_PROGRAM)->m_data_width < 64);
	int translate_type;
	int tlbreturn = 0;
	int unaligned = 0;
	int alignex = 0;
	int tlbmiss = 0;
	int ramnum;
	uml::code_label label = 1;

	if (mode & MODE_USER)
		translate_type = iswrite ? TR_UWRITE : TR_UREAD;
	else
		translate_type = iswrite ? TR_WRITE : TR_READ;

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(1024));

	// add a global entry for this
	alloc_handle(&handleptr, name);
	UML_HANDLE(block, *handleptr);                                                          // handle  *handleptr

	// The 601 has a unified I+D cache, so self-modifying code can omit
	// icbi.  If PPCDRC_STRICT_601_SELF_MODIFY is set, remember the address so
	// we can detect a write to a page containing compiled code.
	const bool codewatch = iswrite && !ismasked && !isreserve && (m_flavor == PPC_MODEL_601)
			&& (m_drcoptions & PPCDRC_STRICT_601_SELF_MODIFY);
	if (codewatch)
	{
		UML_MOV(block, mem(&m_core->m_codewatch_ea), I0);                     // mov     [m_codewatch_ea],i0
	}
	// check for unaligned accesses and break into two
	if (!ismasked && size != 1)
	{
		if ((mode & MODE_LITTLE_ENDIAN) || masked == nullptr || !(m_cap & PPCCAP_MISALIGNED))
		{
			// in little-endian mode, anything misaligned generates an exception
			UML_TEST(block, I0, size - 1);                                      // test    i0,size-1
			UML_JMPc(block, COND_NZ, alignex = label++);                        // jmp     alignex,nz
		}
		else
		{
			// in big-endian mode, it's more complicated
			if (size == 8)
			{
				// 8-byte accesses must be word-aligned
				UML_TEST(block, I0, 3);                                         // test    i0,3
				UML_JMPc(block, COND_NZ, alignex = label++);                    // jmp     alignex,nz

				// word aligned accesses need to be broken up
				UML_TEST(block, I0, 4);                                         // test    i0,4
				UML_JMPc(block, COND_NZ, unaligned = label++);                  // jmp     unaligned, nz
			}
			else
			{
				// unaligned 2 and 4 byte accesses need to be broken up
				UML_TEST(block, I0, size - 1);                                  // test    i0,size-1
				UML_JMPc(block, COND_NZ, unaligned = label++);                  // jmp     unaligned,nz
			}
		}
	}

	// general case: assume paging and perform a translation
	if (((m_cap & PPCCAP_OEA) && (mode & MODE_DATA_TRANSLATION)) || (iswrite && (m_cap & PPCCAP_4XX) && (mode & MODE_PROTECTION)))
	{
		UML_SHR(block, I3, I0, 12);                                             // shr     i3,i0,12
		UML_LOAD(block, I3, (void *)vtlb_table(), I3, SIZE_DWORD, SCALE_x4);    // load    i3,[vtlb],i3,dword
		UML_TEST(block, I3, (uint64_t)1 << translate_type);                     // test    i3,1 << translate_type
		UML_JMPc(block, COND_Z, tlbmiss = label++);                             // jmp     tlbmiss,z
		UML_LABEL(block, tlbreturn = label++);                                  // tlbreturn:
		UML_ROLINS(block, I0, I3, 0, 0xfffff000);                               // rolins  i0,i3,0,0xfffff000
	}
	else if (m_cap & PPCCAP_4XX)
		UML_AND(block, I0, I0, 0x7fffffff);                                 // and     i0,i0,0x7fffffff
	UML_XOR(block, I0, I0, (mode & MODE_LITTLE_ENDIAN) ? (8 - size) : 0);   // xor     i0,i0,8-size

	if (isreserve)
	{
		if (iswrite)
		{
			const uml::code_label dowrite = label++;
			UML_TEST(block, mem(&m_core->reserve), 0xffff'ffff); // test reserve, 0xffffffff
			UML_JMPc(block, COND_NZ, dowrite);        // bnz      1:
			UML_MOV(block, CR32(0), XERSO32);         // mov     [cr0],[xerso]
			UML_RET(block);                           // ret
			UML_LABEL(block, dowrite);                // 1:
			UML_MOV(block, mem(&m_core->reserve), 0); // mov     reserve,0
			UML_OR(block, CR32(0), 2, XERSO32);       // or      [cr0],2,[xerso]
		}
		else
		{
			UML_MOV(block, mem(&m_core->reserve), 1);          // mov     reserve,1
			UML_AND(block, I3, I0, m_reservation_mask);        // and     i3,i0,m_reservation_mask
			UML_MOV(block, mem(&m_core->reserve_address), I3); // mov     reserve_address,i3
		}
	}

	if (!debugger_enabled())
		for (ramnum = 0; ramnum < PPC_MAX_FASTRAM; ramnum++)
			if (m_fastram[ramnum].base != nullptr && (!iswrite || !m_fastram[ramnum].readonly))
			{
				void *fastbase = (uint8_t *)m_fastram[ramnum].base - m_fastram[ramnum].start;
				uml::code_label skip = label++;

				if (m_fastram[ramnum].end != 0xffffffff)
				{
					UML_CMP(block, I0, m_fastram[ramnum].end);         // cmp     i0,end
					UML_JMPc(block, COND_A, skip);                     // ja      skip
				}
				if (m_fastram[ramnum].start != 0x00000000)
				{
					UML_CMP(block, I0, m_fastram[ramnum].start);       // cmp     i0,fastram_start
					UML_JMPc(block, COND_B, skip);                     // jb      skip
				}

				if (!iswrite)
				{
					if (size == 1)
					{
						UML_XOR(block, I0, I0, fastxor & 7);                        // xor     i0,i0,fastxor & 7
						UML_LOAD(block, I0, fastbase, I0, SIZE_BYTE, SCALE_x1);     // load    i0,fastbase,i0,byte
					}
					else if (size == 2)
					{
						UML_XOR(block, I0, I0, fastxor & 6);                        // xor     i0,i0,fastxor & 6
						UML_LOAD(block, I0, fastbase, I0, SIZE_WORD, SCALE_x1);     // load    i0,fastbase,i0,word_x1
					}
					else if (size == 4)
					{
						UML_XOR(block, I0, I0, fastxor & 4);                        // xor     i0,i0,fastxor & 4
						UML_LOAD(block, I0, fastbase, I0, SIZE_DWORD, SCALE_x1);        // load    i0,fastbase,i0,dword_x1
					}
					else if (size == 8)
					{
						UML_DLOAD(block, I0, fastbase, I0, SIZE_QWORD, SCALE_x1);       // dload   i0,fastbase,i0,qword
					}
					UML_RET(block);                                                             // ret
				}
				else
				{
					if (size == 1)
					{
						UML_XOR(block, I0, I0, fastxor & 7);                        // xor     i0,i0,fastxor & 7
						UML_STORE(block, fastbase, I0, I1, SIZE_BYTE, SCALE_x1);        // store   fastbase,i0,i1,byte
					}
					else if (size == 2)
					{
						UML_XOR(block, I0, I0, fastxor & 6);                        // xor     i0,i0,fastxor & 6
						if (ismasked)
						{
							UML_LOAD(block, I3, fastbase, I0, SIZE_WORD, SCALE_x1);     // load    i3,fastbase,i0,word_x1
							UML_AND(block, I1, I1, I2);                         // and     i1,i1,i2
							UML_XOR(block, I2, I2, 0xffffffff);                 // xor     i2,i2,0xffffffff
							UML_AND(block, I3, I3, I2);                         // and     i3,i3,i2
							UML_OR(block, I1, I1, I3);                          // or      i1,i1,i3
						}
						UML_STORE(block, fastbase, I0, I1, SIZE_WORD, SCALE_x1);        // store   fastbase,i0,i1,word_x1
					}
					else if (size == 4)
					{
						UML_XOR(block, I0, I0, fastxor & 4);                        // xor     i0,i0,fastxor & 4
						if (ismasked)
						{
							UML_LOAD(block, I3, fastbase, I0, SIZE_DWORD, SCALE_x1);    // load    i3,fastbase,i0,dword_x1
							UML_AND(block, I1, I1, I2);                         // and     i1,i1,i2
							UML_XOR(block, I2, I2, 0xffffffff);                 // xor     i2,i2,0xfffffffff
							UML_AND(block, I3, I3, I2);                         // and     i3,i3,i2
							UML_OR(block, I1, I1, I3);                          // or      i1,i1,i3
						}
						UML_STORE(block, fastbase, I0, I1, SIZE_DWORD, SCALE_x1);       // store   fastbase,i0,i1,dword_x1
					}
					else if (size == 8)
					{
						if (ismasked)
						{
							UML_DLOAD(block, I3, fastbase, I0, SIZE_QWORD, SCALE_x1);   // dload   i3,fastbase,i0,qword_x1
							UML_DAND(block, I1, I1, I2);                            // dand    i1,i1,i2
							UML_DXOR(block, I2, I2, 0xffffffffffffffffU);   // dxor    i2,i2,0xfffffffffffffffff
							UML_DAND(block, I3, I3, I2);                            // dand    i3,i3,i2
							UML_DOR(block, I1, I1, I3);                         // dor     i1,i1,i3
						}
						UML_DSTORE(block, fastbase, I0, I1, SIZE_QWORD, SCALE_x1);  // dstore  fastbase,i0,i1,qword_x1
					}
					UML_RET(block);                                                             // ret
				}

				UML_LABEL(block, skip);                                                     // skip:
			}

	// clear first, so a request this instruction never made can't discard an unrelated transfer
	if (m_drcoptions & PPCDRC_BUS_RETRY)
		UML_STORE(block, access_to_be_redone_ptr(), 0, 0, SIZE_BYTE, SCALE_x1);

	switch (size)
	{
		case 1:
			if (iswrite)
				UML_WRITE(block, I0, I1, SIZE_BYTE, SPACE_PROGRAM);                         // write   i0,i1,program_byte
			else
				UML_READ(block, I0, I0, SIZE_BYTE, SPACE_PROGRAM);                          // read    i0,i0,program_byte
			break;

		case 2:
			if (iswrite)
			{
				if (!ismasked)
					UML_WRITE(block, I0, I1, SIZE_WORD, SPACE_PROGRAM);                     // write   i0,i1,program_word
				else
					UML_WRITEM(block, I0, I1, I2, SIZE_WORD, SPACE_PROGRAM);                // writem  i0,i2,i1,program_word
			}
			else
			{
				if (!ismasked)
					UML_READ(block, I0, I0, SIZE_WORD, SPACE_PROGRAM);                      // read    i0,i0,program_word
				else
					UML_READM(block, I0, I0, I2, SIZE_WORD, SPACE_PROGRAM);             // readm   i0,i0,i2,program_word
			}
			break;

		case 4:
			if (iswrite)
			{
				if (!ismasked)
					UML_WRITE(block, I0, I1, SIZE_DWORD, SPACE_PROGRAM);                        // write   i0,i1,program_dword
				else
					UML_WRITEM(block, I0, I1, I2, SIZE_DWORD, SPACE_PROGRAM);           // writem  i0,i2,i1,program_dword
			}
			else
			{
				if (!ismasked)
					UML_READ(block, I0, I0, SIZE_DWORD, SPACE_PROGRAM);                     // read    i0,i0,program_dword
				else
					UML_READM(block, I0, I0, I2, SIZE_DWORD, SPACE_PROGRAM);                // readm   i0,i0,i2,program_dword
			}
			break;

		case 8:
			if (iswrite)
			{
				if (!ismasked)
					UML_DWRITE(block, I0, I1, SIZE_QWORD, SPACE_PROGRAM);                       // dwrite  i0,i1,program_qword
				else
					UML_DWRITEM(block, I0, I1, I2, SIZE_QWORD, SPACE_PROGRAM);          // dwritem i0,i2,i1,program_qword
			}
			else
			{
				if (!ismasked)
					UML_DREAD(block, I0, I0, SIZE_QWORD, SPACE_PROGRAM);                        // dread   i0,i0,program_qword
				else
					UML_DREADM(block, I0, I0, I2, SIZE_QWORD, SPACE_PROGRAM);           // dreadm  i0,i0,i2,program_qword
			}
			break;
	}

	// unwind before the destination and update-address registers are written
	if (m_drcoptions & PPCDRC_BUS_RETRY)
	{
		UML_LOAD(block, I3, access_to_be_redone_ptr(), 0, SIZE_BYTE, SCALE_x1);
		UML_TEST(block, I3, 1);
		UML_EXHc(block, COND_NZ, *m_bus_retry, 0);
	}

	// 601 codewatch continued: if the store is to a page with compiled code,
	// invalidate it and re-dispatch (re-executing this store) so the modified
	// code gets recompiled.
	if (codewatch)
	{
		UML_SHR(block, I3, mem(&m_core->m_codewatch_ea), 12);                        // shr     i3,[m_codewatch_ea],12
		UML_AND(block, I3, I3, 0xfffff);                                             // and     i3,i3,0xfffff (page index)
		UML_SHR(block, I2, I3, 3);                                                   // shr     i2,i3,3 (byte offset)
		UML_LOAD(block, I2, m_codepage_bits.data(), I2, SIZE_BYTE, SCALE_x1);        // load    i2,codepage_bits,i2,byte
		UML_AND(block, I3, I3, 7);                                                   // and     i3,i3,7 (bit index)
		UML_SHR(block, I2, I2, I3);                                                  // shr     i2,i2,i3
		UML_TEST(block, I2, 1);                                                      // test    i2,1
		UML_EXHc(block, COND_NZ, *m_code_write_reset, mem(&m_core->m_codewatch_ea)); // exh code_write_reset,ea,nz
	}

	UML_RET(block);                                                                         // ret

	// handle unaligned accesses
	if (unaligned != 0)
	{
		UML_LABEL(block, unaligned);                                                    // unaligned:
		if (size == 2)
		{
			if (iswrite)
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_MOV(block, mem(&m_core->tempdata.w.l), I1);             // mov     [tempdata],i1
				UML_SUB(block, I0, I0, 1);                                  // sub     i0,i0,1
				UML_SHR(block, I1, I1, 8);                                  // shr     i1,i1,8
				UML_MOV(block, I2, 0x00ff);                                 // mov     i2,0x00ff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_ADD(block, I0, mem(&m_core->tempaddr), 1);              // add     i0,[tempaddr],1
				UML_SHL(block, I1, mem(&m_core->tempdata.w.l), 8);          // shl     i1,[tempdata],8
				UML_MOV(block, I2, 0xff00);                                 // mov     i2,0xff00
				UML_CALLH(block, *masked);                                  // callh   masked
			}
			else
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_SUB(block, I0, I0, 1);                                  // sub     i0,i0,1
				UML_MOV(block, I2, 0x00ff);                                 // mov     i2,0x00ff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHL(block, mem(&m_core->tempdata.w.l), I0, 8);          // shl     [tempdata],i0,8
				UML_ADD(block, I0, mem(&m_core->tempaddr), 1);              // add     i0,[tempaddr],1
				UML_MOV(block, I2, 0xff00);                                 // mov     i2,0xff00
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHR(block, I0, I0, 8);                                  // shr     i0,i0,8
				UML_OR(block, I0, I0, mem(&m_core->tempdata.w.l));          // or      i0,i0,[tempdata]
			}
		}
		else if (size == 4)
		{
			uml::code_label offs2, offs3;
			if (iswrite)
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_MOV(block, mem(&m_core->tempdata.w.l), I1);             // mov     [tempdata],i1
				UML_TEST(block, I0, 2);                                     // test    i0,i0,2
				UML_JMPc(block, COND_NZ, offs2 = label++);                  // jnz     offs2
				UML_SUB(block, I0, I0, 1);                                  // sub     i0,i0,1
				UML_SHR(block, I1, I1, 8);                                  // shr     i1,i1,8
				UML_MOV(block, I2, 0x00ffffff);                             // mov     i2,0x00ffffff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_ADD(block, I0, mem(&m_core->tempaddr), 3);              // add     i0,[tempaddr],3
				UML_SHL(block, I1, mem(&m_core->tempdata.w.l), 24);         // shl     i1,[tempdata],24
				UML_MOV(block, I2, 0xff000000);                             // mov     i2,0xff000000
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_RET(block);                                             // ret
				UML_LABEL(block, offs2);                                    // offs2:
				UML_TEST(block, I0, 1);                                     // test    i0,i0,1
				UML_JMPc(block, COND_NZ, offs3 = label++);                  // jnz     offs3
				UML_SUB(block, I0, I0, 2);                                  // sub     i0,i0,2
				UML_SHR(block, I1, I1, 16);                                 // shr     i1,i1,16
				UML_MOV(block, I2, 0x0000ffff);                             // mov     i2,0x0000ffff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_ADD(block, I0, mem(&m_core->tempaddr), 2);              // add     i0,[tempaddr],2
				UML_SHL(block, I1, mem(&m_core->tempdata.w.l), 16);         // shl     i1,[tempdata],16
				UML_MOV(block, I2, 0xffff0000);                             // mov     i2,0xffff0000
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_RET(block);                                             // ret
				UML_LABEL(block, offs3);                                    // offs3:
				UML_SUB(block, I0, I0, 3);                                  // sub     i0,i0,3
				UML_SHR(block, I1, I1, 24);                                 // shr     i1,i1,24
				UML_MOV(block, I2, 0x000000ff);                             // mov     i2,0x000000ff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_ADD(block, I0, mem(&m_core->tempaddr), 1);              // add     i0,[tempaddr],1
				UML_SHL(block, I1, mem(&m_core->tempdata.w.l), 8);          // shl     i1,[tempdata],8
				UML_MOV(block, I2, 0xffffff00);                             // mov     i2,0xffffff00
				UML_CALLH(block, *masked);                                  // callh   masked
			}
			else
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_TEST(block, I0, 2);                                     // test    i0,i0,2
				UML_JMPc(block, COND_NZ, offs2 = label++);                  // jnz     offs2
				UML_SUB(block, I0, I0, 1);                                  // sub     i0,i0,1
				UML_MOV(block, I2, 0x00ffffff);                             // mov     i2,0x00ffffff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHL(block, mem(&m_core->tempdata.w.l), I0, 8);          // shl     [tempdata],i0,8
				UML_ADD(block, I0, mem(&m_core->tempaddr), 3);              // add     i0,[tempaddr],3
				UML_MOV(block, I2, 0xff000000);                             // mov     i2,0xff000000
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHR(block, I0, I0, 24);                                 // shr     i0,i0,24
				UML_OR(block, I0, I0, mem(&m_core->tempdata.w.l));          // or      i0,i0,[tempdata]
				UML_RET(block);                                             // ret
				UML_LABEL(block, offs2);                                    // offs2:
				UML_TEST(block, I0, 1);                                     // test    i0,i0,1
				UML_JMPc(block, COND_NZ, offs3 = label++);                  // jnz     offs3
				UML_SUB(block, I0, I0, 2);                                  // sub     i0,i0,2
				UML_MOV(block, I2, 0x0000ffff);                             // mov     i2,0x0000ffff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHL(block, mem(&m_core->tempdata.w.l), I0, 16);         // shl     [tempdata],i0,16
				UML_ADD(block, I0, mem(&m_core->tempaddr), 2);              // add     i0,[tempaddr],2
				UML_MOV(block, I2, 0xffff0000);                             // mov     i2,0xffff0000
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHR(block, I0, I0, 16);                                 // shr     i0,i0,16
				UML_OR(block, I0, I0, mem(&m_core->tempdata.w.l));          // or      i0,i0,[tempdata]
				UML_RET(block);                                             // ret
				UML_LABEL(block, offs3);                                    // offs3:
				UML_SUB(block, I0, I0, 3);                                  // sub     i0,i0,3
				UML_MOV(block, I2, 0x000000ff);                             // mov     i2,0x000000ff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHL(block, mem(&m_core->tempdata.w.l), I0, 24);         // shl     [tempdata],i0,24
				UML_ADD(block, I0, mem(&m_core->tempaddr), 1);              // add     i0,[tempaddr],1
				UML_MOV(block, I2, 0xffffff00);                             // mov     i2,0xffffff00
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_SHR(block, I0, I0, 8);                                  // shr     i0,i0,8
				UML_OR(block, I0, I0, mem(&m_core->tempdata.w.l));          // or      i0,i0,[tempdata]
			}
		}
		else if (size == 8)
		{
			if (iswrite)
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_DMOV(block, mem(&m_core->tempdata.d), I1);              // dmov    [tempdata],i1
				UML_DSHR(block, I1, I1, 32);                                // dshr    i1,i1,32
				UML_AND(block, I0, I0, ~7);                                 // and     i0,i0,~7
				UML_DMOV(block, I2, 0x00000000ffffffffU);                   // dmov    i2,0x00000000ffffffff
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_ADD(block, I0, mem(&m_core->tempaddr), 4);              // add     i0,[tempaddr],4
				UML_DSHL(block, I1, mem(&m_core->tempdata.d), 32);          // dshl    i1,[tempdata],32
				UML_DMOV(block, I2, 0xffffffff00000000U);                   // dmov    i2,0xffffffff00000000
				UML_CALLH(block, *masked);                                  // callh   masked
			}
			else
			{
				UML_MOV(block, mem(&m_core->tempaddr), I0);                 // mov     [tempaddr],i0
				UML_DMOV(block, I2, 0x00000000ffffffffU);                   // mov     i2,0x00000000ffffffff
				UML_AND(block, I0, I0, ~7);                                 // and     i0,i0,~7
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_DSHL(block, mem(&m_core->tempdata.d), I0, 32);          // dshl    [tempdata],i0,32
				UML_ADD(block, I0, mem(&m_core->tempaddr), 4);              // add     i0,[tempaddr],4
				UML_DMOV(block, I2, 0xffffffff00000000U);                   // dmov    i2,0xffffffff00000000
				UML_CALLH(block, *masked);                                  // callh   masked
				UML_DSHR(block, I0, I0, 32);                                // dshr    i0,i0,32
				UML_DOR(block, I0, I0, mem(&m_core->tempdata.d));           // dor     i0,i0,[tempdata]
			}
		}
		UML_RET(block);                                                                     // ret
	}

	// handle an alignment exception
	if (alignex != 0)
	{
		UML_LABEL(block, alignex);                              // alignex:
		UML_RECOVER(block, SPR32(SPROEA_DSISR), MAPVAR_DSISR); // recover [dsisr],DSISR
		UML_EXH(block, *m_exception[EXCEPTION_ALIGN], I0);      // exh     align,i0
	}

	// handle a TLB miss
	if (tlbmiss != 0)
	{
		UML_LABEL(block, tlbmiss);                                          // tlbmiss:
		UML_MOV(block, mem(&m_core->param0), I0);                           // mov     [param0],i0
		UML_MOV(block, mem(&m_core->param1), translate_type);               // mov     [param1],translate_type
		UML_CALLC(block, cfunc_ppccom_tlb_fill, this);                                             // callc   tlbfill,ppc
		UML_SHR(block, I3, I0, 12);                                         // shr     i3,i0,12
		UML_LOAD(block, I3, (void *)vtlb_table(), I3, SIZE_DWORD, SCALE_x4);// load    i3,[vtlb],i3,dword
		UML_TEST(block, I3, (uint64_t)1 << translate_type);                 // test    i3,1 << translate_type
		UML_JMPc(block, COND_NZ, tlbreturn);                                // jmp     tlbreturn,nz

		if (m_cap & PPCCAP_4XX)
		{
			// 4XX case: protection exception (DEAR set by handler)
			UML_EXH(block, *m_exception[EXCEPTION_DSI], I0); // exh     dsi,i0
		}
		else if (m_cap & PPCCAP_603_MMU)
		{
			// 603 case: BAT protection violations raise DSI, otherwise it's a TLB miss
			UML_MOV(block, mem(&m_core->param1), iswrite ? 1 : 0);
			UML_CALLC(block, cfunc_ppccom_get_dsisr, this);
			UML_TEST(block, mem(&m_core->param1), DSISR_PROTECTED);                     // BAT protection violation?
			UML_JMPc(block, COND_Z, label);                                             // if not, it's a TLB miss, go to label
			UML_MOV(block, SPR32(SPROEA_DSISR), mem(&m_core->param1));                  // DSI: set DSISR (DAR set by handler)
			UML_EXH(block, *m_exception[EXCEPTION_DSI], I0);                            // exh dsi,i0

			UML_LABEL(block, label++);                                                  // label++: (TLB miss)
			UML_MOV(block, SPR32(SPR603_DMISS), I0);                                    // mov [dmiss],i0
			UML_MOV(block, SPR32(SPR603_DCMP), mem(&m_core->mmu603_cmp));               // mov [dcmp], [mmu603_cmp]
			UML_MOV(block, SPR32(SPR603_HASH1), mem(&m_core->mmu603_hash[0]));          // mov [hash1],[mmu603_hash][0]
			UML_MOV(block, SPR32(SPR603_HASH2), mem(&m_core->mmu603_hash[1]));          // mov [hash2],[mmu603_hash][1]
			if (iswrite)
				UML_EXH(block, *m_exception[EXCEPTION_DTLBMISSS], I0);                  // exh     dtlbmisss,i0
			else
				UML_EXH(block, *m_exception[EXCEPTION_DTLBMISSL], I0);                  // exh     dtlbmissl,i0
		}
		else
		{
			// general case: DSI exception
			UML_MOV(block, SPR32(SPROEA_DAR), mem(&m_core->param0));            // mov [dar],[param0]
			// signal read or write to cfunc to get proper reason back
			UML_MOV(block, mem(&m_core->param1), iswrite ? 1 : 0);
			UML_CALLC(block, cfunc_ppccom_get_dsisr, this);                     // get DSISR to param1
			UML_MOV(block, SPR32(SPROEA_DSISR), mem(&m_core->param1));          // move [dsisr], [param1]
			UML_EXH(block, *m_exception[EXCEPTION_DSI], I0);                    // exh dsi,i0
		}
	}

	block.end();
}


/*-------------------------------------------------
    static_generate_swap_tgpr - generate a
    subroutine to swap GPR0-3 with TGPR0-3
-------------------------------------------------*/

void ppc_device::static_generate_swap_tgpr()
{
	int regnum;

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(30));

	// generate a hash jump via the current mode and PC
	alloc_handle(&m_swap_tgpr, "swap_tgpr");
	UML_HANDLE(block, *m_swap_tgpr);                                           // handle  swap_tgpr
	for (regnum = 0; regnum < 4; regnum++)
	{
		UML_MOV(block, I1, R32(regnum));                                                // mov     i1,r[regnum]
		UML_MOV(block, R32(regnum), mem(&m_core->mmu603_r[regnum]));                           // mov     r[regnum],mmu603_r[regnum]
		UML_MOV(block, mem(&m_core->mmu603_r[regnum]), I1);                                // mov     mmu603_r[regnum],i1
	}
	UML_RET(block);                                                                         // ret

	block.end();
}


/*-------------------------------------------------
    Gekko PSQ fallback. Transfer one lane at a time
    so that a fault on the second access leaves
    the first complete. I4 holds the GQR across
    memory calls (which use I0-I3), updateaddr
    holds the base address and F0 carries a float.
-------------------------------------------------*/

void ppc_device::static_generate_psq(int mode, bool load, u32 lane)
{
	using namespace uml;
	auto const dequantize = +[](internal_ppc_state &state)
	{
		u32 const format = state.param0 >> 16;
		int const sample = BIT(format, 1) ? util::sext(state.param1, BIT(format, 0) ? 16 : 8) : int(state.param1);
		int const scale = util::sext(format >> 8, 6);
		state.param1 = std::bit_cast<u32>(std::ldexp(float(sample), -scale));
	};
	auto const quantize = +[](internal_ppc_state &state)
	{
		u32 const format = state.param0;
		int const range = BIT(format, 0) ? 65536 : 256;
		int const low = BIT(format, 1) ? -range / 2 : 0;
		int const scale = util::sext(format >> 8, 6);
		float const value = std::ldexp(std::bit_cast<float>(state.param1), scale);
		// NaN converts like positive overflow
		float const high = float(low + range - 1);
		state.param1 = s32(!(value < high) ? high : (value < float(low)) ? float(low) : value);
	};

	drcuml_block &block(m_drcuml.begin_invariant_block(64));
	auto &handle = m_psq[mode][load][lane];
	alloc_handle(&handle, load ? "psq_l" : "psq_st");
	UML_HANDLE(block, *handle);                                             // handle  psq_l/psq_st
	u32 const shift = load ? 16 : 0;
	uml::code_label const unquantized = 1, half = 2, next = 3;
	UML_TEST(block, I4, 7 << shift);                                        // test    i4,7 << shift
	UML_JMPc(block, COND_Z, unquantized);                                   // jmp     unquantized,z
	// Types 1-3 are reserved. The manual doesn't say how they behave;
	// taking a program exception is a guess.
	UML_TEST(block, I4, 4 << shift);                                        // test    i4,4 << shift
	UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_PROGRAM], 0x80000);      // exh     program,0x80000,z
	if (!load)
	{
		UML_MOV(block, mem(&m_core->param0), I4);                           // mov     [param0],i4
		UML_ICOPYFS(block, mem(&m_core->param1), F0);                       // icopyfs [param1],f0
		UML_CALLC(block, quantize, m_core);                                 // callc   quantize,core
		UML_MOV(block, I1, mem(&m_core->param1));                           // mov     i1,[param1]
	}
	UML_TEST(block, I4, 1 << shift);                                        // test    i4,1 << shift
	UML_JMPc(block, COND_NZ, half);                                         // jmp     half,nz
	UML_ADD(block, I0, mem(&m_core->updateaddr), lane);                     // add     i0,[updateaddr],lane
	UML_CALLH(block, *(load ? m_read8 : m_write8)[mode]);                   // callh   read8/write8
	UML_JMP(block, next);                                                   // jmp     next
	UML_LABEL(block, half);                                                 // half:
	UML_ADD(block, I0, mem(&m_core->updateaddr), lane * 2);                 // add     i0,[updateaddr],lane * 2
	UML_CALLH(block, *(load ? m_read16 : m_write16)[mode]);                 // callh   read16/write16
	UML_LABEL(block, next);                                                 // next:
	if (load)
	{
		UML_MOV(block, mem(&m_core->param0), I4);                           // mov     [param0],i4
		UML_MOV(block, mem(&m_core->param1), I0);                           // mov     [param1],i0
		UML_CALLC(block, dequantize, m_core);                               // callc   dequantize,core
		UML_FSCOPYI(block, F0, mem(&m_core->param1));                       // fscopyi f0,[param1]
	}
	UML_RET(block);                                                         // ret

	UML_LABEL(block, unquantized);                                          // unquantized:
	UML_ADD(block, I0, mem(&m_core->updateaddr), lane * 4);                 // add     i0,[updateaddr],lane * 4
	if (load)
	{
		UML_CALLH(block, *m_read32[mode]);                                  // callh   read32
		UML_FSCOPYI(block, F0, I0);                                         // fscopyi f0,i0
	}
	else
	{
		UML_ICOPYFS(block, I1, F0);                                         // icopyfs i1,f0
		UML_CALLH(block, *m_write32[mode]);                                 // callh   write32
	}
	UML_RET(block);                                                         // ret
	block.end();
}


/*-------------------------------------------------
    static_generate_lsw_entries - generate a
    subroutine to perform LSWI/LSWX; one handle
    for each possible register
-------------------------------------------------*/

void ppc_device::static_generate_lsw_entries(int mode)
{
	int regnum;

	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(32 * 30));

	// iterate over all possible registers
	for (regnum = 0; regnum < 32; regnum++)
	{
		char temp[20];

		// allocate a handle
		snprintf(temp, 20, "lsw%d", regnum);
		alloc_handle(&m_lsw[mode][regnum], temp);
		UML_HANDLE(block, *m_lsw[mode][regnum]);                               // handle  lsw<regnum>
		UML_LABEL(block, regnum);                                                       // regnum:
		UML_ADD(block, I0, mem(&m_core->updateaddr), 0);                 // add     i0,[updateaddr],0
		UML_CALLH(block, *m_read8[mode]);                                      // callh   read8
		UML_ROLAND(block, R32(regnum), I0, 24, 0xff000000);                 // roland  reg,i0,24,0xff000000
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 1);                 // add     i0,[updateaddr],1
		UML_CALLH(block, *m_read8[mode]);                                      // callh   read8
		UML_ROLAND(block, I0, I0, 16, 0x00ff0000);                      // roland  i0,i0,16,0x00ff0000
		UML_OR(block, R32(regnum), R32(regnum), I0);                                    // or      reg,i0
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 2);                 // add     i0,[updateaddr],2
		UML_CALLH(block, *m_read8[mode]);                                      // callh   read8
		UML_ROLAND(block, I0, I0, 8, 0x0000ff00);                       // roland  i0,i0,8,0x0000ff00
		UML_OR(block, R32(regnum), R32(regnum), I0);                                    // or      reg,i0
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 3);                 // add     i0,[updateaddr],3
		UML_ADD(block, mem(&m_core->updateaddr), I0, 1);                 // add     [updateaddr],i0,1
		UML_CALLH(block, *m_read8[mode]);                                      // callh   read8
		UML_ROLAND(block, I0, I0, 0, 0x000000ff);                       // roland  i0,i0,0,0x000000ff
		UML_OR(block, R32(regnum), R32(regnum), I0);                                    // or      reg,i0
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_JMP(block, (regnum + 1) % 32);                                                  // jmp     nextreg
	}

	block.end();
}


/*-------------------------------------------------
    static_generate_stsw_entries - generate a
    subroutine to perform LSWI/LSWX; one handle
    for each possible register
-------------------------------------------------*/

void ppc_device::static_generate_stsw_entries(int mode)
{
	// begin generating
	drcuml_block &block(m_drcuml.begin_invariant_block(32 * 30));

	// iterate over all possible registers
	for (int regnum = 0; regnum < 32; regnum++)
	{
		char temp[20];

		// allocate a handle
		snprintf(temp, 20, "stsw%d", regnum);
		alloc_handle(&m_stsw[mode][regnum], temp);
		UML_HANDLE(block, *m_stsw[mode][regnum]);                              // handle  stsw<regnum>
		UML_LABEL(block, regnum);                                                       // regnum:
		UML_ADD(block, I0, mem(&m_core->updateaddr), 0);                 // add     i0,[updateaddr],0
		UML_ROLAND(block, I1, R32(regnum), 8, 0xff);                            // roland  i1,regnum,8,0xff
		UML_CALLH(block, *m_write8[mode]);                                     // callh   write8
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 1);                 // add     i0,[updateaddr],1
		UML_ROLAND(block, I1, R32(regnum), 16, 0xff);                       // roland  i1,regnum,16,0xff
		UML_CALLH(block, *m_write8[mode]);                                     // callh   write8
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 2);                 // add     i0,[updateaddr],2
		UML_ROLAND(block, I1, R32(regnum), 24, 0xff);                       // roland  i1,regnum,24,0xff
		UML_CALLH(block, *m_write8[mode]);                                     // callh   write8
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_ADD(block, I0, mem(&m_core->updateaddr), 3);                 // add     i0,[updateaddr],3
		UML_ADD(block, mem(&m_core->updateaddr), I0, 1);                 // add     [updateaddr],i0,1
		UML_ROLAND(block, I1, R32(regnum), 0, 0xff);                            // roland  i1,regnum,0,0xff
		UML_CALLH(block, *m_write8[mode]);                                     // callh   write8
		UML_SUB(block, mem(&m_core->swcount), mem(&m_core->swcount), 1);  // sub     [swcount],[swcount],1
		UML_RETc(block, COND_Z);                                                                // ret     z
		UML_JMP(block, (regnum + 1) % 32);                                                  // jmp     nextreg
	}

	block.end();
}



/***************************************************************************
    CODE GENERATION
***************************************************************************/

/*-------------------------------------------------
    generate_update_mode - update the mode based
    on the MSR
-------------------------------------------------*/

void ppc_device::generate_update_mode(drcuml_block &block)
{
	// LE in bit 0 of mode
	if (m_flavor == PPC_MODEL_601)
	{
		UML_BFXU(block, I0, SPR32(SPR603_HID0), 3, 1);                      // bfxu    i0,[hid0],3,1
	}
	else
	{
		UML_AND(block, I0, MSR32, MSR_LE);                                  // and     i0,msr,MSR_LE
	}

	// DR (OEA and 403GCX) in bit 1 of mode
	if ((m_cap & PPCCAP_OEA) || m_flavor == PPC_MODEL_403GCX)
	{
		UML_ROLAND(block, I1, MSR32, 29, 0x02);                             // roland  i1,[msr],29,0x02
		UML_OR(block, I0, I0, I1);                                          // or      i0,i0,i1
	}

	// (4XX) in bit 1 of mode
	if (m_cap & PPCCAP_4XX)
	{
		UML_ROLAND(block, I1, MSR32, 30, 0x02);                             // roland  i1,[msr],30,0x02
		UML_OR(block, I0, I0, I1);                                          // or      i0,i0,i1
	}

	// PR in bit 2 of mode
	UML_ROLAND(block, I1, MSR32, 20, 0x04);                                 // roland  i1,[msr],20,0x04
	UML_OR(block, mem(&m_core->mode), I0, I1);                               // or      [mode],i0,i1
}


/*-------------------------------------------------
    generate_update_cycles - generate code to
    subtract cycles from the icount and generate
    an exception if out
-------------------------------------------------*/

void ppc_device::generate_update_cycles(drcuml_block &block, compiler_state *compiler, uml::parameter param, bool allow_exception)
{
	if (compiler->checkbuserror)
		generate_bus_error_check(block, compiler, param);

	// check full interrupts if pending
	if (compiler->checkints)
	{
		uml::code_label skip;

		compiler->checkints = false;
		UML_TEST(block, mem(&m_core->irq_pending), ~0);                                    // test    [irq_pending],0
		UML_JMPc(block, COND_Z, skip = compiler->labelnum++);                                   // jmp     skip,Z
		UML_TEST(block, MSR32, MSR_EE);                                             // test    [msr],MSR_EE
		UML_JMPc(block, COND_Z, skip);                                                      // jmp     skip,Z
		UML_MOV(block, I0, param);                                      // mov     i0,nextpc
		UML_MOV(block, I1, compiler->cycles);                                       // mov     i1,cycles
		UML_CALLH(block, *m_exception_norecover[EXCEPTION_EI]);                    // callh   interrupt_norecover
		UML_LABEL(block, skip);                                                         // skip:
	}

	// account for cycles
	if (compiler->cycles > 0)
	{
		UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), MAPVAR_CYCLES);                // sub     icount,icount,cycles
		UML_MAPVAR(block, MAPVAR_CYCLES, 0);                                                // mapvar  cycles,0
		if (allow_exception)
			UML_EXHc(block, COND_S, *m_out_of_cycles, param);      // exh     out_of_cycles,nextpc
	}
	compiler->cycles = 0;
}


void ppc_device::generate_bus_error_check(drcuml_block &block, compiler_state *compiler, uml::parameter param)
{
	uml::code_label skip, machcheck;

	compiler->checkbuserror = false;
	UML_LOAD(block, I3, &m_bus_error, 0, SIZE_BYTE, SCALE_x1);
	UML_TEST(block, I3, 1);
	UML_JMPc(block, COND_Z, skip = compiler->labelnum++);
	UML_STORE(block, &m_bus_error, 0, 0, SIZE_BYTE, SCALE_x1);
	UML_TEST(block, MSR32, MSR_ME);
	UML_JMPc(block, COND_NZ, machcheck = compiler->labelnum++);
	UML_STORE(block, &m_checkstop, 0, 1, SIZE_BYTE, SCALE_x1);
	UML_MOV(block, mem(&m_core->pc), param);
	save_fast_iregs(block);
	save_fast_fregs(block);
	UML_MOV(block, mem(&m_core->icount), 0);
	UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);
	UML_LABEL(block, machcheck);
	UML_MOV(block, I0, param);
	UML_MOV(block, I1, compiler->cycles);
	UML_CALLH(block, *m_exception_norecover[EXCEPTION_MACHCHECK]);
	UML_LABEL(block, skip);
}


/*-------------------------------------------------
    generate_recompile_if - flush the DRC cache
    baed on a flag.
-------------------------------------------------*/

void ppc_device::generate_recompile_if(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc, uml::parameter flag, int exitcode)
{
	uml::code_label const no_reset = compiler->labelnum++;
	compiler->checkints = false;
	generate_update_cycles(block, compiler, desc->pc + 4, false);          // Update the cycle count until this point
	UML_CMP(block, flag, 0);                                               // cmp     flag,0
	UML_JMPc(block, COND_Z, no_reset);                                     // jz      no_reset
	save_fast_iregs(block);
	save_fast_fregs(block);
	UML_MOV(block, mem(&m_core->pc), desc->pc + 4);                        // mov     [pc],desc->pc+4
	UML_EXIT(block, exitcode);                                             // exit    exitcode
	UML_LABEL(block, no_reset);                                            // no_reset:
}


/*-------------------------------------------------
    generate_translation_check - generate code to
    validate that a block's logical and physical
    mapping is still the same as when it was compiled.
-------------------------------------------------*/

void ppc_device::generate_translation_check(drcuml_block &block, compiler_state *compiler, const opcode_desc *seqhead, uint8_t mode)
{
	if (seqhead->virtual_noop())
	{
		return;
	}
	// Allocate from the permanent cache region (the code region is not
	// writable during execution); released again on cache flush
	auto *const chk = m_drcuml.cache_alloc<ppc_entry_check>();
	if (chk == nullptr)
	{
		// Allocation failed, out of cache
		m_cache_dirty = true;
		return;
	}
	m_entry_checks.push_back(chk);
	chk->ppc = this;
	chk->generation = m_core->m_translation_generation;
	chk->pc = seqhead->pc;

	// Stash the physical address, including the little-endian swizzle
	chk->physpc = seqhead->physpc ^ ((mode & MODE_LITTLE_ENDIAN) ? 4 : 0);

	uml::code_label const gen_current = compiler->labelnum++;

	// the TLB mismatch handler recovers the PC from the map variables
	UML_MAPVAR(block, MAPVAR_PC, seqhead->pc);                             // mapvar  PC,seqhead->pc
	UML_MAPVAR(block, MAPVAR_CYCLES, compiler->cycles);                    // mapvar  CYCLES,compiler->cycles
	UML_LOAD(block, I0, &chk->generation, 0, SIZE_DWORD, SCALE_x1);        // load    i0,chk->generation
	UML_CMP(block, I0, mem(&m_core->m_translation_generation));            // cmp     i0,[m_translation_generation]
	UML_JMPc(block, COND_E, gen_current);                                  // je      gen_current
	UML_CALLC(block, cfunc_ppc_check_translation, chk);                    // callc   ppc_check_translation,chk

	// if the code moved, recompile it
	UML_CMP(block, mem(&m_core->param1), 1);                               // cmp     [param1],1
	UML_EXHc(block, COND_E, *m_nocode, seqhead->pc);                       // exhe    nocode,seqhead->pc

	// if the address does not translate, take the fault and keep the code
	UML_CMP(block, mem(&m_core->param1), 2);                               // cmp     [param1],2
	UML_EXHc(block, COND_E, *m_tlb_mismatch, 0);                           // exhe    tlb_mismatch,0

	// gen_current:
	UML_LABEL(block, gen_current);
}


/*-------------------------------------------------
    generate_checksum_block - generate code to
    validate a sequence of opcodes
-------------------------------------------------*/

void ppc_device::generate_checksum_block(drcuml_block &block, compiler_state *compiler, const opcode_desc *seqhead, const opcode_desc *seqlast)
{
	const opcode_desc *curdesc;
	if (m_drcuml.logging())
		block.append_comment("[Validation for %08X]", seqhead->pc);                        // comment

	// loose verify or single instruction: just compare and fail
	if (!(m_drcoptions & PPCDRC_STRICT_VERIFY) || seqhead->next() == nullptr)
	{
		if (!seqhead->virtual_noop())
		{
			const void *base = m_prptr(seqhead->physpc);
			UML_LOAD(block, I0, base, 0, SIZE_DWORD, SCALE_x4);                 // load    i0,base,dword
			UML_CMP(block, I0, seqhead->opptr);                                // cmp     i0,*opptr
			UML_EXHc(block, COND_NE, *m_nocode, seqhead->pc);              // exne    nocode,seqhead->pc
		}
	}

	// full verification; expect every opcode to match exactly.  A plain sum can
	// falsely pass when code is rewritten with the same opcodes in a different
	// order (e.g. the Mac ROM's 68K emulator recycling its translation buffer),
	// so XOR each fetched opcode with its expected value and OR the differences.
	else
	{
		const void *base = m_prptr(seqhead->physpc);
		UML_LOAD(block, I0, base, 0, SIZE_DWORD, SCALE_x4);
		UML_XOR(block, I0, I0, seqhead->opptr);
		for (curdesc = seqhead->next(); curdesc != seqlast->next(); curdesc = curdesc->next())
		{
			if (!curdesc->virtual_noop())
			{
				base = m_prptr(curdesc->physpc);
				UML_LOAD(block, I1, base, 0, SIZE_DWORD, SCALE_x4);
				UML_XOR(block, I1, I1, curdesc->opptr);
				UML_OR(block, I0, I0, I1);
			}
		}
		UML_CMP(block, I0, 0);
		UML_EXHc(block, COND_NE, *m_nocode, seqhead->pc);
	}
}


/*-------------------------------------------------
    generate_sequence_instruction - generate code
    for a single instruction in a sequence
-------------------------------------------------*/

void ppc_device::generate_sequence_instruction(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	int hotnum;

	// add an entry for the log
	if (m_drcuml.logging() && !desc->virtual_noop())
		log_add_disasm_comment(block, desc->pc, desc->opptr);

	// set the PC map variable
	UML_MAPVAR(block, MAPVAR_PC, desc->pc);                                                 // mapvar  PC,desc->pc

	// accumulate total cycles
	compiler->cycles += desc->cycles;

	// is this a hotspot?
	for (hotnum = 0; hotnum < PPC_MAX_HOTSPOTS; hotnum++)
		if (m_hotspot[hotnum].pc != 0 && desc->pc == m_hotspot[hotnum].pc && desc->opptr == m_hotspot[hotnum].opcode)
		{
			compiler->cycles += m_hotspot[hotnum].cycles;
			break;
		}

	// update the icount map variable
	UML_MAPVAR(block, MAPVAR_CYCLES, compiler->cycles);                                     // mapvar  CYCLES,compiler->cycles

	// if we want a probe, add it here
	if (desc->pc == PROBE_ADDRESS)
	{
		UML_MOV(block, mem(&m_core->pc), desc->pc);                                        // mov     [pc],desc->pc
		UML_CALLC(block, cfunc_printf_probe, (void *)(uintptr_t)desc->pc);                                       // callc   cfunc_printf_probe,desc->pc
	}

	// if we are debugging, call the debugger
	if (debugger_enabled())
	{
		UML_MOV(block, mem(&m_core->pc), desc->pc);                                        // mov     [pc],desc->pc
		save_fast_iregs(block);                                                        // <save fastregs>
		save_fast_fregs(block);
		UML_DEBUG(block, desc->pc);                                                 // debug   desc->pc
	}

	// if we hit an unmapped address, fatal error
	if (desc->compiler_unmapped())
	{
		UML_MOV(block, mem(&m_core->pc), desc->pc);                                        // mov     [pc],desc->pc
		save_fast_iregs(block);                                                        // <save fastregs>
		save_fast_fregs(block);
		UML_EXIT(block, EXECUTE_UNMAPPED_CODE);                                     // exit    EXECUTE_UNMAPPED_CODE
	}

	// if we hit a compiler page fault, it's just like a TLB mismatch
	if (desc->compiler_page_fault())
	{
		if (PRINTF_MMU)
		{
			const char *text = "Compiler page fault @ %08X\n";
			if (sizeof(uintptr_t) == 8)
				UML_DMOV(block, mem(&m_core->format), (uintptr_t)text);                   // mov     [format],text
			else
				UML_MOV(block, mem(&m_core->format), (uintptr_t)text);                    // mov     [format],text
			UML_MOV(block, mem(&m_core->arg0), desc->pc);                        // mov     [arg0],desc->pc
			UML_CALLC(block, cfunc_printf_debug, this);                                      // callc   printf_debug
		}
		UML_EXH(block, *m_tlb_mismatch, 0);                                // exh     tlb_mismatch,0
	}

	// validate our TLB entry at this PC; if we fail, we need to handle it
	// TODO: this code is highly sus based on the PPC architecture manual, but I'll only disable for 601 for now
	if (desc->validate_tlb() && (m_core->mode & MODE_DATA_TRANSLATION) && !(m_cap & PPCCAP_601BAT))
	{
		const vtlb_entry *tlbtable = vtlb_table();

		// If the page's entry can't fetch at compile time (evicted, flushed, or only
		// filled by data accesses so far), fill it for fetch as the TLB mismatch
		// handler would.  Without a fetchable entry the block would get an
		// unconditional mismatch exit, or a compare against a data-only entry.
		if (!(tlbtable[desc->pc >> 12] & (1 << ppccom_fetch_intention())))
			compile_time_tlb_fill(desc->pc);

		if (tlbtable[desc->pc >> 12] != 0)
		{
			if (PRINTF_MMU)
			{
				const char *text = "Checking TLB at @ %08X\n";
				if (sizeof(uintptr_t) == 8)
					UML_DMOV(block, mem(&m_core->format), (uintptr_t)text);                 // mov     [format],text
				else
					UML_MOV(block, mem(&m_core->format), (uintptr_t)text);                  // mov     [format],text
				UML_MOV(block, mem(&m_core->arg0), desc->pc);                               // mov     [arg0],desc->pc
				UML_CALLC(block, cfunc_printf_debug, this);                                 // callc   printf_debug
			}
			// Use a mask to only compare the parts of the TLB that actually matter for possibly recompiling a block
			UML_LOAD(block, I0, &tlbtable[desc->pc >> 12], 0, SIZE_DWORD, SCALE_x4);        // load    i0,tlbtable[desc->pc >> 12],dword
			UML_AND(block, I0, I0, VTLB_MAPPING_MASK);                                      // and     i0,i0,VTLB_MAPPING_MASK
			UML_CMP(block, I0, tlbtable[desc->pc >> 12] & VTLB_MAPPING_MASK);               // cmp     i0,*tlbentry & VTLB_MAPPING_MASK
			UML_EXHc(block, COND_NE, *m_tlb_mismatch, 0);                                   // exh     tlb_mismatch,0,NE
		}

		// otherwise, we generate an unconditional exception
		else
		{
			if (PRINTF_MMU)
			{
				const char *text = "No valid TLB @ %08X\n";
				if (sizeof(uintptr_t) == 8)
					UML_DMOV(block, mem(&m_core->format), (uintptr_t)text);                   // mov     [format],text
				else
					UML_MOV(block, mem(&m_core->format), (uintptr_t)text);                    // mov     [format],text
				UML_MOV(block, mem(&m_core->arg0), desc->pc);                    // mov     [arg0],desc->pc
				UML_CALLC(block, cfunc_printf_debug, this);                                  // callc   printf_debug
			}
			UML_EXH(block, *m_tlb_mismatch, 0);                            // exh     tlb_mismatch,0
		}
	}

	if (desc->invalid_opcode())
	{
		// if this is an invalid opcode, generate the exception now
		UML_EXH(block, *m_exception[EXCEPTION_PROGRAM], 0x80000);
	}
	else if (desc->privileged() && (m_core->mode & MODE_USER))
	{
		// if this is a privileged opcode in user mode, generate the exception
		UML_EXH(block, *m_exception[EXCEPTION_PROGRAM], 0x40000);          // exh    exception_program,0x40000
	}
	else if (!desc->virtual_noop())
	{
		// If this is an FPU instruction and MSR[FP] is clear, generate a "NO FPU" exception.
		// Mac OS uses this for a sort of lazy FPU context switching.
		// Consecutive FP instructions cannot change MSR[FP] or Gekko's
		// HID2. Recheck at each sequence entry, after any other opcode
		// and whenever the debugger could have modified the registers.
		if ((m_cap & PPCCAP_OEA) && is_floating_point_op(desc->opptr))
		{
			if (compiler->checked == fp_check::NONE)
			{
				UML_TEST(block, mem(&m_core->msr), MSROEA_FP);                  // test    [msr],MSROEA_FP
				UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_NOFPU], 0);      // exh     nofpu,0,z
				if (!debugger_enabled())
					compiler->checked = fp_check::FPU;
			}
		}
		else
		{
			compiler->checked = fp_check::NONE;
		}

		if ((m_drcoptions & PPCDRC_BUS_ERROR) && (desc->reads_memory() || desc->writes_memory()))
		{
			UML_STORE(block, &m_bus_error, 0, 0, SIZE_BYTE, SCALE_x1);
			compiler->checkbuserror = true;
		}

		// otherwise, unless this is a virtual no-op, it's a regular instruction
		// compile the instruction
		if (!generate_opcode(block, compiler, desc))
		{
			UML_MOV(block, mem(&m_core->pc), desc->pc);
			UML_MOV(block, mem(&m_core->arg0), desc->opptr);
			UML_CALLC(block, cfunc_unimplemented, this);
		}
		// Gekko replicates scalar single-precision loads and arithmetic
		// results into both lanes. Double-precision operations preserve PS1.
		if (m_cap & PPCCAP_PAIRED_SINGLES)
		{
			u32 const op = desc->opptr;
			u32 const primary = op >> 26;
			u32 const xo = G_XO(op);
			if (primary == 0x30 || primary == 0x31 || primary == 0x3b
					|| (primary == 0x1f && (xo == 535 || xo == 567)) // LFSX, LFSUX
					|| (primary == 0x3f && xo == 12)) // FRSP
				UML_FDMOV(block, mem(&m_core->ps1[G_RD(op)]), F64(G_RD(op)));   // fdmov   ps1(rd),ps0(rd)
		}
		if (compiler->checkbuserror)
			generate_bus_error_check(block, compiler, desc->pc + 4);
	}
}


/*------------------------------------------------------------------
    generate_compute_flags - compute CR0 and/or XER flags
------------------------------------------------------------------*/

void ppc_device::generate_compute_flags(drcuml_block &block, const opcode_desc *desc, int updatecr, uint32_t xermask, int invertcarry)
{
	// modify inputs based on required flags
	if (!DISABLE_FLAG_OPTIMIZATIONS)
	{
		if (!desc->xer_ca_required())
			xermask &= ~XER_CA;
		if (!desc->cr_required(0))
			updatecr = 0;
	}
	const uint32_t xerflags = ((xermask & XER_OV) ? uml::FLAG_V : 0) | ((xermask & XER_CA) ? uml::FLAG_C : 0);

	// easy case: nothing to do
	if (!updatecr && xermask == 0)
		return;

	// semi-easy case: crfield only
	if (xermask == 0)
	{
		UML_GETFLGS(block, I0, FLAG_S | FLAG_Z);                                        // getflgs i0,sz
		UML_LOAD(block, I0, m_sz_cr_table, I0, SIZE_BYTE, SCALE_x1);   // load    i0,sz_cr_table,i0,byte
		UML_OR(block, CR32(0), I0, XERSO32);                                            // or      [cr0],i0,[xerso]
		return;
	}

	// semi-easy case: xer only
	if (!updatecr)
	{
		if (xermask & XER_OV)
		{
			UML_GETFLGS(block, I0, xerflags);                                           // getflgs i0,xerflags
			if (invertcarry && (xermask & XER_CA))
				UML_XOR(block, I0, I0, FLAG_C);                             // xor     i0,i0,FLAG_C
			UML_ROLINS(block, SPR32(SPR_XER), I0, 29, xermask);             // rolins  [xer],i0,29,xermask
			UML_SHR(block, I0, I0, 1);                                      // shr     i0,i0,1
			UML_OR(block, XERSO32, XERSO32, I0);                                        // or      [xerso],i0
		}
		else
		{
			UML_SETc(block, invertcarry ? COND_NC : COND_C, I0);                            // setc    i0,nc/c
			UML_ROLINS(block, SPR32(SPR_XER), I0, 29, XER_CA);              // rolins  [xer],i0,29,XER_CA
		}
		return;
	}

	// tricky case: both
	UML_GETFLGS(block, I0, FLAG_S | FLAG_Z | xerflags);                             // getflgs i0,SZ | xerflags
	UML_LOAD(block, I1, m_sz_cr_table, I0, SIZE_BYTE, SCALE_x1);       // load    i1,sz_cr_table,i0,byte
	if (invertcarry && (xermask & XER_CA))
		UML_XOR(block, I0, I0, FLAG_C);                                     // xor     i0,i0,FLAG_C
	UML_ROLINS(block, SPR32(SPR_XER), I0, 29, xermask);                     // rolins  [xer],i0,29,xermask
	if (xermask & XER_OV)
	{
		UML_ROLAND(block, I0, I0, 31, 1);                               // roland  i0,i0,31,0x0001
		UML_OR(block, XERSO32, XERSO32, I0);                            // or      [xerso],i0
		UML_AND(block, CR32(0), CR32(0), 0xfffffffe);                   // and  [cr0], [cr0], 0xfffffffe (clear SO copy in CR32)
		UML_OR(block, CR32(0), I1, XERSO32);                            // or      [cr0],i1,[xerso]
	}
	else
	{
		UML_AND(block, CR32(0), CR32(0), 0xfffffffe);                   // and  [cr0], [cr0], 0xfffffffe (clear SO copy in CR32)
		UML_OR(block, CR32(0), I1, XERSO32);                            // or      [cr0],i1,[xerso] (OR in new value from XERSO)
	}
}

/*-----------------------------------------------------
    generate_shift_flags - compute S/Z flags for shifts
-------------------------------------------------------*/

void ppc_device::generate_shift_flags(drcuml_block &block, const opcode_desc *desc, uint32_t op)
{
	UML_CMP(block, R32(G_RA(op)), 0);               // cmp ra, #0
	UML_SETc(block, COND_Z, I1);                     // set Z, i1
	UML_SHL(block, I1, I1, 2);                      // shl i1, i1, #2   (i1 now = FLAG_Z)

	UML_SHR(block, I2, R32(G_RA(op)), 28);          // shr i2, ra, #28
	UML_AND(block, I2, I2, FLAG_S);                 // and i2, i2, FLAG_S (i2 now = FLAG_S)
	UML_OR(block, I1, I1, I2);                      // or i1, i1, i2
	UML_LOAD(block, I0, m_sz_cr_table, I1, SIZE_BYTE, SCALE_x1);   // load    i0,sz_cr_table,i0,byte
	UML_OR(block, CR32(0), I0, XERSO32);                                            // or      [cr0],i0,[xerso]
}

/*-------------------------------------------------
    UML generators for double-precision floating
    point condition checking: zero, NaN, infinity, etc.

    FPSCR flags are built in I0 for later use
    by generate_fp_flags.
-------------------------------------------------*/

static void generate_d_set_fpscr(drcuml_block &block, const uml::parameter &flag, int fpscr_bit)
{
	if (fpscr_bit >= 0)
	{
		UML_SHL(block, flag, flag, fpscr_bit);
		UML_OR(block, I0, I0, flag);
	}
}

static void generate_d_is_inf(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src)
{
	UML_DAND(block, dst, src, 0x7fffffffffffffffULL);
	UML_DCMP(block, dst, 0x7ff0000000000000ULL);
	UML_SETc(block, COND_E, dst);
}

static void generate_d_is_nan(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src)
{
	UML_DAND(block, dst, src, 0x7fffffffffffffffULL);
	UML_DCMP(block, dst, 0x7ff0000000000000ULL);
	UML_SETc(block, COND_A, dst);
}

static void generate_d_is_finite(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src)
{
	UML_DAND(block, dst, src, 0x7fffffffffffffffULL);
	UML_DCMP(block, dst, 0x7ff0000000000000ULL);
	UML_SETc(block, COND_B, dst);
}

static void generate_d_is_zero(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src)
{
	UML_DTEST(block, src, 0x7fffffffffffffffULL);
	UML_SETc(block, COND_Z, dst);
}

static void generate_d_sign(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src)
{
	UML_DTEST(block, src, 0x8000000000000000ULL);
	UML_SETc(block, COND_NZ, dst);
}

static void generate_d_is_snan(drcuml_block &block, const uml::parameter &dst, const uml::parameter &src, const uml::parameter &tmp)
{
	UML_DAND(block, dst, src, 0x7fffffffffffffffULL);
	UML_DCMP(block, dst, 0x7ff0000000000000ULL);
	UML_SETc(block, COND_A, dst);                        // is a NaN
	UML_DTEST(block, src, 0x0008000000000000ULL);
	UML_SETc(block, COND_Z, tmp);                        // quiet bit clear
	UML_AND(block, dst, dst, tmp);                       // signaling NaN
	generate_d_set_fpscr(block, dst, FPSCR_VXSNAN_BIT);
}

/*-------------------------------------------------
    static_generate_fpscr_finish - finally applies
    the FPSCR bits

    I0 = accumulated FPSCR bits to apply
    I1 = result of the operation
-------------------------------------------------*/

void ppc_device::static_generate_fpscr_finish()
{
	drcuml_block &block(m_drcuml.begin_invariant_block(100));
	uml::code_label label = 1;
	uml::code_label const lab_nan = label++;
	uml::code_label const lab_inf = label++;
	uml::code_label const lab_zero = label++;
	uml::code_label const lab_denorm = label++;
	uml::code_label const lab_done = label++;

	alloc_handle(&m_fpscr_finish, "fpscr_finish");
	UML_HANDLE(block, *m_fpscr_finish);

	// OR in the new exception bits; latch FX on a 0->1 transition
	UML_MOV(block, I2, FPSCR32);                                                // I2 = old fpscr
	UML_OR(block, I3, I2, I0);                                                  // I3 = fpscr | newexc
	UML_CMP(block, I3, I2);
	UML_SETc(block, COND_NE, I4);                                               // a new exception bit raised?
	UML_SHL(block, I4, I4, 31);                                                 // -> FPSCR_FX
	UML_OR(block, I2, I3, I4);

	// VX = OR of all the invalid-operation sub-bits
	UML_TEST(block, I2, FPSCR_VX_ANY);
	UML_SETc(block, COND_NZ, I4);
	UML_SHL(block, I4, I4, 29);
	UML_AND(block, I2, I2, ~uint32_t(FPSCR_VX));
	UML_OR(block, I2, I2, I4);

	// FEX = any (exception bit AND its enable)
	UML_AND(block, I4, I2, FPSCR_ENABLE_MASK);
	UML_SHL(block, I4, I4, 22);                                                    // exception enables are 22 bits left of the exception itself
	UML_AND(block, I4, I4, I2);
	UML_TEST(block, I4, FPSCR_X_MASK);
	UML_SETc(block, COND_NZ, I4);
	UML_SHL(block, I4, I4, 30);
	UML_AND(block, I2, I2, ~uint32_t(FPSCR_FEX));
	UML_OR(block, I2, I2, I4);

	// update FPRF from the result (i1 = raw bits)
	// start off checking NaN and infinity
	UML_AND(block, I2, I2, ~uint32_t(FPRF_MASK));                                  // clear FPRF field
	UML_DAND(block, I0, I1, 0x7fffffffffffffffULL);                                // i0 = absolute value of result
	UML_DCMP(block, I0, 0x7ff0000000000000ULL);                                    // IEEE infinity constant
	UML_JMPc(block, COND_A, lab_nan);                                              // > infinity is NaN
	UML_JMPc(block, COND_E, lab_inf);                                              // = infinity

	// check for zero
	UML_DCMP(block, I0, 0);
	UML_JMPc(block, COND_E, lab_zero);

	// check for denormal
	UML_DCMP(block, I0, 0x0010000000000000ULL);
	UML_JMPc(block, COND_B, lab_denorm);                                           // if i0 < the minimum normal it's denormal

	// check normalized
	UML_MOV(block, I4, FPRF_POS_NORMAL);
	UML_DTEST(block, I1, 0x8000000000000000ULL);
	UML_MOVc(block, COND_NZ, I4, FPRF_NEG_NORMAL);
	UML_JMP(block, lab_done);

	UML_LABEL(block, lab_denorm);                                                  // denorm:
	UML_MOV(block, I4, FPRF_POS_DENORM);
	UML_DTEST(block, I1, 0x8000000000000000ULL);
	UML_MOVc(block, COND_NZ, I4, FPRF_NEG_DENORM);
	UML_JMP(block, lab_done);

	UML_LABEL(block, lab_zero);                                                    // zero:
	UML_MOV(block, I4, FPRF_POS_ZERO);
	UML_DTEST(block, I1, 0x8000000000000000ULL);
	UML_MOVc(block, COND_NZ, I4, FPRF_NEG_ZERO);
	UML_JMP(block, lab_done);

	UML_LABEL(block, lab_inf);                                                    // inf:
	UML_MOV(block, I4, FPRF_POS_INF);
	UML_DTEST(block, I1, 0x8000000000000000ULL);
	UML_MOVc(block, COND_NZ, I4, FPRF_NEG_INF);
	UML_JMP(block, lab_done);

	UML_LABEL(block, lab_nan);                                                    // nan:
	UML_MOV(block, I4, FPRF_QUIET_NAN);

	UML_LABEL(block, lab_done);                                                   // done:
	UML_OR(block, I2, I2, I4);                                                    // I2 |= I4 (merge FPRF value into FPSCR)

	UML_MOV(block, FPSCR32, I2);                                                  // MOV FPSCR32, I2
	UML_RET(block);

	block.end();
}

/*-------------------------------------------------
    FPU invalid operation detection functions.  Each
    opcode does this slightly differently (annoyingly)
    so we have several of these functions.  Still
    less annoying than a single function that takes
    7 bools or something though.

    The output of all of these functions is:
    I0 = accumulated FPSCR flags
    I8 = 1 if any operand was infinity
-------------------------------------------------*/

static void generate_fp_invalid_addsub(drcuml_block &block, bool subtract)
{
	using namespace uml;
	UML_MOV(block, I0, 0);                                        // mov     i0,0
	generate_d_is_snan(block, I8, I2, I9);                        // set VXSNAN if either operand is SNaN
	generate_d_is_snan(block, I8, I3, I9);
	generate_d_is_inf(block, I4, I2);                             // I4 = operand A is infinity
	generate_d_is_inf(block, I8, I3);                             // I8 = operand B is infinity

	// VXISI: both operands are infinity and the signs of the operands do/don't match
	generate_d_sign(block, I9, I2);                               // operand A sign to I9
	generate_d_sign(block, I1, I3);                               // operand B sign to I1
	UML_XOR(block, I9, I9, I1);                                   // do the signs of the operands differ?

	// The only difference between fadd and fsub is if VXISI is set for matching or not-matching signs
	if (subtract)
	{
		UML_XOR(block, I9, I9, 1);
	}
	UML_AND(block, I1, I4, I8);                                 // both operands infinity
	UML_AND(block, I1, I1, I9);                                 // ...with the offending sign combination
	UML_ROLINS(block, I0, I1, FPSCR_VXISI_BIT, FPSCR_VXISI);

	UML_OR(block, I8, I4, I8);                                  // I8 = either operand was infinity
}

static void generate_fp_invalid_mul(drcuml_block &block)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	generate_d_is_snan(block, I8, I2, I9);
	generate_d_is_snan(block, I8, I4, I9);

	generate_d_is_inf(block, I1, I2);                          // I1 = operand A is infinity
	generate_d_is_inf(block, I8, I4);                          // I8 = operand C is infinity

	// VXIMZ: one operand is infinity and the other is zero
	generate_d_is_zero(block, I9, I4);
	UML_AND(block, I9, I9, I1);
	generate_d_is_zero(block, I4, I2);
	UML_AND(block, I4, I4, I8);
	UML_OR(block, I9, I9, I4);                                  // I9 = the final VXIMZ flag
	UML_ROLINS(block, I0, I9, FPSCR_VXIMZ_BIT, FPSCR_VXIMZ);

	UML_OR(block, I8, I8, I1);                                  // I8 = either operand was infinity
}

static void generate_fp_invalid_div(drcuml_block &block, const uml::parameter &fa, const uml::parameter &fb)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	UML_ICOPYFD(block, I2, fa);
	UML_ICOPYFD(block, I3, fb);

	// calculate VXSNAN first
	generate_d_is_snan(block, I8, I2, I9);
	generate_d_is_snan(block, I8, I3, I9);

	// now check infinity for VXIDI and VXIDZ
	generate_d_is_inf(block, I4, I2);
	generate_d_is_inf(block, I1, I3);

	// VXIDI: both operands are infinity
	UML_AND(block, I8, I4, I1);
	UML_ROLINS(block, I0, I8, FPSCR_VXIDI_BIT, FPSCR_VXIDI);

	// VXZDZ: both operands are zero
	generate_d_is_zero(block, I8, I2);
	generate_d_is_zero(block, I9, I3);
	UML_AND(block, I8, I8, I9);
	UML_ROLINS(block, I0, I8, FPSCR_VXZDZ_BIT, FPSCR_VXZDZ);

	// ZX: non-infinite nonzero divided by 0
	generate_d_is_zero(block, I8, I3);
	generate_d_is_zero(block, I9, I2);
	UML_XOR(block, I9, I9, 1);
	UML_AND(block, I8, I8, I9);
	generate_d_is_finite(block, I9, I2);
	UML_AND(block, I8, I8, I9);
	UML_ROLINS(block, I0, I8, FPSCR_ZX_BIT, FPSCR_ZX);

	UML_OR(block, I8, I4, I1);
}

static void generate_fp_invalid_sqrt(drcuml_block &block, const uml::parameter &fb, bool reciprocal)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	UML_ICOPYFD(block, I3, fb);
	generate_d_is_snan(block, I8, I3, I9);
	generate_d_is_nan(block, I8, I3);
	UML_XOR(block, I8, I8, 1);

	generate_d_sign(block, I9, I3);
	UML_AND(block, I8, I8, I9);

	generate_d_is_zero(block, I9, I3);
	UML_XOR(block, I9, I9, 1);
	UML_AND(block, I8, I8, I9);
	UML_ROLINS(block, I0, I8, FPSCR_VXSQRT_BIT, FPSCR_VXSQRT);
	if (reciprocal)
	{
		generate_d_is_zero(block, I8, I3);
		generate_d_set_fpscr(block, I8, FPSCR_ZX_BIT);
	}
	generate_d_is_inf(block, I8, I3);
}

static void generate_fp_invalid_res(drcuml_block &block, const uml::parameter &fb)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	UML_ICOPYFD(block, I3, fb);
	generate_d_is_snan(block, I8, I3, I9);
	generate_d_is_zero(block, I8, I3);
	generate_d_set_fpscr(block, I8, FPSCR_ZX_BIT);
	generate_d_is_inf(block, I8, I3);
}

static void generate_fp_invalid_madd(drcuml_block &block)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	generate_d_is_snan(block, I8, I2, I9);
	generate_d_is_snan(block, I8, I3, I9);
	generate_d_is_snan(block, I8, I4, I9);

	// get the infinity flags for operands A and C in advance
	generate_d_is_inf(block, I1, I2);
	generate_d_is_inf(block, I8, I4);

	// as with plain multiply, VXIMZ is set if one multiplicand is infinity and the
	// other is zero.  Check both combinations.
	generate_d_is_zero(block, I9, I4);
	UML_AND(block, I9, I9, I1);

	generate_d_is_zero(block, I4, I2);
	UML_AND(block, I4, I4, I8);

	// did either combination of operands happen?
	UML_OR(block, I9, I9, I4);
	UML_ROLINS(block, I0, I9, FPSCR_VXIMZ_BIT, FPSCR_VXIMZ);

	// we already have the inf flag for operands A and C
	UML_OR(block, I8, I8, I1);
	// and finally let's get operand B in on this
	generate_d_is_inf(block, I9, I3);
	UML_OR(block, I8, I8, I9);
}

static void generate_fp_invalid_rsp(drcuml_block &block, const uml::parameter &fb)
{
	using namespace uml;
	UML_MOV(block, I0, 0);
	UML_ICOPYFD(block, I3, fb);
	generate_d_is_snan(block, I8, I3, I9);
	generate_d_is_inf(block, I8, I3);
}


/*-------------------------------------------------
    generate_fp_overflow - add OX to I0 if the
    result is infinite, no input was infinite (I8)
    and division by zero was not the cause.
    Leave the result bits in I1 for fpscr_finish.
-------------------------------------------------*/

static void generate_fp_overflow(drcuml_block &block, const uml::parameter &result)
{
	using namespace uml;
	UML_ICOPYFD(block, I1, result);                              // icopyfd i1,result
	generate_d_is_inf(block, I9, I1);                            // I9 = result is infinity
	UML_XOR(block, I2, I8, 1);                                   // I2 = 1 if no operand was infinity
	UML_AND(block, I9, I9, I2);                                  // I9 &= I2
	UML_TEST(block, I0, FPSCR_ZX);                               // is the ZX flag set? (divide by zero)?
	UML_SETc(block, COND_Z, I2);                                 // I2 = 1 if ZX is clear
	UML_AND(block, I9, I9, I2);                                  // I9 &= I2
	UML_ROLINS(block, I0, I9, FPSCR_OX_BIT, FPSCR_OX);           // set FPSCR_OX in I0 if I9 is set
}


void ppc_device::generate_fp_flags(drcuml_block &block, const opcode_desc *desc)
{
	uint32_t const op = desc->opptr;
	generate_fp_overflow(block, F64(G_RD(op)));
	UML_CALLH(block, *m_fpscr_finish);

	// set CR1 based on FPSCR flags FX, FEX, VX, and OX
	if (op & M_RC)
	{
		UML_ROLAND(block, CR32(1), FPSCR32, 4, 0x0f);
	}
}

/*-------------------------------------------------
    Keep the operand checks for non-finite results
    out of the generated instruction stream.

    F0: the rounded result
    I2/I3/I4: the original operands A/B/C, respectively
-------------------------------------------------*/

void ppc_device::static_generate_fp_arithmetic()
{
	auto const generate = [this](uml::code_handle *&handle, const char *name, auto check)
	{
		drcuml_block &block(m_drcuml.begin_invariant_block(100));
		alloc_handle(&handle, name);
		UML_HANDLE(block, *handle);                 // handle  name
		check(block);
		generate_fp_overflow(block, uml::F0);
		UML_CALLH(block, *m_fpscr_finish);          // callh   fpscr_finish
		UML_RET(block);                             // ret
		block.end();
	};

	generate(m_fp_add, "fp_add", [](drcuml_block &block) { generate_fp_invalid_addsub(block, false); });
	generate(m_fp_sub, "fp_sub", [](drcuml_block &block) { generate_fp_invalid_addsub(block, true); });
	generate(m_fp_mul, "fp_mul", generate_fp_invalid_mul);
	generate(m_fp_madd, "fp_madd", generate_fp_invalid_madd);
}


bool ppc_device::generate_fp_arithmetic(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	using namespace uml;
	uint32_t const op = desc->opptr;
	uint32_t const func = G_XO(op) & 0x1f;
	uml::code_handle *special;

	// The destination may alias any source. Keep the result in F0 until
	// we know whether we need the original operands to set exception bits.
	switch (func)
	{
		case 0x15:  // FADD(S)
			UML_FDADD(block, F0, F64(G_RA(op)), F64(G_RB(op)));                 // fdadd   f0,ra,rb
			special = m_fp_add;
			break;

		case 0x14:  // FSUB(S)
			UML_FDSUB(block, F0, F64(G_RA(op)), F64(G_RB(op)));                 // fdsub   f0,ra,rb
			special = m_fp_sub;
			break;

		case 0x19:  // FMUL(S)
			UML_FDMUL(block, F0, F64(G_RA(op)), F64(G_REGC(op)));               // fdmul   f0,ra,rc
			special = m_fp_mul;
			break;

		case 0x1c:  // FMSUB(S)
		case 0x1d:  // FMADD(S)
		case 0x1e:  // FNMSUB(S)
		case 0x1f:  // FNMADD(S)
			UML_FDMUL(block, F0, F64(G_RA(op)), F64(G_REGC(op)));               // fdmul   f0,ra,rc
			if (func & 1)
				UML_FDADD(block, F0, F0, F64(G_RB(op)));                        // fdadd   f0,f0,rb
			else
				UML_FDSUB(block, F0, F0, F64(G_RB(op)));                        // fdsub   f0,f0,rb
			special = m_fp_madd;
			break;

		default:
			return false;
	}

	if ((op >> 26) == 0x3b && (m_drcoptions & PPCDRC_ACCURATE_SINGLES))
		UML_FDRNDS(block, F0, F0);                                              // fdrnds  f0,f0

	// FNMSUB and FNMADD negate the rounded result of FMSUB and FMADD,
	// so terms that cancel give -0.
	bool const negate = func >= 0x1e;
	if (negate)
		UML_FDNEG(block, F0, F0);                                               // fdneg   f0,f0

	// For these operations, an invalid input combination or a signalling
	// NaN produces NaN, and overflow can produce infinity after rounding.
	// A finite result therefore needs none of the operand checks above.
	uml::code_label const nonfinite = compiler->labelnum++;
	uml::code_label const classify = compiler->labelnum++;
	uml::code_label const done = compiler->labelnum++;
	UML_ICOPYFD(block, I1, F0);                                                 // icopyfd i1,f0
	UML_DAND(block, I2, I1, 0x7fffffffffffffffULL);                             // dand    i2,i1,0x7fffffffffffffff
	UML_DCMP(block, I2, 0x7ff0000000000000ULL);                                 // dcmp    i2,0x7ff0000000000000
	UML_JMPc(block, COND_AE, nonfinite);                                        // jmp     nonfinite,ae

	// Normal result with exceptions masked. Preserve sticky flags, clear
	// FEX, recompute VX from its causes, and set FPRF from the sign.
	UML_DCMP(block, I2, 0x0010000000000000ULL);                                 // dcmp    i2,0x0010000000000000
	UML_JMPc(block, COND_B, classify);                                          // jmp     classify,b
	UML_TEST(block, FPSCR32, FPSCR_ENABLE_MASK);                                // test    [fpscr],FPSCR_ENABLE_MASK
	UML_JMPc(block, COND_NZ, classify);                                         // jmp     classify,nz
	UML_MOV(block, I3, FPRF_POS_NORMAL);                                        // mov     i3,FPRF_POS_NORMAL
	UML_DTEST(block, I1, 0x8000000000000000ULL);                                // dtest   i1,0x8000000000000000
	UML_MOVc(block, COND_NZ, I3, FPRF_NEG_NORMAL);                              // mov     i3,FPRF_NEG_NORMAL,nz
	UML_AND(block, I2, FPSCR32, ~uint32_t(FPRF_MASK | FPSCR_FEX | FPSCR_VX));   // and     i2,[fpscr],~(FPRF_MASK | FPSCR_FEX | FPSCR_VX)
	UML_TEST(block, I2, FPSCR_VX_ANY);                                          // test    i2,FPSCR_VX_ANY
	UML_SETc(block, COND_NZ, I0);                                               // set     i0,nz
	UML_ROLINS(block, I2, I0, 29, FPSCR_VX);                                    // rolins  i2,i0,29,FPSCR_VX
	UML_OR(block, FPSCR32, I2, I3);                                             // or      [fpscr],i2,i3
	UML_JMP(block, done);                                                       // jmp     done

	// Signed zero, denormals and enabled exceptions still need the full
	// result classification and summary calculation, with no new flags.
	UML_LABEL(block, classify);                                                 // classify:
	UML_MOV(block, I0, 0);                                                      // mov     i0,0
	UML_CALLH(block, *m_fpscr_finish);                                          // callh   fpscr_finish
	UML_JMP(block, done);                                                       // jmp     done

	UML_LABEL(block, nonfinite);                                                // nonfinite:
	if (negate)
	{
		// a NaN keeps its sign
		uml::code_label const infinite = compiler->labelnum++;
		UML_DCMP(block, I2, 0x7ff0000000000000ULL);                             // dcmp    i2,0x7ff0000000000000
		UML_JMPc(block, COND_E, infinite);                                      // jmp     infinite,e
		UML_FDNEG(block, F0, F0);                                               // fdneg   f0,f0
		UML_LABEL(block, infinite);                                             // infinite:
	}
	UML_ICOPYFD(block, I2, F64(G_RA(op)));                                      // icopyfd i2,ra
	if (func != 0x19)
		UML_ICOPYFD(block, I3, F64(G_RB(op)));                                  // icopyfd i3,rb
	if (func == 0x19 || func >= 0x1c)
		UML_ICOPYFD(block, I4, F64(G_REGC(op)));                                // icopyfd i4,rc
	UML_CALLH(block, *special);                                                 // callh   special

	UML_LABEL(block, done);                                                     // done:
	UML_FDMOV(block, F64(G_RD(op)), F0);                                        // fdmov   rd,f0
	if (op & M_RC)
		UML_ROLAND(block, CR32(1), FPSCR32, 4, 0x0f);                           // roland  cr(1),[fpscr],4,0x0f
	return true;
}


/*-------------------------------------------------
    generate_set_fmod - set the host FP rounding
    mode from based on FPSCR.  Must be re-emitted
    after opcodes that change FPSCR.
-------------------------------------------------*/

void ppc_device::generate_set_fmod(drcuml_block &block)
{
	UML_AND(block, I0, FPSCR32, 3);                                            // and     i0,fpscr,3
	UML_LOAD(block, I0, &m_fpmode[0], I0, SIZE_BYTE, SCALE_x1);                // load    i0,fpmode,i0,byte
	UML_SETFMOD(block, I0);                                                    // setfmod i0
}

/*-------------------------------------------------
    generate_branch - generate an unconditional
    branch
-------------------------------------------------*/

void ppc_device::generate_branch(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc, int source, uint8_t link)
{
	compiler_state compiler_temp = *compiler;
	uint32_t *srcptr = &m_core->spr[source];

	// set the link if needed
	if (link)
	{
		if (desc->targetpc == BRANCH_TARGET_DYNAMIC && source == SPR_LR)
		{
			UML_MOV(block, mem(&m_core->tempaddr), mem(srcptr));                     // mov     [tempaddr],[lr]
			srcptr = &m_core->tempaddr;
		}
		UML_MOV(block, SPR32(SPR_LR), desc->pc + 4);                                    // mov     [lr],desc->pc + 4
	}

	// Mac OS X kernel panics go to a weird loop where multiple BRAs chain to
	// form an infinite loop rather than the typical BRA self.  This causes
	// our branch folding to make an entire compilation block have zero cycles,
	// which locks up the MAME process.  Detect that and mitigate it.
	if (compiler_temp.cycles == 0)
	{
		compiler_temp.cycles = 1;
		UML_MAPVAR(block, MAPVAR_CYCLES, compiler_temp.cycles);
	}

	// update the cycles and jump through the hash table to the target
	if (desc->targetpc != BRANCH_TARGET_DYNAMIC)
	{
		generate_update_cycles(block, &compiler_temp, desc->targetpc, true);       // <subtract cycles>
		if (desc->intrablock_branch())
			UML_JMP(block, desc->targetpc | 0x80000000);                                    // jmp     desc->targetpc | 0x80000000
		else
			UML_HASHJMP(block, m_core->mode, desc->targetpc, *m_nocode);
																							// hashjmp <mode>,desc->targetpc,nocode
	}
	else
	{
		// The low two bits of LR/CTR are ignored when they are used as a branch target.  Clear
		// them before the target is used as the next PC anywhere: an interrupt delivered here
		// (SRR0) or an out-of-cycles exit would otherwise resume at the unmasked address and
		// execute from an odd PC.  Mac OS X 10.1 and later lean heavily on this. (possibly stashing
		// data in those low bits?)
		UML_AND(block, I0, mem(srcptr), 0xFFFFFFFC);      // and     i0,[src],0xFFFFFFFC
		generate_update_cycles(block, &compiler_temp, uml::I0, true);                  // <subtract cycles>
		UML_HASHJMP(block, m_core->mode, I0, *m_nocode);  // hashjmp <mode>,i0,nocode
	}

	// update the label
	compiler->labelnum = compiler_temp.labelnum;

	// reset the mapvar to the current cycles
	UML_MAPVAR(block, MAPVAR_CYCLES, compiler->cycles);                                     // mapvar  CYCLES,compiler->cycles
}


/*-------------------------------------------------
    generate_branch_bo - generate a conditional
    branch based on the BO and BI fields
-------------------------------------------------*/

void ppc_device::generate_branch_bo(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc, uint32_t bo, uint32_t bi, int source, int link)
{
	uml::code_label skip = compiler->labelnum++;

	if (!(bo & 0x04))
	{
		UML_SUB(block, SPR32(SPR_CTR), SPR32(SPR_CTR), 1);                              // sub   [ctr],[ctr],1
		UML_JMPc(block, (bo & 0x02) ? COND_NZ : COND_Z, skip);                                  // jmp   skip,nz/z
	}
	if (!(bo & 0x10))
	{
		UML_TEST(block, CR32(bi / 4), 8 >> (bi % 4));                                   // test  cr32(bi/4),8 >> (bi % 4)
		UML_JMPc(block, (bo & 0x08) ? COND_Z : COND_NZ, skip);                                  // jmp   skip,z/nz
	}
	generate_branch(block, compiler, desc, source, link);                              // <branch>
	UML_LABEL(block, skip);                                                             // skip:

	// xxxL variants must update LR even if the branch is not taken.
	// Mac OS 9 boot loader:
	// 00120014: beql      0x00120310
	// 00120018: mfspr     r9,lr                ; LR is 0 on entry
	// 0012001C: addi      r9,r9,-0x0018        ; ...and must be 0x120000 after this or a nanokernel panic occurs
	if (link)
	{
		UML_MOV(block, SPR32(SPR_LR), desc->pc + 4);                                    // mov     [lr],desc->pc + 4
	}
}


/*-------------------------------------------------
    generate_opcode - generate code for a specific
    opcode
-------------------------------------------------*/

bool ppc_device::generate_opcode(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	uint32_t op = desc->opptr;
	uint32_t opswitch = op >> 26;

	switch (opswitch)
	{
		case 0x02:  // TDI - 64-bit only
		case 0x1e:  // 0x1e group - 64-bit only
		case 0x3a:  // 0x3a group - 64-bit only
		case 0x3e:  // 0x3e group - 64-bit only
			return false;

		case 0x03:  // TWI
			UML_CMP(block, R32(G_RA(op)), (int16_t)G_SIMM(op));                           // cmp     ra,simm
			if (G_TO(op) & 0x10)
				UML_EXHc(block, COND_L, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,l
			if (G_TO(op) & 0x08)
				UML_EXHc(block, COND_G, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,g
			if (G_TO(op) & 0x04)
				UML_EXHc(block, COND_E, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,e
			if (G_TO(op) & 0x02)
				UML_EXHc(block, COND_B,  *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,b
			if (G_TO(op) & 0x01)
				UML_EXHc(block, COND_A,  *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,a
			return true;

		case 0x07:  // MULLI
			UML_MULSLW(block, R32(G_RD(op)), R32(G_RA(op)), (int16_t)G_SIMM(op));
			return true;

		case 0x9:  // DOZI (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			UML_MOV(block, I0, (int32_t)(int16_t)G_SIMM(op));   // I0 = sign extend of the SIMM field
			UML_CMP(block, R32(G_RA(op)), I0);            // cmp ra, SIMM
			UML_JMPc(block, COND_L, compiler->labelnum); // bl 0:

			UML_XOR(block, R32(G_RD(op)), R32(G_RD(op)), R32(G_RD(op))); // xor rd, rd, rd (rd = 0)
			UML_JMP(block, compiler->labelnum + 1);                      // jmp 1:

			UML_LABEL(block, compiler->labelnum++); // 0:
			UML_SUB(block, R32(G_RD(op)), I0, R32(G_RA(op))); // rd = SIMM - ra

			UML_LABEL(block, compiler->labelnum++); // 1:
			return true;

		case 0x0e:  // ADDI
			UML_ADD(block, R32(G_RD(op)), R32Z(G_RA(op)), (int16_t)G_SIMM(op));           // add     rd,ra,simm
			return true;

		case 0x0f:  // ADDIS
			UML_ADD(block, R32(G_RD(op)), R32Z(G_RA(op)), G_SIMM(op) << 16);            // add     rd,ra,simm << 16
			return true;

		case 0x0a:  // CMPLI
			UML_CMP(block, R32(G_RA(op)), G_UIMM(op));                                  // cmp     ra,uimm
			UML_GETFLGS(block, I0, FLAG_Z | FLAG_C);                                    // getflgs i0,zc
			UML_LOAD(block, I0, m_cmpl_cr_table, I0, SIZE_BYTE, SCALE_x1);// load    i0,cmpl_cr_table,i0,byte
			UML_OR(block, CR32(G_CRFD(op)), I0, XERSO32);                               // or      [crn],i0,[xerso]
			return true;

		case 0x0b:  // CMPI
			UML_CMP(block, R32(G_RA(op)), (int16_t)G_SIMM(op));                           // cmp     ra,uimm
			UML_GETFLGS(block, I0, FLAG_Z | FLAG_V | FLAG_C | FLAG_S);                          // getflgs i0,zvcs
			UML_LOAD(block, I0, m_cmp_cr_table, I0, SIZE_BYTE, SCALE_x1);// load    i0,cmp_cr_table,i0,byte
			UML_OR(block, CR32(G_CRFD(op)), I0, XERSO32);                               // or      [crn],i0,[xerso]
			return true;

		case 0x08:  // SUBFIC
			UML_SUB(block, R32(G_RD(op)), (int16_t)G_SIMM(op), R32(G_RA(op)));            // sub     rd,simm,ra
			generate_compute_flags(block, desc, false, XER_CA, true);                  // <update flags>
			return true;

		case 0x0c:  // ADDIC
			UML_ADD(block, R32(G_RD(op)), R32(G_RA(op)), (int16_t)G_SIMM(op));            // add     rd,ra,simm
			generate_compute_flags(block, desc, false, XER_CA, false);                 // <update flags>
			return true;

		case 0x0d:  // ADDIC.
			UML_ADD(block, R32(G_RD(op)), R32(G_RA(op)), (int16_t)G_SIMM(op));            // add     rd,ra,simm
			generate_compute_flags(block, desc, true, XER_CA, false);                  // <update flags>
			return true;

		case 0x10:  // BCx
			generate_branch_bo(block, compiler, desc, G_BO(op), G_BI(op), 0, op & M_LK);// <branch conditional>
			return true;

		case 0x11:  // SC
			UML_MAPVAR(block, MAPVAR_PC, desc->pc + 4);                                     // mapvar  PC,desc->pc+4
			UML_EXH(block, *m_exception[EXCEPTION_SYSCALL], 0);            // exh     syscall,0
			return true;

		case 0x12:  // Bx
			generate_branch(block, compiler, desc, 0, op & M_LK);                      // <branch>
			return true;

		case 0x13:  // 0x13 group
			return generate_instruction_13(block, compiler, desc);                     // <group13>

		case 0x14:  // RLWIMIx
			UML_ROLINS(block, R32(G_RA(op)), R32(G_RS(op)), G_SH(op), compute_rlw_mask(G_MB(op), G_ME(op)));
																							// rolins ra,rs,sh,mask
			if (op & M_RC)
				generate_compute_flags(block, desc, true, 0, false);                   // <update flags>
			return true;

		case 0x15:  // RLWINMx
			UML_ROLAND(block, R32(G_RA(op)), R32(G_RS(op)), G_SH(op), compute_rlw_mask(G_MB(op), G_ME(op)));
																							// roland ra,rs,sh,mask
			if (op & M_RC)
				generate_compute_flags(block, desc, true, 0, false);                   // <update flags>
			return true;

		case 0x17:  // RLWNMx
			UML_ROLAND(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)), compute_rlw_mask(G_MB(op), G_ME(op)));
																							// roland ra,rs,rb,mask
			if (op & M_RC)
				generate_compute_flags(block, desc, true, 0, false);                   // <update flags>
			return true;

		case 0x18:  // ORI
			UML_OR(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op));                    // or      ra,rs,uimm
			return true;

		case 0x19:  // ORIS
			UML_OR(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op) << 16);              // or      ra,rs,uimm << 16
			return true;

		case 0x1a:  // XORI
			UML_XOR(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op));                   // xor     ra,rs,uimm
			return true;

		case 0x1b:  // XORIS
			UML_XOR(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op) << 16);         // xor     ra,rs,uimm << 16
			return true;

		case 0x1c:  // ANDI.
			UML_AND(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op));                   // and     ra,rs,uimm
			generate_compute_flags(block, desc, true, 0, false);                       // <update flags>
			return true;

		case 0x1d:  // ANDIS.
			UML_AND(block, R32(G_RA(op)), R32(G_RS(op)), G_UIMM(op) << 16);         // and  ra,rs,uimm << 16
			generate_compute_flags(block, desc, true, 0, false);                       // <update flags>
			return true;

		case 0x1f:  // 0x1f group
			return generate_instruction_1f(block, compiler, desc);                     // <group1f>

		case 0x22:  // LBZ
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read8[m_core->mode]);                   // callh   read8
			UML_AND(block, R32(G_RD(op)), I0, 0xff);                                // and     rd,i0,0xff
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x28:  // LHZ
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_AND(block, R32(G_RD(op)), I0, 0xffff);                          // and     rd,i0,0xffff
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2a:  // LHA
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_SEXT(block, R32(G_RD(op)), I0, SIZE_WORD);                                  // sext    rd,i0,word
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x20:  // LWZ
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_MOV(block, R32(G_RD(op)), I0);                                          // mov     rd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x23:  // LBZU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read8[m_core->mode]);                   // callh   read8
			UML_AND(block, R32(G_RD(op)), I0, 0xff);                                // and     rd,i0,0xff
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x29:  // LHZU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_AND(block, R32(G_RD(op)), I0, 0xffff);                          // and     rd,i0,0xffff
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2b:  // LHAU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_SEXT(block, R32(G_RD(op)), I0, SIZE_WORD);                                  // sext    rd,i0,word
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x21:  // LWZU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_MOV(block, R32(G_RD(op)), I0);                                          // mov     rd,i0
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x26:  // STB
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_AND(block, I1, R32(G_RS(op)), 0xff);                                // and     i1,rs,0xff
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_write8[m_core->mode]);                  // callh   write8
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2c:  // STH
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_AND(block, I1, R32(G_RS(op)), 0xffff);                          // and     i1,rs,0xffff
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_write16[m_core->mode]);                 // callh   write16
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x24:  // STW
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MOV(block, I1, R32(G_RS(op)));                                          // mov     i1,rs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x27:  // STBU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_AND(block, I1, R32(G_RS(op)), 0xff);                                // and     i1,rs,0xff
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_write8[m_core->mode]);                  // callh   write8
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2d:  // STHU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_AND(block, I1, R32(G_RS(op)), 0xffff);                          // and     i1,rs,0xffff
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_write16[m_core->mode]);                 // callh   write16
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x25:  // STWU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, I1, R32(G_RS(op)));                                          // mov     i1,rs
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2e:  // LMW
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)

			// multiples always take an alignment exception in little-endian mode
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IMMU(op));                       // mov     [dsisr],DSISR_IMMU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], I0);                         // exh     align,i0
				return true;
			}

			for (int regnum = G_RD(op); regnum < 32; regnum++)
			{
				// a split access uses [tempaddr], so read ra each time
				UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op) + 4 * (regnum - G_RD(op)));
																							// add     i0,ra,simm + 4*(regnum-rd)
				// the 601 and the 4xx apply their single-word alignment rules to multiples
				if ((m_cap & PPCCAP_4XX) || (m_flavor == PPC_MODEL_601))
					UML_CALLH(block, *m_read32[m_core->mode]);          // callh   read32
				else
					UML_CALLH(block, *m_read32align[m_core->mode]);     // callh   read32align

				// the 601 loads r0 when it is ra, the 4xx load r31 when it is ra
				if (regnum != G_RA(op) || (regnum == 0 && m_flavor == PPC_MODEL_601) || ((m_cap & PPCCAP_4XX) && regnum == 31))
					UML_MOV(block, R32(regnum), I0);                                        // mov     regnum,i0
			}
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2f:  // STMW
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)

			// multiples always take an alignment exception in little-endian mode
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IMMU(op));                       // mov     [dsisr],DSISR_IMMU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], I0);                         // exh     align,i0
				return true;
			}

			for (int regnum = G_RS(op); regnum < 32; regnum++)
			{
				UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op) + 4 * (regnum - G_RS(op)));
																							// add     i0,ra,simm + 4*(regnum-rs)
				UML_MOV(block, I1, R32(regnum));                                        // mov     i1,regnum
				// the 601 and the 4xx apply their single-word alignment rules to multiples
				if ((m_cap & PPCCAP_4XX) || (m_flavor == PPC_MODEL_601))
					UML_CALLH(block, *m_write32[m_core->mode]);         // callh   write32
				else
					UML_CALLH(block, *m_write32align[m_core->mode]);    // callh   write32align
			}
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x30:  // LFS
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_FSCOPYI(block, F0, I0);                                            // fscopyi f0,i0
			UML_FDFRFLT(block, F64(G_RD(op)), F0, SIZE_DWORD);                     // fdfrflt fd,f0,dword
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x32:  // LFD
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_read64[m_core->mode]);                  // callh   read64
			UML_FDCOPYI(block, F64(G_RD(op)), I0);                                 // fdcopyi fd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x31:  // LFSU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_FSCOPYI(block, F0, I0);                                            // fscopyi f0,i0
			UML_FDFRFLT(block, F64(G_RD(op)), F0, SIZE_DWORD);                     // fdfrflt fd,f0,dword
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x33:  // LFDU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_read64[m_core->mode]);                  // callh   read64
			UML_FDCOPYI(block, F64(G_RD(op)), I0);                                 // fdcopyi fd,i0
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x34:  // STFS
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_FSFRFLT(block, F0, F64(G_RS(op)), SIZE_QWORD);                     // fsfrflt f0,fs,qword
			UML_ICOPYFS(block, I1, F0);                                            // icopyfs i1,f0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x36:  // STFD
			UML_ADD(block, I0, R32Z(G_RA(op)), (int16_t)G_SIMM(op));              // add     i0,ra,simm
			UML_ICOPYFD(block, I1, F64(G_RS(op)));                                 // icopyfd i1,fs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMM(op));                                 // mapvar  dsisr,DSISR_IMM(op)
			UML_CALLH(block, *m_write64[m_core->mode]);                 // callh   write64
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x35:  // STFSU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_FSFRFLT(block, F0, F64(G_RS(op)), SIZE_QWORD);                     // fsfrflt f0,fs,qword
			UML_ICOPYFS(block, I1, F0);                                            // icopyfs i1,f0
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x37:  // STFDU
			UML_ADD(block, I0, R32(G_RA(op)), (int16_t)G_SIMM(op));                   // add     i0,ra,simm
			UML_ICOPYFD(block, I1, F64(G_RS(op)));                                 // icopyfd i1,fs
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IMMU(op));                                // mapvar  dsisr,DSISR_IMMU(op)
			UML_CALLH(block, *m_write64[m_core->mode]);                 // callh   write64
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x04:  // Gekko locked cache and paired single ops
			if (G_XO(op) == 0x3f6) // DCBZ_L
				return generate_instruction_1f(block, compiler, desc);
			if ((G_XO(op) & 0x1e) != 6)
				return generate_instruction_04(block, compiler, desc);
			[[fallthrough]]; // PSQ_LX/LUX, PSQ_STX/STUX
		case 0x38: case 0x39:  // PSQ_L, PSQ_LU
		case 0x3c: case 0x3d:  // PSQ_ST, PSQ_STU
			generate_psq(block, compiler, op);
			generate_update_cycles(block, compiler, desc->pc + 4, true);
			return true;

		case 0x3b:  // 0x3b group
			return generate_instruction_3b(block, compiler, desc);                     // <group3b>

		case 0x3f:  // 0x3f group
			return generate_instruction_3f(block, compiler, desc);                     // <group3f>
	}

	return false;
}


void ppc_device::generate_fp_compare(drcuml_block &block, compiler_state *compiler, u32 op, uml::parameter a, uml::parameter b)
{
	UML_FDCMP(block, a, b);                                             // fdcmp   a,b
	UML_GETFLGS(block, I0, FLAG_C | FLAG_Z | FLAG_U);                   // getflgs i0,czu
	UML_LOAD(block, I1, m_fcmp_cr_table, I0, SIZE_BYTE, SCALE_x1);      // load    i1,fcmp_cr_table,i0,byte
	UML_MOV(block, CR32(G_CRFD(op)), I1);                               // mov     [crn],i1
	UML_ROLINS(block, FPSCR32, I1, 12, 0x0000f000);                     // rolins  [fpscr],i1,12,FPCC
	/* raise the invalid-operation FPSCR bits only on the (rare) unordered (NaN) case */
	UML_TEST(block, I0, FLAG_U);                                        // test    i0,FLAG_U
	UML_JMPc(block, COND_Z, compiler->labelnum);                        // jmp     skip,z
	UML_FDMOV(block, mem(&m_core->fpscr_op[0]), a);                     // fdmov   [fpscr_op0],a
	UML_FDMOV(block, mem(&m_core->fpscr_op[1]), b);                     // fdmov   [fpscr_op1],b
	UML_MOV(block, mem(&m_core->param0), op);                           // mov     [param0],opcode
	UML_CALLC(block, cfunc_ppccom_fcmp_vx, this);                       // callc   fcmp_vx,ppc
	UML_LABEL(block, compiler->labelnum++);                             // skip:
}


// Gekko paired-single quantized loads and stores.
void ppc_device::generate_psq(drcuml_block &block, compiler_state *compiler, u32 op)
{
	using namespace uml;
	u32 const opswitch = op >> 26;
	bool const indexed = opswitch == 0x04;
	bool const load = indexed ? !BIT(op, 1) : !BIT(opswitch, 2);
	bool const update = indexed ? BIT(op, 6) : BIT(opswitch, 0);
	u32 const gqr = SPRGEKKO_GQR0 + BIT(op, indexed ? 7 : 12, 3);
	bool const single = BIT(op, indexed ? 10 : 15);

	// The indexed forms need only PSE; the others need LSQE as well.
	fp_check const needed = indexed ? fp_check::PSE : fp_check::LSQE;
	if (compiler->checked < needed)
	{
		u32 const enables = indexed ? 0x20000000 : 0xa0000000; // PSE, or LSQE and PSE
		UML_AND(block, I0, SPR32(SPRGEKKO_HID2), enables);                          // and     i0,[hid2],enables
		UML_CMP(block, I0, enables);                                                // cmp     i0,enables
		UML_EXHc(block, COND_NE, *m_exception[EXCEPTION_PROGRAM], 0x80000);         // exh     program,0x80000,ne
		if (!debugger_enabled())
			compiler->checked = needed;
	}

	if (indexed)
	{
		UML_MAPVAR(block, MAPVAR_DSISR, update ? DSISR_IDXU(op) : DSISR_IDX(op));   // mapvar  dsisr,DSISR_IDX[U](op)
		UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
	}
	else
	{
		UML_MAPVAR(block, MAPVAR_DSISR, update ? DSISR_IMMU(op) : DSISR_IMM(op));   // mapvar  dsisr,DSISR_IMM[U](op)
		UML_ADD(block, I0, R32Z(G_RA(op)), util::sext(op, 12));                     // add     i0,ra,simm12
	}

	if (update)
		UML_MOV(block, mem(&m_core->updateaddr), I0);                               // mov     [updateaddr],i0

	// Check the live GQR. The load and store formats are independent.
	u32 const shift = load ? 16 : 0;
	uml::code_label const done = compiler->labelnum++;

	// Both words of a float pair can share one translation if they
	// are aligned, on the same page and wholly in direct RAM.
	auto const &ram = m_fastram[0];
	if (!debugger_enabled() && !(m_core->mode & MODE_LITTLE_ENDIAN)
			&& ram.base && !ram.start && ram.end >= 7 && (load || !ram.readonly))
	{
		uml::code_label const slow = compiler->labelnum++;
		UML_TEST(block, SPR32(gqr), 7 << shift);                                    // test    [gqr],7 << shift
		UML_JMPc(block, COND_NZ, slow);                                             // jmp     slow,nz
		UML_TEST(block, I0, 3);                                                     // test    i0,3
		UML_JMPc(block, COND_NZ, slow);                                             // jmp     slow,nz
		if (m_core->mode & MODE_DATA_TRANSLATION)
		{
			if (!single)
			{
				UML_AND(block, I1, I0, 0xfff);                                      // and     i1,i0,0xfff
				UML_CMP(block, I1, 0xffc);                                          // cmp     i1,0xffc
				UML_JMPc(block, COND_E, slow);                                      // jmp     slow,e
			}
			bool const user = m_core->mode & MODE_USER;
			int const intention = (load ? TR_READ : TR_WRITE) | (user ? TR_USER : 0);
			UML_SHR(block, I1, I0, 12);                                             // shr     i1,i0,12
			UML_LOAD(block, I1, vtlb_table(), I1, SIZE_DWORD, SCALE_x4);            // load    i1,[vtlb],i1,dword
			UML_TEST(block, I1, 1 << intention);                                    // test    i1,1 << intention
			UML_JMPc(block, COND_Z, slow);                                          // jmp     slow,z
			UML_ROLINS(block, I1, I0, 0, 0xfff);                                    // rolins  i1,i0,0,0xfff
		}
		else
		{
			UML_MOV(block, I1, I0);                                                 // mov     i1,i0
		}

		UML_CMP(block, I1, ram.end - (single ? 3 : 7));                             // cmp     i1,ram.end - (single ? 3 : 7)
		UML_JMPc(block, COND_A, slow);                                              // jmp     slow,a

		// The 64-bit big-endian bus orders the two words within each
		// doubleword. A pair can straddle two such doublewords.
		UML_SHR(block, I0, I1, 2);                                                  // shr     i0,i1,2
		for (u32 lane = 0; lane < (single ? 1 : 2); ++lane)
		{
			auto const reg = lane ? uml::mem(&m_core->ps1[G_RD(op)]) : F64(G_RD(op));
			if (lane)
				UML_ADD(block, I0, I0, 1);                                          // add     i0,i0,1
			UML_XOR(block, I1, I0, DWORD_XOR_BE(0) >> 2);                           // xor     i1,i0,DWORD_XOR_BE(0) >> 2
			if (load)
			{
				UML_FSLOAD(block, F0, ram.base, I1);                                // fsload  f0,ram.base,i1
				UML_FDFRFLT(block, reg, F0, SIZE_DWORD);                            // fdfrflt reg,f0,dword
			}
			else
			{
				UML_FSFRFLT(block, F0, reg, SIZE_QWORD);                            // fsfrflt f0,reg,qword
				UML_FSSTORE(block, ram.base, I1, F0);                               // fsstore ram.base,i1,f0
			}
		}
		UML_JMP(block, done);                                                       // jmp     done
		UML_LABEL(block, slow);                                                     // slow:
	}

	// I0 still contains the effective address on every slow exit.
	if (!update)
		UML_MOV(block, mem(&m_core->updateaddr), I0);                               // mov     [updateaddr],i0
	UML_MOV(block, I4, SPR32(gqr));                                                 // mov     i4,[gqr]
	for (u32 lane = 0; lane < (single ? 1 : 2); ++lane)
	{
		auto const reg = lane ? uml::mem(&m_core->ps1[G_RD(op)]) : F64(G_RD(op));
		if (!load)
			UML_FSFRFLT(block, F0, reg, SIZE_QWORD);                                // fsfrflt f0,reg,qword
		UML_CALLH(block, *m_psq[m_core->mode][load][lane]);                         // callh   psq_l/psq_st
		if (load)
			UML_FDFRFLT(block, reg, F0, SIZE_DWORD);                                // fdfrflt reg,f0,dword
	}

	UML_LABEL(block, done);                                                         // done:
	if (update)
		UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                    // mov     ra,[updateaddr]
	if (load && single)
		UML_DMOV(block, mem(&m_core->ps1[G_RD(op)]), 0x3ff0000000000000ULL);        // dmov    ps1(rd),1.0
}


// Gekko paired-single operations used by the IPL vector and matrix code.
// Compute both results before writing either lane: the destination may
// alias a source, including a scalar multiplier shared by both lanes.
// TODO: FPSCR exception flags, non-finite operands and fused rounding.
bool ppc_device::generate_instruction_04(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	using namespace uml;
	u32 const op = desc->opptr;
	u32 const xo = G_XO(op);
	u32 const func = xo & 0x1f;
	auto const lane = [this](u32 reg, bool high) -> uml::parameter
	{
		return high ? mem(&m_core->ps1[reg]) : F64(reg);
	};

	if (compiler->checked < fp_check::PSE)
	{
		UML_TEST(block, SPR32(SPRGEKKO_HID2), 0x20000000);                              // test    [hid2],PSE
		UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_PROGRAM], 0x80000);              // exh     program,0x80000,z
		if (!debugger_enabled())
			compiler->checked = fp_check::PSE;
	}

	if (func == 0) // PS_CMPU0/O0/U1/O1
	{
		generate_fp_compare(block, compiler, op, lane(G_RA(op), BIT(xo, 6)), lane(G_RB(op), BIT(xo, 6)));
		return true;
	}

	for (u32 i = 0; i < 2; ++i)
	{
		auto const result = i ? F1 : F0;
		auto const a = lane(G_RA(op), i);
		auto const b = lane(G_RB(op), i);
		auto const c = lane(G_REGC(op), i);
		switch (func)
		{
			case 10: case 11: // PS_SUM0/1
				if (i == (func & 1))
					UML_FDADD(block, result, lane(G_RA(op), 0), lane(G_RB(op), 1));     // fdadd   result,ps0(ra),ps1(rb)
				else
					UML_FDMOV(block, result, c);                                        // fdmov   result,c
				break;

			case 12: case 13: // PS_MULS0/1
			case 14: case 15: // PS_MADDS0/1
				UML_FDMUL(block, result, a, lane(G_REGC(op), func & 1));                // fdmul   result,a,ps0/1(rc)
				if (func >= 14)
					UML_FDADD(block, result, result, b);                                // fdadd   result,result,b
				break;

			case 18: // PS_DIV
				UML_FDDIV(block, result, a, b);                                         // fddiv   result,a,b
				break;
			case 20: // PS_SUB
				UML_FDSUB(block, result, a, b);                                         // fdsub   result,a,b
				break;
			case 21: // PS_ADD
				UML_FDADD(block, result, a, b);                                         // fdadd   result,a,b
				break;
			case 23: // PS_SEL
				UML_FDCMP(block, a, mem(&m_core->fp0));                                 // fdcmp   a,[fp0]
				UML_FDMOVc(block, COND_AE, result, c);                                  // fdmov   result,c,AE
				UML_FDMOVc(block, COND_B, result, b);                                   // fdmov   result,b,B
				continue;
			case 24: // PS_RES
				UML_FDRECIP(block, result, b);                                          // fdrecip result,b
				break;
			case 25: // PS_MUL
				UML_FDMUL(block, result, a, c);                                         // fdmul   result,a,c
				break;
			case 26: // PS_RSQRTE - approximate as for scalar FRSQRTE
				UML_FDRSQRT(block, result, b);                                          // fdrsqrt result,b
				break;

			case 28: case 29: case 30: case 31: // PS_MSUB/MADD/NMSUB/NMADD
				UML_FDMUL(block, result, a, c);                                         // fdmul   result,a,c
				if (func & 1)
					UML_FDADD(block, result, result, b);                                // fdadd   result,result,b
				else
					UML_FDSUB(block, result, result, b);                                // fdsub   result,result,b
				if (func & 2)
					UML_FDNEG(block, result, result);                                   // fdneg   result,result
				break;

			default:
				switch (xo)
				{
					case 40: // PS_NEG
						UML_FDNEG(block, result, b);                                    // fdneg   result,b
						break;
					case 72: // PS_MR
						UML_FDMOV(block, result, b);                                    // fdmov   result,b
						break;
					case 136: // PS_NABS
						UML_FDABS(block, result, b);                                    // fdabs   result,b
						UML_FDNEG(block, result, result);                               // fdneg   result,result
						break;
					case 264: // PS_ABS
						UML_FDABS(block, result, b);                                    // fdabs   result,b
						break;
					case 528: case 560: case 592: case 624: // PS_MERGE00/01/10/11
						UML_FDMOV(block, result, i ? lane(G_RB(op), BIT(xo, 5)) : lane(G_RA(op), BIT(xo, 6)));
																						// fdmov   result,ps0/1(ra/rb)
						break;
					default:
						return false;
				}
				continue;
		}
		UML_FDRNDS(block, result, result);                                              // fdrnds  result,result
	}
	UML_FDMOV(block, F64(G_RD(op)), F0);                                                // fdmov   ps0(rd),f0
	UML_FDMOV(block, mem(&m_core->ps1[G_RD(op)]), F1);                                  // fdmov   ps1(rd),f1
	if (op & M_RC)
		UML_SHR(block, CR32(1), FPSCR32, 28);                                           // shr     cr(1),[fpscr],28
	return true;
}


/*-------------------------------------------------
    generate_instruction_13 - compile opcodes in
    the 0x13 group
-------------------------------------------------*/

bool ppc_device::generate_instruction_13(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	uint32_t op = desc->opptr;
	uint32_t opswitch = (op >> 1) & 0x3ff;

	switch (opswitch)
	{
		case 0x010:  // BCLRx
			generate_branch_bo(block, compiler, desc, G_BO(op), G_BI(op), SPR_LR, op & M_LK);// <branch conditional>
			return true;

		case 0x210:  // BCCTRx
			generate_branch_bo(block, compiler, desc, G_BO(op), G_BI(op), SPR_CTR, op & M_LK);
																							// <branch conditional>
			return true;

		case 0x000:  // MCRF
			UML_MOV(block, CR32(G_CRFD(op)), CR32(G_CRFS(op)));                             // mov     [crd],[crs]
			return true;

		case 0x101:  // CRAND
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_AND(block, I0, I0, I1);                                     // and     i0,i1
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x081:  // CRANDC
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_XOR(block, I1, I1, ~0);                                     // xor     i1,~0
			UML_AND(block, I0, I0, I1);                                     // and     i0,i1
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x0e1:  // CRNAND
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_AND(block, I0, I0, I1);                                     // and     i0,i1
			UML_XOR(block, I0, I0, ~0);                                     // xor     i0,~0
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x1c1:  // CROR
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_OR(block, I0, I0, I1);                                      // or      i0,i1
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x1a1:  // CRORC
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_XOR(block, I1, I1, ~0);                                     // xor     i1,~0
			UML_OR(block, I0, I0, I1);                                      // or      i0,i1
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x021:  // CRNOR
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_OR(block, I0, I0, I1);                                      // or      i0,i1
			UML_XOR(block, I0, I0, ~0);                                     // xor     i0,~0
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x0c1:  // CRXOR
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_XOR(block, I0, I0, I1);                                     // xor     i0,i1
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x121:  // CREQV
			UML_SHL(block, I0, CR32(G_CRBA(op) / 4), G_CRBA(op) % 4);               // shl     i0,cr(a / 4),a % 4
			UML_SHL(block, I1, CR32(G_CRBB(op) / 4), G_CRBB(op) % 4);               // shl     i1,cr(b / 4),b % 4
			UML_XOR(block, I0, I0, I1);                                     // xor     i0,i1
			UML_XOR(block, I0, I0, ~0);                                     // xor     i0,~0
			UML_ROLINS(block, CR32(G_CRBD(op) / 4), I0, 32 - G_CRBD(op) % 4, 8 >> (G_CRBD(op) % 4));
																							// rolins  cr(d / 4),i0,32-(d % 4),8 >> (d % 4)
			return true;

		case 0x032:  // RFI
			if (m_cap & PPCCAP_OEA)
			{
				if (!(m_cap & PPCCAP_603_MMU))
					UML_ROLINS(block, MSR32, SPR32(SPROEA_SRR1), 0, 0x87c0ffff);    // rolins  [msr],[srr1],0,0x87c0ffff
				else
				{
					// 603 always clears MSR[TGPR] on RFI.  The 603 manual's wording is ambiguous, but QEMU
					// (which has PPC contributions from Freescale/Motorola) does it and PowerMac firmware
					// clearly requires it.  Otherwise the 68K emulator is entered with an invalid stack pointer.
					UML_MOV(block, I0, MSR32);                                          // mov     i0,[msr]
					UML_ROLINS(block, MSR32, SPR32(SPROEA_SRR1), 0, 0x87c0ffff);        // rolins  [msr],[srr1],0,0x87c0ffff   ; copy non-TGPR bits
					UML_AND(block, MSR32, MSR32, ~uint32_t(MSR603_TGPR));               // and     [msr],[msr],~TGPR              ; always clear TGPR
					UML_TEST(block, I0, MSR603_TGPR);                                   // test    i0,tgpr                       ; was old TGPR set?
					UML_CALLHc(block, COND_NZ, *m_swap_tgpr);                           // callh   swap_tgpr,nz                  ; swap on 1->0
				}
			}
			else if (m_cap & PPCCAP_4XX)
				UML_MOV(block, MSR32, SPR32(SPR4XX_SRR1));                                  // mov     [msr],[srr1]
			generate_update_mode(block);                                               // <update mode>
			compiler->checkints = true;
			UML_AND(block, I0, SPR32(SPROEA_SRR0), 0xFFFFFFFC);                         // and     i0,[srr0],0xFFFFFFFC ; rfi ignores SRR0[30:31]
			generate_update_cycles(block, compiler, uml::I0, true);                         // <subtract cycles>
			UML_HASHJMP(block, mem(&m_core->mode), I0, *m_nocode);
																							// hashjmp mode,[srr0],nocode
			return true;

		case 0x033:  // RFCI
			assert(m_cap & PPCCAP_4XX);
			UML_MOV(block, MSR32, SPR32(SPR4XX_SRR3));                                      // mov     [msr],[srr3]
			generate_update_mode(block);                                                    // <update mode>
			compiler->checkints = true;
			UML_AND(block, I0, SPR32(SPR4XX_SRR2), 0xFFFFFFFC);                             // and     i0,[srr2],0xFFFFFFFC ; rfci ignores SRR2[30:31]
			generate_update_cycles(block, compiler, uml::I0, true);                         // <subtract cycles>
			UML_HASHJMP(block, mem(&m_core->mode), I0, *m_nocode);
																							// hashjmp mode,[srr2],nocode
			return true;

		case 0x096:  // ISYNC
			/* effective no-op */
			return true;
	}

	return false;
}


/*-------------------------------------------------
    generate_instruction_1f - compile opcodes in
    the 0x1f group
-------------------------------------------------*/

bool ppc_device::generate_instruction_1f(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	uint32_t op = desc->opptr;
	uint32_t opswitch = (op >> 1) & 0x3ff;
	int item;

	switch (opswitch)
	{
		case 0x009:  // MULHDUx - 64-bit only
		case 0x015:  // LDX - 64-bit only
		case 0x01b:  // SLDx - 64-bit only
		case 0x035:  // LDUX - 64-bit only
		case 0x03a:  // CNTLZDx - 64-bit only
		case 0x044:  // TD - 64-bit only
		case 0x049:  // MULHDx - 64-bit only
		case 0x054:  // LDARX - 64-bit only
		case 0x095:  // STDX - 64-bit only
		case 0x0b5:  // STDUX - 64-bit only
		case 0x0d6:  // STDCX. - 64-bit only
		case 0x0e9:  // MULLD - 64-bit only
		case 0x2e9:  // MULLDO - 64-bit only
		case 0x155:  // LWAX - 64-bit only
		case 0x175:  // LWAUX - 64-bit only
		case 0x33a:  // SRADIx - 64-bit only
		case 0x33b:  // SRADIx - 64-bit only
		case 0x1b2:  // SLBIE - 64-bit only
		case 0x1c9:  // DIVDUx - 64-bit only
		case 0x3c9:  // DIVDUOx - 64-bit only
		case 0x1e9:  // DIVDx - 64-bit only
		case 0x3e9:  // DIVDOx - 64-bit only
		case 0x1f2:  // SLBIA - 64-bit only
		case 0x21b:  // SRDx - 64-bit only
		case 0x31a:  // SRADx - 64-bit only
		case 0x3da:  // EXTSW - 64-bit only
			return false;

		case 0x004:  // TW
			UML_CMP(block, R32(G_RA(op)), R32(G_RB(op)));                                   // cmp     ra,rb
			if (G_TO(op) & 0x10)
				UML_EXHc(block, COND_L, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,l
			if (G_TO(op) & 0x08)
				UML_EXHc(block, COND_G, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,g
			if (G_TO(op) & 0x04)
				UML_EXHc(block, COND_E, *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,e
			if (G_TO(op) & 0x02)
				UML_EXHc(block, COND_B,  *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,b
			if (G_TO(op) & 0x01)
				UML_EXHc(block, COND_A,  *m_exception[EXCEPTION_PROGRAM], 0x20000);// exh program,0x20000,a
			return true;

		case 0x10a:  // ADDx
		case 0x30a:  // ADDOx
			UML_ADD(block, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));                    // add     rd,ra,rb
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false);
																							// <update flags>
			return true;

		case 0x00a:  // ADDCx
		case 0x20a:  // ADDCOx
			UML_ADD(block, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));                    // add     rd,ra,rb
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), false);
																							// <update flags>
			return true;

		case 0x08a:  // ADDEx
		case 0x28a:  // ADDEOx
			UML_CARRY(block, SPR32(SPR_XER), 29);                                       // carry   [xer],XER_CA
			UML_ADDC(block, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));                   // addc    rd,ra,rb
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), false);
																							// <update flags>
			return true;

		case 0x0ca:  // ADDZEx
		case 0x2ca:  // ADDZEOx
			UML_CARRY(block, SPR32(SPR_XER), 29);                                       // carry   [xer],XER_CA
			UML_ADDC(block, R32(G_RD(op)), R32(G_RA(op)), 0);                           // addc    rd,ra,0
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), false);
																							// <update flags>
			return true;

		case 0x0ea:  // ADDMEx
		case 0x2ea:  // ADDMEOx
			UML_CARRY(block, SPR32(SPR_XER), 29);                                       // carry   [xer],XER_CA
			UML_ADDC(block, R32(G_RD(op)), R32(G_RA(op)), (uint32_t)-1);                          // addc    rd,ra,-1
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), false);
																							// <update flags>
			return true;

		case 0x028:  // SUBFx
		case 0x228:  // SUBFOx
			UML_SUB(block, R32(G_RD(op)), R32(G_RB(op)), R32(G_RA(op)));                    // sub     rd,rb,ra
			generate_compute_flags(block, desc, op & M_RC, (op & M_OE) ? XER_OV : 0, true);
																							// <update flags>
			return true;

		case 0x008:  // SUBFCx
		case 0x208:  // SUBFCOx
			UML_SUB(block, R32(G_RD(op)), R32(G_RB(op)), R32(G_RA(op)));                    // sub     rd,rb,ra
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), true);
																							// <update flags>
			return true;

		case 0x088:  // SUBFEx
		case 0x288:  // SUBFEOx
			UML_XOR(block, I0, SPR32(SPR_XER), XER_CA);                         // xor     i0,[xer],XER_CA
			UML_CARRY(block, I0, 29);                                               // carry   i0,XER_CA
			UML_SUBB(block, R32(G_RD(op)), R32(G_RB(op)), R32(G_RA(op)));                   // subc    rd,rb,ra
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), true);
																							// <update flags>
			return true;

		case 0x0c8:  // SUBFZEx
		case 0x2c8:  // SUBFZEOx
			UML_XOR(block, I0, SPR32(SPR_XER), XER_CA);                         // xor     i0,[xer],XER_CA
			UML_CARRY(block, I0, 29);                                               // carry   i0,XER_CA
			UML_SUBB(block, R32(G_RD(op)), 0, R32(G_RA(op)));                           // subc    rd,0,ra
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), true);
																							// <update flags>
			return true;

		case 0x0e8:  // SUBFMEx
		case 0x2e8:  // SUBFMEOx
			UML_XOR(block, I0, SPR32(SPR_XER), XER_CA);                         // xor     i0,[xer],XER_CA
			UML_CARRY(block, I0, 29);                                               // carry   i0,XER_CA
			UML_SUBB(block, R32(G_RD(op)), (uint32_t)-1, R32(G_RA(op)));                          // subc    rd,-1,ra
			generate_compute_flags(block, desc, op & M_RC, XER_CA | ((op & M_OE) ? XER_OV : 0), true);
																							// <update flags>
			return true;

		case 0x068:  // NEGx
		case 0x268:  // NEGOx
			UML_SUB(block, R32(G_RD(op)), 0, R32(G_RA(op)));                            // sub     rd,0,ra
			generate_compute_flags(block, desc, op & M_RC, (op & M_OE) ? XER_OV : 0, true);
																							// <update flags>
			return true;

		case 0x000:  // CMP
			UML_CMP(block, R32(G_RA(op)), R32(G_RB(op)));                                   // cmp     ra,rb
			UML_GETFLGS(block, I0, FLAG_Z | FLAG_V | FLAG_C | FLAG_S);                          // getflgs i0,zvcs
			UML_LOAD(block, I0, m_cmp_cr_table, I0, SIZE_BYTE, SCALE_x1);// load    i0,cmp_cr_table,i0,byte
			UML_OR(block, CR32(G_CRFD(op)), I0, XERSO32);                               // or      [crn],i0,[xerso]
			return true;

		case 0x020:  // CMPL
			UML_CMP(block, R32(G_RA(op)), R32(G_RB(op)));                                   // cmp     ra,rb
			UML_GETFLGS(block, I0, FLAG_Z | FLAG_C);                                    // getflgs i0,zc
			UML_LOAD(block, I0, m_cmpl_cr_table, I0, SIZE_BYTE, SCALE_x1);// load    i0,cmpl_cr_table,i0,byte
			UML_OR(block, CR32(G_CRFD(op)), I0, XERSO32);                               // or      [crn],i0,[xerso]
			return true;

		case 0x00b:  // MULHWUx
			UML_MULU(block, I0, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));           // mulu    i0,rd,ra,rb
			if (op & M_RC)
			{
				UML_TEST(block, R32(G_RD(op)), ~0);                                 // test    rd,~0
				generate_compute_flags(block, desc, op & M_RC, 0, false);              // <update flags>
			}
			return true;

		case 0x04b:  // MULHWx
			UML_MULS(block, I0, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));           // muls    i0,rd,ra,rb
			if (op & M_RC)
			{
				UML_TEST(block, R32(G_RD(op)), ~0);                                 // test    rd,~0
				generate_compute_flags(block, desc, op & M_RC, 0, false);              // <update flags>
			}
			return true;

		case 0x0eb:  // MULLWx
		case 0x2eb:  // MULLWOx
			// The flags are calculated based on the resulting 32-bit value from the 32x32=32 multiplication
			// reference: example 4 https://www.ibm.com/docs/en/aix/7.2?topic=set-mullw-muls-multiply-low-word-instruction
			UML_MULSLW(block, R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));    // mulslw    rd,ra,rb
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false);// <update flags>
			return true;

		case 0x6b:  // MUL (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			UML_MULU(block, SPR32(SPR601_MQ), R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op))); // mulu mq, rd, ra, rb
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV | XER_SO : 0), false); // <update flags>
			return true;

		case 0x1cb:  // DIVWUx
		case 0x3cb:  // DIVWUOx
			// The 601 returns magic (POWER back-compat?) values for the
			// divide-by-zero and 0x80000000 / -1 overflow cases.
			// Verified on hardware by DingusDev (thanks!)
			UML_CMP(block, R32(G_RB(op)), 0x0);                                      // cmp rb, #0
			UML_JMPc(block, COND_NZ, compiler->labelnum);                            // bne 0:

			UML_MOV(block, R32(G_RD(op)), (m_flavor == PPC_MODEL_601) ? 0xffffffff : 0x00000000); // mov rd, <by-zero result>
			if (op & M_OE)
			{
				UML_OR(block, XERSO32, XERSO32, 0x1);                                // SO |= 1
				UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV);               // OV |= 1
			}
			if (op & M_RC)
			{
				UML_MOV(block, CR32(0), (m_flavor == PPC_MODEL_601) ? 0x8 : 0x2);    // CR = LT (601) / EQ
				UML_AND(block, CR32(0), CR32(0), ~0x1);
				UML_OR(block, CR32(0), CR32(0), XERSO32);
			}

			UML_JMP(block, compiler->labelnum + 1);                                  // jmp 1:

			// 0:
			UML_LABEL(block, compiler->labelnum++);
			UML_DIVU(block, R32(G_RD(op)), R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));       // divu    rd,rd,ra,rb
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false); // <update flags>

			// 1:
			UML_LABEL(block, compiler->labelnum++);
			return true;

		case 0x14b:  // DIV (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			UML_MOV(block, I0, R32(G_RA(op)));
			UML_MOV(block, I1, SPR32(SPR601_MQ));
			UML_DSHL(block, I0, I0, 32);          // I0 = RA << 32
			UML_DOR(block, I0, I0, I1);            // I0 |= MQ
			UML_JMPc(block, COND_NZ, compiler->labelnum); // bne 0:

			UML_MOV(block, R32(G_RD(op)), 0x0); // mov rd, #0
			if (op & M_OE)
			{
				UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
				UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
			}
			if (op & M_RC)
			{
				UML_MOV(block, CR32(0), 0x2); // CR = EQ
				UML_AND(block, CR32(0), CR32(0), ~0x1);
				UML_OR(block, CR32(0), CR32(0), XERSO32);
			}

			UML_JMP(block, compiler->labelnum + 1); // jmp 1:

			UML_LABEL(block, compiler->labelnum++);
			UML_MOV(block, I1, R32(G_RB(op)));
			UML_DSEXT(block, I1, I1, SIZE_DWORD);
			UML_DDIVS(block, I0, I1, I0, I1);
			UML_MOV(block, R32(G_RD(op)), I0);
			UML_MOV(block, SPR32(SPR601_MQ), I1);
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV | XER_SO : 0), false); // <update flags>
			UML_LABEL(block, compiler->labelnum++); // 1:
			return true;

		case 0x16b:  // DIVS (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			UML_CMP(block, R32(G_RB(op)), 0x0);           // cmp rb, #0
			UML_JMPc(block, COND_NZ, compiler->labelnum); // bne 0:

			UML_MOV(block, R32(G_RD(op)), 0x0); // mov rd, #0
			if (op & M_OE)
			{
				UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
				UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
			}
			if (op & M_RC)
			{
				UML_MOV(block, CR32(0), 0x2); // CR = EQ
				UML_AND(block, CR32(0), CR32(0), ~0x1);
				UML_OR(block, CR32(0), CR32(0), XERSO32);
			}

			UML_JMP(block, compiler->labelnum + 1); // jmp 1:

			UML_LABEL(block, compiler->labelnum++);                                            // 0:
			UML_DIVS(block, R32(G_RD(op)), SPR32(SPR601_MQ), R32(G_RA(op)), R32(G_RB(op)));    // divs    rd,mq,ra,rb
			generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false); // <update flags>

			UML_LABEL(block, compiler->labelnum++); // 1:
			return true;

		case 0x1eb:  // DIVWx
		case 0x3eb:  // DIVWOx
			// As with DIVWUx/DIVWUOx the 601 has unique return values for corner cases
			if (m_flavor == PPC_MODEL_601)
			{
				uml::code_label const ra_neg = compiler->labelnum++;
				uml::code_label const chk_ovf = compiler->labelnum++;
				uml::code_label const do_div = compiler->labelnum++;
				uml::code_label const done = compiler->labelnum++;

				UML_CMP(block, R32(G_RB(op)), 0x0);                        // cmp rb, #0
				UML_JMPc(block, COND_NZ, chk_ovf);                         // bne chk_ovf:  (rb != 0)

				// rb == 0:
				UML_CMP(block, R32(G_RA(op)), 0x80000000);                 // cmp ra, #80000000
				UML_JMPc(block, COND_AE, ra_neg);                          // bae ra_neg:  (ra < 0)
				UML_MOV(block, R32(G_RD(op)), 0xffffffff);                 // mov rd, #ffffffff  (ra >= 0)

				if (op & M_OE)
				{
					UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
					UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
				}

				if (op & M_RC)
				{
					UML_MOV(block, CR32(0), 0x8);                          // CR = LT
					UML_AND(block, CR32(0), CR32(0), ~0x1);
					UML_OR(block, CR32(0), CR32(0), XERSO32);
				}
				UML_JMP(block, done); // jmp done:

				// ra_neg:  (ra < 0)
				UML_LABEL(block, ra_neg);
				UML_MOV(block, R32(G_RD(op)), 0x1); // mov rd, #1
				if (op & M_OE)
				{
					UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
					UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
				}
				if (op & M_RC)
				{
					UML_MOV(block, CR32(0), 0x4);                          // CR = GT
					UML_AND(block, CR32(0), CR32(0), ~0x1);
					UML_OR(block, CR32(0), CR32(0), XERSO32);
				}
				UML_JMP(block, done);                                      // jmp done:

				// chk_ovf:  (rb != 0)
				UML_LABEL(block, chk_ovf);
				UML_CMP(block, R32(G_RB(op)), 0xffffffff);                 // cmp rb, #ffffffff
				UML_JMPc(block, COND_NZ, do_div);                          // bne do_div:
				UML_CMP(block, R32(G_RA(op)), 0x80000000);                 // cmp ra, #80000000
				UML_JMPc(block, COND_NZ, do_div);                          // bne do_div:

				// ra == 0x80000000 && rb == -1: result = 0x80000000
				UML_MOV(block, R32(G_RD(op)), 0x80000000);                 // mov rd, #80000000
				if (op & M_OE)
				{
					UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
					UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
				}
				if (op & M_RC)
				{
					UML_MOV(block, CR32(0), 0x8);                          // CR = LT
					UML_AND(block, CR32(0), CR32(0), ~0x1);
					UML_OR(block, CR32(0), CR32(0), XERSO32);
				}
				UML_JMP(block, done);                                      // jmp done:

				// do_div:
				UML_LABEL(block, do_div);
				UML_DIVS(block, R32(G_RD(op)), R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));       // divs    rd,rd,ra,rb
				generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false); // <update flags>

				UML_LABEL(block, done); // done:
				return true;
			}
			else
			{
				// all other PPC chips return 0 for undefined cases
				uml::code_label const undefined = compiler->labelnum++;
				uml::code_label const do_div = compiler->labelnum++;
				uml::code_label const done = compiler->labelnum++;

				UML_CMP(block, R32(G_RB(op)), 0x0);                        // cmp rb, #0
				UML_JMPc(block, COND_Z, undefined);                        // beq undefined:  (rb == 0)
				UML_CMP(block, R32(G_RB(op)), 0xffffffff);                 // cmp rb, #ffffffff
				UML_JMPc(block, COND_NZ, do_div);                          // bne do_div:
				UML_CMP(block, R32(G_RA(op)), 0x80000000);                 // cmp ra, #80000000
				UML_JMPc(block, COND_NZ, do_div);                          // bne do_div:

				// undefined:
				UML_LABEL(block, undefined);
				UML_MOV(block, R32(G_RD(op)), 0x0);                        // mov rd, #0
				if (op & M_OE)
				{
					UML_OR(block, XERSO32, XERSO32, 0x1);                  // SO |= 1
					UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV); // OV |= 1
				}
				if (op & M_RC)
				{
					UML_MOV(block, CR32(0), 0x2);                          // CR = EQ
					UML_AND(block, CR32(0), CR32(0), ~0x1);
					UML_OR(block, CR32(0), CR32(0), XERSO32);
				}
				UML_JMP(block, done); // jmp done:

				// do_div:
				UML_LABEL(block, do_div);
				UML_DIVS(block, R32(G_RD(op)), R32(G_RD(op)), R32(G_RA(op)), R32(G_RB(op)));       // divs    rd,rd,ra,rb
				generate_compute_flags(block, desc, op & M_RC, ((op & M_OE) ? XER_OV : 0), false); // <update flags>

				UML_LABEL(block, done); // done:
				return true;
			}

		case 0x108:  // DOZ (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			UML_CMP(block, R32(G_RA(op)), R32(G_RB(op)));                  // cmp ra, rb
			UML_JMPc(block, COND_L, compiler->labelnum);                   // bl 0:

			UML_XOR(block, R32(G_RD(op)), R32(G_RD(op)), R32(G_RD(op)));   // xor rd, rd, rd (rd = 0)
			UML_JMP(block, compiler->labelnum+1);                          // jmp 1:

			// 0:
			UML_LABEL(block, compiler->labelnum++);
			UML_SUB(block, R32(G_RD(op)), R32(G_RB(op)), R32(G_RA(op)));   // rd = rb - ra

			// 1:
			UML_LABEL(block, compiler->labelnum++);
			if (op & M_OE)
			{
				UML_OR(block, XERSO32, XERSO32, 0x1);                      // SO |= 1
				UML_OR(block, SPR32(SPR_XER), SPR32(SPR_XER), XER_OV);     // OV |= 1
			}
			if (op & M_RC)
			{
				UML_TEST(block, R32(G_RD(op)), ~0);                        // test    rd,~0
				generate_compute_flags(block, desc, op & M_RC, 0, false);  // <update flags>
			}
			return true;

		case 0x168:  // ABS (POWER)
		case 0x1e8:  // NABS (POWER)
			assert(m_cap & PPCCAP_LEGACY_POWER);

			// is rA already the correct sign (positive for ABS, negative for NABS)?
			UML_CMP(block, R32(G_RA(op)), 0);
			if (opswitch & 0x080)
			{
				UML_JMPc(block, COND_L, compiler->labelnum); // bl 0: (NABS case)
			}
			else
			{
				UML_JMPc(block, COND_GE, compiler->labelnum); // bge 0: (ABS case)
			}

			UML_SUB(block, I0, 0, R32(G_RA(op)));   // sub 0, ra (make positive)
			UML_JMP(block, compiler->labelnum + 1); // jmp 1:

			UML_LABEL(block, compiler->labelnum++); // 0:
			UML_MOV(block, I0, R32(G_RA(op)));

			UML_LABEL(block, compiler->labelnum++); // 1:
			UML_MOV(block, R32(G_RD(op)), I0);      // mov rd, I0
			if (op & M_RC)
			{
				UML_GETFLGS(block, I0, FLAG_Z | FLAG_V | FLAG_C | FLAG_S);     // getflgs i0,zvcs
				UML_LOAD(block, I0, m_cmp_cr_table, I0, SIZE_DWORD, SCALE_x4); // load    i0,cmp_cr_table,i0,dword
				UML_OR(block, CR32(0), I0, XERSO32);                           // or      [cr0],i0,[xerso]
			}
			return true;

		case 0x21d:  // MASKIR (POWER)
			UML_AND(block, I0, R32(G_RS(op)), R32(G_RB(op)));   // and i0, rs, rb
			UML_XOR(block, I1, R32(G_RB(op)), 0xffffffff);      // xor i1, rb, 0xffffffff
			UML_AND(block, I1, I1, R32(G_RA(op)));              // and i1, i1, ra
			UML_OR(block, R32(G_RA(op)), I0, I1);               // or ra, i0, i1
			if (op & M_RC)
			{
				UML_GETFLGS(block, I0, FLAG_Z | FLAG_V | FLAG_C | FLAG_S);      // getflgs i0,zvcs
				UML_LOAD(block, I0, m_cmp_cr_table, I0, SIZE_DWORD, SCALE_x4); // load    i0,cmp_cr_table,i0,dword
				UML_OR(block, CR32(0), I0, XERSO32);                            // or      [cr0],i0,[xerso]
			}
			return true;

		case 0x01c:  // ANDx
			UML_AND(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)));                    // and     ra,rs,rb
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x03c:  // ANDCx
			UML_XOR(block, I0, R32(G_RB(op)), ~0);                              // xor     i0,rb,~0
			UML_AND(block, R32(G_RA(op)), R32(G_RS(op)), I0);                           // and     ra,rs,i0
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x1dc:  // NANDx
			UML_AND(block, I0, R32(G_RS(op)), R32(G_RB(op)));                           // and     i0,rs,rb
			UML_XOR(block, R32(G_RA(op)), I0, ~0);                              // xor     ra,i0,~0
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x1bc:  // ORx
			UML_OR(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)));                     // or      ra,rs,rb
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x19c:  // ORCx
			UML_XOR(block, I0, R32(G_RB(op)), ~0);                              // xor     i0,rb,~0
			UML_OR(block, R32(G_RA(op)), R32(G_RS(op)), I0);                            // or      ra,rs,i0
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x07c:  // NORx
			UML_OR(block, I0, R32(G_RS(op)), R32(G_RB(op)));                            // or      i0,rs,rb
			UML_XOR(block, R32(G_RA(op)), I0, ~0);                              // xor     ra,i0,~0
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x13c:  // XORx
			UML_XOR(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)));                    // xor     ra,rs,rb
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x11c:  // EQVx
			UML_XOR(block, I0, R32(G_RS(op)), R32(G_RB(op)));                           // xor     i0,rs,rb
			UML_XOR(block, R32(G_RA(op)), I0, ~0);                              // xor     ra,i0,~0
			generate_compute_flags(block, desc, op & M_RC, 0, false);                  // <update flags>
			return true;

		case 0x018:  // SLWx
			UML_AND(block, I0, R32(G_RB(op)), 0x3f);            // and i0, rb, 0x3f
			UML_CMP(block, I0, 31);                             // cmp i0, #31
			UML_JMPc(block, COND_BE, compiler->labelnum);       // be 0:

			UML_MOV(block, R32(G_RA(op)), 0x0);                 // mov ra, #0
			if (op & M_RC)
			{
				UML_MOV(block, CR32(0), 0x2);                   // CR = EQ
				UML_AND(block, CR32(0), CR32(0), ~0x1);
				UML_OR(block, CR32(0), CR32(0), XERSO32);
			}
			UML_JMP(block, compiler->labelnum+1);               // jmp 1:

			UML_LABEL(block, compiler->labelnum++);             // 0:
			UML_SHL(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)));                    // shl     ra,rs,rb
			// calculate S and Z flags
			if (op & M_RC)
			{
				generate_shift_flags(block, desc, op);
			}

			UML_LABEL(block, compiler->labelnum++);             // 1:
			return true;

		case 0x218:  // SRWx
			UML_AND(block, I0, R32(G_RB(op)), 0x3f);            // and i0, rb, 0x3f
			UML_CMP(block, I0, 31);                             // cmp i0, #31
			UML_JMPc(block, COND_BE, compiler->labelnum);       // be 0:

			UML_MOV(block, R32(G_RA(op)), 0x0);                 // mov ra, #0
			if (op & M_RC)
			{
				UML_MOV(block, CR32(0), 0x2);                   // CR = EQ
				UML_AND(block, CR32(0), CR32(0), ~0x1);
				UML_OR(block, CR32(0), CR32(0), XERSO32);
			}
			UML_JMP(block, compiler->labelnum+1);               // jmp 1:

			UML_LABEL(block, compiler->labelnum++);             // 0:
			UML_SHR(block, R32(G_RA(op)), R32(G_RS(op)), R32(G_RB(op)));                            // shr     ra,i0,rb
			// calculate S and Z flags
			if (op & M_RC)
			{
				generate_shift_flags(block, desc, op);
			}

			UML_LABEL(block, compiler->labelnum++);             // 1:
			return true;

		case 0x318:  // SRAWx
			UML_AND(block, I2, R32(G_RB(op)), 0x3f);            // and i2,rb,0x3f
			UML_CMP(block, I2, 0x00000020);                     // cmp rb,0x20
			UML_JMPc(block, COND_S, compiler->labelnum);        // bs 1:

			if (DISABLE_FLAG_OPTIMIZATIONS || desc->xer_ca_required())
			{
				// for shift amt > 32, carry flag is the sign bit of Rs and the sign bit fills all bit positions
				UML_TEST(block, R32(G_RS(op)), 0x80000000);
				UML_SETc(block, COND_NZ, I0);
				UML_ROLINS(block, SPR32(SPR_XER), I0, 29, XER_CA);          // rolins  [xer],i0,29,XER_CA
			}
			// for shift amt >= 32, the sign bit of Rs fills all bit positions
			UML_SAR(block, R32(G_RA(op)), R32(G_RS(op)), 31);                           // sar     ra,rs,31
			UML_JMP(block, compiler->labelnum+1);               // bra 2:

			UML_LABEL(block, compiler->labelnum++);             // 1:
			if (DISABLE_FLAG_OPTIMIZATIONS || desc->xer_ca_required())
			{
				UML_SHL(block, I1, 0xffffffff, I2);                         // shl     i1,0xffffffff,i2
				UML_XOR(block, I1, I1, ~0);                                 // xor     i1,i1,~0
				UML_AND(block, I0, R32(G_RS(op)), I1);                          // and     i0,rs,i1
				UML_SAR(block, I1, R32(G_RS(op)), 31);                          // sar     i1,rs,31
				UML_TEST(block, I0, I1);                                            // test    i0,i1
				UML_SETc(block, COND_NZ, I0);                                           // set     i0,nz
				UML_ROLINS(block, SPR32(SPR_XER), I0, 29, XER_CA);          // rolins  [xer],i0,29,XER_CA
			}
			UML_SAR(block, R32(G_RA(op)), R32(G_RS(op)), I2);                           // sar     ra,rs,i2

			UML_LABEL(block, compiler->labelnum++);             // 2:
			// calculate S and Z flags
			if (op & M_RC)
			{
				generate_shift_flags(block, desc, op);
			}
			return true;

		case 0x338:  // SRAWIx
			if (DISABLE_FLAG_OPTIMIZATIONS || desc->xer_ca_required())
			{
				UML_AND(block, I0, R32(G_RS(op)), ~(0xffffffff << (G_SH(op) & 31)));// and   i0,rs,~(0xffffffff << (sh & 31))
				UML_SAR(block, I1, R32(G_RS(op)), 31);                          // sar     i1,rs,31
				UML_TEST(block, I0, I1);                                            // test    i0,i1
				UML_SETc(block, COND_NZ, I0);                                           // set     i0,nz
				UML_ROLINS(block, SPR32(SPR_XER), I0, 29, XER_CA);          // rolins  [xer],i0,29,XER_CA
			}
			UML_SAR(block, R32(G_RA(op)), R32(G_RS(op)), G_SH(op));                 // sar     ra,rs,sh
			// calculate S and Z flags
			if (op & M_RC)
			{
				generate_shift_flags(block, desc, op);
			}
			return true;

		case 0x01a:  // CNTLZWx
			UML_LZCNT(block, R32(G_RA(op)), R32(G_RS(op)));                                 // lzcnt   ra,rs
			if (op & M_RC)
				generate_compute_flags(block, desc, op & M_RC, 0, false);              // <update flags>
			return true;

		case 0x3ba:  // EXTSBx
			UML_SEXT(block, R32(G_RA(op)), R32(G_RS(op)), SIZE_BYTE);                           // sext    ra,rs,byte
			if (op & M_RC)
				generate_compute_flags(block, desc, op & M_RC, 0, false);              // <update flags>
			return true;

		case 0x39a:  // EXTSHx
			UML_SEXT(block, R32(G_RA(op)), R32(G_RS(op)), SIZE_WORD);                           // sext    ra,rs,word
			if (op & M_RC)
				generate_compute_flags(block, desc, op & M_RC, 0, false);              // <update flags>
			return true;

		case 0x057:  // LBZX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read8[m_core->mode]);                   // callh   read8
			UML_AND(block, R32(G_RD(op)), I0, 0xff);                                // and     rd,i0,0xff
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x117:  // LHZX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_AND(block, R32(G_RD(op)), I0, 0xffff);                          // and     rd,i0,0xffff
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x157:  // LHAX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_SEXT(block, R32(G_RD(op)), I0, SIZE_WORD);                                  // sext    rd,i0,word
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x017:  // LWZX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_MOV(block, R32(G_RD(op)), I0);                                          // mov     rd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x217:  // LFSX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_FSCOPYI(block, F0, I0);                                            // fscopyi f0,i0
			UML_FDFRFLT(block, F64(G_RD(op)), F0, SIZE_DWORD);                     // fdfrflt fd,f0,dword
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x257:  // LFDX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read64[m_core->mode]);                  // callh   read64
			UML_FDCOPYI(block, F64(G_RD(op)), I0);                                 // fdcopyi fd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x316:  // LHBRX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_BSWAP(block, I0, I0);                                               // bswap   i0,i0
			UML_SHR(block, R32(G_RD(op)), I0, 16);                              // shr     rd,i0,16
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x216:  // LWBRX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_BSWAP(block, R32(G_RD(op)), I0);                                        // bswap   rd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x077:  // LBZUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDXU(op));                                // mapvar  dsisr,DSISR_IDXU(op)
			UML_CALLH(block, *m_read8[m_core->mode]);                   // callh   read8
			UML_AND(block, R32(G_RD(op)), I0, 0xff);                                // and     rd,i0,0xff
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x137:  // LHZUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDXU(op));                                // mapvar  dsisr,DSISR_IDXU(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_AND(block, R32(G_RD(op)), I0, 0xffff);                          // and     rd,i0,0xffff
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x177:  // LHAUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDXU(op));                                // mapvar  dsisr,DSISR_IDXU(op)
			UML_CALLH(block, *m_read16[m_core->mode]);                  // callh   read16
			UML_SEXT(block, R32(G_RD(op)), I0, SIZE_WORD);                                  // sext    rd,i0,word
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x037:  // LWZUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDXU(op));                                // mapvar  dsisr,DSISR_IDXU(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_MOV(block, R32(G_RD(op)), I0);                                          // mov     rd,i0
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x237:  // LFSUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read32[m_core->mode]);                  // callh   read32
			UML_FSCOPYI(block, F0, I0);                                            // fscopyi f0,i0
			UML_FDFRFLT(block, F64(G_RD(op)), F0, SIZE_DWORD);                     // fdfrflt fd,f0,dword
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x277:  // LFDUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read64[m_core->mode]);                  // callh   read64
			UML_FDCOPYI(block, F64(G_RD(op)), I0);                                 // fdcopyi fd,i0
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x014:  // LWARX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));           // add     i0,ra,rb
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));              // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_read32reserve[m_core->mode]);            // callh   read32reserve
			UML_MOV(block, R32(G_RD(op)), I0);                           // mov     rd,i0
			generate_update_cycles(block, compiler, desc->pc + 4, true); // <update cycles>
			return true;

		case 0x255:  // LSWI
			// strings always take an alignment exception in little-endian mode
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IDXU(op));                       // mov     [dsisr],DSISR_IDXU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], R32Z(G_RA(op)));             // exh     align,ra
				return true;
			}

			UML_MOV(block, mem(&m_core->updateaddr), R32Z(G_RA(op)));                // mov     [updateaddr],ra
			UML_MOV(block, mem(&m_core->swcount), ((G_NB(op) - 1) & 0x1f) + 1);  // mov     [swcount],G_NB
			UML_CALLH(block, *m_lsw[m_core->mode][G_RD(op)]);           // call    lsw[rd]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x215:  // LSWX
			// strings always take an alignment exception in little-endian mode, even with a zero count
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                         // add     i0,ra,rb
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IDXU(op));                       // mov     [dsisr],DSISR_IDXU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], I0);                         // exh     align,i0
				return true;
			}

			UML_ADD(block, mem(&m_core->updateaddr), R32Z(G_RA(op)), R32(G_RB(op))); // add     [updateaddr],ra,rb
			UML_AND(block, I0, SPR32(SPR_XER), 0x7f);   // and     i0,[xer],0x7f
			UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), I0);// sub  icount,icount,i0
			UML_MOV(block, mem(&m_core->swcount), I0);  // mov [swcount],i0
			UML_TEST(block, I0, I0); // test i0,i0
			UML_CALLHc(block, COND_NZ, *m_lsw[m_core->mode][G_RD(op)]);    // call   lsw[rd]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x136:  // ECIWX
			// not implemented
			return false;

		case 0x0d7:  // STBX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_AND(block, I1, R32(G_RS(op)), 0xff);                                // and     i1,rs,0xff
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write8[m_core->mode]);                  // callh   write8
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x197:  // STHX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_AND(block, I1, R32(G_RS(op)), 0xffff);                          // and     i1,rs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write16[m_core->mode]);                 // callh   write16
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x097:  // STWX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_MOV(block, I1, R32(G_RS(op)));                                          // mov     i1,rs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x297:  // STFSX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_FSFRFLT(block, F0, F64(G_RS(op)), SIZE_QWORD);                     // fsfrflt f0,fs,qword
			UML_ICOPYFS(block, I1, F0);                                            // icopyfs i1,f0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x3d7:  // STFIWX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_FDMOV(block, mem(&m_core->tempdata.d), F64(G_RS(op)));               // fdmov   [tempdata],rs
			UML_MOV(block, I1, mem(&m_core->tempdata.w.l));                      // mov     i1,[tempdata.lo]
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x2d7:  // STFDX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_ICOPYFD(block, I1, F64(G_RS(op)));                                 // icopyfd i1,fs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write64[m_core->mode]);                 // callh   write64
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x396:  // STHBRX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_BSWAP(block, I1, R32(G_RS(op)));                                        // bswap   i1,rs
			UML_SHR(block, I1, I1, 16);                                     // shr     i1,i1,16
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write16[m_core->mode]);                 // callh   write16
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x296:  // STWBRX
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
			UML_BSWAP(block, I1, R32(G_RS(op)));                                        // bswap   i1,rs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                 // callh   write32
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x0f7:  // STBUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_AND(block, I1, R32(G_RS(op)), 0xff);                                // and     i1,rs,0xff
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write8[m_core->mode]);                  // callh   write8
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x1b7:  // STHUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                           // add     i0,ra,rb
			UML_AND(block, I1, R32(G_RS(op)), 0xffff);                          // and     i1,rs,0xffff
			UML_MOV(block, mem(&m_core->updateaddr), I0);                        // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                                 // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write16[m_core->mode]);                 // callh   write16
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));                 // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);           // <update cycles>
			return true;

		case 0x0b7:  // STWUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                   // add     i0,ra,rb
			UML_MOV(block, I1, R32(G_RS(op)));                                  // mov     i1,rs
			UML_MOV(block, mem(&m_core->updateaddr), I0);                       // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDXU(op));                    // mapvar  dsisr,DSISR_IDXU(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                         // callh   write32
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));            // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x2b7:  // STFSUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                   // add     i0,ra,rb
			UML_FSFRFLT(block, F0, F64(G_RS(op)), SIZE_QWORD);                  // fsfrflt f0,fs,qword
			UML_ICOPYFS(block, I1, F0);                                         // icopyfs i1,f0
			UML_MOV(block, mem(&m_core->updateaddr), I0);                       // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                     // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32[m_core->mode]);                         // callh   write32
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));            // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x2f7:  // STFDUX
			UML_ADD(block, I0, R32(G_RA(op)), R32(G_RB(op)));                   // add     i0,ra,rb
			UML_ICOPYFD(block, I1, F64(G_RS(op)));                              // icopyfd i1,fs
			UML_MOV(block, mem(&m_core->updateaddr), I0);                       // mov     [updateaddr],i0
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                     // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write64[m_core->mode]);                         // callh   write64
			UML_MOV(block, R32(G_RA(op)), mem(&m_core->updateaddr));            // mov     ra,[updateaddr]
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x096:  // STWCX.
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                  // add     i0,ra,rb
			UML_MOV(block, I1, R32(G_RS(op)));                                  // mov     i1,rs
			UML_MAPVAR(block, MAPVAR_DSISR, DSISR_IDX(op));                     // mapvar  dsisr,DSISR_IDX(op)
			UML_CALLH(block, *m_write32reserve[m_core->mode]);                  // callh   write32reserve
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x2d5:  // STSWI
			// strings always take an alignment exception in little-endian mode
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IDXU(op));                       // mov     [dsisr],DSISR_IDXU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], R32Z(G_RA(op)));             // exh     align,ra
				return true;
			}

			UML_MOV(block, mem(&m_core->updateaddr), R32Z(G_RA(op)));           // mov     [updateaddr],ra
			UML_MOV(block, mem(&m_core->swcount), ((G_NB(op) - 1) & 0x1f) + 1); // mov     [swcount],G_NB
			UML_CALLH(block, *m_stsw[m_core->mode][G_RD(op)]);                  // call    stsw[rd]
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x295:  // STSWX
			// strings always take an alignment exception in little-endian mode, even with a zero count
			if (m_core->mode & MODE_LITTLE_ENDIAN)
			{
				UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                         // add     i0,ra,rb
				UML_MOV(block, SPR32(SPROEA_DSISR), DSISR_IDXU(op));                       // mov     [dsisr],DSISR_IDXU(op)
				UML_EXH(block, *m_exception[EXCEPTION_ALIGN], I0);                         // exh     align,i0
				return true;
			}

			UML_ADD(block, mem(&m_core->updateaddr), R32Z(G_RA(op)), R32(G_RB(op))); // add     [updateaddr],ra,rb
			UML_AND(block, I0, SPR32(SPR_XER), 0x7f);   // and     i0,[xer],0x7f
			UML_SUB(block, mem(&m_core->icount), mem(&m_core->icount), I0);     // sub     icount,icount,i0
			UML_MOV(block, mem(&m_core->swcount), I0);  // mov [swcount],i0
			UML_TEST(block, I0, I0); // test i0,i0
			UML_CALLHc(block, COND_NZ, *m_stsw[m_core->mode][G_RD(op)]);        // call   stsw[rd]
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x1b6:  // ECOWX
			// not implemented
			return false;

		case 0x036:  // DCBST
			UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                  // add     i0,ra,rb
			UML_MOV(block, mem(&m_core->param0), I0);                           // mov     [param0],i0
			UML_CALLC(block, cfunc_ppccom_dcstore_callback, this);
			return true;

		case 0x056:  // DCBF
		case 0x0f6:  // DCBTST
		case 0x116:  // DCBT
		case 0x256:  // SYNC
		case 0x356:  // EIEIO
		case 0x1d6:  // DCBI
		case 0x236:  // TLBSYNC
			// effective no-ops
			return true;

		case 0x3d6:  // ICBI
			// MMU mapping changes will now invalidate code blocks, so this brute
			// force approach should never be needed.  But it's here just in case.
			if (m_drcoptions & PPCDRC_FULL_CACHE_FLUSH)
			{
				compiler->checkints = false;
				generate_update_cycles(block, compiler, desc->pc + 4, false);      // <subtract cycles>
				save_fast_iregs(block);                                            // <save fastregs>
				save_fast_fregs(block);
				UML_MOV(block, mem(&m_core->pc), desc->pc + 4);                    // mov     [pc],desc->pc+4
				UML_EXIT(block, EXECUTE_RESET_CACHE);                              // exit    EXECUTE_RESET_CACHE
			}
			else
			{
				// invalidate the page's hash entries so no stale block can be
				// re-entered.  The entry checksum can't catch this on its own
				// because blocks re-entered through a local branch label bypass it.
				UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                 // add     i0,ra,rb
				UML_MOV(block, mem(&m_core->param0), I0);                          // mov     [param0],i0
				UML_MOV(block, mem(&m_core->param1), desc->pc);                    // mov     [param1],desc->pc
				UML_CALLC(block, cfunc_ppccom_execute_icbi, this);                 // callc   ppccom_execute_icbi,ppc
				// ppccom_execute_icbi() sets param1 if the page being
				// invalidated may include this block.  Exit now so the
				// remainder of the block is re-entered by a fresh lookup.
				generate_recompile_if(block, compiler, desc, uml::mem(&m_core->param1), EXECUTE_MISSING_CODE);
			}
			return true;

		case 0x3f6: // DCBZ
			{
				uml::code_label const skip = compiler->labelnum++;
				UML_ADD(block, I0, R32Z(G_RA(op)), R32(G_RB(op)));                          // add     i0,ra,rb
				if ((op >> 26) == 4) // Gekko DCBZ_L
				{
					UML_TEST(block, SPR32(SPRGEKKO_HID2), 0x10000000);                      // test    [hid2],LCE
					UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_PROGRAM], 0x80000);      // exh     program,0x80000,z
					UML_TEST(block, SPR32(SPR603_HID0), 0x4000);                            // test    [hid0],DCE
					UML_MOVc(block, COND_Z, SPR32(SPROEA_DSISR), DSISR_IDX(op));            // mov     [dsisr],DSISR_IDX(op),z
					UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_ALIGN], I0);             // exh     align,i0,z
				}
				UML_AND(block, mem(&m_core->tempaddr), I0, ~(m_cache_line_size - 1));
																							// and     [tempaddr],i0,~(cache_line_size - 1)
				if (m_drcoptions & PPCDRC_MACOS_CACHE_HACK)
				{
					UML_MOV(block, mem(&m_core->param0), mem(&m_core->tempaddr));   // mov     [param0],[tempaddr]
					UML_CALLC(block, cfunc_ppccom_dcbz_check, this);                // callc   ppccom_dcbz_check,ppc
					UML_CMP(block, mem(&m_core->param1), 0);                        // cmp     [param1],0
					UML_JMPc(block, COND_E, skip);                                  // je      skip
				}
				for (item = 0; item < m_cache_line_size / 8; item++)
				{
					UML_ADD(block, I0, mem(&m_core->tempaddr), 8 * item);           // add     i0,[tempaddr],8*item
					UML_DMOV(block, I1, 0);                                         // dmov    i1,0
					UML_CALLH(block, *m_write64[m_core->mode]);                     // callh   write64
				}
				UML_LABEL(block, skip);                                         // skip:
			}
			return true;

		case 0x132:  // TLBIE
			UML_MOV(block, mem(&m_core->param0), R32(G_RB(op)));                // mov     [param0],rb
			UML_CALLC(block, cfunc_ppccom_execute_tlbie, this);                 // callc   ppccom_execute_tlbie,ppc
			return true;

		case 0x172:  // TLBIA
			UML_CALLC(block, cfunc_ppccom_execute_tlbia, this);                // callc   ppccom_execute_tlbia,ppc
			return true;

		case 0x3d2:  // TLBLD
			assert(m_cap & PPCCAP_603_MMU);
			UML_MOV(block, mem(&m_core->param0), R32(G_RB(op)));                // mov     [param0],rb
			UML_MOV(block, mem(&m_core->param1), 0);                            // mov     [param1],0
			UML_CALLC(block, cfunc_ppccom_execute_tlbl, this);                  // callc   ppccom_execute_tlbl,ppc
			return true;

		case 0x3f2:  // TLBLI
			assert(m_cap & PPCCAP_603_MMU);
			UML_MOV(block, mem(&m_core->param0), R32(G_RB(op)));                // mov     [param0],rb
			UML_MOV(block, mem(&m_core->param1), 1);                            // mov     [param1],1
			UML_CALLC(block, cfunc_ppccom_execute_tlbl, this);                  // callc   ppccom_execute_tlbl,ppc
			return true;

		case 0x013:  // MFCR
			UML_SHL(block, I0, CR32(0), 28);                                       // shl     i0,cr(0),28
			UML_ROLAND(block, I1, CR32(1), 24, 0x0f000000);                        // roland  i1,cr(1),24,0x0f000000
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(2), 20, 0x00f00000);                        // roland  i1,cr(2),20,0x00f00000
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(3), 16, 0x000f0000);                        // roland  i1,cr(3),16,0x000f0000
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(4), 12, 0x0000f000);                        // roland  i1,cr(4),12,0x0000f000
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(5), 8, 0x00000f00);                         // roland  i1,cr(5),8,0x00000f00
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(6), 4, 0x000000f0);                         // roland  i1,cr(6),4,0x000000f0
			UML_OR(block, I0, I0, I1);                                             // or      i0,i0,i1
			UML_ROLAND(block, I1, CR32(7), 0, 0x0000000f);                         // roland  i1,cr(7),0,0x0000000f
			UML_OR(block, R32(G_RD(op)), I0, I1);                                  // or      rd,i0,i1
			return true;

		case 0x053:  // MFMSR
			UML_MOV(block, R32(G_RD(op)), MSR32);                                  // mov     rd,msr
			return true;

		case 0x153:  // MFSPR
		{
			uint32_t spr = compute_spr(G_SPR(op));
			if (spr == SPR_LR || spr == SPR_CTR || (spr >= SPROEA_SPRG0 && spr <= SPROEA_SPRG3))
				UML_MOV(block, R32(G_RD(op)), SPR32(spr));                         // mov     rd,spr
			else if (spr == SPR_XER)
			{
				UML_SHL(block, I0, XERSO32, 31);                                   // shl     i0,[xerso],31
				UML_OR(block, R32(G_RD(op)), SPR32(spr), I0);                      // or      [rd],[xer],i0
			}
			else if (spr == SPROEA_PVR)
				UML_MOV(block, R32(G_RD(op)), m_flavor);                           // mov     rd,flavor
			else if (spr == SPR601_MQ && m_flavor != PPC_MODEL_601)
				UML_MOV(block, R32(G_RD(op)), 0);
			else
			{
				generate_update_cycles(block, compiler, desc->pc, false);          // <update cycles>
				UML_MOV(block, mem(&m_core->param0), spr);                         // mov     [param0],spr
				UML_CALLC(block, cfunc_ppccom_execute_mfspr, this);                // callc   ppccom_execute_mfspr,ppc
				UML_MOV(block, R32(G_RD(op)), mem(&m_core->param1));                           // mov     rd,[param1]
			}
			return true;
		}

		case 0x253: // MFSR
			UML_MOV(block, R32(G_RD(op)), SR32(G_SR(op)));                                  // mov     rd,sr
			return true;

		case 0x293:  // MFSRIN
			UML_SHR(block, I0, R32(G_RB(op)), 28);                              // shr     i0,G_RB,28
			UML_LOAD(block, R32(G_RD(op)), &m_core->sr[0], I0, SIZE_DWORD, SCALE_x4);      // load    rd,sr,i0,dword
			return true;

		case 0x173:  // MFTB
		{
			uint32_t tbr = compute_spr(G_SPR(op));
			if (tbr != SPRVEA_TBL_R && tbr != SPRVEA_TBU_R)
				return false;
			generate_update_cycles(block, compiler, desc->pc, false);               // <update cycles>
			UML_MOV(block, mem(&m_core->param0), tbr);                                 // mov     [param0],tbr
			UML_CALLC(block, cfunc_ppccom_execute_mftb, this);                                     // callc   ppccom_execute_mftb,ppc
			UML_MOV(block, R32(G_RD(op)), mem(&m_core->param1));                               // mov     rd,[param1]
			return true;
		}

		case 0x090:  // MTCRF
			UML_MOV(block, I0, R32(G_RS(op)));                                          // mov     i0,rs
			if (G_CRM(op) & 0x80) UML_ROLAND(block, CR32(0), I0, 4, 0xf);   // roland  cr(0),i0,4,0x0f
			if (G_CRM(op) & 0x40) UML_ROLAND(block, CR32(1), I0, 8, 0xf);   // roland  cr(1),i0,8,0x0f
			if (G_CRM(op) & 0x20) UML_ROLAND(block, CR32(2), I0, 12, 0xf);  // roland  cr(2),i0,12,0x0f
			if (G_CRM(op) & 0x10) UML_ROLAND(block, CR32(3), I0, 16, 0xf);  // roland  cr(3),i0,16,0x0f
			if (G_CRM(op) & 0x08) UML_ROLAND(block, CR32(4), I0, 20, 0xf);  // roland  cr(4),i0,20,0x0f
			if (G_CRM(op) & 0x04) UML_ROLAND(block, CR32(5), I0, 24, 0xf);  // roland  cr(5),i0,24,0x0f
			if (G_CRM(op) & 0x02) UML_ROLAND(block, CR32(6), I0, 28, 0xf);  // roland  cr(6),i0,28,0x0f
			if (G_CRM(op) & 0x01) UML_ROLAND(block, CR32(7), I0, 0, 0xf);   // roland  cr(7),i0,0,0x0f
			return true;

		case 0x092:  // MTMSR
			if (m_cap & PPCCAP_603_MMU)
				UML_XOR(block, I0, MSR32, R32(G_RS(op)));                       // xor     i0,msr32,rs
			UML_MOV(block, MSR32, R32(G_RS(op)));                               // mov     msr,rs
			if (m_cap & PPCCAP_603_MMU)
			{
				UML_TEST(block, I0, MSR603_TGPR);                               // test    i0,tgpr
				UML_CALLHc(block, COND_NZ, *m_swap_tgpr);                       // callh   swap_tgpr,nz
			}
			generate_update_mode(block);                                        // <update mode>
			compiler->checkints = true;                                         // mtmsr can enable MSR[EE] so recheck pending interrupts
			if (m_cap & PPCCAP_OEA)
			{
				// Setting MSR[POW] enters nap/doze/sleep: instruction fetch stops until an
				// exception is taken (which clears POW again).  Used by the OS X idle task.
				uml::code_label const nosleep = compiler->labelnum++;
				UML_TEST(block, MSR32, MSROEA_POW);                             // test    msr,POW
				UML_JMPc(block, COND_Z, nosleep);                               // jmp     nosleep,z
				UML_TEST(block, mem(&m_core->irq_pending), ~uint32_t(0));       // test    [irq_pending],~0
				UML_JMPc(block, COND_NZ, nosleep);                              // jmp     nosleep,nz
				UML_MOV(block, mem(&m_core->pc), desc->pc + 4);                 // resume after MTMSR when the interrupt wakes the CPU
				save_fast_iregs(block);                                         // <save fastregs>
				save_fast_fregs(block);
				UML_MOV(block, mem(&m_core->icount), 0);                        // mov     [icount],0
				UML_EXIT(block, EXECUTE_OUT_OF_CYCLES);                         // exit    EXECUTE_OUT_OF_CYCLES
				UML_LABEL(block, nosleep);                                      // nosleep:
			}
			return true;

		case 0x1d3:  // MTSPR
		{
			uint32_t spr = compute_spr(G_SPR(op));
			if (spr == SPR_LR || spr == SPR_CTR || (spr >= SPROEA_SPRG0 && spr <= SPROEA_SPRG3))
				UML_MOV(block, SPR32(spr), R32(G_RS(op)));                      // mov     spr,rs
			else if (spr == SPR_XER)
			{
				UML_AND(block, SPR32(spr), R32(G_RS(op)), ~XER_SO);             // and     spr,rs,~XER_SO
				UML_SHR(block, XERSO32, R32(G_RS(op)), 31);                     // shr     [xerso],rs,31
			}
			else if (spr == SPROEA_PVR)
				;                                                               // read only
			else
			{
				generate_update_cycles(block, compiler, desc->pc, false);       // <update cycles>
				UML_MOV(block, mem(&m_core->param0), spr);                      // mov     [param0],spr
				UML_MOV(block, mem(&m_core->param1), R32(G_RS(op)));            // mov     [param1],rs
				UML_CALLC(block, cfunc_ppccom_execute_mtspr, this);             // callc   ppccom_execute_mtspr,ppc
				if (spr == SPR603_HID0 && m_flavor == PPC_MODEL_601)
				{
					// the little endian mode bit is in HID0 on PPC601;
					// thus, update mode for that scenario in case HID0_LM changed
					generate_update_mode(block);                                // <update mode>
				}
				else if (spr == SPR603_HID0 && has_icache_flash_invalidate())
				{
					// ppccom_execute_mtspr() sets param1 if an icache flash
					// invalidate discarded compiled code, which may include this
					// block.  Exit so execution continues with a fresh lookup.
					generate_recompile_if(block, compiler, desc, uml::mem(&m_core->param1), EXECUTE_MISSING_CODE);
				}
				compiler->checkints = true;
				generate_update_cycles(block, compiler, desc->pc + 4, true);    // <update cycles>
			}
			return true;
		}

		case 0x0d2:  // MTSR
			UML_MOV(block, mem(&m_core->param0), G_SR(op));                     // mov     [param0],G_SR
			UML_MOV(block, mem(&m_core->param1), R32(G_RS(op)));                // mov     [param1],rs
			UML_CALLC(block, cfunc_ppccom_execute_mtsr, this);                  // callc   ppccom_execute_mtsr,ppc
			return true;

		case 0x0f2:  // MTSRIN
			UML_SHR(block, I0, R32(G_RB(op)), 28);                              // shr     i0,G_RB,28
			UML_MOV(block, mem(&m_core->param0), I0);                           // mov     [param0],i0
			UML_MOV(block, mem(&m_core->param1), R32(G_RS(op)));                // mov     [param1],rs
			UML_CALLC(block, cfunc_ppccom_execute_mtsr, this);                  // callc   ppccom_execute_mtsr,ppc
			return true;

		case 0x200:  // MCRXR
			UML_ROLAND(block, I0, SPR32(SPR_XER), 4, 0x0f);                     // roland  i0,[xer],4,0x0f
			UML_SHL(block, I1, XERSO32, 3);                                     // shl     i1,[xerso],3
			UML_OR(block, CR32(G_CRFD(op)), I0, I1);                            // or      [crd],i0,i1
			UML_AND(block, SPR32(SPR_XER), SPR32(SPR_XER), ~0xf0000000);        // and     [xer],[xer],~0xf0000000
			UML_MOV(block, XERSO32, 0);                                         // mov     [xerso],0
			return true;

		case 0x106:  // ICBT
		case 0x1c6:  // DCCCI
		case 0x3c6:  // ICCCI
			assert(m_cap & PPCCAP_4XX);
			/* effective no-nop */
			return true;

		case 0x1e6:  // DCREAD
		case 0x3e6:  // ICREAD
			assert(m_cap & PPCCAP_4XX);
			UML_MOV(block, R32(G_RT(op)), 0);                                   // mov     rt,0
			return true;

		case 0x143:  // MFDCR
		{
			uint32_t spr = compute_spr(G_SPR(op));
			assert(m_cap & PPCCAP_4XX);
			generate_update_cycles(block, compiler, desc->pc, false);           // <update cycles>
			UML_MOV(block, mem(&m_core->param0), spr);                          // mov     [param0],spr
			UML_CALLC(block, cfunc_ppccom_execute_mfdcr, this);                 // callc   ppccom_execute_mfdcr,ppc
			UML_MOV(block, R32(G_RD(op)), mem(&m_core->param1));                // mov     rd,[param1]
			return true;
		}

		case 0x1c3:  // MTDCR
		{
			uint32_t spr = compute_spr(G_SPR(op));
			assert(m_cap & PPCCAP_4XX);
			generate_update_cycles(block, compiler, desc->pc, false);           // <update cycles>
			UML_MOV(block, mem(&m_core->param0), spr);                          // mov     [param0],spr
			UML_MOV(block, mem(&m_core->param1), R32(G_RS(op)));                // mov     [param1],rs
			UML_CALLC(block, cfunc_ppccom_execute_mtdcr, this);                 // callc   ppccom_execute_mtdcr,ppc
			compiler->checkints = true;
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;
		}

		case 0x083:  // WRTEE
			assert(m_cap & PPCCAP_4XX);
			UML_ROLINS(block, MSR32, R32(G_RS(op)), 0, MSR_EE);                 // rolins  msr,rs,0,MSR_EE
			compiler->checkints = true;
			generate_update_cycles(block, compiler, desc->pc + 4, true);        // <update cycles>
			return true;

		case 0x0a3:  // WRTEEI
			assert(m_cap & PPCCAP_4XX);
			if (op & MSR_EE)
			{
				UML_OR(block, MSR32, MSR32, MSR_EE);                                    // or      msr,msr,MSR_EE
				compiler->checkints = true;
				generate_update_cycles(block, compiler, desc->pc + 4, true);       // <update cycles>
			}
			else
				UML_AND(block, MSR32, MSR32, ~MSR_EE);                                  // and     msr,msr,~MSR_EE
			return true;

		case 0x254:  // ESA
			assert(m_flavor == PPC_MODEL_602);

			// TODO: SE bit page attribute checking
			UML_TEST(block, MSR32, MSR602_SA);                                              // test    [msr],MSR602_SA
			UML_EXHc(block, COND_NZ, *m_exception[EXCEPTION_PROGRAM], 0x20000);             // exh program,0x20000,nz
			UML_ROLINS(block, SPR32(SPR602_ESASRR), MSR32, 17, SPR602_ESASRR_EE);           // rolins  msr32,esasrr,17,1
			UML_ROLINS(block, SPR32(SPR602_ESASRR), MSR32, 11, SPR602_ESASRR_SA);           // rolins  msr32,esasrr,11,2
			UML_ROLINS(block, SPR32(SPR602_ESASRR), MSR32, 11, SPR602_ESASRR_AP);           // rolins  msr32,esasrr,11,4
			UML_ROLINS(block, SPR32(SPR602_ESASRR), MSR32, 21, SPR602_ESASRR_PR);           // rolins  msr32,esasrr,21,8
			UML_AND(block, MSR32, MSR32, ~(MSR602_AP | MSR_EE | MSR_PR));                   // and     msr,msr,~(MSR_EE | MSR_PR | MSR_AP)
			UML_OR(block, MSR32, MSR32, MSR602_SA);                                         // or      msr,msr,MSR_SA
			generate_update_mode(block);                                                    // <update mode>
			return true;

		case 0x274:  // DSA
			assert(m_flavor == PPC_MODEL_602);

			UML_TEST(block, MSR32, MSR602_SA);                                              // test    [msr],MSR602_SA
			UML_EXHc(block, COND_Z, *m_exception[EXCEPTION_PROGRAM], 0x20000);              // exh program,0x20000,z
			UML_ROLINS(block, MSR32, SPR32(SPR602_ESASRR), 15, MSR_EE);                     // rolins  msr32,esasrr,15,0x00008000
			UML_ROLINS(block, MSR32, SPR32(SPR602_ESASRR), 21, MSR602_SA);                  // rolins  msr32,esasrr,21,0x00400000
			UML_ROLINS(block, MSR32, SPR32(SPR602_ESASRR), 21, MSR602_AP);                  // rolins  msr32,esasrr,21,0x00800000
			UML_ROLINS(block, MSR32, SPR32(SPR602_ESASRR), 11, MSR_PR);                     // rolins  msr32,esasrr,11,0x00004000
			generate_update_mode(block);                                                    // <update mode>
			return true;
	}

	return false;
}


/*-------------------------------------------------
    generate_instruction_3b - compile opcodes in
    the 0x3b group
-------------------------------------------------*/

bool ppc_device::generate_instruction_3b(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	uint32_t op = desc->opptr;
	uint32_t opswitch = (op >> 1) & 0x1f;

	switch (opswitch)
	{
		case 0x12:  // FDIVSx
			if (!(m_drcoptions & PPCDRC_ACCURATE_SINGLES))
				return generate_instruction_3f(block, compiler, desc);
			generate_fp_invalid_div(block, F64(G_RA(op)), F64(G_RB(op)));
			UML_FDDIV(block, F0, F64(G_RA(op)), F64(G_RB(op)));                         // fddiv   f0,ra,rb
			UML_FDRNDS(block, F64(G_RD(op)), F0);                                       // fdrnds  rd,f0
			generate_fp_flags(block, desc);
			return true;

		case 0x18:  // FRESx
			if (m_flavor == PPC_MODEL_601)                                              // 601 has no fres
			{
				return false;
			}
			generate_fp_invalid_res(block, F64(G_RB(op)));
			if (m_cap & PPCCAP_FRES_FULL)
			{
				UML_FDDIV(block, F0, mem(&m_core->fp1), F64(G_RB(op)));                 // fddiv   f0,[fp1],rb
				UML_FDRNDS(block, F64(G_RD(op)), F0);                                   // fdrnds  rd,f0
			}
			else
			{
				UML_FSFRFLT(block, F0, F64(G_RB(op)), SIZE_QWORD);                      // fsfrflt f0,rb,qword
				UML_FSRECIP(block, F0, F0);                                             // fsrecip f0,f0
				UML_FDFRFLT(block, F64(G_RD(op)), F0, SIZE_DWORD);                      // fdfrflt rd,f0,dword
			}
			generate_fp_flags(block, desc);
			return true;

		default:
			return generate_fp_arithmetic(block, compiler, desc);
	}
}


/*-------------------------------------------------
    generate_instruction_3f - compile opcodes in
    the 0x3f group
-------------------------------------------------*/

bool ppc_device::generate_instruction_3f(drcuml_block &block, compiler_state *compiler, const opcode_desc *desc)
{
	uint32_t op = desc->opptr;
	uint32_t opswitch = (op >> 1) & 0x3ff;

	if (opswitch & 0x10)
	{
		opswitch &= 0x1f;
		switch (opswitch)
		{
			case 0x12:  // FDIVx
				generate_fp_invalid_div(block, F64(G_RA(op)), F64(G_RB(op)));
				UML_FDDIV(block, F64(G_RD(op)), F64(G_RA(op)), F64(G_RB(op)));              // fddiv   rd,ra,rb
				generate_fp_flags(block, desc);
				return true;

			case 0x1a:  // FRSQRTEx
				if (m_flavor == PPC_MODEL_601)                                          // 601 has no frsqrte
				{
					return false;
				}
				generate_fp_invalid_sqrt(block, F64(G_RB(op)), true);
				UML_FDRSQRT(block, F64(G_RD(op)), F64(G_RB(op)));                           // fdrsqrt rd,rb
				generate_fp_flags(block, desc);
				return true;

			case 0x17:  // FSELx
				if (m_flavor == PPC_MODEL_601)                                              // 601 has no fsel
				{
					return false;
				}
				UML_FDCMP(block, F64(G_RA(op)), mem(&m_core->fp0));                         // fdcmp   f0,ra,[fp0]
				UML_FDMOVc(block, COND_AE, F64(G_RD(op)), F64(G_REGC(op)));                 // fdmov   rd,rc,AE
				UML_FDMOVc(block, COND_B, F64(G_RD(op)), F64(G_RB(op)));                    // fdmov   rd,rb,B
				return true;

			default:
				return generate_fp_arithmetic(block, compiler, desc);
		}
	}
	else
	{
		switch (opswitch)
		{
			case 0x32e:  // FCTIDx - 64-bit only
			case 0x32f:  // FCTIDZx - 64-bit only
			case 0x34e:  // FCFIDx - 64-bit only
				return false;

			case 0x000:  // FCMPU
			case 0x020:  // FCMPO
				generate_fp_compare(block, compiler, op, F64(G_RA(op)), F64(G_RB(op)));
				return true;

			case 0x00c:  // FRSPx
				generate_fp_invalid_rsp(block, F64(G_RB(op)));
				UML_FDRNDS(block, F64(G_RD(op)), F64(G_RB(op)));                            // fdrnds  rd,rb
				generate_fp_flags(block, desc);
				return true;

			case 0x00e:  // FCTIWx
				UML_FDTOINT(block, I0, F64(G_RB(op)), SIZE_DWORD, ROUND_DEFAULT);           // fdtoint i0,rb,dword,default
				UML_DAND(block, mem(&m_core->tempdata.w.l), I0, 0xffffffff);                // dand    i0,i0,0xffffffff
				UML_FDMOV(block, F64(G_RD(op)), mem(&m_core->tempdata.w.l));                // fdmovr  rd,i0
				return true;

			case 0x00f:  // FCTIWZx
				UML_FDTOINT(block, I0, F64(G_RB(op)), SIZE_DWORD, ROUND_TRUNC);             // fdtoint i0,rb,dword,default
				UML_DAND(block, mem(&m_core->tempdata.w.l), I0, 0xffffffff);                // dand    i0,i0,0xffffffff
				UML_FDMOV(block, F64(G_RD(op)), mem(&m_core->tempdata.w.l));                // fdmovr  rd,i0
				return true;

			case 0x028:  // FNEGx
				UML_FDNEG(block, F64(G_RD(op)), F64(G_RB(op)));                             // fdneg   rd,rb
				return true;

			case 0x048:  // FMRx
				UML_FDMOV(block, F64(G_RD(op)), F64(G_RB(op)));                             // fdmov   rd,rb
				return true;

			case 0x088:  // FNABSx
				UML_FDABS(block, F0, F64(G_RB(op)));                                        // fdabs   f0,rb
				UML_FDNEG(block, F64(G_RD(op)), F0);                                        // fdneg   rd,f0
				return true;

			case 0x108:  // FABSx
				UML_FDABS(block, F64(G_RD(op)), F64(G_RB(op)));                             // fdabs   rd,rb
				return true;

			case 0x046:  // MTFSB0x
				UML_AND(block, FPSCR32, FPSCR32, ~(0x80000000 >> G_CRBD(op)));              // and     fpscr32,fpscr32,~(0x80000000 >> G_CRBD)
				if (G_CRBD(op) >= 30)                                                       // crbD 30/31 = FPSCR[RN]
					generate_set_fmod(block);
				return true;

			case 0x026:  // MTFSB1x
				UML_OR(block, FPSCR32, FPSCR32, 0x80000000 >> G_CRBD(op));                  // or      fpscr32,fpscr32,(0x80000000 >> G_CRBD)
				if (G_CRBD(op) >= 30)                                                       // crbD 30/31 = FPSCR[RN]
					generate_set_fmod(block);
				return true;

			case 0x040:  // MCRFS
				UML_ROLAND(block, CR32(G_CRFD(op)), FPSCR32, ((G_CRFS(op) - 7) & 7) * 4, 0x0f);
																							// roland  [crd],[fpscr],shift,0x0f
				UML_AND(block, FPSCR32, FPSCR32, ~CRMASK(G_CRFS(op)));                      // and     fpscr,fpscr,~crmask[crfs]
				return true;

			case 0x247:  // MFFSx
				UML_MOV(block, mem(&m_core->tempdata.w.l), FPSCR32);                        // mov     [tempdata],fpscr
				UML_FSMOV(block, F64(G_RD(op)), mem(&m_core->tempdata.d));                  // fsmov   rd,fpscr
				return true;

			case 0x2c7:  // MTFSFx
				UML_FDMOV(block, mem(&m_core->tempdata.d), F64(G_RB(op)));                  // fdmov   [tempdata],fb
				UML_ROLINS(block, FPSCR32, mem(&m_core->tempdata.w.l), 0, compute_crf_mask(G_FM(op)));
																							// rolins  fpscr,rb,0,crf_mask
				generate_set_fmod(block);                                                   // FPSCR[RN] may have changed
				return true;

			case 0x086:  // MTFSFIx
				UML_ROLINS(block, FPSCR32, G_IMM(op), 28 - 4 * G_CRFD(op), CRMASK(G_CRFD(op)));
																							// rolins  fpscr,rb,0,crf_mask
				if (G_CRFD(op) == 7)                                                        // field 7 = FPSCR[RN]
					generate_set_fmod(block);
				return true;
		}
	}

	return false;
}



/***************************************************************************
    CODE LOGGING HELPERS
***************************************************************************/

/*-------------------------------------------------
    log_add_disasm_comment - add a comment
    including disassembly of a PowerPC instruction
-------------------------------------------------*/

void ppc_device::log_add_disasm_comment(drcuml_block &block, uint32_t pc, uint32_t op)
{
	if (m_drcuml.logging())
	{
		std::ostringstream stream;
		stream.imbue(std::locale::classic());
		m_dasm.dasm_one(stream, pc, op);
		block.append_comment("%08X: %s", pc, std::move(stream).str());
	}
}


/*-------------------------------------------------
    log_opcode_desc - log a list of descriptions
-------------------------------------------------*/

void ppc_device::log_opcode_desc(const opcode_desc *desclist, int indent)
{
	util::ovectorstream buffer;
	buffer.imbue(std::locale::classic());

	// assume no indent is the start of a sequence and needs a heading
	if (indent == 0)
		m_drcuml.log_printf("\nDescriptor list @ %08X\n", desclist->pc);

	// output each description
	for ( ; desclist != nullptr; desclist = desclist->next())
	{
		buffer.clear();
		buffer.seekp(0);
		desclist->log_flags(buffer);
		buffer.put('\0');
		m_drcuml.log_printf("%08X [%08X] t:%08X f:%s: ", desclist->pc, desclist->physpc, desclist->targetpc, &buffer.vec()[0]);

		// disassemble the current instruction and output it to the log
		buffer.clear();
		buffer.seekp(0);
		if (desclist->virtual_noop())
			buffer << "<virtual nop>";
		else
			m_dasm.dasm_one(buffer, desclist->pc, desclist->opptr);
		buffer.put('\0');
		m_drcuml.log_printf(
				(desclist->regin.any() || desclist->regout.any()) ? "%-30s" : "%s",
				&buffer.vec()[0]);

		// output register dependencies
		buffer.clear();
		buffer.seekp(0);
		if (desclist->regin.any())
		{
			desclist->log_registers_used(buffer);
			if (desclist->regout.any())
				buffer << ' ';
		}
		if (desclist->regout.any())
			desclist->log_registers_modified(buffer);
		buffer.put('\0');
		m_drcuml.log_printf("%s\n", &buffer.vec()[0]);

		// if we have a delay slot, output it recursively
		if (desclist->delay.first() != nullptr)
			log_opcode_desc(desclist->delay.first(), indent + 1);

		// at the end of a sequence add a dividing line
		if (desclist->end_sequence())
			m_drcuml.log_printf("-----\n");
	}
}
