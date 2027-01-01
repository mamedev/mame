// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Scott Stone, Couriersud, Felipe Sanches, Andrei I. Holub
/***************************************************************************

 Atari / Kee Games Driver - Discrete Games made in the 1970's


 Atari / Kee Games List (except for most Pong games) - Data based, in part from:

 - "Andy's collection of Bronzeage Atari Video Arcade PCBs"
 http://www.andysarcade.net/personal/bronzeage/index.htm

 - "Atari's Technical Manual Log"
 http://www.atarigames.com/manuals.txt

 Suspected "same games" are grouped together.  These are usually the exact same game but different cabinet/name.


 Technical Manual #s      Game Name(s)                                                    Atari Part #'s                     Data      PROM/ROM Chip Numbers
 -----------------------+---------------------------------------------------------------+----------------------------------+---------+---------------------------------------
 TM-025                   Anti-Aircraft (1975)                                            A000951                            YES       003127
 TM-048                   Crash 'N Score/Stock Car (1975)                                 A004256                            YES       003186(x2), 003187(x2), 004248, 004247
 TM-030                   Crossfire (1975)                                                A003022                            NO?
 TM-022                   Elimination! (1973)                                             A000845                            NO
 TM-035                   Goal IV (1975)                                                  A000823                            NO
 TM-016,029               Gotcha/Color Gotcha (1973)                                      A000816                            NO
 TM-003,005,011,020,029   Gran Trak 10/Trak 10/Formula K (1974)                           A000872,A000872 K3RT               YES       74186 Racetrack Prom (K5)
 TM-004,021               Gran Trak 20/Trak 20/Twin Racer (1974)                          A001791(RT20),A001793(A20-K4DRTA)  YES       74186 Racetrack prom (K5)
 TM-028                   Hi-Way/Highway (1975)                                           A003211                            NO
 TM-055                   Indy 4 (1976)                                                   A003000,A006268,A006270            YES       003186, 003187, 005502-01, 05503-01
 TM-026                   Indy 800 (1975)                                                 A003000,A003170,A003182            YES       003186-003189 (4)
                                                                                          A003184,A003191,A003198,A003199
 TM-027,052               Jet Fighter/Jet Fighter Cocktail/Launch Aircraft (1975)         A004254,A004255                    YES       004250-004252, 004253-01 to 03 (3)
 TM-077                   Le Mans (1976)                                                  A005844,A005845                    YES       005837-01, 005838-01, 005839-01
 TM-040                   Outlaw (1976)                                                   A003213                            YES       003323 - ROM (8205 @ J4)
 TM-007                   Pin Pong (1974)                                                 A001660                            NO
 TM-019                   Pursuit (1975)                                                  K8P-B 90128                        NO
 TM-012,029,034           Quadrapong (1974)                                               A000845                            NO
 TM-009                   Qwak!/Quack (1974)                                              A000937,A000953                    YES       72074/37-2530N (K9)
 TM-047                   Shark JAWS (1975)                                               A003806                            YES       004182, 004183
 TM-008,029               Space Race (1973)                                               A000803                            NO
 TM-046                   Steeplechase/Astroturf (1975)                                   A003750                            YES       003774 ROM Bugle (C8), 003773-01 "A" Horse (C4), 003773-02 "B" Horse (D4)
 TM-057                   Stunt Cycle (1976)                                              A004128                            YES       004275 ROM Motorcycle/Bus (1F), 004811 ROM Score Translator (D7)
 TM-010,036               Tank/Tank Cocktail (1974)                                       A003111 (K5T-F 90124)              YES       90-2006 004800SD Tank Rom (K10)
 TM-049                   Tank II (1975)                                                  K5T-F 90124                        YES       90-2006
 TM-002                   Touch-Me (1974)                                                 ???????                            NO
 TM-006,017,029           World Cup/World Cup Football/Coupe du Monde/Coup Franc (1974)   A000823                            NO

 - Not Known to be released or produced, but at least announced.

 TM-0??                   Arcade Driver/Driver 1st Person (Not Produced/Released) (1974-75?)
 TM-018                   Dodgeball/Dodgem (Not Produced/Released) (1975)
 TM-024                   Qwakers (Not Produced/Released) (1975) (Kee Games clone of Qwak!?) - A bare PCB has been found marked QWAKERS A000950 ATARI (c)75

 - Information (current as of 27 Mar. 2019) on what logic chips (and some analog parts) are still needed to be emulated in the
   netlist system per-game:

TM-057 (Stunt Cycle)
   1N751A Zener Diode
   1N752A Zener Diode

***************************************************************************/

#include "emu.h"

#include "nl_crashnscore.h"
#include "nl_gtrak10.h"
#include "nl_indy4.h"
#include "nl_stuntcyc.h"
#include "nl_tank.h"

#include "machine/netlist.h"
#include "video/fixfreq.h"

#include "screen.h"
#include "speaker.h"

#include "netlist/devices/net_lib.h"
#include "netlist/nl_setup.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
//  Analog part of the car board sound section (car PCB schematic, sheet 2).
//  The logic around it is in the netlist; this device takes its outputs:
//
//    B4.11, B4.8, A4.12 --100K----+     B4 QB/QD (7492) and A4 QA (7490)
//    H1.6 (horn) --------10K----+-- N -- C12 0.1u -- GND
//                                |
//    screech (D5-14) -----1M----+-- P -- C14 0.1u --+--(-) \       +-- R28 10K -- S -- C9 0.1u -- LM380 x50 -- speaker
//    crunch (D5-7) -------10K---+                 POT1 (+) /       |
//                                                                   |         R44 10K (F4.4), R43 3.3K (F4.2),
//    F4.10 (attract) --------------------------------------------+         R42 1.5K (F4.12) to ground
//
//  N low-passes the motor and horn, P adds screech and crunch. The LM324
//  around C14 and POT1 is a high-pass with the gain POT1 / (R26 | R39 |
//  R27). POT1 is set so that the horn alone makes the manual's 0.75 V
//  peak to peak at D5-8: 7.7K with the horn pattern of a board at full
//  speed.
//  The shunts are the four-position master volume switch; F4.10 mutes the
//  attract mode.
//
//  Screech: relaxation oscillator D5-14 on C11 0.1u and R38 12K; R37 33K
//  to +5 V and R18 100K from the output give the thresholds 3.79 / 7.11 V
//  (about 790 Hz). F4.8 (7406) holds C11 discharged while there is no
//  skid and the output rests high. The noise source D5-1 reaches the
//  threshold node through C13 0.1u and R19 100K.
//
//  Crunch: CR5 discharges C16 5u when CRASH-bar goes low; C16 recharges
//  through R41 220K and Q2 shunts the noise until it passes 2 V again
//  (about 0.65 s).
//
//  The noise source is the emitter-base avalanche of the transistor,
//  amplified by an op-amp whose gain rises above the C17 corner until the
//  LM324 runs out of gain near a kilohertz; it is modelled as white noise
//  behind a one-pole low-pass at 1 kHz. A linear analysis of the stage
//  (R20 100K, C17 10u) gives about a millivolt, which would make the
//  crunch inaudible although the manual lists it as one of the four
//  sounds, so the level is a guess, not a measurement: 0.9 V rms at the
//  output, which puts the crunch about 6 dB above the engine of a car at
//  full speed.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
//  Noise source of the car boards (D5-1 of Indy 4, C11-1 of Crash 'N
//  Score), see the notes above: white noise behind a one-pole low-pass.
// ---------------------------------------------------------------------------
class noise_source
{
public:
	void init(double sample_rate, double rms) ATTR_COLD;
	double step(running_machine &machine, double &lp) const;

private:
	static constexpr double CORNER = 1e3;       // Hz
	static constexpr double ONE = 1.0 / 4294967296.0;

	double m_k = 0.0;       // low-pass coefficient 1 - exp(-corner/sample_rate)
	double m_drive = 0.0;   // input amplitude for the given rms
};

void noise_source::init(double sample_rate, double rms)
{
	// one pole; the input is a triangle of variance 1/6, so the output has
	// variance (drive^2 / 6) * k / (2 - k)
	m_k = -std::expm1(-2.0 * std::numbers::pi * CORNER / sample_rate);
	m_drive = rms * std::sqrt(6.0 * (2.0 - m_k) / m_k);
}

double noise_source::step(running_machine &machine, double &lp) const
{
	// two uniforms make a triangle of variance 1/6
	const double x = m_drive * (double(machine.rand()) * ONE + double(machine.rand()) * ONE - 1.0);
	lp += (x - lp) * m_k;
	return lp;
}

// constants and event-timing helpers shared by the Indy 4 and Crash 'n Score
// analog sound stages (identical screech relaxation oscillator and crunch RC)
namespace atari_sound {

constexpr double TAU_38 = 12e3 * 0.1e-6;
constexpr double VTH_HI = 7.11;
constexpr double VTH_LO = 3.79;
constexpr double K_NOISE = 10e-6 / (1.0 / 33e3 + 20e-6);
constexpr double TAU_P = (100e3 + 1.0 / (1.0 / 33e3 + 10e-6)) * 0.1e-6;
constexpr double TAU_C = 220e3 * 5e-6;
constexpr double CRUNCH_ON = 1.9;
constexpr double VOH_TTL = 3.5;
constexpr double VOL_TTL = 0.2;
constexpr double VOH_AMP = 13.5;
constexpr double VOL_AMP = 0.1;
constexpr double K_DIVIDER = 15.0 / 115.0;
constexpr double NEVER = 1e30;
constexpr double EPS = 1e-12;

inline double screech_threshold(bool yhigh, double pert)
{
	return (yhigh ? VTH_HI : VTH_LO) + K_NOISE * pert;
}

inline double screech_next_time(bool enabled, bool yhigh, double vint, double pert)
{
	if (!enabled)
		return NEVER;
	const double p2 = screech_threshold(yhigh, pert);
	if (yhigh)
		return (p2 >= VOH_AMP) ? NEVER : (vint >= p2) ? 0.0 : TAU_38 * std::log((VOH_AMP - vint) / (VOH_AMP - p2));
	else
		return (p2 <= VOL_AMP) ? NEVER : (vint <= p2) ? 0.0 : TAU_38 * std::log((vint - VOL_AMP) / (p2 - VOL_AMP));
}

inline double crunch_next_time(bool crash_n, double vcap)
{
	return (crash_n && vcap < CRUNCH_ON)
		? TAU_C * std::log((VOH_TTL - vcap) / (VOH_TTL - CRUNCH_ON)) : NEVER;
}

} // namespace atari_sound

class indy4_sound_device : public device_t, public device_sound_interface
{
public:
	static constexpr u32 BOARDS = 4;

	// netlist signals, one set per board
	enum
	{
		SIG_MOTOR0,     // B4.11: 7492 QB, motor clock, one clock high in three
		SIG_MOTOR1,     // B4.8:  7492 QD, motor clock /6, square
		SIG_MOTOR2,     // A4.12: 7490 QA, motor clock /4
		SIG_HORN,       // H1.6
		SIG_SCREECH,    // F4.8:  high while there is a skid
		SIG_CRASHn,     // H1.8
		SIG_MUTE,       // F4.10: low in the attract mode
		SIG_ATT0,       // F4.4:  low puts R44 10K to ground
		SIG_ATT1,       // F4.2:  low puts R43 3.3K to ground
		SIG_ATT2,       // F4.12: low puts R42 1.5K to ground
		SIG_COUNT
	};

	indy4_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// the netlist logic outputs arrive here, in time order
	template <u32 Board, u32 Signal>
	void input(const int data, const attotime &time)
	{
		m_events[Board].push_back(event_t{ u8(Signal), u8(data != 0), time });
	}

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_pre_save() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	// conductances in siemens, times in seconds
	static constexpr double G_R14 = 10e-6; // R14, R16, R17
	static constexpr double G_R23 = 100e-6; // horn
	static constexpr double G_R26 = 100e-6; // N to P
	static constexpr double G_R39 = 1e-6; // screech
	static constexpr double G_R27 = 100e-6; // crunch
	static constexpr double G_P = G_R26 + G_R39 + G_R27;
	static constexpr double K_P = G_R26 / G_P; // P's share of the load on N
	static constexpr double G_N = 3 * G_R14 + G_R23 + (G_R27 + G_R39) * K_P;
	static constexpr double TAU_N = 0.1e-6 / G_N; // C12
	static constexpr double TAU_D = 0.1e-6 / G_P; // C14 against the source resistance of P
	static constexpr double K_MIX = 7.7e3 * G_P; // POT1: 0.75 V peak to peak with the horn on
	static constexpr double TAU_380 = 150e3 * 0.1e-6; // LM380 input: C9
	static constexpr double NOISE_RMS = 0.9; // volts at the noise source, a guess: the crunch 6 dB above the engine at full speed

