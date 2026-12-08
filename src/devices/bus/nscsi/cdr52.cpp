// license:BSD-3-Clause
// copyright-holders: BlueRain
/**************************************************************************************************

NEC CDR-52 CD-ROM drive

Board markings (may be different revisions):
- "NEC MAIN PWD PWA-331 -A / 72933312 NEC-14T" (previous documentation)
- "NEC MAIN PWB PWA-3331-A / 72933313 NEC-14T" (photographs provided by Ethy1ene)

Components on the 72933313 board:
- IC108 NEC D78C10ABF MCU; X103 marked 12.0
- IC102 Sony CXD2500BQ DSP (CXD2500AQ on 72933312), X101 marked 16CKSS 9E
- IC103 Sony CXA1372Q
- IC111 NEC D6378GF CD-ROM decoder
- IC110 / IC112 Hyundai HY6264ALJ-10 (8K x 8 SRAM each)
- IC113 NHE Japan SLA7220F
- IC101 (markings unclear, possibly a CXA1610M RF amplifier)
- 4-bit DIP bank on top-right, near three audio connectors labeled VR102, VR103, VR104, a 8 pin
  CN102 connector and the SCSI connector;
- A two wire CNI04, near IC109 ROM socket at bottom-left

SCSI1, requires NECCDA.SYS in PC-98 land. Built-in option for PC-98GS/PC-9821/Ce/Ap2/An/XaC10W

The MCU accesses the board interface registers at 0x9000 and 0xa080.

TODO:
- Identify the interface logic and verify the register decoding against hardware.
- Complete D6378/SLA7220 register decoding and EDC/ECC error handling.
- Verify audio output controls and implement de-emphasis.
- Verify servo and DMA timing against hardware; complete auto sequencer/SENS.
- Complete decoder buffer flow control when the host stalls.
- Verify the SCSI reset wiring; diagnostic mode and accurate clocks.

**************************************************************************************************/

#include "emu.h"
#include "cdr52.h"

#include "speaker.h"

#include <cmath>
#include <numbers>

#define LOG_SERVO (1U << 1)
#define LOG_TRANSFER (1U << 2)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(NSCSI_CDR52, nscsi_cdr52_device, "cdr52", "NEC CDR-52 CD-ROM")

nscsi_cdr52_device::nscsi_cdr52_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, NSCSI_CDR52, tag, owner, clock)
	, nscsi_device_interface(mconfig, *this)
	, nscsi_slot_card_interface(mconfig, *this, DEVICE_SELF)
	, m_mcu(*this, "mcu")
	, m_image(*this, "image")
	, m_cdda(*this, "cdda")
{
}

void nscsi_cdr52_device::device_start()
{
	m_scsi_dma_timer = timer_alloc(FUNC(nscsi_cdr52_device::scsi_dma_next), this);
	m_decoder_ready_timer = timer_alloc(FUNC(nscsi_cdr52_device::decoder_ready), this);
	m_decoder_dma_timer = timer_alloc(FUNC(nscsi_cdr52_device::decoder_dma_complete), this);
	m_seek_timer = timer_alloc(FUNC(nscsi_cdr52_device::seek_complete), this);
	m_subcode_timer = timer_alloc(FUNC(nscsi_cdr52_device::subcode_tick), this);
	m_focus_timer = timer_alloc(FUNC(nscsi_cdr52_device::focus_tick), this);
	m_tray_timer = timer_alloc(FUNC(nscsi_cdr52_device::tray_complete), this);
	m_media_key_timer = timer_alloc(FUNC(nscsi_cdr52_device::media_key_tick), this);
	m_scsi_bus->ctrl_wait(m_scsi_refid, S_ALL, S_ALL);

	save_item(NAME(m_gate));
	save_item(NAME(m_host));
	save_item(NAME(m_data));
	save_item(NAME(m_select_data));
	save_item(NAME(m_ctrl));
	save_item(NAME(m_port_a));
	save_item(NAME(m_port_b));
	save_item(NAME(m_port_c));

	save_item(NAME(m_dsp_shift));
	save_item(NAME(m_dsp_bits));
	save_item(NAME(m_dsp_regs));

	save_item(NAME(m_tray_closed));
	save_item(NAME(m_image_sequence));
	save_item(NAME(m_media_change));
	save_item(NAME(m_media_key));
	save_item(NAME(m_focus));
	save_item(NAME(m_focus_ok));
	save_item(NAME(m_focus_zero));

	save_item(NAME(m_subq));
	save_item(NAME(m_subq_bit));
	save_item(NAME(m_subcode_frame));

	save_item(NAME(m_pickup_position));
	save_item(NAME(m_position_time));
	save_item(NAME(m_jump_tracks));
	save_item(NAME(m_seek_busy));
	save_item(NAME(m_manual_jump));
	save_item(NAME(m_tracking_phase));

	save_item(NAME(m_decoder_header));
	save_item(NAME(m_decoder_status));
	save_item(NAME(m_decoder_irq));
	save_item(NAME(m_decoder_lba));
	save_item(NAME(m_decoder_data));
	save_item(NAME(m_decoder_incoming));
	save_item(NAME(m_decoder_pending));
	save_item(NAME(m_dma_address));
	save_item(NAME(m_dma_count));
	save_item(NAME(m_dma_active));
	save_item(NAME(m_dma_req));
	save_item(NAME(m_dma_acknowledged));
	save_item(NAME(m_sector_buffer));
	save_item(NAME(m_decoder_valid));
	machine().save().register_postload(save_prepost_delegate(FUNC(nscsi_cdr52_device::update_audio), this));
}

