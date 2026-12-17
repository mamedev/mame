// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Nuclear Data ND812 disassembler

    Syntax follows the BASC-12 General Assembler (IM41-0001): "@" after
    the mnemonic marks an indirect reference, and symbols separated by
    spaces are ORed, so microprogrammed operate instructions are shown
    as the OR of their parts (e.g. "CLR SIZ O"). Two-word instructions
    show the second word after a semicolon. Single-word memory reference
    targets are shown as addresses within the current field.

    Sources:
    * Principles of Programming the ND812 Computer, Appendix A
    * ND812 maintenance manual, Tables 4-39, 4-40, 4-52, 4-53, 4-128
    * IM41-0001 for the IONA (1005) and IONB (1006) codes, which the
      programming manual lists the other way round

***************************************************************************/

#include "emu.h"
#include "nd812dasm.h"

const char *const nd812_disassembler::s_mri_names[16] =
{
	nullptr, nullptr, nullptr, nullptr, nullptr,
	"SMJ", "DSZ", "ISZ", "SBJ", "ADJ", "LDJ", "STJ", "JMP", "JPS", "XCT",
	nullptr
};

u32 nd812_disassembler::opcode_alignment() const
{
	return 1;
}

// the PC wraps within its 4K field
u32 nd812_disassembler::interface_flags() const
{
	return PAGED;
}

u32 nd812_disassembler::page_address_bits() const
{
	return 12;
}

void nd812_disassembler::dasm_register(std::ostream &stream, u16 inst)
{
	// Bit 4 (ND numbering) selects K, bit 5 selects J
	switch (BIT(inst, 6, 2))
	{
	case 1: stream << " J"; break;
	case 2: stream << " K"; break;
	case 3: stream << " JK"; break;
	}
}

offs_t nd812_disassembler::dasm_memory_reference(std::ostream &stream, u16 inst, offs_t pc)
{
	const unsigned op = BIT(inst, 8, 4);
	const bool indirect = BIT(inst, 7);
	const bool backward = BIT(inst, 6);
	const u16 disp = inst & 077;

	stream << s_mri_names[op];
	if (indirect)
		stream << '@';

	if (disp == 0)
	{
		// Displacement 00 selects location 0000 (forward) or 7777 (backward) of the current field
		util::stream_format(stream, " %04o", backward ? 07777 : 00000);
		if (indirect)
			stream << "      /AUTO-INDEX";
	}
	else
		util::stream_format(stream, " %04o", (backward ? pc - disp : pc + disp) & 07777);

	switch (op)
	{
	case 5: case 6: case 7: // SMJ, DSZ, ISZ
		return 1 | SUPPORTED | STEP_COND;

	case 12: // JMP
		return 1 | SUPPORTED | (indirect ? STEP_OUT : 0);

	case 13: // JPS
		return 1 | SUPPORTED | STEP_OVER;

	default:
		return 1 | SUPPORTED;
	}
}

offs_t nd812_disassembler::dasm_two_word(std::ostream &stream, u16 inst, offs_t pc, const data_buffer &opcodes)
{
	// The second word is in the same field as the first
	const u16 addr = opcodes.r16((pc & ~offs_t(07777)) | ((pc + 1) & 07777)) & 07777;
	const unsigned op = BIT(inst, 5, 4);
	const bool k = BIT(inst, 3);

	if (op == 15)
	{
		// TWIO: bits 7-11 of the first word are unused
		stream << "TWIO; ";
		return dasm_twio(stream, addr);
	}

	const char *name = nullptr;
	offs_t flags = 0;
	switch (op)
	{
	case 5: name = k ? "TWSMK" : "TWSMJ"; flags = STEP_COND; break;
	case 6: name = k ? nullptr : "TWDSZ"; flags = STEP_COND; break;
	case 7: name = k ? nullptr : "TWISZ"; flags = STEP_COND; break;
	case 8: name = k ? "TWSBK" : "TWSBJ"; break;
	case 9: name = k ? "TWADK" : "TWADJ"; break;
	case 10: name = k ? "TWLDK" : "TWLDJ"; break;
	case 11: name = k ? "TWSTK" : "TWSTJ"; break;
	case 12: name = k ? nullptr : "TWJMP"; flags = BIT(inst, 4) ? STEP_OUT : 0; break;
	case 13: name = k ? nullptr : "TWJPS"; flags = STEP_OVER; break;
	}

	// the K bit of TWDSZ, TWISZ, TWJMP and TWJPS is ignored, so these are shown as numbers
	if (name == nullptr)
	{
		util::stream_format(stream, "%04o; %04o", inst, addr);
		return 2 | SUPPORTED | flags;
	}

	stream << name;
	if (BIT(inst, 4))
		stream << '@';
	if (BIT(inst, 2))
		util::stream_format(stream, " F%d", inst & 3); // field change: F0-F3 are 0004-0007
	else if ((inst & 3) != 0)
		util::stream_format(stream, " %o", inst & 3);
	util::stream_format(stream, "; %04o", addr);
	return 2 | SUPPORTED | flags;
}

