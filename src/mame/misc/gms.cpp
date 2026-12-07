// license:BSD-3-Clause
// copyright-holders: Tomasz Slanina, David Haywood
// thanks-to: Hammy

/*******************************************************************
实战麻将王 (Shízhàn Májiàng Wáng), GMS, 1998
实战頂凰麻雀 (Shízhàn Dǐng Huáng Máquè), GMS, 1998
实战三国记加強版 (Shízhàn Sānguó Jì Jiāqiáng Bǎn), GMS, 1998
Hardware info by Guru
---------------------

Note: Hardware is called 'Game Men System'. Company is Game Master System Co., Ltd.

These games run on a near identical board with a slightly different sound chip.
6899-B: YM3812 (marked 'K-666') and the PIC circuit is part of the main board but not used. Pin header holes for a small PCB are present but not used.
9899-B: YM3812 and the PIC is on a separate PCB soldered into the same pin header holes and the PCB area under it contains nothing.

No.6899-B (Shizhan Majiang Wang and Shizhan Ding Huang Maque)
No.9899-B (Shizhan Sanguo Ji Jiaqiang Ban)
|--------------------------------------------------------|
|UPC1241H          YM3014  SNDCHIP   14.31818MHz         |
|     VOL       358                  89C51        B1/M1  |
|          M6295                                         |
|                  S1      PAL                           |
|                                             A1         |
|            T518B                                       |
|J                                           6116        |
|A                 P1                        6116        |
|M    SW3                                                |
|M    SW2                                                |
|A    SW1    SW4                                         |
|                               |-------|    6116        |
|                               |LATTICE|    6116  PAL   |
|               62256    62256  |1032E  |                |
|                               |       |    T1          |
|                    68HC000    |-------|                |
| 3.6V_BATT     |-------------|                          |
|               |        93C46|                          |
|               |             |                          |
|SW5            |  *          |              6116        |
|         7805  |             |  22MHz       6116        |
|---------------|PLASTIC COVER|--------------------------|
Notes:
      68HC000 - Toshiba TMP68HC000P-16 CPU. Clock 11.0MHz [22/2]
         6116 - 2kB x8-bit SRAM
        62256 - 32kB x8-bit SRAM (only one is battery-backed)
         6295 - OKI M6295 4-Channel ADPCM Voice Synthesis LSI. Clock input 1.100MHz [22/20]. Pin 7 HIGH
      SNDCHIP - 6899-B PCB - Yamaha YM3812 FM Operator Type-L (OPL2). Clock 2.750MHz [22/8]. Chip is marked 'K-666'. YM3014 chip is marked 'K-664'
                9899-B PCB - Yamaha YM3812 FM Operator Type-L (OPL2). Clock 2.750MHz [22/8]. Chip is marked 'KS8001' YM3014 chip is marked 'KS8002'
            * - 6899-B PCB - Unpopulated position for PIC16F84
                9899-B PCB - Separate PCB containing two unknown chips (SOIC16, SOIC8) and a TO92 IC marked 'H HE 9013I'
        89C51 - Atmel AT89C51 Microcontroller (protected). Clock input 14.31818MHz
        93C46 - On 6899-B PCB - 93C46 EEPROM, covered by a plastic cover. No other parts populated. There is an unpopulated position for a PIC16F84
        T518B - Mitsumi PST518B Master Reset IC (TO92)
          358 - LM358 Dual Operational Amplifier
        SW1-4 - 8-position DIP Switch
          SW5 - Reset/Clear Switch
     uPC1241H - NEC uPC1241H Audio Power Amp
         7805 - LM7805 5V Linear Regulator
    3.6V_BATT - Back-up battery maintains power to one 62256 RAM when main power supply is off.
           P1 - 27C4096 (Main PRG)
           T1 - 27C4000 / 234000 mask ROM (GFX)
           A1 - 27C080 / 238000 mask ROM (GFX)
        B1/M1 - 26C1000 / 27C1001 (PRG/data for 89C51?)
           S1 - 27C2000 / 232000 mask ROM (OKI samples)

Hold test (F2) and press reset (F3) to enter service mode.
The default password is usually Start eight times.

About the EEPROMs. Most of these chips were read from machines that had been in
service, so their bookkeeping screens opened on the takings of a real arcade, and the
clear option the games offer in their menus only resets the session meters: the
all-time ones are meant to be permanent and no game clears them. They have therefore
been zeroed by hand here, which is why almost every EEPROM below is marked BAD_DUMP
even where a real one was read. Three different ways of storing those counters turned
up across the family, and there is no telling them apart other than by looking:

- records of four words, a key, the value exclusive ored with it twice and the sum of
  the three. rbmk has four of them at 0x00, 0x04, 0x30 and 0x34; sjms and tbss have
  six, in two groups of three where the third one carries the value the checksum
  routine computes plus the first counter of the group, so it has to be recomputed
  along with the counters
- a single pair per counter, complemented and rotated: the screen shows ~rol5 of what
  is stored, and the check wants ~rol5(second copy) - ~rol5(first) to equal a key.
  sglc keeps them in w[0x00] - w[0x07] with the key in w[0x08]
- plain 32 bit values in dedicated words, which is what hgly, sc2in1, jinpaish and
  cots do. These are the easy ones: the number on the screen is in the chip as it is

What is not understood about the custom chips, worst first. None of this stops any
set from running today; it is what could quietly change how a game behaves.

- The handshake chip at 0x?18080 / 0x?20080 is barely emulated. It is most likely
  the board's own MCU (a rebadged 89C51 marked GMS M06 on the hgly board): the
  games reach it through the same library routines the AT89C51 boards use, with the
  same commands: 0x80, 0x82 and 0x84 (the sound test of smwc at 0x688 sends 0x82 and
  then 0x84 with the tune selected), 0xa0, 0xa7 and 0xa8. Only two answers are
  emulated, the 0x6300 probe after 0x82 and the constant that 0xa8 returns, which
  differs from game to game; everything else just echoes the byte that was
  written, which is all the live code paths check for. Hooking up the AT89C51
  showed that the framing is a multidrop serial protocol with node addresses and
  checksums, so the real chip answers a good deal more than that. The rule that
  singles out 0x6300 is keyed on the value and rests on three observations, so it
  is a guess too.
- Operation 1 of the GMS_ALU (commands 0x26 / 0x3a) is a deliberate pass through.
  It is only ever fed random numbers, and the result is used as a random number or
  as a key stored next to the data it encodes, never checked against anything,
  which is why it does not matter today, but nobody knows what the chip computes.
- The fabricated EEPROMs satisfy the checks the games make, but the real dump that
  turned up for tbss shows what the untouched words hold on a real board: credit and
  payout limits (0x3a98 and 0x4e20 in w[0x06] and w[0x0a]), which the fabricated tbss
  one leaves erased. Bookkeeping, limits and statistics on all six may behave oddly
  without anything breaking.
- The status register (command 0x07ce) returns a constant per board, copied until
  the games stopped complaining. Bits 4-6 are called presence flags and bits 2-3 a
  board constant here, but that is this driver's nomenclature. If any of those bits
  is really dynamic, a busy flag or a data line, a frozen value is wrong.
- The results of ALU operations 0, 2 and 3 are not in doubt, the games test them
  themselves (see alu() below), but the carry flag in register 3 bit 1 is only
  known after addition and subtraction. What XOR, AND and the complemented AND
  leave there is unknown, so the previous value is kept. Register 3 is also
  refused as a source, which may not be what the chip does.
- The indexed read of the GMS_STRING at 0x7e / 0x7f, ram[(2 * ram[addr] +
  (addr & 1)) & 0x7f], was worked out from observed behaviour and is odd enough to
  suspect it approximates something more regular. hgly (0x100ba) and tbss
  (0x351cc) write the same index into all of 0x70 - 0x7f before each read, so which
  of those bytes the chip really takes it from cannot be told. Whether the signature
  at 0x00 - 0x1f is really read only was never verified either.
- The identification register was only ever seen answering a few of the sixteen
  indices, so the placement of the nibble may differ for the others. The games only
  ever ask for indices 0, 2 and 3, one or two of them each, so the four-nibble layout
  itself is also a guess.
- On the MCU side the 9 bit serial channel is wired up but nothing listens to it,
  the MCU transmits on TXD at 3/4 of the bit rate expected for serial mode 2 with
  SMOD set at 14.318181MHz, mcu_data_r() only decodes two of the multiplexer bits,
  and the two suspect bytes of the rbmk dump are set to the rbspm values, see its ROM
  definition.

TODO:
- work out how Flip Flop input is read in mahjong games in mahjong keyboard mode
- in baile, Payout key doesn't work in mahjong keyboard mode (input test
  recognises it as both Payout and Flip Flop)
- sc2in1 recognises the Payout key in the input test but it appears to have no
  effect in the game
- redump the PIC16F84 of rbspm, the AT89C51 of ssanguoj, and ideally the AT89C51
  of rbmk to confirm its two suspect bits
- DIP switches, inputs and layout for tbss and sjms (takes a long time to enable
  tilemaps). They borrow the super555 ports, but the settings differ: bit 5 of DSW3
  (SW3:6, Card Display on super555) picks between two ways of reading the controls on
  tbss. With the bit clear 0x17c30 leaves 0x104028 at 1 and the keys are read
  straight from IN1; with it set 0x104028 is 0, and 0x3c86 and 0x443c select rows
  through 0x600000 and read them back from 0x608000 instead, which looks like the
  mahjong keyboard option of the other games. Only the first way is hooked up here
- sc2in1 says LINK MODE OFF on its boot screen, so some of these games can be linked.
  The only candidate for the link traffic is the second protocol that sc2in1, sscs
  and sscs0118 speak over the handshake port, see prot_handshake_w(), which nothing
  answers here. It is not the write to address 0x000000 that tbss makes:
  its interrupt handler (0x1ee2c, the same for every level) shifts 0x5b5b out there
  one bit per interrupt whatever the DIP switches say, so that is something that
  runs all the time, a watchdog or a PAL perhaps. The 0x00ff that tbss writes to
  0x640002 is not understood either
- battery-backed RAM on the AT89C51 boards. The 6899-B notes say only one of the two
  62256 is backed up, which on a 16 bit bus would keep a single byte lane, and rbmk,
  rbspm and ssanguoj map their work RAM at different addresses, so it needs checking
  on a board first. smatch03 has no notes on it at all
- work out remaining magslot lamps and add layout
- work out remaining jinpaish lamps and update layout
- work out remaining sball2k1 I/O and update layout
- verify if sscs0118 uses the same I/O as the parent (seems so)
- verify if smwc uses the same I/O as cjdlz (code base is extremely similar)
- the lines where each reel is shown in the four reel mode are hardcoded per board,
  see draw_reels(). Find out whether the games can set them. magslot and baile
  write 0, 0, 0 and 0x90 to 0x640000-0x640007 at boot, which is not understood
- game logic seems broken in mahjong games (Reach permitted when it shouldn't
  be, Chi not permitted when it should be, other issues)
- jinpaish move timer runs way too slowly
- jinpaish seems to play the wrong sound samples?
- the newer games seem to use range 0x9e1000-0x9e1fff during gameplay
- smatch03 has a video system of its own: nothing is ever written to the reel, the
  scroll or the tilemap RAM inherited from super555, 0x900000 is a 32 byte register
  block rather than a palette, and there are 8MB of packed pixel graphics. It wants
  a driver of its own

Video references:
rbspm: https://www.youtube.com/watch?v=pPk-6N1wXoE
sc2in1: https://www.youtube.com/watch?v=RNwW1IhKHXw
super555: https://www.youtube.com/watch?v=CCUKdbQ5O-U
*/

#include "emu.h"

#include "cpu/m68000/m68000.h"
#include "cpu/mcs51/i80c51.h"
#include "cpu/pic16_mid/pic16_mid.h"
#include "machine/eepromser.h"
#include "machine/nvram.h"
#include "machine/ticket.h"
#include "sound/okim6295.h"
#include "sound/ymopl.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "tilemap.h"

#include <algorithm>
#include <iterator>


// configurable logging
#define LOG_TILEATTR (1U << 1)
#define LOG_EEPROM (1U << 2)
#define LOG_MCU (1U << 3)
#define LOG_MCUSERIAL (1U << 4)
#define LOG_CUSTOMS (1U << 5)

// #define VERBOSE (LOG_TILEATTR | LOG_EEPROM | LOG_MCU | LOG_MCUSERIAL | LOG_CUSTOMS)

#include "logmacro.h"

#define LOGTILEATTR(...) LOGMASKED(LOG_TILEATTR, __VA_ARGS__)
#define LOGEEPROM(...) LOGMASKED(LOG_EEPROM, __VA_ARGS__)
#define LOGMCU(...) LOGMASKED(LOG_MCU, __VA_ARGS__)
#define LOGMCUSERIAL(...) LOGMASKED(LOG_MCUSERIAL, __VA_ARGS__)
#define LOGCUSTOMS(...) LOGMASKED(LOG_CUSTOMS, __VA_ARGS__)


#include "ballch.lh"
#include "cots.lh"
#include "jinpaish.lh"
#include "sball2k1.lh"
#include "sc2in1.lh"


namespace {

/*
    GMS custom protection chips

    Two customs sit behind a single 16 bit port on the 68000 bus (0xf00000 on most
    boards). The games name them in their error messages after the position they
    occupy on the PCB, which changes from board to board, so they are named here
    after what they do instead:

      GMS_ALU     "U35 ERROR"  (hgly)       "U135 ERROR" (super555, sscs, sball2k1,
                                             sc2in1, jinpaish, baile, cots, ballch)
      GMS_STRING  "U30 ERROR"  (hgly)       "U181 ERROR" (sball2k1, sc2in1, jinpaish,
                  "A88 ERROR"  (cots)        baile)

    Two more names turn up in the same messages and belong to other parts: "U85
    ERROR" is the handshake chip (sscs 0x194da, super555 0x47808) and "U136 ERROR"
    the 93C46 (sc2in1 0x45fa2, cots 0x18674), which is where the EEPROM dumps of
    those boards say it sits. super555 and sscs also have a "U30 ERROR", which
    super555 raises when the AND self-test of the ALU fails (0x484d2).

    All of the behaviour below was worked out from the game code. None of it has
    been verified against real hardware.
*/

// GMS_STRING
//
// A 128 byte array reached through the serial channel of the multiplexer. The
// first 32 bytes hold the maker's signature and are read only; the rest is
// scratch RAM that the games use as a scribble area. Reading 0x7e or 0x7f does
// not return the byte stored there but uses it as an index into the array, which
// is how hgly and tbss walk the signature; cots, sc2in1 and jinpaish instead read
// the first 32 addresses directly.

class gms_string_device : public device_t
{
public:
	gms_string_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// Runs one 17 bit frame given the multiplexer's byte registers. The frame is
	// a start bit, a 2 bit opcode, a 7 bit address and 8 bits of data; a read
	// leaves its result in register 2, which is where the games pick it up.
	uint8_t frame(uint8_t reg0, uint8_t reg1, uint8_t reg2);

protected:
	virtual void device_start() override ATTR_COLD;

private:
	uint8_t m_ram[0x80];
};

DEFINE_DEVICE_TYPE_PRIVATE(GMS_STRING, gms_string_device, gms_string_device, "gms_string", "GMS string protection")

gms_string_device::gms_string_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, GMS_STRING, tag, owner, clock)
{ }

void gms_string_device::device_start()
{
	constexpr char SIGNATURE[] = "GAME MASTER SYSTEM CO,LTD. GMS98";

	std::fill(std::begin(m_ram), std::end(m_ram), 0);
	std::copy_n(SIGNATURE, std::size(SIGNATURE) - 1, m_ram);

	save_item(NAME(m_ram));
}

uint8_t gms_string_device::frame(uint8_t reg0, uint8_t reg1, uint8_t reg2)
{
	const uint8_t addr = ((reg0 & 0x3f) << 1) | BIT(reg1, 7);
	const uint8_t data = ((reg1 & 0x7f) << 1) | BIT(reg2, 7);

	switch (BIT(reg0, 6, 2))
	{
		case 2: // write, ignored over the signature
			if (addr >= 0x20)
				m_ram[addr] = data;
			else
				LOGCUSTOMS("%s: string chip write of %02X over the signature at %02X, assumed read only\n", machine().describe_context(), data, addr);
			break;

		case 1: // read
			if (addr >= 0x7e)
			{
				LOGCUSTOMS("%s: string chip indexed read at %02X, formula worked out from behaviour\n", machine().describe_context(), addr);
				return m_ram[(2 * m_ram[addr] + (addr & 1)) & 0x7f];
			}
			else
			{
				return m_ram[addr];
			}
	}

	return reg2;
}


// GMS_ALU
//
// Four byte wide registers with an arithmetic and logic unit working on them, two
// identification registers the games probe to recognise the board, and a
// serialiser that drives both the 93C46 EEPROM and the string chip above. The
// whole thing is driven by 16 bit commands written to a single port; a read of
// that port returns whichever register the last command selected.
//
// Command layout, for the arithmetic and logic operations (bit 7 clear, bit 1 set):
//
//   bits 5-6  operation
//   bit 4     complemented variant
//   bits 2-3  source register, the destination is always register 0
//
// Register 3 carries the carry or borrow in bit 1. The games read it back with
// command 0xce and fold it into the high byte themselves, so there is no carry in.
//
// and for everything else (bit 7 set):
//
//   bit 10    serial port routed to the string chip instead of the EEPROM
//   bit 6     clear: the next write is data for the register below
//   bit 4     shift enable
//   bits 2-3  register, for the data write and for reading the port back
//   bit 1     serial clock
//   bit 0     EEPROM chip select
//
// with two exceptions, 0x000e followed by the index of the identification nibble
// in bits 12-15, and 0x07ce for the status register. Every game uses the same
// library routines, so this covers all of them; the EEPROM routines of hgly select
// the registers with bit 1 clear (0x80, 0xc4) where the others set it (0x82, 0xc6),
// which costs them one leading zero on the EEPROM and nothing else.

class gms_alu_device : public device_t
{
public:
	gms_alu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	template <typename T> void set_eeprom(T &&tag) { m_eeprom.set_tag(std::forward<T>(tag)); }
	template <typename T> void set_string(T &&tag) { m_string.set_tag(std::forward<T>(tag)); }

	// Board constants reported by the two identification registers, compared
	// against a value the game knows: a constant in the program ROM, or word 3 of
	// the EEPROM for cjdlz and smwc. The status register is reported verbatim; the
	// games treat bits 4-6 as a presence flag and bits 2-3 as the constant, and
	// magslot expects a board where it reads back as absent.
	void set_id(uint16_t id) { m_id = id; }
	void set_status(uint8_t status) { m_status = status; }

	uint16_t read();
	void write(uint16_t data);

protected:
	virtual void device_start() override ATTR_COLD;

private:
	bool alu(uint16_t data);

	required_device<eeprom_serial_93cxx_device> m_eeprom;
	required_device<gms_string_device> m_string;

	uint8_t m_data[4];
	uint8_t m_command;
	uint8_t m_sequence;
	uint8_t m_string_bits;
	uint16_t m_id;
	uint8_t m_status;
	bool m_id_pending;
};

DEFINE_DEVICE_TYPE_PRIVATE(GMS_ALU, gms_alu_device, gms_alu_device, "gms_alu", "GMS I/O multiplexer and ALU")

gms_alu_device::gms_alu_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, GMS_ALU, tag, owner, clock)
	, m_eeprom(*this, finder_base::DUMMY_TAG)
	, m_string(*this, finder_base::DUMMY_TAG)
	, m_id(0)
	, m_status(0x70)
{ }

void gms_alu_device::device_start()
{
	std::fill(std::begin(m_data), std::end(m_data), 0);
	m_command = 0;
	m_sequence = 0;
	m_string_bits = 0;
	m_id_pending = false;

	save_item(NAME(m_data));
	save_item(NAME(m_command));
	save_item(NAME(m_sequence));
	save_item(NAME(m_string_bits));
	save_item(NAME(m_id_pending));
}

uint16_t gms_alu_device::read()
{
	if (!machine().side_effects_disabled())
		LOGEEPROM("%s: reading %02X from register %d\n", machine().describe_context(), m_data[BIT(m_command, 2, 2)], BIT(m_command, 2, 2));

	return m_data[BIT(m_command, 2, 2)];
}

bool gms_alu_device::alu(uint16_t data)
{
	// Most of the games carry self-tests that run these operations on known or
	// random operands and compare the result with what the 68000 computes itself,
	// so operations 0, 2 and 3 are pinned down by the games rather than guessed:
	// jinpaish 0x26da - 0x2946 tests 0x7a, 0x6a, exclusive or and subtraction on
	// random operands, sjms 0x1d0c - 0x1e92 (and the same code in tbss) tests 0x6a,
	// exclusive or and subtraction on fixed ones, and hgly, sglc and ballch check
	// that 0xde + 0x14d is 0x22b and 0x29a - 0xde is 0x1bc. They only run once the
	// bookkeeping counters have passed some threshold. The subtraction is source
	// minus register 0, the opposite of what one would guess, and the self-tests of
	// all thirteen games that have one agree on it.
	//
	// op 0: 0x06 / 0x0a add, 0x16 / 0x1a subtract
	// op 1: 0x26 / 0x3a. Its real function cannot be worked out from the software
	//   and does not matter. The handful of routines that use it (sjms 0xbce, cjdlz
	//   0x912, 0xc86 and 0x12a2, smwc 0x978) all feed it random numbers and use the
	//   result either as a random number (cjdlz 0xdfd6) or as the obfuscation key of
	//   a bookkeeping record, which is stored next to the data it encodes and only
	//   ever read back, never recomputed, so any deterministic value will do. Left
	//   as a pass-through so that key generation stays reproducible.
	// op 2: 0x46 / 0x5a exclusive or
	// op 3: 0x6a and, 0x7a ~register 0 | source
	//
	// The complemented variants of all three follow one rule: the source goes in
	// complemented and the result, carry included, comes out complemented. That is
	// how a - b = ~(~a + b) is usually built, but here it is only a way of writing
	// down the three results the games want, not something anybody has seen.
	if ((data & 0xff83) != 0x0002)
		return false;

	// Registers 0 and 3 are never a source: 0 is the destination and 3 holds the
	// flags. This is load bearing rather than defensive, because 0x000e fits the
	// encoding above as 'operation 0 with source register 3' and it is only this
	// exclusion that lets it through to the identification register below.
	const uint8_t reg = BIT(data, 2, 2);

	if (reg == 0 || reg == 3)
		return false;

	const uint8_t op = BIT(data, 5, 2);

	if (op == 1)
	{
		// see above, register 0 is left alone: the result only has to be reproducible
		LOGCUSTOMS("%s: ALU operation 1 (%02X), real function unknown\n", machine().describe_context(), data & 0xff);
	}
	else
	{
		const bool complement = BIT(data, 4);
		const uint8_t src = m_data[reg] ^ (complement ? 0xff : 0x00);
		uint16_t res;

		switch (op)
		{
			case 0: // add, source - register 0 when complemented
				res = m_data[0] + src;
				m_data[3] = (BIT(res, 8) != complement) ? 0x02 : 0x00;
				break;

			case 2: // exclusive or, the same when complemented
				res = m_data[0] ^ src;
				break;

			default: // and, ~register 0 | source when complemented
				res = m_data[0] & src;
				break;
		}

		m_data[0] = uint8_t(complement ? ~res : res);
	}

	m_command = 0;
	m_string_bits = 0;
	return true;
}

void gms_alu_device::write(uint16_t data)
{
	// A byte written while a register is selected for writing goes into that
	// register. This has to be tested before anything else, because the command
	// values below also turn up as ordinary data bytes.
	if ((m_command & 0xffc0) == 0x0080)
	{
		LOGEEPROM("%s: writing %02X to register %d\n", machine().describe_context(), data & 0xff, BIT(m_command, 2, 2));
		m_data[BIT(m_command, 2, 2)] = data & 0xff;
		m_command |= 0x40;
		m_string_bits = 0;
		return;
	}

	// Status register. The low byte is the ordinary 'select register 3 for reading'
	// command, so the answer is picked up from there; the high bits are what asks for
	// the status, and they happen to include bit 10, which is also the selector of the
	// serial channel below, so this has to be tested first.
	if (data == 0x07ce)
	{
		m_data[3] = m_status;
		m_command = data & 0xff;
		m_string_bits = 0;
		return;
	}

	if (alu(data))
		return;

	// Serial channel to the string chip. It shares the byte registers and the
	// clock line with the 93C46 but is selected by bit 10, so it must not reach
	// the EEPROM. A frame is 17 bits long.
	if (BIT(data, 10))
	{
		if (!BIT(data, 1) && BIT(m_command, 1) && ++m_string_bits == 17)
		{
			m_string_bits = 0;
			m_data[2] = m_string->frame(m_data[0], m_data[1], m_data[2]);
		}

		m_command = data & 0xff;
		return;
	}

	// The same two lines for every game. The busy wait after an EEPROM write
	// (0xc3 / 0xc1 while polling DO) only sees the chip ready if bit 0 is the chip
	// select, and that loop is the same in hgly as in all the others.
	m_eeprom->cs_write(BIT(data, 0));
	m_eeprom->clk_write(BIT(data, 1));

	// every write that is not part of a frame on the string chip ends one
	m_string_bits = 0;

	if ((data & 0xfb80) == 0x0080)
	{
		if (BIT(data, 4))
		{
			if (!BIT(data, 1) && BIT(m_command, 1))
			{
				if (m_eeprom->do_read())
					m_data[BIT(m_sequence, 3, 2)] |= 1 << BIT(~m_sequence, 0, 3);
				else
					m_data[BIT(m_sequence, 3, 2)] &= ~(1 << BIT(~m_sequence, 0, 3));

				m_sequence++;

				if (m_sequence == 0xff)
					m_eeprom->di_write(1);
				else
					m_eeprom->di_write(BIT(m_data[BIT(m_sequence, 3, 2)], BIT(~m_sequence, 0, 3)));
			}
		}
		else
		{
			m_eeprom->di_write(0);
			m_sequence = 0xfe;
		}
		m_command = data & 0xff;
	}
	else if (data == 0x000e)
	{
		m_id_pending = true;
	}
	else if (m_id_pending)
	{
		// Identification register file: bits 12-15 of this write pick one of four
		// nibbles and the value shows up in bits 4-7 of the next read.
		m_id_pending = false;

		// only indices 0 - 3 were ever seen being asked for, so what the others return
		// is a guess
		const uint8_t index = BIT(data, 12, 4);

		if (index > 3)
			LOGCUSTOMS("%s: identification register index %d, never observed\n", machine().describe_context(), index);

		m_data[0] = (index < 4) ? (BIT(m_id, 4 * index, 4) << 4) : 0;
		m_command = 0;
	}
	else if (data == 0x0000)
	{
		m_command = 0;
	}
	else
	{
		logerror("%s: unknown command %04X\n", machine().describe_context(), data);
	}
}


