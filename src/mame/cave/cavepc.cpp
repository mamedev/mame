// license:BSD-3-Clause
// copyright-holders:David Haywood
/**************************************************************************************************

    CAVE PC hardware
    Gigabyte GA-MA78GPM-UD2H, Award F2 firmware

TODO:
- Complete K8 platform initialisation and implement the AMD 780G / SB700 chipset.
- Complete the R600 command and shader engines, audio streams and CF DMA.
- Complete USB support and verify the CV2000XP serial protocol on hardware.

***************************************************************************************************

 Cave used a one-off PC platform for

 Deathsmiles II (c)2009

 According to
 http://forum.arcadeotaku.com/viewtopic.php?f=26&t=9851
 It uses a ASUS M3A78-EM motherboard (boot screen is shown)
 http://www.asus.com/Motherboards/M3A78EM/

 fitted with
 AMD Athlon 64 X2 5050e Brisbane 2.60GHz, 1024KB L2 Cache
 2048MB (2GB) 800MHz DDR

 and a custom JVS I/O board 'CV2000XP Rev 2.0'.

 The installed Windows image records two processor entries for an Athlon
 7750 Dual-Core (Family 10h, Model 2) in April 2009.  These may describe
 the installation PC.  The 5050e above is the reported ASUS configuration.

 The Version 4.00 image has separate USB serial (045b:0020, COM3) and
 mass storage (058f:6387, JetFlash) devices.  Earlier startup tests with
 provisional board identifiers showed "USB dongle" in both cases:
   C003  Upgrade stick unplugged, only fixed volumes enumerated.
   C002  Stick mounted, file read and close completed successfully.
 C002 also occurs twice in the original CF error log on 2012-03-28.
 With the cabinet's MAC and CV2000XP serial, the original CF and upgrade
 stick reached the zero-credit rankings from power-on.  Which
 identifiers are required individually has not been established.

 The game is contained on a
 Transcend 2GB 300x UDMA Compact Flash Card
 plugged into an adapter board
 with 'Windows(r) Embedded Standard'

 There don't appear to be any dedicated video / sound boards so it
 presumably uses the onboard capabilities of the board
 'Integrated ATI Radeon(tm) HD 3200 GPU'
 'Realtek(r) ALC1200 8 -Channel High Definition Audio CODEC'

 There should be at least 3 game revisions?

 Pictures of the hardware can be seen at
 http://ikotsu.blogspot.co.uk/2010/03/deathsmiles-ii-pos-arcade-pc.html
 however this revision is using a Gigabyte motherboard instead, possibly
 different boards were used?
 appears to be this one
 http://www.gigabyte.com/products/product-page.aspx?pid=3016#ov
 GA-MA78GPM-UD2H (rev. 1.0)

 The JVS board is said to be quite problematic, and the game will boot
 to an error screen if it isn't functioning correctly.
 http://forum.arcadeotaku.com/viewtopic.php?f=26&t=14850&start=60

*/

#include "emu.h"

#include "cavepc_jvs.h"

#include "bus/ata/hdd.h"
#include "cpu/i386/k8.h"
#include "machine/8042kbdc.h"
#include "machine/ds128x.h"
#include "machine/idectrl.h"
#include "machine/ins8250.h"
#include "machine/pci-usb.h"
#include "machine/pci.h"
#include "machine/pic8259.h"
#include "machine/pit8253.h"
#include "machine/upd765.h"
#include "sound/sb700_hda.h"
#include "video/pc_vga.h"
#include "video/rs780.h"

#include "romload.h"
#include "screen.h"
#include "speaker.h"

#include "chd.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace {

#include "cavepc_usb.h"
#include "cavepc_lan.h"

// The flash ROM is behind the SB700 LPC bridge. Install it first so
// enabled PCI BARs can claim addresses in the high firmware window.
class sb700_lpc_device : public pci_device
{
public:
	sb700_lpc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
	virtual bool map_first() const override { return true; }
	virtual void map_extra(u64, u64, u64, address_space *memory, u64, u64, u64, address_space *) override
	{
		memory->install_rom(0xfff00000, 0xffffffff, m_bios.target());
	}
	virtual void config_map(address_map &map) override ATTR_COLD
	{
		pci_device::config_map(map);
		map(0x40, 0xff).lrw8(NAME([this](offs_t offset) { return m_config[offset]; }),
			NAME([this](offs_t offset, u8 data) { m_config[offset] = data; }));
	}

protected:
	virtual void device_start() override
	{
		pci_device::device_start();
		save_item(NAME(m_config));
	}

	virtual void device_reset() override
	{
		pci_device::device_reset();
		std::fill_n(m_config, std::size(m_config), 0);
	}

private:
	u8 m_config[0xc0]{};
	required_region_ptr<u32> m_bios;
};

DEFINE_DEVICE_TYPE_PRIVATE(SB700_LPC, pci_device, sb700_lpc_device, "sb700_lpc", "AMD SB700 LPC bridge")

sb700_lpc_device::sb700_lpc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: pci_device(mconfig, SB700_LPC, tag, owner, clock)
	, m_bios(*this, ":bios")
{
	set_ids(0x1002439d, 0, 0x060100, 0x14585004);
}

class cavepc_state : public driver_device
{
public:
	cavepc_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_subcpu(*this, "subcpu")
		, m_nb(*this, "northbridge")
		, m_pci(*this, "pci")
		, m_lan(*this, "lan")
		, m_pic(*this, "pic%u", 1U)
		, m_pit(*this, "pit")
		, m_kbdc(*this, "kbdc")
		, m_ide(*this, "ide")
		, m_cf(*this, "ide:0:cf")
		, m_rtc(*this, "rtc")
		, m_vga(*this, "vga")
		, m_radeon(*this, "radeon")
		, m_smram(*this, "smram", 0x20000, ENDIANNESS_LITTLE)
		, m_bios(*this, "bios")
		, m_shadow(*this, "shadow", 0x40000, ENDIANNESS_LITTLE)
		, m_cache(*this, "cache%u", 0U, 0x10000U, ENDIANNESS_LITTLE)
	{ }

