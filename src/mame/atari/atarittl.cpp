// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Scott Stone, Couriersud, Felipe Sanches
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

 TM-055 (Indy 4)
    7417  Hex Buffers/Drivers
    9301  1-of-10 Decoder
    LM339 Quad Comparator

***************************************************************************/


#include "emu.h"

#include "machine/netlist.h"
#include "netlist/nl_setup.h"
#include "nl_stuntcyc.h"
#include "nl_gtrak10.h"
#include "nl_tank.h"
#include "nl_indy4.h"
#include "nl_crashnscore.h"
#include "netlist/devices/net_lib.h"
#include "video/fixfreq.h"
#include "screen.h"


namespace {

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

#define IN4_VIDCLOCK    (14318000)
#define IN4_HTOTAL      (908)
#define IN4_VTOTAL      (263)

#define CNS_VIDCLOCK    (14318000)
#define CNS_HTOTAL      (908)
#define CNS_VTOTAL      (263)

class indy4_state : public driver_device
{
public:
	indy4_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
	{
	}

	void indy4(machine_config &config);

	DECLARE_INPUT_CHANGED_MEMBER(wheel1_changed) { wheel_update(0, oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(wheel2_changed) { wheel_update(1, oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(wheel3_changed) { wheel_update(2, oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(wheel4_changed) { wheel_update(3, oldval, newval); }

	DECLARE_INPUT_CHANGED_MEMBER(tvtest_changed)
	{
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvsel0")->write(BIT(newval, 0));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvsel1")->write(BIT(newval, 1));
	}

	virtual void machine_reset() override
	{
		// the netlist resets after machine_reset, so push the test-pattern
		// selection into it on the first timeslice instead
		machine().scheduler().timer_set(attotime::zero, timer_expired_delegate(FUNC(indy4_state::tvtest_init), this));
	}

	TIMER_CALLBACK_MEMBER(tvtest_init)
	{
		const u8 sel = ioport("SERVICE")->read();
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvsel0")->write(BIT(sel, 0));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvsel1")->write(BIT(sel, 1));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvhigh")->write(1);
		m_maincpu->subdevice<netlist_mame_logic_input_device>("tvlow")->write(0);
	}


private:
	void wheel_update(unsigned player, u32 oldval, u32 newval);

	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
	u8 m_wheel_phase[4]{};
};

class crashnsc_state : public driver_device
{
public:
	crashnsc_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_video(*this, "fixfreq")
		, m_lamps(*this, "lamp%u", 0U)
	{
	}

	void crashnsc(machine_config &config);

	virtual void machine_reset() override
	{
		// coin counts are session state; do not restore persisted values
		machine().bookkeeping().coin_counter_reset_count(0);
		machine().bookkeeping().coin_counter_reset_count(1);

		// the netlist resets after machine_reset, so push the owner options
		// into it on the first timeslice instead
		machine().scheduler().timer_set(attotime::zero, timer_expired_delegate(FUNC(crashnsc_state::options_init), this));
	}
	/* Car II's serializer net (P5.2) can fall asleep when the netlist settles;
	   a passive logic tap keeps the queue awake. See nl_crashnscore notes. */
	NETDEV_LOGIC_CALLBACK_MEMBER(car2_keepalive) { }

	TIMER_CALLBACK_MEMBER(options_init) { push_options(); }

	void push_options()
	{
		const u32 dips = ioport("DIPSW")->read();
		const u32 opts = ioport("CONFIG")->read();

		m_maincpu->subdevice<netlist_mame_logic_input_device>("coinage")->write(dips & 1);

		// dip bits are the complement of the levers; POS 0 grounds the line
		const unsigned code = dips >> 1;
		m_maincpu->subdevice<netlist_mame_logic_input_device>("sw2b0")->write(BIT(code, 0));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("sw2b1")->write(BIT(code, 1));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("sw2b2")->write(BIT(code, 2));
		m_maincpu->subdevice<netlist_mame_logic_input_device>("sw2b3")->write(BIT(code, 3));

		/* R10 pot: the game ends when timer counter P10 reaches 8, so clock period = game time / 8 */
		const unsigned secs = opts & 0xff;
		if (secs)
			m_maincpu->subdevice<netlist_mame_analog_input_device>("gametime")->write(8.0 / secs);
	}

	DECLARE_INPUT_CHANGED_MEMBER(wheel1_changed) { wheel_update(0, oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(wheel2_changed) { wheel_update(1, oldval, newval); }
	DECLARE_INPUT_CHANGED_MEMBER(coinage_changed) { push_options(); }
	DECLARE_INPUT_CHANGED_MEMBER(bonus_changed)   { push_options(); }
	DECLARE_INPUT_CHANGED_MEMBER(gametime_changed) { push_options(); }
	// start button backlighting (manual 3.4.8: SCRs driven by the credit signals)
	NETDEV_LOGIC_CALLBACK_MEMBER(start1_lamp_w) { m_lamps[0] = data; }
	NETDEV_LOGIC_CALLBACK_MEMBER(start2_lamp_w) { m_lamps[1] = data; }
	// electromechanical coin counters (manual 3.4.5: one count per coin through
	// either mechanism; bookkeeping tracks them per mechanism)
	NETDEV_LOGIC_CALLBACK_MEMBER(coin1_counter_w) { machine().bookkeeping().coin_counter_w(0, !data); }
	NETDEV_LOGIC_CALLBACK_MEMBER(coin2_counter_w) { machine().bookkeeping().coin_counter_w(1, !data); }

private:
	void wheel_update(unsigned player, u32 oldval, u32 newval);

	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;
	output_finder<2> m_lamps;
	u8 m_wheel_phase[2]{};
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

void indy4_state::wheel_update(unsigned player, u32 oldval, u32 newval)
{
	static const char *const wheela[4] = { "green_wheela", "cyan_wheela", "violet_wheela", "red_wheela" };
	static const char *const wheelb[4] = { "green_wheelb", "cyan_wheelb", "violet_wheelb", "red_wheelb" };

	m_wheel_phase[player] = u8(m_wheel_phase[player] + s8(newval - oldval));
	const u8 phase = m_wheel_phase[player] & 3;
	m_maincpu->subdevice<netlist_mame_logic_input_device>(wheela[player])->write(BIT(phase, 1));
	m_maincpu->subdevice<netlist_mame_logic_input_device>(wheelb[player])->write(BIT(phase, 1) ^ BIT(phase, 0));
}

void indy4_state::indy4(machine_config &config)
{
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(indy4));

	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidr").set_params("VIDEO_R", "fixfreq", FUNC(fixedfreq_device::update_red));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidg").set_params("VIDEO_G", "fixfreq", FUNC(fixedfreq_device::update_green));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vidb").set_params("VIDEO_B", "fixfreq", FUNC(fixedfreq_device::update_blue));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:sync").set_params("COMPOSITE_SYNC", "fixfreq", FUNC(fixedfreq_device::update_sync));


	NETLIST_LOGIC_INPUT(config, "maincpu:coin1",  "COIN1_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin2",  "COIN2_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin3",  "COIN3_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin4",  "COIN4_HI.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:dollar", "DOLLAR_HI.IN", 0);

	NETLIST_LOGIC_INPUT(config, "maincpu:green_wheela",   "GREEN_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:green_wheelb",   "GREEN_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_wheela",    "CYAN_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_wheelb",    "CYAN_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_wheela",  "VIOLET_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_wheelb",  "VIOLET_WHEELB.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_wheela",     "RED_WHELA.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_wheelb",     "RED_WHEELB.IN", 0);

	NETLIST_LOGIC_INPUT(config, "maincpu:green_gas",    "GREEN_GAS.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:green_brake",  "GREEN_BRAKE.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_gas",     "CYAN_GAS.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:cyan_brake",   "CYAN_BRAKE.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_gas",   "VIOLET_GAS.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:violet_brake", "VIOLET_BRAKE.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_gas",      "RED_GAS.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:red_brake",    "RED_BRAKE.IN", 0);


	NETLIST_LOGIC_INPUT(config, "maincpu:tvsel0", "TEST_SEL0.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:tvsel1", "TEST_SEL1.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:tvhigh", "TVTEST_HIGH.IN", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:tvlow", "TVTEST_LOW.IN", 0);
	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(IN4_VIDCLOCK);
	// Manual p.8:
	// 63.38 us lines = 908 clocks, HSYNC 64 clocks wide: H counter runs 116..1023, HSYNC = counts 256..319.
	// Video content = counts 320..1023 plus 116..255 (right edge); counts 320..383
	// are the blank back porch right after HSYNC.
	m_video->set_horz_params(IN4_HTOTAL - 128, IN4_HTOTAL - 64, IN4_HTOTAL,      IN4_HTOTAL + 64);
	m_video->set_vert_params(IN4_VTOTAL - 23, IN4_VTOTAL - 20, IN4_VTOTAL - 13, IN4_VTOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.2);
	m_video->set_vsync_threshold(0.25);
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
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel1_changed), 0)
	PORT_START("WHEEL2")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_PLAYER(2)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel2_changed), 0)
	PORT_START("WHEEL3")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_PLAYER(3)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel3_changed), 0)
	PORT_START("WHEEL4")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_PLAYER(4)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::wheel4_changed), 0)

	PORT_START("PEDALS")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 )              NETLIST_LOGIC_PORT_CHANGED("maincpu", "green_gas")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON2 )              NETLIST_LOGIC_PORT_CHANGED("maincpu", "green_brake")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "cyan_gas")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "cyan_brake")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(3) NETLIST_LOGIC_PORT_CHANGED("maincpu", "violet_gas")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(3) NETLIST_LOGIC_PORT_CHANGED("maincpu", "violet_brake")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(4) NETLIST_LOGIC_PORT_CHANGED("maincpu", "red_gas")
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(4) NETLIST_LOGIC_PORT_CHANGED("maincpu", "red_brake")

	PORT_START("SERVICE")
	PORT_DIPNAME( 0x03, 0x00, "Video Test Pattern" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(indy4_state::tvtest_changed), 0)
	PORT_DIPSETTING( 0x00, "Normal" )
	PORT_DIPSETTING( 0x01, "All White" )
	PORT_DIPSETTING( 0x02, "Dot Pattern" )
	PORT_DIPSETTING( 0x03, "All Black" )