	struct event_t
	{
		u8 signal;
		u8 value;
		attotime time;
	};

	// one car board
	struct board_t
	{
		u32 sig = 0; // latched logic inputs, one bit per signal
		double vn = 0.0; // node N
		double lp = 0.0; // low-pass state behind C14
		double vint = 0.3; // screech timing capacitor C11
		double pert = 0.0; // noise at the screech threshold node, around rest
		double vc16 = 3.5; // crunch timing capacitor
		double vc9 = 0.2; // LM380 input coupling
		double t_screech = atari_sound::NEVER; // seconds until the screech comparator flips
		double noise_v = 0.0; // noise source output
		double noise_lp = 0.0; // its low-pass state
		double t_crunch = atari_sound::NEVER; // seconds until C16 passes the crunch threshold
		bool yhigh = true; // screech output
		bool q2on = true; // crunch shunt
	};

	// exp(-h/tau) of the time constants for a sub-step of length h
	struct step_t
	{
		double eN, eD, eP, eC, e38, e380;
	};

	void apply(board_t &bd, event_t const &ev);
	void schedule(board_t &bd);
	double advance(board_t &bd, double h, step_t const &e);
	double run_board(u32 b, attotime const &start, attotime const &end, std::size_t &done);
	step_t factors(double h);

	static double source_v(board_t const &bd, u32 signal) { return BIT(bd.sig, signal) ? atari_sound::VOH_TTL : atari_sound::VOL_TTL; }
	static double screech_v(board_t const &bd) { return bd.yhigh ? atari_sound::VOH_AMP : atari_sound::VOL_AMP; }
	static double crunch_v(board_t const &bd);
	static double target_n(board_t const &bd);
	static double node_p(board_t const &bd);
	static double threshold(board_t const &bd) { return atari_sound::screech_threshold(bd.yhigh, bd.pert); }
	static double attenuation(board_t const &bd);

	sound_stream *m_stream;
	board_t m_board[BOARDS];
	std::vector<event_t> m_events[BOARDS];
	double m_cache_h;
	step_t m_cache;
	noise_source m_noise;
};

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(INDY4_SOUND, indy4_sound_device, indy4_sound_device, "indy4_sound", "Indy 4 car board sound")

namespace {

indy4_sound_device::indy4_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, INDY4_SOUND, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_stream(nullptr)
	, m_cache_h(-1.0)
	, m_cache{}
{
}

void indy4_sound_device::device_start()
{
	m_stream = stream_alloc(0, BOARDS, machine().sample_rate());

	save_item(STRUCT_MEMBER(m_board, sig));
	save_item(STRUCT_MEMBER(m_board, vn));
	save_item(STRUCT_MEMBER(m_board, lp));
	save_item(STRUCT_MEMBER(m_board, vint));
	save_item(STRUCT_MEMBER(m_board, pert));
	save_item(STRUCT_MEMBER(m_board, vc16));
	save_item(STRUCT_MEMBER(m_board, vc9));
	save_item(STRUCT_MEMBER(m_board, t_screech));
	save_item(STRUCT_MEMBER(m_board, noise_v));
	save_item(STRUCT_MEMBER(m_board, noise_lp));
	save_item(STRUCT_MEMBER(m_board, t_crunch));
	save_item(STRUCT_MEMBER(m_board, yhigh));
	save_item(STRUCT_MEMBER(m_board, q2on));

	m_noise.init(machine().sample_rate(), NOISE_RMS);

	for (auto &events : m_events)
		events.reserve(64);

	// power on: attract mode, counters held in reset, horn released, no skid, no crash
	for (auto &bd : m_board)
	{
		bd = board_t();
		bd.sig = (1U << SIG_HORN) | (1U << SIG_CRASHn) | (1U << SIG_ATT0) | (1U << SIG_ATT1) | (1U << SIG_ATT2);
		bd.vn = target_n(bd);
		bd.lp = node_p(bd);
		bd.vc9 = atari_sound::VOL_TTL;
		schedule(bd);
	}
}

void indy4_sound_device::device_pre_save()
{
	// flush queued events up to the sample boundary, then fold any sub-sample
	// tail into the saved board state so transitions are never lost on load
	m_stream->update();
	for (u32 b = 0; b < BOARDS; b++)
	{
		if (!m_events[b].empty())
		{
			for (event_t const &ev : m_events[b])
				apply(m_board[b], ev);
			schedule(m_board[b]);
			m_events[b].clear();
		}
	}
}

void indy4_sound_device::device_post_load()
{
	for (auto &events : m_events)
		events.clear();
}

void indy4_sound_device::sound_stream_update(sound_stream &stream)
{
	attotime start = stream.start_time();
	const attotime period = stream.sample_period();
	std::size_t done[BOARDS] = {};
	for (int i = 0; i < stream.samples(); i++, start += period)
	{
		for (u32 b = 0; b < BOARDS; b++)
			stream.put(b, i, float(run_board(b, start, start + period, done[b])));
	}
	for (u32 b = 0; b < BOARDS; b++)
		m_events[b].erase(m_events[b].begin(), m_events[b].begin() + std::ptrdiff_t(done[b]));
}

// one sample of one board, [start, end): the netlist events and the internal
// ones split it into steps of constant inputs
double indy4_sound_device::run_board(u32 b, attotime const &start, attotime const &end, std::size_t &done)
{
	board_t &bd(m_board[b]);
	std::vector<event_t> &events(m_events[b]);
	const double h_sample = (end - start).as_double();
	const step_t full = factors(h_sample);
	attotime now = start;
	double remaining = h_sample;
	double acc = 0.0;             // integral of the LM380 input over the sample

	// the noise source runs in play only; its new value reaches P with the
	// next step and the screech threshold node through C13
	const double noise = BIT(bd.sig, SIG_MUTE) ? m_noise.step(machine(), bd.noise_lp) : 0.0;
	bd.pert += noise - bd.noise_v;
	bd.noise_v = noise;
	if (bd.t_screech != atari_sound::NEVER)
		schedule(bd);

	for (;;)
	{
		bool changed = false;

		// logic events due now
		while (done < events.size() && (events[done].time - now).as_double() <= 4e-18)
		{
			apply(bd, events[done++]);
			changed = true;
		}
		if (changed)
		{
			schedule(bd);
			changed = false;
		}

		// next boundary: the end of the sample, a logic event or an internal one
		double h = remaining;
		if (done < events.size())
			h = std::min(h, (events[done].time - now).as_double());
		h = std::min({ h, bd.t_screech, bd.t_crunch });

		if (h > 0.0)
		{
			acc += advance(bd, h, factors(h));
			now += attotime::from_double(h);
			remaining -= h;
		}

		if (bd.t_screech <= atari_sound::EPS)
		{
			bd.vint = threshold(bd);
			bd.yhigh = !bd.yhigh;
			changed = true;
		}
		if (bd.t_crunch <= atari_sound::EPS)
		{
			bd.q2on = true;
			changed = true;
		}
		if (changed)
			schedule(bd);

		if (remaining <= atari_sound::EPS)
			break;
	}

	// LM380: input high-pass, gain 50, +/-7 V swing; full scale is half of it
	const double vs = acc / h_sample;
	const double ein = vs - bd.vc9;
	bd.vc9 = vs - ein * full.e380;
	return std::clamp(50.0 * ein * TAU_380 * (1.0 - full.e380) / h_sample, -7.0, 7.0) * (0.5 / 7.0);
}

// the linear parts over a step of length h with constant inputs; returns the
// integral of the attenuated mixer output
double indy4_sound_device::advance(board_t &bd, double h, step_t const &e)
{
	// node N towards its target, P held at its value at the start of the step
	const double vt = target_n(bd);
	const double x = node_p(bd);
	const double d = x - bd.lp;
	bd.vn = vt + (bd.vn - vt) * e.eN;
	bd.lp = x - d * e.eD;

	// the mixer output around 7.5 V through the attenuator; F4.10 grounds it
	double acc = -K_MIX * d * TAU_D * (1.0 - e.eD);
	acc = BIT(bd.sig, SIG_MUTE) ? (7.5 * h + acc) * attenuation(bd) : atari_sound::VOL_TTL * h;

	bd.pert *= e.eP;

	const double vt16 = source_v(bd, SIG_CRASHn);
	bd.vc16 = vt16 + (bd.vc16 - vt16) * e.eC;

	// C11 moves between the clamp level and the screech output level
	const double v11 = bd.yhigh ? atari_sound::VOH_AMP : atari_sound::VOL_AMP;
	bd.vint = BIT(bd.sig, SIG_SCREECH) ? v11 + (bd.vint - v11) * e.e38 : 0.3;

	bd.t_screech -= h;
	bd.t_crunch -= h;
	return acc;
}

void indy4_sound_device::apply(board_t &bd, event_t const &ev)
{
	const u32 bit = 1U << ev.signal;
	bd.sig = ev.value ? (bd.sig | bit) : (bd.sig & ~bit);

	switch (ev.signal)
	{
	case SIG_SCREECH:
		// F4.8 holds C11 discharged and the output high
		if (!ev.value)
		{
			bd.vint = 0.3;
			bd.yhigh = true;
		}
		break;
	case SIG_CRASHn:
		// CR5 discharges C16 to a diode drop above the low level
		if (!ev.value)
			bd.vc16 = std::min(bd.vc16, 0.8);
		bd.q2on = bd.vc16 >= atari_sound::CRUNCH_ON;
		break;
	default:
		break;
	}
}

// times until the screech comparator and the crunch threshold change state
// again
void indy4_sound_device::schedule(board_t &bd)
{
	bd.t_screech = atari_sound::screech_next_time(BIT(bd.sig, SIG_SCREECH), bd.yhigh, bd.vint, bd.pert);
	// C16 recharges through R41 until Q2 conducts again
	bd.t_crunch = atari_sound::crunch_next_time(BIT(bd.sig, SIG_CRASHn), bd.vc16);
}

indy4_sound_device::step_t indy4_sound_device::factors(double h)
{
	if (h != m_cache_h)
	{
		m_cache_h = h;
		m_cache = step_t{ std::exp(-h / TAU_N), std::exp(-h / TAU_D), std::exp(-h / atari_sound::TAU_P), std::exp(-h / atari_sound::TAU_C), std::exp(-h / atari_sound::TAU_38), std::exp(-h / TAU_380) };
	}
	return m_cache;
}

double indy4_sound_device::crunch_v(board_t const &bd)
{
	// Q2 saturates; otherwise R48 15K and R15 100K divide the noise
	return bd.q2on ? atari_sound::VOL_AMP : bd.noise_v * atari_sound::K_DIVIDER;
}
double indy4_sound_device::target_n(board_t const &bd)
{
	const double motors = G_R14 * (source_v(bd, SIG_MOTOR0) + source_v(bd, SIG_MOTOR1) + source_v(bd, SIG_MOTOR2));
	return (motors + G_R23 * source_v(bd, SIG_HORN) + K_P * (screech_v(bd) * G_R39 + crunch_v(bd) * G_R27)) / G_N;
}

double indy4_sound_device::node_p(board_t const &bd)
{
	return (bd.vn * G_R26 + screech_v(bd) * G_R39 + crunch_v(bd) * G_R27) / G_P;
}

double indy4_sound_device::attenuation(board_t const &bd)
{
	const double g = (BIT(bd.sig, SIG_ATT0) ? 0.0 : 1.0 / 10e3)    // F4.4 low: R44 to ground
		+ (BIT(bd.sig, SIG_ATT1) ? 0.0 : 1.0 / 3.3e3)               // F4.2 low: R43 to ground
		+ (BIT(bd.sig, SIG_ATT2) ? 0.0 : 1.0 / 1.5e3);              // F4.12 low: R42 to ground
	return 1.0 / (1.0 + 10e3 * g);
}

// ---------------------------------------------------------------------------
//  Analog part of the sound sections of Crash 'N Score (PCB schematic, sheets
//  3 and 4).  The logic around them is in the netlist; this device takes its
//  outputs, one set per speaker:
//
//    B9.8, B9.11, B8.12 --100K----+-- MOTOR I -- R122 10K --+   B9 QD/QB (7492) and B8 QA (7490)
//    crunch buffer (C11.7) ------ R110 10K -----------------+-- S -- C62 0.1u --(-) \       +-- R105 10K -- M -- C54 1u --+
//    FREE GAME TONE (MN1.6) ----- R123 56K -----------------+         7.5V (R111 | R112)   >----+                            |
//    SCORE TONE (F3.8) ---------- R124 100K ----------------+                            (+)   ^  R109 10K pot             LM380 x50 -- C66 500u -- speaker
//    screech (C11.14) ------------- R125 1M ---------------+
//
//  M is grounded by the open collector of L10.10 while ATTRACT is high.
//  Speaker 2 has the same stage with K9.8, K9.11, K8.12, R56, its own
//  screech and crunch, muted by L10.4 in attract and in a one player game.
//
//  The LM324 section (pins 8/9/10) is an inverting summing amplifier: C62
//  and the feedback pot R109 (R57) connect to the inverting input pin 9
//  (3IN-) while R111/R112 bias the non-inverting input pin 10 (3IN+) at
//  7.5 V (the Indy 4 mixer D5 is wired the same way).  S is a virtual
//  ground at 7.5 V, the output sits around 7.5 V and moves by -R109 times
//  the sum of the branch currents, which C62 lets decay with tau = C62 / G.
//  R109 and R57 are set to 4.2K: the score tone alone then reaches full
//  scale of the LM380.
//
//  Screech: relaxation oscillator C11-14 on C52 0.1u and R114 12K; R107 33K
//  to +5 V and R113 100K from the output give the thresholds 3.79 / 7.11 V
//  (about 790 Hz).  L10.12 holds C52 discharged while there is no skid and
//  the output rests high.  The noise source C11-1 reaches the threshold node
//  through C51 0.1u and R106 100K.
//
//  Crunch: D24 discharges C46 5u when CRASH-bar goes low; C46 recharges
//  through R97 220K and Q3 shunts the noise until it passes 2 V again (about
//  0.65 s).  The noise source is modelled as in the Indy 4 driver: white
//  noise behind a 1 kHz low-pass. The level is a guess: 0.9 V rms in the
//  Indy 4 driver puts the crunch 6 dB above its engine; 1.4 V here, where
//  the engine edges reach the mixer unsmoothed, about the level of the
//  engine at full speed.
// ---------------------------------------------------------------------------

class crashnscore_sound_device : public device_t, public device_sound_interface
{
public:
	static constexpr u32 CHANNELS = 2;   // speaker 1 (car I and the tones), speaker 2 (car II)

