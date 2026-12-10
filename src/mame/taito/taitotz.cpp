// license:BSD-3-Clause
// copyright-holders:Ville Linde
/*
   Taito Type-Zero hardware

   Driver by Ville Linde


Landing High Japan PCB info
===========================

Taito Landing High

Top board
    silkscreened        TYPE-ZERO MOTHER PCB

    stickered       298100308
                K11X0886A
                JC101

.5  29LV400BC-90        stamped E68-05-1
.6  29LV400BC-90        stamped E68-04-1
.24 PALV 18V8-10JC      stamped E68-06


IC30    Taito TCG020AGP
IC26    IDT7024 S35J V9928P
IC10    IBM EMPPC603eBG-100
IC53    ADV7120KP30 9926 F101764.1
IC16,17         M54256V32A-10
IC15,25,31,39,45,49,44  48D4811650GF-A10-9BT
IC27,36         D4564163G5-A10n-9JF
IC 41,46,42,47      D4516161AG5-A10B-9F
IC43            QSV991-7JRI
66.6667 Oscillator near IC43

Bottom board
    silkscreened        JC101 DAUGHTER PCB

    stickered       K91J0775A
                LANDING H.JAPAN

                299100308

                M43J0741A
                LANDING H.JAPAN

.14 27c1001     stickered   E82
                    03*

.15 27c1001     stickered   E82
                    04*

.44 PALCE16V8H  stamped     E82-01

.45 PALCE22V10H stamped     E82-02

IC40    Toshiba TMP95C063F
IC55    Panasonic MN89306
EPSON 9X5C oscillator near IC55
IC56    HY57V161610D TC-10
IC22    ID7133 SA70J
25.000 oscillator near IC22
IC11    Xilinx XC9572
IC5 HY5118164C JC-60
IC10    ZOOM ZSG-2
IC20    ZOOM ZFX 2 HD 96NE2VJ
IC26    TM TECH  UA4464V T224162B-28J
IC7 Panasonic MN1020819DA E68-01
20.000 oscillator near IC7



Power Shovel additional I/O PCB info
====================================

TMP95C063F
OKI 6295 x 2 each with a 1.056MHz resonator

6.2MHz OSC
18.4320MHz OSC

HIN239CB (+5v Powered RS-232 Transmitter/Receiver - 120kbps)
LC321664AM-80 (1Meg (65536 words x 16bits) DRAM)
74HC4040A (12-Stage Binary Ripple Counter)

E74-07.IC6 & E74-08.IC8 are the OKI samples and are identical
E74-06.IC2 is the TMP95C063 program code.



Raizin Ping Pong
Taito 2002

This game runs on Taito Type Zero hardware.

PCB Layout
----------

TYPE ZERO MOTHER PCB
K11X0878A
J1100365A
K11X0951A (Sticker)
|-----------------------------------------------------------|
|   D4811650 D4811650 D4811650 D4811650 D4811650  E87-02.IC6|
|   D4811650 D4811650 D4811650                              |
|                                                           |
|G                                     M54V25632            |
|                        |-----------|            E87-01.IC5|
|   AD8073               | TAITO     |                      |
|                        | TCG020AGP | M54V25632            |
|        HY57V161610     |           |                      |
|   ADV7120KP30          |           |                      |
|        HY57V161610     |           |                      |
|        HY57V161610     |-----------|                      |
|        HY57V161610      V54C365164                        |
|                         V54C365164                        |
|                                                           |
|                                PAL16V8                    |
|               QS5V991          (E68-06)                   |
|            66.6667MHz                                     |
|                                  |-------|M51955A         |
|                                  |       |      |-------| |
|                                  |IDT7024|      |PPC603E| |
|                                  |       |      |       | |
|                                  |-------|      |-------| |
|                                                           |
|-----------------------------------------------------------|


TYPE ZERO DAUGHTER PCB
K9100745A
J9100491A
RIZINGPINGPONG K91J0905A (Sticker)
RIZINGPINGPONG M43J0775A (Sticker)
|-----------------------------------------------------------|
|RESET_SW  5.5V        RTC64613                             |
|          SUPERCAP  MB3790               F14-02.IC15       |
|DS14C239              LC3564                               |
|                                         F14-01.IC14       |
|        IDC40       LC321664                               |
|TD62064                                               20MHz|
|          TOSHIBA            IDT7133         MN1020819     |
|          TMP95C063                          (E68-01)      |
|                     PAL16V8                               |
|                     (E68-03)  25MHz XC9572                |
|                                             HY5118164     |
|             3.686MHz                                      |
|                                                           |
|C        SN74S1057                                         |
|                                                           |
|                                                           |
|                                 ZOOM      ZOOM            |
|                      V53C16258  ZFX-2     ZSG-2           |
|                                                           |
|                 MC3418          GM71C17403  GM71C17403    |
|           LA2650     LC78834M                             |
|                                 GM71C17403  GM71C17403    |
|                                                           |
|-----------------------------------------------------------|
Notes:
      Connectors C (daughter) and G (main) join to filter board
      IDC40 - IDE HDD connector for Quantum Fireball LCT 4.3AT LA04A011 Rev 01-A
              Serial number 691934013492 DGPXX
              Sticker on HDD reads.....
              4.3GB QUANTUM
              QML04300LA-A
              RIZING PING PONG EXP
              M9005557A VER. 2.01O  (note '01O' is slightly scratched and could be incorrect)


*/

#include "emu.h"

#include "bus/ata/ataintf.h"
#include "bus/ata/hdd.h"
#include "cpu/powerpc/ppc.h"
#include "cpu/mn10200/mn10200.h"
#include "cpu/tlcs900/tmp95c063.h"
#include "machine/nvram.h"
#include "sound/zsg2.h"
#include "video/poly.h"

#include "emuopts.h"
#include "fileio.h"
#include "screen.h"
#include "speaker.h"

#include "corefloat.h"
#include "multibyte.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#define LOG_PPC_TO_TLCS_COMMANDS    (1U << 1)
#define LOG_TLCS_TO_PPC_COMMANDS    (1U << 2)
#define LOG_PPC_TLCS                (LOG_PPC_TO_TLCS_COMMANDS | LOG_TLCS_TO_PPC_COMMANDS)
#define LOG_VIDEO_REG_1_RD          (1U << 3)
#define LOG_VIDEO_REG_2_RD          (1U << 4)
#define LOG_VIDEO_REG_UNK_RD        (1U << 5)
#define LOG_VIDEO_REG_RD            (LOG_VIDEO_REG_1_RD | LOG_VIDEO_REG_2_RD | LOG_VIDEO_REG_UNK_RD)
#define LOG_VIDEO_REG_1_WR          (1U << 6)
#define LOG_VIDEO_REG_2_WR          (1U << 7)
#define LOG_VIDEO_REG_UNK_WR        (1U << 8)
#define LOG_VIDEO_REG_WR            (LOG_VIDEO_REG_1_WR | LOG_VIDEO_REG_2_WR | LOG_VIDEO_REG_UNK_WR)
#define LOG_VIDEO_REG               (LOG_VIDEO_REG_RD | LOG_VIDEO_REG_WR)
#define LOG_VIDEO_CHIP_UNK_RD       (1U << 9)
#define LOG_VIDEO_CHIP_UNK_WR       (1U << 10)
#define LOG_VIDEO_CHIP_UNK          (LOG_VIDEO_CHIP_UNK_RD | LOG_VIDEO_CHIP_UNK_WR)
#define LOG_DIRECT_FIFO             (1U << 11)
#define LOG_TNL_FIFO                (1U << 12)
#define LOG_RTC_UNK_RD              (1U << 13)
#define LOG_RTC_UNK_WR              (1U << 14)
#define LOG_RTC                     (LOG_RTC_UNK_RD | LOG_RTC_UNK_WR)
#define LOG_VIDEO_MEM_UNK_RD        (1U << 15)
#define LOG_VIDEO_MEM_UNK_WR        (1U << 16)
#define LOG_VIDEO_MEM_UNK           (LOG_VIDEO_MEM_UNK_RD | LOG_VIDEO_MEM_UNK_WR)
#define LOG_SOUND                   (1U << 17)
#define LOG_LAN                     (1U << 18)
#define LOG_ALL                     (LOG_PPC_TLCS | LOG_VIDEO_REG | LOG_VIDEO_CHIP_UNK | LOG_DIRECT_FIFO | LOG_TNL_FIFO | LOG_RTC | LOG_VIDEO_MEM_UNK | LOG_SOUND | LOG_LAN)

#define VERBOSE (0)

#include "logmacro.h"

/*
    Interesting mem areas

    0x40080400...0x400807fc: PPC Interrupt handler table for TLCS900 interrupts (called from 0x4002ea80)
        0x40080440 (0x10): 0x4003b274       (0xfc06f7 on TLCS sets 0x1000)
        0x400804c0 (0x30): 0x4003f1e4       (INT1 handler on TLCS sets 0x3010)  (comms, could be IEEE1394)
        0x40080500 (0x40): 0x4002ed94       (debug/trace)
        0x40080504 (0x41): 0x4002ede4       (debug/break)
        0x40080540 (0x50): 0x4003c21c                                                           0x5001: sets 0x00000001 in 0x40049c58
        0x40080740 (0xd0): 0x4002ecc0       (INT3 handler on TLCS sets 0xd000)  (VBlank?)
        0x400807c0 (0xf0): 0x4002eae4       (0xfc0a44 on TLCS sets 0xf001)

    PPC -> TLCS Commands:
        0x1000:            0x4003a9e0()                             HDD Reset
        0x1001:            0x4003aa14()                             HDD Init. Writes HDD status and error to io_shared[0x1a00].
        0x1010:            0x4003aaf4(), 0x4003ab8c()               HDD Read Sector
        0x1020:            0x4003ac1c()                             HDD Write Sector
        0x4000:            ?                                        Related to sound loading?
        0x4001:            0x400429b0()                             MBox related
        0x4002:            ?                                        Loads a byte from MBox ram. Address in io_shared[0x1c04]
        0x4003:            ?                                        Writes a byte into MBox ram. Address in io_shared[0x1c04], data in io_shared[0x1c06].
        0x4004:            0x40042bc4(), 0x40042c50()               Play music/sound? Params in io_shared[0x1c08...0x1c12]
        0x5000:            0x4003bc68()                             Reset RTC?
        0x5010:            0x4003bb68()                             Read RTC
        0x5020:            0x4003bbec()                             Write RTC
        0x6000:            ?                                        Backup RAM Read. Address in io_shared[0x1d00].
        0x6010:            ?                                        Backup RAM Write. Address in io_shared[0x1d00].
        0x7000:            0x4003d1c4()
        0x7001:            0x4003d28c()
        0x7002:            0x4003d4ac()
        0x7003:            0x4003d508()
        0x7004:            0x4003d554()
        0x7005:            0x4003d168()
        0x8000:            ?                                        Used by vibration (force feedback?) on pwrshovl
        0x9100:            ?                                        Dendego3 speedometer and brake meter. io_shared[0x1c3c] = speed, io_shared[0x1c3e] = brake
        0xa000:            ?                                        Used by vibration (force feedback?) on pwrshovl
        0xf000:            0x4002f328() TLCS_Init
        0xf010:            0x4002f074()                             Enables TLCS watchdog timer
        0xf011:            0x4002f0a8()                             Disables TLCS watchdog
        0xf020:            ?
        0xf055:            0x4002f0dc()                             Enables TLCS watchdog and infloops the TLCS
        0xf0ff:            ?                                        TLCS soft reset?

    TLCS -> PPC Commands:
        0x10xx:            0xfc06f7()                               HDD Command ack?
                                                                    0x40094ec8:
                                                                        0x00:   IDLE
                                                                        0x10:   READ
                                                                        0x11:   READ SECTOR
                                                                        0x12:   READ ALL
                                                                        0x20:   WRITE
                                                                        0x21:   WRITE SECTOR
                                                                        0x22:   WRITE ALL
                                                                        0x30:   VENDER
                                                                        0xff:   ERROR
                                                                        0x??:   UNKNOWN
        0x3010:            0xfc071c() int1 handler                  Comm IRQ, IEEE1394
        0x40xx:            ?                                        Debug
        0x41xx:            ?                                        Debug
        0x5001:            ?                                        RTC?
        0xd000:            0xfc06b4() int3 handler                  VBlank? Runs a counter on the PPC side
        0xf001:            0xfc0a44()                               PPC sync?


    BG2 intro packet writes:

    construction?
    0x4012f390()
        -> 0x401304f0() scene graph parser?
            -> 0x40130d60()
                -> 0x401aff48()     R3 = dest, R4 = source, R5 = length

    0x40174674()
    0x401ba294()
                            R3 = 0x000007d0, R4 = 0x40707bac, R5 = 0x00000398

                            f1 00 00 63 0c 00 00 7f 0c 00 00 00 08 00 00 00
                            00 40 01 3e 00 00 81 00 00 00 7f 00 00 7f 00 00
                            00 40 3e 3e 00 00 7f 00 00 00 7f 00 00 7f 00 00
                            00 40 3e 00 00 00 7f 00 00 00 81 00 00 7f 00 00
                            00 40 01 00 00 00 81 00 00 00 81 00 00 7f 00 00
                            f1 00 00 69 00 00 7f 00 0c 7f 00 00 0d 00 00 7f
                            00 40 00 3f 00 00 e0 40 00 00 00 00 00 7f 7f 00
                            00 40 00 00 00 00 e0 40 00 00 00 00 00 7f 81 00
                            00 40 1f 00 00 00 1f c0 00 00 00 00 00 7f 81 00
                            00 40 1f 3f 00 00 1f c0 00 00 00 00 00 7f 7f 00
                            ...

                            R3 = 0x00000b68, R4 = 0x40707e58, R5 = 0x00001000

                            e1 00 00 73 00 81 00 00 04 00 00 00 0c 00 00 00
                            00 40 06 00 00 94 fd d1 00 d2 82 ce 00 2e 03 ef
                            00 40 06 00 00 99 fd d1 00 c0 82 ce 00 df 00 40
                            00 40 06 02 00 91 fd d1 00 ef 88 9e 00 c7 fc 40
                            00 40 06 1f 00 88 fd d1 00 00 b8 60 00 26 03 ef
                            e0 00 00 73 00 81 00 00 04 00 00 00 0c 00 00 00
                            00 40 06 1f 00 8b fd d1 00 00 b8 60 00 d0 fc 40
                            00 40 06 1f 00 88 fd d1 00 00 b8 60 00 26 03 ef
                            00 40 06 02 00 91 fd d1 00 ef 88 9e 00 c7 fc 40
                            ...

                            R3 = 0x00001b68, R4 = 0x40707e58, R5 = 0x00000d19
                            R3 = 0x00075770, R4 = 0x40443e2c, R5 = 0x00000014
                            R3 = 0x00075784, R4 = 0x40443e7c, R5 = 0x00000014
                            R3 = 0x00075798, R4 = 0x40443ecc, R5 = 0x00000014
                            R3 = 0x000757ac, R4 = 0x40443f1c, R5 = 0x00000014
                            R3 = 0x000757c0, R4 = 0x40443e6c, R5 = 0x00000014

                            R3 = 0x00062ca0, R4 = 0x409cfa70, R5 = 0x000001e0
                            R3 = 0x00008ca0, R4 = 0x409f8f70, R5 = 0x000002c5
                            R3 = 0x00002ba4, R4 = 0x40fffaf0, R5 = 0x00000028
                            R3 = 0x0001f4a0, R4 = 0x40a06350, R5 = 0x00000340
                            R3 = 0x00002bcc, R4 = 0x40fffaf0, R5 = 0x00000028

                            R3 = 0x00000190, R4 = 0x40fff8f8, R5 = 0x00000014

    0x40188514()
                            R3 = 0x0000d818, R4 = 0x40ffcce0, R5 = 0x00000bc0

                            00 00 00 dd 00 00 00 00 00 00 00 00 00 00 00 00
                            00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
                            00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
                            00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
                            ...

                            R3 = 0x0001494c, R4 = 0x40ffcce0, R5 = 0x00000bc0

    0x40116c28():       Draws 2D images
                            R3 = 0x009e0c7a, R4 = 0x40a7c3bc, R5 = 0x0000007c

    0x40116a80():       Clears 2D images?
                            R3 = 0x009f6308, R4 = 0x40a9a784, R5 = 0x000000f0



        -> 0x40116430():    R3 = dest (|= 0x30800000), R4 = source, R5 = num words
            -> 0x401162ac() WriteVideoMem:      R3 = source, R4 = dest, R5 = num words
                -> 0x401064b0() Write video data using FIFO:        R3 = source, R4 = dest, R5 = num words (must be divisible by 8)
                -> 0x40106668() Write video data using write port:  R3 = source, R4 = dest, R5 = num words



    0x40106788(): FIFO Packet write:            R3 = source, R4 = select between cmd 0 and 1, R5 = num words (must be divisible by 8)



    BG2: 4x4 Matrices at 0x40223218
            word 0: ?? (0x62e6c, 0xf20a0, ...)      anded by 0x1fffff on read, or'd by 0xff800000, or'd by 0x400000 if no matrix, store -> [0x00]
            word 1: ?? (usually zero)
            word 2: float (often 1.0)               multiplied by 31.0f, converted to (int), anded by 0x1f, or by 0x80 if word 1 == 1, store -> [0x08]
            word 3: float                           if (exponent < 1, mult by 0.5), store -> [0x04]
            word 4: usually 0x00000001              if 0, matrix not stored
            16x float: 4x4 matrix
                matrix[0][0] -> store [0x10]
                matrix[1][0] -> store [0x14]
                matrix[2][0] -> store [0x18]
                matrix[3][0] -> store [0x1c]
                ...
            word 0: Pointer to another matrix
            word 1: Pointer to another matrix

        0x401afffc(): Write

    0x40118af0():
        -> 0x401195e0(): Read   (Transposes matrix, only columns 0-2 stored + 4 extra command words)

        -> 0x40118080: Read, store to [0x40362314+], never read


    Display list top?:      0x403408c0 (pointer to at 0x4020b80c)
                 bottom?:   0x403608e4 (pointer to at 0x4020b81c)

    0x40123fcc():
        -> 0x401186c8():    Display list parser?

    0x40117fb4():   Insert command to disp list. R3 = command word

    Display list format
    -------------------
        0xffff0010: ?

        0xffff0011: Draw Polygon Object
                    Word 0: Polygon data address (21 bits) in screen RAM (in dwords). If 0x400000 set, no matrix.
                    Word 1: Object scale (float), if <1.0f multiply scale by 2.0f
                    Word 2: 0x80 = object alpha enable, 0x1f = object alpha (0x1f = opaque)
                    Word 3: ?
                    Words 4...15: 4x3 matrix

        0xffff0020: ? (no parameters)

        0xffff0021: Draw Pretransformed Polygon (used for drawing the background images)
                    Word 0: Address? (if 0x400 set, 24 words)
                    Word 1: Texture number (* 0x4000 to address the texture)
                    Word 2: ?
                    Word 3: ? (usually 0)

        Vertex data: 4 or 5 groups of 4 words
                     Word 0: XY coordinates. X in high 16 bits, Y in low 16 bits.
                     Word 1: Z value?
                     Word 2: UV coordinates. U in high 16 bits, V in low 16 bits (possibly shifted left by 4?)
                     Word 3: ? (usually 0)

        0xffff0022: ? (1 word)
                    Word 0: ? (Set to 0x00000001 before drawing the background. Z-buffer read disable?)

        0xffff0030: ? (2 + n words) FIFO write?
                    Word 0: ?
                    Word 1: Word count
                    Words 2...n: ?

        0xffff0080: Display List Call?

        0xffff00ff: End of List?

    Polygon data format
    -------------------

    Word 0:
                    ---x---- -------- -------- --------     1: this is the last polygon of the model
                    ------x- -------- -------- --------     ?
                    -------x -------- -------- --------     0: triangle, 1: quad
                    -------- -------- -----xxx xxxxxxxx     Texture number (* 0x4000 to address the texture)

    Word 1:
                    x------- -------- -------- --------     ?
                    ----xx-- -------- -------- --------     ?
                    -------- xxxxxxxx -------- --------     Polygon Normal X (signed 1.7 fixed point)
                    -------- -------- xxxxxxxx --------     Polygon Normal Y (signed 1.7 fixed point)
                    -------- -------- -------- xxxxxxxx     Polygon Normal Z (signed 1.7 fixed point)

    Word 2:
                    x------- -------- -------- --------     ?
                    ----x--- -------- -------- --------     ?
                    -----x-- -------- -------- --------     ?
                    ------x- -------- -------- --------     Enable environment mapping?
                    -------x -------- -------- --------     ?
                    -------- xxxxxxxx -------- --------     Tangent X (signed 1.7 fixed point)
                    -------- -------- xxxxxxxx --------     Tangent Y (signed 1.7 fixed point)
                    -------- -------- -------- xxxxxxxx     Tangent Z (signed 1.7 fixed point)

    Word 3:
                    x------- -------- -------- --------     ?
                    ----xx-- -------- -------- --------     Tex mode? (more than 2 bits?)
                                                            00: Tex 0: color, Tex 1: color with pre-lighting (used by BG2 attract mode trackpieces)
                                                            01: Tex 0: alpha mask?, Tex 1: inverse alpha? (used by car shadow)
                                                            10: Tex 0: alpha mask, Tex 1: color (additive alpha, used by headlights, etc.)
                                                            11: Tex 0: color, Tex 1: environment map? (used by cars)
                    -------x -------- -------- --------     ?
                    -------- xxxxxxxx -------- --------     Bi-normal X (signed 1.7 fixed point)
                    -------- -------- xxxxxxxx --------     Bi-normal Y (signed 1.7 fixed point)
                    -------- -------- -------- xxxxxxxx     Bi-normal Z (signed 1.7 fixed point)

                    e1000096 0c43cca2 02000000 0c000000     Car model (with env map?)
                    e100009a 007f0000 000083ea 0c001784     Part with bump-mapping
                    f1000068 0c007f00 0c7f0000 0500007f     Car shadow
                    e100006a 0c00007f 0c000000 08000000     Light
                    e1000127 0c00007f 0c000000 08000000     Fireworks (alpha mask?)
                    e1000185 0cee7d03 0c000000 00000000     Trackpiece
                    f1000068 0c007f00 0c7e0000 0400007f     Car shadow (BG2 0x1f160)

    Vertex data: 3x (triangle) or 4x (quad) 4 words
    Word 0:
                    -------- -------- -------- xxxxxxxx     Texture V coordinate (0..63 with max 4x repeat)
                    -------- -------- xxxxxxxx --------     Texture U coordinate (0..63 with max 4x repeat)
                    -------- xxxxxxxx -------- --------     Usually 0x40. HUD elements set 0xff. Emissive?
                    xxxxxxxx -------- -------- --------     ? (seen 0x00, 0x83, 0x40)

    Word 1:
                    -------- -------- xxxxxxxx xxxxxxxx     Vertex X coordinate (signed 8.8 fixed point)
                    -------- xxxxxxxx -------- --------     Normal X (signed 1.7 fixed point)
                    xxxxxxxx -------- -------- --------     ? (seen 0x00, 0x83, 0x40)

    Word 2:
                    -------- -------- xxxxxxxx xxxxxxxx     Vertex Y coordinate (signed 8.8 fixed point)
                    -------- xxxxxxxx -------- --------     Normal Y (signed 1.7 fixed point)
                    xxxxxxxx -------- -------- --------     ? (seen 0x00, 0x83, 0x40)

    Word 3:
                    -------- -------- xxxxxxxx xxxxxxxx     Vertex Z coordinate (signed 8.8 fixed point)
                    -------- xxxxxxxx -------- --------     Normal Z (signed 1.7 fixed point)
                    xxxxxxxx -------- -------- --------     ? (seen 0x00, 0x83, 0x40)

    3D registers
    ------------

    0x00000100:     xxxxxxxx xxxxxxxx -------- --------     Viewport Y?
                    -------- -------- xxxxxxxx xxxxxxxx     Viewport X?

    0x00000101:     xxxxxxxx xxxxxxxx -------- --------     Viewport center X? (usually 255 or 240)
                    -------- -------- xxxxxxxx xxxxxxxx     Viewport center Y? (usually 200 or 191)

    0x00000102:     xxxxxxxx xxxxxxxx -------- --------     ? (usually 0x100)
                    -------- -------- xxxxxxxx xxxxxxxx     ? (usually 0x100 or 0xc0)

    0x00000103:

    0x00000104:

    0x10000100:     -------x xxxxxxxx -------- --------     \ Screen space light vector? (changes during camera movement)
                    -------- -------- -------x xxxxxxxx     / (int)(N * 127.0f)

    0x10000101:     -------- -------x -------- --------     ?
                    -------- -------- -------- -xxxxxxx     ? (int)(N * 127.0f)

    0x10000102:     xxxxxxxx xxxxxxxx -------- --------     Diffuse light color (ARGB1555)
                    -------- -------- xxxxxxxx xxxxxxxx     Ambient light color (ARGB1555)

    0x10000103:     x------- -------- -------- --------     ?
                    -xxxxxxx xxxxxxxx -------- --------     ?
                    -------- -------- ---xxxxx --------     \ ? converted from floats to int 0..31
                    -------- -------- -------- ---xxxxx     /

    0x10000104:

    0x10000105:
*/


