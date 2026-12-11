// license:BSD-3-Clause
// copyright-holders:Tomás García-Merás Capote

/***************************************************************************

    UMC UM348x multi-instrument melody generator family

    The timing constants were measured against logic-level captures of real
    parts; the datasheet gives none of them.

    Based on previous work from:
      - Sean Riddle: https://www.seanriddle.com/um348x/
      - ArcadeHacker: https://arcadehacker.blogspot.com/2020/07/um3481a-series-multi-instrument-melody.html

    Song pointers
    -------------
    Both parts have 16 pointer slots, all of them reachable with SL. A song
    runs from its pointer up to the next slot's.

    With LP low, a rising edge on CE starts from the first song, as in the
    datasheet's truth table, and the list ends after slot 15 or at the first
    slot that points past the last sounding word. The part then stays silent
    for 16 base units and stops or, with AS high, starts again from the first
    song. The captures only show this silence before a stop.

    Note ROM layout
    ---------------
    448 bytes = 3584 bits = 64 rows of 56 columns, i.e. 7 column-groups of 8
    sub-columns. Row r contributes bit s of each group byte to the word of
    sub-column s. Melodies do not run through the sub-columns in the order
    0..7 but in the order 0,1,2,3,7,6,5,4, the second half of the array being
    traversed in reverse, so

        noteIndex = position_in_SUBCOLUMN_ORDER * 64 + row      (0..511)

    Each note is a 7-bit word: bits 6-4 a duration code, bits 3-0 a tone code
    that selects an oscillator divisor. Tone codes 1 and 3 are silent, though
    they have divisors too; they only appear at the head of a song, to open it
    and to set its tempo and timbre.

    Timing
    ------
    One base unit is 1024 oscillator cycles, and one tick is as many base
    units as the song's tempo. A word lasts ticks(duration code) ticks,
    except the word opening a song, which always lasts 16 base units.

    Every song starts at tempo 8. The silent words after the opening one
    change it, and already last their own ticks at the new tempo:

        duration code   tone code   effect
              1             1       tempo 6
              3             1       tempo 10
              1             3       tempo 12
              4             1       mandolin timbre, tempo unchanged

    This accounts for all eight UM3481A songs and for eleven of the twelve
    UM3482A ones in the captures. The datasheet lists five mask tempos; the
    fifth has not been seen.

    With the mandolin timbre only the first base unit of each tick sounds.

    Tone divider
    ------------
    The divider never stops during a song: silent words run it at their own
    divisors, and a new divisor only takes effect when the counter next
    expires, so a note change completes the half cycle in progress. The
    output flip-flop keeps toggling through silences and mandolin gaps, and
    the first half cycle after one is what is left of the running count, at
    the level the flip-flop has reached.

    Envelope
    --------
    R2 and C2 sit in parallel between ENV and VDD, and MTO swings by the
    voltage on C2. ENV is pulled low for the first base unit of every
    sounding word, and of every tick with the mandolin, which charges C2;
    R2 discharges it. The ENV driver is taken as the resistance that gives
    the datasheet's minimum drive, 500 uA at 0.8 V. R2 and C2 default to the
    datasheet's door bell circuit, 180K and 4.7 uF.

    The 8 x 7 area
    --------------
    Identical on both parts, so fixed family logic rather than song data.
    Entries 1 to 7 are one-hot and cover the seven bit positions exactly once;
    entry 0 is the OR of entries 4 and 5. It is not a tempo table, since the
    tempos come from the melody ROM. Its role is unknown and nothing reads it.

    What is NOT emulated
    --------------------
    - Silent words other than those listed above only take their time, and
      are logged.
    - The organ timbre: no control word selecting it has been seen.

***************************************************************************/

#include "emu.h"
#include "um348x.h"

#include "machine/rescap.h"

#include "multibyte.h"


//**************************************************************************
//  CONSTANTS AND NOTE ROM DECODING
//**************************************************************************

