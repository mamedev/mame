// license:BSD-3-Clause
// copyright-holders:
/*
    AMD Athlon 64 X2 5050e (Brisbane, revision G2), legacy execution modes.
    See AMD publication 32559, BIOS and Kernel Developer's Guide for AMD
    NPT Family 0Fh Processors, chapters 13 and 14.

    Uses the i386 interpreter and its approximate Pentium timings, with
    a guarded UML block recompiler for hot legacy 32-bit code.
    Long mode, SVM, 3DNow!, SSE3 and the full local APIC are not implemented.
    Several configuration MSRs currently retain state only.
*/
#include "emu.h"
#include "k8.h"
#include "i386priv.h"

#include "emumem_hea.h"
#include "emumem_hem.h"
#include "multibyte.h"

#include <bit>
#include <vector>

#define LOG_MSR_ACCESS (1U << 1)
#define LOG_IPI        (1U << 2)
//#define VERBOSE (LOG_MSR_ACCESS | LOG_IPI)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(ATHLON64_X2, athlon64_x2_device, "athlon64x2", "AMD Athlon 64 X2 5050e (Brisbane)")

namespace {

constexpr u32 APIC_ENABLE = 0x800;
constexpr u32 APIC_BSP = 0x100;
constexpr u32 LAPIC_BASE = 0xfee00000;
constexpr u64 DRAM_ATTRIBUTES = 0x1818181818181818ULL;
constexpr bool fixed_mtrr(u32 index)
{
	return index == 0x250 || index == 0x258 || index == 0x259 || (index >= 0x268 && index <= 0x26f);
}

constexpr u64 ADDRESS_MASK = 0xfffffff000ULL; // 40-bit physical address field
}

#include "k8drc.hxx"

athlon64_x2_device::athlon64_x2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: pentium_device(mconfig, ATHLON64_X2, tag, owner, clock)
	, m_eoi(*this)
{
	set_vtlb_dynamic_entries(512);
}

athlon64_x2_device::~athlon64_x2_device() = default;

void athlon64_x2_device::device_start()
{
	i386_common_init();
#if !defined(DEBUG_MISSING_OPCODE) && !defined(TEST_TLB)
	if (allow_drc() && !debugger_enabled())
	{
		m_recompiler = std::make_unique<recompiler>(*this);
		static constexpr drc_hooks hooks =
		{
			[](i386_device &cpu) { return static_cast<athlon64_x2_device &>(cpu).m_recompiler->run(); },
			[](i386_device &cpu, u8 op, u32 pc) { static_cast<athlon64_x2_device &>(cpu).repeat_dwords(op, pc); }
		};
		m_drc = &hooks;
	}
#endif
	m_fetch_notifier = m_program->add_change_notifier([this](read_or_write mode)
	{
		if (m_recompiler || (u32(mode) & u32(read_or_write::READ)))
		{
			m_fetch_size = 0;
			m_fetch_ram = nullptr;
			m_write_ram = nullptr;
			m_fetch_update = true;
		}
	});
	register_state_i386_x87_xmm();
	build_x87_opcode_table();
	build_opcode_table(OP_I386 | OP_FPU | OP_I486 | OP_PENTIUM | OP_PPRO | OP_MMX | OP_SSE | OP_SSE2 | OP_K8);
	m_cycle_table_rm = cycle_table_rm[CPU_CYCLES_PENTIUM].get();
	m_cycle_table_pm = cycle_table_pm[CPU_CYCLES_PENTIUM].get();

	m_timer = timer_alloc(FUNC(athlon64_x2_device::timer_expired), this);
	save_item(NAME(m_intr));
	save_item(NAME(m_halted));
	save_item(NAME(m_tsc));
	save_item(NAME(m_held));
	save_item(NAME(m_wait_sipi));
	save_item(NAME(m_apic_base));
	save_item(NAME(m_debugctl));
	save_item(NAME(m_branch_ip));
	save_item(NAME(m_lapic));
	save_item(NAME(m_mtrr));
	save_item(NAME(m_fixed));
	save_item(NAME(m_pat));
	save_item(NAME(m_default_type));
	save_item(NAME(m_mcg));
	save_item(NAME(m_mca));
	save_item(NAME(m_mca_mask));
	save_item(NAME(m_cpuid_mask));
	save_item(NAME(m_cpu_config));
	save_item(NAME(m_long_mode_msrs));
	save_item(NAME(m_sysenter));
	save_item(NAME(m_nb));
	save_item(NAME(m_name));
	save_item(NAME(m_smm_regs));
	save_item(NAME(m_fidvid_ctl));
	save_item(NAME(m_fidvid_status));
}

void athlon64_x2_device::device_stop()
{
	if (m_recompiler)
		m_recompiler->report();
	m_drc = nullptr;
	m_recompiler.reset();
}

void athlon64_x2_device::reset_core()
{
	pentium_device::device_reset();
	m_cr[0] = 0x60000010;
	m_eflags_mask = 0x003f7fd7;
	set_flags(2);
	m_debugctl = 0;
	std::fill_n(m_branch_ip, std::size(m_branch_ip), 0);
	m_dr[6] = 0xffff0ff0;
	m_dr[7] = 0x400;
	m_gdtr.limit = 0xffff;
	m_idtr.limit = 0xffff;
	m_sreg[CS].flags = 0x009b;
	for (auto &seg : m_sreg)
		seg.valid = true;

	m_cpuid_id0 = 0x68747541; // AuthenticAMD
	m_cpuid_id1 = 0x69746e65;
	m_cpuid_id2 = 0x444d4163;
	m_cpuid_max_input_value_eax = 1;
	m_cpu_version = REG32(EDX) = SIGNATURE;
	m_brand_id = (u32(m_core_id) << 24) | (2U << 16) | (8U << 8);
	// PAE is available. The non-PAE 36-bit large-page format is not.
	m_feature_flags = 0x178bfbff & ~FF_PSE36;
	m_lock = false;
	m_auto_clear_RF = true;
	m_drc_resume = 0;
	vtlb_flush_dynamic();
}

