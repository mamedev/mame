// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/***************************************************************************

    mips3com.cpp

    Common MIPS III/IV definitions and functions

***************************************************************************/

#include "emu.h"
#include "mips3com.h"
#include "ps2vu.h"

#include <iostream>


void mips3_device::execute_set_input(int inputnum, int state)
{
	if (inputnum >= MIPS3_IRQ0 && inputnum <= MIPS3_IRQ5)
	{
		if (state != CLEAR_LINE)
			m_core->cpr[0][COP0_Cause] |= 0x400 << inputnum;
		else
			m_core->cpr[0][COP0_Cause] &= ~(0x400 << inputnum);

		/* the interpreter only checks at the top of execute_run; the DRC has its own check points */
		if (!m_isdrc)
			check_irqs();
	}
}


/***************************************************************************
    INITIALIZATION AND SHUTDOWN
***************************************************************************/

/*-------------------------------------------------
    mips3com_update_cycle_counting - re-time the
    compare interrupt after a Count or Compare
    write
-------------------------------------------------*/

void mips3_device::mips3com_update_cycle_counting()
{
	// Nothing else may call this, because the CPU can run a few cycles past a compare whose
	// timer has not fired yet, and re-calculating it then would wait for Count to wrap
	if (m_core->compare_armed || m_compare_int_timer->enabled())
	{
		// A Count write recalculates a pending compare, but first delivers one that is already due
		if (!m_core->compare_armed && m_compare_int_timer->remaining().is_zero())
			m_core->cpr[0][COP0_Cause] |= 0x8000;

		uint32_t count = (total_cycles() - m_core->count_zero_time) / 2;
		uint32_t compare = m_core->cpr[0][COP0_Compare];
		uint32_t delta = compare - count;
		m_core->compare_armed = 0;
		attotime newtime = cycles_to_attotime((uint64_t)delta * 2);
		m_compare_int_timer->adjust(newtime);
	}
}

/***************************************************************************
    TLB HANDLING
***************************************************************************/

/*-------------------------------------------------
    mips3com_asid_changed - remap all non-global
    TLB entries
-------------------------------------------------*/

void mips3_device::mips3com_asid_changed()
{
	int tlbindex;

	/* iterate over all non-global TLB entries and remap them */
	for (tlbindex = 0; tlbindex < m_tlbentries; tlbindex++)
		if (!m_tlb[tlbindex].is_global())
			tlb_map_entry(tlbindex);
}


/*-------------------------------------------------
    mips3com_tlbr - execute the tlbr instruction
-------------------------------------------------*/

void mips3_device::mips3com_tlbr()
{
	uint32_t tlbindex = m_core->cpr[0][COP0_Index] & 0x3f;

	/* only handle entries within the TLB */
	if (tlbindex < m_tlbentries)
	{
		const mips3_tlb_entry &entry = m_tlb[tlbindex];

		/* copy data from the TLB entry into the COP0 registers */
		m_core->cpr[0][COP0_PageMask] = entry.page_mask;
		m_core->cpr[0][COP0_EntryHi] = entry.entry_hi;
		m_core->cpr[0][COP0_EntryLo0] = entry.entry_lo[0];
		m_core->cpr[0][COP0_EntryLo1] = entry.entry_lo[1];
	}
}


/*-------------------------------------------------
    mips3com_tlbwi - execute the tlbwi instruction
-------------------------------------------------*/

void mips3_device::mips3com_tlbwi()
{
	/* use the common handler and write based off the COP0 Index register */
	tlb_write_common(m_core->cpr[0][COP0_Index] & 0x3f);
}


/*-------------------------------------------------
    get_random_index - the value Random reads as
-------------------------------------------------*/

uint32_t mips3_device::get_random_index()
{
	/* counts cycles down from the upper bound, so a Wired write reads back as m_tlbentries - 1 */
	const uint32_t wired = m_core->cpr[0][COP0_Wired] & 0x3f;

	if (wired < m_tlbentries)
		return ((m_tlbentries - 1) - (total_cycles() - m_core->random_zero_time) % (m_tlbentries - wired)) & 0x3f;
	else
		return m_tlbentries - 1;
}

/*-------------------------------------------------
    mips3com_tlbwr - execute the tlbwr instruction
-------------------------------------------------*/

void mips3_device::mips3com_tlbwr()
{
	/* the same index MFC0 Random would have reported */
	tlb_write_common(get_random_index());
}


/*-------------------------------------------------
    mips3com_tlbp - execute the tlbp instruction
-------------------------------------------------*/

