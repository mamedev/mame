// license:BSD-3-Clause
// copyright-holders:grubbyplaya
/***************************************************************************

        Sharp LI3301 IC

***************************************************************************/

#include "emu.h"
#include "li3301.h"
#include "li3301_dasm.h"

namespace {

static constexpr uint8_t bitrev3(uint8_t v) { return bitswap<3>(v, 0, 1, 2); }
static constexpr uint8_t bitrev4(uint8_t v) { return bitswap<4>(v, 0, 1, 2, 3); }
static constexpr uint8_t bitrev5(uint8_t v) { return bitswap<5>(v, 0, 1, 2, 3, 4); }
static constexpr uint8_t map_bb(uint8_t v)  { return bitswap<2>(v, 0, 1); }

enum {
	LI3301_PC,
	LI3301_U,
	LI3301_CA,
	LI3301_ROW,
	LI3301_COM,
	LI3301_B
};

ROM_START ( li3301 )
	ROM_REGION(0x1000, "internal", 0)
	ROM_LOAD("li3301.bin", 0x0000, 0x1000, CRC(b88af670) SHA1(8f2c34deaf5afc110d231886ed06d735f204f833) )
ROM_END

} // anonymous namespace

DEFINE_DEVICE_TYPE(LI3301, li3301_device, "li3301", "Sharp LI3301")

li3301_device::li3301_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: cpu_device(mconfig, LI3301, tag, owner, clock)
	, m_program_config("program", ENDIANNESS_LITTLE, 8, 12, 0, address_map_constructor(FUNC(li3301_device::rom_map), this))
	, m_data_config("data", ENDIANNESS_LITTLE, 8, 7, 0, address_map_constructor(FUNC(li3301_device::sram_map), this))
	, m_on_btn(*this, 0)
	, m_key_rows_in(*this, 0xf)
	, m_lcd_seg_out(*this)
{
}

device_memory_interface::space_config_vector li3301_device::memory_space_config() const {
	return space_config_vector {
		std::make_pair(AS_PROGRAM, &m_program_config),
		std::make_pair(AS_DATA,    &m_data_config)
	};
}

const tiny_rom_entry *li3301_device::device_rom_region() const {
	return ROM_NAME(li3301);
}

void li3301_device::device_start() {
	m_program = &space(AS_PROGRAM);
	m_data = &space(AS_DATA);

	for (int i = 0; i < 0x80; i++)
		m_data->write_byte(i, 0xff);

	save_item(NAME(m_pc));
	save_item(NAME(m_prevpc));
	save_item(NAME(m_prevop));
	save_item(NAME(m_u));
	save_item(NAME(m_ca));
	save_item(NAME(m_row));
	save_item(NAME(m_b));
	save_item(NAME(m_d));
	save_item(NAME(m_com));
	save_item(NAME(m_carry));
	save_item(NAME(m_override));
	save_item(NAME(m_halted));
	save_item(NAME(m_wake));
	save_item(NAME(m_lba_active));
	save_item(NAME(m_key_cols));
	save_item(NAME(m_stack));

	set_icountptr(m_icount);

	state_add( LI3301_PC,  "PC",  m_pc ).formatstr("%03X");
	state_add( LI3301_U,   "U",   m_u  ).formatstr("%01X");
	state_add( LI3301_CA,  "CA",  m_ca ).formatstr("%02X");
	state_add( LI3301_ROW, "ROW", m_row).formatstr("%01X");
	state_add( LI3301_COM, "COM", m_com).formatstr("%01X");
	state_add( LI3301_B,   "B",   m_b  ).formatstr("%06X");

	state_add(STATE_GENPC, "GENPC", m_pc).noshow();
	state_add(STATE_GENPCBASE, "CURPC", m_prevpc).noshow();
	state_add(STATE_GENFLAGS, "GENFLAGS", m_carry).noshow();
}

void li3301_device::device_reset() {
	m_pc = m_prevpc = 0x007f;
	m_u = 0xf;
	m_ca = 0x10;
	m_com = 0xe;
	m_prevop = m_b = m_row = 0;
	m_key_cols = 0x3ff;
	m_d = m_carry = m_override = m_wake = m_halted = m_lba_active = false;

	for (int i = 0; i < 4; i++)
		m_stack[i] = 0xfff;
}

void li3301_device::rom_map(address_map &map) {
	map(0x000, 0xfff).rom().region("internal", 0);
}

void li3301_device::sram_map(address_map &map) {
	map(0x00, 0x7f).ram();
}

uint16_t li3301_device::next_pc(uint16_t pc) {
	const uint8_t row = BIT(pc, 7, 5);
	const uint8_t next_row = (!BIT(pc, 0) << 4) | (row >> 1);
	const uint8_t next_col = (pc & 0x7e) | (BIT(row, 0) ^ BIT(row, 1));

	return (next_row << 7) | next_col;
}

