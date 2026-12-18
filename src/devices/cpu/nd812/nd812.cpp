// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Nuclear Data ND812 central processor

    12-bit minicomputer (1970) built from TTL, with up to 16K of core
    memory. Nuclear Data numbers bit 0 as the most significant.

    Sources:
    * Principles of Programming the ND812 Computer (1971)
    * ND812 maintenance manual (MM) and logic diagrams 88-0397
    * BASC-12 General Assembler, IM41-0001 (1971)
    * ND4420 program tapes

    TODO (the manuals are unclear or conflict):
    * interrupt delay of one instruction after IONx
    * power fail priority over the other interrupts
    * overflow after INC JK and NEG JK
    * second pass of NAJK JK and NSJK JK
    * K bit in two-word DSZ, ISZ, JMP and JPS (ignored)

***************************************************************************/

#include "emu.h"
#include "nd812.h"
#include "nd812dasm.h"

#define LOG_UNDEFINED (1U << 1)
#define LOG_STOP      (1U << 2)

#define VERBOSE (LOG_GENERAL | LOG_UNDEFINED)
#include "logmacro.h"

// device type definition
DEFINE_DEVICE_TYPE(ND812_CPU, nd812_cpu_device, "nd812_cpu", "Nuclear Data ND812 CPU")

nd812_cpu_device::nd812_cpu_device(const machine_config &config, const char *tag, device_t *owner, u32 clock)
	: cpu_device(config, ND812_CPU, tag, owner, clock)
	, m_program_config("program", ENDIANNESS_BIG, 16, 14, -1)
	, m_io_config("io", ENDIANNESS_BIG, 16, 14, -1)
	, m_devctl_config("devctl", ENDIANNESS_BIG, 8, 14, 0)
	, m_sr_callback(*this, 0)
	, m_mfsw_callback(*this, 0)
	, m_run_callback(*this)
	, m_stclr_callback(*this)
	, m_iocom_callback(*this)
	, m_dma_address_callback(*this, 0)
	, m_dma_lines_callback(*this, 0)
	, m_dma_data_in_callback(*this, 0)
	, m_dma_data_out_callback(*this)
	, m_csmrz_callback(*this)
	, m_mrdy_callback(*this)
	, m_j(0)
	, m_k(0)
	, m_r(0)
	, m_s(0)
	, m_pc(0)
	, m_ar(0)
	, m_mr(0)
	, m_ir(0)
	, m_flag(false)
	, m_ov(false)
	, m_mf(0)
	, m_jpsf(0)
	, m_intf(0)
	, m_jpsa(0)
	, m_inta(0)
	, m_enint(false)
	, m_ion_delay(false)
	, m_latch(0)
	, m_pfint(false)
	, m_int_input{false, false, false, false}
	, m_csr(false)
	, m_run(false)
	, m_start(false)
	, m_si(false)
	, m_ss(false)
	, m_stop(false)
	, m_bdpwr(false)
	, m_phase(PH_FETCH)
	, m_tw(false)
	, m_indff(false)
	, m_xctff(false)
	, m_field(0)
	, m_ppc(0)
	, m_genpc(0)
	, m_burst(false)
	, m_burst_addr(0)
	, m_status(0)
	, m_sr(0)
	, m_icount(0)
{
	m_program_config.m_is_octal = true;
	m_io_config.m_is_octal = true;
	m_devctl_config.m_is_octal = true;
}

std::unique_ptr<util::disasm_interface> nd812_cpu_device::create_disassembler()
{
	return std::make_unique<nd812_disassembler>();
}

device_memory_interface::space_config_vector nd812_cpu_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(AS_PROGRAM, &m_program_config),
		std::make_pair(AS_IO, &m_io_config),
		std::make_pair(AS_DEVCTL, &m_devctl_config)
	};
}

