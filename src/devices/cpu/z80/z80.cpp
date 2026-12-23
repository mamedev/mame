// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Andrei I. Holub
/*****************************************************************************

    ZiLOG Z80 emulator

    Decoded by the opcode bit fields (x = op[7:6], y = op[5:3], z = op[2:0]).
    DD/FD prefixes latch m_xy (0 = HL, 1 = IX, 2 = IY), swap the H/L/HL slots
    in m_reg/m_rp in place, and re-enter the main fetch loop through SA_XY.
    Mid-instruction timeslice pauses record m_mode, m_op and m_step (1-based;
    0 means at an instruction boundary).

    TODO:
    - Interrupt mode 0 should be able to execute arbitrary opcodes
    - If LD A,I or LD A,R is interrupted, P/V flag gets reset, even if IFF2
      was set before this instruction (implemented, but not enabled: we need
      document Z80 types first, see below)
    - Ideally, the tiny differences between Z80 types should be supported,
      currently known differences:
      - LD A,I/R P/V flag reset glitch is fixed on CMOS Z80
      - OUT (C),0 outputs 0 on NMOS Z80, $FF on CMOS Z80
      - SCF/CCF X/Y flags is ((flags | A) & 0x28) on SGS/SHARP/ZiLOG NMOS Z80,
        (flags & A & 0x28).
        However, recent findings say that SCF/CCF X/Y results depend on whether
        or not the previous instruction touched the flag register.
      This Z80 emulator assumes a ZiLOG NMOS model.

*****************************************************************************/

#include "emu.h"
#include "z80.h"
#include "z80dasm.h"
#include "z80.ipp"

#define LOG_UNDOC (1U << 2)

#define VERBOSE (LOG_UNDOC)
#include "logmacro.h"


/***************************************************************
 * Enter halt state; write 1 to callback on first execution
 ***************************************************************/
void z80_device::halt()
{
	if (!m_halt)
	{
		m_halt = 1;
		set_service_attention<SA_HALT, 1>();
		m_halt_cb(1);
	}
}

/***************************************************************
 * Leave halt state; write 0 to callback
 ***************************************************************/
void z80_device::leave_halt()
{
	if (m_halt)
	{
		m_halt = 0;
		set_service_attention<SA_HALT, 0>();
		m_halt_cb(0);
	}
}

/***************************************************************
 * DAA
 ***************************************************************/
void z80_device::daa()
{
	u8 a = A;
	if (m_f.n)
	{
		if (m_f.h() || ((A & 0xf) > 9)) a -= 6;
		if (m_f.c || (A > 0x99)) a -= 0x60;
	}
	else
	{
		if (m_f.h() || ((A & 0xf) > 9)) a += 6;
		if (m_f.c || (A > 0x99)) a += 0x60;
	}
	{
		QT = 0;
		// keep N
		m_f.s_val = m_f.z_val = m_f.pv_val = m_f.yx_val = a;
		m_f.h_val = A ^ a;
		m_f.c = m_f.c || A > 0x99;
	}
	A = a;
}

void z80_device::block_io_interrupted_flags()
{
	m_f.yx_val = PC >> 8;

	const u8 pv_old = m_f.pv();
	if (m_f.c)
	{
		m_f.h_val = 0;
		if (TDAT8 & 0x80)
		{
			m_f.pv_val = (B - 1) & 0x07;
			if ((B & 0x0f) == 0x00) m_f.h_val = HF;
		}
		else
		{
			m_f.pv_val = (B + 1) & 0x07;
			if ((B & 0x0f) == 0x0f) m_f.h_val = HF;
		}
	}
	else
	{
		m_f.pv_val = B & 0x07;
	}
	m_f.pv_val = (pv_old ^ m_f.pv()) & PF;
}

void z80_device::illegal_1(u8 opcode)
{
	LOGMASKED(LOG_UNDOC, "ill. opcode $%02x ($%04x)\n", opcode, u16(PC - 1));
}

void z80_device::illegal_2(u8 prefix, u8 opcode)
{
	LOGMASKED(LOG_UNDOC, "ill. opcode $%02x $%02x\n", prefix, opcode);
}

