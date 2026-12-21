// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi
/* IGS 028 */

// this seems to be very similar to the igs022 - encrypted DMA + some other ops with shared RAM
// the DMA operations are the same as the IGS022 ones with different mode numbers, so it's
// probably a revision of it
// used by
// Oriental Legend Super / Special

/*
 Deduced from the Oriental Legend Special ver. 100 program and from a dump of the shared RAM of that PCB:
 - at startup the device fills 0x1000-0x2573 (see device_reset) and writes 0xb315 to 0x3064; the game
   waits for both before sending commands
 - the game writes the command number to 0x3026, executes it through the IGS025, waits for completion and
   then overwrites 0x3026 with a random value (0x49, 0x38, 0x66, 0x58 or 0x30), so the value found there
   is not always a command
 - commands and their parameters, as sent by the game:
   03 (long 0x3032), 09, 11 (word 0x3028), 12 (DMA), 17 (result long 0x302c), 18, 22 (0x3084, 0x30a2),
   36, 39, 43, 48 (long 0x300a), 50 (0x3096, 0x309e), 51, 59 (result long 0x3060), 61, 64, 73
   Only 11, 12, 22, 36, 51, 64 and 73 are sent by the game, 22 and 36 rarely.

 TODO:
 - commands 11, 22, 36, 51, 73 are not emulated (and logged), 64 is incomplete
 - DMA modes 3, 4 and 7 are not emulated
 - the error flag (see pgmprot_igs025_igs028.cpp) is not emulated
 - the internal ROM isn't dumped: a decap / dump is needed for a complete emulation
*/


#include "emu.h"
#include "igs028.h"

#include "multibyte.h"


igs028_device::igs028_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, IGS028, tag, owner, clock)
	, m_sharedprotram(*this, "sharedprotram")
	, m_rom(*this, DEVICE_SELF)
{
}

void igs028_device::device_start()
{
	if (!m_sharedprotram)
		fatalerror("%s: IGS028 sharedprotram was not set!\n", machine().describe_context());
}

void igs028_device::device_reset()
{
	// At startup the device copies data ROM 0x2000-0x3573 to shared RAM 0x1000-0x2573, decrypted like DMA mode 0
	// with parameter 0x32 (it starts with 'IGS.28').
	// Verified against the shared RAM dump from a ver. 100 PCB.
	do_dma(0x1000, 0x1000 / 2, 0xaba, 0x3200);

	// checked by the game before it sends any command (it hangs otherwise, 0x12e5f0 in olds), also present
	// in the PCB shared RAM dump; its meaning is unknown (internal ROM CRC?)
	m_sharedprotram[0x3064/2] = 0xb315;
}


uint32_t igs028_device::prot_addr(uint16_t addr)
{
	switch (addr & 0xff)
	{
		case 0x0:
		case 0x5:
		case 0xa: return 0x402a00 + ((addr >> 8) << 2);
		case 0x2:
		case 0x8: return 0x402e00 + ((addr >> 8) << 2);
		case 0x1: return 0x40307e;
		case 0x3: return 0x403090;
		case 0x4: return 0x40309a;
		case 0x6: return 0x4030a4;
		case 0x7: return 0x403000;
		case 0x9: return 0x40306e;
		case 0xb: return 0x403044;
	}

	return 0;
}

uint32_t igs028_device::read_reg(uint16_t addr)
{
	const uint32_t protaddr = (prot_addr(addr) - 0x400000) / 2;
	return m_sharedprotram[protaddr] << 16 | m_sharedprotram[protaddr + 1];
}

void igs028_device::write_reg(uint16_t addr, uint32_t val)
{
	m_sharedprotram[((prot_addr(addr) - 0x400000) / 2) + 0] = val >> 16;
	m_sharedprotram[((prot_addr(addr) - 0x400000) / 2) + 1] = val & 0xffff;
}