class gms_base_state : public driver_device
{
public:
	template <uint8_t Shift> ioport_value keyboard_r();
	template <uint8_t N> void counter_w(int state);

protected:
	gms_base_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_vidram(*this, "vidram%u", 1U)
		, m_reelram(*this, "reelram%u", 1U)
		, m_scrolly(*this, "scrolly%u", 1U)
		, m_maincpu(*this, "maincpu")
		, m_eeprom(*this, "eeprom")
		, m_gfxdecode(*this, "gfxdecode")
		, m_palette(*this, "palette")
		, m_oki(*this, "oki")
		, m_counters(*this, "COUNTERS")
		, m_dsw(*this, "DSW%u", 1U)
		, m_key(*this, "KEY%u", 0U)
		, m_lamps(*this, "lamp%u", 1U)
	{
	}

	virtual void machine_start() override ATTR_COLD;
	virtual void video_start() override ATTR_COLD;

	optional_shared_ptr_array<uint16_t, 2> m_vidram;
	required_shared_ptr_array<uint16_t, 4> m_reelram;
	required_shared_ptr_array<uint16_t, 4> m_scrolly;

	required_device<cpu_device> m_maincpu;
	required_device<eeprom_serial_93cxx_device> m_eeprom;
	required_device<gfxdecode_device> m_gfxdecode;
	required_device<palette_device> m_palette;
	required_device<okim6295_device> m_oki;

	required_ioport m_counters;
	optional_ioport_array<4> m_dsw;
	optional_ioport_array<5> m_key;

	output_finder<8> m_lamps;

	uint16_t m_reels_toggle = 0;
	uint16_t m_tilebank = 0;
	uint16_t m_input_matrix = 0;
	tilemap_t *m_reel_tilemap[4];
	tilemap_t *m_tilemap[2]{};

	// first screen line of each reel in the four reel mode
	std::array<uint8_t, 4> m_reel_band{ 0, 80, 144, 192 };

	void base_config(machine_config &config) ATTR_COLD;

	void lamps_w(uint16_t data);
	template <uint8_t Which> void vram_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	template <uint8_t Which> void reelram_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	uint16_t dipsw_matrix_r();
	void input_matrix_w(uint16_t data);
	void tilebank_w(uint16_t data);
	void reels_toggle_w(uint16_t data);
	void eeprom_w(uint16_t data);

	template <uint8_t Which> TILE_GET_INFO_MEMBER(get_reel_tile_info);
	TILE_GET_INFO_MEMBER(get_tile0_info);
	void draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, uint32_t flags);
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
};


// The boards that talk to an AT89C51 instead of the two GMS customs. rbspm also has a
// PIC16F84.
class gms_mcu_state : public gms_base_state
{
public:
	gms_mcu_state(const machine_config &mconfig, device_type type, const char *tag)
		: gms_base_state(mconfig, type, tag)
		, m_mcu(*this, "mcu")
		, m_ym3812(*this, "ym3812")
		, m_pic(*this, "pic")
		, m_mcu_datarom(*this, "mcu_data")
	{
	}

	void rbmk(machine_config &config) ATTR_COLD;
	void rbspm(machine_config &config) ATTR_COLD;
	void ssanguoj(machine_config &config) ATTR_COLD;

	void init_rbspm() ATTR_COLD;
	void init_ssanguoj() ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

private:
	required_device<at89c4051_device> m_mcu;
	required_device<ym3812_device> m_ym3812;
	optional_device<pic16f84_device> m_pic;

	required_memory_bank m_mcu_datarom;

	uint8_t m_mux_data = 0;
	uint8_t m_mcu_port1 = 0xff;
	uint8_t m_mcu_port2 = 0xff;
	uint8_t m_mcu_port3 = 0xff;
	attotime m_mcu_txd_time = attotime::zero;
	uint16_t m_mcu_tx_frame = 0;
	attotime m_mcu_tx_time = attotime::never;
	uint8_t m_mcu_rx_data = 0x55;
	uint8_t m_mcu_latch = 0;

	void mcu_data(address_map &map) ATTR_COLD;
	void rbmk_mem(address_map &map) ATTR_COLD;
	void rbspm_mem(address_map &map) ATTR_COLD;
	void ssanguoj_mem(address_map &map) ATTR_COLD;

	uint8_t mcu_data_r(offs_t offset);
	void mcu_data_w(offs_t offset, uint8_t data);
	void mcu_port1_w(uint8_t data);
	void mcu_port2_w(uint8_t data);
	void mcu_port3_w(uint8_t data);
	uint8_t mcu_port3_r();
	void mcu_serial_send(uint8_t data);
	TIMER_CALLBACK_MEMBER(mcu_tx_sync);
	TIMER_CALLBACK_MEMBER(mcu_rx_sync);
	uint16_t mcu_serial_r();
	void mcu_serial_w(uint16_t data);
	uint16_t mcu_serial_lo_r();
	uint16_t ssanguoj_mcu_r();
	void mcu_serial_lo_w(uint16_t data);

	uint8_t pic_porta_r();
	void pic_porta_w(uint8_t data);
	uint8_t pic_portb_r();
	void pic_portb_w(uint8_t data);
};


// The boards with the two GMS customs at 0xf00000 and the handshake chip
class gms_prot_customs_state : public gms_base_state
{
public:
	gms_prot_customs_state(const machine_config &mconfig, device_type type, const char *tag)
		: gms_base_state(mconfig, type, tag)
		, m_alu(*this, "alu")
		, m_string(*this, "string")
	{
	}

	void super555(machine_config &config) ATTR_COLD;
	template <uint16_t Id> void super555_id(machine_config &config) ATTR_COLD;
	template <uint8_t Status> void super555_status(machine_config &config) ATTR_COLD;
	void hgly(machine_config &config) ATTR_COLD;
	void tbss(machine_config &config) ATTR_COLD;
	void smatch03(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;

	required_device<gms_alu_device> m_alu;
	required_device<gms_string_device> m_string;

	void super555_mem(address_map &map) ATTR_COLD;

private:
	uint16_t m_prot_latch = 0;
	uint8_t m_prot_latch_command = 0;
	uint8_t m_prot_frame = 0;
	uint8_t m_handshake_answer = 0x88; // what command 0xa8 returns, see prot_handshake_w()

	void smatch03_mem(address_map &map) ATTR_COLD;

	uint16_t prot_handshake_r();
	void prot_handshake_w(uint16_t data);
};

class gms_3layers_state : public gms_prot_customs_state
{
public:
	gms_3layers_state(const machine_config &mconfig, device_type type, const char *tag)
		: gms_prot_customs_state(mconfig, type, tag)
	{
		// magslot frames its reels at lines 24-79, 80-135 and 136-191, and the symbol bar
		// at the top of reel 3 only lines up with the text over it if reel 3 also covers
		// lines 0-23
		m_reel_band = { 24, 80, 136, 192 };
	}

	template <uint16_t Id> void magslot_id(machine_config &config) ATTR_COLD;
	template <uint8_t Status> void magslot_status(machine_config &config) ATTR_COLD;

protected:
	virtual void video_start() override ATTR_COLD;

	void magslot(machine_config &config) ATTR_COLD;

private:
	void magslot_mem(address_map &map) ATTR_COLD;

	TILE_GET_INFO_MEMBER(get_tile1_info);
};


void gms_base_state::video_start()
{
	m_reel_tilemap[0] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_base_state::get_reel_tile_info<0>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
	m_reel_tilemap[1] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_base_state::get_reel_tile_info<1>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
	m_reel_tilemap[2] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_base_state::get_reel_tile_info<2>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
	m_reel_tilemap[3] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_base_state::get_reel_tile_info<3>)), TILEMAP_SCAN_ROWS, 8, 32, 64, 8);
	m_tilemap[0] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_base_state::get_tile0_info)), TILEMAP_SCAN_ROWS, 8, 8, 64, 32);

	for (uint8_t i = 0; i < 4; i++)
	{
		m_reel_tilemap[i]->set_scroll_cols(64);
		m_reel_tilemap[i]->set_transparent_pen(0);
	}

	m_tilemap[0]->set_transparent_pen(0);
}

void gms_3layers_state::video_start()
{
	gms_base_state::video_start();

	m_tilemap[1] = &machine().tilemap().create(*m_gfxdecode, tilemap_get_info_delegate(*this, FUNC(gms_3layers_state::get_tile1_info)), TILEMAP_SCAN_ROWS, 8, 8, 64, 32);

	m_tilemap[1]->set_transparent_pen(0);
}

template <uint8_t Which>
TILE_GET_INFO_MEMBER(gms_base_state::get_reel_tile_info)
{
	const int tile = m_reelram[Which][tile_index];
	tileinfo.set(0, (tile & 0x0fff) + ((m_tilebank & 0x10) >> 4) * 0x1000, tile >> 12, 0);
}

TILE_GET_INFO_MEMBER(gms_base_state::get_tile0_info)
{
	const int tile = m_vidram[0][tile_index];
	tileinfo.set(1, (tile & 0x0fff) + ((m_tilebank >> 1) & 7) * 0x1000, tile >> 12, 0);
}

TILE_GET_INFO_MEMBER(gms_3layers_state::get_tile1_info)
{
	const int tile = m_vidram[1][tile_index];
	tileinfo.set(2, (tile & 0x0fff) + ((m_tilebank >> 9) & 3) * 0x1000, tile >> 12, 0);
}

// In the four reel mode each reel is shown from the first line of its band to the line
// before the next one, and the last band wraps around to the top of the screen. Reel 0
// takes its scroll from 0x980300 and reel 2 from 0x980180: the other way round, the wins
// magslot pays don't match the symbols on its paylines.
void gms_base_state::draw_reels(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect, uint32_t flags)
{
	for (int i = 0; i < 4; i++)
	{
		const int start = m_reel_band[i];
		const int end = m_reel_band[(i + 1) % 4];
		rectangle clip(cliprect.min_x, cliprect.max_x, start, ((end > start) ? end : 256) - 1);
		clip &= cliprect;
		if (!clip.empty())
			m_reel_tilemap[i]->draw(screen, bitmap, clip, flags);

		if ((end <= start) && (end > 0))
		{
			clip.set(cliprect.min_x, cliprect.max_x, 0, end - 1);
			clip &= cliprect;
			if (!clip.empty())
				m_reel_tilemap[i]->draw(screen, bitmap, clip, flags);
		}
	}
}

uint32_t gms_base_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	// Bit 5 of the tile bank register sets the priority between the reels and the
	// second tilemap, and whichever of the two is underneath is drawn opaque.
	bitmap.fill(m_palette->black_pen(), cliprect);

	if (m_reels_toggle == 0)
	{
		for (int i = 0; i < 4; i++)
			for (int j = 0; j < 64; j++)
				m_reel_tilemap[i]->set_scrolly(j, m_scrolly[i][j]);

		if (BIT(m_tilebank, 5))
			draw_reels(screen, bitmap, cliprect, TILEMAP_DRAW_OPAQUE);

		if (BIT(m_tilebank, 0))
			m_tilemap[0]->draw(screen, bitmap, cliprect, BIT(m_tilebank, 5) ? 0 : TILEMAP_DRAW_OPAQUE);

		if (!BIT(m_tilebank, 5))
			draw_reels(screen, bitmap, cliprect, 0);

		if (BIT(m_tilebank, 11))
			if (m_tilemap[1])
				m_tilemap[1]->draw(screen, bitmap, cliprect);
	}
	else
	{
		for (int j = 0; j < 64; j++)
			m_reel_tilemap[3]->set_scrolly(j, m_scrolly[3][j]);

		if (BIT(m_tilebank, 5))
			m_reel_tilemap[3]->draw(screen, bitmap, cliprect, TILEMAP_DRAW_OPAQUE);

		if (BIT(m_tilebank, 0))
			m_tilemap[0]->draw(screen, bitmap, cliprect, BIT(m_tilebank, 5) ? 0 : TILEMAP_DRAW_OPAQUE);

		if (!BIT(m_tilebank, 5))
			m_reel_tilemap[3]->draw(screen, bitmap, cliprect);

		if (BIT(m_tilebank, 11))
			if (m_tilemap[1])
				m_tilemap[1]->draw(screen, bitmap, cliprect);
	}

	return 0;
}

void gms_base_state::tilebank_w(uint16_t data)
{
	const uint16_t changed = m_tilebank ^ data;
	m_tilebank = data;

	// the reel bank is applied when the tiles are fetched, so changing it invalidates them
	if (BIT(changed, 4))
		for (auto *reel : m_reel_tilemap)
			reel->mark_all_dirty();

	// fedcba98 76543210
	// xxxx              // unknown (never seen set, possibly a 4th tilemap not used by the dumped games?)
	//     x             // 3rd tilemap enable (probably)
	//      xx           // bank 3rd tilemap
	//        x          // unknown (never seen set)
	//          x        // unknown (never seen set)
	//           x       // unknown (set during most screens in the mahjong games and in sc2in1' title screen)
	//            x      // priority between 1st and 2nd tilemaps
	//             x     // bank 1st tilemap
	//              xxx  // bank 2nd tilemap
	//                 x // 2nd tilemap enable (probably)

	if (m_tilebank & 0xf1c0)
		LOGTILEATTR("unknown tilemap attribute: %04x\n", m_tilebank & 0xf1c0);
}

void gms_base_state::reels_toggle_w(uint16_t data)
{
	m_reels_toggle = BIT(data, 0);

	if (m_reels_toggle & 0xfffe)
		logerror("unknown reels toggle attribute: %04x\n", m_reels_toggle);
}

template <uint8_t Which>
void gms_base_state::vram_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_vidram[Which][offset]);
	m_tilemap[Which]->mark_tile_dirty(offset);
}

template <uint8_t Which>
void gms_base_state::reelram_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_reelram[Which][offset]);
	m_reel_tilemap[Which]->mark_tile_dirty(offset);
}


void gms_base_state::machine_start()
{
	save_item(NAME(m_reels_toggle));
	save_item(NAME(m_tilebank));
	save_item(NAME(m_input_matrix));
}

void gms_mcu_state::machine_start()
{
	gms_base_state::machine_start();

	m_mcu_datarom->configure_entries(0, 2, memregion("mcu_data")->base(), 0x10000);

	save_item(NAME(m_mux_data));
	save_item(NAME(m_mcu_port1));
	save_item(NAME(m_mcu_port2));
	save_item(NAME(m_mcu_port3));
	save_item(NAME(m_mcu_txd_time));
	save_item(NAME(m_mcu_tx_frame));
	save_item(NAME(m_mcu_tx_time));
	save_item(NAME(m_mcu_rx_data));
	save_item(NAME(m_mcu_latch));
}

void gms_prot_customs_state::machine_start()
{
	gms_base_state::machine_start();

	save_item(NAME(m_prot_latch));
	save_item(NAME(m_prot_latch_command));
	save_item(NAME(m_prot_frame));
}

template <uint8_t Shift>
ioport_value gms_base_state::keyboard_r()
{
	uint8_t const select = bitswap<5>(m_input_matrix, 6, 1, 5, 0, 4);
	ioport_value result = 0x7f;
	for (uint8_t i = 0; 5 > i; ++i)
	{
		if (BIT(select, i))
			result &= m_key[i]->read();
	}
	return result >> Shift;
}

template <uint8_t N>
void gms_base_state::counter_w(int state)
{
	machine().bookkeeping().coin_counter_w(N, state);
}

uint16_t gms_base_state::dipsw_matrix_r()
{
	uint16_t result = 0xffff;

	if (m_input_matrix & 0x1000)
		result &= m_dsw[0]->read();
	if (m_input_matrix & 0x2000)
		result &= m_dsw[1].read_safe(0xffff);
	if (m_input_matrix & 0x4000)
		result &= m_dsw[2].read_safe(0xffff);

	return result;
}

void gms_base_state::input_matrix_w(uint16_t data)
{
	m_counters->write(data);

	m_input_matrix = data & 0x7fff;

	m_oki->set_rom_bank(BIT(data, 15));
}

void gms_base_state::lamps_w(uint16_t data)
{
	// There seem to be eight lamps on the low eight bits (active high):
	// +------+----------------------+----------+-----------+------------------+-------------+-------------+
	// | lamp | sball2k1             | sc2in1   | jinpaish  | magslot          | ballch      | cots        |
	// +------+----------------------+----------+-----------+------------------+-------------+-------------+
	// | 1    | Start                | Start    | Start     | Start            | Start?      |             |
	// | 2    | Hold 2               | Hold 2   | ?         | ?                | Bet         |             |
	// | 3    | Hold 4               | Hold 4   | Down      | ?                | Start?      | Stop Reel 3 |
	// | 4    | Hold 1               | Hold 1   |           | ?                | Stop Reel 1 | Stop Reel 2 |
	// | 5    | Hold 3               | Hold 3   |           | ?                | Stop Reel 2 | Stop Reel 1 |
	// | 6    | Hold 5               | Hold 5   | Bet       | Stop Reel 3      | Stop Reel 3 | Stop Reel 4 |
	// | 7    | used in attract mode | credited | ?         | ?                |             | Bet         |
	// | 8    |                      | Bet      | Up        | ?                |             | Start       |
	// +------+----------------------+----------+-----------+------------------+-------------+-------------+
	// sball2k1 attract mode "chase" is 4, 2, 5, 3, 6, 7, 6, 3, 5, 2, 4, 1
	// jinpaish lamps 2 and 7 are Confirm and View Hole Card, but they seem to always be used simultaneously
	// magslot lamp 2 is Stop Reel 4, Stop Reel 5, Bet or Bet Max
	// magslot lamp 3 is Stop Reel 4, Stop Reel 5, Bet or Bet Max
	// magslot lamp 4 is Stop Reel 4, Stop Reel 5, Bet or Bet Max
	// magslot lamp 5 is Stop Reel 1 or Stop Reel 2
	// magslot lamp 7 is Stop Reel 1 or Stop Reel 2
	// magslot lamp 8 is Stop Reel 4, Stop Reel 5, Bet or Bet Max
	// ballch seems to always turn lamp 1 and lamp 3 on and off simultaneously
	for (uint8_t i = 0; 8 > i; ++i)
		m_lamps[i] = BIT(data, i);
}

void gms_base_state::eeprom_w(uint16_t data)
{
	// the boards without the multiplexer wire the 93C46 straight to the port
	m_eeprom->cs_write(BIT(data, 0));
	m_eeprom->clk_write(BIT(data, 1));
	m_eeprom->di_write(BIT(data, 2));
}

uint16_t gms_prot_customs_state::prot_handshake_r()
{
	return m_prot_latch;
}

void gms_prot_customs_state::prot_handshake_w(uint16_t data)
{
	LOGMCU("%s: handshake send %04X\n", machine().describe_context(), data);

	// Third chip on the board, most likely an MCU: the games drive it with the same
	// library routines, framing and commands that the AT89C51 boards use (rbspm
	// 0x2224 - 0x22ea, cjdlz 0x580 - 0x646). Bytes are framed as 0x01 0x00 <command>
	// 0x00 [<parameter> 0x00 ...] 0xff 0x00 and the sender waits for each one to be
	// read back, so by default it just latches. The commands in the library are 0x80,
	// 0x82 and 0x84 (sent by the sound test of smwc, 0x84 with the tune selected),
	// 0xa0, 0xa7 (hgly, sglc and ballch send 0xa7 0x18 before each frame on the
	// string chip and 0xa7 0x27 after it) and 0xa8. Two exceptions to the echo, both
	// simply what the ROMs require:
	//  - 0x6300 after command 0x82 is not answered. super555 (0x46ca8) and smwc
	//    (0x22ccc) write it straight to the port, outside the send-and-wait routine,
	//    and treat an echo as an error.
	//  - 0x0100 after command 0xa8 is answered with a constant that the games check
	//    and that differs from one game to another: 0x88 for sglc, sscs, smwc and
	//    cjdlz, 0x66 for hgly, tbss and sjms, either for sscs0118. Getting it wrong
	//    costs nothing at first. tbss and sjms count the failures during play and
	//    after ten of them write 1 into EEPROM word 0 and stop with error 0x0e for good
	//    (0x1d55e, 0x31104); hgly checks once the counter at 0x104042 is past 0x8707,
	//    then writes a random number into EEPROM word 0x1b and stops (0x4a34). That
	//    is probably why the hardware notes say hgly is fully playable without the
	//    chip.
	// sc2in1, sscs and sscs0118 also speak a second protocol over this port, frames
	// of ASCII hex digits that start with 0x01 and end with 0x0d (sc2in1 0x49c44 -
	// 0x49e26), which may be the link.
	if (m_prot_latch_command == 0x82 && data == 0x6300)
	{
		m_prot_latch_command = 0;
	}
	else if (m_prot_latch_command == 0xa8 && data == 0x0100)
	{
		m_prot_latch = m_handshake_answer << 8;
		m_prot_latch_command = 0;
	}
	else
	{
		// Everything else gets the byte echoed back, which is what the presence checks
		// want but almost certainly not what the real chip answers to a command the
		// library does not have. Report those: a game that carries on with an echo
		// where it wanted data is the most likely way for this driver to go quietly
		// wrong.
		//
		// Only the byte in the command position counts, the third write of a frame,
		// or the payload and the 0xff00 that ends it get reported as well. A frame
		// opens on 0x0100 and runs to 0xff00, and since 0x0100 also turns up inside a
		// frame as ordinary data it only opens one while none is in progress.
		// The library commands listed above are left out: for those the games only
		// want the echo back.
		if (m_prot_frame == 2)
		{
			switch (data >> 8)
			{
				case 0x80: case 0x82: case 0x84: case 0xa0: case 0xa7: case 0xa8:
					break;
				default:
					LOGCUSTOMS("%s: unknown handshake command %02X, answering with an echo\n", machine().describe_context(), data >> 8);
					break;
			}
		}

		if (m_prot_frame == 0)
			m_prot_frame = (data == 0x0100) ? 1 : 0;
		else if (data == 0xff00)
			m_prot_frame = 0;
		else if (m_prot_frame < 0x7f)
			m_prot_frame++;

		m_prot_latch = data;

		if ((data >> 8) == 0x82 || (data >> 8) == 0xa8)
			m_prot_latch_command = data >> 8;
	}
}

// Master side of the multidrop serial bus the AT89C51 hangs off. The games write a
// byte here and read the answer back from the port below; bit 7 is the ninth bit of
// the serial frame, which marks a node address rather than data, so an acknowledge
// comes back as 0x80 | node address (rbspm checks exactly that at 0x75e).
//
// Only the transmit half is modelled. The line is driven into the RXD pin of the MCU
// from mcu_port3_r() below, computed from the time elapsed since the byte was sent.
// What sits between the 68000 and the line on the real board is unknown.

void gms_mcu_state::mcu_serial_send(uint8_t data)
{
	LOGMCU("%s: serial send %02X (%s %02X)\n", machine().describe_context(), data, BIT(data, 7) ? "address" : "data", data & 0x7f);

	machine().scheduler().synchronize(timer_expired_delegate(FUNC(gms_mcu_state::mcu_tx_sync), this), data);
}

TIMER_CALLBACK_MEMBER(gms_mcu_state::mcu_tx_sync)
{
	const uint8_t data = param;

	// start bit, eight data bits, the ninth bit taken from bit 7, then the stop bit
	m_mcu_tx_frame = 0x400 | (((BIT(data, 7) ? 0x100 : 0) | (data & 0x7f)) << 1);
	m_mcu_tx_time = machine().time();

	// The byte goes into the latch the MCU picks up with MOVX. The value the 68000
	// reads back is deliberately left alone: rbmk (0xb8c) polls the port until it
	// sees the same byte again, and it is the MCU writing it back that gets it there,
	// which is what paces the transfer.
	m_mcu_latch = data;
}

TIMER_CALLBACK_MEMBER(gms_mcu_state::mcu_rx_sync)
{
	m_mcu_rx_data = param;
}