void nd812_cpu_device::device_start()
{
	space(AS_PROGRAM).cache(m_cache);
	space(AS_PROGRAM).specific(m_program);
	space(AS_IO).specific(m_io);
	space(AS_DEVCTL).specific(m_devctl);

	set_icountptr(m_icount);

	state_add(ND812_PC, "PC", m_pc).mask(07777).formatstr("%04O");
	state_add(STATE_GENPC, "GENPC", m_genpc).mask(037777).formatstr("%05O").callimport().callexport().noshow();
	state_add(STATE_GENPCBASE, "CURPC", m_ppc).mask(037777).formatstr("%05O").callimport().noshow();
	state_add(ND812_J, "J", m_j).mask(07777).formatstr("%04O");
	state_add(ND812_K, "K", m_k).mask(07777).formatstr("%04O");
	state_add(ND812_R, "R", m_r).mask(07777).formatstr("%04O");
	state_add(ND812_S, "S", m_s).mask(07777).formatstr("%04O");
	state_add(ND812_FLAG, "FLAG", m_flag);
	state_add(ND812_OV, "OV", m_ov);
	state_add(ND812_MF, "MF", m_mf).mask(3);
	state_add(ND812_JPSF, "JPSF", m_jpsf).mask(3);
	state_add(ND812_INTF, "INTF", m_intf).mask(3);
	state_add(ND812_JPSA, "JPSA", m_jpsa).mask(07777).formatstr("%04O");
	state_add(ND812_INTA, "INTA", m_inta).mask(07777).formatstr("%04O");
	state_add(ND812_ENINT, "ENINT", m_enint);
	state_add(ND812_LATCH, "LATCH", m_latch).mask(017).formatstr("%02O");
	state_add(ND812_STATUS, "STATUS", m_status).mask(07777).formatstr("%04O").readonly().callexport();
	state_add(ND812_IR, "IR", m_ir).mask(07777).formatstr("%04O");
	state_add(ND812_SR, "SR", m_sr).mask(07777).formatstr("%04O").readonly().callexport();
	state_add(ND812_AR, "AR", m_ar).mask(07777).formatstr("%04O");
	state_add(ND812_MR, "MR", m_mr).mask(07777).formatstr("%04O");

	save_item(NAME(m_j));
	save_item(NAME(m_k));
	save_item(NAME(m_r));
	save_item(NAME(m_s));
	save_item(NAME(m_pc));
	save_item(NAME(m_ar));
	save_item(NAME(m_mr));
	save_item(NAME(m_ir));
	save_item(NAME(m_flag));
	save_item(NAME(m_ov));
	save_item(NAME(m_mf));
	save_item(NAME(m_jpsf));
	save_item(NAME(m_intf));
	save_item(NAME(m_jpsa));
	save_item(NAME(m_inta));
	save_item(NAME(m_enint));
	save_item(NAME(m_ion_delay));
	save_item(NAME(m_latch));
	save_item(NAME(m_pfint));
	save_item(NAME(m_int_input));
	save_item(NAME(m_csr));
	save_item(NAME(m_run));
	save_item(NAME(m_start));
	save_item(NAME(m_si));
	save_item(NAME(m_ss));
	save_item(NAME(m_stop));
	save_item(NAME(m_bdpwr));
	save_item(NAME(m_phase));
	save_item(NAME(m_tw));
	save_item(NAME(m_indff));
	save_item(NAME(m_xctff));
	save_item(NAME(m_field));
	save_item(NAME(m_ppc));
	save_item(NAME(m_burst));
	save_item(NAME(m_burst_addr));
}

void nd812_cpu_device::device_reset()
{
	m_pc = 0;
	m_mf = 0;
	m_jpsf = 0;
	m_intf = 0;
	m_jpsa = 0;
	m_inta = 0;
	m_enint = false;
	m_ion_delay = false;
	m_latch = 0;
	m_pfint = false;
	m_phase = PH_FETCH;
	m_tw = false;
	m_indff = false;
	m_xctff = false;
	m_field = 0;
	m_ppc = 0;
	m_burst = false;
	m_start = false;

	go(false);
}

void nd812_cpu_device::state_import(const device_state_entry &entry)
{
	switch (entry.index())
	{
	case STATE_GENPC:
		m_mf = BIT(m_genpc, 12, 2);
		m_pc = m_genpc & 07777;
		break;

	case STATE_GENPCBASE:
		m_mf = BIT(m_ppc, 12, 2);
		m_pc = m_ppc & 07777;
		break;
	}
}

