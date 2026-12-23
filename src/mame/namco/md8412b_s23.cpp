// license:BSD-3-Clause
// copyright-holders:Ryan Holtz
/***************************************************************************

    Fujifilm Microdevices MD8412B IEEE-1394 Link Layer Controller

    Customized device specifically for Namco System 23: the other end of
    the link is faked here

***************************************************************************/

#include "emu.h"
#include "md8412b_s23.h"

#define VERBOSE ( 0 )
#include "logmacro.h"

DEFINE_DEVICE_TYPE(MD8412B_S23, md8412b_s23_device, "md8412b_s23", "Fujifilm MD8412B IEEE-1394 LLC (Namco System 23-specific)")

md8412b_s23_device::md8412b_s23_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	md8412_device(mconfig, MD8412B_S23, tag, owner, clock)
{
}

void md8412b_s23_device::device_reset()
{
	md8412_device::device_reset();

	// the System 23 program builds on the control value it finds here, and starts with every interrupt masked
	m_ctrl = 0x00030001;
	m_interrupt_mask = 0xffffffff;
	m_phy_regs[3] = 0xf4; // Port 0 connected

	update_cycle_timer();
}

void md8412b_s23_device::bus_reset()
{
	//m_interrupt |= 1 << INTERRUPT_PHY_REG_RCVD;
	m_interrupt |= 1 << INTERRUPT_BUS_RESET;
	m_interrupt |= 1 << INTERRUPT_BUS_RESET_FIN;
	update_interrupt();

	if (BIT(m_packet_ctrl, PACKET_CTRL_RX_SELF_ID))
		recv_self_id();
}