	// netlist signals, one set per speaker
	enum
	{
		SIG_MOTOR0,     // B9.8 (K9.8):   7492 QD, motor clock /6, square
		SIG_MOTOR1,     // B9.11 (K9.11): 7492 QB, motor clock, one clock high in three
		SIG_MOTOR2,     // B8.12 (K8.12): 7490 QA, motor clock /4
		SIG_FREE,       // MN1.6: FREE GAME TONE, speaker 1 only
		SIG_SCORE,      // F3.8:  SCORE TONE, speaker 1 only
		SIG_SCREECH,    // L10.12 (L10.2): 7406, high while there is a skid
		SIG_CRASHn,     // B5.8 (K5.8): CRASH-bar
		SIG_MUTE,       // L10.10 (L10.4): 7406, low grounds M
		SIG_COUNT
	};

	crashnscore_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// the netlist logic outputs arrive here, in time order
	template <u32 Channel, u32 Signal>
	void input(const int data, const attotime &time)
	{
		m_events[Channel].push_back(event_t{ u8(Signal), u8(data != 0), time });
	}

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_pre_save() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	// conductances in siemens, times in seconds
	static constexpr double G_CRUNCH = 100e-6; // R110
	static constexpr double G_MOTOR = 1.0 / ((100e3 / 3 + 10e3) * 3); // R115..R117 at the MOTOR node, R122 to S
	static constexpr double G_FREE = 1.0 / 56e3; // R123
	static constexpr double G_SCORE = 10e-6; // R124
	static constexpr double G_SCREECH = 1e-6; // R125
	static constexpr double G_SUM[CHANNELS] =
	{
		G_CRUNCH + 3 * G_MOTOR + G_FREE + G_SCORE + G_SCREECH, G_CRUNCH + 3 * G_MOTOR + G_SCREECH
	};
	static constexpr double R_POT = 4.2e3; // R109, R57
	static constexpr double TAU_62[CHANNELS] = { 0.1e-6 / G_SUM[0], 0.1e-6 / G_SUM[1] }; // C62 against the summing resistors
	static constexpr double K_INPUT = 150e3 / (150e3 + 10e3); // LM380 input against R105
	static constexpr double TAU_54 = (150e3 + 10e3) * 1e-6; // C54
	static constexpr double TAU_66 = 500e-6 * 8.0; // C66, 8 ohm speaker
	static constexpr double NOISE_RMS = 1.4; // volts at the noise source, a guess
	static constexpr double VREF = 7.5; // R111, R112

	struct event_t
	{
		u8 signal;
		u8 value;
		attotime time;
	};

	// one speaker
	struct channel_t
	{
		u32 sig = 0; // latched logic inputs, one bit per signal
		double v = 0.0; // output of the volume stage around 7.5 V
		double vint = 0.3; // screech timing capacitor C52
		double pert = 0.0; // noise at the screech threshold node, around rest
		double vc46 = 3.5; // crunch timing capacitor
		double vc54 = atari_sound::VOL_TTL; // LM380 input coupling, M sits at the muted level at power on
		double vc66 = 0.0; // output coupling
		double t_screech = atari_sound::NEVER; // seconds until the screech comparator flips
		double noise_v = 0.0; // noise source output
		double noise_lp = 0.0; // its low-pass state
		double t_crunch = atari_sound::NEVER; // seconds until C46 passes the crunch threshold
		bool yhigh = true; // screech output
		bool q3on = true; // crunch shunt
	};

	// exp(-h/tau) of the time constants for a sub-step of length h
	struct step_t
	{
		double e62[CHANNELS], e54, e66, eC, e38, eP;
	};

	void apply(channel_t &bd, event_t const &ev);
	void schedule(channel_t &bd);
	double advance(channel_t &bd, u32 c, double h, step_t const &e);
	double run_channel(u32 c, attotime const &start, attotime const &end, std::size_t &done);
	step_t factors(double h);

	static void relevel(channel_t &bd, double g, double dv) { bd.v -= R_POT * g * dv; }
	static double source_v(channel_t const &bd, u32 signal) { return BIT(bd.sig, signal) ? atari_sound::VOH_TTL : atari_sound::VOL_TTL; }
	static double screech_v(channel_t const &bd) { return bd.yhigh ? atari_sound::VOH_AMP : atari_sound::VOL_AMP; }
	static double crunch_v(channel_t const &bd);
	static double threshold(channel_t const &bd) { return atari_sound::screech_threshold(bd.yhigh, bd.pert); }

	sound_stream *m_stream;
	channel_t m_channel[CHANNELS];
	std::vector<event_t> m_events[CHANNELS];
	double m_cache_h;
	step_t m_cache;
	noise_source m_noise;
};

} // anonymous namespace

DEFINE_DEVICE_TYPE_PRIVATE(CRASHNSCORE_SOUND, crashnscore_sound_device, crashnscore_sound_device, "crashnscore_sound", "Crash 'n Score sound")

namespace {

crashnscore_sound_device::crashnscore_sound_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, CRASHNSCORE_SOUND, tag, owner, clock)
	, device_sound_interface(mconfig, *this)
	, m_stream(nullptr)
	, m_cache_h(-1.0)
	, m_cache{}
{
}

void crashnscore_sound_device::device_start()
{
	m_stream = stream_alloc(0, CHANNELS, machine().sample_rate());

	save_item(STRUCT_MEMBER(m_channel, sig));
	save_item(STRUCT_MEMBER(m_channel, v));
	save_item(STRUCT_MEMBER(m_channel, vint));
	save_item(STRUCT_MEMBER(m_channel, pert));
	save_item(STRUCT_MEMBER(m_channel, vc46));
	save_item(STRUCT_MEMBER(m_channel, vc54));
	save_item(STRUCT_MEMBER(m_channel, vc66));
	save_item(STRUCT_MEMBER(m_channel, t_screech));
	save_item(STRUCT_MEMBER(m_channel, noise_v));
	save_item(STRUCT_MEMBER(m_channel, noise_lp));
	save_item(STRUCT_MEMBER(m_channel, t_crunch));
	save_item(STRUCT_MEMBER(m_channel, yhigh));
	save_item(STRUCT_MEMBER(m_channel, q3on));

	m_noise.init(machine().sample_rate(), NOISE_RMS);

	for (auto &events : m_events)
		events.reserve(64);

	// power on: attract mode (muted), dividers in reset, no skid, no crash
	for (auto &bd : m_channel)
	{
		bd = channel_t();
		bd.sig = 1U << SIG_CRASHn;
		schedule(bd);
	}
}

void crashnscore_sound_device::device_pre_save()
{
	// flush queued events up to the sample boundary, then fold any sub-sample
	// tail into the saved channel state so transitions are never lost on load
	m_stream->update();
	for (u32 c = 0; c < CHANNELS; c++)
	{
		if (!m_events[c].empty())
		{
			for (event_t const &ev : m_events[c])
				apply(m_channel[c], ev);
			schedule(m_channel[c]);
			m_events[c].clear();
		}
	}
}

void crashnscore_sound_device::device_post_load()
{
	for (auto &events : m_events)
		events.clear();
}

void crashnscore_sound_device::sound_stream_update(sound_stream &stream)
{
	attotime start = stream.start_time();
	const attotime period = stream.sample_period();
	std::size_t done[CHANNELS] = {};
	for (int i = 0; i < stream.samples(); i++, start += period)
	{
		for (u32 c = 0; c < CHANNELS; c++)
			stream.put(c, i, float(run_channel(c, start, start + period, done[c])));
	}
	for (u32 c = 0; c < CHANNELS; c++)
		m_events[c].erase(m_events[c].begin(), m_events[c].begin() + std::ptrdiff_t(done[c]));
}

// one sample of one speaker, [start, end): the netlist events and the
// internal ones split it into steps of constant inputs
double crashnscore_sound_device::run_channel(u32 c, attotime const &start, attotime const &end, std::size_t &done)
{
	channel_t &bd(m_channel[c]);
	std::vector<event_t> &events(m_events[c]);
	const double h_sample = (end - start).as_double();
	const step_t full = factors(h_sample);
	attotime now = start;
	double remaining = h_sample;
	double acc = 0.0;             // integral of the LM380 input over the sample

	// the noise source runs while the speaker is live and Q3 shunts it
	// except during a crunch
	const double noise = BIT(bd.sig, SIG_MUTE) ? m_noise.step(machine(), bd.noise_lp) : 0.0;
	bd.pert += noise - bd.noise_v;
	if (!bd.q3on)
		relevel(bd, G_CRUNCH, (noise - bd.noise_v) * atari_sound::K_DIVIDER);
	bd.noise_v = noise;
	if (bd.t_screech != atari_sound::NEVER)
		schedule(bd);

	for (;;)
	{
		bool changed = false;

		// logic events due now
		while (done < events.size() && (events[done].time - now).as_double() <= 4e-18)
		{
			apply(bd, events[done++]);
			changed = true;
		}
		if (changed)
		{
			schedule(bd);
			changed = false;
		}

		// next boundary: the end of the sample, a logic event or an internal one
		double h = remaining;
		if (done < events.size())
			h = std::min(h, (events[done].time - now).as_double());
		h = std::min({ h, bd.t_screech, bd.t_crunch });

		if (h > 0.0)
		{
			acc += advance(bd, c, h, factors(h));
			now += attotime::from_double(h);
			remaining -= h;
		}

		if (bd.t_screech <= atari_sound::EPS)
		{
			bd.vint = threshold(bd);
			bd.yhigh = !bd.yhigh;
			relevel(bd, G_SCREECH, bd.yhigh ? (atari_sound::VOH_AMP - atari_sound::VOL_AMP) : (atari_sound::VOL_AMP - atari_sound::VOH_AMP));
			changed = true;
		}
		if (bd.t_crunch <= atari_sound::EPS)
		{
			const double before = crunch_v(bd);
			bd.q3on = true;
			relevel(bd, G_CRUNCH, crunch_v(bd) - before);
			changed = true;
		}
		if (changed)
			schedule(bd);

		if (remaining <= atari_sound::EPS)
			break;
	}

	// LM380: gain 50, +/-7 V swing; full scale is half of it.  C66 into the
	// speaker takes the DC, so the step of the mute reaches it as a thump.
	const double out = std::clamp(50.0 * acc / h_sample, -7.0, 7.0);
	// the speaker sees the difference of the output and C66, which charges
	// towards the output; the difference averaged over the sample
	const double d = out - bd.vc66;
	bd.vc66 = out - d * full.e66;
	return d * TAU_66 * (1.0 - full.e66) / h_sample * (0.5 / 7.0);
}