namespace {

#define PPC_TLCS_COMM_TRIGGER           12345
#define TLCS_PPC_COMM_TRIGGER           12346

struct PLANE
{
	float x, y, z, d;
};

typedef float VECTOR3[3];

struct taitotz_polydata
{
	u32 texture;
	u32 alpha;
	u32 flags;
	bool addblend;
	int diffuse_r, diffuse_g, diffuse_b;
	int ambient_r, ambient_g, ambient_b;
	int specular_r, specular_g, specular_b;
	VECTOR3 light;
	u32 fog;
};

class taitotz_renderer;

class taitotz_state : public driver_device
{
public:
	taitotz_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag),
		m_screen(*this, "screen"),
		m_maincpu(*this, "maincpu"),
		m_iocpu(*this, "iocpu"),
		m_work_ram(*this, "work_ram"),
		m_ata(*this, "ata"),
		m_soundcpu(*this, "soundcpu"),
		m_zsg2(*this, "zsg2"),
		m_zsg2_ram(*this, "zsg2"),
		m_hdd_image(*this, "ata:0:hdd:image"),
		m_config(*this, "CONFIG"),
		m_scr_base(0),
		m_hdd_serial_number(nullptr)
	{
	}

	void taitotz(machine_config &config) ATTR_COLD;
	void landhigh(machine_config &config) ATTR_COLD;

	void init_batlgr2a() ATTR_COLD;
	void init_batlgr2() ATTR_COLD;
	void init_pwrshovl() ATTR_COLD;
	void init_batlgear() ATTR_COLD;
	void init_dendego3() ATTR_COLD;
	void init_landhigh() ATTR_COLD;
	void init_landhigha() ATTR_COLD;
	void init_raizpin() ATTR_COLD;
	void init_raizpinj() ATTR_COLD;
	void init_styphp() ATTR_COLD;

	required_device<screen_device> m_screen;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

private:
	static constexpr bool ENABLE_DEBUG_PRINTS = false;
	static constexpr bool ENABLE_DEBUG_RAM = false;

	void landhigh_tlcs900h_mem(address_map &map) ATTR_COLD;
	void ppc603e_mem(address_map &map) ATTR_COLD;
	void tlcs900h_mem(address_map &map) ATTR_COLD;

	u64 ppc_common_r(offs_t offset, u64 mem_mask = ~0);
	void ppc_common_w(offs_t offset, u64 data, u64 mem_mask = ~0);
	u64 ieee1394_r(offs_t offset, u64 mem_mask = ~0);
	void ieee1394_w(offs_t offset, u64 data, u64 mem_mask = ~0);

	void dump_video_ram();
	u32 screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	void draw_tile(u32 pos, u32 tile);
	void vblank(int state);
	u64 video_chip_r(offs_t offset, u64 mem_mask = ~0);
	void video_chip_w(offs_t offset, u64 data, u64 mem_mask = ~0);
	u64 video_fifo_r(offs_t offset, u64 mem_mask = ~0);
	void video_fifo_w(offs_t offset, u64 data, u64 mem_mask = ~0);
	u32 video_mem_r(u32 address);
	void video_mem_w(u32 address, u32 data);
	u32 video_reg_r(u32 reg);
	void video_reg_w(u32 reg, u32 data);

	u16 tlcs_ide0_r(offs_t offset);
	void tlcs_ide0_w(offs_t offset, u16 data);
	u16 tlcs_ide1_r(offs_t offset);
	u8 tlcs_common_r(offs_t offset);
	void tlcs_common_w(offs_t offset, u8 data);
	u8 tlcs_rtc_r(offs_t offset);
	void tlcs_rtc_w(offs_t offset, u8 data);
	void ide_interrupt(int state);

	void init_taitotz_152();
	void init_taitotz_111a();

	required_device<ppc_device> m_maincpu;
	required_device<tmp95c063_device> m_iocpu;
	required_shared_ptr<u64> m_work_ram;
	required_device<ata_interface_device> m_ata;
	required_device<mn1020012a_device> m_soundcpu;
	required_device<zsg2_device> m_zsg2;
	required_region_ptr<u32> m_zsg2_ram;
	optional_device<harddisk_image_device> m_hdd_image;
	optional_ioport m_config;

	std::unique_ptr<u32[]> m_screen_ram;
	std::unique_ptr<u32[]> m_frame_ram;
	std::unique_ptr<u32[]> m_texture_ram;
	u32 m_video_unk_reg[0x10]{};
	s64 m_last_flip = -1000;    // frame of the last frame buffer flip

	u32 m_video_fifo_ptr = 0;
	u32 m_video_ram_ptr = 0;
	u32 m_video_reg = 0;
	u32 m_scr_base = 0;

	u16 m_io_share_ram[0x2000]{};

	const char *m_hdd_serial_number = nullptr;

	u8 m_rtcdata[8]{};

	u32 m_reg105 = 0;

	std::unique_ptr<taitotz_renderer> m_renderer;

	// fast HDD transfers: done here rather than by the I/O CPU
	TIMER_CALLBACK_MEMBER(hdd_sector);
	void hdd_start(bool write);
	void hdd_ack();

	enum : u8 { HDD_IDLE, HDD_READING, HDD_REPLIED };

	// sound: the MN1020819 runs the sound program ("SOS") the I/O CPU
	// uploads from the HDD; its undumped mask ROM is stood in for
	void sound_mn_map(address_map &map) ATTR_COLD;
	u8 snd_mbox_r(offs_t offset);
	void snd_mbox_w(offs_t offset, u8 data);
	u8 snd_mbox_mn_r(offs_t offset) { return m_snd_mbox[offset]; }
	void snd_mbox_mn_w(offs_t offset, u8 data) { m_snd_mbox[offset] = data; }
	void snd_zsg2_w(offs_t offset, u16 data, u16 mem_mask);
	void snd_int8();
	void snd_pulse(u8 status, int usec);
	void snd_start_sos();
	TIMER_CALLBACK_MEMBER(snd_pulse_cb);
	TIMER_CALLBACK_MEMBER(ide_irq_cb);

	enum : u8 { SND_IDLE, SND_KICK, SND_UPLOAD, SND_RUNNING };

	bool m_real_sound = true;       // off for the games whose sound load doesn't work
	u8 m_snd_mbox[0x1000]{};        // IDT7133 dual port RAM, TLCS <-> MN
	u8 m_snd_state = SND_IDLE;
	u8 m_snd_next_status = 0;
	u8 m_snd_p3 = 0xff;
	u16 m_zsg_wa_lo = 0;
	u16 m_zsg_wa_hi = 0;
	u16 m_zsg_wd_lo = 0;
	bool m_fake_ide_irq = false;
	bool m_ide_acked = true;
	bool m_ide_lost = false;
	emu_timer *m_snd_timer = nullptr;
	emu_timer *m_ide_irq_timer = nullptr;

	emu_timer *m_hdd_timer = nullptr;
	u32 m_hdd_lba = 0;
	u32 m_hdd_count = 0;
	u16 m_hdd_reply = 0;
	u8 m_hdd_state = HDD_IDLE;
	bool m_hdd_resend = false;
	bool m_hdd_write = false;

	// IEEE1394 link layer controller and PHY
	u32 lnk_reg_r(int reg);
	void lnk_reg_w(int reg, u32 data);
	void lnk_update_irq();
	void lnk_rx_push(u32 data);
	void lnk_transmit();
	TIMER_CALLBACK_MEMBER(lnk_bus_reset);
	TIMER_CALLBACK_MEMBER(lnk_tx_done);
	TIMER_CALLBACK_MEMBER(lnk_poll);
	void lnk_net_send(u32 type, u32 const *data, u32 count);
	void lnk_net_receive(u32 type, u32 const *data, u32 count);
	void lnk_net_close();

	u32 m_lnk_reg[0x40]{};
	u32 m_lnk_int = 0;
	u8 m_lnk_phy[16]{};
	u32 m_lnk_rx[256]{};
	u32 m_lnk_rx_rd = 0;
	u32 m_lnk_rx_wr = 0;
	u32 m_lnk_tx[256]{};
	u32 m_lnk_tx_count = 0;
	u8 m_lnk_ack = 0;
	bool m_lnk_irq = false;
	emu_timer *m_lnk_reset_timer = nullptr;
	emu_timer *m_lnk_tx_timer = nullptr;

	// the bus to a second machine, over TCP (-comm_localhost/-comm_localport
	// listen, -comm_remotehost/-comm_remoteport connect)
	enum : u32 { LNK_NET_HELLO = 1, LNK_NET_RESET, LNK_NET_PACKET };
	bool m_lnk_net = false;
	std::string m_lnk_localhost;
	std::string m_lnk_remotehost;
	std::unique_ptr<emu_file> m_lnk_line_rx;
	std::unique_ptr<emu_file> m_lnk_line_tx;
	std::vector<u8> m_lnk_inbuf;
	u32 m_lnk_token = 0;
	bool m_lnk_peer = false;    // the other machine is on the bus
	u8 m_lnk_id = 0;            // physical ID of this node
	attotime m_lnk_retry;
	emu_timer *m_lnk_poll_timer = nullptr;
};

class taitotz_renderer : public poly_manager<float, taitotz_polydata, 8>
{
public:
	taitotz_renderer(taitotz_state &state, int width, int height, u32 *scrram, u32 *texram)
		: poly_manager<float, taitotz_polydata, 8>(state.machine()),
			m_state(state)
	{
		// the render space from the display origin down: the game draws
		// some views below the displayed lines and reads them back
		m_fb = std::make_unique<bitmap_rgb32>(width, 512);
		m_front = std::make_unique<bitmap_rgb32>(width, 512);
		m_zbuffer = std::make_unique<bitmap_ind32>(width, 512);
		m_texture = texram;
		m_screen_ram = scrram;

		m_cliprect = m_state.m_screen->visible_area();

		setup_viewport(0, 0, 256, 192, 256, 192);
	}

	void render_displaylist(const rectangle &cliprect);
	void draw_object(u32 address, float scale, u8 alpha);
	float line_plane_intersection(const vertex_t *v1, const vertex_t *v2, PLANE cp);
	int clip_polygon(const vertex_t *v, int num_vertices, PLANE cp, vertex_t *vout);
	void setup_viewport(int x, int y, int width, int height, int center_x, int center_y);
	void setup_viewport(int x, int y, int width, int height, int center_x, int center_y, float focus_x, float focus_y);
	void set_view_reg(int reg, u32 data);
	void set_light_reg(int reg, u32 data);
	void set_fog(u32 data) { m_fog = data; }
	void set_display_origin(int x, int y);
	void draw_scanline_noz(s32 scanline, const extent_t &extent, const taitotz_polydata &extradata, int threadid);
	void draw_scanline(s32 scanline, const extent_t &extent, const taitotz_polydata &extradata, int threadid);

	void push_tnl_fifo(u32 data);
	void process_direct_verts(const u32 *header, const u32 *vert_data, const int num_verts);
	void flush_direct_poly_fifo();
	void push_direct_poly_fifo(u32 data);

	void render_tnl_object(u32 address, float scale, u8 alpha);

	void draw(bitmap_rgb32 &bitmap, const rectangle &cliprect, bool flipping);
	void flip();
	u16 read_pixel(int x, int y);
	int direct_fifo_ptr() const { return m_direct_fifo_ptr; }

	static u32 generate_texel_address(int iu, int iv);

private:
	enum
	{
		POLY_Z      = 0,
		POLY_U      = 1,
		POLY_V      = 2,
		POLY_NX     = 3,
		POLY_NY     = 4,
		POLY_NZ     = 5,
		POLY_EU     = 6,
		POLY_EV     = 7
	};

	static constexpr bool ENABLE_LIGHTING = true;

	taitotz_state &m_state;
	std::unique_ptr<bitmap_rgb32> m_fb;
	std::unique_ptr<bitmap_rgb32> m_front;      // the frame shown, latched at the flips
	std::unique_ptr<bitmap_ind32> m_zbuffer;
	u32 *m_texture = nullptr;
	u32 *m_screen_ram = nullptr;

	rectangle m_cliprect;

	PLANE m_clip_plane[6]{};
	float m_matrix[4][3]{};

	int m_ambient_r = 0;
	int m_ambient_g = 0;
	int m_ambient_b = 0;
	int m_diffuse_r = 0;
	int m_diffuse_g = 0;
	int m_diffuse_b = 0;
	int m_specular_r = 0;
	int m_specular_g = 0;
	int m_specular_b = 0;

	void update_view();

	float m_vp_center_x = 0;
	float m_vp_center_y = 0;
	float m_vp_focus_x = 0;
	float m_vp_focus_y = 0;

	// fog register 0x10000103
	u32 m_fog = 0;

	// light registers 0x10000100-0x10000102: direction, diffuse and ambient colors
	u32 m_light_reg[3]{};
	float m_light_dir[3] = { 0.0f, 0.0f, -1.0f };
	float m_light_diffuse[3] = { 1.0f, 1.0f, 1.0f };
	float m_light_ambient[3] = { 0.25f, 0.25f, 0.25f };

	// view registers 0x100-0x102 and where the display starts in the render space
	u32 m_view_reg[3]{};
	int m_disp_x = 0;
	int m_disp_y = 0;

	u32 m_reg_100 = 0;
	u32 m_reg_101 = 0;
	u32 m_reg_102 = 0;

	u32 m_reg_10000100 = 0;
	u32 m_reg_10000101 = 0;

	u32 m_tnl_fifo[128]{};
	u32 m_direct_fifo[128]{};
	int m_tnl_fifo_ptr = 0;
	int m_direct_fifo_ptr = 0;
	int m_direct_fifo_block_count = 0;

};

void taitotz_state::dump_video_ram()
{
	FILE *file = fopen("screen_ram.bin","wb");
	for (int i = 0; i < 0x200000; i++)
	{
		fputc((u8)(m_screen_ram[i] >> 24), file);
		fputc((u8)(m_screen_ram[i] >> 16), file);
		fputc((u8)(m_screen_ram[i] >> 8), file);
		fputc((u8)(m_screen_ram[i] >> 0), file);
	}
	fclose(file);

	file = fopen("frame_ram.bin","wb");
	for (int i = 0; i < 0x80000; i++)
	{
		fputc((u8)(m_frame_ram[i] >> 24), file);
		fputc((u8)(m_frame_ram[i] >> 16), file);
		fputc((u8)(m_frame_ram[i] >> 8), file);
		fputc((u8)(m_frame_ram[i] >> 0), file);
	}
	fclose(file);

	file = fopen("texture_ram.bin","wb");
	for (int i = 0; i < 0x800000; i++)
	{
		fputc((u8)(m_texture_ram[i] >> 24), file);
		fputc((u8)(m_texture_ram[i] >> 16), file);
		fputc((u8)(m_texture_ram[i] >> 8), file);
		fputc((u8)(m_texture_ram[i] >> 0), file);
	}
	fclose(file);
}

void taitotz_state::video_start()
{
	int width = m_screen->width();
	int height = m_screen->height();

	m_screen_ram = std::make_unique<u32[]>(0x200000);
	m_frame_ram = std::make_unique<u32[]>(0x80000);
	m_texture_ram = std::make_unique<u32[]>(0x800000);

	m_renderer = std::make_unique<taitotz_renderer>(*this, width, height, m_screen_ram.get(), m_texture_ram.get());

	if (ENABLE_DEBUG_RAM)
	{
		machine().add_notifier(MACHINE_NOTIFY_EXIT, machine_notify_delegate(&taitotz_state::dump_video_ram, this));
	}

	m_video_reg = 0;
}

u32 taitotz_renderer::generate_texel_address(int iu, int iv)
{
	// generate texel address from U and V
	u32 addr = 0;
	addr += (iu & 0x01) ? 1 : 0;
	addr += (iu >> 1) * 4;
	addr += (iv & 0x01) ? 2 : 0;
	addr += (iv >> 1) * 128;

	return addr;
}

