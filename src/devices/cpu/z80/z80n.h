// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_CPU_Z80_Z80N_H
#define MAME_CPU_Z80_Z80N_H

#pragma once

#include "z80.h"
#include "z80ndasm.h"

class z80n_device : public z80_device, public z80n_disassembler::config
{
public:
	// construction/destruction
	z80n_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	auto in_nextreg_cb() { return m_in_nextreg_cb.bind(); }
	auto out_nextreg_cb() { return m_out_nextreg_cb.bind(); }
	auto out_retn_seen_cb() { return m_out_retn_seen_cb.bind(); }
	bool nmi_stackless_r() { return m_stackless; }
	void nmi_stackless_w(bool data);
	// Core 3.03.03 changed the Z80N: it adds NEXTREG A,n (ED C7)
	void core_30303_w(bool data) { m_core_30303 = data; }

protected:
	friend class z80_device;

	static constexpr bool HAS_ED_EXT = true;
	static constexpr bool HAS_NMI_EXT = true;
	static constexpr bool HAS_RETN_EXT = true;

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

	devcb_write8 m_out_retn_seen_cb;
	devcb_read8 m_in_nextreg_cb;
	devcb_write8 m_out_nextreg_cb;

	// device_disasm_interface implementation
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() override;

	// z80n_disassembler::config implementation
	virtual bool core_30303() const override { return m_core_30303; }

	template <bool REENTER, bool NOMREQ_EN> Z80_INLINE bool decode_ed_ext(u8 op, u8 step);
	template <bool REENTER> Z80_INLINE bool take_nmi_ext(u8 step);
	template <bool REENTER> Z80_INLINE bool retn_ext(u8 op, u8 step);

private:
	bool m_stackless;
	bool m_stackless_retn_en;
	bool m_core_30303;
};

DECLARE_DEVICE_TYPE(Z80N, z80n_device)

#endif // MAME_CPU_Z80_Z80N_H
