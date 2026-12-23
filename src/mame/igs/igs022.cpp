// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi
/************************************************************************************************************

 IGS022 is an encrypted DMA device, most likely an MCU of some sort, with a register file and
 register operations.
 It can safely be swapped between games, so doesn't appear to have any kind of game specific programming.

 The host writes a command to shared RAM 0x200 and its parameters to 0x284-0x29e, then triggers its
 execution through a bit of an IGS025 port (bit 0 of port 2 in The Killing Blade, bit 1 of port 1 in
 Dragon World 3, bit 6 of port 1 on the IGS017 / IGS031 boards).
 32-bit values in shared RAM are stored with the low word first.

 Dragon World 3 (and Dragon World EX) contain a factory ASIC22 test that isn't reachable from the
 test menu (it's at 0x1369bc in drgw3); it checks the global, local and immediate registers, the
 arithmetic operations, the stack, the DMA and the shared RAM. Everything except the DMA test passes;
 the DMA test expects an all-zero result from the data ROM, so it probably needs a test data ROM.
 The test only checks the results, so the internal behaviour of commands 0x10, 0x42, 0x2d and 0x5a
 (and the frame pointer at 0x2aa) is deduced.

 TODO: everything below is unimplemented and logged when used. The internal ROM of the device isn't
 dumped: a decap / dump is needed for a complete emulation.
 - command 0x47 (lhzb2, slqz2): no parameters and no result read back, its purpose is unknown
 - command 0x64 (hardware test in the ASIC22 test): the result isn't known
 - commands 0x1a (parameters in 0x2a4/0x2a6) and 0x78: helpers for them exist in the Dragon World 3
   program ROMs, but nothing calls them
 - command 0x6d operation 3 (never used, excluded from the ASIC22 test), operations 0xb (move) and
   0xc (swap) (checked by the ASIC22 test, but it never selects them)
 - DMA mode 7 and DMA mode bits 3-7
 - completion codes written to 0x202 for commands 0x10 and 0x42 (not written, not logged)

************************************************************************************************************/

#include "emu.h"
#include "igs022.h"

#include "multibyte.h"

#include <sstream>

#define LOG_DMA      (1U << 1)
#define LOG_STACK    (1U << 2)
#define LOG_CMD_6D   (1U << 3)

//#define VERBOSE (LOG_GENERAL | LOG_DMA | LOG_STACK | LOG_CMD_6D)
#define VERBOSE (0)
#include "logmacro.h"

igs022_device::igs022_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, IGS022, tag, owner, clock)
	, m_regs{0}
	, m_local{0}
	, m_frame{0}
	, m_frame_depth(0)
	, m_local_ptr(0)
	, m_stack{0}
	, m_stack_ptr(0)
	, m_sharedprotram(*this, "sharedprotram")
	, m_rom(*this, DEVICE_SELF)
{
}

void igs022_device::device_start()
{
	save_item(NAME(m_regs));
	save_item(NAME(m_local));
	save_item(NAME(m_frame));
	save_item(NAME(m_frame_depth));
	save_item(NAME(m_local_ptr));
	save_item(NAME(m_stack));
	save_item(NAME(m_stack_ptr));
}

void igs022_device::device_reset()
{
	if (!m_sharedprotram)
		fatalerror("%s: IGS022 sharedprotram was not set!\n", machine().describe_context());

	// the internal MCU boot code automatically does this DMA
	// and puts the version # of the data rom in ram

	// reset regs, local frames and stack
	std::fill(std::begin(m_regs),  std::end(m_regs),  0);
	std::fill(std::begin(m_local), std::end(m_local), 0);
	std::fill(std::begin(m_frame), std::end(m_frame), 0);
	m_frame_depth = 0;
	m_local_ptr = 0;
	std::fill(std::begin(m_stack), std::end(m_stack), 0);
	m_stack_ptr = 0;

	// fill ram with 0xa55a pattern
	for (int i = 0; i < 0x4000 / 2; i++)
		m_sharedprotram[i] = 0xa55a;

	// the initial auto-DMA
	u16 src        = get_u16le(&m_rom[0x100]);
	const u32 dst  = get_u16le(&m_rom[0x102]);
	const u16 size = get_u16le(&m_rom[0x104]);
	u16 mode       = get_u16be(&m_rom[0x106]);

	src >>= 1;

	do_dma(src, dst, size, mode);

	// there is also a version ID? (or is it some kind of checksum) that is stored in the data rom, and gets copied..
	// Dragon World 3 checks it
	// Setting 0x3002a0 to #3 causes Dragon World 3 to skip this check
	m_sharedprotram[0x2a2 / 2] = get_u16le(&m_rom[0x114]);
}

