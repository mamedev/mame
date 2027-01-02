// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Luxor X37 Memory Access Controller emulation

    Decoding follows the equations of PAT8031 (mapper control),
    PAT8032 (main function encoder), PAT8033 (mapper write control),
    PAT8035 (RAM protection) and PAT8000 (X35 video adapter strobes).

    A23 A22 A08

     0   0   X      RAM, addressed and protected by the mapper
     0   1   X      16-bit expansion bus (X35 video adapter)
     1   0   0      segment RAM (A07=0), page RAM (A07=1)
     1   0   1      CIO, EDC status, FPU, DMAC
     1   1   0      8-bit I/O, protected by the mapper in user mode
     1   1   1      interrupt acknowledge (A17=1, A16=1)

    Page RAM

    bit     description

    0-11    MA11-MA22 (MA22 is not decoded by the RAM banks)
    12      referenced
    13      modified
    14      AT0
    15      AT1

    AT1 AT0

     0   0      read-only memory
     0   1      read/write memory
     1   0      no access
     1   1      read/write I/O

**********************************************************************/

#include "emu.h"
#include "x37_mmu.h"

#define LOG_MAPPER (1U << 1)
#define LOG_ERRORS (1U << 2)

//#define VERBOSE (LOG_MAPPER | LOG_ERRORS)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(LUXOR_X37_MMU, x37_mmu_device, "x37mac", "Luxor X37 MAC")

x37_mmu_device::x37_mmu_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock) :
	device_t(mconfig, LUXOR_X37_MMU, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_cpu(*this, finder_base::DUMMY_TAG),
	m_ram_config("ram", ENDIANNESS_BIG, 16, 22),
	m_bus_config("bus", ENDIANNESS_BIG, 16, 24),
	m_segment_ram(*this, "segment_ram", 0x800, ENDIANNESS_BIG),
	m_page_ram(*this, "page_ram", 0x800*2, ENDIANNESS_BIG),
	m_cb(0xff),
	m_bgack(true)
{
}

device_memory_interface::space_config_vector x37_mmu_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(AS_RAM, &m_ram_config),
		std::make_pair(AS_BUS, &m_bus_config)
	};
}

void x37_mmu_device::device_start()
{
	space(AS_RAM).specific(m_ram);
	space(AS_BUS).specific(m_bus);

	for (auto &s : m_segment_ram)
		s = 0xff;

	for (auto &s : m_page_ram)
		s = 0xffff;

	save_item(NAME(m_cb));
	save_item(NAME(m_bgack));
}

void x37_mmu_device::device_reset()
{
	m_cb = 0xff;
}

void x37_mmu_device::control_w(u8 data)
{
	/*

	    bit     description

	    0       TASKNR
	    1       TASKNR
	    2       TASKNR
	    3       TASKNR
	    4       MAN INPUT, PERMIT OUTPUT
	    5       ENABLE IRQ1, DISABLE MAN INPUT
	    6       LOW LEVEL (transparent page table when BOOT is set)
	    7       BOOT, GREEN LED

	*/

	m_cb = data;
}

u8 x37_mmu_device::function_code() const
{
	// FC2 and FC0 are pulled up while the DMAC owns the bus, FC1 is driven from the DMAC FC2 output
	return m_bgack ? m_cpu->get_fc() : M68K_FC_SUPERVISOR_DATA;
}

bool x37_mmu_device::transparent(offs_t logical, u8 fc) const
{
	return BIT(fc, 2) && ((m_cb & 0xc0) == 0xc0) && mapped(logical);
}

offs_t x37_mmu_device::segment_address(offs_t logical, u8 fc) const
{
	bool const context = !BIT(fc, 2) || BIT(logical, 23);

	return (BIT(logical, 15, 7) << 4) | (context ? (~m_cb & 0x0f) : 0);
}

offs_t x37_mmu_device::page_address(offs_t logical, u8 fc) const
{
	return (BIT(logical, 11, 4) << 7) | (m_segment_ram[segment_address(logical, fc)] & 0x7f);
}

u16 x37_mmu_device::page_descriptor(offs_t logical, u8 fc) const
{
	// the page RAM outputs are pulled up, MA19-MA21 and AT1 are driven from A19-A21 and A23
	if (transparent(logical, fc))
		return (BIT(logical, 23) << 15) | 0x78ff | (BIT(logical, 19, 3) << 8);

	return m_page_ram[page_address(logical, fc)];
}

void x37_mmu_device::update_page_flags(offs_t logical, u8 fc, bool write)
{
	if (BIT(m_cb, 6))
		return;

	u16 &pgd = m_page_ram[page_address(logical, fc)];

	pgd |= PAGE_REFERENCED;

	if (write)
	{
		if (pgd & PAGE_AT0)
			pgd |= PAGE_MODIFIED;
		else
			pgd &= ~PAGE_MODIFIED;
	}
}

