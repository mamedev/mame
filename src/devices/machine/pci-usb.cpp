// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Angelo Salese
#include "emu.h"
#include "pci-usb.h"

#define VERBOSE (LOG_GENERAL)
//#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"


DEFINE_DEVICE_TYPE(USB_OHCI, usb_ohci_device, "usb_ohci", "USB 1.1 OHCI interface")
DEFINE_DEVICE_TYPE(USB_UHCI, usb_uhci_device, "usb_uhci", "USB 1.1 UHCI interface")
DEFINE_DEVICE_TYPE(USB_EHCI, usb_ehci_device, "usb_ehci", "USB 2.0 EHCI interface")

/*
 *
 * National/Compaq/Microsoft OHCI
 *
 */

usb_ohci_device::usb_ohci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: pci_device(mconfig, USB_OHCI, tag, owner, clock)
{
}

void usb_ohci_device::device_start()
{
	pci_device::device_start();
	add_map(4096, M_MEM, FUNC(usb_ohci_device::map));
	m_timer = timer_alloc(FUNC(usb_ohci_device::frame), this);
	save_item(NAME(m_port_status));
	save_item(NAME(m_reset_ms));
	save_item(NAME(m_regs));
}

void usb_ohci_device::device_reset()
{
	pci_device::device_reset();
	reset_controller();
}

// OpenHCI 1.0, sections 5-7. The first root port can be connected.
// TODO: isochronous transfers and bandwidth limits.
// HcInterruptDisable aliases HcInterruptEnable for reads and clears its
// bits on writes. Use the otherwise unused backing word to save the
// internal 3-bit Done Queue counter without changing the state layout.
static constexpr unsigned OHCI_DONE_DELAY = 0x14 / 4;

void usb_ohci_device::reset_controller()
{
	std::fill_n(m_regs, std::size(m_regs), 0);
	m_regs[OHCI_DONE_DELAY] = 7;
	m_regs[0x00 / 4] = 0x10;
	m_regs[0x34 / 4] = 0x2edf;
	m_regs[0x44 / 4] = 0x0628;
	m_regs[0x48 / 4] = 0x0200 | m_ports; // no power switching
	m_port_status = m_function.transfer ? 0x10101 : 0x100;
	m_reset_ms = 0;
	if (m_function.transfer)
		m_regs[3] = 0x40;
	if (m_host)
		m_timer->adjust(attotime::from_msec(1), 0, attotime::from_msec(1));
	update_irq();
}

u32 usb_ohci_device::reg_r(offs_t offset)
{
	if (offset == 0x54 / 4)
		return m_port_status;
	if (offset == 0x38 / 4 && m_host && (m_regs[1] & 0xc0) == 0x80)
		return (m_regs[0x34 / 4] & 0x80000000) | std::min<u32>(m_regs[0x34 / 4] & 0x3fff, m_timer->remaining().as_ticks(12'000'000));
	if (offset >= std::size(m_regs))
		return 0x100; // port powered, disconnected
	if (offset == 0x14 / 4)
		return m_regs[0x10 / 4];
	return m_regs[offset];
}

