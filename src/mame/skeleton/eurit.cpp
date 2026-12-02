// license:BSD-3-Clause
// copyright-holders:AJR, vdmkenny
/****************************************************************************

    Skeleton driver for Ascom Eurit Euro-ISDN Telefon.

    The key positions come from the table at 0x0089f9 of the firmware and the
    drawing in the operating instructions.

    TODO:
    - UART0 has an AT command interface at 2400 baud, 8N1. The firmware calls it
      RS232; the connector and the levels are unknown.
    - P6.1 is high with normal power and low with emergency power; unknown use.
    - The firmware has a monitor (0x048a75) that programs new firmware. It uses
      the commands of an Intel 28F010 and pulses P8.1. The type isn't known.
    - The character generator of the LCD controller isn't dumped.

****************************************************************************/

#include "emu.h"

#include "bus/rs232/rs232.h"
#include "cpu/m37710/m37710.h"
#include "machine/am79c30.h"
#include "machine/isdn_nt1.h"
#include "machine/nvram.h"
#include "video/hd44780.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "eurit30.lh"


namespace {

class eurit_state : public driver_device
{
public:
	eurit_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_dsc(*this, "dsc")
		, m_keys(*this, "KEY%c", 'A')
		, m_hook(*this, "HOOK")
		, m_port6(*this, "P6")
		, m_key_scan(0x1f)
	{
	}

	void eurit30(machine_config &mconfig);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	HD44780_PIXEL_UPDATE(lcd_pixel_update);

	void key_scan_w(u8 data);
	u8 key_matrix_r();

	void mem_map(address_map &map) ATTR_COLD;

	void palette_init(palette_device &palette);

	required_device<m37730s2_device> m_maincpu;
	required_device<am79c30a_device> m_dsc;
	required_ioport_array<5> m_keys;
	required_ioport m_hook;
	required_ioport m_port6;

