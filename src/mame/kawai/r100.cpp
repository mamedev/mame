// license:BSD-3-Clause
// copyright-holders:AJR,R. Belmont
/***************************************************************************

    Kawai R-100 Digital Drum Machine
    Emulation by R. Belmont

    The R-100 was a 12-bit drum machine introduced in 1987 that was
    popular with industrial bands like Ministry.

    TODO:
    - tape, sync and cartridge interfaces

***************************************************************************/

#include "emu.h"
#include "m60009.h"
#include "mb63h158.h"

#include "bus/midi/midiinport.h"
#include "bus/midi/midioutport.h"
#include "cpu/m6502/m50734.h"
#include "machine/74123.h"
#include "machine/nvram.h"
#include "machine/rescap.h"
#include "sound/beep.h"
#include "sound/flt_biquad.h"
#include "video/hd44780.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "r100.lh"


namespace {

class kawai_r100_state : public driver_device
{
public:
	static constexpr feature_type unemulated_features() { return feature::TAPE; }

	kawai_r100_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_lcdc(*this, "lcdc")
		, m_pcm(*this, "pcm")
		, m_pulse(*this, "pulse%u", 1)
		, m_click(*this, "click%u", 1)
		, m_keys(*this, "KEY%u", 0)
		, m_velocity(*this, "VELOCITY")
		, m_volume(*this, { "VOLUME", "METRONOME" })
		, m_leds(*this, "led%u", 1U)
	{
	}

	void r100(machine_config &config);
	DECLARE_INPUT_CHANGED_MEMBER(volume_changed);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	HD44780_PIXEL_UPDATE(pixel_update);
	void palette_init(palette_device &palette) const ATTR_COLD;

	u8 matrix_r(offs_t offset);
	void p0_w(u8 data);
	void p1_w(u8 data);
	void p2_w(u8 data);
	void control_w(u8 data);
	void update_volume();

	void main_map(address_map &map) ATTR_COLD;
	void data_map(address_map &map) ATTR_COLD;

	required_device<m50734_device> m_maincpu;
	required_device<hd44780_device> m_lcdc;
	required_device<m60009_device> m_pcm;
	required_device_array<ttl74123_device, 2> m_pulse;
	required_device_array<beep_device, 2> m_click;
	required_ioport_array<7> m_keys;
	required_ioport m_velocity;
	required_ioport_array<2> m_volume;
	output_finder<17> m_leds;
};


void kawai_r100_state::machine_start()
{
	m_lcdc->rw_w(0);
}

void kawai_r100_state::machine_reset()
{
	update_volume();
}

u8 kawai_r100_state::matrix_r(offs_t offset)
{
	if (offset >= m_keys.size())
	{
		return 0;
	}

	const u8 keys = m_keys[offset]->read();

	// each pad closes two contacts
	if (offset < 2)
	{
		return keys | (keys << 4);
	}

	return keys;
}

HD44780_PIXEL_UPDATE(kawai_r100_state::pixel_update)
{
	if (x < 5 && y < 8 && line < 2 && pos < 16)
	{
		bitmap.plot_box((pos * 6 + x) * 4, (line * 9 + y) * 4, 3, 3, state ? 1 : 2);
	}
}

void kawai_r100_state::palette_init(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(173, 189, 137));
	palette.set_pen_color(1, rgb_t( 33,  45,  37));
	palette.set_pen_color(2, rgb_t(161, 178, 128));
}

void kawai_r100_state::p0_w(u8 data)
{
	m_lcdc->rs_w(BIT(data, 3));
	m_lcdc->e_w(BIT(data, 4));
}

void kawai_r100_state::p1_w(u8 data)
{
	// LEDs from the schematic: LD1-4 are pattern, song, chain, function, and LD5-8 are level, sens, tune, pan.
	for (int i = 0; i < 4; i++)
	{
		m_leds[i] = BIT(data, 3 - i);
		m_leds[4 + i] = BIT(data, 4 + i);
	}
}

