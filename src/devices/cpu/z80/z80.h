// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Andrei I. Holub
#ifndef MAME_CPU_Z80_Z80_H
#define MAME_CPU_Z80_Z80_H

#pragma once

#include "machine/z80daisy.h"

#define Z80_INLINE inline ATTR_FORCE_INLINE
#define Z80_NOINLINE ATTR_FORCE_NOINLINE

enum
{
	Z80_INPUT_LINE_WAIT = INPUT_LINE_IRQ0 + 1,
	Z80_INPUT_LINE_BUSREQ, // Zilog renamed BUSRQ to BUSREQ and BUSAK to BUSACK in 1981
	Z80_INPUT_LINE_MAX
};

enum
{
	Z80_PC = STATE_GENPC, Z80_SP = 1,
	Z80_A, Z80_F, Z80_B, Z80_C, Z80_D, Z80_E, Z80_H, Z80_L,
	Z80_AF, Z80_BC, Z80_DE, Z80_HL,
	Z80_IX, Z80_IY, Z80_AF2, Z80_BC2, Z80_DE2, Z80_HL2,
	Z80_R, Z80_I, Z80_IM, Z80_IFF1, Z80_IFF2, Z80_HALT,
	Z80_DC0, Z80_DC1, Z80_DC2, Z80_DC3, Z80_WZ, Z80_IR,
	Z80__LAST = Z80_IR
};

class z80_device : public cpu_device, public z80_daisy_chain_interface
{
public:
	z80_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	void z80_set_m1_cycles(u8 m1_cycles) { m_m1_cycles = m1_cycles; }
	void z80_set_mreq_cycles(u8 mreq_cycles) { m_mreq_cycles = mreq_cycles; }
	void z80_set_iorq_cycles(u8 iorq_cycles) { m_iorq_cycles = iorq_cycles; }

	template <typename... T> void set_memory_map(T &&... args) { set_addrmap(AS_PROGRAM, std::forward<T>(args)...); }
	template <typename... T> void set_m1_map(T &&... args) { set_addrmap(AS_OPCODES, std::forward<T>(args)...); }
	template <typename... T> void set_io_map(T &&... args) { set_addrmap(AS_IO, std::forward<T>(args)...); }

	auto irqack_cb() { return m_irqack_cb.bind(); }
	auto refresh_cb() { return m_refresh_cb.bind(); }
	auto nomreq_cb() { return m_nomreq_cb.bind(); }
	auto halt_cb() { return m_halt_cb.bind(); }
	auto busack_cb() { return m_busack_cb.bind(); }