// On the 0x?18080 / 0x?20080 pair the byte sits in the high half of the word, as the
// handshake code of super555 (0x46f1c) and sscs (0x1eab6) shows. 0x55 is what the bus
// reads as when idle, and the games wait for it before starting a transfer.
uint16_t gms_mcu_state::mcu_serial_r()
{
	return m_mcu_rx_data << 8;
}

void gms_mcu_state::mcu_serial_w(uint16_t data)
{
	mcu_serial_send(data >> 8);
}

// rbspm instead has a single read/write port at 0x800000 and keeps the byte in the low
// half (write at 0x52c, read at 0x586)
uint16_t gms_mcu_state::mcu_serial_lo_r()
{
	return m_mcu_rx_data;
}

// The MCU of this set is not dumped, so it is disabled and nothing ever answers on
// the bus. Random numbers are enough to let the boot checks through; with 0x55 or any
// fixed value the game hangs waiting for a reply that never comes.
uint16_t gms_mcu_state::ssanguoj_mcu_r()
{
	return machine().rand();
}

void gms_mcu_state::mcu_serial_lo_w(uint16_t data)
{
	mcu_serial_send(data & 0xff);
}


uint8_t gms_mcu_state::mcu_data_r(offs_t offset)
{
	if (m_mux_data & 8)
	{
		return m_ym3812->read(offset & 1);
	}
	else if (m_mux_data & 4)
	{
		// P3.2 low, so the MCU is not driving the serial line and is reading the byte
		// the 68000 left for it. The enumeration frame arrives here rather than over the
		// UART: the packet reader at 0x708 fetches its bytes with MOVX (0x6fc).
		return m_mcu_latch;
	}
	else if (!machine().side_effects_disabled())
		logerror("%s: unknown MCU mux data read, mux = %02X\n", machine().describe_context(), m_mux_data);

	return 0xff;
}

void gms_mcu_state::mcu_data_w(offs_t offset, uint8_t data)
{
	if (m_mux_data & 8)
	{
		LOGMCU("%s: FM %s <- %02X\n", machine().describe_context(), BIT(offset, 0) ? "data" : "address", data);

		m_ym3812->write(offset & 1, data);
	}
	else if (m_mux_data & 4)
	{
		// writing the byte back is how the MCU acknowledges it, which is what the 68000
		// polls for (rbmk 0xb92)
		machine().scheduler().synchronize(timer_expired_delegate(FUNC(gms_mcu_state::mcu_rx_sync), this), data);
	}
	else
	{
		logerror("%s: unknown MCU mux data write, mux = %02X\n", machine().describe_context(), m_mux_data);
	}
}

// Port 2 supplies the high address byte of a MOVX @Ri and never changes; bit 0 of
// port 1 is the bank line of the ROM on the external bus. Both are reported on change
// only.

void gms_mcu_state::mcu_port1_w(uint8_t data)
{
	if (data != m_mcu_port1)
	{
		LOGMCU("%s: MCU port 1 <- %02X (bits %02X changed)\n", machine().describe_context(), data, data ^ m_mcu_port1);
		m_mcu_port1 = data;
	}

	// Bit 0 is the top address line of the ROM on the external bus. The table at the
	// start of that ROM holds 24 bit pointers, fetched three bytes at a time by the
	// routine at 0x8c4, and this is where bit 16 of one comes out: entry 8 onwards
	// points into the second half, which is where the sound engine picks up from.
	m_mcu_datarom->set_entry(BIT(data, 0));
}

void gms_mcu_state::mcu_port2_w(uint8_t data)
{
	if (data != m_mcu_port2)
	{
		LOGMCU("%s: MCU port 2 <- %02X (bits %02X changed)\n", machine().describe_context(), data, data ^ m_mcu_port2);
		m_mcu_port2 = data;
	}
}

uint8_t gms_mcu_state::mcu_port3_r()
{
	int rxd = 1; // idle

	if (m_mcu_tx_time != attotime::never)
	{
		// serial mode 2 with SMOD set: one bit lasts 32 clocks of the MCU
		const uint64_t bit = (machine().time() - m_mcu_tx_time).as_ticks(m_mcu->clock() / 32);

		if (bit < 11)
			rxd = BIT(m_mcu_tx_frame, bit);
	}

	return 0xfe | rxd; // RXD is P3.0
}

void gms_mcu_state::mcu_port3_w(uint8_t data)
{
	// The AT89C51 is a node on a 9 bit multidrop serial bus. P3.1 is TXD and P3.2
	// is the transmit enable, raised around every reply (see the reply routines at
	// 0x270, 0x277 and 0x282 of the rbspm firmware, which all do SETB P3.2 ... CLR
	// P3.2). The bus is not modelled yet; this only reports the activity so that the
	// bit rate, and from it the real MCU clock, can be measured.
	if (BIT(data ^ m_mcu_port3, 1))
	{
		const attotime now = machine().time();
		LOGMCUSERIAL("%s: MCU TXD -> %d, %.3f us since the previous edge\n", machine().describe_context(), BIT(data, 1), (now - m_mcu_txd_time).as_double() * 1000000.0);
		m_mcu_txd_time = now;
	}

	if (BIT(data ^ m_mcu_port3, 2))
		LOGMCUSERIAL("%s: MCU transmit enable -> %d\n", machine().describe_context(), BIT(data, 2));

	m_mcu_port3 = data;

	// The same bits pick what the external data space at 0xff00 reaches: bit 3 low
	// selects the FM chip, bit 2 low the latch shared with the 68000, which is
	// consistent with bit 2 also being the transmit enable, since the latch is only
	// read while the MCU is not driving the serial line.
	m_mux_data = ~data;
}

void gms_mcu_state::mcu_data(address_map &map)
{
	// The external bus of the MCU also carries a ROM: the sound engine in the timer 0
	// interrupt walks it with MOVX A,@DPTR and dispatches on the values it finds
	// (rbspm firmware 0x164 onwards). It is twice the size of the address space and
	// bit 0 of port 1 is its top address line, see mcu_port1_w().
	map(0x00000, 0x0feff).bankr(m_mcu_datarom);
	map(0x0ff00, 0x0ffff).rw(FUNC(gms_mcu_state::mcu_data_r), FUNC(gms_mcu_state::mcu_data_w));
}


// The PIC16F84 of rbspm is another node on the same bus: it is the only chip in the
// family whose firmware contains the 0x55 the game waits for at 0x664 (MOVLW #55h at
// word 0x119). PORTB is switched between all outputs and all inputs by the routines at
// 0x300 and 0x308, so it is the byte wide data path, and PORTA.2 is polled at reset
// (0x010) as a handshake line. Nothing is wired up yet; these only report the traffic.

uint8_t gms_mcu_state::pic_porta_r()
{
	// leaving bit 2 high lets the reset poll at 0x010 fall through
	return 0xff;
}

void gms_mcu_state::pic_porta_w(uint8_t data)
{
	LOGMCU("%s: PIC port A <- %02X\n", machine().describe_context(), data);
}

uint8_t gms_mcu_state::pic_portb_r()
{
	// deliberately quiet: the core samples the input ports every instruction, so
	// logging reads here buries everything else
	return 0xff;
}

void gms_mcu_state::pic_portb_w(uint8_t data)
{
	LOGMCU("%s: PIC port B <- %02X\n", machine().describe_context(), data);
}


void gms_mcu_state::rbmk_mem(address_map &map)
{
	map(0x000000, 0x07ffff).rom().nopw();
	map(0x100000, 0x10ffff).ram();
	map(0x200000, 0x200001).w(FUNC(gms_mcu_state::reels_toggle_w));
	map(0x500000, 0x50ffff).ram();
	map(0x900000, 0x900fff).ram().w(m_palette, FUNC(palette_device::write16)).share("palette");
	map(0x940000, 0x9403ff).ram().w(FUNC(gms_mcu_state::reelram_w<0>)).share(m_reelram[0]);
	map(0x940400, 0x9407ff).ram().w(FUNC(gms_mcu_state::reelram_w<1>)).share(m_reelram[1]);
	map(0x940800, 0x940bff).ram().w(FUNC(gms_mcu_state::reelram_w<2>)).share(m_reelram[2]);
	map(0x940c00, 0x940fff).ram().w(FUNC(gms_mcu_state::reelram_w<3>)).share(m_reelram[3]);
	map(0x980000, 0x983fff).ram(); // 0x2048  words ???, byte access
	map(0x980180, 0x9801ff).ram().share(m_scrolly[2]);
	map(0x980280, 0x9802ff).ram().share(m_scrolly[1]);
	map(0x980300, 0x98037f).ram().share(m_scrolly[0]);
	map(0x980380, 0x9803ff).ram().share(m_scrolly[3]);
	map(0x9c0000, 0x9c0fff).ram().w(FUNC(gms_mcu_state::vram_w<0>)).share(m_vidram[0]);
	map(0xb00000, 0xb00001).w(FUNC(gms_mcu_state::eeprom_w));
	map(0xc00000, 0xc00001).rw(FUNC(gms_mcu_state::dipsw_matrix_r), FUNC(gms_mcu_state::input_matrix_w));
	map(0xc08000, 0xc08001).portr("IN1").w(FUNC(gms_mcu_state::tilebank_w));
	map(0xc10000, 0xc10001).portr("IN2");
	map(0xc18080, 0xc18081).r(FUNC(gms_mcu_state::mcu_serial_r));
	map(0xc20000, 0xc20000).r(m_oki, FUNC(okim6295_device::read));
	map(0xc20080, 0xc20081).w(FUNC(gms_mcu_state::mcu_serial_w));
	map(0xc28000, 0xc28000).w(m_oki, FUNC(okim6295_device::write));
}

void gms_mcu_state::rbspm_mem(address_map &map)
{
	map(0x000000, 0x07ffff).rom();
	map(0x200000, 0x200001).w(FUNC(gms_mcu_state::reels_toggle_w));
	map(0x300000, 0x300001).rw(FUNC(gms_mcu_state::dipsw_matrix_r), FUNC(gms_mcu_state::input_matrix_w));
	map(0x308000, 0x308001).portr("IN1").w(FUNC(gms_mcu_state::tilebank_w)); // ok
	map(0x310000, 0x310001).portr("IN2");
	map(0x318080, 0x318081).r(FUNC(gms_mcu_state::mcu_serial_r));
	map(0x320080, 0x320081).w(FUNC(gms_mcu_state::mcu_serial_w));
	// second way into the same latch, used by the routines at 0x4e4 and 0x53e with
	// the byte in the low half of the word instead of the high one
	map(0x800000, 0x800001).rw(FUNC(gms_mcu_state::mcu_serial_lo_r), FUNC(gms_mcu_state::mcu_serial_lo_w));
	map(0x320000, 0x320000).r(m_oki, FUNC(okim6295_device::read));
	map(0x328000, 0x328000).w(m_oki, FUNC(okim6295_device::write));
	map(0x340002, 0x340003).nopw();
	map(0x500000, 0x50ffff).ram();
	map(0x900000, 0x900fff).ram().w(m_palette, FUNC(palette_device::write16)).share("palette");
	map(0x940000, 0x9403ff).ram().w(FUNC(gms_mcu_state::reelram_w<0>)).share(m_reelram[0]);
	map(0x940400, 0x9407ff).ram().w(FUNC(gms_mcu_state::reelram_w<1>)).share(m_reelram[1]);
	map(0x940800, 0x940bff).ram().w(FUNC(gms_mcu_state::reelram_w<2>)).share(m_reelram[2]);
	map(0x940c00, 0x940fff).ram().w(FUNC(gms_mcu_state::reelram_w<3>)).share(m_reelram[3]);
	map(0x980000, 0x983fff).ram(); // 0x2048  words ???, byte access, u25 and u26 according to test mode
	map(0x980180, 0x9801ff).ram().share(m_scrolly[2]);
	map(0x980280, 0x9802ff).ram().share(m_scrolly[1]);
	map(0x980300, 0x98037f).ram().share(m_scrolly[0]);
	map(0x980380, 0x9803ff).ram().share(m_scrolly[3]);
	map(0x9c0000, 0x9c0fff).ram().w(FUNC(gms_mcu_state::vram_w<0>)).share(m_vidram[0]);
}

void gms_mcu_state::ssanguoj_mem(address_map &map)
{
	map(0x000000, 0x07ffff).rom().nopw();
	map(0x100000, 0x10ffff).ram();
	map(0x200000, 0x200001).w(FUNC(gms_mcu_state::reels_toggle_w));
	map(0x800000, 0x80ffff).ram();
	map(0x900000, 0x900fff).ram().w(m_palette, FUNC(palette_device::write16)).share("palette");
	map(0x940000, 0x9403ff).ram().w(FUNC(gms_mcu_state::reelram_w<0>)).share(m_reelram[0]);
	map(0x940400, 0x9407ff).ram().w(FUNC(gms_mcu_state::reelram_w<1>)).share(m_reelram[1]);
	map(0x940800, 0x940bff).ram().w(FUNC(gms_mcu_state::reelram_w<2>)).share(m_reelram[2]);
	map(0x940c00, 0x940fff).ram().w(FUNC(gms_mcu_state::reelram_w<3>)).share(m_reelram[3]);
	map(0x980000, 0x983fff).ram(); // 0x2048  words ???, byte access, u25 and u26 according to test mode
	map(0x980180, 0x9801ff).ram().share(m_scrolly[2]);
	map(0x980280, 0x9802ff).ram().share(m_scrolly[1]);
	map(0x980300, 0x98037f).ram().share(m_scrolly[0]);
	map(0x980380, 0x9803ff).ram().share(m_scrolly[3]);
	map(0x9c0000, 0x9c0fff).ram().w(FUNC(gms_mcu_state::vram_w<0>)).share(m_vidram[0]);
	map(0xa00000, 0xa00001).rw(FUNC(gms_mcu_state::dipsw_matrix_r), FUNC(gms_mcu_state::input_matrix_w));
	map(0xa08000, 0xa08001).portr("IN1").w(FUNC(gms_mcu_state::tilebank_w));
	map(0xa10000, 0xa10001).portr("IN2");
	map(0xa18080, 0xa18081).r(FUNC(gms_mcu_state::ssanguoj_mcu_r)); // TODO: correct MCU handler, when dumped
	map(0xa20000, 0xa20000).r(m_oki, FUNC(okim6295_device::read));
	map(0xa20080, 0xa20081).nopw(); // TODO: correct MCU handler, when dumped
	map(0xa28000, 0xa28000).w(m_oki, FUNC(okim6295_device::write));
	map(0xe00000, 0xe00001).w(FUNC(gms_mcu_state::eeprom_w));
}

void gms_prot_customs_state::super555_mem(address_map &map)
{
	map(0x000000, 0x07ffff).rom();
	map(0x100000, 0x10ffff).ram().share("nvram"); // battery-backed
	map(0x300000, 0x300001).w(FUNC(gms_prot_customs_state::reels_toggle_w));
	map(0x600000, 0x600001).rw(FUNC(gms_prot_customs_state::dipsw_matrix_r), FUNC(gms_prot_customs_state::input_matrix_w));
	map(0x608000, 0x608001).portr("IN1").w(FUNC(gms_prot_customs_state::tilebank_w)); // ok
	map(0x610000, 0x610001).portr("IN2");
	map(0x618080, 0x618081).r(FUNC(gms_prot_customs_state::prot_handshake_r));
	map(0x620000, 0x620000).r(m_oki, FUNC(okim6295_device::read)); // Oki controlled through a GAL at 18C
	map(0x620080, 0x620081).w(FUNC(gms_prot_customs_state::prot_handshake_w));
	map(0x628000, 0x628000).w(m_oki, FUNC(okim6295_device::write));
	map(0x638000, 0x638001).w(FUNC(gms_prot_customs_state::lamps_w));
	map(0x900000, 0x900fff).ram().w(m_palette, FUNC(palette_device::write16)).share("palette");
	map(0x940000, 0x9403ff).ram().w(FUNC(gms_prot_customs_state::reelram_w<0>)).share(m_reelram[0]);
	map(0x940400, 0x9407ff).ram().w(FUNC(gms_prot_customs_state::reelram_w<1>)).share(m_reelram[1]);
	map(0x940800, 0x940bff).ram().w(FUNC(gms_prot_customs_state::reelram_w<2>)).share(m_reelram[2]);
	map(0x940c00, 0x940fff).ram().w(FUNC(gms_prot_customs_state::reelram_w<3>)).share(m_reelram[3]);
	map(0x980000, 0x983fff).ram(); // 0x2048  words ???, byte access, u25 and u26 according to test mode
	map(0x980180, 0x9801ff).ram().share(m_scrolly[2]);
	map(0x980280, 0x9802ff).ram().share(m_scrolly[1]);
	map(0x980300, 0x98037f).ram().share(m_scrolly[0]);
	map(0x980380, 0x9803ff).ram().share(m_scrolly[3]);
	map(0x9c0000, 0x9c0fff).ram().w(FUNC(gms_prot_customs_state::vram_w<0>)).share(m_vidram[0]);
	map(0xf00000, 0xf00001).rw(m_alu, FUNC(gms_alu_device::read), FUNC(gms_alu_device::write));
}

void gms_3layers_state::magslot_mem(address_map &map)
{
	super555_mem(map);

	map(0x9e0000, 0x9e0fff).ram().w(FUNC(gms_3layers_state::vram_w<1>)).share(m_vidram[1]);
}

// TODO: everything. All ranges need to be verified. It also writes at various addresses in the 0x800000-0x860000 range.
void gms_prot_customs_state::smatch03_mem(address_map &map)
{
	map(0x000000, 0x07ffff).rom();
	map(0x700000, 0x70ffff).ram().share("nvram"); // ok

	map(0x300000, 0x300001).w(FUNC(gms_prot_customs_state::reels_toggle_w));
	map(0x600000, 0x600001).rw(FUNC(gms_prot_customs_state::dipsw_matrix_r), FUNC(gms_prot_customs_state::input_matrix_w));
	map(0x608000, 0x608001).portr("IN1").w(FUNC(gms_prot_customs_state::tilebank_w)); // ok
	map(0x610000, 0x610001).portr("IN2");
	// this board never touches 0x618080 / 0x620080: the program has no reference to
	// either, even though it drives the multiplexer at 0xf00000 like the others
	map(0x620000, 0x620000).r(m_oki, FUNC(okim6295_device::read)); // Oki controlled through a GAL at 18C
	map(0x628000, 0x628000).w(m_oki, FUNC(okim6295_device::write));
	map(0x638000, 0x638001).w(FUNC(gms_prot_customs_state::lamps_w));
	map(0x900000, 0x900fff).ram().w(m_palette, FUNC(palette_device::write16)).share("palette");
	map(0x940000, 0x9403ff).ram().w(FUNC(gms_prot_customs_state::reelram_w<0>)).share(m_reelram[0]);
	map(0x940400, 0x9407ff).ram().w(FUNC(gms_prot_customs_state::reelram_w<1>)).share(m_reelram[1]);
	map(0x940800, 0x940bff).ram().w(FUNC(gms_prot_customs_state::reelram_w<2>)).share(m_reelram[2]);
	map(0x940c00, 0x940fff).ram().w(FUNC(gms_prot_customs_state::reelram_w<3>)).share(m_reelram[3]);
	map(0x980000, 0x983fff).ram(); // 0x2048  words ???, byte access, u25 and u26 according to test mode
	map(0x980180, 0x9801ff).ram().share(m_scrolly[2]);
	map(0x980280, 0x9802ff).ram().share(m_scrolly[1]);
	map(0x980300, 0x98037f).ram().share(m_scrolly[0]);
	map(0x980380, 0x9803ff).ram().share(m_scrolly[3]);
	map(0x9c0000, 0x9c0fff).ram().w(FUNC(gms_prot_customs_state::vram_w<0>)).share(m_vidram[0]);
	map(0xf00000, 0xf00001).rw(m_alu, FUNC(gms_alu_device::read), FUNC(gms_alu_device::write));
}


#define GMS_MAHJONG_KEYBOARD(dsw_port, dsw_bit, dsw_on) \
		PORT_START("COUNTERS") \
		PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) /* key-out */ \
		PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) /* coin in */ \
		PORT_BIT( 0x0100, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) /* coin out */ \
		PORT_BIT( 0x0200, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w)) \
		PORT_BIT( 0x0800, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) /* key-in */ \
		PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) /* key-in */ \
		PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) /* coin in */ \
		PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w)) \
		PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) /* key-out */ \
		PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) /* coin out */ \
		PORT_START("IN1") \
		PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_MEMORY_RESET )       PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_SERVICE )                                                                  PORT_NAME(DEF_STR(Test)) \
		PORT_BIT( 0x00fc, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_COIN1 )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )       PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )      PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0xf800, IP_ACTIVE_HIGH, IPT_CUSTOM )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_CUSTOM_MEMBER(FUNC(gms_base_state::keyboard_r<0>)) \
		PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )              PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_START("IN2") \
		PORT_BIT( 0x0003, IP_ACTIVE_HIGH, IPT_CUSTOM )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_CUSTOM_MEMBER(FUNC(gms_base_state::keyboard_r<5>)) \
		PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )        PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_CUSTOM )             PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on)  PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r)) \
		PORT_BIT( 0x1ff0, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )        PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )       PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )       PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )      PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0600, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )      PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )             PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)  PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r)) \
		PORT_START("KEY0") \
		PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_START1 )               PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_MAHJONG_KAN )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_MAHJONG_M )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_MAHJONG_I )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_E )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_A )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )               PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_START("KEY1") \
		PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_MAHJONG_BET )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_MAHJONG_REACH )        PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_MAHJONG_N )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_MAHJONG_J )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_F )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_B )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )               PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_START("KEY2") \
		PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_MAHJONG_RON )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_MAHJONG_CHI )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_MAHJONG_K )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_G )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_C )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )               PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_START("KEY3") \
		PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_MAHJONG_PON )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_MAHJONG_L )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_H )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_D )            PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )               PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_START("KEY4") \
		PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )        PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) /* newer games show this as both Flip Flop and Payout in input test */ \
		PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_MAHJONG_BIG )          PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_MAHJONG_SCORE )        PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )              PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_MAHJONG_DOUBLE_UP )    PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_MAHJONG_SMALL )        PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_MAHJONG_LAST_CHANCE )  PORT_CONDITION(dsw_port, dsw_bit, EQUALS,    dsw_on) \
		PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )               PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)