// the linear parts over a step of length h with constant inputs; returns the
// integral of the LM380 input
double crashnscore_sound_device::advance(channel_t &bd, u32 c, double h, step_t const &e)
{
	// M towards C54; the volume stage output is a decaying step
	const bool unmuted = BIT(bd.sig, SIG_MUTE);
	const double v = unmuted ? std::clamp(bd.v, atari_sound::VOL_AMP - VREF, atari_sound::VOH_AMP - VREF) : 0.0;
	const double dc = unmuted ? VREF : atari_sound::VOL_TTL;
	const double w = dc + v - bd.vc54;
	bd.vc54 = dc + (bd.vc54 - dc) * e.e54;
	bd.v *= e.e62[c];
	double acc = K_INPUT * (w * TAU_54 * (1.0 - e.e54) + v * (TAU_62[c] * (1.0 - e.e62[c]) - TAU_54 * (1.0 - e.e54)));

	bd.pert *= e.eP;

	const double vt46 = source_v(bd, SIG_CRASHn);
	bd.vc46 = vt46 + (bd.vc46 - vt46) * e.eC;

	// C52 moves between the clamp level and the screech output level
	const double v52 = screech_v(bd);
	bd.vint = BIT(bd.sig, SIG_SCREECH) ? v52 + (bd.vint - v52) * e.e38 : 0.3;

	bd.t_screech -= h;
	bd.t_crunch -= h;
	return acc;
}

void crashnscore_sound_device::apply(channel_t &bd, event_t const &ev)
{
	const u32 bit = 1U << ev.signal;
	const bool was = BIT(bd.sig, ev.signal);
	bd.sig = ev.value ? (bd.sig | bit) : (bd.sig & ~bit);

	switch (ev.signal)
	{
	case SIG_MOTOR0:
	case SIG_MOTOR1:
	case SIG_MOTOR2:
		relevel(bd, G_MOTOR, source_v(bd, ev.signal) - (was ? atari_sound::VOH_TTL : atari_sound::VOL_TTL));
		break;
	case SIG_FREE:
		relevel(bd, G_FREE, source_v(bd, SIG_FREE) - (was ? atari_sound::VOH_TTL : atari_sound::VOL_TTL));
		break;
	case SIG_SCORE:
		relevel(bd, G_SCORE, source_v(bd, SIG_SCORE) - (was ? atari_sound::VOH_TTL : atari_sound::VOL_TTL));
		break;
	case SIG_SCREECH:
		// L10 holds C52 discharged and the output high
		{
			const double before = screech_v(bd);
			if (!ev.value)
			{
				bd.vint = 0.3;
				bd.yhigh = true;
			}
			relevel(bd, G_SCREECH, screech_v(bd) - before);
		}
		break;
	case SIG_CRASHn:
		// D24 discharges C46 to a diode drop above the low level
		{
			const double before = crunch_v(bd);
			if (!ev.value)
				bd.vc46 = std::min(bd.vc46, 0.8);
			bd.q3on = bd.vc46 >= atari_sound::CRUNCH_ON;
			relevel(bd, G_CRUNCH, crunch_v(bd) - before);
		}
		break;
	default:
		break;
	}
}

// times until the screech comparator and the crunch threshold change state
// again; muted, only the crunch threshold runs
void crashnscore_sound_device::schedule(channel_t &bd)
{
	const bool unmuted = BIT(bd.sig, SIG_MUTE);
	bd.t_screech = atari_sound::screech_next_time(unmuted && BIT(bd.sig, SIG_SCREECH), bd.yhigh, bd.vint, bd.pert);
	// C46 keeps recharging with the speaker off: the crunch pulse at
	// power on must not leave the shunt open until the first crash
	bd.t_crunch = atari_sound::crunch_next_time(BIT(bd.sig, SIG_CRASHn), bd.vc46);
}

crashnscore_sound_device::step_t crashnscore_sound_device::factors(double h)
{
	if (h != m_cache_h)
	{
		m_cache_h = h;
		m_cache.e62[0] = std::exp(-h / TAU_62[0]);
		m_cache.e62[1] = std::exp(-h / TAU_62[1]);
		m_cache.e54 = std::exp(-h / TAU_54);
		m_cache.e66 = std::exp(-h / TAU_66);
		m_cache.eC = std::exp(-h / atari_sound::TAU_C);
		m_cache.e38 = std::exp(-h / atari_sound::TAU_38);
		m_cache.eP = std::exp(-h / atari_sound::TAU_P);
	}
	return m_cache;
}

double crashnscore_sound_device::crunch_v(channel_t const &bd)
{
	// Q3 saturates; otherwise R99 15K and R100 100K divide the noise
	return bd.q3on ? atari_sound::VOL_AMP : bd.noise_v * atari_sound::K_DIVIDER;
}


// copied by Pong, not accurate for this driver!
// start
#define MASTER_CLOCK    7159000
#define V_TOTAL         (0x105+1)       // 262
#define H_TOTAL         (0x1C6+1)       // 454

#define HBSTART         (H_TOTAL)
#define HBEND           (32)
#define VBSTART         (V_TOTAL)
#define VBEND           (16)

#define HRES_MULT       (1)
// end

#define SC_VIDCLOCK     (14318000/2)
#define SC_HTOTAL       (0x1C8+0)       // 456
#define SC_VTOTAL       (0x103+1)       // 259
#define SC_HBSTART      (SC_HTOTAL)
#define SC_HBEND        (32)
#define SC_VBSTART      (SC_VTOTAL)
#define SC_VBEND        (8)

#define TANK_VIDCLOCK   (14318181)
#define TANK_HTOTAL     (952)
#define TANK_VTOTAL     (262)

#define GTRAK10_VIDCLOCK (14318181 / 2)
#define GTRAK10_HTOTAL 451
#define GTRAK10_VTOTAL 521

// shared 14.318 MHz, 908 x 263 sync generator (Indy 4 and Crash 'n Score)
constexpr u32 ATARI_908_VIDCLOCK = 14'318'000;
constexpr int ATARI_908_HTOTAL = 908;
constexpr int ATARI_908_VTOTAL = 263;

// ---------------------------------------------------------------------------
//  Steering wheel encoder of both games: the wheel carries a quadrature
//  encoder of 5 degrees per cycle (72 cycles per turn; the manual gives
//  none).  The board takes the direction from A at the falling edge of B
//  (7474) and clocks the 74193 heading counter once per frame, at the
//  vertical terminal count, when A fell since the previous one: a cycle or
//  many per frame both turn the car by one count of 128 per turn.  A key
//  held moves its dial by key delta times sensitivity: four counts per
//  frame is the fastest turn the board can follow.  The decoder needs the
//  two phases in sequence, so a dial change of n counts leaves as n
//  quarter cycles: phases written at the same instant collapse on the
//  input net and alias the Gray code.  They all leave within the frame, as
//  from a wheel turned several cycles in one frame; queued instead, a fast
//  turn would keep turning the car after it stopped.  Count up (right)
//  turns A ahead of B.
// ---------------------------------------------------------------------------
class steering_encoder
{
public:
	// index numbers the saved state of the wheels of a game
	void init(device_t &host, netlist_mame_logic_input_device &a, netlist_mame_logic_input_device &b, u32 index) ATTR_COLD;
	void reset();
	void update(u32 oldval, u32 newval);
private:
	void step(int param);

	netlist_mame_logic_input_device *m_a = nullptr;
	netlist_mame_logic_input_device *m_b = nullptr;
	screen_device *m_screen = nullptr;
	emu_timer *m_timer = nullptr;
	s32 m_pending = 0;          // counts waiting to leave
	u8 m_phase = 0;             // quarter cycle of the encoder
};

void steering_encoder::init(device_t &host, netlist_mame_logic_input_device &a, netlist_mame_logic_input_device &b, u32 index)
{
	m_a = &a;
	m_b = &b;
	m_screen = screen_device_enumerator(host.machine().root_device()).first();
	m_timer = host.machine().scheduler().timer_alloc(timer_expired_delegate(FUNC(steering_encoder::step), this));
	host.save_item(m_pending, "m_wheel_pending", int(index));
	host.save_item(m_phase, "m_wheel_phase", int(index));
}
void steering_encoder::reset()
{
	// discard pending wheel deltas on soft reset, keeping m_phase in sync
	// with the netlist wheel inputs (which do not reset on F3)
	m_pending = 0;
	m_timer->reset();
	m_timer->enable(false);
}

void steering_encoder::update(u32 oldval, u32 newval)
{
	// the dial is an 8 bit relative counter; never more than its range waits
	m_pending = std::clamp(m_pending + s32(s8(newval - oldval)), -127, 127);
	if (m_pending != 0 && !m_timer->enabled())
		m_timer->adjust(attotime::zero);
}

void steering_encoder::step(int param)
{
	if (m_pending != 0)
	{
		// count up: A leads B
		m_phase = u8(m_phase + (m_pending > 0 ? 1 : -1));
		m_pending -= (m_pending > 0 ? 1 : -1);
		m_a->write(BIT(m_phase, 1) ^ BIT(m_phase, 0));
		m_b->write(BIT(m_phase, 1));
	}
	if (m_pending != 0)
		m_timer->adjust(m_screen->frame_period() / 256);
}

class indy4_state : public driver_device
{
public:
	indy4_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
		, m_wheel_a{ *this, { "maincpu:green_wheela", "maincpu:cyan_wheela", "maincpu:violet_wheela", "maincpu:red_wheela" } }
		, m_wheel_b{ *this, { "maincpu:green_wheelb", "maincpu:cyan_wheelb", "maincpu:violet_wheelb", "maincpu:red_wheelb" } }
		, m_mvol{ *this, { "maincpu:mvol0", "maincpu:mvol1", "maincpu:mvol2" } }
		, m_jmp{ *this, { "maincpu:testjmp1", "maincpu:testjmp2", "maincpu:testjmp3" } }
		, m_playtime(*this, "maincpu:playtime")
		, m_service(*this, "SERVICE")
		, m_volume(*this, "VOLUME")
		, m_lockout(*this, "LOCKOUT")
		, m_playtime_port(*this, "PLAYTIME")
	{
	}

