// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    Olivetti Programma 101 sequencer and delay line memory

    The P101 has no CPU and no ROM: a hardwired sequencer of 15 states (SA-SS), built with discrete RTL
    logic, works bit-serially on a magnetostrictive delay line.
    The memory is sequential: Time is counted in character slots of the delay line (80 us, 8 bits of the
    10 interleaved registers at 1 MHz), slots passing under the read head are kept track of, the sequencer
    can change state at the gap at the end of every revolution (24 characters and the gap, about
    2.1 ms), operating on whole characters instead of single bits.

    Implementation based on: G. Gaiti, "Olivetti Programma 101 - Descrizione tecnico funzionale
    dell'elettronica", release 1.0, Ivrea 2010 (Museo Tecnologic@mente), from the original logic
    sheets; release 1.1 on Hack42 wiki.

    Delay line (LDR), visible in the program address space as register * 24 + character:
    - 10 registers of 24 characters of 8 bits, bit-interleaved, in the order B, C, D, E, F, A, I, R, G, M
    - character bits, from first to last: TA, TB, TC, TD (service), TE-TH (digit or opcode, TE = 2^0)
      data: TB valid digit, TC negative, TD decimal comma (on the units digit), TA pointer/service
      instruction: TA-TC register, TD split, TE-TH opcode
    - data is stored least significant digit first, from the 1st character (13th if split register)
    For instance, when register A contains as data the number −89,12, then its 24 characters will have
    | char | TE-TH | comma (TD) | neg. (TC) | digit (TB) | temp (TA) |
    |   1  |   2   |     0      |     1     |     1      |     0     |
    |   2  |   1   |     0      |     1     |     1      |     0     |
    |   3  |   9   |     1      |     1     |     1      |     0     |
    |   4  |   8   |     0      |     1     |     1      |     0     |
    |   5  |   -   |     -      |     -     |     0      |     0     |
    |   6  |   -   |     -      |     -     |     0      |     0     |
    |  ... |  ...  |    ...     |    ...    |    ...     |    ...    |
    |  24  |   -   |     -      |     -     |     0      |     0     |

    States: SA wait for the operator, SB preparation, SC/SD alignment of M and A, SE multiple functions
    (reset, transfers, decimals), SF-SL arithmetic, SM/SN/SS printing, SP program fetch, SO card.

    Arithmetic (SF compare, SG count cycles in R, SH add/subtract, SK decimal correction, SL format) is
    modelled by its results and by the number of SF-SK cycles, which gives the execution time:
    - + and -: one cycle; A = result with the decimals set on the wheel, R = complete result
    - multiply: one cycle per unit of each multiplier digit, plus one per digit; R = complete product
    - divide: one cycle per unit of each quotient digit, plus one per digit; A = quotient, R = remainder
    - square root: subtraction of the odd numbers 1, 3, 5... (two cycles each); A = root, R = root,
      M = double the root
    In manual mode, multiply, divide and square root force the printing of A (code 84).

    In the arithmetic modelization, each register is represented as a vector of digits, in the same order
    as they appear in the delay line (this shall make easier to switch to more accurate representation at
    later stage, even if it might be seen as a bit overkill at this stage).
    For addition and subtraction, we first align the vectors to the same number of decimal digits (by
    inflating one of the two vectors), and then compute the operation element by element. Multiplication
    consists of repeated sums and division consists of repeated differences.
    Helpers read_number / write_number allow for easily pass from vectors to registers and viceversa.


    TODO:
    - implement operations through bit/character level model of SF-SK (relative shifts through K, BCD
      correction) and of the SC/SD alignment, as well as include timing and split boundaries
      from service bits in B and C
    - error conditions: only entry overflow (R6), division by zero (M4) and result overflow are detected

***************************************************************************/

#include "emu.h"
#include "p101.h"
#include "p101dasm.h"

#include <algorithm>

#define VERBOSE (0)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(OLIVETTI_P101, olivetti_p101_device, "olivetti_p101", "Olivetti Programma 101 sequencer")


