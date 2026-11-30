// license:BSD-3-Clause
// copyright-holders:Raúl Federico Lacabanne
/***************************************************************************

  Netlist (westgun) for Taito's Western Gun (1975), discrete TTL.

  Derived from the schematics in the Taito service documentation:
    WNR00001  Sound PCB (with the WNN00002-A parts list)
    WNR00002  Main PCB: hit and gunman positions
    WNR00003  Main PCB: score display, cactus and rocks, gunman generation
    WNR00004  Main PCB: bullet direction and video composite
    SPN00006A Credit PCB ("for WN")
    AAR00082  Wiring harness (in manual WN070011)
  Scans courtesy of John Robertson (John's Jukes, flippers.com), published
  by Caitlyn Pascal (pinballnovice.blogspot.com) and on archive.org
  (wnr-00002-main-pcb-hit-gunman-positions). Board grid locations are used
  as designators (A1 ... O14 on the main board); the credit board parts are
  prefixed CR_, the sound board parts SN_.

  Two netlists: westgun (main and credit PCBs) and westgun_sound (sound
  PCB, run as a separate netlist sound device). Not included: the power
  supply.

  Known problems / open questions (see the comments marked UNCERTAIN and FIXME):
    * The four PROMs (C3, D4: rock map; C7: cactus and rock shape; N6:
      gunman body) have never been dumped. Their contents were
      reconstructed from the gameplay video preserved by the Lost Media
      Wiki ("Western Gun (lost Taito arcade game; 1975)") and are not
      original.
    * Four ICs listed in the parts list (A2 7486, M14 74157, N14 7400,
      O14 74121) appear on no schematic sheet and are not included.
    * The left gunman's horizontal stops are drawn as an exact copy of
      the right gunman's, not mirrored. Kept as drawn, so the left gunman
      can walk past the centre into the right half. Photos of Taito's own
      machine (2023 exhibition) show him there; on the gameplay video he
      never crosses. Swapping the resets of his two stop latches
      (K11.10 <- L10.8, K11.1 <- L10.6) would make him stop at the centre.
    * Cross-coupled gate latches and the 74279s are marked NO_DEACTIVATE
      (found by tools/latches_wg.py in the reconstruction project), and so
      are the bullets' horizontal window gates (E4.A, E4.D): deactivated,
      they come back late and the bullet jumps ~171 px per frame.
    * The credit board "game over" input is connected to G-ON (FIXME).
    * Crystal oscillator abstracted as MAINCLOCK.
    * A3 (H zone decoder) gets a realistic TTL sink so the 1 nF glitch
      filters on H0 and H7 work as on the board (FIXME).
    * The credit board power-on reset relies on TTL input currents, and one
      game-over pulse only reaches ~0.85 V; both are worked around (FIXME).
    * At power-on both credit board 74121s fire, so the machine starts
      with one free game. After it ends everything behaves normally.
    * The Japanese transistors use generic models.
    * Sound PCB: trimmer settings, noise level, the supply of the LM3900s
      and the output attenuator (driven from a connector pin that no
      schematic drives) are unknown.
    * Uses TTL_7442, which needs the fix to its pin names in
      nlm_ttl74xx_lib.cpp (outputs named Q0..Q9).

***************************************************************************/

#include "netlist/devices/net_lib.h"


// ---------------------------------------------------------------------------
//  Local library: parts used by Western Gun that the netlist TTL library lacks
// ---------------------------------------------------------------------------

#ifndef __PLIB_PREPROCESSOR__
#define TTL_74150_DIP(name) NET_REGISTER_DEV(TTL_74150_DIP, name)
#define TTL_74154_DIP(name) NET_REGISTER_DEV(TTL_74154_DIP, name)
#define TTL_7428_DIP(name)  NET_REGISTER_DEV(TTL_7428_DIP, name)
#endif

