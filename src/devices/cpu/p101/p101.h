// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Olivetti Programma 101 sequencer and delay line memory

***************************************************************************/

#ifndef MAME_CPU_P101_P101_H
#define MAME_CPU_P101_P101_H

#pragma once

#include <vector>


class olivetti_p101_device : public cpu_device
{
public:
	// debugger registers
	enum
	{
		P101_STATE = 1,
		P101_H,
		P101_PROGRAM,
		P101_SLOT,
		P101_FLAGS
	};

	// keyboard microswitch lines (Appendix A of the functional description): a key with a code closes
	// AA-AD (code), AE-AF (type: none = digit, AF = instruction, AE and AF = address) and the strobe AK,
	// so that its lines are its code (00-09, 20-2F, 31-38) plus AK
	enum : u16
	{
		KEY_AA = 0x001,
		KEY_AB = 0x002,
		KEY_AC = 0x004,
		KEY_AD = 0x008,
		KEY_AE = 0x010,
		KEY_AF = 0x020,
		KEY_AK = 0x040,   // strobe
		KEY_AM = 0x080,   // minus
		KEY_AV = 0x100,   // decimal point
		KEY_AN = 0x200,   // clear
		KEY_AT = 0x400,   // general reset, second cycle
		KEY_AG = 0x800    // general reset, first cycle
	};

	// mode buttons
	enum : u8
	{
		KEY_AP = 0x01,   // record program
		KEY_AZ = 0x02    // print program
	};

	// one cycle is a character slot of the delay line: 8 bits of the 10 interleaved registers,
	// from the 1 MHz oscillator OT
	static constexpr u32 SLOT_CLOCK = 1'000'000 / 80;

	olivetti_p101_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// pass elements from the driver: printed characters, mode buttons, decimal wheel, lamps, etc.
	auto print_cb() { return m_print_cb.bind(); }
	auto modes_cb() { return m_modes_cb.bind(); }
	auto decimals_cb() { return m_decimals_cb.bind(); }
	auto green_lamp_cb() { return m_green_cb.bind(); }
	auto red_lamp_cb() { return m_red_cb.bind(); }
	auto keyboard_lock_cb() { return m_lock_cb.bind(); }
	// magnetic card: one character per offset, in loading order
	auto card_read_cb() { return m_card_read_cb.bind(); }
	auto card_write_cb() { return m_card_write_cb.bind(); }

	// keyboard microswitch lines (KEY_AA-KEY_AG), sampled at every revolution
	auto keyboard_cb() { return m_keyboard_cb.bind(); }
	// magnetic card inserted
	void card_insert();

protected:

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	virtual u32 execute_min_cycles() const noexcept override { return 1; }
	virtual u32 execute_max_cycles() const noexcept override { return REV_SLOTS; }
	virtual void execute_run() override;

	virtual space_config_vector memory_space_config() const override ATTR_COLD;

	virtual void state_string_export(const device_state_entry &entry, std::string &str) const override;

	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

private:
	static constexpr u32 REGISTERS = 10;
	static constexpr u32 CHARS = 24;
	static constexpr u32 REV_SLOTS = 26; // 24 characters and the gap: about 2.1 ms

	struct number
	{
		std::vector<u8> digits;
		u32 decimals = 0;
		bool negative = false;
	};

	void internal_map(address_map &map) ATTR_COLD;

	// delay line access
	u8 data_reg(u8 code) const;
	u32 data_start(u8 code) const { return BIT(code, 3) ? 12 : 0; }
	u32 data_size(u8 code) const;
	bool split(u8 reg) const;
	bool fits(u8 reg, u32 start, u32 size, const number &n) const;
	number read_number(u8 reg, u32 start, u32 size) const;
	void write_number(u8 reg, u32 start, u32 size, const number &n);
	void clear_data(u8 reg, u32 start, u32 size);
	static bool positive(const number &n);
	static void set_decimals(number &n, u32 decimals);
	static number make_number(const std::vector<u8> &value, u32 decimals, bool negative);
	static std::vector<u8> scaled(const number &n, u32 decimals);

	// sequencer
	void general_reset();
	bool keyboard();
	void card_pass();
	void revolution();
	void set_state(u8 state, u32 revolutions);
	void update_outputs();
	void execute(u8 h);
	void instruction_done();
	void fetch();
	bool search_reference(u8 jump);
	void error();
	void arithmetic(u8 h, u8 reg, u32 start, u32 size);
	void finish_arithmetic();
	void load_constant();
	void prepare_constant();

	// keyboard
	void key_digit(u8 digit);
	void key_instruction(u8 opcode);
	void store_program(u8 h);
	void erase_program();

	// printer
	u32 print_line(u8 h, const number *n);
	void print_program(u8 from_reg, u8 from_char);
	void print_text(std::string_view text);
	static u32 print_revolutions(u32 columns);

	address_space_config m_program_config;

	devcb_read16 m_keyboard_cb;
	devcb_write8 m_print_cb;
	devcb_read8 m_modes_cb;
	devcb_read8 m_decimals_cb;
	devcb_write_line m_green_cb;
	devcb_write_line m_red_cb;
	devcb_write_line m_lock_cb;
	devcb_read8 m_card_read_cb;
	devcb_write8 m_card_write_cb;

	int m_icount;

	u8 m_ldr[REGISTERS][CHARS];  // delay line, [register][character]
	u8 m_slot;                   // character slot
	u8 m_state;                  // sequencer state (SA-SS)
	u32 m_wait;                  // revolutions left in the current state
	u8 m_h;                      // H register: HA-HD register, HE-HH opcode
	u8 m_address;                // register address keyed before the instruction
	bool m_entering;
	bool m_comma;
	bool m_minus;
	bool m_running;
	bool m_error;
	u8 m_arith;                  // arithmetic instruction being completed (SF-SL)
	u8 m_pc_reg;
	u8 m_pc_char;
	u8 m_load_reg;
	u8 m_load_char;
	u32 m_blink;
	u16 m_genpc;
	bool m_card_pending;         // card inserted, waiting for SA
	u16 m_lines;                 // keyboard lines at the previous revolution
	u8 m_green, m_red, m_lock;   // output states
};

DECLARE_DEVICE_TYPE(OLIVETTI_P101, olivetti_p101_device)

#endif // MAME_CPU_P101_P101_H