void usb_ohci_device::reg_w(offs_t offset, u32 data, u32 mem_mask)
{
	switch (offset * 4)
	{
	case 0x04: // HcControl
	{
		const bool operational = (m_regs[offset] & 0xc0) == 0x80;
		mem_mask &= 0x7ff;
		COMBINE_DATA(&m_regs[offset]);
		if (!operational && (m_regs[offset] & 0xc0) == 0x80)
			m_regs[OHCI_DONE_DELAY] = 7;
		break;
	}
	case 0x08: // HcCommandStatus
		m_regs[2] |= data & mem_mask & 6; // ListFilled flags
		if (data & mem_mask & 1)
		{
			reset_controller();
			m_regs[0x04 / 4] = 0xc0; // USBSuspend
		}
		else if ((data & mem_mask & 8) && BIT(m_regs[0x04 / 4], 8))
		{
			// OwnershipChangeRequest interrupts the firmware owner. Platforms
			// lacking SMI routing can model its release of InterruptRouting.
			m_regs[0x0c / 4] |= 0x40000000;
			if (m_firmware_handoff)
			{
				m_regs[0x04 / 4] &= ~0x100;
				m_regs[0x10 / 4] &= ~0x80000000;
			}
		}
		break;
	case 0x0c: m_regs[offset] &= ~(data & mem_mask); break;
	case 0x10: m_regs[offset] |= data & mem_mask & 0xc000007f; break;
	case 0x14: m_regs[0x10 / 4] &= ~(data & mem_mask); break;
	case 0x18: // HCCA
		mem_mask &= 0xffffff00;
		COMBINE_DATA(&m_regs[offset]);
		break;
	case 0x20: case 0x24: case 0x28: case 0x2c:
		mem_mask &= 0xfffffff0;
		COMBINE_DATA(&m_regs[offset]);
		break;
	case 0x54: // HcRhPortStatus[1]
		data &= mem_mask;
		m_port_status &= ~(data & 0x1f0000);
		if (data & 1)
			m_port_status &= ~2U;
		if (m_port_status & 1)
		{
			if (data & 2) m_port_status |= 2;
			if (data & 4) m_port_status |= 4;
			if (data & 8) m_port_status &= ~4U;
			if (data & 16)
			{
				m_reset_ms = 10;
				m_port_status = (m_port_status & ~2U) | 16;
			}
		}
		break;
	case 0x34: case 0x40: case 0x44:
		COMBINE_DATA(&m_regs[offset]);
		break;
	}
	update_irq();
}

// This PCI host implementation uses 32-bit physical RAM. Don't follow
// guest descriptors through MMIO, the legacy video hole or a wrapped range.
bool usb_ohci_device::valid_dma(u32 start, u32 length) const
{
	return start < m_ram_size && length <= m_ram_size - start &&
		(start >= 0x100000 || (start < 0xa0000 && length <= 0xa0000 - start));
}

void usb_ohci_device::update_irq()
{
	const u32 enabled = m_regs[0x10 / 4];
	m_irq(BIT(enabled, 31) && !BIT(m_regs[1], 8) && (enabled & m_regs[3] & 0x4000007f));
}

TIMER_CALLBACK_MEMBER(usb_ohci_device::frame)
{
	if (m_reset_ms && !--m_reset_ms)
	{
		m_port_status = 0x100103; // PRSC, powered, enabled and connected
		m_regs[3] |= 0x40; // root hub status change
		if (m_function.reset)
			m_function.reset();
	}
	if ((m_regs[1] & 0xc0) != 0x80)
	{
		update_irq();
		return;
	}
	const u16 number = ++m_regs[0x3c / 4];
	m_regs[0x3c / 4] = number;
	m_regs[3] |= 4; // start of frame
	if (!(number & 0x7fff))
		m_regs[3] |= 0x20;
	const u32 hcca = m_regs[0x18 / 4];
	if (m_host && (command & 4) && hcca && valid_dma(hcca, 256))
	{
		address_space &ram = m_host->space(AS_PROGRAM);
		ram.write_dword(hcca + 0x80, number);
		// OpenHCI 1.0a §§6.4.4.6 and 6.4.5. Check the old counter
		// before decrementing it. Only TDs retired in previous frames
		// can be written back at this boundary. A busy WDH defers the
		// whole list until the driver acknowledges its last delivery.
		u32 &done = m_regs[0x30 / 4];
		u32 &delay = m_regs[OHCI_DONE_DELAY];
		if (done && !delay && !(m_regs[3] & 2))
		{
			ram.write_dword(hcca + 0x84, done | ((m_regs[3] & m_regs[4] & ~2U) ? 1 : 0));
			done = 0;
			delay = 7;
			m_regs[3] |= 2;
		}
		if (delay && delay < 7)
			--delay;
		if (BIT(m_regs[1], 2))
			service_list(ram, ram.read_dword(hcca + 4 * (number & 31)));
		if (BIT(m_regs[1], 4) && BIT(m_regs[2], 1) && !service_list(ram, m_regs[0x20 / 4]))
			m_regs[2] &= ~2;
		if (BIT(m_regs[1], 5) && BIT(m_regs[2], 2) && !service_list(ram, m_regs[0x28 / 4]))
			m_regs[2] &= ~4;
	}
	update_irq();
}