void athlon64_x2_device::device_reset()
{
	reset_core();
	m_intr = false;
	m_timer->adjust(attotime::never);
	m_held = m_core_id != 0;
	m_wait_sipi = false;
	m_halted = m_held;
	m_apic_base = LAPIC_BASE | APIC_ENABLE | (m_core_id ? 0 : APIC_BSP);
	std::fill_n(m_lapic, std::size(m_lapic), 0);
	m_lapic[0x02] = u32(m_core_id) << 24;
	m_lapic[0x03] = 0x00040010;
	m_lapic[0x0e] = 0xffffffff;
	m_lapic[0x0f] = 0xff;
	for (int i = 0x32; i <= 0x37; ++i)
		m_lapic[i] = 0x10000;
	std::fill_n(m_mtrr, std::size(m_mtrr), 0);
	std::fill_n(m_fixed, std::size(m_fixed), 0);
	std::fill_n(m_mcg, std::size(m_mcg), 0);
	std::fill_n(m_mca, std::size(m_mca), 0);
	std::fill_n(m_mca_mask, std::size(m_mca_mask), 0);
	std::fill_n(m_cpu_config, std::size(m_cpu_config), 0);
	m_cpuid_mask[0] = m_feature_flags;
	m_cpuid_mask[1] = (2ULL << 32) | (1U << 20) | (m_feature_flags & 0x0183fbff);
	std::fill_n(m_long_mode_msrs, std::size(m_long_mode_msrs), 0);
	std::fill_n(m_sysenter, std::size(m_sysenter), 0);
	std::fill_n(m_nb, std::size(m_nb), 0);
	m_nb[0x10] = 0x40000; // SYSCFG.MtrrFixDramEn
	std::fill_n(m_smm_regs, std::size(m_smm_regs), 0);
	m_pat = 0x0007040600070406ULL;
	m_default_type = 0;
	m_fidvid_ctl = 0;
	// 800 MHz + 18 * 100 MHz. Fixed nominal VID until voltage transitions are modelled.
	m_fidvid_status = 0x0010101000121212ULL;
	constexpr char brand[48] = "AMD Athlon(tm) Dual Core Processor 5050e";
	for (unsigned i = 0; i < std::size(m_name); ++i)
	{
		m_name[i] = 0;
		for (int j = 0; j < 8; ++j)
			m_name[i] |= u64(u8(brand[8 * i + j])) << (8 * j);
	}
}

void athlon64_x2_device::i486_cpuid()
{
	const u32 leaf = REG32(EAX);
	if (leaf == 0)
	{
		i386_device::i486_cpuid();
		return;
	}
	u32 a = 0, b = 0, c = 0, d = 0;
	switch (leaf)
	{
	case 1:
		a = SIGNATURE;
		b = m_brand_id;
		c = m_cpuid_mask[0] >> 32;
		d = u32(m_cpuid_mask[0]);
		if (!(m_apic_base & APIC_ENABLE))
			d &= ~(1U << 9);
		break;
	case 0x80000000:
		a = 0x80000008;
		b = m_cpuid_id0;
		d = m_cpuid_id1;
		c = m_cpuid_id2;
		break;
	case 0x80000001:
		a = SIGNATURE;
		// AM2 dual-core, BrandTableIndex 7, power limit 3, NN 25.
		// F2 AGESA derives 50 = NN + 15 + 10 * NC and appends "50e".
		b = 0x4e59;
		c = m_cpuid_mask[1] >> 32;
		d = u32(m_cpuid_mask[1]);
		if (!(m_apic_base & APIC_ENABLE))
			d &= ~(1U << 9);
		break;
	case 0x80000002:
	case 0x80000003:
	case 0x80000004:
		{
			const unsigned i = (leaf - 0x80000002) * 2;
			a = u32(m_name[i]);
			b = m_name[i] >> 32;
			c = u32(m_name[i + 1]);
			d = m_name[i + 1] >> 32;
		}
		break;
	case 0x80000005:
		a = 0xff08ff08;
		b = 0xff20ff20;
		c = d = 0x40020140; // 64 KiB, two ways, 64 byte lines
		break;
	case 0x80000006:
		b = 0x42004200;
		c = 0x02008140; // 512 KiB, 16 ways, 64 byte lines
		break;
	case 0x80000007:
		d = 0x00000007; // temperature sensor, FID, VID
		break;
	case 0x80000008:
		a = 0x00003028;
		c = 1; // two cores, legacy core-ID sizing
		break;
	}
	REG32(EAX) = a;
	REG32(EBX) = b;
	REG32(ECX) = c;
	REG32(EDX) = d;
	CYCLES(leaf == 1 ? CYCLES_CPUID_EAX1 : CYCLES_CPUID);
}

