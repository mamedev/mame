// license:BSD-3-Clause
// copyright-holders:Jon Guidry
/*********************************************************************

    Tomy Tutor/Pyuuta cartridges

    ROM: up to 16K at >8000, or up to 32K at >4000. Shares the address
    space with the system ROM under control of the mapper ports.

    ROM/RAM: homebrew board by tanam with 24K ROM and 16K RAM. The
    board's GAL always takes the bus, whatever the mapper ports say.

    CPU address     Device
    >4000->5FFF     ROM >4000->5FFF
    >6000->7FFF     RAM
    >8000->BFFF     ROM >0000->3FFF
    >C000->DFFF     RAM (a separate 8K)

    https://tms9918.hatenablog.com/entry/2018/01/18/211846

*********************************************************************/

#include "emu.h"
#include "rom.h"


namespace {

class tutor_rom_device : public device_t, public device_tutor_cart_interface
{
public:
	tutor_rom_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
		device_t(mconfig, TUTOR_CART_ROM, tag, owner, clock),
		device_tutor_cart_interface(mconfig, *this),
		m_rom(nullptr),
		m_size(0),
		m_base(0x8000),
		m_enable(1)
	{
	}

	virtual std::pair<std::error_condition, std::string> load() override
	{
		memory_region *const region = cart_rom_region();
		if (!region || (region->bytes() > 0x8000))
			return std::make_pair(image_error::INVALIDLENGTH, "ROM cartridges can be no larger than 32K");

		m_rom = region->base();
		m_size = region->bytes();
		m_base = (m_size > 0x4000) ? 0x4000 : 0x8000;
		return std::make_pair(std::error_condition(), std::string());
	}

	virtual void enable_w(int state) override { m_enable = state; }

	virtual bool selected(offs_t address) const override
	{
		return m_enable && (address >= m_base) && (address < 0xc000);
	}

	virtual u8 read(offs_t address) override
	{
		offs_t const offset = address - m_base;
		return (offset < m_size) ? m_rom[offset] : 0xff;
	}

protected:
	virtual void device_start() override ATTR_COLD
	{
		save_item(NAME(m_enable));
	}

private:
	u8 const *m_rom;
	u32 m_size;
	offs_t m_base;
	u8 m_enable;
};


class tutor_romram_device : public device_t, public device_tutor_cart_interface
{
public:
	tutor_romram_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
		device_t(mconfig, TUTOR_CART_ROMRAM, tag, owner, clock),
		device_tutor_cart_interface(mconfig, *this),
		m_rom(nullptr)
	{
	}

	virtual std::pair<std::error_condition, std::string> load() override
	{
		memory_region *const region = cart_rom_region();
		if (!region || ((region->bytes() != 0x8000) && (region->bytes() != 0x10000)))
			return std::make_pair(image_error::INVALIDLENGTH, "ROM/RAM cartridges must be 32K or 64K");

		// only the first half of a 64K chip is used
		m_rom = region->base();
		return std::make_pair(std::error_condition(), std::string());
	}

	virtual bool selected(offs_t address) const override
	{
		return (address >= 0x4000) && (address < 0xe000);
	}

	virtual u8 read(offs_t address) override
	{
		if (is_ram(address))
			return m_ram[ram_offset(address)];
		return m_rom[address & 0x7fff];
	}

	virtual void write(offs_t address, u8 data) override
	{
		if (is_ram(address))
			m_ram[ram_offset(address)] = data;
	}

protected:
	virtual void device_start() override ATTR_COLD
	{
		m_ram = make_unique_clear<u8 []>(0x4000);
		save_pointer(NAME(m_ram), 0x4000);
	}

private:
	static bool is_ram(offs_t address)
	{
		return ((address & 0xe000) == 0x6000) || ((address & 0xe000) == 0xc000);
	}

	// >6000 and >C000 are different halves
	static offs_t ram_offset(offs_t address) { return (address & 0x1fff) | (BIT(address, 13) << 13); }

	u8 const *m_rom;
	std::unique_ptr<u8 []> m_ram;
};

} // anonymous namespace


DEFINE_DEVICE_TYPE_PRIVATE(TUTOR_CART_ROM,    device_tutor_cart_interface, tutor_rom_device,    "tutor_rom",    "Tomy Tutor/Pyuuta ROM Cartridge")
DEFINE_DEVICE_TYPE_PRIVATE(TUTOR_CART_ROMRAM, device_tutor_cart_interface, tutor_romram_device, "tutor_romram", "Tomy Tutor/Pyuuta ROM/RAM Cartridge (tanam)")
