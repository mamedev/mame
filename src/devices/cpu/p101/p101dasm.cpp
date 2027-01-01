// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Olivetti Programma 101 disassembler

    One instruction per character: TA-TD register (TD split), TE-TH opcode. The notation follows the
    programming sheets, register first: "C+" adds C to A, "c+" its split half, "/V" is the conditional
    jump to the reference "AV". Arrows are written as UTF-8, as on the keyboard.

***************************************************************************/

#include "emu.h"
#include "p101dasm.h"


offs_t p101_disassembler::disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params)
{
	// S ↓ ↑ ↕ + - × : ◊ * (unused) √ V W Y Z
	static char const *const ops[16] = { "S", "\u2193", "\u2191", "\u2195", "+", "-", "\u00d7", ":", "\u25ca", "*", "?", "\u221a", "V", "W", "Y", "Z" };
	static char const *const regs[16] = { "", "C", "R", "D", "A", "B", "F", "E", "/", "c", "r", "d", "a", "b", "f", "e" };
	static char const *const jump_regs[16] = { "", "C", "R", "D", "A", "B", "F", "E", "/", "c/", "r/", "d/", "a/", "b/", "f/", "e/" };

	u8 const h = opcodes.r8(pc);
	u8 const opcode = h >> 4;

	if (opcode >= 0x0c)
	{
		// jumps (TC = 0) and references (TC = 1), conditional with TD
		util::stream_format(stream, "%s%s", jump_regs[h & 0x0f], ops[opcode]);
		if (BIT(h, 2))
			stream << "    ; reference";
		else if (BIT(h, 3))
			stream << "    ; conditional jump";
	}
	else
	{
		util::stream_format(stream, "%s%s", regs[h & 0x0f], ops[opcode]);
		switch (h)
		{
		case 0x02: stream << "    ; RS: exchange D and R"; break;
		case 0x24: stream << "    ; prepare coded constant"; break;
		case 0x2c: stream << "    ; coded constant follows"; break;
		case 0x34: stream << "    ; absolute value of A"; break;
		case 0x38: stream << "    ; decimal part of A to M"; break;
		case 0x88: stream << "    ; line feed"; break;
		}
	}

	return 1 | SUPPORTED;
}