namespace {

constexpr u16 TOTAL_NOTES = 512;
constexpr u8  ROM_ROWS    = 64;
constexpr u8  ROM_GROUPS  = 7;
constexpr u8  REST_TONE   = 3;
constexpr u8  CTRL_TONE   = 1;

// Duration code of the control word that selects the mandolin timbre
constexpr u8  TIMBRE_MANDOLIN = 4;

constexpr u8 SUBCOLUMN_ORDER[8] = { 0, 1, 2, 3, 7, 6, 5, 4 };

constexpr u8  MELODY_SLOTS = 16;

constexpr u16 BASE_UNIT_CYCLES = 1024;

constexpr u8 FIRST_REST_BASE_UNITS = 16;
constexpr u8 END_GAP_BASE_UNITS = 16;

// Duration code -> ticks, every code checked against the UM3481A capture
constexpr u8 DURATION_TICKS[8] = { 2, 3, 15, 4, 1, 8, 12, 6 };

constexpr u8 DEFAULT_TEMPO = 8;

// Tempo set by a silent word, by duration code; 0 where none is known
constexpr u8 CTRL_TEMPO[8] = { 0, 6, 0, 10, 0, 0, 0, 0 };
constexpr u8 REST_TEMPO[8] = { 0, 12, 0, 0, 0, 0, 0, 0 };

// ENV driver, from the datasheet's minimum drive of 500 uA at 0.8 V
constexpr double ENV_DRIVE_RES = 0.8 / 500e-6;

/*  The tone ROM holds one preload value per tone code, addressed by the code
    with its four bits reversed. The tone counter is a seven-bit shift register
    loaded with that value and clocked until it reaches 0x02; the number of
    clocks is the oscillator half-period N, and the tone is clock / (2N). */
u8 tone_divisor(u8 seed)
{
	u8 state = seed;
	for (u8 n = 1; n < 128; n++)
	{
		state = ((state << 1) & 0x7f) | (BIT(state, 6) ^ BIT(state, 5));
		if (state == 0x02)
			return n;
	}
	return 0;
}


u8 decode_word(const u8 *notes, u16 index)
{
	const u8 subcol = SUBCOLUMN_ORDER[(index / ROM_ROWS) & 7];
	const u8 row    = index % ROM_ROWS;

	u8 word = 0;
	for (int g = 0; g < ROM_GROUPS; g++)
		word = (word << 1) | BIT(notes[row * ROM_GROUPS + g], subcol);

	return word & 0x7f;
}

} // anonymous namespace



DEFINE_DEVICE_TYPE(UM3481A, um3481a_device, "um3481a", "UMC UM3481A melody generator")
DEFINE_DEVICE_TYPE(UM34811A, um34811a_device, "um34811a", "UMC UM34811A melody generator")


//**************************************************************************
//  ROM DEFINITIONS
//**************************************************************************

// All from visual decaps, hence the BAD_DUMP

ROM_START( um3481a )
	ROM_REGION( 0x1c0, "notes", 0 )
	ROM_LOAD( "um3481a_main.bin",    0x000, 0x1c0, BAD_DUMP CRC(8eef34d8) SHA1(b400e737ec8e7d694d629457d8909e8320715fe5) )

	ROM_REGION( 0x020, "offsets", 0 ) // 16 entries of 9 bits, padded to 16
	ROM_LOAD( "um3481a_offsets.bin", 0x000, 0x020, BAD_DUMP CRC(a1762be7) SHA1(356c4e0b96df3f8d6ebc78e073ba7f80f2fd4939) )

	ROM_REGION( 0x010, "tones", 0 ) // 16 entries of 7 bits, padded to bytes
	ROM_LOAD( "um3481a_tones.bin",   0x000, 0x010, BAD_DUMP CRC(646cdaef) SHA1(48d45db842e2dd588b58ba6aa656c6496e514d23) )

	ROM_REGION( 0x008, "unknown", 0 ) // 8 entries of 7 bits, padded to bytes; the 8 x 7 area described above
	ROM_LOAD( "unknown.bin",         0x000, 0x008, BAD_DUMP CRC(87a9efc4) SHA1(54ec7dea890dea8fd2aac85d7bee6db3c71d5db9) )
ROM_END

ROM_START( um34811a )
	ROM_REGION( 0x1c0, "notes", 0 )
	ROM_LOAD( "um34811a_main.bin",    0x000, 0x1c0, BAD_DUMP CRC(5871d564) SHA1(4203b6513ad08ece26177778e5defeb862d1a81d) )

	ROM_REGION( 0x020, "offsets", 0 ) // 16 entries of 9 bits, padded to 16
	ROM_LOAD( "um34811a_offsets.bin", 0x000, 0x020, BAD_DUMP CRC(f39aff3c) SHA1(255dcea154ed04c6d1968b09e188ca5fc8821721) )

	ROM_REGION( 0x010, "tones", 0 ) // 16 entries of 7 bits, padded to bytes
	ROM_LOAD( "um34811a_tones.bin",   0x000, 0x010, BAD_DUMP CRC(c3a37f74) SHA1(67eac8c6530c202760d492f3e52c44f9cd183b46) )

	ROM_REGION( 0x008, "unknown", 0 ) // 8 entries of 7 bits, padded to bytes, same as UM3481A
	ROM_LOAD( "unknown.bin",          0x000, 0x008, BAD_DUMP CRC(87a9efc4) SHA1(54ec7dea890dea8fd2aac85d7bee6db3c71d5db9) )
ROM_END


//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