	void indy4(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(wheel_changed) { m_wheel[param].update(oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(jumper_changed) { jumper_update(newval); }
	// master volume switch: the line of the selected position is high
	DECLARE_INPUT_CHANGED_MEMBER(volume_changed) { volume_update(newval); }
	// lockout coil power switch (manual 3.1.1): off locks out all four mechanisms
	DECLARE_INPUT_CHANGED_MEMBER(lockout_changed)
	{
		for (u32 i = 0; i < WHEELS; i++)
			update_lockout(i);
	}

protected:
	virtual void machine_start() override ATTR_COLD
	{
		save_item(NAME(m_lockout_signal));
		for (u32 i = 0; i < WHEELS; i++)
			m_wheel[i].init(*this, *m_wheel_a[i], *m_wheel_b[i], i);
	}

	virtual void machine_reset() override ATTR_COLD;
private:
	static constexpr u32 WHEELS = 4;

	template <u32 Board, std::size_t... Signals>
	static void add_car_sound_outputs(machine_config &config, std::index_sequence<Signals...>) ATTR_COLD;
	void jumper_update(ioport_value setting);
	void volume_update(ioport_value setting);
	void update_lockout(u32 station);

	// station coin lockouts (manual 2.6: low = locked out) and counters (manual 1.3.4)
	template <u32 Station>
	NETDEV_LOGIC_CALLBACK_MEMBER(coin_lockout_w)
	{
		if (data)
			m_lockout_signal |= 1U << Station;
		else
			m_lockout_signal &= ~(1U << Station);
		update_lockout(Station);
	}
	template <u32 Station>
	NETDEV_LOGIC_CALLBACK_MEMBER(coin_counter_w) { machine().bookkeeping().coin_counter_w(Station, data); }

	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
	required_device_array<netlist_mame_logic_input_device, WHEELS> m_wheel_a;
	required_device_array<netlist_mame_logic_input_device, WHEELS> m_wheel_b;
	required_device_array<netlist_mame_logic_input_device, 3> m_mvol;
	required_device_array<netlist_mame_logic_input_device, 3> m_jmp;
	required_device<netlist_mame_analog_input_device> m_playtime;
	required_ioport m_service;
	required_ioport m_volume;
	required_ioport m_lockout;
	required_ioport m_playtime_port;
	steering_encoder m_wheel[WHEELS];
	u8 m_lockout_signal = 0;
};

class crashnsc_state : public driver_device
{
public:
	crashnsc_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
		, m_lamps(*this, "lamp%u", 0U)
		, m_wheel_a{ *this, { "maincpu:w1a", "maincpu:w2a" } }
		, m_wheel_b{ *this, { "maincpu:w1b", "maincpu:w2b" } }
		, m_coinage(*this, "maincpu:coinage")
		, m_sw2b{ *this, { "maincpu:sw2b0", "maincpu:sw2b1", "maincpu:sw2b2", "maincpu:sw2b3" } }
		, m_gametime(*this, "maincpu:gametime")
		, m_dipsw(*this, "DIPSW")
		, m_config(*this, "CONFIG")
	{
	}

	void crashnsc(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(wheel_changed) { m_wheel[param].update(oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(options_changed) { push_options(); }

protected:
	virtual void machine_start() override ATTR_COLD
	{
		for (u32 i = 0; i < WHEELS; i++)
			m_wheel[i].init(*this, *m_wheel_a[i], *m_wheel_b[i], i);
	}

	virtual void machine_reset() override ATTR_COLD
	{
		for (u32 i = 0; i < WHEELS; i++)
			m_wheel[i].reset();
		push_options();
	}
private:
	static constexpr u32 WHEELS = 2;

	template <u32 Channel, u32 Signal>
	static void add_sound_output(machine_config &config, const char *tag, const char *net) ATTR_COLD;
	void push_options();

	// start button backlighting (manual 3.4.8: SCRs driven by the credit signals)
	template <u32 Lamp>
	NETDEV_LOGIC_CALLBACK_MEMBER(start_lamp_w) { m_lamps[Lamp] = data; }
	// shared electromechanical coin meter (manual 3.4.5: MN1 -> R3.8 -> SCR Q12);
	// ignore the power-on settling glitch while A7/A8 preset to idle high
	NETDEV_LOGIC_CALLBACK_MEMBER(coin_counter_w)
	{
		if (time > attotime::from_usec(1))
			machine().bookkeeping().coin_counter_w(0, data);
	}

	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
	output_finder<2> m_lamps;
	required_device_array<netlist_mame_logic_input_device, WHEELS> m_wheel_a;
	required_device_array<netlist_mame_logic_input_device, WHEELS> m_wheel_b;
	required_device<netlist_mame_logic_input_device> m_coinage;
	required_device_array<netlist_mame_logic_input_device, 4> m_sw2b;
	required_device<netlist_mame_analog_input_device> m_gametime;
	required_ioport m_dipsw;
	required_ioport m_config;
	steering_encoder m_wheel[WHEELS];
};


class atarikee_state : public driver_device
{
public:
	atarikee_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
	{
	}

	// devices
	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;

	void atarikee(machine_config &config);
};

class stuntcyc_state : public driver_device
{
public:
	stuntcyc_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
	{
	}

	void stuntcyc(machine_config &config);

private:
	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
};

class tank_state : public driver_device
{
public:
	tank_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
	{
	}

	void tank(machine_config &config);

private:
	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
};

class gtrak10_state : public driver_device
{
public:
	gtrak10_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_video(*this, "fixfreq")
	{
	}

	void gtrak10(machine_config &config);

private:
	required_device<fixedfreq_device> m_video;
};

static NETLIST_START(atarikee)
{
	SOLVER(Solver, 48000)
//  PARAM(Solver.FREQ, 48000)
	PARAM(Solver.ACCURACY, 1e-4) // works and is sufficient

	// schematics
	//...

//  NETDEV_ANALOG_CALLBACK(sound_cb, sound, atarikee_state, sound_cb, "")
//  NETDEV_ANALOG_CALLBACK(video_cb, videomix, fixedfreq_device, update_vid, "fixfreq")
}


void atarikee_state::atarikee(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(netlist_atarikee);

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(MASTER_CLOCK);
	m_video->set_horz_params(H_TOTAL-67,H_TOTAL-40,H_TOTAL-8,H_TOTAL);
	m_video->set_vert_params(V_TOTAL-22,V_TOTAL-19,V_TOTAL-12,V_TOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.30);
}

#define STUNTCYC_NL_CLOCK (SC_HTOTAL*SC_VTOTAL*60*140)

void stuntcyc_state::stuntcyc(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, STUNTCYC_NL_CLOCK).set_source(netlist_stuntcyc);
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("VIDEO_OUT", "fixfreq", FUNC(fixedfreq_device::update_composite_monochrome));
	NETLIST_LOGIC_INPUT(config, "maincpu:coinsw", "coinsw.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:startsw1", "START1.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:startsw2", "START2.POS", 0);

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(SC_VIDCLOCK);
	m_video->set_horz_params(SC_HTOTAL-84,SC_HTOTAL-64,SC_HTOTAL-16, SC_HTOTAL);
	m_video->set_vert_params(SC_VTOTAL-21,SC_VTOTAL-17,SC_VTOTAL-12, SC_VTOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.89);
	m_video->set_gain(0.2);
	m_video->set_horz_scale(4);
}

void tank_state::tank(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(tank));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("VIDEO_OUT", "fixfreq", FUNC(fixedfreq_device::update_composite_monochrome));
	NETLIST_LOGIC_INPUT(config, "maincpu:p1lup",   "P1_LEFT_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1ldown", "P1_LEFT_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1rup",   "P1_RIGHT_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1rdown", "P1_RIGHT_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p2lup",   "P2_LEFT_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p2ldown", "P2_LEFT_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p2rup",   "P2_RIGHT_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p2rdown", "P2_RIGHT_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1fire",  "P1_FIRE.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p2fire",  "P2_FIRE.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin1",   "COIN1.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin2",   "COIN2.POS", 0);

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(TANK_VIDCLOCK);
	//                    Length of active video,   end of front-porch,   end of sync signal,  end of back porch
	m_video->set_horz_params(776,                   776,                  808,                 904);
	m_video->set_vert_params(512,                   512,                  520,                 520);
	m_video->set_fieldcount(2);
	m_video->set_threshold(1.0);
	m_video->set_vsync_threshold(0.3);
	m_video->set_gain(0.47);
	m_video->set_horz_scale(3);
}

void indy4_state::machine_reset()
{
	for (u32 i = 0; i < WHEELS; i++)
	{
		m_wheel[i].reset();
		update_lockout(i);
	}
	jumper_update(m_service->read());
	volume_update(m_volume->read());
	m_playtime->write(m_playtime_port->read() / 100.0);
}

// the score board test jumper (schematic region B-2, manual 2.3) grounds one of
// three pulled-up nodes; a node reads 1 unless the jumper is on its contact
void indy4_state::jumper_update(ioport_value setting)
{
	// 1: B6.13, low selects the dot pattern
	// 2: C6.9, low forces the white video high
	// 3: B6.11 and the colour gates, low is the normal picture
	for (u32 i = 0; i < 3; i++)
		m_jmp[i]->write(setting != i + 1);
}

// master volume switch: the line of the selected position is high
void indy4_state::volume_update(ioport_value setting)
{
	for (u32 i = 0; i < 3; i++)
		m_mvol[i]->write(BIT(setting, i));
}

void indy4_state::update_lockout(u32 station)
{
	const bool power = BIT(m_lockout->read(), 0);
	machine().bookkeeping().coin_lockout_w(station, !power || !BIT(m_lockout_signal, station));
}

// the analog model of each car board's sound section reads these nets
template <u32 Board, std::size_t... Signals>
void indy4_state::add_car_sound_outputs(machine_config &config, std::index_sequence<Signals...>)
{
	struct signal_map
	{
		const char *tag;
		const char *net;
	};
	static constexpr signal_map MAP[indy4_sound_device::BOARDS][indy4_sound_device::SIG_COUNT] =
	{
		{
			{ "maincpu:green_motor0",  "GREEN.B4.11" },
			{ "maincpu:green_motor1",  "GREEN.B4.8"  },
			{ "maincpu:green_motor2",  "GREEN.A4.12" },
			{ "maincpu:green_horn",    "GREEN.H1.6"  },
			{ "maincpu:green_screech", "GREEN.F4.8"  },
			{ "maincpu:green_crash",   "GREEN.H1.8"  },
			{ "maincpu:green_mute",    "GREEN.F4.10" },
			{ "maincpu:green_att0",    "GREEN.F4.4"  },
			{ "maincpu:green_att1",    "GREEN.F4.2"  },
			{ "maincpu:green_att2",    "GREEN.F4.12" }
		},
		{
			{ "maincpu:cyan_motor0",   "CYAN.B4.11"  },
			{ "maincpu:cyan_motor1",   "CYAN.B4.8"   },
			{ "maincpu:cyan_motor2",   "CYAN.A4.12"  },
			{ "maincpu:cyan_horn",     "CYAN.H1.6"   },
			{ "maincpu:cyan_screech",  "CYAN.F4.8"   },
			{ "maincpu:cyan_crash",    "CYAN.H1.8"   },
			{ "maincpu:cyan_mute",     "CYAN.F4.10"  },
			{ "maincpu:cyan_att0",     "CYAN.F4.4"   },
			{ "maincpu:cyan_att1",     "CYAN.F4.2"   },
			{ "maincpu:cyan_att2",     "CYAN.F4.12"  }
		},
		{
			{ "maincpu:violet_motor0",  "VIOLET.B4.11" },
			{ "maincpu:violet_motor1",  "VIOLET.B4.8"  },
			{ "maincpu:violet_motor2",  "VIOLET.A4.12" },
			{ "maincpu:violet_horn",    "VIOLET.H1.6"  },
			{ "maincpu:violet_screech", "VIOLET.F4.8"  },
			{ "maincpu:violet_crash",   "VIOLET.H1.8"  },
			{ "maincpu:violet_mute",    "VIOLET.F4.10" },
			{ "maincpu:violet_att0",    "VIOLET.F4.4"  },
			{ "maincpu:violet_att1",    "VIOLET.F4.2"  },
			{ "maincpu:violet_att2",    "VIOLET.F4.12" }
		},
		{
			{ "maincpu:red_motor0",    "RED.B4.11"   },
			{ "maincpu:red_motor1",    "RED.B4.8"    },
			{ "maincpu:red_motor2",    "RED.A4.12"   },
			{ "maincpu:red_horn",      "RED.H1.6"    },
			{ "maincpu:red_screech",   "RED.F4.8"    },
			{ "maincpu:red_crash",     "RED.H1.8"    },
			{ "maincpu:red_mute",      "RED.F4.10"   },
			{ "maincpu:red_att0",      "RED.F4.4"    },
			{ "maincpu:red_att1",      "RED.F4.2"    },
			{ "maincpu:red_att2",      "RED.F4.12"   }
		}
	};
	(NETLIST_LOGIC_OUTPUT(config, MAP[Board][Signals].tag).set_params(
			MAP[Board][Signals].net, "carsnd",
			&indy4_sound_device::input<Board, u32(Signals)>, "indy4_sound_device::input"), ...);
}

void indy4_state::indy4(machine_config &config)
{
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(indy4));

	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidr").set_params("VIDEO_R", "fixfreq", FUNC(fixedfreq_device::update_red));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidg").set_params("VIDEO_G", "fixfreq", FUNC(fixedfreq_device::update_green));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidb").set_params("VIDEO_B", "fixfreq", FUNC(fixedfreq_device::update_blue));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:sync").set_params("COMPOSITE_SYNC", "fixfreq", FUNC(fixedfreq_device::update_sync));
	// station coin lockouts (manual 2.6: low = locked out) and counters (manual 1.3.4: coins only, not dollar)
	NETLIST_LOGIC_OUTPUT(config, "maincpu:lockout1").set_params("COIN_F5.4", FUNC(indy4_state::coin_lockout_w<0>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:lockout2").set_params("COIN_F5.6", FUNC(indy4_state::coin_lockout_w<1>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:lockout3").set_params("COIN_D5.4", FUNC(indy4_state::coin_lockout_w<2>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:lockout4").set_params("COIN_F5.2", FUNC(indy4_state::coin_lockout_w<3>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin1count").set_params("COIN1_HI.Q", FUNC(indy4_state::coin_counter_w<0>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin2count").set_params("COIN2_HI.Q", FUNC(indy4_state::coin_counter_w<1>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin3count").set_params("COIN3_HI.Q", FUNC(indy4_state::coin_counter_w<2>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin4count").set_params("COIN4_HI.Q", FUNC(indy4_state::coin_counter_w<3>));

	NETLIST_LOGIC_INPUT(config, "maincpu:coin1",  "COIN1_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin2",  "COIN2_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin3",  "COIN3_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin4",  "COIN4_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:dollar", "DOLLAR_HI.IN", 0);
	NETLIST_ANALOG_INPUT(config, m_playtime, "COIN_L1.POS");
	NETLIST_LOGIC_INPUT(config, m_wheel_a[0], "GREEN_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[0], "GREEN_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_a[1], "CYAN_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[1], "CYAN_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_a[2], "VIOLET_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[2], "VIOLET_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_a[3], "RED_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[3], "RED_WHEELB.IN", 0);

	NETLIST_LOGIC_INPUT(config, "maincpu:green_gas",    "GREEN_GASBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:green_brake",  "GREEN_BRAKEBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_gas",     "CYAN_GASBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_brake",   "CYAN_BRAKEBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_gas",   "VIOLET_GASBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_brake", "VIOLET_BRAKEBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_gas",      "RED_GASBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_brake",    "RED_BRAKEBAR.IN", 0);

	// the score board test jumper (manual 2.3), one input per contact
	NETLIST_LOGIC_INPUT(config, m_jmp[0], "TEST_JMP1.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_jmp[1], "TEST_JMP2.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_jmp[2], "TEST_JMP3.IN", 0);

	/* sound: one speaker per car board, as on the cabinet */
	SPEAKER(config, "green").front_left();
	SPEAKER(config, "cyan").front_right();
	SPEAKER(config, "violet").rear_left();
	SPEAKER(config, "red").rear_right();
	INDY4_SOUND(config, "carsnd").add_route(0, "green", 1.0).add_route(1, "cyan", 1.0).add_route(2, "violet", 1.0).add_route(3, "red", 1.0);

	// horn buttons and the master volume switch of the sync board
	NETLIST_LOGIC_INPUT(config, "maincpu:horn1", "GREEN_HORNBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:horn2", "CYAN_HORNBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:horn3", "VIOLET_HORNBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:horn4", "RED_HORNBAR.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_mvol[0], "MASTERVOL0.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_mvol[1], "MASTERVOL1.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_mvol[2], "MASTERVOL2.IN", 0);

	constexpr auto car_signals = std::make_index_sequence<indy4_sound_device::SIG_COUNT>{};
	add_car_sound_outputs<0>(config, car_signals);
	add_car_sound_outputs<1>(config, car_signals);
	add_car_sound_outputs<2>(config, car_signals);
	add_car_sound_outputs<3>(config, car_signals);

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(ATARI_908_VIDCLOCK);
	// Manual 2.2: 908 clocks/line (63.42 us), HSYNC 64 clocks (counts 256..319).
	// Active scores + track span monitor counts 162..748 after HSYNC end;
	// back porch 80, active 752 (52.5 us), front porch 12, HSYNC 64 -> total 908.
	m_video->set_horz_params(752, 764, 828, ATARI_908_HTOTAL);
	// 256V gates VCLOCK off on lines V=256..262 (vertical blanking), VSYNC lasts
	// 4 lines + 512 clocks.  With a one line sync width the sync separator has a
	// one line time constant and releases on the first line after VSYNC, so the
	// picture rows are fixed: the track occupies rows 30-247, centred by the back
	// porch in the 232 visible lines.
	m_video->set_vert_params(232, ATARI_908_VTOTAL - 24, ATARI_908_VTOTAL - 23, ATARI_908_VTOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.2);
	m_video->set_gain(1.0);
	m_video->set_horz_scale(1);
}

static INPUT_PORTS_START( indy4 )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin1")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_COIN2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin2")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN3 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin3")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_COIN4 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin4")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BILL1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "dollar")

	PORT_START("WHEEL1")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel_changed), 0)
	PORT_START("WHEEL2")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0) PORT_PLAYER(2)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel_changed), 1)
	PORT_START("WHEEL3")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0) PORT_PLAYER(3)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel_changed), 2)
	PORT_START("WHEEL4")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0) PORT_PLAYER(4)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel_changed), 3)

	PORT_START("PEDALS")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )                NETLIST_LOGIC_PORT_CHANGED("maincpu", "green_gas")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 )                NETLIST_LOGIC_PORT_CHANGED("maincpu", "green_brake")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "cyan_gas")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "cyan_brake")
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(3) NETLIST_LOGIC_PORT_CHANGED("maincpu", "violet_gas")
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER(3) NETLIST_LOGIC_PORT_CHANGED("maincpu", "violet_brake")
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(4) NETLIST_LOGIC_PORT_CHANGED("maincpu", "red_gas")
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER(4) NETLIST_LOGIC_PORT_CHANGED("maincpu", "red_brake")

	PORT_START("HORNS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("%p Horn")                  NETLIST_LOGIC_PORT_CHANGED("maincpu", "horn1")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("%p Horn") NETLIST_LOGIC_PORT_CHANGED("maincpu", "horn2")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3) PORT_NAME("%p Horn") NETLIST_LOGIC_PORT_CHANGED("maincpu", "horn3")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4) PORT_NAME("%p Horn") NETLIST_LOGIC_PORT_CHANGED("maincpu", "horn4")

	PORT_START("SERVICE")
	PORT_CONFNAME( 0x03, 0x03, "Video Test Jumper" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::jumper_changed), 0)
		PORT_CONFSETTING(    0x00, "None (Black Screen)" )
		PORT_CONFSETTING(    0x01, "To 1 (Dot Pattern)" )
		PORT_CONFSETTING(    0x02, "To 2 (White Screen)" )
		PORT_CONFSETTING(    0x03, "To 3 (Normal)" )

	PORT_START("VOLUME")
	PORT_CONFNAME( 0x07, 0x02, "Master Volume" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::volume_changed), 0)
		PORT_CONFSETTING(    0x04, DEF_STR( Low ) )
		PORT_CONFSETTING(    0x02, DEF_STR( Medium ) )
		PORT_CONFSETTING(    0x01, DEF_STR( High ) )
		PORT_CONFSETTING(    0x00, "Maximum" )

	PORT_START("LOCKOUT")
	// power supply PCB lockout coil power switch (manual 3.1.1)
	PORT_CONFNAME( 0x01, 0x01, "Lockout Coil Power" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::lockout_changed), 0)
		PORT_CONFSETTING(    0x00, DEF_STR( Off ) )
		PORT_CONFSETTING(    0x01, DEF_STR( On ) )

	PORT_START("PLAYTIME")
	// coin board R42 play time trimpot (manual 3.1.1: ~75 s to ~3 min)
	PORT_ADJUSTER( 50, "R42 - Play Time" ) NETLIST_ANALOG_PORT_CHANGED("maincpu", "playtime")