// AMD64 APM vol. 3, legacy-mode fast system calls. The processor
// synthesizes the hidden descriptors without reading the GDT or TSS.
void athlon64_x2_device::opcode_fast_system_call()
{
	const bool via_star = m_opcode == 0x05 || m_opcode == 0x07;
	const bool returning = m_opcode == 0x07 || m_opcode == 0x35;
	u16 selector;
	if (via_star)
	{
		if (!BIT(m_long_mode_msrs[0], 0) || !BIT(m_cpuid_mask[1], 11))
			FAULT(FAULT_UD, 0)
		selector = m_long_mode_msrs[1] >> (returning ? 48 : 32);
	}
	else
	{
		if (!(m_cpuid_mask[0] & FF_SEP))
			FAULT(FAULT_UD, 0)
		if (!(m_sysenter[0] & 0xfffc))
			FAULT(FAULT_GP, 0)
		selector = u16(m_sysenter[0]) + (returning ? 16 : 0);
	}
	if (!PROTECTED_MODE || (returning && m_CPL))
		FAULT(FAULT_GP, 0)

	const u8 privilege = returning ? 3 : 0;
	selector = (selector & 0xfffc) | privilege;
	m_sreg[CS] = { selector, u16(0xc09b | (privilege << 5)), 0, 0xffffffff, 1, true };
	if (m_opcode == 0x07)
	{
		// In legacy mode SYSRET leaves the hidden stack cache in place.
		m_sreg[SS].selector = selector + 8;
		m_IF = 1;
		m_eip = REG32(ECX);
	}
	else
	{
		m_sreg[SS] = { u16(selector + 8), u16(0xc093 | (privilege << 5)), 0, 0xffffffff, 1, true };
		if (returning)
		{
			m_eip = REG32(EDX);
			REG32(ESP) = REG32(ECX);
		}
		else
		{
			m_VM = m_IF = m_RF = 0;
			if (via_star)
			{
				REG32(ECX) = m_eip;
				m_eip = u32(m_long_mode_msrs[1]);
			}
			else
			{
				m_eip = u32(m_sysenter[2]);
				REG32(ESP) = u32(m_sysenter[1]);
			}
		}
	}
	m_CPL = privilege;
	m_performed_intersegment_jump = 1;
	CHANGE_PC(m_eip);
	if (m_debugctl & 3)
		record_branch();
	debugger_privilege_hook();
	CYCLES(1); // TODO: K8 timings
}

// Only architecturally recognised addresses have backing storage. Other MSRs
// must signal #GP via the common RDMSR/WRMSR handlers.
u64 *athlon64_x2_device::msr_storage(u32 index)
{
	if (index >= 0x200 && index <= 0x20f)
		return &m_mtrr[index - 0x200];
	if (index >= 0x268 && index <= 0x26f)
		return &m_fixed[3 + index - 0x268];
	if (index >= 0x400 && index <= 0x413)
		return &m_mca[index - 0x400];
	if (index >= 0xc0010030 && index <= 0xc0010035)
		return &m_name[index - 0xc0010030];
	if (index >= 0xc0010044 && index <= 0xc0010048)
		return &m_mca_mask[index - 0xc0010044];
	switch (index)
	{
	case 0xc0011004: case 0xc0011005: return &m_cpuid_mask[index & 1];
	case 0xc0011000: return &m_cpu_config[0]; // microcode configuration
	case 0xc001100d: return &m_cpu_config[1]; // logical processor count override
	case 0xc0011023: return &m_cpu_config[2]; // bus unit configuration
	case 0xc0011020: return &m_cpu_config[3]; // load/store configuration
	case 0xc0011021: return &m_cpu_config[4]; // instruction cache configuration
	case 0xc0011022: return &m_cpu_config[5]; // data cache configuration
	case 0x174: case 0x175: case 0x176: return &m_sysenter[index - 0x174];
	case 0x17a: case 0x17b: return &m_mcg[index - 0x17a];
	case 0x250: return &m_fixed[0];
	case 0x258: case 0x259: return &m_fixed[1 + index - 0x258];
	case 0x277: return &m_pat;
	case 0x2ff: return &m_default_type;
	case 0xc0000080: case 0xc0000081: case 0xc0000082: case 0xc0000083: case 0xc0000084:
		return &m_long_mode_msrs[index - 0xc0000080];
	case 0xc0000100: case 0xc0000101: case 0xc0000102:
		return &m_long_mode_msrs[5 + index - 0xc0000100];
	case 0xc0010010: // SYSCFG
	case 0xc0010015: // HWCR
	case 0xc0010016: case 0xc0010017: case 0xc0010018: case 0xc0010019: // IORRs
	case 0xc001001a: case 0xc001001d: // TOP_MEM and TOP_MEM2
	case 0xc001001f: // NB_CFG
		return &m_nb[index & 0x1f];
	case 0xc0010110: case 0xc0010112: case 0xc0010113:
		return &m_smm_regs[index & 3];
	default:
		return nullptr;
	}
}

u64 athlon64_x2_device::opcode_rdmsr(bool &valid_msr)
{
	const u32 index = REG32(ECX);
	valid_msr = !m_CPL;
	if (!valid_msr)
		return 0;
	LOGMASKED(LOG_MSR_ACCESS, "%s: RDMSR %08x\n", machine().describe_context(), index);
	switch (index)
	{
	case 0x10: return m_tsc + (m_base_cycles - m_cycles);
	case 0x1b: return m_apic_base;
	case 0x8b: return 0; // patch level
	case 0xfe: return 0x508; // eight variable pairs, fixed types, WC
	case 0x179: return 0x105; // five MCA banks, global control present
	case 0x1d9: return m_debugctl;
	case 0x1db: case 0x1dc: case 0x1dd: case 0x1de:
		return m_branch_ip[index - 0x1db];
	case 0xc0010041: return m_fidvid_ctl;
	case 0xc0010042: return m_fidvid_status;
	case 0xc0010111: return m_smbase;
	case 0xc0010114: return 0x18; // VM_CR: SVM disabled and locked
	}
	if (const u64 *reg = msr_storage(index))
	{
		if (fixed_mtrr(index) && !BIT(m_nb[0x10], 19))
			return *reg & ~DRAM_ATTRIBUTES;
		return *reg;
	}
	logerror("%s: unsupported RDMSR %08x\n", machine().describe_context(), index);
	valid_msr = false;
	return 0;
}

