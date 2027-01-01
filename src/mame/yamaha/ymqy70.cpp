// license:GPL-2.0+
// copyright-holders: BALATON Zoltan

/*
    Yamaha QY70 Music Sequencer

    Test mode: hold Song + Pattern + Forward while powering on.
*/

#include "emu.h"

#include "bus/midi/midiinport.h"
#include "bus/midi/midioutport.h"
#include "bus/rs232/rs232.h"
#include "cpu/h8/h83002.h"
#include "machine/nvram.h"
#include "sound/swp00.h"
#include "video/t6963c.h"

#include "speaker.h"

#include "qy70.lh"


namespace {

static INPUT_PORTS_START(qy70)
	PORT_START("SWA")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Record")    PORT_CODE(KEYCODE_Z)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Top")   PORT_CODE(KEYCODE_C)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Stop")  PORT_CODE(KEYCODE_X)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Backward")  PORT_CODE(KEYCODE_V)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Play")  PORT_CODE(KEYCODE_SPACE)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Forward")   PORT_CODE(KEYCODE_B)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Song")  PORT_CODE(KEYCODE_J)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Pattern")   PORT_CODE(KEYCODE_K)

	PORT_START("SWB")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Menu")  PORT_CODE(KEYCODE_M)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F1")    PORT_CODE(KEYCODE_A)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F2")    PORT_CODE(KEYCODE_S)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F3")    PORT_CODE(KEYCODE_D)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F4")    PORT_CODE(KEYCODE_F)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Exit")  PORT_CODE(KEYCODE_BACKSPACE)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("SWC")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Left")  PORT_CODE(KEYCODE_LEFT)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Up")    PORT_CODE(KEYCODE_UP)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Down")  PORT_CODE(KEYCODE_DOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Right") PORT_CODE(KEYCODE_RIGHT)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Enter") PORT_CODE(KEYCODE_ENTER)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("SWD")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OctDown")   PORT_CODE(KEYCODE_1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OctUp") PORT_CODE(KEYCODE_2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("E2")    PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F2")    PORT_CODE(KEYCODE_W)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Gb2")   PORT_CODE(KEYCODE_3)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("G2")    PORT_CODE(KEYCODE_E)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Ab2")   PORT_CODE(KEYCODE_4)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("A2")    PORT_CODE(KEYCODE_R)

	PORT_START("SWE")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Bb2")   PORT_CODE(KEYCODE_5)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("B2")    PORT_CODE(KEYCODE_T)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("C3")    PORT_CODE(KEYCODE_Y)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Db3")   PORT_CODE(KEYCODE_7)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("D3")    PORT_CODE(KEYCODE_U)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Eb3")   PORT_CODE(KEYCODE_8)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("E3")    PORT_CODE(KEYCODE_I)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("F3")    PORT_CODE(KEYCODE_O)

	PORT_START("SWF")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Gb3")   PORT_CODE(KEYCODE_0)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("G3")    PORT_CODE(KEYCODE_P)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Ab3")   PORT_CODE(KEYCODE_MINUS)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("A3")    PORT_CODE(KEYCODE_OPENBRACE)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Bb3")   PORT_CODE(KEYCODE_EQUALS)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("B3")    PORT_CODE(KEYCODE_CLOSEBRACE)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("C4")    PORT_CODE(KEYCODE_COMMA)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Db4")   PORT_CODE(KEYCODE_L)

	PORT_START("SWG")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("D4")    PORT_CODE(KEYCODE_STOP)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Eb4")   PORT_CODE(KEYCODE_COLON)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("E4")    PORT_CODE(KEYCODE_SLASH)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Shift") PORT_CODE(KEYCODE_LSHIFT) PORT_CODE(KEYCODE_RSHIFT)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Dec")   PORT_CODE(KEYCODE_DEL)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Inc")   PORT_CODE(KEYCODE_PGDN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	// TO HOST type switch on the side panel, read on ADC 2
	PORT_START("HOST")
	PORT_CONFNAME(0x3ff, 0x000, "HOST SELECT")
	PORT_CONFSETTING(0x3ff, "Mac")
	PORT_CONFSETTING(0x2aa, "PC-1")
	PORT_CONFSETTING(0x155, "PC-2")
	PORT_CONFSETTING(0x000, "MIDI")
INPUT_PORTS_END

class qy70_state : public driver_device
{
public:
	qy70_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_subcpu(*this, "subcpu")
		, m_swp00(*this, "swp00")
		, m_lcdc(*this, "lcdc")
		, m_switches(*this, "SW%c", 'A')
		, m_host(*this, "HOST")
		, m_rec_led(*this, "rec_led")
		, m_play_led(*this, "play_led")
	{ }

	void qy70(machine_config &config);

private:
	required_device<h83002_device> m_maincpu;
	required_device<h83002_device> m_subcpu;
	required_device<swp00_device> m_swp00;
	required_device<t6963c_device> m_lcdc;

	required_ioport_array<7> m_switches;
	required_ioport m_host;
	output_finder<> m_rec_led;
	output_finder<> m_play_led;

	u8 m_sw_sel;

	void pa_w(offs_t offset, u8 data, u8 mem_mask);
	u8 sw_in();
	u16 adc_battery_r() { return 0x1cc; } // About 9 V; the firmware warns below 0x14c
	u16 adc_bkupbat_r() { return 0x2a0; }
	// Main to sub CPU link: a byte latch. Writing it sets SBSY (main port B bit 5) and
	// raises the sub CPU's IRQ4; the sub CPU reads it at 0x200000. The sub CPU's port A
	// bits 0-1 come back as main port B bits 6-7 (test 10 reads them as OK/NG).
	u8 m_latch;
	bool m_latch_full;
	u8 m_sub_pa;
	void latch_w(u8 data);
	u16 latch_r();
	u8 pb_r() { return (m_latch_full ? 0x20 : 0x00) | ((m_sub_pa & 3) << 6); }
	void sub_pa_w(u8 data) { m_sub_pa = data; }
	void sub_map(address_map &map) ATTR_COLD;
	// Port B outputs: bit 1 REC LED, bit 2 PLAY LED (both active low), bit 3 LCD controller reset
	void pb_w(u8 data) { m_rec_led = BIT(~data, 1); m_play_led = BIT(~data, 2); }
	void mem_map(address_map &map) ATTR_COLD;
	void lcd_map(address_map &map) ATTR_COLD;
	void lcd_palette(palette_device &palette) const;
	virtual void machine_start() override ATTR_COLD;
};

void qy70_state::machine_start()
{
	m_sw_sel = 0;
	m_latch = 0;
	m_latch_full = false;
	m_sub_pa = 0;
	save_item(NAME(m_sw_sel));
	save_item(NAME(m_latch));
	save_item(NAME(m_latch_full));
	save_item(NAME(m_sub_pa));
}

void qy70_state::latch_w(u8 data)
{
	m_latch = data;
	m_latch_full = true;
	m_subcpu->set_input_line(4, ASSERT_LINE);
}

u16 qy70_state::latch_r()
{
	if (!machine().side_effects_disabled())
	{
		m_latch_full = false;
		m_subcpu->set_input_line(4, CLEAR_LINE);
	}
	return m_latch * 0x0101;
}

// The firmware selects a switch row by driving its port A line low and
// leaving the other lines as inputs.
void qy70_state::pa_w(offs_t offset, u8 data, u8 mem_mask)
{
	m_sw_sel = ~data & mem_mask & 0x7f;
}

u8 qy70_state::sw_in()
{
	u8 res = 0xff;
	for (int i = 0; i < 7; i++)
		if (BIT(m_sw_sel, i))
			res &= m_switches[i]->read();
	return res;
}

void qy70_state::mem_map(address_map &map)
{
	map(0x000000, 0x1fffff).rom().region("mainprog", 0);
	map(0x200000, 0x21ffff).ram().share("userdata.nv");
	map(0x400000, 0x400000).w(FUNC(qy70_state::latch_w));
	map(0x440000, 0x440001).rw("lcdc", FUNC(t6963c_device::read), FUNC(t6963c_device::write));
	map(0x480000, 0x480000).r(FUNC(qy70_state::sw_in));
	map(0x600000, 0x607fff).ram().share("workdata.nv");
}

void qy70_state::sub_map(address_map &map)
{
	map(0x000000, 0x0fffff).rom().region("subcpu", 0);
	map(0x200000, 0x200001).r(FUNC(qy70_state::latch_r));
	map(0x400000, 0x4007ff).m(m_swp00, FUNC(swp00_device::map));
	map(0x600000, 0x607fff).ram();
}

void qy70_state::lcd_map(address_map &map)
{
	map(0x0000, 0x7fff).ram();
}

void qy70_state::lcd_palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(138, 146, 148));
	palette.set_pen_color(1, rgb_t(69, 62, 66));
}

