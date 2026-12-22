// license:BSD-3-Clause
// copyright-holders:Adam Bousley, Andrei I. Holub
/**********************************************************************

    Crash 'n Score (Atari, 1975)

    NOTE (game time): R10, the NE555 astable which times a game, is
    NETDEV_ATARI_PLAYTIMER (nl_atari_playtimer.cpp), the circuit of the
    Indy 4 coin board: R5, R11, the GAME TIME pot R4 and C5 are RA, RB,
    RPOT and C. START resets P10 and releases the 555 from the reset by
    END GAME (N10.10); the game ends when P10 reaches 8, at the eighth
    period: 21, 92 and 164 seconds with the pot at 0, 50 and 100 %
    (the manual: approximately 20 seconds to 2 minutes 50).

    NOTE (operator controls): S1 and S2 are the DIP switches Coinage
    (default 1 Coin 1 Play) and Bonus Option (default 50 Points); R4 is
    the slider "R4 - Game Time", default 50 %.

    NOTE (performance): the position counter cascade E5/D5/C5
    (N5/M5/L5) of a car with the sprite PROM F6 (P6), the delay
    capacitor CAP40 (CAP2) and the pixel serializer H5 (R5) behind it
    is one device, NETDEV_ATARI_CARSER (nl_atari_carser.cpp), the
    circuit of the car boards of this game and of Indy 4, using the
    Signetics N82S115 typical 15 ns strobe delay (MAME's discrete
    82S115 uses 40 ns). The sync counter chain
    A2/C2/B2 is clocked by the crystal inverted once (A1.A), the car
    cascade with the pixel flip-flop F5 (P5) inverted three times (A1.A,
    A1.B, A6.E for car I, J6.E for car II). Both are clocked by the
    crystal itself, at the edges of the gates behind it: the rising
    edges of main_clk are moved onto those of A1.2 (main_clk.OFFSET),
    the serializer counts two gate delays later (CLK_DELAY) and clocks
    the pixel flip-flop with the waveform of the chain (CLKQ,
    CLK_HIGH). No gate of these chains is evaluated: A1.A, A1.B, A6.E
    and J6.E are parked.

    NOTE (sound): D10 (M10) is the NE555 of the motor sound with the
    speed D/A at its current source (NETDEV_ATARI_MOTOR555,
    nl_atari_motor555.cpp). Its output also steps the flag generator A4
    through E4 for the length of the C1 one-shot after a hit, so the
    flag that lights up depends on the engine speed as on the board.
    The dividers B9/B8 (K9/K8) and the 7406 L10 are logic; the analog
    parts (summing, volume stage, screech, crunch, noise, LM380) are
    the driver's sound device, which reads B9.8, B9.11, B8.12,
    L10.12, B5.8, MN1.6, F3.8, L10.10 and K9.8, K9.11, K8.12, L10.2,
    K5.8, L10.4. On sheets 3 and 4, B8 pin 12 (QA) alone feeds R115
    and K8 pin 12 (QA) alone feeds R51 (pin 11 is unconnected on both
    7490s). The FREQUENCY pots (R94/R13,
    250K) are the RPOT parameters of the 555s, 62.5K chosen: the manual
    gives no setting. M10 pin 4 sits on 2 PLAYER (sheet 4): the engine
    of car II only runs in a two player game; L10.1/2 holds its screech
    capacitor and R4.1..3 -> L10.3/4 mutes speaker 2 on ATTRACT or not
    2 PLAYER (sheet 4, manual 3.4.24).
**********************************************************************/

#include "netlist/nl_dice_compat.h"

#include "nl_atari_carser.h"
#include "nl_atari_creditlatch.h"
#include "nl_atari_motor555.h"
#include "nl_atari_playtimer.h"

