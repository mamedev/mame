// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_CREDITLATCH_H
#define MAME_ATARI_NL_ATARI_CREDITLATCH_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_creditlatch.cpp: the "Q" latch of the coin
// circuit on the Crash 'n Score board
constexpr const char *const CREDIT_LATCH = "NETDEV_ATARI_CREDITLATCH";

void register_creditlatch(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_CREDITLATCH_H