#define GMS_MAHJONG_COMMON(dsw_port, dsw_bit, dsw_on) \
		GMS_MAHJONG_KEYBOARD(dsw_port, dsw_bit, dsw_on) \
		PORT_MODIFY("IN1") \
		PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )             PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )        PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )      PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT )      PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT )     PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_BUTTON3 )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_BUTTON2 )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_BUTTON1 )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on) \
		PORT_MODIFY("IN2") \
		PORT_BIT( 0x00f8, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION(dsw_port, dsw_bit, NOTEQUALS, dsw_on)

#define GMS_MAHJONG_COINAGE(tag, loc) \
		PORT_DIPNAME( 0x0007, 0x0000, DEF_STR(Coinage) )              PORT_DIPLOCATION(loc ":1,2,3")  /* 投幣比例 */ \
		PORT_DIPSETTING(      0x0000, DEF_STR(1C_1C) ) \
		PORT_DIPSETTING(      0x0001, DEF_STR(1C_2C) ) \
		PORT_DIPSETTING(      0x0002, DEF_STR(1C_3C) ) \
		PORT_DIPSETTING(      0x0003, DEF_STR(1C_5C) ) \
		PORT_DIPSETTING(      0x0004, DEF_STR(1C_10C) ) \
		PORT_DIPSETTING(      0x0005, DEF_STR(1C_20C) ) \
		PORT_DIPSETTING(      0x0006, DEF_STR(1C_50C) ) \
		PORT_DIPSETTING(      0x0007, DEF_STR(1C_100C) ) \
		PORT_DIPNAME( 0x0018, 0x0000, "Key-In Rate" )                 PORT_DIPLOCATION(loc ":4,5")    /* 投幣×開分倍率 */ \
		PORT_DIPSETTING(      0x0018, "5" )      PORT_CONDITION(tag, 0x0007, EQUALS, 0x0000) \
		PORT_DIPSETTING(      0x0000, "10" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0000) \
		PORT_DIPSETTING(      0x0008, "20" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0000) \
		PORT_DIPSETTING(      0x0010, "50" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0000) \
		PORT_DIPSETTING(      0x0018, "10" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0001) \
		PORT_DIPSETTING(      0x0000, "20" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0001) \
		PORT_DIPSETTING(      0x0008, "40" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0001) \
		PORT_DIPSETTING(      0x0010, "100" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0001) \
		PORT_DIPSETTING(      0x0018, "15" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0002) \
		PORT_DIPSETTING(      0x0000, "30" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0002) \
		PORT_DIPSETTING(      0x0008, "60" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0002) \
		PORT_DIPSETTING(      0x0010, "150" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0002) \
		PORT_DIPSETTING(      0x0018, "25" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0003) \
		PORT_DIPSETTING(      0x0000, "50" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0003) \
		PORT_DIPSETTING(      0x0008, "100" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0003) \
		PORT_DIPSETTING(      0x0010, "250" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0003) \
		PORT_DIPSETTING(      0x0018, "50" )     PORT_CONDITION(tag, 0x0007, EQUALS, 0x0004) \
		PORT_DIPSETTING(      0x0000, "100" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0004) \
		PORT_DIPSETTING(      0x0008, "200" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0004) \
		PORT_DIPSETTING(      0x0010, "500" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0004) \
		PORT_DIPSETTING(      0x0018, "100" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0005) \
		PORT_DIPSETTING(      0x0000, "200" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0005) \
		PORT_DIPSETTING(      0x0008, "400" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0005) \
		PORT_DIPSETTING(      0x0010, "1000" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0005) \
		PORT_DIPSETTING(      0x0018, "250" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0006) \
		PORT_DIPSETTING(      0x0000, "500" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0006) \
		PORT_DIPSETTING(      0x0008, "1000" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0006) \
		PORT_DIPSETTING(      0x0010, "2500" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0006) \
		PORT_DIPSETTING(      0x0018, "500" )    PORT_CONDITION(tag, 0x0007, EQUALS, 0x0007) \
		PORT_DIPSETTING(      0x0000, "1000" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0007) \
		PORT_DIPSETTING(      0x0008, "2000" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0007) \
		PORT_DIPSETTING(      0x0010, "5000" )   PORT_CONDITION(tag, 0x0007, EQUALS, 0x0007)


static INPUT_PORTS_START( rbmk )
	GMS_MAHJONG_COMMON("DSW2", 0x0080, 0x0000)

	PORT_MODIFY("IN1")   // 16bit
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)

	PORT_MODIFY("IN2")   // 16bit
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	// Only 4 DIP banks are actually populated on PCBs (2 empty spaces), but test mode reads all 6.
	// DIPs based on manuals for both rbmk and rbspm
	PORT_START("DSW1")   // 16bit, in test mode first 8 are recognized as dsw1, second 8 as dsw4.
	PORT_DIPNAME( 0x0007, 0x0000, "Pay Out Rate" ) PORT_DIPLOCATION("DSW1:1,2,3")
	PORT_DIPSETTING(      0x0000, "70%" )
	PORT_DIPSETTING(      0x0001, "75%" )
	PORT_DIPSETTING(      0x0002, "80%" )
	PORT_DIPSETTING(      0x0003, "82%" )
	PORT_DIPSETTING(      0x0004, "85%" )
	PORT_DIPSETTING(      0x0005, "88%" )
	PORT_DIPSETTING(      0x0006, "90%" )
	PORT_DIPSETTING(      0x0007, "95%" )
	PORT_DIPNAME( 0x0008, 0x0000, "Yakupai Rate" ) PORT_DIPLOCATION("DSW1:4")
	PORT_DIPSETTING(      0x0000, DEF_STR( Normal ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( High ) )
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Difficulty ) ) PORT_DIPLOCATION("DSW1:5") // computer level
	PORT_DIPSETTING(      0x0010, DEF_STR( Normal ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( High ) )
	PORT_DIPNAME( 0x0020, 0x0000, "Double Up Game" ) PORT_DIPLOCATION("DSW1:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x00c0, 0x0000, "Double Up Rate" ) PORT_DIPLOCATION("DSW1:7,8")
	PORT_DIPSETTING(      0x0000, "80%" )
	PORT_DIPSETTING(      0x0040, "85%" )
	PORT_DIPSETTING(      0x0080, "90%" )
	PORT_DIPSETTING(      0x00c0, "95%" )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("DSW4:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0e00, 0x0000, "Break Max" ) PORT_DIPLOCATION("DSW4:2,3,4")
	PORT_DIPSETTING(      0x0000, "1000" )
	PORT_DIPSETTING(      0x0200, "2000" )
	PORT_DIPSETTING(      0x0400, "3000" )
	PORT_DIPSETTING(      0x0600, "5000" )
	PORT_DIPSETTING(      0x0800, "10000" )
	PORT_DIPSETTING(      0x0a00, "20000" )
	PORT_DIPSETTING(      0x0c00, "30000" )
	PORT_DIPSETTING(      0x0e00, "50000" )
	PORT_DIPNAME( 0x3000, 0x0000, "Credits Max" ) PORT_DIPLOCATION("DSW4:5,6")
	PORT_DIPSETTING(      0x0000, "500" )
	PORT_DIPSETTING(      0x1000, "1000" )
	PORT_DIPSETTING(      0x2000, "2000" )
	PORT_DIPSETTING(      0x3000, "5000" )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Version ) ) PORT_DIPLOCATION("DSW4:7") // this affects the version shown on title screen, however the dip sheet says "Yakuman Times" (on more often, off less)
	PORT_DIPSETTING(      0x4000, "8.8" )
	PORT_DIPSETTING(      0x0000, "8.8-" )
	PORT_DIPNAME( 0x8000, 0x0000, "Hide Gambling" ) PORT_DIPLOCATION("DSW4:8")
	PORT_DIPSETTING(      0x8000, "Mahjong" )
	PORT_DIPSETTING(      0x0000, "Chess" )

	PORT_START("DSW2")   // 16bit, in test mode first 8 are recognized as dsw2, second 8 as dsw5
	GMS_MAHJONG_COINAGE("DSW2", "DSW2")
	PORT_DIPNAME( 0x0020, 0x0000, "Show Tiles after Reach" ) PORT_DIPLOCATION("DSW2:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, "Pay Out Type" ) PORT_DIPLOCATION("DSW2:7")
	PORT_DIPSETTING(      0x0040, "Credits" )
	PORT_DIPSETTING(      0x0000, "Coins" )
	PORT_DIPNAME( 0x0080, 0x0080, "Controls" ) PORT_DIPLOCATION("DSW2:8")
	PORT_DIPSETTING(      0x0000, "Mahjong" )
	PORT_DIPSETTING(      0x0080, DEF_STR( Joystick ) )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0200, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:2")
	PORT_DIPSETTING(      0x0200, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0400, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:3")
	PORT_DIPSETTING(      0x0400, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0800, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:4")
	PORT_DIPSETTING(      0x0800, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x1000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:5")
	PORT_DIPSETTING(      0x1000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x2000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:6")
	PORT_DIPSETTING(      0x2000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:7")
	PORT_DIPSETTING(      0x4000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW5:8")
	PORT_DIPSETTING(      0x8000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW3")      // 16bit, in test mode first 8 are recognized as dsw3, second 8 as dsw6
	PORT_DIPNAME( 0x0003, 0x0000, "Min Bet" ) PORT_DIPLOCATION("DSW3:1,2")
	PORT_DIPSETTING(      0x0000, "1" )
	PORT_DIPSETTING(      0x0001, "2" )
	PORT_DIPSETTING(      0x0002, "5" )
	PORT_DIPSETTING(      0x0003, "10" )
	PORT_DIPNAME( 0x000c, 0x0000, "Max Bet" ) PORT_DIPLOCATION("DSW3:3,4")
	PORT_DIPSETTING(      0x0000, "10" )
	PORT_DIPSETTING(      0x0004, "20" )
	PORT_DIPSETTING(      0x0008, "30" )
	PORT_DIPSETTING(      0x000c, "50" )
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:5") // not listed in the dip sheet
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0060, 0x0000, "Insert Coin Continue" ) PORT_DIPLOCATION("DSW3:6,7")
	PORT_DIPSETTING(      0x0000, "30 Seconds" )
	PORT_DIPSETTING(      0x0020, "60 Seconds" )
	PORT_DIPSETTING(      0x0040, "90 Seconds" )
	PORT_DIPSETTING(      0x0060, "Unlimited" )
	PORT_DIPNAME( 0x0080, 0x0000, "Tiles Sound" ) PORT_DIPLOCATION("DSW3:8")
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0200, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:2")
	PORT_DIPSETTING(      0x0200, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0400, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:3")
	PORT_DIPSETTING(      0x0400, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0800, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:4")
	PORT_DIPSETTING(      0x0800, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x1000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:5")
	PORT_DIPSETTING(      0x1000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x2000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:6")
	PORT_DIPSETTING(      0x2000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:7")
	PORT_DIPSETTING(      0x4000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR( Unused ) ) PORT_DIPLOCATION("DSW6:8")
	PORT_DIPSETTING(      0x8000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
INPUT_PORTS_END


static INPUT_PORTS_START( rbspm )
	PORT_INCLUDE( rbmk )

	PORT_MODIFY("DSW1")
	PORT_DIPNAME( 0x4000, 0x4000, DEF_STR( Version ) ) PORT_DIPLOCATION("DSW4:7")
	PORT_DIPSETTING(      0x4000, "4.1" )
	PORT_DIPSETTING(      0x0000, "4.2" )
INPUT_PORTS_END


static INPUT_PORTS_START( ssanguoj )
	GMS_MAHJONG_COMMON("DSW1", 0x0080, 0x0000)

	PORT_MODIFY("IN1")   // 16bit
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, NOTEQUALS, 0x0000)

	PORT_MODIFY("IN2")   // 16bit
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	// Only 4 DIP banks are actually populated on PCBs (2 empty spaces), but test mode reads all 6.
	// TODO: DIPs (apparently no settings display in game)
	PORT_START("DSW1")   // 16bit, in test mode first 8 are recognized as DSW1, second 8 as DSW4.
	GMS_MAHJONG_COINAGE("DSW1", "DSW1")
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW1:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW1:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0000, "Controls" )                    PORT_DIPLOCATION("DSW1:8")
	PORT_DIPSETTING(      0x0000, "Mahjong" )
	PORT_DIPSETTING(      0x0080, DEF_STR(Joystick) )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0200, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:2")
	PORT_DIPSETTING(      0x0200, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0400, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:3")
	PORT_DIPSETTING(      0x0400, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0800, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:4")
	PORT_DIPSETTING(      0x0800, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x1000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:5")
	PORT_DIPSETTING(      0x1000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x2000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:6")
	PORT_DIPSETTING(      0x2000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:7")
	PORT_DIPSETTING(      0x4000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW4:8")
	PORT_DIPSETTING(      0x8000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW2")   // 16bit, in test mode first 8 are recognized as DSW2, second 8 as DSW5
	PORT_DIPNAME( 0x0001, 0x0000, DEF_STR(Demo_Sounds) )          PORT_DIPLOCATION("DSW2:1")
	PORT_DIPSETTING(      0x0001, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0002, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW2:2")
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW2:3")
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW2:4")
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW2:5")
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW2:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR( Version ) ) PORT_DIPLOCATION("DSW2:7")
	PORT_DIPSETTING(      0x0040, "8.9" )
	PORT_DIPSETTING(      0x0000, "8.9-" )
	PORT_DIPNAME( 0x0080, 0x0000, "Score Display Mode" )          PORT_DIPLOCATION("DSW2:8")      // sets how points, credits, bets, etc. are displayed
	PORT_DIPSETTING(      0x0080, "Numbers" )                                                     // Arabic numerals
	PORT_DIPSETTING(      0x0000, "Circle Tiles" )                                                // tong mahjong tiles representing digits
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0200, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:2")
	PORT_DIPSETTING(      0x0200, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0400, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:3")
	PORT_DIPSETTING(      0x0400, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0800, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:4")
	PORT_DIPSETTING(      0x0800, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x1000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:5")
	PORT_DIPSETTING(      0x1000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x2000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:6")
	PORT_DIPSETTING(      0x2000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:7")
	PORT_DIPSETTING(      0x4000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW5:8")
	PORT_DIPSETTING(      0x8000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW3")      // 16bit, in test mode first 8 are recognized as DSW3, second 8 as DSW6
	PORT_DIPNAME( 0x0001, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:1")
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:2")
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:3")
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0000, "Odds Rate" )                   PORT_DIPLOCATION("DSW3:4")
	PORT_DIPSETTING(      0x0000, DEF_STR(Low) )                                                  // 1 1 1 1 10 10 / 10 10 10 10 10 10)
	PORT_DIPSETTING(      0x0008, DEF_STR(High) )                                                 // 2 2 3 3 20 60 / 20 30 30 40 40 40)
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:5")
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW3:8")
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:1")
	PORT_DIPSETTING(      0x0100, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0200, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:2")
	PORT_DIPSETTING(      0x0200, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0400, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:3")
	PORT_DIPSETTING(      0x0400, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0800, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:4")
	PORT_DIPSETTING(      0x0800, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x1000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:5")
	PORT_DIPSETTING(      0x1000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x2000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:6")
	PORT_DIPSETTING(      0x2000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x4000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:7")
	PORT_DIPSETTING(      0x4000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("DSW6:8")
	PORT_DIPSETTING(      0x8000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
INPUT_PORTS_END


static INPUT_PORTS_START( magslot )
	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // coin 2 in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin 1 in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // coin out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_SERVICE )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )        PORT_NAME("Start / Stop All Reels / Take Score")
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_SLOT_STOP_ALL ) PORT_NAME("Bet Max")                              // seems to be used to bet the allowed maximum
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_BUTTON1 )       PORT_NAME("Show Odds")
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                         // but recognized for password entering
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_SLOT_STOP5 )    PORT_NAME("Stop 5 / Bet on 9 Lines")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )    PORT_NAME("Stop 2 / Bet on 3 Lines")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )    PORT_NAME("Stop 3 / Bet on 5 Lines / Double Up")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )    PORT_NAME("Stop 1 / Bet on 1 Line")
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_SLOT_STOP4 )    PORT_NAME("Stop 4 / Bet on 7 Lines")
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                         // but recognized for password entering
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                         // but recognized for password entering
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                         // but recognized for password entering

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN ) // but recognized for password entering
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// 3 8-switch banks on PCB
	PORT_START("DSW1") // Game setup is password protected, needs reverse engineering of the password
	PORT_DIPNAME(         0x0001, 0x0000, "Game Password" )
	PORT_DIPSETTING(      0x0000, DEF_STR( Normal ) )
	PORT_DIPSETTING(      0x0001, "Power On" )
	PORT_DIPNAME( 0x0002, 0x0000, DEF_STR( Demo_Sounds ) )
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0001, 0x0001, "DSW2" )
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x0001, 0x0001, "DSW3" )
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
INPUT_PORTS_END


static INPUT_PORTS_START( super555 )
	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // note in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // credit in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // credit out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_SERVICE_NO_TOGGLE(0x02, IP_ACTIVE_LOW)
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )         PORT_NAME("Start / Take Score")
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )    PORT_NAME(u8"Hold 2 / Double Up × 1")
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_POKER_CANCEL )   PORT_NAME("Show Odds")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )    PORT_NAME(u8"Hold 1 / Double Up × 2 / Big")
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )    PORT_NAME(u8"Hold 3 / Double Up × ½ / Small")
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )    PORT_NAME("Hold 5 / Draw Again")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_BILL1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// There are 4 banks of 8 DIP switches on the PCB but only 3 are shown in test mode.
	// DIP switch settings as per test mode.
	PORT_START("DSW1")
	PORT_DIPNAME( 0x0003, 0x0000, "Main Game Payout Rate" )       PORT_DIPLOCATION("SW1:1,2")
	PORT_DIPSETTING(      0x0003, DEF_STR(Easy) )
	PORT_DIPSETTING(      0x0000, DEF_STR(Normal) )
	PORT_DIPSETTING(      0x0002, DEF_STR(Hard) )
	PORT_DIPSETTING(      0x0001, DEF_STR(Hardest) )
	PORT_DIPNAME( 0x0004, 0x0000, "Score Limit" )                 PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(      0x0000, "100,000" )
	PORT_DIPSETTING(      0x0004, "200,000" )
	PORT_DIPNAME( 0x0008, 0x0000, "Credit Limit" )                PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(      0x0000, "30,000" )
	PORT_DIPSETTING(      0x0008, "50,000" )
	PORT_DIPNAME( 0x0010, 0x0000, "Double Up Game" )              PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(      0x0010, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0020, 0x0000, "Double Up Game Payout Rate" )  PORT_DIPLOCATION("SW1:6") // only has effect if the above one is on.
	PORT_DIPSETTING(      0x0020, DEF_STR(Easy) )
	PORT_DIPSETTING(      0x0000, DEF_STR(Normal) )
	PORT_DIPNAME( 0x0040, 0x0000, "Auto Mode" )                   PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(      0x0040, "Good" )
	PORT_DIPSETTING(      0x0000, "Hits" )
	PORT_DIPNAME( 0x0080, 0x0000, "Five Bars" )                   PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPUNKNOWN_DIPLOC( 0x0100, 0x0000, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0200, 0x0000, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0400, 0x0000, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0800, 0x0000, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x1000, 0x0000, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x2000, 0x0000, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x4000, 0x0000, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x8000, 0x0000, "SW4:8" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0007, 0x0000, DEF_STR(Coinage) )              PORT_DIPLOCATION("SW2:1,2,3")
	PORT_DIPSETTING(      0x0001, DEF_STR(1C_5C) )
	PORT_DIPSETTING(      0x0002, DEF_STR(1C_10C) )
	PORT_DIPSETTING(      0x0003, DEF_STR(1C_20C) )
	PORT_DIPSETTING(      0x0004, "1 Coin/30 Credits" )
	PORT_DIPSETTING(      0x0000, DEF_STR(1C_50C) )
	PORT_DIPSETTING(      0x0005, DEF_STR(1C_100C) )
	PORT_DIPSETTING(      0x0006, "1 Coin/200 Credits" )
	PORT_DIPSETTING(      0x0007, "1 Coin/300 Credits" )
	PORT_DIPNAME( 0x0018, 0x0000, "Credits Per Note" )            PORT_DIPLOCATION("SW2:4,5")
	PORT_DIPSETTING(      0x0018, "10" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0000, "25" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0008, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0010, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0018, "20" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0000, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0008, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0010, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0018, "40" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0000, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0008, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0010, "400" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0018, "60" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0000, "150" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0008, "300" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0010, "600" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0018, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0000, "250" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0008, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0010, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0018, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0000, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0008, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0010, "2000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0018, "400" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0000, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0008, "2000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0010, "4000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0018, "600" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0000, "1500" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0008, "3000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0010, "6000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR(Demo_Sounds) )             PORT_DIPLOCATION("SW2:6")
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0040, 0x0000, "Counter Jumping" )                PORT_DIPLOCATION("SW2:7")
	PORT_DIPSETTING(      0x0040, "By Keyin Rate" )
	PORT_DIPSETTING(      0x0000, "By Coin Rate" )
	PORT_DIPNAME( 0x0080, 0x0000, "Gal Voice" )                      PORT_DIPLOCATION("SW2:8")      // announces winning hands
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x0003, 0x0000, "Minimum Bet" )                    PORT_DIPLOCATION("SW3:1,2")
	PORT_DIPSETTING(      0x0000, "10" )
	PORT_DIPSETTING(      0x0001, "20" )
	PORT_DIPSETTING(      0x0002, "30" )
	PORT_DIPSETTING(      0x0003, "50" )
	PORT_DIPNAME( 0x000c, 0x0000, "Maximum Bet" )                    PORT_DIPLOCATION("SW3:3,4")
	PORT_DIPSETTING(      0x0000, "50" )
	PORT_DIPSETTING(      0x0004, "100" )
	PORT_DIPSETTING(      0x0008, "150" )
	PORT_DIPSETTING(      0x000c, "200" )
	PORT_DIPNAME( 0x0010, 0x0000, "Connector" )                      PORT_DIPLOCATION("SW3:5")      // hard-coded to JAMMA (no suport for mahjong matrix)
	PORT_DIPSETTING(      0x0010, "JAMMA" )
	PORT_DIPSETTING(      0x0000, "JAMMA" )
	PORT_DIPNAME( 0x0020, 0x0000, "Card Display" )                   PORT_DIPLOCATION("SW3:6")      // also changes title screen
	PORT_DIPSETTING(      0x0020, "Car Cards" )                                                     // city skyline title screen
	PORT_DIPSETTING(      0x0000, "Poker Cards" )                                                   // lady in red with card title screen
	PORT_DIPNAME( 0x0040, 0x0000, "Draw Again Mode" )                PORT_DIPLOCATION("SW3:7")      // controls what happens if you press Hold 5 (LAST) with a winning hand
	PORT_DIPSETTING(      0x0040, "Discard and Draw" )                                              // choose cards to hold and deal replacements
	PORT_DIPSETTING(      0x0000, "Deal Sixth Card" )                                               // deal one additional card
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR(Unknown) )                 PORT_DIPLOCATION("SW3:8")      // not shown in test mode
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
INPUT_PORTS_END

static INPUT_PORTS_START( sscs )
	// Mahjong keyboard controls:
	// A                 Raise × 1       Double Up × 2  Big    down in bookkeeping
	// C                 Raise × 5       Double Up × 1         up in bookkeeping
	// E                 Raise × 10      Double Up × ½  Small
	// K                                                Big
	// M                                                Small
	// N           Deal  Call            Take Score
	// Kan               Showdown
	// Chi               Fold
	// Ron               View Hole Card
	// Take Score                        Double Up × 2  Big
	// Double Up                         Double Up × 1
	// Big                               Double Up × ½  Small
	// Small                             Take Score
	// Counters are credit in, key-in, credit out, key-out
	GMS_MAHJONG_KEYBOARD("DSW2", 0x80, 0x80)

	PORT_MODIFY("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )   PORT_NAME("Showdown / Take Score")                 PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // 開牌鍵
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_BUTTON5 )  PORT_NAME(u8"Raise × 5 / Double Up × 1")           PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // ×5       (up in bookkeeping, up in test mode)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_BUTTON7 )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  //          (down in test mode)
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_BUTTON4 )  PORT_NAME(u8"Raise × 1 / Double Up × 2 / Big")     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // ×1       (down in bookkeeping)
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_BUTTON6 )  PORT_NAME(u8"Raise × 10 / Double Up × ½ / Small")  PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // 加押
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_BUTTON1 )  PORT_NAME("Call / Bet / Take Score")               PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // 跟/押鍵
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_BUTTON2 )  PORT_NAME("Fold")                                  PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // 放棄
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_BUTTON3 )  PORT_NAME("View Hole Card")                        PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)  // 看牌     (select in test mode)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)

	PORT_MODIFY("IN2")
	PORT_BIT( 0x00f8, IP_ACTIVE_LOW, IPT_UNKNOWN )                                                     PORT_CONDITION("DSW2", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// There are 4 banks of 8 DIP switches on PCB, but only 3 are shown in test mode.
	// DIP switch settings as per test mode. 'Secret' test mode shows all 4 banks.
	PORT_START("DSW1")
	PORT_DIPNAME( 0x0003, 0x0000, "Main Game Payout Rate" )       PORT_DIPLOCATION("SW1:1,2")    // 主遊戲機率
	PORT_DIPSETTING(      0x0003, DEF_STR(Easy) )                                                // 易
	PORT_DIPSETTING(      0x0000, DEF_STR(Normal) )                                              // 中
	PORT_DIPSETTING(      0x0002, DEF_STR(Hard) )                                                // 難
	PORT_DIPSETTING(      0x0001, DEF_STR(Hardest) )                                             // 最難
	PORT_DIPNAME( 0x000c, 0x0000, "Double Up Game Payout Rate" )  PORT_DIPLOCATION("SW1:3,4")    // 比倍遊戲機率    (disabled if SW1:5 is off)
	PORT_DIPSETTING(      0x000c, DEF_STR(Easy) )                                                // 易
	PORT_DIPSETTING(      0x0000, DEF_STR(Normal) )                                              // 中
	PORT_DIPSETTING(      0x0008, DEF_STR(Hard) )                                                // 難
	PORT_DIPSETTING(      0x0004, DEF_STR(Hardest) )                                             // 最難
	PORT_DIPNAME( 0x0010, 0x0000, "Double Up Game" )              PORT_DIPLOCATION("SW1:5")      // 比倍有無
	PORT_DIPSETTING(      0x0010, DEF_STR(Off) )                                                 // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                  // 有
	PORT_DIPNAME( 0x0020, 0x0000, "Double Up Game Nudity" )       PORT_DIPLOCATION("SW1:6")      // 比倍脫衣        (disabled if SW1:5 is off)
	PORT_DIPSETTING(      0x0000, DEF_STR(Off) )                                                 // 正常
	PORT_DIPSETTING(      0x0020, DEF_STR(On) )                                                  // 脫衣
	PORT_DIPNAME( 0x0040, 0x0000, "Double Up Game Jackpot" )      PORT_DIPLOCATION("SW1:7")      // 比倍爆機分數    (disabled if SW1:5 is off)
	PORT_DIPSETTING(      0x0000, "10,000" )
	PORT_DIPSETTING(      0x0040, "30,000" )
	PORT_DIPNAME( 0x0080, 0x0000, "Main Game Background Music" )  PORT_DIPLOCATION("SW1:8")      // 主遊戲背景音樂
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )                                                 // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                  // 有
	PORT_DIPUNKNOWN_DIPLOC( 0x0100, 0x0000, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0200, 0x0000, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0400, 0x0000, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0800, 0x0000, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x1000, 0x0000, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x2000, 0x0000, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x4000, 0x0000, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x8000, 0x0000, "SW4:8" )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0007, 0x0000, DEF_STR(Coinage) )              PORT_DIPLOCATION("SW2:1,2,3")  // 投幣比例
	PORT_DIPSETTING(      0x0001, DEF_STR(1C_5C) )
	PORT_DIPSETTING(      0x0002, DEF_STR(1C_10C) )
	PORT_DIPSETTING(      0x0003, DEF_STR(1C_20C) )
	PORT_DIPSETTING(      0x0004, "1 Coin/30 Credits" )
	PORT_DIPSETTING(      0x0000, DEF_STR(1C_50C) )
	PORT_DIPSETTING(      0x0005, DEF_STR(1C_100C) )
	PORT_DIPSETTING(      0x0006, "1 Coin/200 Credits" )
	PORT_DIPSETTING(      0x0007, "1 Coin/300 Credits" )
	PORT_DIPNAME( 0x0018, 0x0000, "Key-In Rate" )                 PORT_DIPLOCATION("SW2:4,5")    // 投幣比例×開分倍率 (Key-In rate as a multiple of coin rate)
	PORT_DIPSETTING(      0x0018, "10" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0000, "25" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0008, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0010, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0018, "20" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0000, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0008, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0010, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0018, "40" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0000, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0008, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0010, "400" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0018, "60" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0000, "150" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0008, "300" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0010, "600" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0018, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0000, "250" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0008, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0010, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0018, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0000, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0008, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0010, "2000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0018, "400" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0000, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0008, "2000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0010, "4000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0018, "600" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0000, "1500" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0008, "3000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0010, "6000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPNAME( 0x0020, 0x0000, "Show Title" )                  PORT_DIPLOCATION("SW2:6")     // 片頭名稱
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )                                                // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                 // 有
	PORT_DIPNAME( 0x0040, 0x0000, "Double Up Jackpot Mode" )      PORT_DIPLOCATION("SW2:7")     // 比倍爆機得分方式
	PORT_DIPSETTING(      0x0000, "By Key-Out" )                                                // 按洗分键
	PORT_DIPSETTING(      0x0040, "By Pressing Button" )                                        // 按得键
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR(Controls) )             PORT_DIPLOCATION("SW2:8")     // 操作介面
	PORT_DIPSETTING(      0x0000, "Amusement/Poker" )                                           // 娛樂/撲克介面
	PORT_DIPSETTING(      0x0080, "Mahjong" )                                                   // 麻將介面
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x0003, 0x0000, "Ante Points" )                 PORT_DIPLOCATION("SW3:1,2")   // 底注分數
	PORT_DIPSETTING(      0x0000, "10" )
	PORT_DIPSETTING(      0x0001, "20" )
	PORT_DIPSETTING(      0x0002, "50" )
	PORT_DIPSETTING(      0x0003, "80" )
	PORT_DIPNAME( 0x000c, 0x0000, "Main Game Jackpot" )           PORT_DIPLOCATION("SW3:3,4")   // 主遊戲爆機分數
	PORT_DIPSETTING(      0x0004, "10,000" )
	PORT_DIPSETTING(      0x0000, "20,000" )
	PORT_DIPSETTING(      0x0008, "50,000" )
	PORT_DIPSETTING(      0x000c, "100.000" )
	PORT_DIPNAME( 0x0010, 0x0000, "Credit Limit" )                PORT_DIPLOCATION("SW3:5")     // 進分上限
	PORT_DIPSETTING(      0x0000, "10,000" )
	PORT_DIPSETTING(      0x0010, "20,000" )
	PORT_DIPNAME( 0x0020, 0x0000, "Mahjong Wind Numbers" )        PORT_DIPLOCATION("SW3:6")     // 麻將數字  (only affects display when SW3:7,8 set to Mahjong Tiles)
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )                                                // 不顯示    (only shows characters for winds)
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                 // 顯示      (additionally shows numeric values for winds)
	PORT_DIPNAME( 0x00c0, 0x0000, "Card Display" )                PORT_DIPLOCATION("SW3:7,8")   // 畫面顯示  (changes in-game card face style)
	PORT_DIPSETTING(      0x0000, "Poker Cards" )                                               // 撲克畫面  (playing cards)
	PORT_DIPSETTING(      0x0040, "Mahjong Tiles" )                                             // 麻將畫面  (mahjong numbers and winds)
	PORT_DIPSETTING(      0x0080, "Caishen Cards" )                                             // 財神財神  (plain coloured numbers)
	PORT_DIPSETTING(      0x00c0, "Poker Cards" )                                               // 撲克畫面  (playing cards)
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED )
INPUT_PORTS_END

static INPUT_PORTS_START( sc2in1 )
	// Controls for the games (double up game is the same for both games):
	//            Show Hand                  5 Poker                      Double Up
	// Start      Start                      Start  Deal    Take Score    Take Score
	// Bet        Bet                        Bet
	// Hold 1     Exit                       Exit   Hold 1
	// Hold 2            Up                         Hold 2                Up
	// Hold 3            Confirm                    Hold 3                Big
	// Hold 4            Down                       Hold 4  Double Up     Down
	// Hold 5            View Hole Card             Hold 5  Draw Again    Small
	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // key-in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // coin out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_SERVICE_NO_TOGGLE(0x02, IP_ACTIVE_LOW)
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )       PORT_NAME("Start / Take Score" )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )  PORT_NAME("Hold 2 / Up" )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )  PORT_NAME("Hold 4 / Down / Double Up")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )  PORT_NAME("Hold 1 / Exit" )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )  PORT_NAME("Hold 3 / Confirm / Big" )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )  PORT_NAME("Hold 5 / View Hole Card / Draw Again / Small")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// Only 1 8-DIP bank on PCB. Dips' effects as per test mode.
	PORT_START("DSW1")
	PORT_DIPUNUSED_DIPLOC( 0x0001, 0x0000, "SW1:1")
	PORT_DIPUNUSED_DIPLOC( 0x0002, 0x0000, "SW1:2")
	PORT_DIPUNUSED_DIPLOC( 0x0004, 0x0000, "SW1:3")
	PORT_DIPUNUSED_DIPLOC( 0x0008, 0x0000, "SW1:4")
	PORT_DIPUNUSED_DIPLOC( 0x0010, 0x0000, "SW1:5")
	PORT_DIPNAME(          0x0020, 0x0000, "Game Setup" ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(       0x0000, DEF_STR( Normal ) )
	PORT_DIPSETTING(       0x0020, "Power On" )
	PORT_DIPNAME(          0x0040, 0x0000, "Game Password" ) PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(       0x0000, DEF_STR( Normal ) )
	PORT_DIPSETTING(       0x0040, "Power On" )
	PORT_DIPNAME(          0x0080, 0x0000, "Connector" ) PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(       0x0000, "Joystick" ) // hardcoded
	PORT_DIPSETTING(       0x0080, "Joystick" )
INPUT_PORTS_END

static INPUT_PORTS_START( jinpaish )
	// Mahjong keyboard controls:
	// A                                              Select Opponent
	// B                                              Select Opponent
	// C                                              Select Opponent
	// Start       Start           Take Score         Select Opponent
	// Bet         Bet                                Select Opponent
	// Kan         Bet                                Select Opponent
	// Pon         Start           Take Score         Select Opponent
	// Chi         Confirm         Take Score  Big    Select Opponent
	// Reach       Select (Down)   Double Up          Select Opponent
	// Ron         View Hole Card              Small  Select Opponent
	// Take Score  Confirm         Take Score         Select Opponent
	// Double Up   Select (Down)   Double Up          Select Opponent
	// Big         View Hole Card              Small  Select Opponent
	// Small                       Take Score         Select Opponent
	// There seems to be no Up control in mahjong keyboard mode.
	GMS_MAHJONG_KEYBOARD("DSW1", 0x80, 0x80)

	PORT_MODIFY("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )          PORT_NAME("Start / Take Score")      PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // 開始鍵
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_JOYSTICK_UP )     PORT_NAME("Up")                      PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN )   PORT_NAME("Down / Double Up")        PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNUSED )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // (would be left, seems to be unused)
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNUSED )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // (would be right, seems to be unused)
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_BET )                                           PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // 押分鍵
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_BUTTON1 )         PORT_NAME("Confirm / Big")           PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // 選擇鍵 / 確認鍵
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_BUTTON2 )         PORT_NAME("View Hole Card / Small")  PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)  // 看牌鍵
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)

	PORT_MODIFY("IN2")
	PORT_BIT( 0x00f8, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// Only 1 8-DIP bank on PCB. DIPs' effects as per test mode.
	PORT_START("DSW1")
	PORT_DIPUNUSED_DIPLOC( 0x0001, 0x0000, "SW1:1") // first 5 seem hardcoded to Single Player / No connection (單機/無連線)
	PORT_DIPUNUSED_DIPLOC( 0x0002, 0x0000, "SW1:2")
	PORT_DIPUNUSED_DIPLOC( 0x0004, 0x0000, "SW1:3")
	PORT_DIPUNUSED_DIPLOC( 0x0008, 0x0000, "SW1:4")
	PORT_DIPUNUSED_DIPLOC( 0x0010, 0x0000, "SW1:5")
	PORT_DIPNAME(          0x0020, 0x0000, "Show Title" )           PORT_DIPLOCATION("SW1:6")  // 遊戲名稱
	PORT_DIPSETTING(               0x0020, DEF_STR(Off) )                                      // 無
	PORT_DIPSETTING(               0x0000, DEF_STR(On) )                                       // 有
	PORT_DIPNAME(          0x0040, 0x0000, DEF_STR(Service_Mode) )  PORT_DIPLOCATION("SW1:7")  // 遊戲設定
	PORT_DIPSETTING(               0x0000, DEF_STR(Off) )                                      // 正常
	PORT_DIPSETTING(               0x0040, "Power On" )                                        // 開機進入  (boots to setup menu)
	PORT_DIPNAME(          0x0080, 0x0000, DEF_STR(Controls) )      PORT_DIPLOCATION("SW1:8")  // 操作介面
	PORT_DIPSETTING(               0x0000, DEF_STR(Joystick) )                                 // 娛樂
	PORT_DIPSETTING(               0x0080, "Mahjong" )                                         // 麻將
INPUT_PORTS_END

static INPUT_PORTS_START( baile )
	// Mahjong keyboard controls:
	// I              Bet on Player / Big           Confirm in test mode
	// K              Bet on Tie
	// M              Bet on Banker / Small         Select in test mode
	// N              Start / Deal / Take Score     Exit in test mode
	// Kan            Bet Multiplier
	// Chi            Double Up
	// Reach          Cancel Bet
	// Ron            Peek at Card
	// Take Score     Bet on Player / Big           Confirm in test mode
	// Double Up      Double Up
	// Big            Bet on Banker / Small         Select in test mode
	GMS_MAHJONG_KEYBOARD("DSW1", 0x80, 0x80)

	PORT_MODIFY("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )        PORT_NAME("Start / Draw / Take Score")  PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )   PORT_NAME("Bet on Tie")                 PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )                                           PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )   PORT_NAME("Bet on Player / Big")        PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )   PORT_NAME("Bet on Banker / Small")      PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_BET )    PORT_NAME("Bet Multiplier")             PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )   PORT_NAME("Peek at Card / Show Odds")   PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_POKER_CANCEL )  PORT_NAME("Cancel Bets")                PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)

	PORT_MODIFY("IN2")
	PORT_BIT( 0x00f8, IP_ACTIVE_LOW, IPT_UNKNOWN )                                               PORT_CONDITION("DSW1", 0x80, NOTEQUALS, 0x80)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// Only 1 8-DIP bank on PCB. Most options appear to be soft settings.
	PORT_START("DSW1")
	PORT_DIPNAME(           0x0001, 0x0000, DEF_STR(Service_Mode) )  PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(                0x0000, DEF_STR(Off) )
	PORT_DIPSETTING(                0x0001, DEF_STR(On) )
	PORT_DIPNAME(           0x0002, 0x0002, DEF_STR(Demo_Sounds) )   PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(                0x0000, DEF_STR(Off) )
	PORT_DIPSETTING(                0x0002, DEF_STR(On) )
	PORT_DIPUNKNOWN_DIPLOC( 0x0004, 0x0000, "SW1:3")
	PORT_DIPUNKNOWN_DIPLOC( 0x0008, 0x0000, "SW1:4")
	PORT_DIPUNKNOWN_DIPLOC( 0x0010, 0x0000, "SW1:5")
	PORT_DIPUNKNOWN_DIPLOC( 0x0020, 0x0000, "SW1:6")
	PORT_DIPUNKNOWN_DIPLOC( 0x0040, 0x0000, "SW1:7")
	PORT_DIPNAME(           0x0080, 0x0000, "Connector" )            PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(                0x0000, DEF_STR(Joystick) )
	PORT_DIPSETTING(                0x0080, "Mahjong" )
INPUT_PORTS_END

static INPUT_PORTS_START( yyhm )
	GMS_MAHJONG_COMMON("DSW1", 0x0080, 0x0080)

	PORT_MODIFY("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, EQUALS, 0x0000)
	PORT_BIT( 0xf800, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW1", 0x0080, EQUALS, 0x0000)

	PORT_MODIFY("IN2")
	PORT_BIT( 0x6000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// Only 1 8-DIP bank on PCB. DIPs' effects as per test mode.
	PORT_START("DSW1")
	PORT_DIPNAME(          0x0001, 0x0001, DEF_STR(Service_Mode) ) PORT_DIPLOCATION("SW1:1")  // 遊戲設定
	PORT_DIPSETTING(               0x0001, DEF_STR(Off) )                                     // 正常
	PORT_DIPSETTING(               0x0000, DEF_STR(On) )                                      // 開機進入
	PORT_DIPNAME(          0x0002, 0x0002, "Gal Voice" )           PORT_DIPLOCATION("SW1:2")  // 語音報牌
	PORT_DIPSETTING(               0x0000, DEF_STR(Off) )                                     // 無
	PORT_DIPSETTING(               0x0002, DEF_STR(On) )                                      // 有        (calls discarded tiles)
	PORT_DIPNAME(          0x0004, 0x0004, DEF_STR(Demo_Sounds) )  PORT_DIPLOCATION("SW1:3")  // 示範音樂
	PORT_DIPSETTING(               0x0000, DEF_STR(Off) )                                     // 無
	PORT_DIPSETTING(               0x0004, DEF_STR(On) )                                      // 有
	PORT_DIPNAME(          0x0008, 0x0008, "Score Display Mode" )  PORT_DIPLOCATION("SW1:4")  // 計分方式
	PORT_DIPSETTING(               0x0008, "Numbers" )                                        // 數字計分
	PORT_DIPSETTING(               0x0000, "Circle Tiles" )                                   // 筒子計分
	PORT_DIPUNUSED_DIPLOC( 0x0010, 0x0010, "SW1:5") // No effect listed in test mode
	PORT_DIPUNUSED_DIPLOC( 0x0020, 0x0020, "SW1:6") // "
	PORT_DIPUNUSED_DIPLOC( 0x0040, 0x0040, "SW1:7") // "
	PORT_DIPNAME(          0x0080, 0x0080, DEF_STR(Controls) )     PORT_DIPLOCATION("SW1:8")  // 操作方式
	PORT_DIPSETTING(               0x0080, "Mahjong" )                                        // 鍵盤
	PORT_DIPSETTING(               0x0000, DEF_STR(Joystick) )                                // 搖桿
INPUT_PORTS_END

static INPUT_PORTS_START( ballch )
	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // key-in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // coin out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )       // seems to be an alternate Payout input?
	PORT_SERVICE_NO_TOGGLE(0x02, IP_ACTIVE_LOW)
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )        PORT_NAME("Start / Stop All Reels / Take Score")  // need to tap very briefly to take score or it will spin again
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_GAMBLE_BET )    PORT_NAME("Play")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN )       // seems to be an alternate Start input?
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )    PORT_NAME("Stop Reel 2 / Take Score")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// There are 3 8-DIP banks on PCB. Dips' effects as per test mode.
	PORT_START("DSW1")
	PORT_DIPNAME( 0x0007, 0x0000, "Main Game Payout Rate" ) PORT_DIPLOCATION("SW1:1,2,3")
	PORT_DIPSETTING(      0x0001, "91%" )
	PORT_DIPSETTING(      0x0002, "92%" )
	PORT_DIPSETTING(      0x0003, "93%" )
	PORT_DIPSETTING(      0x0004, "94%" )
	PORT_DIPSETTING(      0x0005, "95%" )
	PORT_DIPSETTING(      0x0000, "96%" )
	PORT_DIPSETTING(      0x0006, "97%" )
	PORT_DIPSETTING(      0x0007, "98%" )
	PORT_DIPNAME( 0x0008, 0x0000, "Lamp Speed" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(      0x0000, DEF_STR( Normal ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( High ) )
	PORT_DIPNAME( 0x0010, 0x0000, "Score Feature" ) PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(      0x0000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0000, "Play Score" ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(      0x0000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, "Title Screen" ) PORT_DIPLOCATION("SW1:7") // enables / disables the title screen, if disabled attract is always running
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:8") // not shown in test mode
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0007, 0x0000, DEF_STR(Coinage) ) PORT_DIPLOCATION("SW2:1,2,3")
	PORT_DIPSETTING(      0x0000, DEF_STR(1C_1C) )
	PORT_DIPSETTING(      0x0001, DEF_STR(1C_5C) )
	PORT_DIPSETTING(      0x0002, DEF_STR(1C_10C) )
	PORT_DIPSETTING(      0x0003, DEF_STR(1C_25C) )
	PORT_DIPSETTING(      0x0004, DEF_STR(1C_50C) )
	PORT_DIPSETTING(      0x0005, "1 Coin/75 Credits" )
	PORT_DIPSETTING(      0x0006, DEF_STR(1C_100C) )
	PORT_DIPSETTING(      0x0007, "1 Coin/500 Credits" )
	PORT_DIPNAME( 0x0038, 0x0000, "Key-In Rate" ) PORT_DIPLOCATION("SW2:4,5,6")
	PORT_DIPSETTING(      0x0000, "1" )
	PORT_DIPSETTING(      0x0008, "5" )
	PORT_DIPSETTING(      0x0010, "10" )
	PORT_DIPSETTING(      0x0018, "25" )
	PORT_DIPSETTING(      0x0020, "50" )
	PORT_DIPSETTING(      0x0028, "100" )
	PORT_DIPSETTING(      0x0030, "500" )
	PORT_DIPSETTING(      0x0038, "1000" )
	PORT_DIPNAME( 0x0040, 0x0000, "Key Out Meter" ) PORT_DIPLOCATION("SW2:7")
	PORT_DIPSETTING(      0x0040, "Every 100" )
	PORT_DIPSETTING(      0x0000, "By Coin" )
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:8") // not shown in test mode
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x0003, 0x0000, "Minimum Bet" ) PORT_DIPLOCATION("SW3:1,2")
	PORT_DIPSETTING(      0x0001, "1" )
	PORT_DIPSETTING(      0x0000, "4" )
	PORT_DIPSETTING(      0x0002, "8" )
	PORT_DIPSETTING(      0x0003, "16" )
	PORT_DIPNAME( 0x000c, 0x0000, "Maximum Bet" ) PORT_DIPLOCATION("SW3:3,4")
	PORT_DIPSETTING(      0x0000, "16" )
	PORT_DIPSETTING(      0x0004, "32" )
	PORT_DIPSETTING(      0x0008, "64" )
	PORT_DIPSETTING(      0x000c, "80" )
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:5") // not shown in test mode
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:6") // not shown in test mode
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:7") // not shown in test mode
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:8") // not shown in test mode
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
INPUT_PORTS_END

static INPUT_PORTS_START( cots )
	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // key-in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // credit out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )       // seems to be an alternate Payout input?
	PORT_SERVICE_NO_TOGGLE(0x02, IP_ACTIVE_LOW)
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )        PORT_NAME("Start / Stop All Reels / Take Score")
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_GAMBLE_BET )    PORT_NAME("Play")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_SLOT_STOP4 )    PORT_NAME("Stop Reel 4 / Big")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )    PORT_NAME("Stop Reel 1 / Double Up")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )    PORT_NAME("Stop Reel 2 / Small")
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )    PORT_NAME("Stop Reel 3 / Take Score")
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// There are 3 8-switch banks on PCB, but settings seem to be selected via test mode
	PORT_START("DSW1")
	PORT_DIPNAME( 0x0001, 0x0001, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW2")
	PORT_DIPNAME( 0x0001, 0x0001, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:2")
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:3")
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:4")
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:5")
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW2:8")
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START("DSW3")
	PORT_DIPNAME( 0x0001, 0x0001, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:2")
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:3")
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:4")
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:5")
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:6")
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW3:8")
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
INPUT_PORTS_END


static INPUT_PORTS_START( sball2k1 )
	// Recognises payout/key-out in input test, but doesn't seem to use them (probably an "amusement only" game).
	// TODO: the game shows a 7th button, but when is it used and which bit is it?
	// TODO: IN1 0x0008 and IN1 0x0400 in attract mode cause the game to show top 10 and last 10 score lists - what are these inputs for?
	PORT_START("COUNTERS")
	//PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT ) what is this?  high when "PARTITE" (games/credits) is 9 or lower
	//PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT ) what is this?  used for something
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // coin out
	//PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT ) what is this?  high when "PARTITE" (games/credits) is 10 or higher
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin 1 in
	PORT_BIT( 0x0040, IP_ACTIVE_HIGH, IPT_OUTPUT )  PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // coin 2 in

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )                                          // input test calls this "TEST" but it functions as bookkeeping
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              // what is this?  shows top ten and last ten scores in attract mode
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_POKER_HOLD3 )  PORT_NAME("Hold 3 / Double Up")
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_POKER_HOLD4 )  PORT_NAME("Hold 4 / Small")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_POKER_HOLD2 )  PORT_NAME("Hold 2 / Big")
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_POKER_HOLD1 )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_POKER_HOLD5 )  PORT_NAME("Hold 5 / Bet / Draw Again")
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_START1 )       PORT_NAME("Start / Take Score")
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              // what is this?  shows top ten and last ten scores in attract mode
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_CUSTOM )       PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_SERVICE_NO_TOGGLE(0x01, IP_ACTIVE_LOW)                                                 // input test calls this "ANALYZER" but it functions as test
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	// There are 4 banks of 8 DIP switches on the PCB but only 1 is shown in test mode.
	// DIP switch settings as per test mode. Other settings seem to be determined by software.
	PORT_START("DSW1")
	PORT_DIPNAME( 0x0001, 0x0000, "Play Mode" )      PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(      0x0001, "Games" )
	PORT_DIPSETTING(      0x0000, DEF_STR(Lives) )
	PORT_DIPNAME( 0x0002, 0x0000, DEF_STR(Unused) )  PORT_DIPLOCATION("SW1:2") // 'No Use' according to test mode
	PORT_DIPSETTING(      0x0002, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0004, 0x0000, "Ability Game" )   PORT_DIPLOCATION("SW1:3") // controls whether the "hit the red ball" game is required when starting
	PORT_DIPSETTING(      0x0004, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0008, 0x0000, "Double Up Game" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(      0x0008, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_DIPNAME( 0x0010, 0x0000, "One Game" ) PORT_DIPLOCATION("SW1:5") // "One Partite" in test mode, seems a mix of English and Italian
	PORT_DIPSETTING(      0x0000, "10 Lives" )
	PORT_DIPSETTING(      0x0010, "20 Lives" )
	PORT_DIPNAME( 0x0020, 0x0000, "Game Setup" ) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(      0x0020, "Power On" ) // asks for password on start up, says to move the switch to On afterward
	PORT_DIPSETTING(      0x0000, DEF_STR( Normal ) )
	PORT_DIPNAME( 0x0040, 0x0000, "Time Limit" ) PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0000, "Comma" ) PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(      0x0080, "No. 6" )
	PORT_DIPSETTING(      0x0000, "No. 5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0100, 0x0100, "SW4:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0200, 0x0200, "SW4:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0400, 0x0400, "SW4:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0800, 0x0800, "SW4:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x1000, 0x1000, "SW4:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x2000, 0x2000, "SW4:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x4000, 0x4000, "SW4:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x8000, 0x8000, "SW4:8" )

	PORT_START("DSW2")
	PORT_DIPUNKNOWN_DIPLOC( 0x0001, 0x0001, "SW2:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0002, 0x0002, "SW2:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0004, 0x0004, "SW2:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0008, 0x0008, "SW2:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0010, 0x0010, "SW2:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0020, 0x0020, "SW2:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0040, 0x0040, "SW2:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0080, 0x0080, "SW2:8" )

	PORT_START("DSW3")
	PORT_DIPUNKNOWN_DIPLOC( 0x0001, 0x0001, "SW3:1" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0002, 0x0002, "SW3:2" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0004, 0x0004, "SW3:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0008, 0x0008, "SW3:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0010, 0x0010, "SW3:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0020, 0x0020, "SW3:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0040, 0x0040, "SW3:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x0080, 0x0080, "SW3:8" )
INPUT_PORTS_END

static INPUT_PORTS_START( cjdlz )
	GMS_MAHJONG_COMMON("DSW2", 0x0080, 0x0000)

	PORT_MODIFY("IN1")   // 16bit
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )            PORT_CONDITION("DSW2", 0x0080, EQUALS, 0x0080)

	PORT_MODIFY("IN2")   // 16bit
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	// Only 4 DIP banks are actually populated on PCBs, but test mode reads all 6.
	PORT_START("DSW1")   // 16bit, in test mode first 8 are recognized as DSW1, second 8 as DSW4.
	PORT_DIPNAME( 0x0007, 0x0000, "Payout Rate" )                 PORT_DIPLOCATION("DSW1:1,2,3")  // 出牌率
	PORT_DIPSETTING(      0x0000, "72%" )
	PORT_DIPSETTING(      0x0001, "75%" )
	PORT_DIPSETTING(      0x0002, "78%" )
	PORT_DIPSETTING(      0x0003, "80%" )
	PORT_DIPSETTING(      0x0004, "82%" )
	PORT_DIPSETTING(      0x0005, "85%" )
	PORT_DIPSETTING(      0x0006, "88%" )
	PORT_DIPSETTING(      0x0007, "90%" )
	PORT_DIPNAME( 0x0008, 0x0000, "Odds Rate" )                   PORT_DIPLOCATION("DSW1:4")      // 役牌倍率
	PORT_DIPSETTING(      0x0000, DEF_STR(Low) )                                                  // 低倍率    (1 2 3 3  5 20 /  5  8 10 10 10 10)
	PORT_DIPSETTING(      0x0008, DEF_STR(High) )                                                 // 高倍率    (2 3 5 5 10 50 / 10 20 30 40 40 40)
	PORT_DIPNAME( 0x0010, 0x0000, "Direct Double Up" )            PORT_DIPLOCATION("DSW1:5")      // 直接比倍
	PORT_DIPSETTING(      0x0000, DEF_STR(No) )                                                   // 無
	PORT_DIPSETTING(      0x0010, DEF_STR(Yes) )                                                  // 有
	PORT_DIPNAME( 0x0020, 0x0000, "Double Up Game" )              PORT_DIPLOCATION("DSW1:6")      // 比倍有無
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x00c0, 0x0000, "Double Up Game Payout Rate" )  PORT_DIPLOCATION("DSW1:7,8")    // 比倍機率
	PORT_DIPSETTING(      0x0000, "70%" )
	PORT_DIPSETTING(      0x0040, "75%" )
	PORT_DIPSETTING(      0x0080, "80%" )
	PORT_DIPSETTING(      0x00c0, "85%" )
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR(Demo_Sounds) )          PORT_DIPLOCATION("DSW4:1")      // 示範音樂
	PORT_DIPSETTING(      0x0100, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x0e00, 0x0000, "Score Limit" )                 PORT_DIPLOCATION("DSW4:2,3,4")  // 破台限制  (presumably limits winnings)
	PORT_DIPSETTING(      0x0000, "1,000" )
	PORT_DIPSETTING(      0x0200, "2,000" )
	PORT_DIPSETTING(      0x0400, "3,000" )
	PORT_DIPSETTING(      0x0600, "5,000" )
	PORT_DIPSETTING(      0x0800, "10,000" )
	PORT_DIPSETTING(      0x0a00, "20,000" )
	PORT_DIPSETTING(      0x0c00, "30,000" )
	PORT_DIPSETTING(      0x0e00, "50,000" )
	PORT_DIPNAME( 0x3000, 0x0000, "Credit Limit" )                PORT_DIPLOCATION("DSW4:5,6")    // 進分上限 (presumably limits credits purchased)
	PORT_DIPSETTING(      0x0000, "500" )
	PORT_DIPSETTING(      0x1000, "1000" )
	PORT_DIPSETTING(      0x2000, "2000" )
	PORT_DIPSETTING(      0x3000, "5000" )
	PORT_DIPNAME( 0x4000, 0x0000, "Dapai Frequency" )             PORT_DIPLOCATION("DSW4:7")      // 大牌出現
	PORT_DIPSETTING(      0x4000, DEF_STR(Low) )                                                  // 少
	PORT_DIPSETTING(      0x0000, DEF_STR(High) )                                                 // 多
	PORT_DIPNAME( 0x8000, 0x0000, "Score Display Mode" )          PORT_DIPLOCATION("DSW4:8")      // 計分方式  (sets how points, credits, bets, etc. are displayed)
	PORT_DIPSETTING(      0x0000, "Numbers" )                                                     // 數字計分  (Arabic numerals)
	PORT_DIPSETTING(      0x8000, "Circle Tiles" )                                                // 筒子計分  (tong mahjong tiles representing digits)

	PORT_START("DSW2")   // 16bit, in test mode first 8 are recognized as DSW2, second 8 as DSW5
	GMS_MAHJONG_COINAGE("DSW2", "DSW2")
	PORT_DIPNAME( 0x0020, 0x0000, "Hide Credits" )                PORT_DIPLOCATION("DSW2:6")      // 遊戲分數
	PORT_DIPSETTING(      0x0000, DEF_STR(Off) )                                                  // 顯示
	PORT_DIPSETTING(      0x0020, DEF_STR(On) )                                                   // 不顯示
	PORT_DIPNAME( 0x0040, 0x0000, "Payout Mode" )                 PORT_DIPLOCATION("DSW2:7")      // 退幣退票方式
	PORT_DIPSETTING(      0x0000, "Return Coins" )                                                // 以投幣計
	PORT_DIPSETTING(      0x0040, "Key-Out" )                                                     // 以開分計
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR(Controls) )             PORT_DIPLOCATION("DSW2:8")      // 操作方式
	PORT_DIPSETTING(      0x0000, "Mahjong" )                                                     // 鍵盤
	PORT_DIPSETTING(      0x0080, DEF_STR(Joystick) )                                             // 搖桿
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED ) // DSW5 shown in input test but not physically present
	//PORT_DIPUNUSED_DIPLOC( 0x0100, 0x0000, "DSW5:1")
	//PORT_DIPUNUSED_DIPLOC( 0x0200, 0x0000, "DSW5:2")
	//PORT_DIPUNUSED_DIPLOC( 0x0400, 0x0000, "DSW5:3")
	//PORT_DIPUNUSED_DIPLOC( 0x0800, 0x0000, "DSW5:4")
	//PORT_DIPUNUSED_DIPLOC( 0x1000, 0x0000, "DSW5:5")
	//PORT_DIPUNUSED_DIPLOC( 0x2000, 0x0000, "DSW5:6")
	//PORT_DIPUNUSED_DIPLOC( 0x4000, 0x0000, "DSW5:7")
	//PORT_DIPUNUSED_DIPLOC( 0x8000, 0x0000, "DSW5:8")

	PORT_START("DSW3")      // 16bit, in test mode first 8 are recognized as DSW3, second 8 as DSW6
	PORT_DIPNAME( 0x0003, 0x0000, "Minimum Bet" )                 PORT_DIPLOCATION("DSW3:1,2")    // 最小押分
	PORT_DIPSETTING(      0x0000, "1" )
	PORT_DIPSETTING(      0x0001, "2" )
	PORT_DIPSETTING(      0x0002, "5" )
	PORT_DIPSETTING(      0x0003, "10" )
	PORT_DIPNAME( 0x000c, 0x0000, "Maximum Bet" )                 PORT_DIPLOCATION("DSW3:3,4")    // 最大押分
	PORT_DIPSETTING(      0x0000, "10" )
	PORT_DIPSETTING(      0x0004, "20" )
	PORT_DIPSETTING(      0x0008, "30" )
	PORT_DIPSETTING(      0x000c, "50" )
	PORT_DIPNAME( 0x0010, 0x0000, "Main Credits Game" )           PORT_DIPLOCATION("DSW3:5")      // 餘分遊戲
	PORT_DIPSETTING(      0x0010, "Introduction" )                                                // 入門篇
	PORT_DIPSETTING(      0x0000, "Lucky Door" )                                                  // 幸運門
	PORT_DIPNAME( 0x0020, 0x0000, "Credit Timer" )                PORT_DIPLOCATION("DSW3:6")      // 等待投幣時間
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )                                                  // 無限
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 30
	PORT_DIPNAME( 0x0040, 0x0000, "Introduction" )                PORT_DIPLOCATION("DSW3:7")      // 入門篇
	PORT_DIPSETTING(      0x0040, "1" )
	PORT_DIPSETTING(      0x0000, "2" )
	PORT_DIPNAME( 0x0080, 0x0000, "Gal Voice" )                   PORT_DIPLOCATION("DSW3:8")      // 語音報牌
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有        (calls discarded tiles)
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED ) // DSW6 shown in input test but not physically present
	//PORT_DIPUNUSED_DIPLOC( 0x0100, 0x0000, "DSW6:1")
	//PORT_DIPUNUSED_DIPLOC( 0x0200, 0x0000, "DSW6:2")
	//PORT_DIPUNUSED_DIPLOC( 0x0400, 0x0000, "DSW6:3")
	//PORT_DIPUNUSED_DIPLOC( 0x0800, 0x0000, "DSW6:4")
	//PORT_DIPUNUSED_DIPLOC( 0x1000, 0x0000, "DSW6:5")
	//PORT_DIPUNUSED_DIPLOC( 0x2000, 0x0000, "DSW6:6")
	//PORT_DIPUNUSED_DIPLOC( 0x4000, 0x0000, "DSW6:7")
	//PORT_DIPUNUSED_DIPLOC( 0x8000, 0x0000, "DSW6:8")
