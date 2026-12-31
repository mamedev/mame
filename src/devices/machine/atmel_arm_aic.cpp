// license:BSD-3-Clause
// copyright-holders:David Haywood, MetalliC, Peter Wilhelmsen

/*
   ARM AIC (Advanced Interrupt Controller) from Atmel
   typically integrated into the AT91SAM series of chips

   Behavior follows the AIC chapter of the AT91SAM7SE512/256/32 datasheet (doc6222).
   if this peripheral is not available as a standalone chip it could also be moved to
   the CPU folder alongside the ARM instead
   TODO:
    protect mode (AIC_DCR bit 0), where the stack is only updated when AIC_IVR is written
*/

#include "emu.h"
#include "atmel_arm_aic.h"

#include <algorithm>
#include <iterator>


DEFINE_DEVICE_TYPE(ARM_AIC, arm_aic_device, "arm_aic", "ARM Advanced Interrupt Controller")


arm_aic_device::arm_aic_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ARM_AIC, tag, owner, clock),
	m_irq_out(*this),
	m_fiq_out(*this),
	m_external_sources(0)
{
}

void arm_aic_device::regs_map(address_map &map)
{
	map(0x000, 0x07f).rw(FUNC(arm_aic_device::aic_smr_r), FUNC(arm_aic_device::aic_smr_w)); // AIC_SMR[32] (AIC_SMR)  Source Mode Register
	map(0x080, 0x0ff).rw(FUNC(arm_aic_device::aic_svr_r), FUNC(arm_aic_device::aic_svr_w)); // AIC_SVR[32] (AIC_SVR)  Source Vector Register
	map(0x100, 0x103).r(FUNC(arm_aic_device::irq_vector_r)).nopw(); // AIC_IVR    IRQ Vector Register (writes only matter in protect mode)
	map(0x104, 0x107).r(FUNC(arm_aic_device::firq_vector_r));     // AIC_FVR    FIQ Vector Register
	map(0x108, 0x10b).r(FUNC(arm_aic_device::aic_isr_r));         // AIC_ISR Interrupt Status Register
	map(0x10c, 0x10f).r(FUNC(arm_aic_device::aic_ipr_r));         // AIC_IPR Interrupt Pending Register
	map(0x110, 0x113).r(FUNC(arm_aic_device::aic_imr_r));         // AIC_IMR Interrupt Mask Register
	map(0x114, 0x117).r(FUNC(arm_aic_device::aic_cisr_r));        // AIC_CISR    Core Interrupt Status Register
	map(0x120, 0x123).w(FUNC(arm_aic_device::aic_iecr_w));       // AIC_IECR    Interrupt Enable Command Register
	map(0x124, 0x127).w(FUNC(arm_aic_device::aic_idcr_w));       // AIC_IDCR    Interrupt Disable Command Register
	map(0x128, 0x12b).w(FUNC(arm_aic_device::aic_iccr_w));       // AIC_ICCR    Interrupt Clear Command Register
	map(0x12c, 0x12f).w(FUNC(arm_aic_device::aic_iscr_w));       // AIC_ISCR    Interrupt Set Command Register
	map(0x130, 0x133).w(FUNC(arm_aic_device::aic_eoicr_w));      // AIC_EOICR   End of Interrupt Command Register
	map(0x134, 0x137).rw(FUNC(arm_aic_device::aic_spu_r), FUNC(arm_aic_device::aic_spu_w)); // AIC_SPU     Spurious Vector Register
	map(0x138, 0x13b).rw(FUNC(arm_aic_device::aic_dcr_r), FUNC(arm_aic_device::aic_dcr_w)); // AIC_DCR     Debug Control Register (Protect)
	map(0x140, 0x143).w(FUNC(arm_aic_device::aic_ffer_w));       // AIC_FFER    Fast Forcing Enable Register
	map(0x144, 0x147).w(FUNC(arm_aic_device::aic_ffdr_w));       // AIC_FFDR    Fast Forcing Disable Register
	map(0x148, 0x14b).r(FUNC(arm_aic_device::aic_ffsr_r));        // AIC_FFSR    Fast Forcing Status Register
}

uint32_t arm_aic_device::edge_sources() const
{
	uint32_t result = 0;

	for (int line = 0; line < 32; ++line)
		result |= uint32_t(edge_triggered(line)) << line;

	return result;
}

uint32_t arm_aic_device::pending_irqs() const
{
	uint32_t result = 0;

	for (int line = 0; line < 32; ++line)
	{
		if (edge_triggered(line) ? BIT(m_edges, line) : (bool(BIT(m_inputs, line)) == active_high(line)))
			result |= 1U << line;
	}

	return result;
}