// General TDs can straddle two discontiguous 4 KiB pages. Process at
// most one TD per endpoint per frame and bound circular or invalid lists.
bool usb_ohci_device::service_list(address_space &ram, u32 head)
{
	bool pending = false;
	for (unsigned budget = 0; head && budget < 64; ++budget)
	{
		const u32 ed = head & ~15U;
		if (!ed || !valid_dma(ed, 16))
		{
			m_regs[3] |= 0x10;
			break;
		}
		const u32 flags = ram.read_dword(ed);
		const u32 tail = ram.read_dword(ed + 4) & ~15U;
		const u32 current = ram.read_dword(ed + 8);
		const u32 td = current & ~15U;
		head = ram.read_dword(ed + 12) & ~15U;
		if ((flags & 0xc000) || (current & 1) || td == tail || !td)
			continue;
		if (!valid_dma(td, 16))
		{
			m_regs[3] |= 0x10;
			break;
		}
		const u32 control = ram.read_dword(td);
		const u32 begin = ram.read_dword(td + 4);
		const u32 next = ram.read_dword(td + 8) & ~15U;
		const u32 end = ram.read_dword(td + 12);
		const u8 dir = BIT(flags, 11, 2);
		const u8 pid = dir == 1 || dir == 2 ? dir : BIT(control, 19, 2);
		const u32 second = end & ~4095U;
		const bool split = (begin & ~4095U) != second;
		const u32 first = !begin ? 0 : split ? 4096 - (begin & 4095) : end - begin + 1;
		const u32 extra = begin && split ? (end & 4095) + 1 : 0;
		const u32 length = first + extra;
		if (first > 4096 || (begin && !split && end < begin) ||
				(first && !valid_dma(begin, first)) || (extra && !valid_dma(second, extra)))
		{
			m_regs[3] |= 0x10;
			break;
		}
		auto addr = [begin, first, second](unsigned i) { return i < first ? begin + i : second + (i - first); };
		u8 buffer[8192];
		if (pid != pci_usb_port::IN)
			for (u32 i = 0; i < length; ++i)
				buffer[i] = ram.read_byte(addr(i));
		const int result = (m_function.transfer && (m_port_status & 2))
				? m_function.transfer(flags & 127, BIT(flags, 7, 4), pid, buffer, length)
				: pci_usb_port::NO_RESPONSE;
		if (result == pci_usb_port::NAK)
		{
			pending = true;
			continue;
		}
		const unsigned actual = result < 0 ? 0 : std::min<unsigned>(result, length);
		if (pid == pci_usb_port::IN)
			for (unsigned i = 0; i < actual; ++i)
				ram.write_byte(addr(i), buffer[i]);
		const u32 cc = result == pci_usb_port::STALL ? 4 : result < 0 ? 5 :
				unsigned(result) > length ? 8 : actual < length && !BIT(control, 18) ? 9 : 0;
		const unsigned mps = std::max<unsigned>(1, BIT(flags, 16, 11));
		const bool toggle = BIT(control, 25) ? BIT(control, 24) : BIT(current, 1);
		const unsigned packets = actual ? (actual + mps - 1) / mps : 1;
		const unsigned carry = toggle ^ (packets & 1);
		ram.write_dword(td, (control & 0x03ffffff) | (cc << 28));
		ram.write_dword(td + 4, actual < length ? addr(actual) : 0);
		ram.write_dword(td + 8, m_regs[0x30 / 4]);
		// DI=7 requests no interrupt. Errors always request the next
		// frame boundary. A later TD may shorten the existing delay.
		const u32 di = cc ? 0 : BIT(control, 21, 3);
		u32 &delay = m_regs[OHCI_DONE_DELAY];
		delay = m_regs[0x30 / 4] ? std::min(delay, di) : di;
		m_regs[0x30 / 4] = td;
		ram.write_dword(ed + 8, next | (carry << 1) | (cc ? 1 : 0));
		pending |= !cc && next != tail;
	}
	return pending;
}