namespace {

// register positions on the delay line
enum : u8 { REG_B = 0, REG_C, REG_D, REG_E, REG_F, REG_A, REG_I, REG_R, REG_G, REG_M };

// character bits (TA first on the line)
constexpr u8 TA = 0x01, TB = 0x02, TC = 0x04, TD = 0x08;

// sequencer states
enum : u8 { SA, SB, SC, SD, SE, SF, SG, SH, SK, SL, SM, SN, SS, SP, SO };

// opcodes (TE-TH)
enum : u8
{
	OP_START = 0x0, OP_TO_A, OP_FROM_M, OP_EXCHANGE, OP_ADD, OP_SUB, OP_MUL, OP_DIV,
	OP_PRINT, OP_CLEAR, OP_UNUSED, OP_SQRT, OP_JUMP_V, OP_JUMP_W, OP_JUMP_Y, OP_JUMP_Z
};

// program registers, in loading order
constexpr u8 PROGRAM_ORDER[5] = { REG_G, REG_I, REG_F, REG_E, REG_D };

// special codes
constexpr u8 H_PRINT_A = 0x84;          // print A (forced after multiply, divide, square root)
constexpr u8 H_BLANK_LINE = 0x88;       // / diamond
constexpr u8 H_RS = 0x02;               // RS: exchange D and R
constexpr u8 H_ABS = 0x34;              // A exchange: absolute value of A
constexpr u8 H_DECIMAL_PART = 0x38;     // / exchange: decimal part of A to M
constexpr u8 H_CONSTANT = 0x2c;         // A/ up: coded constant in the program
constexpr u8 H_PREPARE_CONSTANT = 0x24; // A up: prepare a coded constant

// decimal integers, least significant digit first, used to represent register
// content with up to 22 digits (23 for A) and related operations
using digits_t = std::vector<u8>;

void trim(digits_t &d)
{
	while ((d.size() > 1) && !d.back())
		d.pop_back();
	if (d.empty())
		d.push_back(0);
}

int compare(digits_t a, digits_t b)
{
	trim(a);
	trim(b);
	if (a.size() != b.size())
		return (a.size() < b.size()) ? -1 : 1;
	for (u32 i = a.size(); i-- > 0; )
		if (a[i] != b[i])
			return (a[i] < b[i]) ? -1 : 1;
	return 0;
}

digits_t add(const digits_t &a, const digits_t &b)
{
	digits_t r;
	u8 carry = 0;
	for (u32 i = 0; (i < a.size()) || (i < b.size()) || carry; i++)
	{
		u8 const v = ((i < a.size()) ? a[i] : 0) + ((i < b.size()) ? b[i] : 0) + carry;
		r.push_back(v % 10);
		carry = v / 10;
	}
	trim(r);
	return r;
}

digits_t sub(const digits_t &a, const digits_t &b) // a >= b
{
	digits_t r;
	int borrow = 0;
	for (u32 i = 0; i < a.size(); i++)
	{
		int v = a[i] - ((i < b.size()) ? b[i] : 0) - borrow;
		borrow = (v < 0) ? 1 : 0;
		r.push_back(u8(v + (borrow ? 10 : 0)));
	}
	trim(r);
	return r;
}

digits_t shifted(digits_t d, u32 n) // d * 10^n
{
	d.insert(d.begin(), n, 0);
	trim(d);
	return d;
}

digits_t mul(const digits_t &a, const digits_t &b)
{
	digits_t r(1, 0);
	for (u32 i = 0; i < b.size(); i++)
		for (u8 k = 0; k < b[i]; k++)
			r = add(r, shifted(a, i));
	return r;
}

// long division by repeated subtraction, as the machine does; returns the sum of the quotient digits
u32 divide(const digits_t &a, const digits_t &b, digits_t &q, digits_t &r)
{
	u32 cycles = 0;
	q.assign(a.size(), 0);
	r.assign(1, 0);
	for (u32 i = a.size(); i-- > 0; )
	{
		r = add(shifted(r, 1), digits_t(1, a[i]));
		while (compare(r, b) >= 0)
		{
			r = sub(r, b);
			q[i]++;
			cycles++;
		}
	}
	trim(q);
	return cycles;
}

// square root by subtraction of the odd numbers, two digits at a time; returns the number of subtractions
u32 square_root(digits_t a, digits_t &root, digits_t &next_odd)
{
	u32 cycles = 0;
	if (a.size() & 1)
		a.push_back(0);
	root.assign(1, 0);
	digits_t rem(1, 0);
	for (u32 i = a.size(); i >= 2; i -= 2)
	{
		rem = add(shifted(rem, 2), digits_t{ a[i - 2], a[i - 1] });
		digits_t odd = add(shifted(root, 1), shifted(root, 1)); // 20 * root
		odd = add(odd, digits_t(1, 1));                         // 20 * root + 1
		u8 digit = 0;
		while (compare(rem, odd) >= 0)
		{
			rem = sub(rem, odd);
			odd = add(odd, digits_t(1, 2));
			digit++;
			cycles++;
		}
		root = add(shifted(root, 1), digits_t(1, digit));
		next_odd = odd;
	}
	return cycles;
}

} // anonymous namespace


olivetti_p101_device::olivetti_p101_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: cpu_device(mconfig, OLIVETTI_P101, tag, owner, clock)
	, m_program_config("program", ENDIANNESS_LITTLE, 8, 8, 0, address_map_constructor(FUNC(olivetti_p101_device::internal_map), this))
	, m_keyboard_cb(*this, 0)
	, m_print_cb(*this)
	, m_modes_cb(*this, 0)
	, m_decimals_cb(*this, 2)
	, m_green_cb(*this)
	, m_red_cb(*this)
	, m_lock_cb(*this)
	, m_card_read_cb(*this, 0)
	, m_card_write_cb(*this)
	, m_icount(0)
{
}

