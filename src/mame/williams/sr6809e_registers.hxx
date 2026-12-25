// license:BSD-3-Clause
// copyright-holders:Nathan Woods, Andrew Silverman
// Included before the dispatch switch in both Star Rider 6809E executors.
// Register semantics from cpu/m6809/m6809.cpp.

	auto const read_tfr_exg_816_register = [this] (uint8_t reg) -> uint16_t
	{
		uint16_t result;

		switch (reg & 0x0f)
		{
			case  0: result = m_q.r.d;   break;  // D
			case  1: result = m_x.w;     break;  // X
			case  2: result = m_y.w;     break;  // Y
			case  3: result = m_u.w;     break;  // U
			case  4: result = m_s.w;     break;  // S
			case  5: result = m_pc.w;    break;  // PC
			case  8: result = uint16_t(0xff00) | m_q.r.a;   break;  // A
			case  9: result = uint16_t(0xff00) | m_q.r.b;   break;  // B
			case 10: result = (uint16_t(m_cc) << 8) | m_cc;   break;  // CC
			case 11: result = (uint16_t(m_dp) << 8) | m_dp;   break;  // DP
			default: result = 0xffff; break;
		}

		return result;
	};

	auto const read_exg_168_register = [this] (uint8_t reg) -> uint16_t
	{
		uint16_t result;

		switch (reg & 0x0f)
		{
			case  0: result = m_q.r.d;   break;  // D
			case  1: result = m_x.w;     break;  // X
			case  2: result = m_y.w;     break;  // Y
			case  3: result = m_u.w;     break;  // U
			case  4: result = m_s.w;     break;  // S
			case  5: result = m_pc.w;    break;  // PC
			case  8: result = uint16_t(0xff00) | m_q.r.a;   break;  // A
			case  9: result = uint16_t(0xff00) | m_q.r.b;   break;  // B
			case 10: result = uint16_t(0xff00) | m_cc;   break;  // CC
			case 11: result = uint16_t(0xff00) | m_dp;   break;  // DP
			default: result = 0xffff; break;
		}

		return result;
	};

	auto const write_exgtfr_register = [this] (uint8_t reg, uint16_t value) -> void
	{
		switch (reg & 0x0f)
		{
			case  0: m_q.r.d = value;    break;  // D
			case  1: m_x.w   = value;    break;  // X
			case  2: m_y.w   = value;    break;  // Y
			case  3: m_u.w   = value;    break;  // U
			case  4: m_s.w   = value;    break;  // S
			case  5: m_pc.w  = value;    break;  // PC
			case  8: m_q.r.a = uint8_t(value); break;  // A
			case  9: m_q.r.b = uint8_t(value); break;  // B
			case 10: m_cc    = uint8_t(value); break;  // CC
			case 11: m_dp    = uint8_t(value); break;  // DP
		}
	};