void usb_ohci_device::map(address_map &map)
{
	if (m_ports)
		map(0x00, 0x53 + 4 * m_ports).rw(FUNC(usb_ohci_device::reg_r), FUNC(usb_ohci_device::reg_w));
}

/*
 *
 * Intel/VIA UHCI
 *
 */

usb_uhci_device::usb_uhci_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: pci_device(mconfig, type, tag, owner, clock)
{
}


usb_uhci_device::usb_uhci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: usb_uhci_device(mconfig, USB_UHCI, tag, owner, clock)
{
}

void usb_uhci_device::device_start()
{
	pci_device::device_start();

	skip_map_regs(4);
	add_map(32, M_IO, FUNC(usb_uhci_device::map));

	save_item(NAME(m_usbcmd));
	save_item(NAME(m_usbsts));
	save_item(NAME(m_usbintr));
	save_item(NAME(m_frnum));
	save_item(NAME(m_flbaseadd));
	save_item(NAME(m_sofmod));
	save_item(NAME(m_portsc));
}

void usb_uhci_device::device_reset()
{
	pci_device::device_reset();

	m_usbcmd = 0;
	m_usbsts = 0;
	m_usbintr = 0;
	m_frnum = 0;
	// flbaseadd is "undefined"
	m_sofmod = 0x40;
	m_portsc[0] = m_portsc[1] = 0x80;
}