// From IGS022 ROM to shared protection RAM
void igs022_device::do_dma(u16 src, u16 dst, u16 size, u16 mode)
{
	LOGMASKED(LOG_DMA, "%s: IGS022 DMA src %04x, dst %04x, size %04x, mode %04x\n", machine().describe_context(), src, dst, size, mode);

	/*
	P_SRC  = 0x300290 (offset from prot rom base)
	P_DST  = 0x300292 (words from 0x300000)
	P_SIZE = 0x300294 (words)
	P_MODE = 0x300296

	Mode 0 plain copy
	Mode 1,2,3 rom table based ops
	Mode 4 fixed data ('IGS ') based ops
	Mode 5 swap bytes
	Mode 6 swap nibbles
	*/

	const u16 param = mode >> 8;

	// the initial auto-DMA on killbld/slqz2/lhzb2 has 0x10 set, drgw3 has 0x18 set, not sure how they affect the operation.
	if (mode & 0x00f8)
		logerror("%s: IGS022 DMA mode bits %04x set, not implemented\n", machine().describe_context(), mode & 0x00f8);

	mode &= 0x7; // what are the other bits?

	switch (mode)
	{
	case 0: case 1: case 2: case 3: case 4:
		/*
		    modes 1-3 modify the data being transferred using a 0x100 byte table stored at the start of the protection rom.

		    The param used with the mode gives a start offset into the table.

		    Odd offsets cause an overflow.
		*/
		for (int x = 0; x < size; x++)
		{
			u16 dat = get_u16le(&m_rom[(src + x) << 1]);

			const u8 extraoffset        =   param & 0xff;
			const u8 taboff             =   ((x * 2) + extraoffset) & 0xff; // must allow for overflow in instances of odd offsets

			// the basic decryption table is at the start of the mcu data rom!
			u16 extraxor                =   get_u16le(&m_rom[taboff]);

			switch (mode)
			{
//          case 0: plain copy
			case 1: dat -= extraxor;    break;
			case 2: dat += extraxor;    break;
			case 3: dat ^= extraxor;    break;
			case 4:
				extraxor = 0;

				if ((x & 0x003) == 0x000) extraxor |= 0x0049; // 'I'
				if ((x & 0x003) == 0x001) extraxor |= 0x0047; // 'G'
				if ((x & 0x003) == 0x002) extraxor |= 0x0053; // 'S'
				if ((x & 0x003) == 0x003) extraxor |= 0x0020; // ' '

				if ((x & 0x300) == 0x000) extraxor |= 0x4900; // 'I'
				if ((x & 0x300) == 0x100) extraxor |= 0x4700; // 'G'
				if ((x & 0x300) == 0x200) extraxor |= 0x5300; // 'S'
				if ((x & 0x300) == 0x300) extraxor |= 0x2000; // ' '

				LOGMASKED(LOG_DMA, "%s: IGS022 DMA mode 4 -> %06x | %04x (%04x)\n", machine().describe_context(), (dst + x) * 2, dat, (u16)(dat - extraxor));

				dat -= extraxor;
				break;
			}

			m_sharedprotram[dst + x] = dat;
		}
		break;

	case 5: // byteswapped copy
		for (int x = 0; x < size; x++)
		{
			const u16 dat = get_u16be(&m_rom[(src + x) << 1]);

			m_sharedprotram[dst + x] = dat;
		}
		break;

	case 6: // nibble swapped copy
		for (int x = 0; x < size; x++)
		{
			u16 dat = get_u16le(&m_rom[(src + x) << 1]);

			dat = ((dat & 0xf0f0) >> 4) | ((dat & 0x0f0f) << 4);

			m_sharedprotram[dst + x] = dat;
		}
		break;

	case 7:
		logerror("%s: IGS022 DMA mode %04x not implemented\n", machine().describe_context(), mode);
		// not used by killbld
		// weird mode, the params get left in memory? - maybe it's a NOP?
		break;

	default:
		logerror("%s: IGS022 DMA unhandled copy mode!: %d, src: %04x, dst: %04x, size: %04x, param: %02x\n", machine().describe_context(), mode, src, dst, size, param);
		// not used by killbld
		// invalid?
	}
}

void igs022_device::push_stack(u32 data)
{
	if (m_stack_ptr < STACK_SIZE - 1)
		++m_stack_ptr;

	m_stack[m_stack_ptr] = data;
}

u32 igs022_device::pop_stack()
{
	const u32 data = m_stack[m_stack_ptr];

	if (m_stack_ptr > 0)
		--m_stack_ptr;

	return data;
}