void taitotz_renderer::draw_scanline_noz(s32 scanline, const extent_t &extent, const taitotz_polydata &extradata, int threadid)
{
	u32 *const fb = &m_fb->pix(scanline);

	float u = extent.param[POLY_U].start;
	float v = extent.param[POLY_V].start;
	float const du = extent.param[POLY_U].dpdx;
	float const dv = extent.param[POLY_V].dpdx;

	u32 *texram = &m_texture[extradata.texture * 0x1000];
	u32 alpha = extradata.alpha & 0x1f;
	u32 alpha_enable = extradata.alpha & 0x80;
	const bool addblend = extradata.addblend;

	for (int x = extent.startx; x < extent.stopx; x++)
	{
		int iu = (int)(u) & 0x3f;
		int iv = (int)(v) & 0x3f;

		u32 addr = generate_texel_address(iu, iv);

		// the transparency in the low half, the color in the high half or,
		// with bits 16-17 of the third header word, in the low half
		u32 const texel0 = texram[addr] & 0xffff;
		u32 const texel1 = BIT(extradata.flags, 0) ? texel0 : (texram[addr] >> 16);
		if (!BIT(texel0, 15))
		{
			s32 r = (texel1 & 0x7c00) >> 7;
			r |= (r >> 5);
			s32 g = (texel1 & 0x03e0) >> 2;
			g |= (g >> 5);
			s32 b = (texel1 & 0x001f) << 3;
			b |= (b >> 5);

			if (addblend)
			{
				// additive blending
				s32 sr = (fb[x] >> 16) & 0xff;
				s32 sg = (fb[x] >>  8) & 0xff;
				s32 sb = fb[x] & 0xff;
				r = std::clamp(r + sr, 0, 255);
				g = std::clamp(g + sg, 0, 255);
				b = std::clamp(b + sb, 0, 255);
			}
			else if (alpha_enable && alpha < 0x1f)
			{
				// alpha blending
				s32 sr = (fb[x] >> 16) & 0xff;
				s32 sg = (fb[x] >>  8) & 0xff;
				s32 sb = fb[x] & 0xff;
				s32 a = alpha + 1;
				r = ((r * a) >> 5) + ((sr * (32 - a)) >> 5);
				g = ((g * a) >> 5) + ((sg * (32 - a)) >> 5);
				b = ((b * a) >> 5) + ((sb * (32 - a)) >> 5);
			}

			fb[x] = 0xff000000 | (r << 16) | (g << 8) | b;
		}

		u += du;
		v += dv;
	}
}

/*
    Fog, video register 0x10000103
    x------- -------- -------- --------  enable
    -xxxxxxx xxxxxxxx -------- --------  fog color, RGB555
    -------- -------- ---xxxxx --------  density
    -------- -------- -------- ---xxxxx  start
    amount = 1 - 2^(-1.66 * max(density / 507904 * z - start / 31, 0)), z the
    view depth; the additive polygons go toward black
*/
void apply_fog(s32 &r, s32 &g, s32 &b, float z, u32 fog, bool to_black)
{
	if (!BIT(fog, 31))
		return;
	float const x = ((fog >> 8) & 0x1f) / 507904.0f;
	float const y = -float(fog & 0x1f) / 31.0f;
	float const amount = 1.0f - exp2f(-1.66015f * std::max(x * z + y, 0.0f));
	s32 const fr = to_black ? 0 : ((fog >> 26) & 0x1f) << 3;
	s32 const fg = to_black ? 0 : ((fog >> 21) & 0x1f) << 3;
	s32 const fb = to_black ? 0 : ((fog >> 16) & 0x1f) << 3;
	r = s32(r + (fr - r) * amount);
	g = s32(g + (fg - g) * amount);
	b = s32(b + (fb - b) * amount);
}

void taitotz_renderer::draw_scanline(s32 scanline, const extent_t &extent, const taitotz_polydata &extradata, int threadid)
{
	u32 *const fb = &m_fb->pix(scanline);
	float *const zb = (float*)&m_zbuffer->pix(scanline);

	float ooz = extent.param[POLY_Z].start;
	float uoz = extent.param[POLY_U].start;
	float voz = extent.param[POLY_V].start;
	const float dooz = extent.param[POLY_Z].dpdx;
	const float duoz = extent.param[POLY_U].dpdx;
	float euoz = extent.param[POLY_EU].start;
	float evoz = extent.param[POLY_EV].start;
	const float deuoz = extent.param[POLY_EU].dpdx;
	const float devoz = extent.param[POLY_EV].dpdx;
	const float dvoz = extent.param[POLY_V].dpdx;

	float nx = extent.param[POLY_NX].start;
	float ny = extent.param[POLY_NY].start;
	float nz = extent.param[POLY_NZ].start;
	const float dnx = extent.param[POLY_NX].dpdx;
	const float dny = extent.param[POLY_NY].dpdx;
	const float dnz = extent.param[POLY_NZ].dpdx;

	u32 *const texram = &m_texture[extradata.texture * 0x1000];
	u32 alpha = extradata.alpha & 0x1f;
	u32 alpha_enable = extradata.alpha & 0x80;
	bool addblend = extradata.addblend;

	// the two 16-bit halves of a texel:
	// mode 0: color in the low half (road, terrain)
	// mode 1: translucency levels in the high half, color in the low half
	// mode 2: additive, color in the high half
	// mode 3: color in the low half, an environment map in the high half
	//         (sampled with reflection coordinates, not emulated)
	static constexpr int TEX_SHIFTS[4][2] = { { 0, 16 }, { 16, 0 }, { 16, 0 }, { 0, 16 } };
	int texmode = extradata.flags & 3;
	int tex0_shift = TEX_SHIFTS[texmode][0];
	int tex1_shift = TEX_SHIFTS[texmode][1];
	if (BIT(extradata.flags, 2))
		std::swap(tex0_shift, tex1_shift);
	for (int x = extent.startx; x < extent.stopx; x++)
	{
		if (ooz > zb[x])
		{
			float z = 1.0f / ooz;
			float u = uoz * z;
			float v = voz * z;
			s32 iu = (s32)(u) & 0x3f;
			s32 iv = (s32)(v) & 0x3f;

			u32 addr = generate_texel_address(iu, iv);

			u32 texel = texram[addr];
			u32 texel0 = (texel >> tex0_shift) & 0xffff;
			u32 const mask = BIT(extradata.flags, 2) ? texel : texel0;
			if (!(mask & 0x8000))
			{
				// extract texel0 RGB
				s32 r0 = (texel0 & 0x7c00) >> 7;
				s32 g0 = (texel0 & 0x03e0) >> 2;
				s32 b0 = (texel0 & 0x001f) << 3;

				if (ENABLE_LIGHTING)
				{
					// only mode 3 is lit: the normal parameters carry the
					// per-vertex light (ambient + diffuse) of each component
					r0 = std::clamp(s32(r0 * nx), 0, 255);
					g0 = std::clamp(s32(g0 * ny), 0, 255);
					b0 = std::clamp(s32(b0 * nz), 0, 255);
				}

				// texture alpha mask
				if (texmode == 2)
				{
					// extract texel0 RGB
					s32 r0 = (texel0 & 0x7c00) >> 7;
					s32 g0 = (texel0 & 0x03e0) >> 2;
					s32 b0 = (texel0 & 0x001f) << 3;

					// fetch texture1
					u32 texel1 = (texel >> tex1_shift) & 0xffff;

					if (!(texel1 & 0x8000))
					{
						apply_fog(r0, g0, b0, z, extradata.fog, true);

						s32 sr = (fb[x] >> 16) & 0xff;
						s32 sg = (fb[x] >>  8) & 0xff;
						s32 sb = fb[x] & 0xff;

						sr = std::clamp(r0 + sr, 0, 255);
						sg = std::clamp(g0 + sg, 0, 255);
						sb = std::clamp(b0 + sb, 0, 255);

						// write to framebuffer
						fb[x] = 0xff000000 | (sr << 16) | (sg << 8) | sb;
					}
				}
				else if (texmode == 1)
				{
					// TEXEL0: RGB alpha levels
					// TEXEL1: RGB color

					s32 r0 = (texel0 >> 10) & 0x1f;
					s32 g0 = (texel0 >> 5) & 0x1f;
					s32 b0 = texel0 & 0x1f;

					// fetch texture1
					u32 texel1 = (texel >> tex1_shift) & 0xffff;

					s32 r1 = (texel1 & 0x7c00) >> 7;
					s32 g1 = (texel1 & 0x03e0) >> 2;
					s32 b1 = (texel1 & 0x001f) << 3;
					apply_fog(r1, g1, b1, z, extradata.fog, false);

					s32 sr = (fb[x] >> 16) & 0xff;
					s32 sg = (fb[x] >>  8) & 0xff;
					s32 sb = fb[x] & 0xff;

					r0 = ((r1 * (31 - r0)) >> 5) + ((sr * r0) >> 5);
					g0 = ((g1 * (31 - g0)) >> 5) + ((sg * g0) >> 5);
					b0 = ((b1 * (31 - b0)) >> 5) + ((sb * b0) >> 5);

					// write to framebuffer
					fb[x] = 0xff000000 | (r0 << 16) | (g0 << 8) | b0;
				}
				else if (texmode == 0)
				{
					// extract texel0 RGB
					s32 r0 = (texel0 & 0x7c00) >> 7;
					s32 g0 = (texel0 & 0x03e0) >> 2;
					s32 b0 = (texel0 & 0x001f) << 3;
					apply_fog(r0, g0, b0, z, extradata.fog, false);

					// write to framebuffer
					fb[x] = 0xff000000 | (r0 << 16) | (g0 << 8) | b0;
				}
				else
				{
					if (BIT(extradata.flags, 3))
					{
						// the second texture, added
						u32 const eaddr = generate_texel_address(s32(euoz * z) & 0x3f, s32(evoz * z) & 0x3f);
						u32 const env = (texram[eaddr] >> tex1_shift) & 0x7fff;
						r0 = std::min(r0 + s32((env & 0x7c00) >> 7), 255);
						g0 = std::min(g0 + s32((env & 0x03e0) >> 2), 255);
						b0 = std::min(b0 + s32((env & 0x001f) << 3), 255);
					}

					// polygon alpha blending
					apply_fog(r0, g0, b0, z, extradata.fog, false);
					{
						if (addblend)
						{
							s32 sr = (fb[x] >> 16) & 0xff;
							s32 sg = (fb[x] >>  8) & 0xff;
							s32 sb = fb[x] & 0xff;

							sr = std::clamp(r0 + sr, 0, 255);
							sg = std::clamp(g0 + sg, 0, 255);
							sb = std::clamp(b0 + sb, 0, 255);
						}
						else if (alpha_enable && alpha < 0x1f)
						{
							s32 sr = (fb[x] >> 16) & 0xff;
							s32 sg = (fb[x] >>  8) & 0xff;
							s32 sb = fb[x] & 0xff;
							s32 a = alpha + 1;
							r0 = ((r0 * a) >> 5) + ((sr * (31 - a)) >> 5);
							g0 = ((g0 * a) >> 5) + ((sg * (31 - a)) >> 5);
							b0 = ((b0 * a) >> 5) + ((sb * (31 - a)) >> 5);
						}

						// write to framebuffer
						fb[x] = 0xff000000 | (r0 << 16) | (g0 << 8) | b0;
					}
				}
			}

			zb[x] = ooz;
		}

		ooz += dooz;
		uoz += duoz;
		voz += dvoz;
		euoz += deuoz;
		evoz += devoz;

		nx += dnx;
		ny += dny;
		nz += dnz;
	}
}

static inline int is_point_inside(float x, float y, float z, PLANE cp)
{
	float s = (x * cp.x) + (y * cp.y) + (z * cp.z) + cp.d;
	if (s >= 0.0f)
		return 1;
	else
		return 0;
}

float taitotz_renderer::line_plane_intersection(const vertex_t *v1, const vertex_t *v2, PLANE cp)
{
	float x = v1->x - v2->x;
	float y = v1->y - v2->y;
	float z = v1->p[POLY_Z] - v2->p[POLY_Z];
	float t = ((cp.x * v1->x) + (cp.y * v1->y) + (cp.z * v1->p[POLY_Z])) / ((cp.x * x) + (cp.y * y) + (cp.z * z));
	return t;
}

int taitotz_renderer::clip_polygon(const vertex_t *v, int num_vertices, PLANE cp, vertex_t *vout)
{
	vertex_t clipv[10];
	int clip_verts = 0;
	int previ = num_vertices - 1;
	for (int i = 0; i < num_vertices; i++)
	{
		int v1_in = is_point_inside(v[i].x, v[i].y, v[i].p[POLY_Z], cp);
		int v2_in = is_point_inside(v[previ].x, v[previ].y, v[previ].p[POLY_Z], cp);

		if (v1_in && v2_in)         // edge is completely inside the volume
		{
			clipv[clip_verts] = v[i];
			++clip_verts;
		}
		else if (!v1_in && v2_in)   // edge is entering the volume
		{
			// insert vertex at intersection point
			float t = line_plane_intersection(&v[i], &v[previ], cp);
			clipv[clip_verts].x = v[i].x + ((v[previ].x - v[i].x) * t);
			clipv[clip_verts].y = v[i].y + ((v[previ].y - v[i].y) * t);
			for (std::size_t p = 0; p < std::size(v[i].p); p++)
				clipv[clip_verts].p[p] = v[i].p[p] + ((v[previ].p[p] - v[i].p[p]) * t);

			++clip_verts;
		}
		else if (v1_in && !v2_in)   // edge is leaving the volume
		{
			// insert vertex at intersection point
			float t = line_plane_intersection(&v[i], &v[previ], cp);
			clipv[clip_verts].x = v[i].x + ((v[previ].x - v[i].x) * t);
			clipv[clip_verts].y = v[i].y + ((v[previ].y - v[i].y) * t);
			for (std::size_t p = 0; p < std::size(v[i].p); p++)
				clipv[clip_verts].p[p] = v[i].p[p] + ((v[previ].p[p] - v[i].p[p]) * t);

			++clip_verts;

			// insert the existing vertex
			clipv[clip_verts] = v[i];
			++clip_verts;
		}

		previ = i;
	}
	std::copy_n(clipv, clip_verts, vout);
	return clip_verts;
}

/*
    View registers (command 0 register writes)
    0x100: -------- xxxxxxxx -------- --------  X projection scale, 32 / tan(horizontal fov / 2)
           -------- -------- -------- xxxxxxxx  Y projection scale, 32 / tan(vertical fov / 2)
    0x101: -------x xxxxxxxx -------- --------  half width of the view window
           -------- -------- -------x xxxxxxxx  half height
    0x102: -------x xxxxxxxx -------- --------  window center X, in the render space
           -------- -------- -------x xxxxxxxx  window center Y
    The display shows the render space from the origin in video register
    0x20000004 (batlgear: line 64); a window outside it (batlgear draws one
    at Y 480, not on the screen) is not seen.
*/
void taitotz_renderer::set_view_reg(int reg, u32 data)
{
	m_view_reg[reg] = data;
	update_view();
}

/*
    Light registers (command 1 register writes)
    0x10000100: -------x xxxxxxxx -------- --------  light direction X (signed, /127)
                -------- -------- -------x xxxxxxxx  light direction Y (signed, /127)
    0x10000101: -------- -------x -------- --------  direction Z negative
                -------- -------- -------- -xxxxxxx  light direction Z (/127)
    0x10000102: -xxxxxxx xxxxxxxx -------- --------  diffuse color, RGB555
                -------- -------- -xxxxxxx xxxxxxxx  ambient color, RGB555
    A lit polygon gets color * (ambient + diffuse * max(0, N.L) * 224/256).
*/
void taitotz_renderer::set_light_reg(int reg, u32 data)
{
	m_light_reg[reg] = data;

	auto s9 = [] (u32 v) { return float(util::sext(v & 0x1ff, 9)); };
	float x = s9(m_light_reg[0] >> 16);
	float y = s9(m_light_reg[0]);
	float z = float(m_light_reg[1] & 0x7f);
	if (BIT(m_light_reg[1], 16))
		z = -z;
	float const len = sqrtf(x * x + y * y + z * z);
	if (len > 0.0f)
	{
		m_light_dir[0] = x / len;
		m_light_dir[1] = y / len;
		m_light_dir[2] = z / len;
	}

	u32 const diffuse = m_light_reg[2] >> 16;
	u32 const ambient = m_light_reg[2];
	for (int c = 0; c < 3; c++)
	{
		int const shift = 10 - c * 5;
		m_light_diffuse[c] = ((diffuse >> shift) & 0x1f) / 31.0f;
		m_light_ambient[c] = ((ambient >> shift) & 0x1f) / 31.0f;
	}
}

void taitotz_renderer::set_display_origin(int x, int y)
{
	if (x != m_disp_x || y != m_disp_y)
	{
		m_disp_x = x;
		m_disp_y = y;
		update_view();
	}
}

void taitotz_renderer::update_view()
{
	int const half_w = (m_view_reg[1] >> 16) & 0x1ff;
	int const half_h = m_view_reg[1] & 0x1ff;
	if (half_w == 0 || half_h == 0)
	{
		setup_viewport(0, 0, 256, 192, 256, 192);
		return;
	}

	int const center_x = ((m_view_reg[2] >> 16) & 0x1ff) - m_disp_x;
	int const center_y = (m_view_reg[2] & 0x1ff) - m_disp_y;
	int const scale_x = (m_view_reg[0] >> 16) & 0xff;
	int const scale_y = m_view_reg[0] & 0xff;

	setup_viewport(center_x - half_w, center_y - half_h, half_w, half_h, center_x, center_y,
			scale_x ? half_w * scale_x / 32.0f : 512.0f, scale_y ? half_h * scale_y / 32.0f : 512.0f);
}

void taitotz_renderer::setup_viewport(int x, int y, int width, int height, int center_x, int center_y)
{
	setup_viewport(x, y, width, height, center_x, center_y, width * 2.0f, width * 2.0f);
}

void taitotz_renderer::setup_viewport(int x, int y, int width, int height, int center_x, int center_y, float focus_x, float focus_y)
{
	m_vp_center_x = center_x;
	m_vp_center_y = center_y;
	m_vp_focus_x = focus_x;
	m_vp_focus_y = focus_y;

	// the triangles are kept to the window
	rectangle const window(center_x - width, center_x + width - 1, center_y - height, center_y + height - 1);
	m_cliprect = window & m_fb->cliprect();
	if (m_cliprect.empty())
		m_cliprect.set(0, -1, 0, -1);

	// set up clip planes
	float angleh =  atan2(width, focus_x) - 0.0001;
	float anglev =  atan2(height, focus_y) - 0.0001;
	float sh = sin(angleh);
	float sv = sin(anglev);
	float ch = cos(angleh);
	float cv = cos(anglev);

	// left
	m_clip_plane[0].x = ch;
	m_clip_plane[0].y = 0.0f;
	m_clip_plane[0].z = sh;
	m_clip_plane[0].d = 0.0f;

	// right
	m_clip_plane[1].x = -ch;
	m_clip_plane[1].y = 0.0f;
	m_clip_plane[1].z = sh;
	m_clip_plane[1].d = 0.0f;

	// top
	m_clip_plane[2].x = 0.0f;
	m_clip_plane[2].y = cv;
	m_clip_plane[2].z = sv;
	m_clip_plane[2].d = 0.0f;

	// bottom
	m_clip_plane[3].x = 0.0f;
	m_clip_plane[3].y = -cv;
	m_clip_plane[3].z = sv;
	m_clip_plane[3].d = 0.0f;

	// Z-near
	m_clip_plane[4].x = 0.0f;
	m_clip_plane[4].y = 0.0f;
	m_clip_plane[4].z = 1.0f;
	m_clip_plane[4].d = 0.1f;
}

