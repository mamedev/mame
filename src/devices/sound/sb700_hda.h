// license:BSD-3-Clause
// copyright-holders:
// AMD SB700 HD Audio controller and Realtek ALC889A codec
// Only the features needed by Deathsmiles II have been implemented.

#ifndef MAME_SOUND_SB700_HDA_H
#define MAME_SOUND_SB700_HDA_H

#pragma once

#include "machine/pci.h"

#include <utility>

class sb700_hda_device : public pci_device, public device_sound_interface
{
public:
	static constexpr feature_type imperfect_features() { return feature::SOUND; }

	sb700_hda_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	template <typename T> void set_ram(T &&tag, int space, u32 end)
	{
		m_ram.set_tag(std::forward<T>(tag), space);
		m_ram_end = end;
	}
	auto irq() { return m_irq.bind(); }

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	required_address_space m_ram;
	u32 m_ram_end;
	devcb_write_line m_irq;
	bool m_irq_state;
	sound_stream *m_stream;
	u32 m_bd_offset;
	u8 m_bd_index;
	u8 m_dac_tag;
	u8 m_responses;
	u32 m_regs[0x180 / 4];
	u32 m_pin_config[0x40];
	u32 m_subsystem;
	u8 m_gpio[3];
	u16 m_coef_index;
	u16 m_coefficients[256];
	u16 m_converter_format[0x40];
	u8 m_stream_channel[0x40];
	u8 m_connection[0x40];
	u8 m_unsol[0x40];
	u8 m_amp[0x40 * 64];
	u8 m_pin_control[0x40];
	u8 m_power[0x40];

	void reset_link();
	// The SB700 can bus master into system RAM. Restrict descriptor and
	// buffer accesses to installed DRAM, excluding the legacy MMIO hole.
	bool in_ram(u64 address, u32 bytes) const;

	u64 dma_base(u32 offset) const;

	void update_irq();

	void process_commands();

	// The rear green jack can select any of the four analog stereo
	// mixers. Each mixer has a mute on its DAC input and an output gain
	// with 0.75 dB steps and a zero-dB offset of 64 (GetParameter 12h).
	float line_out_gain(u8 tag, u16 format, u32 channel) const;

	// Realtek ALC885-family widget graph. The front path is DAC 02h,
	// mixer 0ch, line-out 14h. The auxiliary paths describe the other
	// jacks and converters, but only front stereo is rendered so far.
	static u32 widget_caps(u8 node);

	// Short form connection lists. A read starting at any input index
	// returns up to four successive NIDs, least significant byte first.
	static u32 connections(u8 node, u32 start, bool length);

	u32 codec_verb(u32 request);

	void map(address_map &map) ATTR_COLD;
	u32 reg_r(offs_t offset);
	void reg_w(offs_t offset, u32 data, u32 mem_mask);
};

DECLARE_DEVICE_TYPE(SB700_HDA, sb700_hda_device)

#endif // MAME_SOUND_SB700_HDA_H
