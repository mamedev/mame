// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi, Luca Elia
/*

 IGS025 is a custom device of unknown type (an MCU or programmable logic) with four 8-bit
 ports, which the boards use for I/O and to connect other protection devices, and which the
 games use for various security checks, and to determine the region of the game based on
 string sequences.

 The IGS025 can _NOT_ be swapped between games, so contains at least
 some game specific configuration / programming even if there is a
 large amount of common behavior between games.
 The games use different subsets of the functions below, with different parameters (string data,
 game ID, version, bitswap parameters), so there are probably several different versions of its
 internal programming, unlike the IGS022 which seems to run the same internal code in all games.
 The internal ROM / logic isn't dumped: a decap / dump is needed for a complete emulation.

 The host writes a register index, then reads or writes the register data.

 Registers 0-3 look like four 8-bit ports and registers 4-7 like their direction registers (1 = input).
 For example Dragon World 3 sets them to ff, fc, 01, 00, The Killing Blade to 00, ff, 00, Oriental Legend
 Super to 00, ff, f0, 0f and Super Tarzan to 00, 07, 00, 00.
 What is connected to the ports depends on the PCB (inputs, outputs, other protection devices).

 Registers:
 00-03  ports
 04-07  port direction (1 = input), passed as mem_mask to the port callbacks
 08-0b  key: the games write it before reading the game ID (the ID probably depends on it)
 0c     written (ff) after the key
 10-13  version (Chess Challenge II and Gone Fishing II check it)
 05 r   string protection result, or the game ID after the first writes to 20-27
 20-27  string protection: update the internal value with bit n of the written data
 40 r   string protection: advance in the string data
 03 r   parametric bitswap protection result
 40-47  parametric bitswap protection: word
 48     parametric bitswap protection: mode F
 50     parametric bitswap protection: mode 3
 80-87  parametric bitswap protection: update the internal value with bit n of the written data
 a0     parametric bitswap protection: reset

 Some games also access registers whose values are never used, so they aren't emulated:
 - the Z180 games write 10-1c at boot (Tian Jiang Shen Bing, Super Tarzan and clones) and never
   read them back; the string protection results of Tian Jiang Shen Bing don't depend on them
 - Dragon World 2 writes 15, 17, f2 and reads 13, f4, f6 (also 1f, f8 in V100HK), Dragon World 3
   reads f4, f6: the reads go to a scratch variable that's overwritten before being used

 This is deduced from the game code.

 The string protection data (0xec bytes) is per game on the IGS017 / IGS031 boards and per region
 on PGM. The games keep a copy of it in the program ROM, XORed with another table, to check the
 results; the IGS025 most likely contains it internally, like the game ID. The drivers provide the
 data extracted from the program ROMs: the IGS017 / IGS031 games as a device region (the
 *_string.key files, made with dump_igs025_string() in igs017.cpp), the PGM games through
 set_source_cb() with a table for each region, selected with set_region().

 TODO:
 - the key isn't used, the game ID and version are configured per game
 - the state of the ports at power on and after a reset is unknown (the games set them at boot, nothing is
   changed on reset)
*/

#include "emu.h"
#include "igs025.h"

#define LOG_STRING      (1U << 1)
#define LOG_BITSWAP     (1U << 2)

//#define VERBOSE (LOG_GENERAL | LOG_STRING | LOG_BITSWAP)
#include "logmacro.h"


igs025_device::igs025_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, IGS025, tag, owner, clock)
	, m_in_port_cb(*this, 0)
	, m_out_port_cb(*this)
	, m_source_cb(*this)
	, m_string_data(*this, DEVICE_SELF)
	, m_has_bitswap(false)
	, m_has_game_id(false)
	, m_game_id(0)
	, m_version(0)
	, m_region(0)
	, m_address(0)
	, m_port_out{0}
	, m_dir{ 0xff, 0xff, 0xff, 0xff }
	, m_key{0}
	, m_prot_hold(0)
	, m_prot_hilo(0)
	, m_prot_hilo_select(0)
	, m_prot_ptr(0)
	, m_bitswap_m3_bits{ {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0} }
	, m_bitswap_mf_bits{0}
	, m_bitswap_val_xor(0)
	, m_bitswap_m3(0)
	, m_bitswap_mf(0)
	, m_bitswap_val(0)
	, m_bitswap_word(0)
{
}

void igs025_device::set_bitswap_mf_bits(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3)
{
	m_has_bitswap = true;
	m_bitswap_mf_bits[0] = b0;
	m_bitswap_mf_bits[1] = b1;
	m_bitswap_mf_bits[2] = b2;
	m_bitswap_mf_bits[3] = b3;
}

void igs025_device::set_bitswap_val_xor(uint16_t val_xor)
{
	m_has_bitswap = true;
	m_bitswap_val_xor = val_xor;
}

void igs025_device::device_resolve_objects()
{
	if (!m_source_cb.isnull())
		m_source_cb.resolve();
}

