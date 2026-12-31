// license:BSD-3-Clause
// copyright-holders:David Haywood, MetalliC, Peter Wilhelmsen

#ifndef MAME_MACHINE_ATMEL_ARM_AIC_H
#define MAME_MACHINE_ATMEL_ARM_AIC_H

#pragma once

DECLARE_DEVICE_TYPE(ARM_AIC, arm_aic_device)

class arm_aic_device : public device_t
{
public:
	// construction/destruction
	arm_aic_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// Sources wired to interrupt pins. SRCTYPE in AIC_SMR selects their active
	// level or edge, internal sources are always active high.
	void set_external_sources(uint32_t mask) { m_external_sources = mask; }

	auto irq_callback() { return m_irq_out.bind(); }
	auto fiq_callback() { return m_fiq_out.bind(); }

	void regs_map(address_map &map) ATTR_COLD;

	// state is the pin level for external sources (ASSERT_LINE = high), the request for internal ones
	void set_irq(int line, int state);

protected:
	virtual void device_resolve_objects() override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_write_line m_irq_out;
	devcb_write_line m_fiq_out;

	uint32_t m_external_sources;

	uint32_t m_irqs_enabled;
	uint32_t m_inputs;       // current state of the source lines
	uint32_t m_edges;        // latched requests of the edge triggered sources
	uint32_t m_core_status;
	uint32_t m_spurious_vector;
	uint32_t m_debug;
	uint32_t m_fast_irqs;    // sources redirected by fast forcing
	uint8_t m_level_stack[8];
	uint8_t m_irq_stack[8];
	uint8_t m_stack_count;

	uint32_t m_aic_smr[32];
	uint32_t m_aic_svr[32];

	bool active_high(int line) const { return !BIT(m_external_sources, line) || BIT(m_aic_smr[line], 6); }
	bool edge_triggered(int line) const { return BIT(m_aic_smr[line], 5); }
	uint32_t edge_sources() const;
	uint32_t pending_irqs() const;
	uint32_t fast_sources() const { return m_fast_irqs | 1; } // source 0 always drives nFIQ
	int current_irq(uint32_t pending) const;
	void check_irqs();

	uint32_t irq_vector_r();
	uint32_t firq_vector_r();
	uint32_t aic_isr_r() { return m_stack_count ? m_irq_stack[m_stack_count - 1] : 0; }
	uint32_t aic_cisr_r() { return m_core_status; }
	uint32_t aic_ipr_r() { return pending_irqs(); }
	uint32_t aic_imr_r() { return m_irqs_enabled; }
	uint32_t aic_spu_r() { return m_spurious_vector; }
	uint32_t aic_dcr_r() { return m_debug; }
	uint32_t aic_ffsr_r() { return m_fast_irqs; }

	// can't use ram() and share() in device submaps
	uint32_t aic_smr_r(offs_t offset) { return m_aic_smr[offset]; }
	uint32_t aic_svr_r(offs_t offset) { return m_aic_svr[offset]; }
	void aic_smr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { COMBINE_DATA(&m_aic_smr[offset]); check_irqs(); }
	void aic_svr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { COMBINE_DATA(&m_aic_svr[offset]); }
	void aic_spu_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { COMBINE_DATA(&m_spurious_vector); }
	void aic_dcr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { COMBINE_DATA(&m_debug); check_irqs(); }
	void aic_ffer_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_fast_irqs |= data & mem_mask & ~1; check_irqs(); }
	void aic_ffdr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_fast_irqs &= ~(data & mem_mask); check_irqs(); }

	void aic_iecr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_irqs_enabled |= data & mem_mask; check_irqs(); }
	void aic_idcr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_irqs_enabled &= ~(data & mem_mask); check_irqs(); }
	void aic_iccr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_edges &= ~(data & mem_mask & edge_sources()); check_irqs(); }
	void aic_iscr_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0) { m_edges |= data & mem_mask & edge_sources(); check_irqs(); }
	void aic_eoicr_w(uint32_t data) { if (m_stack_count) --m_stack_count; check_irqs(); }
};

#endif // MAME_MACHINE_ATMEL_ARM_AIC_H