// F7 and P7 (82S123) drive TTL inputs only, which read a disabled output
// high: the open collector model drives them high while CE-bar is high.
#define CHIP_82S23(n) \
	setup.register_dev(NETLIB_NAME_STR_S(PROM_82S23), #n); \
	ALIAS(n.1, n.O0) ALIAS(n.2, n.O1) ALIAS(n.3, n.O2) ALIAS(n.4, n.O3) \
	ALIAS(n.5, n.O4) ALIAS(n.6, n.O5) ALIAS(n.7, n.O6) ALIAS(n.8, n.GND) \
	ALIAS(n.9, n.O7) ALIAS(n.10, n.A0) ALIAS(n.11, n.A1) ALIAS(n.12, n.A2) \
	ALIAS(n.13, n.A3) ALIAS(n.14, n.A4) ALIAS(n.15, n.CEQ) ALIAS(n.16, n.VCC)

#define CHIP_82S129(n) setup.register_dev(NETLIB_NAME_STR_S(PROM_74S287_DIP), n);

// chip and pin without quotes: the crystal clocks the sync chain and the car cascades
#define SYNC_CLOCK_TO(chip, pin)           NET_CSTR("main_clk.Q", #chip "." #pin)
#define CAR_I_COUNTER_CLOCK_TO(chip, pin)  NET_CSTR("main_clk.Q", #chip "." #pin)
#define CAR_II_COUNTER_CLOCK_TO(chip, pin) NET_CSTR("main_clk.Q", #chip "." #pin)
#define CAR_I_PIXEL_CLOCK_TO(chip, pin)    NET_CSTR("SER_I.CLKQ", #chip "." #pin)
#define CAR_II_PIXEL_CLOCK_TO(chip, pin)   NET_CSTR("SER_II.CLKQ", #chip "." #pin)
#define b7_555_desc_R K_OHM(39)
#define b7_555_desc_C U_FARAD(5)
#define c1_555_desc_R K_OHM(330)
#define c1_555_desc_C U_FARAD(0.1)
#define k7_555_desc_R K_OHM(39)
#define k7_555_desc_C U_FARAD(5)

NETLIST_START(crashnscore)
{
	atari_ttl::register_carser(setup);
	atari_ttl::register_creditlatch(setup);
	atari_ttl::register_motor555(setup);
	atari_ttl::register_playtimer(setup);

	SOLVER(Solver, 48000)
	PARAM(Solver.ACCURACY, 1e-4)
	PARAM(NETLIST.USE_DEACTIVATE, 1)

	ANALOG_INPUT(V5, 5)
	TTL_INPUT(high, 1)
	TTL_INPUT(low, 0)

#undef VCC
#undef GND
	ALIAS(VCC, V5)
#define VCC "V5", Q
#define GND "GND", Q

	MAINCLOCK(main_clk, 14318000)

	/* chips */

	CHIP("A1", 7404)
	CHIP("A2", 9316)
	CHIP("A3", 7400)
	CHIP("A4", 7493)
	PARAM(A4.COUNT_STARTUP, 0)
	CHIP("A5", 7474)
	CHIP("A6", 7404)
	CHIP("A7", 7474)
	CHIP("A8", 7474)
	CHIP("B1", 7430)
	CHIP("B2", 9316)
	CHIP("B3", 7474)
	CHIP("B4", 7485)
	CHIP("B5", 7400)
	CHIP("B6", 7410)
	CHIP_555_Mono(B7, b7_555_desc)
	CHIP("B8", 7490)
	CHIP("B9", 7492)
	CHIP_555_Mono(C1, c1_555_desc)
	CHIP("C2", 9316)
	CHIP("C3", 7404)
	CHIP("C4", 7420)
	CHIP("C6", 9316)
	CHIP("C7", 74107)
	CHIP("C8", 7402)
	CHIP("C9", 7400)
	CHIP("C10", 7404)
	CHIP("D1", 7493)
	PARAM(D1.COUNT_STARTUP, 0)
	// 256x4 82S129; the 0x200-byte ROM dump is overdumped, PROM_74S287 reads the first 0x100 bytes
	CHIP_82S129("D2")
	PARAM(D2.ROM, "004248.d2")
	PARAM(D2.FORCE_TRISTATE_LOGIC, 1)
	CHIP("D3", 7410)
	CHIP("D4", 7486)
	CHIP("D6", 9316)
	CHIP("D7", 7404)
	CHIP("D8", 7493)
	PARAM(D8.COUNT_STARTUP, 0)
	CHIP("D9", 7485)
	CHIP("DE1", 7474)
	CHIP("E1", 7493)
	PARAM(E1.COUNT_STARTUP, 0)
	// 256x4 82S129; the 0x200-byte ROM dump is overdumped, PROM_74S287 reads the first 0x100 bytes
	CHIP_82S129("E2")
	PARAM(E2.ROM, "004247.e2")
	PARAM(E2.FORCE_TRISTATE_LOGIC, 1)
	CHIP("E3", 74192)
	CHIP("E4", 7400)
	CHIP("E6", 7402)
	CHIP("E8", 7420)
	CHIP("E9", 74193)
	CHIP("E10", 7404)
	CHIP("F1", 7402)
	CHIP("F2", 74153)
	CHIP("F3", 7408)
	CHIP("F4", 7402)
	CHIP("F5", 74107)
	CHIP_82S23(F7)
	PARAM(F7.ROM, "003187.f7")
	CHIP("F8", 74193)
	CHIP("F9", 7400)
	CHIP("F10", 7410)
	CHIP("FH1", 74107)
	CHIP("H1", 9312)
	CHIP("H2", 7402)
	CHIP("H3", 7400)
	CHIP("H4", 9602)
	RES(H4_R1, 27000)
	CAP(H4_C1, U_FARAD(100))
	NET_C(H4_R1.1, V5)
	NET_C(H4_R1.2, H4.2)
	NET_C(H4_C1.1, H4.1)
	NET_C(H4_C1.2, H4.2)
	RES(H4_R2, 27000)
	CAP(H4_C2, U_FARAD(100))
	NET_C(H4_R2.1, V5)
	NET_C(H4_R2.2, H4.14)
	NET_C(H4_C2.1, H4.14)
	NET_C(H4_C2.2, H4.15)
	CHIP("H7", 7475)
	CHIP("H8", 74193)
	CHIP("H9", 7474)
	CHIP("H10", 7404)
	CHIP("J1", 7448)
	CHIP("J2", 9312)
	CHIP("J3", 7404)
	CHIP("J4", 7400)
	CHIP("J5", 7474)
	CHIP("J6", 7404)
	CHIP("J7", 7474)
	CHIP("J8", 7408)
	CHIP("J9", 7404)
	CHIP("K1", 74153)
	CHIP("K2", 74153)
	CHIP("K3", 7474)
	CHIP("K4", 7474)
	CHIP("K5", 7400)
	CHIP("K6", 7410)
	CHIP_555_Mono(K7, k7_555_desc)
	CHIP("K8", 7490)
	CHIP("K9", 7492)
	CHIP("L1", 7490)
	CHIP("L2", 7490)
	CHIP("L3", 7486)
	CHIP("L4", 7402)
	CHIP("L6", 9316)
	CHIP("L7", 74107)
	CHIP("L8", 7402)
	CHIP("L9", 7400)
	CHIP("L10", 7406)
	CHIP("M1", 7490)
	CHIP("M2", 7490)
	CHIP("M3", 7486)
	CHIP("M4", 7474)
	CHIP("M6", 9316)
	CHIP("M7", 7404)
	CHIP("M8", 7493)
	PARAM(M8.COUNT_STARTUP, 0)
	CHIP("M9", 7485)
	CHIP("MN1", 7408)
	CHIP("MN2", 74279)
	CHIP("N1", 7474)
	CHIP("N2", 74279)
	CHIP("N3", 7420)
	CHIP("N4", 7402)
	CHIP("N6", 7402)
	CHIP("N8", 7420)
	CHIP("N9", 74193)
	CHIP("N10", 7404)
	CHIP("P1", 74107)
	CHIP("P2", 7410)
	CHIP("P3", 7400)
	CHIP("P4", 74193)
	CHIP("P5", 74107)
	CHIP_82S23(P7)
	PARAM(P7.ROM, "003187.p7")
	CHIP("P8", 74193)
	CHIP("P9", 7400)
	CHIP("P10", 7490)
	CHIP("R1", 9602)
	RES(R1_R1, 33000)
	CAP(R1_C1, U_FARAD(100))
	NET_C(R1_R1.1, V5)
	NET_C(R1_R1.2, R1.2)
	NET_C(R1_C1.1, R1.1)
	NET_C(R1_C1.2, R1.2)
	RES(R1_R2, 33000)
	CAP(R1_C2, U_FARAD(100))
	NET_C(R1_R2.1, V5)
	NET_C(R1_R2.2, R1.14)
	NET_C(R1_C2.1, R1.14)
	NET_C(R1_C2.2, R1.15)
	CHIP("R2", 7474)
	CHIP("R3", 7404)
	CHIP("R4", 7432)
	CHIP("R7", 7475)
	CHIP("R8", 74193)
	CHIP("R9", 7474)
	NETDEV_DELAY(CAP6)
	NETDEV_PARAMI(CAP6, L_TO_H, 45)
	NETDEV_PARAMI(CAP6, H_TO_L, 45)
	NETDEV_DELAY(CAP17)
	NETDEV_PARAMI(CAP17, L_TO_H, 12)
	NETDEV_PARAMI(CAP17, H_TO_L, 12)
	NETDEV_DELAY(CAP46)
	NETDEV_PARAMI(CAP46, L_TO_H, 45)
	NETDEV_PARAMI(CAP46, H_TO_L, 45)
	NETDEV_DELAY(CAP58)
	NETDEV_PARAMI(CAP58, L_TO_H, 12)
	NETDEV_PARAMI(CAP58, H_TO_L, 12)
	NETDEV_DELAY(CAP70)
	NETDEV_PARAMI(CAP70, L_TO_H, 12)
	NETDEV_PARAMI(CAP70, H_TO_L, 12)

	/* E5/D5/C5 (N5/M5/L5) with the sprite PROM F6 (P6), CAP40 (CAP2) and the
	pixel serializer H5 (R5) are one device. The board still connects the
	load data, the clear, the PROM address A1..A8, the window strobe and
	the outputs; strobe, A0, the select and the data lines are internal. */
	setup.register_dev(pstring(atari_ttl::CAR_SERIALIZER), "SER_I");
	ALIAS(E5.2, SER_I.CLK)
	ALIAS(E5.1, SER_I.CLRQ)
	ALIAS(E5.9, SER_I.LOADQ)
	ALIAS(E5.3, SER_I.A)
	ALIAS(E5.4, SER_I.B)
	ALIAS(E5.5, SER_I.C)
	ALIAS(E5.6, SER_I.D)
	ALIAS(E5.15, SER_I.RC0)
	ALIAS(C5.15, SER_I.RC2)
	ALIAS(F6.22, SER_I.A1)
	ALIAS(F6.23, SER_I.A2)
	ALIAS(F6.1, SER_I.A3)
	ALIAS(F6.2, SER_I.A4)
	ALIAS(F6.3, SER_I.A5)
	ALIAS(F6.4, SER_I.A6)
	ALIAS(F6.5, SER_I.A7)
	ALIAS(F6.6, SER_I.A8)
	ALIAS(H5.10, SER_I.G)
	ALIAS(H5.15, SER_I.Y)
	ALIAS(H5.14, SER_I.YQ)
	ALIAS(SER_I.16, SER_I.VCC)
	ALIAS(SER_I.8, SER_I.GND)
	CONNECTION(VCC, "SER_I", 16)
	CONNECTION(GND, "SER_I", 8)
	PARAM(SER_I.ROM, "003186.f6")
	// CAP40 and CAP2 are both 100 pF: the delay is the same for both cars
	// the chain behind A1.2: A1.B tPHL 15 ns and A6.E tPLH 22 ns. The pixel
	// clock is high from the counting edge for 27.9 ns: A1.B tPLH 22 ns and
	// A6.E tPHL 15 ns behind the falling crystal edge 34.9 ns later.
	PARAM(SER_I.CLK_DELAY, 37.0)
	PARAM(SER_I.CLK_HIGH, 27.9)

	setup.register_dev(pstring(atari_ttl::CAR_SERIALIZER), "SER_II");
	ALIAS(N5.2, SER_II.CLK)
	ALIAS(N5.1, SER_II.CLRQ)
	ALIAS(N5.9, SER_II.LOADQ)
	ALIAS(N5.3, SER_II.A)
	ALIAS(N5.4, SER_II.B)
	ALIAS(N5.5, SER_II.C)
	ALIAS(N5.6, SER_II.D)
	ALIAS(N5.15, SER_II.RC0)
	ALIAS(L5.15, SER_II.RC2)
	ALIAS(P6.22, SER_II.A1)
	ALIAS(P6.23, SER_II.A2)
	ALIAS(P6.1, SER_II.A3)
	ALIAS(P6.2, SER_II.A4)
	ALIAS(P6.3, SER_II.A5)
	ALIAS(P6.4, SER_II.A6)
	ALIAS(P6.5, SER_II.A7)
	ALIAS(P6.6, SER_II.A8)
	ALIAS(R5.10, SER_II.G)
	ALIAS(R5.15, SER_II.Y)
	ALIAS(R5.14, SER_II.YQ)
	ALIAS(SER_II.16, SER_II.VCC)
	ALIAS(SER_II.8, SER_II.GND)
	CONNECTION(VCC, "SER_II", 16)
	CONNECTION(GND, "SER_II", 8)
	PARAM(SER_II.ROM, "003186.p6")
	// the same chain with J6.E
	PARAM(SER_II.CLK_DELAY, 37.0)
	PARAM(SER_II.CLK_HIGH, 27.9)
	CHIP("CARGASAND", 7408)


	// the "Q" latch of the coin circuit (nl_atari_creditlatch.cpp)
	setup.register_dev(pstring(atari_ttl::CREDIT_LATCH), "LATCH");
	ALIAS(LATCH.1, LATCH.HOLD)
	ALIAS(LATCH.2, LATCH.COIN1n)
	ALIAS(LATCH.3, LATCH.Q)
	NET_C(LATCH.VCC, V5)
	NET_C(LATCH.GND, GND)
	/* power pins (not drawn on the schematic) */
	CONNECTION(VCC, "A1", 14)
	CONNECTION(GND, "A1", 7)
	CONNECTION(VCC, "A2", 16)
	CONNECTION(GND, "A2", 8)
	CONNECTION(VCC, "A3", 14)
	CONNECTION(GND, "A3", 7)
	CONNECTION(VCC, "A4", 5)
	CONNECTION(GND, "A4", 10)
	CONNECTION(VCC, "A5", 14)
	CONNECTION(GND, "A5", 7)
	CONNECTION(VCC, "A6", 14)
	CONNECTION(GND, "A6", 7)
	CONNECTION(VCC, "A7", 14)
	CONNECTION(GND, "A7", 7)
	CONNECTION(VCC, "A8", 14)
	CONNECTION(GND, "A8", 7)
	CONNECTION(VCC, "B1", 14)
	CONNECTION(GND, "B1", 7)
	CONNECTION(VCC, "B2", 16)
	CONNECTION(GND, "B2", 8)
	CONNECTION(VCC, "B3", 14)
	CONNECTION(GND, "B3", 7)
	CONNECTION(VCC, "B4", 16)
	CONNECTION(GND, "B4", 8)
	CONNECTION(VCC, "B5", 14)
	CONNECTION(GND, "B5", 7)
	CONNECTION(VCC, "B6", 14)
	CONNECTION(GND, "B6", 7)
	CONNECTION(VCC, "B8", 5)
	CONNECTION(GND, "B8", 10)
	CONNECTION(VCC, "B9", 5)
	CONNECTION(GND, "B9", 10)
	CONNECTION(VCC, "C2", 16)
	CONNECTION(GND, "C2", 8)
	CONNECTION(VCC, "C3", 14)
	CONNECTION(GND, "C3", 7)
	CONNECTION(VCC, "C4", 14)
	CONNECTION(GND, "C4", 7)
	CONNECTION(VCC, "C6", 16)
	CONNECTION(GND, "C6", 8)
	CONNECTION(VCC, "C7", 14)
	CONNECTION(GND, "C7", 7)
	CONNECTION(VCC, "C8", 14)
	CONNECTION(GND, "C8", 7)
	CONNECTION(VCC, "C9", 14)
	CONNECTION(GND, "C9", 7)
	CONNECTION(VCC, "C10", 14)
	CONNECTION(GND, "C10", 7)
	CONNECTION(VCC, "D1", 5)
	CONNECTION(GND, "D1", 10)
	CONNECTION(VCC, "D3", 14)
	CONNECTION(GND, "D3", 7)
	CONNECTION(VCC, "D4", 14)
	CONNECTION(GND, "D4", 7)
	CONNECTION(VCC, "D6", 16)
	CONNECTION(GND, "D6", 8)
	CONNECTION(VCC, "D7", 14)
	CONNECTION(GND, "D7", 7)
	CONNECTION(VCC, "D8", 5)
	CONNECTION(GND, "D8", 10)
	CONNECTION(VCC, "D9", 16)
	CONNECTION(GND, "D9", 8)
	CONNECTION(VCC, "DE1", 14)
	CONNECTION(GND, "DE1", 7)
	CONNECTION(VCC, "E1", 5)
	CONNECTION(GND, "E1", 10)
	CONNECTION(VCC, "E3", 16)
	CONNECTION(GND, "E3", 8)
	CONNECTION(VCC, "E4", 14)
	CONNECTION(GND, "E4", 7)
	CONNECTION(VCC, "E6", 14)
	CONNECTION(GND, "E6", 7)
	CONNECTION(VCC, "E8", 14)
	CONNECTION(GND, "E8", 7)
	CONNECTION(VCC, "E9", 16)
	CONNECTION(GND, "E9", 8)
	CONNECTION(VCC, "E10", 14)
	CONNECTION(GND, "E10", 7)
	CONNECTION(VCC, "F1", 14)
	CONNECTION(GND, "F1", 7)
	CONNECTION(VCC, "F2", 16)
	CONNECTION(GND, "F2", 8)
	CONNECTION(VCC, "F3", 14)
	CONNECTION(GND, "F3", 7)
	CONNECTION(VCC, "F4", 14)
	CONNECTION(GND, "F4", 7)
	CONNECTION(VCC, "F5", 14)
	CONNECTION(GND, "F5", 7)
	CONNECTION(VCC, "F8", 16)
	CONNECTION(GND, "F8", 8)
	CONNECTION(VCC, "F9", 14)
	CONNECTION(GND, "F9", 7)
	CONNECTION(VCC, "F10", 14)
	CONNECTION(GND, "F10", 7)
	CONNECTION(VCC, "FH1", 14)
	CONNECTION(GND, "FH1", 7)
	CONNECTION(VCC, "H1", 16)
	CONNECTION(GND, "H1", 8)
	CONNECTION(VCC, "H2", 14)
	CONNECTION(GND, "H2", 7)
	CONNECTION(VCC, "H3", 14)
	CONNECTION(GND, "H3", 7)
	CONNECTION(VCC, "H4", 16)
	CONNECTION(GND, "H4", 8)
	CONNECTION(VCC, "H7", 5)
	CONNECTION(GND, "H7", 12)
	CONNECTION(VCC, "H8", 16)
	CONNECTION(GND, "H8", 8)
	CONNECTION(VCC, "H9", 14)
	CONNECTION(GND, "H9", 7)
	CONNECTION(VCC, "H10", 14)
	CONNECTION(GND, "H10", 7)
	CONNECTION(VCC, "J1", 16)
	CONNECTION(GND, "J1", 8)
	CONNECTION(VCC, "J2", 16)
	CONNECTION(GND, "J2", 8)
	CONNECTION(VCC, "J3", 14)
	CONNECTION(GND, "J3", 7)
	CONNECTION(VCC, "J4", 14)
	CONNECTION(GND, "J4", 7)
	CONNECTION(VCC, "J5", 14)
	CONNECTION(GND, "J5", 7)
	CONNECTION(VCC, "J6", 14)
	CONNECTION(GND, "J6", 7)
	CONNECTION(VCC, "J7", 14)
	CONNECTION(GND, "J7", 7)
	CONNECTION(VCC, "J8", 14)
	CONNECTION(GND, "J8", 7)
	CONNECTION(VCC, "J9", 14)
	CONNECTION(GND, "J9", 7)
	CONNECTION(VCC, "K1", 16)
	CONNECTION(GND, "K1", 8)
	CONNECTION(VCC, "K2", 16)
	CONNECTION(GND, "K2", 8)
	CONNECTION(VCC, "K3", 14)
	CONNECTION(GND, "K3", 7)
	CONNECTION(VCC, "K4", 14)
	CONNECTION(GND, "K4", 7)
	CONNECTION(VCC, "K5", 14)
	CONNECTION(GND, "K5", 7)
	CONNECTION(VCC, "K6", 14)
	CONNECTION(GND, "K6", 7)
	CONNECTION(VCC, "K8", 5)
	CONNECTION(GND, "K8", 10)
	CONNECTION(VCC, "K9", 5)
	CONNECTION(GND, "K9", 10)
	CONNECTION(VCC, "L1", 5)
	CONNECTION(GND, "L1", 10)
	CONNECTION(VCC, "L2", 5)
	CONNECTION(GND, "L2", 10)
	CONNECTION(VCC, "L3", 14)
	CONNECTION(GND, "L3", 7)
	CONNECTION(VCC, "L4", 14)
	CONNECTION(GND, "L4", 7)
	CONNECTION(VCC, "L6", 16)
	CONNECTION(GND, "L6", 8)
	CONNECTION(VCC, "L7", 14)
	CONNECTION(GND, "L7", 7)
	CONNECTION(VCC, "L8", 14)
	CONNECTION(GND, "L8", 7)
	CONNECTION(VCC, "L9", 14)
	CONNECTION(GND, "L9", 7)
	CONNECTION(VCC, "L10", 14)
	CONNECTION(GND, "L10", 7)
	CONNECTION(VCC, "M1", 5)
	CONNECTION(GND, "M1", 10)
	CONNECTION(VCC, "M2", 5)
	CONNECTION(GND, "M2", 10)
	CONNECTION(VCC, "M3", 14)
	CONNECTION(GND, "M3", 7)
	CONNECTION(VCC, "M4", 14)
	CONNECTION(GND, "M4", 7)
	CONNECTION(VCC, "M6", 16)
	CONNECTION(GND, "M6", 8)
	CONNECTION(VCC, "M7", 14)
	CONNECTION(GND, "M7", 7)
	CONNECTION(VCC, "M8", 5)
	CONNECTION(GND, "M8", 10)
	CONNECTION(VCC, "M9", 16)
	CONNECTION(GND, "M9", 8)
	CONNECTION(VCC, "MN1", 14)
	CONNECTION(GND, "MN1", 7)
	CONNECTION(VCC, "MN2", 16)
	CONNECTION(GND, "MN2", 8)
	CONNECTION(VCC, "N1", 14)
	CONNECTION(GND, "N1", 7)
	CONNECTION(VCC, "N2", 16)
	CONNECTION(GND, "N2", 8)
	CONNECTION(VCC, "N3", 14)
	CONNECTION(GND, "N3", 7)
	CONNECTION(VCC, "N4", 14)
	CONNECTION(GND, "N4", 7)
	CONNECTION(VCC, "N6", 14)
	CONNECTION(GND, "N6", 7)
	CONNECTION(VCC, "N8", 14)
	CONNECTION(GND, "N8", 7)
	CONNECTION(VCC, "N9", 16)
	CONNECTION(GND, "N9", 8)
	CONNECTION(VCC, "N10", 14)
	CONNECTION(GND, "N10", 7)
	CONNECTION(VCC, "P1", 14)
	CONNECTION(GND, "P1", 7)
	CONNECTION(VCC, "P2", 14)
	CONNECTION(GND, "P2", 7)
	CONNECTION(VCC, "P3", 14)
	CONNECTION(GND, "P3", 7)
	CONNECTION(VCC, "P4", 16)
	CONNECTION(GND, "P4", 8)
	CONNECTION(VCC, "P5", 14)
	CONNECTION(GND, "P5", 7)
	CONNECTION(VCC, "P8", 16)
	CONNECTION(GND, "P8", 8)
	CONNECTION(VCC, "P9", 14)
	CONNECTION(GND, "P9", 7)
	CONNECTION(VCC, "P10", 5)
	CONNECTION(GND, "P10", 10)
	CONNECTION(VCC, "R1", 16)
	CONNECTION(GND, "R1", 8)
	CONNECTION(VCC, "R2", 14)
	CONNECTION(GND, "R2", 7)
	CONNECTION(VCC, "R3", 14)
	CONNECTION(GND, "R3", 7)
	CONNECTION(VCC, "R4", 14)
	CONNECTION(GND, "R4", 7)
	CONNECTION(VCC, "R7", 5)
	CONNECTION(GND, "R7", 12)
	CONNECTION(VCC, "R8", 16)
	CONNECTION(GND, "R8", 8)
	CONNECTION(VCC, "R9", 14)
	CONNECTION(GND, "R9", 7)
	CONNECTION(VCC, "CARGASAND", 14)
	CONNECTION(GND, "CARGASAND", 7)


	/* undrawn inputs: tie-offs (float-high emulation / inactive states) */
	NET_C(high.Q, A1.11, A1.13, C10.1, C10.9, C10.11, J9.5, J9.9, J9.11, J9.13, A8.1, A8.13, DE1.1, DE1.4, R2.10, R2.13, F2.15, FH1.10, MN2.1, MN2.2, MN2.3, MN2.5, MN2.6, MN2.10, MN2.11, MN2.12, R1.3, R1.5)
	NET_C(low.Q, DE1.2, DE1.3, D4.1, D4.2, D4.12, D4.13, F2.10, F2.11, F2.12, F2.13, FH1.8, FH1.9, FH1.11, L4.5, L4.6, CARGASAND.9, CARGASAND.10, CARGASAND.12, CARGASAND.13, MN1.12, MN1.13, R4.4, R4.5, B8.6, B8.7, K8.6, K8.7, R1.4)
	/* PROM power */
	CONNECTION(VCC, "D2", 16)
	CONNECTION(GND, "D2", 8)
	CONNECTION(VCC, "E2", 16)
	CONNECTION(GND, "E2", 8)
	CONNECTION(VCC, "F7", 16)
	CONNECTION(GND, "F7", 8)
	CONNECTION(VCC, "P7", 16)
	CONNECTION(GND, "P7", 8)
	/* power of the chips of the car position counters and pixel serializers */

	NET_C(high.VCC, V5)
	NET_C(high.GND, GND)
	NET_C(low.VCC, V5)
	NET_C(low.GND, GND)
	/* input device and clock power */
	NET_C(W1_A.VCC, V5)
	NET_C(W1_A.GND, GND)
	NET_C(W1_B.VCC, V5)
	NET_C(W1_B.GND, GND)
	NET_C(W2_A.VCC, V5)
	NET_C(W2_A.GND, GND)
	NET_C(W2_B.VCC, V5)
	NET_C(W2_B.GND, GND)
	NET_C(GAS1.VCC, V5)
	NET_C(GAS1.GND, GND)
	NET_C(GAS2.VCC, V5)
	NET_C(GAS2.GND, GND)
	NET_C(BARRIER.VCC, V5)
	NET_C(BARRIER.GND, GND)
	NET_C(COINSW.VCC, V5)
	NET_C(COINSW.GND, GND)
	NET_C(COIN2SW.VCC, V5)
	NET_C(COIN2SW.GND, GND)
	NET_C(START1_SW.VCC, V5)
	NET_C(START1_SW.GND, GND)
	NET_C(START2_SW.VCC, V5)
	NET_C(START2_SW.GND, GND)
	NET_C(SW2B0.1, GND)
	NET_C(SW2B0.2, V5)
	NET_C(SW2B1.1, GND)
	NET_C(SW2B1.2, V5)
	NET_C(SW2B2.1, GND)
	NET_C(SW2B2.2, V5)
	NET_C(SW2B3.1, GND)
	NET_C(SW2B3.2, V5)

	/* D10/M10: the NE555 astables of the motor sound with the speed D/A at
	their current source (nl_atari_motor555.cpp), see the NOTE at the top */
	setup.register_dev(pstring(atari_ttl::MOTOR_555), "D10");
	ALIAS(D10.3, D10.Q)
	ALIAS(D10.4, D10.RESET)
	NET_C(D10.RESET, high.Q)
	setup.register_dev(pstring(atari_ttl::MOTOR_555), "M10");
	ALIAS(M10.3, M10.Q)
	ALIAS(M10.4, M10.RESET)

	/* R10: the NE555 astable which times a game (nl_atari_playtimer.cpp) */
	setup.register_dev(pstring(atari_ttl::PLAY_TIMER), "R10");
	ALIAS(R10.3, R10.Q)
	ALIAS(R10.4, R10.RESET)
	ALIAS(R10.8, R10.VCC)
	ALIAS(R10.1, R10.GND)
	NET_C(R10.VCC, V5)
	NET_C(R10.GND, GND)
	PARAM(R10.RA, K_OHM(100))       // R5
	PARAM(R10.RB, K_OHM(100))       // R11
	PARAM(R10.RPOT, M_OHM(1))       // R4, GAME TIME
	PARAM(R10.RPOT_DIS, M_OHM(1))
	PARAM(R10.C, U_FARAD(10))       // C5
	PARAM(R10.VD, 0.45)             // D3

	/* player inputs (wired in the connection section below) */
	LOGIC_INPUT(W1_A)
	LOGIC_INPUT(W1_B)
	LOGIC_INPUT(W2_A)
	LOGIC_INPUT(W2_B)
	LOGIC_INPUT(GAS1)
	PARAM(GAS1.IN, 1)
	LOGIC_INPUT(GAS2)
	PARAM(GAS2.IN, 1)
	LOGIC_INPUT(BARRIER)
	LOGIC_INPUT(COINSW)
	LOGIC_INPUT(COIN2SW)
	/* owner options (manual 2.4/3.3.4): coinage slide switch S1, bonus credit pack S2 */
	SWITCH2(SW2B0)
	SWITCH2(SW2B1)
	SWITCH2(SW2B2)
	SWITCH2(SW2B3)
	SWITCH2(COINAGESW)
	TTL_7404_INVERT(COININV, COINSW.Q)
	TTL_7404_INVERT(COIN2INV, COIN2SW.Q)

	// Start push buttons: N.O. switches to ground pulled up to +5V (R55/R54), active low
	LOGIC_INPUT(START1_SW)
	PARAM(START1_SW.IN, 1)
	LOGIC_INPUT(START2_SW)
	PARAM(START2_SW.IN, 1)
	/* signals */
	#define N_1H          "A2", 14
	#define N_4H          "A2", 12
	#define N_8H          "A2", 11
	#define N_16H         "C2", 14
	#define N_32H         "C2", 13
	#define N_64H         "C2", 12
	#define N_128H        "C2", 11
	#define N_256H        "B2", 14
	#define N_512H        "B2", 13
	#define N_HRESETn     "A3", 8
	#define N_VRESETn     "B3", 5
	#define N_VRESET      "B3", 6
	#define N_VSYNC       "F1", 10
	#define N_VSYNCn      "F1", 13
	#define N_1V          "E1", 12
	#define N_2V          "E1", 9
	#define N_4V          "E1", 8
	#define N_8V          "E1", 11
	#define N_16V         "D1", 12
	#define N_32V         "D1", 9
	#define N_64V         "D1", 8
	#define N_128V        "D1", 11
	#define N_256V        "FH1", 3
	#define N_256Vn       "FH1", 2
	#define N_VCLOCKn     "C4", 8
	#define N_128Vn       "A1", 8  // wrong on diagram
	#define N_32Hn        "J3", 4
	#define N_1Hn         "J3", 2
	#define N_512Hn       "C3", 12
	#define N_128Hn       "C3", 10
	#define N_64Hn        "C3", 8
	#define N_256Hn       "C3", 4
	#define N_8Vn         "A1", 6
	#define N_HSYNC       "B3", 8
	#define N_OBJ0        "D2", 12
	#define N_OBJ1        "D2", 11
	#define N_OBJ2        "D2", 10
	#define N_OBJ3        "D2", 9
	#define N_SHAPES      "K3", 9
	#define N_FLAGSn      "H3", 6
	#define N_FLAGS       "J3", 8
	#define N_BARRIERSn   "H3", 11
	#define N_SLICKSn     "H3", 3
	#define N_CARIPLUSSLICKS "J4", 11
	#define N_CARIIPLUSSLICKS "J4", 3
	#define N_BARRIERVIDEO "R3", 12
	#define N_BBFI        "F4", 13
	#define N_BBFII       "F4", 10
	#define N_SCOREWINDOW "F1", 1
	#define N_WHITESCORE  "H2", 4
	#define N_BLACKSCOREn "H3", 8
	#define N_HIT1        "H4", 6
	#define N_HIT1n       "H4", 7
	#define N_HIT2        "H4", 10
	#define N_HIT2n       "H4", 9
	#define N_HIT         "D4", 6
	#define N_SA          "E4", 3
	#define N_SB          "E4", 6
	#define N_WHITEFLAG   "C3", 2
	#define N_BLACKFLAGS  "N4", 13
	#define N_BLACKFLAGSn "R3", 10
	#define N_FC          "C1", 3
	#define N_CARRESETI   "M4", 5
	#define N_CARRESET2   "N4", 10
	#define N_COIN        "P3", 8
	#define N_COIN1n      "A7", 9
	#define N_1CRSTARTn   "K4", 8
	#define N_2CRSTARTn   "K4", 6
	#define N_2PLAYERn    "M4", 9
	#define N_2PLAYER     "M4", 8
	#define N_STARTn      "C10", 4
	#define N_START       "K5", 3
	#define N_ATTRACTn    "J7", 5
	#define N_ATTRACT     "J7", 6
	#define N_ATTRACTI    "C10", 12
	#define N_GT1         "P10", 9
	#define N_GT2         "P10", 8
	#define N_ENDGAME     "P10", 11
	#define N_ENDGAMEn    "N10", 10
	#define N_FLASHn      "F10", 8
	#define N_2CREDITn    "N4",4
	#define N_1OR2CREDIT  "P3", 3
	#define N_1OR2CREDITn "R3", 6
	#define N_Qn          "LATCH", 3
	#define N_Q           "E10", 10
	#define N_BG1n        "N1", 5
	#define N_BG2n        "N1", 9
	#define N_BONUSCOIN   "P3", 6
	#define N_R0I         "F8", 6  // R for rotation
	#define N_R1I         "F8", 7
	#define N_R2I         "H8", 3
	#define N_R3I         "H8", 2
	#define N_R4I         "H8", 6
	#define N_D1I         "H7", 16 // D for direction (latched rotation)
	#define N_D2I         "H7", 15
	#define N_D3I         "H7", 10
	#define N_D4I         "H7", 9
	#define N_1FI         "D8", 12 // F for frame
	#define N_2FI         "D8", 9
	#define N_4FI         "D8", 8
	#define N_8FI         "D8", 11
	#define N_16FIn       "C7", 6
	#define N_SPEED1I     "E9", 3
	#define N_SPEED2I     "E9", 2
	#define N_SPEED3I     "E9", 6
	#define N_SPEED4I     "E9", 7
	#define N_SPEED5I     "C7", 3
	#define N_SPEED5In    "C7", 2
	#define N_STOPI       "C9", 6
	#define N_GOI         "D9", 5
	#define N_SKIDI       "B7", 3
	#define N_SKIDIn      "D7", 10
	#define N_CRASHSEQIn  "A5", 9
	#define N_CRASHIn     "B5", 8
	#define N_VRESETIn    "A6", 10
	#define N_L0I         "D6", 13 // L for line
	#define N_L1I         "D6", 12
	#define N_L2I         "D6", 11
	#define N_CARRESETIn  "A6", 2
	#define N_128CVI      "F5", 5
	#define N_VTCIn       "B6", 6 // Vertical Terminal Count
	#define N_VTCI        "A6", 6
	#define N_CARWINDOWIn "B6", 8
	#define N_CARI        "F5", 3
	#define N_CARIn       "F5", 2
	#define N_MFI         "D10", 3
	#define N_R0II        "P8", 6
	#define N_R1II        "P8", 7
	#define N_R2II        "R8", 3
	#define N_R3II        "R8", 2
	#define N_R4II        "R8", 6
	#define N_D1II        "R7", 16
	#define N_D2II        "R7", 15
	#define N_D3II        "R7", 10
	#define N_D4II        "R7", 9
	#define N_1FII        "M8", 12
	#define N_2FII        "M8", 9
	#define N_4FII        "M8", 8
	#define N_8FII        "M8", 11
	#define N_16FIIn      "L7", 6
	#define N_SPEED1II    "N9", 3
	#define N_SPEED2II    "N9", 2
	#define N_SPEED3II    "N9", 6
	#define N_SPEED4II    "N9", 7
	#define N_SPEED5II    "L7", 3
	#define N_SPEED5IIn   "L7", 2
	#define N_STOPII      "L9", 6
	#define N_GOII        "M9", 5
	#define N_SKIDII      "K7", 3
	#define N_SKIDIIn     "M7", 10
	#define N_CRASHSEQIIn "J5", 9
	#define N_CRASHIIn    "K5", 8
	#define N_VRESETIIn   "J6", 10
	#define N_L0II        "M6", 13
	#define N_L1II        "M6", 12
	#define N_L2II        "M6", 11
	#define N_CARRESETIIn "J6", 2
	#define N_128CVII     "P5", 5
	#define N_VTCIIn      "K6", 6
	#define N_VTCII       "J6", 6
	#define N_CARWINDOWIIn "K6", 8
	#define N_CARII       "P5", 3
	#define N_CARIIn      "P5", 2
	/* video output (manual 3.4.19, sheet 1): R23 (1.5K) from the gray gate
	C4, R33 (220) from the bright white gate P2, and pull-up R24 (470 to
	+5V) meet at the output node. On the board C8 and D12 pull that node
	down to the sync level and C9 leads to the monitor; here sync goes to
	the monitor's own input and RVIDEO_TERM stands in for the monitor load. */
	CONNECTION(N_VSYNC, "C8", 8)
	CONNECTION(N_HSYNC, "C8", 9)
	RES(R23, 1500)
	RES(R33, 220)
	RES(R24, 470)
	RES(RVIDEO_TERM, RES_K(10))
	NET_CSTR("C4.6", "R23.1")
	NET_CSTR("P2.6", "R33.1")
	NET_C(R23.2, R33.2, R24.2, RVIDEO_TERM.1)
	NET_C(R24.1, V5)
	NET_C(RVIDEO_TERM.2, GND)
	ALIAS(VIDEO_OUT, RVIDEO_TERM.1)
	ALIAS(COMPOSITE_SYNC, C8.10)

	/* wiring */
	// the clock inverters have no consumer: park them. The crystal takes
	// the place of A1.2: shifted by the delay of A1.A, its rising edges
	// are those of the inverter's output.
	CONNECTION(GND, "A1", 1)
	CONNECTION(GND, "A1", 3)
	// A1.A tPLH 22 ns and half a clock period 34.9 ns
	PARAM(main_clk.OFFSET, 56.9E-9)
	CONNECTION(GND, "A2", 3)
	CONNECTION(GND, "A2", 4)
	CONNECTION(VCC, "A2", 5)
	CONNECTION(GND, "A2", 6)
	CONNECTION(N_HRESETn, "A2", 9)
	CONNECTION(VCC, "A2", 7)
	CONNECTION(VCC, "A2", 10)
	SYNC_CLOCK_TO(A2, 2)
	CONNECTION(VCC, "A2", 1)
	CONNECTION(VCC, "C2", 3)
	CONNECTION(VCC, "C2", 4)
	CONNECTION(VCC, "C2", 5)
	CONNECTION(GND, "C2", 6)
	CONNECTION(N_HRESETn, "C2", 9)
	CONNECTION("A2", 15, "C2", 7)
	CONNECTION(VCC, "C2", 10)
	SYNC_CLOCK_TO(C2, 2)
	CONNECTION(VCC, "C2", 1)
	CONNECTION(GND, "B2", 3)
	CONNECTION(GND, "B2", 4)
	CONNECTION(VCC, "B2", 5)
	CONNECTION(VCC, "B2", 6)
	CONNECTION(N_HRESETn, "B2", 9)
	CONNECTION("A2", 15, "B2", 7)
	CONNECTION("C2", 15, "B2", 10)
	SYNC_CLOCK_TO(B2, 2)
	CONNECTION(VCC, "B2", 1)
	CONNECTION("A2", 15, "A3", 9)
	CONNECTION("B2", 15, "A3", 10)
	CONNECTION(N_256V, "D3", 13)
	CONNECTION(N_4V, "D3", 1)
	CONNECTION(N_2V, "D3", 2)
	CONNECTION(VCC, "B3", 4)
	CONNECTION("D3", 12, "B3", 2)
	CONNECTION(N_512H, "B3", 3)
	CONNECTION(VCC, "B3", 1)
	CONNECTION(N_4V, "F1", 8)
	CONNECTION(N_VSYNCn, "F1", 9)
	CONNECTION(N_VSYNC, "F1", 11)
	CONNECTION(N_VRESET, "F1", 12)
	CONNECTION(N_VRESET, "E1", 2)
	CONNECTION(N_VRESET, "E1", 3)
	CONNECTION(N_512H, "E1", 14)
	CONNECTION(N_1V, "E1", 1)
	CONNECTION(N_VRESET, "D1", 2)
	CONNECTION(N_VRESET, "D1", 3)
	CONNECTION(N_8V, "D1", 14)
	CONNECTION(N_16V, "D1", 1)
	CONNECTION(VCC, "FH1", 1)
	CONNECTION(N_128V, "FH1", 12)
	CONNECTION(VCC, "FH1", 4)
	CONNECTION(N_VRESETn, "FH1", 13)
	CONNECTION(N_VSYNCn, "C4", 13)
	CONNECTION(N_HSYNC, "C4", 12)
	CONNECTION(N_256Vn, "C4", 10)
	CONNECTION(N_16H, "C4", 9)
	CONNECTION(N_256H, "A3", 4)
	CONNECTION(N_64H, "A3", 5)
	CONNECTION("A3", 6, "B3", 10)
	CONNECTION(N_512H, "B3", 12)
	CONNECTION(N_256H, "B3", 11)
	CONNECTION(VCC, "B3", 13)
	CONNECTION(N_128V, "A1", 9)
	CONNECTION(N_32H, "J3", 3)
	CONNECTION(N_1H, "J3", 1)
	CONNECTION(N_512H, "C3", 13)
	CONNECTION(N_128H, "C3", 11)
	CONNECTION(N_64H, "C3", 9)
	CONNECTION(N_256H, "C3", 3)
	CONNECTION(N_64V, "C3", 5)
	CONNECTION(N_8V, "A1", 5)
	CONNECTION(N_32H, "D2", 5)
	CONNECTION(N_64H, "D2", 6)
	CONNECTION(N_128H, "D2", 7)
	CONNECTION(N_256H, "D2", 4)
	CONNECTION(N_16V, "D2", 3)
	CONNECTION(N_32V, "D2", 2)
	CONNECTION(N_64V, "D2", 1)
	CONNECTION(N_128V, "D2", 15)
	CONNECTION(GND, "D2", 13)
	CONNECTION(GND, "D2", 14)
	CONNECTION(N_16H, "E2", 5)
	CONNECTION(N_1V, "E2", 6)
	CONNECTION(N_2V, "E2", 7)
	CONNECTION(N_4V, "E2", 4)
	CONNECTION(N_OBJ0, "E2", 3)
	CONNECTION(N_OBJ1, "E2", 2)
	CONNECTION(N_OBJ2, "E2", 1)
	CONNECTION(N_OBJ3, "E2", 15)
	CONNECTION(GND, "E2", 13)
	CONNECTION(GND, "E2", 14)
	CONNECTION(N_512Hn, "F2", 1)
	CONNECTION("E2", 12, "F2", 6)
	CONNECTION("E2", 11, "F2", 5)
	CONNECTION("E2", 10, "F2", 4)
	CONNECTION("E2", 9, "F2", 3)
	CONNECTION(N_4H, "F2", 14)
	CONNECTION(N_8H, "F2", 2)
	CONNECTION(VCC, "K3", 10)
	CONNECTION("F2", 7, "K3", 12)
	CONNECTION(N_1Hn, "K3", 11)
	CONNECTION(N_8V, "K3", 13)
	CONNECTION(N_OBJ3, "J3", 11)
	CONNECTION("J3", 10, "H3", 5)
	CONNECTION(N_SHAPES, "H3", 4)
	CONNECTION(N_FLAGSn, "J3", 9)
	CONNECTION(N_OBJ1, "D3", 3)
	CONNECTION(N_OBJ2, "D3", 4)
	CONNECTION(N_OBJ3, "D3", 5)
	CONNECTION("D3", 6, "J3", 13)
	CONNECTION(N_SHAPES, "H3", 1)
	CONNECTION("J3", 12, "H3", 2)
	CONNECTION(N_CARIn, "J4", 13)
	CONNECTION(N_SLICKSn, "J4", 12)
	CONNECTION(N_SLICKSn, "J4", 2)
	CONNECTION(N_CARIIn, "J4", 1)
	CONNECTION("J3", 12, "H2", 2)
	CONNECTION("J3", 10, "H2", 3)
	CONNECTION(N_SHAPES, "H3", 12)
	CONNECTION("H2", 1, "H3", 13)
	CONNECTION(N_Qn, "L8", 9)
	CONNECTION(N_ATTRACTn, "L8", 8)
	CONNECTION("L8", 10, "J8", 12)
	NET_C(BARRIER.Q, J8.13)
	CONNECTION(VCC, "J7", 10)
	CONNECTION("J7", 8, "J7", 12)
	CONNECTION("J8", 11, "J7", 11)
	CONNECTION(N_Q, "J7", 13)
	CONNECTION(N_BARRIERSn, "F3", 2)
	CONNECTION("J7", 9, "F3", 1)
	CONNECTION("F3", 3, "F4", 6)
	CONNECTION("J7", 8, "F4", 5)
	CONNECTION("F4", 4, "R3", 13)
	CONNECTION("F4", 4, "F4", 3)
	CONNECTION(N_BLACKFLAGS, "F4", 2)
	CONNECTION(N_HIT1, "F4", 11)
	CONNECTION("F4", 1, "F4", 12)
	CONNECTION("F4", 1, "F4", 8)
	CONNECTION(N_HIT2, "F4", 9)
	CONNECTION(N_CARI, "J4", 4)
	CONNECTION(N_WHITEFLAG, "J4", 5)
	CONNECTION(N_WHITEFLAG, "J4", 9)
	CONNECTION(N_CARII, "J4", 10)
	CONNECTION("J4", 6, "H4", 5)
	CONNECTION(N_HIT1, "H4", 4)
	CONNECTION(N_HIT2n, "H4", 3)
	CONNECTION("J4", 8, "H4", 11)
	CONNECTION(N_HIT2, "H4", 12)
	CONNECTION(N_HIT1n, "H4", 13)
	CONNECTION(N_HIT1n, "D4", 4)
	CONNECTION(N_HIT2n, "D4", 5)
	CONNECTION(N_2FI, "F3", 4)
	CONNECTION("E3", 13, "F3", 5)
	CONNECTION(GND, "E3", 15)
	CONNECTION(N_OBJ0, "E3", 1)
	CONNECTION(N_OBJ1, "E3", 10)
	CONNECTION(N_OBJ2, "E3", 9)
	CONNECTION(N_ATTRACTn, "E3", 5)
	CONNECTION("F3", 6, "E3", 4)
	CONNECTION("DE1", 8, "E3", 11)
	CONNECTION(N_START, "E3", 14)
	CONNECTION("E3", 13, "J3", 5)
	CONNECTION(VCC, "DE1", 10)
	CONNECTION(VCC, "DE1", 12)
	CONNECTION(N_HIT, "DE1", 11)
	CONNECTION("J3", 6, "DE1", 13)
	CONNECTION("E4", 11, "F3", 13)
	CONNECTION("E3", 3, "F3", 12)
	CONNECTION(N_8V, "F3", 9)
	CONNECTION("F3", 11, "F3", 10)
	CONNECTION(N_HIT1, "E4", 2)
	CONNECTION("F3", 11, "E4", 1)
	CONNECTION("F3", 11, "E4", 4)
	CONNECTION(N_HIT2, "E4", 5)
	CONNECTION(N_1FI, "C10", 5)
	CONNECTION(N_GT1, "J8", 9)
	CONNECTION(N_GT2, "J8", 10)
	CONNECTION("C10", 6, "E4", 12)
	CONNECTION("J8", 8, "E4", 13)
	CONNECTION(N_MFI, "E4", 10)
	CONNECTION(N_FC, "E4", 9)
	CONNECTION("E4", 8, "CAP70", 1)
	CONNECTION(GND, "A4", 2)
	CONNECTION(GND, "A4", 3)
	CONNECTION("CAP70", 2, "A4", 14)
	CONNECTION("A4", 12, "A4", 1)
	CONNECTION("A4", 8, "B4", 10)
	CONNECTION("A4", 11, "B4", 12)
	CONNECTION("A4", 12, "B4", 13)
	CONNECTION("A4", 9, "B4", 15)
	CONNECTION(GND, "B4", 4)
	CONNECTION(VCC, "B4", 3)
	CONNECTION(GND, "B4", 2)
	CONNECTION(N_128H, "B4", 9)
	CONNECTION(N_256H, "B4", 11)
	CONNECTION(N_64V, "B4", 14)
	CONNECTION(N_128V, "B4", 1)
	CONNECTION(N_FLAGS, "A3", 13)
	CONNECTION("B4", 6, "A3", 12)
	CONNECTION("A3", 11, "C3", 1)
	CONNECTION("B4", 6, "N4", 11)
	CONNECTION(N_FLAGSn, "N4", 12)
	CONNECTION(N_BLACKFLAGS, "R3", 11)
	CONNECTION(N_HIT, "C1", 2)
	CONNECTION(N_HIT, "C1", 4)
	CONNECTION(GND, "L1", 6)
	CONNECTION(GND, "L1", 7)
	CONNECTION(N_START, "L1", 2)
	CONNECTION(VCC, "L1", 3)
	CONNECTION(N_SA, "L1", 14)
	CONNECTION("L1", 12, "L1", 1)
	CONNECTION(GND, "L2", 6)
	CONNECTION(GND, "L2", 7)
	CONNECTION(N_START, "L2", 2)
	CONNECTION(VCC, "L2", 3)
	CONNECTION("L1", 11, "L2", 14)
	CONNECTION("L2", 12, "L2", 1)
	CONNECTION(GND, "M1", 6)
	CONNECTION(GND, "M1", 7)
	CONNECTION(N_START, "M1", 2)
	CONNECTION(VCC, "M1", 3)
	CONNECTION(N_SB, "M1", 14)
	CONNECTION("M1", 12, "M1", 1)
	CONNECTION(GND, "M2", 6)
	CONNECTION(GND, "M2", 7)
	CONNECTION(N_START, "M2", 2)
	CONNECTION(VCC, "M2", 3)
	CONNECTION("M1", 11, "M2", 14)
	CONNECTION("M2", 12, "M2", 1)
	CONNECTION(N_256H, "D4", 9)
	CONNECTION(N_64Hn, "D4", 10)
	CONNECTION(N_512Hn, "B1", 12)
	CONNECTION(N_128H, "B1", 2)
	CONNECTION("D4", 8, "B1", 1)
	CONNECTION(N_128Vn, "B1", 4)
	CONNECTION(N_64V, "B1", 6)
	CONNECTION(N_32V, "B1", 5)
	CONNECTION(N_16V, "B1", 3)
	CONNECTION(VCC, "B1", 11)
	CONNECTION(N_64H, "F1", 5)
	CONNECTION(N_2PLAYER, "F1", 6)
	CONNECTION("B1", 8, "F1", 2)
	CONNECTION("F1", 4, "F1", 3)
	CONNECTION("L2", 12, "K1", 3)
	CONNECTION("L1", 12, "K1", 4)
	CONNECTION("M2", 12, "K1", 5)
	CONNECTION("M1", 12, "K1", 6)
	CONNECTION("L2", 9, "K1", 13)
	CONNECTION("L1", 9, "K1", 12)
	CONNECTION("M2", 9, "K1", 11)
	CONNECTION("M1", 9, "K1", 10)
	CONNECTION(N_32Hn, "K1", 14)
	CONNECTION(N_256H, "K1", 2)
	CONNECTION(GND, "K1", 1)
	CONNECTION(GND, "K1", 15)
	CONNECTION("L2", 8, "K2", 3)
	CONNECTION("L1", 8, "K2", 4)
	CONNECTION("M2", 8, "K2", 5)
	CONNECTION("M1", 8, "K2", 6)
	CONNECTION("L2", 11, "K2", 13)
	CONNECTION("L1", 11, "K2", 12)
	CONNECTION("M2", 11, "K2", 11)
	CONNECTION("M1", 11, "K2", 10)
	CONNECTION(N_32Hn, "K2", 14)
	CONNECTION(N_256H, "K2", 2)
	CONNECTION(GND, "K2", 1)
	CONNECTION(GND, "K2", 15)
	CONNECTION("K1", 7, "J1", 7)
	CONNECTION("K1", 9, "J1", 1)
	CONNECTION("K2", 7, "J1", 2)
	CONNECTION("K2", 9, "J1", 6)
	CONNECTION(N_FLASHn, "J1", 4)
	CONNECTION(VCC, "J1", 3)
	CONNECTION(VCC, "J1", 5)
	CONNECTION("J1", 11, "J2", 9)
	CONNECTION(GND, "J2", 7)
	CONNECTION("J1", 9, "J2", 6)
	CONNECTION(GND, "J2", 5)
	CONNECTION("J1", 12, "J2", 4)
	CONNECTION(GND, "J2", 3)
	CONNECTION("J1", 15, "J2", 2)
	CONNECTION(GND, "J2", 1)
	CONNECTION(N_8H, "J2", 11)
	CONNECTION(N_16H, "J2", 12)
	CONNECTION(N_8V, "J2", 13)
	CONNECTION(GND, "J2", 10)
	CONNECTION("J1", 10, "H1", 9)
	CONNECTION("J1", 10, "H1", 7)
	CONNECTION(GND, "H1", 6)
	CONNECTION("J1", 14, "H1", 5)
	CONNECTION("J1", 14, "H1", 4)
	CONNECTION(GND, "H1", 3)
	CONNECTION("J1", 13, "H1", 2)
	CONNECTION("J1", 13, "H1", 1)
	CONNECTION(N_2V, "H1", 11)
	CONNECTION(N_4V, "H1", 12)
	CONNECTION(N_8V, "H1", 13)
	CONNECTION("H2", 10, "H1", 10)
	CONNECTION(N_8H, "H2", 8)
	CONNECTION(N_16H, "H2", 9)
	CONNECTION("J2", 15, "H2", 12)
	CONNECTION("H1", 15, "H2", 11)
	CONNECTION(N_SCOREWINDOW, "K3", 4)
	CONNECTION("H2", 13, "K3", 2)
	CONNECTION(N_1Hn, "K3", 3)
	CONNECTION(VCC, "K3", 1)
	CONNECTION(N_256Hn, "H2", 5)
	CONNECTION("K3", 5, "H2", 6)
	CONNECTION("K3", 6, "H3", 9)
	CONNECTION(N_256Hn, "H3", 10)
	CONNECTION(N_STARTn, "M4", 4)
	CONNECTION(GND, "M4", 2)
	CONNECTION(N_256V, "M4", 3)
	CONNECTION(VCC, "M4", 1)
	CONNECTION(N_256Hn, "D3", 11)
	CONNECTION(N_128Hn, "D3", 10)
	CONNECTION(N_64Hn, "D3", 9)
	CONNECTION("M4", 6, "N4", 9)
	CONNECTION("D3", 8, "N4", 8)
	CONNECTION(N_CARIIn, "C4", 1)
	CONNECTION(N_BLACKSCOREn, "C4", 2)
	CONNECTION(N_BLACKFLAGSn, "C4", 4)
	CONNECTION(N_SLICKSn, "C4", 5)
	CONNECTION(N_WHITEFLAG, "A3", 2)
	CONNECTION(N_8FI, "A3", 1)
	CONNECTION(N_CARI, "L4", 9)
	CONNECTION(N_WHITESCORE, "L4", 8)
	CONNECTION(N_BARRIERVIDEO, "P2", 5)
	CONNECTION("A3", 3, "P2", 3)
	CONNECTION("L4", 10, "P2", 4)
	NET_C(COINSW.Q, A7.4)
	NET_C(COININV.Q, A7.2)
	CONNECTION(N_64V, "A7", 3)
	CONNECTION(VCC, "A7", 1)
	NET_C(COINSW.Q, A7.10)
	CONNECTION("A7", 5, "A7", 12)
	CONNECTION(N_64V, "A7", 11)
	CONNECTION(VCC, "A7", 13)
	CONNECTION(VCC, "R2", 4)
	CONNECTION("A7", 8, "R2", 2)
	CONNECTION(N_16V, "R2", 3)
	CONNECTION(VCC, "R2", 1)
	CONNECTION("R2", 5, "N2", 15)
	CONNECTION(N_16V, "N2", 14)
	/* SW1 coinage: position 0 = 1 credit/coin (VCC), position 1 = 2 credits/coin (4V timing) */
	NET_C(COINAGESW.1, V5)
	NET_C(COINAGESW.Q, P2.2)
	CONNECTION("R2", 5, "P2", 1)
	CONNECTION("N2", 13, "P2", 13)
	CONNECTION("P2", 12, "P3", 9)
	/* coin mechanism 2 (sheet 2; mirror of coin 1 through A8/R2/N2 latch 2/P2 gate 3) */
	NET_C(COIN2SW.Q, A8.4)
	NET_C(COIN2SW.Q, A8.10)
	NET_C(COIN2INV.Q, A8.2)
	CONNECTION(N_64V, "A8", 3)
	CONNECTION(N_64V, "A8", 11)
	CONNECTION("A8", 5, "A8", 12)
	CONNECTION("A8", 8, "R2", 12)
	CONNECTION(N_16V, "R2", 11)
	CONNECTION("R2", 9, "N2", 6)
	CONNECTION(N_16V, "N2", 5)
	CONNECTION("N2", 7, "P2", 9)
	CONNECTION("R2", 9, "P2", 10)
	NET_C(COINAGESW.Q, P2.11)
	NET_C(COINAGESW.2, E1.8)
	CONNECTION("P2", 8, "P3", 10)
	/* coin counter (manual 3.4.5, sheet 2): COIN #1-bar and COIN #2-bar combined by MN1 -> R3 -> SCR Q12 */
	CONNECTION(N_COIN1n, "MN1", 10)
	CONNECTION("A8", 9, "MN1", 9)
	CONNECTION("MN1", 8, "R3", 9)
	NET_C(START1_SW.Q, J9.3)
	CONNECTION(N_1OR2CREDITn, "L4", 12)
	CONNECTION(N_ATTRACTn, "L4", 11)
	CONNECTION(VCC, "K4", 10)
	CONNECTION("J9", 4, "K4", 12)
	CONNECTION(N_64V, "K4", 11)
	CONNECTION("L4", 13, "K4", 13)
	NET_C(START2_SW.Q, J9.1)
	CONNECTION(N_128V, "MN2", 15)
	CONNECTION(N_2CREDITn, "MN2", 14)
	CONNECTION(N_ATTRACTn, "L4", 2)
	CONNECTION("MN2", 13, "L4", 3)
	CONNECTION(VCC, "K4", 4)
	CONNECTION("J9", 2, "K4", 2)
	CONNECTION(N_64V, "K4", 3)
	CONNECTION("L4", 1, "K4", 1)
	CONNECTION(N_1CRSTARTn, "M4", 10)
	CONNECTION(VCC, "M4", 12)
	CONNECTION(VCC, "M4", 11)
	CONNECTION(N_2CRSTARTn, "M4", 13)
	CONNECTION(N_1CRSTARTn, "K5", 1)
	CONNECTION(N_2CRSTARTn, "K5", 2)
	CONNECTION("K5", 3, "C10", 3)
	CONNECTION(VCC, "J7", 4)
	CONNECTION(N_START, "J7", 2)
	CONNECTION("J8", 3, "J7", 3)
	CONNECTION("J8", 6, "J7", 1)
	CONNECTION(N_32V, "J8", 1)
	CONNECTION("J7", 6, "J8", 2)
	CONNECTION(N_Q, "J8", 5)
	CONNECTION(N_ENDGAMEn, "J8", 4)
	CONNECTION(N_ATTRACTn, "C10", 13)
	CONNECTION(N_1OR2CREDITn, "B5", 2)
	CONNECTION(N_ENDGAME, "B5", 1)
	CONNECTION("B5", 3, "LATCH", 1)
	CONNECTION(N_COIN1n, "LATCH", 2)
	NET_CSTR("A8.9", "LATCH.COIN2n")
	CONNECTION("LATCH", 3, "E10", 11)
	CONNECTION("R10", 3, "P10", 14)
	// END GAME-bar holds the 555 in reset until START resets P10 (manual 3.4.9)
	CONNECTION(N_ENDGAMEn, "R10", 4)
	CONNECTION("P10", 12, "P10", 1)   // QA to CP1: decade count, required for END GAME at count 8
	CONNECTION(N_START, "P10", 2)
	CONNECTION(N_START, "P10", 3)
	CONNECTION(N_Qn, "P10", 6)
	CONNECTION(N_Qn, "P10", 7)
	CONNECTION(N_ENDGAME, "N10", 11)
	CONNECTION(N_GT1, "F10", 9)
	CONNECTION(N_GT2, "F10", 10)
	CONNECTION(N_8FI, "F10", 11)
	CONNECTION(N_BONUSCOIN, "N4", 2)
	CONNECTION(N_COIN, "N4", 3)
	CONNECTION(N_8Vn, "R4", 12)
	CONNECTION(N_2CRSTARTn, "R4", 13)
	CONNECTION(N_1CRSTARTn, "MN1", 1)
	CONNECTION("R4", 11, "MN1", 2)
	CONNECTION(VCC, "P4", 15)
	CONNECTION(VCC, "P4", 10)
	CONNECTION(VCC, "P4", 9)
	CONNECTION(VCC, "P4", 1)
	CONNECTION("P4", 12, "P4", 11)
	NET_CSTR("P3.11", "P4.14")
	CONNECTION("N4", 1, "P4", 5)
	CONNECTION("MN1", 3, "P4", 4)
	// P3 holds the credit counter clear while the latch is off (Q low): the
	// counter comes up empty and is empty when a game ends without credits
	CONNECTION(N_Q, "P3", 12)
	CONNECTION("P4", 13, "P3", 13)
	CONNECTION("P4", 6, "R4", 9)
	CONNECTION("P4", 2, "R4", 10)
	CONNECTION("P4", 7, "N4", 6)
	CONNECTION("R4", 8, "N4", 5)
	CONNECTION(N_2CREDITn, "R3", 1)
	CONNECTION("P4", 3, "R3", 3)
	CONNECTION(N_2CREDITn, "P3", 1)
	CONNECTION("R3", 4, "P3", 2)
	CONNECTION(N_1OR2CREDIT, "R3", 5)
	CONNECTION("L2", 12, "L3", 5)
	NET_C(SW2B0.Q, L3.4)
	CONNECTION("L2", 9, "L3", 12)
	NET_C(SW2B1.Q, L3.13)
	CONNECTION("L2", 8, "L3", 2)
	NET_C(SW2B2.Q, L3.1)
	CONNECTION("L2", 11, "L3", 9)
	NET_C(SW2B3.Q, L3.10)
	CONNECTION("L3", 6, "N3", 10)
	CONNECTION("L3", 11, "N3", 12)
	CONNECTION("L3", 3, "N3", 13)
	CONNECTION("L3", 8, "N3", 9)
	CONNECTION(N_ENDGAMEn, "N2", 3)
	CONNECTION(N_BG1n, "N2", 2)
	CONNECTION("N3", 8, "N2", 1)
	CONNECTION(N_Q, "N1", 4)
	CONNECTION("N2", 4, "N1", 2)
	CONNECTION(N_ENDGAME, "N1", 3)
	CONNECTION(VCC, "N1", 1)
	CONNECTION(N_ATTRACTn, "P1", 1)
	CONNECTION("N2", 4, "P1", 12)
	CONNECTION(GND, "P1", 4)
	CONNECTION(N_HRESETn, "P1", 13)
	CONNECTION("M2", 12, "M3", 5)
	NET_C(SW2B0.Q, M3.4)
	CONNECTION("M2", 9, "M3", 12)
	NET_C(SW2B1.Q, M3.13)
	CONNECTION("M2", 8, "M3", 2)
	NET_C(SW2B2.Q, M3.1)
	CONNECTION("M2", 11, "M3", 9)
	NET_C(SW2B3.Q, M3.10)
	CONNECTION("M3", 6, "N3", 4)
	CONNECTION("M3", 11, "N3", 2)
	CONNECTION("M3", 3, "N3", 1)
	CONNECTION("M3", 8, "N3", 5)
	CONNECTION(N_ENDGAMEn, "N2", 12)
	CONNECTION(N_BG2n, "N2", 11)
	CONNECTION("N3", 6, "N2", 10)
	CONNECTION(N_Q, "N1", 10)
	CONNECTION("N2", 9, "N1", 12)
	CONNECTION(N_ENDGAME, "N1", 11)
	CONNECTION(VCC, "N1", 13)
	CONNECTION(N_ATTRACTn, "P1", 8)
	CONNECTION("N2", 9, "P1", 9)
	CONNECTION(GND, "P1", 11)
	CONNECTION(N_HRESETn, "P1", 10)
	CONNECTION("P1", 2, "P3", 5)
	CONNECTION("P1", 6, "P3", 4)
	CONNECTION(VCC, "R1", 11)
	CONNECTION(N_BONUSCOIN, "R1", 12)
	CONNECTION(VCC, "R1", 13)
	CONNECTION(N_4V, "MN1", 4)
	CONNECTION("R1", 10, "MN1", 5)
	CONNECTION(N_ATTRACTI, "A6", 13)
	NET_C(W1_A.Q, H10.3)
	CONNECTION(VCC, "H9", 4)
	CONNECTION("A6", 12, "H9", 2)
	CONNECTION("H10", 4, "H9", 3)
	CONNECTION(N_VTCIn, "H9", 1)
	NET_C(W1_B.Q, H10.5)
	CONNECTION("A6", 12, "H9", 10)
	CONNECTION("H10", 4, "H9", 12)
	CONNECTION("H10", 6, "H9", 11)
	CONNECTION(VCC, "H9", 13)
	CONNECTION(N_SKIDI, "F9", 10)
	CONNECTION(N_VTCI, "F9", 9)
	CONNECTION("F9", 8, "F9", 13)
	CONNECTION("H9", 6, "F9", 12)
	CONNECTION("F9", 11, "F9", 1)
	CONNECTION("H9", 9, "F9", 2)
	CONNECTION("H9", 8, "F9", 5)
	CONNECTION("F9", 11, "F9", 4)
	CONNECTION("F9", 3, "F8", 5)
	CONNECTION("F9", 6, "F8", 4)
	CONNECTION(VCC, "F8", 15)
	CONNECTION(GND, "F8", 1)
	CONNECTION(VCC, "F8", 10)
	CONNECTION(GND, "F8", 9)
	CONNECTION(N_CARRESETIn, "F8", 11)
	CONNECTION(GND, "F8", 14)
	CONNECTION("F8", 12, "H8", 5)
	CONNECTION("F8", 13, "H8", 4)
	CONNECTION(GND, "H8", 15)
	CONNECTION(VCC, "H8", 1)
	CONNECTION(GND, "H8", 10)
	CONNECTION(VCC, "H8", 9)
	CONNECTION(N_CARRESETIn, "H8", 11)
	CONNECTION(GND, "H8", 14)
	CONNECTION(N_SKIDIn, "H7", 4)
	CONNECTION(N_SKIDIn, "H7", 13)
	CONNECTION(N_R1I, "H7", 2)
	CONNECTION(N_R2I, "H7", 3)
	CONNECTION(N_R3I, "H7", 6)
	CONNECTION(N_R4I, "H7", 7)
	CONNECTION(N_128CVI, "D8", 14)
	CONNECTION(N_1FI, "D8", 1)
	CONNECTION(GND, "D8", 2)
	CONNECTION(GND, "D8", 3)
	CONNECTION(VCC, "C7", 8)
	CONNECTION(N_8FI, "C7", 9)
	CONNECTION(VCC, "C7", 11)
	CONNECTION(VCC, "C7", 10)
	CONNECTION(N_VTCI, "E8", 12)
	CONNECTION(N_1FI, "E8", 13)
	CONNECTION(N_2FI, "E8", 10)
	CONNECTION(N_4FI, "E8", 9)
	CONNECTION(N_SPEED5I, "E8", 1)
	CONNECTION(N_SPEED4I, "E8", 2)
	CONNECTION(N_SPEED3I, "E8", 4)
	CONNECTION(N_SPEED2I, "E8", 5)
	CONNECTION(N_ATTRACT, "L10", 9)
	CONNECTION("L10", 8, "CARGASAND", 1)
	NET_C(GAS1.Q, CARGASAND.2)
	CONNECTION("CARGASAND", 3, "H10", 13)
	CONNECTION("H10", 12, "F10", 2)
	CONNECTION("E8", 8, "F10", 1)
	CONNECTION("E8", 6, "F10", 13)
	CONNECTION("CARGASAND", 3, "C9", 1)
	CONNECTION("E8", 8, "C9", 2)
	CONNECTION(N_SPEED1I, "C9", 13)
	CONNECTION(N_16FIn, "C9", 12)
	CONNECTION(GND, "E9", 15)
	CONNECTION(GND, "E9", 1)
	CONNECTION(GND, "E9", 10)
	CONNECTION(GND, "E9", 9)
	CONNECTION(VCC, "E9", 11)
	CONNECTION("F10", 12, "E9", 5)
	CONNECTION("C9", 3, "E9", 4)
	CONNECTION(N_STOPI, "E9", 14)
	CONNECTION("E9", 12, "C9", 9)
	CONNECTION("E9", 13, "C9", 10)
	CONNECTION("C8", 1, "C9", 5)
	CONNECTION(N_STARTn, "C9", 4)
	CONNECTION(VCC, "C7", 1)
	CONNECTION("C9", 8, "C7", 12)
	CONNECTION(VCC, "C7", 4)
	CONNECTION("C8", 1, "C7", 13)
	CONNECTION(N_SPEED5I, "C8", 6)
	CONNECTION("E9", 13, "C8", 5)
	CONNECTION(N_CRASHIn, "C8", 11)
	CONNECTION(N_CRASHIn, "C8", 12)
	CONNECTION("C8", 13, "C8", 2)
	CONNECTION("C8", 4, "C8", 3)
	CONNECTION(N_SPEED2I, "D9", 10)
	CONNECTION(N_SPEED3I, "D9", 12)
	CONNECTION(N_SPEED4I, "D9", 13)
	CONNECTION(N_SPEED5I, "D9", 15)
	CONNECTION(VCC, "D9", 4)
	CONNECTION("C9", 11, "D9", 3)
	CONNECTION(VCC, "D9", 2)
	CONNECTION(N_8FI, "D9", 9)
	CONNECTION(N_4FI, "D9", 11)
	CONNECTION(N_2FI, "D9", 14)
	CONNECTION(N_1FI, "D9", 1)
	// the car clock inverter has no consumer: park it
	CONNECTION(GND, "A6", 9)
	CONNECTION(N_VRESET, "A6", 11)
	CONNECTION(N_GOI, "D7", 13)
	CONNECTION("D7", 12, "F7", 15)
	CONNECTION(N_D4I, "F7", 14)
	CONNECTION(N_D3I, "F7", 13)
	CONNECTION(N_D2I, "F7", 12)
	CONNECTION(N_D1I, "F7", 11)
	CONNECTION(N_R0I, "F7", 10)
	CONNECTION(N_VRESETIn, "CAP46", 1)
	CONNECTION("F7", 9, "E6", 9)
	CONNECTION("CAP46", 2, "E6", 8)
	CONNECTION("F7", 7, "E6", 12)
	CONNECTION("CAP46", 2, "E6", 11)
	CONNECTION("F7", 6, "E6", 2)
	CONNECTION("CAP46", 2, "E6", 3)
	CONNECTION("F7", 5, "E6", 5)
	CONNECTION("CAP46", 2, "E6", 6)
	CONNECTION("E6", 13, "D7", 9)
	CONNECTION("E6", 4, "E5", 3)
	CONNECTION("E6", 1, "E5", 4)
	CONNECTION("D7", 8, "E5", 5)
	CONNECTION("E6", 10, "E5", 6)
	CONNECTION("B5", 6, "E5", 9)
	CAR_I_COUNTER_CLOCK_TO(E5, 2)
	CONNECTION(N_CARRESETIn, "E5", 1)
	CONNECTION("E5", 15, "B5", 5)
	CONNECTION("C5", 15, "B5", 4)
	CONNECTION("F7", 3, "D7", 5)
	CONNECTION("F7", 2, "D7", 3)
	CONNECTION("F7", 1, "D7", 1)
	CONNECTION(N_VCLOCKn, "A6", 3)
	CONNECTION(N_CARRESETI, "A6", 1)
	CONNECTION("D7", 2, "D6", 3)
	CONNECTION("D7", 4, "D6", 4)
	CONNECTION("D7", 6, "D6", 5)
	CONNECTION("F7", 4, "D6", 6)
	CONNECTION(N_VTCIn, "D6", 9)
	CONNECTION(VCC, "D6", 7)
	CONNECTION(VCC, "D6", 10)
	CONNECTION("A6", 4, "D6", 2)
	CONNECTION(N_CARRESETIn, "D6", 1)
	CONNECTION(GND, "C6", 3)
	CONNECTION(GND, "C6", 4)
	CONNECTION(GND, "C6", 5)
	CONNECTION(GND, "C6", 6)
	CONNECTION(N_VTCIn, "C6", 9)
	CONNECTION("D6", 15, "C6", 7)
	CONNECTION(VCC, "C6", 10)
	CONNECTION("A6", 4, "C6", 2)
	CONNECTION(N_CARRESETIn, "C6", 1)
	CONNECTION(VCC, "F5", 8)
	CONNECTION("C6", 11, "F5", 9)
	CONNECTION(VCC, "F5", 11)
	CONNECTION(N_CARRESETIn, "F5", 10)
	CONNECTION("C5", 15, "B6", 9)
	CONNECTION("C6", 15, "B6", 11)
	CONNECTION("F5", 6, "B6", 10)
	CONNECTION("D6", 15, "B6", 3)
	CONNECTION("C6", 15, "B6", 4)
	CONNECTION("F5", 6, "B6", 5)
	CONNECTION(N_VTCIn, "A6", 5)
	CONNECTION(N_L0I, "F6", 22)
	CONNECTION(N_L1I, "F6", 23)
	CONNECTION(N_L2I, "F6", 1)
	CONNECTION(N_R0I, "F6", 2)
	CONNECTION(N_R1I, "F6", 3)
	CONNECTION(N_R2I, "F6", 4)
	CONNECTION(N_R3I, "F6", 5)
	CONNECTION(N_R4I, "F6", 6)
	CONNECTION(N_CARWINDOWIn, "H5", 10)
	CONNECTION("H5", 15, "F5", 1)
	CAR_I_PIXEL_CLOCK_TO(F5, 12)
	CONNECTION("H5", 14, "F5", 4)
	CONNECTION("C5", 15, "F5", 13)
	CONNECTION(N_CRASHSEQIn, "B6", 1)
	CONNECTION(N_CARI, "B6", 2)
	CONNECTION(N_CARIIPLUSSLICKS, "B6", 13)
	CONNECTION(N_CRASHSEQIn, "B7", 4)
	CONNECTION("B6", 12, "B7", 2)
	CONNECTION("B7", 3, "D7", 11)
	CONNECTION(N_BBFI, "CAP58", 1)
	CONNECTION(N_CARI, "B5", 13)
	CONNECTION("CAP58", 2, "B5", 12)
	CONNECTION(VCC, "A5", 4)
	CONNECTION(VCC, "A5", 2)
	CONNECTION(N_VRESETIn, "A5", 3)
	CONNECTION("B5", 11, "A5", 1)
	CONNECTION(VCC, "A5", 10)
	CONNECTION("A5", 5, "A5", 12)
	CONNECTION(N_VRESETIn, "A5", 11)
	CONNECTION(VCC, "A5", 13)
	CONNECTION("A5", 9, "B5", 9)
	CONNECTION("A5", 6, "B5", 10)
	CONNECTION(N_ATTRACT, "J6", 13)
	NET_C(W2_A.Q, H10.9)
	CONNECTION(VCC, "R9", 4)
	CONNECTION("J6", 12, "R9", 2)
	CONNECTION("H10", 8, "R9", 3)
	CONNECTION(N_VTCIIn, "R9", 1)
	NET_C(W2_B.Q, H10.1)
	CONNECTION("J6", 12, "R9", 10)
	CONNECTION("H10", 8, "R9", 12)
	CONNECTION("H10", 2, "R9", 11)
	CONNECTION(VCC, "R9", 13)
	CONNECTION(N_SKIDII, "P9", 10)
	CONNECTION(N_VTCII, "P9", 9)
	CONNECTION("P9", 8, "P9", 13)
	CONNECTION("R9", 6, "P9", 12)
	CONNECTION("P9", 11, "P9", 1)
	CONNECTION("R9", 9, "P9", 2)
	CONNECTION("R9", 8, "P9", 5)
	CONNECTION("P9", 11, "P9", 4)
	CONNECTION("P9", 3, "P8", 5)
	CONNECTION("P9", 6, "P8", 4)
	CONNECTION(VCC, "P8", 15)
	CONNECTION(GND, "P8", 1)
	CONNECTION(GND, "P8", 10)
	CONNECTION(GND, "P8", 9)
	CONNECTION(N_CARRESETIIn, "P8", 11)
	CONNECTION(GND, "P8", 14)
	CONNECTION("P8", 12, "R8", 5)
	CONNECTION("P8", 13, "R8", 4)
	CONNECTION(GND, "R8", 15)
	CONNECTION(VCC, "R8", 1)
	CONNECTION(VCC, "R8", 10)
	CONNECTION(VCC, "R8", 9)
	CONNECTION(N_CARRESETIIn, "R8", 11)
	CONNECTION(GND, "R8", 14)
	CONNECTION(N_SKIDIIn, "R7", 4)
	CONNECTION(N_SKIDIIn, "R7", 13)
	CONNECTION(N_R1II, "R7", 2)
	CONNECTION(N_R2II, "R7", 3)
	CONNECTION(N_R3II, "R7", 6)
	CONNECTION(N_R4II, "R7", 7)
	CONNECTION(N_128CVII, "M8", 14)
	CONNECTION(N_1FII, "M8", 1)
	CONNECTION(GND, "M8", 2)
	CONNECTION(GND, "M8", 3)
	CONNECTION(VCC, "L7", 8)
	CONNECTION(N_8FII, "L7", 9)
	CONNECTION(VCC, "L7", 11)
	CONNECTION(VCC, "L7", 10)
	CONNECTION(N_VTCII, "N8", 12)
	CONNECTION(N_1FII, "N8", 13)
	CONNECTION(N_2FII, "N8", 10)
	CONNECTION(N_4FII, "N8", 9)
	CONNECTION(N_SPEED5II, "N8", 1)
	CONNECTION(N_SPEED4II, "N8", 2)
	CONNECTION(N_SPEED3II, "N8", 4)
	CONNECTION(N_SPEED2II, "N8", 5)
	CONNECTION(N_ATTRACT, "L10", 5)
	CONNECTION("L10", 6, "CARGASAND", 4)
	NET_C(GAS2.Q, CARGASAND.5)
	CONNECTION("CARGASAND", 6, "H10", 11)
	CONNECTION("H10", 10, "F10", 3)
	CONNECTION("N8", 8, "F10", 5)
	CONNECTION("N8", 6, "F10", 4)
	CONNECTION("CARGASAND", 6, "L9", 1)
	CONNECTION("N8", 8, "L9", 2)
	CONNECTION(N_SPEED1II, "L9", 13)
	CONNECTION(N_16FIIn, "L9", 12)
	CONNECTION(GND, "N9", 15)
	CONNECTION(GND, "N9", 1)
	CONNECTION(GND, "N9", 10)
	CONNECTION(GND, "N9", 9)
	CONNECTION(VCC, "N9", 11)
	CONNECTION("F10", 6, "N9", 5)
	CONNECTION("L9", 3, "N9", 4)
	CONNECTION(N_STOPII, "N9", 14)
	CONNECTION("N9", 12, "L9", 9)
	CONNECTION("N9", 13, "L9", 10)
	CONNECTION("L8", 1, "L9", 5)
	CONNECTION(N_STARTn, "L9", 4)
	CONNECTION(VCC, "L7", 1)
	CONNECTION("L9", 8, "L7", 12)
	CONNECTION(VCC, "L7", 4)
	CONNECTION("L8", 1, "L7", 13)
	CONNECTION(N_SPEED5II, "L8", 6)
	CONNECTION("N9", 13, "L8", 5)
	CONNECTION(N_CRASHIIn, "L8", 11)
	CONNECTION(N_CRASHIIn, "L8", 12)
	CONNECTION("L8", 13, "L8", 2)
	CONNECTION("L8", 4, "L8", 3)
	CONNECTION(N_SPEED2II, "M9", 10)
	CONNECTION(N_SPEED3II, "M9", 12)
	CONNECTION(N_SPEED4II, "M9", 13)
	CONNECTION(N_SPEED5II, "M9", 15)
	CONNECTION(VCC, "M9", 4)
	CONNECTION("L9", 11, "M9", 3)
	CONNECTION(VCC, "M9", 2)
	CONNECTION(N_8FII, "M9", 9)
	CONNECTION(N_4FII, "M9", 11)
	CONNECTION(N_2FII, "M9", 14)
	CONNECTION(N_1FII, "M9", 1)
	// the car clock inverter has no consumer: park it
	CONNECTION(GND, "J6", 9)
	CONNECTION(N_VRESET, "J6", 11)
	CONNECTION(N_GOII, "M7", 13)
	CONNECTION("M7", 12, "P7", 15)
	CONNECTION(N_D4II, "P7", 14)
	CONNECTION(N_D3II, "P7", 13)
	CONNECTION(N_D2II, "P7", 12)
	CONNECTION(N_D1II, "P7", 11)
	CONNECTION(N_R0II, "P7", 10)
	CONNECTION(N_VRESETIIn, "CAP6", 1)
	CONNECTION("P7", 9, "N6", 9)
	CONNECTION("CAP6", 2, "N6", 8)
	CONNECTION("P7", 7, "N6", 12)
	CONNECTION("CAP6", 2, "N6", 11)
	CONNECTION("P7", 6, "N6", 2)
	CONNECTION("CAP6", 2, "N6", 3)
	CONNECTION("P7", 5, "N6", 5)
	CONNECTION("CAP6", 2, "N6", 6)
	CONNECTION("N6", 13, "M7", 9)
	CONNECTION("N6", 4, "N5", 3)
	CONNECTION("N6", 1, "N5", 4)
	CONNECTION("M7", 8, "N5", 5)
	CONNECTION("N6", 10, "N5", 6)
	CONNECTION("K5", 6, "N5", 9)
	CAR_II_COUNTER_CLOCK_TO(N5, 2)
	CONNECTION(N_CARRESETIIn, "N5", 1)
	CONNECTION("N5", 15, "K5", 5)
	CONNECTION("L5", 15, "K5", 4)
	CONNECTION("P7", 3, "M7", 5)
	CONNECTION("P7", 2, "M7", 3)
	CONNECTION("P7", 1, "M7", 1)
	CONNECTION(N_VCLOCKn, "J6", 3)
	CONNECTION(N_CARRESET2, "J6", 1)
	CONNECTION("M7", 2, "M6", 3)
	CONNECTION("M7", 4, "M6", 4)
	CONNECTION("M7", 6, "M6", 5)
	CONNECTION("P7", 4, "M6", 6)
	CONNECTION("K6", 6, "M6", 9)
	CONNECTION(VCC, "M6", 7)
	CONNECTION(VCC, "M6", 10)
	CONNECTION("J6", 4, "M6", 2)
	CONNECTION(N_CARRESETIIn, "M6", 1)
	CONNECTION(GND, "L6", 3)
	CONNECTION(GND, "L6", 4)
	CONNECTION(GND, "L6", 5)
	CONNECTION(GND, "L6", 6)
	CONNECTION("K6", 6, "L6", 9)
	CONNECTION("M6", 15, "L6", 7)
	CONNECTION(N_2PLAYER, "L6", 10)
	CONNECTION("J6", 4, "L6", 2)
	CONNECTION(N_CARRESETIIn, "L6", 1)
	CONNECTION(VCC, "P5", 8)
	CONNECTION("L6", 11, "P5", 9)
	CONNECTION(VCC, "P5", 11)
	CONNECTION(N_CARRESETIIn, "P5", 10)
	CONNECTION("L5", 15, "K6", 9)
	CONNECTION("L6", 15, "K6", 11)
	CONNECTION("P5", 6, "K6", 10)
	CONNECTION("M6", 15, "K6", 3)
	CONNECTION("L6", 15, "K6", 4)
	CONNECTION("P5", 6, "K6", 5)
	CONNECTION(N_VTCIIn, "J6", 5)
	CONNECTION(N_L0II, "P6", 22)
	CONNECTION(N_L1II, "P6", 23)
	CONNECTION(N_L2II, "P6", 1)
	CONNECTION(N_R0II, "P6", 2)
	CONNECTION(N_R1II, "P6", 3)
	CONNECTION(N_R2II, "P6", 4)
	CONNECTION(N_R3II, "P6", 5)
	CONNECTION(N_R4II, "P6", 6)
	CONNECTION(N_CARWINDOWIIn, "R5", 10)
	CONNECTION("R5", 15, "P5", 1)
	CAR_II_PIXEL_CLOCK_TO(P5, 12)
	CONNECTION("R5", 14, "P5", 4)
	CONNECTION("L5", 15, "P5", 13)
	CONNECTION(N_CRASHSEQIIn, "K6", 1)
	CONNECTION(N_CARII, "K6", 2)
	CONNECTION(N_CARIPLUSSLICKS, "K6", 13)
	CONNECTION(N_CRASHSEQIIn, "K7", 4)
	CONNECTION("K6", 12, "K7", 2)
	CONNECTION("K7", 3, "M7", 11)
	CONNECTION(N_BBFII, "CAP17", 1)
	CONNECTION(N_CARII, "K5", 13)
	CONNECTION("CAP17", 2, "K5", 12)
	CONNECTION(VCC, "J5", 4)
	CONNECTION(VCC, "J5", 2)
	CONNECTION(N_VRESETIIn, "J5", 3)
	CONNECTION("K5", 11, "J5", 1)
	CONNECTION(VCC, "J5", 10)
	CONNECTION("J5", 5, "J5", 12)
	CONNECTION(N_VRESETIIn, "J5", 11)
	CONNECTION(VCC, "J5", 13)
	CONNECTION("J5", 9, "K5", 9)
	CONNECTION("J5", 6, "K5", 10)

	/* Sound, see the NOTE at the top of the file */
	// car I: the inverted speed bits 1..4 through E10, bit 5 from the Q-bar
	// output of its flip-flop
	CONNECTION(N_SPEED1I, "E10", 3)
	CONNECTION("E10", 4, "D10", A)
	CONNECTION(N_SPEED2I, "E10", 5)
	CONNECTION("E10", 6, "D10", B)
	CONNECTION(N_SPEED3I, "E10", 1)
	CONNECTION("E10", 2, "D10", C)
	CONNECTION(N_SPEED4I, "E10", 9)
	CONNECTION("E10", 8, "D10", D)
	CONNECTION(N_SPEED5In, "D10", E)
	// MF I buffered clocks both halves of the 7492 (divide by 2 and by 6);
	// its QA clocks the first half of the 7490 (QA pin 12 feeds R115; the
	// second half is clocked by L2 I with QB..QD unconnected on sheet 3).
	// ATTRACT resets both counters; the set-to-nine inputs of the 7490 sit
	// on ground (tie-off above).
	CONNECTION(N_MFI, "E10", 13)
	CONNECTION("E10", 12, "B9", 14)
	CONNECTION("E10", 12, "B9", 1)
	CONNECTION(N_ATTRACT, "B9", 6)
	CONNECTION(N_ATTRACT, "B9", 7)
	CONNECTION("B9", 12, "B8", 14)
	CONNECTION(N_L2I, "B8", 1)
	CONNECTION(N_ATTRACT, "B8", 2)
	CONNECTION(N_ATTRACT, "B8", 3)
	// car II, the same with N10, K9 and K8 (sheet 4)
	CONNECTION(N_SPEED1II, "N10", 3)
	CONNECTION("N10", 4, "M10", A)
	CONNECTION(N_SPEED2II, "N10", 5)
	CONNECTION("N10", 6, "M10", B)
	CONNECTION(N_SPEED3II, "N10", 1)
	CONNECTION("N10", 2, "M10", C)
	CONNECTION(N_SPEED4II, "N10", 9)
	CONNECTION("N10", 8, "M10", D)
	CONNECTION(N_SPEED5IIn, "M10", E)
	CONNECTION(N_2PLAYER, "M10", 4)
	CONNECTION("M10", 3, "N10", 13)
	CONNECTION("N10", 12, "K9", 14)
	CONNECTION("N10", 12, "K9", 1)
	CONNECTION(N_ATTRACT, "K9", 6)
	CONNECTION(N_ATTRACT, "K9", 7)
	CONNECTION("K9", 12, "K8", 14)
	CONNECTION(N_L2II, "K8", 1)
	CONNECTION(N_ATTRACT, "K8", 2)
	CONNECTION(N_ATTRACT, "K8", 3)
	// the 7406 L10: 13 and 1 hold the screech timing capacitors discharged
	// while there is no skid; 11 and 3 ground the output of the volume
	// stage, speaker 1 in attract, speaker 2 in attract and in a one
	// player game
	CONNECTION(N_SKIDIn, "L10", 13)
	CONNECTION(N_SKIDIIn, "L10", 1)
	CONNECTION(N_ATTRACT, "L10", 11)
	CONNECTION(N_ATTRACT, "R4", 1)
	CONNECTION(N_2PLAYERn, "R4", 2)
	CONNECTION("R4", 3, "L10", 3)

#undef N_1H
#undef N_4H
#undef N_8H
#undef N_16H
#undef N_32H
#undef N_64H
#undef N_128H
#undef N_256H
#undef N_512H
#undef N_HRESETn
#undef N_VRESETn
#undef N_VRESET
#undef N_VSYNC
#undef N_VSYNCn
#undef N_1V
#undef N_2V
#undef N_4V
#undef N_8V
#undef N_16V
#undef N_32V
#undef N_64V
#undef N_128V
#undef N_256V
#undef N_256Vn
#undef N_VCLOCKn
#undef N_128Vn
#undef N_32Hn
#undef N_1Hn
#undef N_512Hn
#undef N_128Hn
#undef N_64Hn
#undef N_256Hn
#undef N_8Vn
#undef N_HSYNC
#undef N_OBJ0
#undef N_OBJ1
#undef N_OBJ2
#undef N_OBJ3
#undef N_SHAPES
#undef N_FLAGSn
#undef N_FLAGS
#undef N_BARRIERSn
#undef N_SLICKSn
#undef N_CARIPLUSSLICKS
#undef N_CARIIPLUSSLICKS
#undef N_BARRIERVIDEO
#undef N_BBFI
#undef N_BBFII
#undef N_SCOREWINDOW
#undef N_WHITESCORE
#undef N_BLACKSCOREn
#undef N_HIT1
#undef N_HIT1n
#undef N_HIT2
#undef N_HIT2n
#undef N_HIT
#undef N_SA
#undef N_SB
#undef N_WHITEFLAG
#undef N_BLACKFLAGS
#undef N_BLACKFLAGSn
#undef N_FC
#undef N_CARRESETI
#undef N_CARRESET2
#undef N_COIN
#undef N_COIN1n
#undef N_1CRSTARTn
#undef N_2CRSTARTn
#undef N_2PLAYERn
#undef N_2PLAYER
#undef N_STARTn
#undef N_START
#undef N_ATTRACTn
#undef N_ATTRACT
#undef N_ATTRACTI
#undef N_GT1
#undef N_GT2
#undef N_ENDGAME
#undef N_ENDGAMEn
#undef N_FLASHn
#undef N_2CREDITn
#undef N_1OR2CREDIT
#undef N_1OR2CREDITn
#undef N_Qn
#undef N_Q
#undef N_BG1n
#undef N_BG2n
#undef N_BONUSCOIN
#undef N_R0I
#undef N_R1I
#undef N_R2I
#undef N_R3I
#undef N_R4I
#undef N_D1I
#undef N_D2I
#undef N_D3I
#undef N_D4I
#undef N_1FI
#undef N_2FI
#undef N_4FI
#undef N_8FI
#undef N_16FIn
#undef N_SPEED1I
#undef N_SPEED2I
#undef N_SPEED3I
#undef N_SPEED4I
#undef N_SPEED5I
#undef N_SPEED5In
#undef N_STOPI
#undef N_GOI
#undef N_SKIDI
#undef N_SKIDIn
#undef N_CRASHSEQIn
#undef N_CRASHIn
#undef N_VRESETIn
#undef N_L0I
#undef N_L1I
#undef N_L2I
#undef N_CARRESETIn
#undef N_128CVI
#undef N_VTCIn
#undef N_VTCI
#undef N_CARWINDOWIn
#undef N_CARI
#undef N_CARIn
#undef N_MFI
#undef N_R0II
#undef N_R1II
#undef N_R2II
#undef N_R3II
#undef N_R4II
#undef N_D1II
#undef N_D2II
#undef N_D3II
#undef N_D4II
#undef N_1FII
#undef N_2FII
#undef N_4FII
#undef N_8FII
#undef N_16FIIn
#undef N_SPEED1II
#undef N_SPEED2II
#undef N_SPEED3II
#undef N_SPEED4II
#undef N_SPEED5II
#undef N_SPEED5IIn
#undef N_STOPII
#undef N_GOII
#undef N_SKIDII
#undef N_SKIDIIn
#undef N_CRASHSEQIIn
#undef N_CRASHIIn
#undef N_VRESETIIn
#undef N_L0II
#undef N_L1II
#undef N_L2II
#undef N_CARRESETIIn
#undef N_128CVII
#undef N_VTCIIn
#undef N_VTCII
#undef N_CARWINDOWIIn
#undef N_CARII
#undef N_CARIIn
}
