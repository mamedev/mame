// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Scott Stone, Raúl Federico Lacabanne
/***************************************************************************

 Taito Discrete Hardware Games


 Game Name(s)                                                        Part #'s       Data      PROM/ROM Chip Numbers
 ------------------------------------------------------------------+--------------+---------+---------------------------------
 Anti-Aircraft (1975) (clone of Atari's Anti-Aircraft)                              YES
 Astro Race (11/1973) (clone of Atari's Space Race)                                 UNKNOWN
 Attack (09/1976)                                                                   UNKNOWN
 Attack UFO (08/1974)                                                               UNKNOWN
 Avenger (??/1976) (clone of Electra's Avenger)                                     YES
 Ball Park (??/1974) (clone of Midway's Ball Park)                                  YES
 Basketball (04/1974) (clone of Midway's TV Basketball)                             NO
 Bombs Away (??/1977) (clone of Meadows' Bombs Away)                                YES
 Cisco/Fisco 400 (04/1977)                                                          YES        24 Chips of various sizes
 Clean Sweep (??/1976) (clone of Ramtek's Clean Sweep)                              YES
 Clean Sweep II (??/1976) (clone of Ramtek's Clean Sweep)                           YES
 Crashing Race (06/1976) (clone of Atari's Crash'n Score?)                          UNKNOWN
 Cross Fire (08/1977) (clone of PSE's Bazooka)                                      YES
 Davis Cup (12/1973) (clone of Atari's Coupe Davis / Pong Doubles?)                 NO
 Dead Heat (??/1975)                                                                UNKNOWN
 Elepong (07/1973)                                                                  UNKNOWN
 Flying Fortress (??/1977) (clone of Electra's Flying Fortress?)                    YES
 Flying Fortress II (06/1977)                                                       UNKNOWN
 Gunman (10/1977)                                                                   YES        8 x 32bytes (or 11? )
 Interceptor (03/1976)                                                              UNKNOWN
 Missile-X (??/1977)                                                                YES        10 - (5 x 512bytes, 5x32bytes)
 Pro Hockey (11/1973)                                                               UNKNOWN
 Road Champion (04/1977) (clone of Williams' Road Champion?)                        YES
 Road Champion S (06/1977)                                                          UNKNOWN
 Safari (??/1977) (clone of Gremlin's Safari?)                                      UNKNOWN
 Soccer (11/1973)                                                                   UNKNOWN
 Soccer Deluxe (??/1977)                                                            UNKNOWN
 Speed Race (11/1974)                                                               YES
 Speed Race CL-5 (10/1978)                                                          UNKNOWN
 Speed Race Deluxe (08/1975)                                                        UNKNOWN
 Speed Race Twin (04/1976)                                                          UNKNOWN
 Speed Race GP-5 (03/1980)                                                          UNKNOWN
 Super Block (02/1978)                                                              UNKNOWN
 Super Speed Race (12/1977)                                                         UNKNOWN
 Super Speed Race V (07/1978)                                                       UNKNOWN
 Super Speed Race GP-V (??/1980)                                                    UNKNOWN
 Table Football (??/1977) (clone of Exidy's Table Football?)                        UNKNOWN
 Tahitian (??/1975)                                                                 UNKNOWN
 Tennis (??/1977)                                                                   UNKNOWN
 Top Bowler (06/1978)                                                               UNKNOWN
 T. T. Ball Park (??/1974) (clone of Midway's Ball Park)                            YES
 T. T. Block (08/1977)                                                              YES        1 x 2048bytes
 T. T. Block C (05/1978)                                                            UNKNOWN
 T. T. Block CU (08/1978)                                                           UNKNOWN
 T. T. Speed Race (06/1978)                                                         UNKNOWN
 T. T. Speed Race CL (10/1978)                                                      YES
 T. T. Top Bowler (??/1978)                                                         UNKNOWN
 T. T. Zun Zun Block (??/1979)                                                      YES        3 - (2 x 512bytes, 1 x 32bytes)
 Wall Block (08/1978)                                                               UNKNOWN
 Wall Break (01/1977)                                                               UNKNOWN
 Western Gun (09/1975)                                                              NO         4 x 32bytes (not dumped, reconstructed)
 Zun Zun Block (04/1979)                                                            YES        3 - (2 x 512bytes, 1 x 32bytes)

***************************************************************************/


#include "emu.h"

#include "machine/netlist.h"
#include "netlist/devices/net_lib.h"
#include "video/fixfreq.h"

#include "screen.h"
#include "speaker.h"

#include "nl_westgun.h"


namespace {

// copied by Pong, not accurate for this driver!
// start
#define MASTER_CLOCK    7159000
#define V_TOTAL         (0x105+1)       // 262
#define H_TOTAL         (0x1C6+1)       // 454

#define HBSTART                 (H_TOTAL)
#define HBEND                   (80)
#define VBSTART                 (V_TOTAL)
#define VBEND                   (16)

#define HRES_MULT                   (1)
// end


class taitottl_state : public driver_device
{
public:
	taitottl_state(const machine_config &mconfig, device_type type, const char *tag)
	: driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_video(*this, "fixfreq")
	{
	}

	void taitottl(machine_config &config);

private:
	// devices
	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;