void kawai_r100_state::p2_w(u8 data)
{
	// more LEDs from the schematic: LD9-13 is instrument and note select, and LD15-17 are play, rec, save/load.
	for (int i = 0; i < 5; i++)
	{
		m_leds[8 + i] = BIT(data, 3 + i);
	}

	for (int i = 0; i < 3; i++)
	{
		m_leds[14 + i] = BIT(data, 2 - i);
	}
}

void kawai_r100_state::control_w(u8 data)
{
	m_leds[13] = BIT(data, 7); // tempo LED
	m_pulse[0]->b_w(BIT(data, 4));
	m_pulse[1]->b_w(BIT(data, 5));
}

INPUT_CHANGED_MEMBER(kawai_r100_state::volume_changed)
{
	update_volume();
}

void kawai_r100_state::update_volume()
{
	const float stereoVol = m_volume[0]->read() / 100.0f;
	const float metroVol = m_volume[1]->read() / 100.0f;

	m_pcm->set_output_gain(8, stereoVol);
	m_pcm->set_output_gain(9, stereoVol);

	// the metronome is mixed in ahead of the stereo volume pot
	for (auto &click : m_click)
	{
		click->set_output_gain(0, metroVol * stereoVol);
	}
}

void kawai_r100_state::main_map(address_map &map)
{
	map(0x0000, 0x1fff).ram().share("nvram1");
	map(0x2000, 0x3fff).ram().share("nvram2");
	map(0x4000, 0x403f).mirror(0xc0).w(m_pcm, FUNC(m60009_device::write));
	map(0x4100, 0x41ff).r("sensor", FUNC(mb63h158_device::read));
	map(0x4200, 0x4200).mirror(0xff).w(m_lcdc, FUNC(hd44780_device::db_w));
	map(0x4300, 0x4300).mirror(0xff).w(FUNC(kawai_r100_state::control_w));
	map(0x4400, 0xffff).rom().region("program", 0x4400);
}

void kawai_r100_state::data_map(address_map &map)
{
	// TODO: 0x0000-0x1fff and 0x2000-0x3fff mapped to cartridge slot
}


static INPUT_PORTS_START(r100)
	PORT_START("KEY0")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("BD 1 / BD 2 / BD 3") PORT_CODE(KEYCODE_A)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("SD 1 / SD 2 / SD 3") PORT_CODE(KEYCODE_S)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Tom Hi / Cowbell / Agogo") PORT_CODE(KEYCODE_D)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Tom Mid / Claps / Conga") PORT_CODE(KEYCODE_F)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("KEY1")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Tom Lo / Shaker / Tambourine") PORT_CODE(KEYCODE_G)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("HH Close / HH Open / Timbale") PORT_CODE(KEYCODE_H)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Ride 1 / Ride 2 / Claves") PORT_CODE(KEYCODE_J)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Crash 1 / Crash 2 / China") PORT_CODE(KEYCODE_K)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("KEY2")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 1 Down") PORT_CODE(KEYCODE_Z)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 2 Down") PORT_CODE(KEYCODE_X)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 3 Down") PORT_CODE(KEYCODE_C)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 4 Down") PORT_CODE(KEYCODE_V)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 1 Up") PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 2 Up") PORT_CODE(KEYCODE_W)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 3 Up") PORT_CODE(KEYCODE_E)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 4 Up") PORT_CODE(KEYCODE_R)

	PORT_START("KEY3")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 5 Down") PORT_CODE(KEYCODE_B)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 6 Down") PORT_CODE(KEYCODE_N)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 7 Down") PORT_CODE(KEYCODE_M)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 8 Down") PORT_CODE(KEYCODE_COMMA)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 5 Up") PORT_CODE(KEYCODE_T)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 6 Up") PORT_CODE(KEYCODE_Y)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 7 Up") PORT_CODE(KEYCODE_U)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Command 8 Up") PORT_CODE(KEYCODE_I)

	PORT_START("KEY4")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("0") PORT_CODE(KEYCODE_0)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("1") PORT_CODE(KEYCODE_1)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("2") PORT_CODE(KEYCODE_2)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("3") PORT_CODE(KEYCODE_3)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("4") PORT_CODE(KEYCODE_4)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("5") PORT_CODE(KEYCODE_5)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("6") PORT_CODE(KEYCODE_6)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("7") PORT_CODE(KEYCODE_7)

	PORT_START("KEY5")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("8") PORT_CODE(KEYCODE_8)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("9") PORT_CODE(KEYCODE_9)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Decrement") PORT_CODE(KEYCODE_LEFT)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Increment") PORT_CODE(KEYCODE_RIGHT)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Tempo") PORT_CODE(KEYCODE_UP)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Timing Adjust / Back / Flam") PORT_CODE(KEYCODE_BACKSPACE)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Tap / Enter / Repeat") PORT_CODE(KEYCODE_ENTER)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("KEY6")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Start") PORT_CODE(KEYCODE_SPACE)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Stop / Continue") PORT_CODE(KEYCODE_DOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Group Select") PORT_CODE(KEYCODE_O)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Multi") PORT_CODE(KEYCODE_P)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Instrument Select") PORT_CODE(KEYCODE_L)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Erase / Note") PORT_CODE(KEYCODE_DEL)
	PORT_BIT(0xc0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("P3")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED) // Tape in
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Start/Stop Footswitch") PORT_CODE(KEYCODE_RCONTROL)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Hi-Hat Footswitch") PORT_CODE(KEYCODE_RSHIFT)
	PORT_BIT(0xcd, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("VELOCITY")
	PORT_ADJUSTER(80, "Pad Velocity")

	PORT_START("VOLUME")
	PORT_ADJUSTER(90, "Stereo Volume") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(kawai_r100_state::volume_changed), 0)

	PORT_START("METRONOME")
	PORT_ADJUSTER(50, "Metronome Volume") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(kawai_r100_state::volume_changed), 0)