void mips3_device::mips3com_tlbp()
{
	uint32_t tlbindex;

	/* iterate over TLB entries */
	for (tlbindex = 0; tlbindex < m_tlbentries; tlbindex++)
	{
		const mips3_tlb_entry &entry = m_tlb[tlbindex];
		const uint64_t mask = ~((entry.page_mask >> 13) & 0x3ffff) << 13;

		/* if the relevant bits of EntryHi match the relevant bits of the TLB */
		if ((entry.entry_hi & mask) == (m_core->cpr[0][COP0_EntryHi] & mask))

			/* and if we are either global or matching the current ASID, then stop */
			if ((entry.entry_hi & 0xff) == (m_core->cpr[0][COP0_EntryHi] & 0xff) || ((entry.entry_lo[0] & entry.entry_lo[1]) & TLB_GLOBAL))
				break;
	}

	/* validate that our tlb_table was in sync */
//  vpn = ((m_cores->cpr[0][COP0_EntryHi] >> 13) & 0x07ffffff) << 1;
	if (tlbindex != m_tlbentries)
		m_core->cpr[0][COP0_Index] = tlbindex;
	else
		m_core->cpr[0][COP0_Index] = 0x80000000;
}



/***************************************************************************
    INTERNAL HELPERS
***************************************************************************/

/*-------------------------------------------------
    compare_int_callback - callback that fires
    whenever a compare interrupt is generated
-------------------------------------------------*/

TIMER_CALLBACK_MEMBER( mips3_device::compare_int_callback )
{
	/* the timer stays disabled until the next Compare write */
	set_input_line(MIPS3_IRQ5, ASSERT_LINE);
}


/*-------------------------------------------------
    compute_config_register - compute the value
    of the config register
-------------------------------------------------*/

uint32_t mips3_device::compute_config_register()
{
	/* set the cache line size to 32 bytes */
	uint32_t configreg = 0x00026030;

	// MIPS32 Config: M (Config1 present), MT = 1 (standard TLB), K0 = 3 (cacheable)
	if (m_flavor == MIPS3_TYPE_XBURST)
		return 0x80000083;

	// NEC VR series does not use a 100% compatible COP0/TLB implementation
	if (m_flavor == MIPS3_TYPE_VR4300)
	{
		/*
		    For VR43xx, Config is as follows:
		    bit 31 = always 0
		    bits 28-30 = EC
		    bits 24-27 = EP
		    bits 16-23 = always b0000010
		    bit 15 = endian indicator as standard MIPS III
		    bits 4-14 = always b11001000110
		    bit 3 = CU
		    bits 0-2 = K0 ("Coherency algorithm of kseg0")
		*/

		configreg = 0x6460;
	}
	else if (m_flavor == MIPS3_TYPE_VR5500)
	{
		/*
		    For VR55xx, Config is as follows (VR5500 User's Manual U16044EJ1V0UM, figure 5-19):
		    bit 31 = always 0
		    bits 30-28 = EC system clock / PClock ratio
		    bits 27-24 = EP block write transfer rate; undefined coming out of reset
		    bits 23-22 = EM SysAD bus timing mode; undefined coming out of reset
		    bits 21-20 = always b11
		    bits 19-18 = EW (SysAD bus width: b00 = 64-bit, b01 = 32-bit)
		    bits 17-16 = always b10
		    bit 15 = endian indicator as standard MIPS III
		    bits 3-14 = always b110011011110 (fixed 16 KB caches with 32-byte lines)
		    bits 0-2 = K0 ("Coherency algorithm of kseg0"; undefined out of reset)
		*/

		configreg = 0x003266f0;

		// EC on VR5500 is in 1/2 units and can't be lower than 1, so
		// 0 = 1, 1 = 1.5, etc.
		uint32_t ratio2 = 4;
		if (c_system_clock != 0)
			ratio2 = uint32_t((2ULL * m_cpu_clock + c_system_clock / 2) / c_system_clock);
		configreg |= ((ratio2 < 4) ? 0 : (ratio2 > 11) ? 7 : (ratio2 - 4)) << 28;
	}
	else
	{
		/* set the data cache size */
				if (c_dcache_size <= 0x01000) configreg |= 0 << 6;
		else if (c_dcache_size <= 0x02000) configreg |= 1 << 6;
		else if (c_dcache_size <= 0x04000) configreg |= 2 << 6;
		else if (c_dcache_size <= 0x08000) configreg |= 3 << 6;
		else if (c_dcache_size <= 0x10000) configreg |= 4 << 6;
		else if (c_dcache_size <= 0x20000) configreg |= 5 << 6;
		else if (c_dcache_size <= 0x40000) configreg |= 6 << 6;
		else                                   configreg |= 7 << 6;

		/* set the instruction cache size */
				if (c_icache_size <= 0x01000) configreg |= 0 << 9;
		else if (c_icache_size <= 0x02000) configreg |= 1 << 9;
		else if (c_icache_size <= 0x04000) configreg |= 2 << 9;
		else if (c_icache_size <= 0x08000) configreg |= 3 << 9;
		else if (c_icache_size <= 0x10000) configreg |= 4 << 9;
		else if (c_icache_size <= 0x20000) configreg |= 5 << 9;
		else if (c_icache_size <= 0x40000) configreg |= 6 << 9;
		else                                   configreg |= 7 << 9;

		if (c_secondary_cache_line_size != 0) {
			configreg &= ~((0xf << 20) | (1 << 17));
					if (c_secondary_cache_line_size <= 0x10) configreg |= 0 << 22;
			else if (c_secondary_cache_line_size <= 0x20) configreg |= 1 << 22;
			else if (c_secondary_cache_line_size <= 0x40) configreg |= 2 << 22;
			else                                          configreg |= 3 << 22;
		}
		/* set the system clock divider */
		int divisor = 2;
		if (c_system_clock != 0)
		{
			divisor = m_cpu_clock / c_system_clock;
			if (c_system_clock * divisor != m_cpu_clock)
			{
				configreg |= 0x80000000;
				divisor = m_cpu_clock * 2 / c_system_clock;
			}
		}
		configreg |= (((divisor < 2) ? 2 : (divisor > 8) ? 8 : divisor) - 2) << 28;
	}

	/* set the endianness bit */
	if (m_bigendian)
		configreg |= 0x00008000;

	return configreg;
}