INPUT_PORTS_END

static INPUT_PORTS_START( hgly_dip_sw )
	// Only 4 DIP banks are actually populated on PCBs but test mode reads all 6.
	PORT_START("DSW1")   // 16bit, in test mode first 8 are recognized as DSW1, second 8 as DSW4.
	PORT_DIPNAME( 0x0007, 0x0000, "Payout Rate" )                 PORT_DIPLOCATION("DSW1:1,2,3")  // 出牌率
	PORT_DIPSETTING(      0x0001, "91%" )
	PORT_DIPSETTING(      0x0002, "92%" )
	PORT_DIPSETTING(      0x0003, "93%" )
	PORT_DIPSETTING(      0x0004, "94%" )
	PORT_DIPSETTING(      0x0005, "95%" )
	PORT_DIPSETTING(      0x0000, "96%" )
	PORT_DIPSETTING(      0x0006, "97%" )
	PORT_DIPSETTING(      0x0007, "98%" )
	PORT_DIPNAME( 0x0008, 0x0000, "Hold Function" )               PORT_DIPLOCATION("DSW1:4")      // HOLD 牌功能
	PORT_DIPSETTING(      0x0008, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x0010, 0x0000, "Direct Double Up" )            PORT_DIPLOCATION("DSW1:5")      // 直接比倍
	PORT_DIPSETTING(      0x0000, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0010, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x0020, 0x0000, "Double Up Game" )              PORT_DIPLOCATION("DSW1:6")      // 比倍有無
	PORT_DIPSETTING(      0x0020, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x00c0, 0x0000, "Double Up Game Payout Rate" )  PORT_DIPLOCATION("DSW1:7,8")    // 比倍機率
	PORT_DIPSETTING(      0x0040, DEF_STR(Easy) )                                                 // 易
	PORT_DIPSETTING(      0x0000, DEF_STR(Medium) )                                               // 中
	PORT_DIPSETTING(      0x0080, DEF_STR(Difficult) )                                            // 難
	PORT_DIPSETTING(      0x00c0, DEF_STR(Very_Difficult) )                                       // 困難
	PORT_DIPNAME( 0x0100, 0x0000, DEF_STR(Demo_Sounds) )          PORT_DIPLOCATION("DSW4:1")      // 示範音樂
	PORT_DIPSETTING(      0x0100, DEF_STR(Off) )                                                  // 無
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )                                                   // 有
	PORT_DIPNAME( 0x0e00, 0x0000, "Jackpot Limit" )               PORT_DIPLOCATION("DSW4:2,3,4")  // 破台限制
	PORT_DIPSETTING(      0x0600, "5,000" )
	PORT_DIPSETTING(      0x0800, "10,000" )
	PORT_DIPSETTING(      0x0a00, "20,000" )
	PORT_DIPSETTING(      0x0000, "30,000" )
	PORT_DIPSETTING(      0x0c00, "50,000" )
	PORT_DIPSETTING(      0x0e00, "90,000" )
	PORT_DIPSETTING(      0x0200, "200,000" )
	PORT_DIPSETTING(      0x0400, "500,000" )
	PORT_DIPNAME( 0x3000, 0x0000, "Credit Limit" )                PORT_DIPLOCATION("DSW4:5,6")    // 進分上限
	PORT_DIPSETTING(      0x0000, "5,000" )
	PORT_DIPSETTING(      0x1000, "10,000" )
	PORT_DIPSETTING(      0x2000, "30,000" )
	PORT_DIPSETTING(      0x3000, "50,000" )
	PORT_DIPNAME( 0x4000, 0x0000, "Double Up Game Jackpot" )      PORT_DIPLOCATION("DSW4:7")      // 比倍爆機
	PORT_DIPSETTING(      0x4000, "10,000" )
	PORT_DIPSETTING(      0x0000, "Unlimited" )                                                   // 無限制
	PORT_DIPNAME( 0x8000, 0x0000, DEF_STR(Unknown) )              PORT_DIPLOCATION("DSW4:8")      // not defined in test mode
	PORT_DIPSETTING(      0x8000, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )

	PORT_START("DSW2")   // 16bit, in test mode first 8 are recognized as DSW2, second 8 as DSW5
	PORT_DIPNAME( 0x0007, 0x0000, DEF_STR(Coinage) )              PORT_DIPLOCATION("DSW2:1,2,3")  // 投幣比例
	PORT_DIPSETTING(      0x0001, DEF_STR(1C_1C) )
	PORT_DIPSETTING(      0x0002, DEF_STR(1C_2C) )
	PORT_DIPSETTING(      0x0003, DEF_STR(1C_5C) )
	PORT_DIPSETTING(      0x0000, DEF_STR(1C_10C) )
	PORT_DIPSETTING(      0x0004, DEF_STR(1C_20C) )
	PORT_DIPSETTING(      0x0005, DEF_STR(1C_50C) )
	PORT_DIPSETTING(      0x0006, DEF_STR(1C_100C) )
	PORT_DIPSETTING(      0x0007, "1 Coin/300 Credits" )
	PORT_DIPNAME( 0x0018, 0x0000, "Key-In Rate" )                 PORT_DIPLOCATION("DSW2:4,5")    // 投幣×開分倍率
	PORT_DIPSETTING(      0x0008, "2" )      PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0010, "5" )      PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0000, "10" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0018, "20" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0001)
	PORT_DIPSETTING(      0x0008, "4" )      PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0010, "10" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0000, "20" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0018, "40" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0002)
	PORT_DIPSETTING(      0x0008, "10" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0010, "25" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0000, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0018, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0003)
	PORT_DIPSETTING(      0x0008, "20" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0010, "50" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0000, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0018, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0000)
	PORT_DIPSETTING(      0x0008, "40" )     PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0010, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0000, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0018, "400" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0004)
	PORT_DIPSETTING(      0x0008, "100" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0010, "250" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0000, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0018, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0005)
	PORT_DIPSETTING(      0x0008, "200" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0010, "500" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0000, "1000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0018, "2000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0006)
	PORT_DIPSETTING(      0x0008, "600" )    PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0010, "1500" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0000, "3000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPSETTING(      0x0018, "6000" )   PORT_CONDITION("DSW2", 0x0007, EQUALS, 0x0007)
	PORT_DIPNAME( 0x0020, 0x0000, "Minimum Bet for Bonus" )       PORT_DIPLOCATION("DSW2:6")      // BONUS 最小押分
	PORT_DIPSETTING(      0x0000, "32" )
	PORT_DIPSETTING(      0x0020, "64" )
	PORT_DIPNAME( 0x0040, 0x0000, "Payout Mode" )                 PORT_DIPLOCATION("DSW2:7")      // 退幣退票方式
	PORT_DIPSETTING(      0x0000, "Return Coins" )                                                // 以投幣計
	PORT_DIPSETTING(      0x0040, "Key-Out" )                                                     // 以開分計
	PORT_DIPNAME( 0x0080, 0x0000, "Initial Pool Points" )         PORT_DIPLOCATION("DSW2:8")      // POOL 起始分數
	PORT_DIPSETTING(      0x0080, "500" )
	PORT_DIPSETTING(      0x0000, "1000" )
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED ) // DSW5 shown in input test but not physically present
	//PORT_DIPUNUSED_DIPLOC( 0x0100, 0x0000, "DSW5:1")
	//PORT_DIPUNUSED_DIPLOC( 0x0200, 0x0000, "DSW5:2")
	//PORT_DIPUNUSED_DIPLOC( 0x0400, 0x0000, "DSW5:3")
	//PORT_DIPUNUSED_DIPLOC( 0x0800, 0x0000, "DSW5:4")
	//PORT_DIPUNUSED_DIPLOC( 0x1000, 0x0000, "DSW5:5")
	//PORT_DIPUNUSED_DIPLOC( 0x2000, 0x0000, "DSW5:6")
	//PORT_DIPUNUSED_DIPLOC( 0x4000, 0x0000, "DSW5:7")
	//PORT_DIPUNUSED_DIPLOC( 0x8000, 0x0000, "DSW5:8")

	PORT_START("DSW3")      // 16bit, in test mode first 8 are recognized as DSW3, second 8 as DSW6
	PORT_DIPNAME( 0x0003, 0x0000, "Minimum Bet" )                 PORT_DIPLOCATION("DSW3:1,2")    // 最小押分  (only one setting)
	PORT_DIPSETTING(      0x0000, "32" )
	PORT_DIPSETTING(      0x0001, "32" )
	PORT_DIPSETTING(      0x0002, "32" )
	PORT_DIPSETTING(      0x0003, "32" )
	PORT_DIPNAME( 0x000c, 0x0000, "Maximum Bet" )                 PORT_DIPLOCATION("DSW3:3,4")    // 最大押分  (only two settings)
	PORT_DIPSETTING(      0x0000, "200" )
	PORT_DIPSETTING(      0x0004, "200" )
	PORT_DIPSETTING(      0x0008, "200" )
	PORT_DIPSETTING(      0x000c, "360" )
	PORT_DIPNAME( 0x0010, 0x0000, "Bet Increment" )               PORT_DIPLOCATION("DSW3:5")      // 每次押分  (only one setting)
	PORT_DIPSETTING(      0x0000, "4" )
	PORT_DIPSETTING(      0x0010, "4" )
	PORT_DIPNAME( 0x0020, 0x0000, "Score Display Mode" )          PORT_DIPLOCATION("DSW3:6")      // 計分方式
	PORT_DIPSETTING(      0x0020, "Numbers" )                                                     // 數字
	PORT_DIPSETTING(      0x0000, "Circle Tiles" )                                                // 筒子
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR(Controls) )             PORT_DIPLOCATION("DSW3:7")      // 操作介面
	PORT_DIPSETTING(      0x0000, DEF_STR(Joystick) )                                             // 娛樂
	PORT_DIPSETTING(      0x0040, "Mahjong" )                                                     // 麻將
	PORT_DIPNAME( 0x0080, 0x0000, DEF_STR(Unknown) )              PORT_DIPLOCATION("DSW3:8")      // not defined in test mode
	PORT_DIPSETTING(      0x0080, DEF_STR(Off) )
	PORT_DIPSETTING(      0x0000, DEF_STR(On) )
	PORT_BIT( 0xff00, IP_ACTIVE_LOW, IPT_UNUSED ) // DSW6 shown in input test but not physically present
	//PORT_DIPUNUSED_DIPLOC( 0x0100, 0x0000, "DSW6:1")
	//PORT_DIPUNUSED_DIPLOC( 0x0200, 0x0000, "DSW6:2")
	//PORT_DIPUNUSED_DIPLOC( 0x0400, 0x0000, "DSW6:3")
	//PORT_DIPUNUSED_DIPLOC( 0x0800, 0x0000, "DSW6:4")
	//PORT_DIPUNUSED_DIPLOC( 0x1000, 0x0000, "DSW6:5")
	//PORT_DIPUNUSED_DIPLOC( 0x2000, 0x0000, "DSW6:6")
	//PORT_DIPUNUSED_DIPLOC( 0x4000, 0x0000, "DSW6:7")
	//PORT_DIPUNUSED_DIPLOC( 0x8000, 0x0000, "DSW6:8")
