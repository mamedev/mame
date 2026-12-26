// license:BSD-3-Clause
// copyright-holders:

/*
Yuvo electromechanical prize games based on a KL5C80A16CF

Fancy Pusher Tetras (ファンシープッシャー テトラス)

2 players crane-like game. Each player has 6 booths (3 columns x 2 shelves), with 3 slots at different heights
in front of each prize. The first button moves the pusher horizontally, the second one vertically. The pusher
then moves forward: if it goes through the slot, it knocks the prize down.

The PCB doesn't have the game title anywhere. It was tentatitvely identified by the way the program handles
the game (2 players, 3 columns, 2 shelves and 6 target heights) and by the date codes.

Main PCB:
- KL5C80A16CF (Kawasaki Steel Z80 compatible CPU, IC41)
- 20.00 MHz XTAL (X2)
- program ROM (IC15)
- K6X4008C1F SRAM (IC45)
- CR battery (BT1)
- OKI M9810B (IC2)
- 4.000 MHz XTAL (X1)
- 2 sample ROMs (IC4, IC5)
- TA8221AH audio amplifier (IC1)
- 74HC4514 (IC25)
- TD62083AFG / TD62084AFG drivers

YUVO P269Z1A sub PCB:
- 2 heatsinked motor drivers
- driver (IC17)
- TTL chips

TODO:
- everything
*/


#include "emu.h"

#include "cpu/z80/kl5c80a16.h"
#include "machine/nvram.h"
#include "sound/okim9810.h"
#include "video/pwm.h"

#include "speaker.h"


namespace {

class yuvo_kl5c80_state : public driver_device
{
public:
	yuvo_kl5c80_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{ }

	void tetras(machine_config &config) ATTR_COLD;

private:
	required_device<kl5c80a16_device> m_maincpu;

	void program_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;
};


void yuvo_kl5c80_state::program_map(address_map &map)
{
	map(0x00000, 0x0bfff).rom();
	map(0x0c000, 0x0ffff).ram();
}

void yuvo_kl5c80_state::io_map(address_map &map)
{
	map.global_mask(0xff);
}


static INPUT_PORTS_START( tetras )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START("IN1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_UNKNOWN )
INPUT_PORTS_END


void yuvo_kl5c80_state::tetras(machine_config &config)
{
	KL5C80A16(config, m_maincpu, 20_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &yuvo_kl5c80_state::program_map);
	m_maincpu->set_addrmap(AS_IO, &yuvo_kl5c80_state::io_map);

	SPEAKER(config, "mono").front_center();

	okim9810_device &oki(OKIM9810(config, "oki", 4_MHz_XTAL));
	oki.add_route(0, "mono", 0.50);
	oki.add_route(1, "mono", 0.50);
}


ROM_START( tetras )
	ROM_REGION( 0x80000, "maincpu", 0 )
	ROM_LOAD( "x269prg_ver2.34a.ic15", 0x00000, 0x80000, CRC(f49f6980) SHA1(5abfdde20cdd73e8dbd82e62094d2edd9d599ae1) )

	ROM_REGION( 0x200000, "oki", 0 )
	ROM_LOAD( "x269pcm1_ver1.00.ic4", 0x000000, 0x100000, CRC(ec4d59bc) SHA1(78c5df5e0871857d3b4a740a2d5c7d6c226c1772) )
	ROM_LOAD( "x269pcm2_ver1.00.ic5", 0x100000, 0x100000, CRC(1aaa713b) SHA1(5265906f4891737c570d0db89685a222f59ba2b3) )
ROM_END

} // anonymous namespace


GAME( 2006, tetras, 0, tetras, tetras, yuvo_kl5c80_state, empty_init, ROT0, "Yuvo", "Fancy Pusher Tetras", MACHINE_NOT_WORKING | MACHINE_NO_SOUND | MACHINE_MECHANICAL | MACHINE_REQUIRES_ARTWORK | MACHINE_SUPPORTS_SAVE )