device_memory_interface::space_config_vector olivetti_p101_device::memory_space_config() const
{
	return space_config_vector { std::make_pair(AS_PROGRAM, &m_program_config) };
}

// the delay line seen by the debugger: register * 24 + character, registers in line order
void olivetti_p101_device::internal_map(address_map &map)
{
	map(0x00, REGISTERS * CHARS - 1).lrw8(
			NAME([this] (offs_t offset) { return m_ldr[offset / CHARS][offset % CHARS]; }),
			NAME([this] (offs_t offset, u8 data) { m_ldr[offset / CHARS][offset % CHARS] = data; }));
}

std::unique_ptr<util::disasm_interface> olivetti_p101_device::create_disassembler()
{
	return std::make_unique<p101_disassembler>();
}

void olivetti_p101_device::device_start()
{
	set_icountptr(m_icount);

	// initial outputs, then the reset sequence; a card given at start waits for SA
	m_green_cb(m_green = 0);
	m_red_cb(m_red = 0);
	m_lock_cb(m_lock = 1);
	m_card_pending = false;
	m_lines = 0;
	general_reset();

	state_add(STATE_GENPC,     "GENPC",    m_genpc).noshow();
	state_add(STATE_GENPCBASE, "CURPC",    m_genpc).noshow();
	state_add(STATE_GENFLAGS,  "GENFLAGS", m_state).formatstr("%2s").noshow();
	state_add(P101_STATE,      "STATE",    m_state).formatstr("%2s");
	state_add(P101_H,          "H",        m_h);
	state_add(P101_PROGRAM,    "PRG",      m_genpc).formatstr("%3s");
	state_add(P101_SLOT,       "SLOT",     m_slot);
	state_add(P101_FLAGS,      "FLAGS",    m_error).formatstr("%4s");

	save_item(NAME(m_ldr));
	save_item(NAME(m_slot));
	save_item(NAME(m_state));
	save_item(NAME(m_wait));
	save_item(NAME(m_h));
	save_item(NAME(m_address));
	save_item(NAME(m_entering));
	save_item(NAME(m_comma));
	save_item(NAME(m_minus));
	save_item(NAME(m_running));
	save_item(NAME(m_error));
	save_item(NAME(m_arith));
	save_item(NAME(m_pc_reg));
	save_item(NAME(m_pc_char));
	save_item(NAME(m_load_reg));
	save_item(NAME(m_load_char));
	save_item(NAME(m_blink));
	save_item(NAME(m_genpc));
	save_item(NAME(m_card_pending));
	save_item(NAME(m_lines));
	save_item(NAME(m_green));
	save_item(NAME(m_red));
	save_item(NAME(m_lock));
}

void olivetti_p101_device::device_reset()
{
	general_reset();
}

void olivetti_p101_device::general_reset()
{
	// storage and program registers are cleared, timing service bits are written in B (1st and 24th
	// character) and C (split boundary), M, A and R get a -0 with all service bits on the 24th character
	std::fill_n(&m_ldr[0][0], REGISTERS * CHARS, 0);
	m_ldr[REG_B][0] = TA;
	m_ldr[REG_B][CHARS - 1] = TA;
	m_ldr[REG_C][12] = TA;
	for (u8 reg : { REG_M, REG_A, REG_R })
		m_ldr[reg][CHARS - 1] = TA | TB | TC | TD;

	m_slot = 0;
	m_h = 0;
	m_address = 0;
	m_entering = m_comma = m_minus = false;
	m_running = false;
	m_error = false;
	m_arith = 0;
	m_pc_reg = m_pc_char = 0;
	m_load_reg = m_load_char = 0;
	m_blink = 0;
	m_genpc = REG_G * CHARS;

	set_state(SE, 3);
}

void olivetti_p101_device::state_string_export(const device_state_entry &entry, std::string &str) const
{
	static char const *const names[15] = { "SA", "SB", "SC", "SD", "SE", "SF", "SG", "SH", "SK", "SL", "SM", "SN", "SS", "SP", "SO" };
	static char const regs[REGISTERS] = { 'B', 'C', 'D', 'E', 'F', 'A', 'I', 'R', 'G', 'M' };

	switch (entry.index())
	{
	case STATE_GENFLAGS:
	case P101_STATE:
		str = names[m_state % 15];
		break;
	case P101_PROGRAM:
		str = util::string_format("%c%02u", regs[(m_genpc / CHARS) % REGISTERS], m_genpc % CHARS + 1);
		break;
	case P101_FLAGS:
		str = util::string_format("%c%c%c%c", m_running ? 'P' : '.', m_entering ? 'N' : '.', m_comma ? ',' : '.', m_error ? 'E' : '.');
		break;
	}
}

// time runs in character slots; the sequencer acts at the end of each revolution
void olivetti_p101_device::execute_run()
{
	while (m_icount > 0)
	{
		u32 const left = REV_SLOTS - m_slot;
		if (u32(m_icount) < left)
		{
			m_slot += m_icount;
			m_icount = 0;
			break;
		}
		m_icount -= left;
		m_slot = 0;

		debugger_instruction_hook(m_genpc);
		revolution();
	}
}