void athlon64_x2_device::opcode_wrmsr(u64 data, bool &valid_msr)
{
	const u32 index = REG32(ECX);
	valid_msr = !m_CPL;
	if (!valid_msr)
		return;
	LOGMASKED(LOG_MSR_ACCESS, "%s: WRMSR %08x = %016X\n", machine().describe_context(), index, data);
	switch (index)
	{
	case 0x10:
		m_tsc = data - (m_base_cycles - m_cycles);
		return;
	case 0x1b:
		if (data & ~(ADDRESS_MASK | APIC_ENABLE | APIC_BSP))
			valid_msr = false;
		else
		{
			m_apic_base = (data & ~u64(APIC_BSP)) | (m_apic_base & APIC_BSP);
			update_irq();
		}
		return;
	case 0x1d9: // DebugCtl: LBR, BTF and performance monitor pins
		if (data & ~0x3fULL)
			valid_msr = false;
		else
			m_debugctl = data;
		return;
	case 0xc0010020:
		// PATCH_LOADER is write-only. The interpreter cannot apply native
		// microcode, so report an unchanged patch level on the next read.
		LOGMASKED(LOG_MSR_ACCESS, "%s: microcode update ignored\n", tag());
		return;
	case 0xc0010041:
		m_fidvid_ctl = data & ~(1ULL << 16);
		if (BIT(data, 16))
			m_fidvid_status = (m_fidvid_status & ~0x3f0000003fULL) | (data & 0x3f) | ((data & 0x3f00) << 24);
		return;
	case 0xc0010114:
		if (data != 0x18)
			valid_msr = false;
		return;
	case 0xc0010111:
		m_smbase = u32(data) & 0xffff8000;
		return;
	case 0xc0000080:
		// Long mode and SVM are not exposed yet. LMA is read-only.
		if (data & ~0x801ULL)
		{
			valid_msr = false;
			return;
		}
		if (BIT(data ^ m_long_mode_msrs[0], 11))
			vtlb_flush_dynamic();
		break;
	case 0xc0011004: data &= m_feature_flags; break;
	case 0xc0011005: data &= (2ULL << 32) | (1U << 20) | (m_feature_flags & 0x0183fbff); break;
	case 0x174: data &= 0xffff; break;
	case 0x175: case 0x176: data &= 0xffffffff; break;
	case 0x2ff: data &= 0xcff; break;
	case 0xc001001a: case 0xc001001d: data &= 0xffff800000ULL; break;
	}
	if (u64 *reg = msr_storage(index))
	{
		// Once the BIOS clears MtrrFixDramModEn, changes to cache
		// types must not change the routing of the shadowed firmware.
		if (fixed_mtrr(index) && !BIT(m_nb[0x10], 19))
			data = (data & ~DRAM_ATTRIBUTES) | (*reg & DRAM_ATTRIBUTES);
		*reg = data;
		return;
	}
	logerror("%s: unsupported WRMSR %08x = %016X\n", machine().describe_context(), index, data);
	valid_msr = false;
}

// On power-up Cpu1En releases the second core at the firmware reset
// vector. A subsequent INIT instead places it in wait-for-SIPI.
void athlon64_x2_device::release_core(int state)
{
	if (state && m_held)
	{
		LOGMASKED(LOG_IPI, "%s: released at reset vector\n", tag());
		m_held = false;
		m_halted = false;
		machine().scheduler().add_quantum(attotime::from_usec(2), attotime::from_msec(1));
		machine().scheduler().synchronize();
	}
}

void athlon64_x2_device::execute_set_input(int inputnum, int state)
{
	if ((m_held || m_wait_sipi) && inputnum != INPUT_LINE_A20)
		return;
	if (inputnum == 0)
	{
		m_intr = state != CLEAR_LINE;
		update_irq();
	}
	else
		pentium_device::execute_set_input(inputnum, state);
}

// Select the largest intact, page-aligned RAM mapping. Check the installed
// read handler as well as the original map so taps, views, bank switching
// and overlays always go through normal MAME memory accesses.
void athlon64_x2_device::update_fetch_window()
{
	m_fetch_update = false;
	if constexpr (std::endian::native != std::endian::little)
		return;
	if (!m_program->map())
		return;

	std::vector<memory_entry> reads, writes;
	m_program->dump_maps(reads, writes);
	for (const address_map_entry &entry : m_program->map()->m_entrylist)
	{
		const offs_t base = entry.m_addrstart;
		const u32 size = entry.m_addrend - base + 1;
		if (entry.m_read.m_type != AMH_RAM || !entry.m_memory || entry.m_addrmirror || entry.m_addrmask || entry.m_addrselect
				|| ((base | size) & 0xfff) || !size)
			continue;

		if (size <= m_fetch_size)
			continue;
		// Removing a tap can leave adjacent ranges for the same handler.
		// Only use the direct pointer if that handler still covers every byte.
		handler_entry_read_memory<2, 0> *ram = nullptr;
		u64 next = base;
		for (const memory_entry &range : reads)
		{
			if (range.end < base || range.start > entry.m_addrend)
				continue;
			if (!ram)
				ram = dynamic_cast<handler_entry_read_memory<2, 0> *>(range.entry);
			if (!ram || range.entry != ram || range.start != next || range.end > entry.m_addrend || !range.context.empty())
			{
				ram = nullptr;
				break;
			}
			next = u64(range.end) + 1;
		}

		const u8 *const data = static_cast<const u8 *>(entry.m_memory);
		if (ram && next == u64(base) + size && ram->get_ptr(base) == data && ram->get_ptr(entry.m_addrend - 3) == data + size - 4)
		{
			m_fetch_base = base;
			m_fetch_ram = data;
			m_fetch_size = size;
			// Only permit stores to plain RAM with precisely the same backing.
			// Enclose all taps and other handlers in one page-aligned interval.
			// The guarded store still works outside it, e.g. when watching a
			// single USB completion word in a large main RAM mapping.
			m_write_ram = static_cast<u8 *>(entry.m_memory);
			m_slow_write_base = base;
			m_slow_write_size = size;
			if (m_recompiler && entry.m_write.m_type == AMH_RAM)
			{
				u32 first = ~0U, last = 0;
				next = base;
				for (const memory_entry &range : writes)
				{
					if (range.end < base || range.start > entry.m_addrend)
						continue;
					if (range.start != next || range.end > entry.m_addrend)
					{
						next = base;
						break;
					}
					auto *const writer = dynamic_cast<handler_entry_write_memory<2, 0> *>(range.entry);
					if (!writer || !range.context.empty() || ((range.start | (range.end + 1)) & 3)
						|| writer->get_ptr(range.start) != data + (range.start - base)
						|| writer->get_ptr(range.end - 3) != data + (range.end - 3 - base))
					{
						first = std::min(first, range.start & ~0xfffU);
						last = range.end | 0xfffU;
					}
					next = u64(range.end) + 1;
				}
				if (next == u64(base) + size)
				{
					m_slow_write_base = first;
					m_slow_write_size = first > last ? 0 : last - first + 1;
				}
			}
		}
	}
	if (m_recompiler)
		m_recompiler->update_memory_map();
}