inline uint8_t li3301_device::fetch() {
	const uint8_t byte = m_program->read_byte(m_pc);
	m_pc = next_pc(m_pc);
	m_icount--;
	return byte;
}

inline void li3301_device::push(uint16_t pc) {
	for (int i = 3; i > 0; i--)
		m_stack[i] = m_stack[i - 1];

	m_stack[0] = pc & 0xfff;
}

inline uint16_t li3301_device::pop() {
	uint16_t data = m_stack[0];

	for (int i = 0; i < 3; i++)
		m_stack[i] = m_stack[i + 1];

	m_stack[3] = 0xfff;

	return data != 0x0fff ? next_pc(data) : 0x007e;
}

inline uint16_t li3301_device::taddr() {
	return ((~m_u & 1) << 11) | ((~m_ca & 0xf) << 7) | (m_pc & 0x78) | ((m_u >> 1) & 0b111);
}

void li3301_device::sram_w(uint8_t addr, uint8_t data) {
	const uint8_t current_data = m_data->read_byte(addr >> 1);
	const uint8_t mask = BIT(addr, 0) ? 0xf0 : 0xf;
	if (BIT(addr, 0)) data <<= 4;
	m_data->write_byte(addr >> 1, (data & mask) | (current_data & ~mask));
}

uint8_t li3301_device::sram_r(uint8_t addr) {
	const uint8_t mask = BIT(addr, 0) ? 0xf0 : 0xf;
	uint8_t data = m_data->read_byte(addr >> 1) & mask;
	return BIT(addr, 0) ? data >> 4 : data & 0xf;
}

