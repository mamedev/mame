// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_CREDITSTORE_H
#define MAME_ATARI_NL_ATARI_CREDITSTORE_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_creditstore.cpp: the credit store of a
// station on the Indy 4 coin board
constexpr const char *const CREDIT_STORE = "NETDEV_ATARI_CREDITSTORE";

void register_creditstore(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_CREDITSTORE_H