u8 athlon64_x2_device::mem_pr8(offs_t address)
{
	// Recheck after a mapping change, outside the memory system notifier.
	if (m_fetch_update)
		update_fetch_window();
	return i386_device::mem_pr8(address);
}

bool athlon64_x2_device::nx_enabled() const
{
	return (m_cr[4] & CR4_PAE) && BIT(m_long_mode_msrs[0], 11);
}

// Legacy PAE uses four 64-bit directory pointers, then nine-bit indices.
// MAME's i386 program space and VTLB hold 32-bit physical addresses. Do
// not accidentally wrap a high physical address onto low RAM or MMIO.
bool athlon64_x2_device::i386_translate_address(int intention, bool debug, offs_t *address, vtlb_entry *entry)
{
	if (!(m_cr[0] & CR0_PG) || !(m_cr[4] & CR4_PAE))
		return i386_device::i386_translate_address(intention, debug, address, entry);

	if (entry)
		*entry = 0;
	const auto reserved = [entry]()
	{
		if (entry)
			*entry = PAGE_RESERVED;
		return false;
	};
	const u64 invalid = nx_enabled() ? 0x7fffff0000000000ULL : 0xffffff0000000000ULL;
	const u32 linear = *address;
	const u32 pdpt = (m_cr[3] & ~31U) + (linear >> 30) * 8;
	const u64 pointer = m_program->read_qword(pdpt);
	if (!BIT(pointer, 0))
		return false;
	if ((pointer >> 40) || (pointer & 0x1e6))
		return reserved();
	if (pointer >> 32)
		return false; // no page tables above installed memory
	const u32 pde_addr = (u32(pointer) & 0xfffff000) + BIT(linear, 21, 9) * 8;
	const u64 pde = m_program->read_qword(pde_addr);
	if (!BIT(pde, 0))
		return false;
	const bool large = BIT(pde, 7);
	if ((pde & invalid) || (large && (pde & 0x1fe000)))
		return reserved();
	if (!large && ((pde & ADDRESS_MASK) >> 32))
		return false;

	const u32 leaf_addr = large ? pde_addr : (u32(pde) & 0xfffff000) + BIT(linear, 12, 9) * 8;
	const u64 leaf = large ? pde : m_program->read_qword(leaf_addr);
	if (!BIT(leaf, 0))
		return false;
	if (leaf & invalid)
		return reserved();
	const bool high = (leaf & ADDRESS_MASK) >> 32;
	if (high && !m_high_memory_hole)
		return false;
	if (!debug)
	{
		// Directory and leaf permissions both apply. Supervisor writes
		// to read-only pages are permitted only while CR0.WP is clear.
		const bool write = intention & TR_WRITE;
		vtlb_entry perm = get_permissions(u32(pde & leaf), WP);
		if (!BIT(pde | leaf, 63))
			perm |= FETCH_ALLOWED | ((perm & USER_READ_ALLOWED) ? USER_FETCH_ALLOWED : 0);
		if (entry)
			*entry = perm;
		if (!(perm & (1U << intention)))
			return false;
		if (!large && !BIT(pde, 5))
			m_program->write_dword(pde_addr, u32(pde) | 0x20);
		const u32 flags = write ? 0x60 : 0x20;
		if ((leaf & flags) != flags)
			m_program->write_dword(leaf_addr, u32(leaf) | flags);
		if (write && entry)
			*entry |= FLAG_DIRTY;
	}
	const u32 mask = large ? 0x1fffff : 0xfff;
	if (high)
		*address = m_high_memory_hole | (linear & 0xfff);
	else
		*address = (u32(leaf) & ~mask) | (linear & mask);
	return true;
}