	// driver_device overrides
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	virtual void video_start() override ATTR_COLD;
};


static NETLIST_START(taitottl)
{
	SOLVER(Solver, 48000)
//  PARAM(Solver.FREQ, 48000)
	PARAM(Solver.ACCURACY, 1e-4) // works and is sufficient

	// schematics
	//...

	//  NETDEV_ANALOG_CALLBACK(sound_cb, sound, exidyttl_state, sound_cb, "")
	//  NETDEV_ANALOG_CALLBACK(video_cb, videomix, fixedfreq_device, update_vid, "fixfreq")
}



void taitottl_state::machine_start()
{
}

void taitottl_state::machine_reset()
{
}


void taitottl_state::video_start()
{
}

void taitottl_state::taitottl(machine_config &config)
{
	// basic machine hardware
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(netlist_taitottl);

	// video hardware
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(MASTER_CLOCK);
	m_video->set_horz_params(H_TOTAL-67,H_TOTAL-40,H_TOTAL-8,H_TOTAL);
	m_video->set_vert_params(V_TOTAL-22,V_TOTAL-19,V_TOTAL-12,V_TOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.30);
}


/***************************************************************************

 Western Gun (Taito, 1975)

 Designed by Tomohiro Nishikado. Main PCB "WN" (WNR00002/3/4, 177 TTL chip
 locations A1-O14), credit PCB SPN00006A and a separate sound PCB
 (WNR00001). Both netlists are in nl_westgun.cpp: the sound PCB runs as its
 own netlist sound device, fed with the seven signals the main PCB sends
 through the harness (footsteps L and R, shot, "pon", hit, rock, cactus).

 Timing: 14.31818 MHz crystal (the parts list says 14.314 MHz) / 2 = pixel
 clock. 455 clocks per line, 262 lines per frame (60.05 Hz), like Pong:
   HBlank 0 to 79, HSync 32 to 63, VBlank 0 to 15, VSync 4 to 7

 Controls: per player, an 8-way stick to walk, a trigger, and a 3-position
 lever that sets the gun angle (up / center / down). The gun angle lever is
 mapped to the right stick: up, down, or centered when released.

 Sources: Taito service schematics, scans courtesy of John Robertson (John's
 Jukes, flippers.com), published by Caitlyn Pascal (Pinball Novice,
 pinballnovice.blogspot.com) and on archive.org. Gameplay video preserved
 by the Lost Media Wiki ("Western Gun (lost Taito arcade game; 1975)"),
 used to reconstruct the PROMs and to check timing, levels and sound.

 TODO / FIXME:
 - The four 32x8 PROMs (82S123) have never been dumped; the contents used
   here were reconstructed from gameplay video (BAD_DUMP).
 - The left gunman's horizontal stops are drawn on the schematic as a copy
   of the right gunman's, not mirrored, so he can walk past the centre. The
   netlist keeps them as drawn: photos of Taito's own machine show him in
   the right half, while on the gameplay video he never crosses (see
   nl_westgun.cpp).
 - The gun angle lever may stay where it is left on the real cabinet (the
   instruction card says the angle "can be changed"); not confirmed.
 - Monitor input impedance and audio input level are unknown.
 - Sound PCB: the trimmer settings, the noise level of the noise transistor
   and the supply of the LM3900s are not known (see nl_westgun.cpp). Input
   N6 (an output attenuator) is driven by no schematic and is left off.
 - Power-on: both credit PCB 74121s fire, so the machine starts with one
   free game. The sound is muted for the first 1.5 s while the coupling
   capacitors of the sound PCB charge.
 - See the FIXME and UNCERTAIN comments in nl_westgun.cpp.

***************************************************************************/

class westgun_state : public driver_device
{
public:
	westgun_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
		, m_gun(*this, "maincpu:gun%u", 0U)
		, m_gun_port(*this, "GUN%u", 0U)
		, m_lamp(*this, "lamp0")
		, m_snd_in(*this, "sound_nl:in%u", 0U)
		, m_sound_nl(*this, "sound_nl")
	{
	}