void igs025_device::device_start()
{
	save_item(NAME(m_game_id));
	save_item(NAME(m_region));

	save_item(NAME(m_address));
	save_item(NAME(m_port_out));
	save_item(NAME(m_dir));
	save_item(NAME(m_key));

	save_item(NAME(m_prot_hold));
	save_item(NAME(m_prot_hilo));
	save_item(NAME(m_prot_hilo_select));
	save_item(NAME(m_prot_ptr));

	save_item(NAME(m_bitswap_m3));
	save_item(NAME(m_bitswap_mf));
	save_item(NAME(m_bitswap_val));
	save_item(NAME(m_bitswap_word));
}

void igs025_device::device_reset()
{
	m_prot_hold = 0;
	m_prot_hilo = 0;
	m_prot_hilo_select = 0;
	m_prot_ptr = 0;

	m_bitswap_m3 = m_bitswap_mf = 0;
	m_bitswap_val = m_bitswap_word = 0;
}


/****************************************/
/* HOST INTERFACE */
/****************************************/

void igs025_device::address_w(uint8_t data)
{
	m_address = data;
}

uint8_t igs025_device::data_r()
{
	switch (m_address)
	{
		case 0x00:
		case 0x01:
		case 0x02:
			return m_in_port_cb[m_address](0, m_dir[m_address]);

		case 0x03:
			return m_has_bitswap ? bitswap_result_r() : m_in_port_cb[3](0, m_dir[3]);

		case 0x05:
			return string_result_r();

		case 0x10:
		case 0x11:
		case 0x12:
		case 0x13:
			return m_version >> ((m_address & 3) * 8);

		case 0x40:
			if (!machine().side_effects_disabled())
				string_advance();
			return 0; // read and then discarded

		// write-only registers (5 is the string protection result when read): the 68000 games write 0
		// to them with clr.w, which reads them first
		case 0x04: case 0x06: case 0x07:
		case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
			return 0;

		default:
			if (!machine().side_effects_disabled())
				logerror("%s: unknown register %02x read\n", machine().describe_context(), m_address);
			return 0;
	}
}

void igs025_device::data_w(uint8_t data)
{
	switch (m_address)
	{
		case 0x00:
		case 0x01:
		case 0x02:
		case 0x03:
			m_port_out[m_address] = data;
			update_port_output(m_address);
			return;

		case 0x04:
		case 0x05:
		case 0x06:
		case 0x07:
			if (m_dir[m_address & 3] != data)
			{
				m_dir[m_address & 3] = data;
				update_port_output(m_address & 3);
			}
			return;

		case 0x08:
		case 0x09:
		case 0x0a:
		case 0x0b:
		case 0x0c:
			m_key[m_address - 0x08] = data;
			return;

		case 0x20:
		case 0x21:
		case 0x22:
		case 0x23:
		case 0x24:
		case 0x25:
		case 0x26:
		case 0x27:
			string_hold_w(m_address & 7, data);
			return;
	}

	if (m_has_bitswap)
	{
		switch (m_address)
		{
			case 0x40:
				bitswap_word_w(data);
				return;

			case 0x41:
			case 0x42:
			case 0x43:
			case 0x44:
			case 0x45:
			case 0x46:
			case 0x47:
				return;

			case 0x48:
				bitswap_mode_f_w();
				return;

			case 0x50:
				bitswap_mode_3_w();
				return;

			case 0x80:
			case 0x81:
			case 0x82:
			case 0x83:
			case 0x84:
			case 0x85:
			case 0x86:
			case 0x87:
				bitswap_w(m_address & 7, data);
				return;

			case 0xa0:
				bitswap_reset_w();
				return;
		}
	}

	logerror("%s: unknown register %02x = %02x\n", machine().describe_context(), m_address, data);
}


/****************************************/
/* PORTS */
/****************************************/

void igs025_device::update_port_output(uint8_t port)
{
	m_out_port_cb[port](0, m_port_out[port], uint8_t(~m_dir[port]));
}


/****************************************/
/* STRING PROTECTION */
/****************************************/

uint8_t igs025_device::string_result_r()
{
	// the games read their game ID after the first writes
	if (m_has_game_id && (m_prot_ptr >= 1) && (m_prot_ptr <= 4))
		return (m_game_id >> ((m_prot_ptr - 1) * 8)) & 0xff;

	const uint8_t res = bitswap<8>(m_prot_hold, 5, 2, 9, 7, 10, 13, 12, 15);
	LOGMASKED(LOG_STRING, "%s: string result %04x -> %02x\n", machine().describe_context(), m_prot_hold, res);
	return res;
}

void igs025_device::string_hold_w(uint8_t bit, uint8_t data)
{
	m_prot_ptr++;

	const uint16_t old = m_prot_hold;

	m_prot_hold = ((old << 1) | (old >> 15));

	m_prot_hold ^= 0x2bad;
	m_prot_hold ^= BIT(data, bit);
	m_prot_hold ^= BIT(old, 7) << 0;
	m_prot_hold ^= BIT(~old, 13) << 4;
	m_prot_hold ^= BIT(old, 3) << 11;

	m_prot_hold ^= (m_prot_hilo & ~0x0408) << 1;

	LOGMASKED(LOG_STRING, "%s: string %02x = %02x, hold %04x -> %04x\n", machine().describe_context(), 0x20 + bit, data, old, m_prot_hold);
}

