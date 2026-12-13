// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote
/***************************************************************************

    Gaelco DS5002FP simulations

    Alligator Hunt

    The DS5002FP spawns the enemies from scripts and keeps the two best
    scores. Its SRAM is at 0x1000-0x7fff of the MOVX space and the 68000's
    shared RAM at 0x8000-0xffff:

    0x1000       word offsets of scripts 1-0x21 from 0x1000
    0x7000-701f  stored scores, then their complemented sum

    0x8300-a2ff  64 objects of 0x80 bytes, free when the first word is 0
    0xa000       script number (word)
    0xa004       delay counter (word)
    0xa006       when set, the delays are scaled by 1 + 0xa007 / 256,
                 otherwise by 0xa007 / 256
    0xa008       status (word): 1 = end of script, 2 = call 0xa00a and
                 answer 0xfe02 (start the script again) or 0xff02 (go on
                 from the next command), 5 = call 0xa00a
    0xa00a       address of a 68000 routine (long)
    0xa00e       frames to run, counted up by the 68000
    0xa00f       bit 0 = spawning allowed, 1 = busy, 6 = store the scores,
                 7 = pause
    0xa010       position in the script (word)
    0xaf00-af1f  scores to store
    0xf104       sum of the bytes at 0x1000-0x3fff (word)
    0xf106       power failure
    0xff7c-ff7f  a word and its complement, pushed by the 68000 when it is
                 ready

    Script commands are a type word, a 68000 address and a delay word. Type
    0 does nothing, other types with bit 15 clear spawn an object with the
    address at +0x22, 0xffff ends the script, 0xfffe and 0xfffb have the
    68000 call the routine (status 2 and 5) and 0xfffa stops.

    The simulation follows the release version's program, which keeps its
    busy flag at 0xa012 instead. The 68000 keeps running while the program
    works on the shared RAM, so the simulation accesses it at the program's
    machine cycles.

    Quick Shots

    The DS5002FP only keeps the gun calibration, the settings and the high
    scores. The 68000 talks to it like Target Hits does, except that it
    sends 0x0001 instead of 0xea01 to start, so the simulation follows the
    Target Hits program with that change. MOVX space:

    0x8001       store the calibration and the settings
    0x8006       0x0001 from the 68000 (word): the MCU answers 0xa53e and
                 restores the calibration and the settings, and only then
                 starts taking commands
    0x8009       power failure
    0x800e-8011  gun 1 calibration
    0x8016-8019  gun 2 calibration
    0x84ea-84eb  settings
    0x84ec-884b  high scores
    0x884d       restore the high scores, if their sum matches
    0x884f       store the high scores

    The Target Hits program also runs part of the game logic when 0x801b
    is set, which Quick Shots doesn't do.

***************************************************************************/

#include "emu.h"
#include "gaelco_ds5002fp_hle.h"

#include <algorithm>
#include <utility>


namespace {

// MOVX space
constexpr u16 SCRIPTS = 0x1000;
constexpr u16 SCRIPTS_END = 0x3fff;
constexpr u16 SCORES = 0x7000;
constexpr u16 SRAM_END = 0x7fff;

constexpr offs_t OBJECTS = 0x8300;
constexpr offs_t SCRIPT_NUMBER = 0xa000;
constexpr offs_t DELAY = 0xa004;
constexpr offs_t SCALING = 0xa006;
constexpr offs_t SCALE = 0xa007;
constexpr offs_t STATUS = 0xa008;
constexpr offs_t CALL_ADDRESS = 0xa00a;
constexpr offs_t FRAMES = 0xa00e;
constexpr offs_t FLAGS = 0xa00f;
constexpr offs_t POSITION = 0xa010;
constexpr offs_t HOST_SCORES = 0xaf00;
constexpr offs_t CHECKSUM = 0xf104;
constexpr offs_t POWER_FAIL = 0xf106;
constexpr offs_t HANDSHAKE = 0xff7c;

} // anonymous namespace


DEFINE_DEVICE_TYPE(GAELCO_ALIGHUNT_HLE, gaelco_alighunt_hle_device, "gaelco_alighunt_hle", "Gaelco Alligator Hunt DS5002FP (HLE)")
DEFINE_DEVICE_TYPE(GAELCO_QUICKSHTS_HLE, gaelco_quickshts_hle_device, "gaelco_quickshts_hle", "Gaelco Quick Shots DS5002FP (HLE)")