void usb_uhci_device::map(address_map &map)
{
	map(0x00, 0x01).lrw16(
		NAME([this] () { return m_usbcmd; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) {
			COMBINE_DATA(&m_usbcmd);
			LOG("USBCMD %04x & %04x\n", data, mem_mask);
			LOG("MAXP %d CF %d SWDBG %d FGR %d EGSM %d GRESET %d HCRESET %d RS %d\n"
				, BIT(data, 7)
				, BIT(data, 6)
				, BIT(data, 5)
				, BIT(data, 4)
				, BIT(data, 3)
				, BIT(data, 2)
				, BIT(data, 1)
				, BIT(data, 0)
			);
			// set HCHalted if Run/Stop bit is clear
			if (!BIT(data, 0))
				m_usbsts |= (1 << 5);
			if (mem_mask != 0xffff)
				LOG("\tnon-word access!\n");
		})
	);
	// --x- ---- HCHalted
	// ---x ---- Host Controller Process Error
	// ---- x--- Host System Error
	// ---- -x-- Resume Detect
	// ---- --x- USB Error Interrupt
	// ---- ---x USB Interrupt (USBINT)
	map(0x02, 0x03).lrw16(
		NAME([this] () { return m_usbsts; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) {
			if (ACCESSING_BITS_0_7)
				m_usbsts &= ~(data & 0x3f);
		})
	);
	// USB Interrupt Enable
	// x--- Short Packet Interrupt Enable
	// -x-- Interrupt On Complete (IOC)
	// --x- Resume Interrupt Enable
	// ---x Time-out/CRC Interrupt Enable
	map(0x04, 0x05).lrw16(
		NAME([this] () { return m_usbintr; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) {
			COMBINE_DATA(&m_usbintr);
			LOG("USBINTR %04x & %04x\n", data, mem_mask);
		})
	);
	// Frame Number
	map(0x06, 0x07).lrw16(
		NAME([this] () { return m_frnum; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) {
			COMBINE_DATA(&m_frnum);
			LOG("FRNUM %04x & %04x\n", data, mem_mask);
			if (mem_mask != 0xffff)
				LOG("\tnon-word access!\n");
		})
	);
	// Frame List Base Address
	// bits 11-0 are <reserved>
	map(0x08, 0x0b).lrw32(
		NAME([this] () { return m_flbaseadd; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			COMBINE_DATA(&m_flbaseadd);
			LOG("FLBASEADD %04x & %04x\n", data, mem_mask);
		})
	);
	// Start of Frame Modify
	map(0x0c, 0x0c).lrw8(
		NAME([this] () { return m_sofmod; }),
		NAME([this] (offs_t offset, u8 data) {
			m_sofmod = data;
			LOG("SOFMOD %02x\n", data);
		})
	);
	// ---x ---- ---- ---- Suspend
	// ---- x--- ---- ---- Over-current Indicator Change
	// ---- -x-- ---- ---- Over-current Indicator (r/o)
	// ---- --x- ---- ---- Port Reset
	// ---- ---x ---- ---- Low Speed Device Attached (r/o)
	// ---- ---- 1--- ---- <reserved>, reads high
	// ---- ---- -x-- ---- Resume Detect
	// ---- ---- --xx ---- Line Status (r/o) D+/D-
	// ---- ---- ---- x--- Port Enable/Disable Change
	// ---- ---- ---- -x-- Port Enabled/Disabled
	// ---- ---- ---- --x- Connect Status Change
	// ---- ---- ---- ---x Current Connect Status (r/o)
	map(0x10, 0x13).lrw16(
		NAME([this] (offs_t offset) { return m_portsc[offset] | 0x80; }),
		NAME([this] (offs_t offset, u16 data, u16 mem_mask) {
			if (ACCESSING_BITS_8_15)
			{
				m_portsc[offset] &= ~(0x1200);
				m_portsc[offset] |= (BIT(data, 12) << 12);
				m_portsc[offset] |= (BIT(data, 9) << 9);
				if (BIT(data, 11))
					m_portsc[offset] &= ~(1 << 11);
			}
			if (ACCESSING_BITS_0_7)
			{
				m_portsc[offset] &= ~(0x44);
				m_portsc[offset] |= (BIT(data, 6) << 6);
				m_portsc[offset] |= (BIT(data, 2) << 2);
				if (BIT(data, 3))
					m_portsc[offset] &= ~(1 << 3);
				if (BIT(data, 1))
					m_portsc[offset] &= ~(1 << 1);
			}
			LOG("PORTSC%d %04x & %04x -> %04x\n", offset, data, mem_mask, m_portsc[offset]);
			if (mem_mask != 0xffff)
				LOG("\tnon-word access!\n");
		})
	);

}

/*
 *
 * EHCI
 *
 */

usb_ehci_device::usb_ehci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: pci_device(mconfig, USB_EHCI, tag, owner, clock)
{
}

void usb_ehci_device::device_start()
{
	pci_device::device_start();
	add_map(1024, M_MEM, FUNC(usb_ehci_device::map));
	m_timer = timer_alloc(FUNC(usb_ehci_device::frame), this);
	save_item(NAME(m_regs));
}

void usb_ehci_device::device_reset()
{
	pci_device::device_reset();
	std::fill_n(m_regs, std::size(m_regs), 0);
	m_regs[0] = 0x01000020; // EHCI 1.0, CAPLENGTH 32
	m_regs[1] = 0x2300 | m_ports; // two OHCI companions, three ports each
	m_regs[2] = 0x00000002; // 32-bit addresses, programmable frame list
	m_regs[0x20 / 4] = 0x80000;
	m_regs[0x24 / 4] = 0x1000; // HCHalted
	if (m_function.transfer)
		m_regs[0x64 / 4] = m_connected() ? 0x3003 : 0x3000; // power, owner, connect change
	m_timer->adjust(attotime::never);
	update_irq();
}

bool usb_ehci_device::valid_dma(u32 start, u32 length) const
{
	return start < m_ram_size && length <= m_ram_size - start &&
		(start >= 0x100000 || (start < 0xa0000 && length <= 0xa0000 - start));
}