void qy70_state::qy70(machine_config &config)
{
	H83002(config, m_maincpu, 10_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &qy70_state::mem_map);
	// ADC_0  Power battery voltage, 20 V full scale (per the test mode's display)
	// ADC_2  Host type select: 5V Mac, 3.33V PC-1, 1.66V PC-2, 0V MIDI
	// ADC_4  Backup battery voltage, 5 V full scale (per the test mode's display)
	m_maincpu->read_adc<0>().set(FUNC(qy70_state::adc_battery_r));
	m_maincpu->read_adc<1>().set_constant(0); // only ever scanned, never read
	m_maincpu->read_adc<2>().set_ioport(m_host);
	m_maincpu->read_adc<4>().set(FUNC(qy70_state::adc_bkupbat_r));
	m_maincpu->write_porta().set(FUNC(qy70_state::pa_w));
	m_maincpu->read_portb().set(FUNC(qy70_state::pb_r));
	m_maincpu->write_portb().set(FUNC(qy70_state::pb_w));
	// PORT_B bit 0 1MHz output for Mac serial, bit 1 Rec LED, bit 2 Play LED,
	//        bit 3 lcdc reset, bit 4 GND, bit 5 subcpu SBSY, bit 6-7 subcpu

	H83002(config, m_subcpu, 12_MHz_XTAL);
	m_subcpu->set_addrmap(AS_PROGRAM, &qy70_state::sub_map);
	m_subcpu->write_porta().set(FUNC(qy70_state::sub_pa_w));

	config.set_maximum_quantum(attotime::from_usec(10));

	NVRAM(config, "userdata.nv", nvram_device::DEFAULT_NONE);
	NVRAM(config, "workdata.nv", nvram_device::DEFAULT_NONE);

	T6963C(config, m_lcdc);
	m_lcdc->set_addrmap(0, &qy70_state::lcd_map);
	m_lcdc->set_fs(2);
	m_lcdc->set_md(8);

	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(60);
	screen.set_size(128, 64);
	screen.set_visarea_full();
	screen.set_screen_update("lcdc", FUNC(t6963c_device::screen_update));
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(qy70_state::lcd_palette), 2);

	config.set_default_layout(layout_qy70);

	SPEAKER(config, "speaker", 2).front();

	SWP00(config, m_swp00, 33.8688_MHz_XTAL);
	m_swp00->add_route(0, "speaker", 1.0, 0);
	m_swp00->add_route(1, "speaker", 1.0, 1);

	// SCI0 is MIDI IN/OUT (always 31250 baud); SCI1 is TO HOST, set up by the HOST SELECT switch
	// (off for MIDI, 38400 baud for PC-2, 31250 baud for PC-1 and Mac)
	auto &mdin(MIDI_PORT(config, "mdin"));
	midiin_slot(mdin);
	mdin.rxd_handler().set(m_maincpu, FUNC(h83002_device::sci_rx_w<0>));

	auto &mdout(MIDI_PORT(config, "mdout"));
	midiout_slot(mdout);
	m_maincpu->write_sci_tx<0>().set(mdout, FUNC(midi_port_device::write_txd));

	rs232_port_device &tohost(RS232_PORT(config, "tohost", default_rs232_devices, nullptr));
	tohost.rxd_handler().set(m_maincpu, FUNC(h83002_device::sci_rx_w<1>));
	m_maincpu->write_sci_tx<1>().set(tohost, FUNC(rs232_port_device::write_txd));
}