gaelco_alighunt_hle_device::gaelco_alighunt_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, GAELCO_ALIGHUNT_HLE, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_hostmem_config("hostmem", ENDIANNESS_BIG, 8, 16),
	m_sram(*this, DEVICE_SELF),
	m_nvram(*this, "nvram"),
	m_address_offset(0)
{
}

void gaelco_alighunt_hle_device::device_add_mconfig(machine_config &config)
{
	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_0);
}

void gaelco_alighunt_hle_device::device_start()
{
	space(0).specific(m_hostmem);
	m_nvram->set_base(m_scores, sizeof(m_scores));

	m_timer = timer_alloc(FUNC(gaelco_alighunt_hle_device::tick), this);

	// the program takes 10 machine cycles a byte, 11 when the low byte of the sum carries
	u16 sum = 0;
	m_checksum_cycles = 0;
	for (u16 offset = SCRIPTS; offset <= SCRIPTS_END; offset++)
	{
		u8 const data = m_sram[offset];
		m_checksum_cycles += (((sum & 0xff) + data) > 0xff) ? 11 : 10;
		sum += data;
	}
	if (!m_checksum)
		m_checksum = sum;

	save_item(NAME(m_scores));
	save_item(NAME(m_phase));
	save_item(NAME(m_frames));
	save_item(NAME(m_flags));
	save_item(NAME(m_script));
	save_item(NAME(m_base));
	save_item(NAME(m_command));
	save_item(NAME(m_slot));
	save_item(NAME(m_wait));
}

void gaelco_alighunt_hle_device::device_reset()
{
	m_frames = 0;
	m_flags = 0;
	m_script = 0;
	m_base = 0;
	m_command = 0;
	m_slot = 0;
	m_wait = 0;

	m_hostmem.write_byte(POWER_FAIL, 0);
	next(PHASE_HANDSHAKE, 20);
}

device_memory_interface::space_config_vector gaelco_alighunt_hle_device::memory_space_config() const
{
	return space_config_vector{ std::make_pair(0, &m_hostmem_config) };
}

TIMER_CALLBACK_MEMBER(gaelco_alighunt_hle_device::tick)
{
	switch (m_phase)
	{
	case PHASE_HANDSHAKE:   handshake(); break;
	case PHASE_CHECKSUM:    checksum(); break;
	case PHASE_RESTORE:     restore_scores(); break;
	case PHASE_POLL:        poll(); break;
	case PHASE_FRAME:       frame(); break;
	case PHASE_COUNTDOWN:   countdown(); break;
	case PHASE_SCRIPT:      script(); break;
	case PHASE_STATUS:      status(); break;
	case PHASE_ANSWER:      answer(); break;
	case PHASE_COMMAND:     command(); break;
	case PHASE_SPECIAL:     special(); break;
	case PHASE_CALL:        call(); break;
	case PHASE_STOP:        stop(); break;
	case PHASE_SEARCH:      search(); break;
	case PHASE_SPAWN:       spawn(); break;
	case PHASE_COMMAND_END: command_end(); break;
	case PHASE_END:         end_script(); break;
	case PHASE_SET_DELAY:   set_delay(); break;
	case PHASE_STORE_CHECK: store_check(); break;
	case PHASE_STORE:       store_scores(); break;
	}
}

// the cycles are the program's machine cycles to its next access to the shared RAM
void gaelco_alighunt_hle_device::next(u8 phase, u32 cycles)
{
	m_phase = phase;
	m_timer->adjust(clocks_to_attotime(u64(cycles) * 12));
}

u8 gaelco_alighunt_hle_device::xdata_r(u16 offset)
{
	if ((offset < SCRIPTS) || (offset > SRAM_END))
		return m_hostmem.read_byte(offset);
	else if ((offset >= SCORES) && (offset < (SCORES + std::size(m_scores))))
		return m_scores[offset - SCORES];
	else
		return m_sram[offset];
}

u16 gaelco_alighunt_hle_device::xdata_word_r(u16 offset)
{
	return (xdata_r(offset) << 8) | xdata_r(offset + 1);
}