void md8412b_s23_device::async_phase()
{
	if (m_async_tx.count > 0)
	{
		static constexpr s32 MIN_LENGTHS[16] = { 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
		const u32 tx_type = BIT(m_async_tx.peek(), 4, 4);
		if (MIN_LENGTHS[tx_type] < 0)
		{
			LOG("Unhandled async-tx packet type: %x\n", tx_type);
		}
		else if (m_async_tx.count >= MIN_LENGTHS[tx_type])
		{
			if (!m_cycle_started)
			{
				m_interrupt |= 1 << INTERRUPT_CYCLE_START;
				m_cycle_started = true;
			}
			handle_async_tx();
		}
		m_diag_status &= ~(1 << DIAG_STATUS_AT_BUSY);
		if (m_async_tx.count == 0)
		{
			m_tgo &= ~(1 << TGO_AT_GO);
		}
	}
}

void md8412b_s23_device::iso_phase()
{
	if (BIT(m_diag_status, DIAG_STATUS_IT_BUSY))
	{
		while (m_iso_tx.count > 0)
		{
			const u32 header = m_iso_tx.peek();
			const u32 length = (BIT(header, 16, 16) + 3) / 4 + 1;
			if (m_iso_tx.count >= length)
			{
				handle_iso_tx();
				m_diag_status &= ~(1 << DIAG_STATUS_IT_BUSY);
			}
			else
			{
				break;
			}
		}
		if (m_iso_tx.count == 0)
		{
			m_tgo &= ~(1 << TGO_IT_GO);
		}
	}
}

void md8412b_s23_device::handle_async_tx()
{
	switch (BIT(m_async_tx.peek(), 4, 4))
	{
	case 0x0: // Write request for data quadlet
	{
		if (m_async_tx.count < 4)
			return;

		LOG("Performing async-tx for packet type: Write request for data quadlet\n");
		const u32 word0 = pop_async_tx_word();
		const u32 word1 = pop_async_tx_word();
		const u32 word2 = pop_async_tx_word();
		const u32 word3 = pop_async_tx_word();
		if (word0 == 0x0000ac00 && (word1 & 0x0000ffff) == 0x00000a00)
		{
			const u32 recv_word0 = 0xffc0ac00;
			const u32 recv_word1 = 0xffc10a00;
			const u32 recv_word2 = 0;
			const u32 recv_word3 = 0x01000100;
			const u32 recv_word4 = (word0 & 0x00030000) | 0x01; // ack_complete

			LOG("Transmitter-request packet from host %08x %08x %08x %08x, sending back transmitter ID (%08x, %08x, %08x, %08x)\n", word0, word1, word2, word3, recv_word0, recv_word1, recv_word2, recv_word3);

			push_async_rx_word(recv_word0);
			push_async_rx_word(recv_word1);
			push_async_rx_word(recv_word2);
			push_async_rx_word(recv_word3);
			push_async_rx_word(recv_word4);

			m_diag_status &= ~DIAG_STATUS_AT_ACK_MASK;
			m_diag_status |= 0x01 << DIAG_STATUS_AT_ACK; // ack_complete
			LOG("Flagging interrupt for ARX_END and ATX_END\n");
			m_interrupt |= 1 << INTERRUPT_ARX_END;
			m_interrupt |= 1 << INTERRUPT_ATX_END;
		}
		else if (word0 == 0x0000bc00 && (word1 & 0x0000ffff) == 0x00000b00)
		{
			const u32 recv_word0 = 0xffc0bc00;
			const u32 recv_word1 = 0xffff0b00;
			const u32 recv_word2 = 0;
			const u32 recv_word3 = 0x01010000;
			const u32 host_word0 = 0xffc1bc00;
			const u32 host_word1 = 0xffff0b00;
			const u32 host_word2 = 0;
			const u32 host_word3 = 0x00000100;
			const u32 resp_word4 = (word0 & 0x00030000) | 0x01; // ack_complete

			LOG("Receiver-request packet from host %08x %08x %08x %08x, sending back receiver ID 0->1 (%08x, %08x, %08x, %08x) and 1->0 (%08x, %08x, %08x, %08x)\n",
				word0, word1, word2, word3, recv_word0, recv_word1, recv_word2, recv_word3, host_word0, host_word1, host_word2, host_word3);

			push_async_rx_word(recv_word0);
			push_async_rx_word(recv_word1);
			push_async_rx_word(recv_word2);
			push_async_rx_word(recv_word3);
			push_async_rx_word(resp_word4);

			push_async_rx_word(host_word0);
			push_async_rx_word(host_word1);
			push_async_rx_word(host_word2);
			push_async_rx_word(host_word3);
			push_async_rx_word(resp_word4);

			m_diag_status &= ~DIAG_STATUS_AT_ACK_MASK;
			m_diag_status |= 0x01 << DIAG_STATUS_AT_ACK; // ack_complete
			LOG("Flagging interrupt for ARX_END and ATX_END\n");
			m_interrupt |= 1 << INTERRUPT_ARX_END;
			m_interrupt |= 1 << INTERRUPT_ATX_END;
		}
		else if (word0 == 0x00008c00 && (word1 & 0x0000ffff) == 0x00000800)
		{
			const u32 recv_word0 = 0xffc09c00;
			const u32 recv_word1 = 0xffc10900;
			const u32 recv_word2 = 0;
			const u32 recv_word3 = 0;
			const u32 recv_word4 = (word0 & 0x00030000) | 0x01; // ack_complete

			LOG("Wake-up packet from host %08x %08x %08x %08x, sending back wakeup acknowledge (%08x, %08x)\n", word0, word1, word2, word3, recv_word0, recv_word1);

			push_async_rx_word(recv_word0);
			push_async_rx_word(recv_word1);
			push_async_rx_word(recv_word2);
			push_async_rx_word(recv_word3);
			push_async_rx_word(recv_word4);

			m_diag_status &= ~DIAG_STATUS_AT_ACK_MASK;
			m_diag_status |= 0x01 << DIAG_STATUS_AT_ACK; // ack_complete
			LOG("Flagging interrupt for ARX_END and ATX_END\n");
			m_interrupt |= 1 << INTERRUPT_ARX_END;
			m_interrupt |= 1 << INTERRUPT_ATX_END;
		}
		else
		{
			//LOG("Unhandled async-tx destination ID for data quadlet: %04x (only local broadcast supported)\n", BIT(word1, 16, 16));
			const u32 recv_word4 = (word0 & 0x00030000) | 0x01; // ack_complete

			push_async_rx_word(0xffc00000 | (word0 & 0x0000fcff));
			//push_async_rx_word(0xffc00000 | (word0 & 0x0000fcff));
			push_async_rx_word(0xffc10000 | (word1 & 0x0000ffff));
			push_async_rx_word(word2);
			push_async_rx_word(word3);
			push_async_rx_word(recv_word4);

			m_diag_status &= ~DIAG_STATUS_AT_ACK_MASK;
			m_diag_status |= 0x01 << DIAG_STATUS_AT_ACK; // ack_complete
			LOG("Flagging interrupt for ARX_END and ATX_END\n");
			m_interrupt |= 1 << INTERRUPT_ARX_END;
			m_interrupt |= 1 << INTERRUPT_ATX_END;
		}
		return;
	}
	default:
		LOG("Unhandled async-tx packet type in async-tx timer: %x (how did we get here?)\n", BIT(m_async_tx.peek(), 4, 4));
		break;
	}
}

void md8412b_s23_device::handle_iso_tx()
{
	const u32 header = pop_iso_tx_word();
	const u32 channel = BIT(header, 8, 6);

	bool channel_found = false;
	for (u32 i = 0; i < 4 && !channel_found; i++)
	{
		if (!BIT(m_sync_config[i], SYNC_CONFIG_ISO_RX_EN))
			continue;
		if (BIT(m_sync_config[i], SYNC_CONFIG_CHANNEL, SYNC_CONFIG_CHANNEL_WIDTH) != channel)
			continue;
		channel_found = true;
	}

	if (!channel_found)
	{
		// TODO: Handle lack of isochronous recipient channel
		LOG("Channel not found for isochronous recipient\n");
		return;
	}

	LOG("Flagging interrupt for ITX_END\n");
	m_interrupt |= 1 << INTERRUPT_ITX_END;

	std::vector<u32> recv_words((BIT(header, 16, 16) + 3) / 4);
	for (u32 i = 0; i < (BIT(header, 16, 16) + 3) / 4; i++)
	{
		recv_words[i] = pop_iso_tx_word();
	}

	if (header == 0x000c3010 && recv_words[0] == 0x00000001)
	{
		push_iso_rx_word((header & 0xffffff0f) | 0x000000a0);
		push_iso_rx_word(0x00000001); // Keepalive response
		push_iso_rx_word(0x00020001); // Child unit -> parent unit response
		push_iso_rx_word(recv_words[2]); // Sequence number
		push_iso_rx_word(0x00000001); // Acknowledge

		LOG("Flagging interrupt for IRF_RX_END\n");
		m_interrupt |= 1 << INTERRUPT_IRF_RX_END;
	}
}

void md8412b_s23_device::recv_self_id()
{
	m_phy_regs[0] = 0x03; // PHY ID 00, Root, Cable Power
	m_phy_regs[3] = 0xfc; // PHY Connector 0 is connected as a parent
	m_phy_regs[6] |= 0x10; // This PHY initiated a bus reset

	u32 packet0 = 0x80000000; // PHY ID 00
	packet0 |= 0x01 << 22; // Link active
	packet0 |= (m_phy_regs[1] & 0x3f) << 16; // Gap count
	packet0 |= 0x01 << 14; // PHY speed, MD8402 supports 100/200mbit
	packet0 |= 0x00 << 12; // Default PHY_DELAY value of <= 144ns
	packet0 |= 0x01 << 11; // This node can be a bus or isochronous resource manager
	packet0 |= 0x00 << 8; // This node does not require external power
	packet0 |= 0x03 << 6; // Port 0 is not connected to another PHY as a parent node
	packet0 |= 0x01 << 4; // Port 1 is not connected to another PHY
	packet0 |= 0x01 << 2; // Port 2 is not connected to another PHY
	packet0 |= 0x01 << 1; // This was the originating node of the bus reset

	push_async_rx_word(0x000000e0); // SelfID packet
	push_async_rx_word(packet0);
	push_async_rx_word(~packet0);
	push_async_rx_word(0x00000001);
	packet0 = 0x81000000; // PHY ID 01
	packet0 |= 0x01 << 22; // Link active
	packet0 |= (m_phy_regs[1] & 0x3f) << 16; // Gap count
	packet0 |= 0x01 << 14; // PHY speed, MD8402 supports 100/200mbit
	packet0 |= 0x00 << 12; // Default PHY_DELAY value of <= 144ns
	packet0 |= 0x01 << 11; // This node can be a bus or isochronous resource manager
	packet0 |= 0x00 << 8; // This node does not require external power
	packet0 |= 0x02 << 6; // Port 0 is connected to another PHY as a child node
	packet0 |= 0x01 << 4; // Port 1 is not connected to another PHY
	packet0 |= 0x01 << 2; // Port 2 is not connected to another PHY
	packet0 |= 0x00 << 1; // This was not the originating node of the bus reset
	push_async_rx_word(0x000000e0); // SelfID packet
	push_async_rx_word(packet0);
	push_async_rx_word(~packet0);
	push_async_rx_word(0x00000001);
}
