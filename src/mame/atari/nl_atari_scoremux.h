// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_SCOREMUX_H
#define MAME_ATARI_NL_ATARI_SCOREMUX_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_scoremux.cpp: a DM9312 multiplexer which
// keeps fewer upstream devices awake than TTL_9312
constexpr const char *const SCORE_MUX = "NETDEV_ATARI_SCOREMUX";

void register_scoremux(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_SCOREMUX_H