INPUT_PORTS_END

static INPUT_PORTS_START( hgly )
	// Mahjong keyboard controls:
	// A           Hold Reel 1  Stop Reel 1
	// B           Hold Reel 2  Stop Reel 2
	// C           Hold Reel 3  Stop Reel 3
	// Start       Start        Stop All Reels  Take Score
	// Bet         Bet
	// Take Score                               Double Up × 2  Big
	// Double Up                                Double Up × 1
	// Big                                      Double Up × ½  Small
	// Small                                    Take Score
	// There seems to be no Show Odds control in mahjong keyboard mode.
	// Counters are credit in, key-in, credit out, key-out
	GMS_MAHJONG_KEYBOARD("DSW3", 0x0040, 0x0040)

	PORT_MODIFY("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )         PORT_NAME("Start / Stop All")         PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)  // also functions as Take Score
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )                                           PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_SLOT_STOP_ALL )  PORT_NAME("Show Odds")                PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )                                           PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )                                           PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_GAMBLE_BET )                                           PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )                                          PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)

	PORT_MODIFY("IN2")
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )    PORT_NAME(u8"Double Up × 1")          PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )                                              PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )    PORT_NAME(u8"Double Up × 2 / Big")    PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )     PORT_NAME(u8"Double Up × ½ / Small")  PORT_CONDITION("DSW3", 0x0040, NOTEQUALS, 0x0040)
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	PORT_INCLUDE( hgly_dip_sw )
INPUT_PORTS_END

static INPUT_PORTS_START( sglc )
	// similar to hgly, but lacks mahjong keyboard support and some settings are different
	// also uses simplified Chinese characters in settings display (hgly uses traditional characters)
	// TODO: confirm double-up game controls when the game becomes playable

	PORT_START("COUNTERS")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_OUTPUT )        PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<1>)) // key-in
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_OUTPUT )        PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<0>)) // coin in
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_OUTPUT )        PORT_WRITE_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::motor_w))
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_OUTPUT )        PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<3>)) // key-out
	PORT_BIT( 0x0020, IP_ACTIVE_HIGH, IPT_OUTPUT )        PORT_WRITE_LINE_MEMBER(FUNC(gms_base_state::counter_w<2>)) // coin out

	PORT_START("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_SERVICE )        PORT_NAME(DEF_STR(Test))
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START1 )         PORT_NAME("Start / Stop All")         // also functions as Take Score
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_SLOT_STOP2 )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_SLOT_STOP_ALL )  PORT_NAME("Show Odds")
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_SLOT_STOP1 )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_SLOT_STOP3 )
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0200, IP_ACTIVE_LOW, IPT_GAMBLE_BET )
	PORT_BIT( 0x0400, IP_ACTIVE_LOW, IPT_GAMBLE_TAKE )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_GAMBLE_BOOK )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_MEMORY_RESET )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_GAMBLE_KEYIN )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_GAMBLE_D_UP )    PORT_NAME(u8"Double Up × 1")
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_GAMBLE_HIGH )    PORT_NAME(u8"Double Up × 2 / Big")
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_GAMBLE_LOW )     PORT_NAME(u8"Double Up × ½ / Small")
	PORT_BIT( 0x0100, IP_ACTIVE_LOW, IPT_GAMBLE_PAYOUT )
	PORT_BIT( 0x0600, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x0800, IP_ACTIVE_LOW, IPT_GAMBLE_KEYOUT )
	PORT_BIT( 0x1000, IP_ACTIVE_LOW, IPT_CUSTOM )         PORT_READ_LINE_DEVICE_MEMBER("hopper", FUNC(hopper_device::line_r))
	PORT_BIT( 0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x8000, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("eeprom", FUNC(eeprom_serial_93cxx_device::do_read)) // for ready polling only

	PORT_INCLUDE( hgly_dip_sw )

	PORT_MODIFY("DSW1")
	PORT_DIPNAME( 0x0e00, 0x0000, "Jackpot Limit" )                      PORT_DIPLOCATION("DSW4:2,3,4")  // 破台限制
	PORT_DIPSETTING(      0x0200, "1,000" )
	PORT_DIPSETTING(      0x0400, "2,000" )
	PORT_DIPSETTING(      0x0600, "5,000" )
	PORT_DIPSETTING(      0x0800, "10,000" )
	PORT_DIPSETTING(      0x0a00, "20,000" )
	PORT_DIPSETTING(      0x0000, "30,000" )
	PORT_DIPSETTING(      0x0c00, "50,000" )
	PORT_DIPSETTING(      0x0e00, "90,000" )
	PORT_DIPNAME( 0x3000, 0x0000, "Credit Limit" )                       PORT_DIPLOCATION("DSW4:5,6")    // 进分上限
	PORT_DIPSETTING(      0x1000, "1,000" )
	PORT_DIPSETTING(      0x2000, "3,000" )
	PORT_DIPSETTING(      0x0000, "5,000" )
	PORT_DIPSETTING(      0x3000, "10,000" )

	PORT_MODIFY("DSW2")
	PORT_DIPNAME( 0x0020, 0x0000, "Minimum Bet for Shuai/Shuai/Shuai" )  PORT_DIPLOCATION("DSW2:6")      // 帥帥帥最小押分
	PORT_DIPSETTING(      0x0000, "32" )
	PORT_DIPSETTING(      0x0020, "64" )
	PORT_DIPNAME( 0x0080, 0x0000, "Initial Bing/Bing/Bing Points" )      PORT_DIPLOCATION("DSW2:8")      // 兵兵兵起始分
	PORT_DIPSETTING(      0x0080, "500" )
	PORT_DIPSETTING(      0x0000, "1000" )

	PORT_MODIFY("DSW3")
	PORT_DIPNAME( 0x0003, 0x0000, "Minimum Bet" )                        PORT_DIPLOCATION("DSW3:1,2")    // 最小押分
	PORT_DIPSETTING(      0x0001, "4" )
	PORT_DIPSETTING(      0x0000, "8" )
	PORT_DIPSETTING(      0x0002, "16" )
	PORT_DIPSETTING(      0x0003, "32" )
	PORT_DIPNAME( 0x000c, 0x0000, "Maximum Bet" )                        PORT_DIPLOCATION("DSW3:3,4")    // 最大押分
	PORT_DIPSETTING(      0x0000, "50" )
	PORT_DIPSETTING(      0x0004, "100" )
	PORT_DIPSETTING(      0x0008, "200" )
	PORT_DIPSETTING(      0x000c, "360" )
	PORT_DIPNAME( 0x0010, 0x0000, "Bet Increment" )                      PORT_DIPLOCATION("DSW3:5")      // 每次押分
	PORT_DIPSETTING(      0x0000, "1" )
	PORT_DIPSETTING(      0x0010, "4" )
	PORT_DIPNAME( 0x0040, 0x0000, DEF_STR(Controls) )                    PORT_DIPLOCATION("DSW3:7")      // 操作介面  (only one setting)
	PORT_DIPSETTING(      0x0000, DEF_STR(Joystick) )                                                    // 娱乐
	PORT_DIPSETTING(      0x0040, DEF_STR(Joystick) )                                                    // 娱乐
INPUT_PORTS_END


static const gfx_layout rbmk32_layout =
{
	8,32,
	RGN_FRAC(1,1),
	4,
	{ 0,1,2,3 },
	{ 4,0,12,8,20,16,28,24},
	{ 0*32, 1*32, 2*32, 3*32, 4*32, 5*32, 6*32, 7*32, 8*32, 9*32, 10*32, 11*32, 12*32, 13*32, 14*32, 15*32,
		16*32, 17*32, 18*32, 19*32, 20*32, 21*32, 22*32, 23*32, 24*32, 25*32, 26*32, 27*32, 28*32, 29*32, 30*32, 31*32 },
	32*32
};

static const gfx_layout magslot32_layout =
{
	8,32,
	RGN_FRAC(1,1),
	8,
	{ 8, 9, 10, 11, 0, 1, 2, 3 },
	{ 4, 0, 20, 16, 36, 32, 52, 48,
	64+4, 64+0, 64+20, 64+16, 64+36, 64+32, 64+52, 64+48},
	{ STEP32(0,8*8) },
	32*64
};

const gfx_layout gfx_8x8x4_packed_smatch03 = // TODO: not correct
{
	8,8,
	RGN_FRAC(1,1),
	4,
	{ STEP4(0,1) },
	{ 2*4, 3*4, 0*4, 1*4, 6*4, 7*4, 4*4, 5*4 },
	{ STEP8(0,4*8) },
	8*8*4
};


static GFXDECODE_START( gfx_rbmk )
	GFXDECODE_ENTRY( "gfx1", 0, rbmk32_layout,            0x0, 32  )
	GFXDECODE_ENTRY( "gfx2", 0, gfx_8x8x4_packed_lsb,   0x100, 16  )
GFXDECODE_END

static GFXDECODE_START( gfx_magslot )
	GFXDECODE_ENTRY( "gfx1", 0, magslot32_layout,         0x000, 32  )
	GFXDECODE_ENTRY( "gfx2", 0, gfx_8x8x4_packed_lsb,     0x100, 16  )
	GFXDECODE_ENTRY( "gfx3", 0, gfx_8x8x4_packed_lsb,     0x400, 16  )
GFXDECODE_END

static GFXDECODE_START( gfx_smatch03 ) // TODO
	GFXDECODE_ENTRY( "gfx1", 0, gfx_8x8x4_packed_smatch03, 0x000, 16  )
	GFXDECODE_ENTRY( "gfx2", 0, gfx_8x8x4_packed_smatch03, 0x100, 16  )
GFXDECODE_END


// everything the two families have in common. The caller sets the program map.
void gms_base_state::base_config(machine_config &config)
{
	M68000(config, m_maincpu, 22_MHz_XTAL / 2);
	m_maincpu->set_vblank_int("screen", FUNC(gms_base_state::irq1_line_hold));

	GFXDECODE(config, m_gfxdecode, m_palette, gfx_rbmk);

	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(58);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(0));
	screen.set_size(64*8, 32*8);
	screen.set_visarea(0*8, 64*8-1, 0*8, 32*8-1);
	screen.set_screen_update(FUNC(gms_base_state::screen_update));
	screen.set_palette(m_palette);

	PALETTE(config, m_palette).set_format(palette_device::xBGR_555, 0x800);

	EEPROM_93C46_16BIT(config, m_eeprom).set_do_tristate(0);

	HOPPER(config, "hopper", attotime::from_msec(50));

	SPEAKER(config, "speaker", 2).front();

	OKIM6295(config, m_oki, 22_MHz_XTAL / 20, okim6295_device::PIN7_HIGH); // pin 7 not verified, but seems to match recordings
	m_oki->add_route(ALL_OUTPUTS, "speaker", 0.47, 0);
	m_oki->add_route(ALL_OUTPUTS, "speaker", 0.47, 1);
}