INPUT_PORTS_END

void crashnsc_state::wheel_update(unsigned player, u32 oldval, u32 newval)
{
	static const char *const wheela[2] = { "w1a", "w2a" };
	static const char *const wheelb[2] = { "w1b", "w2b" };

	// the steering decoder clocks from quadrature edges, so emit one phase per
	// count; a multi-count jump aliases the gray code and drops turns
	int delta = s8(newval - oldval);
	while (delta != 0)
	{
		m_wheel_phase[player] = u8(m_wheel_phase[player] + (delta > 0 ? 1 : -1));
		delta -= (delta > 0 ? 1 : -1);
		const u8 phase = m_wheel_phase[player] & 3;
		m_maincpu->subdevice<netlist_mame_logic_input_device>(wheela[player])->write(BIT(phase, 1));
		m_maincpu->subdevice<netlist_mame_logic_input_device>(wheelb[player])->write(BIT(phase, 1) ^ BIT(phase, 0));
	}
}

void crashnsc_state::crashnsc(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(NETLIST_NAME(crashnscore));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:vid0").set_params("VIDEO_OUT", "fixfreq", FUNC(fixedfreq_device::update_monochrome));
	NETLIST_ANALOG_OUTPUT(config, "maincpu:sync").set_params("SYNC_GATE.Q", "fixfreq", FUNC(fixedfreq_device::update_sync));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:car2keep").set_params("P5.2", FUNC(crashnsc_state::car2_keepalive));
	/* front panel hardware (manual 3.4.5, 3.4.8): coin counter and start button backlighting */
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin1count").set_params("A7.9", FUNC(crashnsc_state::coin1_counter_w));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:coin2count").set_params("A8.9", FUNC(crashnsc_state::coin2_counter_w));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:start1lamp").set_params("P3.3", FUNC(crashnsc_state::start1_lamp_w));
	NETLIST_LOGIC_OUTPUT(config, "maincpu:start2lamp").set_params("R3.2", FUNC(crashnsc_state::start2_lamp_w));

	NETLIST_LOGIC_INPUT(config, "maincpu:coin",   "COINSW.IN",     0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coin2",  "COIN2SW.IN",    0);
	NETLIST_LOGIC_INPUT(config, "maincpu:start1", "START1_SW.IN",  0);
	NETLIST_LOGIC_INPUT(config, "maincpu:start2", "START2_SW.IN",  0);
	NETLIST_LOGIC_INPUT(config, "maincpu:gas1",   "GAS1.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:gas2",   "GAS2.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:barrier","BARRIER.IN",    0);
	NETLIST_LOGIC_INPUT(config, "maincpu:w1a",    "W1_A.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:w1b",    "W1_B.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:w2a",    "W2_A.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:w2b",    "W2_B.IN",       0);
	NETLIST_LOGIC_INPUT(config, "maincpu:coinage", "COINAGESW.POS", 0);
	NETLIST_LOGIC_INPUT(config, "maincpu:sw2b0",   "SW2B0.POS",     0);
	NETLIST_LOGIC_INPUT(config, "maincpu:sw2b1",   "SW2B1.POS",     0);
	NETLIST_LOGIC_INPUT(config, "maincpu:sw2b2",   "SW2B2.POS",     0);
	NETLIST_LOGIC_INPUT(config, "maincpu:sw2b3",   "SW2B3.POS",     0);
	NETLIST_ANALOG_INPUT(config, "maincpu:gametime", "R10.FREQ");

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(CNS_VIDCLOCK);
	// visible window cropped to the physically 4:3 area of the 23-inch monitor
	// (pixel geometry: 1 line = 2.562 counts, calibrated on indy4). Measured game
	// content: monitor counts 139..842, raster lines 13..244 (the top flag row
	// starts at line 13). Porch widths are kept identical to the original values
	// because fixfreq derives its sync filter constants from them; the back porch
	// also doubles as the vertical total, which must stay 263 lines or the screen
	// beam drifts and the picture periodically jumps/re-locks vertically.
	m_video->set_horz_params(792, CNS_HTOTAL - 64, CNS_HTOTAL, CNS_HTOTAL + 64);
	m_video->set_vert_params(232, 245, 250, CNS_VTOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(1.0);
	m_video->set_vsync_threshold(0.2);
	m_video->set_gain(1.5);
}

static INPUT_PORTS_START( crashnsc )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_COIN1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_COIN2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "coin2")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_START1 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "start1")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_START2 ) NETLIST_LOGIC_PORT_CHANGED("maincpu", "start2")
	PORT_BIT( 0x08, IP_ACTIVE_LOW,  IPT_BUTTON1 ) PORT_PLAYER(1) NETLIST_LOGIC_PORT_CHANGED("maincpu", "gas1")
	PORT_BIT( 0x10, IP_ACTIVE_LOW,  IPT_BUTTON1 ) PORT_PLAYER(2) NETLIST_LOGIC_PORT_CHANGED("maincpu", "gas2")
	// cabinet push button, toggles the barriers on the playfield; not a player control
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Barriers") PORT_CODE(KEYCODE_B) NETLIST_LOGIC_PORT_CHANGED("maincpu", "barrier")

	PORT_START("DIPSW")
	/* SW1: two-position slide switch on sheet 2, "1 PLAY"/"2 PLAY" engraved on the PCB */
	PORT_DIPNAME( 0x01, 0x00, "Coinage" )
		PORT_DIPSETTING(    0x00, "1 Coin/1 Credit" )
		PORT_DIPSETTING(    0x01, "1 Coin/2 Credits" )
		PORT_DIPLOCATION("S1:1")
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::coinage_changed), 0)
	/* S2: four 2-position switches, sheet 2, weights 10/20/40/80 points; a bonus
	   credit is awarded when a score's tens digit equals the switch code. Settings
	   above 90 cannot match a decimal digit and award nothing (manual 4.3.3).
	   Bit values are the complement of the lever pattern so the on-screen switch
	   bank matches the manual, where an engaged lever points up */
	PORT_DIPNAME( 0x1e, 0x14, "Bonus Option" )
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
		PORT_DIPSETTING(    0x0a, "100 Points" )
		PORT_DIPSETTING(    0x08, "110 Points" )
		PORT_DIPSETTING(    0x06, "120 Points" )
		PORT_DIPSETTING(    0x04, "130 Points" )
		PORT_DIPSETTING(    0x02, "140 Points" )
		PORT_DIPSETTING(    0x00, "150 Points" )
		PORT_DIPLOCATION("S2:1,S2:2,S2:3,S2:4")
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::bonus_changed), 0)

	PORT_START("CONFIG")
	/* game time trimpot R4, sheet 2: an owner option, listed with the DIP switches
	   but with no switch bank to draw */
	PORT_DIPNAME( 0xff, 0x3c, "Game Time" )
		PORT_DIPSETTING(    0x14, "20 Seconds" )
		PORT_DIPSETTING(    0x1e, "30 Seconds" )
		PORT_DIPSETTING(    0x2d, "45 Seconds" )
		PORT_DIPSETTING(    0x3c, "1 Minute" )
		PORT_DIPSETTING(    0x5a, "1 Minute 30 Seconds" )
		PORT_DIPSETTING(    0x78, "2 Minutes" )
		PORT_DIPSETTING(    0x96, "2 Minutes 30 Seconds" )
		PORT_DIPSETTING(    0xaa, "2 Minutes 50 Seconds" )
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::gametime_changed), 0)


	PORT_START("WHEEL1")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::wheel1_changed), 0)
	PORT_START("WHEEL2")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(30) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_PLAYER(2)
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(crashnsc_state::wheel2_changed), 0)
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

	ROM_REGION( 0x0200, "maincpu:004248.d2", ROMREGION_ERASE00 )
	ROM_LOAD_NIB_LOW( "004248.d2", 0x0000, 0x0200, CRC(683b203b) SHA1(97202da5dd4a6cb66714d8e58ecee5c6efa65c1c) ) // Car Location Code

	ROM_REGION( 0x0200, "maincpu:004247.e2", ROMREGION_ERASE00 )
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

	ROM_REGION( 0x0200, "maincpu:005503.f4", ROMREGION_ERASE00 )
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
GAME(1975,  crashnsc,  0,        crashnsc, crashnsc, crashnsc_state, empty_init, ROT0,  "Atari",        "Crash 'n Score/Stock Car",   MACHINE_NO_SOUND)
GAME(1974,  gtrak10,   0,        gtrak10,   gtrak10,  gtrak10_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 10/Trak 10/Formula K",     MACHINE_NOT_WORKING | MACHINE_NO_SOUND)
GAME(1974,  gtrak10a,  gtrak10,  atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 10/Trak 10/Formula K (older)",     MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1974,  gtrak20,   0,        atarikee,        0, atarikee_state, empty_init, ROT0,  "Atari/Kee",    "Gran Trak 20/Trak 20/Twin Racer",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING)
GAME(1976,  indy4,     0,        indy4,       indy4,    indy4_state, empty_init, ROT0,  "Atari/Kee",    "Indy 4",           MACHINE_NO_SOUND)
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