	u8 m_key_scan;
};

void eurit_state::machine_start()
{
	save_item(NAME(m_key_scan));
}

void eurit_state::machine_reset()
{
	m_dsc->hsw_w(m_hook->read());
}

HD44780_PIXEL_UPDATE(eurit_state::lcd_pixel_update)
{
	if (x < 5 && y < 8 && line < 2 && pos < 20)
	{
		// four by four pixels for each dot, with a gap of one pixel
		bitmap.plot_box((pos * 6 + x) * 5, (line * 9 + y) * 5, 4, 4, state ? 2 : 1);
	}
}


void eurit_state::key_scan_w(u8 data)
{
	m_key_scan = data >> 3;
}

u8 eurit_state::key_matrix_r()
{
	u8 ret = 0xff;
	for (int i = 0; i < 5; i++)
		if (!BIT(m_key_scan, i))
			ret &= m_keys[i]->read();

	return ret;
}


void eurit_state::mem_map(address_map &map)
{
	map(0x000480, 0x007fff).ram().share("nvram"); // cleared by the firmware from 0x0033c6 only, 0x000480 counts seconds for software RTC
	map(0x008000, 0x00ffff).rom().region("firmware", 0x8000);
	map(0x040000, 0x05ffff).rom().region("firmware", 0);
	map(0x0c0000, 0x0c0007).rw("dsc", FUNC(am79c30a_device::read), FUNC(am79c30a_device::write));
}


static INPUT_PORTS_START(eurit30)
	PORT_START("KEYA")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("#") PORT_CODE(KEYCODE_EQUALS)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("0  0...9") PORT_CODE(KEYCODE_0)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("*") PORT_CODE(KEYCODE_MINUS)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("ESC") PORT_CODE(KEYCODE_BACKSPACE)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Redial") PORT_CODE(KEYCODE_R)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Loudspeaker") PORT_CODE(KEYCODE_P)

	PORT_START("KEYB")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z2") PORT_CODE(KEYCODE_X)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Menu") PORT_CODE(KEYCODE_ENTER)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("9  YZ") PORT_CODE(KEYCODE_9)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("8  VWX") PORT_CODE(KEYCODE_8)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("7  STU") PORT_CODE(KEYCODE_7)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("END") PORT_CODE(KEYCODE_END)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("LOG") PORT_CODE(KEYCODE_L)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("MIC") PORT_CODE(KEYCODE_M)

	PORT_START("KEYC")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z6") PORT_CODE(KEYCODE_N)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z3") PORT_CODE(KEYCODE_C)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("6  PQR") PORT_CODE(KEYCODE_6)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("5  MNO") PORT_CODE(KEYCODE_5)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("4  JKL") PORT_CODE(KEYCODE_4)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("+") PORT_CODE(KEYCODE_UP)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("-") PORT_CODE(KEYCODE_DOWN)

	PORT_START("KEYD")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z4") PORT_CODE(KEYCODE_V)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z5") PORT_CODE(KEYCODE_B)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("3  GHI") PORT_CODE(KEYCODE_3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("2  DEF") PORT_CODE(KEYCODE_2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("1  ABC") PORT_CODE(KEYCODE_1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME(u8"\u2192") PORT_CODE(KEYCODE_RIGHT) // →
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME(u8"\u2190") PORT_CODE(KEYCODE_LEFT) // ←

	PORT_START("KEYE") // the fox key is one bar with seven contacts, numbered from the left
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 4") PORT_CODE(KEYCODE_F)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 3") PORT_CODE(KEYCODE_D)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 5") PORT_CODE(KEYCODE_G)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 6") PORT_CODE(KEYCODE_H)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 7") PORT_CODE(KEYCODE_J)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 2") PORT_CODE(KEYCODE_S)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Fox Key 1") PORT_CODE(KEYCODE_A)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Z1") PORT_CODE(KEYCODE_Z)

	PORT_START("HOOK")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Hook") PORT_CODE(KEYCODE_SPACE) PORT_TOGGLE // low when off hook
		PORT_WRITE_LINE_DEVICE_MEMBER("dsc", FUNC(am79c30a_device::hsw_w))

	PORT_START("P6")
	PORT_CONFNAME(0x01, 0x01, "Handset Sidetone") // selects EFCR value 0x69 or 0x59, probably a strap
	PORT_CONFSETTING(   0x00, "-9.0 dB")
	PORT_CONFSETTING(   0x01, "-12.0 dB")
	PORT_CONFNAME(0x08, 0x08, "Power Supply") // polled every 2 seconds, the phone sleeps when idle with emergency power (0x040d46)
	PORT_CONFSETTING(   0x08, "Normal")
	PORT_CONFSETTING(   0x00, "Emergency")
	PORT_BIT(0xf6, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

void eurit_state::palette_init(palette_device &palette)
{
	palette.set_pen_color(0, rgb_t(120, 132, 72)); // background
	palette.set_pen_color(1, rgb_t(112, 124, 67)); // dot off
	palette.set_pen_color(2, rgb_t( 28,  32, 26)); // dot on
}

void eurit_state::eurit30(machine_config &config)
{
	M37730S2(config, m_maincpu, 12.288_MHz_XTAL / 2); // MCLK output of DSC, programmed to 4.096 MHz by the firmware
	m_maincpu->set_addrmap(AS_PROGRAM, &eurit_state::mem_map);
	m_maincpu->p4_in_cb().set("lcdc", FUNC(hd44780_device::db_r)); // only used by the LCD test
	m_maincpu->p4_out_cb().set("lcdc", FUNC(hd44780_device::db_w));
	m_maincpu->p4_out_cb().append(FUNC(eurit_state::key_scan_w));
	m_maincpu->p5_in_cb().set(FUNC(eurit_state::key_matrix_r));
	m_maincpu->p6_in_cb().set_ioport(m_port6);
	m_maincpu->p6_out_cb().set("lcdc", FUNC(hd44780_device::e_w)).bit(6);
	m_maincpu->p6_out_cb().append("lcdc", FUNC(hd44780_device::rw_w)).bit(5); // only used by the LCD test
	m_maincpu->p6_out_cb().append("lcdc", FUNC(hd44780_device::rs_w)).bit(4);
	m_maincpu->txd0_cb().set("rs232", FUNC(rs232_port_device::write_txd));
	m_maincpu->rts0_cb().set("rs232", FUNC(rs232_port_device::write_rts));

	AM79C30A(config, m_dsc, 12.288_MHz_XTAL);
	m_dsc->mclk_callback().set([this] (u32 data) { m_maincpu->set_unscaled_clock(data); });
	m_dsc->int_callback().set_inputline(m_maincpu, M37710_LINE_IRQ0);
	m_dsc->info_callback().set("nt1", FUNC(isdn_nt1_device::info_w));
	m_dsc->dch_in_callback().set("nt1", FUNC(isdn_nt1_device::dch_r));
	m_dsc->dch_out_callback().set("nt1", FUNC(isdn_nt1_device::dch_w));
	m_dsc->mf_in_callback().set("nt1", FUNC(isdn_nt1_device::mf_r));
	m_dsc->fa_out_callback().set("nt1", FUNC(isdn_nt1_device::fa_w));
	m_dsc->bch_in_callback().set("nt1", FUNC(isdn_nt1_device::bch_r));
	m_dsc->bch_out_callback().set("nt1", FUNC(isdn_nt1_device::bch_w));
	m_dsc->add_route(am79c30a_device::OUTPUT_EAR, "earpiece", 0.5);
	m_dsc->add_route(am79c30a_device::OUTPUT_LS, "speaker", 0.5);
	m_dsc->add_route(am79c30a_device::OUTPUT_LS_RINGER, "speaker", 0.5);

	ISDN_NT1(config, "nt1").info_callback().set(m_dsc, FUNC(am79c30a_device::info_w));

	rs232_port_device &rs232(RS232_PORT(config, "rs232", default_rs232_devices, nullptr));
	rs232.rxd_handler().set(m_maincpu, FUNC(m37730s2_device::rxd_w<0>));

	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	SPEAKER(config, "earpiece").front_center();
	SPEAKER(config, "speaker").front_center();

	// the firmware uses AINA with the earpiece and AINB with the loudspeaker
	MICROPHONE(config, "handset", 1).front_center().add_route(0, m_dsc, 1.0, am79c30a_device::INPUT_AINA);
	MICROPHONE(config, "mic", 1).front_center().add_route(0, m_dsc, 1.0, am79c30a_device::INPUT_AINB);

	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(60);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500)); /* not accurate */
	screen.set_screen_update("lcdc", FUNC(hd44780_device::screen_update));
	screen.set_size((6*20 - 1) * 5 - 1, (9*2 - 1) * 5 - 1);
	screen.set_visarea_full();
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(eurit_state::palette_init), 3);

	config.set_default_layout(layout_eurit30);

	sed1278_device &lcdc(SED1278(config, "lcdc", 270'000)); // TODO: clock not measured, datasheet typical clock used
	lcdc.set_default_bios_tag("0b"); // text uses code page 437 umlauts and accents
	lcdc.set_lcd_size(2, 20);
	lcdc.set_pixel_update_cb(FUNC(eurit_state::lcd_pixel_update));
}


ROM_START(eurit30)
	ROM_REGION16_LE(0x20000, "firmware", 0) // Firmware 2.210 deutsch
	ROM_LOAD("d_2.210", 0x00000, 0x20000, CRC(c77be0ac) SHA1(1eaba66dcb4f64cc33565ca85de25341572ddb2e))
ROM_END

} // anonymous namespace


SYST(1996, eurit30, 0, 0, eurit30, eurit30, eurit_state, empty_init, "Ascom", "Eurit 30", MACHINE_NOT_WORKING)