	void cavepc(machine_config &config) ATTR_COLD;

private:
	required_device<athlon64_x2_device> m_maincpu;
	required_device<athlon64_x2_device> m_subcpu;
	required_device<k8_northbridge_device> m_nb;
	required_device<pci_root_device> m_pci;
	required_device<cavepc_lan_device> m_lan;
	required_device_array<pic8259_device, 2> m_pic;
	required_device<pit8254_device> m_pit;
	required_device<kbdc8042_device> m_kbdc;
	required_device<ide_controller_32_device> m_ide;
	required_device<ata_cf_device> m_cf;
	required_device<ds12885ext_device> m_rtc;
	u8 m_cmos_index[2]{};
	u8 m_cmos_scratch[0x0e]{};
	u8 cmos_r(offs_t offset);
	void cmos_w(offs_t offset, u8 data);
	required_device<vga_device> m_vga;
	required_device<rs780_device> m_radeon;
	bool igp_visible() const { return !BIT(m_rs780[0x7c / 4], 0); }
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	memory_share_creator<u8> m_smram;
	required_region_ptr<u32> m_bios;
	memory_share_creator<u32> m_shadow;
	memory_share_array_creator<u32, 2> m_cache;
	u32 m_config_address = 0;
	u32 m_rs780[64]{};
	u32 m_misc[128]{};
	u32 m_htiu[256]{};
	u32 m_pcie_core[4][256]{};
	u32 m_port_config[2][64]{};
	u32 m_pcie_port[2][256]{};
	u32 m_sb700[64]{};
	u64 m_redir[24]{};
	u32 m_ioapic_inputs = 0;
	u8 m_ioapic_id = 0;
	u8 m_ioapic_index = 0;
	u32 ioapic_r(u32 reg) const;
	void ioapic_w(u32 reg, u32 data, u32 mem_mask);
	void ioapic_input(unsigned pin, int state);
	void pci_irq(unsigned pin, unsigned source, int state);
	u8 m_pci_irqs[4]{};
	void ioapic_eoi(u8 vector);
	void route_irq(unsigned pin);
	u32 m_ide_config[64]{};
	u8 m_smbus[16]{};
	u8 m_port61 = 0;
	u8 m_port92 = 0;
	bool m_keyboard_a20 = true;
	bool m_timer_out2 = false;
	void update_a20();
	u8 m_scratch_index = 0;
	u8 m_scratch[256]{};
	u8 m_pm_index = 0;
	u8 m_pm[256]{};
	u8 m_apm_command = 0;
	u16 m_pm1_status = 0, m_pm1_enable = 0, m_pm1_control = 0;
	u8 m_pm2_control = 0;
	u32 m_gpe_status = 0, m_gpe_enable = 0;
	emu_timer *m_pm_timer = nullptr;
	TIMER_CALLBACK_MEMBER(pm_timer_edge);
	void update_sci();
	void smbus_w(offs_t offset, u8 data);
	bool rs780_visible(u8 devfn) const;
	u32 &rs780_register(u8 devfn, u8 reg);
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	u32 config_r(offs_t offset, u32 mem_mask);
	void config_w(offs_t offset, u32 data, u32 mem_mask);
	template <unsigned Core> u8 aperture_r(offs_t offset);
	template <unsigned Core> void aperture_w(offs_t offset, u8 data);
	template <unsigned Core> u32 legacy_r(offs_t offset);
	template <unsigned Core> void legacy_w(offs_t offset, u32 data, u32 mem_mask);
	TIMER_CALLBACK_MEMBER(warm_reset);
	void cavepc_io(address_map &map) ATTR_COLD;
	void cavepc_map(address_map &map) ATTR_COLD;
	void boot_map(address_map &map) ATTR_COLD;
	void ap_map(address_map &map) ATTR_COLD;
};

/*****************************************************************************/

void cavepc_state::machine_start()
{
	// Award F2 programs IDR0-IDR5 from the six-byte MAC1 field at POST 2B.
	// Populate only the generic update image's blank manufacturing record.
	// Preserve the two padding bytes, FWR1 and any factory-programmed image.
	if (m_bios[0xfeb10 / 4] == 0xffed2000 && (m_bios[0xfeb14 / 4] & 0xffff) == 0xffff)
	{
		m_bios[0xfeb10 / 4] = cavepc_lan_device::FACTORY_MAC_LO;
		m_bios[0xfeb14 / 4] = (m_bios[0xfeb14 / 4] & 0xffff0000) | cavepc_lan_device::FACTORY_MAC_HI;
	}

	save_item(NAME(m_cmos_index));
	save_item(NAME(m_cmos_scratch));
	save_item(NAME(m_config_address));
	save_item(NAME(m_sb700));
	save_item(NAME(m_redir));
	save_item(NAME(m_ioapic_inputs));
	save_item(NAME(m_pci_irqs));
	save_item(NAME(m_ioapic_index));
	save_item(NAME(m_ioapic_id));
	save_item(NAME(m_ide_config));
	save_item(NAME(m_smbus));
	save_item(NAME(m_port61));
	save_item(NAME(m_port92));
	save_item(NAME(m_keyboard_a20));
	save_item(NAME(m_timer_out2));
	save_item(NAME(m_scratch_index));
	save_item(NAME(m_scratch));
	save_item(NAME(m_pm_index));
	save_item(NAME(m_pm));
	save_item(NAME(m_apm_command));
	save_item(NAME(m_pm1_status));
	save_item(NAME(m_pm1_enable));
	save_item(NAME(m_pm1_control));
	save_item(NAME(m_pm2_control));
	save_item(NAME(m_gpe_status));
	save_item(NAME(m_gpe_enable));
	m_pm_timer = timer_alloc(FUNC(cavepc_state::pm_timer_edge), this);
	save_item(NAME(m_rs780));
	save_item(NAME(m_misc));
	save_item(NAME(m_htiu));
	save_item(NAME(m_pcie_core));
	save_item(NAME(m_port_config));
	save_item(NAME(m_pcie_port));
}