ROM_START(qy70)
	ROM_REGION16_BE(0x200000, "mainprog", 0)
	ROM_LOAD("qy70main.bin", 0x000000, 0x200000, CRC(c581164b) SHA1(6f804cb6956dff50c5b64fb2f695bb36e3f278ec))

	ROM_REGION(0x100000, "subcpu", 0)
	ROM_LOAD16_WORD_SWAP("xt650a0.ic20", 0x000000, 0x100000, CRC(19c157f4) SHA1(879ae886d489136e88508826dd27d2cf54f855e4))

	ROM_REGION(0x400000, "swp00", 0)
	ROM_LOAD("xt346a0.ic24", 0x000000, 0x400000, CRC(2f9b6183) SHA1(2291642fab81032c5c98bc3fc2abef23ee0fbaf2))

	ROM_REGION(0x400, "lcdc:cgrom", 0)
	ROM_LOAD("t6963c_0101.bin", 0x000, 0x400, CRC(547d118b) SHA1(0dd3e3acd3d47e6ece644c98c390fc86587373e9))
	// This t6963c_0101 internal CG ROM is similar to lm24014w_0101.bin which may be used as a replacement
ROM_END

} // anonymous namespace


CONS(1997, qy70, 0, 0, qy70, qy70, qy70_state, empty_init, "Yamaha", "QY70 Music Sequencer", 0)