void nscsi_cdr52_device::device_reset()
{
	m_cdda->stop_audio();
	m_mcu->set_input_line(INPUT_LINE_RESET, CLEAR_LINE);
	m_mcu->set_input_line(INPUT_LINE_NMI, CLEAR_LINE);

	std::fill(std::begin(m_gate), std::end(m_gate), 0);
	std::fill(std::begin(m_host), std::end(m_host), 0);
	m_gate[0x0b] = 0xff;
	m_data = 0;
	m_select_data = 0;
	m_ctrl = 0;
	m_port_a = m_port_b = m_port_c = 0;

	m_dsp_shift = 0;
	m_dsp_bits = 0;
	std::fill(std::begin(m_dsp_regs), std::end(m_dsp_regs), 0);
	update_audio_routing();

	m_tray_closed = true;
	m_image_sequence = m_image->sequence_counter();
	m_media_change = MEDIA_IDLE;
	m_media_key = false;
	m_focus = m_focus_ok = m_focus_zero = false;

	std::fill(std::begin(m_subq), std::end(m_subq), 0);
	m_subq_bit = 80;
	m_subcode_frame = 0;

	m_pickup_position = -4500;
	m_position_time = machine().time();
	m_jump_tracks = 0;
	m_seek_busy = m_manual_jump = m_tracking_phase = false;

	std::fill(std::begin(m_decoder_header), std::end(m_decoder_header), 0);
	m_decoder_status = 0x40;
	m_decoder_irq = 0;
	m_decoder_lba = -151;
	m_decoder_valid = false;
	m_dma_address = m_dma_count = 0;
	m_dma_active = m_dma_req = m_dma_acknowledged = false;
	std::fill(std::begin(m_decoder_pending), std::end(m_decoder_pending), 0);
	std::fill(std::begin(m_decoder_data), std::end(m_decoder_data), 0);
	std::fill(std::begin(m_decoder_incoming), std::end(m_decoder_incoming), 0);
	std::fill(std::begin(m_sector_buffer), std::end(m_sector_buffer), 0);

	m_focus_timer->adjust(attotime::never);
	m_scsi_dma_timer->adjust(attotime::never);
	m_decoder_dma_timer->adjust(attotime::never);
	m_decoder_ready_timer->adjust(attotime::never);
	m_seek_timer->adjust(attotime::never);
	m_subcode_timer->adjust(attotime::from_hz(75), 0, attotime::from_hz(75));
	m_tray_timer->adjust(attotime::never);
	m_media_key_timer->adjust(attotime::never);

	m_scsi_bus->data_w(m_scsi_refid, 0);
	m_scsi_bus->ctrl_w(m_scsi_refid, 0, S_ALL);
}

// Register assignments are inferred from the dumped firmware.
u8 nscsi_cdr52_device::gate_r(offs_t offset)
{
	if (offset == 3)
		return (m_decoder_status & 0x48) | m_decoder_irq;
	if (offset == 7)
		return m_decoder_valid ? (m_decoder_incoming[3] == 2 ? m_decoder_incoming[6] : 1) : 0;
	if (offset == 0x0a)
		return m_decoder_valid ? m_decoder_incoming[3] : 0;
	if (offset == 0x0f)
	{
		u32 const ctrl = m_scsi_bus->ctrl_r();
		return (m_gate[offset] & ~0x06) | ((ctrl & S_ATN) ? 0 : 0x02)
			| ((m_dma_active && m_dma_count) ? 0x04 : 0);
	}
	return m_gate[offset];
}

void nscsi_cdr52_device::gate_w(offs_t offset, u8 data)
{
	u8 const previous = m_gate[offset];
	m_gate[offset] = data;
	if (offset == 4 && BIT(data, 1) && !BIT(previous, 1))
		m_decoder_ready_timer->adjust(attotime::from_usec(10));
	if (offset == 0x03)
	{
		m_decoder_status &= ~m_decoder_irq;
		m_decoder_irq = 0;
		update_decoder_irq();
	}
	if (offset == 4 && BIT(data, 2))
	{
		m_decoder_status = 0x40;
		m_decoder_irq = 0;
		m_mcu->set_input_line(UPD7810_INTF2, CLEAR_LINE);
		m_decoder_lba = -151;
		m_decoder_valid = false;
		m_decoder_dma_timer->adjust(attotime::never);
		m_decoder_ready_timer->adjust(attotime::never);
	}
	if (offset == 0x0b || offset == 0x0f)
		update_scsi();
}