void nd812_cpu_device::state_export(const device_state_entry &entry)
{
	switch (entry.index())
	{
	case STATE_GENPC:
		m_genpc = u16(m_mf) << 12 | m_pc;
		break;

	case ND812_STATUS:
		m_status = status();
		break;

	case ND812_SR:
		m_sr = m_sr_callback() & 07777;
		break;
	}
}

void nd812_cpu_device::execute_set_input(int linenum, int state)
{
	if (linenum >= INTH_LINE && linenum <= INTL_LINE)
		m_int_input[linenum] = state != CLEAR_LINE;
	else if (linenum == CSR_LINE)
		m_csr = state != CLEAR_LINE;
}

void nd812_cpu_device::go(bool state)
{
	m_stop = false;
	if (m_run != state)
	{
		m_run = state;
		m_run_callback(state ? 1 : 0);
	}
}

void nd812_cpu_device::run_w(int state)
{
	if (state)
		go(true);
	else if (m_run && m_phase != PH_FETCH)
		m_stop = true;
	else
		go(false);
}

void nd812_cpu_device::start_clear()
{
	m_ir = 0;
	m_flag = false;
	m_ov = false;
	m_enint = false;
	m_ion_delay = false;
	m_latch = 0;
	m_pfint = false;

	m_phase = PH_FETCH;
	m_tw = false;
	m_indff = false;
	m_xctff = false;

	m_stclr_callback(1);
	m_stclr_callback(0);
}

void nd812_cpu_device::start_w(int state)
{
	if (state && !m_start && !m_run)
	{
		start_clear();
		m_start = true;
	}
	else if (!state && m_start)
	{
		m_start = false;
		go(true);
	}
}

void nd812_cpu_device::ext_clear_j()
{
	m_j = 0;
}

void nd812_cpu_device::ext_load_pr(u16 data, u8 field, bool checksum)
{
	if (m_run)
		return;

	m_pc = data & 07777;
	m_mf = (field | m_mfsw_callback()) & 3;
	read(m_mf, m_pc);
	if (checksum)
		m_j = (m_j + m_pc) & 07777;
}

void nd812_cpu_device::ext_load_mr(u16 data, bool checksum)
{
	if (m_run)
		return;

	write(m_mf, m_pc, data);
	m_pc = (m_pc + 1) & 07777;
	if (checksum)
		m_j = (m_j + data) & 07777;
}

void nd812_cpu_device::ext_examine()
{
	if (m_run)
		return;

	read(m_mf, m_pc);
	m_pc = (m_pc + 1) & 07777;
}

void nd812_cpu_device::stop()
{
	LOGMASKED(LOG_STOP, "%05o: stopped by %04o\n", m_ppc, m_ir);
	go(false);
}


//**************************************************************************
//  REGISTERS
//**************************************************************************

u16 nd812_cpu_device::status() const
{
	return u16(m_flag) << 11 | u16(m_ov) << 10 | u16(m_jpsf) << 8 | u16(m_intf) << 6 | u16(m_latch) << 2 | m_mf;
}

u16 nd812_cpu_device::add(u16 a, u16 b, bool carry_in, bool &carry_out) const
{
	const u16 sum = a + b + (carry_in ? 1 : 0);
	carry_out = BIT(sum, 12);
	return sum & 07777;
}

// returns through 0000 and 7777 are disallowed (MM 4-288)
u8 nd812_cpu_device::return_field(u16 pointer, bool jump)
{
	if (pointer == 0 || pointer == 07777)
		return m_mf;

	if (pointer == m_jpsa)
	{
		const u8 field = m_jpsf;
		if (jump)
		{
			m_mf = field;
			m_jpsa = 0;
		}
		return field;
	}

	if (pointer == m_inta)
	{
		const u8 field = m_intf;
		if (jump)
		{
			m_mf = field;
			m_inta = 0;
		}
		return field;
	}

	return m_mf;
}


//**************************************************************************
//  MEMORY REFERENCE
//**************************************************************************