um348x_device::um348x_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, type, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	m_notes(*this, "notes"),
	m_offsets(*this, "offsets"),
	m_tones(*this, "tones"),
	m_stream(nullptr),
	m_divisors{ 0 },
	m_data_end(0),
	m_env_r2(RES_K(180)),
	m_env_c2(CAP_U(4.7)),
	m_env_target(0.0),
	m_env_charge(0.0),
	m_env_decay(0.0),
	m_ce(0),
	m_lp(0),
	m_sl(0),
	m_as(0),
	m_song(0),
	m_playing(false),
	m_sounding(false),
	m_end_gap(false),
	m_note_index(0),
	m_note_start(0),
	m_note_end(0),
	m_tempo(DEFAULT_TEMPO),
	m_mandolin(false),
	m_tick_cycles(0),
	m_word_cycles(0),
	m_divisor(0),
	m_div_count(0),
	m_out(1),
	m_pulse_cycles(0),
	m_env(0.0)
{
}

um3481a_device::um3481a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	um348x_device(mconfig, UM3481A, tag, owner, clock)
{
}

um34811a_device::um34811a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	um348x_device(mconfig, UM34811A, tag, owner, clock)
{
}

const tiny_rom_entry *um3481a_device::device_rom_region() const { return ROM_NAME(um3481a); }
const tiny_rom_entry *um34811a_device::device_rom_region() const { return ROM_NAME(um34811a); }


void um348x_device::decode_tone_rom()
{
	const u8 *const rom = m_tones->base();

	for (u8 code = 0; code < 16; code++)
		m_divisors[code] = tone_divisor(rom[bitswap<4>(code, 0, 1, 2, 3)] & 0x7f);
}


void um348x_device::update_env_rates()
{
	if (!clock())
		return;

	const double dt = 1.0 / clock();
	const double r_charge = (m_env_r2 * ENV_DRIVE_RES) / (m_env_r2 + ENV_DRIVE_RES);

	m_env_target = m_env_r2 / (m_env_r2 + ENV_DRIVE_RES);
	m_env_charge = exp(-dt / (r_charge * m_env_c2));
	m_env_decay = exp(-dt / (m_env_r2 * m_env_c2));
}


//-------------------------------------------------
//  device_start
//-------------------------------------------------

void um348x_device::device_start()
{
	decode_tone_rom();

	// FIXME: unknown what the part does with a pointer into the trailing filler; songs are cut at the last sounding word
	m_data_end = 0;
	for (u16 i = 0; i < TOTAL_NOTES; i++)
	{
		const u8 tone = decode_word(m_notes->base(), i) & 0x0f;
		if (tone != REST_TONE && tone != CTRL_TONE)
			m_data_end = i;
	}

	// One sample per oscillator cycle, so the emulated waveform lines up
	// cycle for cycle with a logic capture of the real part.
	m_stream = stream_alloc(0, 1, clock());
	update_env_rates();

	save_item(NAME(m_ce));
	save_item(NAME(m_lp));
	save_item(NAME(m_sl));
	save_item(NAME(m_as));
	save_item(NAME(m_song));
	save_item(NAME(m_playing));
	save_item(NAME(m_sounding));
	save_item(NAME(m_end_gap));
	save_item(NAME(m_note_index));
	save_item(NAME(m_note_start));
	save_item(NAME(m_note_end));
	save_item(NAME(m_tempo));
	save_item(NAME(m_mandolin));
	save_item(NAME(m_tick_cycles));
	save_item(NAME(m_word_cycles));
	save_item(NAME(m_divisor));
	save_item(NAME(m_div_count));
	save_item(NAME(m_out));
	save_item(NAME(m_pulse_cycles));
	save_item(NAME(m_env));
}


//-------------------------------------------------
//  device_reset
//-------------------------------------------------

void um348x_device::device_reset()
{
	stop();
}


//-------------------------------------------------
//  device_clock_changed
//-------------------------------------------------

void um348x_device::device_clock_changed()
{
	if (clock() == 0)
		return;

	m_stream->update();
	m_stream->set_sample_rate(clock());
	update_env_rates();
}


void um348x_device::stop()
{
	m_playing = false;
	m_sounding = false;
	m_end_gap = false;
	m_divisor = 0;
	m_div_count = 0;
	m_word_cycles = 0;
	m_out = 1;
	m_pulse_cycles = 0;
}


//**************************************************************************
//  PLAYBACK
//**************************************************************************

void um348x_device::ce_w(int state)
{
	state = state ? 1 : 0;

	if (state != m_ce)
	{
		m_stream->update();

		if (state)
		{
			if (!m_lp)
				m_song = 0;

			start_song();
		}
		else
		{
			stop();
		}
	}

	m_ce = state;
}


void um348x_device::lp_w(int state)
{
	state = state ? 1 : 0;

	if (state != m_lp)
	{
		m_stream->update();
		m_lp = state;
	}
}


void um348x_device::sl_w(int state)
{
	state = state ? 1 : 0;

	if (state && !m_sl)
	{
		m_stream->update();
		next_song();

		if (m_ce)
			start_song();
	}

	m_sl = state;
}