// 74154: 4-line to 16-line decoder (TI SN74154). Built from two truth tables of 8 outputs each,
// because netlist truth tables are limited to 10 outputs.
static TRUTH_TABLE(TTL_74154_GATE_LO, 6, 8, "")
{
	TT_HEAD("D,C,B,A,G1,G2|Y0,Y1,Y2,Y3,Y4,Y5,Y6,Y7")
	TT_LINE("X,X,X,X,0,1|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("X,X,X,X,1,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("X,X,X,X,1,1|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,0,0,0,0|0,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,0,1,0,0|1,0,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,1,0,0,0|1,1,0,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,1,1,0,0|1,1,1,0,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,0,0,0,0|1,1,1,1,0,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,0,1,0,0|1,1,1,1,1,0,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,1,0,0,0|1,1,1,1,1,1,0,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,1,1,0,0|1,1,1,1,1,1,1,0|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,0,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,0,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,1,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,1,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,0,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,0,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,1,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,1,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_FAMILY("74XX")
}

static TRUTH_TABLE(TTL_74154_GATE_HI, 6, 8, "")
{
	TT_HEAD("D,C,B,A,G1,G2|Y8,Y9,Y10,Y11,Y12,Y13,Y14,Y15")
	TT_LINE("X,X,X,X,0,1|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("X,X,X,X,1,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("X,X,X,X,1,1|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,0,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,0,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,1,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,0,1,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,0,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,0,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,1,0,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("0,1,1,1,0,0|1,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,0,0,0,0|0,1,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,0,1,0,0|1,0,1,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,1,0,0,0|1,1,0,1,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,0,1,1,0,0|1,1,1,0,1,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,0,0,0,0|1,1,1,1,0,1,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,0,1,0,0|1,1,1,1,1,0,1,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,1,0,0,0|1,1,1,1,1,1,0,1|22,22,22,22,22,22,22,22")
	TT_LINE("1,1,1,1,0,0|1,1,1,1,1,1,1,0|22,22,22,22,22,22,22,22")
	TT_FAMILY("74XX")
}

static NETLIST_START(TTL_74154_DIP)
{
	NET_REGISTER_DEV(TTL_74154_GATE_LO, L)
	NET_REGISTER_DEV(TTL_74154_GATE_HI, H)
	NET_C(L.A, H.A)
	NET_C(L.B, H.B)
	NET_C(L.C, H.C)
	NET_C(L.D, H.D)
	NET_C(L.G1, H.G1)
	NET_C(L.G2, H.G2)
	NET_C(L.VCC, H.VCC)
	NET_C(L.GND, H.GND)
	DIPPINS(          //       +--------------+
		L.Y0,  L.VCC, //    Y0 |1     ++    24| VCC
		L.Y1,  L.A,   //    Y1 |2           23| A
		L.Y2,  L.B,   //    Y2 |3           22| B
		L.Y3,  L.C,   //    Y3 |4           21| C
		L.Y4,  L.D,   //    Y4 |5           20| D
		L.Y5,  L.G2,  //    Y5 |6   74154   19| G2
		L.Y6,  L.G1,  //    Y6 |7           18| G1
		L.Y7,  H.Y15, //    Y7 |8           17| Y15
		H.Y8,  H.Y14, //    Y8 |9           16| Y14
		H.Y9,  H.Y13, //    Y9 |10          15| Y13
		H.Y10, H.Y12, //   Y10 |11          14| Y12
		L.GND, H.Y11  //   GND |12          13| Y11
					  //       +--------------+
	)
}

// 74150: 16-line to 1-line data selector (TI SN74150), output W = complement of the selected input.
// Built from two 74151 gates (lower and upper eight inputs), an enable decoder and a NOR, because netlist
// truth tables are limited to 12 inputs. Logically equivalent; propagation delays are approximate.
static TRUTH_TABLE(TTL_74150_ENABLE, 2, 2, "")
{
	TT_HEAD("D,G|GL,GH")
	TT_LINE("X,1|1,1|10,10")
	TT_LINE("0,0|0,1|10,10")
	TT_LINE("1,0|1,0|10,10")
	TT_FAMILY("74XX")
}

static NETLIST_START(TTL_74150_DIP)
{
	NET_REGISTER_DEV(TTL_74150_ENABLE, EN)
	NET_REGISTER_DEV(TTL_74151_GATE, L)
	NET_REGISTER_DEV(TTL_74151_GATE, H)
	NET_REGISTER_DEV(TTL_7402_NOR, W)
	NET_C(L.A, H.A)
	NET_C(L.B, H.B)
	NET_C(L.C, H.C)
	NET_C(EN.GL, L.G)
	NET_C(EN.GH, H.G)
	NET_C(L.Y, W.A)
	NET_C(H.Y, W.B)
	NET_C(EN.VCC, L.VCC, H.VCC, W.VCC)
	NET_C(EN.GND, L.GND, H.GND, W.GND)
	DIPPINS(          //       +--------------+
		L.D7,  EN.VCC,//    E7 |1     ++    24| VCC
		L.D6,  H.D0,  //    E6 |2           23| E8
		L.D5,  H.D1,  //    E5 |3           22| E9
		L.D4,  H.D2,  //    E4 |4           21| E10
		L.D3,  H.D3,  //    E3 |5           20| E11
		L.D2,  H.D4,  //    E2 |6   74150   19| E12
		L.D1,  H.D5,  //    E1 |7           18| E13
		L.D0,  H.D6,  //    E0 |8           17| E14
		EN.G,  H.D7,  //     G |9           16| E15
		W.Q,   L.A,   //     W |10          15| A
		EN.D,  L.B,   //     D |11          14| B
		EN.GND, L.C   //   GND |12          13| C
	)                 //       +--------------+
}

// 7428: quad 2-input NOR buffer. Same pinout and logic as the 7402 (higher output drive, not modelled).
static NETLIST_START(TTL_7428_DIP)
{
	TTL_7402_NOR(A)
	TTL_7402_NOR(B)
	TTL_7402_NOR(C)
	TTL_7402_NOR(D)

	NET_C(A.VCC, B.VCC, C.VCC, D.VCC)
	NET_C(A.GND, B.GND, C.GND, D.GND)

	DIPPINS(        //        +--------------+
		A.Q, A.VCC, //     Y1 |1     ++    14| VCC
		A.A, D.Q,   //     A1 |2           13| Y4
		A.B, D.B,   //     B1 |3           12| B4
		B.Q, D.A,   //     Y2 |4    7428   11| A4
		B.A, C.Q,   //     A2 |5           10| Y3
		B.B, C.B,   //     B2 |6            9| B3
		A.GND, C.A  //    GND |7            8| A3
					//        +--------------+
	)
}

static NETLIST_START(westgun_lib)
{
	TRUTHTABLE_ENTRY(TTL_74154_GATE_LO)
	TRUTHTABLE_ENTRY(TTL_74154_GATE_HI)
	TRUTHTABLE_ENTRY(TTL_74150_ENABLE)
	LOCAL_LIB_ENTRY(TTL_74154_DIP)
	LOCAL_LIB_ENTRY(TTL_74150_DIP)
	LOCAL_LIB_ENTRY(TTL_7428_DIP)
}


static NETLIST_START(westgun_schematics)
{

	// ---------------------------------------------------------------------
	//  External interface (for the MAME driver)
	// ---------------------------------------------------------------------

	ANALOG_INPUT(V5, 5)
	ALIAS(VCC, V5)
	ALIAS(P, V5)                      // "P" on the schematics: +5 V pull-up

	// Crystal oscillator (E2 inverters and "14.314 MHz" crystal, AA069508) abstracted as a clock,
	// as in Pong. It drives the E2 inverter that feeds the pixel clock divider (E3).
	MAINCLOCK(XTAL_CLK, 14318181.0)
	ALIAS(OSC, XTAL_CLK.Q)
	NET_C(XTAL_CLK.Q, E2.9)

	NET_MODEL("1S2075 D(Is=2.52n Rs=.568 N=1.752 Cjo=4p M=.4 tt=20n Iave=200m Vpk=75 type=silicon)")
	// FIXME: generic models; no published SPICE models were found for these Japanese parts.
	NET_MODEL("2SC458 NPN(IS=1e-14 BF=200 VAF=100 CJE=8p CJC=4p TF=0.5n TR=50n)")
	NET_MODEL("2SB77 PNP(IS=1e-9 BF=60 VAF=50 CJE=20p CJC=20p TF=50n TR=2u)")      // germanium
	NET_MODEL("2SC509 NPN(IS=1e-13 BF=150 VAF=100 CJE=20p CJC=10p TF=1n TR=100n)")
	NET_MODEL("2SC1061 NPN(IS=1e-12 BF=100 VAF=100 CJE=100p CJC=50p TF=5n TR=500n)")

	// PROM contents: regions "c3", "d4", "c7", "n6" (82S123, 32 x 8). No dump is known; see the documentation.
	PARAM(C3.ROM, "c3")
	PARAM(D4.ROM, "d4")
	PARAM(C7.ROM, "c7")
	PARAM(N6.ROM, "n6")
	// The PROM enables are tied to ground: the outputs are always active.
	PARAM(C3.FORCE_TRISTATE_LOGIC, 1)
	PARAM(D4.FORCE_TRISTATE_LOGIC, 1)
	PARAM(C7.FORCE_TRISTATE_LOGIC, 1)
	PARAM(N6.FORCE_TRISTATE_LOGIC, 1)

	// Player controls, wired to the G connector of the main board (harness AAR00082).
	// Joysticks: each direction is a change-over switch; at rest contact 1 is grounded.
	SWITCH2(SW_L_LEFT)
	SWITCH2(SW_L_RIGHT)
	SWITCH2(SW_L_DOWN)
	SWITCH2(SW_L_UP)
	SWITCH2(SW_R_LEFT)
	SWITCH2(SW_R_RIGHT)
	SWITCH2(SW_R_DOWN)
	SWITCH2(SW_R_UP)
	NET_C(GND, SW_L_LEFT.Q, SW_L_RIGHT.Q, SW_L_DOWN.Q, SW_L_UP.Q, SW_R_LEFT.Q, SW_R_RIGHT.Q, SW_R_DOWN.Q, SW_R_UP.Q)
	ALIAS(CN_G9, SW_L_LEFT.1)
	ALIAS(CN_G11, SW_L_LEFT.2)
	ALIAS(CN_G13, SW_L_RIGHT.1)
	ALIAS(CN_G15, SW_L_RIGHT.2)
	ALIAS(CN_G17, SW_L_DOWN.1)
	ALIAS(CN_G19, SW_L_DOWN.2)
	ALIAS(CN_G21, SW_L_UP.1)
	ALIAS(CN_G23, SW_L_UP.2)
	ALIAS(CN_G10, SW_R_LEFT.1)
	ALIAS(CN_G12, SW_R_LEFT.2)
	ALIAS(CN_G14, SW_R_RIGHT.1)
	ALIAS(CN_G16, SW_R_RIGHT.2)
	ALIAS(CN_G18, SW_R_DOWN.1)
	ALIAS(CN_G20, SW_R_DOWN.2)
	ALIAS(CN_G22, SW_R_UP.1)
	ALIAS(CN_G24, SW_R_UP.2)
	// Triggers: change-over switches, at rest pins 33/34 grounded, pressed pins 35/36 grounded.
	SWITCH2(SW_L_TRIGGER)
	SWITCH2(SW_R_TRIGGER)
	NET_C(GND, SW_L_TRIGGER.Q, SW_R_TRIGGER.Q)
	ALIAS(CN_G33, SW_L_TRIGGER.1)
	ALIAS(CN_G35, SW_L_TRIGGER.2)
	ALIAS(CN_G34, SW_R_TRIGGER.1)
	ALIAS(CN_G36, SW_R_TRIGGER.2)
	// Gun position levers (up, center, down): the selected position is grounded.
	SWITCH(SW_L_GUN_UP)
	SWITCH(SW_L_GUN_CENTER)
	SWITCH(SW_L_GUN_DOWN)
	SWITCH(SW_R_GUN_UP)
	SWITCH(SW_R_GUN_CENTER)
	SWITCH(SW_R_GUN_DOWN)
	NET_C(GND, SW_L_GUN_UP.2, SW_L_GUN_CENTER.2, SW_L_GUN_DOWN.2, SW_R_GUN_UP.2, SW_R_GUN_CENTER.2, SW_R_GUN_DOWN.2)
	ALIAS(CN_G27, SW_L_GUN_UP.1)
	ALIAS(CN_G29, SW_L_GUN_CENTER.1)
	ALIAS(CN_G31, SW_L_GUN_DOWN.1)
	ALIAS(CN_G28, SW_R_GUN_UP.1)
	ALIAS(CN_G30, SW_R_GUN_CENTER.1)
	ALIAS(CN_G32, SW_R_GUN_DOWN.1)
	PARAM(SW_L_GUN_CENTER.POS, 1)
	PARAM(SW_R_GUN_CENTER.POS, 1)
	// Coin switch and start button, wired to the H connector of the credit board.
	SWITCH(SW_COIN)
	SWITCH(SW_START)
	ALIAS(CN_H8, SW_COIN.1)
	ALIAS(CN_H6, SW_START.1)
	NET_C(GND, SW_COIN.2, SW_START.2)

	// FIXME: the credit board input "game over" (H9) is not wired in harness drawing AAR00082, and no pin
	// of the main board G connector carries G-ON. Left open, H9 reads as "game in progress" and the credit
	// board grants a single game per power-up (start and further coins are ignored afterwards). The only
	// signal that fits is G-ON (high while a game is running), so it is connected here. Remove this line
	// to get the circuit exactly as drawn.
	NET_C(CN_H9, GON)

	// FIXME: the credit board power-on reset (CR_POR: 1S2075 to Vcc, 4.7 kOhm and 10 uF to ground) is charged
	// by the input currents of the two TTL gates it drives (CR_IC1.1, CR_IC2.1), which the netlist logic inputs
	// do not model. Without this resistor CR_POR would stay low forever. 3.3 kOhm gives about 3 V and a
	// rise time similar to the real circuit (about 10 ms).
	RES(CR_R_POR_TTL, RES_K(3.3))
	NET_C(V5, CR_R_POR_TTL.1)
	ALIAS(CR_POR, CR_R_POR_TTL.2)

	// FIXME: the credit board clears IC5 at the end of a game with a 10 uF coupling capacitor from IC3.4 to IC1.2
	// (1 kOhm to Vcc). The pulse only reaches about 0.85 V: a real TTL gate switches at about 1.4 V and reads it
	// as low, but the netlist 74XX family needs 0.8 V. This model gives gate A of CR_IC1 a realistic threshold.
	NET_MODEL("74XX_WG_THRESHOLD FAMILY(TYPE=TTL IVL=0.26 IVH=0.30 OVL=0.1 OVH=1.0 ORL=1.0 ORH=130)")
	PARAM(CR_IC1.A.MODEL, "74XX_WG_THRESHOLD")

	// FIXME: the horizontal stops rely on 0.001 uF capacitors on H0 and H7 (outputs of the 74154 at A3) to swallow
	// the decoding glitches of the rippling H counter (e.g. a short "zone 0" at 255 -> 256). A real TTL output
	// needs about 50 ns to discharge 1 nF; the netlist 74XX family sinks through 1 Ohm, so the glitches got
	// through and stopped the gunmen where the board does not. This model gives A3 (outputs Y0..Y7) a more
	// realistic low-side output resistance.
	NET_MODEL("74XX_WG_SINK FAMILY(TYPE=TTL IVL=0.16 IVH=0.4 OVL=0.1 OVH=1.0 ORL=25 ORH=130)")
	PARAM(A3.L.MODEL, "74XX_WG_SINK")

	// Outputs for the driver
	ALIAS(videomix, VIDEO_MIX)        // resistive video mix (before the 4.7 uF to G38)
	// Cabinet loads (not part of the boards): play meter coil on H3, "2 Play" lamp on H4.
	RES(R_PLAY_METER, 100)
	RES(R_2PLAY_LAMP, 50)
	NET_C(V5, R_PLAY_METER.1, R_2PLAY_LAMP.1)
	ALIAS(CN_H3, R_PLAY_METER.2)
	ALIAS(CN_H4, R_2PLAY_LAMP.2)
	ALIAS(play_meter, CN_H3)          // low while counting a play
	ALIAS(lamp_2play, CN_H4)          // low while lit (one credit stored)
	// FIXME: monitor input, not part of the boards; gives the 4.7 uF output capacitor a load. Its impedance
	// is unknown. A high impedance is assumed: with 75 Ohm the load would dominate the mix node (about
	// 70 Ohm source impedance) and the video levels would follow the picture content.
	RES(R_MONITOR, RES_K(10))
	NET_C(CN_G38, R_MONITOR.1)
	NET_C(GND, R_MONITOR.2)


	// =====================================================================
	// CLOCK AND SYNC (WNR00002, "H-SYC" and "V-SYC")
	// =====================================================================

	TTL_7404_DIP(E2)
	TTL_74107_DIP(E3)
	TTL_7493_DIP(G2)
	TTL_7493_DIP(G3)
	TTL_7430_DIP(F2)
	TTL_7474_DIP(H4)
	TTL_7400_DIP(F3)
	TTL_7400_DIP(I3)
	TTL_7493_DIP(G5)
	TTL_7493_DIP(G4)
	TTL_74107_DIP(I4)
	TTL_7410_DIP(H5)
	TTL_7427_DIP(I6)
	TTL_7427_DIP(H7)
	TTL_7404_DIP(J7)
	TTL_7486_DIP(L2)

	NET_C(GND, E2.7, E3.7, G2.10, G3.10, F2.7, H4.7, F3.7, I3.7, G5.10, G4.10, I4.7, H5.7, I6.7, H7.7, J7.7, L2.7)
	NET_C(V5, E2.14, E3.14, G2.5, G3.5, F2.14, H4.14, F3.14, I3.14, G5.5, G4.5, I4.14, H5.14, I6.14, H7.14, J7.14, L2.14)

	// --- Crystal oscillator (two E2 inverters with feedback) ---
	// Crystal "14.314 MHz" per the parts list (AA069508): almost certainly 14.31818 MHz (4 x NTSC subcarrier).
	// The analog crystal oscillator is not modelled: a clock is injected on net OSC (E2.6), see the interface section.

	// --- Pixel clock: E3 (74107, half 2) divides by 2 ---
	NET_C(E2.8, E3.9)  // CP (falling edge)
	NET_C(P, E3.8, E3.11, E3.10)  // J = K = CLR = P
	ALIAS(CLK, E3.5)                  // E3.6 (/Q) unused

	// --- Horizontal counter: G2, G3 (7493) + E3 half 1 (256H) ---
	NET_C(CLK, G2.14)
	NET_C(G2.12, G2.1)
	ALIAS(H1, G2.12)
	ALIAS(H2, G2.9)
	ALIAS(H4, G2.8)
	ALIAS(H8, G2.11)
	NET_C(H8, G3.14)
	NET_C(G3.12, G3.1)
	ALIAS(H16, G3.12)
	ALIAS(H32, G3.9)
	ALIAS(H64, G3.8)
	ALIAS(H128, G3.11)
	NET_C(H128, E3.12)  // CP of half 1
	NET_C(P, E3.1, E3.4)  // J = K = P
	ALIAS(H256, E3.3)
	ALIAS(H256_n, E3.2)
	NET_C(H8, E2.11)
	ALIAS(H8_n, E2.10)

	// Decode of count 454 (256+128+64+4+2) and synchronous reset with H4 (half 2)
	NET_C(H256, F2.1)
	NET_C(H128, F2.2)
	NET_C(H64, F2.4)
	NET_C(H4, F2.6)
	NET_C(H2, F2.5)
	NET_C(P, F2.3, F2.11, F2.12)
	NET_C(F2.8, H4.12)  // D
	NET_C(CLK, H4.11)  // CP (rising edge)
	NET_C(P, H4.10, H4.13)  // PR = CLR = P
	ALIAS(HRESET_n, H4.9)             // Q   (labelled "/H-RESET")
	ALIAS(HRESET, H4.8)               // /Q  (labelled "H-RESET")
	NET_C(HRESET, G2.2, G2.3, G3.2, G3.3)  // R0(1) and R0(2) of both counters
	NET_C(HRESET_n, E3.13)  // CLR of 256H

	// Horizontal blanking: latch F3 (11/8). Starts with the reset and ends at 16H&64H (count 80)
	NET_C(H16, F3.1)
	NET_C(H64, F3.2)
	NET_C(F3.3, F3.12)
	NET_C(F3.11, F3.10)
	NET_C(F3.8, F3.13)
	NET_C(HRESET_n, F3.9)  // the schematic writes "P" on the input: it is pin 9
	ALIAS(HBLANK, F3.8)               // "H-BL"
	NET_C(HBLANK, I3.9, I3.10)
	ALIAS(HBLANK_n, I3.8)

	// Horizontal sync: H-BL & 32H
	NET_C(H32, F3.4)
	NET_C(HBLANK, F3.5)
	ALIAS(HSYNC_n, F3.6)              // "/H-SYC"

	// --- Vertical counter: G5, G4 (7493) + I4 half 1 (256V) ---
	NET_C(HRESET, G5.14)  // counts on the falling edge of H-RESET
	NET_C(G5.12, G5.1)
	ALIAS(V1, G5.12)
	ALIAS(V2, G5.9)
	ALIAS(V4, G5.8)
	ALIAS(V8, G5.11)
	NET_C(V8, G4.14)
	NET_C(G4.12, G4.1)
	ALIAS(V16, G4.12)
	ALIAS(V32, G4.9)
	ALIAS(V64, G4.8)
	ALIAS(V128, G4.11)
	NET_C(V128, I4.12)  // CP of half 1
	NET_C(P, I4.1, I4.4)
	ALIAS(V256, I4.3)
	ALIAS(V256_n, I4.2)
	NET_C(V4, E2.1)
	ALIAS(V4_n, E2.2)
	NET_C(V1, E2.13)
	ALIAS(V1_n, E2.12)
	NET_C(V8, H5.3, H5.4, H5.5)
	ALIAS(V8_n, H5.6)
	NET_C(V16, J7.3)
	ALIAS(V16_n, J7.4)

	// Decode of count 261 (256+4+1) and reset with H4 (half 1), synchronized with H-RESET
	NET_C(V256, H5.2)
	NET_C(V4, H5.13)
	NET_C(V1, H5.1)
	NET_C(H5.12, H4.2)  // D
	NET_C(HRESET, H4.3)  // CP
	NET_C(P, H4.4, H4.1)  // PR = CLR = P
	ALIAS(VRESET_n, H4.5)             // Q   ("/V-RESET")
	ALIAS(VRESET, H4.6)               // /Q  ("V-RESET")
	NET_C(VRESET, G5.2, G5.3, G4.2, G4.3)
	NET_C(VRESET_n, I4.13)  // CLR of 256V

	// Vertical blanking: NOR latch I6/H7 (7427, gate 1 with pins 1 and 2 tied: "1.2")
	NET_C(VRESET, I6.13)
	NET_C(H7.12, I6.1, I6.2)
	NET_C(I6.12, H7.13)
	NET_C(V16, H7.1, H7.2)
	ALIAS(VBLANK, H7.12)              // "V-BL"
	ALIAS(VBLANK_n, I6.12)            // "/V-BL"

	// Vertical sync: V-BL & 4V & /8V (lines 4 to 7)
	NET_C(V4, H5.9)  // the schematic writes "P": it is pin 9
	NET_C(V8_n, H5.10)
	NET_C(VBLANK, H5.11)
	ALIAS(VSYNC_n, H5.8)              // UNCERTAIN: the schematic labels it "V-SYC" without a bar, but it is a NAND output (active low)

	// Composite sync: XOR of both (horizontal pulses are inverted during vertical sync)
	NET_C(VSYNC_n, L2.1)
	NET_C(HSYNC_n, L2.2)
	ALIAS(COMPSYNC, L2.3)
	NET_C(COMPSYNC, I3.12, I3.13)
	ALIAS(COMPSYNC_n, I3.11)          // "COMP SYC" (to the video mix through 330 ohm)

	// =====================================================================
	// ADDRESSES, CACTUS AND ROCKS (WNR00003, "H-ADDRESS", "V-ADDRESS",
	// "CACTUS & ROCKS POSITION" and "CACTUS & ROCKS GENERATION")
	// =====================================================================

	TTL_74154_DIP(A3)
	TTL_7442_DIP(B3)
	TTL_7493_DIP(C4)
	PROM_82S123_DIP(C3)       // IC27, yellow - rock map, columns 0 to 7 (not dumped; reconstructed from gameplay video)
	PROM_82S123_DIP(D4)       // IC28, green - rock map, columns 8 to 15 (not dumped; reconstructed from gameplay video)
	TTL_74150_DIP(D3)
	TTL_74157_DIP(A4)
	TTL_7427_DIP(B4)
	TTL_7425_DIP(B5)
	TTL_7410_DIP(A5)
	TTL_74279_DIP(A6)
	TTL_7410_DIP(B6)
	PROM_82S123_DIP(C7)       // IC29, white - cactus (A4 = 0) and rock (A4 = 1) shape (not dumped; reconstructed from gameplay video)
	TTL_74151_DIP(C8)
	TTL_7486_DIP(A9)
	TTL_7402_DIP(B8)
	TTL_7400_DIP(E10)
	TTL_7408_DIP(D8)

	NET_C(GND, A3.12, B3.8, C4.10, C3.8, D4.8, D3.12, A4.8, B4.7, B5.7, A5.7, A6.8, B6.7, C7.8, C8.8, A9.7, B8.7, E10.7, D8.7)
	NET_C(V5, A3.24, B3.16, C4.5, C3.16, D4.16, D3.24, A4.16, B4.14, B5.14, A5.14, A6.16, B6.14, C7.16, C8.16, A9.14, B8.14, E10.14, D8.14)

	// --- Horizontal address: 32-cycle cells (74154 A3, active-low outputs) ---
	NET_C(H32, A3.23)
	NET_C(H64, A3.22)
	NET_C(H128, A3.21)
	NET_C(H256, A3.20)
	NET_C(GND, A3.18, A3.19)  // G1, G2
	ALIAS(HA0_n,  A3.1)
	ALIAS(HA1_n,  A3.2)
	ALIAS(HA2_n,  A3.3)
	ALIAS(HA3_n,  A3.4)
	ALIAS(HA4_n,  A3.5)
	ALIAS(HA5_n,  A3.6)
	ALIAS(HA6_n,  A3.7)
	ALIAS(HA7_n,  A3.8)
	ALIAS(HA8_n,  A3.9)
	ALIAS(HA9_n,  A3.10)
	ALIAS(HA10_n, A3.11)
	ALIAS(HA11_n, A3.13)
	ALIAS(HA12_n, A3.14)
	ALIAS(HA13_n, A3.15)
	ALIAS(HA14_n, A3.16)
	ALIAS(HA15_n, A3.17)

	// --- Vertical address: 32-line rows (7442 B3; D grounded) ---
	NET_C(V32, B3.15)
	NET_C(V64, B3.14)
	NET_C(V128, B3.13)
	NET_C(GND, B3.12)
	ALIAS(VA0_n, B3.1)
	ALIAS(VA1_n, B3.2)
	ALIAS(VA2_n, B3.3)
	ALIAS(VA3_n, B3.4)
	ALIAS(VA4_n, B3.5)
	ALIAS(VA5_n, B3.6)
	ALIAS(VA6_n, B3.7)
	ALIAS(VA7_n, B3.9)

	// --- Playfield layout: C4 (7493) advances on every HIT3 ---
	NET_C(HIT3, C4.14)  // CP (falling edge); HIT3 comes from the hit logic
	NET_C(C4.12, C4.1)
	NET_C(GND, C4.2, C4.3)  // R0 grounded: starts at any value
	ALIAS(ROCKSEL0, C4.12)
	ALIAS(ROCKSEL1, C4.9)
	ALIAS(CACTSEL, C4.8)

	// --- Rock map: C3 and D4 (32 x 8) -> 74150 D3 ---
	NET_C(V32, C3.10, D4.10)  // A0
	NET_C(V64, C3.11, D4.11)  // A1
	NET_C(V128, C3.12, D4.12)  // A2
	NET_C(ROCKSEL0, C3.13, D4.13)  // A3
	NET_C(ROCKSEL1, C3.14, D4.14)  // A4
	NET_C(GND, C3.15, D4.15)  // CE_n
	NET_C(C3.9, D3.8)  // B7 -> E0   (bit 7 is the leftmost column)
	NET_C(C3.7, D3.7)  // B6 -> E1
	NET_C(C3.6, D3.6)  // B5 -> E2
	NET_C(C3.5, D3.5)  // B4 -> E3
	NET_C(C3.4, D3.4)  // B3 -> E4
	NET_C(C3.3, D3.3)  // B2 -> E5
	NET_C(C3.2, D3.2)  // B1 -> E6
	NET_C(C3.1, D3.1)  // B0 -> E7
	NET_C(D4.9, D3.23)  // B7 -> E8
	NET_C(D4.7, D3.22)  // B6 -> E9
	NET_C(D4.6, D3.21)  // B5 -> E10
	NET_C(D4.5, D3.20)  // B4 -> E11
	NET_C(D4.4, D3.19)  // B3 -> E12
	NET_C(D4.3, D3.18)  // B2 -> E13
	NET_C(D4.2, D3.17)  // B1 -> E14
	NET_C(D4.1, D3.16)  // B0 -> E15
	NET_C(H32, D3.15)  // A
	NET_C(H64, D3.14)  // B
	NET_C(H128, D3.13)  // C
	NET_C(H256, D3.11)  // D
	NET_C(GND, D3.9)  // strobe
	ALIAS(ROCKSWIN_n, D3.10)          // "/ROCKS WINDOW" (W = inverted data)

	// --- Cactus positions: three selected by CACTSEL (74157 A4) and one fixed ---
	NET_C(CACTSEL, A4.1)  // S
	NET_C(GND, A4.15)  // G
	NET_C(HA8_n, A4.2)  // 1A
	NET_C(HA10_n, A4.3)  // 1B
	NET_C(HA5_n, A4.5)  // 2A
	NET_C(HA8_n, A4.6)  // 2B
	NET_C(HA7_n, A4.11)  // 3A
	NET_C(HA10_n, A4.10)  // 3B
	// Each position: NOR(column, row, "already hit") = 1 inside its 32 x 32 cell.
	// The order of the inputs within each NOR is hard to read on the schematic; it makes no difference.
	NET_C(A4.4, B4.13)  // 1Y
	NET_C(VA1_n, B4.1)
	NET_C(A6.4, B4.2)  // latch 1
	ALIAS(CACTPOS1, B4.12)
	NET_C(A4.7, B4.4)  // 2Y
	NET_C(VA3_n, B4.3)
	NET_C(A6.13, B4.5)  // latch 4
	ALIAS(CACTPOS2, B4.6)
	NET_C(A4.9, B4.9)  // 3Y
	NET_C(VA6_n, B4.11)
	NET_C(A6.9, B4.10)  // latch 3
	ALIAS(CACTPOS3, B4.8)
	NET_C(VA4_n, B5.1)  // fixed position: row 4, column 9
	NET_C(HA9_n, B5.2)
	NET_C(A6.7, B5.4, B5.5)  // latch 2
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(CACTPOS4, B5.6)
	NET_C(CACTPOS1, B5.10)
	NET_C(CACTPOS2, B5.12)
	NET_C(CACTPOS3, B5.13)
	NET_C(CACTPOS4, B5.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(CACTWIN_n, B5.8)            // "/CACTUS WINDOW"

	// "Already hit": a bullet over a cactus pixel at that position sets the latch and the cactus disappears.
	// /RST (game reset) clears them again.
	NET_C(BULLET_R_n, B6.9)  // the schematic writes "P": pin 9
	NET_C(BULLET_L_n, B6.10, B6.11)
	ALIAS(BULLET_ANY, B6.8)           // some bullet at this pixel
	NET_C(CACTPOS1, A5.3)
	NET_C(CACTUS, A5.4)
	NET_C(BULLET_ANY, A5.5)
	NET_C(A5.6, A6.2, A6.3)  // /S of latch 1
	NET_C(CACTPOS2, A5.9)
	NET_C(CACTUS, A5.10)
	NET_C(BULLET_ANY, A5.11)
	NET_C(A5.8, A6.15)  // /S of latch 4
	NET_C(CACTPOS3, A5.1)
	NET_C(CACTUS, A5.2)
	NET_C(BULLET_ANY, A5.13)
	NET_C(A5.12, A6.11, A6.12)  // /S of latch 3
	NET_C(CACTPOS4, B6.3)
	NET_C(CACTUS, B6.4)
	NET_C(BULLET_ANY, B6.5)
	NET_C(B6.6, A6.6)  // /S of latch 2
	NET_C(A6.1, A6.5, A6.10, A6.14)
	ALIAS(RST_n, A6.1)
	// 0.001uF capacitors on CACTPOS1-4 and 100pF on BULLET_ANY (glitch filters): not modelled.

	// --- Generation: C7 (shape) -> 74151 C8, mirrored horizontally on the right half ---
	NET_C(V2, C7.10)  // A0
	NET_C(V4, C7.11)  // A1
	NET_C(V8, C7.12)  // A2
	NET_C(V16, C7.13)  // A3
	NET_C(CACTWIN_n, C7.14)  // A4: 0 = cactus, 1 = rock
	NET_C(GND, C7.15)
	NET_C(C7.1, C8.4)  // B0 -> D0
	NET_C(C7.2, C8.3)
	NET_C(C7.3, C8.2)
	NET_C(C7.4, C8.1)
	NET_C(C7.5, C8.15)
	NET_C(C7.6, C8.14)
	NET_C(C7.7, C8.13)
	NET_C(C7.9, C8.12)  // B7 -> D7
	NET_C(H4, A9.1)
	NET_C(H256, A9.2, A9.5, A9.13)
	NET_C(H8, A9.4)  // the schematic writes "PH": 8H
	NET_C(H16, A9.12)
	NET_C(A9.3, C8.11)  // A = 4H XOR 256H
	NET_C(A9.6, C8.10)  // B = 8H XOR 256H
	NET_C(A9.11, C8.9)  // C = 16H XOR 256H
	NET_C(GND, C8.7)
	ALIAS(CACTROCK_n, C8.6)           // "/CACTUS & ROCKS" (W)

	NET_C(CACTWIN_n, B8.5)
	NET_C(CACTROCK_n, B8.6)
	ALIAS(CACTUS, B8.4)
	NET_C(CACTUS, E10.4, E10.5)
	ALIAS(CACTUS_n, E10.6)
	NET_C(CACTROCK_n, B8.9)
	NET_C(ROCKSWIN_n, B8.8)
	ALIAS(ROCKS, B8.10)
	NET_C(SCORE, B8.2)
	NET_C(CACTUS, B8.3)
	ALIAS(SCORECACT_n, B8.1)          // "/SCORE & CACTUS" (with 0.001uF to ground)

	// Outputs to the video mix (WNR00004)
	NET_C(SCORECACT_n, D8.1)
	NET_C(COMPSYNC_R_n, D8.2)
	ALIAS(SCORECACT_OUT_n, D8.3)      // -> 1k to the mix
	NET_C(ROCKS, D8.4)
	NET_C(GMAN_C_n, D8.5)  // the rock is blanked where the gunman is. UNCERTAIN: the schematic says G-MAN(C); with the bar (K4.1) it is the only one that makes sense
	ALIAS(ROCKS_OUT, D8.6)            // -> 1.8k to the mix
	ALIAS(COMPSYNC_R_n, I3.11)        // UNCERTAIN: the schematic uses an inverter without designator from L2.3; it is the same signal as I3.11

	// =====================================================================
	// SCORE, TIME AND G-ON (WNR00003, "SCORE STORAGE & DISPLAY" and "TIME STORAGE")
	// Per the manual: time at bottom center, from 90 to 0; scores at bottom left
	// and at the right; 2 points per hit.
	// =====================================================================

	TTL_7490_DIP(B10)         // left player units (counts hits on the right gunman)
	TTL_7490_DIP(C10)         // left player tens
	TTL_7490_DIP(B13)         // right player units
	TTL_7490_DIP(C13)         // right player tens
	TTL_74151_DIP(B11)        // bit A (1) of the six digits
	TTL_74151_DIP(C11)        // bit B (2)
	TTL_74151_DIP(B12)        // bit C (4)
	TTL_74151_DIP(C12)        // bit D (8)
	TTL_7448_DIP(D12)
	TTL_7410_DIP(D13)
	TTL_7410_DIP(D11)
	TTL_7410_DIP(D10)
	TTL_7427_DIP(C9)
	TTL_7430_DIP(D9)
	TTL_7400_DIP(B9)
	TTL_7420_DIP(A10)
	NE555_DIP(E12)
	TTL_7404_DIP(E13)
	TTL_74192_DIP(A12)        // time units
	TTL_74192_DIP(A11)        // time tens
	TTL_7425_DIP(A13)

	NET_C(GND, B10.10, C10.10, B13.10, C13.10, B11.8, C11.8, B12.8, C12.8, D12.8, D13.7, D11.7, D10.7, C9.7, D9.7, B9.7, A10.7, E12.1, E13.7, A12.8, A11.8, A13.7)
	NET_C(V5, B10.5, C10.5, B13.5, C13.5, B11.16, C11.16, B12.16, C12.16, D12.16, D13.14, D11.14, D10.14, C9.14, D9.14, B9.14, A10.14, E12.8, E13.14, A12.16, A11.16, A13.14)

	// --- G-ON: two-transistor latch (2SB77 + 2SC458) ---
	// GONP_n ("/G-ON PULSE") goes low when the credit board starts a game (pin G5).
	// Through diode D_GON /G-ON goes low; the transistor pair holds it. It is released when the time
	// reaches 00 (TIMEUP_n goes low and, through diode D_TU, cuts the base of the 2SC458).
	ALIAS(CN_G5, GONP_n)              // from connector G, pin 5 (credit board)
	RES(R_GONP, 1000)
	CAP(C_GONP, 0.1e-6)
	NET_C(V5, R_GONP.1, C_GONP.1)
	NET_C(R_GONP.2, C_GONP.2)
	ALIAS(GONP_n, R_GONP.2)
	DIODE(D_GON, "1S2075")
	ALIAS(GON_n, D_GON.A)
	NET_C(GONP_n, D_GON.K)
	QBJT_EB(Q_GON1, "2SB77")          // PNP
	QBJT_EB(Q_GON2, "2SC458")         // NPN
	RES(R_GQ1, 100)                   // Vcc - base of the 2SB77
	RES(R_GQ2, 330)                   // base of the 2SB77 - /G-ON
	RES(R_GQ3, 100)                   // collector of the 2SB77 - ND
	RES(R_GQ4, 220)                   // ND - base of the 2SC458
	RES(R_GQ5, 100)                   // base of the 2SC458 - ground
	NET_C(V5, Q_GON1.E, R_GQ1.1)
	NET_C(Q_GON1.B, R_GQ1.2, R_GQ2.1)
	NET_C(GON_n, R_GQ2.2, Q_GON2.C)
	NET_C(Q_GON1.C, R_GQ3.1)
	NET_C(R_GQ3.2, R_GQ4.1, D_TU.A)
	NET_C(R_GQ4.2, R_GQ5.1, Q_GON2.B)
	NET_C(GND, R_GQ5.2, Q_GON2.E)
	DIODE(D_TU, "1S2075")
	NET_C(TIMEUP_n, D_TU.K)
	NET_C(GONP_n, E13.9)  // the schematic writes "P": pin 9
	ALIAS(GONP, E13.8)                // "G-ON PULSE": clears the scores
	NET_C(GON_n, E13.3)
	ALIAS(GON, E13.4)                 // "G-ON": game in progress

	// --- Scores: 7490 clocked on input B (/5): units go 0, 2, 4, 6, 8 ---
	NET_C(HITR1, B10.1)  // HITR1 (74121 I2): the right gunman was hit
	NET_C(HITL1, B13.1)  // HITL1 (74121 H2): the left gunman was hit
	NET_C(B10.11, C10.14)  // tens: advance when QD of the units goes back to 0
	NET_C(C10.12, C10.1)
	NET_C(B13.11, C13.14)
	NET_C(C13.12, C13.1)
	NET_C(GONP, B10.2, B10.3, C10.2, C10.3, B13.2, B13.3, C13.2, C13.3)  // R0: scores to 0 at game start
	NET_C(GND, B10.6, B10.7, C10.6, C10.7, B13.6, B13.7, C13.6, C13.7)  // R9

	// --- Time: 555 E12 (astable, ~1.1-1.8 s per count) -> 74192 A12/A11, from 90 down to 00 ---
	RES(R_T1, 680e3)
	POT(VR_T, 500e3)                  // game time adjust (manual: 130 to 230 s, 180 factory setting)
	RES(R_T2, 470e3)
	CAP(C_T, 1e-6)                    // 1uF tantalum
	CAP(C_T5, 0.1e-6)
	RES(R_TOUT, 4.7e3)
	RES(R_TRES, 100)
	NET_C(V5, R_T1.1)
	NET_C(R_T1.2, VR_T.1, VR_T.2, E12.7)  // the potentiometer wiper to one end (variable resistor)
	NET_C(VR_T.3, R_T2.1)
	NET_C(R_T2.2, C_T.1, E12.6, E12.2)
	NET_C(GND, C_T.2)
	NET_C(C_T5.1, E12.5)
	NET_C(GND, C_T5.2)
	NET_C(R_TRES.1, E12.4)
	NET_C(GON, R_TRES.2)  // the timer only runs during a game
	NET_C(E12.3, R_TOUT.1, E13.1)
	NET_C(V5, R_TOUT.2)
	NET_C(E13.2, A12.4)  // DOWN of the units
	NET_C(P, A12.5, A11.5)  // UP
	NET_C(GND, A12.14, A11.14)  // CLR
	NET_C(GONP_n, A12.11, A11.11)  // /LOAD: loads 90 at game start
	NET_C(GND, A12.15, A12.1, A12.10, A12.9)  // units: load 0
	NET_C(P, A11.15, A11.9)  // tens: load 9 (1001)
	NET_C(GND, A11.1, A11.10)
	NET_C(A12.13, A11.4)  // /BO of the units -> DOWN of the tens
	// 00: NOR of the four bits of each counter (A13, 7425 with strobe tied to P) and NAND (B9)
	NET_C(A12.3, A13.1)
	NET_C(A12.2, A13.2)
	NET_C(A12.6, A13.4)
	NET_C(A12.7, A13.5)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(A11.2, A13.9)  // the order of the inputs within each NOR makes no difference
	NET_C(A11.7, A13.10)
	NET_C(A11.3, A13.12)
	NET_C(A11.6, A13.13)
	NET_C(A13.8, B9.1)
	NET_C(A13.6, B9.2)
	ALIAS(TIMEUP_n, B9.3)             // goes low with the time at 00 -> releases G-ON

	// --- Digit multiplexer: 16H selects tens/units; 32H and 64H the pair ---
	// D0/D1 = time (tens/units), D2/D3 = left player, D6/D7 = right player.
	// On bit A, D3 and D7 are grounded: score units are always even.
	NET_C(H16, B11.11, C11.11, B12.11, C12.11)  // A
	NET_C(H32, B11.10, C11.10, B12.10, C12.10)  // B
	NET_C(H64, B11.9, C11.9, B12.9, C12.9)  // C
	NET_C(GND, B11.7, C11.7, B12.7, C12.7)  // strobe
	NET_C(A11.3, B11.4)  // D0: time tens
	NET_C(A11.2, C11.4)
	NET_C(A11.6, B12.4)
	NET_C(A11.7, C12.4)
	NET_C(A12.3, B11.3)  // D1: time units
	NET_C(A12.2, C11.3)
	NET_C(A12.6, B12.3)
	NET_C(A12.7, C12.3)
	NET_C(C10.12, B11.2)  // D2: left player tens
	NET_C(C10.9, C11.2)
	NET_C(C10.8, B12.2)
	NET_C(C10.11, C12.2)
	NET_C(GND, B11.1)  // D3: left player units (bit A = 0)
	NET_C(B10.9, C11.1)
	NET_C(B10.8, B12.1)
	NET_C(B10.11, C12.1)
	NET_C(C13.12, B11.13)  // D6: right player tens
	NET_C(C13.9, C11.13)
	NET_C(C13.8, B12.13)
	NET_C(C13.11, C12.13)
	NET_C(GND, B11.12)  // D7: right player units (bit A = 0)
	NET_C(B13.9, C11.12)
	NET_C(B13.8, B12.12)
	NET_C(B13.11, C12.12)
	// UNCERTAIN: D2/D6/D3/D7 of bit A and D3 of bit B were verified on the schematic; the rest of the lines
	// between the counters and the 74151s follows the same order and was transcribed by that rule.

	// --- 7448: 7-segment decoder (blanks a leading 0 in the tens digit, RBI = 16H) ---
	NET_C(B11.5, D12.7)  // A
	NET_C(C11.5, D12.1)  // B
	NET_C(B12.5, D12.2)  // C
	NET_C(C12.5, D12.6)  // D
	NET_C(P, D12.3)  // /LT
	NET_C(H16, D12.5)  // /RBI: in the tens digit (16H = 0) a 0 is not drawn
	ALIAS(SEG_A, D12.13)
	ALIAS(SEG_B, D12.12)
	ALIAS(SEG_C, D12.11)
	ALIAS(SEG_D, D12.10)
	ALIAS(SEG_E, D12.9)
	ALIAS(SEG_F, D12.15)
	ALIAS(SEG_G, D12.14)

	// --- Segment matrix: 8-cycle x 16-line digit, 2-unit strokes ---
	// Columns: left (8H&/4H&/2H), right (8H&4H&2H), horizontal stroke (8H).
	// Rows: top half (8V), bottom half (/8V); top line pair (/2V&/4V) and bottom (2V&4V).
	NET_C(H2, C9.4)
	NET_C(H4, C9.5)
	NET_C(H8_n, C9.3)
	ALIAS(DIG_IZQ, C9.6)
	NET_C(H2, B9.4)
	NET_C(H4, B9.5)
	NET_C(B9.6, C9.9)  // the schematic writes "P": pin 9
	NET_C(H8_n, C9.10, C9.11)
	ALIAS(DIG_DER, C9.8)
	NET_C(H8_n, C9.2)
	NET_C(V2, C9.1)
	NET_C(V4, C9.13)
	ALIAS(DIG_ARR, C9.12)             // 8H & /2V & /4V
	NET_C(V4, D10.2)
	NET_C(V2, D10.13)
	NET_C(H8, D10.1)
	NET_C(D10.12, D11.1, D11.2, D11.13)
	ALIAS(DIG_ABJ, D11.12)            // 8H & 2V & 4V
	ALIAS(DIG_SUP, V8)                // top half
	ALIAS(DIG_INF, V8_n)              // bottom half (the schematic: "/8(V)")
	NET_C(SEG_E, D13.13)  // e = left & bottom
	NET_C(DIG_IZQ, D13.1)
	NET_C(DIG_INF, D13.2)
	NET_C(SEG_D, D13.3)  // d = bottom line pair & bottom half
	NET_C(DIG_INF, D13.4)
	NET_C(DIG_ABJ, D13.5)
	NET_C(SEG_C, D13.10)  // c = right & bottom
	NET_C(DIG_INF, D13.11)
	NET_C(DIG_DER, D13.9)
	NET_C(SEG_B, D11.9)  // b = right & top
	NET_C(DIG_DER, D11.10)
	NET_C(DIG_SUP, D11.11)
	NET_C(SEG_A, D11.3)  // a = top line pair & top half
	NET_C(DIG_SUP, D11.4)
	NET_C(DIG_ARR, D11.5)
	NET_C(SEG_G, D10.11)  // g = bottom line pair & top half (the middle)
	NET_C(DIG_ABJ, D10.9)
	NET_C(DIG_SUP, D10.10)
	NET_C(SEG_F, D10.3)  // f = left & top
	NET_C(DIG_IZQ, D10.4)
	NET_C(DIG_SUP, D10.5)
	NET_C(D13.12, D9.11)
	NET_C(D13.6, D9.3)
	NET_C(D13.8, D9.12)
	NET_C(D11.8, D9.1)
	NET_C(D11.6, D9.2)
	NET_C(D10.8, D9.4)
	NET_C(D10.6, D9.5)
	NET_C(P, D9.6)  // UNCERTAIN: the spare input goes down with an arrow to nowhere; taken to P
	ALIAS(DIGITO, D9.8)               // 1 = lit pixel of some segment

	// --- Score window: row 7, columns 5, 8 and 11, lines 8 to 23 of the cell ---
	NET_C(VA7_n, B9.9, B9.10)  // the schematic writes "V7"
	NET_C(HA5_n, A10.2)
	NET_C(HA8_n, A10.1)  // UNCERTAIN: the schematic seems to say "H9"; with H9 the time would never be shown
	NET_C(HA11_n, A10.4, A10.5)
	NET_C(V16, A9.9)
	NET_C(V8, A9.10)
	NET_C(DIGITO, A10.12)
	NET_C(A9.8, A10.13)
	NET_C(A10.6, A10.9)
	NET_C(B9.8, A10.10)
	NET_C(A10.8, B9.12, B9.13)
	ALIAS(SCORE, B9.11)

	// =====================================================================
	// GUNMAN DRAWING (WNR00003 "GUNMAN GENERATION", WNR00004 "VIDEO COMPOSITE")
	// Signals from other sections (WNR00002 and WNR00004):
	// V1_L...V8_L, V1_R...V8_R   row within the gunman (vertical counter of each)
	// H2_L...H16_L, H2_R...H16_R column within the gunman (horizontal counters)
	// HWIN_L, VWIN_L, HWIN_R, VWIN_R   windows
	// E_L, E_R   facing of each gunman (mirror);  F_L, G_L, F_R, G_R   still/walking
	// HITL2, HITR2 (hit), FLASH_L, FLASH_R (flash)
	// GUN_A_n, GUN_B_n, GUN_C_n  gun position (up, center, down) and GUN_D (from H10, WNR00004)
	// =====================================================================

	TTL_74157_DIP(O6)
	TTL_74154_DIP(O5)
	PROM_82S123_DIP(N6)       // IC30, blue - gunman body: A4 = 0 standing, A4 = 1 hit (not dumped; reconstructed from gameplay video)
	TTL_74151_DIP(N7)
	TTL_74157_DIP(K6)
	TTL_74157_DIP(M6)
	TTL_7486_DIP(M2)
	TTL_7400_DIP(O1)
	NE555_DIP(J4)
	TTL_74107_DIP(J5)
	TTL_74107_DIP(J6)
	TTL_7408_DIP(K5)
	TTL_7400_DIP(L5)
	TTL_7408_DIP(L6)
	TTL_7408_DIP(L1)
	TTL_7404_DIP(L4)
	TTL_7432_DIP(M3)
	TTL_7432_DIP(M4)
	TTL_7432_DIP(M5)
	TTL_7408_DIP(N1)
	TTL_7432_DIP(N2)
	TTL_7432_DIP(O2)
	TTL_7432_DIP(N3)
	TTL_74150_DIP(M1)
	TTL_7402_DIP(K4)
	TTL_7400_DIP(K3)
	TTL_7425_DIP(L3)
	TTL_7420_DIP(K1)
	TTL_7410_DIP(K2)
	TTL_7430_DIP(J2)
	TTL_7400_DIP(J3)
	TTL_7408_DIP(J1)

	NET_C(GND, O6.8, O5.12, N6.8, N7.8, K6.8, M6.8, M2.7, O1.7, J4.1, J5.7, J6.7, K5.7, L5.7, L6.7, L1.7, L4.7, M3.7, M4.7, M5.7, N1.7, N2.7, O2.7, N3.7, M1.12, K4.7, K3.7, L3.7, K1.7, K2.7, J2.7, J3.7, J1.7)
	NET_C(V5, O6.16, O5.24, N6.16, N7.16, K6.16, M6.16, M2.14, O1.14, J4.8, J5.14, J6.14, K5.14, L5.14, L6.14, L1.14, L4.14, M3.14, M4.14, M5.14, N1.14, N2.14, O2.14, N3.14, M1.24, K4.14, K3.14, L3.14, K1.14, K2.14, J2.14, J3.14, J1.14)

	// --- Composite windows (K3) ---
	ALIAS(HWIN_L, K3.4)
	ALIAS(VWIN_L, K3.5)
	ALIAS(CW_L_n, K3.6)               // "/COMP WINDOW(L)"
	NET_C(CW_L_n, K3.9, K3.10)
	ALIAS(CW_L, K3.8)
	ALIAS(HWIN_R, K3.12)
	ALIAS(VWIN_R, K3.13)
	ALIAS(CW_R_n, K3.11)

	// --- Row: O6 selects the left or right gunman's; O5 decodes it ---
	NET_C(CW_L_n, O6.1)  // S: 0 = left
	NET_C(GND, O6.15)
	ALIAS(V1_L, O6.2)
	ALIAS(V2_L, O6.5)
	ALIAS(V4_L, O6.11)
	ALIAS(V8_L, O6.14)
	ALIAS(V1_R, O6.3)
	ALIAS(V2_R, O6.6)
	ALIAS(V4_R, O6.10)
	ALIAS(V8_R, O6.13)
	NET_C(O6.4, O5.23, N6.10)  // A0
	NET_C(O6.7, O5.22, N6.11)
	NET_C(O6.9, O5.21, N6.12)
	NET_C(O6.12, O5.20, N6.13)
	NET_C(HITSEL, O5.18, O5.19)  // hit: the matrix is switched off (no legs, no gun)
	ALIAS(ROW0_n, O5.1)
	ALIAS(ROW1_n, O5.2)
	ALIAS(ROW2_n, O5.3)
	ALIAS(ROW3_n, O5.4)
	ALIAS(ROW4_n, O5.5)
	ALIAS(ROW5_n, O5.6)
	ALIAS(ROW6_n, O5.7)
	ALIAS(ROW7_n, O5.8)
	ALIAS(ROW8_n, O5.9)
	ALIAS(ROW9_n, O5.10)
	ALIAS(ROW10_n, O5.11)
	ALIAS(ROW11_n, O5.13)
	ALIAS(ROW12_n, O5.14)
	ALIAS(ROW13_n, O5.15)
	ALIAS(ROW14_n, O5.16)
	ALIAS(ROW15_n, O5.17)

	// --- Column: M6 selects the left or right gunman's; M2 mirrors it according to facing ---
	NET_C(CW_L_n, M6.1)
	NET_C(GND, M6.15)
	ALIAS(H2_L, M6.2)
	ALIAS(H4_L, M6.5)
	ALIAS(H8_L, M6.11)
	ALIAS(H16_L, M6.14)
	ALIAS(H2_R, M6.3)
	ALIAS(H4_R, M6.6)
	ALIAS(H8_R, M6.10)
	ALIAS(H16_R, M6.13)
	NET_C(CW_L, O1.1)
	ALIAS(E_L, O1.2)
	NET_C(CW_L_n, O1.12)
	ALIAS(E_R, O1.13)
	NET_C(O1.3, O1.5)
	NET_C(O1.11, O1.4)
	ALIAS(ESPEJO, O1.6)
	NET_C(M6.4, M2.4)
	NET_C(M6.7, M2.9)
	NET_C(M6.9, M2.12)
	NET_C(M6.12, M2.1)
	NET_C(ESPEJO, M2.5, M2.10, M2.13, M2.2)
	ALIAS(HC2, M2.6)
	ALIAS(HC4, M2.8)
	ALIAS(HC8, M2.11)
	ALIAS(HC16, M2.3)

	// --- Body: PROM N6 -> 74151 N7 (4-cycle columns) ---
	NET_C(HITSEL, N6.14)  // A4
	NET_C(GND, N6.15)
	NET_C(N6.1, N7.12)  // B0 -> D7
	NET_C(N6.2, N7.13)
	NET_C(N6.3, N7.14)
	NET_C(N6.4, N7.15)
	NET_C(N6.5, N7.1)
	NET_C(N6.6, N7.2)
	NET_C(N6.7, N7.3)
	NET_C(N6.9, N7.4)  // B7 -> D0
	NET_C(HC4, N7.11)
	NET_C(HC8, N7.10)
	NET_C(HC16, N7.9)
	NET_C(GND, N7.7)
	ALIAS(GMAN_BODY, N7.5)

	// --- Walk: 555 J4 (~9 Hz) and two 0-1-2 counters (J5 left, J6 right) ---
	RES(R_W1, 4.7e3)
	RES(R_W2, 15e3)
	CAP(C_W, 4.7e-6)                  // UNCERTAIN: "4.7uF 25V" (the decimal point is unclear; with 47uF the walk would be 0.9 Hz)
	CAP(C_W5, 0.1e-6)
	RES(R_WRES, 100)
	NET_C(V5, R_W1.1)
	NET_C(R_W1.2, R_W2.1, J4.7)
	NET_C(R_W2.2, C_W.1, J4.6, J4.2)
	NET_C(GND, C_W.2)
	NET_C(C_W5.1, J4.5)
	NET_C(GND, C_W5.2)
	NET_C(R_WRES.1, J4.4)
	NET_C(GON, R_WRES.2)
	NET_C(J4.3, L4.5)
	ALIAS(WALK_CLK, L4.6)
	NET_C(P, J5.1, J5.4, J5.8, J5.11, J6.1, J6.4, J6.8, J6.11)
	NET_C(WALK_CLK, J5.12, J6.12)
	NET_C(J5.3, J5.9)
	NET_C(J6.3, J6.9)
	NET_C(J5.3, L5.1)
	NET_C(J5.5, L5.2)
	ALIAS(F_L, L5.12)
	ALIAS(G_L, L5.13)
	NET_C(L5.3, K5.10)
	NET_C(L5.11, K5.9)
	ALIAS(WRST_L_n, K5.8)             // clears J5 at count 3, or when the gunman is still (F&G)
	NET_C(WRST_L_n, J5.13, J5.10)
	NET_C(J5.2, K5.4)
	NET_C(J5.6, K5.5)
	ALIAS(FR0_L, K5.6)                // frame 0 (/QA&/QB)
	NET_C(J5.3, K5.1)
	NET_C(J5.6, K5.2)
	ALIAS(FR1_L, K5.3)                // frame 1 (QA&/QB)
	NET_C(J5.2, K5.12)
	NET_C(J5.5, K5.13)
	ALIAS(FR2_L, K5.11)               // frame 2 (/QA&QB). UNCERTAIN: the K5.12/13 crossings are hard to read; symmetry was followed
	NET_C(WALK_CLK, I3.4)
	NET_C(WRST_L_n, I3.5)
	ALIAS(STEP_L_n, I3.6)             // left gunman steps -> connector G7 (sound board). The schematic says "T3": it is I3
	NET_C(J6.3, L5.5)
	NET_C(J6.5, L5.4)
	ALIAS(F_R, L5.9)
	ALIAS(G_R, L5.10)
	NET_C(L5.6, L6.12)
	NET_C(L5.8, L6.13)
	ALIAS(WRST_R_n, L6.11)
	NET_C(WRST_R_n, J6.13, J6.10)
	NET_C(J6.2, L6.1)
	NET_C(J6.6, L6.2)
	ALIAS(FR0_R, L6.3)
	NET_C(J6.3, L6.4)
	NET_C(J6.6, L6.5)
	ALIAS(FR1_R, L6.6)
	NET_C(J6.2, L6.10)
	NET_C(J6.5, L6.9)
	ALIAS(FR2_R, L6.8)
	NET_C(WALK_CLK, L1.5)
	NET_C(WRST_R_n, L1.4)
	ALIAS(STEP_R, L1.6)               // right gunman steps -> connector G8
	ALIAS(CN_G7, STEP_L_n)
	ALIAS(CN_G8, STEP_R)

	// --- K6: walk frame and "hit" state of the gunman being drawn ---
	NET_C(CW_L_n, K6.1)
	NET_C(GND, K6.15)
	NET_C(FR0_L, K6.2)
	NET_C(FR0_R, K6.3)
	NET_C(FR1_L, K6.5)
	NET_C(FR1_R, K6.6)
	NET_C(FR2_L, K6.11)
	NET_C(FR2_R, K6.10)
	NET_C(HITL2, K6.14)
	NET_C(HITR2, K6.13)
	ALIAS(FR0, K6.4)
	ALIAS(FR1, K6.7)
	ALIAS(FR2, K6.9)
	ALIAS(HITSEL, K6.12)
	NET_C(FR0, L4.13)
	NET_C(FR1, L4.11)
	NET_C(FR2, L4.9)

	// --- Composite rows: row AND frame (active low) ---
	NET_C(L4.12, M4.13)
	NET_C(ROW15_n, M4.12)
	ALIAS(RF0_15_n, M4.11)            // row 15 in frame 0
	NET_C(L4.10, M4.4)
	NET_C(ROW14_n, M4.5)
	ALIAS(RF1_14_n, M4.6)             // row 14 in frame 1
	NET_C(ROW15_n, M5.10)
	NET_C(FR1, M5.9)
	ALIAS(RNF1_15_n, M5.8)            // row 15 outside frame 1
	NET_C(ROW14_n, M5.5)
	NET_C(L4.8, M5.4)
	ALIAS(RF2_14_n, M5.6)             // row 14 in frame 2
	NET_C(ROW7_n, M3.9)
	ALIAS(GUN_D, M3.10)
	ALIAS(RD_7_n, M3.8)               // row 7 with D at 0

	// --- Gun rows: row AND position (A up, B center, C down; active low) ---
	NET_C(ROW4_n, N2.9)
	ALIAS(GUN_A_n, N2.10)
	ALIAS(G1, N2.8)                   // "G(1)": gun barrel up (to the bullet logic)
	NET_C(ROW5_n, N2.12)
	NET_C(GUN_A_n, N2.13)
	NET_C(ROW6_n, N2.1)
	NET_C(GUN_A_n, N2.2)
	NET_C(ROW7_n, N2.4)
	NET_C(GUN_A_n, N2.5)
	NET_C(ROW8_n, O2.1)
	NET_C(GUN_A_n, O2.2)  // UNCERTAIN: buses A and B touch on the drawing; with O2.3 on A the up and down positions come out symmetric
	NET_C(ROW6_n, O2.13)
	ALIAS(GUN_B_n, O2.12)
	ALIAS(G2, O2.11)                  // "G(2)": gun barrel center
	NET_C(ROW7_n, O2.5)
	NET_C(GUN_B_n, O2.4)
	NET_C(ROW7_n, O2.10)
	ALIAS(GUN_C_n, O2.9)
	NET_C(ROW8_n, N3.9)
	NET_C(GUN_C_n, N3.10)
	NET_C(ROW9_n, N3.12)
	NET_C(GUN_C_n, N3.13)
	NET_C(ROW10_n, N3.1)
	NET_C(GUN_C_n, N3.2)
	NET_C(ROW11_n, N3.4)
	NET_C(GUN_C_n, N3.5)
	ALIAS(G3, N3.6)                   // "G(3)": gun barrel down

	// --- Diode matrix: columns with 15k pull-ups (R-BLOCK A and B) and one 1S2075 per pixel ---
	// One diode from column to row: the active row (0) pulls the column low. Transcribed from the diode matrix on WNR00003.
	// UNCERTAIN: which pin of each R-BLOCK goes to each column (does not change the logic)
	RES(RM_FC_E0, 15e3)
	NET_C(V5, RM_FC_E0.1)
	ALIAS(FC_E0, RM_FC_E0.2)
	DIODE(DM1, "1S2075")
	NET_C(FC_E0, DM1.A)
	NET_C(ROW7_n, DM1.K)
	DIODE(DM2, "1S2075")
	NET_C(FC_E0, DM2.A)
	NET_C(ROW8_n, DM2.K)
	DIODE(DM3, "1S2075")
	NET_C(FC_E0, DM3.A)
	NET_C(ROW9_n, DM3.K)
	DIODE(DM4, "1S2075")
	NET_C(FC_E0, DM4.A)
	NET_C(ROW10_n, DM4.K)
	RES(RM_FC_E1, 15e3)
	NET_C(V5, RM_FC_E1.1)
	ALIAS(FC_E1, RM_FC_E1.2)
	DIODE(DM5, "1S2075")
	NET_C(FC_E1, DM5.A)
	NET_C(ROW7_n, DM5.K)
	DIODE(DM6, "1S2075")
	NET_C(FC_E1, DM6.A)
	NET_C(ROW9_n, DM6.K)
	RES(RM_FC_E2, 15e3)
	NET_C(V5, RM_FC_E2.1)
	ALIAS(FC_E2, RM_FC_E2.2)
	DIODE(DM7, "1S2075")
	NET_C(FC_E2, DM7.A)
	NET_C(ROW10_n, DM7.K)
	RES(RM_FC_E3, 15e3)
	NET_C(V5, RM_FC_E3.1)
	ALIAS(FC_E3, RM_FC_E3.2)
	DIODE(DM8, "1S2075")
	NET_C(FC_E3, DM8.A)
	NET_C(RD_7_n, DM8.K)
	DIODE(DM9, "1S2075")
	NET_C(FC_E3, DM9.A)
	NET_C(RF1_14_n, DM9.K)
	RES(RM_FC_E5, 15e3)
	NET_C(V5, RM_FC_E5.1)
	ALIAS(FC_E5, RM_FC_E5.2)
	DIODE(DM10, "1S2075")
	NET_C(FC_E5, DM10.A)
	NET_C(ROW14_n, DM10.K)
	DIODE(DM11, "1S2075")
	NET_C(FC_E5, DM11.A)
	NET_C(RNF1_15_n, DM11.K)
	RES(RM_FC_E6, 15e3)
	NET_C(V5, RM_FC_E6.1)
	ALIAS(FC_E6, RM_FC_E6.2)
	RES(RM_FC_E7, 15e3)
	NET_C(V5, RM_FC_E7.1)
	ALIAS(FC_E7, RM_FC_E7.2)
	RES(RM_FC_E8, 15e3)
	NET_C(V5, RM_FC_E8.1)
	ALIAS(FC_E8, RM_FC_E8.2)
	DIODE(DM12, "1S2075")
	NET_C(FC_E8, DM12.A)
	NET_C(ROW12_n, DM12.K)
	DIODE(DM13, "1S2075")
	NET_C(FC_E8, DM13.A)
	NET_C(ROW13_n, DM13.K)
	DIODE(DM14, "1S2075")
	NET_C(FC_E8, DM14.A)
	NET_C(ROW14_n, DM14.K)
	DIODE(DM15, "1S2075")
	NET_C(FC_E8, DM15.A)
	NET_C(ROW15_n, DM15.K)
	RES(RM_FC_E10A, 15e3)
	NET_C(V5, RM_FC_E10A.1)
	ALIAS(FC_E10A, RM_FC_E10A.2)
	DIODE(DM16, "1S2075")
	NET_C(FC_E10A, DM16.A)
	NET_C(RF0_15_n, DM16.K)
	RES(RM_FC_E10B, 15e3)
	NET_C(V5, RM_FC_E10B.1)
	ALIAS(FC_E10B, RM_FC_E10B.2)
	DIODE(DM17, "1S2075")
	NET_C(FC_E10B, DM17.A)
	NET_C(ROW11_n, DM17.K)
	DIODE(DM18, "1S2075")
	NET_C(FC_E10B, DM18.A)
	NET_C(ROW12_n, DM18.K)
	DIODE(DM19, "1S2075")
	NET_C(FC_E10B, DM19.A)
	NET_C(ROW13_n, DM19.K)
	DIODE(DM20, "1S2075")
	NET_C(FC_E10B, DM20.A)
	NET_C(ROW14_n, DM20.K)
	RES(RM_FC_E12, 15e3)
	NET_C(V5, RM_FC_E12.1)
	ALIAS(FC_E12, RM_FC_E12.2)
	DIODE(DM21, "1S2075")
	NET_C(FC_E12, DM21.A)
	NET_C(RF2_14_n, DM21.K)
	RES(RM_GC_A7, 15e3)
	NET_C(V5, RM_GC_A7.1)
	ALIAS(GC_A7, RM_GC_A7.2)
	DIODE(DM22, "1S2075")
	NET_C(GC_A7, DM22.A)
	NET_C(N2.6, DM22.K)
	DIODE(DM23, "1S2075")
	NET_C(GC_A7, DM23.A)
	NET_C(O2.3, DM23.K)
	DIODE(DM24, "1S2075")
	NET_C(GC_A7, DM24.A)
	NET_C(O2.6, DM24.K)
	DIODE(DM25, "1S2075")
	NET_C(GC_A7, DM25.A)
	NET_C(O2.8, DM25.K)
	DIODE(DM26, "1S2075")
	NET_C(GC_A7, DM26.A)
	NET_C(N3.8, DM26.K)
	RES(RM_GC_B2, 15e3)
	NET_C(V5, RM_GC_B2.1)
	ALIAS(GC_B2, RM_GC_B2.2)
	DIODE(DM27, "1S2075")
	NET_C(GC_B2, DM27.A)
	NET_C(N2.6, DM27.K)
	DIODE(DM28, "1S2075")
	NET_C(GC_B2, DM28.A)
	NET_C(O2.6, DM28.K)
	DIODE(DM29, "1S2075")
	NET_C(GC_B2, DM29.A)
	NET_C(N3.8, DM29.K)
	RES(RM_GC_A4, 15e3)
	NET_C(V5, RM_GC_A4.1)
	ALIAS(GC_A4, RM_GC_A4.2)
	DIODE(DM30, "1S2075")
	NET_C(GC_A4, DM30.A)
	NET_C(N2.3, DM30.K)
	DIODE(DM31, "1S2075")
	NET_C(GC_A4, DM31.A)
	NET_C(O2.6, DM31.K)
	DIODE(DM32, "1S2075")
	NET_C(GC_A4, DM32.A)
	NET_C(N3.11, DM32.K)
	RES(RM_GC_A3, 15e3)
	NET_C(V5, RM_GC_A3.1)
	ALIAS(GC_A3, RM_GC_A3.2)
	DIODE(DM33, "1S2075")
	NET_C(GC_A3, DM33.A)
	NET_C(N2.11, DM33.K)
	DIODE(DM34, "1S2075")
	NET_C(GC_A3, DM34.A)
	NET_C(O2.11, DM34.K)
	DIODE(DM35, "1S2075")
	NET_C(GC_A3, DM35.A)
	NET_C(O2.6, DM35.K)
	DIODE(DM36, "1S2075")
	NET_C(GC_A3, DM36.A)
	NET_C(N3.3, DM36.K)
	RES(RM_GC_A1, 15e3)
	NET_C(V5, RM_GC_A1.1)
	ALIAS(GC_A1, RM_GC_A1.2)
	DIODE(DM37, "1S2075")
	NET_C(GC_A1, DM37.A)
	NET_C(G1, DM37.K)
	DIODE(DM38, "1S2075")
	NET_C(GC_A1, DM38.A)
	NET_C(G2, DM38.K)
	DIODE(DM39, "1S2075")
	NET_C(GC_A1, DM39.A)
	NET_C(G3, DM39.K)
	// 39 diodes

	// --- Columns -> 74150 M1 (2-cycle columns), with the frame and D gates ---
	NET_C(GUN_D, M4.1)
	NET_C(FC_E0, M4.2)
	NET_C(GUN_D, M5.1)
	NET_C(FC_E1, M5.2)
	NET_C(GUN_D, M3.5)
	NET_C(FC_E2, M3.4)
	NET_C(M3.6, L1.1)
	NET_C(FC_E3, L1.2)
	NET_C(FC_E8, M4.10)
	NET_C(FR2, M4.9)
	NET_C(FC_E10B, M5.13)
	NET_C(L4.8, M5.12)
	NET_C(FC_E10A, N1.5)
	NET_C(M5.11, N1.4)
	NET_C(N1.6, N1.9)
	NET_C(GC_A7, N1.10)
	NET_C(N1.6, N1.2)
	NET_C(GC_B2, N1.1)
	NET_C(FC_E12, N1.12)
	NET_C(GC_A4, N1.13)
	NET_C(M4.3, M1.8)  // E0
	NET_C(M5.3, M1.7)  // E1
	NET_C(L1.3, M1.6)  // E2
	NET_C(FC_E3, M1.5)  // E3
	NET_C(FC_E5, M1.4, M1.3)  // E4 = E5
	NET_C(FC_E6, M1.2)  // E6 (column without diodes)
	NET_C(FC_E7, M1.1)  // E7 (column without diodes)
	NET_C(M4.8, M1.23, M1.22)  // E8 = E9
	NET_C(N1.8, M1.21)  // E10
	NET_C(N1.3, M1.20)  // E11
	NET_C(N1.11, M1.19)  // E12
	NET_C(GC_A3, M1.18)  // E13
	NET_C(GC_A1, M1.17)  // E14
	NET_C(P, M1.16)  // E15: UNCERTAIN, not drawn
	NET_C(HC2, M1.15)
	NET_C(HC4, M1.14)
	NET_C(HC8, M1.13)
	NET_C(HC16, M1.11)
	NET_C(GND, M1.9)
	ALIAS(GMAN_FOOT, M1.10)
	ALIAS(GUN_n, GC_A1)               // "/GUN": gun barrel (to the bullet logic)

	// --- Gunman mix (WNR00003, bottom right) ---
	NET_C(GMAN_FOOT, K4.12)
	NET_C(GMAN_BODY, K4.11)
	ALIAS(GMAN_PIX_n, K4.13)
	NET_C(SCORECACT_n, K3.1, K3.2)
	ALIAS(SCORECACT, K3.3)            // the gunman passes behind the score and the cactus
	NET_C(GMAN_PIX_n, L3.4)
	NET_C(CW_L_n, L3.5)  // UNCERTAIN: the schematic numbers 4, 3, 2, 1; pin 3 is the 7425 strobe and the missing one is 5
	NET_C(SCORECACT, L3.2)
	NET_C(FLASH_L, L3.1)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(GMAN_L, L3.6)               // "G-MAN(L)"
	NET_C(GMAN_PIX_n, L3.10)
	NET_C(CW_R_n, L3.12)
	NET_C(SCORECACT, L3.13)
	NET_C(FLASH_R, L3.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(GMAN_R, L3.8)               // "G-MAN(R)"
	NET_C(GMAN_L, K4.3)
	NET_C(GMAN_R, K4.2)
	ALIAS(GMAN_C_n, K4.1)
	NET_C(GMAN_C_n, L4.1)
	ALIAS(GMAN_C, L4.2)
	NET_C(GMAN_L, L2.9)
	NET_C(HITL2, L2.10)  // hit: the gunman is inverted (drawn dark)
	NET_C(GMAN_R, L2.12)
	NET_C(HITR2, L2.13)
	NET_C(L2.8, L1.13)
	NET_C(COMPSYNC_R_n, L1.12)
	ALIAS(GMAN_L_OUT, L1.11)          // -> 1k to the mix
	NET_C(L2.11, L1.10)
	NET_C(COMPSYNC_R_n, L1.9)
	ALIAS(GMAN_R_OUT, L1.8)           // -> 1k to the mix

	// --- Dark parts (WNR00004): hat, black belt of the right gunman, boots and gun -> 270 ohm ---
	NET_C(ROW7_n, K2.13)  // "N8", "N9", "N10": pins 8, 9 and 10 of 74154 O5
	NET_C(ROW8_n, K2.2)
	NET_C(ROW9_n, K2.1)
	NET_C(K2.12, K2.3)
	NET_C(GMAN_R, K2.4, K2.5)  // the black belt is only on the right gunman (per the manual)
	NET_C(ROW1_n, K1.4)  // "N2"
	NET_C(ROW2_n, K1.5)  // "N3"
	NET_C(K2.6, K1.1)
	NET_C(ROW10_n, K1.2)  // "N11"
	NET_C(GMAN_C, K1.12)
	NET_C(GMAN_BODY, K1.13)
	NET_C(K1.6, K1.9, K1.10)
	NET_C(ROW10_n, J3.12, J3.13)
	NET_C(HC4, J3.9)
	NET_C(J3.11, J3.10)
	NET_C(G3, J3.1, J3.2)
	NET_C(HC8, J3.5)
	NET_C(J3.3, J3.4)
	NET_C(ROW14_n, J2.3)  // "N16"
	NET_C(ROW15_n, J2.2)  // "N17"
	NET_C(J3.8, J2.11, J2.12)
	NET_C(G1, J2.4)
	NET_C(G2, J2.1)
	NET_C(J3.6, J2.6, J2.5)
	NET_C(GMAN_C, K2.11)
	NET_C(J2.8, K2.9)
	NET_C(GMAN_FOOT, K2.10)
	NET_C(K1.8, J1.4)
	NET_C(COMPSYNC_R_n, J1.5)
	ALIAS(DARK1, J1.6)                // -> 270 ohm to the mix
	NET_C(K2.8, J1.9)
	NET_C(COMPSYNC_R_n, J1.10)
	ALIAS(DARK2, J1.8)                // -> 270 ohm to the mix
	// 0.001uF capacitors on G-MAN(L)/(R) and 330pF on K1.8/K2.8: filters, not modelled

	// =====================================================================
	// STICKS, POSITION AND WINDOWS OF THE GUNMEN (WNR00002, right half)
	// "STICK CONTROL", "H-GUNMAN POSITION (L)/(R)", "V-GUNMAN POSITION (L)/(R)"
	// Signals from other sections:
	// HITS_n  "some hit": releases the sticks and stops movement
	// RST1_n  "/RST(1)" (F12): enables the four stops of each gunman
	// RST_n   game reset: clears the counters and sets the gunmen's facing
	// Schematic readings corrected (Taito's handwriting):
	// "D13" is O13 and "D10" is O10 (D and O look alike; the board grid and the pinout only match with O)
	// "N12" is N13 (there is no N12 on the board grid; uses the two spare gates of 7432 N13)
	// =====================================================================

	TTL_74279_DIP(J12)        // right stick: LEFT, DOWN, RIGHT, UP
	TTL_74279_DIP(K12)        // left stick
	TTL_74279_DIP(J11)        // right gunman horizontal stops
	TTL_74279_DIP(K11)        // left gunman horizontal stops
	TTL_74279_DIP(L13)        // right gunman vertical stops
	TTL_74279_DIP(M12)        // left gunman vertical stops
	TTL_74107_DIP(M10)        // one pulse per frame: enables the horizontal step (one line per frame)
	TTL_7410_DIP(J8)
	TTL_7410_DIP(K9)
	TTL_7410_DIP(J10)
	TTL_7400_DIP(J9)
	TTL_7400_DIP(K10)
	TTL_7400_DIP(L10)
	TTL_7400_DIP(L11)
	TTL_7400_DIP(L12)
	TTL_7400_DIP(O13)
	TTL_7420_DIP(M13)
	TTL_7474_DIP(M11)         // synchronized start of the horizontal counters
	TTL_74161_DIP(M7)         // Right gunman H: bits 0-3
	TTL_74161_DIP(L7)         // Right gunman H: bits 4-7
	TTL_74161_DIP(M8)         // Left gunman H: bits 0-3
	TTL_74161_DIP(L8)         // Left gunman H: bits 4-7
	TTL_74107_DIP(L9)         // bit 8 of both horizontal counters
	TTL_7420_DIP(K7)
	TTL_7420_DIP(K8)
	TTL_7474_DIP(M9)          // synchronized start of the vertical counters
	TTL_7427_DIP(O7)
	TTL_7432_DIP(N13)
	TTL_74161_DIP(O8)         // Right gunman V: bits 0-3
	TTL_74161_DIP(N8)         // Right gunman V: bits 4-7
	TTL_74161_DIP(O9)         // Left gunman V: bits 0-3
	TTL_74161_DIP(N9)         // Left gunman V: bits 4-7
	TTL_7420_DIP(N10)
	TTL_7400_DIP(O10)

	NET_C(GND, J12.8, K12.8, J11.8, K11.8, L13.8, M12.8, M10.7, J8.7, K9.7, J10.7, J9.7, K10.7, L10.7, L11.7, L12.7, O13.7, M13.7, M11.7, M7.8, L7.8, M8.8, L8.8, L9.7, K7.7, K8.7, M9.7, O7.7, N13.7, O8.8, N8.8, O9.8, N9.8, N10.7, O10.7)
	NET_C(V5, J12.16, K12.16, J11.16, K11.16, L13.16, M12.16, M10.14, J8.14, K9.14, J10.14, J9.14, K10.14, L10.14, L11.14, L12.14, O13.14, M13.14, M11.14, M7.16, L7.16, M8.16, L8.16, L9.14, K7.14, K8.14, M9.14, O7.14, N13.14, O8.16, N8.16, O9.16, N9.16, N10.14, O10.14)

	// --- Sticks: switches with the common to ground, 100 ohm in series, 1k to Vcc and 0.1uF to ground
	// by contact; the 74279 debounces them. At rest contact 1 is grounded -> Q = 1;
	// with the stick pushed contact 2 goes to ground -> Q = 0. The outputs are active low.
	// /HITS goes to /S2 of LEFT and RIGHT: during a hit the horizontal stick is "released".
	// Right stick (connector G 10/12, 14/16, 18/20, 22/24)
	RES(R_PR1, 100)
	RES(R_PR2, 100)
	RES(R_PR3, 100)
	RES(R_PR4, 100)
	RES(R_PR5, 100)
	RES(R_PR6, 100)
	RES(R_PR7, 100)
	RES(R_PR8, 100)
	NET_C(CN_G10, R_PR1.1)
	ALIAS(PALR_IZQ1, R_PR1.2)
	NET_C(CN_G12, R_PR2.1)
	ALIAS(PALR_IZQ2, R_PR2.2)
	NET_C(CN_G14, R_PR3.1)
	ALIAS(PALR_DER1, R_PR3.2)
	NET_C(CN_G16, R_PR4.1)
	ALIAS(PALR_DER2, R_PR4.2)
	NET_C(CN_G18, R_PR5.1)
	ALIAS(PALR_ABJ1, R_PR5.2)
	NET_C(CN_G20, R_PR6.1)
	ALIAS(PALR_ABJ2, R_PR6.2)
	NET_C(CN_G22, R_PR7.1)
	ALIAS(PALR_ARR1, R_PR7.2)
	NET_C(CN_G24, R_PR8.1)
	ALIAS(PALR_ARR2, R_PR8.2)
	// (1k to Vcc and 0.1uF to ground on each of the eight nodes: see "Control pull-ups", after the gun selector)
	NET_C(PALR_IZQ1, J12.2)
	NET_C(HITS_n, J12.3)
	NET_C(PALR_IZQ2, J12.1)
	ALIAS(LEFT_R_n, J12.4)            // "LEFT"
	NET_C(PALR_DER1, J12.11)
	NET_C(HITS_n, J12.12)
	NET_C(PALR_DER2, J12.10)
	ALIAS(RIGHT_R_n, J12.9)           // "RIGHT"
	NET_C(PALR_ABJ1, J12.6)
	NET_C(PALR_ABJ2, J12.5)
	ALIAS(DOWN_R_n, J12.7)            // "DOWN"
	NET_C(PALR_ARR1, J12.15)
	NET_C(PALR_ARR2, J12.14)
	ALIAS(UP_R_n, J12.13)             // "UP"
	// Left stick (connector G 9/11, 13/15, 17/19, 21/23)
	RES(R_PL1, 100)
	RES(R_PL2, 100)
	RES(R_PL3, 100)
	RES(R_PL4, 100)
	RES(R_PL5, 100)
	RES(R_PL6, 100)
	RES(R_PL7, 100)
	RES(R_PL8, 100)
	NET_C(CN_G9, R_PL1.1)  // on the schematic, "P" in the pin circle: it is pin 9
	ALIAS(PALL_IZQ1, R_PL1.2)
	NET_C(CN_G11, R_PL2.1)
	ALIAS(PALL_IZQ2, R_PL2.2)
	NET_C(CN_G13, R_PL3.1)
	ALIAS(PALL_DER1, R_PL3.2)
	NET_C(CN_G15, R_PL4.1)
	ALIAS(PALL_DER2, R_PL4.2)
	NET_C(CN_G17, R_PL5.1)
	ALIAS(PALL_ABJ1, R_PL5.2)
	NET_C(CN_G19, R_PL6.1)
	ALIAS(PALL_ABJ2, R_PL6.2)
	NET_C(CN_G21, R_PL7.1)
	ALIAS(PALL_ARR1, R_PL7.2)
	NET_C(CN_G23, R_PL8.1)
	ALIAS(PALL_ARR2, R_PL8.2)
	NET_C(PALL_IZQ1, K12.2)
	NET_C(HITS_n, K12.3)
	NET_C(PALL_IZQ2, K12.1)
	ALIAS(LEFT_L_n, K12.4)
	NET_C(PALL_DER1, K12.11)
	NET_C(HITS_n, K12.12)
	NET_C(PALL_DER2, K12.10)
	ALIAS(RIGHT_L_n, K12.9)
	NET_C(PALL_ABJ1, K12.6)
	NET_C(PALL_ABJ2, K12.5)
	ALIAS(DOWN_L_n, K12.7)
	NET_C(PALL_ARR1, K12.15)
	NET_C(PALL_ARR2, K12.14)
	ALIAS(UP_L_n, K12.13)

	// --- Frame pulse (M10): cleared by /V-RESET and set to 1 by the first 1V.
	// /Q = 1 only during line 0: the horizontal step happens once per frame.
	NET_C(P, M10.1, M10.8)  // J
	NET_C(GND, M10.4, M10.11)  // K
	NET_C(V1_n, M10.12, M10.9)  // CP: "/1V"
	NET_C(VRESET_n, M10.13, M10.10)
	ALIAS(FRAME_L, M10.2)             // /Q (left)
	ALIAS(FRAME_R, M10.6)             // /Q (right)

	// --- Horizontal stops: H7 (center, H = 224-255) and H0 (H = 0-31, the right edge after wrapping).
	// Each latch is set with a direction and cleared when the drawing reaches its zone;
	// with either one at 0 there is no horizontal step. /RST(1) sets both to 1.
	// Right (L11, J11)
	NET_C(HA7_n, L11.12, L11.13)  // "H7" (0.001uF to ground: filters glitches from the H counter)
	NET_C(GMAN_R, L11.9)
	NET_C(L11.11, L11.10)
	NET_C(HA0_n, L11.1, L11.2)  // "H0" (0.001uF to ground, same as above)
	// The two 0.001uF filters
	CAP(C_HA7, 0.001e-6)
	NET_C(HA7_n, C_HA7.1)
	NET_C(GND, C_HA7.2)
	CAP(C_HA0, 0.001e-6)
	NET_C(HA0_n, C_HA0.1)
	NET_C(GND, C_HA0.2)
	NET_C(L11.3, L11.4)
	NET_C(GMAN_R, L11.5)
	NET_C(RIGHT_R_n, J11.11)
	ALIAS(RST1_n, J11.12)
	NET_C(L11.8, J11.10)
	NET_C(RST1_n, J11.2)
	NET_C(LEFT_R_n, J11.3)
	NET_C(L11.6, J11.1)
	// Left (L10, K11): drawn the same as the right one, not mirrored, and kept as drawn: the left gunman can walk past the
	// centre (photos of Taito's machine show him in the right half). UNCERTAIN. To make him stop at the centre instead:
	// K11.10 <- L10.8 and K11.1 <- L10.6.
	NET_C(HA7_n, L10.12, L10.13)  // "H7"
	NET_C(L10.11, L10.5)
	NET_C(GMAN_L, L10.4)
	NET_C(HA0_n, L10.1, L10.2)  // "H0"
	NET_C(L10.3, L10.10)
	NET_C(GMAN_L, L10.9)
	NET_C(RIGHT_L_n, K11.11)
	NET_C(RST1_n, K11.12)
	NET_C(L10.6, K11.10)
	NET_C(LEFT_L_n, K11.2)
	NET_C(RST1_n, K11.3)
	NET_C(L10.8, K11.1)

	// --- Horizontal step and facing. MV = frame pulse & both stops; PR = some direction pushed.
	// Load of the low-bit 74161: D C B A = 1 0 B A, with A = /(MV&PR) and B = MV&PR&/RIGHT.
	// Still: A = 1, B = 0 -> period 455 (same as the line). Left: 454. Right: 456.
	// Right
	NET_C(FRAME_R, J10.3)
	NET_C(J11.9, J10.4)
	NET_C(J11.4, J10.5)
	NET_C(J10.6, J9.4, J9.5)
	ALIAS(MV_R, J9.6)
	NET_C(LEFT_R_n, J9.12)
	NET_C(RIGHT_R_n, J9.13)
	ALIAS(PR_R, J9.11)
	NET_C(MV_R, J9.9)
	NET_C(PR_R, J9.10)
	NET_C(PR_R, J8.9)
	NET_C(MV_R, J8.10)
	NET_C(RIGHT_R_n, J8.11)
	NET_C(J8.8, J9.1, J9.2)
	NET_C(PR_R, L4.3)  // "4L": L4, pin 3 -> 4
	NET_C(L4.4, F_R)  // F(R) = 1: no horizontal stick input
	// E: facing (1 = left). /RST sets it to 1: the right gunman starts facing the left one.
	NET_C(RST_n, J8.5)
	NET_C(LEFT_R_n, J8.4)
	NET_C(J8.12, J8.3)
	NET_C(J8.6, E_R)
	NET_C(J8.6, J8.1)
	NET_C(RIGHT_R_n, J8.2, J8.13)
	ALIAS(E_R_n, J8.12)
	// Left
	NET_C(FRAME_L, J10.10)  // the order of the three inputs makes no difference
	NET_C(K11.4, J10.9)
	NET_C(K11.9, J10.11)
	NET_C(J10.8, K10.4, K10.5)
	ALIAS(MV_L, K10.6)
	NET_C(LEFT_L_n, K10.12)
	NET_C(RIGHT_L_n, K10.13)
	ALIAS(PR_L, K10.11)
	NET_C(MV_L, K10.9)
	NET_C(PR_L, K10.10)
	NET_C(PR_L, K9.9)
	NET_C(MV_L, K9.10)
	NET_C(RIGHT_L_n, K9.11)
	NET_C(K9.8, K10.1, K10.2)
	NET_C(PR_L, K4.8, K4.9)  // "4K": K4, pins 8,9 -> 10
	NET_C(K4.10, F_L)
	// E(L): /RST enters on the other side: the left gunman starts facing right.
	NET_C(LEFT_L_n, K9.5)
	NET_C(K9.12, K9.3, K9.4)
	NET_C(K9.6, E_L)
	NET_C(K9.6, K9.1)
	NET_C(RST_n, K9.2)
	NET_C(RIGHT_L_n, K9.13)
	ALIAS(E_L_n, K9.12)

	// --- Synchronized start: /RST clears the counters; when released they start on the edge
	// rising edge of H9 (right, H = 320) or of H3 (left, H = 128).
	NET_C(RST_n, M11.12, M11.13)
	NET_C(HA9_n, M11.11)  // "H9"
	NET_C(P, M11.10)  // /PR: on the schematic, a circle with no line (floating = 1)
	ALIAS(HCLR_R_n, M11.9)
	NET_C(RST_n, M11.2, M11.1)
	NET_C(HA3_n, M11.3)  // "H3"
	NET_C(P, M11.4)
	ALIAS(HCLR_L_n, M11.5)

	// --- Right gunman horizontal counter: 9 bits (M7, L7, L9b), on CLK. Window = counts 480-511.
	NET_C(HCLR_R_n, M7.1, L7.1, L9.10)
	NET_C(CLK, M7.2, L7.2)
	NET_C(J9.8, M7.3)  // A
	NET_C(J9.3, M7.4)  // B
	NET_C(GND, M7.5)  // C
	NET_C(P, M7.6, M7.7, M7.10)  // D, ENP, ENT
	NET_C(P, L7.3, L7.4)  // high bits load: 0011
	NET_C(GND, L7.5, L7.6)
	NET_C(P, L7.10)
	NET_C(M7.15, L7.7)
	NET_C(P, L9.8, L9.11)  // J = K = 1: toggles on every L7 wrap
	NET_C(L7.15, L9.9)
	ALIAS(H256C_R, L9.5)
	NET_C(M7.15, K7.9)
	NET_C(L7.15, K7.13)
	NET_C(H256C_R, K7.12, K7.10)  // UNCERTAIN: pin 10 seems tied to pin 12 (bracket on the drawing)
	NET_C(K7.8, M7.9, L7.9)  // /LD at count 511
	NET_C(M7.13, H2_R)  // "2H(R)"
	NET_C(M7.12, H4_R)
	NET_C(M7.11, H8_R)
	NET_C(L7.14, H16_R)
	NET_C(H256C_R, K7.1)
	NET_C(L7.11, K7.2)  // 128
	NET_C(L7.12, K7.4)  // 64
	NET_C(L7.13, K7.5)  // 32
	ALIAS(HWIN_R_n, K7.6)             // "/H-WINDOW(R)"
	NET_C(HWIN_R_n, J7.5)
	NET_C(J7.6, HWIN_R)

	// --- Left gunman horizontal counter: M8, L8, L9a
	NET_C(HCLR_L_n, M8.1, L8.1, L9.13)
	NET_C(CLK, M8.2, L8.2)
	NET_C(K10.8, M8.3)  // A
	NET_C(K10.3, M8.4)  // B
	NET_C(GND, M8.5)
	NET_C(P, M8.6, M8.7, M8.10)
	NET_C(P, L8.3, L8.4)
	NET_C(GND, L8.5, L8.6)
	NET_C(P, L8.10)
	NET_C(M8.15, L8.7)
	NET_C(P, L9.1, L9.4)
	NET_C(L8.15, L9.12)
	ALIAS(H256C_L, L9.3)
	NET_C(M8.15, K8.9)
	NET_C(L8.15, K8.13)
	NET_C(H256C_L, K8.12, K8.10)  // UNCERTAIN: pin 10 seems tied to pin 12 (bracket on the drawing)
	NET_C(K8.8, M8.9, L8.9)
	NET_C(M8.13, H2_L)
	NET_C(M8.12, H4_L)
	NET_C(M8.11, H8_L)
	NET_C(L8.14, H16_L)
	NET_C(H256C_L, K8.1)
	NET_C(L8.11, K8.2)
	NET_C(L8.12, K8.4)
	NET_C(L8.13, K8.5)
	ALIAS(HWIN_L_n, K8.6)
	NET_C(HWIN_L_n, J7.9)
	NET_C(J7.8, HWIN_L)

	// --- Vertical movement: stops at V-BL (top) and at 256V (bottom); G = 1 -> standing still.
	// Right (L12, L13, O13, M13)
	NET_C(DOWN_R_n, L12.5)
	NET_C(UP_R_n, L12.4)
	NET_C(GMAN_R, O13.1)
	NET_C(VBLANK, O13.2)  // "V-BL"
	NET_C(GMAN_R, O13.4)
	NET_C(V256, O13.5)  // "256V" (0.001uF to ground on output 6: filter)
	NET_C(DOWN_R_n, L13.2)
	NET_C(RST1_n, L13.3)
	NET_C(O13.3, L13.1)
	NET_C(UP_R_n, L13.11)
	NET_C(RST1_n, L13.12)
	NET_C(O13.6, L13.10)
	NET_C(L12.6, M13.12)
	NET_C(L13.4, M13.10)
	NET_C(L13.9, M13.9)
	NET_C(HITS_n, M13.13)
	NET_C(M13.8, G_R)
	// Left (L12, M12, O13, M13)
	NET_C(DOWN_L_n, L12.9)
	NET_C(UP_L_n, L12.10)
	NET_C(GMAN_L, O13.12)
	NET_C(VBLANK, O13.13)
	NET_C(GMAN_L, O13.9)
	NET_C(V256, O13.10)
	NET_C(DOWN_L_n, M12.2)
	NET_C(RST1_n, M12.3)
	NET_C(O13.11, M12.1)
	NET_C(UP_L_n, M12.11)
	NET_C(RST1_n, M12.12)
	NET_C(O13.8, M12.10)
	NET_C(L12.8, M13.1)
	NET_C(M12.4, M13.2)
	NET_C(M12.9, M13.4)
	NET_C(HITS_n, M13.5)
	NET_C(M13.6, G_L)

	// --- Vertical counter load through diodes (1S2075 to columns with 15k pull-ups):
	// C B A = 0 1 0 still (period 246 = visible lines), 0 0 1 down (247), 0 1 1 up (245).
	// Rows: OR(/DOWN, G) -> B and C; /G -> A and C; OR(/UP, G) -> C.
	// Right
	NET_C(DOWN_R_n, N13.10)  // "N12" on the schematic
	NET_C(G_R, N13.9)
	NET_C(G_R, N13.12)
	NET_C(UP_R_n, N13.13)
	NET_C(G_R, L12.1, L12.2)
	RES(RM_VR_A, 15e3)
	RES(RM_VR_B, 15e3)
	RES(RM_VR_C, 15e3)
	NET_C(V5, RM_VR_A.1, RM_VR_B.1, RM_VR_C.1)
	ALIAS(VR_A, RM_VR_A.2)
	ALIAS(VR_B, RM_VR_B.2)
	ALIAS(VR_C, RM_VR_C.2)
	DIODE(DM_VR1, "1S2075")
	NET_C(VR_B, DM_VR1.A)
	NET_C(N13.8, DM_VR1.K)
	DIODE(DM_VR2, "1S2075")
	NET_C(VR_C, DM_VR2.A)
	NET_C(N13.8, DM_VR2.K)
	DIODE(DM_VR3, "1S2075")
	NET_C(VR_A, DM_VR3.A)
	NET_C(L12.3, DM_VR3.K)
	DIODE(DM_VR4, "1S2075")
	NET_C(VR_C, DM_VR4.A)
	NET_C(L12.3, DM_VR4.K)
	DIODE(DM_VR5, "1S2075")
	NET_C(VR_C, DM_VR5.A)
	NET_C(N13.11, DM_VR5.K)
	// Left
	NET_C(DOWN_L_n, N13.4)
	NET_C(G_L, N13.5)
	NET_C(G_L, N13.2)
	NET_C(UP_L_n, N13.1)
	NET_C(G_L, L12.12, L12.13)  // UNCERTAIN: the schematic says "L11"; L11 is fully used, the spare gate is L12 (12,13 -> 11)
	RES(RM_VL_A, 15e3)
	RES(RM_VL_B, 15e3)
	RES(RM_VL_C, 15e3)
	NET_C(V5, RM_VL_A.1, RM_VL_B.1, RM_VL_C.1)
	ALIAS(VL_A, RM_VL_A.2)
	ALIAS(VL_B, RM_VL_B.2)
	ALIAS(VL_C, RM_VL_C.2)
	DIODE(DM_VL1, "1S2075")
	NET_C(VL_B, DM_VL1.A)
	NET_C(N13.6, DM_VL1.K)
	DIODE(DM_VL2, "1S2075")
	NET_C(VL_C, DM_VL2.A)
	NET_C(N13.6, DM_VL2.K)
	DIODE(DM_VL3, "1S2075")
	NET_C(VL_A, DM_VL3.A)
	NET_C(L12.11, DM_VL3.K)
	DIODE(DM_VL4, "1S2075")
	NET_C(VL_C, DM_VL4.A)
	NET_C(L12.11, DM_VL4.K)
	DIODE(DM_VL5, "1S2075")
	NET_C(VL_C, DM_VL5.A)
	NET_C(N13.3, DM_VL5.K)

	// --- Synchronized vertical start: at V = 80 (right) and V = 64 (left)
	NET_C(V128, L2.5)
	NET_C(V64, L2.4)
	NET_C(L2.6, J7.11)
	ALIAS(V64X128_n, J7.10)
	NET_C(V64X128_n, O7.4, O7.5)
	NET_C(V16_n, O7.3)  // "/16V"
	NET_C(V64X128_n, O7.9, O7.10)  // with 0.1uF to ground (filter, not modelled)
	NET_C(V16, O7.11)
	CAP(C_V64X128, 0.1e-6)
	NET_C(V64X128_n, C_V64X128.1)
	NET_C(GND, C_V64X128.2)
	NET_C(RST_n, M9.2, M9.1)
	NET_C(O7.6, M9.3)
	NET_C(P, M9.4)
	ALIAS(VCLR_R_n, M9.5)
	NET_C(RST_n, M9.12, M9.13)
	NET_C(O7.8, M9.11)
	NET_C(P, M9.10)
	ALIAS(VCLR_L_n, M9.9)

	// --- Right gunman vertical counter: 8 bits (O8, N8), one step per line (H-BL), visible lines only.
	// Window = counts 240-255: 16 lines, one drawing row per line.
	NET_C(VCLR_R_n, O8.1, N8.1)
	NET_C(HBLANK, O8.2, N8.2)  // "H-BL"
	NET_C(VR_A, O8.3)
	NET_C(VR_B, O8.4)
	NET_C(VR_C, O8.5)
	NET_C(P, O8.6, O8.7)
	NET_C(VBLANK_n, O8.10)  // ENT: "/V-BL"
	NET_C(GND, N8.3, N8.4, N8.5, N8.6)
	NET_C(O8.15, N8.7)
	NET_C(P, N8.10)
	NET_C(O8.15, O10.9)  // "D10" on the schematic
	NET_C(N8.15, O10.10)
	NET_C(O10.8, O8.9, N8.9)
	NET_C(O8.14, V1_R)  // "1V(R)"
	NET_C(O8.13, V2_R)
	NET_C(O8.12, V4_R)
	NET_C(O8.11, V8_R)
	NET_C(N8.14, N10.1)
	NET_C(N8.13, N10.2)
	NET_C(N8.12, N10.4)
	NET_C(N8.11, N10.5)
	ALIAS(VWIN_R_n, N10.6)
	NET_C(VWIN_R_n, O10.4, O10.5)
	NET_C(O10.6, VWIN_R)

	// --- Left gunman vertical counter: O9, N9
	NET_C(VCLR_L_n, O9.1, N9.1)
	NET_C(HBLANK, O9.2, N9.2)
	NET_C(VL_A, O9.3)
	NET_C(VL_B, O9.4)
	NET_C(VL_C, O9.5)
	NET_C(P, O9.6, O9.7)
	NET_C(VBLANK_n, O9.10)
	NET_C(GND, N9.3, N9.4, N9.5, N9.6)
	NET_C(O9.15, N9.7)
	NET_C(P, N9.10)
	NET_C(O9.15, O10.12)
	NET_C(N9.15, O10.13)
	NET_C(O10.11, O9.9, N9.9)
	NET_C(O9.14, V1_L)
	NET_C(O9.13, V2_L)
	NET_C(O9.12, V4_L)
	NET_C(O9.11, V8_L)
	NET_C(N9.14, N10.9)
	NET_C(N9.13, N10.10)
	NET_C(N9.12, N10.12)
	NET_C(N9.11, N10.13)
	ALIAS(VWIN_L_n, N10.8)
	NET_C(VWIN_L_n, O10.1, O10.2)
	NET_C(O10.3, VWIN_L)


	// =====================================================================
	// BULLET DIRECTION (WNR00004 left, "BULLET DIRECTION")
	// Triggers, gun position selector, "gun drawn", shot direction latches,
	// rock bounce (J, K), gun multiplexer to the drawing (H10), end of bullet (M) and /RST, /RST(1).
	// Signals from the bullet generation and hit logic (WNR00002):
	// BULLET_L, BULLET_R (bullet at this pixel, active high), HIT3, HIT6, HITS_n
	// =====================================================================

	TTL_74279_DIP(H12)        // triggers (4 and 2) and UP (3) and CENTER (1) latches of the left gunman
	TTL_74279_DIP(H11)        // "gun drawn" (4 left, 2 right) and UP (3) and CENTER (1) latches of the right gunman
	TTL_74121_DIP(F10)        // left trigger monostable
	TTL_74121_DIP(G10)        // right trigger monostable
	TTL_7400_DIP(F11)
	TTL_7432_DIP(G12)
	TTL_7432_DIP(G11)
	TTL_7432_DIP(G13)
	TTL_7410_DIP(I12)         // left gunman DOWN latch and "bullet in flight" H(L)
	TTL_7410_DIP(I11)         // same for the right gunman
	TTL_7400_DIP(I13)         // left bullet rock bounce
	TTL_7400_DIP(I10)         // right bullet rock bounce
	TTL_7486_DIP(I9)
	TTL_7404_DIP(H9)
	TTL_74157_DIP(H10)        // gun position of the gunman being drawn
	TTL_7420_DIP(E9)
	TTL_7408_DIP(F12)
	TTL_7427_DIP(F13)
	TTL_7410_DIP(C5)

	NET_C(GND, H12.8, H11.8, F10.7, G10.7, F11.7, G12.7, G11.7, G13.7, I12.7, I11.7, I13.7, I10.7, I9.7, H9.7, H10.8, E9.7, F12.7, F13.7, C5.7)
	NET_C(V5, H12.16, H11.16, F10.14, G10.14, F11.14, G12.14, G11.14, G13.14, I12.14, I11.14, I13.14, I10.14, I9.14, H9.14, H10.16, E9.14, F12.14, F13.14, C5.14)

	// --- Triggers: two-contact switch (like the sticks), 74279 latch and 74121 monostable.
	// At rest the /R contact is grounded (Q = 0); when pressed, the /S one (Q = 1, the edge that fires).
	RES(R_TL1, 100)
	RES(R_TL2, 100)
	RES(R_TR1, 100)
	RES(R_TR2, 100)
	NET_C(CN_G33, R_TL1.1)
	ALIAS(GATL1, R_TL1.2)
	NET_C(CN_G35, R_TL2.1)
	ALIAS(GATL2, R_TL2.2)
	NET_C(CN_G34, R_TR1.1)
	ALIAS(GATR1, R_TR1.2)
	NET_C(CN_G36, R_TR2.1)
	ALIAS(GATR2, R_TR2.2)
	// (1k to Vcc and 0.1uF to ground on each node: see "Control pull-ups"; 0.1uF to ground on each latch output: filters, not included)
	NET_C(GATL1, H12.14)
	NET_C(GATL2, H12.15)
	NET_C(GATR1, H12.5)
	NET_C(GATR2, H12.6)
	NET_C(H12.13, F10.5)  // B: fires on the rising edge
	NET_C(GON_n, F10.3, F10.4)  // A1, A2: "/G-ON" (only fires during a game)
	NET_C(H12.7, G10.5)
	NET_C(GON_n, G10.3, G10.4)
	RES(R_F10, 33e3)                  // tw = 0.69 * 33k * 0.1uF ~ 2.3 ms
	CAP(C_F10, 0.1e-6)
	NET_C(V5, R_F10.1)
	NET_C(R_F10.2, C_F10.2, F10.11)
	NET_C(C_F10.1, F10.10)
	RES(R_G10, 33e3)
	CAP(C_G10, 0.1e-6)
	NET_C(V5, R_G10.1)
	NET_C(R_G10.2, C_G10.2, G10.11)
	NET_C(C_G10.1, G10.10)

	// --- "Gun drawn": set by the first shot, cleared by /RST(1).
	// While at 0 the three gun outputs stay inactive: the gunman is not holding the gun.
	NET_C(F10.1, H11.15)  // /Q of the monostable
	NET_C(RST1_n, H11.14)
	ALIAS(DRAWN_L, H11.13)
	NET_C(G10.1, H11.6)
	NET_C(RST1_n, H11.5)
	ALIAS(DRAWN_R, H11.7)
	NET_C(DRAWN_L, H9.9)
	NET_C(DRAWN_R, H9.11)

	// --- Fire: /FIRE = /(monostable pulse & no bullet in flight)
	NET_C(F10.6, F11.1)
	NET_C(F11.6, F11.2)
	ALIAS(FIRE_L_n, F11.3)
	NET_C(H_L, F11.4, F11.5)
	NET_C(G10.6, F11.13)
	NET_C(F11.8, F11.12)
	ALIAS(FIRE_R_n, F11.11)
	NET_C(H_R, F11.9, F11.10)
	CAP(C_F11A, 0.01e-6)              // 0.01uF on F11.6 and F11.8: filters, not modelled
	NET_C(F11.6, C_F11A.1)
	NET_C(GND, C_F11A.2)
	CAP(C_F11B, 0.01e-6)
	NET_C(F11.8, C_F11B.1)
	NET_C(GND, C_F11B.2)

	// --- Gun selector: single contact to ground per position (100 ohm; 1k to Vcc and 0.1uF). Selected = 0.
	RES(R_AL1, 100)
	RES(R_AL2, 100)
	RES(R_AL3, 100)
	RES(R_AR1, 100)
	RES(R_AR2, 100)
	RES(R_AR3, 100)
	NET_C(CN_G27, R_AL1.1)
	ALIAS(ARML_ARR, R_AL1.2)
	NET_C(CN_G29, R_AL2.1)
	ALIAS(ARML_CEN, R_AL2.2)
	NET_C(CN_G31, R_AL3.1)
	ALIAS(ARML_ABJ, R_AL3.2)
	NET_C(CN_G28, R_AR1.1)
	ALIAS(ARMR_ARR, R_AR1.2)
	NET_C(CN_G30, R_AR2.1)
	ALIAS(ARMR_CEN, R_AR2.2)
	NET_C(CN_G32, R_AR3.1)
	ALIAS(ARMR_ABJ, R_AR3.2)

	// --- Control pull-ups: 1k to Vcc and 0.1uF to ground on each stick, trigger
	// and gun selector node. With the contact open the resistor holds the node at 1.
	// (The netlist logic inputs draw no current, so without them an open contact would read as 0.)
	RES(R_PU_PALL_IZQ1, 1e3)
	CAP(C_PU_PALL_IZQ1, 0.1e-6)
	NET_C(V5, R_PU_PALL_IZQ1.1)
	NET_C(PALL_IZQ1, R_PU_PALL_IZQ1.2, C_PU_PALL_IZQ1.1)
	NET_C(GND, C_PU_PALL_IZQ1.2)
	RES(R_PU_PALL_IZQ2, 1e3)
	CAP(C_PU_PALL_IZQ2, 0.1e-6)
	NET_C(V5, R_PU_PALL_IZQ2.1)
	NET_C(PALL_IZQ2, R_PU_PALL_IZQ2.2, C_PU_PALL_IZQ2.1)
	NET_C(GND, C_PU_PALL_IZQ2.2)
	RES(R_PU_PALL_DER1, 1e3)
	CAP(C_PU_PALL_DER1, 0.1e-6)
	NET_C(V5, R_PU_PALL_DER1.1)
	NET_C(PALL_DER1, R_PU_PALL_DER1.2, C_PU_PALL_DER1.1)
	NET_C(GND, C_PU_PALL_DER1.2)
	RES(R_PU_PALL_DER2, 1e3)
	CAP(C_PU_PALL_DER2, 0.1e-6)
	NET_C(V5, R_PU_PALL_DER2.1)
	NET_C(PALL_DER2, R_PU_PALL_DER2.2, C_PU_PALL_DER2.1)
	NET_C(GND, C_PU_PALL_DER2.2)
	RES(R_PU_PALL_ABJ1, 1e3)
	CAP(C_PU_PALL_ABJ1, 0.1e-6)
	NET_C(V5, R_PU_PALL_ABJ1.1)
	NET_C(PALL_ABJ1, R_PU_PALL_ABJ1.2, C_PU_PALL_ABJ1.1)
	NET_C(GND, C_PU_PALL_ABJ1.2)
	RES(R_PU_PALL_ABJ2, 1e3)
	CAP(C_PU_PALL_ABJ2, 0.1e-6)
	NET_C(V5, R_PU_PALL_ABJ2.1)
	NET_C(PALL_ABJ2, R_PU_PALL_ABJ2.2, C_PU_PALL_ABJ2.1)
	NET_C(GND, C_PU_PALL_ABJ2.2)
	RES(R_PU_PALL_ARR1, 1e3)
	CAP(C_PU_PALL_ARR1, 0.1e-6)
	NET_C(V5, R_PU_PALL_ARR1.1)
	NET_C(PALL_ARR1, R_PU_PALL_ARR1.2, C_PU_PALL_ARR1.1)
	NET_C(GND, C_PU_PALL_ARR1.2)
	RES(R_PU_PALL_ARR2, 1e3)
	CAP(C_PU_PALL_ARR2, 0.1e-6)
	NET_C(V5, R_PU_PALL_ARR2.1)
	NET_C(PALL_ARR2, R_PU_PALL_ARR2.2, C_PU_PALL_ARR2.1)
	NET_C(GND, C_PU_PALL_ARR2.2)
	RES(R_PU_PALR_IZQ1, 1e3)
	CAP(C_PU_PALR_IZQ1, 0.1e-6)
	NET_C(V5, R_PU_PALR_IZQ1.1)
	NET_C(PALR_IZQ1, R_PU_PALR_IZQ1.2, C_PU_PALR_IZQ1.1)
	NET_C(GND, C_PU_PALR_IZQ1.2)
	RES(R_PU_PALR_IZQ2, 1e3)
	CAP(C_PU_PALR_IZQ2, 0.1e-6)
	NET_C(V5, R_PU_PALR_IZQ2.1)
	NET_C(PALR_IZQ2, R_PU_PALR_IZQ2.2, C_PU_PALR_IZQ2.1)
	NET_C(GND, C_PU_PALR_IZQ2.2)
	RES(R_PU_PALR_DER1, 1e3)
	CAP(C_PU_PALR_DER1, 0.1e-6)
	NET_C(V5, R_PU_PALR_DER1.1)
	NET_C(PALR_DER1, R_PU_PALR_DER1.2, C_PU_PALR_DER1.1)
	NET_C(GND, C_PU_PALR_DER1.2)
	RES(R_PU_PALR_DER2, 1e3)
	CAP(C_PU_PALR_DER2, 0.1e-6)
	NET_C(V5, R_PU_PALR_DER2.1)
	NET_C(PALR_DER2, R_PU_PALR_DER2.2, C_PU_PALR_DER2.1)
	NET_C(GND, C_PU_PALR_DER2.2)
	RES(R_PU_PALR_ABJ1, 1e3)
	CAP(C_PU_PALR_ABJ1, 0.1e-6)
	NET_C(V5, R_PU_PALR_ABJ1.1)
	NET_C(PALR_ABJ1, R_PU_PALR_ABJ1.2, C_PU_PALR_ABJ1.1)
	NET_C(GND, C_PU_PALR_ABJ1.2)
	RES(R_PU_PALR_ABJ2, 1e3)
	CAP(C_PU_PALR_ABJ2, 0.1e-6)
	NET_C(V5, R_PU_PALR_ABJ2.1)
	NET_C(PALR_ABJ2, R_PU_PALR_ABJ2.2, C_PU_PALR_ABJ2.1)
	NET_C(GND, C_PU_PALR_ABJ2.2)
	RES(R_PU_PALR_ARR1, 1e3)
	CAP(C_PU_PALR_ARR1, 0.1e-6)
	NET_C(V5, R_PU_PALR_ARR1.1)
	NET_C(PALR_ARR1, R_PU_PALR_ARR1.2, C_PU_PALR_ARR1.1)
	NET_C(GND, C_PU_PALR_ARR1.2)
	RES(R_PU_PALR_ARR2, 1e3)
	CAP(C_PU_PALR_ARR2, 0.1e-6)
	NET_C(V5, R_PU_PALR_ARR2.1)
	NET_C(PALR_ARR2, R_PU_PALR_ARR2.2, C_PU_PALR_ARR2.1)
	NET_C(GND, C_PU_PALR_ARR2.2)
	RES(R_PU_GATL1, 1e3)
	CAP(C_PU_GATL1, 0.1e-6)
	NET_C(V5, R_PU_GATL1.1)
	NET_C(GATL1, R_PU_GATL1.2, C_PU_GATL1.1)
	NET_C(GND, C_PU_GATL1.2)
	RES(R_PU_GATL2, 1e3)
	CAP(C_PU_GATL2, 0.1e-6)
	NET_C(V5, R_PU_GATL2.1)
	NET_C(GATL2, R_PU_GATL2.2, C_PU_GATL2.1)
	NET_C(GND, C_PU_GATL2.2)
	RES(R_PU_GATR1, 1e3)
	CAP(C_PU_GATR1, 0.1e-6)
	NET_C(V5, R_PU_GATR1.1)
	NET_C(GATR1, R_PU_GATR1.2, C_PU_GATR1.1)
	NET_C(GND, C_PU_GATR1.2)
	RES(R_PU_GATR2, 1e3)
	CAP(C_PU_GATR2, 0.1e-6)
	NET_C(V5, R_PU_GATR2.1)
	NET_C(GATR2, R_PU_GATR2.2, C_PU_GATR2.1)
	NET_C(GND, C_PU_GATR2.2)
	RES(R_PU_ARML_ARR, 1e3)
	CAP(C_PU_ARML_ARR, 0.1e-6)
	NET_C(V5, R_PU_ARML_ARR.1)
	NET_C(ARML_ARR, R_PU_ARML_ARR.2, C_PU_ARML_ARR.1)
	NET_C(GND, C_PU_ARML_ARR.2)
	RES(R_PU_ARML_CEN, 1e3)
	CAP(C_PU_ARML_CEN, 0.1e-6)
	NET_C(V5, R_PU_ARML_CEN.1)
	NET_C(ARML_CEN, R_PU_ARML_CEN.2, C_PU_ARML_CEN.1)
	NET_C(GND, C_PU_ARML_CEN.2)
	RES(R_PU_ARML_ABJ, 1e3)
	CAP(C_PU_ARML_ABJ, 0.1e-6)
	NET_C(V5, R_PU_ARML_ABJ.1)
	NET_C(ARML_ABJ, R_PU_ARML_ABJ.2, C_PU_ARML_ABJ.1)
	NET_C(GND, C_PU_ARML_ABJ.2)
	RES(R_PU_ARMR_ARR, 1e3)
	CAP(C_PU_ARMR_ARR, 0.1e-6)
	NET_C(V5, R_PU_ARMR_ARR.1)
	NET_C(ARMR_ARR, R_PU_ARMR_ARR.2, C_PU_ARMR_ARR.1)
	NET_C(GND, C_PU_ARMR_ARR.2)
	RES(R_PU_ARMR_CEN, 1e3)
	CAP(C_PU_ARMR_CEN, 0.1e-6)
	NET_C(V5, R_PU_ARMR_CEN.1)
	NET_C(ARMR_CEN, R_PU_ARMR_CEN.2, C_PU_ARMR_CEN.1)
	NET_C(GND, C_PU_ARMR_CEN.2)
	RES(R_PU_ARMR_ABJ, 1e3)
	CAP(C_PU_ARMR_ABJ, 0.1e-6)
	NET_C(V5, R_PU_ARMR_ABJ.1)
	NET_C(ARMR_ABJ, R_PU_ARMR_ABJ.2, C_PU_ARMR_ABJ.1)
	NET_C(GND, C_PU_ARMR_ABJ.2)

	// --- Shot direction latches: all three at 1 when idle; on firing, the one for the
	// selected position. /M (end of bullet) and /RST(1) return them to 1. H = NAND of the three: "bullet in flight".
	// Left
	NET_C(ARML_ARR, G12.9)  // on the schematic, "P" on pin 9
	NET_C(FIRE_L_n, G12.10)
	NET_C(G12.8, H12.10)
	NET_C(RST1_n, H12.11)
	NET_C(M_L, H12.12)
	ALIAS(UPQ_L, H12.9)
	NET_C(FIRE_L_n, G12.12)
	NET_C(ARML_CEN, G12.13)
	NET_C(G12.11, H12.1)
	NET_C(RST1_n, H12.2)
	NET_C(M_L, H12.3)
	ALIAS(CTRQ_L, H12.4)
	NET_C(FIRE_L_n, G13.13)
	NET_C(ARML_ABJ, G13.12)
	NET_C(G13.11, I12.1, I12.2)
	NET_C(I12.8, I12.13)
	NET_C(I12.12, I12.11)
	NET_C(RST1_n, I12.9)
	NET_C(M_L, I12.10)
	ALIAS(DNQ_L, I12.8)
	NET_C(UPQ_L, I12.5)
	NET_C(CTRQ_L, I12.4)
	NET_C(DNQ_L, I12.3)
	ALIAS(H_L, I12.6)                 // "H(L)": to the bullet generator
	// Right
	NET_C(ARMR_ARR, G11.9)
	NET_C(FIRE_R_n, G11.10)
	NET_C(G11.8, H11.10)
	NET_C(RST1_n, H11.11)
	NET_C(M_R, H11.12)
	ALIAS(UPQ_R, H11.9)
	NET_C(FIRE_R_n, G11.12)
	NET_C(ARMR_CEN, G11.13)
	NET_C(G11.11, H11.1)
	NET_C(RST1_n, H11.2)
	NET_C(M_R, H11.3)
	ALIAS(CTRQ_R, H11.4)
	NET_C(FIRE_R_n, G13.9)
	NET_C(ARMR_ABJ, G13.10)
	NET_C(G13.8, I11.1, I11.2)
	NET_C(I11.8, I11.13)
	NET_C(I11.12, I11.11)
	NET_C(RST1_n, I11.9)
	NET_C(M_R, I11.10)
	ALIAS(DNQ_R, I11.8)
	NET_C(UPQ_R, I11.5)
	NET_C(CTRQ_R, I11.4)
	NET_C(DNQ_R, I11.3)
	ALIAS(H_R, I11.6)

	// --- Gun position for drawing: OR(not selected, not drawn), active low.
	NET_C(ARML_ARR, G12.5)
	NET_C(H9.8, G12.4)
	NET_C(ARML_CEN, G12.1)
	NET_C(H9.8, G12.2)
	NET_C(ARML_ABJ, G13.2)
	NET_C(H9.8, G13.1)
	NET_C(ARMR_ARR, G11.5)
	NET_C(H9.10, G11.4)
	NET_C(ARMR_CEN, G11.1)
	NET_C(H9.10, G11.2)
	NET_C(ARMR_ABJ, G13.5)
	NET_C(H9.10, G13.4)
	NET_C(G12.6, H10.2)  // 1A
	NET_C(G12.3, H10.5)  // 2A
	NET_C(G13.3, H10.11)  // 3A
	NET_C(DRAWN_L, H10.14)  // 4A
	NET_C(G11.6, H10.3)  // 1B (UNCERTAIN: the order of the four B lines was taken by symmetry with the A lines)
	NET_C(G11.3, H10.6)  // 2B
	NET_C(G13.6, H10.10)  // 3B
	NET_C(DRAWN_R, H10.13)  // 4B
	NET_C(CW_L_n, H10.1)  // S: "COMP WINDOW(L)"; 0 = left
	NET_C(GND, H10.15)  // G
	NET_C(H10.4, GUN_A_n)  // "A": up
	NET_C(H10.7, GUN_B_n)  // "B": center
	NET_C(H10.9, GUN_C_n)  // "C": down
	NET_C(H10.12, GUN_D)  // "D": gun already drawn

	// --- Rock bounce: latch set by ROCKS&BULLET, released only on center shots.
	// K = bounce XOR CTRQ, /J = /bounce XOR UPQ (vertical bullet direction).
	NET_C(ROCKS, I13.4)
	NET_C(BULLET_L, I13.5)
	NET_C(I13.6, I13.9)
	NET_C(I13.11, I13.10)
	NET_C(I13.8, I13.13)
	NET_C(CTRQ_L, I13.1, I13.2)
	NET_C(I13.3, I13.12)
	NET_C(I13.8, I9.1)
	NET_C(CTRQ_L, I9.2)
	ALIAS(K_L, I9.3)
	NET_C(I13.11, I9.12)
	NET_C(UPQ_L, I9.13)
	ALIAS(J_L_n, I9.11)
	NET_C(K_L, H9.13)
	ALIAS(K_L_n, H9.12)
	NET_C(J_L_n, H9.3)
	ALIAS(J_L, H9.4)
	NET_C(ROCKS, I10.4)
	NET_C(BULLET_R, I10.5)
	NET_C(I10.6, I10.9)
	NET_C(I10.11, I10.10)
	NET_C(I10.8, I10.13)
	NET_C(CTRQ_R, I10.1, I10.2)
	NET_C(I10.3, I10.12)
	NET_C(I10.8, I9.5)
	NET_C(CTRQ_R, I9.4)
	ALIAS(K_R, I9.6)
	NET_C(I10.11, I9.9)
	NET_C(UPQ_R, I9.10)
	ALIAS(J_R_n, I9.8)
	NET_C(K_R, H9.5)
	ALIAS(K_R_n, H9.6)
	NET_C(J_R_n, H9.1)
	ALIAS(J_R, H9.2)

	// --- End of bullet: E9 = bullet in blanking, behind a cactus, in a hit, or at the bottom (256V).
	// /M = /(E9 & BULLET) & /G-ON PULSE: returns the latches to 1 (also at game start).
	NET_C(HBLANK_n, E9.1)  // "/H-BL"
	NET_C(CACTUS_n, E9.5)
	NET_C(HITS_n, E9.4)
	NET_C(V256_n, E9.2)
	ALIAS(BEND, E9.6)
	NET_C(BEND, E10.13)
	NET_C(BULLET_L, E10.12)
	NET_C(BEND, E10.1)  // the order of the two inputs makes no difference
	NET_C(BULLET_R, E10.2)
	NET_C(E10.11, F12.13)
	NET_C(GONP_n, F12.12)
	ALIAS(M_L, F12.11)
	NET_C(E10.3, F12.1)
	NET_C(GONP_n, F12.2)
	ALIAS(M_R, F12.3)

	// --- /RST(1) = /(/G-ON + gunmen touching + HIT3); /RST = /RST(1) & /G-ON PULSE
	NET_C(GMAN_L, D8.9)
	NET_C(GMAN_R, D8.10)
	ALIAS(GMAN_TOUCH, D8.8)
	NET_C(GON_n, F13.1)  // "/G-ON"
	NET_C(GMAN_TOUCH, F13.13)
	NET_C(HIT3, F13.2)
	ALIAS(RST1_SRC, F13.12)
	NET_C(RST1_SRC, F12.9, F12.10)
	NET_C(F12.8, RST1_n)  // "/RST(1)"
	NET_C(RST1_SRC, F12.4)
	NET_C(GONP_n, F12.5)
	NET_C(F12.6, RST_n)  // "/RST"

	// --- Connector outputs: pin 37 = some shot (no hit); pin 40 = HIT6 & /(gunmen touching)
	NET_C(FIRE_L_n, E10.9)
	NET_C(FIRE_R_n, E10.10)
	NET_C(E10.8, J1.1)
	NET_C(HITS_n, J1.2)
	ALIAS(CN_G37, J1.3)               // an earlier reading of connector G took this as an input: it is an output
	NET_C(GMAN_TOUCH, C5.1, C5.2, C5.13)
	NET_C(C5.12, D8.12)
	NET_C(HIT6, D8.13)
	ALIAS(CN_G40, D8.11)


	// =====================================================================
	// BULLET GENERATION AND HITS (WNR00002: "BULLET GENERATION (R)/(L)" and "HIT")
	// Each bullet has a 9-bit horizontal counter (like the gunman: period 456 - 2B - A, but
	// sliding during the first 4 lines of each frame) and an 8-bit vertical one that counts lines
	// visible (period 257 - L, L = 4-bit load). The bullet is 2 pixels x 1 line.
	// =====================================================================

	TTL_7400_DIP(I8)
	TTL_7420_DIP(I5)
	TTL_7474_DIP(G9)          // right vertical bounce: ROCKS sampling and divide by 2
	TTL_7474_DIP(H8)          // same for the left gunman
	TTL_7486_DIP(G8)
	TTL_74161_DIP(G7)         // Right bullet V, bits 0-3
	TTL_74161_DIP(G6)         // Right bullet V, bits 4-7
	TTL_74161_DIP(F7)         // Left bullet V, bits 0-3
	TTL_74161_DIP(F6)         // Left bullet V, bits 4-7
	TTL_7425_DIP(H6)
	TTL_7400_DIP(F5)
	TTL_7474_DIP(I7)          // start of each bullet at the gun barrel
	TTL_74161_DIP(D6)         // Right bullet H, bits 0-3
	TTL_74161_DIP(D5)         // Right bullet H, bits 4-7
	TTL_74161_DIP(E7)         // Left bullet H, bits 0-3
	TTL_74161_DIP(D7)         // Left bullet H, bits 4-7
	TTL_74107_DIP(C6)         // bit 8 of both H counters
	TTL_7425_DIP(E5)
	TTL_7425_DIP(E6)
	TTL_7400_DIP(E4)
	TTL_7425_DIP(F4)
	TTL_7474_DIP(F8)          // horizontal direction of each bullet (the shooter's /E when firing)
	TTL_74107_DIP(F9)         // slide only on lines 0-3 of each frame
	TTL_7402_DIP(E8)
	TTL_74121_DIP(H2)         // hit on the left gunman (right bullet on G-MAN(L)): 0.75 s
	TTL_74121_DIP(H1)         // the left gunman lying down: 1.07 s
	TTL_74121_DIP(I2)         // hit on the right gunman
	TTL_74121_DIP(I1)         // the right gunman lying down
	TTL_7402_DIP(H3)
	TTL_7400_DIP(G1)

	NET_C(GND, I8.7, I5.7, G9.7, H8.7, G8.7, G7.8, G6.8, F7.8, F6.8, H6.7, F5.7, I7.7, D6.8, D5.8, E7.8, D7.8, C6.7, E5.7, E6.7, E4.7, F4.7, F8.7, F9.7, E8.7, H2.7, H1.7, I2.7, I1.7, H3.7, G1.7)
	NET_C(V5, I8.14, I5.14, G9.14, H8.14, G8.14, G7.16, G6.16, F7.16, F6.16, H6.14, F5.14, I7.14, D6.16, D5.16, E7.16, D7.16, C6.14, E5.14, E6.14, E4.14, F4.14, F8.14, F9.14, E8.14, H2.14, H1.14, I2.14, I1.14, H3.14, G1.14)

	// --- Gun barrel: drawing column 28 (16HC&8HC&4HC&/2HC) and barrel row (/GUN)
	NET_C(HC2, I8.1, I8.2)  // "2HC"
	NET_C(I8.3, I5.9)
	NET_C(HC4, I5.10)
	NET_C(HC8, I5.12)
	NET_C(HC16, I5.13)
	ALIAS(GUNCOL_n, I5.8)
	NET_C(GUN_n, I6.4)  // right
	NET_C(GUNCOL_n, I6.5)
	NET_C(CW_R_n, I6.3)
	ALIAS(GUNTIP_R, I6.6)             // 0.1uF to ground on the output (UNCERTAIN: value; with 0.1uF the 2-pixel pulse would not reach the threshold; not modelled)
	NET_C(GUN_n, I6.11)  // left
	NET_C(GUNCOL_n, I6.10)
	NET_C(CW_L_n, I6.9)
	ALIAS(GUNTIP_L, I6.8)

	// --- Start: while no bullet is in flight (H = 0) I7 is held cleared and the counters at zero;
	// with the bullet in flight, the first pass over the gun barrel sets Q = 1 and the counters start there.
	NET_C(H_R, I7.2, I7.1)
	NET_C(GUNTIP_R, I7.3)
	NET_C(P, I7.4)
	ALIAS(BSTART_R, I7.5)
	NET_C(H_L, I7.12, I7.13)
	NET_C(GUNTIP_L, I7.11)
	NET_C(P, I7.10)
	ALIAS(BSTART_L, I7.9)

	// --- Rock bounce (vertical): G9/H8 sample ROCKS at the start of each bullet pixel;
	// on entering a rock the second flip-flop toggles: reverses the vertical direction.
	NET_C(P, I8.12)  // UNCERTAIN: the schematic says "PV" (P = pull-up?); with 1V it would toggle every frame
	NET_C(ROCKS, I8.13)
	ALIAS(ROCKBUL_n, I8.11)
	NET_C(ROCKBUL_n, G9.12)
	NET_C(BULLET_R, G9.11)
	NET_C(P, G9.10, G9.13)
	NET_C(G9.6, G9.2)
	NET_C(G9.8, G9.3)
	NET_C(P, G9.4)
	NET_C(M_R, G9.1)
	ALIAS(VFLIP_R, G9.5)
	NET_C(ROCKBUL_n, H8.12)
	NET_C(BULLET_L, H8.11)
	NET_C(P, H8.10, H8.13)
	NET_C(H8.6, H8.2)
	NET_C(H8.8, H8.3)
	NET_C(P, H8.4)
	NET_C(M_L, H8.1)
	ALIAS(VFLIP_L, H8.5)

	// --- Vertical counter load: D C B A = 1, /J XOR VFLIP, /(K&J) XOR VFLIP, /K
	// L = 11 (1011) straight: period 246 = still; L = 8: down 3 lines/frame; L = 14: up 3 lines/frame.
	NET_C(K_R, I8.9)
	NET_C(J_R, I8.10)
	NET_C(J_R_n, G8.1)
	NET_C(VFLIP_R, G8.2)
	NET_C(VFLIP_R, G8.4)
	NET_C(I8.8, G8.5)
	NET_C(J_L, I8.4)
	NET_C(K_L, I8.5)
	NET_C(I8.6, G8.9)
	NET_C(VFLIP_L, G8.10)
	NET_C(J_L_n, G8.13)
	NET_C(VFLIP_L, G8.12)

	// --- Right bullet vertical counter (G7, G6): counts H-BL on visible lines
	NET_C(BSTART_R, G7.1, G6.1)
	NET_C(HBLANK, G7.2, G6.2)  // "H-BL"
	NET_C(K_R_n, G7.3)  // A: "/K(R)"
	NET_C(G8.6, G7.4)  // B
	NET_C(G8.3, G7.5)  // C
	NET_C(P, G7.6, G7.7)  // D, ENP
	NET_C(VBLANK_n, G7.10)  // ENT: "/V-BL"
	NET_C(P, G6.3, G6.4, G6.5, G6.6, G6.10)
	NET_C(G7.15, G6.7)
	NET_C(G7.11, H7.9)  // H7.8 = low count 0 or 1
	NET_C(G7.12, H7.10)
	NET_C(G7.13, H7.11)
	NET_C(G6.14, H6.1)  // H6.6 = high count 0
	NET_C(G6.13, H6.2)
	NET_C(G6.12, H6.4)
	NET_C(G6.11, H6.5)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(H6.6, F5.4)
	NET_C(H7.8, F5.5)
	ALIAS(BVWIN_R_n, F5.6)            // vertical window (counts 0-1)
	NET_C(H7.8, F5.1)
	NET_C(G6.15, F5.2)
	NET_C(F5.3, G7.9, G6.9)  // /LD at count 240
	// --- Left bullet vertical counter (F7, F6)
	NET_C(BSTART_L, F7.1, F6.1)
	NET_C(HBLANK, F7.2, F6.2)
	NET_C(K_L_n, F7.3)
	NET_C(G8.8, F7.4)
	NET_C(G8.11, F7.5)
	NET_C(P, F7.6, F7.7)
	NET_C(VBLANK_n, F7.10)
	NET_C(P, F6.3, F6.4, F6.5, F6.6, F6.10)
	NET_C(F7.15, F6.7)
	NET_C(F7.13, H7.3)
	NET_C(F7.12, H7.4)
	NET_C(F7.11, H7.5)
	NET_C(F6.14, H6.13)
	NET_C(F6.13, H6.12)
	NET_C(F6.12, H6.10)
	NET_C(F6.11, H6.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(H6.8, F5.9)
	NET_C(H7.6, F5.10)
	ALIAS(BVWIN_L_n, F5.8)
	NET_C(H7.6, F5.13)
	NET_C(F6.15, F5.12)
	NET_C(F5.11, F7.9, F6.9)

	// --- Horizontal direction and slide: F8 stores the shooter's /E when the bullet starts;
	// F9 is cleared by /V-RESET and set by 4V: the bullet slides during lines 0-3 (4 px per frame).
	// Load of the low bits of the H counter: D C B A = 1 0 B A, A = F9.Q, B = /(F9.Q + F8.Q) = E while moving.
	NET_C(E_R_n, F8.2)  // "/E(R)"
	NET_C(BSTART_R, F8.3)
	NET_C(P, F8.4, F8.1)
	NET_C(E_L_n, F8.12)
	NET_C(BSTART_L, F8.11)
	NET_C(P, F8.10, F8.13)
	NET_C(P, F9.1)  // J
	NET_C(GND, F9.4)  // K
	NET_C(V4_n, F9.12)  // "/4V"
	NET_C(VRESET_n, F9.13)  // "/V-Reset"
	NET_C(P, F9.8)
	NET_C(GND, F9.11)
	NET_C(V4_n, F9.9)
	NET_C(VRESET_n, F9.10)
	NET_C(F9.3, E8.12)
	NET_C(F8.5, E8.11)
	NET_C(F9.5, E8.9)
	NET_C(F8.9, E8.8)

	// --- Right bullet horizontal counter: D6, D5 and C6 (bit 8), on CLK. Loads 0011 1 0 B A at count 255;
	// window at counts 0-1 (2 pixels).
	NET_C(BSTART_R, D6.1, D5.1, C6.13)
	NET_C(CLK, D6.2, D5.2)
	NET_C(F9.3, D6.3)  // A
	NET_C(E8.13, D6.4)  // B
	NET_C(GND, D6.5)  // C
	NET_C(P, D6.6, D6.7, D6.10)  // D, ENP, ENT
	NET_C(P, D5.3, D5.4)
	NET_C(GND, D5.5, D5.6)
	NET_C(P, D5.10)
	NET_C(D6.15, D5.7)
	NET_C(P, C6.1, C6.4)  // J = K = 1
	NET_C(D5.15, C6.12)
	NET_C(D6.15, C5.3)  // UNCERTAIN: input 3 is taken from the CRY of D6 (the lines cross)
	NET_C(D5.15, C5.5)
	NET_C(C6.2, C5.4)  // /Q of bit 8: loads only at count 255
	NET_C(C5.6, D6.9, D5.9)
	NET_C(C6.3, E5.13)
	NET_C(D5.13, E5.12)
	NET_C(D5.12, E5.10)
	NET_C(D5.11, E5.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(D5.14, E5.1)  // the schematic numbers 2, 3, 4, 1: pin 3 is the strobe (as in L3)
	NET_C(D6.13, E5.2)
	NET_C(D6.12, E5.4)
	NET_C(D6.11, E5.5)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(E5.8, E4.1)
	NET_C(E5.6, E4.2)
	ALIAS(BHWIN_R_n, E4.3)
	// --- Left bullet horizontal counter: E7, D7 and C6 (second flip-flop)
	NET_C(BSTART_L, E7.1, D7.1, C6.10)
	NET_C(CLK, E7.2, D7.2)
	NET_C(F9.5, E7.3)
	NET_C(E8.10, E7.4)
	NET_C(GND, E7.5)
	NET_C(P, E7.6, E7.7, E7.10)
	NET_C(P, D7.3, D7.4)
	NET_C(GND, D7.5, D7.6)
	NET_C(P, D7.10)
	NET_C(E7.15, D7.7)
	NET_C(P, C6.8, C6.11)
	NET_C(D7.15, C6.9)
	NET_C(E7.15, C5.9)  // UNCERTAIN: same as C5.3
	NET_C(D7.15, C5.11)
	NET_C(C6.6, C5.10)
	NET_C(C5.8, E7.9, D7.9)
	NET_C(C6.5, E6.13)
	NET_C(D7.13, E6.12)
	NET_C(D7.12, E6.10)
	NET_C(D7.11, E6.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(D7.14, E6.1)
	NET_C(E7.13, E6.2)
	NET_C(E7.12, E6.4)
	NET_C(E7.11, E6.5)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	NET_C(E6.8, E4.13)
	NET_C(E6.6, E4.12)
	ALIAS(BHWIN_L_n, E4.11)

	// --- The bullet: NOR(/V window, odd V count, /H window, not started) -> 2 pixels x 1 line
	NET_C(BVWIN_R_n, F4.5)
	NET_C(G7.14, F4.4)  // QA of the V counter: even counts only
	NET_C(BHWIN_R_n, F4.2)  // the schematic says "3"; pin 3 is the strobe (as in E5 and L3)
	NET_C(I7.6, F4.1)  // /Q of I7: not started yet
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(BULLET_R, F4.6)             // "BULLET(R)"
	NET_C(BULLET_R, E4.9, E4.10)
	ALIAS(BULLET_R_n, E4.8)           // "/BULLET(R)"
	NET_C(BVWIN_L_n, F4.13)
	NET_C(F7.14, F4.10)
	NET_C(BHWIN_L_n, F4.12)
	NET_C(I7.8, F4.9)
	// 7425 X input(s) tied to P on the board; not modelled by the netlist library
	ALIAS(BULLET_L, F4.8)
	NET_C(BULLET_L, E4.4, E4.5)
	ALIAS(BULLET_L_n, E4.6)

	// =====================================================================
	// HIT: right bullet on the left gunman -> H2 (0.75 s: flash, score, everything frozen) -> H1 (1.07 s: lying down).
	// When it ends, a short HIT3 pulse (330 ohm * 0.1uF) gives /RST(1) and /RST and changes the rocks and cactus.
	// =====================================================================
	NET_C(BULLET_R_n, H2.3, H2.4)  // A1, A2: "/BULLET(R)"
	NET_C(GMAN_L, H2.5)  // B: "G-MAN(L)"
	RES(R_H2, 33e3)
	CAP(C_H2, 33e-6)                  // "33uF 25V"
	NET_C(V5, R_H2.1)
	NET_C(R_H2.2, C_H2.2, H2.11)
	NET_C(C_H2.1, H2.10)
	ALIAS(HITL1, H2.6)                // to the right player's score (B13)
	NET_C(GND, H1.3, H1.4)
	NET_C(H2.1, H1.5)  // B: fires when H2 ends
	RES(R_H1, 33e3)
	CAP(C_H1, 47e-6)                  // "47uF 25V"
	NET_C(V5, R_H1.1)
	NET_C(R_H1.2, C_H1.2, H1.11)
	NET_C(C_H1.1, H1.10)
	ALIAS(HITL2, H1.6)                // the left gunman lying down
	NET_C(BULLET_L_n, I2.3, I2.4)
	NET_C(GMAN_R, I2.5)
	RES(R_I2, 33e3)
	CAP(C_I2, 33e-6)
	NET_C(V5, R_I2.1)
	NET_C(R_I2.2, C_I2.2, I2.11)
	NET_C(C_I2.1, I2.10)
	ALIAS(HITR1, I2.6)                // to the left player's score (B10)
	NET_C(GND, I1.3, I1.4)
	NET_C(I2.1, I1.5)
	RES(R_I1, 33e3)
	CAP(C_I1, 47e-6)
	NET_C(V5, R_I1.1)
	NET_C(R_I1.2, C_I1.2, I1.11)
	NET_C(C_I1.1, I1.10)
	ALIAS(HITR2, I1.6)
	// Flash: I4 (second flip-flop) toggles every frame (/256V); FLASH = /(I4.Q + /Q of the first monostable)
	NET_C(P, I4.8, I4.11, I4.10)
	NET_C(V256_n, I4.9)  // "/256V"
	ALIAS(FLASHCLK, I4.5)
	NET_C(FLASHCLK, H3.6)
	NET_C(H2.1, H3.5)
	ALIAS(FLASH_L, H3.4)
	NET_C(FLASHCLK, H3.9)
	NET_C(I2.1, H3.8)
	ALIAS(FLASH_R, H3.10)
	// "Some hit" signals
	NET_C(HITL1, H3.2)
	NET_C(HITR1, H3.3)
	ALIAS(HIT4, H3.1)                 // no hit in progress (first monostable)
	NET_C(H1.1, G1.1)
	NET_C(I1.1, G1.2)
	ALIAS(HIT2X, G1.3)                // someone lying down
	NET_C(HIT2X, G1.12, G1.13)
	ALIAS(HIT6, G1.11)                // nobody lying down (also to connector pin 40)
	RES(R_HIT3, 330)
	CAP(C_HIT3, 0.1e-6)
	NET_C(HIT6, R_HIT3.1)
	NET_C(R_HIT3.2, C_HIT3.1, H3.11)
	NET_C(GND, C_HIT3.2)
	NET_C(HIT2X, H3.12)
	ALIAS(HIT3, H3.13)                // ~30 us pulse at the end of the whole hit (RC delay on H3.11)
	NET_C(HIT6, G1.10)
	NET_C(HIT4, G1.9)
	ALIAS(HITS, G1.8)                 // "HIT5" on the schematic: some hit in progress
	ALIAS(CN_G4, HITS)                // to the connector, pin 4 (sound board)
	NET_C(HITS, G1.4, G1.5)
	ALIAS(HITS_n, G1.6)

	// --- Bullets in the video mix (WNR00004, "VIDEO COMPOSITE"): I5 (first NAND) -> 470 ohm
	NET_C(BULLET_R_n, I5.1, I5.2)
	NET_C(BULLET_L_n, I5.4, I5.5)
	ALIAS(BULLETS_OUT, I5.6)          // -> 470 ohm to the mix (white)

	// --- Video mix (WNR00004, "VIDEO COMPOSITE"): every source through its resistor to one node,
	// which goes out through 4.7uF to pin G38 (composite video to the monitor). Each source gives its grey level.
	// (Earlier versions of the reconstruction computed this mix outside the netlist.)
	RES(R_V_SYNC, 330)                // /COMP SYC
	RES(R_V_SCACT, 1000)              // SCORE & CACTUS OUT
	RES(R_V_ROCKS, 1800)              // ROCKS OUT
	RES(R_V_DARK1, 270)               // dark parts of the gunman (J1.6)
	RES(R_V_DARK2, 270)               // (J1.8)
	RES(R_V_GML, 1000)                // G-MAN(L) OUT
	RES(R_V_GMR, 1000)                // G-MAN(R) OUT
	RES(R_V_BUL, 470)                 // BULLET (I5)
	CAP(C_V_OUT, 4.7e-6)
	NET_C(COMPSYNC_n, R_V_SYNC.1)
	NET_C(SCORECACT_OUT_n, R_V_SCACT.1)
	NET_C(ROCKS_OUT, R_V_ROCKS.1)
	NET_C(DARK1, R_V_DARK1.1)
	NET_C(DARK2, R_V_DARK2.1)
	NET_C(GMAN_L_OUT, R_V_GML.1)
	NET_C(GMAN_R_OUT, R_V_GMR.1)
	NET_C(BULLETS_OUT, R_V_BUL.1)
	NET_C(R_V_SYNC.2, R_V_SCACT.2, R_V_ROCKS.2, R_V_DARK1.2, R_V_DARK2.2, R_V_GML.2, R_V_GMR.2, R_V_BUL.2, C_V_OUT.1)
	ALIAS(VIDEO_MIX, C_V_OUT.1)
	ALIAS(CN_G38, C_V_OUT.2)          // pin 38: composite video (monitor J2)


	// =====================================================================
	// CACTUS AND ROCK SOUNDS (WNR00003, "CACTUS & ROCKS POSITION", bottom)
	// The manual: "The hit sound of the cactus is produced by the main board". A7 gives a 15 ms pulse
	// when a bullet passes over a cactus pixel; A8 turns it into a 32V tone (~246 Hz) -> pin 39,
	// which on the sound board goes straight to the output ("shaboten", N9).
	// B7 flags that the bullet is over a rock -> pin 6 -> sound board "iwa" (rock, N13, bounce).
	// =====================================================================

	TTL_74121_DIP(A7)
	TTL_7427_DIP(A8)
	TTL_7474_DIP(B7)

	NET_C(GND, A7.7, A8.7, B7.7)
	NET_C(V5, A7.14, A8.14, B7.14)

	// --- Cactus: A7 (74121), 22k and 1uF -> tw = 0.69 * 22k * 1uF ~ 15 ms
	NET_C(BULLET_ANY, A7.5)  // B
	NET_C(CACTUS_n, A7.3, A7.4)  // A1, A2: "/CACTUS"
	RES(R_A7, 22e3)                   // "22K" (the 'su' kana is a handwritten 2)
	CAP(C_A7, 1e-6)                   // "1uF 25V"
	NET_C(V5, R_A7.1)
	NET_C(R_A7.2, C_A7.2, A7.11)
	NET_C(C_A7.1, A7.10)
	NET_C(A7.1, A8.3, A8.4)  // /Q
	NET_C(V32, A8.5)  // "32V" (the 'su' kana is a handwritten 2)
	ALIAS(CACTUS_SND, A8.6)
	ALIAS(CN_G39, CACTUS_SND)         // pin 39 -> sound board N9 ("shaboten", cactus)

	// --- Rocks: B7 (second flip-flop) samples ROCKS on each bullet pixel; cleared outside the game
	// or during a hit. B6 (first NAND, as an inverter) -> pin 6: low while the bullet is on a rock.
	NET_C(ROCKS, B7.12)  // D
	NET_C(BULLET_ANY, B7.11)  // CK
	NET_C(P, B7.10)  // /PR
	NET_C(A8.12, B7.13)  // /CLR
	NET_C(HITS, A8.13)  // "HITS"
	NET_C(GON_n, A8.1, A8.2)  // "/G-ON" (UNCERTAIN: input 2 is not visible; taken as tied to input 1)
	ALIAS(ROCKHIT, B7.9)
	NET_C(ROCKHIT, B6.1, B6.2, B6.13)
	ALIAS(ROCK_SND_n, B6.12)
	ALIAS(CN_G6, ROCK_SND_n)          // pin 6 -> sound board N13 ("iwa", rock)

	// --- Chips that do not appear on any schematic sheet: A2 (7486), M14 (74157), N14 (7400), O14 (74121).
	// They are on the board grid and the parts list, but no sheet draws them. Not declared.
	// Diode 52 of the parts list does not appear either. They are not declared: the netlist describes only what is drawn.


	// =====================================================================
	// CREDIT BOARD (SPN00006A, "Credit PCB ASSY", "for WN")
	// =====================================================================
	// Separate board, joined to the main board by the harness (AAR00082, 10-way connector H).
	// Board designators: IC1 to IC5 (IC4 is two 74121s, "IC4(A)" and "IC4(B)"); written as CR_ICn
	// to avoid clashing with the main board grid. Passives and transistors: CR_*.
	// What it does: the coin fires IC4(A) (2.3 ms); its /Q fires IC4(B) (~0.23 s), which is the
	// game start pulse (H2 -> G5, /G-ON PULSE) and the play meter pulse (H3). The stored credit is the
	// latch IC2 ("2 Play" lamp, H4); used up by the start button (H6) when no game is in progress.
	// IC5a remembers that a game was given (locks IC4(B)) until game over (H9).
	// Slide switch: open = 1 coin 1 play (a coin during a game is stored as a credit);
	// closed = 1 coin 2 plays (each coin also leaves a credit).
	TTL_7400_DIP(CR_IC1)
	TTL_7410_DIP(CR_IC2)
	TTL_7428_DIP(CR_IC3)              // 2-input NOR buffer (same pinout as the 7402)
	TTL_74121_DIP(CR_IC4A)            // "IC4(A)": coin
	TTL_74121_DIP(CR_IC4B)            // "IC4(B)": game start pulse and play meter
	TTL_74107_DIP(CR_IC5)

	NET_C(GND, CR_IC1.7, CR_IC2.7, CR_IC3.7, CR_IC4A.7, CR_IC4B.7, CR_IC5.7)
	NET_C(V5, CR_IC1.14, CR_IC2.14, CR_IC3.14, CR_IC4A.14, CR_IC4B.14, CR_IC5.14)

	// --- Connector H (credit board) and harness AAR00082 ---
	ALIAS(CN_H2, GONP_n)              // "sutaato shingou" (start signal) -> wire W-BR -> G5
	// +5V (G42-44)
	ALIAS(CN_H7, V5)
	ALIAS(CN_H5, GND)
	ALIAS(CN_H10, GND)
	CAP(CR_C3, 100e-6)                // 100uF on the supply
	NET_C(V5, CR_C3.1)
	NET_C(GND, CR_C3.2)
	// CN_H8: coin switch ("100 yen coin SW"), grounded when a coin passes (cabinet C3).
	// CN_H6: start button, grounded when pressed (B-W -> C7; the other side, P-B -> C6 -> H5 = ground).
	// CN_H3: play meter ("pureimeetaa", BL-R). CN_H4: "2 Play" lamp (W-S -> C5).
	// CN_H1: in the harness it goes to the service switch (W-R), but the board schematic does not use pin 1.  // UNCERTAIN: undrawn trace to pin 8?
	// CN_H9: "geemu oobaa" (game over). The harness has NO wire to H9.  // UNCERTAIN: without H9 the board gives only one game per power-up (see FIXME in the interface section)

	// --- Power-on reset: 1S2075 to Vcc, 4.7k and 10uF to ground; pulled up by the TTL input currents ---
	DIODE(CR_D_POR, "1S2075")
	RES(CR_R_POR, 4700)
	CAP(CR_C_POR, 10e-6)
	NET_C(V5, CR_D_POR.K)
	NET_C(CR_POR, CR_D_POR.A, CR_R_POR.1, CR_C_POR.1)
	NET_C(GND, CR_R_POR.2, CR_C_POR.2)
	NET_C(CR_POR, CR_IC1.1, CR_IC2.1)

	// --- Coin: 1k to Vcc, 220 ohm and 47uF (to Vcc) debounce -> IC4(A) A1 and A2 ---
	RES(CR_R_COIN1, 1000)
	RES(CR_R_COIN2, 220)              // "220 ohm" (the 'su' kana is a handwritten 2)
	CAP(CR_C_COIN, 47e-6)
	NET_C(V5, CR_R_COIN1.1)
	NET_C(CN_H8, CR_R_COIN1.2, CR_R_COIN2.1)
	NET_C(V5, CR_C_COIN.1)  // + to Vcc
	NET_C(CR_R_COIN2.2, CR_C_COIN.2, CR_IC4A.3, CR_IC4A.4)
	NET_C(V5, CR_IC4A.5)  // B
	RES(CR_R_TA, 33e3)
	CAP(CR_C_TA, 0.1e-6)
	NET_C(V5, CR_R_TA.1)
	NET_C(CR_R_TA.2, CR_C_TA.1, CR_IC4A.11)
	NET_C(CR_C_TA.2, CR_IC4A.10)
	NET_C(CR_IC4A.1, CR_IC4B.3)  // /Q -> A1 of IC4(B): the coin starts a game
	RES(CR_R_QD, 220)                 // Q -> 220 ohm and 0.01uF -> IC2.11 (the coin into the credit latch)
	CAP(CR_C_QD, 0.01e-6)
	NET_C(CR_IC4A.6, CR_R_QD.1)
	NET_C(CR_R_QD.2, CR_C_QD.1, CR_IC2.11)
	NET_C(GND, CR_C_QD.2)

	// --- IC4(B): game start pulse (33k, 10uF -> ~0.23 s) ---
	NET_C(CR_IC1.11, CR_C_A2.1, CR_IC4B.4)  // A2: the start button with credit
	CAP(CR_C_A2, 0.1e-6)
	NET_C(GND, CR_C_A2.2)
	NET_C(CR_IC5.2, CR_IC4B.5, CR_IC1.10)  // B = /Q of IC5a: no game given since the last game over
	RES(CR_R_TB, 33e3)
	CAP(CR_C_TB, 10e-6)
	NET_C(V5, CR_R_TB.1)
	NET_C(CR_R_TB.2, CR_C_TB.2, CR_IC4B.11)  // - of the electrolytic on pin 11
	NET_C(CR_C_TB.1, CR_IC4B.10)  // + on pin 10
	NET_C(CR_IC4B.6, CR_IC5.12, CR_IC3.8, CR_IC3.9)
	NET_C(CR_IC4B.1, CR_IC3.11, CR_IC3.12)
	NET_C(CR_IC3.10, CN_H2, CR_C_ST.1)  // start signal (active low), 0.1uF to ground
	CAP(CR_C_ST, 0.1e-6)
	NET_C(GND, CR_C_ST.2)

	// --- Play meter: Darlington 2SC458 + 2SC1061 ---
	RES(CR_R_PM, 3300)
	RES(CR_R_PME, 1000)
	QBJT_EB(CR_TR1B, "2SC458")
	QBJT_EB(CR_TR2, "2SC1061")
	NET_C(CR_IC3.13, CR_R_PM.1)
	NET_C(CR_R_PM.2, CR_TR1B.B)
	NET_C(CN_H3, CR_TR1B.C, CR_TR2.C)
	NET_C(CR_TR1B.E, CR_TR2.B, CR_R_PME.1)
	NET_C(GND, CR_R_PME.2, CR_TR2.E)

	// --- IC5 (74107): IC5a = "a game was already given"; IC5b holds it at 1 (does not count past 2) ---
	NET_C(CR_IC5.6, CR_IC5.1, CR_IC5.4)  // J1 = K1 = /Q2
	NET_C(CR_IC5.3, CR_IC5.9)  // Q1 -> clock of IC5b
	NET_C(V5, CR_IC5.8, CR_IC5.11)  // J2 = K2 = 1
	NET_C(CR_IC1.6, CR_C_CL.1, CR_IC5.13, CR_IC5.10)  // /CLR of both, 0.1uF to ground
	CAP(CR_C_CL, 0.1e-6)
	NET_C(GND, CR_C_CL.2)

	// --- Game over (H9): diode, 1k, two 1S2075, 33k -> 2SC458; collector = CR_GOC ---
	// H9 high (or floating) -> transistor on -> CR_GOC low ("game in progress")
	DIODE(CR_D_G1, "1S2075")
	DIODE(CR_D_G2, "1S2075")
	DIODE(CR_D_G3, "1S2075")
	RES(CR_R_GOI, 1000)
	RES(CR_R_GOB, 33e3)
	RES(CR_R_GOC, 1000)
	QBJT_EB(CR_TR1A, "2SC458")
	ALIAS(CN_H9, CR_D_G1.K)
	NET_C(CR_D_G1.A, CR_R_GOI.2, CR_D_G2.A)
	NET_C(V5, CR_R_GOI.1)
	NET_C(CR_D_G2.K, CR_D_G3.A)
	NET_C(CR_D_G3.K, CR_R_GOB.1)
	NET_C(CR_R_GOB.2, CR_TR1A.B)
	NET_C(GND, CR_TR1A.E)
	NET_C(V5, CR_R_GOC.1)
	NET_C(CR_R_GOC.2, CR_TR1A.C)
	ALIAS(CR_GOC, CR_R_GOC.2)
	NET_C(CR_GOC, CR_R_GOD.1, CR_IC3.5, CR_IC3.6)
	RES(CR_R_GOD, 220)                       // 220 ohm and 10uF: delayed "no game in progress" -> IC1.13
	CAP(CR_C_GOD, 10e-6)
	NET_C(CR_R_GOD.2, CR_C_GOD.1, CR_IC1.13)
	NET_C(GND, CR_C_GOD.2)
	// IC3.4 (= game in progress) -> 10uF -> IC1.2: a low pulse at game over clears IC5
	RES(CR_R_E1, 330)
	RES(CR_R_E2, 1000)
	CAP(CR_C_E, 10e-6)
	NET_C(CR_IC3.4, CR_R_E1.2, CR_C_E.2)  // - of the electrolytic on the IC3 side
	NET_C(V5, CR_R_E1.1)
	NET_C(CR_C_E.1, CR_R_E2.2, CR_IC1.2)
	NET_C(V5, CR_R_E2.1)
	NET_C(CR_IC1.3, CR_IC1.4, CR_IC1.5)  // IC1.6 = POR & pulse: clears IC5

	// --- Credit: latch IC2 (pin 6 = credit stored) ---
	NET_C(CR_R_SL.2, CR_SW_SLIDE.1, CR_IC1.9)  // slide switch (2 circuits, 2 positions; one is used)
	RES(CR_R_SL, 1000)
	NET_C(V5, CR_R_SL.1)
	SWITCH(CR_SW_SLIDE)                      // closed = 1 coin 2 plays
	NET_C(GND, CR_SW_SLIDE.2)
	NET_C(CR_IC1.8, CR_IC2.9, CR_IC2.10)  // IC1.8 = /(IC5a & switch open)
	NET_C(CR_IC2.8, CR_IC2.4, CR_IC2.5)  // IC2.8 = /(coin & IC1.8) -> stores a credit
	NET_C(CR_IC2.6, CR_C_LP.1, CR_D_L1.K, CR_IC2.2)
	NET_C(CR_IC2.12, CR_IC2.3, CR_IC3.2)
	CAP(CR_C_LP, 0.1e-6)
	NET_C(GND, CR_C_LP.2)
	// "2 Play" lamp: 1k and two 1S2075 -> 2SC509, with 330 ohm between collector and emitter
	DIODE(CR_D_L1, "1S2075")
	DIODE(CR_D_L2, "1S2075")
	RES(CR_R_L, 1000)
	RES(CR_R_LP, 330)
	QBJT_EB(CR_TR3, "2SC509")
	NET_C(CR_D_L1.A, CR_R_L.2, CR_D_L2.A)
	NET_C(V5, CR_R_L.1)
	NET_C(CR_D_L2.K, CR_TR3.B)
	NET_C(CN_H4, CR_TR3.C, CR_R_LP.1)
	NET_C(GND, CR_TR3.E, CR_R_LP.2)

	// --- Start button (H6): 1k, 4.7uF and 1k -> IC3.3: a low pulse when pressed ---
	RES(CR_R_S1, 1000)
	RES(CR_R_S2, 1000)
	CAP(CR_C_S, 4.7e-6)
	NET_C(V5, CR_R_S1.1)
	NET_C(CN_H6, CR_R_S1.2, CR_C_S.2)  // - of the electrolytic on the button side
	NET_C(CR_C_S.1, CR_R_S2.2, CR_IC3.3)
	NET_C(V5, CR_R_S2.1)
	NET_C(CR_IC3.1, CR_IC1.12)  // IC3.1 = (credit & start)
	// IC1.11 = /(start with credit & no game) -> A2 of IC4(B) and, through 220 ohm and 0.1uF, IC2.13 (uses up the credit)
	RES(CR_R_RST, 220)
	CAP(CR_C_RST, 0.1e-6)
	NET_C(CR_IC1.11, CR_R_RST.1)
	NET_C(CR_R_RST.2, CR_C_RST.1, CR_IC2.13)
	NET_C(GND, CR_C_RST.2)



	// Unused inputs: not connected on the schematics (a floating TTL input reads high).
	NET_C(P, A4.13, A4.14, A8.9, A8.10, A8.11, B10.14, B11.14, B11.15, B12.14, B12.15)
	NET_C(P, B13.14, B7.1, B7.2, B7.3, B7.4, B8.11, B8.12, C11.14, C11.15, C12.14)
	NET_C(P, C12.15, D12.4, E13.5, E13.11, E13.13, E2.3, E2.5, E8.2, E8.3, E8.5)
	NET_C(P, E8.6, E9.9, E9.10, E9.12, E9.13, F13.3, F13.4, F13.5, F13.9, F13.10)
	NET_C(P, F13.11, I3.1, I3.2, J1.12, J1.13, J10.1, J10.2, J10.13, J11.5, J11.6)
	NET_C(P, J11.14, J11.15, J7.1, J7.13, K11.5, K11.6, K11.14, K11.15, K4.5, K4.6)
	NET_C(P, L13.5, L13.6, L13.14, L13.15, M12.5, M12.6, M12.14, M12.15, M3.1, M3.2)
	NET_C(P, M3.12, M3.13, O1.9, O1.10, O7.1, O7.2, O7.13)

	// Latches made of cross-coupled gates (feedback loops of up to 3 gates) and the 74279 latches lose
	// their state when the engine deactivates them (NETLIST.USE_DEACTIVATE): keep them active.
	HINT(CR_IC2.A, NO_DEACTIVATE)
	HINT(CR_IC2.B, NO_DEACTIVATE)
	HINT(F3.C, NO_DEACTIVATE)
	HINT(F3.D, NO_DEACTIVATE)
	HINT(H7.A, NO_DEACTIVATE)
	HINT(I6.A, NO_DEACTIVATE)
	HINT(I10.C, NO_DEACTIVATE)
	HINT(I10.D, NO_DEACTIVATE)
	HINT(I11.A, NO_DEACTIVATE)
	HINT(I11.C, NO_DEACTIVATE)
	HINT(I12.A, NO_DEACTIVATE)
	HINT(I12.C, NO_DEACTIVATE)
	HINT(I13.C, NO_DEACTIVATE)
	HINT(I13.D, NO_DEACTIVATE)
	HINT(J8.A, NO_DEACTIVATE)
	HINT(J8.B, NO_DEACTIVATE)
	HINT(K9.A, NO_DEACTIVATE)
	HINT(K9.B, NO_DEACTIVATE)
	HINT(A6.A, NO_DEACTIVATE)
	HINT(A6.B, NO_DEACTIVATE)
	HINT(A6.C, NO_DEACTIVATE)
	HINT(A6.D, NO_DEACTIVATE)
	HINT(H11.A, NO_DEACTIVATE)
	HINT(H11.B, NO_DEACTIVATE)
	HINT(H11.C, NO_DEACTIVATE)
	HINT(H11.D, NO_DEACTIVATE)
	HINT(H12.A, NO_DEACTIVATE)
	HINT(H12.B, NO_DEACTIVATE)
	HINT(H12.C, NO_DEACTIVATE)
	HINT(H12.D, NO_DEACTIVATE)
	HINT(J11.A, NO_DEACTIVATE)
	HINT(J11.B, NO_DEACTIVATE)
	HINT(J11.C, NO_DEACTIVATE)
	HINT(J11.D, NO_DEACTIVATE)
	HINT(J12.A, NO_DEACTIVATE)
	HINT(J12.B, NO_DEACTIVATE)
	HINT(J12.C, NO_DEACTIVATE)
	HINT(J12.D, NO_DEACTIVATE)
	HINT(K11.A, NO_DEACTIVATE)
	HINT(K11.B, NO_DEACTIVATE)
	HINT(K11.C, NO_DEACTIVATE)
	HINT(K11.D, NO_DEACTIVATE)
	HINT(K12.A, NO_DEACTIVATE)
	HINT(K12.B, NO_DEACTIVATE)
	HINT(K12.C, NO_DEACTIVATE)
	HINT(K12.D, NO_DEACTIVATE)
	HINT(L13.A, NO_DEACTIVATE)
	HINT(L13.B, NO_DEACTIVATE)
	HINT(L13.C, NO_DEACTIVATE)
	HINT(L13.D, NO_DEACTIVATE)
	HINT(M12.A, NO_DEACTIVATE)
	HINT(M12.B, NO_DEACTIVATE)
	HINT(M12.C, NO_DEACTIVATE)
	HINT(M12.D, NO_DEACTIVATE)

	// Horizontal windows of the bullets (2 pixels per line). When deactivated they come back late and
	// the bullet is drawn and detected in the wrong place (it jumped ~171 px per frame instead of 4).
	HINT(E4.A, NO_DEACTIVATE)
	HINT(E4.D, NO_DEACTIVATE)
}

NETLIST_START(westgun)
{
	SOLVER(Solver, 48000)
	PARAM(Solver.DYNAMIC_TS, 1)
	PARAM(Solver.DYNAMIC_LTE, 1e-4)
	PARAM(Solver.DYNAMIC_MIN_TIMESTEP, 2e-8)
	PARAM(NETLIST.USE_DEACTIVATE, 1)

	LOCAL_SOURCE(westgun_lib)
	INCLUDE(westgun_lib)
	LOCAL_SOURCE(westgun_schematics)
	INCLUDE(westgun_schematics)
}


// ---------------------------------------------------------------------------------------------------
// Sound board
// ---------------------------------------------------------------------------------------------------

// Western Gun (Taito, 1975) - sound board (WNR00001, "saundo haisenzu" (sound wiring diagram), 25/7/1975)
// Separate netlist: in MAME it runs as its own sound device (NETLIST_SOUND) and the driver feeds it
// the signals the main board sends through the harness (AAR00082: G -> B -> N).
//
// Board designators: IC1 to IC7 of the schematic, written SN_ICn so they do not clash with the main board
// grid. The parts list of the assembly drawing (WNN00002-A) numbers them differently
// (IC1 = MM5616, IC2 = LM3900, IC3 = 74107, IC4 = 74121, IC5 = 7414); the schematic numbering is used here.
// Every quantity in the parts list matches the schematic.
//
// N7  "ashioto L"  left gunman footsteps  <- G7  (STEP_L_n)
// N8  "ashioto R"  right gunman footsteps <- G8  (STEP_R)
// N9  "shaboten" cactus                   <- G39 (CACTUS_SND, 246 Hz tone made on the main board)
// N10 "GAN"  shot (noise)                 <- G37 (J1.3)
// N11 "pon"  low thump                    <- G40 (D8.11)
// N12 "gia-" scream of the hit gunman     <- G4  (HITS)
// N13 "iwa"  ricochet on a rock           <- G6  (ROCK_SND_n)
// N6  control of switch IC5 D (attenuates the output) <- G41, which no schematic drives
// N5  SOUND OUT -> J1 (monitor)
//
// N10 and N11: following the harness wires to connector B, G37 goes to B10 (GAN) and G40 to B11 ("pon").
// The colour labels next to connector B do not match that trace.

NETLIST_START(westgun_sound)
{
	// Fixed 96 kHz step. With a dynamic step it ran at 2 % of real time; at 48 kHz (as Gun Fight) the rock filter
	// became unstable and the footsteps died out in 2.7 ms (7.9 ms with a 1 us step).
	// Looser tolerances: the scream oscillator (IC4 pins 2-4) switches at random with the noise and, with the
	// default ones, the solver needed about 50 iterations per step.
	SOLVER(Solver, 96000)
	PARAM(Solver.DYNAMIC_TS, 0)
	PARAM(Solver.VNTOL, 1e-3)
	PARAM(Solver.RELTOL, 1e-2)

	NET_MODEL("1S2075 D(Is=2.52n Rs=.568 N=1.752 Cjo=4p M=.4 tt=20n Iave=200m Vpk=75 type=silicon)")
	NET_MODEL("2SC458 NPN(IS=1e-14 BF=200 VAF=100 CJE=8p CJC=4p TF=0.5n TR=50n)")

	// --- Power (pins N4 = +15 V, N3 = +5 V, N1 and N2 = ground) ---
	// "Vcc" on the schematic is +5 V: with 560 kOhm to Vcc on the + input and 200 kOhm of feedback, each LM3900
	// output sits at about 2.2 V, the middle of 5 V.  // UNCERTAIN: the schematic does not say which supply pins 14 of the LM3900s and the MM5616 use
	ANALOG_INPUT(V5, 5)
	ANALOG_INPUT(V15, 15)
	ALIAS(VCC, V5.Q)
	RES(SN_R_P, 1000)                 // P: 1 kOhm to +5 V (J, K and CLR of the 74107)
	NET_C(SN_R_P.1, V5.Q)
	ALIAS(P, SN_R_P.2)
	// The supply filter capacitors (0.1 uF x2 and 100 uF x2) are not modelled: the supplies are ideal.

	// --- Inputs from the main board ---
	LOGIC_INPUT(I_N7, 1, "74XX")
	LOGIC_INPUT(I_N8, 0, "74XX")
	LOGIC_INPUT(I_N9, 0, "74XX")
	LOGIC_INPUT(I_N10, 0, "74XX")
	LOGIC_INPUT(I_N11, 0, "74XX")
	LOGIC_INPUT(I_N12, 0, "74XX")
	LOGIC_INPUT(I_N13, 1, "74XX")
	LOGIC_INPUT(I_N6, 0, "74XX")      // FIXME: G41 is not driven by any schematic; at 0 the output is not attenuated
	NET_C(V5.Q, I_N7.VCC, I_N8.VCC, I_N9.VCC, I_N10.VCC, I_N11.VCC, I_N12.VCC, I_N13.VCC, I_N6.VCC)
	NET_C(GND, I_N7.GND, I_N8.GND, I_N9.GND, I_N10.GND, I_N11.GND, I_N12.GND, I_N13.GND, I_N6.GND)

	// --- ICs ---
	TTL_74107_DIP(SN_IC1)
	TTL_7414_DIP(SN_IC2)
	LM3900(SN_IC3_1)                  // IC3: pins 1 (+), 6 (-), 5 (output)
	LM3900(SN_IC3_2)                  // pins 2 (+), 3 (-), 4 (output)
	LM3900(SN_IC3_3)                  // pins 13 (+), 8 (-), 9 (output)
	LM3900(SN_IC3_4)                  // pins 12 (+), 11 (-), 10 (output)
	LM3900(SN_IC4_1)
	LM3900(SN_IC4_2)
	LM3900(SN_IC4_3)
	LM3900(SN_IC4_4)
	CD4016_DIP(SN_IC5)                // MM5616AN quad analog switch: same pinout as the CD4016
	TTL_74121_DIP(SN_IC6)
	TTL_74121_DIP(SN_IC7)

	NET_C(GND, SN_IC1.7, SN_IC2.7, SN_IC5.7, SN_IC6.7, SN_IC7.7)
	NET_C(V5.Q, SN_IC1.14, SN_IC2.14, SN_IC5.14, SN_IC6.14, SN_IC7.14)
	NET_C(V5.Q, SN_IC3_1.VCC, SN_IC3_2.VCC, SN_IC3_3.VCC, SN_IC3_4.VCC,
		SN_IC4_1.VCC, SN_IC4_2.VCC, SN_IC4_3.VCC, SN_IC4_4.VCC)
	NET_C(GND, SN_IC3_1.GND, SN_IC3_2.GND, SN_IC3_3.GND, SN_IC3_4.GND,
		SN_IC4_1.GND, SN_IC4_2.GND, SN_IC4_3.GND, SN_IC4_4.GND)

	// =====================================================================
	// Footsteps: each step toggles a 74107 flip-flop, and each edge excites one of two resonant filters
	// (an LM3900 with two 100 kOhm resistors and three capacitors in the feedback). With 2200 pF or 1000 pF
	// side capacitors, the steps alternate two tones (about 1.2 and 2 kHz).
	// =====================================================================
	// Left footsteps: N7 -> 220 Ohm and 0.01 uF -> IC2 (7414) 9 -> 8 -> clock of the second flip-flop of IC1.
	RES(SN_R1, 220)
	CAP(SN_C1, 0.01e-6)
	NET_C(I_N7.Q, SN_R1.1)
	NET_C(SN_R1.2, SN_C1.1, SN_IC2.9)
	NET_C(SN_C1.2, GND)
	NET_C(SN_IC2.8, SN_IC1.9)         // C.P (pin 9)
	NET_C(P, SN_IC1.8, SN_IC1.11, SN_IC1.10)   // J, K and CL to P: toggles on every edge
	// Right footsteps: N8 -> 220 Ohm and 0.01 uF -> IC2 11 -> 10 -> clock of the first flip-flop of IC1.
	RES(SN_R2, 220)
	CAP(SN_C2, 0.01e-6)
	NET_C(I_N8.Q, SN_R2.1)
	NET_C(SN_R2.2, SN_C2.1, SN_IC2.11)
	NET_C(SN_C2.2, GND)
	NET_C(SN_IC2.10, SN_IC1.12)       // C.P (pin 12)
	NET_C(P, SN_IC1.1, SN_IC1.4, SN_IC1.13)

	// Each flip-flop output goes through a 1S2075 diode (cathode on the flip-flop side) to the - input of an
	// LM3900: when the output goes low the diode pulls current out of that input and the filter rings.
	DIODE(SN_D1, "1S2075")            // left Q (5) -> IC3 pin 3
	DIODE(SN_D2, "1S2075")            // left /Q (6) -> IC3 pin 6
	DIODE(SN_D3, "1S2075")            // right Q (3) -> IC3 pin 8
	DIODE(SN_D4, "1S2075")            // right /Q (2) -> IC3 pin 11
	NET_C(SN_IC1.5, SN_D1.K)
	NET_C(SN_IC1.6, SN_D2.K)
	NET_C(SN_IC1.3, SN_D3.K)
	NET_C(SN_IC1.2, SN_D4.K)

	// The four footstep filters. Feedback network between the - input (I) and the output (O):
	// 100 kOhm from I to M1, 100 kOhm from M1 to O, centre capacitor from M1 to M2, side capacitors from I to M2
	// and from M2 to O, and a 10 kOhm trimmer from M2 to ground. The + input goes to Vcc through 560 kOhm.
	// The output goes through 3.3 kOhm and 0.1 uF to the footstep bus.  // FIXME: trimmer settings VR1-VR4 unknown; 10 kOhm is used (the parts list has two fixed 10 kOhm resistors instead of trimmers, and the original video gives 1200 and 1950 Hz, as 10 kOhm does)

	// VR4: left, Q -> IC3 pins 3 (-), 2 (+), 4 (output). 2200 pF sides.
	RES(SN_R3, 100000)
	RES(SN_R4, 100000)
	CAP(SN_C3, 2200e-12)              // centre
	CAP(SN_C4, 2200e-12)
	CAP(SN_C5, 2200e-12)
	RES(SN_VR4, 10000)
	RES(SN_R5, 560000)
	RES(SN_R6, 3300)
	CAP(SN_C6, 0.1e-6)
	NET_C(SN_IC3_2.MINUS, SN_D1.A, SN_R3.1, SN_C4.1)
	NET_C(SN_R3.2, SN_R4.1, SN_C3.1)
	NET_C(SN_C3.2, SN_C4.2, SN_C5.1, SN_VR4.1)
	NET_C(SN_VR4.2, GND)
	NET_C(SN_IC3_2.OUT, SN_R4.2, SN_C5.2, SN_R6.1)
	NET_C(SN_IC3_2.PLUS, SN_R5.1)
	NET_C(SN_R5.2, V5.Q)
	NET_C(SN_R6.2, SN_C6.1)
	ALIAS(SN_BUS_PASOS, SN_C6.2)

	// VR3: left, /Q -> IC3 pins 6 (-), 1 (+), 5 (output). 1000 pF sides.
	RES(SN_R7, 100000)
	RES(SN_R8, 100000)
	CAP(SN_C7, 2200e-12)              // centre
	CAP(SN_C8, 1000e-12)
	CAP(SN_C9, 1000e-12)
	RES(SN_VR3, 10000)
	RES(SN_R9, 560000)
	RES(SN_R10, 3300)
	CAP(SN_C10, 0.1e-6)
	NET_C(SN_IC3_1.MINUS, SN_D2.A, SN_R7.1, SN_C8.1)
	NET_C(SN_R7.2, SN_R8.1, SN_C7.1)
	NET_C(SN_C7.2, SN_C8.2, SN_C9.1, SN_VR3.1)
	NET_C(SN_VR3.2, GND)
	NET_C(SN_IC3_1.OUT, SN_R8.2, SN_C9.2, SN_R10.1)
	NET_C(SN_IC3_1.PLUS, SN_R9.1)
	NET_C(SN_R9.2, V5.Q)
	NET_C(SN_R10.2, SN_C10.1)
	NET_C(SN_C10.2, SN_BUS_PASOS)

	// VR2: right, Q -> IC3 pins 8 (-), 13 (+), 9 (output). 2200 pF sides.
	RES(SN_R11, 100000)
	RES(SN_R12, 100000)
	CAP(SN_C11, 2200e-12)             // centre
	CAP(SN_C12, 2200e-12)
	CAP(SN_C13, 2200e-12)
	RES(SN_VR2, 10000)
	RES(SN_R13, 560000)
	RES(SN_R14, 3300)
	CAP(SN_C14, 0.1e-6)
	NET_C(SN_IC3_3.MINUS, SN_D3.A, SN_R11.1, SN_C12.1)
	NET_C(SN_R11.2, SN_R12.1, SN_C11.1)
	NET_C(SN_C11.2, SN_C12.2, SN_C13.1, SN_VR2.1)
	NET_C(SN_VR2.2, GND)
	NET_C(SN_IC3_3.OUT, SN_R12.2, SN_C13.2, SN_R14.1)
	NET_C(SN_IC3_3.PLUS, SN_R13.1)
	NET_C(SN_R13.2, V5.Q)
	NET_C(SN_R14.2, SN_C14.1)
	NET_C(SN_C14.2, SN_BUS_PASOS)

	// VR1: right, /Q -> IC3 pins 11 (-), 12 (+), 10 (output). 1000 pF sides.
	RES(SN_R15, 100000)
	RES(SN_R16, 100000)
	CAP(SN_C15, 2200e-12)             // centre
	CAP(SN_C16, 1000e-12)
	CAP(SN_C17, 1000e-12)
	RES(SN_VR1, 10000)
	RES(SN_R17, 560000)
	RES(SN_R18, 3300)
	CAP(SN_C18, 0.1e-6)
	NET_C(SN_IC3_4.MINUS, SN_D4.A, SN_R15.1, SN_C16.1)
	NET_C(SN_R15.2, SN_R16.1, SN_C15.1)
	NET_C(SN_C15.2, SN_C16.2, SN_C17.1, SN_VR1.1)
	NET_C(SN_VR1.2, GND)
	NET_C(SN_IC3_4.OUT, SN_R16.2, SN_C17.2, SN_R18.1)
	NET_C(SN_IC3_4.PLUS, SN_R17.1)
	NET_C(SN_R17.2, V5.Q)
	NET_C(SN_R18.2, SN_C18.1)
	NET_C(SN_C18.2, SN_BUS_PASOS)

	// =====================================================================
	// "pon" (N11) and "iwa" (N13): the same kind of filter, excited by a 7414 inverter and a diode.
	// "pon": 0.033 uF sides, a low thump. "iwa" (rock): 470 pF sides, a higher "ping".
	// They go through 0.1 uF and 47 kOhm to the main bus.
	// =====================================================================
	RES(SN_R19, 220)
	CAP(SN_C19, 0.01e-6)
	NET_C(I_N11.Q, SN_R19.1)
	NET_C(SN_R19.2, SN_C19.1, SN_IC2.1)        // UNCERTAIN: the schematic does not number the pins of these two inverters; 1->2 and 3->4 are used
	NET_C(SN_C19.2, GND)
	DIODE(SN_D5, "1S2075")
	NET_C(SN_IC2.2, SN_D5.K)
	RES(SN_R20, 100000)
	RES(SN_R21, 100000)
	CAP(SN_C20, 2200e-12)             // centre
	CAP(SN_C21, 0.033e-6)
	CAP(SN_C22, 0.033e-6)
	RES(SN_VR5, 10000)
	RES(SN_R22, 560000)
	CAP(SN_C23, 0.1e-6)
	RES(SN_R23, 47000)
	NET_C(SN_IC4_3.MINUS, SN_D5.A, SN_R20.1, SN_C21.1)    // IC4 pins 8 (-), 13 (+), 9 (output)
	NET_C(SN_R20.2, SN_R21.1, SN_C20.1)
	NET_C(SN_C20.2, SN_C21.2, SN_C22.1, SN_VR5.1)
	NET_C(SN_VR5.2, GND)
	NET_C(SN_IC4_3.OUT, SN_R21.2, SN_C22.2, SN_C23.1)
	NET_C(SN_IC4_3.PLUS, SN_R22.1)
	NET_C(SN_R22.2, V5.Q)
	NET_C(SN_C23.2, SN_R23.1)
	ALIAS(SN_BUS, SN_R23.2)

	RES(SN_R24, 220)
	CAP(SN_C24, 0.01e-6)
	NET_C(I_N13.Q, SN_R24.1)
	NET_C(SN_R24.2, SN_C24.1, SN_IC2.3)
	NET_C(SN_C24.2, GND)
	DIODE(SN_D6, "1S2075")
	NET_C(SN_IC2.4, SN_D6.K)
	RES(SN_R25, 100000)
	RES(SN_R26, 100000)
	CAP(SN_C25, 0.01e-6)              // centre
	CAP(SN_C26, 470e-12)
	CAP(SN_C27, 470e-12)
	RES(SN_VR6, 10000)
	RES(SN_R27, 560000)
	CAP(SN_C28, 0.1e-6)
	RES(SN_R28, 47000)
	NET_C(SN_IC4_4.MINUS, SN_D6.A, SN_R25.1, SN_C26.1)    // IC4 pins 11 (-), 12 (+), 10 (output)
	NET_C(SN_R25.2, SN_R26.1, SN_C25.1)
	NET_C(SN_C25.2, SN_C26.2, SN_C27.1, SN_VR6.1)
	NET_C(SN_VR6.2, GND)
	NET_C(SN_IC4_4.OUT, SN_R26.2, SN_C27.2, SN_C28.1)
	NET_C(SN_IC4_4.PLUS, SN_R27.1)
	NET_C(SN_R27.2, V5.Q)
	NET_C(SN_C28.2, SN_R28.1)
	NET_C(SN_R28.2, SN_BUS)

	// Spare 7414 inverters (5->6, 13->12): inputs to ground.
	NET_C(GND, SN_IC2.5, SN_IC2.13)
	// The MAME model needs a net on every 7414 output: they get 1 MOhm loads (open on the board).
	RES(SN_R_NC1, 1000000)
	RES(SN_R_NC2, 1000000)
	NET_C(SN_IC2.6, SN_R_NC1.1)
	NET_C(SN_IC2.12, SN_R_NC2.1)
	NET_C(GND, SN_R_NC1.2, SN_R_NC2.2)

	// =====================================================================
	// Noise source: TR1 (2SC458) with base and collector tied together and its base-emitter junction in reverse
	// breakdown, fed from the collector of TR2 through 15 kOhm (1 uF to ground). The breakdown noise goes into the
	// base of TR2, which amplifies it (47 kOhm to +15 V). Modelled as in Gun Fight (nl_gunfight.cpp): a zener
	// diode with a Gaussian noise source in series.  // FIXME: breakdown voltage (7 V) and noise level (5 mV) are estimates
	// =====================================================================
	CLOCK(SN_NCLK, 24000)
	NET_C(V5.Q, SN_NCLK.VCC)
	NET_C(GND, SN_NCLK.GND)
	SYS_NOISE_MT_N(SN_NOISE, 0.005)
	NET_C(SN_NCLK.Q, SN_NOISE.I)
	ZDIODE(SN_TR1, "D(BV=7 IBV=0.0001 NBV=1)")   // TR1: K = emitter, A = base and collector
	QBJT_EB(SN_TR2, "2SC458")
	RES(SN_R29, 47000)
	RES(SN_R30, 15000)
	CAP(SN_C29, 1e-6)
	NET_C(SN_R29.1, V15.Q)
	NET_C(SN_R29.2, SN_TR2.C, SN_R30.1)
	ALIAS(SN_RUIDO, SN_TR2.C)
	NET_C(SN_R30.2, SN_C29.1, SN_TR1.K)
	NET_C(SN_C29.2, GND)
	NET_C(SN_TR1.A, SN_NOISE.2)
	NET_C(SN_NOISE.1, SN_TR2.B)
	NET_C(SN_TR2.E, GND)

	// --- GAN (N10, the shot): IC6 (74121, 22 kOhm + 2 kOhm internal and 4.7 uF, about 80 ms) closes switch A of
	// IC5, which powers amplifier TR4 from Vcc (2.2 kOhm). The noise, amplified by IC4 (1 MOhm / 200 kOhm),
	// goes through TR4 while it is powered; when the switch opens, the 4.7 uF on that node discharges through
	// 4.7 kOhm and the noise dies out in about 20 ms.
	NET_C(GND, SN_IC6.3, SN_IC6.4)    // A1 and A2
	NET_C(I_N10.Q, SN_IC6.5)          // B
	RES(SN_R31, 22000)            // from Vcc to pin 9 (RINT): in series with the internal 2 kOhm
	CAP(SN_C30, 4.7e-6)
	NET_C(SN_R31.1, V5.Q)
	NET_C(SN_R31.2, SN_IC6.9)
	NET_C(SN_C30.1, SN_IC6.10)
	NET_C(SN_C30.2, SN_IC6.11)
	NET_C(SN_IC6.6, SN_IC5.13)        // Q -> control of switch A

	// Noise amplifier: IC4 pins 6 (-), 1 (+), 5 (output).
	CAP(SN_C31, 0.1e-6)
	POT2(SN_VR8, 200000)          // 200 kOhm trimmer in series  // FIXME: setting unknown; midpoint used
	PARAM(SN_VR8.DIAL, 0.5)
	RES(SN_R32, 2200000)
	RES(SN_R33, 1000000)
	NET_C(SN_RUIDO, SN_C31.1)
	NET_C(SN_C31.2, SN_VR8.1)
	NET_C(SN_VR8.2, SN_IC4_1.MINUS, SN_R33.1)
	NET_C(SN_IC4_1.OUT, SN_R33.2)
	NET_C(SN_IC4_1.PLUS, SN_R32.1)
	NET_C(SN_R32.2, V5.Q)

	// TR4: base with 47 kOhm from the output (through 0.1 uF), 220 kOhm to the switched node, 82 kOhm and 0.0022 uF to ground.
	RES(SN_R34, 2200)
	NET_C(SN_R34.1, V5.Q)
	NET_C(SN_R34.2, SN_IC5.1)
	ALIAS(SN_S, SN_IC5.2)             // node powered by the switch
	CAP(SN_C32, 4.7e-6)
	RES(SN_R35, 4700)
	NET_C(SN_S, SN_C32.1, SN_R35.1)
	NET_C(GND, SN_C32.2, SN_R35.2)
	CAP(SN_C33, 0.1e-6)
	RES(SN_R36, 47000)
	RES(SN_R37, 220000)
	RES(SN_R38, 82000)
	CAP(SN_C34, 0.0022e-6)
	QBJT_EB(SN_TR4, "2SC458")
	NET_C(SN_IC4_1.OUT, SN_C33.1)
	NET_C(SN_C33.2, SN_R36.1)
	NET_C(SN_R36.2, SN_R37.1, SN_R38.1, SN_C34.1, SN_TR4.B)
	NET_C(SN_R37.2, SN_S)
	NET_C(GND, SN_R38.2, SN_C34.2, SN_TR4.E)
	RES(SN_R39, 4700)                 // collector to S
	CAP(SN_C35, 1e-6)                 // + on the collector side
	RES(SN_R40, 47000)
	NET_C(SN_S, SN_R39.1)
	NET_C(SN_R39.2, SN_TR4.C, SN_C35.1)
	NET_C(SN_C35.2, SN_R40.1)
	NET_C(SN_R40.2, SN_BUS)

	// --- "gia-" (N12, the scream of the hit gunman): IC4 pins 3 (-), 2 (+), 4 (output) wired as an oscillator
	// (1 MOhm from the output to +, 100 kOhm and 1000 pF to - through 560 kOhm), with the noise added on the
	// + input through 200 kOhm. IC7 (74121, 33 kOhm + 2 kOhm and 4.7 uF, about 115 ms) closes switch B of IC5 and
	// the sound goes through 220 kOhm to the bus.
	CAP(SN_C36, 0.1e-6)
	POT2(SN_VR7, 200000)          // FIXME: setting unknown; midpoint used
	PARAM(SN_VR7.DIAL, 0.5)
	RES(SN_R41, 2200000)
	RES(SN_R42, 1000000)
	RES(SN_R43, 100000)
	CAP(SN_C37, 1000e-12)
	RES(SN_R44, 560000)
	NET_C(SN_RUIDO, SN_C36.1)
	NET_C(SN_C36.2, SN_VR7.1)
	NET_C(SN_VR7.2, SN_IC4_2.PLUS, SN_R41.1, SN_R42.1)
	NET_C(SN_R41.2, V5.Q)
	NET_C(SN_IC4_2.OUT, SN_R42.2, SN_R43.1)
	NET_C(SN_R43.2, SN_C37.1, SN_R44.1)
	NET_C(SN_C37.2, GND)
	NET_C(SN_R44.2, SN_IC4_2.MINUS)
	CAP(SN_C38, 0.1e-6)
	RES(SN_R45, 220000)
	NET_C(SN_IC4_2.OUT, SN_C38.1)
	NET_C(SN_C38.2, SN_IC5.4)
	NET_C(SN_IC5.3, SN_R45.1)
	NET_C(SN_R45.2, SN_BUS)
	RES(SN_R46, 220)
	CAP(SN_C39, 0.01e-6)
	NET_C(I_N12.Q, SN_R46.1)
	NET_C(SN_R46.2, SN_C39.1, SN_IC7.5)        // B
	NET_C(SN_C39.2, GND)
	NET_C(GND, SN_IC7.3, SN_IC7.4)
	RES(SN_R47, 33000)
	CAP(SN_C40, 4.7e-6)
	NET_C(SN_R47.1, V5.Q)
	NET_C(SN_R47.2, SN_IC7.9)
	NET_C(SN_C40.1, SN_IC7.10)
	NET_C(SN_C40.2, SN_IC7.11)
	NET_C(SN_IC7.6, SN_IC5.5)         // Q -> control of switch B

	// =====================================================================
	// Mixer and output: the footstep bus comes in through 220 kOhm and the main bus directly to the base of TR3
	// (390 kOhm to +15 V, 150 kOhm to ground; emitter 2.2 kOhm with 22 uF; collector 5.6 kOhm to +15 V and 0.022 uF to ground).
	// From the collector, through 10 uF and 22 kOhm, to SOUND OUT (N5). The cactus (N9) is added through 10 uF and 15 kOhm.
	// Switch D of IC5 (control N6) connects SOUND OUT to ground through 2.2 kOhm: about 20 dB of attenuation.
	// =====================================================================
	RES(SN_R48, 220000)
	NET_C(SN_BUS_PASOS, SN_R48.1)
	RES(SN_R49, 390000)
	RES(SN_R50, 150000)
	QBJT_EB(SN_TR3, "2SC458")
	NET_C(SN_R48.2, SN_BUS, SN_R49.1, SN_R50.1, SN_TR3.B)
	NET_C(SN_R49.2, V15.Q)
	NET_C(SN_R50.2, GND)
	RES(SN_R51, 5600)
	CAP(SN_C41, 0.022e-6)
	CAP(SN_C42, 10e-6)
	NET_C(SN_R51.1, V15.Q)
	NET_C(SN_R51.2, SN_TR3.C, SN_C41.1, SN_C42.1)
	NET_C(SN_C41.2, GND)
	RES(SN_R52, 2200)
	CAP(SN_C43, 22e-6)
	NET_C(SN_TR3.E, SN_R52.1, SN_C43.1)
	NET_C(GND, SN_R52.2, SN_C43.2)
	RES(SN_R53, 22000)
	NET_C(SN_C42.2, SN_R53.1)
	ALIAS(SN_SOUND_OUT, SN_R53.2)
	CAP(SN_C44, 10e-6)
	RES(SN_R54, 15000)
	NET_C(I_N9.Q, SN_C44.1)
	NET_C(SN_C44.2, SN_R54.1)
	NET_C(SN_R54.2, SN_SOUND_OUT)
	RES(SN_R55, 2200)
	NET_C(SN_SOUND_OUT, SN_R55.1)
	NET_C(SN_R55.2, SN_IC5.11)
	NET_C(SN_IC5.10, GND)
	NET_C(I_N6.Q, SN_IC5.12)          // control of switch D
	// Switch C of IC5 unused.
	NET_C(GND, SN_IC5.6, SN_IC5.8, SN_IC5.9)

	// Load: the audio input of the monitor (Hitachi T-51T(A)).  // FIXME: impedance unknown; 10 kOhm is used
	RES(SN_R_MONITOR, 10000)
	NET_C(SN_SOUND_OUT, SN_R_MONITOR.1)
	NET_C(SN_R_MONITOR.2, GND)
	ALIAS(OUTPUT, SN_SOUND_OUT)

	// --- Frontiers (as in Gun Fight): they split the circuit into small blocks that the engine solves separately.
	// They sit on the output of each stage, before its coupling capacitor or series resistor: the source
	// (a low-impedance output) sees an extra 1 MOhm, which changes nothing, and the mixer side keeps its
	// DC level. (Cutting after the capacitor left the floating node at 0 V and turned TR3 off.)
	// With everything together the engine built a single 104-node matrix.
	OPTIMIZE_FRONTIER(SN_R6.1, 1000000, 50)    // outputs of the four footstep filters
	OPTIMIZE_FRONTIER(SN_R10.1, 1000000, 50)
	OPTIMIZE_FRONTIER(SN_R14.1, 1000000, 50)
	OPTIMIZE_FRONTIER(SN_R18.1, 1000000, 50)
	OPTIMIZE_FRONTIER(SN_C23.1, 1000000, 50)    // "pon" output -> 0.1 uF
	OPTIMIZE_FRONTIER(SN_C28.1, 1000000, 50)    // "iwa" output -> 0.1 uF
	OPTIMIZE_FRONTIER(SN_C35.1, 1000000, 50)    // TR4 collector -> 1 uF
	OPTIMIZE_FRONTIER(SN_C38.1, 1000000, 50)    // scream oscillator output -> 0.1 uF
	OPTIMIZE_FRONTIER(SN_C31.1, 1000000, 50)    // noise source -> shot amplifier
	OPTIMIZE_FRONTIER(SN_C36.1, 1000000, 50)    // noise source -> scream oscillator
	OPTIMIZE_FRONTIER(SN_C33.1, 1000000, 50)    // noise amplifier -> TR4
}