/***************************************************************************
    Keyboard (strobe AK) and card (SO)
***************************************************************************/

// a key is taken when its lines close: the general reset at any time, the other keys only in SA (the
// keyboard is locked by a magnet in the other states, so that a key held down meanwhile is ignored)
bool olivetti_p101_device::keyboard()
{
	u16 const lines = m_keyboard_cb();
	u16 const pressed = lines & ~m_lines;
	m_lines = lines;

	if (pressed & KEY_AG)
	{
		general_reset();
		return true;
	}
	if ((m_state != SA) || !(pressed & (KEY_AK | KEY_AM | KEY_AV)))
		return false;

	m_error = false;
	if (pressed & KEY_AV)
	{
		m_comma = true;
	}
	else if (pressed & KEY_AM)
	{
		m_minus = true;
	}
	else if (lines & KEY_AN)
	{
		if (m_entering || !(m_modes_cb() & KEY_AP)) // prog. rec.
			clear_data(REG_M, 0, 24);
		else
			erase_program();
		m_entering = false;
		m_comma = false;
		m_minus = false;
	}
	else
	{
		u8 const code = lines & (KEY_AA | KEY_AB | KEY_AC | KEY_AD);
		switch (lines & (KEY_AE | KEY_AF))
		{
		case 0:
			key_digit(code);
			break;
		case KEY_AF:
			key_instruction(code);
			break;
		case KEY_AE | KEY_AF:
			// the split key only adds TD to the address keyed before it
			m_address = (code == 0x08) ? (m_address | 0x08) : code;
			break;
		}
	}
	update_outputs();
	return true;
}

void olivetti_p101_device::card_insert()
{
	m_card_pending = true;
}

// the card is recorded with "record program" (AP), else read; "print program" (AZ) selects the short card
// (E and D only, 48 characters)
void olivetti_p101_device::card_pass()
{
	m_card_pending = false;
	m_error = false;
	bool const record = m_modes_cb() & KEY_AP;
	u32 const first = (m_modes_cb() & KEY_AZ) ? 3 : 0;
	u32 const count = (std::size(PROGRAM_ORDER) - first) * CHARS;

	for (u32 i = 0; i < count; i++)
	{
		u8 &c = m_ldr[PROGRAM_ORDER[first + (i / CHARS)]][i % CHARS];
		if (record)
			m_card_write_cb(i, c);
		else
			c = m_card_read_cb(i);
	}

	// about one second for the card to pass under the head
	set_state(SO, clock() / REV_SLOTS);
}


/***************************************************************************
    Delay line
***************************************************************************/

u8 olivetti_p101_device::data_reg(u8 code) const
{
	static constexpr u8 regs[8] = { REG_M, REG_C, REG_R, REG_D, REG_A, REG_B, REG_F, REG_E };
	return regs[code & 7];
}

u32 olivetti_p101_device::data_size(u8 code) const
{
	u8 const reg = data_reg(code);
	bool const storage = (reg != REG_M) && (reg != REG_A) && (reg != REG_R);
	if (!storage)
		return 24;
	if (BIT(code, 3))
		return 12;
	return split(reg) ? 12 : 24;
}

bool olivetti_p101_device::split(u8 reg) const
{
	return !(m_ldr[reg][11] & TB) && (m_ldr[reg][12] & TB);
}

bool olivetti_p101_device::fits(u8 reg, u32 start, u32 size, const number &n) const
{
	if (size == 24)
		return true;
	if (n.digits.size() > (size - 1))
		return false;
	return start ? !(m_ldr[reg][11] & TB) : true;
}

olivetti_p101_device::number olivetti_p101_device::read_number(u8 reg, u32 start, u32 size) const
{
	number n;
	u32 units = 0;
	bool comma = false;
	for (u32 i = 0; i < size; i++)
	{
		u8 const c = m_ldr[reg][start + i];
		if (!(c & TB))
			break;
		if (c & TD)
		{
			units = n.digits.size();
			comma = true;
		}
		n.negative = n.negative || (c & TC);
		n.digits.push_back(c >> 4);
	}
	n.decimals = comma ? units : 0;
	return n;
}

void olivetti_p101_device::write_number(u8 reg, u32 start, u32 size, const number &n)
{
	clear_data(reg, start, size);
	u32 const count = std::min<u32>(n.digits.size(), size - 1);
	for (u32 i = 0; i < count; i++)
	{
		u8 c = (n.digits[i] << 4) | TB;
		if (n.negative)
			c |= TC;
		if (i == n.decimals)
			c |= TD;
		m_ldr[reg][start + i] = c;
	}
}