u8 nscsi_cdr52_device::host_r(offs_t offset)
{
	if (offset == 0x0b)
		return m_data;
	if (offset == 0x0c)
		return (m_host[offset] & ~0x30) | ((m_scsi_bus->ctrl_r() & S_ACK) ? 0 : 0x10)
			| ((m_dma_active && !m_dma_count) ? 0x20 : 0);
	return m_host[offset];
}

void nscsi_cdr52_device::host_w(offs_t offset, u8 data)
{
	m_host[offset] = data;
	if (offset == 0x0b || offset == 0x0c)
		update_scsi();
}

u8 nscsi_cdr52_device::port_c_r()
{
	// PC7 monitors the selected latch. PC5 receives the DSP/servo SENS output.
	// The query follows serial DATA without requiring XLAT.
	// Unknown SENS queries return high for now.
	bool sens = true;
	u8 const query = m_dsp_shift >> 24;
	switch (query >> 4)
	{
	case 0: sens = m_focus_zero; break; // CXA1372 FZC through SEIN
	case 2: sens = m_tracking_phase; break; // CXA1372 TZC
	case 4: sens = !m_seek_busy; break; // sequencer idle
	case 5: sens = m_focus_ok && m_tray_closed && m_image->exists(); break;
	case 0xa: sens = frame_sync(); break; // frame sync
	case 7: case 8: case 9: case 0xd: case 0xf: sens = false; break;
	}
	return (BIT(m_gate[0x0b], 0) ? 0x80 : 0) | (sens ? 0x20 : 0);
}

// The firmware drives the loading motor with PA6/PA7 and reads its two
// end stops through the multiplexed ADC5 input. Not sure about the travel time.
void nscsi_cdr52_device::port_a_w(u8 data)
{
	u8 const motor = data & 0xc0;
	if (motor != (m_port_a & 0xc0))
	{
		if (motor == 0x40 || motor == 0x80)
		{
			m_tray_timer->adjust(attotime::from_msec(200), motor == 0x40);
			if (motor == 0x80 && m_media_change == MEDIA_OPEN)
				m_media_change = MEDIA_WAIT_OPEN;
			else if (motor == 0x40 && m_media_change == MEDIA_CLOSE)
				m_media_change = MEDIA_WAIT_CLOSE;
		}
		else
			m_tray_timer->adjust(attotime::never);
		if (!motor && !m_tray_closed && m_media_change == MEDIA_WAIT_OPEN)
		{
			m_media_change = m_image->exists() ? MEDIA_CLOSE : MEDIA_IDLE;
			m_media_key = false;
			m_media_key_timer->adjust(attotime::from_msec(250));
		}
	}
	m_port_a = data;
}

u8 nscsi_cdr52_device::limit_r()
{
	return (BIT(m_gate[0x0f], 7) ? !m_tray_closed : m_tray_closed) ? 0xff : 0x00;
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::media_key_tick)
{
	// Release between attempts so a key ignored during PREVENT can work after ALLOW.
	m_media_key = (m_media_change == MEDIA_OPEN || m_media_change == MEDIA_CLOSE) && !m_media_key;
	// Give the firmware time to park the pickup before pressing again.
	if (m_media_change == MEDIA_OPEN || m_media_change == MEDIA_CLOSE)
		m_media_key_timer->adjust(m_media_key ? attotime::from_msec(250) : attotime::from_seconds(5));
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::tray_complete)
{
	m_tray_closed = bool(param);
	if (m_tray_closed && m_media_change == MEDIA_WAIT_CLOSE)
		m_media_change = MEDIA_IDLE;
	if (!m_tray_closed)
	{
		m_focus = m_focus_ok = m_focus_zero = false;
		m_focus_timer->adjust(attotime::never);
		m_cdda->stop_audio();
		// A firmware-requested eject removes the image. Keep a replacement image
		// mounted while the file manager's open/close cycle is in progress.
		if (m_media_change == MEDIA_IDLE && m_image->exists())
		{
			m_image->unload();
			m_image_sequence = m_image->sequence_counter();
		}
	}
}

// Approximate the optical response during the CXA1372 manual focus search.
// FOK rises before the focus-zero pulse falls; firmware then latches FOCUS ON.
TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::focus_tick)
{
	if (!m_tray_closed || !m_image->exists())
		return;
	if (param == 1)
	{
		m_focus_ok = m_focus_zero = true;
		m_focus_timer->adjust(attotime::from_msec(2), 2);
	}
	else
		m_focus_zero = false;
}

// The firmware appears to read SQSO through the MCU's RXD input.
// CXD2500 SQSO supplies the ten Q bytes, LSB first within each byte.
// The MCU uses its synchronous serial clock; the core samples RXD once per bit.
int nscsi_cdr52_device::subq_r()
{
	if (m_subq_bit >= 80 || !m_image->exists() || !m_tray_closed)
		return 1;
	unsigned const bit = m_subq_bit++;
	return BIT(m_subq[bit / 8], bit % 8);
}

bool nscsi_cdr52_device::frame_sync() const
{
	// Approximate RF lock in the spindle servo modes. PLL acquisition and loss
	// of tracking are not modeled yet.
	u8 const mode = (m_dsp_regs[0xe] >> 24) & 0x0f;
	return m_focus && !m_seek_busy && m_tray_closed && m_image->exists()
		&& (mode == 0x06 || mode == 0x0c || mode == 0x0e || mode == 0x0f);
}

