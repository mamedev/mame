// license:BSD-3-Clause
// copyright-holders:grubbyplaya
/*****************************************************************************

    Sharp LI3301-based handhelds

****************************************************************************/

#include "emu.h"
#include "video/pwm.h"
#include "cpu/li3301/li3301.h"
#include "srp45.lh"

class hh_li3301_state : public driver_device
{
public:
	hh_li3301_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_display(*this, "display"),
		m_key_cols(*this, "COL%u", 1U)
	{ }

	void srp45(machine_config &config);

private:
	uint8_t keys_r(offs_t cols);
	uint8_t on_r();
	void lcd_seg_w(offs_t com, uint32_t data);

	required_device<li3301_device> m_maincpu;
	required_device<pwm_display_device> m_display;
	required_ioport_array<10> m_key_cols;
	uint32_t m_lcd_segs[4]{};
};

static INPUT_PORTS_START (li3301)
	PORT_START("COL1")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("0") PORT_CODE(KEYCODE_0) PORT_CHAR('0')
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("1") PORT_CODE(KEYCODE_1) PORT_CHAR('1')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("4") PORT_CODE(KEYCODE_4) PORT_CHAR('4')
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("7") PORT_CODE(KEYCODE_7) PORT_CHAR('7')
	PORT_START("COL2")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("EXP") PORT_CODE(KEYCODE_E)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("y^x") PORT_CODE(KEYCODE_Y)
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("DRG") PORT_CODE(KEYCODE_LSHIFT)
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("2ndF") PORT_CODE(KEYCODE_LALT)
	PORT_START("COL3")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("+/-") PORT_CODE(KEYCODE_LCONTROL)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("2") PORT_CODE(KEYCODE_2) PORT_CHAR('2')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("5") PORT_CODE(KEYCODE_5) PORT_CHAR('5')
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("8") PORT_CODE(KEYCODE_8) PORT_CHAR('8')
	PORT_START("COL4")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("SQRT") PORT_CODE(KEYCODE_COLON)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("LN") PORT_CODE(KEYCODE_BACKSLASH)
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("SIN") PORT_CODE(KEYCODE_INSERT)
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("COMP") PORT_CODE(KEYCODE_C)
	PORT_START("COL5")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME(".") PORT_CODE(KEYCODE_STOP) PORT_CHAR('.')
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("3") PORT_CODE(KEYCODE_3) PORT_CHAR('3')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("6") PORT_CODE(KEYCODE_6) PORT_CHAR('6')
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("9") PORT_CODE(KEYCODE_9) PORT_CHAR('9')
	PORT_START("COL6")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("x^2") PORT_CODE(KEYCODE_COMMA)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("LOG") PORT_CODE(KEYCODE_QUOTE)
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("COS") PORT_CODE(KEYCODE_HOME)
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("F<->E") PORT_CODE(KEYCODE_TAB) PORT_CHAR('\t')
	PORT_START("COL7")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("+") PORT_CODE(KEYCODE_EQUALS) PORT_CHAR('+')
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("-") PORT_CODE(KEYCODE_MINUS) PORT_CHAR('-')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("*") PORT_CODE(KEYCODE_L) PORT_CHAR('*')
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("/") PORT_CODE(KEYCODE_SLASH) PORT_CHAR('/')
	PORT_START("COL8")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("K1") PORT_CODE(KEYCODE_F1)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("(") PORT_CODE(KEYCODE_OPENBRACE) PORT_CHAR('(')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("TAN") PORT_CODE(KEYCODE_PGUP)
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("OFF") PORT_CODE(KEYCODE_W)
	PORT_START("COL9")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("=") PORT_CODE(KEYCODE_ENTER) PORT_CHAR('=')
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("M+") PORT_CODE(KEYCODE_M) PORT_CHAR('M')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("RM") PORT_CODE(KEYCODE_B) PORT_CHAR('B')
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("X->M") PORT_CODE(KEYCODE_N) PORT_CHAR('N')
	PORT_START("COL10")
		PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("K2") PORT_CODE(KEYCODE_F2)
		PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME(")") PORT_CODE(KEYCODE_CLOSEBRACE) PORT_CHAR(')')
		PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("CE") PORT_CODE(KEYCODE_BACKSPACE)
		PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("ON/C") PORT_CODE(KEYCODE_Q)
INPUT_PORTS_END

uint8_t hh_li3301_state::keys_r(offs_t cols) {
	uint8_t data = 0xf;

	for (int row = 0; row < 4; row++)
		for (int col = 0; col < 10; col++)
			if (BIT(cols, 9 - col))
				data &= m_key_cols[col]->read();

	return data;
}

uint8_t hh_li3301_state::on_r() {
	return BIT(m_key_cols[9]->read(), 3);
}

void hh_li3301_state::lcd_seg_w(offs_t com, uint32_t seg) {
	for (int i = 0; i < 4; i++)
		if (!BIT(com, i))
			m_lcd_segs[i] = seg;

	const uint8_t com_order[8] = {0, 1, 2, 3, 2, 0, 1, 3};

	for (int i = 0; i < 11; i++) {
		uint8_t bit = (i * 2) + 2;
		uint8_t digit = 0;
		for (int s = 0; s < 8; s++)
			if (BIT(m_lcd_segs[com_order[s]], bit + BIT(s - 3, 2)))
				digit |= 1 << s;

		m_display->write_row(i, digit);
	}

	uint8_t misc = 0;
	for (int i = 0; i < 4; i++) {
		misc |= (m_lcd_segs[i] & 0b11) << (i * 2);
	}

	m_display->write_row(11, misc);
}

void hh_li3301_state::srp45(machine_config &config) {
	LI3301(config, m_maincpu, 256'000);
	m_maincpu->key_rows_in().set(FUNC(hh_li3301_state::keys_r));
	m_maincpu->on_btn().set(FUNC(hh_li3301_state::on_r));
	m_maincpu->lcd_seg_out().set(FUNC(hh_li3301_state::lcd_seg_w));

	PWM_DISPLAY(config, m_display).set_size(12, 8);
	m_display->set_segmask(0xfff, 0xff);
	config.set_default_layout(layout_srp45);
}

ROM_START(srp45)
ROM_END

//    YEAR  NAME     PARENT  COMPAT  MACHINE   INPUT     CLASS            INIT        COMPANY     FULLNAME    FLAGS
COMP( 1990, srp45,   0,      0,      srp45,    li3301,   hh_li3301_state, empty_init, "Citizen",  "SRP-45",   MACHINE_NO_SOUND_HW | MACHINE_SUPPORTS_SAVE )