// format a number with the given decimals: truncation or padding with zeros
void olivetti_p101_device::set_decimals(number &n, u32 decimals)
{
	if (n.decimals > decimals)
		n.digits.erase(n.digits.begin(), n.digits.begin() + (n.decimals - decimals));
	else
		n.digits.insert(n.digits.begin(), decimals - n.decimals, 0);
	n.decimals = decimals;
	while ((n.digits.size() > (n.decimals + 1)) && !n.digits.back())
		n.digits.pop_back();
	if (n.digits.size() <= n.decimals)
		n.digits.resize(n.decimals + 1, 0);
}

olivetti_p101_device::number olivetti_p101_device::make_number(const digits_t &value, u32 decimals, bool negative)
{
	number n;
	n.digits = value;
	n.decimals = 0;
	n.negative = negative && std::any_of(value.begin(), value.end(), [] (u8 d) { return d != 0; });
	n.decimals = decimals;
	if (n.digits.size() <= decimals)
		n.digits.resize(decimals + 1, 0);
	while ((n.digits.size() > (n.decimals + 1)) && !n.digits.back())
		n.digits.pop_back();
	return n;
}

// integer value of a number scaled by 10^decimals (decimals >= n.decimals)
digits_t olivetti_p101_device::scaled(const number &n, u32 decimals)
{
	digits_t d = n.digits.empty() ? digits_t(1, 0) : n.digits;
	return shifted(d, decimals - n.decimals);
}

// conditional jumps are taken when A > 0
bool olivetti_p101_device::positive(const number &n)
{
	return !n.negative && std::any_of(n.digits.begin(), n.digits.end(), [] (u8 d) { return d != 0; });
}

void olivetti_p101_device::clear_data(u8 reg, u32 start, u32 size)
{
	for (u32 i = 0; i < size; i++)
		m_ldr[reg][start + i] &= (reg == REG_B || reg == REG_C) ? TA : 0x00; // keep the timing service bits
}


void olivetti_p101_device::set_state(u8 state, u32 revolutions)
{
	m_state = state;
	m_wait = revolutions;
	update_outputs();
}

void olivetti_p101_device::update_outputs()
{
	u8 const green = (m_state == SA) ? !m_error : (m_running && BIT(m_blink, 7));
	u8 const red = m_error;
	u8 const lock = m_state != SA;
	if (green != m_green)
		m_green_cb(m_green = green);
	if (red != m_red)
		m_red_cb(m_red = red);
	if (lock != m_lock)
		m_lock_cb(m_lock = lock);
}

// end of a delay line revolution: the states change at the gap
void olivetti_p101_device::revolution()
{
	m_blink++;
	if (keyboard())
		return;

	if ((m_state == SA) && m_card_pending)
	{
		card_pass();
		return;
	}

	if (m_wait && --m_wait)
	{
		update_outputs();
		return;
	}

	switch (m_state)
	{
	case SE:
		// end of the reset sequence (3 revolutions)
		set_state(SA, 0);
		break;

	case SB:
	case SC:
	case SD:
		// preparation and alignment: the instruction is executed at the end of them
		execute(m_h);
		break;

	case SM:
	case SN:
	case SS:
		instruction_done();
		break;

	case SP:
		fetch();
		break;

	case SF:
		finish_arithmetic();
		break;

	case SO:
		// card passed: the program pointer starts again from the first program character
		m_pc_reg = m_pc_char = 0;
		set_state(SA, 0);
		break;

	default:
		break;
	}
}

void olivetti_p101_device::error()
{
	LOG("error, H=%02X\n", m_h);
	m_error = true;
	m_running = false;
	set_state(SA, 0);
}

void olivetti_p101_device::instruction_done()
{
	if (m_running)
		set_state(SP, 2);
	else
		set_state(SA, 0);
}

