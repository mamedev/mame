// license:BSD-3-Clause
// copyright-holders:David Haywood

#include "emu.h"
#include "decocpu7.h"

DEFINE_DEVICE_TYPE(DECO_CPU7, deco_cpu7_device, "decocpu7", "DECO CPU-7")


deco_cpu7_device::deco_cpu7_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	m6502_device(mconfig, DECO_CPU7, tag, owner, clock)
{
}

void deco_cpu7_device::device_start()
{
	m_mintf = std::make_unique<mi_decrypt>();
	init();

	save_item(NAME(downcast<mi_decrypt &>(*m_mintf).m_had_written));
}

void deco_cpu7_device::device_reset()
{
	m6502_device::device_reset();
	downcast<mi_decrypt &>(*m_mintf).m_had_written = false;
}

uint8_t deco_cpu7_device::mi_decrypt::read_sync(uint16_t adr)
{
	uint8_t res = m_cprogram.read_byte(adr);
	if(m_had_written) {
		m_had_written = false;
		if((adr & 0x0104) == 0x0104)
			res = bitswap<8>(res, 6,5,3,4,2,7,1,0);
	}
	// Second layer: an opcode of the form xx1x0011 (0x23, 0x33, 0x73, 0xe3 in the
	// dumps) is executed as BIT zp (0x24). Every column-3 opcode is undocumented
	// on a 6502 and the bitswap above can't produce one from a documented opcode,
	// so this never touches legitimate code. Treasure Island has four such bytes
	// and Zoar one, all at places where only BIT makes sense (the cassette version
	// of Treasure Island has BIT there) and Zoar's ROMs are verified good.
	if((res & 0x2f) == 0x23)
		res = 0x24;
	return res;
}

void deco_cpu7_device::mi_decrypt::write(uint16_t adr, uint8_t val)
{
	m_program.write_byte(adr, val);
	m_had_written = true;
}

std::unique_ptr<util::disasm_interface> deco_cpu7_device::create_disassembler()
{
	return std::make_unique<disassembler>(downcast<mi_decrypt *>(m_mintf.get()));
}

deco_cpu7_device::disassembler::disassembler(mi_decrypt *mi) : m_mintf(mi)
{
}

u32 deco_cpu7_device::disassembler::interface_flags() const
{
	return SPLIT_DECRYPTION;
}

u8 deco_cpu7_device::disassembler::decrypt8(u8 value, offs_t pc, bool opcode) const
{
	if(!opcode)
		return value;
	if(m_mintf->m_had_written && ((pc & 0x104) == 0x104))
		value = bitswap<8>(value,6,5,3,4,2,7,1,0);
	if((value & 0x2f) == 0x23)
		value = 0x24;
	return value;
}