	void westgun(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(gun_changed);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	// Video mix levels (high-impedance load): sync 0.1 V, gunman dark parts
	// 1.9 V (black), score and cactus 2.25 V, background 2.55 V (light grey,
	// as on gameplay video), rocks and gunmen 2.7 V, bullets 2.85 V (white).
	// fixfreq expects the black level at 1.5 V.
	static constexpr double VIDEO_BLACK_LEVEL = 1.9;

	// The zone decoders and multiplexers glitch for 40-60 ns at cell edges (rippling counters). A real
	// monitor does not show them; fixfreq would draw them as thin lines. Changes of the video level that
	// last less than this are dropped. A pixel is 140 ns and the narrowest real detail is about two pixels,
	// so 120 ns keeps every real pixel and also removes slower glitches (80-120 ns) seen on some builds.
	static constexpr int VIDEO_GLITCH_NS = 120;
	double m_vid_pending = 0.0;
	attotime m_vid_pending_time;
	bool m_vid_pending_valid = false;

	// The video reaches the monitor through 4.7 uF (pin G38), so the monitor only sees changes around the
	// average level. While a hit gunman lies on the ground, the board draws him by inverting the whole
	// G-MAN signal (7486 L2): everything but the gunman goes up by 0.3 V. Through the coupling capacitor
	// the background stays where it was and the gunman shows dark, as on gameplay video; with DC levels
	// the whole screen would turn white. VIDEO_AVG_LEVEL is the average of a normal frame as seen here, so that
	// the background of a normal frame keeps the level it has without the capacitor. The capacitor also makes
	// the top of the field a little brighter (it recharges during vertical blanking), as seen in footage.
	static constexpr double VIDEO_AVG_LEVEL = 2.387;
	static constexpr double VIDEO_AC_TAU = 4.7e-6 * 470.0; // FIXME: monitor input impedance unknown; 470 Ohm chosen to match the top-of-field tilt seen in footage
	double m_vid_avg = VIDEO_AVG_LEVEL;

	NETDEV_ANALOG_CALLBACK_MEMBER(video_cb);
	NETDEV_ANALOG_CALLBACK_MEMBER(lamp_cb);
	NETDEV_ANALOG_CALLBACK_MEMBER(play_meter_cb);

	// Sound PCB inputs: N7, N8, N9, N10, N11, N12, N13. Each one goes through 220 ohm and 0.01 uF on the
	// sound PCB, or into a 74121: changes shorter than a couple of microseconds have no effect there, and
	// the netlist logic inputs cannot take two changes before they are applied. So every change is held
	// for SND_DEGLITCH_US before it is passed on; the shot (N10) is a 128 ns pulse into a 74121 and is
	// stretched instead.
	static constexpr int SND_INPUTS = 7;
	static constexpr int SND_SHOT = 3;
	static constexpr int SND_DEGLITCH_US = 2;
	void snd_change(int which, int state);
	TIMER_CALLBACK_MEMBER(snd_commit);
	TIMER_CALLBACK_MEMBER(snd_shot_end);
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n7_cb)  { snd_change(0, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n8_cb)  { snd_change(1, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n9_cb)  { snd_change(2, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n10_cb) { snd_change(3, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n11_cb) { snd_change(4, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n12_cb) { snd_change(5, data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(snd_n13_cb) { snd_change(6, data); }
	int m_snd_pending[SND_INPUTS]{};
	emu_timer *m_snd_timer[SND_INPUTS]{};
	emu_timer *m_snd_shot_timer = nullptr;

	// The netlist starts with every capacitor discharged. On the sound PCB the coupling capacitors take
	// about a second to charge, and SOUND OUT jumps by almost 3 V and slowly comes back: a loud thump.
	// The output is muted while that settles and then faded in.
	static constexpr int SND_MUTE_MS = 1500;
	static constexpr int SND_FADE_STEPS = 10;
	static constexpr int SND_FADE_STEP_MS = 20;
	TIMER_CALLBACK_MEMBER(snd_fade);
	emu_timer *m_snd_fade_timer = nullptr;
	int m_snd_fade_step = 0;

	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
	required_device_array<netlist_mame_logic_input_device, 6> m_gun;
	required_ioport_array<2> m_gun_port;
	output_finder<> m_lamp;
	required_device_array<netlist_mame_logic_input_device, 7> m_snd_in;
	required_device<netlist_mame_sound_device> m_sound_nl;
};

static const int WG_NS_PER_CLOCK  = static_cast<int>((double) netlist::config::INTERNAL_RES::value / (double) 7159090 + 0.5);
static const int WG_MASTER_CLOCK  = static_cast<int>((double) netlist::config::INTERNAL_RES::value / (double) WG_NS_PER_CLOCK + 0.5);
static constexpr int WG_H_TOTAL = 455;
static constexpr int WG_V_TOTAL = 262;

INPUT_CHANGED_MEMBER(westgun_state::gun_changed)
{
	// gun angle lever: one contact to ground per position
	const ioport_value v = m_gun_port[param]->read();
	const bool up = BIT(v, 0);
	const bool down = BIT(v, 1);
	m_gun[param * 3 + 0]->write(up && !down);
	m_gun[param * 3 + 1]->write(up == down);
	m_gun[param * 3 + 2]->write(down && !up);
}

void westgun_state::machine_start()
{
	save_item(NAME(m_vid_pending));
	save_item(NAME(m_vid_pending_time));
	save_item(NAME(m_vid_pending_valid));
	save_item(NAME(m_vid_avg));
	save_item(NAME(m_snd_pending));
	save_item(NAME(m_snd_fade_step));
	m_snd_fade_timer = timer_alloc(FUNC(westgun_state::snd_fade), this);
	for (int i = 0; i < SND_INPUTS; i++)
		m_snd_timer[i] = timer_alloc(FUNC(westgun_state::snd_commit), this);
	m_snd_shot_timer = timer_alloc(FUNC(westgun_state::snd_shot_end), this);
}

void westgun_state::machine_reset()
{
	m_snd_fade_step = 0;
	m_sound_nl->set_output_gain(ALL_OUTPUTS, 0.0);
	m_snd_fade_timer->adjust(attotime::from_msec(SND_MUTE_MS));
}

TIMER_CALLBACK_MEMBER(westgun_state::snd_fade)
{
	m_snd_fade_step++;
	m_sound_nl->set_output_gain(ALL_OUTPUTS, float(m_snd_fade_step) / float(SND_FADE_STEPS));
	if (m_snd_fade_step < SND_FADE_STEPS)
		m_snd_fade_timer->adjust(attotime::from_msec(SND_FADE_STEP_MS));
}

void westgun_state::snd_change(int which, int state)
{
	if (which == SND_SHOT)
	{
		// rising edge: a 1 ms pulse (the 74121 only needs the edge)
		if (state && !m_snd_shot_timer->enabled())
		{
			m_snd_in[SND_SHOT]->write(1);
			m_snd_shot_timer->adjust(attotime::from_msec(1));
		}
		return;
	}
	m_snd_pending[which] = state;
	m_snd_timer[which]->adjust(attotime::from_usec(SND_DEGLITCH_US), which);
}

TIMER_CALLBACK_MEMBER(westgun_state::snd_commit)
{
	m_snd_in[param]->write(m_snd_pending[param]);
}

TIMER_CALLBACK_MEMBER(westgun_state::snd_shot_end)
{
	m_snd_in[SND_SHOT]->write(0);
}

NETDEV_ANALOG_CALLBACK_MEMBER(westgun_state::video_cb)
{
	// the netlist also reports unchanged levels at fixed points of the line; passing them on only splits
	// fixfreq's line fragments (and can leave a one-sample gap at the split)
	if (m_vid_pending_valid && std::abs(data - m_vid_pending) < 0.005)
		return;
	if (m_vid_pending_valid)
	{
		// inertial filter: a level is passed on only once it has lasted VIDEO_GLITCH_NS
		if ((time - m_vid_pending_time) >= attotime::from_nsec(VIDEO_GLITCH_NS))
			m_video->update_composite_monochrome(m_vid_pending - (m_vid_avg - VIDEO_AVG_LEVEL) - (VIDEO_BLACK_LEVEL - 1.5), m_vid_pending_time);
		// coupling capacitor: the average follows the level that has just ended
		const double dt = (time - m_vid_pending_time).as_double();
		m_vid_avg += (m_vid_pending - m_vid_avg) * (dt / (dt + VIDEO_AC_TAU)); // backward Euler, cheaper than exp()
	}
	m_vid_pending = data;
	m_vid_pending_time = time;
	m_vid_pending_valid = true;
}

NETDEV_ANALOG_CALLBACK_MEMBER(westgun_state::lamp_cb)
{
	// "2 Play" lamp: H4 is low while lit
	m_lamp = (data < 2.5) ? 1 : 0;
}

NETDEV_ANALOG_CALLBACK_MEMBER(westgun_state::play_meter_cb)
{
	// play meter: H3 is low while counting
	machine().bookkeeping().coin_counter_w(0, (data < 2.5) ? 1 : 0);
}

void westgun_state::westgun(machine_config &config)
{
	// basic machine hardware
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(westgun));

	NETLIST_LOGIC_INPUT(config, "maincpu:coin",    "SW_COIN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:start",   "SW_START.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coinage", "CR_SW_SLIDE.POS", 0);

	NETLIST_LOGIC_INPUT(config, "maincpu:l_left",    "SW_L_LEFT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:l_right",   "SW_L_RIGHT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:l_down",    "SW_L_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:l_up",      "SW_L_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:l_trigger", "SW_L_TRIGGER.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:r_left",    "SW_R_LEFT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:r_right",   "SW_R_RIGHT.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:r_down",    "SW_R_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:r_up",      "SW_R_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:r_trigger", "SW_R_TRIGGER.POS", 0);

	NETLIST_LOGIC_INPUT(config, m_gun[0], "SW_L_GUN_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_gun[1], "SW_L_GUN_CENTER.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_gun[2], "SW_L_GUN_DOWN.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_gun[3], "SW_R_GUN_UP.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_gun[4], "SW_R_GUN_CENTER.POS", 0);
	NETLIST_LOGIC_INPUT(config, m_gun[5], "SW_R_GUN_DOWN.POS", 0);

	NETLIST_ANALOG_INPUT(config, "maincpu:vr_t", "VR_T.DIAL").set_mult_offset(1.0 / 100.0, 0.0);

	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("videomix", FUNC(westgun_state::video_cb));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:lamp").set_params("lamp_2play", FUNC(westgun_state::lamp_cb));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:meter").set_params("play_meter", FUNC(westgun_state::play_meter_cb));

	// signals to the sound PCB (connector G -> harness -> sound PCB edge N)
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd7").set_params("CN_G7", FUNC(westgun_state::snd_n7_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd8").set_params("CN_G8", FUNC(westgun_state::snd_n8_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd9").set_params("CN_G39", FUNC(westgun_state::snd_n9_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd10").set_params("CN_G37", FUNC(westgun_state::snd_n10_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd11").set_params("CN_G40", FUNC(westgun_state::snd_n11_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd12").set_params("CN_G4", FUNC(westgun_state::snd_n12_cb));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:snd13").set_params("CN_G6", FUNC(westgun_state::snd_n13_cb));

	// video hardware
	SCREEN(config, "screen");
	FIXFREQ(config, m_video)
		.set_monitor_clock(WG_MASTER_CLOCK)
		// The composite sync is the XOR of H and V sync; fixfreq locks a few lines late on it, so the
		// vertical window is moved up and the last 6 lines (count 256 to 261) are not shown.
		//                Length of active video, end of front porch, end of sync signal, end of line/frame
		.set_horz_params(WG_H_TOTAL - 80,          WG_H_TOTAL - 48,     WG_H_TOTAL - 16,    WG_H_TOTAL)
		.set_vert_params(WG_V_TOTAL - 22,          WG_V_TOTAL - 20,     WG_V_TOTAL - 16,     WG_V_TOTAL)
		.set_fieldcount(1)
		.set_threshold(0.5)
		.set_gain(1.05)
		.set_horz_scale(4)
		.set_screen("screen");

	// sound hardware: the sound PCB (WNR00001)
	SPEAKER(config, "mono").front_center();
	NETLIST_SOUND(config, "sound_nl", 48000)
		.set_source(NETLIST_NAME(westgun_sound))
		.add_route(ALL_OUTPUTS, "mono", 1.0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[0], "I_N7.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[1], "I_N8.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[2], "I_N9.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[3], "I_N10.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[4], "I_N11.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[5], "I_N12.IN", 0);
	NETLIST_LOGIC_INPUT(config, m_snd_in[6], "I_N13.IN", 0);
	// SOUND OUT: shots about +/-1.2 V, a gunman falling about -1.4 V with spikes beyond -2 V (FIXME: the
	// monitor's audio input and volume setting are unknown). 5 V full scale leaves room for all of them.
	NETLIST_STREAM_OUTPUT(config, "sound_nl:cout0", 0, "OUTPUT").set_mult_offset(1.0 / 5.0, 0.0);
}


/***************************************************************************

 Game driver(s)

 ***************************************************************************/

static INPUT_PORTS_START( westgun )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 )  NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_START1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "start")

	PORT_START("P1") // left gunman
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_LEFT )  PORT_8WAY PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "l_left")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_RIGHT ) PORT_8WAY PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "l_right")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_DOWN )  PORT_8WAY PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "l_down")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP )    PORT_8WAY PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "l_up")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON1 )                      PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "l_trigger")

	PORT_START("P2") // right gunman
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_LEFT )  PORT_8WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "r_left")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_RIGHT ) PORT_8WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "r_right")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_DOWN )  PORT_8WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "r_down")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP )    PORT_8WAY PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "r_up")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON1 )                      PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "r_trigger")

	PORT_START("GUN0") // left gunman's gun angle lever
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP )   PORT_2WAY PORT_PLAYER(1) PORT_NAME("P1 Gun Up")   PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(westgun_state::gun_changed), 0)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN ) PORT_2WAY PORT_PLAYER(1) PORT_NAME("P1 Gun Down") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(westgun_state::gun_changed), 0)

	PORT_START("GUN1") // right gunman's gun angle lever
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP )   PORT_2WAY PORT_PLAYER(2) PORT_NAME("P2 Gun Up")   PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(westgun_state::gun_changed), 1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN ) PORT_2WAY PORT_PLAYER(2) PORT_NAME("P2 Gun Down") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(westgun_state::gun_changed), 1)

	PORT_START("DSW") // slide switch on the credit PCB; FIXME: which position is which is not confirmed
	PORT_DIPNAME( 0x01, 0x00, DEF_STR( Coinage ) ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coinage")
	PORT_DIPSETTING(    0x00, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x01, DEF_STR( 1C_2C ) )

	PORT_START("VR_T")
	PORT_ADJUSTER( 50, "VR - Game Time" ) NETLIST_ANALOG_PORT_CHANGED("maincpu", "vr_t")
INPUT_PORTS_END


/*

 Fisco 400

 label  loc. Part #
 ==========================================================
 TOP PCB : [FS070001 FSN00001A]
 CR11   L9  MMI 6301
 FS01   J10 Texas Instruments 74S288 (read as AMD 74S288)
 FS02   D10 MMI 6301
 FS03   E10 MMI 6301
 FS04   A7  Intersil IM5624
 FS05   B7  Intersil IM5624
 FS06   C7  Intersil IM5624
 FS07   D7  Intersil IM5624
 FS08   E7  Intersil IM5624
 FS09   A6  Intersil IM5624
 FS10   B6  Intersil IM5624
 FS11   C6  Intersil IM5624
 FS12   D6  Intersil IM5624

 Bottom PCB : [FS070002A FSN00002A]
 FS13   H8  Texas Inst. 74S287 (read as national 74S287)
 FS14   J8  Texas Inst. 74S287 (read as national 74S287)
 FS15   K8  Texas Inst. 74S287 (read as national 74S287)
 FS16   L8  Texas Inst. 74S287 (read as national 74S287)
 FS17   M8  Texas Inst. 74S287 (read as national 74S287)
 FS18   A8  MMI 6306 (read as Harris 7621)
 FS19   B8  MMI 6306 (read as Harris 7621)
 FS20   C8  MMI 6306 (read as Harris 7621)
 FS21   D8  MMI 6306 (read as Harris 7621)
 FS22   E8  MMI 6306 (read as Harris 7621)
 FS23   F8  MMI 6306 (read as Harris 7621)

*/

ROM_START( fisco400 )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "cr11.l9",      0x0000, 0x0100, CRC(b3250118) SHA1(ab8bfa11b112b03b8ff00b09b3e6d9b221051ad2) ) // Score
	ROM_LOAD( "fs01.j10",     0x0000, 0x0020, CRC(0a11a36a) SHA1(4064cc76f8565514d692ae9e00a9c7533f0c067c) ) // Game Control
	ROM_LOAD( "fs02.d10",     0x0000, 0x0100, CRC(e95f6e38) SHA1(f78cebe214d712bfe08a93fedbf8a394036dc434) ) // Checkered Flag
	ROM_LOAD( "fs03.e10",     0x0000, 0x0100, CRC(1e7f6bec) SHA1(ed897c599542194be654650c1627879ba4db4d16) ) // Insert Coin Graphic
	ROM_LOAD( "fs04.a7",      0x0000, 0x0200, CRC(c9be1200) SHA1(6471e91a09d7644777bb594e3cf4357afb389a5d) ) // Track Graphics
	ROM_LOAD( "fs05.b7",      0x0000, 0x0200, CRC(2d9786da) SHA1(869df761c9ad9f90f56f558880ec405dfc56b6d9) ) // Track Graphics
	ROM_LOAD( "fs06.c7",      0x0000, 0x0200, CRC(cbf412fb) SHA1(3fb00127ed19758db35a4ab148ba531c6f2e520f) ) // Track Graphics
	ROM_LOAD( "fs07.d7",      0x0000, 0x0200, CRC(f6014074) SHA1(522b98f62a3de2980a615723d88542cbb23a7fa3) ) // Track Graphics
	ROM_LOAD( "fs08.e7",      0x0000, 0x0200, CRC(9b0d955b) SHA1(9d676bee180c57cfce9c8a6929a16d00eca2a468) ) // Track Graphics
	ROM_LOAD( "fs09.a6",      0x0000, 0x0200, CRC(f278ac29) SHA1(6287ee2f922c01f2f027103f04684ca952ece479) ) // Track Graphics
	ROM_LOAD( "fs10.b6",      0x0000, 0x0200, CRC(7fe466d2) SHA1(ad07f2fb7fe0ad35dbd41f53dc53415894b8de2f) ) // Track Graphics
	ROM_LOAD( "fs11.c6",      0x0000, 0x0200, CRC(13747458) SHA1(65611ea3011b65869bf5482f343476b6a50404a5) ) // Track Graphics
	ROM_LOAD( "fs12.d6",      0x0000, 0x0200, CRC(91a8b55b) SHA1(7d01ef51ec75af3d05f1a5a903d4cc112de433ba) ) // Track Graphics
	ROM_LOAD( "fs13.8h",      0x0000, 0x0100, CRC(2717181d) SHA1(2bee55d004fbbb991dfc95aba1d16be6fd65e7b3) ) // Speed Data Storage
	ROM_LOAD( "fs14.8j",      0x0000, 0x0100, CRC(fb2dc57d) SHA1(cb08fce0988acc920158433e5b54666e6edb78ea) ) // Speed Data Storage
	ROM_LOAD( "fs15.8k",      0x0000, 0x0100, CRC(76414291) SHA1(d90d0eb639887ed58dfee9256b808d59a02925ec) ) // Speed Data Storage
	ROM_LOAD( "fs16.8l",      0x0000, 0x0100, CRC(32cf6200) SHA1(648d6a1bfa561641fa5dd368a7a8c7c73bd339b4) ) // Speed Data Storage
	ROM_LOAD( "fs17.8m",      0x0000, 0x0100, CRC(aff8ac17) SHA1(4a35dcab142238b7247ea14a8b1c0eeeded792fc) ) // Speed Data Storage
	ROM_LOAD( "fs18.8a",      0x0000, 0x0200, CRC(4e354f7d) SHA1(8e2270c3eddefdd62f807d37a581b6fb1dc44e5e) ) // Car Form
	ROM_LOAD( "fs19.8b",      0x0000, 0x0200, CRC(9813b6ea) SHA1(3a2dca63bbae3f894061f1a4726686149e12b08e) ) // Car Form
	ROM_LOAD( "fs20.8c",      0x0000, 0x0200, CRC(77acbc5c) SHA1(bc371002d8fd4f38fc15a26cb82e0405308c8cf9) ) // Car Form
	ROM_LOAD( "fs21.8d",      0x0000, 0x0200, CRC(b24e6610) SHA1(d5e87aa63b8d7d0f71ad85b8670cba786bef29c7) ) // Car Form
	ROM_LOAD( "fs22.8e",      0x0000, 0x0200, CRC(b71eacb0) SHA1(c26b260f5cdbf72a2b069f17ca73757dfe92218f) ) // Car Form
	ROM_LOAD( "fs23.8f",      0x0000, 0x0200, CRC(48171b93) SHA1(b6a87710a8132cf179e65411c45fbcb7a41eb11e) ) // Car Form