void li3301_device::execute_op(uint8_t op) {
	uint8_t sram_addr = m_override ? ((m_ca << 3) | 0x80) : ((m_ca << 3) | m_row);
	uint8_t m = sram_r(sram_addr);
	uint8_t arg;
	m_override = false;

	switch (op) {
		case 0x00:
			arg = (m_u >> 1) | (!m_carry << 3);
			m_carry = !(m_u & 0x01);
			m_u = arg;
			break;

		case 0x04:
			m_ca = (m_ca & 0x10) | m_u;
			break;

		case 0x02:
		case 0x42:
		case 0x82:
		case 0xc2:
			sram_w(sram_addr, m_u);
			m_u = m;
			m_row ^= map_bb(op >> 6);
			[[fallthrough]];
		case 0x08:
			if (((m_ca & 0xf) == 0x0) || ((m_ca & 0xf) == 0x3))
				fetch();
			m_ca = (m_ca & 0x10) | ((m_ca - 1) & 0xf);
			break;

		case 0x0c:
		case 0x4c:
		case 0x8c:
		case 0xcc:
			sram_w(sram_addr, m | (1 << map_bb(op >> 6)));
			break;

		case 0x10:
			if (m_carry) fetch();
			break;

		case 0x32:
		case 0x72:
		case 0xb2:
		case 0xf2:
			sram_w(sram_addr, m_u);
			[[fallthrough]];
		case 0x12:
		case 0x52:
		case 0x92:
		case 0xd2:
			m_u = m;
			m_row ^= map_bb(op >> 6);
			break;

		case 0x14:
			m_d = !m_d;
			break;

		case 0x18:
			arg = fetch();
			if (!m_lba_active && m_prevop != 0x18) {
				m_row = bitrev3(arg >> 1);
				m_ca = (((arg & 0xf) != 0x2) << 4) | bitrev4(~arg >> 4);
			}
			m_prevop = arg;
			m_wake = false;
			m_lba_active = true;
			return;

		case 0x1c:
			std::swap(m_u, m_com);
			m_lcd_seg_out(m_com, m_b);
			break;

		case 0x20:
			m_u = m_ca & 0xf;
			break;

		case 0x22:
		case 0x62:
		case 0xa2:
		case 0xe2:
			sram_w(sram_addr, m_u);
			m_u = m;
			m_row ^= map_bb(op >> 6);
			[[fallthrough]];
		case 0x28:
			m_ca = (m_ca & 0x10) | ((m_ca + 1) & 0xf);
			if (!(m_ca & 0xf))
				fetch();
			break;

		case 0x24:
		case 0x64:
		case 0xa4:
		case 0xe4:
			if (!BIT(m, map_bb(op >> 6)))
				fetch();
			break;

		case 0x2c:
		case 0x6c:
		case 0xac:
		case 0xec:
			sram_w(sram_addr, m & ~(1 << map_bb(op >> 6)));
			break;

		case 0x40:
		case 0x80:
		case 0xc0:
			push(m_pc);
			arg = fetch();
			m_pc = (bitrev5(arg >> 3) << 7) | (bitrev4(~op >> 4) << 3) | bitrev3(~arg);
			break;

		case 0x44:
			if (m_u == 0xf) fetch();
			break;

		case 0x48:
			m_u = (m_u + m + 1) & 0xf;
			break;

		case 0x50:
		case 0xd0:
			m_key_cols = ((m_key_cols << 1) & 0x3ff) | BIT(op, 7);
			break;

		case 0x54:
		case 0x60:
		case 0x90:
			m_carry = false;
			break;

		case 0x58:
			m_pc = pop();
			break;

		case 0x5c:
			m_u = m_key_rows_in(m_key_cols);
			break;

		case 0x68:
			if (m_prevpc == 0x0cf8) {
				m_pc = (m_prevpc & 0x78) | (BIT(~m_u, 2, 2) << 1) | 1;
			} else {
				m_pc = taddr();
			}
			break;

		case 0x84:
			m_row = ~m_u & 0b111;
			m_ca = (BIT(m_u, 3) << 4) | (m_ca & 0xf);
			break;

		case 0x88:
			m_b >>= 2;
			if (m_d)
				m_b |= (map_bb(~m) << 22);
			m_ca = (m_ca & 0x10) | ((m_ca - 1) & 0xf);
			break;

		case 0x9c:
			m_u = m_com;
			break;

		case 0xa0:
			m_u = (BIT(m_ca, 4) << 3) | (~sram_addr & 0b111);
			break;

		case 0xa8:
			m_b >>= 2;
			if (m_d)
				m_b |= (map_bb(~m >> 2) << 22);
			m_ca = (m_ca & 0x10) | ((m_ca - 1) & 0xf);
			break;

		case 0xc4:
			if (m_u == m) fetch();
			break;

		case 0xc8:
			arg = (m_u + m - m_carry + 1);
			m_carry = !BIT(arg, 4);
			if (m_carry) fetch();
			m_u = arg & 0xf;
			break;

		case 0xd4:
		case 0xe0:
			m_carry = true;
			break;

		case 0xd8:
			m_pc = pop();
			fetch();
			break;

		case 0xdc:
			m_override = true;
			break;

		case 0xe8:
			push(m_prevpc);
			m_pc = taddr();
			arg = fetch();
			sram_w((m_ca << 3) | m_row, bitrev4(~arg >> 4));
			m_u = bitrev4(~arg);
			m_pc = pop();
			break;

		case 0xfd:
			if (!m_wake && m_prevop != 0xfd) {
				m_halted = true;
				m_pc = m_prevpc;
				m_lcd_seg_out(0, 0);
			}
			break;

		case 0xff:
			m_u ^= 0xf;
			break;

		default:
			if ((op & 0x03) == 0x01) {
				m_pc = (bitrev5(op >> 3) << 7) | (m_prevpc & 0x7e) | BIT(~op, 2);
			} else if ((op & 0x03) == 0x03) {
				push(m_prevpc);
				m_pc = (bitrev5(op >> 3) << 7) | (0x78 | ((op & 7) == 3));
				arg = fetch();
				m_pc = (bitrev5(arg >> 3) << 7) | ((BIT(op, 5) ? 11 : 15) << 3) | bitrev3(~arg);
			} else if ((op & 0xf) == 0x0a) {
				arg = fetch();
				m_pc = (bitrev5(arg >> 3) << 7) | (bitrev4(~op >> 4) << 3) | bitrev3(~arg);
			} else if (((op & 0xf) == 0x06) && (m_prevop & 0xf) != 0x06) {
				m_u = bitrev4(~op >> 4);
				break;
			} else if ((op & 0xf) == 0x0e) {
				m_u -= bitrev4(op >> 4);

				if ((m_u & 0xf) != m_u) {
					m_u &= 0xf;
					if ((op >> 4) != 0x05)
						fetch();
				}

				break;
			} else if ((op & 0x33) == 0x30) {
				if ((m_prevop & 0x33) != 0x30) {
					m_row = map_bb(op >> 2);
					m_ca = (op >> 6) | 0x10;
					if (BIT(op, 6) == BIT(op, 7))
						m_ca ^= 0b11;
				}
			}
	}

	m_prevop = op;
	m_wake = m_lba_active = false;
}

void li3301_device::execute_run() {
	if (m_halted && !m_on_btn()) {
		m_halted = false;
		m_wake = true;
	} else if (m_halted) {
		m_icount = 0;
		debugger_wait_hook();
		return;
	}

	while (m_icount > 0 && !m_halted) {
		m_prevpc = m_pc;
		debugger_instruction_hook(m_pc);
		execute_op(fetch());
	}
}

std::unique_ptr<util::disasm_interface> li3301_device::create_disassembler() {
	return std::make_unique<li3301_disassembler>();
}
