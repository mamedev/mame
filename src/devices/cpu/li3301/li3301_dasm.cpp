// license:BSD-3-Clause
// copyright-holders:grubbyplaya

#include "emu.h"
#include "li3301_dasm.h"

offs_t li3301_disassembler::pc_linear_to_real(offs_t pc) const {
	u8 state = 0x01;
	for (int i = 0; i < BIT(pc, 0, 6); i++)
		state = (!BIT(state, 0) << 5) | (BIT(state, 2, 6) << 1) | (BIT(state, 1) ^ BIT(state, 2));

	return ((pc >> 5) & 0x7e) | (BIT(state, 1, 7) << 7) | BIT(state, 0);
}

offs_t li3301_disassembler::pc_real_to_linear(offs_t pc) const {
	const u16 page = BIT(pc, 1, 6) << 6;

	u8 current = 0x01;
	for (int i = 0; i < 63; i++) {
		if (current == ((BIT(pc, 7, 5) << 1) | BIT(pc, 0)))
			return page | i;

		current = (!BIT(current, 0) << 5) | (BIT(current, 2, 6) << 1) | (BIT(current, 1) ^ BIT(current, 2));
	}

	return page | 0x3f;
}

offs_t li3301_disassembler::disassemble(std::ostream &stream, offs_t pc, const data_buffer &opcodes, const data_buffer &addrs) {
	const u8 op = opcodes.r8(pc);
	const u8 arg = opcodes.r8(pc_linear_to_real(pc_real_to_linear(pc) + 1));
	offs_t flags = SUPPORTED;
	u8 bytes = 1;

	static constexpr auto bitrev3 = [](uint8_t v) { return bitswap<3>(v, 0, 1, 2); };
	static constexpr auto bitrev4 = [](uint8_t v) { return bitswap<4>(v, 0, 1, 2, 3); };
	static constexpr auto bitrev5 = [](uint8_t v) { return bitswap<5>(v, 0, 1, 2, 3, 4); };
	u8 map_bb = (BIT(op, 6) << 1) | BIT(op, 7);

	const u16 laddr = (bitrev5(arg >> 3) << 7) | (bitrev4(~op >> 4) << 3) | bitrev3(~arg);

	switch (op) {
		case 0x00:
			util::stream_format(stream, "%-8sU", "RRC");
			break;

		case 0x02:
		case 0x42:
		case 0x82:
		case 0xc2:
			util::stream_format(stream, "%-8s", "XCHD");
			break;

		case 0x04:
			util::stream_format(stream, "%-8sCA, U", "LD");
			break;

		case 0x08:
			util::stream_format(stream, "%-8s", "DCA");
			break;

		case 0x0c:
		case 0x4c:
		case 0x8c:
		case 0xcc:
			util::stream_format(stream, "%-8s#%i", "SET", map_bb);
			break;

		case 0x10:
			util::stream_format(stream, "%-8s", "SKZ");
			break;

		case 0x12:
		case 0x52:
		case 0x92:
		case 0xd2:
			util::stream_format(stream, "%-8sU, M", "LD");
			break;

		case 0x14:
			util::stream_format(stream, "%-8s", "TD");
			break;

		case 0x18:
			util::stream_format(stream, "%-8s", "LBA");
			bytes++;
			break;

		case 0x1c:
			util::stream_format(stream, "%-8s", "LCDL");
			break;

		case 0x20:
			util::stream_format(stream, "%-8sU, CA", "LD");
			break;

		case 0x22:
		case 0x62:
		case 0xa2:
		case 0xe2:
			util::stream_format(stream, "%-8s", "XCHI");
			break;

		case 0x24:
		case 0x64:
		case 0xa4:
		case 0xe4:
			util::stream_format(stream, "%-8s#%i", "SKBZ", map_bb);
			break;

		case 0x28:
			util::stream_format(stream, "%-8s", "ICA");
			break;

		case 0x2c:
		case 0x6c:
		case 0xac:
		case 0xec:
			util::stream_format(stream, "%-8s#%i", "RES", map_bb);
			break;

		case 0x32:
		case 0x72:
		case 0xb2:
		case 0xf2:
			util::stream_format(stream, "%-8s", "XCH");
			break;

		case 0x40:
		case 0x80:
		case 0xc0:
			util::stream_format(stream, "%-8s#%03X", "LCALL", laddr);
			flags |= STEP_OVER;
			bytes++;
			break;

		case 0x44:
			util::stream_format(stream, "%-8s", "SKZ");
			break;

		case 0x48:
			util::stream_format(stream, "%-8s", "ADD");
			break;

		case 0x50:
			util::stream_format(stream, "%-8s", "KSHC");
			break;

		case 0x54:
		case 0x60:
		case 0x90:
			util::stream_format(stream, "%-8s", "CCF");
			break;

		case 0x58:
			util::stream_format(stream, "%-8s", "RET");
			flags |= STEP_OUT;
			break;

		case 0x5c:
			util::stream_format(stream, "%-8s", "KEYR");
			break;

		case 0x5e:
			util::stream_format(stream, "%-8s#5", "ADI");
			break;

		case 0x68:
			util::stream_format(stream, "%-8s", "TJMP");
			break;

		case 0x88:
			util::stream_format(stream, "%-8s", "BSHL");
			break;

		case 0x9c:
			util::stream_format(stream, "%-8sU, COM", "LD");
			break;

		case 0xa0:
			util::stream_format(stream, "%-8s", "TCRU");
			break;

		case 0xa8:
			util::stream_format(stream, "%-8s", "BSHU");
			break;

		case 0xc4:
			util::stream_format(stream, "%-8s", "SKE");
			break;

		case 0xc8:
			util::stream_format(stream, "%-8s", "ADC");
			break;

		case 0xd0:
			util::stream_format(stream, "%-8s", "KSHS");
			break;

		case 0xd4:
		case 0xe0:
			util::stream_format(stream, "%-8s", "SCF");
			break;

		case 0xd8:
			util::stream_format(stream, "%-8s", "RETS");
			flags |= STEP_OUT;
			break;

		case 0xdc:
			util::stream_format(stream, "%-8s", "OVR");
			break;

		case 0xe8:
			util::stream_format(stream, "%-8s", "TREAD");
			break;

		case 0xfd:
			util::stream_format(stream, "%-8s", "HALT");
			break;

		case 0xff:
			util::stream_format(stream, "%-8s", "CPL");
			break;

		default:
			if ((op & 0xf) == 0x6) {
				util::stream_format(stream, "%-8s#%01X", "LAX", op >> 4);
			} else if ((op & 0xf) == 0xa) {
				util::stream_format(stream, "%-8s#%03X", "LJMP", laddr);
				bytes++;
			} else if ((op & 0xf) == 0xe) {
				util::stream_format(stream, "%-8s#%01X", "ADIS", op >> 4);
			} else if ((op & 0x33) == 0x30) {
				util::stream_format(stream, "%-8s", "LB");
			} else if ((op & 0b11) == 1) {
				util::stream_format(stream, "%-8s#%03X", "JMP", (bitrev5(op >> 3) << 7) | (pc & 0x7e) | BIT(~op, 2));
			} else if ((op & 0b11) == 3) {
				util::stream_format(stream, "%-8s[M]", "CALL");
				flags |= STEP_OVER;
			} else {
				util::stream_format(stream, "%-8s", "NOP");
			}
			break;
	}

	return flags | bytes;
}