ROM_END

/*

 Gunman

 label  loc. Part #
 ==========================================================
 CR11   N5  74s287      yes, it says CRxx not GNxx
 GN10   H5  5623
 GN09   N6  soldered in
 GN08   J7  IM5200CJG
 GN07   L9  soldered in
 GN06   H6  7621
 GN05   G9  74s287
 GN04   F9  7643
 GN03   D9  7621
 GN02   C9  74s287
 GN01   B9  7643

*/

ROM_START( gunman )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "cr11.n5",      0x0000, 0x0200, CRC(8e2ec052) SHA1(b849080c9ed325a478739fbdf315c8a6c2bb7bd7) )
	ROM_LOAD( "gn10.h5",      0x0000, 0x0200, CRC(a976c4c7) SHA1(f2fb56ccec99ceb19d607bee3b4cca31d6db58fd) )
	ROM_LOAD( "gn06.h6",      0x0000, 0x0400, CRC(17376de6) SHA1(4ef660da9d37024a13925af12a7e102a49c67ff6) )
	ROM_LOAD( "gn05.g9",      0x0000, 0x0200, CRC(f3d7f6cb) SHA1(7abf445cc814dc242ebf2393e9c1335ba4aedb90) )
	ROM_LOAD( "gn04.f9",      0x0000, 0x0800, CRC(dec942db) SHA1(165d8594e07837fd4a87895f0a350d5ed8112ead) )
	ROM_LOAD( "gn03.d9",      0x0000, 0x0400, CRC(b0e6e473) SHA1(9665608b7ec1dfb39e4e1df74adbfc773e9a6aa7) )
	ROM_LOAD( "gn02.c9",      0x0000, 0x0200, CRC(897ae7b8) SHA1(2e91bc8336f8620faedd5329ce7d9734f19a2cfa) )
	ROM_LOAD( "gn01.b9",      0x0000, 0x0800, CRC(69474a3a) SHA1(7396f1be991a0e6207eaa79e0206a5286a8d615d) )
