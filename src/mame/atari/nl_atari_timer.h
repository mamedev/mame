// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_TIMER_H
#define MAME_ATARI_NL_ATARI_TIMER_H

#pragma once

#include "netlist/nl_base.h"

namespace atari_ttl {

// Schedule a loopback timer net T/T_I to toggle at `at`, cancelling any
// pending transition first so the new wake is not dropped as a no-op push.
inline void arm_loopback(netlist::logic_output_t &t, netlist::logic_input_t &ti,
	netlist::netlist_time_ext now, netlist::netlist_time_ext at) noexcept
{
	gsl_Expects(at > now);
	const auto dt(netlist::netlist_time::internal_type((at - now).as_raw()));
	const netlist::netlist_sig_t cur(ti());
	if (t.net().is_queued())
		t.push(cur, netlist::netlist_time::zero());
	t.push(cur ^ 1, netlist::netlist_time::from_raw(dt));
}

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_TIMER_H
