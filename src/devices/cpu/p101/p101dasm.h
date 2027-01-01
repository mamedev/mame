// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Olivetti Programma 101 disassembler

***************************************************************************/

#ifndef MAME_CPU_P101_P101DASM_H
#define MAME_CPU_P101_P101DASM_H

#pragma once


class p101_disassembler : public util::disasm_interface
{
public:
	p101_disassembler() = default;
	virtual ~p101_disassembler() = default;

	virtual u32 opcode_alignment() const override { return 1; }
	virtual offs_t disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params) override;
};

#endif // MAME_CPU_P101_P101DASM_H