void olivetti_p101_device::execute(u8 h)
{
	u8 const code = h & 0x0f;
	u8 const opcode = h >> 4;
	u8 const reg = data_reg(code);
	u32 const start = data_start(code);
	u32 const size = data_size(code);

	LOG("execute %02X (state %d)\n", h, m_state);

	switch (opcode)
	{
	case OP_START:
		if (h == H_RS)
		{
			// RS: "physical" exchange of D and R, without checking their contents
			for (u32 i = 0; i < CHARS; i++)
				std::swap(m_ldr[REG_D][i], m_ldr[REG_R][i]);
			break;
		}
		if (m_running)
		{
			// S in a program: stop and wait for the operator
			m_running = false;
			set_state(SA, 0);
		}
		else
		{
			// S from the keyboard: start or resume the program
			m_running = true;
			set_state(SP, 2);
		}
		return;

	case OP_TO_A:
		if (reg != REG_A)
			write_number(REG_A, 0, 24, read_number(reg, start, size));
		break;

	case OP_FROM_M:
		if (h == H_CONSTANT)
		{
			load_constant();
			break;
		}
		if (h == H_PREPARE_CONSTANT)
		{
			prepare_constant();
			return;
		}
		if ((reg != REG_M) && (reg != REG_R))
		{
			number const m = read_number(REG_M, 0, 24);
			if (!fits(reg, start, size, m))
			{
				error();
				return;
			}
			write_number(reg, start, size, m);
		}
		break;

	case OP_EXCHANGE:
		if (h == H_DECIMAL_PART)
		{
			// M gets the decimal part of A, with its sign; A is unchanged
			number const a = read_number(REG_A, 0, 24);
			number m;
			m.digits.assign(a.digits.begin(), a.digits.begin() + std::min<size_t>(a.decimals, a.digits.size()));
			m.digits.push_back(0);
			m.decimals = a.decimals;
			m.negative = a.negative;
			write_number(REG_M, 0, 24, m);
			break;
		}
		if (reg == REG_R)
		{
			// R exchange operates as R down
			write_number(REG_A, 0, 24, read_number(REG_R, 0, 24));
			break;
		}
		if (h == H_ABS)
		{
			number a = read_number(REG_A, 0, 24);
			a.negative = false;
			write_number(REG_A, 0, 24, a);
			break;
		}
		{
			number const a = read_number(REG_A, 0, 24);
			number const x = read_number(reg, start, size);
			if (!fits(reg, start, size, a))
			{
				error();
				return;
			}
			write_number(REG_A, 0, 24, x);
			write_number(reg, start, size, a);
		}
		break;

	case OP_CLEAR:
		if ((reg == REG_M) || (reg == REG_R))
			break;
		// from the keyboard the register is printed before being cleared
		if (!m_running)
		{
			number const n = read_number(reg, start, size);
			u32 const revs = print_line(h, &n);
			clear_data(reg, start, size);
			set_state(SS, revs);
			return;
		}
		clear_data(reg, start, size);
		break;

	case OP_PRINT:
		{
			u32 revs;
			if (h == H_BLANK_LINE)
			{
				print_text("\n");
				revs = print_revolutions(0);
			}
			else
			{
				// printed with the decimals set on the wheel, except R (complete result)
				number n = read_number(reg, start, size);
				if (!n.digits.empty() && (reg != REG_R))
					set_decimals(n, (m_decimals_cb() & 0x0f));
				revs = print_line(h, n.digits.empty() ? nullptr : &n);
			}
			set_state(SS, revs);
		}
		return;

	case OP_ADD:
	case OP_SUB:
	case OP_MUL:
	case OP_DIV:
	case OP_SQRT:
		arithmetic(h, reg, start, size);
		return;

	case OP_JUMP_V:
	case OP_JUMP_W:
	case OP_JUMP_Y:
	case OP_JUMP_Z:
		if (BIT(h, 2))
			break; // reference: like a conditional jump that is not taken
		if (!BIT(h, 3) || positive(read_number(REG_A, 0, 24)))
		{
			if (!search_reference(h))
			{
				error();
				return;
			}
			m_running = true;
		}
		break;

	default:
		error();
		return;
	}

	instruction_done();
}


void olivetti_p101_device::arithmetic(u8 h, u8 reg, u32 start, u32 size)
{
	u8 const opcode = h >> 4;
	u32 const decimals = m_decimals_cb() & 0x0f;
	u32 cycles = 1;

	// SB: the operand is transferred to M (to A for the square root)
	number const x = read_number(reg, start, size);
	number const a = (opcode == OP_SQRT) ? x : read_number(REG_A, 0, 24);
	if (opcode != OP_SQRT)
		write_number(REG_M, 0, 24, x);

	number result, full;
	switch (opcode)
	{
	case OP_ADD:
	case OP_SUB:
		{
			u32 const d = std::max(a.decimals, x.decimals);
			digits_t const va = scaled(a, d), vx = scaled(x, d);
			bool const xneg = x.negative != (opcode == OP_SUB);
			if (a.negative == xneg)
				full = make_number(add(va, vx), d, a.negative);
			else if (compare(va, vx) >= 0)
				full = make_number(sub(va, vx), d, a.negative);
			else
				full = make_number(sub(vx, va), d, xneg);
		}
		break;

	case OP_MUL:
		{
			// one SF-SK cycle per unit of each multiplier digit, plus one per digit to move to the next one
			for (u8 dg : a.digits)
				cycles += dg + 1;
			full = make_number(mul(scaled(a, a.decimals), scaled(x, x.decimals)), a.decimals + x.decimals, a.negative != x.negative);
		}
		break;

	case OP_DIV:
		{
			digits_t const vx = scaled(x, x.decimals);
			if (!compare(vx, digits_t(1, 0)))
			{
				error(); // M4: carry in R
				return;
			}
			// quotient with the wheel decimals: a * 10^(decimals + x.decimals - a.decimals) / x
			int const e = int(decimals + x.decimals) - int(a.decimals);
			digits_t const num = shifted(scaled(a, a.decimals), std::max(e, 0));
			digits_t const den = shifted(vx, std::max(-e, 0));
			digits_t q, r;
			cycles += divide(num, den, q, r) + q.size();
			result = make_number(q, decimals, a.negative != x.negative);
			// remainder a - q * x, without sign (VA does not write the sign in R in division)
			full = make_number(r, std::max<u32>(decimals + x.decimals, a.decimals), false);
		}
		break;

	case OP_SQRT:
		{
			// the sign of the radicand is ignored; root with the wheel decimals
			u32 const s = std::max(2 * decimals, a.decimals + (a.decimals & 1));
			digits_t root, odd;
			cycles += 2 * square_root(scaled(a, s), root, odd);
			root.erase(root.begin(), root.begin() + std::min<u32>(root.size() - 1, (s / 2) - decimals));
			trim(root);
			result = make_number(root, decimals, false);
			full = result;
			write_number(REG_M, 0, 24, make_number(add(root, root), decimals, false));
		}
		break;
	}

	// SL: A gets the result formatted with the wheel decimals, R the complete result (remainder in division)
	if ((opcode == OP_ADD) || (opcode == OP_SUB) || (opcode == OP_MUL))
	{
		result = full;
		set_decimals(result, decimals);
	}

	// check wheter results fit register limits (23 chars for A, 22 chars for M & R)
	if ((result.digits.size() > 23) || (full.digits.size() > 22))
	{
		clear_data(REG_A, 0, 24);
		clear_data(REG_R, 0, 24);
		error();
		return;
	}
	write_number(REG_A, 0, 24, result);
	write_number(REG_R, 0, 24, full);

	// SF-SK cycles take 4 revolutions each, SL one more
	m_arith = h;
	set_state(SF, 4 * cycles + 1);
}