void z80_device::apply_xy()
{
	const u8 xy = m_xy & 3;
	const u8 done = m_xy & XY_DONE;
	if (xy == 1)
		set_xy(1);
	else if (xy == 2)
		set_xy(2);
	else
		clear_xy();
	if (xy)
		m_xy |= done; // the instruction under the prefix may be paused mid-execution
}



/****************************************************************************
 * Processor initialization
 ****************************************************************************/
void z80_device::device_validity_check(validity_checker &valid) const
{
	cpu_device::device_validity_check(valid);

	if (4 > m_m1_cycles)
		osd_printf_error("M1 cycles %u is less than minimum 4\n", m_m1_cycles);
	if (3 > m_mreq_cycles)
		osd_printf_error("MREQ cycles %u is less than minimum 3\n", m_mreq_cycles);
	if (4 > m_iorq_cycles)
		osd_printf_error("IORQ cycles %u is less than minimum 4\n", m_iorq_cycles);
}

void z80_device::device_start()
{
	save_item(NAME(PRVPC));
	save_item(NAME(PC));
	save_item(NAME(SP));
	save_item(NAME(AF));
	save_item(NAME(BC));
	save_item(NAME(DE));
	save_item(NAME(HL));
	save_item(NAME(IX));
	save_item(NAME(IY));
	save_item(NAME(WZ));
	save_item(NAME(AF2));
	save_item(NAME(BC2));
	save_item(NAME(DE2));
	save_item(NAME(HL2));
	save_item(NAME(QT));
	save_item(NAME(Q));
	save_item(NAME(R));
	save_item(NAME(R2));
	save_item(NAME(m_iff1));
	save_item(NAME(m_iff2));
	save_item(NAME(m_halt));
	save_item(NAME(m_im));
	save_item(NAME(I));
	save_item(NAME(m_nmi_state));
	save_item(NAME(m_irq_state));
	save_item(NAME(m_wait_state));
	save_item(NAME(m_busreq_state));
	save_item(NAME(m_busack_state));
	save_item(NAME(m_ea));
	save_item(NAME(m_service_attention));
	save_item(NAME(m_tmp_irq_vector));
	save_item(NAME(m_shared_data.w));
	save_item(NAME(m_shared_data2.w));
	save_item(NAME(m_irtmp.w));
	save_item(NAME(m_xy));
	save_item(NAME(m_mode));
	save_item(NAME(m_op));
	save_item(NAME(m_step));

	// Reset registers to their initial values
	PRVPC = 0;
	PC = 0;
	SP = 0;
	AF = 0;
	set_f(0);
	Q = 0;
	QT = 0;
	BC = 0;
	DE = 0;
	HL = 0;
	IX = 0;
	IY = 0;
	WZ = 0;
	AF2 = 0;
	BC2 = 0;
	DE2 = 0;
	HL2 = 0;
	R = 0;
	R2 = 0;
	m_iff1 = 0;
	m_iff2 = 0;
	m_halt = 0;
	m_im = 0;
	I = 0;
	m_nmi_state = 0;
	m_irq_state = 0;
	m_wait_state = 0;
	m_busreq_state = 0;
	m_busack_state = 0;
	m_ea = 0;
	m_service_attention = 0;
	m_irtmp.w = 0;

	space(AS_PROGRAM).cache(m_args);
	space(has_space(AS_OPCODES) ? AS_OPCODES : AS_PROGRAM).cache(m_opcodes);
	space(AS_PROGRAM).specific(m_data);
	space(AS_IO).specific(m_io);

	IX = IY = 0xffff; // IX and IY are FFFF after a reset!
	m_f.z_val = 0; // Zero flag is set

	// set up the state table
	state_add(STATE_GENPC,     "PC",        PC).callimport();
	state_add(STATE_GENPCBASE, "CURPC",     PRVPC).callimport().noshow();
	state_add(Z80_SP,          "SP",        SP);
	state_add(STATE_GENFLAGS,  "GENFLAGS",  F).noshow().formatstr("%8s");
	state_add(Z80_A,           "A",         A).noshow();
	state_add(Z80_F,           "F",         F).noshow().callimport().callexport();
	state_add(Z80_B,           "B",         B).noshow();
	state_add(Z80_C,           "C",         C).noshow();
	state_add(Z80_D,           "D",         D).noshow();
	state_add(Z80_E,           "E",         E).noshow();
	state_add(Z80_H,           "H",         H).noshow();
	state_add(Z80_L,           "L",         L).noshow();
	state_add(Z80_AF,          "AF",        AF).callimport().callexport();
	state_add(Z80_BC,          "BC",        BC);
	state_add(Z80_DE,          "DE",        DE);
	state_add(Z80_HL,          "HL",        HL);
	state_add(Z80_IX,          "IX",        IX);
	state_add(Z80_IY,          "IY",        IY);
	state_add(Z80_AF2,         "AF2",       AF2);
	state_add(Z80_BC2,         "BC2",       BC2);
	state_add(Z80_DE2,         "DE2",       DE2);
	state_add(Z80_HL2,         "HL2",       HL2);
	state_add(Z80_WZ,          "WZ",        WZ);
	state_add(Z80_R,           "R",         m_irtmp.b.l).callimport().callexport();
	state_add(Z80_I,           "I",         I);
	state_add(Z80_IR,          "IR",        m_irtmp.w).noshow().callimport().callexport();
	state_add(Z80_IM,          "IM",        m_im).mask(0x3);
	state_add(Z80_IFF1,        "IFF1",      m_iff1).mask(0x1);
	state_add(Z80_IFF2,        "IFF2",      m_iff2).mask(0x1);
	state_add(Z80_HALT,        "HALT",      m_halt).mask(0x1);

	// set our instruction counter
	set_icountptr(m_icount);

	init_exec_fn<z80_device>();
}

