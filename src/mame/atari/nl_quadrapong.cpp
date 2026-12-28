// license:BSD-3-Clause
// copyright-holders:Adam Bousley, Arosio Stefano
 /**********************************************************************
    Quadrapong (Atari, 1974)

    Initial work is based on DICE Emulator source code by Adams Bousley.
    Dice Project Page: http://sourceforge.net/projects/dice/

    Arcade Museum has the original schematics of the game: https://www.arcade-museum.com/manuals-videogames/Q/QuadrapongSchematicPackage.pdf

    Licence
    As stated in https://github.com/mamedev/mame/pull/16886 by Adam Bousley: 
      I'm fine with relicensing under either of the GPL v2 or BSD licences, both for these drivers and any other DICE source code.

    Bugs:
    - The four player mode doesn't work properly. 
      The game starts, but the players 3 and 4 paddles will not have the rear border on the right side of the screen.
      There seems not to be differences between the DICE emulator and this netlist implementation.
      May be exists differences between the MAME and DICE 74107 emulation? 

    Usage Notes:
    With default key mapping:
    - press 5 then 1 to start the 2 players mode
    - press 5 two times then 1, to start the 4 players mode
 */
#include "netlist/devices/net_lib.h"

NETLIST_START( quadrapong )
{
	SOLVER(Solver, 48000)
	PARAM(Solver.ACCURACY, 1e-7)
	PARAM(Solver.DYNAMIC_TS, 1)
	PARAM(Solver.DYNAMIC_MIN_TIMESTEP, 1e-7)
	MAINCLOCK(XTAL, 14318000.0)

	ANALOG_INPUT(V5, 5)
	ALIAS(VCC, V5)
	/**************************************************************************
	* Chips                                                                   *
	**************************************************************************/


    TTL_7474_DIP(A1)
    TTL_9602_DIP(A2)
    RES(A2_R1, RES_K(47.0))
    CAP(A2_C1, CAP_U(5.0))
    RES(A2_R2, RES_K(33.0))
    CAP(A2_C2, CAP_U(47.0))
    NET_C(V5, A2.16)
    NET_C(GND, A2.8)
    NET_C(A2.1, A2_C1.1)
    NET_C(A2.2, A2_C1.2, A2_R1.2)
    NET_C(V5, A2_R1.1)
    NET_C(A2.15, A2_C2.1)
    NET_C(A2.14, A2_C2.2, A2_R2.2)
    NET_C(V5, A2_R2.1)
    TTL_7410_DIP(A3)
    TTL_7483_DIP(A4) // Labelled 'A6' on schematic
    TTL_7400_DIP(A5)
    TTL_7474_DIP(A6)
    TTL_7450_DIP(A7)
    TTL_9316_DIP(A8)
    TTL_7402_DIP(A9)
    NE555_DIP(A10)
    NET_C(A10.6, A10.7)
    RES(A10_R, RES_K(70.0))
    CAP(A10_C, CAP_U(0.1))
    NET_C(A10.6, A10_R.1)
    NET_C(A10.6, A10_C.1)
    NET_C(A10_R.2, V5)
    NET_C(A10_C.2, GND)
    NET_C(A10.8, V5)
    NET_C(A10.1, GND)

    TTL_7400_DIP(B1)
    TTL_7400_DIP(B2)
    TTL_7474_DIP(B3)
    TTL_9316_DIP(B4)
    TTL_7486_DIP(B5)
    TTL_7474_DIP(B6)
    TTL_7450_DIP(B7)
    TTL_9316_DIP(B8)
    TTL_7420_DIP(B9)
    NE555_DIP(B10)
    NET_C(B10.6, B10.7)
    RES(B10_R, RES_K(70.0))
    CAP(B10_C, CAP_U(0.1))
    NET_C(B10.6, B10_R.1)
    NET_C(B10.6, B10_C.1)
    NET_C(B10_R.2, V5)
    NET_C(B10_C.2, GND)
    NET_C(B10.8, V5)
    NET_C(B10.1, GND)

    TTL_7402_DIP(C1)
    TTL_7474_DIP(C2)
    TTL_7400_DIP(C3)
    TTL_9316_DIP(C4)
    TTL_7486_DIP(C5)
    TTL_7474_DIP(C6)
    TTL_7450_DIP(C7)
    TTL_7404_DIP(C8)
    TTL_7420_DIP(C9)
    NE555_DIP(C10)
    NET_C(C10.6, C10.7)
    RES(C10_R, RES_K(100.0))
    CAP(C10_C, CAP_P(220.0))
    NET_C(C10.6, C10_R.1)
    NET_C(C10.6, C10_C.1)
    NET_C(C10_R.2, V5)
    NET_C(C10_C.2, GND)
    NET_C(C10.8, V5)
    NET_C(C10.1, GND)

    TTL_7400_DIP(D1)
    TTL_7400_DIP(D2)
    TTL_7404_DIP(D3)
    TTL_7410_DIP(D4)
    TTL_7404_DIP(D5)
    TTL_7474_DIP(D6)
    TTL_7474_DIP(D7)
    TTL_9316_DIP(D8)
    TTL_7420_DIP(D9)
    NE555_DIP(D10)
    NET_C(D10.6, D10.7)
    RES(D10_R, RES_K(100.0))
    CAP(D10_C, CAP_P(220.0))
    NET_C(D10.6, D10_R.1)
    NET_C(D10.6, D10_C.1)
    NET_C(D10_R.2, V5)
    NET_C(D10_C.2, GND)
    NET_C(D10.8, V5)
    NET_C(D10.1, GND)

    TTL_7474_DIP(E1)
    TTL_7493_DIP(E2)
    TTL_7408_DIP(E3)
    TTL_7400_DIP(E4)
    TTL_7400_DIP(E5)
    TTL_7493_DIP(E6)
    TTL_7430_DIP(E7)
    TTL_9316_DIP(E8)
    TTL_7400_DIP(E9)
    NE555_DIP(E10)
    NET_C(E10.6, E10.7)
    RES(E10_R, RES_K(100.0))
    CAP(E10_C, CAP_U(0.1))
    NET_C(E10.6, E10_R.1)
    NET_C(E10.6, E10_C.1)
    NET_C(E10_R.2, V5)
    NET_C(E10_C.2, GND)
    NET_C(E10.8, V5)
    NET_C(E10.1, GND)

    TTL_7474_DIP(F2)
    TTL_9316_DIP(F3)
    TTL_7402_DIP(F4)
    TTL_7420_DIP(F5)
    TTL_7493_DIP(F6)
    TTL_7400_DIP(F7)
    TTL_7474_DIP(F8)
    TTL_7474_DIP(F9)
    TTL_7404_DIP(F10)

    TTL_7410_DIP(H2)
    TTL_9316_DIP(H3)
    TTL_7410_DIP(H4)
    TTL_7474_DIP(H5)
    TTL_74107_DIP(H6)
    TTL_7486_DIP(H7)
    TTL_7408_DIP(H8)
    TTL_7474_DIP(H9)
    TTL_7474_DIP(H10)

    TTL_7474_DIP(J2)
    TTL_74107_DIP(J3)
    TTL_7402_DIP(J4)
    TTL_7486_DIP(J5)
    TTL_7493_DIP(J6)
    TTL_7404_DIP(J7)
    TTL_7402_DIP(J8)
    TTL_7474_DIP(J9)
    TTL_7474_DIP(J10)

    TTL_7404_DIP(K2)
    TTL_7400_DIP(K3)
    TTL_7408_DIP(K4)
    TTL_7408_DIP(K5)
    TTL_7493_DIP(K6)
    TTL_9316_DIP(K7)
    TTL_9322_DIP(K8)
    TTL_7474_DIP(K9)
    TTL_7474_DIP(K10)

    TTL_74107_DIP(L2)
    TTL_7486_DIP(L3)
    TTL_7402_DIP(L4)
    TTL_7420_DIP(L5)
    TTL_7474_DIP(L6)
    TTL_9316_DIP(L7)
    TTL_9322_DIP(L8)
    TTL_74107_DIP(L9)
    TTL_74107_DIP(L10)

    TTL_7404_DIP(M10)

    NETDEV_RSFF(LATCH)
    ALIAS(LATCH.1, LATCH.R)
    ALIAS(LATCH.2, LATCH.S)
    ALIAS(LATCH.3, LATCH.QQ)
    SWITCH2(COIN_SW)
    NET_C(COIN_SW.1, V5)
    NET_C(COIN_SW.2, GND)
    ALIAS(COIN.1, COIN_SW.Q)
    SWITCH2(START_SW)
    NET_C(START_SW.2, V5)
    NET_C(START_SW.1, GND)
    ALIAS(START.1, START_SW.Q)
    SWITCH2(DSW1)
    RES(C34_R, RES_K(1.0))
    CAP(C34_C, CAP_U(0.1))
    NET_C(C34_R.1, C34_C.2)
    ALIAS(C34.3, C34_R.1)
    ALIAS(C34.2, C34_R.2)
    ALIAS(C34.1, C34_C.1)
    NETDEV_DELAY(MISS_BUF)
	PARAM(MISS_BUF.L_TO_H, 15)
	PARAM(MISS_BUF.H_TO_L, 15)

	// Tie off unused TTL inputs.
	NET_C(GND, B1.4, B1.5, F10.1, F10.3, F10.13,
		M10.5, M10.9, M10.11, M10.13, E1.2, E1.3)
	NET_C(V5, E1.1, E1.4)

    /**************************************************************************
    * Signals                                                                 *
	**************************************************************************/
    ALIAS(QP_CLOCK, D7.5)
    ALIAS(QP_CLOCK_n, D7.6)

    ALIAS(H1, E6.12)
    ALIAS(H2, E6.9)
    ALIAS(H4, E6.8)
    ALIAS(H8, E6.11)
    ALIAS(H16, F6.12)
    ALIAS(H32, F6.9)
    ALIAS(H64, F6.8)
    ALIAS(H128, F6.11)
    ALIAS(H256, H6.5)
    ALIAS(H256_alt, J4.10)

    ALIAS(H2_n, D5.4)
    ALIAS(H8_n, D5.2)
    ALIAS(H128_n, D5.6)
    ALIAS(H256_n, H6.6)

    ALIAS(HRESET, D7.8)
    ALIAS(HRESET_n, D7.9)

    ALIAS(HBLANK, E4.8)
    ALIAS(HBLANK_n, E4.6)

    ALIAS(HSYNC, H5.5)
    ALIAS(HSYNC_n, H5.6)


    ALIAS(V1, K6.12)
    ALIAS(V2, K6.9)
    ALIAS(V4, K6.8)
    ALIAS(V8, K6.11)
    ALIAS(V16, J6.12)
    ALIAS(V32, J6.9)
    ALIAS(V64, J6.8)
    ALIAS(V128, J6.11)
    ALIAS(V128_alt, K3.6)
    ALIAS(V256, H6.3)

    ALIAS(V2_n, J7.2)
    ALIAS(V32_n, J7.10)
    ALIAS(V64_n, J7.6)
    ALIAS(V128_n, J7.8)
    ALIAS(V256_n, H6.2)

    ALIAS(VRESET, H5.8)
    ALIAS(VRESET_n, H5.9)

    ALIAS(VBLANK, J4.1)
    ALIAS(VBLANK_n, J4.13)


    ALIAS(AH, D4.12)
    ALIAS(AH_n, D5.8)
    ALIAS(BG, D4.6)
    ALIAS(BG_conj, L3.11)
    ALIAS(CF, D4.8)
    ALIAS(C, F4.10)
    ALIAS(F, F4.13)
    ALIAS(RH, E5.3)

    ALIAS(NS, K5.3)
    ALIAS(NS_conj, L3.3)
    ALIAS(MT, K2.12)
    ALIAS(MT_n, F7.6)
    ALIAS(RV, K2.2)
    ALIAS(RV_n, K4.6)
    ALIAS(O_n, K4.8)
    ALIAS(_4Z, K4.3)
    ALIAS(_3Z, K4.11)

    ALIAS(N_LINE, J2.8)
    ALIAS(B_LINE, J2.6)
    ALIAS(H_DISP_n, H2.6)
    ALIAS(U_n, K3.3)

    ALIAS(_1_WIN_n, L2.5)
    ALIAS(_2_WIN_n, L2.3)

    ALIAS(_1BB, A8.13)
    ALIAS(_1CC, A8.12)
    ALIAS(_1DD, A8.11)

    ALIAS(_2BB, B8.13)
    ALIAS(_2CC, B8.12)
    ALIAS(_2DD, B8.11)

    ALIAS(_3BB, D8.13)
    ALIAS(_3CC, D8.12)
    ALIAS(_3DD, D8.11)

    ALIAS(_4BB, E8.13)
    ALIAS(_4CC, E8.12)
    ALIAS(_4DD, E8.11)

    ALIAS(BALL, C1.13)
    ALIAS(BALL_n, D3.8)

    ALIAS(VA1, C4.14)
    ALIAS(VB1, C4.13)

    ALIAS(_1A, L9.3)
    ALIAS(_2A, L9.5)

    ALIAS(_1B, K9.5)
    ALIAS(_2B, K9.9)
    ALIAS(_3B, L10.3)
    ALIAS(_4B, L10.5)

    ALIAS(_1C, J9.5)
    ALIAS(_2C, J9.9)
    ALIAS(_3C, K10.5)
    ALIAS(_4C, K10.9)

    ALIAS(_1D, H9.5)
    ALIAS(_2D, H9.9)

    ALIAS(_1D_n, H9.6)
    ALIAS(_2D_n, H9.8)
    ALIAS(_3D_n, J10.6)
    ALIAS(_4D_n, J10.8)

    ALIAS(SERVE, A1.5)

    ALIAS(START, H10.5)
    ALIAS(ATTRAC_n, F9.6) // I guess writing out that last 'T' would have been too taxing ...


    /**************************************************************************
    * Layout - Page 1                                                         *
	**************************************************************************/
    // Clock Generation
	NET_C(XTAL.Q, F10.5)

    NET_C(V5, D7.4)
    NET_C(D7.6, D7.2)
    NET_C(F10.6, D7.3)
    NET_C(V5, D7.1)



    // Inverted H/V Signals
    NET_C(H2, D5.3)
    NET_C(H8, D5.1)
    NET_C(H128, D5.5)
    NET_C(V64, J7.5)
    NET_C(V32, J7.11)
    NET_C(V128, J7.9)

    NET_C(J7.8, K3.4)
    NET_C(J7.8, K3.5)



    // HSYNC
    NET_C(QP_CLOCK, E6.14)
    NET_C(E6.12, E6.1)
    NET_C(D7.8, E6.2)
    NET_C(D7.8, E6.3)

    NET_C(E6.11, F6.14)
    NET_C(F6.12, F6.1)
    NET_C(D7.8, F6.2)
    NET_C(D7.8, F6.3)

    NET_C(V5, H6.8)
    NET_C(F6.11, H6.9)
    NET_C(V5, H6.11)
    NET_C(D7.9, H6.10)

    NET_C(H6.6, J4.9)
    NET_C(H6.6, J4.8)

    NET_C(H256, E7.3)
    NET_C(H128, E7.5)
    NET_C(H64, E7.6)
    NET_C(H4, E7.12)
    NET_C(H2, E7.11)
    NET_C(H1, E7.4)
    NET_C(V5, E7.1)
    NET_C(V5, E7.2)

    NET_C(V5, D7.10)
    NET_C(E7.8, D7.12)
    NET_C(QP_CLOCK, D7.11)
    NET_C(V5, D7.13)


    NET_C(H16, E4.2)
    NET_C(H64, E4.1)

    NET_C(HRESET_n, E4.10)
    NET_C(E4.6, E4.9)

    NET_C(E4.8, E4.5)
    NET_C(E4.3, E4.4)

    NET_C(H64, D3.1)

    NET_C(H32, E4.13)
    NET_C(D3.2, E4.12)

    NET_C(D3.2, E3.12)
    NET_C(HBLANK, E3.13)

    NET_C(V5, H5.4)
    NET_C(E4.11, H5.2)
    NET_C(H16, H5.3)
    NET_C(E3.11, H5.1)




    // VSYNC
    NET_C(HRESET, K6.14)
    NET_C(K6.12, K6.1)
    NET_C(H5.8, K6.2)
    NET_C(H5.8, K6.3)

    NET_C(K6.11, J6.14)
    NET_C(J6.12, J6.1)
    NET_C(H5.8, J6.2)
    NET_C(H5.8, J6.3)

    NET_C(V5, H6.1)
    NET_C(J6.11, H6.12)
    NET_C(V5, H6.4)
    NET_C(H5.9, H6.13)

    NET_C(H6.3, C9.5)
    NET_C(V4, C9.4)
    NET_C(V1, C9.1)
    NET_C(V1, C9.2)

    NET_C(V5, H5.10)
    NET_C(C9.6, H5.12)
    NET_C(HRESET, H5.11)
    NET_C(V5, H5.13)

    NET_C(H5.8, J4.11)
    NET_C(J4.1, J4.12)

    NET_C(J4.13, J4.3)
    NET_C(V16, J4.2)

    NET_C(V8, K2.11)

    NET_C(K2.10, H4.5)
    NET_C(V4, H4.4)
    NET_C(J4.1, H4.3)

    NET_C(HSYNC, L3.10)
    NET_C(H4.6, L3.9)




    // HM Window
    NET_C(H128_n, F5.9)
    NET_C(H64, F5.13)
    NET_C(H32, F5.12)
    NET_C(H16, F5.10)

    NET_C(H128, E5.12)
    NET_C(H8, E5.13)

    NET_C(F5.8, E5.4)
    NET_C(E5.8, E5.5)

    NET_C(E5.6, E5.9)
    NET_C(E5.11, E5.10)

    NET_C(H32, D1.2)
    NET_C(H8, D1.1)

    NET_C(V5, E1.10)
    NET_C(V5, E1.12)
    NET_C(E5.8, E1.11)
    NET_C(D1.3, E1.13)

    NET_C(H256, D1.12)
    NET_C(E5.6, D1.13)

    NET_C(E1.9, D1.5)
    NET_C(H256_n, D1.4)

    NET_C(D1.11, D1.10)
    NET_C(D1.6, D1.9)

    NET_C(H16, L3.5)
    NET_C(H256, L3.4)

    NET_C(D1.8, K5.12)
    NET_C(H4, K5.13)

    NET_C(L3.6, D5.13)

    NET_C(D1.8, C1.5)
    NET_C(D1.8, C1.6)

    NET_C(D1.8, E5.2)
    NET_C(H256, E5.1)

    NET_C(L3.6, D4.13)
    NET_C(H8_n, D4.2)
    NET_C(K5.11, D4.1)

    NET_C(K5.11, D4.3)
    NET_C(H8, D4.4)
    NET_C(H16, D4.5)

    NET_C(K5.11, D4.11)
    NET_C(D5.12, D4.9)
    NET_C(H8_n, D4.10)

    NET_C(D4.12, D5.9)

    NET_C(D4.6, L3.13)
    NET_C(H256, L3.12)

    NET_C(D4.8, F4.8)
    NET_C(H256, F4.9)

    NET_C(D4.8, F4.11)
    NET_C(H256_n, F4.12)




    // VM Window ?
    NET_C(V4, J5.4)
    NET_C(V128_n, J5.5)

    NET_C(V128, J5.10)
    NET_C(V64_n, J5.9)

    NET_C(V128_n, J5.12)
    NET_C(V16, J5.13)

    NET_C(V128, J5.2)
    NET_C(V8, J5.1)

    NET_C(V32, K5.4)
    NET_C(J5.8, K5.5)

    NET_C(J5.11, J4.6)
    NET_C(J5.3, J4.5)

    NET_C(J5.6, K5.10)
    NET_C(K5.6, K5.9)

    NET_C(K5.8, K3.13)
    NET_C(J5.11, K3.12)

    NET_C(K3.11, K2.5)

    NET_C(J5.3, F7.9)
    NET_C(J5.3, F7.10)

    NET_C(K5.8, K4.2)
    NET_C(V128, K4.1)

    NET_C(K5.8, K4.12)
    NET_C(V128_n, K4.13)

    NET_C(K2.6, K5.1)
    NET_C(J5.3, K5.2)

    NET_C(K2.6, F7.4)
    NET_C(F7.8, F7.5)

    NET_C(K4.3, K4.4)
    NET_C(J4.4, K4.5)

    NET_C(K4.11, K4.10)
    NET_C(J4.4, K4.9)

    NET_C(V128_n, L3.2)
    NET_C(K5.3, L3.1)

    NET_C(F7.6, K2.13)

    NET_C(K4.6, K2.1)



    // Latch
    NET_C(E9.3, LATCH.1)
    NET_C(F9.8, LATCH.2)

    NET_C(LATCH.3, C1.8)
    NET_C(LATCH.3, C1.9)



    // Paddles
    NET_C(V256_n, A10.2)
    NET_C(RV, A10.4)

    NET_C(V256_n, B10.2)
    NET_C(RV, B10.4)

    NET_C(HSYNC_n, C10.2)
    NET_C(RH, C10.4)

    NET_C(HSYNC_n, D10.2)
    NET_C(RH, D10.4)


    NET_C(B_LINE, A9.8)
    NET_C(A10.3, A9.9)

    NET_C(B_LINE, A9.6)
    NET_C(B10.3, A9.5)

    NET_C(N_LINE, A9.3)
    NET_C(C10.3, A9.2)

    NET_C(N_LINE, A9.11)
    NET_C(D10.3, A9.12)


    NET_C(GND, A8.3)
    NET_C(GND, A8.4)
    NET_C(GND, A8.5)
    NET_C(GND, A8.6)
    NET_C(V5, A8.10)
    NET_C(C8.10, A8.7)
    NET_C(HSYNC, A8.2)
    NET_C(V5, A8.1)
    NET_C(A9.10, A8.9)

    NET_C(A8.15, C8.11)

    NET_C(_1D_n, B9.13)
    NET_C(C, B9.12)
    NET_C(C8.10, B9.9)
    NET_C(A9.10, B9.10)


    NET_C(GND, B8.3)
    NET_C(GND, B8.4)
    NET_C(GND, B8.5)
    NET_C(GND, B8.6)
    NET_C(V5, B8.10)
    NET_C(C8.12, B8.7)
    NET_C(HSYNC, B8.2)
    NET_C(V5, B8.1)
    NET_C(A9.4, B8.9)

    NET_C(B8.15, C8.13)

    NET_C(_2D_n, B9.1)
    NET_C(F, B9.2)
    NET_C(C8.12, B9.5)
    NET_C(A9.4, B9.4)


    NET_C(GND, D8.3)
    NET_C(GND, D8.4)
    NET_C(GND, D8.5)
    NET_C(GND, D8.6)
    NET_C(V5, D8.10)
    NET_C(C8.2, D8.7)
    NET_C(QP_CLOCK_n, D8.2)
    NET_C(V5, D8.1)
    NET_C(A9.1, D8.9)

    NET_C(D8.15, C8.1)

    NET_C(_3D_n, D9.12)
    NET_C(O_n, D9.10)
    NET_C(C8.2, D9.9)
    NET_C(A9.1, D9.13)


    NET_C(GND, E8.3)
    NET_C(GND, E8.4)
    NET_C(GND, E8.5)
    NET_C(GND, E8.6)
    NET_C(V5, E8.10)
    NET_C(C8.4, E8.7)
    NET_C(QP_CLOCK_n, E8.2)
    NET_C(V5, E8.1)
    NET_C(A9.13, E8.9)

    NET_C(E8.15, C8.3)

    NET_C(_4D_n, D9.1)
    NET_C(RV_n, D9.2)
    NET_C(C8.4, D9.4)
    NET_C(A9.13, D9.5)





    // Scores
    NET_C(_1_WIN_n, K8.2)
    NET_C(_2_WIN_n, K8.3)
    NET_C(_4C, K8.5)
    NET_C(_3C, K8.6)
    NET_C(_1D, K8.14)
    NET_C(_2D, K8.13)
    NET_C(_4B, K8.11)
    NET_C(_3B, K8.10)
    NET_C(H256, K8.1)
    NET_C(GND, K8.15)

    NET_C(_3D_n, L8.2)
    NET_C(_4D_n, L8.3)
    NET_C(_1C, L8.5)
    NET_C(_2C, L8.6)
    NET_C(_1A, L8.14)
    NET_C(_2A, L8.13)
    NET_C(_1B, L8.11)
    NET_C(_2B, L8.10)
    NET_C(V128, L8.1)
    NET_C(GND, L8.15)

    NET_C(K7.15, J7.3)

    NET_C(K8.9, K7.3)
    NET_C(K8.7, K7.4)
    NET_C(V5, K7.5)
    NET_C(V5, K7.6)
    NET_C(H8.8, K7.10)
    NET_C(J7.4, K7.7)
    NET_C(H2_n, K7.2)
    NET_C(H8.8, K7.9)
    NET_C(V5, K7.1)

    NET_C(L8.4, L6.10)
    NET_C(K7.15, L6.12)
    NET_C(H2_n, L6.11)
    NET_C(V5, L6.13)

    NET_C(H8.8, L5.2)
    NET_C(L6.8, L5.1)
    NET_C(H2, L5.4)
    NET_C(MT, L5.5)

    NET_C(L7.15, J7.13)

    NET_C(V2, J7.1)

    NET_C(L8.12, L7.3)
    NET_C(L8.9, L7.4)
    NET_C(L8.7, L7.5)
    NET_C(V5, L7.6)
    NET_C(V64, L7.10)
    NET_C(J7.12, L7.7)
    NET_C(V2_n, L7.2)
    NET_C(V64, L7.9)
    NET_C(V5, L7.1)

    NET_C(V5, L6.4)
    NET_C(L7.15, L6.2)
    NET_C(V2_n, L6.3)
    NET_C(L7.15, L6.1)

    NET_C(K8.12, L4.5)
    NET_C(V2, L4.6)

    NET_C(V128, H7.9)
    NET_C(H256, H7.10)

    NET_C(H7.8, L4.3)
    NET_C(L6.5, L4.2)

    NET_C(H64, H8.10)
    NET_C(H7.8, H8.9)

    NET_C(L4.1, L5.10)
    NET_C(L4.4, L5.12)
    NET_C(V64, L5.9)
    NET_C(AH_n, L5.13)




    // Playfield
    NET_C(V5, J2.10)
    NET_C(J2.8, J2.12)
    NET_C(BG_conj, J2.11)
    NET_C(HRESET_n, J2.13)

    NET_C(H64, D3.3)

    NET_C(L8.4, E3.4)
    NET_C(ATTRAC_n, E3.5)

    NET_C(E3.6, J3.8)
    NET_C(D3.4, J3.9)
    NET_C(E3.6, J3.11)
    NET_C(J2.9, J3.10)

    NET_C(NS, H2.3)
    NET_C(J3.6, H2.5)
    NET_C(J2.9, H2.4)

    NET_C(V5, J2.4)
    NET_C(J2.6, J2.2)
    NET_C(NS_conj, J2.3) // Schematic says NS, but then corners are wrong? Also N Line uses BG*
    NET_C(V256_n, J2.1)

    NET_C(V64, H4.2)
    NET_C(V32_n, H4.13)
    NET_C(V16, H4.1)

    NET_C(_1D_n, L2.8)
    NET_C(H4.12, L2.9)
    NET_C(_1D_n, L2.11)
    NET_C(J2.5, L2.10)

    NET_C(_2D_n, L2.1)
    NET_C(H4.12, L2.12)
    NET_C(_2D_n, L2.4)
    NET_C(J2.5, L2.13)

    NET_C(K8.4, H8.5)
    NET_C(ATTRAC_n, H8.4)

    NET_C(J2.6, F4.2)
    NET_C(H8.6, F4.3)

    NET_C(BG, K2.9)

    NET_C(K2.8, K3.2)
    NET_C(F4.1, K3.1)

    NET_C(K3.3, K3.10)
    NET_C(H2.6, K3.9)




    /**************************************************************************
    * Layout - Page 2                                                         *
	**************************************************************************/
    // Vertical Ball Control
    NET_C(H256, A7.1)
    NET_C(_2BB, A7.13)
    NET_C(H256_n, A7.9)
    NET_C(_1BB, A7.10)

    NET_C(H256, A7.3)
    NET_C(_2CC, A7.2)
    NET_C(H256_n, A7.5)
    NET_C(_1CC, A7.4)

    NET_C(H256, B7.1)
    NET_C(_2DD, B7.13)
    NET_C(H256_n, B7.9)
    NET_C(_1DD, B7.10)

    NET_C(SERVE, A6.10)
    NET_C(A7.8, A6.12)
    NET_C(A5.8, A6.11)
    NET_C(D2.6, A6.13)

    NET_C(ATTRAC_n, A6.4)
    NET_C(A7.6, A6.2)
    NET_C(A5.8, A6.3)
    NET_C(SERVE, A6.1)

    NET_C(ATTRAC_n, B6.10)
    NET_C(B7.8, B6.12)
    NET_C(A5.8, B6.11)
    NET_C(SERVE, B6.13)

    NET_C(V5, D6.10)
    NET_C(B5.3, D6.12)
    NET_C(L4.13, D6.11)
    NET_C(A5.8, D6.13)

    NET_C(H_DISP_n, H8.12) // Pin # not shown
    NET_C(A5.6, H8.13) // Pin # not shown

    NET_C(B9.8, A5.12)
    NET_C(B9.6, A5.13)

    NET_C(B6.9, B5.2)
    NET_C(V128, B5.1)

    NET_C(BALL_n, L4.11)
    NET_C(H8.11, L4.12) // Pin # not shown

    NET_C(BALL, A5.9)
    NET_C(A5.11, A5.10)

    NET_C(A6.9, B5.10)
    NET_C(D6.9, B5.9)

    NET_C(A6.5, B5.13)
    NET_C(D6.9, B5.12)

    NET_C(B6.9, B5.5)
    NET_C(D6.9, B5.4)

    NET_C(B5.6, D5.11)

    // Schematic calls this chip A6
    NET_C(B5.8, A4.10)
    NET_C(B5.11, A4.8)
    NET_C(B5.6, A4.3)
    NET_C(GND, A4.1)
    NET_C(D5.10, A4.11)
    NET_C(V5, A4.7)
    NET_C(V5, A4.4)
    NET_C(GND, A4.16)
    NET_C(GND, A4.13)




    // Horizontal Ball Control
    NET_C(V128, B7.5)
    NET_C(_4BB, B7.4)
    NET_C(V128_n, B7.3)
    NET_C(_3BB, B7.2)

    NET_C(V128, C7.9)
    NET_C(_4CC, C7.10)
    NET_C(V128_n, C7.1)
    NET_C(_3CC, C7.13)

    NET_C(V128, C7.5)
    NET_C(_4DD, C7.4)
    NET_C(V128_n, C7.3)
    NET_C(_3DD, C7.2)

    NET_C(SERVE, B6.4)
    NET_C(B7.6, B6.2)
    NET_C(A5.6, B6.3)
    NET_C(V5, B6.1)

    NET_C(ATTRAC_n, C6.10)
    NET_C(C7.8, C6.12)
    NET_C(A5.6, C6.11)
    NET_C(SERVE, C6.13)

    NET_C(ATTRAC_n, C6.4)
    NET_C(C7.6, C6.2)
    NET_C(A5.6, C6.3)
    NET_C(SERVE, C6.1)

    NET_C(V5, D6.4)
    NET_C(C5.3, D6.2)
    NET_C(L4.10, D6.3)
    NET_C(A5.6, D6.1)

    NET_C(U_n, E3.9)
    NET_C(A5.8, E3.10)

    NET_C(D9.8, A5.2)
    NET_C(D9.6, A5.1)

    NET_C(C6.5, C5.1)
    NET_C(H256, C5.2)

    NET_C(BALL_n, L4.9)
    NET_C(E3.8, L4.8)

    NET_C(BALL, A5.5)
    NET_C(A5.3, A5.4)

    NET_C(B6.5, C5.10)
    NET_C(C6.5, C5.9)

    NET_C(C6.9, C5.13)
    NET_C(C6.5, C5.12)

    NET_C(C6.5, C5.4)
    NET_C(D6.6, C5.5)

    NET_C(C5.8, D3.11)

    NET_C(C5.11, D3.13)

    NET_C(C5.8, C3.2)
    NET_C(C5.11, C3.1)

    NET_C(C3.3, C3.4)
    NET_C(VRESET, C3.5)

    NET_C(D3.12, B3.10)
    NET_C(C3.6, B3.12)
    NET_C(H4.8, B3.11)
    NET_C(V5, B3.13)

    NET_C(D3.10, B3.4)
    NET_C(B3.9, B3.2)
    NET_C(H4.8, B3.3)
    NET_C(V5, B3.1)

    NET_C(C3.6, A3.3)
    NET_C(B3.9, A3.4)
    NET_C(B3.5, A3.5)

    // Horizontal Ball Control, Continued
    NET_C(V5, F2.4)
    NET_C(A3.6, F2.2)
    NET_C(H4.8, F2.3)
    NET_C(E2.11, F2.1)

    NET_C(V5, F2.10)
    NET_C(F2.5, F2.12)
    NET_C(H4.8, F2.11)
    NET_C(E2.8, F2.13)

    NET_C(A3.6, K2.3)

    NET_C(F2.8, H2.9)
    NET_C(F2.6, H2.10)
    NET_C(K2.4, H2.11)

    NET_C(E2.11, D2.4)
    NET_C(E2.8, D2.5)

    NET_C(D2.6, D2.2)
    NET_C(C2.8, D2.1)

    NET_C(D2.3, E2.14)
    NET_C(E2.12, E2.1)
    NET_C(A2.10, E2.2)
    NET_C(A2.10, E2.3)



    // Horizontal Ball Counter
    NET_C(H2.8, D3.5)

    NET_C(C5.6, F4.5)
    NET_C(D3.6, F4.6)

    NET_C(D3.6, F3.3)
    NET_C(F4.4, F3.4)
    NET_C(GND, F3.5)
    NET_C(V5, F3.6)
    NET_C(HBLANK_n, F3.10)
    NET_C(V5, F3.7)
    NET_C(QP_CLOCK, F3.2)
    NET_C(H4.8, F3.9)
    NET_C(SERVE, F3.1)

    NET_C(GND, H3.3)
    NET_C(GND, H3.4)
    NET_C(GND, H3.5)
    NET_C(V5, H3.6)
    NET_C(V5, H3.10)
    NET_C(F3.15, H3.7)
    NET_C(QP_CLOCK, H3.2)
    NET_C(H4.8, H3.9)
    NET_C(SERVE, H3.1)

    NET_C(V5, J3.1)
    NET_C(H3.15, J3.12)
    NET_C(V5, J3.4)
    NET_C(SERVE, J3.13)

    NET_C(F3.15, H4.9)
    NET_C(H3.15, H4.10)
    NET_C(J3.3, H4.11)

    NET_C(J3.3, F5.1)
    NET_C(H3.15, F5.2)
    NET_C(F3.12, F5.5)
    NET_C(F3.11, F5.4)



    // Vertical Ball Counter
    NET_C(A4.9, B4.3)
    NET_C(A4.6, B4.4)
    NET_C(A4.2, B4.5)
    NET_C(A4.15, B4.6)
    NET_C(VBLANK_n, B4.10)
    NET_C(V5, B4.7)
    NET_C(HSYNC_n, B4.2)
    NET_C(C3.11, B4.9)
    NET_C(SERVE, B4.1)

    NET_C(GND, C4.3)
    NET_C(GND, C4.4)
    NET_C(GND, C4.5)
    NET_C(GND, C4.6)
    NET_C(V5, C4.10)
    NET_C(B4.15, C4.7)
    NET_C(HSYNC_n, C4.2)
    NET_C(C3.11, C4.9)
    NET_C(SERVE, C4.1)

    NET_C(B4.15, C3.12)
    NET_C(C4.15, C3.13)

    NET_C(C4.15, A3.13)
    NET_C(B4.11, A3.2)
    NET_C(B4.12, A3.1)

    NET_C(F5.6, C1.12)
    NET_C(A3.12, C1.11)

    NET_C(C1.13, D3.9)




    // Coin / Start Logic
    NET_C(COIN.1, C34.1)
    NET_C(V5, C34.2)

    NET_C(V5, E10.4)
    NET_C(C34.3, E10.2)

    NET_C(COIN.1, F10.11)

    NET_C(E10.3, F10.9)

    NET_C(V5, F9.10)
    NET_C(F10.10, F9.12)
    NET_C(F10.8, F9.11)
    NET_C(F10.10, F9.13)

    NET_C(F8.8, DSW1.1)
    NET_C(V5, DSW1.2)

    NET_C(V5, F8.4)
	NET_C(DSW1.Q, F8.2)
    NET_C(F9.9, F8.3)
    NET_C(V5, F8.1)

    NET_C(C1.10, F8.10)
    NET_C(V5, F8.12)
    NET_C(F9.5, F8.11)
    NET_C(F9.8, F8.13)

    NET_C(F8.9, E9.2)
    NET_C(F9.5, E9.1)

    NET_C(F8.8, E9.5)
    NET_C(START, E9.4)

    NET_C(C1.10, F9.4)
    NET_C(V5, F9.2)
    NET_C(H7.6, F9.3)
    NET_C(E9.6, F9.1)

    NET_C(V5, H10.10)
    NET_C(F9.5, H10.12)
    NET_C(START.1, H10.11)
    NET_C(C1.1, H10.13)

    NET_C(V5, H10.4)
    NET_C(H10.9, H10.2)
    NET_C(V256, H10.3)
    NET_C(C1.10, H10.1)

    NET_C(H10.6, M10.3)

    NET_C(C1.10, M10.1)

    NET_C(M10.4, C1.3)
    NET_C(M10.2, C1.2)

    NET_C(_1D_n, H7.12)
    NET_C(_2D_n, H7.13)

    NET_C(_1D_n, J8.9)
    NET_C(_2D_n, J8.8)

    NET_C(_3D_n, H7.1)
    NET_C(_4D_n, H7.2)

    NET_C(_3D_n, J8.5)
    NET_C(_4D_n, J8.6)

    NET_C(J8.10, F7.13)
    NET_C(H7.3, F7.12)

    NET_C(H7.11, F7.2)
    NET_C(J8.4, F7.1)

    NET_C(F7.11, H7.5)
    NET_C(F7.3, H7.4)




    // Miss, Hit, Serve, Sound logic
    NET_C(AH, B1.1)
    NET_C(MT_n, B1.2)

    NET_C(BALL, B1.9)
    NET_C(B1.3, B1.10)

    NET_C(B1.8, MISS_BUF.1)
    NET_C(MISS_BUF.2, C8.9)
    //NET_C(B1.8, C8.9)

    NET_C(A5.8, E3.2)
    NET_C(A5.6, E3.1)

    NET_C(V5, C2.10)
    NET_C(E3.3, C2.12)
    NET_C(C4.15, C2.11)
    NET_C(E3.3, C2.13)

    NET_C(GND, A2.4)
    NET_C(B1.8, A2.5)
    NET_C(V5, A2.3)

    NET_C(START, A2.12)
    NET_C(A2.7, A2.11)
    NET_C(V5, A2.13)

    NET_C(V5, A1.10)
    NET_C(A2.9, A1.12)
    NET_C(V128, A1.11)
    NET_C(A2.9, A1.13)

    NET_C(V5, A1.4)
    NET_C(A1.9, A1.2)
    NET_C(C, A1.3)
    NET_C(V5, A1.1)

    NET_C(A2.6, B2.9)
    NET_C(V32, B2.10)

    NET_C(VA1, B2.4)
    NET_C(C2.8, B2.5)

    NET_C(BALL, C3.10)
    NET_C(K3.8, C3.9)

    NET_C(C3.8, D2.13)
    NET_C(D2.8, D2.12)

    NET_C(D2.11, D2.10)
    NET_C(VRESET_n, D2.9)

    NET_C(V5, C2.4)
    NET_C(D2.11, C2.2)
    NET_C(V256, C2.3)
    NET_C(V5, C2.1)

    NET_C(VB1, B2.1)
    NET_C(C2.5, B2.2)

    NET_C(B2.8, A3.9)
    NET_C(B2.6, A3.10)
    NET_C(B2.3, A3.11)

    NET_C(ATTRAC_n, B2.12)
    NET_C(A3.8, B2.13)
	ALIAS(AUDIO, B2.11)
    // Score Counters
    NET_C(H256, J8.2)
    NET_C(C1.4, J8.3)

    NET_C(C1.4, J8.11)
    NET_C(H256_n, J8.12)

    NET_C(J8.1, L9.1)
    NET_C(C8.8, L9.12)
    NET_C(J8.1, L9.4)
    NET_C(H8.3, L9.13)

    NET_C(V5, K9.4)
    NET_C(K9.6, K9.2)
    NET_C(L9.2, K9.3)
    NET_C(H8.3, K9.1)

    NET_C(E9.8, J9.4)
    NET_C(J9.6, J9.2)
    NET_C(K9.6, J9.3)
    NET_C(E9.11, J9.1)

    NET_C(V5, H9.4)
    NET_C(H9.6, H9.2)
    NET_C(J9.6, H9.3)
    NET_C(H8.3, H9.1)


    NET_C(J8.13, L9.8)
    NET_C(C8.8, L9.9)
    NET_C(J8.13, L9.11)
    NET_C(H8.3, L9.10)

    NET_C(V5, K9.10)
    NET_C(K9.8, K9.12)
    NET_C(L9.6, K9.11)
    NET_C(H8.3, K9.13)

    NET_C(E9.8, J9.10)
    NET_C(J9.8, J9.12)
    NET_C(K9.8, J9.11)
    NET_C(E9.11, J9.13)

    NET_C(V5, H9.10)
    NET_C(H9.8, H9.12)
    NET_C(J9.8, H9.11)
    NET_C(H8.3, H9.13)

    NET_C(F8.5, C8.5)

    NET_C(C8.6, E9.12)
    NET_C(START, E9.13)

    NET_C(F8.5, E9.9)
    NET_C(START, E9.10)

    NET_C(E9.11, H8.1)
    NET_C(E9.8, H8.2)


    NET_C(_3Z, L10.1)
    NET_C(C8.8, L10.12)
    NET_C(_3Z, L10.4)
    NET_C(E9.8, L10.13)

    NET_C(V5, K10.4)
    NET_C(K10.6, K10.2)
    NET_C(L10.2, K10.3)
    NET_C(E9.8, K10.1)

    NET_C(E9.11, J10.4)
    NET_C(J10.6, J10.2)
    NET_C(K10.6, J10.3)
    NET_C(E9.8, J10.1)


    NET_C(_4Z, L10.8)
    NET_C(C8.8, L10.9)
    NET_C(_4Z, L10.11)
    NET_C(E9.8, L10.10)

    NET_C(V5, K10.10)
    NET_C(K10.8, K10.12)
    NET_C(L10.6, K10.11)
    NET_C(E9.8, K10.13)

    NET_C(E9.11, J10.10)
    NET_C(J10.8, J10.12)
    NET_C(K10.8, J10.11)
    NET_C(E9.8, J10.13)



    // Video Summing
    NET_C(B9.8, C9.9)
    NET_C(B9.6, C9.13)
    NET_C(D9.8, C9.10)
    NET_C(D9.6, C9.12)

    NET_C(C9.8, B1.12)
    NET_C(ATTRAC_n, B1.13)

    NET_C(B1.11, H2.13)
    NET_C(L5.8, H2.2)
    NET_C(L5.6, H2.1)

	// Power pins
	NET_C(V5, A1.14, A3.14, A5.14, A6.14, A7.14, A9.14, F2.14,
		B1.14, B2.14, B3.14, B5.14, B6.14, B7.14, B9.14,
		C1.14, C2.14, C3.14, C5.14, C6.14, C7.14, C8.14, C9.14,
		D1.14, D2.14, D3.14, D4.14, D5.14, D6.14, D7.14, D9.14,
		E1.14, E3.14, E4.14, E5.14, E7.14, E9.14,
		F4.14, F5.14, F7.14, F8.14, F9.14, F10.14,
		H2.14, H4.14, H5.14, H6.14, H7.14, H8.14, H9.14, H10.14,
		J2.14, J3.14, J4.14, J5.14, J7.14, J8.14, J9.14, J10.14,
		K2.14, K3.14, K4.14, K5.14, K9.14, K10.14,
		L2.14, L3.14, L4.14, L5.14, L6.14, L9.14, L10.14, M10.14)
	NET_C(GND, A1.7, A3.7, A5.7, A6.7, A7.7, A9.7, F2.7,
		B1.7, B2.7, B3.7, B5.7, B6.7, B7.7, B9.7,
		C1.7, C2.7, C3.7, C5.7, C6.7, C7.7, C8.7, C9.7,
		D1.7, D2.7, D3.7, D4.7, D5.7, D6.7, D7.7, D9.7,
		E1.7, E3.7, E4.7, E5.7, E7.7, E9.7,
		F4.7, F5.7, F7.7, F8.7, F9.7, F10.7,
		H2.7, H4.7, H5.7, H6.7, H7.7, H8.7, H9.7, H10.7,
		J2.7, J3.7, J4.7, J5.7, J7.7, J8.7, J9.7, J10.7,
		K2.7, K3.7, K4.7, K5.7, K9.7, K10.7,
		L2.7, L3.7, L4.7, L5.7, L6.7, L9.7, L10.7, M10.7)

	// 7493 counters use pins 5 and 10 for power.
	NET_C(V5, E2.5, E6.5, F6.5, J6.5, K6.5)
	NET_C(GND, E2.10, E6.10, F6.10, J6.10, K6.10)

	// 16-pin TTL packages.
	NET_C(V5, A4.5, A8.16, B4.16, B8.16, C4.16, D8.16, E8.16,
		F3.16, H3.16, K7.16, K8.16, L7.16, L8.16)
	NET_C(GND, A4.12, A8.8, B4.8, B8.8, C4.8, D8.8, E8.8,
		F3.8, H3.8, K7.8, K8.8, L7.8, L8.8)

	// Resistive video summing network
	RES(VIDEO_R1, RES_K(1))
	RES(VIDEO_R2, RES_K(1))
	RES(VIDEO_R3, RES_K(1))
	NET_C(K3.8, VIDEO_R1.1)
	NET_C(C1.13, VIDEO_R2.1)
	NET_C(H2.12, VIDEO_R3.1)
	NET_C(VIDEO_R1.2, VIDEO_R2.2, VIDEO_R3.2)
	ALIAS(videomix, VIDEO_R1.2)

	ALIAS(hsync_n, H5.6)
	ALIAS(vblank_n, J4.13)
	TTL_7408_AND(composite_sync, hsync_n, vblank_n)
	ALIAS(COMPOSITE_SYNC, composite_sync.Q)
}