void cavepc_state::machine_reset()
{
	m_cmos_index[0] = m_cmos_index[1] = 0;
	m_config_address = 0;
	std::fill_n(m_sb700, std::size(m_sb700), 0);
	std::fill_n(m_smbus, std::size(m_smbus), 0);
	std::fill_n(m_pm, std::size(m_pm), 0);
	m_port61 = m_port92 = 0;
	m_apm_command = m_pm2_control = 0;
	m_pm1_status = m_pm1_enable = m_pm1_control = 0;
	m_gpe_status = m_gpe_enable = 0;
	const u32 phase = machine().time().as_ticks(3'579'545) & 0x7fffff;
	m_pm_timer->adjust(attotime::from_ticks(0x800000 - phase, 3'579'545), 0, attotime::from_ticks(0x800000, 3'579'545));
	m_keyboard_a20 = true;
	m_scratch_index = 0;
	std::fill_n(m_scratch, std::size(m_scratch), 0);
	m_pm_index = 0;
	std::fill_n(m_ide_config, std::size(m_ide_config), 0);
	// This CHD contains geometry but no ATA IDENTIFY block. The recorded
	// device is TRANSCEND, firmware 20090323. Both partitions of this
	// card are mounted by XP, consistent with True IDE fixed-disk mode.
	// Retain the CF device's geometry and supported transfer modes.
	u16 *const identify = m_cf->identify_device_buffer();
	if (identify[0] == 0x848a)
	{
		identify[0] = 0x0040;
		constexpr char firmware[] = "20090323";
		constexpr char model[] = "TRANSCEND                               ";
		for (unsigned i = 0; i < 4; ++i)
			identify[23 + i] = (firmware[2 * i] << 8) | firmware[2 * i + 1];
		for (unsigned i = 0; i < 20; ++i)
			identify[27 + i] = (model[2 * i] << 8) | model[2 * i + 1];
	}
	m_ide_config[0] = 0x439c1002; // SB700 PATA
	m_ide_config[1] = 1;
	m_ide_config[2] = 0x01010000; // legacy ports, PIO
	m_ide_config[0x2c / 4] = 0x50021458; // Gigabyte PATA subsystem
	m_ide_config[0x3c / 4] = 0x10e;
	std::fill_n(m_redir, std::size(m_redir), 0x10000ULL);
	m_ioapic_inputs = 0;
	std::fill_n(m_pci_irqs, std::size(m_pci_irqs), 0);
	m_ioapic_id = m_ioapic_index = 0;
	m_sb700[0x74 / 4] = 0xfec00000;
	m_sb700[0] = 0x43851002;
	m_sb700[2] = 0x0c05003a;
	m_sb700[3] = 0x00800000; // multifunction device
	// Minimal RS780 HT slave interface for K8 link enumeration.
	std::fill_n(m_rs780, std::size(m_rs780), 0);
	std::fill_n(m_misc, std::size(m_misc), 0);
	std::fill_n(m_htiu, std::size(m_htiu), 0);
	for (auto &core : m_pcie_core)
		std::fill_n(core, std::size(core), 0);
	for (unsigned i = 0; i < 2; ++i)
	{
		std::fill_n(m_port_config[i], 64, 0);
		std::fill_n(m_pcie_port[i], 256, 0);
		m_port_config[i][0] = i ? 0x960a1022 : 0x96031022;
		m_port_config[i][2] = 0x06040000;
		m_port_config[i][3] = 0x00010000;
	}
	// AMD 43291, section 5.7. Empty graphics slot, internal x4 SB link in L0.
	m_pcie_port[1][0xa5] = 0x10;
	m_pcie_port[1][0xa2] = 0x33;
	m_rs780[0] = 0x96001022;
	m_rs780[1] = 0x00100006;
	m_rs780[2] = 0x06000000;
	m_rs780[0x34 / 4] = 0xa0;
	// AMD 43451, NB_GC_STRAPS. INTGFX_ENABLE is a read-only strap.
	// The F2 BIOS disables the internal bridge when this bit is clear.
	m_rs780[0x8c / 4] = 0x2033;
	m_rs780[0xa0 / 4] = 0x00200008;
	m_rs780[0xa4 / 4] = 0x00110020;
	m_rs780[0xa8 / 4] = 0x00000040;
	m_rs780[0xac / 4] = 0x00750020;
}

// SB700, AMD 43366 section 10. Index and window accesses are shared
// between processors. Device callbacks carry asserted/deasserted levels,
// so input polarity has already been normalized at the source.
u32 cavepc_state::ioapic_r(u32 reg) const
{
	if (reg == 0)
		return m_ioapic_index;
	if (reg != 0x10)
		return 0;
	switch (m_ioapic_index)
	{
	case 0x00: case 0x02: return u32(m_ioapic_id) << 24;
	case 0x01: return ((std::size(m_redir) - 1) << 16) | 0x11;
	default:
		if (m_ioapic_index >= 0x10 && m_ioapic_index < 0x10 + 2 * std::size(m_redir))
			return u32(m_redir[(m_ioapic_index - 0x10) / 2] >> ((m_ioapic_index & 1) * 32));
		return 0;
	}
}

void cavepc_state::ioapic_w(u32 reg, u32 data, u32 mem_mask)
{
	if (reg == 0)
	{
		COMBINE_DATA(&m_ioapic_index);
		return;
	}
	if (reg != 0x10)
		return;
	if (m_ioapic_index == 0)
	{
		if (ACCESSING_BITS_24_31)
			m_ioapic_id = (data >> 24) & 0x0f;
		return;
	}
	if (m_ioapic_index < 0x10 || m_ioapic_index >= 0x10 + 2 * std::size(m_redir))
		return;

	const unsigned pin = (m_ioapic_index - 0x10) / 2;
	const unsigned shift = BIT(m_ioapic_index, 0) * 32;
	const u64 mask = u64(mem_mask & (shift ? 0xff000000 : 0x1afff)) << shift;
	u64 &entry = m_redir[pin];
	entry = (entry & ~mask) | ((u64(data) << shift) & mask);
	if (BIT(entry, 15) && BIT(m_ioapic_inputs, pin))
		route_irq(pin);
}

void cavepc_state::route_irq(unsigned pin)
{
	u64 &entry = m_redir[pin];
	if (!BIT(m_sb700[0x64 / 4], 3) || BIT(entry, 16) || BIT(entry, 14))
		return;
	const u8 mode = BIT(entry, 8, 3);
	if (mode > 1)
		return; // TODO: SMI, NMI, INIT and ExtINT
	const bool level = BIT(entry, 15);
	bool accepted = false;
	athlon64_x2_device *lowest = nullptr;
	for (athlon64_x2_device *core : { m_maincpu.target(), m_subcpu.target() })
	{
		if (!core->accepts_interrupts() || !core->matches_destination(entry >> 56, BIT(entry, 11)))
			continue;
		if (mode == 0)
			accepted |= core->queue_vector(u8(entry), level);
		else if (!lowest || core->processor_priority() < lowest->processor_priority())
			lowest = core;
	}
	if (lowest)
		accepted = lowest->queue_vector(u8(entry), level);
	if (accepted && level)
		entry |= 0x4000; // Remote IRR, cleared by a matching local APIC EOI
}

// PCI interrupt lines are shared. One function acknowledging its
// interrupt must not drop a second function's outstanding request.
void cavepc_state::pci_irq(unsigned pin, unsigned source, int state)
{
	u8 &level = m_pci_irqs[pin - 16];
	level = (level & ~(1U << source)) | (state ? 1U << source : 0);
	ioapic_input(pin, level != 0);
}

// ACPI PM timer events are latched on either transition of the MSB.
TIMER_CALLBACK_MEMBER(cavepc_state::pm_timer_edge)
{
	m_pm1_status |= 1;
	update_sci();
}

void cavepc_state::update_sci()
{
	ioapic_input(9, BIT(m_pm1_control, 0) && ((m_pm1_status & m_pm1_enable) || (m_gpe_status & m_gpe_enable)));
}

void cavepc_state::ioapic_input(unsigned pin, int state)
{
	const u32 bit = 1U << pin;
	const bool was_asserted = (m_ioapic_inputs & bit) != 0;
	if (state)
		m_ioapic_inputs |= bit;
	else
		m_ioapic_inputs &= ~bit;
	if (state && !was_asserted)
		route_irq(pin);
}