void nd812_cpu_device::operand(unsigned op, bool k, u8 field, u16 ea)
{
	u16 &reg = k ? m_k : m_j;
	bool carry;

	switch (op)
	{
	case 5: // SMJ, TWSMJ, TWSMK
		if (read(field, ea) != reg)
			skip();
		break;

	case 6: // DSZ
	case 7: // ISZ
		{
			const u16 data = (read(field, ea) + (op == 6 ? 07777 : 1)) & 07777;
			write(field, ea, data);
			if (data == 0)
				skip();
		}
		break;

	case 8: // SBJ, TWSBJ, TWSBK
		reg = add(reg, read(field, ea) ^ 07777, true, carry);
		m_ov ^= !carry;
		break;

	case 9: // ADJ, TWADJ, TWADK
		reg = add(reg, read(field, ea), false, carry);
		m_ov ^= carry;
		break;

	case 10: // LDJ, TWLDJ, TWLDK
		reg = read(field, ea);
		break;

	case 11: // STJ, TWSTJ, TWSTK
		write(field, ea, reg);
		break;
	}
}

// displacement 0 selects the auto-index locations 0000 and 7777
u16 nd812_cpu_device::relative_address() const
{
	const u16 disp = m_ir & 077;
	if (disp == 0)
		return BIT(m_ir, 6) ? 07777 : 0;
	else
		return (BIT(m_ir, 6) ? m_ar - disp : m_ar + disp) & 07777;
}

void nd812_cpu_device::literal(u16 inst)
{
	const u16 value = inst & 077;
	bool carry;

	m_icount -= CYCLE;

	switch (BIT(inst, 6, 2))
	{
	case 1: // ANDL
		m_j &= value;
		break;

	case 2: // ADDL
		m_j = add(m_j, value, false, carry);
		m_ov ^= carry;
		break;

	case 3: // SUBL
		m_j = add(m_j, value ^ 07777, true, carry);
		m_ov ^= !carry;
		break;
	}
}


//**************************************************************************
//  PHASES
//**************************************************************************

void nd812_cpu_device::decode()
{
	m_phase = PH_FETCH;

	switch (BIT(m_ir, 8, 4))
	{
	case 0:
	case 1:
		{
			const unsigned op = BIT(m_ir, 5, 4);
			m_icount -= CYCLE;
			if (op < 5 || op == 14)
			{
				increment_pc();
				stop();
			}
			else
			{
				m_tw = true;
				m_phase = PH_SECOND;
			}
		}
		break;

	case 2:
		increment_pc();
		group1(m_ir);
		break;

	case 3:
		increment_pc();
		group2(m_ir);
		break;

	case 4:
		if (BIT(m_ir, 6, 2) == 0)
		{
			// ANDF
			m_icount -= CYCLE;
			m_phase = PH_EXECUTE;
		}
		else
		{
			increment_pc();
			literal(m_ir);
		}
		break;

	case 12: // JMP
		m_icount -= CYCLE;
		if (BIT(m_ir, 7))
			m_phase = PH_INDIRECT;
		else
			m_pc = relative_address();
		break;

	case 14: // XCT
		m_icount -= CYCLE;
		m_phase = BIT(m_ir, 7) ? PH_INDIRECT : PH_XFETCH;
		break;

	case 15:
		increment_pc();
		io(m_ir);
		m_icount -= 3 * CYCLE / 2;
		break;

	default:
		m_icount -= CYCLE;
		m_phase = BIT(m_ir, 7) ? PH_INDIRECT : PH_EXECUTE;
		break;
	}
}

void nd812_cpu_device::fetch_phase()
{
	m_tw = false;
	m_indff = false;
	m_xctff = false;

	m_ppc = u16(m_mf) << 12 | m_pc;
	debugger_instruction_hook(m_ppc);

	// the debugger may have changed PC or MF
	m_ppc = u16(m_mf) << 12 | m_pc;
	m_ir = m_cache.read_word(m_ppc) & 07777;
	m_ar = m_pc;
	m_mr = m_ir;
	decode();
}

void nd812_cpu_device::xct_fetch_phase()
{
	const u16 addr = m_indff ? m_mr : relative_address();
	const u8 field = m_indff ? m_field : m_mf;

	m_tw = false;
	m_indff = false;
	m_xctff = true;

	m_ir = read(field, addr);
	decode();
}

