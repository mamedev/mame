// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_PLAYTIMER_H
#define MAME_ATARI_NL_ATARI_PLAYTIMER_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_playtimer.cpp: the NE555 which times a game
constexpr const char *const PLAY_TIMER = "NETDEV_ATARI_PLAYTIMER";

void register_playtimer(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_PLAYTIMER_H