/*-------------------------------------------------
    compute_prid_register - compute the value
    of the PRId register
-------------------------------------------------*/

uint32_t mips3_device::compute_prid_register()
{
	switch (m_flavor)
	{
		case MIPS3_TYPE_R4000:
			return 0x0400;

		case MIPS3_TYPE_R4400:
			return 0x0440;

		case MIPS3_TYPE_VR4300:
			return 0x0b00;

		case MIPS3_TYPE_VR5500:
			return 0x5500;

		case MIPS3_TYPE_R4600:
			return 0x2020;

		case MIPS3_TYPE_R4650:
			return 0x2200;

		case MIPS3_TYPE_R4700:
			return 0x2100;

		case MIPS3_TYPE_TX4925:
			return 0x2d23;

		case MIPS3_TYPE_R5000:
			return 0x2300;

		case MIPS3_TYPE_QED5271:
			return 0x2800;

		case MIPS3_TYPE_RM7000:
			return 0x2700;

		case MIPS3_TYPE_R5900:
			return 0x2e14;

		case MIPS3_TYPE_XBURST:
			// JZ4755 programming manual, section 2: Ingenic company ID 0xd0, JZRISC core
			return 0x1ed0024f;

		default:
			fatalerror("Unknown MIPS flavor specified\n");
	}
	// never executed
	//return 0x2000;
}

uint32_t mips3_device::compute_fpu_prid_register()
{
	/* For most CPUs they are same */
	return compute_prid_register();
}

/*-------------------------------------------------
    tlb_map_entry - map a single TLB
    entry
-------------------------------------------------*/

