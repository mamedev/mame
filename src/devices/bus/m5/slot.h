// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
#ifndef MAME_BUS_M5_SLOT_H
#define MAME_BUS_M5_SLOT_H

#pragma once

#include "imagedev/cartrom.h"


/***************************************************************************
 TYPE DEFINITIONS
 ***************************************************************************/

class m5_cart_slot_device;


// ======================> device_m5_cart_interface

class device_m5_cart_interface : public device_interface
{
	friend class m5_cart_slot_device;

public:
	// construction/destruction
	virtual ~device_m5_cart_interface();

	// Called after loading the cartridge contents: the card maps itself in the view entry of its slot,
	// and only where it answers (what it does not map is left as it was).
	virtual std::error_condition initialize_cartridge(std::string &message) { return std::error_condition(); }

	// direct access to the cart ROM, for systems which do not use the standard bus (BRNO mod)
	virtual u8 read_rom(offs_t offset) { return (offset < m_rom_size) ? m_rom[offset] : 0xff; }

	void rom_alloc(u32 size);
	void ram_alloc(u32 size);
	u8 *get_rom_base() { return m_rom; }
	u8 *get_ram_base() { return m_ram.empty() ? nullptr : &m_ram[0]; }
	u32 get_rom_size() { return m_rom_size; }
	u32 get_ram_size() { return m_ram.size(); }
	void set_rom_size(u32 size) { m_rom_size = size; }
	void set_rom_base(u8 *ptr) { m_rom = ptr; }

protected:
	device_m5_cart_interface(const machine_config &mconfig, device_t &device);

	m5_cart_slot_device *parent_slot() const { return m_slot; }
	memory_view::memory_view_entry *page() const { return m_page; }    // nullptr if the system has no cart bus (BRNO mod)
	address_space *io_space() const;
	u8 *monitor() const;

	// internal state
	u8 *m_rom;
	u32 m_rom_size;
	std::vector<u8> m_ram;

private:
	m5_cart_slot_device *const m_slot;
	memory_view::memory_view_entry *m_page;
};


// ======================> m5_cart_slot_device

class m5_cart_slot_device : public device_t,
								public device_cartrom_image_interface,
								public device_single_card_slot_interface<device_m5_cart_interface>
{
public:
	// largest plain ROM cart: 20KB at 0x2000-0x6fff
	static constexpr u32 MAX_ROM_SIZE = 0x5000;

	// construction/destruction
	template <typename T>
	m5_cart_slot_device(machine_config const &mconfig, char const *tag, device_t *owner, T &&opts, char const *dflt)
		: m5_cart_slot_device(mconfig, tag, owner, 0)
	{
		option_reset();
		opts(*this);
		set_default_option(dflt);
		set_fixed(false);
	}

	m5_cart_slot_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);
	virtual ~m5_cart_slot_device();

	// configuration helpers
	template <typename T> void set_io_space(T &&tag, int spacenum) { m_io.set_tag(std::forward<T>(tag), spacenum); }
	template <typename... T> void set_monitor(T &&... args) { m_monitor.set_tag(std::forward<T>(args)...); }
	void configure_subslot(m5_cart_slot_device &subslot);

	// view entry where the card maps itself (from the memory map of the system, or from an expansion)
	void install(memory_view::memory_view_entry *page) { m_page = page; }

	// device_image_interface implementation
	virtual std::pair<std::error_condition, std::string> call_load() override;
	virtual void call_unload() override { }

	virtual bool is_reset_on_load() const noexcept override { return true; }
	virtual const char *image_interface() const noexcept override { return "m5_cart"; }
	virtual const char *file_extensions() const noexcept override { return "bin,rom"; }

	// device_slot_interface implementation
	virtual std::string get_default_card_software(get_default_card_software_hook &hook) const override;

	bool has_card() const { return m_cart != nullptr; }
	u32 get_rom_size() const { return m_cart ? m_cart->get_rom_size() : 0; }
	u8 read_rom(offs_t offset) { return m_cart ? m_cart->read_rom(offset) : 0xff; }

	address_space *io_space() const { return m_io.found() ? m_io.target() : nullptr; }
	u8 *monitor() const { return m_monitor.target(); }

protected:
	// device_t implementation
	virtual void device_resolve_objects() override ATTR_COLD;
	virtual void device_start() override ATTR_COLD { }

	optional_address_space m_io;
	optional_region_ptr<u8> m_monitor;

	device_m5_cart_interface *m_cart;
	memory_view::memory_view_entry *m_page;
};


// device type declaration
DECLARE_DEVICE_TYPE(M5_CART_SLOT, m5_cart_slot_device)

#endif // MAME_BUS_M5_SLOT_H