// Approximate a constant-linear-velocity spiral with 1.6um pitch.
void nscsi_cdr52_device::update_position()
{
	double const elapsed = (machine().time() - m_position_time).as_double();
	m_position_time = machine().time();
	u8 const tracking = m_dsp_regs[2] >> 24;
	if (!m_seek_busy)
	{
		if ((tracking & 3) >= 2)
			m_pickup_position += ((tracking & 3) == 2 ? 3000 : -3000) * elapsed;
		else if (frame_sync() && (tracking & 0x0c) == 4)
			m_pickup_position += 75 * elapsed;
	}
	m_pickup_position = std::clamp(m_pickup_position, -4500.0,
		m_image->exists() ? double(m_image->get_track_start(0xaa)) + 4500 : 4500.0);
}

void nscsi_cdr52_device::track_jump(s32 tracks)
{
	m_jump_tracks = tracks;
	m_seek_busy = true;
	m_tracking_phase = tracks < 0;
	m_seek_timer->adjust(attotime::from_msec(2));
	update_audio();
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::seek_complete)
{
	update_position();
	// Convert crossed spiral turns to a change in sector address.
	constexpr double pitch = 1.6e-6;
	constexpr double sector_length = 1.2 / 75;
	constexpr double radius_squared = 0.025 * 0.025;
	double const radius = std::sqrt(radius_squared + m_pickup_position * sector_length * pitch / std::numbers::pi);
	double const moved = std::max(0.023, radius + m_jump_tracks * pitch);
	m_pickup_position = std::max(-4500.0, (moved * moved - radius_squared) * std::numbers::pi / (pitch * sector_length));
	m_tracking_phase = m_jump_tracks > 0;
	m_seek_busy = false;
	update_audio();
	LOGMASKED(LOG_SERVO, "JUMP %d position %.2f at %s\n", m_jump_tracks, m_pickup_position, machine().describe_context());
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::subcode_tick)
{
	update_position();
	if (m_image_sequence != m_image->sequence_counter())
	{
		m_image_sequence = m_image->sequence_counter();
		// Let the firmware reload the TOC and report the change. PREVENT may
		// delay the tray cycle until the host allows removal again.
		if (m_tray_closed)
			m_media_change = (m_port_a & 0xc0) == 0x80 ? MEDIA_WAIT_OPEN : MEDIA_OPEN;
		else if (m_image->exists())
			m_media_change = (m_port_a & 0xc0) == 0x40 ? MEDIA_WAIT_CLOSE : MEDIA_CLOSE;
		else
			m_media_change = MEDIA_IDLE;
		m_media_key = false;
		m_media_key_timer->adjust(attotime::zero);
		m_focus = m_focus_ok = m_focus_zero = false;
		m_focus_timer->adjust(attotime::never);
		m_decoder_dma_timer->adjust(attotime::never);
		m_decoder_status = 0x40;
		m_decoder_irq = 0;
		m_decoder_valid = false;
		m_decoder_lba = -151;
		m_subq_bit = 80;
		m_subcode_frame = 0;
	}
	update_audio();
	decoder_tick();
	if (!frame_sync())
		return;
	auto bcd = [](unsigned v) -> u8 { return ((v / 10) << 4) | (v % 10); };
	auto msf = [&bcd](u8 *out, unsigned frame)
	{
		out[0] = bcd(frame / (60 * 75));
		out[1] = bcd((frame / 75) % 60);
		out[2] = bcd(frame % 75);
	};
	std::fill(std::begin(m_subq), std::end(m_subq), 0);
	// Q belongs to the completed subcode block, one sector behind the optical
	// position. The decoder header can already belong to the following block.
	s32 const q_lba = std::floor(m_pickup_position) - 1;
	if (q_lba < -150)
	{
		unsigned const tracks = m_image->get_last_track();
		unsigned const entry = (m_subcode_frame / 3) % (tracks + 3);
		u8 const adr_control = m_image->get_adr_control(entry >= 3 ? entry - 3 : 0);
		m_subq[0] = (adr_control << 4) | (adr_control >> 4);
		m_subq[2] = entry < 3 ? 0xa0 + entry : bcd(entry - 2);
		msf(&m_subq[3], m_subcode_frame % (100 * 60 * 75));
		if (entry < 2)
			m_subq[7] = entry == 0 ? 1 : bcd(tracks);
		else
			msf(&m_subq[7], m_image->get_track_start(entry == 2 ? 0xaa : entry - 3) + 150);
	}
	else
	{
		s32 const lba = q_lba;
		bool const leadout = lba >= s32(m_image->get_track_start(0xaa));
		const auto &toc = m_image->get_toc();
		unsigned track = 0;
		// Sub-Q changes track at INDEX 00, while the image lookup changes at INDEX 01.
		while (track + 1 < toc.numtrks && lba >= s32(toc.tracks[track + 1].logframeofs) - s32(toc.tracks[track + 1].pregap))
			track++;
		u8 const adr_control = m_image->get_adr_control(track);
		m_subq[0] = (adr_control << 4) | (adr_control >> 4);
		m_subq[1] = leadout ? 0xaa : bcd(track + 1);
		s32 const relative = lba - s32(m_image->get_track_start(leadout ? 0xaa : track));
		m_subq[2] = relative < 0 ? 0 : leadout ? 1 : bcd(m_image->get_track_index(lba));
		msf(&m_subq[3], std::abs(relative));
		msf(&m_subq[7], lba + 150);
	}
	m_subq_bit = 0;
	m_subcode_frame++;
	m_mcu->pulse_input_line(UPD7810_INTF1, attotime::from_usec(1));
}

