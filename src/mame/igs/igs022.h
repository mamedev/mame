// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi
#ifndef MAME_IGS_IGS022_H
#define MAME_IGS_IGS022_H

#pragma once

class igs022_device : public device_t
{
public:
	igs022_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	void handle_command();

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr u16 NUM_REGS = 0x200, LOCAL_SIZE = 0x100, MAX_FRAMES = 0x40, STACK_SIZE = 0x100;
	u32 m_regs[NUM_REGS];
	u32 m_local[LOCAL_SIZE];
	u16 m_frame[MAX_FRAMES];
	u8 m_frame_depth;
	u16 m_local_ptr;
	u32 m_stack[STACK_SIZE];
	u8 m_stack_ptr;

	optional_shared_ptr<u16> m_sharedprotram;
	required_region_ptr<u8> m_rom;

	u32 read_shared_u32(offs_t offset) const;
	void write_shared_u32(offs_t offset, u32 data);

	u16 local_base() const;
	u32 read_reg(u16 offset);
	void write_reg(u16 offset, u32 data);

	void push_stack(u32 data);
	u32 pop_stack();
	std::string stack_as_string() const;

	void do_dma(u16 src, u16 dst, u16 size, u16 mode);

	void handle_command_6d();
};

DECLARE_DEVICE_TYPE(IGS022, igs022_device)

#endif // MAME_IGS_IGS022_H