std::string igs022_device::stack_as_string() const
{
	std::ostringstream stream;
	stream << "stack:";

	for (int i = 0; i <= m_stack_ptr; ++i)
		util::stream_format(stream, " %08x", m_stack[i]);

	return std::move(stream).str();
}

// 32-bit values are stored in the shared RAM with the low word first
u32 igs022_device::read_shared_u32(offs_t offset) const
{
	return m_sharedprotram[offset / 2] | (u32(m_sharedprotram[(offset / 2) + 1]) << 16);
}

void igs022_device::write_shared_u32(offs_t offset, u32 data)
{
	m_sharedprotram[offset / 2] = data & 0xffff;
	m_sharedprotram[(offset / 2) + 1] = data >> 16;
}

u16 igs022_device::local_base() const
{
	return m_frame_depth ? m_frame[m_frame_depth - 1] : 0;
}

/*
  Registers used by command 6d:
  0x000-0x0ff  immediate
  0x100-0x1ff  global
  0x200-0x2ff  local, relative to the frame allocated by the last command 5a
  0x300        push (destination only)
  0x400        pop (source only)
*/
u32 igs022_device::read_reg(u16 offset)
{
	switch (offset & 0xf00)
	{
		case 0x000:
		case 0x100:
			return m_regs[offset & 0x1ff];

		case 0x200:
			return m_local[(local_base() + (offset & 0xff)) % LOCAL_SIZE];

		case 0x400:
			return pop_stack();

		default:
			logerror("%s: IGS022 read from invalid register %04x\n", machine().describe_context(), offset);
			return 0;
	}
}

void igs022_device::write_reg(u16 offset, u32 data)
{
	switch (offset & 0xf00)
	{
		case 0x000:
		case 0x100:
			m_regs[offset & 0x1ff] = data;
			break;

		case 0x200:
			m_local[(local_base() + (offset & 0xff)) % LOCAL_SIZE] = data;
			break;

		case 0x300:
			push_stack(data);
			break;

		default:
			logerror("%s: IGS022 write to invalid register %04x = %08x\n", machine().describe_context(), offset, data);
			break;
	}
}

void igs022_device::handle_command()
{
	const u16 cmd = m_sharedprotram[0x200 / 2];

	switch (cmd)
	{
		case 0x10: // Clear stack (used by the Dragon World 3 ASIC22 test)
			m_stack_ptr = 0;
			break;

		case 0x12: // Push
		{
			const u32 data = read_shared_u32(0x288);

			push_stack(data);

			LOGMASKED(LOG_STACK, "%s: IGS022 command %04x: PUSH {288, 28a} (%08x) %s\n", machine().describe_context(), cmd, data, stack_as_string());

			m_sharedprotram[0x202 / 2] = 0x23; // this mode complete?
			break;
		}

		case 0x2d: // Free the local frame allocated by the last command 5a
			if (m_frame_depth)
				m_local_ptr = m_frame[--m_frame_depth];
			else
				logerror("%s: IGS022 command %04x: no local frame to free\n", machine().describe_context(), cmd);

			m_sharedprotram[0x2aa / 2] = m_local_ptr;
			m_sharedprotram[0x202 / 2] = 0x3c; // this mode complete?
			break;

		case 0x42: // Reset local frames and stack
			m_frame_depth = 0;
			m_local_ptr = 0;
			m_stack_ptr = 0;
			m_sharedprotram[0x2aa / 2] = m_local_ptr;
			break;

		case 0x45: // Pop
		{
			const u32 data = pop_stack();

			write_shared_u32(0x28c, data);

			LOGMASKED(LOG_STACK, "%s: IGS022 command %04x: POP {28c, 28e} (%08x) %s\n", machine().describe_context(), cmd, data, stack_as_string());

			m_sharedprotram[0x202 / 2] = 0x56; // this mode complete?
			break;
		}

		case 0x4f: // DMA from protection ROM (memcpy with encryption / scrambling)
		{
			LOGMASKED(LOG_DMA, "%s: IGS022 command %04x: DMA\n", machine().describe_context(), cmd);

			const u16 src  = m_sharedprotram[0x290 / 2] >> 1; // External mcu data is 8 bit and addressed as such
			const u32 dst  = m_sharedprotram[0x292 / 2];
			const u16 size = m_sharedprotram[0x294 / 2];
			const u16 mode = m_sharedprotram[0x296 / 2];

			do_dma(src, dst, size, mode);

			m_sharedprotram[0x202 / 2] = 0x5e; // this mode complete?
			break;
		}

		case 0x5a: // Allocate a local frame of {284} registers
			if (m_frame_depth < MAX_FRAMES)
			{
				m_frame[m_frame_depth++] = m_local_ptr;
				m_local_ptr += m_sharedprotram[0x284 / 2] & 0xff;
			}
			else
			{
				logerror("%s: IGS022 command %04x: too many local frames\n", machine().describe_context(), cmd);
			}

			m_sharedprotram[0x2aa / 2] = m_local_ptr;
			m_sharedprotram[0x202 / 2] = 0x4b; // this mode complete?
			break;

		case 0x6d: // Set/Get values to/from ASIC RAM, arithmetic operations on them
			handle_command_6d();
			break;

		case 0x1a:
		case 0x47:
		case 0x64:
		case 0x78:
			logerror("%s: IGS022 command %04x: not implemented\n", machine().describe_context(), cmd);
			break;

		default:
			logerror("%s: IGS022 command %04x: unknown\n", machine().describe_context(), cmd);
			break;
	}
}

