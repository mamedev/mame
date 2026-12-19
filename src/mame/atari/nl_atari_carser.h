// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_CARSER_H
#define MAME_ATARI_NL_ATARI_CARSER_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_carser.cpp: the position counters of a car
// board with the sprite PROM and the pixel serializer behind them
constexpr const char *const CAR_SERIALIZER = "NETDEV_ATARI_CARSER";

void register_carser(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_CARSER_H