void cavepc_state::ioapic_eoi(u8 vector)
{
	for (unsigned pin = 0; pin < std::size(m_redir); ++pin)
	{
		u64 &entry = m_redir[pin];
		if (BIT(entry, 14) && u8(entry) == vector)
		{
			entry &= ~u64(0x4000);
			if (BIT(m_ioapic_inputs, pin) && BIT(entry, 15))
				route_irq(pin);
		}
	}
}

void cavepc_state::cavepc_map(address_map &map)
{
	map(0x00000000, 0x0009ffff).ram().share("lowram");
	map(0x00100000, 0x7fffffff).ram().share("extram");
	// The SB700 can move its I/O APIC register window at run time.
	map(0x80000000, 0xffffffff).lrw32(
		NAME([this](offs_t offset, u32 mem_mask) -> u32
		{
			const u32 address = 0x80000000 + 4 * offset;
			u32 value;
			if (BIT(m_sb700[0x64 / 4], 3) && (address & ~0x1fU) == m_sb700[0x74 / 4])
				return ioapic_r(address & 0x1f);
			if (m_lan->mmio(address))
				return m_lan->read(address & 0xfff);
			if (igp_visible() && m_radeon->memory_r(address, value))
				return value;
			return m_pci->get_pci_busmaster_space()->read_dword(address, mem_mask);
		}),
		NAME([this](offs_t offset, u32 data, u32 mem_mask)
		{
			const u32 address = 0x80000000 + 4 * offset;
			if (BIT(m_sb700[0x64 / 4], 3) && (address & ~0x1fU) == m_sb700[0x74 / 4])
				ioapic_w(address & 0x1f, data, mem_mask);
			else if (m_lan->mmio(address))
				m_lan->write(address & 0xfff, data, mem_mask);
			else if (!igp_visible() || !m_radeon->memory_w(address, data, mem_mask))
				m_pci->get_pci_busmaster_space()->write_dword(address, data, mem_mask);
		}));
	// Open bus for PAE probes beyond the physical address space of this board.
	map(0xeffff000, 0xefffffff).lr32(NAME([]() -> u32 { return 0xffffffff; })).nopw();
}

// The system management RAM and the VGA aperture occupy the same range.
template <unsigned Core>
u8 cavepc_state::aperture_r(offs_t offset)
{
	if (BIT((Core ? m_subcpu : m_maincpu)->fixed_type(0xa0000 + offset), 4))
		return m_smram[offset];
	return m_vga->mem_r(offset);
}

template <unsigned Core>
void cavepc_state::aperture_w(offs_t offset, u8 data)
{
	if (BIT((Core ? m_subcpu : m_maincpu)->fixed_type(0xa0000 + offset), 3))
		m_smram[offset] = data;
	else
		m_vga->mem_w(offset, data);
}

// The BIOS uses the write-back C-segment as a temporary stack before
// DRAM training. Each core needs its own cache-as-RAM until DRAM is enabled.
template <unsigned Core>
u32 cavepc_state::legacy_r(offs_t offset)
{
	const u32 address = 0xc0000 + 4 * offset;
	const u8 type = (Core ? m_subcpu : m_maincpu)->fixed_type(address);
	if (BIT(type, 4))
		return m_shadow[offset];
	if ((type & 7) == 6 && address < 0xd0000)
		return m_cache[Core][offset];
	return (address >= 0xe0000) ? m_bios[address / 4] : 0xffffffff;
}

template <unsigned Core>
void cavepc_state::legacy_w(offs_t offset, u32 data, u32 mem_mask)
{
	const u32 address = 0xc0000 + 4 * offset;
	const u8 type = (Core ? m_subcpu : m_maincpu)->fixed_type(address);
	if (BIT(type, 3))
		COMBINE_DATA(&m_shadow[offset]);
	else if ((type & 7) == 6 && address < 0xd0000)
		COMBINE_DATA(&m_cache[Core][offset]);
}

// The southbridge link is internal. Firmware briefly enables access
// for link training. Hiding its configuration function leaves the SB700
// functional. The unused external graphics port has a separate hide bit.
// RS780 NBMISCIND 00h[6] and 0Ch[2] (AMD 43291, coreboot rs780).
bool cavepc_state::rs780_visible(u8 devfn) const
{
	switch (devfn)
	{
	case 0x10: return !BIT(m_misc[0x0c], 2);
	case 0x40: return BIT(m_misc[0], 6);
	default: return true;
	}
}

// Indexed RS780 registers used during early link training. Device 2 is
// the empty external graphics port and device 8 connects to the SB700.
u32 &cavepc_state::rs780_register(u8 devfn, u8 reg)
{
	if (devfn)
	{
		const unsigned port = devfn == 0x40 ? 1 : 0;
		if (reg == 0xe4)
			return m_pcie_port[port][m_port_config[port][0xe0 / 4] & 0xff];
		return m_port_config[port][reg / 4];
	}
	switch (reg)
	{
	case 0x64: return m_misc[m_rs780[0x60 / 4] & 0x7f];
	case 0x98: return m_htiu[m_rs780[0x94 / 4] & 0xff];
	// RS780 MC_IND_INDEX / MC_IND_DATA. MC 0x210 supplies the low
	// and high framebuffer boundaries used by the motherboard BIOS.
	case 0xec: return m_radeon->mc_register(m_rs780[0xe8 / 4]);
	case 0xe4:
		{
			const u32 index = m_rs780[0xe0 / 4];
			return m_pcie_core[BIT(index, 16, 2)][index & 0xff];
		}
	default: return m_rs780[reg / 4];
	}
}

u32 cavepc_state::config_r(offs_t offset, u32 mem_mask)
{
	if (!BIT(m_config_address, 31))
		return 0xffffffff;
	const u8 bus = m_config_address >> 16;
	const u8 devfn = m_config_address >> 8;
	const u8 reg = m_config_address & 0xfc;
	if (bus == 0 && devfn == 0x50)
		return m_lan->port_r(reg);
	if (m_lan->secondary(bus))
		return devfn ? 0xffffffff : m_lan->config_r(reg);
	if (bus == 0 && devfn == 8)
		return igp_visible() ? m_radeon->bridge_r(reg) : 0xffffffff;
	if (igp_visible() && m_radeon->secondary(bus))
		// Internal graphics is device 5 on the bridge's secondary bus.
		return (devfn >> 3) == 5 && (devfn & 7) < 2 ? m_radeon->config_r(devfn & 1, reg) : 0xffffffff;
	if (bus == 0 && (devfn >> 3) == 0x18)
		return m_nb->config_r(devfn & 7, reg);
	if (bus == 0 && (devfn == 0 || devfn == 0x10 || devfn == 0x40))
		return rs780_visible(devfn) ? rs780_register(devfn, reg) : 0xffffffff;
	if (bus == 0 && devfn == 0xa0)
		return m_sb700[reg / 4];
	if (bus == 0 && devfn == 0xa1)
		return m_ide_config[reg / 4];
	return m_pci->config_read(bus, devfn, reg, mem_mask);
}