void usb_ehci_device::update_irq()
{
	m_irq(bool(m_regs[0x24 / 4] & m_regs[0x28 / 4] & 0x3f));
}

u32 usb_ehci_device::reg_r(offs_t offset)
{
	if (offset >= 0x64 / 4 && (offset != 0x64 / 4 || !m_function.transfer))
		return 0x1000 | (m_regs[0x60 / 4] ? 0 : 0x2000);
	return m_regs[offset];
}

void usb_ehci_device::reg_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 &sts = m_regs[0x24 / 4];
	u32 &port = m_regs[0x64 / 4];
	switch (offset * 4)
	{
	case 0x20: // USBCMD
		if (data & mem_mask & 2)
		{
			device_reset();
			return;
		}
		mem_mask &= 0xff0f7d;
		COMBINE_DATA(&m_regs[offset]);
		sts &= ~0xf000;
		if (m_regs[offset] & 1)
		{
			sts |= (m_regs[offset] & 0x30) << 10;
			if (m_timer->expire() == attotime::never)
				m_timer->adjust(attotime::from_usec(125), 0, attotime::from_usec(125));
		}
		else
		{
			sts |= 0x1000;
			m_timer->adjust(attotime::never);
		}
		break;
	case 0x24: sts &= ~(data & mem_mask & 0x3f); break;
	case 0x28: mem_mask &= 0x3f; COMBINE_DATA(&m_regs[offset]); break;
	case 0x2c: mem_mask &= 0x3fff; COMBINE_DATA(&m_regs[offset]); break;
	case 0x34: mem_mask &= 0xfffff000; COMBINE_DATA(&m_regs[offset]); break;
	case 0x38: mem_mask &= 0xffffffe0; COMBINE_DATA(&m_regs[offset]); break;
	case 0x60:
		mem_mask &= 1;
		COMBINE_DATA(&m_regs[offset]);
		if (m_function.transfer)
		{
			port = (port & ~0x2000U) | (m_regs[offset] ? 0 : 0x2000);
			if (BIT(port, 0))
			{
				port |= 2;
				sts |= 4;
			}
		}
		break;
	case 0x64:
		if (m_function.transfer)
		{
			const bool reset = BIT(port, 8);
			port &= ~(data & mem_mask & 0x2a);
			if (mem_mask & ~data & 4)
				port &= ~4U;
			mem_mask &= 0x007021c0;
			COMBINE_DATA(&port);
			if (BIT(port, 8))
				port &= ~4U;
			else if (reset && !BIT(port, 13) && BIT(port, 0))
			{
				if (m_function.reset)
					m_function.reset();
				port |= 4;
			}
		}
		break;
	}
	update_irq();
}

TIMER_CALLBACK_MEMBER(usb_ehci_device::frame)
{
	u32 &cmd = m_regs[0x20 / 4];
	u32 &sts = m_regs[0x24 / 4];
	u32 &index = m_regs[0x2c / 4];
	index = (index + 1) & 0x3fff;
	// Sample the external connection once per USB frame. A port must be
	// reset by the host after insertion before any transfers can succeed.
	if (m_function.transfer && !(index & 7))
	{
		u32 &port = m_regs[0x64 / 4];
		const bool connected = m_connected();
		if (connected != BIT(port, 0))
		{
			if (!connected)
			{
				if (BIT(port, 2))
					port |= 8; // Port Enable/Disable Change
				port &= ~0x1c5U; // disconnect, disable, clear resume/suspend/reset
				if (m_function.reset)
					m_function.reset();
			}
			else
				port |= 1;
			port |= 2; // Connect Status Change
			sts |= 4;  // Port Change Detect
		}
	}
	if (!(index & (0x1fff >> std::min<u32>(2, BIT(cmd, 2, 2)))))
		sts |= 8;
	if ((cmd & 0x20) && (command & 4) && m_host)
		service_async(m_host->space(AS_PROGRAM));
	if (cmd & 0x40)
	{
		cmd &= ~0x40U;
		sts |= 0x20;
	}
	update_irq();
}

