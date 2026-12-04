// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series recompiler

    There are a number of easy optimisations:
    * The RAM space is entirely internal, so the memory system can be
      bypassed if debugging is not enabled.
    * The DSP16A has 16-bit YAAU registers, so sign extension can be
      elided.
    * The same code rarely runs with IACK asserted and clear, allowing
      optimisation of PI register accesses and interrupt checks.
    * The PSW is rarely accessed directly, so the accumulator guard bits
      don't need to be kept in sync (interpreter already does this).
    * The DAU flags are used infrequently, so it's far cheaper to
      calculate them on-demand rather than preemptively.
    * The same code will rarely be run with different AUC modes, so it's
      cheaper to make assumptions and recompile if they break.
    * The SIO and PIO modes are rarely changed, so we can invalidate the
      entire cache when this happens.

    There are some more complex optimisations that give good gains:
    * Multiplication is free with F1, so code will sometimes multiply
      when it doesn't need to - this can be elided.
    * Address register accesses can be elided in many cases as the
      values can be computed at translation time.

***************************************************************************/

#include "emu.h"
#include "dsp16rc.h"
#include "dsp16core.h"

#include "cpu/drcumlsh.h"


inline void dsp16_device_base::recompiler::core_destructer::operator()(core_state *obj) const noexcept
{
	if (obj)
		obj->~core_state();
}


/***********************************************************************
    construction/destruction
***********************************************************************/

dsp16_device_base::recompiler::recompiler(dsp16_device_base &host, u32 flags)
	: m_host(host)
	, m_frontend(host, COMPILE_BACKWARDS_BYTES, COMPILE_FORWARDS_BYTES, COMPILE_MAX_SEQUENCE)
	, m_uml(host, CACHE_SIZE)
	, m_core()
{
	(void)m_host;

	m_uml.initialize(flags, 3, 16, 0, COMPILE_FORWARDS_BYTES);
	m_core.reset(m_uml.cache_alloc_near<core_state>(host.m_yaau_bits));

	m_uml.symbol_add(&m_core->icount, sizeof(m_core->icount), "icount");
	m_uml.symbol_add(&m_core->exec_phase, sizeof(m_core->exec_phase), "phase");
	m_uml.symbol_add(&m_core->int_enable, sizeof(m_core->int_enable), "int_enable");
	m_uml.symbol_add(&m_core->exec_flags, sizeof(m_core->exec_flags), "flags");
	m_uml.symbol_add(&m_core->cache_ptr, sizeof(m_core->cache_ptr), "cache_ptr");
	m_uml.symbol_add(&m_core->cache_limit, sizeof(m_core->cache_limit), "cache_limit");
	m_uml.symbol_add(&m_core->cache_iterations, sizeof(m_core->cache_iterations), "cache_iterations");
	m_uml.symbol_add(&m_core->cache, sizeof(m_core->cache), "cache");

	m_uml.symbol_add(&m_core->int_in, sizeof(m_core->int_in), "int_in");
	m_uml.symbol_add(&m_core->iack_out, sizeof(m_core->iack_out), "iack_out");
	m_uml.symbol_add(&m_core->xaau_pc, sizeof(m_core->xaau_pc), "pc");
	m_uml.symbol_add(&m_core->xaau_pt, sizeof(m_core->xaau_pt), "pt");
	m_uml.symbol_add(&m_core->xaau_pr, sizeof(m_core->xaau_pr), "pr");
	m_uml.symbol_add(&m_core->xaau_pi, sizeof(m_core->xaau_pi), "pi");
	m_uml.symbol_add(&m_core->xaau_i, sizeof(m_core->xaau_i), "i");

	m_uml.symbol_add(&m_core->yaau_r[0], sizeof(m_core->yaau_r[0]), "r0");
	m_uml.symbol_add(&m_core->yaau_r[1], sizeof(m_core->yaau_r[1]), "r1");
	m_uml.symbol_add(&m_core->yaau_r[2], sizeof(m_core->yaau_r[2]), "r2");
	m_uml.symbol_add(&m_core->yaau_r[3], sizeof(m_core->yaau_r[3]), "r3");
	m_uml.symbol_add(&m_core->yaau_rb, sizeof(m_core->yaau_rb), "rb");
	m_uml.symbol_add(&m_core->yaau_re, sizeof(m_core->yaau_re), "re");
	m_uml.symbol_add(&m_core->yaau_j, sizeof(m_core->yaau_j), "j");
	m_uml.symbol_add(&m_core->yaau_k, sizeof(m_core->yaau_k), "k");

	m_uml.symbol_add(&m_core->dau_x, sizeof(m_core->dau_x), "x");
	m_uml.symbol_add(&m_core->dau_y, sizeof(m_core->dau_y), "y");
	m_uml.symbol_add(&m_core->dau_p, sizeof(m_core->dau_p), "p");
	m_uml.symbol_add(&m_core->dau_a[0], sizeof(m_core->dau_a[0]), "a0");
	m_uml.symbol_add(&m_core->dau_a[1], sizeof(m_core->dau_a[1]), "a1");
	m_uml.symbol_add(&m_core->dau_c[0], sizeof(m_core->dau_c[0]), "c0");
	m_uml.symbol_add(&m_core->dau_c[1], sizeof(m_core->dau_c[1]), "c1");
	m_uml.symbol_add(&m_core->dau_c[2], sizeof(m_core->dau_c[2]), "c2");
	m_uml.symbol_add(&m_core->dau_auc, sizeof(m_core->dau_auc), "auc");
	m_uml.symbol_add(&m_core->dau_psw, sizeof(m_core->dau_psw), "psw");
	m_uml.symbol_add(&m_core->dau_temp, sizeof(m_core->dau_temp), "temp");

	m_uml.symbol_add(&m_core->sio_sioc, sizeof(m_core->sio_sioc), "sioc");
	m_uml.symbol_add(&m_core->sio_clk, sizeof(m_core->sio_clk), "sio_clk");
	m_uml.symbol_add(&m_core->sio_clk_div, sizeof(m_core->sio_clk_div), "sio_clk_div");
	m_uml.symbol_add(&m_core->sio_clk_res, sizeof(m_core->sio_clk_res), "sio_clk_res");

	m_uml.symbol_add(&m_core->pio_pioc, sizeof(m_core->pio_pioc), "pioc");
	m_uml.symbol_add(&m_core->pio_pids_cnt, sizeof(m_core->pio_pids_cnt), "pio_pids_cnt");
	m_uml.symbol_add(&m_core->pio_pods_cnt, sizeof(m_core->pio_pods_cnt), "pio_pods_cnt");

	m_uml.symbol_add(&m_core->st_pcbase, sizeof(m_core->st_pcbase), "st_pcbase");

	m_uml.symbol_add(&m_core->cb_param, sizeof(m_core->cb_param), "cb_param");

	m_uml.symbol_add(&m_host.m_workram[0], m_host.m_workram.bytes(), "workram");
}

dsp16_device_base::recompiler::~recompiler()
{
}