void mips3_device::tlb_map_entry(int tlbindex)
{
	int current_asid = m_core->cpr[0][COP0_EntryHi] & 0xff;
	const mips3_tlb_entry &entry = m_tlb[tlbindex];
	uint32_t count, vpn;
	int which;

	/* the ASID doesn't match the current ASID, and if the page isn't global, unmap it from the TLB */
	if (!entry.matches_asid(current_asid) && !entry.is_global())
	{
		vtlb_load(2 * tlbindex + 0, 0, 0, 0);
		vtlb_load(2 * tlbindex + 1, 0, 0, 0);
		return;
	}

	/* extract the VPN index; ignore if the virtual address is beyond 32 bits */
	vpn = ((entry.entry_hi >> 13) & 0x07ffffff) << 1;
	if (vpn >= (1 << (MIPS3_MAX_PADDR_SHIFT - MIPS3_MIN_PAGE_SHIFT)))
	{
		vtlb_load(2 * tlbindex + 0, 0, 0, 0);
		vtlb_load(2 * tlbindex + 1, 0, 0, 0);
		return;
	}

	/* get the number of pages from the page mask */
	/* R5900: if the S bit is set in EntryLo, it is the scratchpad, and is always 4 pages. */
	if ((entry.entry_lo[0] & 0x80000000) && m_flavor == MIPS3_TYPE_R5900)
		count = 4;
	else
		count = ((entry.page_mask >> 13) & 0x3ffff) + 1;

	/* loop over both the even and odd pages */
	for (which = 0; which < 2; which++)
	{
		uint32_t effvpn = vpn + count * which;
		uint64_t lo = entry.entry_lo[which];
		uint32_t pfn;
		uint32_t flags = 0;

		/* compute physical page index */
		pfn = (lo >> 6) & m_pfnmask;

		/* valid? */
		if ((lo & 2) != 0)
		{
			flags |= FLAG_VALID | READ_ALLOWED | FETCH_ALLOWED;

			/* writable? */
			if ((lo & 4) != 0)
				flags |= WRITE_ALLOWED;

			/* mirror the flags for user mode if the VPN is in user space */
			if (effvpn < (0x80000000 >> MIPS3_MIN_PAGE_SHIFT))
				flags |= (flags << 4) & (USER_READ_ALLOWED | USER_WRITE_ALLOWED | USER_FETCH_ALLOWED);
		}

		/* load the virtual TLB with the corresponding entries, provided the mapping fits within
		   the virtual TLB's table - a large page near the top of memory may run off the end */
		if ((effvpn + count) <= (1U << (MIPS3_MAX_PADDR_SHIFT - MIPS3_MIN_PAGE_SHIFT)) &&
			((effvpn + count) <= (0x80000000 >> MIPS3_MIN_PAGE_SHIFT) || effvpn >= (0xc0000000 >> MIPS3_MIN_PAGE_SHIFT)))
			vtlb_load(2 * tlbindex + which, count, effvpn << MIPS3_MIN_PAGE_SHIFT, (pfn << MIPS3_MIN_PAGE_SHIFT) | flags);
		else
			vtlb_load(2 * tlbindex + which, 0, 0, 0);
	}
}


/*-------------------------------------------------
    tlb_write_common - common routine for writing
    a TLB entry
-------------------------------------------------*/

void mips3_device::tlb_write_common(int tlbindex)
{
	/* only handle entries within the TLB */
	if (tlbindex < m_tlbentries)
	{
		mips3_tlb_entry &entry = m_tlb[tlbindex];

		/* fill in the new TLB entry from the COP0 registers */
		entry.page_mask = m_core->cpr[0][COP0_PageMask];
		entry.entry_hi = m_core->cpr[0][COP0_EntryHi] & ~(entry.page_mask & u64(0x000000007fffe000U));
		/* one G bit per entry, set only when both halves of EntryLo have it */
		const uint64_t global = m_core->cpr[0][COP0_EntryLo0] & m_core->cpr[0][COP0_EntryLo1] & TLB_GLOBAL;
		entry.entry_lo[0] = (m_core->cpr[0][COP0_EntryLo0] & ~uint64_t(TLB_GLOBAL)) | global;
		entry.entry_lo[1] = (m_core->cpr[0][COP0_EntryLo1] & ~uint64_t(TLB_GLOBAL)) | global;

		/* remap this TLB entry */
		tlb_map_entry(tlbindex);
		/* log the two halves once they are in */
		entry.log_half(tlbindex, 0);
		entry.log_half(tlbindex, 1);
	}
}


/*-------------------------------------------------
    tlb_entry_log_half - log half of a single TLB
    entry
-------------------------------------------------*/

void mips3_device::mips3_tlb_entry::log_half(int tlbindex, int which) const
{
	if (PRINTF_TLB)
	{
		const uint64_t hi = entry_hi;
		const uint64_t lo = entry_lo[which];
		const uint32_t vpn = (((hi >> 13) & 0x07ffffff) << 1);
		const uint32_t asid = hi & 0xff;
		const uint32_t r = (hi >> 62) & 3;
		const uint32_t pfn = (lo >> 6) & 0x00ffffff;
		const uint32_t c = (lo >> 3) & 7;
		const uint32_t pagesize = (((page_mask >> 13) & 0x3ffff) + 1) << MIPS3_MIN_PAGE_SHIFT;
		const uint64_t vaddr = ((uint64_t)vpn * MIPS3_MIN_PAGE_SIZE) + (pagesize * which);
		const uint64_t paddr = (uint64_t)pfn * MIPS3_MIN_PAGE_SIZE;

		util::stream_format(std::cout,
				"index=%08X  pagesize=%08X  vaddr=%016X  paddr=%016X  asid=%02X  r=%X  c=%X  dvg=%c%c%c\n",
				tlbindex, pagesize, vaddr, paddr,
				asid, r, c, (lo & 4) ? 'd' : '.', (lo & 2) ? 'v' : '.', (lo & 1) ? 'g' : '.');
	}
}
