// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Nuclear Data ND812 central processor

***************************************************************************/

#ifndef MAME_CPU_ND812_ND812_H
#define MAME_CPU_ND812_ND812_H

#pragma once

#include <utility>

class nd812_cpu_device : public cpu_device
{
public:
	static constexpr int AS_DEVCTL = AS_OPCODES + 1;

	enum
	{
		ND812_PC,
		ND812_J, ND812_K, ND812_R, ND812_S,
		ND812_FLAG, ND812_OV,
		ND812_MF, ND812_JPSF, ND812_INTF, ND812_JPSA, ND812_INTA,
		ND812_ENINT, ND812_LATCH, ND812_STATUS,
		ND812_IR, ND812_SR, ND812_AR, ND812_MR
	};

	// interrupt request lines; the vector is the trap address of the device
	enum
	{
		INTH_LINE = 0,
		INTA_LINE,
		INTB_LINE,
		INTL_LINE,
		CSR_LINE    // cycle steal request
	};

	// device control flags
	enum : u8
	{
		EXSKP = 1 << 0,
		DIN = 1 << 1,
		EXTK = 1 << 2
	};

	// cycle steal lines
	enum : u8
	{
		DMA_DIN = 1 << 0,
		DMA_ALTER = 1 << 1,
		DMA_SDCS = 1 << 2,
		DMA_FIELD = 3 << 4
	};

	// device type constructor
	nd812_cpu_device(const machine_config &config, const char *tag, device_t *owner, u32 clock);

	// callback configuration
	auto sr_callback() { return m_sr_callback.bind(); }
	auto mfsw_callback() { return m_mfsw_callback.bind(); }
	auto run_callback() { return m_run_callback.bind(); }
	auto stclr_callback() { return m_stclr_callback.bind(); }
	auto iocom_callback() { return m_iocom_callback.bind(); }
	auto dma_address_callback() { return m_dma_address_callback.bind(); }
	auto dma_lines_callback() { return m_dma_lines_callback.bind(); }
	auto dma_data_in_callback() { return m_dma_data_in_callback.bind(); }
	auto dma_data_out_callback() { return m_dma_data_out_callback.bind(); }
	auto csmrz_callback() { return m_csmrz_callback.bind(); }
	auto mrdy_callback() { return m_mrdy_callback.bind(); }

	// START, CONT (1) and STOP (0)
	void start_w(int state);
	void run_w(int state);
	bool running() const { return m_run; }

	// SINGLE INSTR, SINGLE STEP and power going
	void si_w(int state) { m_si = bool(state); }
	void ss_w(int state) { m_ss = bool(state); }
	void bdpwr_w(int state) { m_bdpwr = bool(state); }

	// front panel and auto loaders
	void ext_clear_j();
	void ext_load_pr(u16 data, u8 field, bool checksum);
	void ext_load_mr(u16 data, bool checksum);
	void ext_examine();