// Latch one decoder interrupt cause until the MCU acknowledges it. The firmware
// handles one cause per interrupt, so a later event must not replace or merge it.
void nscsi_cdr52_device::update_decoder_irq()
{
	if (m_decoder_irq)
		return;
	u8 const pending = m_decoder_status & 0x15;
	m_decoder_irq = BIT(pending, 0) ? 0x01 : BIT(pending, 4) ? 0x10 : (pending & 0x04);
	if (m_decoder_irq)
		m_mcu->pulse_input_line(UPD7810_INTF2, attotime::from_usec(1));
}

// The decoder exposes its most recently decoded header at the 0x8000 window.
u8 nscsi_cdr52_device::decoder_r(offs_t offset)
{
	return m_decoder_header[offset];
}

void nscsi_cdr52_device::decoder_tick()
{
	s32 const lba = std::floor(m_pickup_position);
	if (!BIT(m_gate[4], 1) || !frame_sync() || lba < -150 || lba >= s32(m_image->get_track_start(0xaa)) + 150 || lba == m_decoder_lba)
		return;
	auto bcd = [](unsigned v) -> u8 { return ((v / 10) << 4) | (v % 10); };
	u32 const frame = lba + 150;
	bool const padding = lba < 0 || lba >= m_image->get_track_start(0xaa);
	unsigned const track = lba < 0 ? 0 : padding ? m_image->get_last_track() - 1 : m_image->get_track(lba);
	int const type = m_image->get_track_type(track);
	u8 sector[2352] = {};
	sector[12] = bcd(frame / (60 * 75));
	sector[13] = bcd((frame / 75) % 60);
	sector[14] = bcd(frame % 75);
	sector[15] = type >= cdrom_file::CD_TRACK_MODE2 && type <= cdrom_file::CD_TRACK_MODE2_RAW ? 2 : 1;
	// Reconstruct unstored sectors around the program area for header acquisition.
	m_decoder_valid = type != cdrom_file::CD_TRACK_AUDIO;
	if (type == cdrom_file::CD_TRACK_MODE2_FORM1 || type == cdrom_file::CD_TRACK_MODE2_FORM2)
		sector[18] = sector[22] = type == cdrom_file::CD_TRACK_MODE2_FORM2 ? 0x28 : 0x08;
	if (!padding)
	{
		switch (type)
		{
		case cdrom_file::CD_TRACK_MODE1_RAW:
		case cdrom_file::CD_TRACK_MODE2_RAW:
			m_decoder_valid = m_image->read_data(lba, sector, type);
			break;
		case cdrom_file::CD_TRACK_MODE1:
		case cdrom_file::CD_TRACK_MODE2:
		case cdrom_file::CD_TRACK_MODE2_FORM_MIX:
			m_decoder_valid = m_image->read_data(lba, sector + 16, type);
			break;
		case cdrom_file::CD_TRACK_MODE2_FORM1:
		case cdrom_file::CD_TRACK_MODE2_FORM2:
			m_decoder_valid = m_image->read_data(lba, sector + 24, type);
			break;
		default:
			m_decoder_valid = false;
			break;
		}
	}
	if (!m_decoder_valid)
		return;
	// Format is available before the decoded address header. The completed
	// data block trails that header by another sector while waiting for DMA.
	std::copy(std::begin(m_decoder_data), std::end(m_decoder_data), m_decoder_pending);
	std::copy(std::begin(m_decoder_incoming), std::end(m_decoder_incoming), m_decoder_data);
	std::copy(sector + 12, std::end(sector), m_decoder_incoming);
	std::copy_n(m_decoder_data, 4, m_decoder_header);
	m_decoder_header[6] = 1; // TODO: EDC/ECC status
	m_decoder_lba = lba;
	m_decoder_status |= 0x0c;
	if (BIT(m_gate[4], 5))
		m_decoder_dma_timer->adjust(attotime::from_msec(1));
	update_decoder_irq();
	LOGMASKED(LOG_TRANSFER, "DECODE lba %d status %02x\n", lba, m_decoder_status);
}