void nd812_cpu_device::second_word_phase()
{
	const u16 addr = (m_ar + 1) & 07777;
	if (!m_xctff)
		m_pc = addr;
	const u16 word = read(m_mf, addr);
	m_ir = (m_ir << 3) & 07777;
	m_phase = PH_FETCH;

	const unsigned op = BIT(m_ir, 8, 4);
	if (op == 15)
	{
		// TWIO
		increment_pc();
		io(word);
		m_icount -= 3 * CYCLE / 2;
		return;
	}

	m_icount -= CYCLE;
	const bool field_change = BIT(m_ir, 5);
	m_field = field_change ? BIT(m_ir, 3, 2) : m_mf;
	if (BIT(m_ir, 7))
	{
		m_phase = PH_INDIRECT;
	}
	else if (op == 12)
	{
		// TWJMP
		if (field_change)
			m_mf = m_field;
		m_pc = word;
	}
	else
	{
		m_indff = true;
		m_phase = PH_EXECUTE;
	}
}

void nd812_cpu_device::indirect_phase()
{
	const unsigned op = BIT(m_ir, 8, 4);
	u16 ea;

	m_phase = PH_FETCH;
	m_icount -= CYCLE;

	if (m_tw)
	{
		const u16 pointer = m_mr;
		ea = read(m_mf, pointer);
		if (!BIT(m_ir, 5))
			m_field = return_field(pointer, op == 12);
	}
	else if ((m_ir & 077) == 0)
	{
		const u16 pointer = relative_address();
		ea = (read(m_mf, pointer) + 1) & 07777;
		write(m_mf, pointer, ea);
		m_ar = ea;
		m_field = m_mf;
	}
	else
	{
		const u16 pointer = relative_address();
		ea = read(m_mf, pointer);
		m_field = return_field(pointer, op == 12);
	}

	switch (op)
	{
	case 12: // JMP, TWJMP
		if (m_tw && BIT(m_ir, 5))
			m_mf = m_field;
		m_pc = ea;
		break;

	case 14: // XCT
		m_indff = true;
		m_phase = PH_XFETCH;
		break;

	default:
		m_indff = true;
		m_phase = PH_EXECUTE;
		break;
	}
}

void nd812_cpu_device::execute_phase()
{
	const unsigned op = BIT(m_ir, 8, 4);
	const bool tw = m_tw;
	const u16 ea = m_indff ? m_mr : relative_address();
	const u8 field = m_indff ? m_field : m_mf;

	m_tw = false;
	m_indff = false;
	m_phase = PH_FETCH;
	m_icount -= CYCLE;
	increment_pc();

	switch (op)
	{
	case 4: // ANDF
		m_j &= read(field, ea);
		break;

	case 13: // JPS, TWJPS
		if (tw && BIT(m_ir, 5))
		{
			m_jpsf = m_mf;
			m_mf = field;
			m_jpsa = ea;
		}
		write(field, ea, m_pc);
		m_pc = (ea + 1) & 07777;
		break;

	default:
		operand(op, tw && BIT(m_ir, 6), field, ea);
		break;
	}
}


//**************************************************************************
//  GROUP 1 OPERATE
//**************************************************************************

void nd812_cpu_device::multiply()
{
	const bool kom = BIT(m_k, 11);
	bool carry = false;

	m_r = m_j;
	m_j = 0;
	for (int count = 1; count <= 12; count++)
	{
		m_ov = false;
		m_k = (m_k << 1 | BIT(m_j, 11)) & 07777;
		m_j = (m_j << 1) & 07777;
		if (count < 12 && BIT(m_k, 11))
		{
			m_j = add(m_r, m_j, false, carry);
			m_ov = carry;
			if (m_ov)
				m_k = (m_k + 1) & 07777;
		}
	}

	if (kom)
	{
		m_k = add(m_r, m_k, false, carry);
		m_ov = carry;
	}
	if (m_ov)
		m_j = (m_j + 1) & 07777;

	m_r = (m_k & 1) << 11 | m_j >> 1;
	m_s = (m_j & 1) << 11 | m_k >> 1;
}