// The interpreter has just completed one element and checked single-step
// and cycle limits. The first element on a new page still takes the normal
// path if a translation or its accessed/dirty bookkeeping is missing.
void athlon64_x2_device::repeat_dwords(u8 opcode, u32 pc)
{
	const bool copy = opcode == 0xa5;
	if (!m_fetch_size || m_a20_mask != ~0U || m_VM || m_smm || m_lock || (m_dr[7] & 0xff)
		|| (m_cr[0] & (CR0_PE | CR0_PG)) != (CR0_PE | CR0_PG)
		|| !m_sreg[CS].d || m_sreg[CS].base || m_sreg[CS].limit != ~0U || m_eip != pc + 1
		|| (m_apic_base & APIC_ENABLE && (m_apic_base & ADDRESS_MASK) - m_fetch_base < m_fetch_size))
		return;

	auto flat = [this](unsigned index)
	{
		auto const &seg = m_sreg[index];
		return seg.valid && !seg.base && seg.limit == ~0U && (seg.flags & 0x1e) == 0x12;
	};
	if (!flat(ES) || (copy && !flat(DS)))
		return;

	const u32 dst = m_reg.d[EDI];
	const u32 src = m_reg.d[ESI];
	if ((dst & 3) || (copy && (src & 3)))
		return;

	// An iteration normally fetches the opcode again. Check its current
	// byte and disallow writes to its physical page, including aliases.
	const bool user = m_CPL == 3;
	const vtlb_entry *const table = vtlb_table();
	auto translate = [&](u32 address, u32 access, u32 &physical)
	{
		const u32 entry = table[address >> 12];
		const u32 required = FLAG_VALID | access;
		physical = (entry & ~0xfffU) | (address & 0xfff);
		return (entry & required) == required && physical - m_fetch_base < m_fetch_size;
	};
	u32 code, target;
	if (!translate(pc, user ? USER_FETCH_ALLOWED : FETCH_ALLOWED, code)
		|| m_fetch_ram[code - m_fetch_base] != opcode
		|| !translate(dst, FLAG_DIRTY | (user ? USER_WRITE_ALLOWED : WRITE_ALLOWED), target)
		|| !((target ^ code) & ~0xfffU) || target - m_slow_write_base < m_slow_write_size)
		return;

	u32 count = std::min(m_reg.d[ECX], (0x1000U - (dst & 0xfff)) / 4);
	const int cost = copy ? int(m_cycle_table_pm[CYCLES_MOVS]) - 4 : int(m_cycle_table_pm[CYCLES_STOS]);
	if (cost < 0)
		return;
	if (cost)
		count = std::min(count, u32((m_cycles - 1) / cost + 1));

	u8 *const output = m_write_ram + (target - m_fetch_base);
	if (copy)
	{
		u32 source;
		if (!translate(src, user ? USER_READ_ALLOWED : READ_ALLOWED, source))
			return;
		count = std::min(count, (0x1000U - (src & 0xfff)) / 4);
		const u8 *const input = m_fetch_ram + (source - m_fetch_base);
		if (target - source >= 4 * count && source - target >= 4 * count)
			std::memcpy(output, input, 4 * count);
		else
		{
			// A forward overlapping copy can replicate earlier stores.
			for (u32 i = 0; i < count; ++i)
				put_u32le(output + 4 * i, get_u32le(input + 4 * i));
		}
		m_reg.d[ESI] += 4 * count;
	}
	else
	{
		for (u32 i = 0; i < count; ++i)
			put_u32le(output + 4 * i, m_reg.d[EAX]);
	}
	m_reg.d[EDI] += 4 * count;
	m_reg.d[ECX] -= count;
	m_cycles -= cost * int(count);
}

// The local APIC is per core and compares physical addresses after paging.
// Firmware can relocate the page, including over low RAM in real mode.
u32 athlon64_x2_device::READ32PL(u32 ea, u8 privilege)
{
	if ((ea & 3) || !(m_apic_base & APIC_ENABLE))
		return i386_device::READ32PL(ea, privilege);

	offs_t address = ea;
	u32 error;
	if (!translate_address(privilege, TR_READ, &address, &error))
		PF_THROW(error);
	address &= m_a20_mask;
	if ((address & ~0xfffU) == (m_apic_base & ADDRESS_MASK))
		return (address & 0xc0f) ? 0xffffffff : lapic_r((address >> 4) & 63);
	// A translated, aligned dword cannot cross the end of a page.
	// Use the very same RAM validated by the instruction fetcher.
	const offs_t offset = address - m_fetch_base;
	if (offset < m_fetch_size)
		return get_u32le(m_fetch_ram + offset);
	return m_program->read_dword(address);
}

void athlon64_x2_device::WRITE32PL(u32 ea, u8 privilege, u32 value)
{
	if ((ea & 3) || !(m_apic_base & APIC_ENABLE))
		return i386_device::WRITE32PL(ea, privilege, value);

	offs_t address = ea;
	u32 error;
	if (!translate_address(privilege, TR_WRITE, &address, &error))
		PF_THROW(error);
	address &= m_a20_mask;
	if ((address & ~0xfffU) == (m_apic_base & ADDRESS_MASK))
	{
		if (!(address & 0xc0f))
			lapic_w((address >> 4) & 63, value);
	}
	// The map notifier drops the window on a handler change. Preserve
	// watched pages and route all partial writes through the memory system.
	else if (address - m_fetch_base < m_fetch_size && address - m_slow_write_base >= m_slow_write_size)
		put_u32le(m_write_ram + (address - m_fetch_base), value);
	else
		m_program->write_dword(address, value);
}

int athlon64_x2_device::highest_vector(unsigned base) const
{
	for (int i = 7; i >= 0; --i)
	{
		const u32 bits = m_lapic[base + i];
		if (bits)
			return 32 * i + 31 - std::countl_zero(bits);
	}
	return -1;
}

void athlon64_x2_device::update_irq()
{
	const int isr = highest_vector(0x10);
	const int irr = highest_vector(0x20);
	const u32 tpr = m_lapic[0x08];
	const u32 priority = isr < 0 ? 0 : isr & 0xf0;
	m_lapic[0x0a] = std::max(tpr, priority);
	const bool local = (m_apic_base & APIC_ENABLE) && BIT(m_lapic[0x0f], 8)
			&& irr >= 0 && unsigned(irr >> 4) > (m_lapic[0x0a] >> 4);
	m_irq_state = m_intr || local;
	if (m_IF && m_irq_state && !m_wait_sipi && !m_held)
		m_halted = 0;
}

bool athlon64_x2_device::matches_destination(u8 destination, bool logical) const
{
	if (destination == 0xff)
		return true;
	if (!logical)
		return destination == (m_lapic[0x02] >> 24);
	const u8 id = m_lapic[0x0d] >> 24;
	if ((m_lapic[0x0e] >> 28) == 0)
		return ((destination ^ id) & 0xf0) == 0 && (destination & id & 0x0f);
	return (destination & id) != 0;
}

bool athlon64_x2_device::accepts_interrupts() const
{
	return !m_held && !m_wait_sipi && (m_apic_base & APIC_ENABLE) && BIT(m_lapic[0x0f], 8);
}