void igs028_device::do_dma(uint16_t src, uint16_t dst, uint16_t size, uint16_t mode)
{
	const uint16_t param = mode >> 8;

//  logerror("%s: mode: %2.2x, src: %4.4x, dst: %4.4x, size: %4.4x, data: %4.4x\n", machine().describe_context(), (mode &0xf), src, dst, size, mode);

	mode &= 0x0f;

	if (mode & 0x8)
	{
		logerror("%s: DMA mode unknown!!!\nsrc:%4.4x, dst: %4.4x, size: %4.4x, mode: %4.4x\n", machine().describe_context(), src, dst, size, mode);
		return;
	}

	const uint8_t extraoffset = param & 0xff;

	for (uint32_t x = 0; x < size; x++)
	{
		uint16_t dat2 = get_u16le(&m_rom[(src + x) << 1]);

		const offs_t taboff = ((x * 2) + extraoffset) & 0xff; // must allow for overflow in instances of odd offsets
		const uint16_t extraxor = get_u16le(&m_rom[0x100 + taboff]);

		switch (mode & 0x7)
		{
			// igs028 has an 'IGS ' encryption mode, a plain copy, and a NOP, these aren't covered at the moment..

			case 0x00: // -= encryption
				dat2 -= extraxor;
				break;
			case 0x01: // swap nibbles
				dat2  = ((dat2 & 0xf0f0) >> 4) | ((dat2 & 0x0f0f) << 4);
				break;
			case 0x02: // ^= encryption
				dat2 ^= extraxor;
				break;

			//case 0x03: // unused?
			//case 0x04: // unused?

			case 0x05: // swap bytes
				dat2  = swapendian_int16(dat2);
				break;
			case 0x06: // += encryption (correct?)
				dat2 += extraxor;
				break;

			//case 0x07: // unused?
			default:
			{
				// if other modes are used we need to know about them
				uint16_t extraxor2 = 0;
				if ((x & 0x003) == 0x000) extraxor2 |= 0x0049; // 'I'
				if ((x & 0x003) == 0x001) extraxor2 |= 0x0047; // 'G'
				if ((x & 0x003) == 0x002) extraxor2 |= 0x0053; // 'S'
				if ((x & 0x003) == 0x003) extraxor2 |= 0x0020; // ' '

				if ((x & 0x300) == 0x000) extraxor2 |= 0x4900; // 'I'
				if ((x & 0x300) == 0x100) extraxor2 |= 0x4700; // 'G'
				if ((x & 0x300) == 0x200) extraxor2 |= 0x5300; // 'S'
				if ((x & 0x300) == 0x300) extraxor2 |= 0x2000; // ' '

				logerror("%s: mode %d - %04x (%04x %04x %04x - %04x %04x %04x - %04x %04x \n",
						machine().describe_context(),
						mode, dat2,
						(uint16_t)(dat2 - extraxor),
						(uint16_t)(dat2 + extraxor),
						(uint16_t)(dat2 ^ extraxor),
						(uint16_t)(dat2 - extraxor2),
						(uint16_t)(dat2 + extraxor2),
						(uint16_t)(dat2 ^ extraxor2),
						((dat2 & 0xf0f0) >> 4) | ((dat2 & 0x0f0f) << 4),
						swapendian_int16(dat2));
				dat2 = 0x4e75; // hack
			}
			break;
		}

		m_sharedprotram[dst + x] = dat2;
	}
}

void igs028_device::handle_command()
{
	const uint16_t cmd = m_sharedprotram[0x3026 / 2];

	//  logerror("command: %x\n", cmd);

	switch (cmd)
	{
		case 0x12:
		{
			const uint16_t mode = m_sharedprotram[0x303e / 2];  // ?
			const uint16_t src  = m_sharedprotram[0x306a / 2] >> 1; // ?
			const uint16_t dst  = m_sharedprotram[0x3084 / 2] & 0x1fff;
			const uint16_t size = m_sharedprotram[0x30a2 / 2] & 0x1fff;

			do_dma(src, dst, size, mode);
			break;
		}

		case 0x64: // incomplete?
		{
			const uint16_t p1 = m_sharedprotram[0x3050 / 2];
			const uint16_t p2 = m_sharedprotram[0x3082 / 2];
			const uint16_t p3 = m_sharedprotram[0x3054 / 2];
			const uint16_t p4 = m_sharedprotram[0x3088 / 2];

			if (p2 == 0x02)
				write_reg(p1, read_reg(p1) + 0x10000);

			switch (p4)
			{
				case 0xd:
						write_reg(p1, read_reg(p3));
						break;
				case 0x0:
						write_reg(p3, (read_reg(p2)) ^ (read_reg(p1)));
						break;
				case 0xe:
						write_reg(p3, read_reg(p3) + 0x10000);
						break;
				case 0x2:
						write_reg(p1, (read_reg(p2)) + (read_reg(p3)));
						break;
				case 0x6:
						write_reg(p3, (read_reg(p2)) & (read_reg(p1)));
						break;
				case 0x1:
						write_reg(p2, read_reg(p1) + 0x10000);
						break;
				case 0x7:
						write_reg(p3, read_reg(p1));
						break;
				default:
						break;
			}
			break;
		}

		default:
			logerror("%s: command %04x not implemented\n", machine().describe_context(), cmd);
			break;
	}
}


DEFINE_DEVICE_TYPE(IGS028, igs028_device, "igs028", "IGS028")