void gms_mcu_state::rbmk(machine_config &config)
{
	base_config(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &gms_mcu_state::rbmk_mem);

	AT89C4051(config, m_mcu, 14.318181_MHz_XTAL); // clock input marked on the board
	m_mcu->set_addrmap(AS_DATA, &gms_mcu_state::mcu_data);

	m_mcu->port_out_cb<1>().set(FUNC(gms_mcu_state::mcu_port1_w));
	m_mcu->port_out_cb<2>().set(FUNC(gms_mcu_state::mcu_port2_w));
	m_mcu->port_out_cb<3>().set(FUNC(gms_mcu_state::mcu_port3_w));
	m_mcu->port_in_cb<3>().set(FUNC(gms_mcu_state::mcu_port3_r));

	// The chip is marked 'K-666' on the 6899-B boards and 'KS8001' on the 9899-B
	// ones, but both markings are a YM3812: the MCU drives it with OPL2 registers,
	// including 0xbd, which a YM2151 does not have.
	YM3812(config, m_ym3812, 22_MHz_XTAL / 8);
	m_ym3812->add_route(ALL_OUTPUTS, "speaker", 0.60, 0);
	m_ym3812->add_route(ALL_OUTPUTS, "speaker", 0.60, 1);
}

void gms_mcu_state::rbspm(machine_config &config)
{
	rbmk(config);
	m_maincpu->set_addrmap(AS_PROGRAM, &gms_mcu_state::rbspm_mem);

	// disabled because its code dump is unusable, see the ROM definition
	PIC16F84(config, m_pic, 4'000'000).set_disable(); // TODO: verify clock
	m_pic->read_a().set(FUNC(gms_mcu_state::pic_porta_r));
	m_pic->write_a().set(FUNC(gms_mcu_state::pic_porta_w));
	m_pic->read_b().set(FUNC(gms_mcu_state::pic_portb_r));
	m_pic->write_b().set(FUNC(gms_mcu_state::pic_portb_w));
}

void gms_mcu_state::ssanguoj(machine_config &config)
{
	rbmk(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &gms_mcu_state::ssanguoj_mem);

	m_mcu->set_disable(); // undumped internal ROM
}

void gms_prot_customs_state::super555(machine_config &config)
{
	base_config(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &gms_prot_customs_state::super555_mem);

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	GMS_STRING(config, m_string, 0);

	GMS_ALU(config, m_alu, 0);
	m_alu->set_eeprom(m_eeprom);
	m_alu->set_string(m_string);
}

void gms_3layers_state::magslot(machine_config &config)
{
	super555(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &gms_3layers_state::magslot_mem);

	m_gfxdecode->set_info(gfx_magslot);
}

void gms_prot_customs_state::smatch03(machine_config &config)
{
	super555(config);

	m_maincpu->set_addrmap(AS_PROGRAM, &gms_prot_customs_state::smatch03_mem);

	m_gfxdecode->set_info(gfx_smatch03);

	m_alu->set_id(0x6000);
}

template <uint16_t Id>
void gms_prot_customs_state::super555_id(machine_config &config)
{
	super555(config);

	m_alu->set_id(Id);
}

template <uint8_t Status>
void gms_prot_customs_state::super555_status(machine_config &config)
{
	super555(config);

	m_alu->set_status(Status);
}

// hgly, tbss and sjms, whose handshake chip answers command 0xa8 with 0x66 instead
// of 0x88

void gms_prot_customs_state::hgly(machine_config &config)
{
	super555_id<0x0001>(config);

	m_handshake_answer = 0x66;
}

void gms_prot_customs_state::tbss(machine_config &config)
{
	super555_status<0x74>(config);

	m_handshake_answer = 0x66;
}

template <uint16_t Id>
void gms_3layers_state::magslot_id(machine_config &config)
{
	magslot(config);

	m_alu->set_id(Id);
}

template <uint8_t Status>
void gms_3layers_state::magslot_status(machine_config &config)
{
	magslot(config);

	m_alu->set_status(Status);
}


// 实战麻将王 (Shízhàn Májiàng Wáng)
ROM_START( rbmk )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "p1.u64", 0x00000, 0x80000, CRC(83b3c505) SHA1(b943d7312dacdf46d4a55f9dc3cf92e291c40ce7) )

	ROM_REGION( 0x1000, "mcu", 0 ) // protected MCU?
	// This decap differs from the rbspm one in exactly two bytes, and both differences
	// are a single bit, which points at read errors rather than at a different build:
	//   0728: FEh here, FFh in rbspm. It is the terminator the packet reader at 0x708
	//         compares against, and the 68000 sends FFh, so with FEh reception never
	//         completes and the MCU never leaves the loop at 0x688.
	//   0812: LJMP 095Fh here, LJMP 094Fh in rbspm (the byte at 0814). The rest of the
	//         code is identical so the layout must be too, and 094Fh is a RET that
	//         this same firmware already jumps to from 094Ch, while 095Fh lands in the
	//         middle of the routine at 0950h.
	// The rbspm dump looks like the good one, so both bytes are set to its values
	// until a clean read of this chip turns up.
	ROM_LOAD( "89c51.bin", 0x0000, 0x1000, BAD_DUMP CRC(c6d58031) SHA1(5c61ce4eef1ef29bd870d0678bdba24e5aa43eae) )
	ROM_FILL( 0x0728, 1, 0xff )
	ROM_FILL( 0x0814, 1, 0x4f )

	ROM_REGION( 0x20000, "mcu_data", 0 )
	ROM_LOAD( "b1.u72", 0x00000, 0x20000,  CRC(1a4991ac) SHA1(523b58caa21b4a073c664c076d2d7bb07a4253cd) )

	ROM_REGION( 0x040000, "oki", 0 )
	ROM_LOAD( "s1.u83", 0x00000, 0x40000, CRC(44b20e47) SHA1(54691af73aa5d20f9a9afe145447ef1cf34c9a0c) )

	ROM_REGION( 0x100000, "gfx1", 0 ) // 8x32 tiles, lots of girls etc.
	ROM_LOAD( "a1.u41", 0x00000, 0x100000,  CRC(1924de6b) SHA1(1a72ee2fd0abca51893f0985a591573bfd429389) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 ) // 8x8 tiles? cards etc
	ROM_LOAD( "t1.u39", 0x80000, 0x80000, CRC(adf67429) SHA1(ab03c7f68403545f9e86a069581dc3fc3fa6b9c4) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file. Read 113054 in and 26928 out
	ROM_LOAD16_WORD_SWAP( "93c46.u51", 0x00, 0x080, BAD_DUMP CRC(079b0a82) SHA1(b38b8440c50500d66887b6d8be0f0ae6cea5a04a) )
ROM_END

/*
实战頂凰麻雀 (Shízhàn Dǐng Huáng Máquè)
Gameplay videos:
http://youtu.be/pPk-6N1wXoE
http://youtu.be/VGbrR7GfDck
*/

ROM_START( rbspm ) // PCB NO.6899-B
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "mj-dfmj-p1.bin", 0x00000, 0x80000, CRC(8f81f154) SHA1(50a9a373dec96b0265907f053d068d636bdabd61) )

	ROM_REGION( 0x1000, "mcu", 0 ) // protected MCU
	ROM_LOAD( "mj-dfmj_at89c51.bin", 0x0000, 0x1000, CRC(c6c48161) SHA1(c3ecf998820d758286b18896ff7860221dd0cf43) ) // decapped

	// The code dump is unusable: every word whose address ends in 0xf reads back as
	// zero, 264 zero words out of 1024 of which 69 sit between two valid instructions.
	// One of them is at 0x01f, where the BSF EECON1,RD of the first EEPROM read should
	// be, so the PIC cannot even read its own configuration byte and spins forever in
	// the write loop at 0x335. Needs redumping.
	ROM_REGION16_LE( 0x4280, "pic", ROMREGION_ERASEFF ) // pic was populated on this board
	ROM_LOAD( "c016_pic16f84_code.bin", 0x0000, 0x0800, BAD_DUMP CRC(1eb5cd2b) SHA1(9e747235e39eaea337f9325fa55fbfec1c03168d) )
	ROM_LOAD( "c016_pic16f84_data.bin", 0x4200, 0x0080, BAD_DUMP CRC(ee882e11) SHA1(aa5852a95a89b17270bb6f315dfa036f9f8155cf) )

	ROM_REGION( 0x20000, "mcu_data", 0 )
	ROM_LOAD( "mj-dfmj-2.2-xx.bin", 0x00000, 0x20000,  CRC(58a9eea2) SHA1(1a251e9b049bc8dafbc0728b3d876fdd5a1c8dd9) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "mj-dfmj-2.2-s1.bin", 0x00000, 0x80000, CRC(2410bb61) SHA1(54e258e4af089841a63e45f25aad70310a28d76b) )  // 1st and 2nd half identical

	ROM_REGION( 0x80000, "gfx1", 0 ) // 8x32 tiles, lots of girls etc.
	ROM_LOAD( "mj-dfmj-4.2-a1.bin", 0x00000, 0x80000,  CRC(b0a3a866) SHA1(cc950532160a066fc6ce427f6df9d58ee4589821) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 ) // 8x8 tiles? cards etc
	ROM_LOAD( "mj-dfmj-4.8-t1.bin", 0x80000, 0x80000, CRC(2b8b689d) SHA1(65ab643fac1e734af8b3a86caa06b532baafa0fe) )

	ROM_REGION16_BE( 0x80, "eeprom", ROMREGION_ERASEFF )
	ROM_LOAD( "93c46.u51", 0x00, 0x80, NO_DUMP )
ROM_END


ROM_START( ssanguoj )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "sgc-pro_8.9_4af0.u64", 0x00000, 0x80000, CRC(c779e5c4) SHA1(d6c4833e4e2b3f8af1b7cf38fb4eef879259f214) )

	ROM_REGION( 0x1000, "mcu", 0 ) // protected MCU
	// this one seems to be different than the ones in rbmk and rbspm
	ROM_LOAD( "at89c51.bin", 0x0000, 0x1000, NO_DUMP )

	ROM_REGION( 0x20000, "mcu_data", 0 )
	ROM_LOAD( "scg-m1.u72", 0x00000, 0x20000, CRC(9ad7be80) SHA1(c5d3a55520173662034650a4a8458200f47e76ac) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "mje2bf-s1.u83", 0x00000, 0x80000, CRC(dabb41a1) SHA1(ad809d8a4d5362a02b3ca49a75278943a824df1e) ) // 1ST AND 2ND HALF IDENTICAL

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "99a-a02_m5042j-a1.u41", 0x000000, 0x100000,  CRC(4b0823f4) SHA1(69e5448a9fe06430625c7c407ff4a7fd5b58d445) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "sgc-t1.u39", 0x80000, 0x80000, CRC(50776a8f) SHA1(141bd23fc237a0e8d31ae0504ea2b9cf39859319) )

	ROM_REGION16_BE( 0x80, "eeprom", ROMREGION_ERASEFF )
	ROM_LOAD( "93c46.u51", 0x00, 0x80, NO_DUMP )
ROM_END


ROM_START( super555 ) // GMS branded chips: A66, A68, M06
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "super555-v1.5e-0d9b.u64", 0x00000, 0x80000, CRC(9a9c16cc) SHA1(95609dbd45feb591190a2b62dee8846cdcec3462) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "pk-s1-s06.u83", 0x00000, 0x80000, CRC(e329b9ce) SHA1(9fc31daaacc7b3a1a1cf99ab30035021b7cbb78f) )

	ROM_REGION( 0x80000, "gfx1", 0 )
	ROM_LOAD( "pk-a1-a09.u41", 0x00000, 0x80000, CRC(f48e74bd) SHA1(68e2a0384964e04c526e4002ffae5fa4f2835d66) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "super555-t1-e67d.u39", 0x80000, 0x80000,  CRC(ee092a9c) SHA1(4123d45d21ca60b0d38f36f59353c56d4fdfcddf) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "93c46.u138", 0x00, 0x080, BAD_DUMP CRC(222702c6) SHA1(373f34a7627bbee59f7ddbfef193f0e1c65f0773) )
ROM_END


ROM_START( sball2k1 ) // GMS branded chips: A66, A68, no stickers on ROMs
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "p1.u64", 0x00000, 0x80000, CRC(148fde1d) SHA1(4e846939d66bebb9a40b5a8a8d2b4c8b9ecdac4e) ) // M27C4002, 1xxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION( 0x040000, "oki", 0 )
	ROM_LOAD( "s1.u83", 0x00000, 0x20000, BAD_DUMP CRC(f668dc38) SHA1(b9ff20bd3675f591a46d71f7d7599a1005abc0b6) ) // TMS27C010A, proved difficult to dump, marked as bad as precaution

	ROM_REGION( 0x80000, "gfx1", ROMREGION_ERASE00 )
	// not populated

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "a1.u41", 0x80000, 0x20000,  CRC(8567a2f7) SHA1(18f187fb533a23fbb554b941361c9d3b03d1c0ce) ) // D27010

	ROM_REGION16_BE( 0x80, "eeprom", ROMREGION_ERASEFF )
	ROM_LOAD( "93c46.u138", 0x00, 0x80, NO_DUMP )
ROM_END


/*******************************************************************
Sān Sè Cáishén (三色財神), GMS, 1999
Hardware Info by Guru
---------------------

M3-16-V3 89-01-A2
GAME MASTER SYSTEM CO.,LTD.
|-------------------------------------------------|
|         A1      T1     6116 6116                |
|                    6116         |-------| 18CV8 |
|                        6116 6116|       |       |
|-|                               |GMS-A68|  22MHz|
  |                               |       |       |
|-|                               |-------|       |
|                                      14.31818MHz|
|1      6116 6116                                 |
|8                                        |----|  |
|W                  |-----|               |M05 |  |
|A      SW1   SW3   |99A-A1  93C46        |----|  |
|Y         SW2  SW4 |A66  |    |-------|          |
|-|                 |-----|    |       |    62256 |
  |                            |68HC000|    62256 |
|-|  6295                      |FN16   |   P1     |
|          S1        TLP521    |-------|          |
|10  VOL             TLP521                       |
|WA      7805 T518B  TLP521                       |
|  uPC1241H          TLP521                   BATT|
|-|           JAMMA        |--|            SW5    |
  |------------------------|  |-------------------|
Notes:
    68HC000 - Motorola MC68HC000FN16 CPU. Clock 11.0MHz [22/2]
       6295 - OKI M6295 4-Channel ADPCM Voice Synthesis LSI. Clock input 1.100MHz [22/20]. Pin 7 HIGH
       6116 - 2kB x8-bit SRAM
      62256 - 32kB x8-bit SRAM (both battery-backed)
 99A-A1 A66 - GMS Custom PLCC44 Chip (CPLD)
        M05 - GMS Custom PLCC68 Chip (CPLD)
    GMS-A68 - GMS Custom PLCC44 Chip (CPLD)
     TLP521 - Toshiba TLP521 Photocoupler
   uPC1241H - NEC uPC1241H Audio Power Amp
       7805 - LM7805 5V Linear Regulator
      18CV8 - GAL18CV8 PLD
      93C46 - Atmel AT93C46 EEPROM
      T518B - Mitsumi PST518B Master Reset IC (TO92)
      SW1-4 - 8-position DIP Switch
        SW5 - Reset/Clear Switch
        VOL - Volume Pot
       BATT - CR2032 3V Lithium Battery
         P1 - 27C4096 EPROM (main program)
         S1 - 23C4000 mask ROM (oki samples)
      A1/T1 - 23C8000 mask ROM (gfx)

*******************************************************************/

ROM_START( sscs )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "p1_7177.u64", 0x00000, 0x80000, CRC(687ad5c8) SHA1(176a635753243882933e8db1aebcde142dc611f9) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "s1_sh-s1-s08.u83", 0x00000, 0x80000, CRC(9112ece2) SHA1(0ec9859b8925cdda2edfb93c8fc0d747933b365f) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "a1_bj-a1-a06.u41", 0x000000, 0x100000, CRC(f758d95e) SHA1(d1da16f3ef618a8c1118784bdc39dd93acf86aff) )

	ROM_REGION( 0x100000, "gfx2", 0 )
	ROM_LOAD( "t1_a11u-t07d.u39", 0x000000, 0x100000, CRC(f0ecbc72) SHA1(536288d21a5720111cb3392c974ee5ccdc4a2c6b) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(762e3a84) SHA1(afe829cd887204099fe183be38abad5df976da20) )
ROM_END

ROM_START( sscs0118 ) // GMS PCB NO: 99-6-8, ROM stickers mostly scratched off / unreadable
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "rom.u64", 0x00000, 0x80000, CRC(0e06a519) SHA1(8b1f0dbfa57415e2d8fd06ed9a8c57e58409ad32) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "u83", 0x00000, 0x80000, CRC(9112ece2) SHA1(0ec9859b8925cdda2edfb93c8fc0d747933b365f) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "a1_049d.u41", 0x000000, 0x100000, CRC(f758d95e) SHA1(d1da16f3ef618a8c1118784bdc39dd93acf86aff) )

	ROM_REGION( 0x100000, "gfx2", 0 )
	ROM_LOAD( "u39", 0x000000, 0x100000, CRC(f0ecbc72) SHA1(536288d21a5720111cb3392c974ee5ccdc4a2c6b) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(8b9b36cf) SHA1(56112bcf29dad69f7372f8a5fa1345fa4181046f) )
ROM_END

// Basically same PCB as magslot, but with only 1 dip bank. Most labels have been covered with other labels with 'TETRIS' hand-written
// GMS-branded chips: A66, A89, A201, A202. Not populated: M88
ROM_START( sc2in1 )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "u64", 0x00000, 0x80000, CRC(c0ad5df0) SHA1(a51f30e76493ea9fb5313c0064dac9a2a4f70cc3) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "u83", 0x00000, 0x80000, CRC(d7ff589b) SHA1(38e61dd7509862dec1299708da8785d1df713fe9) )

	ROM_REGION( 0x200000, "gfx1", 0 )
	ROM_LOAD( "u178", 0x000000, 0x200000,  CRC(eaceb446) SHA1(db312f555e060eea6450f506cbbdca8874a05d58) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "u41", 0x80000, 0x40000, CRC(9ea462f7) SHA1(8cec497691f0121693a482b452ddf7a7dcedaf87) )

	ROM_REGION( 0x80000, "gfx3", 0 )
	ROM_LOAD( "u169", 0x00000, 0x80000, CRC(f442fa70) SHA1(d06a84080e0196e1917b6f942adc29f97314be58) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "is93c46.u136", 0x00, 0x080, BAD_DUMP CRC(d7d6b1c8) SHA1(e47e9af0e22088d276d893995491ed91de578906) )
ROM_END

ROM_START( jinpaish ) // some of the labels were partly unreadable, all labels have 金牌 梭哈 before what's reported below
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "0922_1a59.u64", 0x00000, 0x80000, CRC(e0d9d814) SHA1(f3c9adabdfe517c2b944a82b36483af1088819b4) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "s1_dce4.u83", 0x00000, 0x80000, BAD_DUMP CRC(e236a02d) SHA1(21361739c2d9b62249dfccc176638a6f375c313c) ) // same as cots??? label seems original, but sounds are clearly wrong

	ROM_REGION( 0x200000, "gfx1", 0 )
	ROM_LOAD( "a1.u178", 0x000000, 0x200000, CRC(eaceb446) SHA1(db312f555e060eea6450f506cbbdca8874a05d58) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "t1_9269.u39", 0x80000, 0x80000, CRC(b87f62c0) SHA1(108c32271fb4802aec0606ff70d10be4fb0846bd) )

	ROM_REGION( 0x80000, "gfx3", 0 )
	ROM_LOAD( "u1_2b6_.u169", 0x00000, 0x80000, CRC(31cdca7c) SHA1(eb60bc85408ecfc40dabac2b11f3d9bfc5467d3e) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "is93c46.u136", 0x00, 0x080, BAD_DUMP CRC(c71c16f5) SHA1(eb97e3ea44edce1298901468a3933645820dea62) )
ROM_END

ROM_START( baile ) // all labels have 百乐 before what's reported below
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "2005_v3.2_918a.u64", 0x00000, 0x80000, CRC(f1d01a43) SHA1(a36af064cf45261d360bf3c8abc9c7a919fe40c0) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "2005_s1_78ac.u83", 0x00000, 0x80000, CRC(ab51ca24) SHA1(a867b52af2938779c83f4d5a24bc99ec7c2bf90e) )

	ROM_REGION( 0x200000, "gfx1", 0 )
	ROM_LOAD( "2005_a1_1a5e.u178", 0x000000, 0x200000, CRC(0e338aeb) SHA1(8c645b0658bbbbd53bab7d769723abe08eee7acd) ) // 1xxxxxxxxxxxxxxxxxxxx = 0xFF

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "2005_t1_20cb.u39", 0x80000, 0x80000, CRC(bdb9a0d3) SHA1(0e8f675d244e7fe2eada90d02e836afc0e2840ca) )

	ROM_REGION( 0x20000, "gfx3", 0 )
	ROM_LOAD( "2005_u1_7fe2.u169", 0x00000, 0x20000, CRC(d6216c9d) SHA1(693c6cd44e5d74f372ee3c8e5a0b1bd59f42bf22) )