INPUT_PORTS_END

template <u32 Channel, u32 Signal>
void crashnsc_state::add_sound_output(machine_config &config, const char *tag, const char *net)
{
	NETLIST_LOGIC_OUTPUT(config, tag).set_params(
			net, "snd", &crashnscore_sound_device::input<Channel, Signal>, "crashnscore_sound_device::input");
}

void crashnsc_state::crashnsc(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(crashnscore));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("VIDEO_OUT", "fixfreq", FUNC(fixedfreq_device::update_monochrome));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:sync").set_params("COMPOSITE_SYNC", "fixfreq", FUNC(fixedfreq_device::update_sync));
	/* front panel hardware (manual 3.4.5, 3.4.8): shared coin meter and start button backlighting */
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coincount").set_params("R3.8", FUNC(crashnsc_state::coin_counter_w));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:start1lamp").set_params("P3.3", FUNC(crashnsc_state::start_lamp_w<0>));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:start2lamp").set_params("R3.2", FUNC(crashnsc_state::start_lamp_w<1>));

	NETLIST_LOGIC_INPUT(config, "maincpu:coin",    "COINSW.IN",     0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin2",   "COIN2SW.IN",    0);
	NETLIST_LOGIC_INPUT(config, "maincpu:start1",  "START1_SW.IN",  0);
	NETLIST_LOGIC_INPUT(config, "maincpu:start2",  "START2_SW.IN",  0);
	NETLIST_LOGIC_INPUT(config, "maincpu:gas1",    "GAS1.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:gas2",    "GAS2.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:barrier", "BARRIER.IN",    0);
	NETLIST_LOGIC_INPUT(config, m_wheel_a[0], "W1_A.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[0], "W1_B.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_a[1], "W2_A.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_wheel_b[1], "W2_B.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_coinage,    "COINAGESW.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_sw2b[0],    "SW2B0.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_sw2b[1],    "SW2B1.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_sw2b[2],    "SW2B2.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_sw2b[3],    "SW2B3.POS", 0);
	NETLIST_ANALOG_INPUT(config, m_gametime,  "R10.POS");
	/* sound: the analog part of the sound sections, speaker 1 on the left, speaker 2 on the right */
	SPEAKER(config, "speaker1").front_left();
	SPEAKER(config, "speaker2").front_right();
	CRASHNSCORE_SOUND(config, "snd").add_route(0, "speaker1", 1.0).add_route(1, "speaker2", 1.0);

	add_sound_output<0, crashnscore_sound_device::SIG_MOTOR0>(config,  "maincpu:snd1motor0",  "B9.8");
	add_sound_output<0, crashnscore_sound_device::SIG_MOTOR1>(config,  "maincpu:snd1motor1",  "B9.11");
	add_sound_output<0, crashnscore_sound_device::SIG_MOTOR2>(config,  "maincpu:snd1motor2",  "B8.12");
	add_sound_output<0, crashnscore_sound_device::SIG_FREE>(config,    "maincpu:snd1free",    "MN1.6");
	add_sound_output<0, crashnscore_sound_device::SIG_SCORE>(config,   "maincpu:snd1score",   "F3.8");
	add_sound_output<0, crashnscore_sound_device::SIG_SCREECH>(config, "maincpu:snd1screech", "L10.12");
	add_sound_output<0, crashnscore_sound_device::SIG_CRASHn>(config,  "maincpu:snd1crash",   "B5.8");
	add_sound_output<0, crashnscore_sound_device::SIG_MUTE>(config,    "maincpu:snd1mute",    "L10.10");
	add_sound_output<1, crashnscore_sound_device::SIG_MOTOR0>(config,  "maincpu:snd2motor0",  "K9.8");
	add_sound_output<1, crashnscore_sound_device::SIG_MOTOR1>(config,  "maincpu:snd2motor1",  "K9.11");
	add_sound_output<1, crashnscore_sound_device::SIG_MOTOR2>(config,  "maincpu:snd2motor2",  "K8.12");
	add_sound_output<1, crashnscore_sound_device::SIG_SCREECH>(config, "maincpu:snd2screech", "L10.2");
	add_sound_output<1, crashnscore_sound_device::SIG_CRASHn>(config,  "maincpu:snd2crash",   "K5.8");
	add_sound_output<1, crashnscore_sound_device::SIG_MUTE>(config,    "maincpu:snd2mute",    "L10.4");

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(ATARI_908_VIDCLOCK);
	// Manual 3.4.2: 908 clocks/line (63.42 us), HSYNC 64 clocks (counts 256..319).
	// Active scores and playfield span monitor counts 139..780 after HSYNC end;
	// back porch 84, active 752 (52.5 us), front porch 8, HSYNC 64 -> total 908.
	// Vertical: 263 lines/frame, VSYNC lasts 4 lines + 512 clocks (3.4.2).  With a
	// one line sync width the sync separator releases on the first line after VSYNC;
	// the playfield then occupies rows 20-251 of the frame, i.e. exactly the 232
	// visible lines behind a 20 line back porch.
	m_video->set_horz_params(752, 760, 824, ATARI_908_HTOTAL);
	m_video->set_vert_params(232, ATARI_908_VTOTAL - 21, ATARI_908_VTOTAL - 20, ATARI_908_VTOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(1.5);
	m_video->set_gain(1.5);
}

void crashnsc_state::push_options()
{
	const u32 dips = m_dipsw->read();

	m_coinage->write(BIT(dips, 0));

	// DIP bits are the complement of the levers; POS 0 grounds the line
	const u32 code = dips >> 1;
	for (u32 i = 0; i < 4; i++)
		m_sw2b[i]->write(BIT(code, i));

	// game time trimpot R4 sets R10.POS (0..1, ~21 s to ~2 min 45 s)
	m_gametime->write(m_config->read() / 100.0);
}

static INPUT_PORTS_START( crashnsc )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_COIN2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin2")
	PORT_BIT( 0x02, IP_ACTIVE_LOW,  IPT_START1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "start1")
	PORT_BIT( 0x04, IP_ACTIVE_LOW,  IPT_START2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "start2")
	PORT_BIT( 0x08, IP_ACTIVE_LOW,  IPT_BUTTON1 ) PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "gas1")
	PORT_BIT( 0x10, IP_ACTIVE_LOW,  IPT_BUTTON1 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "gas2")
	// cabinet push button, toggles the barriers on the playfield; not a player control
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Barriers") PORT_CODE(KEYCODE_B) NETLIST_LOGIC_PORT_CHANGED("maincpu", "barrier")

	PORT_START("DIPSW")
	/* S1: two-position slide switch on sheet 2, "1 PLAY"/"2 PLAY" engraved on the PCB */
	PORT_DIPNAME( 0x01, 0x00, DEF_STR( Coinage ) ) PORT_DIPLOCATION("S1:1") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::options_changed), 0)
		PORT_DIPSETTING(    0x00, DEF_STR( 1C_1C ) )
		PORT_DIPSETTING(    0x01, DEF_STR( 1C_2C ) )
	/* S2: four 2-position switches, sheet 2, weights 10/20/40/80 points; a bonus
	credit is awarded when a score's tens digit equals the switch code (manual
	3.4.11). The six codes above 90 need a tens digit above 9: they switch the
	bonus off, like all levers off. Bit values are the complement of the lever
	pattern so the on-screen switch bank matches the manual, where an engaged
	lever points up */
	PORT_DIPNAME( 0x1e, 0x14, "Bonus Option" ) PORT_DIPLOCATION("S2:1,2,3,4") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::options_changed), 0)
		PORT_DIPSETTING(    0x1e, DEF_STR( None ) )
		PORT_DIPSETTING(    0x1c, "10 Points" )
		PORT_DIPSETTING(    0x1a, "20 Points" )
		PORT_DIPSETTING(    0x18, "30 Points" )
		PORT_DIPSETTING(    0x16, "40 Points" )
		PORT_DIPSETTING(    0x14, "50 Points" )
		PORT_DIPSETTING(    0x12, "60 Points" )
		PORT_DIPSETTING(    0x10, "70 Points" )
		PORT_DIPSETTING(    0x0e, "80 Points" )
		PORT_DIPSETTING(    0x0c, "90 Points" )

	PORT_START("CONFIG")
	// game time trimpot R4 (manual 4.3.2: ~20 s to ~2 min 50 s; 50 % ~ 1 min 30 s)
	PORT_ADJUSTER( 50, "R4 - Game Time" ) NETLIST_ANALOG_PORT_CHANGED("maincpu", "gametime")

	PORT_START("WHEEL1")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::wheel_changed), 0)
	PORT_START("WHEEL2")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(14) PORT_CENTERDELTA(0) PORT_PLAYER(2)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::wheel_changed), 1)
