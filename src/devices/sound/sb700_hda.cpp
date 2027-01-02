// license:BSD-3-Clause
// copyright-holders:
// AMD SB700 HD Audio controller and Realtek ALC889A codec
// Only the features needed by Deathsmiles II have been implemented.

#include "emu.h"
#include "sb700_hda.h"

#include <algorithm>
#include <cmath>
#include <iterator>

// SB700 Azalia and the GA-MA78GPM-UD2H's Realtek ALC889A.
// Intel High Definition Audio specification, sections 3.3 and 7.3.
// Single stereo output path. Analog mixing, capture, other streams
// and exact link timing are still unimplemented.
DEFINE_DEVICE_TYPE(SB700_HDA, sb700_hda_device, "sb700_hda", "AMD SB700 HD Audio")

sb700_hda_device::sb700_hda_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: pci_device(mconfig, SB700_HDA, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_ram(*this, finder_base::DUMMY_TAG, 0)
	, m_ram_end(0)
	, m_irq(*this)
{
	set_ids(0x10024383, 0, 0x040300, 0x1458a102);
}

void sb700_hda_device::device_start()
{
	pci_device::device_start();
	add_map(0x4000, M_MEM, FUNC(sb700_hda_device::map));
	intr_pin = 1;
	m_stream = stream_alloc(0, 2, 48'000);
	save_item(NAME(m_irq_state));
	save_item(NAME(m_bd_offset));
	save_item(NAME(m_bd_index));
	save_item(NAME(m_dac_tag));
	save_item(NAME(m_responses));
	save_item(NAME(m_regs));
	save_item(NAME(m_pin_config));
	save_item(NAME(m_subsystem));
	save_item(NAME(m_gpio));
	save_item(NAME(m_coef_index));
	save_item(NAME(m_coefficients));
	save_item(NAME(m_converter_format));
	save_item(NAME(m_stream_channel));
	save_item(NAME(m_connection));
	save_item(NAME(m_unsol));
	save_item(NAME(m_amp));
	save_item(NAME(m_pin_control));
	save_item(NAME(m_power));
}

void sb700_hda_device::device_reset()
{
	pci_device::device_reset();
	// GA-MA78GPM-UD2H jack wiring from the Award F2 verb table.
	// Supply the board configuration at power-on pending complete
	// SB700 firmware setup. Firmware may still change each byte with
	// SET_CONFIG_DEFAULT. Link reset must preserve those overrides.
	std::fill_n(m_pin_config, std::size(m_pin_config), 0);
	m_pin_config[0x11] = 0x411111f0;
	m_pin_config[0x14] = 0x01014410; // rear line out
	m_pin_config[0x15] = 0x01011412;
	m_pin_config[0x16] = 0x01016411;
	m_pin_config[0x17] = 0x01012414;
	m_pin_config[0x18] = 0x01a19c40;
	m_pin_config[0x19] = 0x02a19c50;
	m_pin_config[0x1a] = 0x0181344f;
	m_pin_config[0x1b] = 0x02214c20; // front headphones
	m_pin_config[0x1c] = 0x593301f0;
	m_pin_config[0x1d] = 0x4005e601;
	m_pin_config[0x1e] = 0x014b6130;
	m_pin_config[0x1f] = 0x01cb7160;
	m_subsystem = 0x1458a102;
	reset_link();
}

void sb700_hda_device::reset_link()
{
	std::fill_n(m_regs, std::size(m_regs), 0);
	std::fill_n(m_gpio, std::size(m_gpio), 0);
	std::fill_n(m_coefficients, std::size(m_coefficients), 0);
	m_coef_index = 0;
	std::fill_n(m_converter_format, std::size(m_converter_format), 0);
	std::fill_n(m_stream_channel, std::size(m_stream_channel), 0);
	std::fill_n(m_connection, std::size(m_connection), 0);
	std::fill_n(m_unsol, std::size(m_unsol), 0);
	std::fill_n(m_amp, std::size(m_amp), 0);
	for (u32 mixer = 0x0c; mixer <= 0x0f; ++mixer)
		m_amp[mixer * 64 + 32] = m_amp[mixer * 64 + 33] = 0x40; // 0 dB
	std::fill_n(m_pin_control, std::size(m_pin_control), 0);
	std::fill_n(m_power, std::size(m_power), 0);
	m_bd_index = m_dac_tag = m_responses = 0;
	m_bd_offset = 0;
	m_irq_state = false;
	m_irq(0);
	m_regs[0] = 0x01004401; // version 1.0, four output and four input streams
	m_regs[0x4c / 4] = m_regs[0x5c / 4] = 0x00420000; // 256 entries, size registers at 4e/5e
}

bool sb700_hda_device::in_ram(u64 address, u32 bytes) const
{
	return address < m_ram_end && address + bytes <= (address < 0xa0000 ? 0xa0000 : m_ram_end)
			&& (address < 0xa0000 || address >= 0x100000);
}

u64 sb700_hda_device::dma_base(u32 offset) const
{
	return (u64(m_regs[offset / 4 + 1]) << 32) | (m_regs[offset / 4] & ~127U);
}

void sb700_hda_device::update_irq()
{
	u32 pending = 0;
	const u32 intctl = m_regs[0x20 / 4];
	if ((m_regs[0x5c / 4] & 0x101) == 0x101)
		pending |= 1U << 30;
	const u32 stream = m_regs[0x100 / 4];
	if (((stream >> 24) & stream & 0x1c) != 0)
		pending |= 1U << 4;
	m_regs[0x24 / 4] = pending | (pending ? 0x80000000U : 0);
	const bool level = BIT(intctl, 31) && (pending & intctl);
	if (level != m_irq_state)
	{
		m_irq_state = level;
		m_irq(level);
	}
}

void sb700_hda_device::process_commands()
{
	if (!(command & 4) || !(m_regs[0x4c / 4] & m_regs[0x5c / 4] & 2))
		return;
	const u64 corb = dma_base(0x40);
	const u64 rirb = dma_base(0x50);
	if (!in_ram(corb, 1024) || !in_ram(rirb, 2048))
		return;
	address_space &ram = *m_ram;
	u32 &corb_ptr = m_regs[0x48 / 4];
	u32 &rirb_ptr = m_regs[0x58 / 4];
	if (BIT(corb_ptr, 31))
		return;

	// 256-entry rings. A batch can never execute more than 255 verbs.
	for (u32 n = 0; n < 255 && u8(corb_ptr >> 16) != u8(corb_ptr); ++n)
	{
		const u8 rp = (corb_ptr >> 16) + 1;
		const u32 request = ram.read_dword(corb + 4 * rp);
		corb_ptr = (u32(rp) << 16) | u8(corb_ptr);
		if (request >> 28)
			continue;
		const u8 wp = rirb_ptr + 1;
		const u32 answer = codec_verb(request);
		ram.write_dword(rirb + 8 * wp, answer);
		ram.write_dword(rirb + 8 * wp + 4, 0);
		rirb_ptr = (rirb_ptr & 0xffff0000) | wp;
		if (++m_responses == u8(rirb_ptr >> 16) || u8(corb_ptr >> 16) == u8(corb_ptr))
		{
			m_regs[0x5c / 4] |= 0x100;
			m_responses = 0;
		}
	}
	update_irq();
}

float sb700_hda_device::line_out_gain(u8 tag, u16 format, u32 channel) const
{
	const u32 select = m_connection[0x14];
	if (!tag || tag != m_dac_tag || select > 3 || !(m_pin_control[0x14] & 0x40) || m_power[1] || m_power[0x14])
		return 0;
	const u32 dac = 2 + select, mixer = 0x0c + select;
	if ((m_stream_channel[dac] & 15) || m_converter_format[dac] != format || m_power[dac] || m_power[mixer])
		return 0;
	const u32 side = 1 - channel; // HDA side 1 is left, 0 is right
	const u8 gain = m_amp[mixer * 64 + 32 + side];
	if ((m_amp[mixer * 64 + side] | gain | m_amp[0x14 * 64 + 32 + side]) & 0x80)
		return 0;
	return std::pow(10.0f, std::min(int(gain) - 64, 0) * (0.75f / 20.0f));
}

// First output stream, interleaved stereo PCM, 16 bits per sample.
// Each BDL entry is a 64-bit address, length and completion flag.
void sb700_hda_device::sound_stream_update(sound_stream &stream)
{
	stream.fill(0, 0);
	stream.fill(1, 0);
	u32 &ctl = m_regs[0x100 / 4];
	const u32 cbl = m_regs[0x108 / 4];
	const u32 format = m_regs[0x110 / 4] >> 16;
	if (!(ctl & 2) || !(command & 4) || !cbl || (format != 0x11 && format != 0x4011))
		return;
	const u64 bdl = dma_base(0x118);
	const u8 last = m_regs[0x10c / 4];
	if (!in_ram(bdl, (last + 1) * 16))
		return;
	address_space &ram = *m_ram;
	u32 &position = m_regs[0x104 / 4];
	const float left = line_out_gain(BIT(ctl, 20, 4), format, 0);
	const float right = line_out_gain(BIT(ctl, 20, 4), format, 1);
	for (int sample = 0; sample < stream.samples(); ++sample)
	{
		if (m_bd_index > last)
		{
			ctl |= 0x10000000;
			update_irq();
			break;
		}
		const u32 descriptor = u32(bdl) + 16 * m_bd_index;
		const u64 address = ram.read_qword(descriptor);
		const u32 length = ram.read_dword(descriptor + 8);
		if (length < 4 || m_bd_offset > length - 4 || !in_ram(address, length))
		{
			ctl |= 0x10000000;
			update_irq();
			break;
		}
		const u32 pcm = ram.read_dword(address + m_bd_offset);
		stream.put(0, sample, s16(pcm) * (left / 32768.0f));
		stream.put(1, sample, s16(pcm >> 16) * (right / 32768.0f));
		position = (position + 4) % cbl;
		m_bd_offset += 4;
		if (m_bd_offset >= length)
		{
			if (BIT(ram.read_dword(descriptor + 12), 0))
			{
				ctl |= 0x04000000;
				update_irq();
			}
			m_bd_offset = 0;
			m_bd_index = m_bd_index == last ? 0 : m_bd_index + 1;
		}
	}
	if (BIT(m_regs[0x70 / 4], 0) && in_ram(dma_base(0x70), 64))
		ram.write_dword(dma_base(0x70) + 4 * 8, position);
}

u32 sb700_hda_device::widget_caps(u8 node)
{
	switch (node)
	{
	case 2: case 3: case 4: case 5: case 0x25: return 0x00000011;
	case 6: return 0x00000211;
	case 8: case 9: case 0xa: return 0x0010011b;
	case 0xb: return 0x0020010b;
	case 0xc: case 0xd: case 0xe: case 0xf: return 0x0020010f;
	case 0x10: return 0x00100311;
	case 0x11: return 0x00400000;
	case 0x14: case 0x15: case 0x16: case 0x17: return 0x0040018d;
	case 0x18: case 0x19: case 0x1a: case 0x1b: return 0x0040018f;
	case 0x1c: return 0x00400001;
	case 0x1d: return 0x00400000;
	case 0x1e: return 0x00400301;
	case 0x1f: return 0x00400201;
	case 0x20: return 0x00f00040;
	case 0x22: case 0x23: case 0x24: return 0x0020010b;
	default: return 0x00f00000;
	}
}

u32 sb700_hda_device::connections(u8 node, u32 start, bool length)
{
	u8 list[6]{};
	u32 count = 0;
	auto link = [&list, &count](u8 id) { list[count++] = id; };
	if (node >= 8 && node <= 0x0a)
		link(node == 8 ? 0x23 : node == 9 ? 0x22 : 0x24);
	else if (node == 0x0b || (node >= 0x22 && node <= 0x24))
	{
		// Only the populated input pins are sources here. 14h-17h
		// are output-only, and 1dh holds board configuration data.
		for (u8 id : { 0x18, 0x19, 0x1a, 0x1b, 0x1c })
			link(id);
		if (node != 0x0b)
			link(0x0b);
	}
	else if (node >= 0x0c && node <= 0x0f)
	{
		link(node - 0x0a);
		link(0x0b);
	}
	else if (node == 0x10)
		link(0x1f);
	else if (node >= 0x14 && node <= 0x1b)
	{
		for (u8 id : { 0x0c, 0x0d, 0x0e, 0x0f })
			link(id);
		if (node == 0x1b)
			link(0x25);
	}
	else if (node == 0x1e)
		link(6);
	if (length)
		return count;
	u32 result = 0;
	for (u32 i = 0; i < 4 && start + i < count; ++i)
		result |= u32(list[start + i]) << (8 * i);
	return result;
}

u32 sb700_hda_device::codec_verb(u32 request)
{
	const u8 node = BIT(request, 20, 7);
	const u16 verb = BIT(request, 8, 12);
	const u8 payload = request;
	if ((request >> 28) || node >= std::size(m_pin_config))
		return 0;
	// Four-bit verbs carry a 16-bit payload. Realtek node 20h is
	// the vendor processing widget. Coefficient effects remain TODO.
	if (node == 0x20)
	{
		switch (verb >> 8)
		{
		case 5: m_coef_index = u16(request); return 0;
		case 0xd: return m_coef_index;
		case 4:
			if (m_coef_index < std::size(m_coefficients))
				m_coefficients[m_coef_index] = u16(request);
			return 0;
		case 0xc: return m_coef_index < std::size(m_coefficients) ? m_coefficients[m_coef_index] : 0;
		}
	}
	const bool converter = node >= 2 && BIT(widget_caps(node), 20, 4) <= 1;
	if (converter && (verb >> 8) == 2)
	{
		m_stream->update();
		m_converter_format[node] = u16(request);
		return 0;
	}
	if (converter && (verb >> 8) == 0xa)
		return m_converter_format[node];
	if ((verb >> 8) == 3)
	{
		m_stream->update();
		for (u32 dir = 0; dir < 2; ++dir)
		{
			if (!BIT(request, 14 + dir))
				continue;
			const u32 index = dir ? 0 : BIT(request, 8, 4);
			for (u32 side = 0; side < 2; ++side)
			{
				if (BIT(request, 12 + side))
					m_amp[node * 64 + dir * 32 + 2 * index + side] = payload;
			}
		}
		return 0;
	}
	if ((verb >> 8) == 0xb)
		return m_amp[node * 64 + (BIT(request, 15) ? 32 : 2 * (payload & 15)) + BIT(request, 13)];
	switch (verb)
	{
	case 0xf00: // GetParameter
		if (node == 0)
		{
			switch (payload)
			{
			case 0: return 0x10ec0885;
			case 2: return 0x00100101;
			case 4: return 0x00010001;
			}
		}
		if (node == 1)
		{
			switch (payload)
			{
			case 4: return 0x00020024;
			case 5: return 1; // audio function group
			case 8: return 0x00010d0d; // independent PCM and input paths
			case 0x0a: return 0x00020060; // 16-bit, 44.1/48 kHz
			case 0x0b: return 1; // PCM
			case 0x0f: return 9; // D0 and D3
			case 0x11: return 0x40000002; // two GPIOs
			}
		}
		if (node < 2 || node > 0x25)
			return 0;
		switch (payload)
		{
		case 9: return widget_caps(node);
		case 0x0a: return converter ? 0x00020060 : 0;
		case 0x0b: return converter ? 1 : 0;
		case 0x0c:
			if (node >= 0x14 && node <= 0x17)
				return 0x14;
			if (node >= 0x18 && node <= 0x1b)
				return 0x373c;
			if (node == 0x1c || node == 0x1f)
				return 0x20;
			if (node == 0x1e)
				return 0x10;
			return 0;
		case 0x0d: // input amplifier
			if (node == 0x0b)
				return 0x80051f17;
			if (node >= 8 && node <= 0x0a)
				return 0x80051f0b;
			return BIT(widget_caps(node), 1) ? 0x80000000 : 0;
		case 0x0e: return connections(node, 0, true);
		case 0x12: // output amplifier
			if (node >= 0x0c && node <= 0x0f)
				return 0x00024040;
			return BIT(widget_caps(node), 2) ? 0x80000000 : 0;
		}
		break;
	case 0xf02: return connections(node, payload, false);
	case 0x701:
		m_stream->update();
		m_connection[node] = payload;
		if (node == 0x14)
			m_dac_tag = payload < 4 ? m_stream_channel[2 + payload] >> 4 : 0;
		break;
	case 0xf01: return m_connection[node];
	case 0x708: m_unsol[node] = payload; break;
	case 0xf08: return m_unsol[node];
	case 0xf09: return node == 0x14 ? 0x80000000 : 0; // cabinet on rear line out
	case 0x706:
		if (converter)
		{
			m_stream->update();
			m_stream_channel[node] = payload;
			if (m_connection[0x14] < 4 && node == 2 + m_connection[0x14])
				m_dac_tag = payload >> 4;
		}
		break;
	case 0xf06: return m_stream_channel[node];
	case 0x715: case 0x716: case 0x717:
		if (node == 1)
			m_gpio[verb - 0x715] = payload;
		break;
	case 0xf15: case 0xf16: case 0xf17: return node == 1 ? m_gpio[verb - 0xf15] : 0;
	case 0x720: case 0x721: case 0x722: case 0x723:
		if (node == 1)
		{
			const u32 shift = (verb & 3) * 8;
			m_subsystem = (m_subsystem & ~(0xffU << shift)) | (u32(payload) << shift);
		}
		break;
	case 0xf20: return node == 1 ? m_subsystem : 0;
	case 0x705: m_stream->update(); m_power[node] = payload & 0x0f; break;
	case 0xf05: return m_power[node] * 0x11;
	case 0x707: m_stream->update(); m_pin_control[node] = payload; break;
	case 0xf07: return m_pin_control[node];
	case 0x71c: case 0x71d: case 0x71e: case 0x71f:
		{
			const u32 shift = (verb & 3) * 8;
			m_pin_config[node] = (m_pin_config[node] & ~(0xffU << shift)) | (u32(payload) << shift);
		}
		break;
	case 0xf1c: return m_pin_config[node];
	}
	return 0;
}

void sb700_hda_device::map(address_map &map)
{
	map(0x00, 0x17f).rw(FUNC(sb700_hda_device::reg_r), FUNC(sb700_hda_device::reg_w));
	// Read-only user mapping of WALCLK and SDnLPIB, HDA 3.3.44-45.
	// The driver can map this page without exposing the DMA controls.
	map(0x2030, 0x2033).lr32([this] { return reg_r(0x30 / 4); }, "WALCLKA");
	for (u32 n = 0; n < 8; ++n)
		map(0x2084 + 0x20 * n, 0x2087 + 0x20 * n).lr32([this, n] { return reg_r(0x84 / 4 + 8 * n); }, "LPIBA");
}

u32 sb700_hda_device::reg_r(offs_t offset)
{
	// At the standard 24 MHz link clock one 48 kHz frame carries
	// 60 output and 29 input words after command and control bits.
	// HDAudBus reads these capabilities before releasing link reset.
	if (offset == 0x04 / 4)
		return 0x001d003c;
	// SDnFIFOS is read-only. Report the capacity separately from
	// SDnFMT, including immediately after format programming. Use a
	// fixed 128-byte FIFO pending a measurement on the SB700.
	if (offset >= 0x80 / 4 && (offset & 7) == 4)
		return (m_regs[offset] & 0xffff0000) | 128;
	if (!machine().side_effects_disabled() && (offset == 0x104 / 4 || offset == 0x100 / 4 || offset == 0x24 / 4))
		m_stream->update();
	if (offset == 0x30 / 4)
		return u32(machine().time().as_ticks(24'000'000));
	return m_regs[offset];
}

void sb700_hda_device::reg_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (offset == 0x08 / 4)
	{
		if ((data & mem_mask & 1) && !(m_regs[offset] & 1))
			m_regs[0x0c / 4] |= 0x10000; // codec 0 became ready
		if ((mem_mask & 1) && !(data & 1))
		{
			reset_link();
			return;
		}
		mem_mask &= 0x101;
		COMBINE_DATA(&m_regs[offset]);
		return;
	}
	if (!(m_regs[0x08 / 4] & 1))
		return;
	// All eight descriptors implement SRST and format readback. The
	// output DMA engine below currently services SD4 only.
	if (offset >= 0x80 / 4 && (offset & ~7U) != 0x100 / 4)
	{
		if (!(offset & 7))
		{
			mem_mask &= 0x00ff001d;
			COMBINE_DATA(&m_regs[offset]);
			if (m_regs[offset] & 1)
			{
				std::fill_n(&m_regs[offset], 8, 0);
				m_regs[offset] = 1;
			}
		}
		else if ((offset & 7) == 4)
		{
			mem_mask &= 0xffff0000;
			COMBINE_DATA(&m_regs[offset]);
		}
		return;
	}
	switch (offset * 4)
	{
	case 0x0c: // WAKEEN, STATESTS (write one to clear)
		m_regs[offset] &= ~(data & mem_mask & 0x7fff0000);
		mem_mask &= 0x7fff;
		COMBINE_DATA(&m_regs[offset]);
		break;
	case 0x20:
		COMBINE_DATA(&m_regs[offset]);
		update_irq();
		break;
	case 0x40: case 0x44: case 0x50: case 0x54: case 0x60:
	case 0x70: case 0x74:
		COMBINE_DATA(&m_regs[offset]);
		break;
	case 0x48: // CORBWP, CORBRP reset handshake
		if (mem_mask & 0x80000000U)
			m_regs[offset] = (m_regs[offset] & 0xff) | (data & 0x80000000U);
		mem_mask &= 0xff;
		COMBINE_DATA(&m_regs[offset]);
		process_commands();
		break;
	case 0x4c: case 0x5c: // DMA control and write-one-to-clear status
		m_regs[offset] &= ~(data & mem_mask & 0x0500);
		mem_mask &= 7;
		COMBINE_DATA(&m_regs[offset]);
		process_commands();
		update_irq();
		break;
	case 0x58: // RIRBWP, RINTCNT
		if (mem_mask & data & 0x8000)
		{
			m_regs[offset] &= ~0xffU;
			m_responses = 0;
		}
		mem_mask &= 0xff0000;
		COMBINE_DATA(&m_regs[offset]);
		break;
	case 0x100:
		{
			m_stream->update();
			u32 &ctl = m_regs[offset];
			ctl &= ~(mem_mask & data & 0x1c000000);
			mem_mask &= 0x00ff001f;
			COMBINE_DATA(&ctl);
			if (ctl & 1)
			{
				std::fill_n(&m_regs[offset], 8, 0);
				ctl = 1;
				m_bd_offset = m_bd_index = 0;
			}
			else if (ctl & 2)
				ctl |= 0x20000000; // FIFO ready
			else
				ctl &= ~0x20000000U;
			update_irq();
		}
		break;
	case 0x108: case 0x10c: case 0x110: case 0x118: case 0x11c:
		m_stream->update();
		if (offset == 0x110 / 4)
			mem_mask &= 0xffff0000;
		COMBINE_DATA(&m_regs[offset]);
		if (offset == 0x110 / 4)
			m_stream->set_sample_rate(BIT(m_regs[offset], 30) ? 44'100 : 48'000);
		break;
	case 0x68: // immediate command status
		m_regs[offset] &= ~(data & mem_mask & 2);
		if (mem_mask & data & 1)
		{
			const u32 request = m_regs[0x60 / 4];
			m_regs[0x64 / 4] = codec_verb(request);
			m_regs[offset] = (request >> 28) ? 0 : 2;
		}
		break;
	}
}