void um348x_device::as_w(int state)
{
	state = state ? 1 : 0;

	if (state != m_as)
	{
		m_stream->update();
		m_as = state;
	}
}


u16 um348x_device::melody_start(u8 melody) const
{
	return get_u16be(&m_offsets->base()[melody * 2]);
}


// A song whose pointer addresses the trailing filler stays silent
void um348x_device::start_song()
{
	const u16 start = melody_start(m_song);
	u16 end = (m_song + 1 < MELODY_SLOTS) ? melody_start(m_song + 1) : TOTAL_NOTES;

	if (end <= start || end > TOTAL_NOTES)
		end = TOTAL_NOTES;
	if (end > u16(m_data_end + 1))
		end = m_data_end + 1;

	m_end_gap = false;

	if (start > m_data_end)
	{
		stop();
		return;
	}

	m_tempo = DEFAULT_TEMPO;
	m_mandolin = false;

	m_note_start = start;
	m_note_end = end;
	m_playing = true;
	start_word(start);
}


void um348x_device::next_song()
{
	m_song = (m_song + 1) & (MELODY_SLOTS - 1);
}


void um348x_device::start_word(u16 index)
{
	const u8 word = decode_word(m_notes->base(), index);
	const u8 duration = (word >> 4) & 0x07;
	const u8 tone = word & 0x0f;

	m_note_index = index;
	m_tick_cycles = 0;

	if ((index == m_note_start) && (tone == REST_TONE))
	{
		m_word_cycles = FIRST_REST_BASE_UNITS * BASE_UNIT_CYCLES;
	}
	else
	{
		if (tone == REST_TONE || tone == CTRL_TONE)
		{
			const u8 tempo = (tone == CTRL_TONE) ? CTRL_TEMPO[duration] : REST_TEMPO[duration];

			if (tempo)
				m_tempo = tempo;
			else if ((tone == CTRL_TONE) && (duration == TIMBRE_MANDOLIN))
				m_mandolin = true;
			else
				logerror("Unknown control word %02X at %u\n", word, index);
		}

		m_word_cycles = u32(DURATION_TICKS[duration]) * m_tempo * BASE_UNIT_CYCLES;
	}

	// The counter is only loaded when the part starts; a new divisor waits for it to expire
	m_divisor = m_divisors[tone];
	if (!m_div_count)
		m_div_count = m_divisor;

	// The timbre pulse comes with every sounding word
	m_sounding = (tone != REST_TONE) && (tone != CTRL_TONE);
	m_pulse_cycles = m_sounding ? BASE_UNIT_CYCLES : 0;
}


void um348x_device::advance_word()
{
	if (m_end_gap)
	{
		m_end_gap = false;
	}
	else
	{
		const u16 next = m_note_index + 1;

		if (next < m_note_end)
		{
			start_word(next);
			return;
		}

		if (!m_lp)
		{
			next_song();

			if (m_song && (melody_start(m_song) <= m_data_end))
			{
				start_song();
			}
			else
			{
				// The list closes with a silence before stopping or repeating
				m_song = 0;
				m_end_gap = true;
				m_sounding = false;
				m_pulse_cycles = 0;
				m_word_cycles = END_GAP_BASE_UNITS * BASE_UNIT_CYCLES;
			}
			return;
		}
	}

	if (m_as)
		start_song();
	else
		stop();
}


//-------------------------------------------------
//  sound_stream_update
//-------------------------------------------------

void um348x_device::sound_stream_update(sound_stream &stream)
{
	for (int sampindex = 0; sampindex < stream.samples(); sampindex++)
	{
		if (!m_playing)
		{
			m_env *= m_env_decay;
			continue;
		}

		if (m_div_count && (--m_div_count == 0))
		{
			m_div_count = m_divisor;
			m_out = -m_out;
		}

		// ENV is pulled low during the timbre pulse, charging C2
		const bool pulse = m_pulse_cycles != 0;
		if (pulse)
		{
			m_pulse_cycles--;
			m_env = m_env_target + (m_env - m_env_target) * m_env_charge;
		}
		else
		{
			m_env *= m_env_decay;
		}

		// The mandolin only sounds during the pulse at the start of each tick
		if (m_sounding && (pulse || !m_mandolin))
			stream.put(0, sampindex, sound_stream::sample_t(m_out * m_env * 0.5));

		if (m_mandolin && (++m_tick_cycles == m_tempo * BASE_UNIT_CYCLES))
		{
			m_tick_cycles = 0;
			if (m_sounding)
				m_pulse_cycles = BASE_UNIT_CYCLES;
		}

		if (--m_word_cycles == 0)
			advance_word();
	}

	// Keep a long discharge out of denormals
	if (m_env < 1e-6)
		m_env = 0.0;
}