ROM_END

/*

 Missile-X
 14.314 mhz XTAL

 label  loc. Part #     Use?
 ==========================================================
 CR11   L4  74s287      numerics (yes, it says CRxx not GNxx)
 MS09   F6  74s287      ground explosion
 MS08   C2  74s287      400pt jeep graphics
 MS07   N8  74s287      player missile
 MS06   M8  74s287      missile animated graphics
 MS05   11F IM5610      200pt tank R->L graphic
 MS05   11E IM5610      200pt tank L->R graphic
 MS04   N7  IM5610      player missile trajectory pattern
 MS03   F3  IM5610      anti-missile ack-ack graphics
 MS02   L12 IM5610      missile left/right position
 MS01   D8  IM5610      100pt tanks graphics

*/

ROM_START( missilex )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "cr11.4l",      0x0000, 0x0200, CRC(3d10a407) SHA1(1a85581c34d7e6766eaebbcc9895ed0ab2f94387) )
	ROM_LOAD( "ms09.6f",      0x0000, 0x0200, CRC(80787642) SHA1(9de2419f0ba16f9c2b06e417c1ebba441fdae053) )
	ROM_LOAD( "ms08.2c",      0x0000, 0x0200, CRC(dd785590) SHA1(7ba6b6f6091595852d6feaef5a029b2aca684440) )
	ROM_LOAD( "ms07.8n",      0x0000, 0x0200, CRC(e278d03a) SHA1(c40975e5807936fed40cda4a6881f6aef0e7f350) )
	ROM_LOAD( "ms06.8m",      0x0000, 0x0200, CRC(fe6c9192) SHA1(d110e010cf685ee18479ca7f890fa9da2fa71603) )
	ROM_LOAD( "ms05.11f",     0x0000, 0x0020, CRC(845fe0cc) SHA1(ce8db615c1f7be242fc2ee25c1ef75e8608a771a) )
	ROM_LOAD( "ms05.11e",     0x0000, 0x0020, CRC(845fe0cc) SHA1(ce8db615c1f7be242fc2ee25c1ef75e8608a771a) )
	ROM_LOAD( "ms04.7n",      0x0000, 0x0020, CRC(34d0bee4) SHA1(41848def6aeb128ec985c158f3ed01c5b20bdcf6) )
	ROM_LOAD( "ms03.3f",      0x0000, 0x0020, CRC(d139f5fa) SHA1(29c05143d05553c2cb2831f9624f307f59436850) )
	ROM_LOAD( "ms02.12l",     0x0000, 0x0020, CRC(157b7e68) SHA1(d1a98267af1562e6126faaf0850906224f8a608d) )
	ROM_LOAD( "ms01.8d",      0x0000, 0x0020, CRC(e89e76c3) SHA1(1149b5d1f93baa8aecd54a618083cc13b63a894d) )