void nd812_cpu_device::divide()
{
	bool carry;

	m_ov = false;
	add(m_r, m_k ^ 07777, false, carry);
	m_s = m_k;
	if (!carry)
	{
		m_ov = true;
		return;
	}

	for (int count = 1; count <= 12; count++)
	{
		m_ov = BIT(m_k, 11);
		m_k = (m_k << 1 | BIT(m_j, 11)) & 07777;
		m_j = (m_j << 1) & 07777;

		m_s = m_k;
		m_k = add(m_k, (m_r ^ 07777) + 1, false, carry);
		m_ov ^= carry;
		if (m_ov)
			m_j = (m_j + 1) & 07777;
		else
			m_k = m_s;
	}
	m_ov = false;
}

void nd812_cpu_device::arithmetic(u16 inst)
{
	const bool to_k = BIT(inst, 7);
	const bool to_j = BIT(inst, 6);
	const bool use_s = BIT(inst, 2);
	const bool use_r = BIT(inst, 1);
	const bool negate = BIT(inst, 3);
	const bool subtract = BIT(inst, 0);

	if ((!to_j && !to_k) || (use_r && use_s) || (to_j && to_k && (use_r || use_s)))
	{
		LOGMASKED(LOG_UNDEFINED, "%05o: undefined arithmetic code %04o\n", m_ppc, inst);
		return;
	}

	u16 mx, ts;
	if (use_r || use_s)
	{
		mx = use_r ? m_r : m_s;
		ts = to_k ? m_k : m_j;
	}
	else
	{
		mx = m_j;
		ts = m_k;
	}

	bool carry;
	u16 result = add(mx, subtract ? ts ^ 07777 : ts, subtract, carry);
	m_ov ^= carry;
	if (negate)
	{
		result = add(0, result ^ 07777, true, carry);
		m_ov ^= carry;
	}
	if (subtract != negate)
		m_ov = !m_ov;

	if (to_j)
		m_j = result;
	if (to_k)
		m_k = result;
}

void nd812_cpu_device::shift(u16 inst)
{
	const unsigned count = inst & 017;
	const bool rotate = BIT(inst, 4);

	switch (BIT(inst, 6, 2))
	{
	case 0:
		LOGMASKED(LOG_UNDEFINED, "%05o: shift with no register %04o\n", m_ppc, inst);
		break;

	case 1:
	case 2:
		{
			u16 &reg = BIT(inst, 7) ? m_k : m_j;
			for (unsigned n = 0; n < count; n++)
				reg = (reg << 1 | (rotate ? BIT(reg, 11) : 0)) & 07777;
		}
		break;

	case 3:
		{
			u32 pair = u32(m_k) << 12 | m_j;
			for (unsigned n = 0; n < count; n++)
				pair = (pair << 1 | (rotate ? BIT(pair, 23) : 0)) & 077777777;
			m_k = pair >> 12;
			m_j = pair & 07777;
		}
		break;
	}

	if (count > 8)
		m_icount -= count - 8;
}

void nd812_cpu_device::group1(u16 inst)
{
	m_icount -= CYCLE;

	if (BIT(inst, 5))
	{
		shift(inst);
		return;
	}
	if (BIT(inst, 4))
	{
		arithmetic(inst);
		return;
	}

	switch (inst)
	{
	case 01000: // MPY
		multiply();
		m_icount -= 86 - CYCLE;
		break;

	case 01001: // DIV
		divide();
		m_icount -= 88 - CYCLE;
		break;

	case 01002: // RFOV
		m_flag |= BIT(m_j, 11);
		m_ov |= BIT(m_j, 10);
		break;

	case 01003: // IOFF
		m_enint = false;
		break;

	case 01004: // IONH
	case 01005: // IONA
	case 01006: // IONB
	case 01007: // IONN
		m_enint = true;
		m_ion_delay = true;
		m_latch = ((inst & 3) == 3 ? 8 : 0) | ((inst & 3) << 1) | 1;
		break;

	case 01010: // LJSW
		m_j = m_sr_callback() & 07777;
		break;

	case 01011: // LJST
		m_j = status();
		break;

	case 01100: // AND J
		m_j &= m_k;
		break;

	case 01200: // AND K
		m_k &= m_j;
		break;

	case 01300: // AND JK
		m_j &= m_k;
		m_k = m_j;
		break;

	case 01101: // LRFJ
		m_r = m_j;
		break;

	case 01102: // LJFR
		m_j = m_r;
		break;

	case 01103: // EXJR
		std::swap(m_j, m_r);
		break;

	case 01201: // LSFK
		m_s = m_k;
		break;

	case 01202: // LKFS
		m_k = m_s;
		break;

	case 01203: // EXKS
		std::swap(m_k, m_s);
		break;

	case 01204: // LKFJ
		m_k = m_j;
		break;

	case 01301: // LRSFJK
		m_r = m_j;
		m_s = m_k;
		break;

	case 01302: // LJKFRS
		m_j = m_r;
		m_k = m_s;
		break;

	case 01303: // EXJRKS
		std::swap(m_j, m_r);
		std::swap(m_k, m_s);
		break;

	default:
		LOGMASKED(LOG_UNDEFINED, "%05o: undefined group 1 code %04o\n", m_ppc, inst);
		break;
	}
}


