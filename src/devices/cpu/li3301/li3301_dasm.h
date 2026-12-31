// license:BSD-3-Clause
// copyright-holders:grubbyplaya

#ifndef MAME_CPU_LI3301_LI3301_DASM_H
#define MAME_CPU_LI3301_LI3301_DASM_H

#pragma once

class li3301_disassembler : public util::disasm_interface
{
public:
	li3301_disassembler() = default;

	virtual u32 opcode_alignment() const override { return 1; }
	virtual u32 interface_flags() const override { return NONLINEAR_PC | PAGED; }
	virtual u32 page_address_bits() const override { return 6; }
	virtual offs_t pc_linear_to_real(offs_t pc) const override;
	virtual offs_t pc_real_to_linear(offs_t pc) const override;
	virtual offs_t disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params) override;
};

#endif // MAME_CPU_LI3301_LI3301_DASM_H
