// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    Luxor X37 Memory Access Controller emulation

**********************************************************************/

#ifndef MAME_LUXOR_X37_MMU_H
#define MAME_LUXOR_X37_MMU_H

#pragma once

#include "cpu/m68000/m68010.h"

class x37_mmu_device : public device_t, public device_memory_interface
{
public:
	static constexpr int AS_RAM = AS_PROGRAM;
	static constexpr int AS_BUS = AS_IO;

	template <typename T> x37_mmu_device(machine_config const &mconfig, char const *tag, device_t *owner, T &&cpu_tag)
		: x37_mmu_device(mconfig, tag, owner, u32(0))
	{
		m_cpu.set_tag(std::forward<T>(cpu_tag));
	}
	x37_mmu_device(machine_config const &mconfig, char const *tag, device_t *owner, u32 clock = 0);

	u16 read(offs_t offset, u16 mem_mask = ~0);
	void write(offs_t offset, u16 data, u16 mem_mask = ~0);

	void control_w(u8 data);
	void bgack_w(int state) { m_bgack = state; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override ATTR_COLD;

private:
	enum class target : u8 { RAM, BUS, MAPPER, NONE, BUS_ERROR };

	static constexpr u16 PAGE_REFERENCED = 1U << 12;
	static constexpr u16 PAGE_MODIFIED   = 1U << 13;
	static constexpr u16 PAGE_AT0        = 1U << 14;
	static constexpr u16 PAGE_AT1        = 1U << 15;

	static constexpr bool mapped(offs_t logical) { return !(logical & 0xc00000) || ((logical & 0xc00100) == 0xc00000); }

	u8 function_code() const;
	bool transparent(offs_t logical, u8 fc) const;
	offs_t segment_address(offs_t logical, u8 fc) const;
	offs_t page_address(offs_t logical, u8 fc) const;
	u16 page_descriptor(offs_t logical, u8 fc) const;
	void update_page_flags(offs_t logical, u8 fc, bool write);
	target decode(offs_t &address, u8 fc, bool write) const;
	void bus_error(offs_t logical, u8 fc, bool write);

	u16 mapper_r(offs_t logical, u8 fc) const;
	void mapper_w(offs_t logical, u8 fc, u16 data, u16 mem_mask);

	required_device<m68010_device> m_cpu;
	address_space_config const m_ram_config;
	address_space_config const m_bus_config;
	memory_share_creator<u8> m_segment_ram;
	memory_share_creator<u16> m_page_ram;

	memory_access<22, 1, 0, ENDIANNESS_BIG>::specific m_ram;
	memory_access<24, 1, 0, ENDIANNESS_BIG>::specific m_bus;

	u8 m_cb;
	bool m_bgack;
};

DECLARE_DEVICE_TYPE(LUXOR_X37_MMU, x37_mmu_device)

#endif // MAME_LUXOR_X37_MMU_H
