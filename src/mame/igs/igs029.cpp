// license:BSD-3-Clause
// copyright-holders:Luca Elia
/*

 IGS029 is probably an MCU (it has its own 8 MHz XTAL on Jungle King V302US) that executes
 commands sent by the host. It has a 32-bit register file and a set of simple register
 operations used by the games for some calculations, and it reads the DIP switches and
 drives some outputs (e.g. sound banking, coin counters) on behalf of the host.

 The internal ROM isn't dumped: a decap / dump is needed for a complete emulation.
 Everything below is deduced from the game code.

 Transfer:
 the host puts a byte on the data latch then raises the IRQ line. On each rising edge,
 if no reply is pending the byte is appended to the command, otherwise the next reply byte
 is put on the data latch for the host to read. When the command is complete the reply is
 prepared, and its first byte is latched on the same edge.

 Some PCBs (Tarzan V107) also connect a handshake: the host writes a 2-bit sequence number
 (plus a "first byte of the command" flag in bit 3) before raising the IRQ line, and waits
 for the IGS029 to return the sequence number + 1 and a ready signal before reading the
 data latch. The others (Manguan Caishen, Long Hu Zhengba 2, Jungle King V302US) just
 toggle the IRQ line.

 Command: length (including itself and the checksum), command byte, parameters, checksum (XOR
 of all the previous bytes).
 Reply: length (including itself), data (32-bit values are sent least significant byte first).

 Commands:
 03 04/0f/19/3c/55    get register 50/10/55/58/20
 03 1c/30/31          ? (reply 01)
 03 39                read port (DIP switches)
 04 02 xx             ? (reply 01)
 04 48 xx             reset ? (reply 01)
 04 58 rr             get register rr
 05 5a dd pp          write dd to port pp
 07 15/21/44/50/64 v  set register 50/10/20/55/58 to the 32-bit value v
 07 2c op a b c       register operation (the operation codes look obfuscated)
 07 3b op a b c       register operation (the operation codes look obfuscated)
 08 23 v rr           set register rr to the 32-bit value v
 08 73 rr v           set register 30+rr to the 32-bit value v

 TODO:
 - commands 03 1c, 03 30, 03 31, 04 02 and 04 48 aren't understood and only reply 01
 - command 04 66 (Tarzan V107, reply with a 32-bit value) isn't emulated
 - only the register operations seen in the games are emulated, two of them are unconfirmed, and
   07 2c 35 (Tarzan V107) isn't emulated
 - the behaviour on a checksum error and on a command sent while a reply is pending is unknown
 - when the ready signal goes low is unknown
 - the internal ROM probably differs between games, like the commands they use

*/

#include "emu.h"
#include "igs029.h"

#include "multibyte.h"

#define LOG_CMD     (1U << 1)

//#define VERBOSE (LOG_GENERAL | LOG_CMD)
#include "logmacro.h"


DEFINE_DEVICE_TYPE(IGS029, igs029_device, "igs029", "IGS029")

igs029_device::igs029_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, IGS029, tag, owner, clock),
	m_in_port_cb(*this, 0xff),
	m_out_port_cb(*this)
{
}

void igs029_device::device_start()
{
	std::fill(std::begin(m_send_buf), std::end(m_send_buf), 0);
	std::fill(std::begin(m_recv_buf), std::end(m_recv_buf), 0);
	std::fill(std::begin(m_reg), std::end(m_reg), 0);
	m_send_data = m_recv_data = 0;
	m_irq = 0;
	m_seq_in = m_seq_out = 0;

	save_item(NAME(m_send_data));
	save_item(NAME(m_recv_data));
	save_item(NAME(m_send_buf));
	save_item(NAME(m_recv_buf));
	save_item(NAME(m_send_len));
	save_item(NAME(m_recv_len));
	save_item(NAME(m_recv_pos));
	save_item(NAME(m_reg));
	save_item(NAME(m_irq));
	save_item(NAME(m_seq_in));
	save_item(NAME(m_seq_out));
}

void igs029_device::device_reset()
{
	m_send_len = m_recv_len = m_recv_pos = 0;
}


/***************************************************************************
    Host interface
***************************************************************************/

void igs029_device::data_w(u8 data)
{
	m_send_data = data;
}

u8 igs029_device::data_r()
{
	return m_recv_data;
}

void igs029_device::seq_w(u8 data)
{
	m_seq_in = data;
}

u8 igs029_device::seq_r()
{
	return m_seq_out;
}

int igs029_device::ready_r()
{
	return m_irq;
}

void igs029_device::irq_w(int state)
{
	const bool rising = !m_irq && state;
	m_irq = state ? 1 : 0;

	if (!rising)
		return;

	m_seq_out = (m_seq_in + 1) & 3;

	if (m_recv_pos == m_recv_len)
	{
		// send
		if (m_send_len < std::size(m_send_buf))
			m_send_buf[m_send_len++] = m_send_data;

		if (m_send_buf[0] == m_send_len)
		{
			run_command();
			m_send_len = 0;
		}
	}

	if (m_recv_pos < m_recv_len)
	{
		// receive
		m_recv_data = m_recv_buf[m_recv_pos++];
		LOGMASKED(LOG_CMD, "%s: reply byte %02x\n", machine().describe_context(), m_recv_data);
	}
}


