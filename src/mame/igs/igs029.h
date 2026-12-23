// license:BSD-3-Clause
// copyright-holders:Luca Elia

#ifndef MAME_IGS_IGS029_H
#define MAME_IGS_IGS029_H

#pragma once

class igs029_device : public device_t
{
public:
	igs029_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	// port read (command 03 39, the DIP switches on all known PCBs) and port write (command 05 5a, offset = port)
	auto in_port_cb() { return m_in_port_cb.bind(); }
	auto out_port_cb() { return m_out_port_cb.bind(); }

	// host interface: a byte is transferred on the rising edge of the IRQ line
	void data_w(u8 data);
	u8 data_r();
	void irq_w(int state);

	// handshake, only connected on some PCBs
	void seq_w(u8 data);
	u8 seq_r();
	int ready_r();

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_read8 m_in_port_cb;
	devcb_write8 m_out_port_cb;

	u8 m_send_data;
	u8 m_recv_data;
	u8 m_send_buf[0x100];
	u8 m_recv_buf[0x100];
	u32 m_send_len;
	u32 m_recv_len;
	u32 m_recv_pos;
	u32 m_reg[0x100];
	u8 m_irq;
	u8 m_seq_in;
	u8 m_seq_out;

	void run_command();
	void reply_ack();
	void reply_value(u32 value);
	void set_reg(u8 reg, u8 data_offset);
	void reg_op_2c();
	void reg_op_3b();
};

DECLARE_DEVICE_TYPE(IGS029, igs029_device)

#endif // MAME_IGS_IGS029_H