x37_mmu_device::target x37_mmu_device::decode(offs_t &address, u8 fc, bool write) const
{
	bool const supervisor = BIT(fc, 2);
	bool const program = BIT(fc, 1);
	bool const a8 = BIT(address, 8);

	switch (BIT(address, 22, 2))
	{
	case 0:
		if (BIT(m_cb, 7) && !BIT(address, 16))
		{
			address &= 0xffff;
			return write ? target::NONE : target::BUS;
		}
		else
		{
			u16 const pgd = page_descriptor(address, fc);

			if ((pgd & PAGE_AT1) || (write && !(pgd & PAGE_AT0)))
				return target::BUS_ERROR;

			address = ((pgd & 0x7ff) << 11) | (address & 0x7ff);
			return target::RAM;
		}

	case 1:
		// only the video adapter acknowledges, other cycles are ended by the bus timeout
		if ((supervisor || BIT(m_cb, 4)) && !(address & 0x300000))
			return target::BUS;

		return target::BUS_ERROR;

	case 2:
		if (!supervisor || program)
			return target::BUS_ERROR;

		if (!a8)
			return target::MAPPER;

		address &= ~offs_t(0x3c0000);
		return target::BUS;

	default:
		// interrupt acknowledge is decoded for any supervisor access
		if (supervisor && a8 && (BIT(address, 16, 2) == 3))
		{
			address |= 0x3cfff0;
			return target::BUS;
		}

		if (a8 || program)
			return target::BUS_ERROR;

		if (!supervisor && (~page_descriptor(address, fc) & (PAGE_AT1 | PAGE_AT0)))
			return target::BUS_ERROR;

		address |= 0x3c0000;
		return target::BUS;
	}
}

void x37_mmu_device::bus_error(offs_t logical, u8 fc, bool write)
{
	LOGMASKED(LOG_ERRORS, "%s: Bus error %c %06x FC %u PGD %04x\n", machine().describe_context(), write ? 'W' : 'R', logical, fc, page_descriptor(logical, fc));

	if (m_bgack)
		m_cpu->set_buserror_details(logical, write ? 0 : 1, fc, true);
}

u16 x37_mmu_device::read(offs_t offset, u16 mem_mask)
{
	offs_t const logical = offset << 1;
	u8 const fc = function_code();

	offs_t address = logical;
	target const t = decode(address, fc, false);

	if (mapped(logical) && !machine().side_effects_disabled())
		update_page_flags(logical, fc, false);

	switch (t)
	{
	case target::RAM:
		return m_ram.read_word(address, mem_mask);

	case target::BUS:
		return m_bus.read_word(address, mem_mask);

	case target::MAPPER:
		return mapper_r(logical, fc);

	case target::BUS_ERROR:
		if (!machine().side_effects_disabled())
			bus_error(logical, fc, false);
		break;

	case target::NONE:
		break;
	}

	return 0xffff;
}

void x37_mmu_device::write(offs_t offset, u16 data, u16 mem_mask)
{
	offs_t const logical = offset << 1;
	u8 const fc = function_code();

	offs_t address = logical;
	target const t = decode(address, fc, true);

	if (mapped(logical) && !machine().side_effects_disabled())
		update_page_flags(logical, fc, true);

	switch (t)
	{
	case target::RAM:
		m_ram.write_word(address, data, mem_mask);
		break;

	case target::BUS:
		m_bus.write_word(address, data, mem_mask);
		break;

	case target::MAPPER:
		mapper_w(logical, fc, data, mem_mask);
		break;

	case target::BUS_ERROR:
		if (!machine().side_effects_disabled())
			bus_error(logical, fc, true);
		break;

	case target::NONE:
		break;
	}
}

u16 x37_mmu_device::mapper_r(offs_t logical, u8 fc) const
{
	if (BIT(logical, 7))
		return m_page_ram[page_address(logical, fc)];

	u8 const segd = m_segment_ram[segment_address(logical, fc)];

	return (BIT(segd, 7) << 15) | (segd & 0x7f);
}

void x37_mmu_device::mapper_w(offs_t logical, u8 fc, u16 data, u16 mem_mask)
{
	// the CPU drives byte data on both halves of the data bus
	if (mem_mask == 0x00ff)
		data = (data << 8) | (data & 0xff);
	else if (mem_mask == 0xff00)
		data = (data & 0xff00) | (data >> 8);

	if (BIT(logical, 7))
	{
		// the low byte is only written by word accesses
		offs_t const pga = page_address(logical, fc);
		u16 const mask = (mem_mask == 0xffff) ? 0xffff : 0xff00;

		m_page_ram[pga] = (m_page_ram[pga] & ~mask) | (data & mask);

		LOGMASKED(LOG_MAPPER, "%s: %06x PAGE RAM %03x:%04x\n", machine().describe_context(), logical, pga, m_page_ram[pga]);
	}
	else if (ACCESSING_BITS_0_7)
	{
		offs_t const sega = segment_address(logical, fc);

		m_segment_ram[sega] = (BIT(data, 15) << 7) | (data & 0x7f);

		LOGMASKED(LOG_MAPPER, "%s: %06x SEGMENT RAM %03x:%02x\n", machine().describe_context(), logical, sega, m_segment_ram[sega]);
	}
}