// highest priority enabled and pending normal interrupt above the current level,
// the lowest source number wins between equal priorities; -1 if there is none
int arm_aic_device::current_irq(uint32_t pending) const
{
	uint32_t const mask = m_irqs_enabled & pending & ~fast_sources();
	int pri = m_stack_count ? m_level_stack[m_stack_count - 1] : -1;
	int result = -1;

	for (int line = 1; line < 32; ++line)
	{
		if (BIT(mask, line) && (int(m_aic_smr[line] & 7) > pri))
		{
			pri = m_aic_smr[line] & 7;
			result = line;
		}
	}

	return result;
}

uint32_t arm_aic_device::irq_vector_r()
{
	int const irq = current_irq(pending_irqs());

	if (irq < 0)
	{
		// The spurious handler also writes AIC_EOICR: stack the current level again for it to pop
		if (!machine().side_effects_disabled() && m_stack_count && (m_stack_count < std::size(m_level_stack)))
		{
			m_level_stack[m_stack_count] = m_level_stack[m_stack_count - 1];
			m_irq_stack[m_stack_count] = m_irq_stack[m_stack_count - 1];
			++m_stack_count;
		}

		return m_spurious_vector;
	}

	if (!machine().side_effects_disabled())
	{
		// Each entry has a higher priority than the one below, so only spurious interrupts can fill the stack
		if (m_stack_count < std::size(m_level_stack))
		{
			m_level_stack[m_stack_count] = m_aic_smr[irq] & 7;
			m_irq_stack[m_stack_count] = irq;
			++m_stack_count;
		}

		m_edges &= ~(1U << irq);

		check_irqs();
	}

	return m_aic_svr[irq];
}

uint32_t arm_aic_device::firq_vector_r()
{
	if (!(m_irqs_enabled & pending_irqs() & fast_sources()))
		return m_spurious_vector;

	// Source 0 is not cleared automatically while fast forcing is in use
	if (!machine().side_effects_disabled() && !m_fast_irqs)
	{
		m_edges &= ~1U;

		check_irqs();
	}

	return m_aic_svr[0];
}

void arm_aic_device::device_resolve_objects()
{
	m_inputs = m_external_sources; // interrupt pins idle high, internal requests idle low
}

void arm_aic_device::device_start()
{
	save_item(NAME(m_irqs_enabled));
	save_item(NAME(m_inputs));
	save_item(NAME(m_edges));
	save_item(NAME(m_core_status));
	save_item(NAME(m_spurious_vector));
	save_item(NAME(m_debug));
	save_item(NAME(m_fast_irqs));
	save_item(NAME(m_level_stack));
	save_item(NAME(m_irq_stack));
	save_item(NAME(m_stack_count));

	save_item(NAME(m_aic_smr));
	save_item(NAME(m_aic_svr));
}

void arm_aic_device::device_reset()
{
	m_irqs_enabled = 0;
	m_inputs &= m_external_sources; // internal requests are cleared, pins keep their level
	m_edges = 0;
	m_core_status = 0;
	m_spurious_vector = 0;
	m_debug = 0;
	m_fast_irqs = 0;
	m_stack_count = 0;

	std::fill(std::begin(m_level_stack), std::end(m_level_stack), 0);
	std::fill(std::begin(m_irq_stack), std::end(m_irq_stack), 0);
	std::fill(std::begin(m_aic_smr), std::end(m_aic_smr), 0);
	std::fill(std::begin(m_aic_svr), std::end(m_aic_svr), 0);

	m_irq_out(CLEAR_LINE);
	m_fiq_out(CLEAR_LINE);
}

void arm_aic_device::set_irq(int line, int state)
{
	bool const level = state != CLEAR_LINE;

	if (level == bool(BIT(m_inputs, line)))
		return;

	m_inputs ^= 1U << line;

	if (edge_triggered(line) && (level == active_high(line)))
		m_edges |= 1U << line;

	check_irqs();
}

void arm_aic_device::check_irqs()
{
	uint32_t status = 0;

	if (!BIT(m_debug, 1)) // GMSK holds both outputs inactive
	{
		uint32_t const pending = pending_irqs();

		if (m_irqs_enabled & pending & fast_sources())
			status |= 1;

		if (current_irq(pending) >= 0)
			status |= 2;
	}

	uint32_t const changed = status ^ m_core_status;
	m_core_status = status;

	if (BIT(changed, 0))
		m_fiq_out(BIT(status, 0));

	if (BIT(changed, 1))
		m_irq_out(BIT(status, 1));
}
