// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
#ifndef MAME_ATARI_NL_ATARI_MOTOR555_H
#define MAME_ATARI_NL_ATARI_MOTOR555_H

#pragma once

namespace netlist { class nlparse_t; }

namespace atari_ttl {

// netlist device of nl_atari_motor555.cpp: the NE555 of a motor sound
// with the speed D/A at its current source
constexpr const char *const MOTOR_555 = "NETDEV_ATARI_MOTOR555";

void register_motor555(netlist::nlparse_t &setup);

} // namespace atari_ttl

#endif // MAME_ATARI_NL_ATARI_MOTOR555_H