INPUT_PORTS_END

void kawai_r100_state::r100(machine_config &config)
{
	M50734(config, m_maincpu, 16_MHz_XTAL / 2); // M50734SP
	m_maincpu->set_addrmap(AS_PROGRAM, &kawai_r100_state::main_map);
	m_maincpu->set_addrmap(AS_DATA, &kawai_r100_state::data_map);
	m_maincpu->set_p0_3state(0x60);
	m_maincpu->p0_out_cb().set(FUNC(kawai_r100_state::p0_w));
	m_maincpu->p0_out_cb().append("mdout", FUNC(midi_port_device::write_txd)).bit(6);
	m_maincpu->p1_out_cb().set(FUNC(kawai_r100_state::p1_w));
	m_maincpu->p2_out_cb().set(FUNC(kawai_r100_state::p2_w));
	m_maincpu->p3_in_cb().set_ioport("P3");
	m_maincpu->p4_in_cb().set_constant(0x0f);

	midi_port_device &mdin(MIDI_PORT(config, "mdin", midiin_slot, "midiin"));
	mdin.rxd_handler().set(m_maincpu, FUNC(m50734_device::rxd_w));
	mdin.rxd_handler().append("mdthru", FUNC(midi_port_device::write_txd));
	MIDI_PORT(config, "mdout", midiout_slot, "midiout");
	MIDI_PORT(config, "mdthru", midiout_slot, "midiout");

	NVRAM(config, "nvram1", nvram_device::DEFAULT_ALL_0); // two MB8464s with a battery
	NVRAM(config, "nvram2", nvram_device::DEFAULT_ALL_0);

	mb63h158_device &sensor(MB63H158(config, "sensor", 16_MHz_XTAL / 4));
	sensor.matrix_cb().set(FUNC(kawai_r100_state::matrix_r));
	sensor.velocity_cb().set([this] () -> u8 { return 1 + m_velocity->read() * 126 / 100; });

	// LCD unit
	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(60);
	screen.set_screen_update(m_lcdc, FUNC(hd44780_device::screen_update));
	screen.set_size(6 * 16 * 4, 9 * 2 * 4);
	screen.set_visarea_full();
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(kawai_r100_state::palette_init), 3);

	HD44780(config, m_lcdc, 270'000); // oscillator is on the LCD module, data sheet typical value
	m_lcdc->set_lcd_size(2, 16);
	m_lcdc->set_pixel_update_cb(FUNC(kawai_r100_state::pixel_update));
	config.set_default_layout(layout_r100);

	SPEAKER(config, "speaker", 2).front();
	speaker_device &individual(SPEAKER(config, "individual", 8));

	M60009(config, m_pcm, 5_MHz_XTAL);

	// PA-100 U1-5: identical Sallen-Key filters on all ten outputs
	for (int i = 0; i < 10; i++)
	{
		auto &filter = FILTER_BIQUAD(config, util::string_format("lpf%d", i + 1).c_str());
		filter.opamp_sk_lowpass_setup(RES_K(3.3), RES_K(3.3), RES_M(999.99), RES_R(0.001), CAP_N(5.6), CAP_N(2.7));
		m_pcm->add_route(i, filter, 1.0);

		if (i < 8)
		{
			// leave headroom for filter overshoot
			individual.map_on_request_only(i);
			filter.add_route(0, individual, 0.8, i);
		}
		else
		{
			filter.add_route(0, "speaker", 1.0, i - 8);
		}
	}

	// SY-100 U5 (74HC123) gates two RC oscillators on U6 (74HC00)
	for (int i = 0; i < 2; i++)
	{
		TTL74123(config, m_pulse[i], RES_K(100), CAP_N(100));
		m_pulse[i]->set_clear_pin_value(1);
		m_pulse[i]->out_cb().set(m_click[i], FUNC(beep_device::set_state));

		BEEP(config, m_click[i], i ? 4'000 : 4'900);
		m_click[i]->add_route(0, "speaker", 0.12, 0);
		m_click[i]->add_route(0, "speaker", 0.12, 1);
	}
}

