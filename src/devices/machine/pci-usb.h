// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Angelo Salese
#ifndef MAME_MACHINE_PCI_USB_H
#define MAME_MACHINE_PCI_USB_H

#pragma once

#include "pci.h"

// A single directly attached device, using OHCI packet identifiers.
// Transfer returns the number of bytes, or a negative handshake result.
// Address and endpoint separately identify the pipe on the bus.
struct pci_usb_port
{
	enum : int { SETUP = 0, OUT = 1, IN = 2, STALL = -1, NAK = -2, NO_RESPONSE = -3 };
	std::function<int (u8, u8, u8, u8 *, unsigned)> transfer;
	std::function<void ()> reset;
};

class usb_ohci_device : public pci_device {
public:
	usb_ohci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, uint32_t main_id, uint32_t revision, uint32_t subdevice_id)
		: usb_ohci_device(mconfig, tag, owner, clock)
	{
		set_ids(main_id, revision, 0x0c0310, subdevice_id);
	}
	usb_ohci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	void set_ports(u8 count) { m_ports = count; }
	void set_firmware_handoff(bool enabled) { m_firmware_handoff = enabled; }

	void set_host(cpu_device &host, u32 ram_size, u8 pin) { m_host = &host; m_ram_size = ram_size; intr_pin = pin; }
	void connect(pci_usb_port port) { m_function = std::move(port); }
	auto irq() { return m_irq.bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(frame);
	void update_irq();
	bool valid_dma(u32 start, u32 length) const;

	pci_usb_port m_function;
	cpu_device *m_host = nullptr;
	devcb_write_line m_irq{*this};
	emu_timer *m_timer = nullptr;
	u32 m_ram_size = 0;
	bool service_list(address_space &ram, u32 head);
	u32 m_port_status = 0;
	u8 m_reset_ms = 0;

	void map(address_map &map) ATTR_COLD;
	void reset_controller();
	u32 reg_r(offs_t offset);
	void reg_w(offs_t offset, u32 data, u32 mem_mask);

	bool m_firmware_handoff = false;
	u8 m_ports = 0;
	u32 m_regs[21]{};
};

class usb_uhci_device : public pci_device {
public:
	usb_uhci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, uint32_t main_id, uint32_t revision, uint32_t subdevice_id, uint8_t interrupt_pin)
		: usb_uhci_device(mconfig, tag, owner, clock)
	{
		set_ids(main_id, revision, 0x0c0300, subdevice_id);
		intr_pin = interrupt_pin;
	}
	usb_uhci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	usb_uhci_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void map(address_map &map) ATTR_COLD;

	u16 m_usbcmd;
	u16 m_usbsts;
	u16 m_usbintr;
	u16 m_frnum;
	u32 m_flbaseadd;
	u8 m_sofmod;
	u16 m_portsc[2];
};

class usb_ehci_device : public pci_device {
public:
	usb_ehci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock, uint32_t main_id, uint32_t revision, uint32_t subdevice_id)
		: usb_ehci_device(mconfig, tag, owner, clock)
	{
		set_ids(main_id, revision, 0x0c0320, subdevice_id);
	}
	usb_ehci_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	void set_host(cpu_device &host, u32 ram_size, u8 pin) { m_host = &host; m_ram_size = ram_size; intr_pin = pin; }
	void connect(pci_usb_port port) { m_function = std::move(port); }
	auto irq() { return m_irq.bind(); }
	auto connected() { return m_connected.bind(); }
	void set_ports(u8 count) { m_ports = count; }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	TIMER_CALLBACK_MEMBER(frame);
	void update_irq();
	bool valid_dma(u32 start, u32 length) const;

	pci_usb_port m_function;
	cpu_device *m_host = nullptr;
	devcb_write_line m_irq{*this};
	devcb_read_line m_connected{*this, 1};
	emu_timer *m_timer = nullptr;
	u32 m_ram_size = 0;
	void service_async(address_space &ram);
	u32 reg_r(offs_t offset);
	void reg_w(offs_t offset, u32 data, u32 mem_mask);
	u32 m_regs[32]{};
	u8 m_ports = 0;

	void map(address_map &map) ATTR_COLD;
};

DECLARE_DEVICE_TYPE(USB_OHCI, usb_ohci_device)
DECLARE_DEVICE_TYPE(USB_UHCI, usb_uhci_device)
DECLARE_DEVICE_TYPE(USB_EHCI, usb_ehci_device)

#endif // MAME_MACHINE_PCI_USB_H