ROM_END

ROM_START( yyhm ) // some of the labels were partly unreadable, all have 鸳鸯蝴蝶梦 before what's reported below
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "8a_9___.u64", 0x00000, 0x80000, CRC(ed1572fd) SHA1(d9bddc105b1c4eaa22226785d12152a058f283e6) )

	ROM_REGION( 0x80000, "oki", 0 )
	ROM_LOAD( "s1_f___.u83", 0x00000, 0x80000, CRC(beaf22fb) SHA1(cccb547360a6b694bc3c976406ad36a5b7cc785d) )

	ROM_REGION( 0x200000, "gfx1", 0 )
	ROM_LOAD( "a1_c___.u178", 0x000000, 0x200000, CRC(a8e8aad5) SHA1(7576549fc23d5863d0affc27717492199bda2a6f) ) // 1xxxxxxxxxxxxxxxxxxxx = 0xFF

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "t1_aabe.u39", 0x80000, 0x80000, CRC(767bc6c3) SHA1(c1ccd6940e00c82278030a2c0875c411f1a0c1af) )

	ROM_REGION( 0x40000, "gfx3", 0 )
	ROM_LOAD( "u1_333a.u169", 0x00000, 0x40000, CRC(4ceec182) SHA1(6c43db0ccf8f6c9c4350b072ebe7101cfbb1763f) ) // 1xxxxxxxxxxxxxxxxx = 0xFF
ROM_END


// the PCB is slightly different from the others, both layout-wise and component-wise, but it's mostly compatible. It seems to use one more GFX layer and not to have the 89C51.
// GMS-branded chips: A66, A89, A201, A202. Not populated: M88
ROM_START( magslot ) // All labels have SLOT canceled with a black pen. No sum matches the one on label.
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "magic 1.0c _ _ _ _.u64", 0x00000, 0x80000, CRC(84544dd7) SHA1(cf10ad3373c2f35f5fa7986be0865f760a454c28) ) // no sum on label, 1xxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "magic s1.0c ba8d.u83", 0x00000, 0x80000, CRC(46df3564) SHA1(6b740ca1fd839f7e7e35f097457e87d1260a6aaf) )

	ROM_REGION( 0x200000, "gfx1", 0 )
	ROM_LOAD( "magic a1.0c _ _ _ _.u178", 0x000000, 0x200000,  CRC(11028627) SHA1(80b38acab1cd12462d8fc36a9cdce5e5e76f6403) ) // no sum on label, 1xxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "magic t1.0c ec43.u41", 0x80000, 0x80000, CRC(18df608d) SHA1(753b8090e8fd89e50131a22259ef3280d7e6b282) )

	ROM_REGION( 0x40000, "gfx3", 0 )
	ROM_LOAD( "magic u1.0c f7f6.u169", 0x00000, 0x40000, CRC(582631d3) SHA1(92d1b767bc7ef15eed6dad599392c17620210678) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// Same defect as the sc2in1 dump: every non-zero word has both bytes identical
	// (ecec, 1d1d, 2a2a, 0202, 4545, eeee). The game copes, but it should be redumped.
	ROM_LOAD16_WORD_SWAP( "is93c46.u136", 0x00, 0x080, BAD_DUMP CRC(47ef702d) SHA1(269f3aff70cbf5144795b77953eb582d8c4da22a) )
ROM_END

/*
Creatures of the Sea
(c) 2005 ECM

GMS based 8-liner PCB

Major components:

  CPU: MC68HC00F16
Sound: OKI 6295
  OSC: 22.00MHz
EEPROM: ISSI 93C46
  DSW: 3 x 8-position switches
  BAT: 3.6v Varta battery

GMS branded chips:
 GMS-A201
 GMS-A202
 GMS-A89

GMS protection device labeled F.M.  200 (other COTS boards labeled FISHING M)

ROMs not labeled

the password to enter test mode is all Start
*/

ROM_START( cots )
	ROM_REGION( 0x80000, "maincpu", 0 )
	ROM_LOAD( "3.u64", 0x00000, 0x80000, CRC(5a1a70d8) SHA1(356d93edd6af4bef72c3d613059a6658c9342d28) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "cos_s1_.u83", 0x00000, 0x80000, CRC(e236a02d) SHA1(21361739c2d9b62249dfccc176638a6f375c313c) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "1_a1_.u41", 0x000000, 0x100000, CRC(0ca98ccd) SHA1(45f4c8a93d387f2790fee46c05597628ff238c2d) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "2_t1_.u39", 0x80000, 0x80000,  CRC(8c85dbc7) SHA1(c860949e5a61a4426b1409cefde9651c1d3a2765) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file. All-time counters read as zero
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(863d0b74) SHA1(875a299b51324c2475c0cf2058b77a29e47759e7) )
ROM_END

/*
BALL CHALLENGE
(c) 2002 TVE

GMS based 8-liner PCB

Major components:

  CPU: MC68HC00F16
Sound: OKI 6295
  OSC: 22.00MHz
EEPROM: ISSI 93C46
  DSW: 3 x 8-position switches
  BAT: 3.6v Varta battery

GMS branded chips:
 GMS-A201
 GMS-A202
 GMS-A89

GMS protection device labeled B.CHALLENGE

ROMs labeled as:

ST 27C4002 @ U64:
 B.CHALLENGE
 0607 C757

ST 27C4001 @ U39:
 B.CHALLENGE
 T1 F4CB

ST 27C801 @ U41:
 B.CHALLENGE
 A1 0179

ST 27C4001 @ U83:
 B.CHALLENGE
 S1 15EF
*/

ROM_START( ballch )
	ROM_REGION( 0x80000, "maincpu", 0 )
	ROM_LOAD( "b.challenge_0607_c757.u64", 0x00000, 0x80000, CRC(d7c507e0) SHA1(482c06afb1ffeae99d43a1f4f50cbcd5f231c9bf) ) // 1xxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "b.challenge_s1_15ef.u83", 0x00000, 0x80000, CRC(39c3bc0f) SHA1(1a0299f7774f7c95ee43858cf4f12b22eb652f02) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "b.challenge_a1_0179.u41", 0x000000, 0x100000, CRC(b3c49a74) SHA1(a828fd007443ee08ece0c4cad80bd4f84471bb49) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "b.challenge_t1_f4cb.u39", 0x80000, 0x80000,  CRC(a401072a) SHA1(f80ed4ef873393c36bb0446445bfb3a45e3efb97) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file
	ROM_LOAD( "93c46.u138", 0x00, 0x80, BAD_DUMP CRC(e0879e58) SHA1(77a2ff0310d8d7d4dac24636d7b39faccef4334f) )
ROM_END

/*
皇冠樂園 Huángguàn Lèyuán (Crown Amusement Park), GMS, 1999
超级大连庄 Chāojí Dà Liánzhuāng, GMS, 1999
Hardware info by Guru
---------------------

GMS PCB 98-9-1 for Huang Guan Le Yuan (this layout below)
GMS PCB 98-8-2 for Chao Ji Da Lian Zhuang. 99.9% same board with minor part shuffling.
   |---------|        |-------------------|
|--|  10WAY  |--------|      18WAY        |--------------|
|UPC1241H VOL                                 14.31818MHz|
|                            S2.U72  |-----|     A2.U22  |
|                      PAL   S1.U83  | GMS |     A1.U41  |
|                     M6295          | M06 |             |
|                                    |-----|             |
|            ULN2003                               6116  |
|J           ULN2003                 T518B         6116  |
|A           SW1                                   6116  |
|M                                                 6116  |
|M           SW2                                   6116  |
|A                                        PAL            |
|            SW3                |-------|                |
|                               |GMS-A69|                |
|            SW4                |QFP100 |                |
|                   6116        |       |        T2.U29  |
|                   6116        |-------|                |
|                                                T1.U39  |
|                   24L257      |-------|                |
|                   24L257      |  GMS  |                |
|         68000         22MHz   |99A-A1 |  93C46    7805 |
| BATT         P1.U64           |  A66  |                |
|-------------------------------|-------|----------------|
Notes:
        68000 - Motorola MC68000FN-10 CPU. Clock 11.0MHz [22/2]
         6116 - 2kB x8-bit SRAM
       24L257 - Winbond W24L257 Low Voltage 32kB x8-bit SRAM (both chips are battery-backed)
        M6295 - OKI M6295 4-Channel ADPCM Voice Synthesis LSI. Clock input 1.100MHz [22/20]. Pin 7 HIGH
       GMSM06 - 89C51 microcontroller (or some variant of it) rebadged 'GMS M06'.
                Clock input 14.31818MHz on pins 20 and 21 (clock pins match 89C51/89C52/8751/8051)
                Note game is fully playable without this chip so maybe it's being used for payout or similar functions?
        93C46 - 93C46 EEPROM. The DI / DO pins are connected to custom chip GMS-99A-A1 A66
      ULN2003 - ULN2003 7-Channel Darlington Transistor Array
        T518B - Mitsumi PST518B Master Reset IC (TO92)
        SW1-4 - 8-position DIP Switch
     uPC1241H - NEC uPC1241H Audio Power Amp
         7805 - LM7805 5V Linear Regulator
         BATT - 3.6V Ni-Cad Battery. Maintains power to both 24L257 RAMs when main power supply is off.
                Note there is a position for a memory reset switch but it's not populated.
           P1 - 27C4096 (Main PRG)
  A1/A2/T1/T2 - 27C020/27C040 or 2M/4M mask ROM (GFX)
           S1 - 27C040 or 4M mask ROM (OKI samples)
           S2 - Not populated
           A2 - Not populated on Chao Ji Da Lian Zhuang
           T2 - Not populated on Huang Guan Le Yuan
      GMS-A69 - Custom graphics chip (QFP100)
                On Huang Guan Le Yuan this is GMS-A68 (PLCC84)
      GMS-99A - PLCC44 custom chip. Seems to be different for each GMS game that uses this chip and is likely
                to be a microcontroller with internal ROM. When identically marked chips are swapped between
                these two games the POST reports an error with this chip. When the chip is swapped back to
                the correct board it works fine. The same chip was also swapped from San Se Caishen and also
                shows this chip with a POST error. This has been verified not to be an 8x51 or MX10EXA.
*/

ROM_START( hgly )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "p1.u64", 0x00000, 0x80000, CRC(047c59f8) SHA1(f0dd39add2d28e80628e621c8c7053bde312ccd5) ) // 1xxxxxxxxxxxxxxxxxx = 0x00

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "s1.u83", 0x00000, 0x80000, CRC(980ef3a3) SHA1(bf75e693ed25aa3ff704409491be7a399f7a9e08) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "a1.u41", 0x00000, 0x80000, CRC(179e85d6) SHA1(5224aced4769f1c7e43512650e5b67cc26210abe) )
	ROM_LOAD( "a2.u22", 0x80000, 0x80000, CRC(34f4449b) SHA1(797233bb9e8dcda7c07401414a3ed7f8a564e985) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00 )
	ROM_LOAD( "t1.u39", 0x80000, 0x80000, CRC(272945c8) SHA1(89db8e23c58b185c1b4e44f74bcfef9b8c0baa04) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file. Read 2350350 in and
	// 1493146 out. The separate meters in w[0x18] - w[0x1b] are checked somewhere and
	// clearing them stops the boot at 0x139c0 with error 0x0a, so they keep their value
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(5b68fd0c) SHA1(430e043a8df9cef47073d399f26930ade2343357) )
ROM_END

ROM_START( cjdlz )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "p1.u64", 0x00000, 0x80000, CRC(e3379fff) SHA1(913bdb0f8bc2545bcd94a5738ec9190d55485961) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "mj-s1-s03.u83", 0x00000, 0x80000, CRC(27cf4e44) SHA1(ee7f3fbc0c9cc777cc4f5ef730c30b952ad61fbf) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "mj-a1-a07.u41", 0x000000, 0x100000, CRC(868a9599) SHA1(53fc6d0169ee83e7f911f64b447e4fe7c9fe1f9d) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00)
	ROM_LOAD( "t2.u29",         0x00000, 0x40000, CRC(a7417ce3) SHA1(fb2a789169149f22af62d0c73cd2d652c7005f3e) )
	ROM_LOAD( "rmj-t1-t05.u39", 0x80000, 0x80000, CRC(30638e20) SHA1(8082b7616ef759823be4265e902b503d15916197) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x80, BAD_DUMP CRC(2e9fbb0a) SHA1(b5745d521c4416ee5b56875cbc9fd773c37e45f4) )
ROM_END

// 實戰 麻將王朝 (Shízhàn Májiàng Wángcháo)
ROM_START( smwc )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "u64", 0x00000, 0x80000, CRC(460f98fc) SHA1(6e5017ce3ea425a4c88aa7ac1c58dbd69f3e7971) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "mj-s1-s03.u83", 0x00000, 0x80000, CRC(27cf4e44) SHA1(ee7f3fbc0c9cc777cc4f5ef730c30b952ad61fbf) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "mj-a1-a07.u41", 0x000000, 0x100000, CRC(868a9599) SHA1(53fc6d0169ee83e7f911f64b447e4fe7c9fe1f9d) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00)
	ROM_LOAD( "u29",            0x00000, 0x20000, CRC(eecacec9) SHA1(006818d53ca941b6d57270d0279f689d76dd1a85) )
	ROM_LOAD( "rmj-t1-t05.u39", 0x80000, 0x80000, CRC(30638e20) SHA1(8082b7616ef759823be4265e902b503d15916197) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x80, BAD_DUMP CRC(1c075417) SHA1(f19f2d35167d94aca24304d5d2a4d02c64a70ee9) )
ROM_END

ROM_START( tbss )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "u64", 0x00000, 0x80000, CRC(98467613) SHA1(80e7db0dfacf48f3b4a4ec675b501f527def660e) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "bj-s1-s02.u83", 0x00000, 0x80000, CRC(831b021d) SHA1(ee2f13a4eb8e17a7d8328fa916d1c0bc0888384f) )

	ROM_REGION( 0x180000, "gfx1", 0 )
	ROM_LOAD( "bj-a1-a06.u41", 0x000000, 0x100000, CRC(f758d95e) SHA1(d1da16f3ef618a8c1118784bdc39dd93acf86aff) )
	ROM_LOAD( "9168a-m3.u19",  0x100000, 0x080000, CRC(34e651e1) SHA1(c4ca69f6b85d30a1f703c20b2b165a821d5d494c) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00)
	// u29 not populated
	ROM_LOAD( "u39", 0x80000, 0x80000, CRC(4be91081) SHA1(0a3691bb2c7b5ba7fb5617cb16aacecb2fa93519) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file. All-time counters read as zero
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x80, BAD_DUMP CRC(86354823) SHA1(b32b48a4e8c228ca00ac5fc0e3ed5635f1c9a991) )

	ROM_REGION16_BE( 0x10000, "nvram", 0 )
	// work RAM as the cold start leaves it, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "nvram", 0x00000, 0x10000, BAD_DUMP CRC(096ecfd7) SHA1(2ed47dc144a7356a55bf7572f217a125e3d1973d) )
ROM_END

// 神机妙算 (Shénjī Miàosuàn)
ROM_START( sjms )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "u64", 0x00000, 0x80000, CRC(da94db1f) SHA1(33463e88645aedb5551cf17ef1960b47a784deaa) ) // no label

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "bj-s1-s02.u83", 0x00000, 0x80000, CRC(831b021d) SHA1(ee2f13a4eb8e17a7d8328fa916d1c0bc0888384f) ) // same as tbss

	ROM_REGION( 0x180000, "gfx1", 0 )
	ROM_LOAD( "bj-a1-a06.u41", 0x000000, 0x100000, CRC(f758d95e) SHA1(d1da16f3ef618a8c1118784bdc39dd93acf86aff) ) // same as tbss

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00)
	// u29 not populated
	ROM_LOAD( "5.u39", 0x80000, 0x80000, CRC(6b07843c) SHA1(70c873828fcf7222f617eae0edd0cfb6b1218ba1) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// all-time counters zeroed, see the note at the top of the file. Read 266833 in and 144569 out
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(8eef006d) SHA1(751119ba09faee9188661008277b8a2b0e623835) )

	ROM_REGION16_BE( 0x10000, "nvram", 0 )
	// work RAM as the cold start leaves it, see the note at the top of the file
	ROM_LOAD16_WORD_SWAP( "nvram", 0x00000, 0x10000, BAD_DUMP CRC(f73b0994) SHA1(cbc1d0cd7f7cf2f8ff856079d3dbe74f6b130c77) )
ROM_END

// 三国列车 (Sānguó Lièchē)
ROM_START( sglc )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD( "v1_6_5010.u64", 0x00000, 0x80000, CRC(533f47e9) SHA1(343044532466c63cce65e250fadb7d296f597066) )

	ROM_REGION( 0x080000, "oki", 0 )
	ROM_LOAD( "s1_0_193c.u83", 0x00000, 0x80000, CRC(311602e4) SHA1(747f7e86352fdb52f6e9ca643dea776119fe5197) )

	ROM_REGION( 0x100000, "gfx1", 0 )
	ROM_LOAD( "a1_4m_5af8.u47", 0x000000, 0x080000, CRC(e1af2443) SHA1(48a863c867d0c82108478d6a2e7bac357eddb600) )
	ROM_LOAD( "a2_4m_c9c1.u22", 0x080000, 0x080000, CRC(27a5d76f) SHA1(d720c54930c442b5bf8b4b326c1529d964b8cfe3) )

	ROM_REGION( 0x100000, "gfx2", ROMREGION_ERASE00)
	// u29 not populated
	ROM_LOAD( "t1_0_6b65.u39", 0x80000, 0x80000, CRC(5c703544) SHA1(2bd10804f0a2df577e0494274e5f89ffba850393) )

	ROM_REGION16_BE( 0x80, "eeprom", 0 )
	// fabricated, see the note at the top of the file. All-time counters read as zero
	ROM_LOAD16_WORD_SWAP( "93c46.u136", 0x00, 0x080, BAD_DUMP CRC(f1ed69e1) SHA1(d0f6f5851eea702b8f3ac5a08f6196ce63ebd732) )
ROM_END


// TODO: move to separate driver.
// Usual standard components but much bigger GFX ROMs. 1 bank of 8 switches.
// Custom chips: GMS 99A-A1 A80, GMS-A202, GMS A203, 2x GMS M203
ROM_START( smatch03 )
	ROM_REGION( 0x80000, "maincpu", 0 ) // 68000 code
	ROM_LOAD16_WORD_SWAP( "v3_1_489dec.u49", 0x00000, 0x80000, CRC(ca2b5c51) SHA1(f1bab9e70fbd24a166a18cf8fdbbd70c2b1f3093) )

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "29f1610.u156", 0x000000, 0x200000, CRC(0f468d92) SHA1(dc5b639dee2063564927d6087819b19c7b1c928d) ) // 1ST AND 2ND HALF IDENTICAL

	ROM_REGION( 0x80000, "gfx1", 0 )
	ROM_LOAD( "a0_b026.u48", 0x00000, 0x80000, CRC(afdd022f) SHA1(d2c382ea89cdda9f44e748bab03514d6848a14c9) )

	ROM_REGION( 0x800000, "gfx2", 0 )
	ROM_LOAD( "29f1610.u158", 0x000000, 0x200000, CRC(fda672c7) SHA1(dce2856e061b52ad455fc0d3ae4492842334bc83) )
	ROM_LOAD( "29f1610.u159", 0x200000, 0x200000, CRC(524d2a35) SHA1(afd8ed8a5ac5c2ea3e5f19482a3625400540ef31) )
	ROM_LOAD( "29f1610.u160", 0x400000, 0x200000, CRC(c385018f) SHA1(ba0a81c465941b2ee8e69b0d8f2fba8e0e510b0e) )
	ROM_LOAD( "29f1610.u161", 0x600000, 0x200000, CRC(f2486028) SHA1(3bc6092dbd82b2038a46a404dd152e15bbc56fc7) )

	ROM_REGION16_BE( 0x80, "eeprom", ROMREGION_ERASEFF )
	ROM_LOAD( "93c46.u39", 0x00, 0x80, NO_DUMP )
ROM_END


// the following inits patch out MCU (AT89C51 or PIC) comms when there's no good MCU dump available

void gms_mcu_state::init_rbspm()
{
	uint16_t *rom = &memregion("maincpu")->as_u16();

	// HACK: 0x REPAIR
	rom[0x00520 / 2] = 0x600a;
	rom[0x00772 / 2] = 0x4e71;
	rom[0x00774 / 2] = 0x4e71;
	rom[0x1f1fc / 2] = 0x6000;
}

void gms_mcu_state::init_ssanguoj()
{
	uint16_t *rom = (uint16_t *)memregion("maincpu")->base();

	// HACK: patch protection check
	rom[0x2fc0 / 2] = 0x6000; // loops endlessly after ROM / RAM test
}

} // anonymous namespace


// mahjong
GAME( 1998, rbmk,     0,    rbmk,                  rbmk,     gms_mcu_state,          empty_init,    ROT0,  "GMS", "Shizhan Majiang Wang (Version 8.8)",                    MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING )
GAME( 1998, rbspm,    0,    rbspm,                 rbspm,    gms_mcu_state,          init_rbspm,    ROT0,  "GMS", "Shizhan Ding Huang Maque (Version 4.1)",                MACHINE_UNEMULATED_PROTECTION | MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING ) // stops during boot, patched for now: the PIC16F84 dump is unusable
GAME( 1998, ssanguoj, 0,    ssanguoj,              ssanguoj, gms_mcu_state,          init_ssanguoj, ROT0,  "GMS", "Shizhan Sanguo Ji Jiaqiang Ban (Version 8.9 980413)",   MACHINE_UNEMULATED_PROTECTION | MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING ) // stops during boot, patched for now: the MCU is undumped
GAME( 1998, smwc,     0,    super555_status<0x74>, cjdlz,    gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Shizhan Majiang Wangchao (Version 2.0)",                MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1999, cjdlz,    0,    super555_status<0x74>, cjdlz,    gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Chaoji Da Lianzhuang (Version 1.1)",                    MACHINE_IMPERFECT_GRAPHICS | MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 2005, yyhm,     0,    magslot_id<0x6000>,    yyhm,     gms_3layers_state,      empty_init,    ROT0,  "GMS", "Yuanyang Hudie Meng (Version 8.8A 2005-09-25)",         MACHINE_UNEMULATED_PROTECTION | MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING )

// card games
GAME( 1998, tbss,     0,    tbss,                  super555, gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Tieban Shensuan (Mainland version 2.0)",                MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1998, sjms,     0,    tbss,                  super555, gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Shenji Miaosuan (Mainland version 2.0)",                MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1999, super555, 0,    super555_id<0x0007>,   super555, gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Super 555 (English version V1.5)",                      MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1999, sscs,     0,    super555_id<0x0200>,   sscs,     gms_prot_customs_state, empty_init,    ROT0,  "GMS", "San Se Caishen (Version 0502)",                         MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1999, sscs0118, sscs, super555_id<0x0200>,   sscs,     gms_prot_customs_state, empty_init,    ROT0,  "GMS", "San Se Caishen (Version 0118)",                         MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAMEL(2001, sball2k1, 0,    super555_id<0x3000>,   sball2k1, gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Super Ball 2001 (Italy version 5.23)",                  MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING, layout_sball2k1 )
GAMEL(2001, sc2in1,   0,    magslot_id<0x3000>,    sc2in1,   gms_3layers_state,      empty_init,    ROT0,  "GMS", "Super Card 2 in 1 (English version 03.23)",             MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING, layout_sc2in1 )
GAMEL(2004, jinpaish, 0,    magslot_id<0x3000>,    jinpaish, gms_3layers_state,      empty_init,    ROT0,  "GMS", "Jinpai Suoha - Show Hand (Chinese version 2004-09-22)", MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING, layout_jinpaish )
GAME( 2005, baile,    0,    magslot_id<0x2000>,    baile,    gms_3layers_state,      empty_init,    ROT0,  "GMS", "Baile 2005 (V3.2 2005-01-12)",                          MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )

// slots
GAME( 2003, magslot,  0,    magslot_status<0x00>,  magslot,  gms_3layers_state,      empty_init,    ROT0,  "GMS", "Magic Slot (normal 1.0C)",                              MACHINE_IMPERFECT_GRAPHICS | MACHINE_NOT_WORKING ) // reel / tilemaps priorities are wrong, inputs to be verified.

// train games
GAME( 1999, hgly,     0,    hgly,                  hgly,     gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Huangguan Leyuan (990726 CRG1.1)",                      MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAME( 1999, sglc,     0,    super555_id<0x0001>,   sglc,     gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Sanguo Lieche (880103 1.6 CHINA)",                      MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
GAMEL(2002, ballch,   0,    super555,              ballch,   gms_prot_customs_state, empty_init,    ROT0,  "TVE", "Ball Challenge (20020607 1.0 OVERSEA)",                 MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING, layout_ballch )
GAMEL(2005, cots,     0,    super555_id<0x0001>,   cots,     gms_prot_customs_state, empty_init,    ROT0,  "ECM", "Creatures of the Sea (20050328 USA 6.3)",               MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING, layout_cots )

// roulette games
GAME( 2003, smatch03, 0,    smatch03,              hgly,     gms_prot_customs_state, empty_init,    ROT0,  "GMS", "Super Match 2003 (Version 3.1 2003-11-04)",             MACHINE_UNEMULATED_PROTECTION | MACHINE_NOT_WORKING )