ROM_END

// Taito PCB labeled "SG070011B SGN00005B". 14.314 MHz xtal, 1 bank of 4 dip switches.
ROM_START( speedrac )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "sd01_6331.k3",    0x000, 0x020, CRC(a2b1ea60) SHA1(04d6bc161aa273981b64985f5a4eacf7eab2f6d0) )
	ROM_LOAD( "sd02_6331.k4",    0x000, 0x020, CRC(4884ce39) SHA1(09262de3b421c41762643ef084e009b2a410e656) )
	ROM_LOAD( "sd03_6301.j3",    0x000, 0x100, CRC(1c0d7450) SHA1(c487eeeb9a2a781a10f4eb8fe50bd5080f66ba3d) )
	ROM_LOAD( "sd04_6301.j13",   0x000, 0x100, CRC(013c8aea) SHA1(e2eea2fc553976a7e75cf2dcd234315808a05800) )
	ROM_LOAD( "sd05_6301.d12",   0x000, 0x100, CRC(d10920ee) SHA1(39bcff62a028373193875f873a76a42b9105a647) )
	ROM_LOAD( "sd06_mb7054.a13", 0x000, 0x400, CRC(d5e958f5) SHA1(caf1fee287890466ec6ac6399c66b91c50981026) )
	ROM_LOAD( "sd07_mb7054.a14", 0x000, 0x400, CRC(13869ce6) SHA1(4d14ee7afcf64f57b6a692fe9a734c71bacf178f) )
	ROM_LOAD( "sd08_6331.k2",    0x000, 0x020, CRC(d60273e9) SHA1(40ea85a5e632da6a9798890f66d4d8c542e7c728) )
	ROM_LOAD( "sd09_6331.k1",    0x000, 0x020, CRC(6e4fa64e) SHA1(04368bcdb2e91a17cd7815ee98ad846bb9732d9b) )
	ROM_LOAD( "sd10_6331.g9",    0x000, 0x020, CRC(402e0c59) SHA1(a8e43fe7c2f194ae49977e8ef753049f6b378937) )
	ROM_LOAD( "sg01_74s474.l11", 0x000, 0x200, CRC(92dbb511) SHA1(dcb8baac3017163d23c3a28099764e0d2f62ea93) )
	ROM_LOAD( "sg02_74s474.l10", 0x000, 0x200, CRC(ce0739c5) SHA1(bbc10ae1d985557008adc0dae5495fb46c4fb67f) )
	ROM_LOAD( "sg03_74s474.j14", 0x000, 0x200, CRC(a4558531) SHA1(c9c58a6ed4fb8142ee1166e4407dff7434472fc8) )
	ROM_LOAD( "sg04_6331.b12",   0x000, 0x020, CRC(8bb91e84) SHA1(6faa1282652d3d9df8442aa6b35956b4a4f3bc5f) )
	ROM_LOAD( "sg05_6331.d13",   0x000, 0x020, CRC(444998ed) SHA1(320fba0720d6eecf22deaf58c5eae94fc2a0734f) )
	ROM_LOAD( "sg06_6331.b13",   0x000, 0x020, CRC(d2958150) SHA1(8f8f52e9e2934375dd44038539018997fb5c7e53) )
	ROM_LOAD( "sg07_mb7052.c4",  0x000, 0x100, CRC(2e055f6c) SHA1(b3c24bb6037cd6a76621094c51d668cfa412cb3a) )
	ROM_LOAD( "sg08_mb7052.a7",  0x000, 0x100, CRC(075345f5) SHA1(8e9991fc6f68f7200e56acc7043b5aaf8e5c13b1) )
	ROM_LOAD( "sg09_6331.b14",   0x000, 0x020, CRC(b66bb274) SHA1(a7c464d8fd6c4dffa0a62c7b58bf5402a8a98d46) )
	ROM_LOAD( "sg10_2716.a7",    0x000, 0x800, CRC(83b738c3) SHA1(705b3190e65eaa4617d2d6c9eeec742dfacb3e8c) )
