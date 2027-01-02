// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
#ifndef MAME_MACHINE_ATMEL_ARM_TC_H
#define MAME_MACHINE_ATMEL_ARM_TC_H

#pragma once

DECLARE_DEVICE_TYPE(AT91_TC, at91_tc_device)

class at91_tc_device : public device_t
{
public:
	// clock is the master clock (MCK)
	at91_tc_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	template <u32 N> auto irq_callback() { return m_irq_cb[N].bind(); }

	void regs_map(address_map &map) ATTR_COLD;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_write_line::array<3> m_irq_cb;

	emu_timer *m_timer[3];
	u32 m_cmr[3];
	u32 m_rc[3];
	u32 m_sr[3];
	u32 m_imr[3];
	u16 m_count[3];         // counter value at m_last
	u64 m_last[3];          // last selected clock edge accounted for in m_count
	u64 m_target[3];        // clock edge of the next scheduled event
	bool m_clken[3];
	bool m_running[3];

	template <u32 N> void channel_map(address_map &map) ATTR_COLD;

	template <u32 N> void ccr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 cmr_r();
	template <u32 N> void cmr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 cv_r();
	template <u32 N> u32 rc_r();
	template <u32 N> void rc_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 sr_r();
	template <u32 N> void ier_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> void idr_w(offs_t offset, u32 data, u32 mem_mask = ~0U);
	template <u32 N> u32 imr_r();
	void bcr_w(u32 data);

	u32 divider(u32 ch) const;
	u64 edge(u32 ch) const;
	u16 counter(u32 ch) const;
	void sync(u32 ch);
	void trigger(u32 ch);
	void schedule(u32 ch);
	void update_irq(u32 ch);
	template <u32 N> TIMER_CALLBACK_MEMBER(tick);
};

#endif // MAME_MACHINE_ATMEL_ARM_TC_H