//**************************************************************************
//  GROUP 2 OPERATE
//**************************************************************************

void nd812_cpu_device::group2(u16 inst)
{
	const bool sel_k = BIT(inst, 7);
	const bool sel_j = BIT(inst, 6);
	const bool sel_ov = BIT(inst, 5);
	const bool sel_flag = !sel_k && !sel_j && !sel_ov;
	const unsigned code = inst & 7;

	m_icount -= CYCLE;

	// PION and PIOF
	if (inst == 01500 || inst == 01600)
	{
		m_pfint = inst == 01500;
		return;
	}

	// SKPL
	if (inst == 01440)
	{
		if (m_bdpwr)
			skip();
		return;
	}

	bool skip_taken = false;
	if (sel_flag)
	{
		if (BIT(code, 0))
			skip_taken = m_flag != BIT(code, 2);
	}
	else
	{
		const bool zero = (!sel_j || m_j == 0) && (!sel_k || m_k == 0) && (!sel_ov || !m_ov);
		// every selected register must be non-zero (MM Table 4-46)
		const bool nonzero = (!sel_j || m_j != 0) && (!sel_k || m_k != 0) && (!sel_ov || m_ov);
		const bool positive = (!sel_j || !BIT(m_j, 11)) && (!sel_k || !BIT(m_k, 11));
		const bool negative = (!sel_j || BIT(m_j, 11)) && (!sel_k || BIT(m_k, 11));

		switch (code)
		{
		case 1: skip_taken = nonzero; break;
		case 2: skip_taken = positive; break;
		case 3: skip_taken = nonzero && positive; break;
		case 5: skip_taken = zero; break;
		case 6: skip_taken = negative; break;
		case 7: skip_taken = zero || negative; break;
		}
	}

	const bool clear = BIT(inst, 3);
	const bool complement = BIT(inst, 4);
	if (sel_flag)
	{
		if (clear)
			m_flag = false;
		if (complement)
			m_flag = !m_flag;
	}
	if (sel_ov)
	{
		if (clear)
			m_ov = false;
		if (complement)
			m_ov = !m_ov;
	}

	bool carry_j = false, carry_k = false;
	if (sel_j)
	{
		if (clear)
			m_j = 0;
		if (complement)
			m_j ^= 07777;
		if (code == 4)
			m_j = add(m_j, 0, true, carry_j);
	}
	if (sel_k)
	{
		if (clear)
			m_k = 0;
		if (complement)
			m_k ^= 07777;
		if (code == 4)
			m_k = add(m_k, 0, true, carry_k);
	}
	m_ov ^= carry_j != carry_k;

	if (skip_taken)
		skip();
}


//**************************************************************************
//  INPUT/OUTPUT
//**************************************************************************

