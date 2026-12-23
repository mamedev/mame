// license:BSD-3-Clause
// copyright-holders:R. Belmont
/***************************************************************************

    awacs_macrisc.cpp

    AWACS/Screamer 16-bit audio I/O for "MacRisc" architecture Macs (PCI-based)

    AWACS and Screamer are audio CODECs that comply with a specification.
    Data transfer to and from them is done in terms of serial frames.

    Screamer is back-compatible with AWACS but supports more mixer inputs and
    better power management.

***************************************************************************/

#include "emu.h"
#include "awacs_macrisc.h"

#define LOG_REGISTERS (1U << 1)

#define VERBOSE (0)
#include "logmacro.h"

constexpr u16 REGISTER_1_MUTE = 0x100;

constexpr u32 STATUS_CODEC_READY = 1 << 22;     // subframe bit 21
constexpr u32 STATUS_REVISION_SHIFT = 12;       // subframe bits 28-31
constexpr u32 STATUS_MFG_SHIFT = 8;             // subframe bits 52-55

constexpr u32 MFG_CRYSTAL_SEMI = 1;             // 2 would be National Semiconductor
constexpr u32 REVISION_AWACS = 2;
constexpr u32 REVISION_SCREAMER = 3;

constexpr u16 REGISTER_6_DOZE = 1 << 0;
constexpr u16 REGISTER_6_IDLE = 1 << 1;

constexpr u16 REGISTER_7_READBACK = 1 << 0;
constexpr u16 REGISTER_7_ADDRESS_SHIFT = 1;
constexpr u32 STATUS_READBACK_SHIFT = 4;

// device type definition
DEFINE_DEVICE_TYPE(AWACS_MACRISC, awacs_macrisc_device, "awacsmr", "AWACS MacRisc audio I/O")
DEFINE_DEVICE_TYPE(SCREAMER, screamer_device, "screamer", "Screamer audio I/O")

//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  awacs_macrisc_device - constructor
//-------------------------------------------------

awacs_macrisc_device::awacs_macrisc_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, type, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_output_cb(*this, 0)
	, m_input_cb(*this)
	, m_stream(nullptr)
	, m_registers{}
{
}

awacs_macrisc_device::awacs_macrisc_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: awacs_macrisc_device(mconfig, AWACS_MACRISC, tag, owner, clock)
 {
 }

 screamer_device::screamer_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	 : awacs_macrisc_device(mconfig, SCREAMER, tag, owner, clock)
 {
 }

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void awacs_macrisc_device::device_start()
{
	// create the stream
	m_stream = stream_alloc(0, 2, clock()/1024, STREAM_SYNCHRONOUS);

	save_item(NAME(m_phase));
	save_item(NAME(m_active));
	save_item(NAME(m_registers));
	save_item(NAME(m_snd_control));
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void awacs_macrisc_device::device_reset()
{
	m_phase = 0;
	m_active = ACTIVE_OUT | ACTIVE_IN;
	m_registers[1] = REGISTER_1_MUTE;
	m_snd_control = 0;
	m_stream->set_sample_rate(clock() / 1024);
}

void screamer_device::device_reset()
{
	awacs_macrisc_device::device_reset();

	m_registers[6] = REGISTER_6_IDLE;
	m_active = ACTIVE_IN;
}

//-------------------------------------------------
//  sound_stream_update - handle update requests for
//  our sound stream
//-------------------------------------------------

void awacs_macrisc_device::sound_stream_update(sound_stream &stream)
{
	// if we're active and not muted
	if ((m_active & ACTIVE_OUT) && !(m_registers[1] & REGISTER_1_MUTE))
	{
		const s16 atten_L = 0xf - ((m_registers[2] >> 6) & 0xf);
		const s16 atten_R = 0xf - (m_registers[2] & 0xf);

		const u32 data = swapendian_int32(m_output_cb(m_phase));
		const s16 l_raw = (s16)(data >> 16);
		const s16 r_raw = (s16)(data & 0xffff);

		const s32 left = ((s32)l_raw * atten_L) >> 4;
		const s32 right = ((s32)r_raw * atten_R) >> 4;
		stream.put_int(0, 0, left, 32768);
		stream.put_int(1, 0, right, 32768);
	}
	else
	{
		stream.put_int(0, 0, 0, 32768);
		stream.put_int(1, 0, 0, 32768);
	}

	if (m_active & ACTIVE_IN)
	{
		m_input_cb(m_phase, 0);
	}

	m_phase = (m_phase + 1) & 0xfff;
}

uint32_t awacs_macrisc_device::read_macrisc(offs_t offset)
{
	LOGMASKED(LOG_REGISTERS, "read AWACS @ %x\n", offset);
	switch (offset)
	{
		case 0:     // Audio Control
			return m_snd_control;

		case 4:     // Audio CODEC Control
			return 0;

		case 8:     // Audio CODEC Status
			return STATUS_CODEC_READY | (MFG_CRYSTAL_SEMI << STATUS_MFG_SHIFT) | (REVISION_AWACS << STATUS_REVISION_SHIFT);
	}

	return 0;
}

void awacs_macrisc_device::write_macrisc(offs_t offset, uint32_t data)
{
	static const int rates[8] = { 512, 768, 1024, 1280, 1536, 2048, 2560, 3072 };

	LOGMASKED(LOG_REGISTERS, "%s: %08x @ %x\n", tag(), data, offset*4);
	switch (offset)
	{
		case 0: // Audio Control
			m_snd_control = data;
			m_stream->set_sample_rate(clock() / rates[(data >> 8) & 7]);
			LOG("%s: sample rate to %d Hz\n", tag(), clock() / rates[(data >> 8) & 7]);
			m_registers[1] = 0;
			break;

		case 4: // Audio CODEC Control
			{
				int subframe = (data >> 22) & 0x3;
				int codec_addr = (data >> 12) & 0x7;
				int codec_data = (data & 0xfff);

				LOGMASKED(LOG_REGISTERS, "%s: CODEC control: %x to addr %x (subframe %d)\n", tag(), codec_data, codec_addr, subframe);

				m_registers[codec_addr] = codec_data;
			}
			break;

		case 8: // Audio CODEC Status
			break;

		case 12: // Byte swap
			break;
	}
}

// Screamer
uint32_t screamer_device::read_macrisc(offs_t offset)
{
	switch (offset)
	{
		case 0: // Audio Control
				return m_snd_control;

		case 4: // Audio CODEC Control
				return 0;

		case 8: // Audio CODEC Status
				if (m_registers[7] & REGISTER_7_READBACK)
				{
					return STATUS_CODEC_READY | (m_registers[(m_registers[7] >> REGISTER_7_ADDRESS_SHIFT) & 7] << STATUS_READBACK_SHIFT);
				}
				return STATUS_CODEC_READY | (MFG_CRYSTAL_SEMI << STATUS_MFG_SHIFT) | (REVISION_SCREAMER << STATUS_REVISION_SHIFT);
	}

	return 0;
}

void screamer_device::write_macrisc(offs_t offset, uint32_t data)
{
	awacs_macrisc_device::write_macrisc(offset, data);

	const bool idle = (m_registers[6] & REGISTER_6_IDLE);
	const bool doze = (m_registers[6] & REGISTER_6_DOZE);
	const bool run = (idle == doze);

	if (run)
	{
		m_active |= ACTIVE_OUT;
	}
	else
	{
		m_active &= ~ACTIVE_OUT;
	}
	LOG("%s: Playback %s reg 6 %x)\n", tag(), run ? "on" : "off", m_registers[6]);
}
