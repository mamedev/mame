// license:BSD-3-Clause
// copyright-holders: BlueRain

#ifndef MAME_BUS_NSCSI_CDR52_H
#define MAME_BUS_NSCSI_CDR52_H

#pragma once

#include "machine/nscsi_bus.h"
#include "cpu/upd7810/upd7810.h"
#include "imagedev/cdromimg.h"
#include "sound/cdda.h"

class nscsi_cdr52_device : public device_t, public nscsi_device_interface, public nscsi_slot_card_interface
{
public:
	nscsi_cdr52_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	static constexpr feature_type imperfect_features() { return feature::DISK; }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void scsi_ctrl_changed() override;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual const tiny_rom_entry *device_rom_region() const override ATTR_COLD;

private:
	enum : u8 { MEDIA_IDLE, MEDIA_OPEN, MEDIA_WAIT_OPEN, MEDIA_CLOSE, MEDIA_WAIT_CLOSE };

	void mem_map(address_map &map) ATTR_COLD;

	u8 gate_r(offs_t offset);
	void gate_w(offs_t offset, u8 data);
	u8 host_r(offs_t offset);
	void host_w(offs_t offset, u8 data);
	u8 port_c_r();
	void port_a_w(u8 data);
	void port_b_w(u8 data);
	void port_c_w(u8 data);
	u8 limit_r();
	TIMER_CALLBACK_MEMBER(media_key_tick);
	TIMER_CALLBACK_MEMBER(tray_complete);
	TIMER_CALLBACK_MEMBER(focus_tick);
	TIMER_CALLBACK_MEMBER(subcode_tick);
	TIMER_CALLBACK_MEMBER(seek_complete);
	TIMER_CALLBACK_MEMBER(decoder_dma_complete);
	TIMER_CALLBACK_MEMBER(decoder_ready);
	TIMER_CALLBACK_MEMBER(scsi_dma_next);
	void update_position();
	void update_audio();
	void update_audio_routing();
	void track_jump(s32 tracks);
	void decoder_tick();
	void update_decoder_irq();
	u8 decoder_r(offs_t offset);
	int subq_r();
	bool frame_sync() const;
	void dsp_latch();
	void update_scsi();

	required_device<upd78c10_device> m_mcu;
	required_device<cdrom_image_device> m_image;
	required_device<cdda_device> m_cdda;
	emu_timer *m_tray_timer = nullptr;
	emu_timer *m_media_key_timer = nullptr;
	emu_timer *m_focus_timer = nullptr;
	emu_timer *m_subcode_timer = nullptr;
	emu_timer *m_seek_timer = nullptr;
	emu_timer *m_decoder_dma_timer = nullptr;
	emu_timer *m_decoder_ready_timer = nullptr;
	emu_timer *m_scsi_dma_timer = nullptr;
	u8 m_port_a = 0;
	u8 m_port_b = 0;
	u8 m_port_c = 0;
	u32 m_dsp_shift = 0;
	u8 m_dsp_bits = 0;
	u32 m_dsp_regs[16] = {};
	bool m_tray_closed = true;
	u32 m_image_sequence = 0;
	u8 m_media_change = MEDIA_IDLE;
	bool m_media_key = false;
	bool m_focus = false;
	bool m_focus_ok = false;
	bool m_focus_zero = false;
	u8 m_subq[10] = {};
	u8 m_subq_bit = 80;
	u32 m_subcode_frame = 0;
	double m_pickup_position = -4500;
	attotime m_position_time;
	s32 m_jump_tracks = 0;
	bool m_seek_busy = false;
	bool m_manual_jump = false;
	bool m_tracking_phase = false;
	u8 m_decoder_header[8] = {};
	u8 m_decoder_status = 0x40;
	u8 m_decoder_irq = 0;
	s32 m_decoder_lba = -151;
	u8 m_decoder_data[2340] = {};
	u8 m_decoder_incoming[2340] = {};
	u8 m_decoder_pending[2340] = {};
	u16 m_dma_address = 0;
	u16 m_dma_count = 0;
	bool m_dma_active = false;
	bool m_dma_req = false;
	bool m_dma_acknowledged = false;
	u8 m_sector_buffer[0x10000] = {};
	bool m_decoder_valid = false;

	u8 m_gate[0x12] = {};
	u8 m_host[0x0d] = {};
	u8 m_data = 0;
	u8 m_select_data = 0;
	u32 m_ctrl = 0;
};

DECLARE_DEVICE_TYPE(NSCSI_CDR52, nscsi_cdr52_device)

#endif // MAME_BUS_NSCSI_CDR52_H