void igs025_device::string_advance()
{
	m_prot_hilo_select++;

	if (m_prot_hilo_select > 0xeb)
		m_prot_hilo_select = 0;

	uint8_t source = 0;
	if (!m_source_cb.isnull())
		source = m_source_cb(m_region, m_prot_hilo_select);
	else if (m_string_data)
		source = m_string_data[m_prot_hilo_select];

	if (m_prot_hilo_select & 1)
		m_prot_hilo = (m_prot_hilo & 0x00ff) | (source << 8);
	else
		m_prot_hilo = (m_prot_hilo & 0xff00) | source;

	LOGMASKED(LOG_STRING, "%s: string advance %02x = %02x, hilo %04x\n", machine().describe_context(), m_prot_hilo_select, source, m_prot_hilo);
}


/***************************************************************************

    ---- Parametric bitswap protection ----

    The protection involves an internal 16-bit value (val), two mode registers
    (mode_f = 0..f, mode_3 = 0..3) and 8 x 16-bit registers (word).

    The two modes affect the bitswap, and are set by loading the (same) mode-specific value
    to all the word registers, and then writing to the mode_f or mode_3 trigger register.

    The bitswap of the internal value is then performed writing to one of 8 trigger registers,
    according to the modes, trigger register and value written.

    The result is read through a fixed bitswap of the internal value.

***************************************************************************/

uint8_t igs025_device::bitswap_result_r()
{
	const uint8_t res = bitswap<8>(m_bitswap_val, 5, 2, 9, 7, 10, 13, 12, 15);
	LOGMASKED(LOG_BITSWAP, "%s: bitswap result %04x -> %02x\n", machine().describe_context(), m_bitswap_val, res);
	return res;
}

void igs025_device::bitswap_word_w(uint8_t data)
{
	m_bitswap_word = (m_bitswap_word << 8) | data;
	LOGMASKED(LOG_BITSWAP, "%s: bitswap word = %04x\n", machine().describe_context(), m_bitswap_word);
}

void igs025_device::bitswap_mode_f_w()
{
	m_bitswap_mf = 0;
	if ((m_bitswap_word & 0x0f00) != 0x0a00)    m_bitswap_mf |= 0x08;
	if ((m_bitswap_word & 0xf000) != 0x9000)    m_bitswap_mf |= 0x04;
	if ((m_bitswap_word & 0x000f) != 0x0006)    m_bitswap_mf |= 0x02;
	if ((m_bitswap_word & 0x00f0) != 0x0090)    m_bitswap_mf |= 0x01;

	LOGMASKED(LOG_BITSWAP, "%s: bitswap mode_f = %x (word = %04x)\n", machine().describe_context(), m_bitswap_mf, m_bitswap_word);
}

void igs025_device::bitswap_mode_3_w()
{
	m_bitswap_m3 = 0;
	if ((m_bitswap_word & 0x000f) != 0x0003)    m_bitswap_m3 |= 0x02;
	if ((m_bitswap_word & 0x00f0) != 0x0050)    m_bitswap_m3 |= 0x01;

	LOGMASKED(LOG_BITSWAP, "%s: bitswap mode_3 = %x (word = %04x)\n", machine().describe_context(), m_bitswap_m3, m_bitswap_word);
}

void igs025_device::bitswap_w(uint8_t bit, uint8_t data)
{
	const uint16_t x = m_bitswap_val;

	// bits 1-15 come from inverting some bits, xor-ing 4 bits (they change per game) with the mf bits, then shifting to the left
	m_bitswap_val ^= m_bitswap_val_xor;
	for (int i = 0; i < 4; ++i)
		m_bitswap_val ^= BIT(m_bitswap_mf, i) << m_bitswap_mf_bits[i];
	m_bitswap_val <<= 1;

	// bit 0 is the xor of 4 bits from val (some inverted). The 4 bits are picked based on m3 (and they change per game)
	uint16_t bit0 = 0;
	for (int i = 0; i < 4; ++i)
	{
		const uint8_t b = m_bitswap_m3_bits[m_bitswap_m3][i];
		bit0 ^= BIT(b, 7) ? (BIT(x, b ^ 0xff) ^ 1) : BIT(x, b);
	}

	// bit 0 is further xor'd with bit n of the data written to register 8n
	const uint16_t xor0 = BIT(data, bit);
	m_bitswap_val |= bit0 ^ xor0;

	LOGMASKED(LOG_BITSWAP, "%s: bitswap %02x = %02x - mode_3 %02x, mode_f %02x, bit0 %x, xor0 %x, val %04x -> %04x\n", machine().describe_context(), 0x80 + bit, data, m_bitswap_m3, m_bitswap_mf, bit0, xor0, x, m_bitswap_val);
}

void igs025_device::bitswap_reset_w()
{
	LOGMASKED(LOG_BITSWAP, "%s: bitswap reset - val %04x -> 0\n", machine().describe_context(), m_bitswap_val);
	m_bitswap_val = 0;
}


DEFINE_DEVICE_TYPE(IGS025, igs025_device, "igs025", "IGS025")