// Enabling the decoder primes the buffer interface before the first sector.
// Not sure about the buffer handshake timing.
TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::decoder_ready)
{
	m_decoder_status |= 4;
	update_decoder_irq();
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::decoder_dma_complete)
{
	if (!m_decoder_valid)
		return;
	u16 const address = m_host[6] | (u16(m_host[7]) << 8);
	// 900A selects the header-inclusive buffer format used by the firmware's
	// raw and XA reads. Otherwise the decoder strips the four-byte header.
	bool const raw = bool(m_gate[0x0a] & 0x82);
	u16 const count = raw ? 2340 : m_decoder_pending[3] == 2 ? 2336 : 2048;
	for (unsigned i = 0; i < count; i++)
		m_sector_buffer[u16(address + i)] = m_decoder_pending[i + (raw ? 0 : 4)];
	u16 const next_address = address + count;
	m_host[6] = next_address;
	m_host[7] = next_address >> 8;
	m_decoder_status |= 0x10;
	update_decoder_irq();
	LOGMASKED(LOG_TRANSFER, "BUFFER at %04x\n", address);
}

void nscsi_cdr52_device::port_b_w(u8 data)
{
	if (BIT(m_port_b, 3) && !BIT(data, 3))
		dsp_latch();
	m_port_b = data;
}

void nscsi_cdr52_device::port_c_w(u8 data)
{
	if (!BIT(m_port_c, 4) && BIT(data, 4))
	{
		m_dsp_shift = (m_dsp_shift >> 1) | (u32(BIT(data, 6)) << 31);
		m_dsp_bits = std::min<unsigned>(32, m_dsp_bits + 1);
	}
	bool const mute_changed = BIT(m_port_c ^ data, 0);
	m_port_c = data;
	if (mute_changed)
		update_audio_routing();
}