/*
  Set/Get values to/from ASIC RAM, arithmetic operations on them

  {298}: source 1 register, {29a}: source 2 register, {29c}: destination register, {29e}: operation
  For SET the value is in {298, 29a}, for GET the result is returned in {29c, 29e}.

  The operations and their operands are verified with the ASIC22 test found in the Dragon World 3
  program ROMs (not reachable from the test menu), including the shifts: bit 4 of the count is ignored
  and a count with bit 5 set gives 0 (the test fails if the count is masked with 0x3f or 0x0f)
*/
void igs022_device::handle_command_6d()
{
	const u16 src1 = m_sharedprotram[0x298 / 2];
	const u16 src2 = m_sharedprotram[0x29a / 2];
	const u16 dst  = m_sharedprotram[0x29c / 2];
	const u16 op   = m_sharedprotram[0x29e / 2];

	switch (op)
	{
		case 0x0: // Add
		case 0x1: // Subtract (src1 - src2)
		case 0x2: // Multiply (low 32 bits)
		case 0x4: // And
		case 0x5: // Or
		case 0x6: // Xor
		case 0x7: // Shift left
		case 0x8: // Shift right
		{
			const u32 data1 = read_reg(src1);
			const u32 data2 = read_reg(src2);
			const u8 shift = data2 & 0x2f; // bit 4 of the count is ignored (verified, see above)
			u32 res = 0;

			switch (op)
			{
				case 0x0: res = data1 + data2; break;
				case 0x1: res = data1 - data2; break;
				case 0x2: res = data1 * data2; break;
				case 0x4: res = data1 & data2; break;
				case 0x5: res = data1 | data2; break;
				case 0x6: res = data1 ^ data2; break;
				case 0x7: res = (shift < 32) ? (data1 << shift) : 0; break;
				case 0x8: res = (shift < 32) ? (data1 >> shift) : 0; break;
			}

			write_reg(dst, res);

			LOGMASKED(LOG_CMD_6D, "%s: IGS022 command 006d: [%04x] = [%04x] (%08x) op %x [%04x] (%08x) = %08x\n", machine().describe_context(), dst, src1, data1, op, src2, data2, res);
			break;
		}

		case 0x9: // Set value (Shared Protection RAM -> ASIC RAM)
		{
			const u32 data = read_shared_u32(0x298);

			write_reg(dst, data);

			LOGMASKED(LOG_CMD_6D, "%s: IGS022 command 006d: SET [%04x] = {298, 29a} (%08x)\n", machine().describe_context(), dst, data);
			break;
		}

		case 0xa: // Get value (ASIC RAM -> Shared Protection RAM)
		{
			const u32 data = read_reg(src1);

			write_shared_u32(0x29c, data);

			LOGMASKED(LOG_CMD_6D, "%s: IGS022 command 006d: GET {29c, 29e} = [%04x] (%08x)\n", machine().describe_context(), src1, data);
			break;
		}

		case 0x3:
		case 0xb: // Move
		case 0xc: // Swap
			logerror("%s: IGS022 command 006d: operation %x not implemented (%04x %04x %04x)\n", machine().describe_context(), op, src1, src2, dst);
			break;

		default:
			logerror("%s: IGS022 command 006d: unknown operation %04x (%04x %04x %04x)\n", machine().describe_context(), op, src1, src2, dst);
			break;
	}

	m_sharedprotram[0x202 / 2] = 0x7c; // this mode complete?
}

DEFINE_DEVICE_TYPE(IGS022, igs022_device, "igs022", "IGS022 encrypted DMA device")