INPUT_PORTS_END

void gtrak10_state::gtrak10(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, "maincpu", netlist::config::DEFAULT_CLOCK()).set_source(netlist_gtrak10);

	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("VIDEO_OUT", "fixfreq", FUNC(fixedfreq_device::update_composite_monochrome));

	NETLIST_LOGIC_INPUT(config, "maincpu:p1lup",    "P1_LEFT_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1lleft",  "P1_LEFT_LEFT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:p1lright", "P1_LEFT_RIGHT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin1",    "COIN1.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:startsw1", "STARTSW1.POS", 0);

	/* video hardware */

	/* Service Manual describes it as
	   "true interlaced raster scan"
	   "composed of 260.5 horizontal lines stacked on top of one another"

	   == PARAMETERS ==

	   Pixel Clock = 14.318MHz

	   Horiz Total       = 451
	   Horiz Front Porch =  ?
	   Horiz Sync        =  32
	   Horiz Back Porch  = ?

	   Vert Total       = 521
	   Vert Front Porch =   ?
	   Vert Sync        =   4
	   Vert Back Porch  =   ?
	*/

	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(GTRAK10_VIDCLOCK);
	//                    Length of active video,   end of front-porch,   end of sync signal,  end of line/frame
	m_video->set_horz_params(GTRAK10_HTOTAL  - 96, GTRAK10_HTOTAL - 64, GTRAK10_HTOTAL - 32, GTRAK10_HTOTAL);
	m_video->set_vert_params( GTRAK10_VTOTAL - 32, GTRAK10_VTOTAL -  8, GTRAK10_VTOTAL - 4,  GTRAK10_VTOTAL);
	m_video->set_fieldcount(2);
	m_video->set_threshold(1.0);
	m_video->set_gain(1.50);
	m_video->set_vsync_threshold(0.1);
	m_video->set_horz_scale(2);
}

static INPUT_PORTS_START( gtrak10 )
	// TODO
	// Temporary Controls to test car movement
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP )    PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1lup")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_LEFT )  PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1lleft")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_RIGHT ) PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1lright")

	PORT_START("IN1")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin1")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_START1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "startsw1")

INPUT_PORTS_END

static INPUT_PORTS_START( stuntcyc )
	PORT_START("IN0")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_COIN1)     NETLIST_LOGIC_PORT_CHANGED("maincpu", "coinsw")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_START1)    NETLIST_LOGIC_PORT_CHANGED("maincpu", "startsw1")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_START2)    NETLIST_LOGIC_PORT_CHANGED("maincpu", "startsw2")
INPUT_PORTS_END

static INPUT_PORTS_START( tank )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP )    PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1lup")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_DOWN )  PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1ldown")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN ) PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1rup")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP )   PORT_2WAY NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1rdown")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP )    PORT_2WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1lup")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_DOWN )  PORT_2WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1ldown")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN ) PORT_2WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1rup")
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP )   PORT_2WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1rdown")

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p1fire")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "p2fire")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_COIN1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin1")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_COIN2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin2")
INPUT_PORTS_END

/***************************************************************************

  Game driver(s)

***************************************************************************/


ROM_START( antiairc )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x20, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "003127.k1",     0x0000, 0x0020, CRC(9de772d5) SHA1(2855ba908d8e14a5aca43d4e0594d19f23fe9aae) ) // Anti-Aircraft Target
ROM_END


ROM_START( crashnsc )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "maincpu:003186.f6", ROMREGION_ERASE00 )
	ROM_LOAD( "003186.f6",     0x0000, 0x0200, CRC(b3443354) SHA1(f43b82fd5d02dad2f597f890f5845701e73476a5) ) // Car Video #1

	ROM_REGION( 0x0200, "maincpu:003186.p6", ROMREGION_ERASE00 )
	ROM_LOAD( "003186.p6",     0x0000, 0x0200, CRC(b3443354) SHA1(f43b82fd5d02dad2f597f890f5845701e73476a5) ) // Car Video #2

	ROM_REGION( 0x0020, "maincpu:003187.f7", ROMREGION_ERASE00 )
	ROM_LOAD( "003187.f7",     0x0000, 0x0020, CRC(01dca5b9) SHA1(0e3fbefc5df993b5a6a724aee258653897954255) ) // Car Motion #1

	ROM_REGION( 0x0020, "maincpu:003187.p7", ROMREGION_ERASE00 )
	ROM_LOAD( "003187.p7",     0x0000, 0x0020, CRC(01dca5b9) SHA1(0e3fbefc5df993b5a6a724aee258653897954255) ) // Car Motion #2

	ROM_REGION( 0x0200, "maincpu:004248.d2", ROMREGION_ERASE00 ) // 256x4 82S129 overdumped to 0x200 bytes
	ROM_LOAD_NIB_LOW( "004248.d2", 0x0000, 0x0200, CRC(683b203b) SHA1(97202da5dd4a6cb66714d8e58ecee5c6efa65c1c) ) // Car Location Code

	ROM_REGION( 0x0200, "maincpu:004247.e2", ROMREGION_ERASE00 ) // 256x4 82S129 overdumped to 0x200 bytes
	ROM_LOAD_NIB_LOW( "004247.e2", 0x0000, 0x0200, CRC(478afac2) SHA1(fb15af0d2fc9d9ed0e92a3e7610c22dadf91d012) ) // Car Shape Code
ROM_END


ROM_START( gtrak10 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "maincpu:gamedata", ROMREGION_ERASE00 )
	ROM_LOAD( "074186.j5",    0x0000, 0x0800, CRC(3bad3280) SHA1(b83fe1a1dc6bf20717dadf576f1d817496340f8c) ) // not actually a SN74186 but an Electronic Arrays, Inc. EA4800 16K (2048 x 8) ROM. TI TMS4800 clone (EA4800). Intentionally mislabeled by Atari.
ROM_END


ROM_START( gtrak10a )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "maincpu:gamedata", ROMREGION_ERASE00 )
	ROM_LOAD( "074181.j5",    0x0000, 0x0800, CRC(f564c58a) SHA1(8097419e22bd8b5fd2a9fe4ea89302046c42e583) ) // not actually a SN74181 but an Electronic Arrays, Inc. EA4800 16K (2048 x 8) ROM. TI TMS4800 clone (EA4800). Intentionally mislabeled by Atari.
ROM_END


ROM_START( gtrak20 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x2000, "maincpu:gamedata", ROMREGION_ERASE00 )
	ROM_LOAD( "074187.b3",    0x0000, 0x0800, CRC(d38709ca) SHA1(1ea5d174dbd0faa0c8aba6b8c845c62b18d9e60b) )
	ROM_LOAD( "074187a.d3",   0x0800, 0x0800, CRC(3d30654f) SHA1(119bac8ba8c300c026decf3f59a7da4e5d746648) )
	ROM_LOAD( "074187b.f3",   0x1000, 0x0800, CRC(a811cc11) SHA1(a0eb3f732268e796068d1a6c96cdddd1fd7fba21) )
ROM_END


ROM_START( indy4 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "maincpu:003186.p6", ROMREGION_ERASE00 )
	ROM_LOAD( "003186.p6",     0x0000, 0x0200, CRC(b3443354) SHA1(f43b82fd5d02dad2f597f890f5845701e73476a5) ) // Car Video

	ROM_REGION( 0x0020, "maincpu:003187.f7", ROMREGION_ERASE00 )
	ROM_LOAD( "003187.f7",     0x0000, 0x0020, CRC(01dca5b9) SHA1(0e3fbefc5df993b5a6a724aee258653897954255) ) // Car Motion

	ROM_REGION( 0x0020, "maincpu:005502.e5", ROMREGION_ERASE00 )
	ROM_LOAD( "005502.e5",     0x0000, 0x0020, CRC(e30ea877) SHA1(86f1f2c2e6e8472f7019f17bac723cb36faf098a) ) // Check Points

	ROM_REGION( 0x0200, "maincpu:005503.f4", ROMREGION_ERASE00 ) // 256x4 82S129 overdumped to 0x200 bytes
	ROM_LOAD_NIB_LOW( "005503.f4", 0x0000, 0x0200, CRC(1aafbe72) SHA1(c59829eccfe5a6014acad9682c401ca3f32fdfc9) ) // Race Track
ROM_END


