// license:BSD-3-Clause
// copyright-holders:grubbyplaya
/***************************************************************************

        Sharp LI3301 MCU

***************************************************************************/

#ifndef MAME_CPU_LI3301_LI3301_H
#define MAME_CPU_LI3301_LI3301_H

#pragma once

class li3301_device : public cpu_device
{
public:
	li3301_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto on_btn() { return m_on_btn.bind(); }
	auto key_rows_in() { return m_key_rows_in.bind(); }
	auto lcd_seg_out() { return m_lcd_seg_out.bind(); }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void execute_run() override;

	virtual u32 execute_min_cycles() const noexcept override {
		return 1;
	}

	virtual u32 execute_max_cycles() const noexcept override {
		return 2;
	}

	virtual space_config_vector memory_space_config() const override;
	virtual const tiny_rom_entry *device_rom_region() const override;
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

private:
	void rom_map(address_map &map);
	void sram_map(address_map &map);
	void execute_op(u8 op);

	u16 next_pc(u16 pc);
	u8 fetch();
	void push(u16 pc);
	u16 pop();
	u16 taddr();

	u8 sram_r(u8 addr);
	void sram_w(u8 addr, u8 data);

	address_space_config m_program_config;
	address_space *m_program = nullptr;
	address_space_config m_data_config;
	address_space *m_data = nullptr;

	devcb_read_line m_on_btn;
	devcb_read8 m_key_rows_in;
	devcb_write32 m_lcd_seg_out;

	u8 m_u, m_ca, m_com, m_row, m_prevop;
	u16 m_pc, m_prevpc, m_key_cols;
	u32 m_b;
	bool m_carry, m_d, m_override, m_halted, m_wake, m_lba_active;
	u16 m_stack[4];
	int m_icount = 0;
};

DECLARE_DEVICE_TYPE(LI3301, li3301_device)

#endif // MAME_CPU_LI3301_LI3301_H