/***************************************************************************
    Commands
***************************************************************************/

void igs029_device::reply_ack()
{
	m_recv_buf[0] = 0x01;
	m_recv_len = 1;
	m_recv_pos = 0;
}

void igs029_device::reply_value(u32 value)
{
	m_recv_buf[0] = 0x05;
	put_u32le(&m_recv_buf[1], value);
	m_recv_len = 5;
	m_recv_pos = 0;
}

void igs029_device::set_reg(u8 reg, u8 data_offset)
{
	m_reg[reg] = get_u32le(&m_send_buf[data_offset]);
	reply_ack();
}

void igs029_device::run_command()
{
	const u8 *const buf = m_send_buf;

	if (VERBOSE & LOG_CMD)
	{
		std::string cmd;
		for (u32 i = 0; i < m_send_len; i++)
			cmd += util::string_format(" %02x", buf[i]);
		LOGMASKED(LOG_CMD, "%s: command%s\n", machine().describe_context(), cmd);
	}

	u8 checksum = 0;
	for (u32 i = 0; i < m_send_len - 1; i++)
		checksum ^= buf[i];
	if (checksum != buf[m_send_len - 1])
		logerror("%s: command %02x %02x checksum error (%02x, expected %02x)\n", machine().describe_context(), buf[0], buf[1], buf[m_send_len - 1], checksum);

	switch ((buf[0] << 8) | buf[1])
	{
		case 0x0304: reply_value(m_reg[0x50]); break;
		case 0x030f: reply_value(m_reg[0x10]); break;
		case 0x0319: reply_value(m_reg[0x55]); break;
		case 0x033c: reply_value(m_reg[0x58]); break;
		case 0x0355: reply_value(m_reg[0x20]); break;

		case 0x031c:
		case 0x0330:
		case 0x0331:
		case 0x0402:
			// TODO: unknown
			reply_ack();
			break;

		case 0x0339:
		{
			const u8 ret = m_in_port_cb();
			m_recv_buf[0] = 0x02;
			m_recv_buf[1] = ret;
			m_recv_len = 2;
			m_recv_pos = 0;
			break;
		}

		case 0x0448:
			// TODO: reset?
			reply_ack();
			break;

		case 0x0458: reply_value(m_reg[buf[2]]); break;

		case 0x055a:
			m_out_port_cb(buf[3], buf[2]);
			reply_ack();
			break;

		case 0x0715: set_reg(0x50, 2); break;
		case 0x0721: set_reg(0x10, 2); break;
		case 0x0744: set_reg(0x20, 2); break;
		case 0x0750: set_reg(0x55, 2); break;
		case 0x0764: set_reg(0x58, 2); break;

		case 0x072c: reg_op_2c(); break;
		case 0x073b: reg_op_3b(); break;

		case 0x0823: set_reg(buf[6], 2); break;
		case 0x0873: set_reg(buf[2] + 0x30, 3); break;

		default:
			logerror("%s: command %02x %02x %02x %02x %02x %02x %02x not implemented\n", machine().describe_context(), buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6]);
			reply_ack();
			break;
	}
}

void igs029_device::reg_op_2c()
{
	const u8 *const buf = m_send_buf;
	const u8 a = buf[3], b = buf[4], c = buf[5];

	switch (buf[2])
	{
		case 0x03: m_reg[c] = m_reg[a] & m_reg[b]; break;
		case 0x15: reply_value(m_reg[a] + m_reg[b]); return;
		case 0x1e: reply_value(m_reg[b] - m_reg[a]); return;
		case 0x28: m_reg[c] = m_reg[a] - 1; break;
		case 0x43: reply_value(m_reg[c] + 1); return;
		case 0x67: m_reg[b] = m_reg[c]; break; // unconfirmed
		case 0xc2: m_reg[a] = m_reg[b] + m_reg[c]; break;
		case 0xe8: m_reg[b] = m_reg[a] - m_reg[c]; break;
		case 0xf2: m_reg[c] = m_reg[b]; break;

		default:
			logerror("%s: register operation 07 2c %02x %02x %02x %02x not implemented\n", machine().describe_context(), buf[2], a, b, c);
			break;
	}

	reply_ack();
}

void igs029_device::reg_op_3b()
{
	const u8 *const buf = m_send_buf;
	const u8 a = buf[3], b = buf[4], c = buf[5];

	switch (buf[2])
	{
		case 0x00: m_reg[a] = (m_reg[b] < 32) ? (m_reg[c] >> m_reg[b]) : 0; break;
		case 0x34: m_reg[c] = m_reg[b] - 1; reply_value(m_reg[c]); return;
		case 0x71: m_reg[a] = m_reg[c] + 1; break;
		case 0x9c: reply_value(m_reg[b] + 1); return;
		case 0xa5: m_reg[b] = m_reg[c] + 1; break; // unconfirmed
		case 0xb6: m_reg[c] = m_reg[a] * m_reg[b]; break;

		default:
			logerror("%s: register operation 07 3b %02x %02x %02x %02x not implemented\n", machine().describe_context(), buf[2], a, b, c);
			break;
	}

	reply_ack();
}