	// output pins
	int halt_r() { return m_halt; }
	int busack_r() { return m_busack_state; }

protected:
	z80_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock);

	// device_t implementation
	virtual void device_validity_check(validity_checker &valid) const override;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_pre_save() override ATTR_COLD;
	virtual void device_post_load() override ATTR_COLD;

	// device_execute_interface implementation
	virtual bool cpu_is_interruptible() const override { return true; }
	virtual u32 execute_min_cycles() const noexcept override { return 1; }
	virtual u32 execute_max_cycles() const noexcept override { return 16; }
	virtual u32 execute_default_irq_vector(int inputnum) const noexcept override { return 0xff; }
	virtual bool execute_input_edge_triggered(int inputnum) const noexcept override { return inputnum == INPUT_LINE_NMI; }
	virtual void execute_run() override;
	virtual void execute_set_input(int inputnum, int state) override;

	// device_memory_interface implementation
	virtual space_config_vector memory_space_config() const override;

	// device_state_interface implementation
	virtual void state_import(const device_state_entry &entry) override;
	virtual void state_export(const device_state_entry &entry) override;
	virtual void state_string_export(const device_state_entry &entry, std::string &str) const override;

	// device_disasm_interface implementation
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	void illegal_1(u8 opcode);
	void illegal_2(u8 prefix, u8 opcode);
	template <u8 Bit, bool State> void set_service_attention() { static_assert(Bit < 8, "out of range bit index"); if (State) m_service_attention |= (1 << Bit); else m_service_attention &= ~(1 << Bit); }
	template <u8 Bit> bool get_service_attention() { static_assert(Bit < 8, "out of range bit index"); return m_service_attention & (1 << Bit); }
	// NMOS: P/V from LD A,I / LD A,R is lost when an interrupt is accepted right after it (HAS_LDAIR_QUIRK)
	void reset_pv_after_ldair() { if (get_service_attention<SA_AFTER_LDAIR>()) m_f.pv_val = !0; }

	void halt();
	void leave_halt();
	void daa();
	void block_io_interrupted_flags();

	virtual u8 data_read(u16 addr) { return m_data.read_interruptible(addr); }
	virtual void data_write(u16 addr, u8 value) { m_data.write_interruptible(addr, value); }
	virtual u8 stack_read(u16 addr) { return data_read(addr); }
	virtual void stack_write(u16 addr, u8 value) { data_write(addr, value); }
	virtual u8 opcode_read() { return m_opcodes.read_byte(m_pc.w); }
	virtual u8 arg_read() { return m_args.read_byte(m_pc.w); }

	// compile-time variant traits overridden by subclasses (z80n, r800, nsc800, t6a84)
	static constexpr bool IS_R800 = false;
	static constexpr bool HAS_ED_EXT = false;
	static constexpr bool HAS_NMI_EXT = false;
	static constexpr bool HAS_RETN_EXT = false;
	static constexpr bool HAS_SLL_EXT = false;
	static constexpr bool HAS_NSC800_IRQ = false;
	static constexpr bool HAS_T6A84 = false;
	static constexpr bool HAS_CUSTOM_STACK = false;

	enum : u8
	{
		MODE_FETCH = 0,
		MODE_FETCH_XY,
		MODE_FETCH_CB,
		MODE_FETCH_ED,
		MODE_MAIN,
		MODE_CB,
		MODE_ED,
		MODE_XYCB,
		MODE_NMI,
		MODE_IRQ,
		MODE_NSC800_IRQ,
		MODE_HALT
	};
	static constexpr u8 XY_DONE = 4; // m_xy bit: the opcode under DD/FD is executing; the prefix is dropped before the next fetch


	template <typename Derived> void init_exec_fn();

	Z80_INLINE void set_xy(u8 xy);
	Z80_INLINE void clear_xy();
	template <typename Derived> Z80_INLINE bool xy_opcode_skipped(u8 op);
	void apply_xy();

	// REENTER false is the fast path: the step selector is the constant 1 and the
	// compiler drops the step entries. REENTER true resumes at the state in m_mode/m_op/m_step.
	template <typename Derived, bool NOMREQ_EN, bool REFRESH_EN> void execute_run_impl();
	template <typename Derived, u8 MODE, bool NOMREQ_EN, bool REFRESH_EN> Z80_INLINE bool fetch_next();
	template <typename Derived, bool REENTER, u8 MODE, bool REFRESH_EN> Z80_INLINE bool fetch(u8 &out, u8 step);
	template <typename Derived, bool REENTER> Z80_NOINLINE bool take_nmi(u8 step);
	template <typename Derived, bool REENTER> Z80_NOINLINE bool take_interrupt(u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN, bool REFRESH_EN> Z80_INLINE bool decode_op(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool decode_cb(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool decode_xycb(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool decode_ed(u8 op, u8 step);
	template <typename Derived, bool NOMREQ_EN> bool resume_step(); // Z80_NOINLINE
	bool service_busreq(); // Z80_NOINLINE

	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool djnz(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool jr(u8 op, u8 step);
	template <typename Derived, bool REENTER> Z80_INLINE bool skip_imm8(u8 op, u8 step);
	template <typename Derived, bool REENTER> Z80_INLINE bool skip_imm16(u8 op, u8 step);
	template <typename Derived, bool REENTER> Z80_INLINE bool jp_nn(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool call_nn(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool ret_cc(u8 op, u8 step, u8 cc);
	template <typename Derived, bool REENTER> Z80_INLINE bool reti_retn(u8 op, u8 step, bool reti);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool add_hl_rp(u8 op, u8 step, u8 p);
	template <typename Derived, bool REENTER, bool ADC, bool NOMREQ_EN> Z80_INLINE bool adc_sbc_hl_rp(u8 op, u8 step, u8 p);
	template <typename Derived, bool REENTER, bool NOMREQ_EN> Z80_INLINE bool ex_sp(u8 op, u8 step);
	template <typename Derived, bool REENTER, u8 MODE> Z80_INLINE bool ld_nn_rp(u8 op, u8 step, PAIR16 &r);
	template <typename Derived, bool REENTER, u8 MODE> Z80_INLINE bool ld_rp_nn(u8 op, u8 step, PAIR16 &r);
	template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN> Z80_INLINE bool ldi(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN> Z80_INLINE bool cpi(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN> Z80_INLINE bool ini(u8 op, u8 step);
	template <typename Derived, bool REENTER, bool DEC, bool REPEAT, bool NOMREQ_EN> Z80_INLINE bool outi(u8 op, u8 step);

	// default no-op extension hooks (dead-stripped on base z80_device via if constexpr)
	template <bool REENTER, bool NOMREQ_EN> Z80_INLINE bool decode_ed_ext(u8 op, u8 step) { illegal_2(0xed, op); return false; }
	template <bool REENTER> Z80_INLINE bool take_nmi_ext(u8 step) { return false; }
	template <bool REENTER> Z80_INLINE bool retn_ext(u8 op, u8 step) { return false; }
	template <bool REENTER> Z80_INLINE bool take_nsc800_irq(u8 step) { return false; }
	Z80_INLINE u8 rot_sll(u8 value) { return value; }
	void paged_jump() {}
	void paged_reti() {}
	void paged_irqfetch() {}

	// the stack lives in its own address space on the t6a84
	template <typename Derived> Z80_INLINE u8 read_stack(u16 addr);
	template <typename Derived> Z80_INLINE void write_stack(u16 addr, u8 value);

	// inlined ALU/flag helpers for the hot decode path
	Z80_INLINE u8 get_f() const;
	Z80_INLINE void set_f(u8 f);
	Z80_INLINE void inc(u8 &r);
	Z80_INLINE void dec(u8 &r);
	Z80_INLINE void rlca();
	Z80_INLINE void rrca();
	Z80_INLINE void rla();
	Z80_INLINE void rra();
	Z80_INLINE void neg();
	Z80_INLINE void exx();
	Z80_INLINE void ei();
	Z80_INLINE void bit(int bit, u8 value);
	Z80_INLINE void bit_hl(int bit, u8 value);
	Z80_INLINE void bit_xy(int bit, u8 value);
	Z80_INLINE void alu(u8 op, u8 value);
	template <typename Derived> Z80_INLINE u8 rot(u8 op, u8 value);
	Z80_INLINE bool cond(u8 cc) const;

	// address spaces
	const address_space_config m_program_config;
	const address_space_config m_opcodes_config;
	const address_space_config m_io_config;
	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::cache m_args;
	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::cache m_opcodes;
	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::specific m_data;
	memory_access<16, 0, 0, ENDIANNESS_LITTLE>::specific m_io;

	devcb_write_line m_irqack_cb;
	devcb_write8 m_refresh_cb;
	devcb_write8 m_nomreq_cb;
	devcb_write_line m_halt_cb;
	devcb_write_line m_busack_cb;

	static constexpr u8 SA_BUSREQ        = 0;
	static constexpr u8 SA_NMI_PENDING   = 1;
	static constexpr u8 SA_IRQ_ON        = 2;
	static constexpr u8 SA_HALT          = 3;
	static constexpr u8 SA_AFTER_EI      = 4;
	static constexpr u8 SA_AFTER_LDAIR   = 5;
	static constexpr u8 SA_NSC800_IRQ_ON = 6;
	static constexpr u8 SA_XY            = 7;
	u8 m_service_attention; // bitmap for required handling in service step

	PAIR16 m_prvpc;
	PAIR16 m_pc;
	PAIR16 m_sp;
	PAIR16 m_af;
	PAIR16 m_bc;
	PAIR16 m_de;
	PAIR16 m_hl;
	PAIR16 m_ix;
	PAIR16 m_iy;
	PAIR16 m_wz;
	PAIR16 m_af2;
	PAIR16 m_bc2;
	PAIR16 m_de2;
	PAIR16 m_hl2;
	u8     m_r;
	u8     m_r2;
	bool   m_iff1;
	bool   m_iff2;
	u8     m_halt;
	u8     m_im;
	u8     m_i;
	u8     m_nmi_state;    // nmi pin state
	u8     m_irq_state;    // irq pin state
	int    m_wait_state;   // wait pin state
	int    m_busreq_state; // bus request pin state
	u8     m_busack_state; // bus acknowledge pin state
	u16    m_ea;

	struct
	{
		u8 s_val;  // bit 7, other bits = don't care
		u8 z_val;  // 0 or not 0
		u8 yx_val; // bit 5 for Y, bit 3 for X, other bits = don't care
		u8 h_val;  // bit 4, other bits = don't care
		u8 pv_val; // overflow case set in the way that pv() returns desired value
		bool n;
		bool c;

		u8 q;      // CCF/SCF YX mask
		u8 qtemp;

		u8 s() const { return s_val & 0x80; }
		u8 z() const { return z_val ? 0 : 0x40; }
		u8 yx() const { return yx_val & 0x28; }
		u8 h() const { return h_val & 0x10; }
		u8 pv() const {
			u8 val = pv_val;
			val ^= val >> 4;
			val ^= val << 2;
			val ^= val >> 1;
			return ~val & 0x04;
		}
	} m_f;

	int    m_icount;
	int    m_tmp_irq_vector;
	PAIR16 m_shared_data;
	PAIR16 m_shared_data2;
	PAIR16 m_irtmp;

	u8     m_m1_cycles;
	u8     m_mreq_cycles;
	u8     m_iorq_cycles;

	void (z80_device::*m_exec_fn)();
	u8 *m_reg[8];          // B C D E H/HX/HY L/LX/LY (HL) A (slots 4,5 swapped under DD/FD)
	u8 *m_reg_plain[8];    // B C D E H L (HL) A (for LD r,(XY+d) / LD (XY+d),r)
	PAIR16 *m_rp[4];       // BC DE HL/IX/IY SP (slot 2 swapped under DD/FD)
	u8 m_scratch;          // unused (HL) slot
	u8 m_xy;               // active index prefix latch: 0 HL, 1 IX (DD), 2 IY (FD)
	u8 m_mode;             // paused phase while m_step != 0
	u8 m_op;               // paused opcode while m_step != 0
	u8 m_step;             // 0 at instruction boundary; >0 resume step
};

DECLARE_DEVICE_TYPE(Z80, z80_device)

#endif // MAME_CPU_Z80_Z80_H