ROM_END

ROM_START( ttblock )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "tl01.4a",      0x0000, 0x0800, CRC(65b730f7) SHA1(f82931c9a128021c97d1d41b5eac05df55dd5994) ) // MMI 6353
ROM_END

/*

TT Speed Race Color
14.314 mhz XTAL

 label  loc. Part #        Use?
 ==========================================================
TOP PCB: [CEN00008 CE070013 CE-44 B]
 CE01   7J   Harris 7643
 SD06   4D   Harris 7643
 SD07   4C   Harris 7643
 SD05   5B   MMI 6301

MIDDLE PCB: [CEN00007 CE070012 CE-44]
 CR11   4A   MMI 6301
 CR11   4J   MMI 6301
 TE-01  2B   Harris 7643

BOTTOM PCB: [CEN00006 CE070011 CE-44 B]
 SD08   5E   MMI 6331
 SD09   5D   MMI 6331
 SD10   6M   MMI 6331
 RED    2H   MMI 6331

SOUND PCB: [CEN00004A CE070004A]

*/

ROM_START( ttsracec )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0800, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ce01.7j",      0x0000, 0x0800, CRC(277cd3ca) SHA1(9493f3b4575a10d0b243446d92fdc56a540bc0e4) )
	ROM_LOAD( "sd06.4d",      0x0000, 0x0800, CRC(2ff92235) SHA1(7be446300937362e365b85181d90006e901534aa) )
	ROM_LOAD( "sd07.4c",      0x0000, 0x0800, CRC(38b69397) SHA1(6a072e74d4537c8128bf4a3b91f5636640f2472f) )
	ROM_LOAD( "sd05.5b",      0x0000, 0x0100, CRC(d10920ee) SHA1(39bcff62a028373193875f873a76a42b9105a647) )

	ROM_LOAD( "cr11.4a",      0x0000, 0x0100, CRC(b3250118) SHA1(ab8bfa11b112b03b8ff00b09b3e6d9b221051ad2) )
	ROM_LOAD( "cr11.4j",      0x0000, 0x0100, CRC(b3250118) SHA1(ab8bfa11b112b03b8ff00b09b3e6d9b221051ad2) )
	ROM_LOAD( "te-01.2b",     0x0000, 0x0800, CRC(1bafaae6) SHA1(5b6dcdf1e2f3842b0a7313cbd308ae312a675298) )

	ROM_LOAD( "sd08.5e",      0x0000, 0x0020, CRC(a0fc7c02) SHA1(ea2cf44ab64bfa8d5f9105069a8f38dc75505c30) )
	ROM_LOAD( "sd09.5d",      0x0000, 0x0020, CRC(6e4fa64e) SHA1(04368bcdb2e91a17cd7815ee98ad846bb9732d9b) )
	ROM_LOAD( "sd10.6m",      0x0000, 0x0020, CRC(402e0c59) SHA1(a8e43fe7c2f194ae49977e8ef753049f6b378937) )
	ROM_LOAD( "red.2h",       0x0000, 0x0020, CRC(43a3b7ff) SHA1(a1ff087f7aba211a021a8ead688a3a8780d34174) )
ROM_END


ROM_START( zzblock )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0400, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "tz01.1e",      0x0000, 0x0200, CRC(bd1e59e0) SHA1(038ad0b1b629c6c04f4d885fce6fe1c1f72b33e5) )
	ROM_LOAD( "tz02.1d",      0x0000, 0x0200, CRC(befc8ad3) SHA1(80ce2a9978d22d45ccbe055c7dafba5c0ad6cf3c) )
	ROM_LOAD( "tz03.6f",      0x0000, 0x0020, CRC(1ba385b1) SHA1(b70c356174a1748723c0116ae8dd74b25e1fe6b4) )
ROM_END

/*

 Western Gun

 label  loc.  Part #   Use
 ==========================================================
 IC27   C3    82S123   rock map, columns 0 to 7    (yellow)
 IC28   D4    82S123   rock map, columns 8 to 15   (green)
 IC29   C7    82S123   cactus and rock shape       (white)
 IC30   N6    82S123   gunman body                 (blue)

 None of them has been dumped. The contents below were reconstructed from
 gameplay video of a working machine; they reproduce the rock layouts, the
 cactus and the gunman as seen on screen, but are not original data.

*/