void nd812_cpu_device::io(u16 word)
{
	switch (word)
	{
	case 07720: // LDREG
		m_jpsa = m_j;
		m_inta = m_k;
		return;

	case 07721: // LDJK
		m_j = m_jpsa;
		m_k = m_inta;
		return;

	case 07722: // RJIB
		m_jpsf |= BIT(m_j, 8, 2);
		m_intf |= BIT(m_j, 6, 2);
		return;
	}

	m_iocom_callback(word);

	for (unsigned pulse = 0; pulse < 4; pulse++)
	{
		if (!BIT(word, 3 - pulse))
			continue;

		const offs_t address = io_address(word, pulse);
		const u8 control = m_devctl.read_byte(address);
		if (pulse == 1 || pulse == 2)
		{
			u16 &reg = (control & EXTK) ? m_k : m_j;
			if (control & DIN)
				reg = m_io.read_word(address) & 07777;
			else
				m_io.write_word(address, reg);
		}
		else
		{
			m_io.write_word(address, 0);
		}

		if (pulse != 3 && (control & EXSKP))
			skip();
	}
}

bool nd812_cpu_device::take_interrupt()
{
	if (!m_enint)
		return false;

	// power fail has no trap address
	if (m_bdpwr && m_pfint)
	{
		m_enint = false;
		m_intf = m_mf;
		m_mf = 0;
		m_inta = 1;
		write(0, m_inta, m_pc);
		m_pc = 2;
		m_icount -= CYCLE;
		return true;
	}

	int line;
	if (m_int_input[INTH_LINE])
		line = INTH_LINE;
	else if (m_int_input[INTA_LINE] && BIT(m_latch, 1))
		line = INTA_LINE;
	else if (m_int_input[INTB_LINE] && BIT(m_latch, 2))
		line = INTB_LINE;
	else if (m_int_input[INTL_LINE] && BIT(m_latch, 3))
		line = INTL_LINE;
	else
		return false;

	const u16 trap = standard_irq_callback(line, u16(m_mf) << 12 | m_pc) & 07777;
	m_enint = false;
	m_intf = m_mf;
	m_mf = 0;
	m_inta = (trap + 1) & 07777;
	write(0, m_inta, m_pc);
	m_pc = (trap + 2) & 07777;
	m_icount -= CYCLE;
	return true;
}

void nd812_cpu_device::cycle_steal()
{
	const u16 addr = m_burst ? m_burst_addr : (m_dma_address_callback() & 07777);
	const u8 lines = m_dma_lines_callback();
	const u8 field = BIT(lines, 4, 2);
	u16 data;
	if (lines & DMA_ALTER)
	{
		data = (read(field, addr) + ((lines & DMA_DIN) ? 1 : 07777)) & 07777;
		write(field, addr, data);
		if (!data)
			m_csmrz_callback(1);
	}
	else if (lines & DMA_DIN)
	{
		data = m_dma_data_in_callback() & 07777;
		write(field, addr, data);
	}
	else
	{
		data = read(field, addr);
		m_dma_data_out_callback(data);
	}

	m_mrdy_callback(1);
	m_burst = bool(m_dma_lines_callback() & DMA_SDCS);
	m_mrdy_callback(0);
	if ((lines & DMA_ALTER) && !data)
		m_csmrz_callback(0);

	m_burst_addr = (addr + 1) & 07777;
	m_icount -= CYCLE;
}


//**************************************************************************
//  EXECUTION
//**************************************************************************

void nd812_cpu_device::execute_run()
{
	while (m_icount > 0)
	{
		if (m_burst)
		{
			cycle_steal();
			continue;
		}

		if (!m_run)
		{
			debugger_wait_hook();
			m_icount = 0;
			break;
		}

		if (m_phase == PH_FETCH)
		{
			if (m_csr && !m_si)
			{
				cycle_steal();
				continue;
			}

			if (m_ion_delay)
				m_ion_delay = false;
			else if (!m_ss && take_interrupt())
				continue;
		}

		switch (m_phase)
		{
		case PH_FETCH:    fetch_phase();       break;
		case PH_XFETCH:   xct_fetch_phase();   break;
		case PH_SECOND:   second_word_phase(); break;
		case PH_INDIRECT: indirect_phase();    break;
		case PH_EXECUTE:  execute_phase();     break;
		}

		if (m_phase == PH_FETCH && m_run)
		{
			if (m_si || m_stop)
				go(false);

			else if (m_bdpwr && !m_pfint)
				go(false);
		}

		if (m_ss && m_run)
			go(false);
	}
}