void gaelco_alighunt_hle_device::host_address_w(offs_t offset, u16 source)
{
	u32 const address = ((u32(xdata_word_r(source)) << 16) | xdata_word_r(source + 2)) + m_address_offset;
	m_hostmem.write_dword(offset, address);
}

void gaelco_alighunt_hle_device::clear_busy()
{
	m_hostmem.write_byte(FLAGS, m_hostmem.read_byte(FLAGS) & ~0x02);
}

void gaelco_alighunt_hle_device::handshake()
{
	u8 const data[4] = {
			m_hostmem.read_byte(HANDSHAKE),
			m_hostmem.read_byte(HANDSHAKE + 1),
			m_hostmem.read_byte(HANDSHAKE + 2),
			m_hostmem.read_byte(HANDSHAKE + 3) };
	if (data[2] != u8(~data[0]))
		next(PHASE_HANDSHAKE, 20);
	else if (data[3] != u8(~data[1]))
		next(PHASE_HANDSHAKE, 24);
	else
		next(PHASE_CHECKSUM, 131 + m_checksum_cycles);
}

void gaelco_alighunt_hle_device::checksum()
{
	m_hostmem.write_word(CHECKSUM, *m_checksum);

	if (scores_sum() == m_scores[0x20])
		next(PHASE_RESTORE, 370);
	else
		next(PHASE_POLL, 357);
}

void gaelco_alighunt_hle_device::restore_scores()
{
	for (int i = 0; i < 0x20; i++)
		m_hostmem.write_byte(HOST_SCORES + i, m_scores[i]);
	next(PHASE_POLL, 828);
}

void gaelco_alighunt_hle_device::poll()
{
	m_frames = m_hostmem.read_byte(FRAMES);
	if (m_frames)
		next(PHASE_FRAME, 5);
	else
		next(PHASE_POLL, 4);
}

void gaelco_alighunt_hle_device::frame()
{
	m_hostmem.write_byte(FRAMES, m_frames - 1);
	next(PHASE_COUNTDOWN, 6);
}

void gaelco_alighunt_hle_device::countdown()
{
	if (BIT(m_hostmem.read_byte(FLAGS), 7))
	{
		next(PHASE_STORE_CHECK, 10);
		return;
	}

	// a byte at a time: the counter runs out at 0 or below, except at 0x8000-0xff00 steps
	u8 const low = m_hostmem.read_byte(DELAY + 1) - 1;
	m_hostmem.write_byte(DELAY + 1, low);
	u8 high = m_hostmem.read_byte(DELAY);
	if (!low)
	{
		if (high)
			next(PHASE_STORE_CHECK, 30);
		else
			next(PHASE_SCRIPT, 26);
	}
	else
	{
		u32 borrow = 0;
		if (low == 0xff)
		{
			m_hostmem.write_byte(DELAY, --high);
			borrow = 4;
		}
		if (BIT(high, 7))
			next(PHASE_SCRIPT, 28 + borrow);
		else
			next(PHASE_STORE_CHECK, 32 + borrow);
	}
}

void gaelco_alighunt_hle_device::script()
{
	u8 const script = m_hostmem.read_byte(SCRIPT_NUMBER + 1);
	if (!script)
	{
		m_script = 0;
		next(PHASE_STORE_CHECK, 12);
	}
	else if (script == m_script)
	{
		next(PHASE_STATUS, 47);
	}
	else if (script > 0x21)
	{
		next(PHASE_STORE_CHECK, 20);
	}
	else
	{
		m_script = script;
		m_base = xdata_word_r(SCRIPTS + ((script - 1) * 2));
		next(PHASE_STATUS, 69);
	}
}

void gaelco_alighunt_hle_device::status()
{
	m_command = SCRIPTS + m_base + m_hostmem.read_word(POSITION);

	// compared with 0xff02 and 0xfe02 a byte at a time
	u8 const status = m_hostmem.read_byte(STATUS);
	bool const high = (status == 0xff) || (status == 0xfe);
	if (!high || (m_hostmem.read_byte(STATUS + 1) != 0x02))
	{
		next(PHASE_COMMAND, high ? 44 : 36);
	}
	else if (status == 0xff)
	{
		m_base = m_command - SCRIPTS;
		next(PHASE_ANSWER, 42);
	}
	else
	{
		next(PHASE_ANSWER, 46);
	}
}