ROM_START( westgun )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "maincpu:c3", ROMREGION_ERASE00 )
	ROM_LOAD( "ic27.c3", 0x0000, 0x0020, BAD_DUMP CRC(19488982) SHA1(912da969f9952e963d0d2191574967e670f47197) ) // not dumped, reconstructed from gameplay video

	ROM_REGION( 0x0020, "maincpu:d4", ROMREGION_ERASE00 )
	ROM_LOAD( "ic28.d4", 0x0000, 0x0020, BAD_DUMP CRC(c912c550) SHA1(a71e6761c330372426bf00e5d50210d25cafa773) ) // not dumped, reconstructed from gameplay video

	ROM_REGION( 0x0020, "maincpu:c7", ROMREGION_ERASE00 )
	ROM_LOAD( "ic29.c7", 0x0000, 0x0020, BAD_DUMP CRC(6784d3d5) SHA1(0f7f5bb09151444675f83ff5fe59f49b2dac7085) ) // not dumped, reconstructed from gameplay video

	ROM_REGION( 0x0020, "maincpu:n6", ROMREGION_ERASE00 )
	ROM_LOAD( "ic30.n6", 0x0000, 0x0020, BAD_DUMP CRC(049f9880) SHA1(79aa59117acd7e3cad51a779552e44b554c8f125) ) // not dumped, reconstructed from gameplay video; rows 4 (eye slot) and 10 (belt) from the control panel art
ROM_END

//****************************************************************
//******** GAMES AND CLONES NOT FROM TAITO ***********************

/*
Super Road Champions (1978), from Model Racing

7 PCBs:

CS219A (road PCB):
  1 x 22x2 edge connector
  6 x trimmer (VR1-VR6)
  2 x 1 DIP switch bank (SW1-SW2)
  ROMs:
    1 x 6301
    1 x 6331

CS220:
  1 x 22x2 edge connector
  3 x trimmer (VR1-VR3)
  1 x F32582DC 64x7x5 Character Generator (not dumped)
  ROMs:
    3 x 6331

CS221 (sound):
  1 x 22x2 edge connector
  17 x trimmer (VR1-VR17)
  1 x 1 DIP switch bank (SW)
  1 x LM324 Quad Operational Amplifier (sound)
  1 x MM5837N Digital Noise Source (sound)
  1 x N50241 13-Note Top Octave Generator (sound)
  2 x TBA810 Audio Amplifier (sound)
  ROMs:
    1 x 6301

CS222 (main):
  2 x 22x2 edge connector
  1 x LM324 Quad Operational Amplifier (sound)
  ROMs:
    8 x 6301

CS223 (base)

CS224 (power supply):
  2x 22x2 edge connector
  3x trimmer (VR1-VR3)

CS225 (high score):
  1x 11x2 edge connector
*/
ROM_START( srdchamp )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0400, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "cs219_mr31.5d",     0x000, 0x020, CRC(332efd4f) SHA1(dc858b02d92d2a6f466fd4b0a8a2e415050286a5) )
	ROM_LOAD( "cs219_mr32.4j",     0x000, 0x100, CRC(08a808e3) SHA1(11e279e5f80d702155850612b1fe299af5f62167) )

	ROM_LOAD( "cs220_f32582dc.3f", 0x000, 0x400, NO_DUMP ) // CGROM size unknown
	ROM_LOAD( "cs220_mr39.3e",     0x000, 0x020, CRC(46bb17ff) SHA1(14d3b675613e9e13943d5fd38dbaab827f4d7a48) )
	ROM_LOAD( "cs220_mr40.3g",     0x000, 0x020, CRC(65fc450c) SHA1(d75f59775a3d6c82f942245b550be9cec2183848) )
	ROM_LOAD( "cs220_mr41.3h",     0x000, 0x020, CRC(b46a4389) SHA1(260a965b0219feae29bef0891bc96858995894a1) )

	ROM_LOAD( "cs221_mr42.5a",     0x000, 0x100, CRC(9d24a1a8) SHA1(f98b55316dfc00c43830aff77c257265b0b5403d) )

	ROM_LOAD( "cs222_mr33.3c",     0x000, 0x100, CRC(cc2ba2ea) SHA1(80fabb1b0b828f24012285525493f241e1b51a9f) )
	ROM_LOAD( "cs222_mr33.3g",     0x000, 0x100, CRC(cc2ba2ea) SHA1(80fabb1b0b828f24012285525493f241e1b51a9f) )
	ROM_LOAD( "cs222_mr34.3b",     0x000, 0x100, CRC(ce321649) SHA1(2ec5b25e03807ca49ab72dab13173e3d0445b1ac) )
	ROM_LOAD( "cs222_mr34.3h",     0x000, 0x100, CRC(ce321649) SHA1(2ec5b25e03807ca49ab72dab13173e3d0445b1ac) )

	ROM_LOAD( "cs222_mr35.9g",     0x000, 0x100, CRC(f434cc57) SHA1(f2cf604d4d5cd55de31032abea5c35f3179121b0) )
	ROM_LOAD( "cs222_mr36.11f",    0x000, 0x100, CRC(8edc7993) SHA1(bc21ef568d6ee5ba33cefe015269ac2853dc0594) )
	ROM_LOAD( "cs222_mr37.12f",    0x000, 0x100, CRC(85573385) SHA1(db1feef3525247926316743f54e626e0c3da3f2b) )
	ROM_LOAD( "cs222_mr38.11j",    0x000, 0x100, CRC(fb775d23) SHA1(8dd3fca4d08c235c0999bd3623127331eed004d9) )
ROM_END

} // anonymous namespace


GAME( 1977, fisco400, 0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "Cisco/Fisco 400",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1977, gunman,   0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "Gunman",             MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1977, missilex, 0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "Missile-X",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1974, speedrac, 0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "Speed Race (Taito)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1977, ttblock,  0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "T.T Block",          MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1978, ttsracec, 0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "T.T. Speed Race CL", MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1979, zzblock,  0, taitottl, 0, taitottl_state, empty_init, ROT0, "Taito", "Zun Zun Block",      MACHINE_NO_SOUND | MACHINE_NOT_WORKING )

GAME( 1975, westgun,  0, westgun,  westgun, westgun_state, empty_init, ROT0, "Taito", "Western Gun", MACHINE_IMPERFECT_SOUND | MACHINE_IMPERFECT_GRAPHICS | MACHINE_SUPPORTS_SAVE )

// Not from Taito
GAME( 1978, srdchamp, 0, taitottl, 0, taitottl_state, empty_init, ROT0, "Model Racing", "Super Road Champions", MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