void taitotz_renderer::render_tnl_object(u32 address, float scale, u8 alpha)
{
	//m_state.machine().logerror("Rendering TNL object from %08x\n", address << 2);
	u32 *src = &m_screen_ram[address];
	vertex_t v[10];

	bool end = false;
	int index = 0;
	do
	{
		int num_verts;

		//m_state.machine().logerror("Value at %08x: %08x\n", (address + index) << 2, src[index]);

		if (src[index] & 0x10000000 || src[index] == 0)
			end = true;

		if (src[index] & 0x01000000)
			num_verts = 4;
		else
			num_verts = 3;

		int texture = src[index] & 0x7ff;
		int tex_switch = (src[index+3] >> 26) & 0x3;
		// mode 0: the color in the high half of the texels, the transparency
		// still in the low half (batlgear: the start line banner)
		bool const upper = BIT(src[index+2], 30) && (tex_switch == 0);
		// mode 3: the high half of the texels added to the color, sampled at
		// the texture coordinates (landhigh map names, batlgear countdown) or,
		// with bit 25 of the third word, at coordinates from the view normal
		// (the car paint)
		bool const env = (tex_switch == 3) && BIT(src[index+1], 27);
		bool const env_normal = env && BIT(src[index+2], 25);
		bool addblend = false;//!BIT(src[index+2], 26);

		index += 4;

		for (int i = 0; i < num_verts; i++)
		{
			// texture coords
			u8 tu = src[index] >> 8;
			u8 tv = src[index] & 0xff;
			v[i].p[POLY_U] = (float)(tu);
			v[i].p[POLY_V] = (float)(tv);

			// coords
			s16 x = src[index + 1] & 0xffff;
			s16 y = src[index + 2] & 0xffff;
			s16 z = src[index + 3] & 0xffff;
			float px = (x * scale) / 256.0f;
			float py = (y * scale) / 256.0f;
			float pz = (z * scale) / 256.0f;

			// normals
			s8 inx = (src[index + 1] >> 16) & 0xff;
			s8 iny = (src[index + 2] >> 16) & 0xff;
			s8 inz = (src[index + 3] >> 16) & 0xff;
			float nx = inx / 128.0f;
			float ny = iny / 128.0f;
			float nz = inz / 128.0f;

			// transform
			v[i].x          = (px * m_matrix[0][0]) + (py * m_matrix[1][0]) + (pz * m_matrix[2][0]) + m_matrix[3][0];
			v[i].y          = (px * m_matrix[0][1]) + (py * m_matrix[1][1]) + (pz * m_matrix[2][1]) + m_matrix[3][1];
			v[i].p[POLY_Z]  = (px * m_matrix[0][2]) + (py * m_matrix[1][2]) + (pz * m_matrix[2][2]) + m_matrix[3][2];

			// light: the vertex normal turned to the view, and the light of
			// video registers 0x10000100-0x10000102
			float tnx = (nx * m_matrix[0][0]) + (ny * m_matrix[1][0]) + (nz * m_matrix[2][0]);
			float tny = (nx * m_matrix[0][1]) + (ny * m_matrix[1][1]) + (nz * m_matrix[2][1]);
			float tnz = (nx * m_matrix[0][2]) + (ny * m_matrix[1][2]) + (nz * m_matrix[2][2]);
			float const len = sqrtf(tnx * tnx + tny * tny + tnz * tnz);
			float dot = 0.0f;
			if (len > 0.0f)
				dot = std::max(0.0f, (tnx * m_light_dir[0] + tny * m_light_dir[1] + tnz * m_light_dir[2]) / len) * (224.0f / 256.0f);
			v[i].p[POLY_NX] = m_light_ambient[0] + dot * m_light_diffuse[0];
			v[i].p[POLY_NY] = m_light_ambient[1] + dot * m_light_diffuse[1];
			v[i].p[POLY_NZ] = m_light_ambient[2] + dot * m_light_diffuse[2];

			// second texture coordinates
			if (env_normal && len > 0.0f)
			{
				v[i].p[POLY_EU] = (tnx / len * 0.5f + 0.5f) * 63.0f;
				v[i].p[POLY_EV] = (tny / len * 0.5f + 0.5f) * 63.0f;
			}
			else
			{
				v[i].p[POLY_EU] = v[i].p[POLY_U];
				v[i].p[POLY_EV] = v[i].p[POLY_V];
			}

			index += 4;
		}

		// clip against viewport frustum
		num_verts = clip_polygon(v, num_verts, m_clip_plane[0], v);
		num_verts = clip_polygon(v, num_verts, m_clip_plane[1], v);
		num_verts = clip_polygon(v, num_verts, m_clip_plane[2], v);
		num_verts = clip_polygon(v, num_verts, m_clip_plane[3], v);
		num_verts = clip_polygon(v, num_verts, m_clip_plane[4], v);

		// apply homogeneous Z-transform on coords and perspective correction on UV coords
		for (int i=0; i < num_verts; i++)
		{
			float ooz = 1.0f / v[i].p[POLY_Z];
			v[i].x = ((v[i].x * ooz) * m_vp_focus_x) + m_vp_center_x;
			v[i].y = ((v[i].y * ooz) * m_vp_focus_y) + m_vp_center_y;
			v[i].p[POLY_Z] = ooz;
			v[i].p[POLY_U] *= ooz;
			v[i].p[POLY_V] *= ooz;
			v[i].p[POLY_EU] *= ooz;
			v[i].p[POLY_EV] *= ooz;
		}

		taitotz_polydata &extra = object_data().next();
		extra.texture = texture;
		extra.alpha = alpha;
		extra.addblend = addblend;
		extra.flags = tex_switch | (upper ? 4 : 0) | (env ? 8 : 0);
		extra.diffuse_r = 0xff;
		extra.diffuse_g = 0xff;
		extra.diffuse_b = 0xff;
		extra.ambient_r = 0x00;
		extra.ambient_g = 0x00;
		extra.ambient_b = 0x00;
		extra.specular_r = 0xff;
		extra.specular_g = 0xff;
		extra.specular_b = 0xff;
		extra.light[0] = 0.0f;
		extra.light[1] = 0.0f;
		extra.light[2] = -1.0f;
		extra.fog = m_fog;

		for (int i = 2; i < num_verts; i++)
		{
			render_triangle<8>(m_cliprect, render_delegate(&taitotz_renderer::draw_scanline, this), v[0], v[i - 1], v[i]);
		}
	}
	while (!end);
}

void taitotz_renderer::draw(bitmap_rgb32 &bitmap, const rectangle &cliprect, bool flipping)
{
	wait();
	if (flipping)
	{
		copybitmap(bitmap, *m_front, 0, 0, 0, 0, cliprect);
		return;
	}
	copybitmap(bitmap, *m_fb, 0, 0, 0, 0, cliprect);

	float zvalue = 0.0f;
	m_zbuffer->fill(*(int*)&zvalue);
}

// the game is done drawing a frame: it is shown until the next flip, and
// the next one is drawn into a cleared frame buffer
void taitotz_renderer::flip()
{
	wait();
	copybitmap(*m_front, *m_fb, 0, 0, 0, 0, m_fb->cliprect());
	m_fb->fill(0);
	float zvalue = 0.0f;
	m_zbuffer->fill(*(int*)&zvalue);
}

// a frame buffer pixel at (x, y) of the render space, RGB555
u16 taitotz_renderer::read_pixel(int x, int y)
{
	wait();
	x -= m_disp_x;
	y = (y - m_disp_y) & 0x1ff;
	if (x < 0 || x >= m_fb->width() || y >= m_fb->height())
		return 0;
	rgb_t const p = m_fb->pix(y, x);
	return ((p.r() >> 3) << 10) | ((p.g() >> 3) << 5) | (p.b() >> 3);
}

void taitotz_renderer::push_tnl_fifo(u32 data)
{
	//m_state.machine().logerror("T&L: %08x\n", data);
	m_tnl_fifo[m_tnl_fifo_ptr] = data;
	m_tnl_fifo_ptr++;

	if (m_tnl_fifo_ptr >= 16)
	{
		m_matrix[0][0] = u2f(m_tnl_fifo[4]);
		m_matrix[1][0] = u2f(m_tnl_fifo[5]);
		m_matrix[2][0] = u2f(m_tnl_fifo[6]);
		m_matrix[3][0] = u2f(m_tnl_fifo[7]);

		m_matrix[0][1] = u2f(m_tnl_fifo[8]);
		m_matrix[1][1] = u2f(m_tnl_fifo[9]);
		m_matrix[2][1] = u2f(m_tnl_fifo[10]);
		m_matrix[3][1] = u2f(m_tnl_fifo[11]);

		m_matrix[0][2] = u2f(m_tnl_fifo[12]);
		m_matrix[1][2] = u2f(m_tnl_fifo[13]);
		m_matrix[2][2] = u2f(m_tnl_fifo[14]);
		m_matrix[3][2] = u2f(m_tnl_fifo[15]);

		float scale = u2f(m_tnl_fifo[1]);
		if (scale < 1.0f)
			scale *= 2.0f;

		u32 alpha = m_tnl_fifo[2];
		render_tnl_object(m_tnl_fifo[0] & 0x1fffff, scale, alpha);

		m_tnl_fifo_ptr = 0;
	}
}

void taitotz_renderer::process_direct_verts(const u32 *header, const u32 *vert_data, const int num_verts)
{
	//m_state.machine().logerror("Processing %d direct verts\n", num_verts);
	if (num_verts == 0)
		return;

	vertex_t v[8];

	char printbuf[1024];
	int bufpos = 0;
	if (false)
	{
		bufpos = sprintf(printbuf, "Direct: [%08x %08x %08x %08x] ", header[0], header[1], header[2], header[3]);
	}

	int index = 0;
	for (int i = 0; i < num_verts; i++, index += 4)
	{
		v[i].x = s16(vert_data[index] >> 16) - m_disp_x;
		v[i].y = s16(vert_data[index]) - m_disp_y;
		// signed 8-bit texel coordinates
		v[i].p[POLY_U] = s8(vert_data[index + 2] >> 20);
		v[i].p[POLY_V] = s8(vert_data[index + 2] >> 4);
		//u16 z = m_direct_fifo[index+1] & 0xffff;
		if (false)
		{
			if (i < (num_verts - 1))
			{
				bufpos += sprintf(&printbuf[bufpos], "%08x %08x %08x %08x - ", vert_data[index], vert_data[index + 1], vert_data[index + 2], vert_data[index + 3]);
			}
			else
			{
				bufpos += sprintf(&printbuf[bufpos], "%08x %08x %08x %08x", vert_data[index], vert_data[index + 1], vert_data[index + 2], vert_data[index + 3]);
			}
		}
	}

	if (false)
	{
		m_state.machine().logerror("%s\n", printbuf);
	}

	taitotz_polydata &extra = object_data().next();
	extra.texture = header[1] & 0x7ff;
	extra.alpha = header[0] & 0xff;
	extra.addblend = false;//!BIT(header[2], 2);
	extra.flags = (BIT(header[2], 16, 2) == 3) ? 1 : 0;

	if (num_verts >= 3)
	{
		for (int i = 2; i < num_verts; i++)
		{
			render_triangle<3>(m_cliprect, render_delegate(&taitotz_renderer::draw_scanline_noz, this), v[0], v[i-1], v[i]);
		}
	}
}

void taitotz_renderer::flush_direct_poly_fifo()
{
	int fifo_idx = 0;
	int num_verts = 0;
	u32 vert_data[8*4] = {};
	u32 header[4];
	bool in_packet = false;
	while (fifo_idx < m_direct_fifo_ptr)
	{
		if ((m_direct_fifo[fifo_idx] >> 16) == 0xff80)
		{
			process_direct_verts(header, vert_data, num_verts);
			num_verts = 0;
			std::copy_n(m_direct_fifo + fifo_idx, std::size(header), header);
			in_packet = true;
		}
		else if (in_packet)
		{
			std::copy_n(m_direct_fifo + fifo_idx, 4, &vert_data[num_verts * 4]);
			num_verts++;
		}
		fifo_idx += 4;
	}

	if (num_verts > 0)
	{
		process_direct_verts(header, vert_data, num_verts);
	}
	m_direct_fifo_ptr = 0;
}

void taitotz_renderer::push_direct_poly_fifo(u32 data)
{
	//m_state.machine().logerror("Direct: %08x\n", data);
	m_direct_fifo[m_direct_fifo_ptr++] = data;
	m_direct_fifo_block_count++;

	if (m_direct_fifo_block_count == 4)
	{
		m_direct_fifo_block_count = 0;
		if (m_direct_fifo[m_direct_fifo_ptr - 4] == 0 && m_direct_fifo[m_direct_fifo_ptr - 3] == 0 &&
			m_direct_fifo[m_direct_fifo_ptr - 2] == 0 && m_direct_fifo[m_direct_fifo_ptr - 1] == 0)
		{
			m_direct_fifo_ptr -= 4;
			flush_direct_poly_fifo();
		}
	}
}

u32 taitotz_state::screen_update(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	// the game flips between two frame buffers when it is done drawing a
	// frame (not at each frame when it is late); the depth is cleared at
	// the flips, otherwise at each frame
	bool const flipping = (screen.frame_number() - m_last_flip) <= 30;
	m_renderer->draw(bitmap, cliprect, flipping);

	u16 const *screen_src = (u16*)&m_screen_ram[m_scr_base];

	for (int j = 0; j < 384; j++)
	{
		u32 *const fb = &bitmap.pix(j);
		for (int i = 0; i < 512; i++)
		{
			u16 p = *screen_src++;
			// opaque pixels (the games all write 0x8000 to video register
			// 0x20000009, but keying black out would remove the black outlines
			// of the 2D text)
			if (p & 0x8000)
			{
				int r = ((p >> 10) & 0x1f) << (3 + 16);
				int g = ((p >> 5) & 0x1f) << (3 + 8);
				int b = (p & 0x1f) << 3;
				fb[i ^ 1] = 0xff000000 | r | g | b;
			}
		}
	}

	return 0;
}

void taitotz_state::draw_tile(u32 pos, u32 tile)
{
	int tileu = (tile & 0x1f) << 4;
	int tilev = ((tile >> 5)) << 4;

	int tilex = (pos & 0x1f) << 4;
	int tiley = ((pos >> 5) & 0x1f) << 4;

	u16 *src_tile = (u16*)&m_screen_ram[0x180000];
	u16 *dst = (u16*)&m_screen_ram[m_scr_base];

	int v = tilev;
	for (int j = tiley; j < tiley + 16; j++, v++)
	{
		int u = tileu;
		for (int i = tilex; i < tilex + 16; i++, u++)
		{
			u16 p = src_tile[v * 512 + u];
			dst[j * 512 + i] = p;
		}
	}
}

/*
    Video chip memory map

    0x0800000...0x9fffff        Screen RAM
        0x980000...987fff       Char RAM
        0x9c0000...9fffff       Tile RAM?
    0x1000000...0x17fffff       Texture RAM
    0x1800000...0x187ffff       Frame RAM

    landhigh puts fullscreen images into 0x9c0000
    batlgr2 into 0x9e0000
*/

u32 taitotz_state::video_mem_r(u32 address)
{
	if (address >= 0x800000 && address < 0x1000000)
	{
		return m_screen_ram[address - 0x800000];
	}
	else if (address >= 0x1000000 && address < 0x1800000)
	{
		return m_texture_ram[address - 0x1000000];
	}
	else if (address >= 0x1800000 && address < 0x1880000)
	{
		// the frame buffers, 512 x 512 words each (bit 9 of the line selects
		// the buffer): read from the rendered frame, RGB555 in the low bits
		// (batlgear copies its rear view mirror to the 2D layer this way)
		u32 const offs = address - 0x1800000;
		return m_renderer->read_pixel(offs & 0x1ff, (offs >> 9) & 0x1ff);
	}
	else
	{
		LOGMASKED(LOG_VIDEO_MEM_UNK_RD, "%s: video_mem_r: unknown address %08x\n", address);
		return 0;
	}
}

void taitotz_state::video_mem_w(u32 address, u32 data)
{
	if (address >= 0x800000 && address < 0x1000000)
	{
		m_screen_ram[address - 0x800000] = data;
	}
	else if (address >= 0x1000000 && address < 0x1800000)
	{
		m_texture_ram[address - 0x1000000] = data;
	}
	else if (address >= 0x1800000 && address < 0x1880000)
	{
		m_frame_ram[address - 0x1800000] = data;
	}
	else
	{
		LOGMASKED(LOG_VIDEO_MEM_UNK_WR, "%s: video_mem_w: unknown address %08x = %08x\n", address, data);
	}
}

u32 taitotz_state::video_reg_r(u32 reg)
{
	u32 data = 0;
	switch ((reg >> 28) & 0xf)
	{
	case 0x1:
		if (reg == 0x10000105)      // Gets spammed a lot. Probably a status register.
		{
			m_reg105 ^= 0xffffffff;
			LOGMASKED(LOG_VIDEO_CHIP_UNK_RD, "%s: video_reg_r: 0x10000105 read: %08x\n", machine().describe_context(), m_reg105);
			return m_reg105;
		}

		data = 0xffffffff;
		LOGMASKED(LOG_VIDEO_REG_1_RD, "%s: video_reg_r: reg %08x: %08x\n", machine().describe_context(), reg, data);
		return data;

	case 0x2:
	{
		int subreg = reg & 0xfffffff;
		if (subreg < 0x10)
		{
			data = m_video_unk_reg[subreg];
			LOGMASKED(LOG_VIDEO_REG_2_RD, "%s: video_reg_r: subreg %08x: %08x\n", machine().describe_context(), reg, data);
		}
		else
		{
			LOGMASKED(LOG_VIDEO_REG_2_RD, "%s: video_reg_r: unhandled subreg %08x: %08x\n", machine().describe_context(), reg, data);
		}
		return data;
	}
	case 0xb:
		return video_mem_r(reg & 0xfffffff);

	default:
		LOGMASKED(LOG_VIDEO_REG_UNK_RD, "%s: video_reg_r: unknown reg %08x: %08x\n", machine().describe_context(), reg, data);
		break;
	}

	return data;
}

/*
video_reg_w: r: A0000000 d: 01FF029F
video_reg_w: r: A0000000 d: 02200278
video_reg_w: r: A0000000 d: 019001C2
video_reg_w: r: A0000000 d: 019F01B3
video_reg_w: r: A0000000 d: 00000000
video_reg_w: r: A0000000 d: 00001C00
video_reg_w: r: A0000000 d: 00000000
video_reg_w: r: A0000000 d: 00070000
video_reg_w: r: A0000000 d: 00000000
video_reg_w: r: 10000104 d: 00000000
video_reg_w: r: 10000105 d: 00000001

video_reg_w: r: 20000007 d: 00070000
video_reg_w: r: 20000000 d: 01F0029B
video_reg_w: r: 20000001 d: 02140261
video_reg_w: r: 20000002 d: 018101BE
video_reg_w: r: 20000003 d: 019501AA
video_reg_w: r: 20000004 d: 00000000
*/

void taitotz_state::video_reg_w(u32 reg, u32 data)
{
	switch ((reg >> 28) & 0xf)
	{
	case 0x1:       // Register write?
		if (reg == 0x10000105)
		{
			// This register gets spammed a lot. VB IRQ ack or buffer swap?
		}
		else if (reg >= 0x10000100 && reg <= 0x10000102)
		{
			m_renderer->set_light_reg(reg - 0x10000100, data);
		}
		else if (reg == 0x10000103)
		{
			m_renderer->set_fog(data);
		}
		else
		{
			LOGMASKED(LOG_VIDEO_REG_1_WR, "%s: video_reg_w: reg %08x = %08x\n", machine().describe_context(), reg, data);
		}
		break;

	case 0x2:       // ???
	{
		int subreg = reg & 0xfffffff;
		if (subreg < 0x10)
		{
			u32 const old = m_video_unk_reg[subreg];
			m_video_unk_reg[subreg] = data;
			if (subreg == 4)    // display origin in the render space; bit 9 flips between the frame buffers
			{
				if (BIT(data ^ old, 9))
				{
					m_renderer->flip();
					m_last_flip = m_screen->frame_number();
				}
				m_renderer->set_display_origin(0, data & 0x1ff);
			}
			else if (subreg == 5)   // 2D layer base, in 0x10000 word units (batlgear: 0x1c07)
				m_scr_base = ((data >> 8) & 0x1f) << 16;
			LOGMASKED(LOG_VIDEO_REG_2_WR, "%s: video_reg_w: subreg %08x = %08x\n", machine().describe_context(), reg, data);
		}
		else
		{
			LOGMASKED(LOG_VIDEO_REG_2_WR, "%s: video_reg_w: unhandled reg %08x = %08x\n", machine().describe_context(), reg, data);
		}
		break;
	}
	case 0x0:
		if (reg >= 0x100 && reg <= 0x102)
			m_renderer->set_view_reg(reg - 0x100, data);
		else
			LOGMASKED(LOG_VIDEO_REG_UNK_WR, "%s: video_reg_w: unknown reg %08x = %08x\n", machine().describe_context(), reg, data);
		break;
	case 0x3:       // Draw 16x16 tile
		draw_tile((data >> 12) & 0xfff, data & 0xfff);
		break;
	case 0xb:       // RAM write?
		video_mem_w(m_video_ram_ptr, data);
		m_video_ram_ptr++;
		break;
	default:
		LOGMASKED(LOG_VIDEO_REG_UNK_WR, "%s: video_reg_w: unknown reg %08x = %08x\n", machine().describe_context(), reg, data);
		break;
	}
}

u64 taitotz_state::video_chip_r(offs_t offset, u64 mem_mask)
{
	u64 r = 0;
	u32 reg = offset * 8;

	if (ACCESSING_BITS_0_31)
	{
		reg += 4;

		switch (reg)
		{
		case 0x14:
			r |= 0xff;      // more busy flags? (value & 0x11ff == 0xff expected)
			LOGMASKED(LOG_VIDEO_CHIP_UNK_RD, "%s: video_chip_r: 0x14 read: %08x%08x & %08x%08x\n", machine().describe_context(), (u32)(r >> 32), (u32)r, (u32)(mem_mask >> 32), (u32)mem_mask);
			break;

		default:
			LOGMASKED(LOG_VIDEO_CHIP_UNK_RD, "%s: video_chip_r: unknown reg %08x & %08x%08x\n", machine().describe_context(), reg, (u32)(mem_mask >> 32), (u32)mem_mask);
			break;
		}
	}

	if (ACCESSING_BITS_32_63)
	{
		switch (reg)
		{
		case 0x0:
			r |= (u64)video_reg_r(m_video_reg) << 32;
			break;

		case 0x10:
			r |= 0x000000ff00000000ULL;      // busy flags? landhigh expects this
			LOGMASKED(LOG_VIDEO_CHIP_UNK_RD, "%s: video_chip_r: 0x10 read: %08x%08x & %08x%08x\n", machine().describe_context(), (u32)(r >> 32), (u32)r, (u32)(mem_mask >> 32), (u32)mem_mask);
			break;

		default:
			LOGMASKED(LOG_VIDEO_CHIP_UNK_RD, "%s: video_chip_r: unknown reg %08x & %08x%08x\n", machine().describe_context(), reg, (u32)(mem_mask >> 32), (u32)mem_mask);
			break;
		}
	}

	return r;
}