void gaelco_alighunt_hle_device::answer()
{
	m_hostmem.write_word(STATUS, 0);
	m_hostmem.write_word(POSITION, 0);
	m_hostmem.write_word(DELAY, xdata_word_r(m_command - 2));
	next(PHASE_STORE_CHECK, 45);
}

void gaelco_alighunt_hle_device::command()
{
	u8 const flags = m_hostmem.read_byte(FLAGS);
	if (!BIT(flags, 0))
	{
		next(PHASE_STORE_CHECK, 15);
		return;
	}
	m_hostmem.write_byte(FLAGS, flags | 0x02);

	m_hostmem.write_word(POSITION, m_hostmem.read_word(POSITION) + 8);

	u16 const type = xdata_word_r(m_command);
	if (!type)
	{
		next(PHASE_COMMAND_END, 61);
	}
	else if (!BIT(type, 15))
	{
		m_slot = 0;
		next(PHASE_SEARCH, 81);
	}
	else
	{
		next(PHASE_SPECIAL, 59);
	}
}

void gaelco_alighunt_hle_device::special()
{
	clear_busy();

	switch (xdata_r(m_command + 1))
	{
	case 0xff: next(PHASE_END, 22); break;
	case 0xfe: next(PHASE_CALL, 148); break;
	case 0xfb: next(PHASE_CALL, 155); break;
	case 0xfa: next(PHASE_STOP, 34); break;
	default:
		// the program stops here
		logerror("unknown script command %04x at %04x\n", xdata_word_r(m_command), m_command);
		m_phase = PHASE_HALTED;
		break;
	}
}

void gaelco_alighunt_hle_device::call()
{
	host_address_w(CALL_ADDRESS, m_command + 2);
	if (xdata_r(m_command + 1) == 0xfe)
	{
		m_hostmem.write_word(STATUS, 2);
		m_hostmem.write_word(DELAY, 1);
		next(PHASE_STORE_CHECK, 23);
	}
	else
	{
		m_hostmem.write_word(STATUS, 5);
		u16 const delay = xdata_word_r(m_command + 6);
		m_hostmem.write_word(DELAY, delay ? delay : 1);
		next(PHASE_STORE_CHECK, (delay & 0xff) ? 37 : delay ? 39 : 42);
	}
}

void gaelco_alighunt_hle_device::stop()
{
	m_hostmem.write_word(SCRIPT_NUMBER, 0);
	next(PHASE_STORE_CHECK, 20);
}

void gaelco_alighunt_hle_device::search()
{
	offs_t const object = OBJECTS + (m_slot * 0x80);
	u8 const high = m_hostmem.read_byte(object);
	if (!high && !m_hostmem.read_byte(object + 1))
	{
		next(PHASE_SPAWN, 20);
	}
	else if (m_slot == 63)
	{
		// no free slot
		next(PHASE_COMMAND_END, high ? 34 : 40);
	}
	else
	{
		// one more cycle when the address carries into its high byte
		next(PHASE_SEARCH, (high ? 15 : 21) + BIT(m_slot, 0));
		m_slot++;
	}
}

void gaelco_alighunt_hle_device::spawn()
{
	// written at once (the program takes the next 560 cycles): the 68000
	// doesn't read the objects until the busy flag clears
	offs_t const object = OBJECTS + (m_slot * 0x80);
	m_hostmem.write_word(object + 0x00, xdata_word_r(m_command));
	m_hostmem.write_word(object + 0x02, 0xffff);
	for (offs_t i = 0x0c; i < 0x3a; i++)
		m_hostmem.write_byte(object + i, 0);
	for (offs_t i = 0x6a; i < 0x70; i++)
		m_hostmem.write_byte(object + i, 0);
	m_hostmem.write_byte(object + 0x42, m_hostmem.read_byte(object + 0x42) & 0xf1);
	for (offs_t i = 0x43; i < 0x47; i++)
		m_hostmem.write_byte(object + i, 0);
	m_hostmem.write_word(object + 0x60, 0xffff);
	host_address_w(object + 0x22, m_command + 2);
	m_hostmem.write_byte(object + 0x1e, 0x98);
	m_hostmem.write_word(object + 0x48, 1);
	next(PHASE_COMMAND_END, 568);
}