offs_t nd812_disassembler::dasm_group1(std::ostream &stream, u16 inst)
{
	switch (inst)
	{
	case 01000: stream << "MPY"; break;
	case 01001: stream << "DIV"; break;
	case 01002: stream << "RFOV"; break;
	case 01003: stream << "IOFF"; break;
	case 01004: stream << "IONH"; break;
	case 01005: stream << "IONA"; break;
	case 01006: stream << "IONB"; break;
	case 01007: stream << "IONN"; break;
	case 01010: stream << "LJSW"; break;
	case 01011: stream << "LJST"; break;
	case 01100: stream << "AND J"; break;
	case 01101: stream << "LRFJ"; break;
	case 01102: stream << "LJFR"; break;
	case 01103: stream << "EXJR"; break;
	case 01200: stream << "AND K"; break;
	case 01201: stream << "LSFK"; break;
	case 01202: stream << "LKFS"; break;
	case 01203: stream << "EXKS"; break;
	case 01204: stream << "LKFJ"; break;
	case 01300: stream << "AND JK"; break;
	case 01301: stream << "LRSFJK"; break;
	case 01302: stream << "LJKFRS"; break;
	case 01303: stream << "EXJRKS"; break;
	case 01374: stream << "EXJK"; break; // ROTD JK by 12

	default:
		if (BIT(inst, 6, 2) == 0)
			util::stream_format(stream, "%04o", inst);
		else if (BIT(inst, 5))
		{
			// Bit 6 (ND numbering) selects shift/rotate, bit 7 rotate; bits 8-11 count
			stream << (BIT(inst, 4) ? "ROTD" : "SFTZ");
			dasm_register(stream, inst);
			util::stream_format(stream, " %o", inst & 017);
		}
		else
		{
			static const char *const s_arith[16] =
			{
				"AJK", "SJK", "ADR", "SBR", "ADS", "SBS", nullptr, nullptr,
				"NAJK", "NSJK", "NADR", "NSBR", "NADS", "NSBS", nullptr, nullptr
			};
			const char *name = BIT(inst, 4) ? s_arith[inst & 017] : nullptr;
			// Only AJK, SJK, NAJK and NSJK are defined for JK
			if (name != nullptr && BIT(inst, 6, 2) == 3 && (inst & 06) != 0)
				name = nullptr;
			if (name != nullptr)
			{
				stream << name;
				dasm_register(stream, inst);
			}
			else
				util::stream_format(stream, "%04o", inst);
		}
		break;
	}
	return 1 | SUPPORTED;
}

offs_t nd812_disassembler::dasm_group2(std::ostream &stream, u16 inst)
{
	switch (inst)
	{
	case 01400: stream << "IDLE"; return 1 | SUPPORTED;
	case 01440: stream << "SKPL"; return 1 | SUPPORTED | STEP_COND;
	case 01442: stream << "SKIP"; return 1 | SUPPORTED;
	case 01500: stream << "PION"; return 1 | SUPPORTED;
	case 01600: stream << "PIOF"; return 1 | SUPPORTED;
	}

	const unsigned modify = BIT(inst, 3, 2);
	const unsigned skip = inst & 7;
	if (modify == 0 && skip == 0)
	{
		util::stream_format(stream, "%04o", inst);
		return 1 | SUPPORTED;
	}

	// Bits 7-8 (ND numbering): 01 clear, 10 complement, 11 set
	static const char *const s_modify[4] = { "", "CLR", "CMP", "SET" };
	// Bits 9-11: 100 increments, other values skip
	static const char *const s_skip[8] = { "", "SNZ", "SIP", "SNZ SIP", "INC", "SIZ", "SIN", "SIZ SIN" };

	if (modify == 2 && skip == 4)
		stream << "NEG";
	else if (modify != 0 && skip != 0)
		util::stream_format(stream, "%s %s", s_modify[modify], s_skip[skip]);
	else
		stream << (modify != 0 ? s_modify[modify] : s_skip[skip]);

	// Bits 4-6 (ND numbering) select K, J and OV; none selects the flag
	dasm_register(stream, inst);
	if (BIT(inst, 5))
		stream << " O";

	return 1 | SUPPORTED | ((skip != 0 && skip != 4) ? STEP_COND : 0);
}

