// license:BSD-3-Clause
// copyright-holders:
// Cave PC USB storage and CDC serial transport
// Only the features needed by Deathsmiles II have been implemented.

#ifndef MAME_CAVE_CAVEPC_USB_H
#define MAME_CAVE_CAVEPC_USB_H

#pragma once

// SB700-attached devices in the Cave PC. The two device identities and
// serial numbers are from the installed XP device records. Endpoint
// numbers and string descriptors are provisional pending a USB capture.

class cavepc_usb_device : public device_t
{
public:
	cavepc_usb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
	void set_drive(const char *region) { m_drive = region; }
	auto txd() { return m_txd.bind(); }
	auto dtr() { return m_dtr.bind(); }
	auto serial_reset() { return m_serial_reset.bind(); }
	template <typename... T> void set_receive(T &&... args) { m_receive.set(std::forward<T>(args)...); }

	pci_usb_port connector()
	{
		return {
			[this](u8 addr, u8 ep, u8 pid, u8 *data, unsigned length) { return transfer(addr, ep, pid, data, length); },
			[this]() { device_reset(); }
		};
	}

protected:
	virtual void device_start() override ATTR_COLD
	{
		if (m_drive)
		{
			m_disk = machine().rom_load().get_disk_handle(m_drive);
			if (!m_disk || m_disk->unit_bytes() != 512)
				fatalerror("Cave USB drive requires a 512-byte-sector disk image");
		}
		save_item(NAME(m_address));
		save_item(NAME(m_pending_address));
		save_item(NAME(m_config));
		save_item(NAME(m_control));
		save_item(NAME(m_length));
		save_item(NAME(m_cursor));
		save_item(NAME(m_line));
		save_item(NAME(m_set_line));
		save_item(NAME(m_dtr_rts));
		save_item(NAME(m_notify));
		save_item(NAME(m_stage));
		save_item(NAME(m_result));
		save_item(NAME(m_sense));
		save_item(NAME(m_tag));
		save_item(NAME(m_residue));
		save_item(NAME(m_bytes));
		save_item(NAME(m_offset));
		save_item(NAME(m_response));
		if (!m_drive)
			m_receive.resolve();
	}

	virtual void device_reset() override ATTR_COLD
	{
		m_address = m_config = m_length = m_cursor = m_dtr_rts = 0;
		m_pending_address = 0xff;
		m_set_line = m_notify = false;
		m_stage = COMMAND;
		m_sense = 0;
		if (!m_drive)
		{
			m_serial_reset(1);
			m_serial_reset(0);
		}
	}

private:
	static constexpr int STALL = pci_usb_port::STALL;
	static constexpr int NAK = pci_usb_port::NAK;
	static constexpr int IN = pci_usb_port::IN;
	static constexpr int OUT = pci_usb_port::OUT;
	static constexpr int SETUP = pci_usb_port::SETUP;
	enum : u8 { COMMAND, RESPONSE, DISK_READ, DISCARD, STATUS, DISK_WRITE };

	const char *m_drive = nullptr;
	chd_file *m_disk = nullptr;
	u8 m_address = 0;
	u8 m_pending_address = 0xff;
	u8 m_config = 0;
	u8 m_control[128]{};
	u16 m_length = 0;
	u16 m_cursor = 0;
	u8 m_line[7]{ 0x00, 0xc2, 0x01, 0x00, 0, 0, 8 };
	bool m_set_line = false;
	u8 m_dtr_rts = 0;
	bool m_notify = false;
	u8 m_stage = COMMAND;
	u8 m_result = 0;
	// T10 additional sense code, qualifier is zero for these conditions.
	u8 m_sense = 0;
	u32 m_tag = 0;
	u32 m_residue = 0;
	u32 m_bytes = 0;
	u64 m_offset = 0;
	u8 m_response[64]{};
	devcb_write8 m_txd;
	devcb_write_line m_dtr;
	devcb_write_line m_serial_reset;
	device_delegate<u32 (u8 *, u32)> m_receive;