ROM_START( indy800 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "003186.p6",     0x0000, 0x0200, CRC(b3443354) SHA1(f43b82fd5d02dad2f597f890f5845701e73476a5) ) // Car Video

	ROM_REGION( 0x0020, "motion", ROMREGION_ERASE00 )
	ROM_LOAD( "003187.f7",     0x0000, 0x0020, CRC(01dca5b9) SHA1(0e3fbefc5df993b5a6a724aee258653897954255) ) // Car Motion

	ROM_REGION( 0x0020, "checkpoint", ROMREGION_ERASE00 )
	ROM_LOAD( "003188.e5",     0x0000, 0x0020, NO_DUMP ) // Check Points - Might be same as indy4?

	ROM_REGION( 0x0200, "racetrack", ROMREGION_ERASE00 )
	ROM_LOAD( "003189.f4",     0x0000, 0x0200, NO_DUMP ) // Race Track - Might be same as indy4?
ROM_END


ROM_START( jetfight )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0040, "shell", ROMREGION_ERASE00 )
	ROM_LOAD( "004250.m1",     0x0000, 0x0020, CRC(bee62d20) SHA1(2ea5fd7b087004c37901d2a56da2d6f6dcce9e29) ) // Shell Rom
	ROM_LOAD( "004250.j1",     0x0020, 0x0020, CRC(bee62d20) SHA1(2ea5fd7b087004c37901d2a56da2d6f6dcce9e29) ) // Shell Rom

	ROM_REGION( 0x0020, "singleplayer", ROMREGION_ERASE00 )
	ROM_LOAD( "004251.r5",     0x0000, 0x0020, CRC(bd95f87e) SHA1(4bd863104f1a7260b95f3fb2c13f40b7337d3dd9) ) // Single Player Rom

	ROM_REGION( 0x0100, "score", ROMREGION_ERASE00 )
	ROM_LOAD( "004252.a4",     0x0000, 0x0100, CRC(08a0b011) SHA1(71998728604a152006550869afe60d405643ccf1) ) // Score Rom

	ROM_REGION( 0x0400, "gfx", ROMREGION_ERASE00 )
	/* Note:  Use 004253-01 and 004253-02 or use 004253-03 ONLY, not both together.  Presumably, -03 = data from -02 and -01 */
	ROM_LOAD( "004253-02.j5",  0x0000, 0x0200, CRC(c58ee65d) SHA1(785f842897a2ce92ce2f009e9b6d8e96950deb1f) ) // Picture & S.C. Rom A
	ROM_LOAD( "004253-01.k5",  0x0200, 0x0200, CRC(0d5648a9) SHA1(7a79ca587376678d9735f025d59088e6686fd783) ) // Picture & S.C. Rom B
//  ROM_LOAD( "004253-03.f5",  0x0000, 0x0400, NO_DUMP ) // Picture & S.C. Rom C
ROM_END


ROM_START( jetfighta )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0040, "shell", ROMREGION_ERASE00 )
	ROM_LOAD( "004250.m1",     0x0000, 0x0020, CRC(bee62d20) SHA1(2ea5fd7b087004c37901d2a56da2d6f6dcce9e29) ) // Shell Rom
	ROM_LOAD( "004250.j1",     0x0020, 0x0020, CRC(bee62d20) SHA1(2ea5fd7b087004c37901d2a56da2d6f6dcce9e29) ) // Shell Rom

	ROM_REGION( 0x0020, "singleplayer", ROMREGION_ERASE00 )
	ROM_LOAD( "004251.r5",     0x0000, 0x0020, CRC(bd95f87e) SHA1(4bd863104f1a7260b95f3fb2c13f40b7337d3dd9) ) // Single Player Rom

	ROM_REGION( 0x0200, "score", ROMREGION_ERASE00 )
	ROM_LOAD( "jet.a4",        0x0000, 0x0200, CRC(9e267e44) SHA1(b1c74ab275e30ed41c60e8490eaaf5211ec14ec5) ) // Score Rom

	ROM_REGION( 0x0800, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "jet.j5",        0x0000, 0x0400, CRC(853d61b3) SHA1(c5e1b09153b813b7b4042246e5634cc83de9654c) ) // Picture & S.C. Rom A
	ROM_LOAD( "jet.k5",        0x0400, 0x0400, CRC(a3fada62) SHA1(2efed600683e35ffa10acc5a301e736989c9f236) ) // Picture & S.C. Rom B
ROM_END


ROM_START( lemans )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x2000, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "005837.n5",     0x0000, 0x0800, CRC(21a0c26a) SHA1(2bfe5ff415e4f252caf123ec80a32e6b8220c73a) )
	ROM_LOAD( "005838.n4",     0x0800, 0x0800, CRC(9b8fc4fd) SHA1(faf043922f0536e5a93fe6ed99d712503a8c4eb1) )
	ROM_LOAD( "005839.n6",     0x1000, 0x0800, CRC(4b1139bb) SHA1(c6418466f251054cbfe889895ec9bb55272f7575) )
ROM_END


ROM_START( qwakttl )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "90-2002.9k",    0x0000, 0x0200, CRC(6d3b6270) SHA1(08e295efebc56ed87f56b93b74f87fc7f1df5213) ) // 37-2530n in manual
ROM_END


ROM_START( outlaw )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "0003323.j4",  0x0000, 0x0200, CRC(3166dad9) SHA1(4fca88b4256d8fb3e0deca54a15ffaafb830831e) ) // Rom (8205)
ROM_END


ROM_START( sharkjaw )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "004182.da1",  0x0000, 0x0100, CRC(05242912) SHA1(d3925cde795f04ac04151165bbbff74b15dce5ca) ) // Shark & Fish P-Rom
	ROM_LOAD( "004183.db1",  0x0100, 0x0100, CRC(b161b889) SHA1(009c6fc93174df15fb6a7993a73cfda56c8edfa2) )// Diver P-Rom
ROM_END


ROM_START( steeplec )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0220, "gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "003773-a.4c",  0x0000, 0x0100, CRC(5ddc49b6) SHA1(58eba996703cbb7b3f66ff97357e191c9a3ab340) ) // Horse Graphics
	ROM_LOAD( "003773-b.4d",  0x0100, 0x0100, CRC(e6994cde) SHA1(504f92dba0c8640d55c7412697868582043f3817) ) // Horse Graphics
	ROM_LOAD( "003774.8c",  0x0200, 0x0020, CRC(f3785f4a) SHA1(98f4015049279de5ba109e6dd87bb94071df5860) ) // Bugle
ROM_END


ROM_START( stuntcyc )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0200, "maincpu:004275.f1", ROMREGION_ERASE00 )
	ROM_LOAD( "004275.f1",  0x0000, 0x0200, CRC(4ed5a99d) SHA1(1e5f439bce72e78dfff76fd8f61187c6ef484a64) ) // Motorcycle & Bus

	ROM_REGION( 0x0020, "maincpu:004811.d7", ROMREGION_ERASE00 )
	ROM_LOAD( "004811.d7",  0x0000, 0x0020, CRC(31a09efb) SHA1(fd5d538c9ec1234acf7c74ca0704113d220abbf6) ) // Score Translator
ROM_END


ROM_START( tank )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	/* The "custom" 24-pin ROM used in Atari/Kee Games "Tank" is known as a MOSTEK MK28000P. */
	ROM_REGION( 0x0801, "maincpu:gfx", ROMREGION_ERASE00 )
	ROM_LOAD( "90-2006.k10",  0x0000, 0x0800, CRC(87f5c365) SHA1(bc518a5795ef3ed8a7c0463653d70f60780ddda1) )
ROM_END

ROM_START( tankii )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	/* The "custom" 24-pin ROM used in Atari/Kee Games "Tank" is known as a MOSTEK MK28000P. */
	ROM_REGION( 0x0801, "gfx", ROMREGION_ERASE00 ) // 2049 Byte Size?
	ROM_LOAD( "90-2006.k10" ,0x0000, 0x0801, CRC(c25f6014) SHA1(7bd3fca5f64c928a645ca27c643b736667cef216) )
ROM_END

/*  // NO DUMPED ROMS

ROM_START( astrotrf )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

    ROM_REGION( 0x0400, "gfx", ROMREGION_ERASE00 ) // Region Size unknown, dump size unknown
    ROM_LOAD( "003774.c8",     0x0000, 0x0100, NO_DUMP ) // Bugle
    ROM_LOAD( "003773-02.c4",  0x0100, 0x0100, NO_DUMP ) // Graphics (Astroturf - Rev.A)
ROM_END

*/


/*  // 100% TTL - NO ROMS

// Crossfire (1975)
// Unclear if this is 100% TTL or if it uses a ROM:
// IC description in manual says a rom is used (74186 ROM)
// but the parts list in the same manual mentions no IC 74186!
// Simulated in DICE without ROMs from schematics, so unlikely
// it uses any, and is in fact 100% TTL..
ROM_START ( crossfir )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( eliminat )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( goaliv )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( gotchaat )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( gotchaatc )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( hiway )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( pinpong )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( pursuit )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( quadpong )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( spacrace )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( touchme )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( worldcup )
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( coupdmnd ) // dummy to satisfy game entry
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

ROM_START( coupfran ) // dummy to satisfy game entry
    ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )
ROM_END

*/

} // Anonymous namespace


GAME(1975,  antiairc,  0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Anti-Aircraft",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1975,  crashnsc,  0,        crashnsc, crashnsc, crashnsc_state, empty_init, ROT0,  "Atari",        "Crash 'n Score/Stock Car", MACHINE_IMPERFECT_SOUND)
GAME(1974,  gtrak10,   0,        gtrak10,   gtrak10,  gtrak10_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 10/Trak 10/Formula K",     MACHINE_NOT_WORKING | MACHINE_NO_SOUND)
GAME(1974,  gtrak10a,  gtrak10,  atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 10/Trak 10/Formula K (older)",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1974,  gtrak20,   0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 20/Trak 20/Twin Racer",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1976,  indy4,     0,        indy4,       indy4,    indy4_state, empty_init, ROT0,  "Atari/Kee",    "Indy 4",           MACHINE_IMPERFECT_SOUND)
GAME(1975,  indy800,   0,        atarikee,        0, atarikee_state, empty_init, ROT90, "Atari/Kee",    "Indy 800",         MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1975,  jetfight,  0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Jet Fighter/Jet Fighter Cocktail/Launch Aircraft (set 1)",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1975,  jetfighta, jetfight, atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Jet Fighter/Jet Fighter Cocktail/Launch Aircraft (set 2)",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1976,  lemans,    0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Le Mans",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1976,  outlaw,    0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Outlaw",           MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1974,  qwakttl,   0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Qwak!/Quack",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1975,  sharkjaw,  0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Horror Games",    "Shark JAWS",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1975,  steeplec,  0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari",        "Steeplechase",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1976,  stuntcyc,  0,        stuntcyc, stuntcyc, stuntcyc_state, empty_init, ROT0,  "Atari",        "Stunt Cycle",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1974,  tank,      0,        tank,         tank, tank_state,     empty_init, ROT0,  "Atari/Kee",    "Tank/Tank Cocktail",     MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
GAME(1975,  tankii,    0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Tank II",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING)

// MISSING ROM DUMPS
//GAME(1975,  astrotrf,  steeplec, atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Astroturf",        MACHINE_NO_SOUND | MACHINE_NOT_WORKING)

// 100% TTL
//GAME(1974,  coupfran,  worldcup, atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari Europe", "Coup Franc",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1974,  coupdmnd,  worldcup, atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari France", "Coup du Monde",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1975,  crossfir,  0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Crossfire",        MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1973,  eliminat,  0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Elimination!",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1975,  goaliv,    0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Goal IV",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1973,  gotchaat,  0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Gotcha",           MACHINE_NO_SOUND | MACHINE_NOT_WORKING) //?
//GAME(1973,  gotchaatc, 0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Gotcha Color",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING) //?
//GAME(1975,  hiway,     0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Hi-Way/Highway",   MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1974,  pinpong,   0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Pin Pong",         MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1975,  pursuit,   0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Pursuit",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1974,  quadpong,  eliminat, atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Quadrapong",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1973,  spacrace,  0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Space Race",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
//GAME(1974,  touchme,   0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "Touch-Me",         MACHINE_NO_SOUND | MACHINE_NOT_WORKING) //?
//GAME(1974,  worldcup,  0,        atarikee, 0, atarikee_state, empty_init, ROT0,  "Atari",        "World Cup/World Cup Football",   MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