offs_t nd812_disassembler::dasm_io(std::ostream &stream, u16 inst)
{
	switch (inst)
	{
	// Teletype
	case 07401: stream << "TIF"; break;
	case 07402: stream << "TIR"; break;
	case 07403: stream << "TRF"; break;
	case 07404: stream << "TIS"; return 1 | SUPPORTED | STEP_COND;
	case 07411: stream << "TOC"; break;
	case 07412: stream << "TOP"; break;
	case 07413: stream << "TCP"; break;
	case 07414: stream << "TOS"; return 1 | SUPPORTED | STEP_COND;

	// High-speed reader and punch
	case 07421: stream << "HIF"; break;
	case 07422: stream << "HIR"; break;
	case 07423: stream << "HRF"; break;
	case 07424: stream << "HIS"; return 1 | SUPPORTED | STEP_COND;
	case 07431: stream << "HOP"; break;
	case 07432: stream << "HOL"; break;
	case 07433: stream << "HLP"; break;
	case 07434: stream << "HOS"; return 1 | SUPPORTED | STEP_COND;

	// Cassette select
	case 07601: stream << "CSLCT1"; break;
	case 07602: stream << "CSLCT2"; break;
	case 07604: stream << "CSLCT3"; break;

	// Memory field control (internal)
	case 07720: stream << "LDREG"; break;
	case 07721: stream << "LDJK"; break;
	case 07722: stream << "RJIB"; break;

	default:
		util::stream_format(stream, "%04o", inst);
		break;
	}
	return 1 | SUPPORTED;
}

offs_t nd812_disassembler::dasm_twio(std::ostream &stream, u16 word)
{
	// Second words of the cassette interface
	switch (word)
	{
	case 00101: stream << "CHSF"; break;
	case 00102: stream << "CSPF"; break;
	case 00104: stream << "CSFM"; return 2 | SUPPORTED | STEP_COND;
	case 00110: stream << "CSET"; return 2 | SUPPORTED | STEP_COND;
	case 00121: stream << "CHSR"; break;
	case 00122: stream << "CSNE"; return 2 | SUPPORTED | STEP_COND;
	case 00124: stream << "CSTR"; return 2 | SUPPORTED | STEP_COND;
	case 00130: stream << "CSBT"; return 2 | SUPPORTED | STEP_COND;
	case 00141: stream << "CCLF"; break;
	case 00142: stream << "CSRR"; return 2 | SUPPORTED | STEP_COND;
	case 00144: stream << "CRDT"; break;
	case 00151: stream << "CWFM"; break;
	case 00152: stream << "CSWR"; return 2 | SUPPORTED | STEP_COND;
	case 00154: stream << "CWRT"; break;

	default:
		util::stream_format(stream, "%04o", word);
		break;
	}
	return 2 | SUPPORTED;
}

offs_t nd812_disassembler::disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params)
{
	const u16 inst = opcodes.r16(pc) & 07777;

	if (inst < 00100)
	{
		// STOP ignores the low six bits
		stream << "STOP";
		if (inst != 0)
			util::stream_format(stream, " %02o", inst);
		return 1 | SUPPORTED;
	}

	switch (BIT(inst, 8, 4))
	{
	case 0: case 1:
		if (inst >= 00240 && (inst < 00700 || inst >= 00740))
			return dasm_two_word(stream, inst, pc, opcodes);
		util::stream_format(stream, "%04o", inst);
		return 1 | SUPPORTED;

	case 2:
		return dasm_group1(stream, inst);

	case 3:
		return dasm_group2(stream, inst);

	case 4:
		if (inst < 02100)
		{
			// ANDF: forward only, never indirect; displacement 00 selects location 0000
			const u16 disp = inst & 077;
			util::stream_format(stream, "ANDF %04o", disp ? (pc + disp) & 07777 : 00000);
		}
		else
		{
			static const char *const s_literal[4] = { nullptr, "ANDL", "ADDL", "SUBL" };
			util::stream_format(stream, "%s %02o", s_literal[BIT(inst, 6, 2)], inst & 077);
		}
		return 1 | SUPPORTED;

	case 15:
		return dasm_io(stream, inst);

	default:
		return dasm_memory_reference(stream, inst, pc);
	}
}