/****************************************************************************
 * Do a reset
 ****************************************************************************/
void z80_device::device_reset()
{
	leave_halt();

	clear_xy();
	m_mode = MODE_FETCH;
	m_op = 0;
	m_step = 0;
	PC = 0;
	WZ = PC;
	I = 0;
	R = 0;
	R2 = 0;
	m_iff1 = 0;
	m_iff2 = 0;

	set_service_attention<SA_NMI_PENDING, 0>();
	set_service_attention<SA_AFTER_EI, 0>();
	set_service_attention<SA_AFTER_LDAIR, 0>();
}

void z80_device::device_pre_save()
{
	F = get_f();
}

void z80_device::device_post_load()
{
	set_f(F);
	apply_xy();
}
/****************************************************************************
 * Execute 'cycles' T-states.
 ****************************************************************************/
void z80_device::execute_run()
{
	if (m_wait_state)
	{
		m_icount = 0; // stalled
		return;
	}

	(this->*m_exec_fn)();
}

// BUSREQ pin asserted or released since the last look; returns true when the run ends here
Z80_NOINLINE bool z80_device::service_busreq()
{
	if (m_busreq_state)
	{
		if (!m_busack_state)
		{
			m_busack_state = 1;
			m_busack_cb(1);
		}
		if (m_icount > 0)
			m_icount = 0;
		return true;
	}
	// the callback may abort the timeslice; the fetch still starts, so a BUSREQ
	// re-asserted from the callback stops the Z80 after exactly one instruction
	set_service_attention<SA_BUSREQ, 0>();
	if (m_busack_state)
	{
		m_busack_state = 0;
		m_busack_cb(0);
	}
	return false;
}

void z80_device::execute_set_input(int inputnum, int state)
{
	switch (inputnum)
	{
	case Z80_INPUT_LINE_BUSREQ:
		if (m_busreq_state == CLEAR_LINE && state != CLEAR_LINE)
			set_service_attention<SA_BUSREQ, 1>();
		m_busreq_state = state;
		break;

	case INPUT_LINE_NMI:
		// mark an NMI pending on the rising edge (not at the same time RESET is cleared)
		if (m_nmi_state == CLEAR_LINE && state != CLEAR_LINE && total_cycles())
			set_service_attention<SA_NMI_PENDING, 1>();
		m_nmi_state = state;
		break;

	case INPUT_LINE_IRQ0:
		// update the IRQ state via the daisy chain
		m_irq_state = state;
		if (daisy_chain_present())
			m_irq_state = (daisy_update_irq_state() == ASSERT_LINE) ? ASSERT_LINE : m_irq_state;
		if (m_irq_state != CLEAR_LINE)
			set_service_attention<SA_IRQ_ON, 1>();
		else
			set_service_attention<SA_IRQ_ON, 0>();

		// the main execute loop will take the interrupt
		break;

	case Z80_INPUT_LINE_WAIT:
		m_wait_state = state;
		break;

	default:
		break;
	}
}