void olivetti_p101_device::finish_arithmetic()
{
	u8 const opcode = m_arith >> 4;
	m_arith = 0;

	// in manual mode multiply, divide and square root force the printing of A (code 84)
	if (!m_running && ((opcode == OP_MUL) || (opcode == OP_DIV) || (opcode == OP_SQRT)))
	{
		number n = read_number(REG_A, 0, 24);
		set_state(SS, print_line(H_PRINT_A, &n));
		return;
	}
	instruction_done();
}

void olivetti_p101_device::load_constant()
{
	clear_data(REG_M, 0, 24);
	for (u32 i = 0; (i < (CHARS - 1)) && (m_pc_reg < std::size(PROGRAM_ORDER)); i++)
	{
		u8 const c = m_ldr[PROGRAM_ORDER[m_pc_reg]][m_pc_char];
		if (++m_pc_char == CHARS)
		{
			m_pc_char = 0;
			m_pc_reg++;
		}
		m_ldr[REG_M][i] = c & ~TA;
		if (c & TA)
			break;
	}
}

void olivetti_p101_device::prepare_constant()
{
	number const m = read_number(REG_M, 0, 24);
	for (u32 i = 0; i < CHARS; i++)
		m_ldr[REG_G][i] = (i < m.digits.size()) ? m_ldr[REG_M][i] : 0;
	if (!m.digits.empty())
		m_ldr[REG_G][m.digits.size() - 1] |= TA;

	if (m_modes_cb() & KEY_AZ)  // print prog.
		print_program(0, 0);
	else
		instruction_done();
}

// program fetch (SP): read the instruction pointed by the program pointer and advance it
void olivetti_p101_device::fetch()
{
	if (m_pc_reg >= std::size(PROGRAM_ORDER))
	{
		m_running = false;
		set_state(SA, 0);
		return;
	}

	m_genpc = PROGRAM_ORDER[m_pc_reg] * CHARS + m_pc_char;
	m_h = m_ldr[PROGRAM_ORDER[m_pc_reg]][m_pc_char];
	if (++m_pc_char == CHARS)
	{
		m_pc_char = 0;
		m_pc_reg++;
	}

	set_state(SB, 2);
}

// jump: look for the matching reference (same opcode, TA-TB and TD, TC set) from the first program character
bool olivetti_p101_device::search_reference(u8 jump)
{
	u8 const ref = jump | TC;
	for (u8 r = 0; r < std::size(PROGRAM_ORDER); r++)
	{
		for (u8 c = 0; c < CHARS; c++)
		{
			if (m_ldr[PROGRAM_ORDER[r]][c] == ref)
			{
				// continue after the reference
				m_pc_reg = r;
				m_pc_char = c + 1;
				if (m_pc_char == CHARS)
				{
					m_pc_char = 0;
					m_pc_reg++;
				}
				return true;
			}
		}
	}
	return false;
}


// digits are keyed most significant first into M; the comma follows the last digit until it is keyed
void olivetti_p101_device::key_digit(u8 digit)
{
	number n = m_entering ? read_number(REG_M, 0, 24) : number();
	if (!m_entering)
	{
		m_entering = true;
		m_comma = m_minus = false;
	}

	if (n.digits.size() >= 22)
	{
		error(); // R6: keyboard entry capacity (22 digits) exceeded
		return;
	}

	n.digits.insert(n.digits.begin(), digit);
	if (m_comma)
		n.decimals++;
	write_number(REG_M, 0, 24, n);
}