	// one access per peripheral control pulse (PCP0 to PCP3)
	static constexpr offs_t io_address(u16 word, unsigned pulse) { return (offs_t(word & WORD_MASK) << 2) | pulse; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_execute_interface implementation
	virtual u32 execute_min_cycles() const noexcept override { return CYCLE; }
	virtual u32 execute_max_cycles() const noexcept override { return DIV_CYCLES; }
	virtual void execute_run() override;
	virtual void execute_set_input(int linenum, int state) override;

	// device_disasm_interface implementation
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override ATTR_COLD;

	// device_state_interface implementation
	virtual void state_import(const device_state_entry &entry) override;
	virtual void state_export(const device_state_entry &entry) override;

private:
	// times in units of 0.125 us
	static constexpr int CYCLE = 16;
	static constexpr int IO_CYCLE = 24;
	static constexpr int MPY_CYCLES = 86;
	static constexpr int DIV_CYCLES = 88;

	static constexpr u16 WORD_MASK = 07777;

	// operation codes, bits 0 to 3 of the instruction
	enum : u8
	{
		OP_TW0, // two-word instructions
		OP_TW1,
		OP_GROUP1,
		OP_GROUP2,
		OP_ANDF, // and literals
		OP_SMJ,
		OP_DSZ,
		OP_ISZ,
		OP_SBJ,
		OP_ADJ,
		OP_LDJ,
		OP_STJ,
		OP_JMP,
		OP_JPS,
		OP_XCT,
		OP_IO
	};

	// instruction phases (MM 4.3.3)
	enum : u8
	{
		PH_FETCH,
		PH_XFETCH, // instruction executed by XCT
		PH_SECOND, // second word
		PH_INDIRECT,
		PH_EXECUTE
	};

	u16 read(u8 field, u16 addr)
	{
		m_ar = addr;
		m_mr = m_program.read_word((offs_t(field) << 12) | addr) & WORD_MASK;
		return m_mr;
	}
	void write(u8 field, u16 addr, u16 data)
	{
		m_ar = addr;
		m_mr = data & WORD_MASK;
		m_program.write_word((offs_t(field) << 12) | addr, m_mr);
	}

	u16 status() const;
	static std::pair<u16, bool> add(u16 a, u16 b, bool carry_in); // returns sum and carry
	static u16 &increment(u16 &reg, u16 n = 1) { return reg = (reg + n) & WORD_MASK; }
	u8 return_field(u16 pointer, bool jump);
	u16 relative_address() const;
	u16 program_address() const { return (u16(m_mf) << 12) | m_pc; }
	void increment_pc() { increment(m_pc); }
	void skip() { increment_pc(); }

	void decode();
	void fetch_phase();
	void xct_fetch_phase();
	void second_word_phase();
	void indirect_phase();
	void execute_phase();
	void operand(unsigned op, bool k, u8 field, u16 ea);
	void literal(u16 inst);
	void group1(u16 inst);
	void arithmetic(u16 inst);
	void shift(u16 inst);
	void multiply();
	void divide();
	void group2(u16 inst);
	void io(u16 word);
	void go(bool state);
	void stop();
	void start_clear();
	bool take_interrupt();
	void cycle_steal();

	// address spaces
	address_space_config m_program_config;
	address_space_config m_io_config;
	address_space_config m_devctl_config;
	memory_access<14, 1, -1, ENDIANNESS_BIG>::cache m_cache;
	memory_access<14, 1, -1, ENDIANNESS_BIG>::specific m_program;
	memory_access<14, 1, -1, ENDIANNESS_BIG>::specific m_io;
	memory_access<14, 0, 0, ENDIANNESS_BIG>::specific m_devctl;

	// callback objects
	devcb_read16 m_sr_callback;
	devcb_read8 m_mfsw_callback;
	devcb_write_line m_run_callback;
	devcb_write_line m_stclr_callback;
	devcb_write16 m_iocom_callback;
	devcb_read16 m_dma_address_callback;
	devcb_read8 m_dma_lines_callback;
	devcb_read16 m_dma_data_in_callback;
	devcb_write16 m_dma_data_out_callback;
	devcb_write_line m_csmrz_callback;
	devcb_write_line m_mrdy_callback;

	// accumulators and sub-accumulators
	u16 m_j;
	u16 m_k;
	u16 m_r;
	u16 m_s;

	// control registers
	u16 m_pc;
	u16 m_ar;
	u16 m_mr;
	u16 m_ir;
	bool m_flag;
	bool m_ov;

	// memory field control
	u8 m_mf;
	u8 m_jpsf;
	u8 m_intf;
	u16 m_jpsa;
	u16 m_inta;

	// interrupt control
	bool m_enint;
	bool m_ion_delay;
	u8 m_latch;
	bool m_pfint;
	bool m_int_input[4];
	bool m_csr;

	// execution state
	bool m_run;
	bool m_start;
	bool m_si;
	bool m_ss;
	bool m_stop;
	bool m_bdpwr;
	u8 m_phase;
	bool m_tw;    // two-word instruction
	bool m_indff; // effective address is in m_mr
	bool m_xctff; // instruction executed by XCT
	u8 m_field;   // operand field
	u16 m_ppc;
	u16 m_genpc;
	bool m_burst;
	u16 m_burst_addr;
	u16 m_status;
	u16 m_sr;
	int m_icount;
};

// device type declaration
DECLARE_DEVICE_TYPE(ND812_CPU, nd812_cpu_device)

#endif // MAME_CPU_ND812_ND812_H