void nscsi_cdr52_device::dsp_latch()
{
	if (m_dsp_bits >= 8)
	{
		u8 const command = m_dsp_shift >> 24;
		update_position();
		// Keep the newest command byte in bits 31:24, followed by earlier DATA.
		u32 const previous = m_dsp_regs[command >> 4];
		m_dsp_regs[command >> 4] = m_dsp_shift;
		if (((command >> 4) == 9 && ((previous ^ m_dsp_shift) & 0x00c0'0000))
			|| ((command >> 4) == 0xa && ((previous ^ m_dsp_shift) & 0x03c0'0000)))
			update_audio_routing();
		LOGMASKED(LOG_SERVO, "DSP %08x at %s\n", m_dsp_shift, machine().describe_context());
		// TODO: factor out the DSP once the remaining serial commands are modeled.
		if ((command >> 4) == 0)
		{
			m_focus_timer->adjust(attotime::never);
			if (BIT(command, 1)) // focus search, with the servo loop open
			{
				m_focus = m_focus_ok = m_focus_zero = false;
				if (BIT(command, 0))
					m_focus_timer->adjust(attotime::from_msec(20), 1);
			}
			else
			{
				m_focus = BIT(command, 3) && m_focus_ok && m_tray_closed && m_image->exists();
				m_focus_ok = m_focus;
				m_focus_zero = false;
			}
		}
		if (command >= 0x48 && command <= 0x4f)
		{
			unsigned const count = command < 0x4a ? 1 : command < 0x4c ? 10 :
				((m_dsp_regs[7] >> 12) & 0xffff) * (command < 0x4e ? 2 : 1);
			track_jump(BIT(command, 0) ? -s32(count) : s32(count));
		}
		else if ((command & 0xf0) == 0x20)
		{
			if ((command & 0x0c) >= 8)
			{
				if (!m_manual_jump)
					track_jump(BIT(command, 2) ? -1 : 1);
				m_manual_jump = true;
			}
			else
				m_manual_jump = false;
		}

	}
	m_dsp_bits = 0;
	update_audio();
}

void nscsi_cdr52_device::update_audio()
{
	s32 const lba = std::floor(m_pickup_position);
	bool const playing = !(m_ctrl & S_RST) && m_media_change == MEDIA_IDLE && frame_sync()
		&& (m_dsp_regs[2] & 0x0e00'0000) == 0x0400'0000
		&& !BIT(m_dsp_regs[8], 27) && lba >= 0 && lba < s32(m_image->get_track_start(0xaa))
		&& m_image->get_track_type(m_image->get_track(lba)) == cdrom_file::CD_TRACK_AUDIO;
	if (!playing)
	{
		if (m_cdda->audio_active())
			m_cdda->stop_audio();
		return;
	}

	if (!m_cdda->audio_active() || std::abs(s32(m_cdda->get_audio_lba()) - lba) > 1)
		m_cdda->start_audio(lba, m_image->get_track_start(0xaa) - lba);
}

void nscsi_cdr52_device::update_audio_routing()
{
	// PC0 mutes the analogue output during pause and seeking.
	// CXD2500 registers A and 9 control mute, attenuation and bilingual output.
	bool const main = BIT(m_dsp_regs[9], 23);
	bool const sub = BIT(m_dsp_regs[9], 22);
	bool const muted = BIT(m_port_c, 0) || BIT(m_dsp_regs[0xa], 25) || (main && sub)
		|| (BIT(m_dsp_regs[0xa], 23) && !BIT(m_dsp_regs[0xa], 22));
	float const gain = muted ? 0.0f : BIT(m_dsp_regs[0xa], 24) ? 0.2511886f : 1.0f;
	auto *const speaker = subdevice<speaker_device>("speaker");
	m_cdda->set_route_gain(0, speaker, 0, !sub ? gain : 0.0f);
	m_cdda->set_route_gain(0, speaker, 1, main && !sub ? gain : 0.0f);
	m_cdda->set_route_gain(1, speaker, 0, sub && !main ? gain : 0.0f);
	m_cdda->set_route_gain(1, speaker, 1, !main ? gain : 0.0f);
}

TIMER_CALLBACK_MEMBER(nscsi_cdr52_device::scsi_dma_next)
{
	if (m_dma_active && m_dma_count && !(m_scsi_bus->ctrl_r() & S_ACK))
	{
		m_dma_req = true;
		update_scsi();
	}
}

void nscsi_cdr52_device::update_scsi()
{
	if (m_ctrl & S_RST)
		return;
	u8 const outputs = m_gate[0x0b];
	u32 ctrl = (BIT(outputs, 0) ? 0 : S_BSY)
		| (BIT(outputs, 3) ? 0 : S_MSG)
		| (BIT(outputs, 5) ? 0 : S_CTL)
		| (BIT(outputs, 7) ? 0 : S_INP);
	bool const dma_mode = !BIT(m_gate[0x0f], 3)
		&& (ctrl & S_PHASE_MASK) == S_INP && (m_host[0x0c] & 0xc0) == 0x40;
	if (!dma_mode)
	{
		m_dma_active = m_dma_req = m_dma_acknowledged = false;
		m_scsi_dma_timer->adjust(attotime::never);
	}
	else if (!m_dma_active && (m_host[2] || m_host[3]))
	{
		m_dma_address = m_host[0] | (u16(m_host[1]) << 8);
		m_dma_count = m_host[2] | (u16(m_host[3]) << 8);
		m_dma_active = true;
		LOGMASKED(LOG_TRANSFER, "SCSI DMA START %04x %04x ack %d\n", m_dma_address, m_dma_count, bool(m_scsi_bus->ctrl_r() & S_ACK));
		m_dma_req = !(m_scsi_bus->ctrl_r() & S_ACK);
	}
	if (m_dma_active ? m_dma_req : BIT(m_host[0x0c], 6))
		ctrl |= S_REQ;
	m_scsi_bus->data_w(m_scsi_refid, m_dma_active && m_dma_count ? m_sector_buffer[m_dma_address]
		: BIT(m_host[0x0c], 7) ? m_host[0x0b] : 0);
	m_scsi_bus->ctrl_w(m_scsi_refid, ctrl, S_BSY | S_PHASE_MASK | S_REQ);
}

void nscsi_cdr52_device::scsi_ctrl_changed()
{
	u32 const ctrl = m_scsi_bus->ctrl_r();
	u32 const previous = m_ctrl;
	m_ctrl = ctrl;
	if (ctrl & S_RST)
	{
		if (!(previous & S_RST))
		{
			m_cdda->stop_audio();
			std::fill(std::begin(m_host), std::end(m_host), 0);
			m_gate[4] = m_gate[0x11] = 0;
			m_gate[0x0b] = 0xff;
			m_gate[0x0f] |= 8;
			m_data = m_select_data = 0;
			m_dma_address = m_dma_count = 0;
			m_dma_active = m_dma_req = m_dma_acknowledged = false;
			m_scsi_dma_timer->adjust(attotime::never);
			m_decoder_status = 0x40;
			m_decoder_irq = 0;
			m_decoder_lba = -151;
			m_decoder_valid = false;
			m_decoder_ready_timer->adjust(attotime::never);
			m_decoder_dma_timer->adjust(attotime::never);
			m_mcu->set_input_line(INPUT_LINE_NMI, CLEAR_LINE);
			m_mcu->set_input_line(UPD7810_INTF1, CLEAR_LINE);
			m_mcu->set_input_line(UPD7810_INTF2, CLEAR_LINE);
			// The firmware has no separate bus-reset handler. RST appears to reset the MCU.
			m_mcu->set_input_line(INPUT_LINE_RESET, ASSERT_LINE);
		}
		m_scsi_bus->data_w(m_scsi_refid, 0);
		m_scsi_bus->ctrl_w(m_scsi_refid, 0, S_ALL);
		return;
	}
	if (previous & S_RST)
	{
		m_mcu->set_input_line(INPUT_LINE_RESET, CLEAR_LINE);
		return;
	}
	if (m_dma_active && m_dma_count)
	{
		if ((ctrl & S_ACK) && !(previous & S_ACK) && m_dma_req)
		{
			m_dma_req = false;
			m_dma_acknowledged = true;
			update_scsi();
		}
		else if (!(ctrl & S_ACK) && (previous & S_ACK) && m_dma_acknowledged)
		{
			m_dma_acknowledged = false;
			m_dma_address++;
			m_dma_count--;
			if (!m_dma_count)
				LOGMASKED(LOG_TRANSFER, "SCSI DMA END\n");
			m_host[0] = m_dma_address;
			m_host[1] = m_dma_address >> 8;
			m_host[2] = m_dma_count;
			m_host[3] = m_dma_count >> 8;
			m_scsi_dma_timer->adjust(attotime::from_nsec(500));
			update_scsi();
		}
		else if (!(ctrl & S_ACK) && (previous & S_ACK) && !m_dma_req)
			m_scsi_dma_timer->adjust(attotime::from_nsec(500));
	}
	else if ((ctrl & S_ACK) && !(previous & S_ACK) && (ctrl & S_REQ) && !(ctrl & S_INP))
		m_data = m_scsi_bus->data_r();
	if ((ctrl & (S_SEL | S_BSY | S_INP)) == S_SEL && (m_scsi_bus->data_r() & (1U << m_scsi_id)))
	{
		m_select_data = m_scsi_bus->data_r();
		m_gate[0x0b] &= ~0x01;
		m_scsi_bus->ctrl_w(m_scsi_refid, S_BSY, S_BSY);
		m_mcu->set_input_line(INPUT_LINE_NMI, ASSERT_LINE);
	}
	else if (!(ctrl & S_SEL))
		m_mcu->set_input_line(INPUT_LINE_NMI, CLEAR_LINE);
}

void nscsi_cdr52_device::mem_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("rom", 0);
	map(0x8000, 0x8007).r(FUNC(nscsi_cdr52_device::decoder_r));
	map(0x8008, 0x87ff).ram();
	map(0x9000, 0x9011).rw(FUNC(nscsi_cdr52_device::gate_r), FUNC(nscsi_cdr52_device::gate_w));
	map(0xa000, 0xa000).lr8(NAME([this]() { return m_select_data; }));
	map(0xa080, 0xa08c).rw(FUNC(nscsi_cdr52_device::host_r), FUNC(nscsi_cdr52_device::host_w));
	map(0xc000, 0xffff).ram();
}

void nscsi_cdr52_device::device_add_mconfig(machine_config &config)
{
	UPD78C10(config, m_mcu, 12_MHz_XTAL);
	m_mcu->set_addrmap(AS_PROGRAM, &nscsi_cdr52_device::mem_map);

	m_mcu->pc_in_cb().set(FUNC(nscsi_cdr52_device::port_c_r));
	// PA2 = FOK. PA4 selects the decoder error path; PA5 is held at transfer-ready.
	m_mcu->pa_in_cb().set([this]() { return (m_focus_ok && m_tray_closed && m_image->exists() ? 0x04 : 0x00)
		| (m_media_change == MEDIA_OPEN ? 0x10 : 0x00) | 0x20; });
	m_mcu->pb_in_cb().set([this]()
	{
		// PB6 = Q CRC valid; PB7 = inner pickup limit.
		// The home position and switch threshold are guesses for now.
		return (m_pickup_position <= -4490 ? 0x80 : 0) | ((m_focus && m_tray_closed && m_image->exists() && m_subcode_frame) ? 0x40 : 0);
	});
	m_mcu->pa_out_cb().set(FUNC(nscsi_cdr52_device::port_a_w));
	m_mcu->pb_out_cb().set(FUNC(nscsi_cdr52_device::port_b_w));
	m_mcu->pc_out_cb().set(FUNC(nscsi_cdr52_device::port_c_w));
	m_mcu->rxd_func().set(FUNC(nscsi_cdr52_device::subq_r));
	// The eject key shares ADC4 with the front-panel keys selected by 900F bit 7.
	m_mcu->an4_func().set([this]() { return (m_media_key && (m_media_change == MEDIA_OPEN || m_media_change == MEDIA_CLOSE) && BIT(m_gate[0x0f], 7)) ? 0xff : 0x00; });
	m_mcu->an5_func().set(FUNC(nscsi_cdr52_device::limit_r));
	// The reset routine reads the active-low SCSI ID straps through ADC channels 0-3.
	m_mcu->an0_func().set([this]() { return BIT(m_scsi_id, 0) ? 0x00 : 0xff; });
	m_mcu->an1_func().set([this]() { return BIT(m_scsi_id, 1) ? 0x00 : 0xff; });
	m_mcu->an2_func().set([this]() { return BIT(m_scsi_id, 2) ? 0x00 : 0xff; });
	m_mcu->an3_func().set_constant(0xff);

	CDROM(config, m_image).set_interface("cdrom");
	CDDA(config, m_cdda).set_cdrom_tag(m_image);
	auto &speaker(SPEAKER(config, "speaker", 2).front());
	m_cdda->add_route(0, speaker, 1.0, 0);
	m_cdda->add_route(0, speaker, 0.0, 1);
	m_cdda->add_route(1, speaker, 0.0, 0);
	m_cdda->add_route(1, speaker, 1.0, 1);
}

ROM_START(cdr52)
	ROM_REGION(0x8000, "rom", 0)
	ROM_LOAD("nec_cdr_52.ic109", 0x0000, 0x8000, CRC(fe7a4358) SHA1(25764425c203074c8bbb9b38ad95201f85ffed04))
ROM_END

const tiny_rom_entry *nscsi_cdr52_device::device_rom_region() const
{
	return ROM_NAME(cdr52);
}

