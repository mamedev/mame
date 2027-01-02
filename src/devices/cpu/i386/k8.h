// license:BSD-3-Clause
// copyright-holders:
#ifndef MAME_CPU_I386_K8_H
#define MAME_CPU_I386_K8_H

#pragma once

#include "i386.h"

// One execution core of an AMD NPT Family 0Fh dual-core processor.
class athlon64_x2_device : public pentium_device
{
public:
	athlon64_x2_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
	virtual ~athlon64_x2_device();

	// Point high PAE accesses at an unused bus page on boards with no
	// physical devices above 4 GiB. Never truncate them into low RAM.
	void set_high_memory_hole(offs_t page) { m_high_memory_hole = page & ~0xfffU; }
	void set_core_id(u8 id) { m_core_id = id; }
	void set_sibling(athlon64_x2_device &peer) { m_sibling = &peer; }

	void release_core(int state);
	auto eoi_callback() { return m_eoi.bind(); }
	bool matches_destination(u8 destination, bool logical) const;
	bool accepts_interrupts() const;
	u8 processor_priority() const { return m_lapic[0x0a] & 0xf0; }
	bool queue_vector(u8 vector, bool level = false);
	static constexpr u32 SIGNATURE = 0x00060fb2;
	u8 fixed_type(offs_t address) const;

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_stop() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void execute_set_input(int inputnum, int state) override;
	virtual bool nx_enabled() const override;
	virtual u8 mem_pr8(offs_t address) override;
	virtual bool i386_translate_address(int intention, bool debug, offs_t *address, vtlb_entry *entry) override;
	virtual int interrupt_vector() override;
	virtual u32 READ32PL(u32 ea, u8 privilege) override;
	virtual void WRITE32PL(u32 ea, u8 privilege, u32 value) override;
	virtual void i486_cpuid() override;
	virtual void opcode_fast_system_call() override;
	virtual u64 opcode_rdmsr(bool &valid_msr) override;
	virtual void opcode_wrmsr(u64 data, bool &valid_msr) override;

private:
	class recompiler;
	void repeat_dwords(u8 opcode, u32 pc);
	std::unique_ptr<recompiler> m_recompiler;
	u32 m_slow_write_base = 0, m_slow_write_size = 0;
	u8 *m_write_ram = nullptr;
	void update_fetch_window();
	util::notifier_subscription m_fetch_notifier;
	bool m_fetch_update = true;

	void reset_core();
	u32 lapic_r(unsigned reg) const;
	int highest_vector(unsigned base) const;
	void update_irq();
	u32 timer_frequency() const;
	TIMER_CALLBACK_MEMBER(timer_expired);
	void lapic_w(unsigned reg, u32 value);
	void send_ipi(u32 command);
	TIMER_CALLBACK_MEMBER(receive_ipi);
	u64 *msr_storage(u32 index);

	athlon64_x2_device *m_sibling = nullptr;
	offs_t m_high_memory_hole = 0;
	u8 m_core_id = 0;
	bool m_held = false;
	bool m_wait_sipi = false;
	devcb_write8 m_eoi;
	emu_timer *m_timer = nullptr;
	bool m_intr = false;
	u64 m_apic_base = 0;
	u32 m_lapic[64]{};
	u64 m_mtrr[16]{};
	u64 m_fixed[11]{};
	u64 m_pat = 0;
	u64 m_default_type = 0;
	u64 m_mcg[2]{};
	u64 m_mca[20]{};
	u64 m_mca_mask[5]{};
	u64 m_cpuid_mask[2]{};
	u64 m_cpu_config[6]{};
	u64 m_long_mode_msrs[8]{};
	u64 m_sysenter[3]{};
	u64 m_nb[32]{};
	u64 m_name[6]{};
	u64 m_smm_regs[4]{};
	u64 m_fidvid_ctl = 0;
	u64 m_fidvid_status = 0;
};

DECLARE_DEVICE_TYPE(ATHLON64_X2, athlon64_x2_device)

// Shared node configuration at PCI device 18h, functions 0-3.
class k8_northbridge_device : public device_t
{
public:
	k8_northbridge_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);
	void warm_reset();
	auto cpu1_enable() { return m_cpu1_enable.bind(); }
	u32 config_r(unsigned function, unsigned reg) const;
	void config_w(unsigned function, unsigned reg, u32 data, u32 mem_mask);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_write_line m_cpu1_enable;
	u32 m_config[4][64]{};
	u32 m_dram_phy[64]{};
};

DECLARE_DEVICE_TYPE(K8_NORTHBRIDGE, k8_northbridge_device)

#endif // MAME_CPU_I386_K8_H