void cavepc_state::config_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (!BIT(m_config_address, 31))
		return;
	const u8 bus = m_config_address >> 16;
	const u8 devfn = m_config_address >> 8;
	const u8 reg = m_config_address & 0xfc;
	if (bus == 0 && devfn == 0x50)
	{
		m_lan->port_w(reg, data, mem_mask);
		return;
	}
	if (m_lan->secondary(bus))
	{
		if (!devfn)
			m_lan->config_w(reg, data, mem_mask);
		return;
	}
	if (bus == 0 && devfn == 8)
	{
		if (igp_visible())
			m_radeon->bridge_w(reg, data, mem_mask);
		return;
	}
	if (igp_visible() && m_radeon->secondary(bus))
	{
		if ((devfn >> 3) == 5 && (devfn & 7) < 2)
			m_radeon->config_w(devfn & 1, reg, data, mem_mask);
		return;
	}
	if (bus == 0 && (devfn >> 3) == 0x18)
		m_nb->config_w(devfn & 7, reg, data, mem_mask);
	else if (bus == 0 && (devfn == 0 || devfn == 0x10 || devfn == 0x40))
	{
		if (!rs780_visible(devfn) || reg < 0x40 || (!devfn && reg == 0xa0))
			return;
		if (!devfn && reg == 0x8c)
			mem_mask &= ~0x10001002U;
		if (devfn && reg == 0xe4)
		{
			const u8 index = m_port_config[devfn == 0x40 ? 1 : 0][0xe0 / 4];
			if (index == 0xa5)
				return;
			if (index == 0xa2)
			{
				mem_mask &= ~0x70U;
				data &= ~0x100U; // reconfiguration completes immediately
			}
		}
		u32 &value = rs780_register(devfn, reg);
		COMBINE_DATA(&value);
	}
	else if (bus == 0 && devfn == 0xa0)
	{
		if (reg == 0x74)
		{
			if (mem_mask == 0xffffffff)
				m_sb700[reg / 4] = data & 0xffffffe0;
		}
		else if (reg == 4 || reg >= 0x10)
			COMBINE_DATA(&m_sb700[reg / 4]);
	}
	else if (bus == 0 && devfn == 0xa1)
	{
		if (reg == 4 || reg >= 0x3c)
			COMBINE_DATA(&m_ide_config[reg / 4]);
	}
	else
		m_pci->config_write(bus, devfn, reg, data, mem_mask);
}

void cavepc_state::boot_map(address_map &map)
{
	cavepc_map(map);
	map(0x000a0000, 0x000bffff).rw(FUNC(cavepc_state::aperture_r<0>), FUNC(cavepc_state::aperture_w<0>));
	map(0x000c0000, 0x000fffff).rw(FUNC(cavepc_state::legacy_r<0>), FUNC(cavepc_state::legacy_w<0>));
}

void cavepc_state::ap_map(address_map &map)
{
	cavepc_map(map);
	map(0x000a0000, 0x000bffff).rw(FUNC(cavepc_state::aperture_r<1>), FUNC(cavepc_state::aperture_w<1>));
	map(0x000c0000, 0x000fffff).rw(FUNC(cavepc_state::legacy_r<1>), FUNC(cavepc_state::legacy_w<1>));
}

// Provisional SPD for one unbuffered 2 GiB DDR2-800 module. Two 1 GiB
// ranks, 14 row bits, 10 column bits, eight banks, 64-bit non-ECC data.
// The specific DIMM fitted to the original machine has not been dumped.
constexpr auto ddr2_spd = []()
{
	std::array<u8, 256> data = {
		0x80, 0x08, 0x08, 0x0e, 0x0a, 0x61, 0x40, 0x00,
		0x05, 0x25, 0x40, 0x00, 0x82, 0x08, 0x00, 0x00,
		0x0c, 0x08, 0x38, 0x00, 0x02, 0x00, 0x03, 0x30,
		0x45, 0x3d, 0x50, 0x3c, 0x1e, 0x3c, 0x2d, 0x01,
		0x20, 0x27, 0x10, 0x17, 0x3c, 0x1e, 0x1e, 0x00,
		0x06, 0x3c, 0x7f, 0x80, 0x18, 0x22, 0x00, 0x00
	};
	data[62] = 0x12;
	for (unsigned i = 0; i < 63; ++i)
		data[63] += data[i];
	return data;
}();

void cavepc_state::smbus_w(offs_t offset, u8 data)
{
	if (offset == 0)
	{
		m_smbus[0] &= ~data; // write one to clear status
		return;
	}
	m_smbus[offset] = data;
	if (offset != 2 || !BIT(data, 6))
		return;

	// Byte-data transfers complete immediately. Unpopulated addresses
	// return a device error. The clock generator is not modelled yet.
	m_smbus[2] &= ~0x40;
	if ((data & 0x1c) == 8 && m_smbus[4] == 0xa1)
	{
		m_smbus[5] = ddr2_spd[m_smbus[3]];
		m_smbus[0] = 2;
	}
	else
		m_smbus[0] = 4;
}

TIMER_CALLBACK_MEMBER(cavepc_state::warm_reset)
{
	logerror("Chipset warm reset\n");
	m_config_address = 0;
	m_nb->warm_reset();
	m_maincpu->reset();
	m_subcpu->reset();
}

void cavepc_state::update_a20()
{
	const int state = m_keyboard_a20 || BIT(m_port92, 1) ? ASSERT_LINE : CLEAR_LINE;
	m_maincpu->set_input_line(INPUT_LINE_A20, state);
	m_subcpu->set_input_line(INPUT_LINE_A20, state);
}

// SB700 BIOS Developer's Guide, RTC Access. The clock and alarm
// registers are reached through 70/71 only. F2 also stores temporary
// dwords at 72/73 indices 08-0b during memory training. Their precise
// backing is unconfirmed. Keep them separate from the month, year and
// control registers, and share ordinary CMOS from 0e onwards.
u8 cavepc_state::cmos_r(offs_t offset)
{
	const unsigned port = offset >> 1;
	const u8 index = m_cmos_index[port];
	if (!(offset & 1))
		return index;
	if (port && index < std::size(m_cmos_scratch))
		return m_cmos_scratch[index];
	return m_rtc->read_direct(index);
}

void cavepc_state::cmos_w(offs_t offset, u8 data)
{
	const unsigned port = offset >> 1;
	u8 &index = m_cmos_index[port];
	if (!(offset & 1))
		index = data & (port ? 0xff : 0x7f);
	else if (port && index < std::size(m_cmos_scratch))
		m_cmos_scratch[index] = data;
	else
		m_rtc->write_direct(index, data);
}