void taitotz_state::video_chip_w(offs_t offset, u64 data, u64 mem_mask)
{
	u32 reg = offset * 8;
	u32 regdata;

	if (ACCESSING_BITS_0_31)
	{
		reg += 4;
		regdata = (u32)data;
		switch (reg)
		{
			default:
				LOGMASKED(LOG_VIDEO_CHIP_UNK_WR, "%s: video_chip_w: unknown port %02x = %08x%08x & %08x%08x\n", machine().describe_context(), reg, (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
				break;
		}
	}

	if (ACCESSING_BITS_32_63)
	{
		regdata = (u32)(data >> 32);
		switch (reg)
		{
		case 0:
			video_reg_w(m_video_reg, regdata);
			break;
		case 0x8:
			m_video_reg = regdata;
			m_video_fifo_ptr = 0;

			switch ((m_video_reg >> 28) & 0xf)
			{
			case 0xb:
				m_video_ram_ptr = m_video_reg & 0xfffffff;
				break;
			case 0x0:
				break;
			case 0x1:
				break;
			case 0x2:
				break;
			case 0x3:
				// video_chip_w: port 0x08: 30000001        gets spammed a lot
				break;
			default:
				LOGMASKED(LOG_VIDEO_CHIP_UNK_WR, "%s: video_chip_w: port %02x = %08x%08x & %08x%08x (reg 8)\n", machine().describe_context(), reg, (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
				break;
			}
			break;
		default:
			LOGMASKED(LOG_VIDEO_CHIP_UNK_WR, "%s: video_chip_w: unknown port %02x = %08x%08x & %08x%08x\n", machine().describe_context(), reg, (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
			break;
		}
	}
}

u64 taitotz_state::video_fifo_r(offs_t offset, u64 mem_mask)
{
	u64 r = 0;
	if (ACCESSING_BITS_32_63)
	{
		r |= (u64)video_mem_r(m_video_ram_ptr) << 32;
		m_video_ram_ptr++;
	}
	if (ACCESSING_BITS_0_31)
	{
		r |= (u64)video_mem_r(m_video_ram_ptr);
		m_video_ram_ptr++;
	}

	return r;
}

void taitotz_state::video_fifo_w(offs_t offset, u64 data, u64 mem_mask)
{
	int command = (m_video_reg >> 28) & 0xf;
	if (command == 0xb)
	{
		// FIFO mem access
		if (ACCESSING_BITS_32_63)
		{
			if (m_video_fifo_ptr >= 8)
			{
				video_mem_w(m_video_ram_ptr, (u32)(data >> 32));
				m_video_ram_ptr++;
			}
			m_video_fifo_ptr++;
		}
		if (ACCESSING_BITS_0_31)
		{
			if (m_video_fifo_ptr >= 8)
			{
				video_mem_w(m_video_ram_ptr, (u32)data);
				m_video_ram_ptr++;
			}
			m_video_fifo_ptr++;
		}
	}
	else if (command == 0x1)
	{
		// Direct Polygon FIFO
		//LOGMASKED(LOG_DIRECT_FIFO, "%s: Direct polygon FIFO write: %08x%08x & %08x%08x\n", machine().describe_context(), (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
		if (ACCESSING_BITS_32_63)
		{
			m_renderer->push_direct_poly_fifo((u32)(data >> 32));
			m_video_fifo_ptr++;
		}
		if (ACCESSING_BITS_0_31)
		{
			m_renderer->push_direct_poly_fifo((u32)data);
			m_video_fifo_ptr++;
		}
	}
	else if (command == 0x0)
	{
		// T&L FIFO
		LOGMASKED(LOG_TNL_FIFO, "%s: T&L FIFO write: %08x%08x & %08x%08x\n", machine().describe_context(), (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
		if (ACCESSING_BITS_32_63)
		{
			if (m_video_fifo_ptr >= 8)
			{
				m_renderer->push_tnl_fifo((u32)(data >> 32));
				LOGMASKED(LOG_TNL_FIFO, "%s: push_tnl_fifo: %08x\n", machine().describe_context(), (u32)(data >> 32));
			}
			m_video_fifo_ptr++;
		}
		if (ACCESSING_BITS_0_31)
		{
			if (m_video_fifo_ptr >= 8)
			{
				m_renderer->push_tnl_fifo((u32)data);
				LOGMASKED(LOG_TNL_FIFO, "%s: push_tnl_fifo: %08x\n", machine().describe_context(), (u32)data);
			}
			m_video_fifo_ptr++;
		}
	}
	else
	{
		LOGMASKED(LOG_DIRECT_FIFO, "%s: Unknown FIFO write: %08x%08x & %08x%08x\n", machine().describe_context(), (u32)(data >> 32), (u32)data, (u32)(mem_mask >> 32), (u32)mem_mask);
		if (ACCESSING_BITS_32_63)
		{
			m_video_fifo_ptr++;
		}
		if (ACCESSING_BITS_0_31)
		{
			m_video_fifo_ptr++;
		}
	}
}

/*
    IEEE1394 link layer, 32-bit registers (byte offsets):
    0x04 control        0x08 node address (0x8000ffc0 | physical ID)
    0x0c FIFO/link reset, self clearing
    0x1c TX status: bit 24 busy, bits 8-13 ack code of the last packet
    0x20 PHY access: 0x2000|reg<<8 reads (0x4000 set when done, data in
         bits 0-7), 0x1000|reg<<8|data writes
    0x40 TX FIFO        0x44 RX FIFO        0x50 bit 2 RX FIFO empty
    0x54 interrupt status, write 1 to clear: 0x4000 bus reset, 0x00800000
         TX done, 0x00100000 RX packet, 0x400 tcode error, 0x800 ack error
    0x5c write 1 to send the packet in the TX FIFO
    The interrupt goes to TLCS INT1, which passes it to the PPC (0x3010).
*/
u32 taitotz_state::lnk_reg_r(int reg)
{
	switch (reg)
	{
		case 0x0c / 4: return 0;
		case 0x1c / 4: return m_lnk_ack << 8;
		case 0x44 / 4:
		{
			if (m_lnk_rx_rd == m_lnk_rx_wr)
				return 0;
			u32 data = m_lnk_rx[m_lnk_rx_rd & 0xff];
			if (!machine().side_effects_disabled())
				m_lnk_rx_rd++;
			return data;
		}
		case 0x50 / 4: return (m_lnk_reg[reg] & ~4) | (m_lnk_rx_rd == m_lnk_rx_wr ? 4 : 0);
		case 0x54 / 4: return m_lnk_int;
		default: return m_lnk_reg[reg];
	}
}

void taitotz_state::lnk_reg_w(int reg, u32 data)
{
	switch (reg)
	{
		case 0x0c / 4:
			if (data & 1)
				m_lnk_tx_count = 0;
			if (data & 0x40)
				m_lnk_rx_rd = m_lnk_rx_wr;
			break;

		case 0x20 / 4:
		{
			int phyreg = (data >> 8) & 0xf;
			if (data & 0x2000)
			{
				m_lnk_reg[reg] = 0x4000 | (phyreg << 8) | m_lnk_phy[phyreg];
			}
			else if (data & 0x1000)
			{
				m_lnk_reg[reg] = data & 0xfff;
				if (phyreg == 1 && (data & 0x40))
				{
					m_lnk_reset_timer->adjust(attotime::from_usec(200));
					lnk_net_send(LNK_NET_RESET, nullptr, 0);
				}
				if (phyreg != 0)
					m_lnk_phy[phyreg] = data & (phyreg == 1 ? 0xbf : 0xff);
			}
			break;
		}

		case 0x40 / 4:
			if (m_lnk_tx_count < std::size(m_lnk_tx))
				m_lnk_tx[m_lnk_tx_count++] = data;
			break;

		case 0x54 / 4:
			m_lnk_int &= ~data;
			lnk_update_irq();
			break;

		case 0x5c / 4:
			if (data & 1)
				lnk_transmit();
			break;

		default:
			m_lnk_reg[reg] = data;
			break;
	}
}

void taitotz_state::lnk_update_irq()
{
	bool irq = m_lnk_int != 0;
	if (irq != m_lnk_irq)
	{
		m_lnk_irq = irq;
		m_iocpu->set_input_line(TLCS900_INT1, irq ? ASSERT_LINE : CLEAR_LINE);
	}
}

void taitotz_state::lnk_rx_push(u32 data)
{
	if (m_lnk_rx_wr - m_lnk_rx_rd < std::size(m_lnk_rx))
		m_lnk_rx[m_lnk_rx_wr++ & 0xff] = data;
}

TIMER_CALLBACK_MEMBER(taitotz_state::lnk_bus_reset)
{
	// self-IDs of the nodes: link active, gap count 63, S400, contender;
	// alone, all three ports unconnected; with the other machine, port 0
	// goes to it, node 1 being the root
	int const nodes = m_lnk_peer ? 2 : 1;
	if (!m_lnk_peer)
		m_lnk_id = 0;
	bool const root = m_lnk_id == nodes - 1;
	m_lnk_phy[0] = (m_lnk_id << 2) | (root ? 0x02 : 0x00) | 0x01;
	m_lnk_reg[0x08 / 4] = 0x8000ffc0 | m_lnk_id;

	m_lnk_rx_rd = m_lnk_rx_wr = 0;
	lnk_rx_push(0x000000e0);
	for (int i = 0; i < nodes; i++)
	{
		u32 const port0 = (nodes == 1) ? 0x40 : (i == nodes - 1) ? 0xc0 : 0x80;
		u32 const selfid = 0x807f8814 | (i << 24) | port0;
		lnk_rx_push(selfid);
		lnk_rx_push(~selfid);
	}
	lnk_rx_push(0);

	m_lnk_int |= 0x4000 | 0x00100000;
	if (m_lnk_irq)
	{
		// new event while the line is still up: make a fresh edge
		m_lnk_irq = false;
		m_iocpu->set_input_line(TLCS900_INT1, CLEAR_LINE);
	}
	lnk_update_irq();
}

void taitotz_state::lnk_transmit()
{
	const u32 count = m_lnk_tx_count;
	m_lnk_tx_count = 0;
	if (count < 2)
		return;

	const int tcode = (m_lnk_tx[0] >> 4) & 0xf;
	const int dest = (m_lnk_tx[1] >> 16) & 0x3f;
	LOGMASKED(LOG_LAN, "1394 tx tcode %x dest %02x %08x %08x %08x (%d)\n", tcode, dest, m_lnk_tx[1], count > 2 ? m_lnk_tx[2] : 0, count > 3 ? m_lnk_tx[3] : 0, count);

	// to the other machine: the packet as received, the destination with
	// the transaction code in the first quadlet, the source ID of this node
	// in the second (TX: speed and transaction code, then destination ID)
	bool const to_peer = m_lnk_peer && (dest == 0x3f || dest == (m_lnk_id ^ 1));
	if (to_peer)
	{
		u32 packet[std::size(m_lnk_tx)];
		std::copy_n(m_lnk_tx, count, packet);
		packet[0] = (m_lnk_tx[1] & 0xffff0000) | (m_lnk_tx[0] & 0xffff);
		packet[1] = ((0xffc0 | m_lnk_id) << 16) | (m_lnk_tx[1] & 0xffff);
		lnk_net_send(LNK_NET_PACKET, packet, count);
	}

	// broadcasts are not acknowledged; the other machine takes the rest
	// at once (ack complete), they are lost without it
	m_lnk_ack = (dest == 0x3f) ? 0x00 : to_peer ? 0x01 : 0x1f;
	m_lnk_tx_timer->adjust(attotime::from_usec(20));
}

void taitotz_state::lnk_net_close()
{
	m_lnk_line_rx.reset();
	m_lnk_line_tx.reset();
	m_lnk_inbuf.clear();
	if (m_lnk_peer)
	{
		LOGMASKED(LOG_LAN, "1394 link lost\n");
		m_lnk_peer = false;
		m_lnk_reset_timer->adjust(attotime::from_usec(200));
	}
}

void taitotz_state::lnk_net_send(u32 type, u32 const *data, u32 count)
{
	if (!m_lnk_line_tx)
		return;
	// a frame: type and quadlet count, then the quadlets, big-endian
	std::vector<u8> frame((count + 1) * 4);
	put_u32be(&frame[0], (type << 24) | count);
	for (u32 i = 0; i < count; i++)
		put_u32be(&frame[(i + 1) * 4], data[i]);
	if (m_lnk_line_tx->write(frame.data(), frame.size()) != frame.size())
		lnk_net_close();
}

void taitotz_state::lnk_net_receive(u32 type, u32 const *data, u32 count)
{
	switch (type)
	{
		case LNK_NET_HELLO:
			if (count < 1 || data[0] == m_lnk_token)
			{
				// connected to this machine: no link
				osd_printf_warning("taitotz: the IEEE1394 link is connected to itself\n");
				m_lnk_net = false;
				lnk_net_close();
				break;
			}
			// the cable plugged: a bus reset on both nodes, the lower token being node 0
			m_lnk_id = (m_lnk_token < data[0]) ? 0 : 1;
			m_lnk_peer = true;
			LOGMASKED(LOG_LAN, "1394 link up, node %d\n", m_lnk_id);
			m_lnk_reset_timer->adjust(attotime::from_usec(200));
			break;

		case LNK_NET_RESET:
			m_lnk_reset_timer->adjust(attotime::from_usec(200));
			break;

		case LNK_NET_PACKET:
		{
			if (!m_lnk_peer || count < 2)
				break;
			int const dest = (data[0] >> 16) & 0x3f;
			if (dest != 0x3f && dest != m_lnk_id)
				break;
			if (m_lnk_rx_wr - m_lnk_rx_rd + count + 1 > std::size(m_lnk_rx))
				break;
			for (u32 i = 0; i < count; i++)
				lnk_rx_push(data[i]);
			lnk_rx_push(0x00010000);    // trailer
			if (m_lnk_irq && !BIT(m_lnk_int, 20))
			{
				m_lnk_irq = false;
				m_iocpu->set_input_line(TLCS900_INT1, CLEAR_LINE);
			}
			m_lnk_int |= 0x00100000;
			lnk_update_irq();
			break;
		}
	}
}

TIMER_CALLBACK_MEMBER(taitotz_state::lnk_poll)
{
	if (!m_lnk_net)
		return;

	// listen, and connect to the other machine (again each second)
	if (!m_lnk_line_rx)
	{
		m_lnk_line_rx = std::make_unique<emu_file>(OPEN_FLAG_WRITE | OPEN_FLAG_CREATE);
		if (m_lnk_line_rx->open(m_lnk_localhost))
			m_lnk_line_rx.reset();
	}
	if (!m_lnk_line_tx && machine().time() >= m_lnk_retry)
	{
		m_lnk_retry = machine().time() + attotime::from_seconds(1);
		m_lnk_line_tx = std::make_unique<emu_file>(OPEN_FLAG_READ);
		if (m_lnk_line_tx->open(m_lnk_remotehost))
			m_lnk_line_tx.reset();
		else
			lnk_net_send(LNK_NET_HELLO, &m_lnk_token, 1);
	}

	// the frames received
	if (m_lnk_line_rx)
	{
		u8 buffer[4096];
		u32 length;
		while ((length = m_lnk_line_rx->read(buffer, sizeof(buffer))) > 0)
			m_lnk_inbuf.insert(m_lnk_inbuf.end(), buffer, buffer + length);
		size_t pos = 0;
		while (m_lnk_inbuf.size() - pos >= 4)
		{
			u32 const header = get_u32be(&m_lnk_inbuf[pos]);
			u32 const count = header & 0xffff;
			if (m_lnk_inbuf.size() - pos < (count + 1) * 4)
				break;
			std::vector<u32> data(count);
			for (u32 i = 0; i < count; i++)
				data[i] = get_u32be(&m_lnk_inbuf[pos + (i + 1) * 4]);
			pos += (count + 1) * 4;
			lnk_net_receive(header >> 24, data.data(), count);
			if (!m_lnk_net)
				return;
		}
		m_lnk_inbuf.erase(m_lnk_inbuf.begin(), m_lnk_inbuf.begin() + pos);
	}
}

TIMER_CALLBACK_MEMBER(taitotz_state::lnk_tx_done)
{
	if (m_lnk_irq && !(m_lnk_int & 0x00800000))
	{
		m_lnk_irq = false;
		m_iocpu->set_input_line(TLCS900_INT1, CLEAR_LINE);
	}
	m_lnk_int |= 0x00800000;
	lnk_update_irq();
}

u64 taitotz_state::ieee1394_r(offs_t offset, u64 mem_mask)
{
	u64 res = 0;
	if (ACCESSING_BITS_32_63)
		res |= u64(lnk_reg_r(offset * 2)) << 32;
	if (ACCESSING_BITS_0_31)
		res |= lnk_reg_r(offset * 2 + 1);
	return res;
}

void taitotz_state::ieee1394_w(offs_t offset, u64 data, u64 mem_mask)
{
	if (ACCESSING_BITS_32_63)
		lnk_reg_w(offset * 2, data >> 32);
	if (ACCESSING_BITS_0_31)
		lnk_reg_w(offset * 2 + 1, u32(data));
}

u64 taitotz_state::ppc_common_r(offs_t offset, u64 mem_mask)
{
	u64 res = 0;

	if (ACCESSING_BITS_0_15)
	{
		res |= m_io_share_ram[offset * 2 + 1];
	}
	if (ACCESSING_BITS_32_47)
	{
		res |= (u64)m_io_share_ram[offset * 2] << 32;
	}

	return res;
}

void taitotz_state::ppc_common_w(offs_t offset, u64 data, u64 mem_mask)
{
	if (ACCESSING_BITS_0_15)
	{
		m_io_share_ram[offset * 2 + 1] = (u16)data;
	}
	if (ACCESSING_BITS_32_47)
	{
		m_io_share_ram[offset * 2] = (u16)(data >> 32);
	}

	// fast HDD transfers: the PPC cleared our answer, go on with the next sector
	if ((offset == 0x7ff) && ACCESSING_BITS_32_47 && (m_hdd_state == HDD_REPLIED) && (m_io_share_ram[0xffe] == 0))
		hdd_ack();

	// (bit 15 of the LBA high word asks for the drive identification, left
	// to the TLCS)
	if ((offset == 0x7ff) && ACCESSING_BITS_0_15 && ((m_io_share_ram[0xfff] == 0x1010) || (m_io_share_ram[0xfff] == 0x1020)) && (m_hdd_state == HDD_IDLE) &&
			!BIT(m_io_share_ram[0x1a04 / 2], 15) &&
			m_hdd_image.found() && m_hdd_image->exists() && (m_config.read_safe(1) & 1))
	{
		hdd_start(m_io_share_ram[0xfff] == 0x1020);
	}
	else if (offset == 0x7ff)
	{
		const u16 tlcs_cmd = m_io_share_ram[0xfff];
		if (tlcs_cmd != 0x0000 && tlcs_cmd != 0x1010 && tlcs_cmd != 0x1020 && tlcs_cmd != 0x6000 && tlcs_cmd != 0x6010 &&
			tlcs_cmd != 0x7004 && tlcs_cmd != 0x4001 && tlcs_cmd != 0x4002 && tlcs_cmd != 0x4003)
		{
			LOGMASKED(LOG_PPC_TO_TLCS_COMMANDS, "PPC -> TLCS cmd %04x\n", tlcs_cmd);
		}

		if (tlcs_cmd == 0x4000)
		{
			LOGMASKED(LOG_PPC_TO_TLCS_COMMANDS, "   %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x\n",
					m_io_share_ram[0x1c34 / 2], m_io_share_ram[0x1c36 / 2], m_io_share_ram[0x1c38 / 2], m_io_share_ram[0x1c3a / 2],
					m_io_share_ram[0x1c2c / 2], m_io_share_ram[0x1c2e / 2], m_io_share_ram[0x1c30 / 2], m_io_share_ram[0x1c32 / 2],
					m_io_share_ram[0x1c24 / 2], m_io_share_ram[0x1c26 / 2]);
			LOGMASKED(LOG_PPC_TO_TLCS_COMMANDS, "   %04x %04x %04x %04x %04x %04x %04x %04x %04x %04x\n",
					m_io_share_ram[0x1c28 / 2], m_io_share_ram[0x1c2a / 2], m_io_share_ram[0x1c1c / 2], m_io_share_ram[0x1c1e / 2],
					m_io_share_ram[0x1c20 / 2], m_io_share_ram[0x1c22 / 2], m_io_share_ram[0x1c14 / 2], m_io_share_ram[0x1c16 / 2],
					m_io_share_ram[0x1c18 / 2], m_io_share_ram[0x1c1a / 2]);
		}

		// sound load: the I/O CPU uploads the SOS to the sound CPU, which
		// is waited for by the stand-in for its mask ROM
		if (m_real_sound && tlcs_cmd == 0x4000 && m_snd_state == SND_IDLE)
		{
			m_snd_state = SND_KICK;
			m_snd_mbox[0x17] = 0;
			snd_pulse(0x00, 2000);
		}

		// hacky way to handle some commands for now
		if (m_real_sound && (tlcs_cmd & 0xff00) == 0x4000)
		{
			// sound commands: the I/O CPU deals with them
			m_iocpu->set_input_line(TLCS900_INT0, ASSERT_LINE);
			m_maincpu->set_input_line(INPUT_LINE_IRQ0, CLEAR_LINE);
		}
		else if (tlcs_cmd == 0x4001)
		{
			m_io_share_ram[0xfff] = 0x0000;
			m_io_share_ram[0xe00] = 0xffff;
			m_maincpu->set_input_line(INPUT_LINE_IRQ0, ASSERT_LINE);
		}
		else if (tlcs_cmd == 0x4004 || tlcs_cmd == 0x4000)
		{
			m_io_share_ram[0xfff] = 0x0000;
			m_maincpu->set_input_line(INPUT_LINE_IRQ0, ASSERT_LINE);
		}
		else
		{
			// normally just raise INT0 on TLCS and let it handle the command
			m_iocpu->set_input_line(TLCS900_INT0, ASSERT_LINE);
			m_maincpu->set_input_line(INPUT_LINE_IRQ0, CLEAR_LINE);

			// The PPC always goes to busy loop waiting for TLCS here, so we can free up the timeslice.
			// Only do it for HDD access and backup RAM for now...
			if (tlcs_cmd == 0x1010 || tlcs_cmd == 0x1020 ||
				tlcs_cmd == 0x6000 || tlcs_cmd == 0x6010)
			{
				//m_maincpu->spin_until_trigger(PPC_TLCS_COMM_TRIGGER);
				//m_maincpu->spin_until_interrupt();
			}

			// pwrshovl sometimes writes commands during command handling... make sure that doesn't happen
			if (tlcs_cmd == 0x0000)
			{
				m_maincpu->spin_until_time(attotime::from_usec(100));
			}

			machine().scheduler().trigger(TLCS_PPC_COMM_TRIGGER);
		}
	}

	if (ENABLE_DEBUG_PRINTS)
	{
		// debug hookup
		if ((u8)m_io_share_ram[0xd82] == 0xff)
		{
			for (int i = 0; i < 0x80; i++)
			{
				u16 w = m_io_share_ram[0x900 + i];
				printf("%c%c", (s8)w, (s8)(w >> 8));
			}
			printf("\n");
			m_io_share_ram[0xd82] = 0;
		}
		if ((u8)m_io_share_ram[0xd8a] == 0xff)
		{
			for (int i = 0; i < 0x80; i++)
			{
				u16 w = m_io_share_ram[0xb00 + i];
				printf("%c%c", (s8)w, (s8)(w >> 8));
			}
			printf("\n");
			m_io_share_ram[0xd8a] = 0;
		}
	}
}

// BAT Config:
// IBAT0 U: 0xf0001fff   L: 0xf0000023   (0xf0000000...0xffffffff)
// IBAT1 U: 0xe0001fff   L: 0xe0000023   (0xe0000000...0xefffffff)
// IBAT2 U: 0x40001fff   L: 0x40000003   (0x40000000...0x4fffffff)
// IBAT3 U: 0xa0001fff   L: 0xa0000023   (0xa0000000...0xafffffff)
// DBAT0 U: 0x00001fff   L: 0x00000022   (0x00000000...0x0fffffff)
// DBAT1 U: 0x10001fff   L: 0x10000002   (0x10000000...0x1fffffff)
// DBAT2 U: 0x40001fff   L: 0x40000002   (0x40000000...0x4fffffff)
// DBAT3 U: 0xa0001fff   L: 0xa0000022   (0xa0000000...0xafffffff)

// 0x10000000...0x1000001f: texture FIFO?
// 0x40000000...0x400fffff: BIOS Work RAM
// 0x40100000...0x40ffffff: User Work RAM

void taitotz_state::ppc603e_mem(address_map &map)
{
	map(0x00000000, 0x0000001f).rw(FUNC(taitotz_state::video_chip_r), FUNC(taitotz_state::video_chip_w));
	map(0x10000000, 0x1000001f).rw(FUNC(taitotz_state::video_fifo_r), FUNC(taitotz_state::video_fifo_w));
	map(0x40000000, 0x40ffffff).ram().share("work_ram");                // Work RAM
	map(0xa4000000, 0xa40000ff).rw(FUNC(taitotz_state::ieee1394_r), FUNC(taitotz_state::ieee1394_w));       // IEEE1394 network
	map(0xa8000000, 0xa8003fff).rw(FUNC(taitotz_state::ppc_common_r), FUNC(taitotz_state::ppc_common_w));   // Common RAM (with TLCS-900)
	map(0xac000000, 0xac0fffff).rom().region("user1", 0);               // Apparently this should be flash ROM read/write access
	map(0xfff00000, 0xffffffff).rom().region("user1", 0);
}

u8 taitotz_state::tlcs_common_r(offs_t offset)
{
	// the mailbox interrupt (INT0, level triggered) clears when the TLCS
	// reads the command word
	if ((offset & ~1) == 0x1ffe && !machine().side_effects_disabled())
		m_iocpu->set_input_line(TLCS900_INT0, CLEAR_LINE);

	if (offset & 1)
	{
		return (u8)(m_io_share_ram[offset / 2] >> 8);
	}
	else
	{
		return (u8)(m_io_share_ram[offset / 2]);
	}
}

void taitotz_state::tlcs_common_w(offs_t offset, u8 data)
{
	if (offset & 1)
	{
		m_io_share_ram[offset / 2] &= 0x00ff;
		m_io_share_ram[offset / 2] |= (u16)data << 8;
	}
	else
	{
		m_io_share_ram[offset / 2] &= 0xff00;
		m_io_share_ram[offset / 2] |= data;
	}

	if (offset == 0x1ffd)
	{
		// the TLCS answered (vblank) over our pending HDD answer: send it again
		// once the PPC is done with this one
		if (m_hdd_state == HDD_REPLIED)
			m_hdd_resend = true;

		if (m_io_share_ram[0xffe] != 0xd000 &&
			m_io_share_ram[0xffe] != 0x1011 &&
			m_io_share_ram[0xffe] != 0x1012 &&
			m_io_share_ram[0xffe] != 0x1022)
		{
			LOGMASKED(LOG_TLCS_TO_PPC_COMMANDS, "TLCS -> PPC cmd %04X\n", m_io_share_ram[0xffe]);
		}

		m_maincpu->set_input_line(INPUT_LINE_IRQ0, ASSERT_LINE);
		m_iocpu->set_input_line(TLCS900_INT0, CLEAR_LINE);

		m_iocpu->set_input_line(TLCS900_INT3, CLEAR_LINE);

		// The PPC is now free to continue running
		//machine().scheduler().trigger(PPC_TLCS_COMM_TRIGGER);
		//m_iocpu->yield();
	}

	if (offset == 0x1ffe)
	{
		if (m_io_share_ram[0xfff] == 0 && m_io_share_ram[0xffe] == 0x1012)
		{
			//m_iocpu->spin_until_trigger(TLCS_PPC_COMM_TRIGGER);
			m_iocpu->yield();
			machine().scheduler().trigger(PPC_TLCS_COMM_TRIGGER);
		}
	}
}

// RTC could be Epson RTC-64613, same as taitopjc.cpp
u8 taitotz_state::tlcs_rtc_r(offs_t offset)
{
	switch (offset)
	{
		// NOTE: bcd numbers
		case 0x00:      return m_rtcdata[0];        // milliseconds?
		case 0x01:      return m_rtcdata[1];        // seconds
		case 0x02:      return m_rtcdata[2];        // minutes
		case 0x03:      return m_rtcdata[3];        // hours
		case 0x04:      return m_rtcdata[4];        // day of the week
		case 0x05:      return m_rtcdata[5];        // day
		case 0x06:      return m_rtcdata[6];        // month
		case 0x07:      return m_rtcdata[7];        // year

		case 0x0e:      return 0;

		default:
			LOGMASKED(LOG_RTC_UNK_RD, "%s: tlcs_rtc_r: unknown reg %02x\n", offset);
			break;
	}

	return 0;
}

void taitotz_state::tlcs_rtc_w(offs_t offset, u8 data)
{
	switch (offset)
	{
		case 0x00:      m_rtcdata[0] = data; break;
		case 0x01:      m_rtcdata[1] = data; break;
		case 0x02:      m_rtcdata[2] = data; break;
		case 0x03:      m_rtcdata[3] = data; break;
		case 0x04:      m_rtcdata[4] = data; break;
		case 0x05:      m_rtcdata[5] = data; break;
		case 0x06:      m_rtcdata[6] = data; break;
		case 0x07:      m_rtcdata[7] = data; break;
		case 0x0e:
			break;

		default:
			LOGMASKED(LOG_RTC_UNK_WR, "%s: tlcs_rtc_w: unknown reg %02x = %02x\n", offset, data);
			break;
	}
}

u16 taitotz_state::tlcs_ide0_r(offs_t offset)
{
	u16 d = m_ata->cs0_r(offset);
	if (offset == 7)
	{
		// Type Zero doesn't like the index bit. It's defined as vendor-specific, so it probably shouldn't be up.
		// The status check explicitly checks for 0x50 (drive ready, seek complete).
		d &= ~0x2;

		// HACK: MAME's ATA raises the next sector interrupt 400ns after the
		// data read; when the TLCS reads the data before the status, that's
		// before the previous interrupt was acknowledged and the TLCS (edge
		// triggered INT2) misses it on the multi-sector reads of the sound
		// load: raise it again after the status read
		if (m_real_sound && !machine().side_effects_disabled())
		{
			if (m_fake_ide_irq)
			{
				m_fake_ide_irq = false;
				m_iocpu->set_input_line(TLCS900_INT2, CLEAR_LINE);
			}
			if (m_ide_lost && (d & 0x88) == 0x08)
				m_ide_irq_timer->adjust(attotime::from_usec(5));
			m_ide_lost = false;
			m_ide_acked = true;
		}
	}
	return d;
}

void taitotz_state::tlcs_ide0_w(offs_t offset, u16 data)
{
	if (offset == 7)
	{
		// new command
		m_ide_acked = true;
		m_ide_lost = false;
	}
	m_ata->cs0_w(offset, data);
}

TIMER_CALLBACK_MEMBER(taitotz_state::ide_irq_cb)
{
	m_fake_ide_irq = true;
	m_iocpu->set_input_line(TLCS900_INT2, ASSERT_LINE);
}

u16 taitotz_state::tlcs_ide1_r(offs_t offset)
{
	u16 d = m_ata->cs1_r(offset);
	if (offset == 6)
	{
		// Type Zero doesn't like the index bit. It's defined as vendor-specific, so it probably shouldn't be up.
		// The status check explicitly checks for 0x50 (drive ready, seek complete).
		d &= ~0x2;
	}
	return d;
}

// TLCS900 interrupt vectors
// 0xfc0150:    Reset
// 0xfc0120:    SWI1-7          -
// 0xfc0120:    NMI             -
// 0xfc0120:    INTWD           -
// 0xfc0122:    INT0            PPC communication
// 0xfc0137:    INT1            IEEE1394?
// 0xfc013c:    INT2            IDE
// 0xfc0141:    INT3            VBlank? Drives a counter on PPC side
// 0xfc0146:    INT4            -
// 0xfc0147:    INT5            -
// 0xfc0148:    INT6            -
// 0xfc0149:    INT7            -
// 0xfc014a:    INT8            Sound chip interrupt?
// 0xfc0120:    INTAD           -
// 0xfc0120:    INTTR8-A        -
// 0xfc0120:    INTT0           -
// 0xfc0467:    INTT1           A/D Conversion
// 0xfc0120:    INTT2-7         -
// 0xfc0120:    INTTC0-3        -
// 0xfc0d1d:    INTRX0          Serial 0 receive
// 0xfc0ca5:    INTTX0          Serial 0 transmit
// 0xfc0d55:    INTRX1          Serial 1 receive
// 0xfc0ce1:    INTTX1          Serial 1 transmit

void taitotz_state::tlcs900h_mem(address_map &map)
{
	map(0x010000, 0x02ffff).ram();                                                  // Work RAM
	map(0x040000, 0x041fff).ram().share("nvram");                                   // Backup RAM
	map(0x044000, 0x04400f).rw(FUNC(taitotz_state::tlcs_rtc_r), FUNC(taitotz_state::tlcs_rtc_w));
	map(0x060000, 0x061fff).rw(FUNC(taitotz_state::tlcs_common_r), FUNC(taitotz_state::tlcs_common_w));
	map(0x064000, 0x064fff).rw(FUNC(taitotz_state::snd_mbox_r), FUNC(taitotz_state::snd_mbox_w)); // MBox (IDT7133, to the sound CPU)
	map(0x068000, 0x06800f).rw(FUNC(taitotz_state::tlcs_ide0_r), FUNC(taitotz_state::tlcs_ide0_w));
	map(0x06c000, 0x06c00f).w(m_ata, FUNC(ata_interface_device::cs1_w)).r(FUNC(taitotz_state::tlcs_ide1_r));
	map(0xfc0000, 0xffffff).rom().region("io_cpu", 0);
}

void taitotz_state::sound_mn_map(address_map &map)
{
	map(0x00f000, 0x00fbff).ram();                                                  // internal RAM (3K)
	map(0x040000, 0x040fff).rw(FUNC(taitotz_state::snd_mbox_mn_r), FUNC(taitotz_state::snd_mbox_mn_w)); // MBox (IDT7133)
	map(0x080000, 0x08ffff).rom().region("sound_cpu", 0);                           // internal mask ROM (stand-in)
	map(0x100000, 0x1007ff).r(m_zsg2, FUNC(zsg2_device::read)).w(FUNC(taitotz_state::snd_zsg2_w));
	map(0x800000, 0x9fffff).ram();                                                  // 2MB DRAM: SOS and its data
}

void taitotz_state::landhigh_tlcs900h_mem(address_map &map)
{
	map(0x200000, 0x21ffff).ram();                                                  // Work RAM
	map(0x400000, 0x401fff).ram().share("nvram");                                   // Backup RAM
	map(0x404000, 0x40400f).rw(FUNC(taitotz_state::tlcs_rtc_r), FUNC(taitotz_state::tlcs_rtc_w));
	map(0x900000, 0x901fff).rw(FUNC(taitotz_state::tlcs_common_r), FUNC(taitotz_state::tlcs_common_w));
	map(0x910000, 0x910fff).rw(FUNC(taitotz_state::snd_mbox_r), FUNC(taitotz_state::snd_mbox_w)); // MBox (IDT7133, to the sound CPU)
	map(0x908000, 0x90800f).rw(FUNC(taitotz_state::tlcs_ide0_r), FUNC(taitotz_state::tlcs_ide0_w));
	map(0x918000, 0x91800f).w(m_ata, FUNC(ata_interface_device::cs1_w)).r(FUNC(taitotz_state::tlcs_ide1_r));
	map(0xfc0000, 0xffffff).rom().region("io_cpu", 0);
}

// HACK: the HDD transfers of the PPC done by the driver rather than the I/O CPU
// FIXME: each sector is a PPC <-> TLCS round trip that the scheduler makes
// last a timeslice; the real loading speed needs tighter interleave
#define TAITOTZ_CONFIG_PORT \
	PORT_START("CONFIG") \
	PORT_CONFNAME( 0x01, 0x01, "Fast HDD access" ) \
	PORT_CONFSETTING(    0x00, DEF_STR( Off ) ) \
	PORT_CONFSETTING(    0x01, DEF_STR( On ) )

// the rackets: motion sensors, at rest in the middle; a swing is a fast
// move of X or Y away from it
static INPUT_PORTS_START( raizpin )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x000000f0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT( 0x000000fc, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x000000ff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x0000000f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("P1 Select")
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(2) PORT_NAME("P2 Select")
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_START2 )

	PORT_START("ANALOG1")       // Racket 1 G
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Z ) PORT_PLAYER(1) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P1 Racket G")
	PORT_START("ANALOG2")       // Racket 1 X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_PLAYER(1) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P1 Racket X")
	PORT_START("ANALOG3")       // Racket 1 Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_PLAYER(1) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P1 Racket Y")
	PORT_START("ANALOG4")
	PORT_START("ANALOG5")       // Racket 2 G
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Z ) PORT_PLAYER(2) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P2 Racket G")
	PORT_START("ANALOG6")       // Racket 2 X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_PLAYER(2) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P2 Racket X")
	PORT_START("ANALOG7")       // Racket 2 Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_PLAYER(2) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(100) PORT_KEYDELTA(64) PORT_NAME("P2 Racket Y")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START( taitotz )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )                                    // Coin A
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_COIN2 )                                    // Coin B
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1)      // Trig1 / U
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_8WAY PORT_PLAYER(1)   // Trig2 / D
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_8WAY PORT_PLAYER(1)  // Trig3 / R
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_8WAY PORT_PLAYER(1)   // Trig4 / L
	PORT_BIT( 0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_BUTTON5 )                                  // View 3
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_BUTTON6 )                                  // View 4
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_BUTTON7 )                                  // View 5
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_BUTTON8 )                                  // View 6
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON3 )                                  // View 1
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_BUTTON4 )                                  // View 2
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_BUTTON1 )                                  // Select 1
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_BUTTON2 )                                  // Select 2

	PORT_START("ANALOG1")
	PORT_START("ANALOG2")
	PORT_START("ANALOG3")
	PORT_START("ANALOG4")
	PORT_START("ANALOG5")
	PORT_START("ANALOG6")
	PORT_START("ANALOG7")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START( landhigh )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )                                    // Coin
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_BUTTON3 )                                  // Speak
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_BUTTON4 )                                  // Help
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_BUTTON1 )                                  // Flap Up
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON2 )                                  // Flap Down
	PORT_BIT( 0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_BUTTON5 )                                  // ID Button
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_BUTTON6 )                                  // Lever Sync
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_START1 )                                   // Start
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ANALOG1")       // Handle (yoke) left/right
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20)

	PORT_START("ANALOG2")       // Handle (yoke) up/down
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20)

	PORT_START("ANALOG3")       // Rudder pedal
	PORT_BIT( 0x3ff, 0x200, IPT_PADDLE ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20) PORT_NAME("Rudder") PORT_CODE_DEC(KEYCODE_Q) PORT_CODE_INC(KEYCODE_W)

	PORT_START("ANALOG4")

	// the two throttle levers, moved together (the lever sync switch is on)
	PORT_START("ANALOG5")       // Lever L
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_NAME("Throttle Levers") PORT_CODE_DEC(KEYCODE_Z) PORT_CODE_INC(KEYCODE_A)

	PORT_START("ANALOG6")       // Lever R
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(10) PORT_CENTERDELTA(0) PORT_NAME("Throttle Levers") PORT_CODE_DEC(KEYCODE_Z) PORT_CODE_INC(KEYCODE_A)

	PORT_START("ANALOG7")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START( batlgr2 )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )                                    // Coin
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_BUTTON2 )                                  // Shift Down
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_BUTTON1 )                                  // Shift Up
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_BUTTON3 )                                  // View
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_START1 )                                   // Start
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ANALOG1")       // Steering
	PORT_BIT( 0x3ff, 0x200, IPT_PADDLE ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG2")       // Gas Pedal
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG3")       // Brake Pedal
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL2 ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG4")
	PORT_START("ANALOG5")
	PORT_START("ANALOG6")
	PORT_START("ANALOG7")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START( pwrshovl )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )                                    // Coin A
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1)                   // P1-Foot-Sw: Left-Down
	PORT_BIT( 0x00000004, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1)                  // P1-Foot-Sw: Left-Up
	PORT_BIT( 0x00000008, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_PLAYER(1)                  // P1-Foot-Sw: Right-Down
	PORT_BIT( 0x00000010, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_PLAYER(1)                  // P1-Foot-Sw: Right-Up
	PORT_BIT( 0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x00000001, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(2)                  // P2-Foot-Sw: Left-Down
	PORT_BIT( 0x00000002, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(2)                  // P2-Foot-Sw: Left-Up
	PORT_BIT( 0x00000004, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_PLAYER(2)                  // P2-Foot-Sw: Right-Down
	PORT_BIT( 0x00000008, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_PLAYER(2)                  // P2-Foot-Sw: Right-Up
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(1)                   // P1 View
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER(2)                   // P2 View
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_START1 )                                   // P1 Start
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_START2 )                                   // P2 Start

	PORT_START("ANALOG1")       // P1-Lever Left-X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG2")       // P1-Lever Left-Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG3")       // P1-Lever Right-X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_PLAYER(2) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG4")       // P1_Lever Right-Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_PLAYER(2) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG5")       // P2-Lever Left-X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_PLAYER(3) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG6")       // P2-Lever Left-Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_PLAYER(3) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG7")       // P2-Lever Right-X
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_X ) PORT_PLAYER(4) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)

	PORT_START("ANALOG8")       // P2_Lever Right-Y
	PORT_BIT( 0x3ff, 0x200, IPT_AD_STICK_Y ) PORT_PLAYER(4) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5)
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START( styphp )
	PORT_START("INPUTS1")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_SERVICE_NO_TOGGLE( 0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS2")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_COIN1 )                                    // Coin
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS3")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_BUTTON2 )                                  // Shift Down
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_BUTTON1 )                                  // Shift Up
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_BUTTON3 )                                  // View
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON4 )                                  // Side Brake
	PORT_BIT( 0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("INPUTS4")
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_START1 )                                   // Start
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("ANALOG1")       // Steering
	PORT_BIT( 0x3ff, 0x200, IPT_PADDLE ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20)

	// the pedals off the shift keys
	PORT_START("ANALOG2")       // Gas Pedal
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20) PORT_CODE_INC(KEYCODE_UP)

	PORT_START("ANALOG3")       // Brake Pedal
	PORT_BIT( 0x3ff, 0x000, IPT_PEDAL2 ) PORT_MINMAX(0x000,0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(20) PORT_CODE_INC(KEYCODE_DOWN)

	PORT_START("ANALOG4")
	PORT_START("ANALOG5")
	PORT_START("ANALOG6")
	PORT_START("ANALOG7")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

static INPUT_PORTS_START(dendego3)
	PORT_START("INPUTS1")
	PORT_BIT(0x00000001, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_SERVICE_NO_TOGGLE(0x00000002, IP_ACTIVE_LOW) // Test Button
	PORT_BIT(0x00000004, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000008, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Service") PORT_CODE(KEYCODE_7)
	PORT_BIT(0x00000010, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000020, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000040, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000080, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("INPUTS2")
	PORT_BIT(0x00000001, IP_ACTIVE_LOW, IPT_COIN1)                                    // Coin
	PORT_BIT(0x00000002, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000004, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000008, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000010, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000020, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000040, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000080, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("INPUTS3")
	PORT_BIT(0x00000001, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000002, IP_ACTIVE_LOW, IPT_START1)                                   // Start
	PORT_BIT(0x00000004, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000008, IP_ACTIVE_LOW, IPT_BUTTON7)                                  // Train Horn
	PORT_BIT(0x00000010, IP_ACTIVE_LOW, IPT_BUTTON1)                                  // "NOCH0"
	PORT_BIT(0x000000e0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("INPUTS4")
	PORT_BIT(0x00000001, IP_ACTIVE_LOW, IPT_BUTTON3)                                  // "NOCH2"
	PORT_BIT(0x00000002, IP_ACTIVE_LOW, IPT_BUTTON5)                                  // "NOCH4"
	PORT_BIT(0x00000004, IP_ACTIVE_LOW, IPT_BUTTON2)                                  // "NOCH1"
	PORT_BIT(0x00000008, IP_ACTIVE_LOW, IPT_BUTTON4)                                  // "NOCH3"
	PORT_BIT(0x00000010, IP_ACTIVE_LOW, IPT_BUTTON6)                                  // "NOCH5"
	PORT_BIT(0x00000020, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000040, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x00000080, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("ANALOG1")
	PORT_BIT(0x3ff, 0x000, IPT_PADDLE) PORT_MINMAX(0x000, 0x3ff) PORT_SENSITIVITY(35) PORT_KEYDELTA(5) PORT_CENTERDELTA(0) PORT_NAME("Brake Lever")
	PORT_START("ANALOG2")
	PORT_START("ANALOG3")
	PORT_START("ANALOG4")
	PORT_START("ANALOG5")
	PORT_START("ANALOG6")
	PORT_START("ANALOG7")
	PORT_START("ANALOG8")
	TAITOTZ_CONFIG_PORT
INPUT_PORTS_END

void taitotz_state::machine_reset()
{
	m_hdd_timer->adjust(attotime::never);
	m_hdd_state = HDD_IDLE;
	m_hdd_resend = false;

	m_lnk_reset_timer->adjust(attotime::never);
	m_lnk_tx_timer->adjust(attotime::never);
	std::fill(std::begin(m_lnk_reg), std::end(m_lnk_reg), 0);
	std::fill(std::begin(m_lnk_phy), std::end(m_lnk_phy), 0);
	m_lnk_phy[0] = 0x03;    // physical ID 0, root, cable power
	m_lnk_phy[1] = 0x3f;    // gap count
	m_lnk_phy[2] = 0x43;    // S400, 3 ports
	m_lnk_int = 0;
	m_lnk_rx_rd = m_lnk_rx_wr = 0;
	m_lnk_tx_count = 0;
	m_lnk_ack = 0;
	m_lnk_irq = false;
	m_iocpu->set_input_line(TLCS900_INT1, CLEAR_LINE);
	if (m_lnk_net)
		m_lnk_poll_timer->adjust(attotime::from_usec(250), 0, attotime::from_usec(250));

	m_snd_timer->adjust(attotime::never);
	m_ide_irq_timer->adjust(attotime::never);
	m_snd_state = SND_IDLE;
	m_fake_ide_irq = false;

	if (m_hdd_serial_number != nullptr)
	{
		ide_hdd_device *hdd = m_ata->subdevice<ata_slot_device>("0")->subdevice<ide_hdd_device>("hdd");
		u16 *identify_device = hdd->identify_device_buffer();

		for (int i = 0; i < 10; i++)
		{
			identify_device[10 + i] = (m_hdd_serial_number[i * 2] << 8) | m_hdd_serial_number[i * 2 + 1];
		}
	}
}

/*
    Sound

    The sound program (SOS, "sound OS") is on the HDD: at boot (PPC command
    0x4000) the I/O CPU uploads it to the sound CPU DRAM through the IDT7133
    dual port RAM, in blocks (header at 0x100: 24-bit address, length, byte
    sum; data at 0x108; block status at 0x13: 0x10 more, 0x1f last). The
    sound CPU asks for each block by writing its request code at 0x12 and
    pulsing its P3.6 line, the TLCS INT8. Its mask ROM (e68-01) isn't
    dumped: what it does is stood in for here (taking the SOS blocks), and
    a small program in its place idles and dispatches the interrupts to the
    SOS handler table. The SOS then loads its own data (patches, sequences,
    6MB of samples into the ZSG-2 RAM) and plays the MIDI-like commands the
    I/O CPU puts in the mailbox ring (0x80, 32 entries of 4 bytes).

    Not done: the ZFX-2 DSP (reverb/chorus, bit banged on P4/P6) and the
    sound CPU serial ports. The timer rates and interrupt levels the mask
    ROM sets up are guesses.
*/

u8 taitotz_state::snd_mbox_r(offs_t offset)
{
	if (m_real_sound && offset == 0x17 && m_snd_state == SND_KICK && !machine().side_effects_disabled())
	{
		// the TLCS got past its INT8 wait and polls the ready flag: ask for
		// the first SOS block
		m_snd_state = SND_UPLOAD;
		LOGMASKED(LOG_SOUND, "SOS upload start\n");
		snd_pulse(0x10, 50);
	}
	return m_snd_mbox[offset];
}

void taitotz_state::snd_mbox_w(offs_t offset, u8 data)
{
	m_snd_mbox[offset] = data;
	if (!m_real_sound)
		return;

	if (offset >= 0x80 && offset < 0x100 && (offset & 3) == 3 && data == 0x55)
	{
		// ring entry: taken by the SOS once it runs, dropped until then
		LOGMASKED(LOG_SOUND, "ring %02x %02x %02x\n", m_snd_mbox[offset - 3], m_snd_mbox[offset - 2], m_snd_mbox[offset - 1]);
		if (m_snd_state != SND_RUNNING)
			m_snd_mbox[0x15] = (offset + 1 - 0x80) & 0x7f;
	}
	else if (offset == 0x13 && m_snd_state == SND_UPLOAD && (data == 0x10 || data == 0x1f))
	{
		// SOS block
		u32 const addr = m_snd_mbox[0x100] | (m_snd_mbox[0x101] << 8) | (m_snd_mbox[0x102] << 16);
		u32 const len = m_snd_mbox[0x104] | (m_snd_mbox[0x105] << 8);
		address_space &space = m_soundcpu->space(AS_PROGRAM);
		for (u32 i = 0; i < len && 0x108 + i < 0x1000; i++)
			space.write_byte(addr + i, m_snd_mbox[0x108 + i]);

		if (data == 0x10)
		{
			snd_pulse(0x10, 50);
		}
		else
		{
			m_snd_state = SND_RUNNING;
			m_snd_mbox[0x12] = 0;
			snd_start_sos();
		}
	}
}

void taitotz_state::snd_zsg2_w(offs_t offset, u16 data, u16 mem_mask)
{
	// sample RAM write port (not in zsg2.cpp): 0x638/0x63a byte address
	// (bit 23 = write), 0x63c/0x63e data
	if (offset == 0x638 / 2)
		m_zsg_wa_lo = data;
	else if (offset == 0x63a / 2)
		m_zsg_wa_hi = data;
	else if (offset == 0x63c / 2)
		m_zsg_wd_lo = data;
	else if (offset == 0x63e / 2 && (m_zsg_wa_hi & 0x80))
	{
		u32 const index = (((m_zsg_wa_hi & 0x7f) << 16) | m_zsg_wa_lo) >> 2;
		if (index < m_zsg2_ram.length())
			m_zsg2_ram[index] = m_zsg_wd_lo | (u32(data) << 16);
		return;
	}
	m_zsg2->write(offset, data, mem_mask);
}

void taitotz_state::snd_int8()
{
	m_iocpu->set_input_line(TLCS900_INT8, ASSERT_LINE);
	m_iocpu->set_input_line(TLCS900_INT8, CLEAR_LINE);
}

void taitotz_state::snd_pulse(u8 status, int usec)
{
	m_snd_next_status = status;
	m_snd_timer->adjust(attotime::from_usec(usec));
}

TIMER_CALLBACK_MEMBER(taitotz_state::snd_pulse_cb)
{
	m_snd_mbox[0x12] = m_snd_next_status;
	snd_int8();

	// keep at it until the TLCS polls the ready flag
	if (m_snd_state == SND_KICK)
		snd_pulse(0x00, 2000);
}

void taitotz_state::snd_start_sos()
{
	// HACK: what the mask ROM presumably sets up before jumping to the SOS
	// (which doesn't touch these): 1ms timers, interrupt levels, stack
	// FIXME: the rates and levels are guesses; needs the e68-01 dump
	address_space &space = m_soundcpu->space(AS_PROGRAM);
	space.write_byte(0xfe1a, 99);       // prescaler 0: 10MHz / 100
	space.write_byte(0xfe2a, 0xc0);     // prescaler 0 run, reload
	space.write_byte(0xfe10, 99);       // timer 0: group 1
	space.write_byte(0xfe20, 0xc2);
	space.write_byte(0xfe15, 99);       // timer 5: group 2 bit 5 (1ms sequencer tick)
	space.write_byte(0xfe25, 0xc2);
	space.write_byte(0xfc43, 0x31);     // group 1: level 3, timer 0 enabled
	space.write_byte(0xfc45, 0x20);     // group 2: level 2 (the SOS sets the enables)
	m_soundcpu->set_state_int(10, 0x9ffff0);  // A3 (debugger register index, private to the core)
	m_soundcpu->set_state_int(STATE_GENPC, 0x800000);
	LOGMASKED(LOG_SOUND, "SOS start\n");
}

/*
    Fast HDD transfers

    The PPC reads and writes the HDD through the I/O CPU, one command per
    transfer (0x1010 read, 0x1020 write): the TLCS moves the sectors one by
    one through a shared RAM double buffer (0x60800/0x60a00 for reads,
    0x60c00 for writes and presumably 0x60e00, toggled by bit 0 of
    0x61a08), and answers for each sector (0x1011/0x1021, then
    0x1012/0x1022 for the last one), waiting for the PPC to clear the
    answer before the next one. Each sector costs a PPC <-> TLCS round trip
    that the scheduler makes last a full timeslice (loads took minutes), so
    the transfer is done here instead, with the disk image, the same way.

    Parameters (TLCS addresses): 0x61a02 sector count, 0x61a04/0x61a06
    LBA (high/low; bit 31 set: the drive identification instead, used by
    the ID check of the later BIOS, done by the TLCS), 0x61a08 bit 1 set
    for a write. Status at 0x61a00: ATA status in the high byte (bit 0 =
    error, the only bit the PPC checks), ATA error in the low byte.
*/

void taitotz_state::hdd_start(bool write)
{
	// the TLCS takes the command and clears it
	m_io_share_ram[0xfff] = 0;
	m_maincpu->set_input_line(INPUT_LINE_IRQ0, CLEAR_LINE);

	m_hdd_count = m_io_share_ram[0x1a02 / 2] & 0xff;
	if (m_hdd_count == 0)
		m_hdd_count = 256;
	m_hdd_lba = ((m_io_share_ram[0x1a04 / 2] << 16) | m_io_share_ram[0x1a06 / 2]) & 0x0fffffff;
	m_hdd_write = write;
	if (write)
		m_io_share_ram[0x1a08 / 2] |= 2;
	else
		m_io_share_ram[0x1a08 / 2] &= ~2;

	m_hdd_state = HDD_READING;
	m_hdd_resend = false;
	m_hdd_reply = 0;
	m_hdd_timer->adjust(attotime::from_usec(20));
}

TIMER_CALLBACK_MEMBER(taitotz_state::hdd_sector)
{
	// the answer word is still busy (vblank message for the PPC): wait
	if (m_io_share_ram[0xffe] != 0)
	{
		m_hdd_timer->adjust(attotime::from_usec(20));
		return;
	}

	if (!m_hdd_resend)
	{
		u8 buffer[512];
		u16 *const data = &m_io_share_ram[((m_hdd_write ? 0xc00 : 0x800) + (m_io_share_ram[0x1a08 / 2] & 1) * 0x200) / 2];
		bool ok;
		if (m_hdd_write)
		{
			for (int i = 0; i < 256; i++)
			{
				buffer[i * 2] = u8(data[i]);
				buffer[i * 2 + 1] = u8(data[i] >> 8);
			}
			ok = m_hdd_image->write(m_hdd_lba, buffer);
		}
		else
		{
			ok = m_hdd_image->read(m_hdd_lba, buffer);
			for (int i = 0; i < 256; i++)
				data[i] = buffer[i * 2] | (buffer[i * 2 + 1] << 8);
		}
		m_io_share_ram[0x1a08 / 2] ^= 1;

		if (!ok)
		{
			m_io_share_ram[0x1a00 / 2] = 0x5184;  // error, ABRT
			m_hdd_count = 1;
		}
		else
		{
			m_io_share_ram[0x1a00 / 2] = (m_hdd_count == 1) ? 0x5200 : 0x5800;
		}
		m_hdd_reply = (m_hdd_write ? 0x1020 : 0x1010) | ((m_hdd_count == 1) ? 2 : 1);
	}

	m_hdd_resend = false;
	m_hdd_state = HDD_REPLIED;
	m_io_share_ram[0xffe] = m_hdd_reply;
	m_maincpu->set_input_line(INPUT_LINE_IRQ0, ASSERT_LINE);
}

void taitotz_state::hdd_ack()
{
	if (m_hdd_resend)
	{
		// our answer was overwritten: send it again
		m_hdd_state = HDD_READING;
		m_hdd_timer->adjust(attotime::from_usec(20));
	}
	else if (--m_hdd_count != 0)
	{
		m_hdd_lba++;
		m_hdd_state = HDD_READING;
		m_hdd_timer->adjust(attotime::from_usec(20));
	}
	else
	{
		m_hdd_state = HDD_IDLE;
	}
}

void taitotz_state::machine_start()
{
	m_hdd_timer = timer_alloc(FUNC(taitotz_state::hdd_sector), this);
	m_lnk_reset_timer = timer_alloc(FUNC(taitotz_state::lnk_bus_reset), this);
	m_lnk_tx_timer = timer_alloc(FUNC(taitotz_state::lnk_tx_done), this);
	m_lnk_poll_timer = timer_alloc(FUNC(taitotz_state::lnk_poll), this);

	// the link to a second machine, when the comm options set one
	emu_options const &opts = machine().options();
	m_lnk_net = strcmp(opts.comm_remotehost(), "127.0.0.1") || strcmp(opts.comm_localport(), opts.comm_remoteport());
	m_lnk_localhost = util::string_format("socket.%s:%s", opts.comm_localhost(), opts.comm_localport());
	m_lnk_remotehost = util::string_format("socket.%s:%s", opts.comm_remotehost(), opts.comm_remoteport());
	m_lnk_token = u32(osd_ticks()) ^ machine().rand();
	m_snd_timer = timer_alloc(FUNC(taitotz_state::snd_pulse_cb), this);
	m_ide_irq_timer = timer_alloc(FUNC(taitotz_state::ide_irq_cb), this);

	if (m_real_sound)
	{
		// HACK: stand-in for the undumped mask ROM: idle until the SOS is
		// uploaded, and the interrupt entry, going to the SOS handler table
		// at (0xf002), indexed by the interrupt group
		// FIXME: replace with the e68-01 dump
		static const u8 stub[] = {
			0xf4, 0xe0, 0xfb, 0xff, 0xff,   // 080000: jmp 080000
			0xf6, 0xf6, 0xf6,               // nop x3
			0xd3, 0xf4,                     // 080008: add -12, a3
			0xf5, 0x5c, 0x00,               // movx d0, (0, a3)
			0xf5, 0x5d, 0x04,               // movx d1, (4, a3)
			0x5c, 0x08,                     // mov a0, (8, a3)
			0xc8, 0x0e, 0xfc,               // mov (fc0e), d0   ; IAGR = group * 2
			0x90,                           // add d0, d0
			0xf7, 0x30, 0x02, 0xf0,         // mov (f002), a0
			0xf2, 0x00,                     // add d0, a0
			0x70, 0x00,                     // mov (0, a0), a0
			0xf0, 0x01,                     // jsr (a0)
			0xf5, 0x7c, 0x00,               // movx (0, a3), d0
			0xf5, 0x7d, 0x04,               // movx (4, a3), d1
			0x7c, 0x08,                     // mov (8, a3), a0
			0xd3, 0x0c,                     // add 12, a3
			0xeb                            // rti
		};
		std::copy(std::begin(stub), std::end(stub), memregion("sound_cpu")->base());

		// P3.6: the TLCS INT8
		m_soundcpu->space(AS_PROGRAM).install_write_tap(0xffc2, 0xffc3, "snd_p3", [this](offs_t offset, u16 &data, u16 mem_mask) {
			if (ACCESSING_BITS_8_15)
			{
				u8 const v = data >> 8;
				if (!BIT(m_snd_p3, 6) && BIT(v, 6))
					snd_int8();
				m_snd_p3 = v;
			}
		});
	}
	else
	{
		// sound not hooked up for this game
		m_soundcpu->suspend(SUSPEND_REASON_DISABLE, true);
	}

	save_item(NAME(m_snd_mbox));
	save_item(NAME(m_snd_state));
	save_item(NAME(m_snd_next_status));
	save_item(NAME(m_snd_p3));
	save_item(NAME(m_zsg_wa_lo));
	save_item(NAME(m_zsg_wa_hi));
	save_item(NAME(m_zsg_wd_lo));
	save_item(NAME(m_fake_ide_irq));
	save_item(NAME(m_ide_acked));
	save_item(NAME(m_ide_lost));

	save_item(NAME(m_scr_base));
	save_item(NAME(m_video_unk_reg));

	save_item(NAME(m_hdd_lba));
	save_item(NAME(m_hdd_count));
	save_item(NAME(m_hdd_reply));
	save_item(NAME(m_hdd_state));
	save_item(NAME(m_hdd_resend));
	save_item(NAME(m_hdd_write));

	save_item(NAME(m_lnk_reg));
	save_item(NAME(m_lnk_int));
	save_item(NAME(m_lnk_phy));
	save_item(NAME(m_lnk_rx));
	save_item(NAME(m_lnk_rx_rd));
	save_item(NAME(m_lnk_rx_wr));
	save_item(NAME(m_lnk_tx));
	save_item(NAME(m_lnk_tx_count));
	save_item(NAME(m_lnk_ack));
	save_item(NAME(m_lnk_irq));

	// set conservative DRC options
	m_maincpu->ppcdrc_set_options(PPCDRC_COMPATIBLE_OPTIONS);

	// configure fast RAM regions for DRC
	m_maincpu->ppcdrc_add_fastram(0x40000000, 0x40ffffff, false, m_work_ram);
}

void taitotz_state::vblank(int state)
{
	if (state)
	{
		m_iocpu->set_input_line(TLCS900_INT3, ASSERT_LINE);
	}
}

void taitotz_state::ide_interrupt(int state)
{
	if (state)
	{
		if (!m_ide_acked || m_fake_ide_irq)
			m_ide_lost = true;
		m_ide_acked = false;
	}
	if (!m_fake_ide_irq)
		m_iocpu->set_input_line(TLCS900_INT2, state);
}

void taitotz_state::taitotz(machine_config &config)
{
	// IBM EMPPC603eBG-100
	PPC603E(config, m_maincpu, 100000000);
	m_maincpu->set_bus_frequency(XTAL(66'666'700)); // Multiplier 1.5, Bus = 66MHz, Core = 100MHz
	m_maincpu->set_addrmap(AS_PROGRAM, &taitotz_state::ppc603e_mem);

	// TMP95C063F I/O CPU
	TMP95C063(config, m_iocpu, 25000000);
	m_iocpu->port9_read().set_ioport("INPUTS1");
	m_iocpu->portb_read().set_ioport("INPUTS2");
	m_iocpu->portd_read().set_ioport("INPUTS3");
	m_iocpu->porte_read().set_ioport("INPUTS4");
	m_iocpu->an_read<0>().set_ioport("ANALOG1");
	m_iocpu->an_read<1>().set_ioport("ANALOG2");
	m_iocpu->an_read<2>().set_ioport("ANALOG3");
	m_iocpu->an_read<3>().set_ioport("ANALOG4");
	m_iocpu->an_read<4>().set_ioport("ANALOG5");
	m_iocpu->an_read<5>().set_ioport("ANALOG6");
	m_iocpu->an_read<6>().set_ioport("ANALOG7");
	m_iocpu->an_read<7>().set_ioport("ANALOG8");
	m_iocpu->set_addrmap(AS_PROGRAM, &taitotz_state::tlcs900h_mem);

	// MN1020819DA sound CPU (its internal ROM isn't dumped, stood in for)
	MN1020012A(config, m_soundcpu, XTAL(20'000'000));
	m_soundcpu->set_addrmap(AS_PROGRAM, &taitotz_state::sound_mn_map);

	SPEAKER(config, "speaker", 2).front();
	ZSG2(config, m_zsg2, XTAL(25'000'000));
	m_zsg2->add_route(2, "speaker", 1.0, 0);   // direct L
	m_zsg2->add_route(3, "speaker", 1.0, 1);   // direct R
	m_zsg2->add_route(0, "speaker", 0.3, 0);   // reverb send, dry (ZFX-2 DSP not emulated)
	m_zsg2->add_route(1, "speaker", 0.3, 1);   // chorus send, dry

	config.set_maximum_quantum(attotime::from_hz(120));

	ata_interface_device &ata(ATA_INTERFACE(config, "ata").options(ata_devices, "hdd", nullptr, true));
	ata.irq_handler().set(FUNC(taitotz_state::ide_interrupt));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	SCREEN(config, m_screen);
	m_screen->set_refresh_hz(60);
	m_screen->set_vblank_time(ATTOSECONDS_IN_USEC(0));
	m_screen->set_size(512, 384);
	m_screen->set_visarea(0, 511, 0, 383);
	m_screen->set_screen_update(FUNC(taitotz_state::screen_update));
	m_screen->screen_vblank().set(FUNC(taitotz_state::vblank));
}

void taitotz_state::landhigh(machine_config &config)
{
	taitotz(config);
	m_iocpu->set_addrmap(AS_PROGRAM, &taitotz_state::landhigh_tlcs900h_mem);
}


// Init for BIOS v1.52
void taitotz_state::init_taitotz_152()
{
	u32 *rom = (u32*)memregion("user1")->base();
	// HACK: skip sound load timeout
	if (!m_real_sound)
		rom[(0x2c87c ^ 4) / 4] = 0x38600000;
//  rom[(0x2c620 ^ 4) / 4] = 0x48000014;    // ID check skip (not needed with correct serial number)

	if (ENABLE_DEBUG_PRINTS)
	{
		rom[(0x2c164 ^ 4) / 4] = 0x39600001;        // enable game debug output
		rom[(0x2c174 ^ 4) / 4] = 0x39200001;
		rom[(0x2c978 ^ 4) / 4] = 0x48000028;
	}
}

// Init for BIOS 1.11a
void taitotz_state::init_taitotz_111a()
{
	u32 *rom = (u32*)memregion("user1")->base();
	// HACK: skip sound load timeout
	if (!m_real_sound)
		rom[(0x2b748^4)/4] = 0x480000b8;
}

static const char LANDHIGH_HDD_SERIAL[] =           // "824915746386        "
	{ 0x38, 0x32, 0x34, 0x39, 0x31, 0x35, 0x37, 0x34, 0x36, 0x33, 0x38, 0x36, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20 };

static const char LANDHIGHA_HDD_SERIAL[] =          // "824915546750        "
	{ 0x38, 0x32, 0x34, 0x39, 0x31, 0x35, 0x35, 0x34, 0x36, 0x37, 0x35, 0x30, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20 };

static const char BATLGR2_HDD_SERIAL[] =            // "            05412842"
	{ 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x30, 0x35, 0x34, 0x31, 0x32, 0x38, 0x34, 0x32 };

static const char BATLGR2A_HDD_SERIAL[] =           // "            05411645"
	{ 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x30, 0x35, 0x34, 0x31, 0x31, 0x36, 0x34, 0x35 };

static const char RAIZPIN_HDD_SERIAL[] =            // "691934013492        "
	{ 0x36, 0x39, 0x31, 0x39, 0x33, 0x34, 0x30, 0x31, 0x33, 0x34, 0x39, 0x32, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20 };

static const char RAIZPINJ_HDD_SERIAL[] =           // "824915745143        "
	{ 0x38, 0x32, 0x34, 0x39, 0x31, 0x35, 0x37, 0x34, 0x35, 0x31, 0x34, 0x33, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20 };

static const char STYPHP_HDD_SERIAL[] =             // "            05872160"
	{ 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x30, 0x35, 0x38, 0x37, 0x32, 0x31, 0x36, 0x30 };

void taitotz_state::init_dendego3()
{
	init_taitotz_152();

	m_hdd_serial_number = nullptr; // serial is in the CHD metadata

	m_scr_base = 0x1e0000;
}

void taitotz_state::init_landhigh()
{
	init_taitotz_152();

	m_hdd_serial_number = LANDHIGH_HDD_SERIAL;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_landhigha()
{
	init_taitotz_152();

	m_hdd_serial_number = LANDHIGHA_HDD_SERIAL;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_batlgear()
{
	init_taitotz_111a();

	// unknown, not used by BIOS 1.11a
	m_hdd_serial_number = nullptr;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_batlgr2()
{
	init_taitotz_152();

	m_hdd_serial_number = BATLGR2_HDD_SERIAL;

	m_scr_base = 0x1e0000;
}

void taitotz_state::init_batlgr2a()
{
	init_taitotz_152();

	m_hdd_serial_number = BATLGR2A_HDD_SERIAL;

	m_scr_base = 0x1e0000;
}

void taitotz_state::init_pwrshovl()
{
	init_taitotz_111a();

	// unknown, not used by BIOS 1.11a
	m_hdd_serial_number = nullptr;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_raizpin()
{
	init_taitotz_152();

	m_hdd_serial_number = RAIZPIN_HDD_SERIAL;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_raizpinj()
{
	m_real_sound = false;  // the sound files on the bad dump HDD don't load
	init_taitotz_152();

	m_hdd_serial_number = RAIZPINJ_HDD_SERIAL;

	m_scr_base = 0x1c0000;
}

void taitotz_state::init_styphp()
{
	init_taitotz_152();

	m_hdd_serial_number = STYPHP_HDD_SERIAL;

	m_scr_base = 0x1e0000;
}


// Type-Zero System v1.52
#define TAITOTZ_BIOS_V152   \
	ROM_LOAD32_WORD_SWAP( "e68-05-1.ic6", 0x000000, 0x080000, CRC(6ad9b006) SHA1(f05a0ae26b6abaeda9c7944aee96c72b08fff7a5) )    \
	ROM_LOAD32_WORD_SWAP( "e68-04-1.ic5", 0x000002, 0x080000, CRC(c7c2dc6b) SHA1(bf88c818166c285130c5c73d6982f009da26e143) )

// Type-Zero System v1.11a (This was obtained from Battle Gear harddisk. An exact copy is also included in pwrshovl harddisk.)
#define TAITOTZ_BIOS_V111A  \
	ROM_LOAD32_WORD_SWAP( "ic6", 0x000000, 0x080000, CRC(29654245) SHA1(aaa34ff363eb96cf4a785fa6f9f7fc650b5ee93d) ) \
	ROM_LOAD32_WORD_SWAP( "ic5", 0x000002, 0x080000, CRC(8784804a) SHA1(fe9eed5289dcc89f2bc98cb752895b13e44b6097) )


ROM_START( taitotz )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", ROMREGION_ERASE00 )
	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD
	ROM_REGION( 0x500, "plds", ROMREGION_ERASE00 )
	DISK_REGION( "ata:0:hdd" )
ROM_END

/*

The official drive for (at least) Raizin Ping Pong and Power Shovel is

Quantum Fireball 4.3AT

Formatted Capacity 4,310.43 MB
Logical Heads 9
Logical Cylinders 14,848
Logical Sectors/Track 63
Physical Heads 6
Physical Disks 3
Sectors Per Drive 8,418,816
Average Seek Time  10.0 ms (read)
Buffer Size     128K

*/

ROM_START( landhigh )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e82-03.ic14", 0x000000, 0x020000, CRC(0de65b4d) SHA1(932316f7435259b723a29843d58b2e3dca92e7b7) )
	ROM_LOAD16_BYTE( "e82-04.ic15", 0x000001, 0x020000, CRC(b3cb0f3d) SHA1(80414f50a1593c6b849d9f37e94a32168699a5c1) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	ROM_REGION( 0x500, "plds", 0 )
	ROM_LOAD( "e82-01.ic44", 0x000, 0x117, CRC(49eea30f) SHA1(ef97c792358f05b9214a2f58ee1e97e8208806c4) )
	ROM_LOAD( "e82-02.ic45", 0x117, 0x2dd, CRC(f581cff5) SHA1(468e0e6a3828f2dcda35c6d523154510f9c99db7) )
	ROM_LOAD( "e68-06.ic24", 0x3f4, 0x100, NO_DUMP )

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "landhigh", 0, SHA1(7cea4ea5c3899e6ac774a4eb12821f44541d9c9c) )
ROM_END

ROM_START( landhigha )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e82-03.ic14", 0x000000, 0x020000, CRC(0de65b4d) SHA1(932316f7435259b723a29843d58b2e3dca92e7b7) )
	ROM_LOAD16_BYTE( "e82-04.ic15", 0x000001, 0x020000, CRC(b3cb0f3d) SHA1(80414f50a1593c6b849d9f37e94a32168699a5c1) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	ROM_REGION( 0x500, "plds", 0 )
	ROM_LOAD( "e82-01.ic44", 0x000, 0x117, CRC(49eea30f) SHA1(ef97c792358f05b9214a2f58ee1e97e8208806c4) )
	ROM_LOAD( "e82-02.ic45", 0x117, 0x2dd, CRC(f581cff5) SHA1(468e0e6a3828f2dcda35c6d523154510f9c99db7) )
	ROM_LOAD( "e68-06.ic24", 0x3f4, 0x100, NO_DUMP )

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "landhigha", 0, SHA1(830ff12671a977a4c243491b68444f8ca69d0819) )
ROM_END

ROM_START( batlgear )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V111A

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e68-07.ic14",  0x000000, 0x020000, CRC(554c6fd7) SHA1(9f203dead81c7ccf73d7fd462cab147cd17f890f) )
	ROM_LOAD16_BYTE( "e68-08.ic15",  0x000001, 0x020000, CRC(f1932380) SHA1(64d12e858af15a9ba8254917da13863ac7c9c050) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "batlgear", 0, SHA1(eab283839ad3e0a3e6be11f6482570db334eacca) )
ROM_END

ROM_START( batlgr2 )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e87-03.ic14",  0x000000, 0x020000, CRC(49ae7cd0) SHA1(15f07a6bb2044a85a2139481f1dc95a44520c929) )
	ROM_LOAD16_BYTE( "e87-04.ic15",  0x000001, 0x020000, CRC(59f8f75f) SHA1(f5595751b10c0033f460114c43f5e2c192fe61f1) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	// BATTLE GEAR 2 M9005023A VER.2.04J
	// FUJITSU MPE3064AT
	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "bg2_204j", 0, SHA1(7ac100fba39ae0b93980c0af2f0212a731106912) )
ROM_END

ROM_START( batlgr2a )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e87-03.ic14",  0x000000, 0x020000, CRC(49ae7cd0) SHA1(15f07a6bb2044a85a2139481f1dc95a44520c929) )
	ROM_LOAD16_BYTE( "e87-04.ic15",  0x000001, 0x020000, CRC(59f8f75f) SHA1(f5595751b10c0033f460114c43f5e2c192fe61f1) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "bg2_201j", 0, SHA1(542d12682bd0f95143368578461c6a4fcc492fcc) )
ROM_END

ROM_START( pwrshovl )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V111A

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e74-04++.ic14", 0x000000, 0x020000, CRC(ef21a261) SHA1(7398826dbf48014b9c7e9454f978f3e419ebc64b) ) // actually labeled E74-04**
	ROM_LOAD16_BYTE( "e74-05++.ic15", 0x000001, 0x020000, CRC(2466217d) SHA1(dc814da3a1679cff001f179d3c1641af985a6490) ) // actually labeled E74-05**

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	ROM_REGION16_LE( 0x20000, "io_cpu2", 0 ) // another TMP95C063F, not hooked up yet
	ROM_LOAD( "e74-06.ic2", 0x000000, 0x020000, CRC(cd4a99d3) SHA1(ea280e05a68308c1c5f1fc0ee8a25b33923df635) ) // located on the I/O PCB

	ROM_REGION( 0x20000, "oki1", 0 )
	ROM_LOAD( "e74-07.ic6", 0x000000, 0x020000, CRC(ca5baccc) SHA1(4594b7a6232b912d698fff053f7e3f51d8e1bfb6) ) // located on the I/O PCB

	ROM_REGION( 0x20000, "oki2", 0 )
	ROM_LOAD( "e74-08.ic8", 0x000000, 0x020000, CRC(ca5baccc) SHA1(4594b7a6232b912d698fff053f7e3f51d8e1bfb6) ) // located on the I/O PCB

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "pwrshovl", 0, SHA1(360f63b39f645851c513b4644fb40601b9ba1412) )
ROM_END

ROM_START( raizpin )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "f14-01.ic14",  0x000000, 0x020000, CRC(f86a184d) SHA1(46abd11430c08d4f384fb79a5a3a39e54f83b8d8) )
	ROM_LOAD16_BYTE( "f14-02.ic15",  0x000001, 0x020000, CRC(bd2d0dee) SHA1(652f810702598184551de9fd69436862d48c1608) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "raizpin", 0, SHA1(883ebcda03026df31da1cdb95af521e100c171ed) )
ROM_END

ROM_START( raizpinj )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "f14-01.ic14",  0x000000, 0x020000, CRC(f86a184d) SHA1(46abd11430c08d4f384fb79a5a3a39e54f83b8d8) )
	ROM_LOAD16_BYTE( "f14-02.ic15",  0x000001, 0x020000, CRC(bd2d0dee) SHA1(652f810702598184551de9fd69436862d48c1608) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "raizin ping pong ver 2.01j", 0, BAD_DUMP SHA1(eddc803c2507d19f0a3e3cc217bb22a565c04f3e) ) // mokonaXVI says SYSROM file on HDD is corrupted
ROM_END

ROM_START( styphp )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e98-01.ic14", 0x000000, 0x020000, CRC(479b37ad) SHA1(a0e59d990665244a7919a104dc4b6869ccf90be1) )
	ROM_LOAD16_BYTE( "e98-02.ic15", 0x000001, 0x020000, CRC(d8da590f) SHA1(b33a67d81e388d7863adaf03041911c7f84d193b) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Undumped internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	DISK_REGION( "ata:0:hdd" )
	DISK_IMAGE( "styphp", 0, SHA1(c232d3460e37523346132544b8e23a5f9b447150) )
ROM_END

ROM_START( dendego3 )
	ROM_REGION64_BE( 0x100000, "user1", 0 )
	TAITOTZ_BIOS_V152

	ROM_REGION16_LE( 0x40000, "io_cpu", 0 )
	ROM_LOAD16_BYTE( "e85-01.ic14", 0x000000, 0x020000, CRC(e16eba2a) SHA1(bd45117bb39cb98d93cdeb17dc72815e6000196b) )
	ROM_LOAD16_BYTE( "e85-02.ic15", 0x000001, 0x020000, CRC(aa44e992) SHA1(9d176c150c18b085e2c2058507a34151214c1a02) )

	ROM_REGION16_LE( 0x10000, "sound_cpu", ROMREGION_ERASE00 ) // Internal ROM
	ROM_LOAD( "e68-01.ic7", 0x000000, 0x010000, NO_DUMP )

	ROM_REGION32_LE( 0x800000, "zsg2", ROMREGION_ERASE00 ) // sample RAM, loaded from the HDD

	ROM_REGION16_LE( 0x20000, "io_cpu2", 0 ) // another TMP95C063F, not hooked up yet
	ROM_LOAD( "e85-03.ic2", 0x000000, 0x020000, CRC(47712427) SHA1(69756f0331ae0a47214d430bc8942937878ddee4) ) // located on the I/O PCB

	ROM_REGION( 0x20000, "oki1", 0 )
	ROM_LOAD( "e74-07.ic6", 0x000000, 0x020000, CRC(ca5baccc) SHA1(4594b7a6232b912d698fff053f7e3f51d8e1bfb6) ) // located on the I/O PCB

	DISK_REGION( "ata:0:hdd" ) // Fujitsu MPF3102AT
	DISK_IMAGE( "ddg3", 0, SHA1(468d699e02ef0a0242de4e7038613cc5d0545591) )
ROM_END

} // anonymous namespace


GAME( 1999, taitotz,   0,        taitotz,  taitotz,  taitotz_state, empty_init,    ROT0, "Taito", "Type Zero BIOS", MACHINE_NO_SOUND | MACHINE_NOT_WORKING | MACHINE_IS_BIOS_ROOT )
GAME( 1999, batlgear,  taitotz,  taitotz,  batlgr2,  taitotz_state, init_batlgear, ROT0, "Taito", "Battle Gear (VER.2.40A)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
GAME( 1999, landhigh,  taitotz,  landhigh, landhigh, taitotz_state, init_landhigh, ROT0, "Taito", "Landing High Japan (VER.2.01OK, single monitor)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
GAME( 1999, landhigha, landhigh, landhigh, landhigh, taitotz_state, init_landhigha,ROT0, "Taito", "Landing High Japan (VER.2.02O)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND ) // instruments on sub monitor, requires sub monitor-compatible board
GAME( 1999, pwrshovl,  taitotz,  taitotz,  pwrshovl, taitotz_state, init_pwrshovl, ROT0, "Taito", "Power Shovel ni Norou!! - Power Shovel Simulator (VER.2.07J)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND ) // 1999/8/5 19:13:35
GAME( 2000, batlgr2,   taitotz,  taitotz,  batlgr2,  taitotz_state, init_batlgr2,  ROT0, "Taito", "Battle Gear 2 (VER.2.04J)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
GAME( 2000, batlgr2a,  batlgr2,  taitotz,  batlgr2,  taitotz_state, init_batlgr2a, ROT0, "Taito", "Battle Gear 2 (VER.2.01J, Side by Side conversion)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND ) // "BATTLE GEAR2(S)" on test menu
GAME( 2000, dendego3,  taitotz,  taitotz,  dendego3, taitotz_state, init_dendego3, ROT0, "Taito", "Densha de GO 3! Tsukin-hen (VER.2.03J)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND ) // 2001/01/27 09:52:56
GAME( 2001, styphp,    taitotz,  taitotz,  styphp,   taitotz_state, init_styphp,   ROT0, "Taito", "Stunt Typhoon Plus (VER.2.04J)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
GAME( 2002, raizpin,   taitotz,  taitotz,  raizpin,  taitotz_state, init_raizpin,  ROT0, "Taito", "Raizin Ping Pong (VER.2.01O)", MACHINE_NOT_WORKING | MACHINE_IMPERFECT_SOUND )
GAME( 2002, raizpinj,  raizpin,  taitotz,  raizpin,  taitotz_state, init_raizpinj, ROT0, "Taito", "Raizin Ping Pong (VER.2.01J)", MACHINE_NOT_WORKING | MACHINE_NO_SOUND )
