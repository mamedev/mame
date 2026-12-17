// license:BSD-3-Clause
// copyright-holders:vdmkenny
/***************************************************************************

    Nuclear Data ND812 computer

    Skeleton: the central processor and 16K of core memory only. The I/O
    bus, the Teletype interface with its auto loader and the front panel
    are not emulated yet, so the computer starts running at location 0 of
    whatever the debugger put in memory.

***************************************************************************/

#include "emu.h"

#include "cpu/nd812/nd812.h"


namespace {

class nd812_state : public driver_device
{
public:
	nd812_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
	{
	}

	void nd812(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_reset() override ATTR_COLD;

private:
	void mem_map(address_map &map) ATTR_COLD;

	required_device<nd812_cpu_device> m_maincpu;
};

void nd812_state::machine_reset()
{
	m_maincpu->run_w(1);
}

void nd812_state::mem_map(address_map &map)
{
	map(000000, 037777).ram();
}

static INPUT_PORTS_START(nd812)
INPUT_PORTS_END

void nd812_state::nd812(machine_config &config)
{
	// the pulser period is 0.125 microseconds
	ND812_CPU(config, m_maincpu, 8'000'000);
	m_maincpu->set_addrmap(AS_PROGRAM, &nd812_state::mem_map);
}

ROM_START(nd812)
	// none: the computer has core memory only, and programs are keyed in on
	// the front panel or loaded from paper tape
ROM_END

} // anonymous namespace


COMP(1970, nd812, 0, 0, nd812, nd812, nd812_state, empty_init, "Nuclear Data", "ND812", MACHINE_NO_SOUND_HW | MACHINE_NOT_WORKING)