void cavepc_state::cavepc_io(address_map &map)
{
	map(0x0020, 0x0021).rw(m_pic[0], FUNC(pic8259_device::read), FUNC(pic8259_device::write));
	map(0x0040, 0x0043).rw(m_pit, FUNC(pit8254_device::read), FUNC(pit8254_device::write));
	map(0x0060, 0x0060).rw(m_kbdc, FUNC(kbdc8042_device::port60_r), FUNC(kbdc8042_device::port60_w));
	map(0x0061, 0x0061).lrw8(NAME([this]() -> u8
		{
			return (m_port61 & 15) | (BIT(machine().time().as_ticks(66'288), 0) << 4) | (m_timer_out2 << 5);
		}),
		NAME([this](u8 data) { m_port61 = data; m_pit->write_gate2(BIT(data, 0)); }));
	map(0x0064, 0x0064).rw(m_kbdc, FUNC(kbdc8042_device::port64_r), FUNC(kbdc8042_device::port64_w));
	map(0x0070, 0x0073).rw(FUNC(cavepc_state::cmos_r), FUNC(cavepc_state::cmos_w));
	map(0x0080, 0x0080).lr8(NAME([]() -> u8 { return 0xff; })).lw8(NAME([this](u8 data) { logerror("%s: POST %02x\n", machine().describe_context(), data); }));
	map(0x0092, 0x0092).lrw8(NAME([this]() { return m_port92; }),
		NAME([this](u8 data) { m_port92 = data & 0xfe; update_a20(); }));
	map(0x00a0, 0x00a1).rw(m_pic[1], FUNC(pic8259_device::read), FUNC(pic8259_device::write));
	map(0x00eb, 0x00eb).lw8(NAME([](u8 data) { })); // I/O delay
	map(0x01f0, 0x01f7).rw(m_ide, FUNC(ide_controller_32_device::cs0_r), FUNC(ide_controller_32_device::cs0_w));
	map(0x03b0, 0x03df).m("vga", FUNC(vga_device::io_map));
	// ATOMBIOS looks up the high byte of its I/O base at the legacy
	// ATI port rather than assuming a fixed PCI bus or slot.
	map(0x03c3, 0x03c3).lr8(NAME([this]() -> u8 { return igp_visible() ? m_radeon->io_base() : 0xff; }));
	map(0x03f8, 0x03ff).rw("com1", FUNC(ns16550_device::ins8250_r), FUNC(ns16550_device::ins8250_w));
	map(0x03f0, 0x03f7).m("fdc", FUNC(n82077aa_device::map));
	// Primary IDE alternate status and device control occupy the gap at 3f6.
	map(0x03f6, 0x03f6).lrw8(NAME([this]() -> u8 { return m_ide->read_cs1(1, 0x00ff0000) >> 16; }),
		NAME([this](u8 data) { m_ide->write_cs1(1, u32(data) << 16, 0x00ff0000); }));
	map(0x0b00, 0x0b0f).lr8(NAME([this](offs_t offset) { return m_smbus[offset]; })).w(FUNC(cavepc_state::smbus_w));
	// SB700 BIOS scratch RAM retains firmware hand-off data over warm resets.
	map(0x0cd4, 0x0cd4).lw8(NAME([this](u8 data) { m_scratch_index = data; }));
	map(0x0cd5, 0x0cd5).lrw8(NAME([this]() { return m_scratch[m_scratch_index]; }),
		NAME([this](u8 data) { m_scratch[m_scratch_index] = data; }));
	map(0x0cd6, 0x0cd6).lw8(NAME([this](u8 data) { m_pm_index = data; }));
	map(0x0cd7, 0x0cd7).lrw8(NAME([this]() { return m_pm[m_pm_index]; }),
		NAME([this](u8 data) { m_pm[m_pm_index] = data; }));
	map(0x0cf8, 0x0cfb).lrw32(NAME([this]() { return m_config_address; }),
		NAME([this](offs_t, u32 data, u32 mem_mask)
		{
			// Single-byte writes to 0xcf9 access the reset control port.
			if (mem_mask == 0x0000ff00)
			{
				if ((data & 0x0600) == 0x0600)
					machine().scheduler().synchronize(timer_expired_delegate(FUNC(cavepc_state::warm_reset), this));
			}
			else
				COMBINE_DATA(&m_config_address);
		}));
	map(0x0cfc, 0x0cff).rw(FUNC(cavepc_state::config_r), FUNC(cavepc_state::config_w));
	// Radeon BAR1 exposes the same index/data pair as the MMIO window.
	map(0x1000, 0xffff).lrw32(
		NAME([this](offs_t offset) -> u32
		{
			const u32 port = 0x1000 + offset * 4;
			if (m_lan->io(port))
				return m_lan->read(port & 0xff);
			if (igp_visible() && m_radeon->io_enabled(port))
				return m_radeon->io_r(port);
			return 0xffffffff;
		}),
		NAME([this](offs_t offset, u32 data, u32 mem_mask)
		{
			const u32 port = 0x1000 + offset * 4;
			if (m_lan->io(port))
				m_lan->write(port & 0xff, data, mem_mask);
			else if (igp_visible() && m_radeon->io_enabled(port))
				m_radeon->io_w(port, data, mem_mask);
		}));
	// Award F2 FADT (revision 1). PM1 event/control, PM2, GPE0 and SCI 9.
	// Model only the enable/disable side effect of the APM command until
	// the firmware SMI dispatcher and SB700 SMI sources are connected.
	map(0x00b0, 0x00b0).lrw8(NAME([this]() { return m_apm_command; }),
		NAME([this](u8 data)
		{
			m_apm_command = data;
			if (data == 0xa1 || data == 0xa0)
			{
				m_pm1_control = (m_pm1_control & ~1U) | (data & 1);
				update_sci();
			}
		}));
	map(0x4000, 0x4003).lrw32(
		NAME([this]() { return m_pm1_status | (u32(m_pm1_enable) << 16); }),
		NAME([this](offs_t, u32 data, u32 mem_mask)
		{
			m_pm1_status &= ~(data & mem_mask);
			const u16 mask = (mem_mask >> 16) & 0x0721;
			m_pm1_enable = (m_pm1_enable & ~mask) | ((data >> 16) & mask);
			update_sci();
		}));
	map(0x4004, 0x4005).lrw16(NAME([this]() { return m_pm1_control; }),
		NAME([this](offs_t, u16 data, u16 mem_mask)
		{
			mem_mask &= 0x1c03; // SLP_TYP, BM_RLD and SCI_EN
			COMBINE_DATA(&m_pm1_control);
			update_sci();
		}));
	map(0x4020, 0x4027).lrw32(
		NAME([this](offs_t offset) { return offset ? m_gpe_enable : m_gpe_status; }),
		NAME([this](offs_t offset, u32 data, u32 mem_mask)
		{
			if (offset)
				COMBINE_DATA(&m_gpe_enable);
			else
				m_gpe_status &= ~(data & mem_mask);
			update_sci();
		}));
	map(0x4050, 0x4050).lrw8(NAME([this]() { return m_pm2_control; }),
		NAME([this](u8 data) { m_pm2_control = data & 1; }));
	// ACPI power management timer, 3.579545 MHz, 24-bit free running counter.
	map(0x4008, 0x400b).lr32(NAME([this]() -> u32 { return machine().time().as_ticks(3'579'545) & 0x00ffffff; }));
}

/*****************************************************************************/

// First Avivo display controller. Linear and tiled surfaces share VRAM
// with the command engine. Timing follows VGA pending independent CRTC timing.
u32 cavepc_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	if (igp_visible() && m_radeon->native_display())
		return m_radeon->screen_update(bitmap, cliprect);
	return m_vga->screen_update(screen, bitmap, cliprect);
}

static INPUT_PORTS_START(cavepc)
	// Provisional CV2000XP switch matrix, active high in serial reports.
	PORT_START("CABINET")
	PORT_BIT(0x00001, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x00002, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x00004, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x00008, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x00010, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x00020, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x00040, IP_ACTIVE_HIGH, IPT_SERVICE1)
	PORT_BIT(0x00080, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x00100, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x00200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x00400, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x00800, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x01000, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x02000, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x04000, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_BIT(0x08000, IP_ACTIVE_HIGH, IPT_START2)
	PORT_BIT(0x10000, IP_ACTIVE_HIGH, IPT_COIN1) PORT_CHANGED_MEMBER("jvs", FUNC(cavepc_jvs_device::coin_changed), 0)
	PORT_SERVICE_NO_TOGGLE(0x20000, IP_ACTIVE_HIGH)
	PORT_BIT(0x40000, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x80000, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2)
	// Holding this unassigned input disconnects the flash drive only.
	PORT_BIT(0x100000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Unplug USB Flash Drive")
	PORT_BIT(0xffe00000, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

void cavepc_state::cavepc(machine_config &config)
{
	// Both K8 cores can service work from the same USB controller. Bound
	// how far one core can run ahead of its sibling between device timers.
	// This reduces scheduling skew. XP can still stop in usbser during
	// COM3 reads at reduced diagnostic CPU clocks.
	config.set_maximum_quantum(attotime::from_usec(10));

	ATHLON64_X2(config, m_maincpu, 2'600'000'000U);
	m_maincpu->set_high_memory_hole(0xeffff000);
	m_maincpu->set_addrmap(AS_PROGRAM, &cavepc_state::boot_map);
	m_maincpu->set_addrmap(AS_IO, &cavepc_state::cavepc_io);

	ATHLON64_X2(config, m_subcpu, 2'600'000'000U);
	m_subcpu->set_core_id(1);
	m_subcpu->set_high_memory_hole(0xeffff000);
	m_subcpu->set_addrmap(AS_PROGRAM, &cavepc_state::ap_map);
	m_subcpu->set_addrmap(AS_IO, &cavepc_state::cavepc_io);
	m_maincpu->set_sibling(*m_subcpu);
	m_subcpu->set_sibling(*m_maincpu);
	m_maincpu->eoi_callback().set(FUNC(cavepc_state::ioapic_eoi));
	m_subcpu->eoi_callback().set(FUNC(cavepc_state::ioapic_eoi));

	PIC8259(config, m_pic[0]);
	m_pic[0]->out_int_callback().set_inputline(m_maincpu, 0);
	m_pic[0]->in_sp_callback().set_constant(1);
	m_pic[0]->read_slave_ack_callback().set([this](offs_t offset) -> u8 { return offset == 2 ? m_pic[1]->acknowledge() : 0; });
	m_maincpu->set_irq_acknowledge_callback(m_pic[0], FUNC(pic8259_device::inta_cb));
	PIC8259(config, m_pic[1]);
	m_pic[1]->out_int_callback().set(m_pic[0], FUNC(pic8259_device::ir2_w));
	m_pic[1]->in_sp_callback().set_constant(0);

	PIT8254(config, m_pit);
	m_pit->set_clk<0>(14.318181_MHz_XTAL / 12);
	m_pit->set_clk<1>(14.318181_MHz_XTAL / 12);
	m_pit->set_clk<2>(14.318181_MHz_XTAL / 12);
	m_pit->out_handler<0>().set(m_pic[0], FUNC(pic8259_device::ir0_w));
	m_pit->out_handler<0>().append([this](int state) { ioapic_input(2, state); });
	m_pit->out_handler<2>().set([this](int state) { m_timer_out2 = state; });

	DS12885EXT(config, m_rtc).set_century_index(0x32);
	m_rtc->set_24hrs(true);
	m_rtc->irq().set(m_pic[1], FUNC(pic8259_device::ir0_w));
	m_rtc->irq().append([this](int state) { ioapic_input(8, state); });
	KBDC8042(config, m_kbdc);
	m_kbdc->set_keyboard_type(kbdc8042_device::KBDC8042_PS2);
	m_kbdc->system_reset_callback().set_inputline(m_maincpu, INPUT_LINE_RESET);
	m_kbdc->gate_a20_callback().set([this](int state) { m_keyboard_a20 = state; update_a20(); });
	m_kbdc->input_buffer_full_callback().set(m_pic[0], FUNC(pic8259_device::ir1_w));
	m_kbdc->input_buffer_full_callback().append([this](int state) { ioapic_input(1, state); });
	m_kbdc->input_buffer_full_mouse_callback().set(m_pic[1], FUNC(pic8259_device::ir4_w));
	m_kbdc->input_buffer_full_mouse_callback().append([this](int state) { ioapic_input(12, state); });
	m_kbdc->set_keyboard_tag("keyboard");
	at_keyboard_device &keyboard(AT_KEYB(config, "keyboard", pc_keyboard_device::KEYBOARD_TYPE::AT, 1));
	keyboard.keypress().set(m_kbdc, FUNC(kbdc8042_device::keyboard_w));

	// Super I/O COM1. The CV2000XP uses a separate USB serial channel.
	ns16550_device &com1(NS16550(config, "com1", 1'843'200));
	com1.out_int_callback().set(m_pic[0], FUNC(pic8259_device::ir4_w));
	com1.out_int_callback().append([this](int state) { ioapic_input(4, state); });

	// Compatible Super I/O floppy register block, no floppy drives fitted.
	n82077aa_device &fdc(N82077AA(config, "fdc", 24_MHz_XTAL, n82077aa_device::mode_t::AT));
	fdc.intrq_wr_callback().set(m_pic[0], FUNC(pic8259_device::ir6_w));
	fdc.intrq_wr_callback().append([this](int state) { ioapic_input(6, state); });
	IDE_CONTROLLER_32(config, m_ide).options(ata_devices, "cf", nullptr, true);
	m_ide->irq_handler().set(m_pic[1], FUNC(pic8259_device::ir6_w));
	m_ide->irq_handler().append([this](int state) { ioapic_input(14, state); });

	// VGA and Avivo share the monitor.
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(25.1748_MHz_XTAL, 800, 0, 640, 525, 0, 480);
	screen.set_screen_update(FUNC(cavepc_state::screen_update));
	RS780(config, m_radeon, 0);
	m_radeon->set_screen("screen");
	m_radeon->set_ram("extram", 0x100000);
	// The F2 ACPI routing table assigns INTA of AGP device 5 to GSI 18.
	m_radeon->irq().set([this](int state) { pci_irq(18, 0, state); });
	VGA(config, m_vga);
	m_vga->set_screen("screen");
	m_vga->set_vram_size(0x100000);

	K8_NORTHBRIDGE(config, m_nb);
	m_nb->cpu1_enable().set(m_subcpu, FUNC(athlon64_x2_device::release_core));
	PCI_ROOT(config, m_pci).set_hostless();
	CAVEPC_LAN(config, m_lan, 0);
	m_lan->irq().set([this](int state) { pci_irq(17, 7, state); });
	SPEAKER(config, "speakers", 2).front();
	sb700_hda_device &hda(SB700_HDA(config, "pci:14.2", 0U));
	hda.set_ram(m_maincpu, AS_PROGRAM, 0x80000000);
	hda.add_route(0, ":speakers", 1.0, 0);
	hda.add_route(1, ":speakers", 1.0, 1);
	hda.irq().set([this](int state) { pci_irq(16, 0, state); });
	SB700_LPC(config, "pci:14.3", 0U);
	// The F2 BIOS leaves legacy USB enabled. Model the firmware's
	// ownership release until the SB700 SMI sources are connected.
	// PCI interrupt routing follows the F2 DSDT. The individual
	// function pin assignments and the stick's physical port are provisional.
	auto ohci = [this, &config](const char *tag, u32 id, u8 ports, u8 source, u8 pin, u8 line) -> usb_ohci_device &
	{
		auto &hc = USB_OHCI(config, tag, 0, id, 0, 0x14585004);
		hc.set_ports(ports);
		hc.set_host(*m_maincpu, 0x80000000, pin);
		hc.set_firmware_handoff(true);
		hc.irq().set([this, source, line](int state) { pci_irq(line, source, state); });
		return hc;
	};
	auto ehci = [this, &config](const char *tag, u8 source, u8 line) -> usb_ehci_device &
	{
		auto &hc = USB_EHCI(config, tag, 0, 0x10024396, 0, 0x14585004);
		hc.set_host(*m_maincpu, 0x80000000, 2);
		hc.set_ports(6);
		hc.irq().set([this, source, line](int state) { pci_irq(line, source, state); });
		return hc;
	};
	auto &stick = CAVEPC_USB(config, "stick", 0);
	stick.set_drive(":usb");
	auto &jvs = CAVEPC_JVS(config, "jvs", 0);
	jvs.switches().set_ioport("CABINET");
	auto &serial = CAVEPC_USB(config, "usbserial", 0);
	serial.txd().set(jvs, FUNC(cavepc_jvs_device::write));
	serial.dtr().set(jvs, FUNC(cavepc_jvs_device::dtr_w));
	serial.serial_reset().set(jvs, FUNC(cavepc_jvs_device::serial_reset));
	serial.set_receive(jvs, FUNC(cavepc_jvs_device::read));
	ohci("pci:12.0", 0x10024397, 3, 1, 1, 16);
	ohci("pci:12.1", 0x10024398, 3, 2, 1, 16);
	auto &flash_port = ehci("pci:12.2", 3, 17);
	flash_port.connect(stick.connector());
	flash_port.connected().set_ioport("CABINET").bit(20);
	ohci("pci:13.0", 0x10024397, 3, 4, 1, 18);
	ohci("pci:13.1", 0x10024398, 3, 5, 1, 18).connect(serial.connector());
	ehci("pci:13.2", 6, 19);
	ohci("pci:14.5", 0x10024399, 2, 7, 3, 18);
}

/*****************************************************************************/

/*

Deathshmiles II (2009/10/14 MASTER VER 4.00)

CAVE's venture into PC based hardware platforms. The game did not
sell that well and was plagued by BSODs and hardware issues. The
motherboard bios version that shipped out with the game is F2 on
a Gigabyte GA-MA78GPM-UD2H board
( http://www.gigabyte.com/products/product-page.aspx?pid=3016#ov )

The following versions are known to have existed.

1.00 - released 2009/05/14
2.00
3.00 - sometimes scrolls the text "2ND UPDATE MASTER VER 3.00" at
       the bottom of the title screen

The archive contains the following:

./images, documentaiton
./cf_card_2gb, a dd image of the 2GB CF FLASH card
./usb_drive, the game is updated using a USB drive and will not
  start if it is not present
./motherboard manual
./motherboard bios download version F2

*/

ROM_START(deathsm2)
	// The F2 memory initialization module reads BottomIO from extended
	// CMOS before Setup saves its defaults. Zero places all DRAM above
	// 4 GiB. Seed only this byte with MEMINIT's own fallback (3.25 GiB).
	// A user's saved RTC contents take precedence on subsequent boots.
	ROM_REGION( 0x100, "rtc", ROMREGION_ERASE00 )
	ROM_FILL( 0xc2, 1, 0xd0 )

	ROM_REGION32_LE( 0x100000, "bios", 0 )
	ROM_LOAD( "ma78gu2h.f2", 0x000000, 0x100000, CRC(c85742c4) SHA1(9e2a4b4a2137d1a19bf4cce20a3e2642fc6c6e05) )

	DISK_REGION( "ide:0:cf" )
	DISK_IMAGE( "ds2_4.0", 0,  SHA1(111c2c7a3b987d47f4b6666a8ba9c5d9552b9653) )

	DISK_REGION( "usb" ) // the USB stick used to upgrade the game to Version 4.00 MUST be present for it to run once upgraded
	DISK_IMAGE( "cave_ds2_usb", 0, SHA1(b601985c7f6e6a20b0b7999167b7ccdd12ab80d0) )
ROM_END

} // anonymous namespace

/*****************************************************************************/

GAME(2009, deathsm2, 0, cavepc, cavepc, cavepc_state, empty_init, ROT0, "Cave", "Deathsmiles II: Makai no Merry Christmas (2009/10/14 MASTER VER 4.00)", MACHINE_NOT_WORKING )
