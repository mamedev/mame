// license:BSD-3-Clause
// copyright-holders:David Haywood
#ifndef MAME_DATAEAST_DECOCPU7_H
#define MAME_DATAEAST_DECOCPU7_H

#pragma once

#include "cpu/m6502/m6502d.h"
#include "cpu/m6502/m6502.h"

class deco_cpu7_device : public m6502_device {
public:
	deco_cpu7_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

protected:
	class mi_decrypt : public mi_default {
	public:
		bool m_had_written;

		virtual ~mi_decrypt() {}
		virtual uint8_t read_sync(uint16_t adr) override;
		virtual void write(uint16_t adr, uint8_t val) override;
	};

	class disassembler : public m6502_disassembler {
	public:
		mi_decrypt *m_mintf;

		disassembler(mi_decrypt *m);
		virtual ~disassembler() = default;
		virtual u32 interface_flags() const override;
		virtual u8 decrypt8(u8 value, offs_t pc, bool opcode) const override;
	};

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	static constexpr uint8_t second_stage(uint8_t res)
	{
		// Second layer: an opcode of the form xx1x0011 (0x23, 0x33, 0x73, 0xe3 in the
		// dumps) is executed as BIT zp (0x24). Every column-3 opcode is undocumented
		// on a 6502 and the bitswap above can't produce one from a documented opcode,
		// so this never touches legitimate code. Treasure Island has four such bytes
		// and Zoar one, all at places where only BIT makes sense (the cassette version
		// of Treasure Island has BIT there) and Zoar's ROMs are verified good.
		if ((res & 0x2f) == 0x23)
			return 0x24;
		else
			return res;
	}
};

DECLARE_DEVICE_TYPE(DECO_CPU7, deco_cpu7_device)

#endif // MAME_DATAEAST_DECOCPU7_H
