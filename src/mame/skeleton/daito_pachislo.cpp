// license:BSD-3-Clause
// copyright-holders:buffi

/*
Daito Giken (大都技研) pachislo, sub board

Only the sub board is dumped. It handles the sound and lamps, and sends data
to a display unit. It is controlled by one-way commands from the main board.

PCB: Daito A30000101A

IC1         HD6412240FA20 (H8S/2240)
IC2         MAX707CSA (reset generator, power fail detection)
IC3         Epson RTC-7301 (marked R7301)
IC4         YMZ770B-F
IC19,IC20   TB62004F (sink drivers)
IC22        TPA032D02 (stereo audio amplifier)
IC23        TPA032D01 (mono audio amplifier)
IC26,IC29   MBM29LV320TE-90PFTN (sound data, on DIP adapter)
IC27        MBM29F800TA-70PFTN (program, on DIP adapter)
X1          20.000MHz
X2          16.384MHz
SEG1        2 * 7-segment LED
SW1         sub setting button
SW2         sub reset button
SW3         initialize button
SW4-SW7     A (right), B (left), C (circle), D (cross) buttons
SW8         8 * DIP switch
SW9,SW10    top/bottom speaker volume switch (small, medium, large)
*/


#include "emu.h"

#include "cpu/h8/h8s2245.h"
#include "sound/ymz770.h"

#include "speaker.h"


namespace {

class daito_pachislo_state : public driver_device
{
public:
	daito_pachislo_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu")
	{ }

	void yoshimune(machine_config &config) ATTR_COLD;

private:
	required_device<h8s2241_device> m_maincpu;

	void program_map(address_map &map) ATTR_COLD;
};


void daito_pachislo_state::program_map(address_map &map)
{
	map(0x000000, 0x0fffff).rom();
	map(0x200000, 0x200001).w("ymz", FUNC(ymz770_device::write));
	// map(0x400000, 0x40006f).w // lamps, 7 latches, 16 bytes apart
	// map(0x400070, 0x400070).w // display unit data d0-d7 (d8-d10 on P50-P52)
	// map(0x600000, 0x600000).r // main board command, low byte
	// map(0x600010, 0x600010).r // main board command, high byte
	// map(0x600030, 0x600030).w // right 7-segment LED, active low
	// map(0x600040, 0x600040).w // left 7-segment LED, active low
	// map(0x600050, 0x600050).r // main board event code
}


static INPUT_PORTS_START( yoshimune )
	PORT_START("P1")
	PORT_DIPNAME( 0x01, 0x00, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW8:1") // only read at boot
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x00, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW8:2") // only read at boot, no sound after power-on when off
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPUNKNOWN_DIPLOC( 0x04, 0x04, "SW8:3" )
	PORT_DIPUNKNOWN_DIPLOC( 0x08, 0x08, "SW8:4" )
	PORT_DIPUNKNOWN_DIPLOC( 0x10, 0x10, "SW8:5" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x20, "SW8:6" )
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x40, "SW8:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x80, "SW8:8" )

	PORT_START("P3")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME("A / Right")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME("B / Left")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_NAME("C / Circle")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_NAME("D / Cross")
	PORT_BIT( 0xf0, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("P4")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_NAME("Sub Setting")
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_SERVICE1 ) PORT_NAME("Initialize")
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0xf0, IP_ACTIVE_LOW, IPT_UNUSED )
INPUT_PORTS_END


void daito_pachislo_state::yoshimune(machine_config &config)
{
	H8S2241(config, m_maincpu, 20_MHz_XTAL); // TODO: wrong, should be H8S2240
	m_maincpu->set_addrmap(AS_PROGRAM, &daito_pachislo_state::program_map);
	m_maincpu->read_port1().set_ioport("P1");
	m_maincpu->read_port3().set_ioport("P3");
	m_maincpu->read_port4().set_ioport("P4");

	SPEAKER(config, "speaker", 2).front();

	ymz770_device &ymz(YMZ770(config, "ymz", 16.384_MHz_XTAL));
	ymz.add_route(0, "speaker", 1.0, 0);
	ymz.add_route(1, "speaker", 1.0, 1);
}


ROM_START( yoshimune )
	ROM_REGION( 0x100000, "maincpu", 0 )
	ROM_LOAD16_WORD_SWAP( "a_subcontrol.ic27", 0x000000, 0x100000, CRC(fe76fb3d) SHA1(d8398ab16b3705847da1dfdcaae6c53ab0ccf8c3) )

	ROM_REGION( 0x800000, "ymz", 0 )
	ROM_LOAD16_WORD_SWAP( "b_sfx1.ic26", 0x000000, 0x400000, CRC(4a5916a9) SHA1(add31c8b13d81ab60afe2029f37c3df48fdd4fd4) )
	ROM_LOAD16_WORD_SWAP( "b_sfx2.ic29", 0x400000, 0x400000, CRC(c4b8b450) SHA1(4b65f3af649c44b9b6935cf7ee7dccf5aa55edb9) )
ROM_END

} // anonymous namespace


GAME( 2003, yoshimune, 0, yoshimune, yoshimune, daito_pachislo_state, empty_init, ROT0, "Daito Giken", "Yoshimune (Japan, sub board)", MACHINE_NOT_WORKING | MACHINE_MECHANICAL )