bool athlon64_x2_device::queue_vector(u8 vector, bool level)
{
	if (vector < 16 || !accepts_interrupts())
		return false;
	const u32 bit = 1U << (vector & 31);
	const unsigned bank = vector >> 5;
	if (level)
		m_lapic[0x18 + bank] |= bit; // Trigger Mode Register
	m_lapic[0x20 + bank] |= bit;
	update_irq();
	return true;
}

int athlon64_x2_device::interrupt_vector()
{
	const int vector = highest_vector(0x20);
	if ((m_apic_base & APIC_ENABLE) && BIT(m_lapic[0x0f], 8)
			&& vector >= 0 && unsigned(vector >> 4) > (m_lapic[0x0a] >> 4))
	{
		m_lapic[0x20 + (vector >> 5)] &= ~(1U << (vector & 31));
		m_lapic[0x10 + (vector >> 5)] |= 1U << (vector & 31);
		update_irq();
		return vector;
	}
	return i386_device::interrupt_vector();
}

u32 athlon64_x2_device::timer_frequency() const
{
	// 200 MHz reference clock on this part. The divider encodes 2..128,1.
	const u32 config = m_lapic[0x3e];
	const unsigned code = (config & 3) | ((config & 8) >> 1);
	return 200'000'000U >> ((code + 1) & 7);
}

TIMER_CALLBACK_MEMBER(athlon64_x2_device::timer_expired)
{
	const u32 lvt = m_lapic[0x32];
	if (!BIT(lvt, 16))
		queue_vector(lvt & 0xff);
	if (BIT(lvt, 17) && m_lapic[0x38])
		m_timer->adjust(attotime::from_ticks(m_lapic[0x38], timer_frequency()));
}

u32 athlon64_x2_device::lapic_r(unsigned reg) const
{
	if (reg == 0x39)
		return m_timer->enabled() && !m_timer->expire().is_never() ? u32(m_timer->remaining().as_ticks(timer_frequency())) : 0;
	return m_lapic[reg];
}

void athlon64_x2_device::lapic_w(unsigned reg, u32 value)
{
	switch (reg)
	{
	case 0x02:
		m_lapic[reg] = value & 0xff000000;
		break;
	case 0x08: // TPR
		m_lapic[reg] = value & 0xff;
		update_irq();
		break;
	case 0x0b: // EOI retires the highest-priority in-service vector
		{
			const int vector = highest_vector(0x10);
			if (vector >= 0)
			{
				const unsigned bank = vector >> 5;
				const u32 bit = 1U << (vector & 31);
				m_lapic[0x10 + bank] &= ~bit;
				if (m_lapic[0x18 + bank] & bit)
				{
					m_lapic[0x18 + bank] &= ~bit;
					m_eoi(vector);
				}
			}
			update_irq();
		}
		break;
	case 0x0f:
		m_lapic[reg] = value & 0x3ff;
		if (!BIT(value, 8))
			for (int i = 0x32; i <= 0x37; ++i)
				m_lapic[i] |= 0x10000;
		update_irq();
		break;
	case 0x38:
		m_lapic[reg] = value;
		m_timer->adjust(value ? attotime::from_ticks(value, timer_frequency()) : attotime::never);
		break;
	case 0x3e:
		{
			const u32 remaining = lapic_r(0x39);
			m_lapic[reg] = value & 0xb;
			if (remaining)
				m_timer->adjust(attotime::from_ticks(remaining, timer_frequency()));
		}
		break;
	case 0x0d: case 0x0e:
	case 0x30: case 0x31:
	case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
		m_lapic[reg] = value;
		if (reg == 0x30)
		{
			m_lapic[reg] &= ~0x31000U;
			send_ipi(m_lapic[reg]);
		}
		break;
	}
}

void athlon64_x2_device::send_ipi(u32 command)
{
	const u8 destination = m_lapic[0x31] >> 24;
	const unsigned shorthand = BIT(command, 18, 2);
	const unsigned delivery = BIT(command, 8, 3);
	if (delivery == 1 || delivery == 2 || delivery == 7)
		return; // TODO: lowest priority, SMI and ExtINT
	if (delivery == 5 && BIT(command, 15) && !BIT(command, 14))
		return; // INIT level de-assert
	for (athlon64_x2_device *cpu : {this, m_sibling})
	{
		if (!cpu || cpu->m_held || !(cpu->m_apic_base & APIC_ENABLE))
			continue;
		const bool match = cpu->matches_destination(destination, BIT(command, 11));
		if (shorthand == 0 ? match : shorthand == 1 ? cpu == this : shorthand == 2 || cpu != this)
		{
			if (delivery == 3)
			{
				// ICR vector selects a register at offsets 0x00, 0x10, ...
				const u8 reg = command & 0xff;
				if (reg < std::size(m_lapic))
				{
					m_lapic[0x0c] = cpu->lapic_r(reg);
					m_lapic[0x30] |= 0x20000;
				}
				return;
			}
			machine().scheduler().synchronize(timer_expired_delegate(FUNC(athlon64_x2_device::receive_ipi), cpu), command);
		}
	}
}

TIMER_CALLBACK_MEMBER(athlon64_x2_device::receive_ipi)
{
	LOGMASKED(LOG_IPI, "%s: IPI %08x\n", tag(), param);
	const unsigned delivery = BIT(param, 8, 3);
	if (delivery == 0)
		queue_vector(param & 0xff);
	else if (delivery == 4)
		pulse_input_line(INPUT_LINE_NMI, attotime::zero);
	else if (delivery == 5)
	{
		const u64 tsc = m_tsc;
		const u32 smbase = m_smbase;
		reset_core();
		m_tsc = tsc;
		m_smbase = smbase;
		m_timer->adjust(attotime::never);
		std::fill_n(&m_lapic[0x10], 24, 0);
		m_lapic[0x08] = m_lapic[0x0a] = m_lapic[0x38] = 0;
		m_lapic[0x0f] = 0xff;
		for (int i = 0x32; i <= 0x37; ++i)
			m_lapic[i] = 0x10000;
		m_halted = 1;
		m_wait_sipi = true;
	}
	else if (m_wait_sipi)
	{
		const u32 vector = param & 0xff;
		m_sreg[CS].selector = vector << 8;
		m_sreg[CS].base = vector << 12;
		m_eip = 0;
		m_performed_intersegment_jump = 1;
		CHANGE_PC(m_eip);
		m_wait_sipi = false;
		m_halted = 0;
	}
}