// EHCI sections 3.5-3.6 and 4.8. Handle control and bulk qTDs on
// high-speed queue heads. Isochronous, split and periodic transfers
// are not implemented. Bound list traversal even if the guest cycles.
void usb_ehci_device::service_async(address_space &ram)
{
	u32 &sts = m_regs[0x24 / 4];
	const u32 first = m_regs[0x38 / 4];
	u32 qh = first;
	for (unsigned budget = 0; budget < 64 && qh; ++budget)
	{
		if (!valid_dma(qh, 48))
		{
			sts |= 0x10;
			return;
		}
		const u32 link = ram.read_dword(qh);
		const u32 pipe = ram.read_dword(qh + 4);
		const u32 overlay = ram.read_dword(qh + 24);
		const u32 next = ram.read_dword(qh + 16);
		if (!(overlay & 0x40) && !(next & 1) && BIT(pipe, 12, 2) == 2)
		{
			const u32 td = next & ~31U;
			if (!td || !valid_dma(td, 32))
			{
				sts |= 0x10;
				return;
			}
			const u32 token = ram.read_dword(td + 8);
			if (token & 0x80)
			{
				const u32 length = BIT(token, 16, 15);
				const u8 pid = BIT(token, 8, 2);
				const u32 offset = ram.read_dword(td + 12) & 4095;
				const u32 pages = (length + offset + 4095) >> 12;
				u32 page[5]{};
				if (pages > 5 || pid == 3)
				{
					sts |= 0x10;
					return;
				}
				for (u32 p = 0; p < pages; ++p)
				{
					page[p] = ram.read_dword(td + 12 + 4 * p) & ~4095U;
					if (!valid_dma(page[p], 4096))
					{
						sts |= 0x10;
						return;
					}
				}
				auto addr = [&](u32 i) { return page[(i + offset) >> 12] | ((i + offset) & 4095); };
				u8 packet[5 * 4096];
				if (pid != 1)
					for (u32 i = 0; i < length; ++i)
						packet[i] = ram.read_byte(addr(i));
				const int result = (m_function.transfer && (m_regs[0x64 / 4] & 0x2005) == 5)
						? m_function.transfer(pipe & 127, BIT(pipe, 8, 4), (pid + 1) % 3, packet, length)
						: pci_usb_port::NO_RESPONSE;
				if (result != pci_usb_port::NAK)
				{
					const bool error = result < 0 || u32(result) > length;
					const u32 actual = error ? 0 : result;
					if (pid == 1)
						for (u32 i = 0; i < actual; ++i)
							ram.write_byte(addr(i), packet[i]);
					const u32 alternate = ram.read_dword(td + 4);
					const u32 following = (!error && actual < length && !(alternate & 1)) ? alternate : ram.read_dword(td);
					u32 status = (token & 0x8000ff00) | ((length - actual) << 16);
					if (error)
					{
						status |= result == pci_usb_port::STALL ? 0x40 : 0x48;
						sts |= 2;
					}
					else
					{
						const unsigned mps = std::max<unsigned>(1, BIT(pipe, 16, 11));
						const unsigned count = actual ? (actual + mps - 1) / mps : 1;
						if ((BIT(pipe, 14) ? BIT(token, 31) : BIT(overlay, 31)) ^ (count & 1))
							status |= 0x80000000;
						else
							status &= ~0x80000000U;
					}
					ram.write_dword(td + 8, status);
					ram.write_dword(qh + 12, td);
					ram.write_dword(qh + 16, following);
					ram.write_dword(qh + 20, alternate);
					ram.write_dword(qh + 24, status);
					if (token & 0x8000)
						sts |= 1;
				}
			}
		}
		qh = link & ~31U;
		if (qh == first || (link & 7) != 2)
			break;
	}
}

void usb_ehci_device::map(address_map &map)
{
	if (m_ports)
		map(0x00, 0x63 + 4 * m_ports).rw(FUNC(usb_ehci_device::reg_r), FUNC(usb_ehci_device::reg_w));
}
