// license:BSD-3-Clause
// copyright-holders:vdmkenny

#ifndef MAME_CPU_ND812_ND812DASM_H
#define MAME_CPU_ND812_ND812DASM_H

#pragma once

class nd812_disassembler : public util::disasm_interface
{
public:
	nd812_disassembler() = default;

protected:
	// util::disasm_interface overrides
	virtual u32 opcode_alignment() const override;
	virtual u32 interface_flags() const override;
	virtual u32 page_address_bits() const override;
	virtual offs_t disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &params) override;

private:
	static constexpr char const *const MRI_NAMES[16] =
	{
		nullptr, nullptr, nullptr, nullptr, nullptr,
		"SMJ", "DSZ", "ISZ", "SBJ", "ADJ", "LDJ", "STJ", "JMP", "JPS", "XCT",
		nullptr
	};

	static void dasm_register(std::ostream &stream, u16 inst);
	static offs_t dasm_memory_reference(std::ostream &stream, u16 inst, offs_t pc);
	static offs_t dasm_two_word(std::ostream &stream, u16 inst, offs_t pc, const data_buffer &opcodes);
	static offs_t dasm_group1(std::ostream &stream, u16 inst);
	static offs_t dasm_group2(std::ostream &stream, u16 inst);
	static offs_t dasm_io(std::ostream &stream, u16 inst);
	static offs_t dasm_twio(std::ostream &stream, u16 word);
};

#endif // MAME_CPU_ND812_ND812DASM_H