/**************************************************************************
 * STATE IMPORT/EXPORT
 **************************************************************************/
void z80_device::state_import(const device_state_entry &entry)
{
	switch (entry.index())
	{
	case STATE_GENPCBASE:
		PC = PRVPC;
		[[fallthrough]];
	case STATE_GENPC:
		PRVPC = PC;
		clear_xy();
		m_mode = MODE_FETCH;
		m_op = 0;
		m_step = 0;
		set_service_attention<SA_AFTER_EI, 0>();
		if (HAS_LDAIR_QUIRK)
			set_service_attention<SA_AFTER_LDAIR, 0>();
		break;

	case Z80_F: case Z80_AF:
		set_f(F);
		break;
	case Z80_IR:
		I = m_irtmp.b.h;
		[[fallthrough]];
	case Z80_R:
		R = m_irtmp.b.l & 0x7f;
		R2 = m_irtmp.b.l & 0x80;
		break;

	default:
		fatalerror("CPU_IMPORT_STATE() called for unexpected value\n");
	}
}

void z80_device::state_export(const device_state_entry &entry)
{
	switch (entry.index())
	{
	case Z80_F: case Z80_AF:
		F = get_f();
		break;
	case Z80_IR: case Z80_R:
		m_irtmp.w = (I << 8) | ((R & 0x7f) | (R2 & 0x80));
		break;

	default:
		fatalerror("CPU_EXPORT_STATE() called for unexpected value\n");
	}
}

void z80_device::state_string_export(const device_state_entry &entry, std::string &str) const
{
	switch (entry.index())
	{
	case STATE_GENFLAGS:
		str = string_format("%c%c%c%c%c%c%c%c",
			m_f.s()         ? 'S':'.',
			m_f.z()         ? 'Z':'.',
			m_f.yx() & 0x20 ? 'Y':'.',
			m_f.h()         ? 'H':'.',
			m_f.yx() & 0x08 ? 'X':'.',
			m_f.pv()        ? 'P':'.',
			m_f.n           ? 'N':'.',
			m_f.c           ? 'C':'.');
		break;
	}
}

/**************************************************************************
 * disassemble - call the disassembly helper function
 **************************************************************************/
std::unique_ptr<util::disasm_interface> z80_device::create_disassembler()
{
	return std::make_unique<z80_disassembler>();
}

z80_device::z80_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: z80_device(mconfig, Z80, tag, owner, clock)
{
}

z80_device::z80_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock) :
	cpu_device(mconfig, type, tag, owner, clock),
	z80_daisy_chain_interface(mconfig, *this),
	m_program_config("program", ENDIANNESS_LITTLE, 8, 16, 0),
	m_opcodes_config("opcodes", ENDIANNESS_LITTLE, 8, 16, 0),
	m_io_config("io", ENDIANNESS_LITTLE, 8, 16, 0),
	m_irqack_cb(*this),
	m_refresh_cb(*this),
	m_nomreq_cb(*this),
	m_halt_cb(*this),
	m_busack_cb(*this),
	m_m1_cycles(4),
	m_mreq_cycles(3),
	m_iorq_cycles(4),
	m_exec_fn(&z80_device::execute_run_impl<z80_device, false, false>),
	m_reg{ &B, &C, &D, &E, &H, &L, &m_scratch, &A },
	m_reg_plain{ &B, &C, &D, &E, &H, &L, &m_scratch, &A },
	m_rp{ &m_bc, &m_de, &m_hl, &m_sp },
	m_scratch(0),
	m_xy(0),
	m_mode(MODE_FETCH),
	m_op(0),
	m_step(0)
{
}

device_memory_interface::space_config_vector z80_device::memory_space_config() const
{
	if (has_configured_map(AS_OPCODES))
	{
		return space_config_vector {
				std::make_pair(AS_PROGRAM, &m_program_config),
				std::make_pair(AS_OPCODES, &m_opcodes_config),
				std::make_pair(AS_IO,      &m_io_config) };
	}
	else
	{
		return space_config_vector {
				std::make_pair(AS_PROGRAM, &m_program_config),
				std::make_pair(AS_IO,      &m_io_config) };
	}
}

DEFINE_DEVICE_TYPE(Z80, z80_device, "z80", "Zilog Z80")