ROM_START(r100)
	ROM_REGION(0x10000, "program", 0)
	ROM_SYSTEM_BIOS(0, "c", "Revision C")
	ROMX_LOAD("kawai_6p13c.u18", 0x00000, 0x08000, CRC(3d7ed644) SHA1(d47d6c866d19390d781287ae7a69962c4503ce8e), ROM_BIOS(0))
	ROMX_LOAD("kawai_6p14c.u16", 0x08000, 0x08000, CRC(61757eca) SHA1(24331ed8d5842d65ad1b2a472fb708e8c5a140c7), ROM_BIOS(0))
	ROM_SYSTEM_BIOS(1, "b", "Revision B")
	ROMX_LOAD("kawai_6p13b.u18", 0x00000, 0x08000, CRC(53d288a0) SHA1(25d5bcaf4b5146d13c9d75313d3110776dd4e237), ROM_BIOS(1)) // D27C256AD-20
	ROMX_LOAD("kawai_6p14b.u16", 0x08000, 0x08000, CRC(777889bb) SHA1(30fb93afcc2e8738bcc6f991081f269953e49b15), ROM_BIOS(1)) // D27C256AD-20

	ROM_REGION16_LE(0x80000, "pcm", 0)
	ROM_LOAD("kawai_mn234001kaa.u20", 0x00000, 0x80000, CRC(aaf1805e) SHA1(5894b4cb03e17a5aa8c2b0c9b1b3d9285009a1c3))

	ROM_REGION(0x2000, "nvram1", 0)
	ROM_LOAD("nvram1.bin", 0x0000, 0x2000, CRC(fc8561f4) SHA1(2dd73c2293a3bc0c61940ed9cbb644a37e1c7d3d))

	ROM_REGION(0x2000, "nvram2", 0)
	ROM_LOAD("nvram2.bin", 0x0000, 0x2000, CRC(d8f49994) SHA1(0631457264ff7f8d5fb1edc2c0211992a67c73e6))
ROM_END

} // anonymous namespace


SYST(1987, r100, 0, 0, r100, r100, kawai_r100_state, empty_init, "Kawai Musical Instrument Manufacturing", "R-100 Digital Drum Machine", MACHINE_IMPERFECT_SOUND | MACHINE_SUPPORTS_SAVE)