	static u32 be32(const u8 *p) { return (u32(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
	static u32 le32(const u8 *p) { return (u32(p[3]) << 24) | (p[2] << 16) | (p[1] << 8) | p[0]; }
	static void put_le32(u8 *p, u32 data)
	{
		for (unsigned i = 0; i < 4; ++i)
			p[i] = data >> (8 * i);
	}

	bool descriptor(u8 type, u8 index)
	{
		auto copy = [this](const auto &desc)
		{
			m_length = std::size(desc);
			std::copy_n(desc, m_length, m_control);
		};
		switch (type)
		{
		case 1:
		{
			// XP Enum/USB records bcdDevice 0142 for 058f:6387.
			// Enum/USBSTOR separately records the INQUIRY revision "8.07".
			const u8 flash[] = { 18,1,0,2, 0,0,0,64, 0x8f,0x05,0x87,0x63, 0x42,0x01,1,2,3,1 };
			const u8 serial[] = { 18,1,0x10,1, 2,2,1,64, 0x5b,0x04,0x20,0, 0,1,1,2,3,1 };
			if (m_drive) copy(flash); else copy(serial);
			return true;
		}
		case 2:
		case 7:
		{
			if (index || (type == 7 && !m_drive))
				return false;
			const u8 flash[] = {
				9,2,32,0,1,1,0,0x80,100, 9,4,0,0,2,8,6,0x50,0,
				7,5,0x81,2,0,2,0, 7,5,0x02,2,0,2,0 };
			const u8 serial[] = {
				9,2,67,0,2,1,0,0x80,50,
				9,4,0,0,1,2,2,1,0, 5,0x24,0,0x10,1, 5,0x24,1,0,1,
				4,0x24,2,2, 5,0x24,6,0,1, 7,5,0x81,3,16,0,16,
				9,4,1,0,2,10,0,0,0, 7,5,2,2,64,0,0, 7,5,0x83,2,64,0,0 };
			if (m_drive) copy(flash); else copy(serial);
			if (type == 7)
			{
				m_control[1] = 7;
				m_control[22] = m_control[29] = 64;
				m_control[23] = m_control[30] = 0;
			}
			return true;
		}
		case 3:
		{
			if (!index)
			{
				const u8 language[] = { 4,3,9,4 };
				copy(language);
				return true;
			}
			if (index > 3)
				return false;
			const char *const strings[] = { "", m_drive ? "JetFlash" : "Renesas Technology Corp",
				m_drive ? "Mass Storage Device" : "USB Device", m_drive ? "4A0DXUCL" : "000000000000" };
			m_length = 2;
			for (const char *s = strings[index]; *s; ++s)
			{
				m_control[m_length++] = *s;
				m_control[m_length++] = 0;
			}
			m_control[0] = m_length;
			m_control[1] = 3;
			return true;
		}
		case 6:
		{
			if (!m_drive)
				return false;
			const u8 qualifier[] = { 10,6,0,2,0,0,0,64,1,0 };
			copy(qualifier);
			return true;
		}
		}
		return false;
	}

	int control(u8 pid, u8 *data, unsigned length)
	{
		if (pid == SETUP)
		{
			if (length != 8)
				return STALL;
			const u16 request = (data[0] << 8) | data[1];
			const u16 value = data[2] | (data[3] << 8);
			const u16 count = data[6] | (data[7] << 8);
			m_cursor = m_length = 0;
			m_pending_address = 0xff;
			m_set_line = false;
			std::fill_n(m_control, std::size(m_control), 0);
			switch (request)
			{
			case 0x8006: if (!descriptor(value >> 8, value)) return STALL; break;
			case 0x0005: if (value > 127) return STALL; m_pending_address = value; break;
			case 0x0009:
				if (value > 1) return STALL;
				m_config = value;
				m_notify = !m_drive && value;
				break;
			case 0x8008: m_control[0] = m_config; m_length = 1; break;
			case 0x8000: case 0x8100: case 0x8200: m_length = 2; break;
			case 0x810a: m_length = 1; break;
			case 0x010b: case 0x0201: if (value) return STALL; break;
			case 0xa1fe: if (!m_drive) return STALL; m_length = 1; break; // Get Max LUN
			case 0x21ff: if (!m_drive) return STALL; m_stage = COMMAND; break;
			case 0x2120: if (m_drive || count != 7) return STALL; m_set_line = true; break;
			case 0xa121:
				if (m_drive) return STALL;
				std::copy_n(m_line, 7, m_control);
				m_length = 7;
				break;
			case 0x2122: // SET_CONTROL_LINE_STATE
				if (m_drive) return STALL;
				if ((m_dtr_rts ^ value) & 1)
				{
					m_notify = true;
					m_dtr(BIT(value, 0));
				}
				m_dtr_rts = value & 3;
				break;
			case 0x2123: if (m_drive) return STALL; break;
			default: return STALL;
			}
			m_length = std::min(m_length, count);
			return 8;
		}
		if (pid == IN)
		{
			if (!length && m_pending_address != 0xff)
			{
				m_address = m_pending_address;
				m_pending_address = 0xff;
			}
			const unsigned bytes = std::min<unsigned>(length, m_length - m_cursor);
			std::copy_n(m_control + m_cursor, bytes, data);
			m_cursor += bytes;
			return bytes;
		}
		if (pid == OUT && m_set_line && length == 7)
		{
			std::copy_n(data, 7, m_line);
			m_set_line = false;
			return 7;
		}
		return pid == OUT && !length ? 0 : STALL;
	}

	// Bulk-Only Transport. DISK_IMAGE opens a writable differencing
	// CHD. Never issue a write if only the original image is present.
	bool writable() const { return m_disk->parent() != nullptr; }

	void scsi(const u8 *cdb, bool input)
	{
		m_result = 0;
		m_stage = STATUS;
		m_bytes = 0;
		m_offset = 0;
		std::fill_n(m_response, std::size(m_response), 0);
		auto reply = [this](unsigned bytes)
		{
			m_bytes = std::min<u32>(m_residue, bytes);
			if (m_residue)
				m_stage = RESPONSE;
		};
		auto fail = [this, input, cdb](u8 sense)
		{
			logerror("USB storage: SCSI command %02x failed, ASC %02x\n", cdb[0], sense);
			m_result = 1;
			m_sense = sense;
			if (m_residue)
			{
				m_stage = input ? RESPONSE : DISCARD;
				m_bytes = input ? 0 : m_residue;
			}
		};
		const u32 sectors = m_disk->logical_bytes() / 512;
		switch (cdb[0])
		{
		case 0x00: case 0x1b: case 0x1e: case 0x35: break;
		case 0x03: // REQUEST SENSE
			m_response[0] = 0x70;
			switch (m_sense)
			{
			case 0: break;
			case 0x0c: case 0x11: m_response[2] = 3; break; // medium error
			case 0x27: m_response[2] = 7; break; // data protect
			default: m_response[2] = 5; break; // illegal request
			}
			m_response[7] = 10;
			m_response[12] = m_sense;
			m_sense = 0;
			reply(std::min<unsigned>(18, cdb[4]));
			break;
		case 0x12: // INQUIRY
			if (cdb[1] & 1)
			{
				if (cdb[2] == 0x80)
				{
					m_response[1] = 0x80;
					m_response[3] = 8;
					std::copy_n("4A0DXUCL", 8, m_response + 4);
					reply(std::min<unsigned>(12, cdb[4]));
				}
				else if (!cdb[2])
				{
					m_response[3] = 2;
					m_response[5] = 0x80;
					reply(std::min<unsigned>(6, cdb[4]));
				}
				else fail(0x24);
				break;
			}
			m_response[1] = 0x80;
			m_response[2] = 2;
			m_response[3] = 2;
			m_response[4] = 31;
			std::copy_n("JetFlashTranscend 2GB   8.07", 28, m_response + 8);
			reply(std::min<unsigned>(36, cdb[4]));
			break;
		case 0x1a: // MODE SENSE(6)
			m_response[0] = 3;
			m_response[2] = writable() ? 0 : 0x80;
			reply(std::min<unsigned>(4, cdb[4]));
			break;
		case 0x5a: // MODE SENSE(10)
			m_response[1] = 6;
			m_response[3] = writable() ? 0 : 0x80;
			reply(std::min<unsigned>(8, (cdb[7] << 8) | cdb[8]));
			break;
		case 0x23: // READ FORMAT CAPACITIES
			m_response[3] = 8;
			for (int i = 0; i < 4; ++i)
				m_response[4 + i] = sectors >> (24 - 8 * i);
			m_response[8] = 2;
			m_response[10] = 2;
			reply(12);
			break;
		case 0x25: // READ CAPACITY(10)
			for (int i = 0; i < 4; ++i)
				m_response[i] = (sectors - 1) >> (24 - 8 * i);
			m_response[6] = 2;
			reply(8);
			break;
		case 0x08: case 0x0a: // READ/WRITE(6)
		case 0x28: case 0x2a: // READ/WRITE(10)
		{
			const bool write = BIT(cdb[0], 1);
			const bool short_cdb = !BIT(cdb[0], 5);
			const u32 lba = short_cdb ? (be32(cdb) & 0x1fffff) : be32(cdb + 2);
			const u32 count = short_cdb ? (cdb[4] ? cdb[4] : 256) : ((cdb[7] << 8) | cdb[8]);
			if (write && !writable())
				fail(0x27);
			else if (count && (lba >= sectors || count > sectors - lba))
				fail(0x21);
			else if ((m_residue && input == write) || (write && m_residue != count * 512))
				fail(0x24);
			else if (count && m_residue)
			{
				m_stage = write ? DISK_WRITE : DISK_READ;
				m_bytes = std::min<u32>(m_residue, count * 512);
				m_offset = u64(lba) * 512;
			}
			break;
		}
		default: fail(0x20); break;
		}
	}

	int storage(u8 ep, u8 pid, u8 *data, unsigned length)
	{
		switch (m_stage)
		{
		case COMMAND:
			if (ep != 2 || pid != OUT || length != 31 || le32(data) != 0x43425355 ||
					data[13] || !data[14] || data[14] > 16)
				return STALL;
			m_tag = le32(data + 4);
			m_residue = le32(data + 8);
			scsi(data + 15, BIT(data[12], 7));
			return 31;
		case RESPONSE:
		case DISK_READ:
		case DISK_WRITE:
		case DISCARD:
		{
			const bool out = m_stage == DISCARD || m_stage == DISK_WRITE;
			if (out ? (pid != OUT || ep != 2) : (pid != IN || ep != 1))
				return STALL;
			const u32 bytes = std::min<u32>(m_bytes, length);
			if (m_stage == DISK_READ && bytes && m_disk->read_bytes(m_offset, data, bytes))
			{
				m_sense = 0x11;
				m_result = 1;
				m_stage = STATUS;
				return 0;
			}
			if (m_stage == DISK_WRITE && bytes && (!writable() || m_disk->write_bytes(m_offset, data, bytes)))
			{
				// Drain any remaining OUT data before returning the failure CSW.
				m_sense = writable() ? 0x0c : 0x27;
				m_result = 1;
				m_stage = DISCARD;
			}
			if (m_stage == RESPONSE)
				std::copy_n(m_response + m_offset, bytes, data);
			m_offset += bytes;
			m_bytes -= bytes;
			if (m_stage != DISCARD)
				m_residue -= bytes;
			if (!m_bytes)
				m_stage = STATUS;
			return bytes;
		}
		case STATUS:
			if (ep != 1 || pid != IN || length < 13)
				return STALL;
			put_le32(data, 0x53425355);
			put_le32(data + 4, m_tag);
			put_le32(data + 8, m_residue);
			data[12] = m_result;
			m_stage = COMMAND;
			return 13;
		}
		return STALL;
	}

	int receive(u8 *data, u32 length)
	{
		const u32 count = m_receive(data, length);
		return count ? int(count) : NAK;
	}

	int transfer(u8 addr, u8 ep, u8 pid, u8 *data, unsigned length)
	{
		if (addr != m_address)
			return pci_usb_port::NO_RESPONSE;
		if (!ep)
			return control(pid, data, length);
		if (!m_config)
			return STALL;
		if (m_drive)
			return storage(ep, pid, data, length);

		if (ep == 2 && pid == OUT)
		{
			for (unsigned i = 0; i < length; ++i)
				m_txd(data[i]);
			return length;
		}
		if (ep == 3 && pid == IN)
			return receive(data, length);
		if (ep == 1 && pid == IN)
		{
			// CDC ACM SERIAL_STATE, interface zero, 16-bit UART state.
			// A connected DTE sees carrier and DSR while DTR is asserted.
			if (!m_notify)
				return NAK;
			const u8 notice[] = { 0xa1, 0x20, 0,0, 0,0, 2,0, u8(BIT(m_dtr_rts, 0) ? 3 : 0), 0 };
			if (length < std::size(notice))
				return STALL;
			std::copy_n(notice, std::size(notice), data);
			m_notify = false;
			return std::size(notice);
		}
		return STALL;
	}
};

DEFINE_DEVICE_TYPE_PRIVATE(CAVEPC_USB, cavepc_usb_device, cavepc_usb_device, "cavepc_usb", "Cave PC USB peripheral")

cavepc_usb_device::cavepc_usb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, CAVEPC_USB, tag, owner, clock)
	, m_txd(*this)
	, m_dtr(*this)
	, m_serial_reset(*this)
	, m_receive(*this)
{
}

#endif // MAME_CAVE_CAVEPC_USB_H