void olivetti_p101_device::key_instruction(u8 opcode)
{
	u8 const h = (opcode << 4) | m_address;
	bool const keyed = m_entering;
	m_address = 0;

	if (m_entering && m_minus)
	{
		number n = read_number(REG_M, 0, 24);
		n.negative = true;
		write_number(REG_M, 0, 24, n);
	}
	m_entering = false;

	// "record program" button: instructions are stored instead of executed
	if (m_modes_cb() & KEY_AP)
	{
		store_program(h);
		return;
	}

	// "print program" button: the print key prints the program from its present location to the next S
	if ((m_modes_cb() & KEY_AZ) && (opcode == OP_PRINT))
	{
		print_program(m_pc_reg, m_pc_char);
		return;
	}

// instructions other than printing ones are printed first, with M if a number has been keyed
	// (with the decimals keyed, not those of the wheel)
	u32 revs = 0;
	if ((opcode != OP_PRINT) && (opcode != OP_CLEAR))
	{
		number const m = read_number(REG_M, 0, 24);
		revs = print_line(h, keyed ? &m : nullptr);
	}

	m_h = h;
	bool const start = (opcode == OP_START) && (h != H_RS);
	if (start || (opcode >= OP_JUMP_V))
	{
		// S resumes from the program pointer, the jump keys from the matching reference
		if ((opcode >= OP_JUMP_V) && !search_reference(h & ~TC))
		{
			error();
			return;
		}

		m_running = true;
		set_state(SP, 2 + revs);
		return;
	}

	set_state(SB, 2 + revs);
}

void olivetti_p101_device::store_program(u8 h)
{
	if (m_load_reg >= std::size(PROGRAM_ORDER))
	{
		error();
		return;
	}

	m_ldr[PROGRAM_ORDER[m_load_reg]][m_load_char] = h;
	if (++m_load_char == CHARS)
	{
		m_load_char = 0;
		m_load_reg++;
	}

	// the instruction is printed when it has been completely entered
	set_state(SS, print_line(h, nullptr));
}


// clear entry while recording: the last instruction entered is erased
void olivetti_p101_device::erase_program()
{
	if (!m_load_reg && !m_load_char)
		return;

	if (m_load_char)
		m_load_char--;
	else
	{
		m_load_reg--;
		m_load_char = CHARS - 1;
	}
	m_ldr[PROGRAM_ORDER[m_load_reg]][m_load_char] = 0;
 }


void olivetti_p101_device::print_text(std::string_view text)
{
	for (char c : text)
		m_print_cb(u8(c));
}

// printing time: about 100 ms for instruction, register and separator, 33.3 ms per further column
// (30 characters per second), then the carriage return
u32 olivetti_p101_device::print_revolutions(u32 columns)
{
	attotime const t = attotime::from_msec(100 + 200) + attotime::from_usec(33'333 * columns);
	return u32(t.as_double() / (double(REV_SLOTS) / double(SLOT_CLOCK))) + 1;
}

u32 olivetti_p101_device::print_line(u8 h, const number *n)
{
	// the number at the left (right aligned in 24 columns), then register (blank for M) and instruction,
	// as on the tape ("12 A◊", "1,141421 ↓")
	// S ↓ ↑ ↕ + - × : ◊ * (unused) √ V W Y Z
	static char const *const ops[16] = { "S", "\u2193", "\u2191", "\u2195", "+", "-", "\u00d7", ":", "\u25ca", "*", " ", "\u221a", "V", "W", "Y", "Z" };
	static char const *const regs[16] = { " ", "C", "R", "D", "A", "B", "F", "E", "/", "c", "r", "d", "a", "b", "f", "e" };

	std::string number;
	if (n)
	{
		for (u32 i = n->digits.size(); i-- > 0; )
		{
			number += char('0' + n->digits[i]);
			if (i && (i == n->decimals))
				number += ',';
		}
		if (n->negative)
			number += '-';
	}
	u32 const columns = number.size();
	print_text(util::string_format("%24s %s%s\n", number, regs[h & 0x0f], ops[h >> 4]));
	return print_revolutions(columns);
}

// program printing: instructions from the given position up to the first S (included)
void olivetti_p101_device::print_program(u8 from_reg, u8 from_char)
{
	u32 revs = 0;
	u8 r_end = from_reg, c_end = from_char;
	for (u8 r = from_reg, c = from_char; r < std::size(PROGRAM_ORDER); r_end = r, c_end = c)
	{
		u8 const h = m_ldr[PROGRAM_ORDER[r]][c];
		revs += print_line(h, nullptr);
		if (++c == CHARS)
		{
			c = 0;
			r++;
		}
		if (!(h >> 4))
		{
			r_end = r;
			c_end = c;
			break;
		}
	}

	// the program pointer moves past the printed S: the next print key continues from there
	m_pc_reg = r_end;
	m_pc_char = c_end;
	m_running = false;
	set_state(SS, revs);
}