void gaelco_alighunt_hle_device::command_end()
{
	clear_busy();

	u16 const delay = xdata_word_r(m_command + 6);
	if (BIT(delay, 15))
	{
		next(PHASE_END, 27);
	}
	else if (!delay)
	{
		// the next command runs at once
		m_command += 8;
		next(PHASE_COMMAND, 49);
	}
	else
	{
		u8 const scaling = m_hostmem.read_byte(SCALING);
		m_wait = (u32(delay) * m_hostmem.read_byte(SCALE)) >> 8;
		if (scaling)
			m_wait += delay;
		next(PHASE_SET_DELAY, scaling ? 82 : 79);
	}
}

void gaelco_alighunt_hle_device::end_script()
{
	m_hostmem.write_word(STATUS, 1);
	m_hostmem.write_word(POSITION, 0);
	next(PHASE_STORE_CHECK, 22);
}

void gaelco_alighunt_hle_device::set_delay()
{
	m_hostmem.write_word(DELAY, m_wait);
	next(PHASE_STORE_CHECK, 13);
}

void gaelco_alighunt_hle_device::store_check()
{
	m_flags = m_hostmem.read_byte(FLAGS);
	if (BIT(m_flags, 1))
	{
		// a 68000 read-modify-write of the flags can bring the busy flag back
		m_flags &= ~0x02;
		m_hostmem.write_byte(FLAGS, m_flags);
	}
	if (BIT(m_flags, 6))
		next(PHASE_STORE, 5);
	else
		next(PHASE_POLL, 10);
}

void gaelco_alighunt_hle_device::store_scores()
{
	// writes back the flags read before
	m_hostmem.write_byte(FLAGS, m_flags & ~0x40);
	for (int i = 0; i < 0x20; i++)
		m_scores[i] = m_hostmem.read_byte(HOST_SCORES + i);
	m_scores[0x20] = scores_sum();
	next(PHASE_POLL, 1149);
}

u8 gaelco_alighunt_hle_device::scores_sum() const
{
	u8 sum = 0;
	for (int i = 0; i < 0x20; i++)
		sum += m_scores[i];
	return ~sum;
}


gaelco_quickshts_hle_device::gaelco_quickshts_hle_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, GAELCO_QUICKSHTS_HLE, tag, owner, clock),
	device_memory_interface(mconfig, *this),
	m_hostmem_config("hostmem", ENDIANNESS_BIG, 8, 16),
	m_nvram(*this, "nvram")
{
}

void gaelco_quickshts_hle_device::device_add_mconfig(machine_config &config)
{
	NVRAM(config, m_nvram, nvram_device::DEFAULT_ALL_0);
}

void gaelco_quickshts_hle_device::device_start()
{
	space(0).specific(m_hostmem);
	m_nvram->set_base(m_data, sizeof(m_data));

	m_timer = timer_alloc(FUNC(gaelco_quickshts_hle_device::tick), this);

	save_item(NAME(m_data));
	save_item(NAME(m_phase));
	save_item(NAME(m_ready));
}

void gaelco_quickshts_hle_device::device_reset()
{
	m_ready = false;
	m_hostmem.write_byte(POWER_FAIL, 0);

	// the program sets the defaults when the signature is missing
	bool const initialised = (m_data[SIGNATURE] == 0xa5) && (m_data[SIGNATURE + 1] == 0xeb);
	if (!initialised)
	{
		std::fill_n(&m_data[CALIBRATION], 8, 0x00);
		std::fill_n(&m_data[SETTINGS], 2, 0xff);
		m_data[SIGNATURE] = 0xa5;
		m_data[SIGNATURE + 1] = 0xeb;
	}
	next(PHASE_HANDSHAKE, initialised ? 64 : 82);
}

device_memory_interface::space_config_vector gaelco_quickshts_hle_device::memory_space_config() const
{
	return space_config_vector{ std::make_pair(0, &m_hostmem_config) };
}