// Decode AMD's RdDram/WrDram extension to the fixed MTRRs. Each byte
// covers 16 KiB in the VGA aperture or 4 KiB in the option ROM/BIOS area.
u8 athlon64_x2_device::fixed_type(offs_t address) const
{
	if (address < 0xa0000 || address >= 0x100000)
		return 0;
	if (address < 0xc0000 && BIT(m_smm_regs[3], 0))
		return m_smm ? 0x18 : 0;
	if ((m_default_type & 0xc00) != 0xc00)
		return 0;
	const unsigned page = address < 0xc0000 ? (address - 0xa0000) >> 14 : (address - 0xc0000) >> 12;
	const u64 fixed = address < 0xc0000 ? m_fixed[2] : m_fixed[3 + (page >> 3)];
	const u8 type = fixed >> (8 * (page & 7));
	return BIT(m_nb[0x10], 18) ? type : (type & ~0x18);
}

DEFINE_DEVICE_TYPE(K8_NORTHBRIDGE, k8_northbridge_device, "k8nb", "AMD K8 integrated northbridge")

k8_northbridge_device::k8_northbridge_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, K8_NORTHBRIDGE, tag, owner, clock)
	, m_cpu1_enable(*this)
{
}

void k8_northbridge_device::device_start()
{
	save_item(NAME(m_config));
	save_item(NAME(m_dram_phy));
}

void k8_northbridge_device::device_reset()
{
	// AMD 32559 sections 4.3-4.6. A single node, with one non-coherent HT link.
	for (unsigned f = 0; f < 4; ++f)
	{
		std::fill_n(m_config[f], 64, 0);
		m_config[f][0] = 0x11001022 | (f << 16);
		m_config[f][1] = f ? 0 : 0x00100000;
		m_config[f][2] = 0x06000000;
		m_config[f][3] = 0x00800000;
	}
	m_config[0][0x34 / 4] = 0x80;
	std::fill_n(&m_config[0][0x40 / 4], 8, 0x00010101);
	m_config[0][0x64 / 4] = 0x000000e4;
	m_config[0][0x68 / 4] = 0x0f000000;
	m_config[0][0x80 / 4] = 0x20000008;
	m_config[0][0x84 / 4] = 0x00110020;
	m_config[0][0x88 / 4] = 0x00750020;
	m_config[0][0x8c / 4] = 2;
	m_config[0][0x98 / 4] = 7; // connected, initialised, non-coherent
	std::fill_n(m_dram_phy, std::size(m_dram_phy), 0);
	m_config[2][0x98 / 4] = 0x80000000;
	m_config[3][0xe8 / 4] = 0x00001109; // two cores, memory controller, ECC, 128-bit
	m_config[3][0xfc / 4] = athlon64_x2_device::SIGNATURE;
}

void k8_northbridge_device::warm_reset()
{
	// ColdRstDet, BiosRstDet and the negotiated HT link settings survive
	// RESET_L. InitDet and Cpu1En are cleared.
	const u32 detect = m_config[0][0x6c / 4] & 0x630;
	const u32 link_control = m_config[0][0x84 / 4];
	const u32 link_frequency = m_config[0][0x88 / 4];
	reset();
	m_config[0][0x6c / 4] = detect;
	m_config[0][0x84 / 4] = link_control;
	m_config[0][0x88 / 4] = link_frequency;
}

u32 k8_northbridge_device::config_r(unsigned function, unsigned reg) const
{
	if (function >= 4 || reg >= 256)
		return 0xffffffff;
	return m_config[function][reg >> 2];
}

void k8_northbridge_device::config_w(unsigned function, unsigned reg, u32 data, u32 mem_mask)
{
	if (function >= 4 || reg < 0x40 || reg >= 256)
		return;
	if ((function == 3 && (reg == 0xe8 || reg == 0xfc)) ||
		(function == 0 && (reg == 0x80 || reg == 0x8c || reg == 0x98)))
		return;
	u32 &value = m_config[function][reg >> 2];
	const u32 old = value;
	if (function == 2 && reg == 0xa0)
		mem_mask &= ~0x200U; // DramEnabled
	COMBINE_DATA(&value);
	if (function == 2)
	{
		// AMD 32559, section 4.5. Complete PHY and initialization
		// commands synchronously. No electrical timing model yet.
		switch (reg)
		{
		case 0x7c:
			value &= ~0x07000000U;
			if (BIT(old, 31) && !BIT(value, 31))
				m_config[2][0xa0 / 4] |= 0x200;
			break;
		case 0x90:
			if (value & 3)
			{
				value &= ~3U;
				m_config[2][0xa0 / 4] |= 0x200;
			}
			break;
		case 0x98:
			{
				const u32 index = value & 0x3fffffff;
				u32 &latch = m_config[2][0x9c / 4];
				if (index < std::size(m_dram_phy))
				{
					if (BIT(value, 30))
						m_dram_phy[index] = latch;
					else
						latch = m_dram_phy[index];
				}
				else if (!BIT(value, 30))
					latch = 0;
				value = index | 0x80000000;
			}
			break;
		}
	}
	if (function == 0 && reg == 0x68 && BIT(old ^ value, 5))
		m_cpu1_enable(BIT(value, 5));
}
