// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Nuclear Data ND812 central processor

***************************************************************************/

#ifndef MAME_CPU_ND812_ND812_H
#define MAME_CPU_ND812_ND812_H

#pragma once

class nd812_cpu_device : public cpu_device
{
public:
	// programmed I/O: one access per peripheral control pulse
	static constexpr int AS_DEVCTL = AS_OPCODES + 1;

	enum {
		ND812_PC,
		ND812_J, ND812_K, ND812_R, ND812_S,
		ND812_FLAG, ND812_OV,
		ND812_MF, ND812_JPSF, ND812_INTF, ND812_JPSA, ND812_INTA,
		ND812_ENINT, ND812_LATCH, ND812_STATUS,
		ND812_IR, ND812_SR, ND812_AR, ND812_MR
	};

	// interrupt request lines, one per priority level
	enum {
		INTH_LINE = 0,
		INTA_LINE,
		INTB_LINE,
		INTL_LINE,
		CSR_LINE    // cycle steal request
	};

	// device control flags (EXSKP*, DIN* and EXTK* asserted)
	enum : u8 {
		EXSKP = 1 << 0,
		DIN = 1 << 1,
		EXTK = 1 << 2
	};

	// lines a peripheral holds during a cycle steal (DIN*, ALTER* and SDCS* asserted, field on SMF00* and SMF01*)
	enum : u8 {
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

	// GO flip-flop: START clears the control latches while it is down and sets GO when it is let go,
	// run_w(1) is CONT and run_w(0) is STOP, which waits for the end of the instruction
	void start_w(int state);
	void run_w(int state);
	bool running() const { return m_run; }

	// SINGLE INSTR and SINGLE STEP switches (SI*, SS*)
	void si_w(int state) { m_si = bool(state); }
	void ss_w(int state) { m_ss = bool(state); }
	void bdpwr_w(int state) { m_bdpwr = bool(state); }

	// loading and examining while stopped, for the front panel and the auto loaders (EXCLJ*, XLDPR*, XLDMR*, EEXAM*, TSTD*)
	void ext_clear_j();
	void ext_load_pr(u16 data, u8 field, bool checksum);
	void ext_load_mr(u16 data, bool checksum);
	void ext_examine();

	// address of one peripheral control pulse in the I/O spaces
	static constexpr offs_t io_address(u16 word, unsigned pulse) { return offs_t(word & 07777) << 2 | pulse; }

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	// device_execute_interface implementation
	virtual void execute_run() override;
	virtual void execute_set_input(int linenum, int state) override;

	// device_disasm_interface implementation
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override;

	// device_state_interface implementation
	virtual void state_import(const device_state_entry &entry) override;
	virtual void state_export(const device_state_entry &entry) override;

private:
	// times in units of 0.125 microseconds; a phase is one memory cycle
	static constexpr int CYCLE = 16;

	// the phase that comes next (MM 4.3.3)
	enum : u8
	{
		PH_FETCH,    // basic phase: the instruction at the PC
		PH_XFETCH,   // basic phase: the instruction that XCT executes
		PH_SECOND,   // basic phase: the second word of a two-word instruction
		PH_INDIRECT, // basic phase: the word that holds the address
		PH_EXECUTE   // execute phase
	};

	// every memory cycle leaves its address in the address register and its word in the memory data register
	u16 read(u8 field, u16 addr)
	{
		m_ar = addr;
		m_mr = m_program.read_word(offs_t(field) << 12 | addr) & 07777;
		return m_mr;
	}
	void write(u8 field, u16 addr, u16 data)
	{
		m_ar = addr;
		m_mr = data & 07777;
		m_program.write_word(offs_t(field) << 12 | addr, m_mr);
	}

	u16 status() const;
	u16 add(u16 a, u16 b, bool carry_in, bool &carry_out) const;
	u8 return_field(u16 pointer, bool jump);
	u16 relative_address() const;
	void increment_pc() { m_pc = (m_pc + 1) & 07777; }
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
	bool m_tw;      // two-word latch: the instruction register holds a shifted two-word instruction
	bool m_indff;   // the effective address is in the memory data register
	bool m_xctff;   // XCT is executing an instruction: the second word phase leaves the PC alone
	u8 m_field;     // memory field of the operand
	u16 m_ppc;
	u16 m_genpc;
	bool m_burst;
	u16 m_burst_addr;
	u16 m_status;
	u16 m_sr;
	s32 m_icount;
};

// device type declaration
DECLARE_DEVICE_TYPE(ND812_CPU, nd812_cpu_device)

#endif // MAME_CPU_ND812_ND812_H