TIMER_CALLBACK_MEMBER(gaelco_quickshts_hle_device::tick)
{
	switch (m_phase)
	{
	case PHASE_HANDSHAKE: handshake(); break;
	case PHASE_ANSWER:    answer(); break;
	case PHASE_COMMANDS:  commands(); break;
	case PHASE_RESTORE:   restore_scores(); break;
	}
}

// the cycles are the program's machine cycles to its next step
void gaelco_quickshts_hle_device::next(u8 phase, u32 cycles)
{
	m_phase = phase;
	m_timer->adjust(clocks_to_attotime(u64(cycles) * 12));
}

void gaelco_quickshts_hle_device::handshake()
{
	// compared a byte at a time
	u8 const high = m_hostmem.read_byte(HANDSHAKE);
	if (!high && (m_hostmem.read_byte(HANDSHAKE + 1) == 0x01))
	{
		m_ready = true;
		next(PHASE_ANSWER, 15);
	}
	else if (!m_ready)
	{
		next(PHASE_HANDSHAKE, high ? 9 : 15);
	}
	else
	{
		next(PHASE_COMMANDS, high ? 27 : 33);
	}
}

void gaelco_quickshts_hle_device::answer()
{
	// written at once (the program takes the next 55 cycles)
	m_hostmem.write_word(HANDSHAKE, 0xa53e);
	for (offs_t i = 0; i < 4; i++)
	{
		m_hostmem.write_byte(HOST_CALIBRATION1 + i, m_data[CALIBRATION + i]);
		m_hostmem.write_byte(HOST_CALIBRATION2 + i, m_data[CALIBRATION + 4 + i]);
	}
	m_hostmem.write_byte(HOST_SETTINGS, m_data[SETTINGS]);
	m_hostmem.write_byte(HOST_SETTINGS + 1, m_data[SETTINGS + 1]);
	next(PHASE_COMMANDS, 80);
}

void gaelco_quickshts_hle_device::commands()
{
	u32 cycles = 0;

	if (m_hostmem.read_byte(SAVE_SETTINGS) == 0x01)
	{
		m_hostmem.write_byte(SAVE_SETTINGS, 0);
		for (offs_t i = 0; i < 4; i++)
		{
			m_data[CALIBRATION + i] = m_hostmem.read_byte(HOST_CALIBRATION1 + i);
			m_data[CALIBRATION + 4 + i] = m_hostmem.read_byte(HOST_CALIBRATION2 + i);
		}
		m_data[SETTINGS] = m_hostmem.read_byte(HOST_SETTINGS);
		m_data[SETTINGS + 1] = m_hostmem.read_byte(HOST_SETTINGS + 1);
		cycles += 53;
	}

	if (m_hostmem.read_byte(SAVE_SCORES) == 0x01)
	{
		// read at once (the program takes the next 22444 cycles)
		m_hostmem.write_byte(SAVE_SCORES, 0);
		for (offs_t i = 0; i < SCORES_SIZE; i++)
			m_data[SCORES + i] = m_hostmem.read_byte(HOST_SCORES + i);
		u16 const sum = scores_sum();
		m_data[SUM] = u8(sum);
		m_data[SUM + 1] = u8(sum >> 8);
		cycles += 32893;
	}

	if (m_hostmem.read_byte(RESTORE_SCORES) == 0x01)
	{
		m_hostmem.write_byte(RESTORE_SCORES, 0);

		// compared a byte at a time
		u16 const sum = scores_sum();
		if (m_data[SUM] != u8(sum))
		{
			cycles += 10397;
		}
		else if (m_data[SUM + 1] != u8(sum >> 8))
		{
			cycles += 10403;
		}
		else
		{
			next(PHASE_RESTORE, cycles + 10451);
			return;
		}
	}

	next(PHASE_HANDSHAKE, cycles + 28);
}

void gaelco_quickshts_hle_device::restore_scores()
{
	// written at once (the program takes the next 22444 cycles)
	for (offs_t i = 0; i < SCORES_SIZE; i++)
		m_hostmem.write_byte(HOST_SCORES + i, m_data[SCORES + i]);
	next(PHASE_HANDSHAKE, 22470);
}

u16 gaelco_quickshts_hle_device::scores_sum() const
{
	u16 sum = 0;
	for (offs_t i = 0; i < SCORES_SIZE; i++)
		sum += u8(m_data[SCORES + i] + 3);
	return sum;
}
