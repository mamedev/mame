// license:GPL-2.0+
// copyright-holders:Felipe Sanches, vdmkenny
/***************************************************************************

    Icatel TPCI, Brazilian public payphone for inductive cards (1995)

    Partial schematics (drawn based on PCB inspection) available at:
    https://github.com/garoa/Icatel/blob/master/doc/icatel.pdf

    Driver by Felipe Sanches <juca@members.fsf.org> and vdmkenny

    Hardware:
    - 80C31, program in a 27C256, 8K RAM (6264), kept when the power is off
    - X24C04 serial EEPROM
    - 73K222AL V.22 modem, 11.0592 MHz crystal
    - speech circuit, TEA1063 in the schematic, but with the pinout of a
      TEA1064A
    - 2 by 16 character LCD with an HD44780
    - inductive card reader, 4 by 4 keypad (14 keys used)
    Not in the schematic, inferred from the program:
    - MC68HC68T1 or compatible clock

    Use:
    - Lift the handset, insert a card (-memc, a 13 byte image, one bit for
      each cell) and dial. Ringing shows nothing on the display, the program
      only looks at it when the handset is lifted.
    - A new phone shows FORA DE SERVICO. Service mode with the handset lifted
      gives the menu, * is next and # selects. Run INSTALACAO, hang up, leave
      service mode and lift the handset: it calls the management center.
      This needs a center on the line's RS-232 slot.
    - Hidden: enter service mode with 2 held for the burn-in test (0x3992).
    - Line charging is chosen in Machine Configuration, and has to match the
      one chosen at installation: line reversal or 12 kHz pulses.
    - The program has a text "16 KHz" that nothing uses. Charging type 9 starts
      the pulse detector (0x0ff6) but nothing sets its limits (0x046e does for
      type 4, 12 kHz), and the menu does not offer it. With the limits at zero
      no pulse charges.

    Stand-ins, these parts have not been identified or their values are not
    known: display module, ringer, ring detector, handset, sidetone network,
    volume circuit, charge pulse detector, what makes the beeps, the resistor
    that sets the gain control.

    TODO:
    - Power when on hook. The phone may lose power when it hangs up and be
      woken up by the clock, which would be needed for its report calls.
    - CI8 bits 2 and 3, CI12 bit 6, CN7.13

***************************************************************************/

#include "emu.h"

#include "bus/phoneline/phoneline.h"
#include "cpu/mcs51/i80c51.h"
#include "imagedev/memcard.h"
#include "machine/73k222al.h"
#include "machine/i2cmem.h"
#include "machine/mccs1850.h"
#include "machine/nvram.h"
#include "sound/beep.h"
#include "sound/flt_vol.h"
#include "sound/phone_handset.h"
#include "video/hd44780.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "icatel.lh"

#define VERBOSE (0)
#include "logmacro.h"


namespace {

// Card reader
// The reader is not in the schematic. This follows what the program does
// with it: bit 7 of the select latch turns it on, bits 4 to 6 choose one
// of 8 columns and bits 0 to 3 one of 13 rows. The sense line reads 1
// when the selected cell is intact. The four corners tell whether a card
// is in and which side is up, the other 100 cells are the units. To use
// up a unit, the program keeps its cell selected for about 1.3 ms.
//
// TODO:
// - The minimum time that burns a cell is not known. The longest
//   selection that only reads takes less than 0.2 ms.
// - CN7.13 is high while units are read and low for the corners and for
//   burning. Its function is not known.

constexpr uint32_t BURN_US = 1'000; // between reading and burning, see above

constexpr uint8_t SELECT_ROW = 0x0f;
constexpr uint8_t SELECT_ON = 0x80;

class icatel_reader_device : public device_t, public device_memcard_image_interface
{
public:
	icatel_reader_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// device_image_interface implementation
	virtual std::pair<std::error_condition, std::string> call_load() override;
	virtual std::pair<std::error_condition, std::string> call_create(int format_type, util::option_resolution *format_options) override;
	virtual void call_unload() override;

	virtual bool is_reset_on_load() const noexcept override { return false; }
	virtual const char *file_extensions() const noexcept override { return "bin"; }

	DECLARE_INPUT_CHANGED_MEMBER(card_changed);

	void select_w(uint8_t data); // CN7.1 to CN7.6, CN7.8 and CN7.9
	int sense_r();               // CN7.14

protected:
	// device_t implementation
	virtual ioport_constructor device_input_ports() const override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	static constexpr uint32_t ROWS = 13;

	TIMER_CALLBACK_MEMBER(burn);

	uint8_t *selected_cell();
	uint8_t selected_mask() const;

	void update_card();

	required_ioport m_side;
	required_ioport m_card_out;
	output_finder<> m_card;
	emu_timer *m_burn_timer;

	uint8_t m_cells[ROWS]; // a bit for each column, 1 = intact
	uint8_t m_select;
};

INPUT_PORTS_START( icatel_reader )
	PORT_START("SIDE")
	PORT_CONFNAME(0x01, 0x00, "Card side")
	PORT_CONFSETTING(   0x00, "A")
	PORT_CONFSETTING(   0x01, "B")

	PORT_START("CARD")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_P) PORT_NAME("Pull card out") PORT_TOGGLE PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(icatel_reader_device::card_changed), 0)
INPUT_PORTS_END


// Sidetone
// The bridge in the TEA1064A data sheet, figures 18 and 24, with Zbal of its
// example, on a line of 600 ohm: the part of the telephone's own signal on
// the line that the receiving amplifier gets, compared to a signal from the
// far end. The values in the telephone itself are not known.

constexpr double R1 = 620.0;
constexpr double R8 = 390.0;
constexpr double ZBAL_SERIES = 130.0;
constexpr double ZBAL_PARALLEL = 820.0;
constexpr double ZBAL_C = 220.0e-9;
constexpr double LINE = 600.0;

class icatel_sidetone_device : public device_t, public device_sound_interface
{
public:
	icatel_sidetone_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	// device_t implementation
	virtual void device_start() override ATTR_COLD;

	// device_sound_interface implementation
	virtual void sound_stream_update(sound_stream &stream) override;

private:
	static constexpr uint32_t SAMPLE_RATE = 48'000;

	double m_b[2];
	double m_a;
	double m_last_in;
	double m_last_out;
};

} // anonymous namespace


DEFINE_DEVICE_TYPE_PRIVATE(ICATEL_READER, icatel_reader_device, icatel_reader_device, "icatel_reader", "Icatel TPCI inductive card reader")
DEFINE_DEVICE_TYPE_PRIVATE(ICATEL_SIDETONE, icatel_sidetone_device, icatel_sidetone_device, "icatel_sidetone", "Icatel TPCI sidetone")


namespace {

icatel_reader_device::icatel_reader_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ICATEL_READER, tag, owner, clock),
	device_memcard_image_interface(mconfig, *this),
	m_side(*this, "SIDE"),
	m_card_out(*this, "CARD"),
	m_card(*this, "card"),
	m_cells{},
	m_select(0)
{
}

ioport_constructor icatel_reader_device::device_input_ports() const
{
	return INPUT_PORTS_NAME(icatel_reader);
}

void icatel_reader_device::device_start()
{
	m_burn_timer = timer_alloc(FUNC(icatel_reader_device::burn), this);

	save_item(NAME(m_cells));
	save_item(NAME(m_select));
}


void icatel_reader_device::device_reset()
{
	update_card();
}


//-------------------------------------------------
//  card image
//-------------------------------------------------

// for the layout: no card, in, pulled out
void icatel_reader_device::update_card()
{
	// inputs cannot be read yet when a card is loaded at startup, the reset follows
	if (machine().phase() < machine_phase::RESET)
		return;

	m_card = !exists() ? 0 : BIT(m_card_out->read(), 0) ? 2 : 1;
}

INPUT_CHANGED_MEMBER(icatel_reader_device::card_changed)
{
	m_burn_timer->adjust(attotime::never);
	update_card();
}

std::pair<std::error_condition, std::string> icatel_reader_device::call_load()
{
	if (length() != ROWS)
		return std::make_pair(image_error::INVALIDLENGTH, "Incorrect card size (must be 13 bytes)");
	if (fread(m_cells, ROWS) != ROWS)
		return std::make_pair(std::errc::io_error, std::string());
	update_card();
	return std::make_pair(std::error_condition(), std::string());
}

std::pair<std::error_condition, std::string> icatel_reader_device::call_create(int format_type, util::option_resolution *format_options)
{
	// a new card with the marks in the corners of one end
	std::fill(std::begin(m_cells), std::end(m_cells), 0xff);
	m_cells[0] = 0x7e;
	if (fwrite(m_cells, ROWS) != ROWS)
		return std::make_pair(std::errc::io_error, std::string());
	update_card();
	return std::make_pair(std::error_condition(), std::string());
}

void icatel_reader_device::call_unload()
{
	std::fill(std::begin(m_cells), std::end(m_cells), 0);
	m_card = 0;
}


//-------------------------------------------------
//  cells
//-------------------------------------------------

uint8_t *icatel_reader_device::selected_cell()
{
	const uint8_t row = m_select & SELECT_ROW;
	if (!(m_select & SELECT_ON) || (row < 1) || (row > ROWS) || !exists() || BIT(m_card_out->read(), 0))
		return nullptr;

	return &m_cells[BIT(m_side->read(), 0) ? (ROWS - row) : (row - 1)];
}

uint8_t icatel_reader_device::selected_mask() const
{
	return 1 << BIT(m_select, 4, 3);
}

void icatel_reader_device::select_w(uint8_t data)
{
	if (data != m_select)
	{
		m_select = data;
		m_burn_timer->adjust(selected_cell() ? attotime::from_usec(BURN_US) : attotime::never);
	}
}

int icatel_reader_device::sense_r()
{
	const uint8_t *const cell = selected_cell();
	return (cell && (*cell & selected_mask())) ? 1 : 0;
}

TIMER_CALLBACK_MEMBER(icatel_reader_device::burn)
{
	uint8_t *const cell = selected_cell();
	if (cell && (*cell & selected_mask()))
	{
		*cell &= ~selected_mask();
		if (!is_readonly())
		{
			fseek(0, SEEK_SET);
			fwrite(m_cells, ROWS);
		}
	}
}


icatel_sidetone_device::icatel_sidetone_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, ICATEL_SIDETONE, tag, owner, clock),
	device_sound_interface(mconfig, *this),
	m_last_in(0.0),
	m_last_out(0.0)
{
}

void icatel_sidetone_device::device_start()
{
	// 1 - Zbal / (Zbal + R8) * (Zline + R1) / Zline, as (n0 + n1 s) / (d0 + d1 s), bilinear transform
	constexpr double TAU = ZBAL_PARALLEL * ZBAL_C;
	constexpr double RATIO = (LINE + R1) / LINE;
	constexpr double Z0 = ZBAL_SERIES + ZBAL_PARALLEL;
	constexpr double Z1 = ZBAL_SERIES * TAU;
	constexpr double D0 = Z0 + R8;
	constexpr double D1 = Z1 + R8 * TAU;
	constexpr double N0 = D0 - RATIO * Z0;
	constexpr double N1 = D1 - RATIO * Z1;
	constexpr double K = 2.0 * SAMPLE_RATE;
	m_b[0] = (N0 + N1 * K) / (D0 + D1 * K);
	m_b[1] = (N0 - N1 * K) / (D0 + D1 * K);
	m_a = (D0 - D1 * K) / (D0 + D1 * K);

	stream_alloc(1, 1, SAMPLE_RATE);

	save_item(NAME(m_last_in));
	save_item(NAME(m_last_out));
}

void icatel_sidetone_device::sound_stream_update(sound_stream &stream)
{
	for (int i = 0; i < stream.samples(); i++)
	{
		const double in = stream.get(0, i);
		m_last_out = m_b[0] * in + m_b[1] * m_last_in - m_a * m_last_out;
		m_last_in = in;
		stream.put(0, i, m_last_out);
	}
}


// TEA1064A data sheet: DTMF input to the line 26 dB and to the earpiece -18 dB,
// line to the earpiece -32 dB in the anti-sidetone network and 31 dB
constexpr float CONFIDENCE_GAIN = 0.0071F; // -43 dB

// The volume circuit is not drawn. Anatel Ato 936/2018, 6.1.4.1 asks for steps of 5 dB,
// and the level a call starts with is the one without amplification.
constexpr double VOLUME_STEP_DB = 5.0;

// The ringer has not been identified. Hypothesis, not verified: a tone ringer IC. The tones
// are the typical ones of the KA2410 data sheet, a common one. The level is a stand-in.
constexpr uint32_t RINGER_LOW = 512;
constexpr uint32_t RINGER_HIGH = 640;
constexpr uint32_t RINGER_WARBLE = 10;

// Gain against line current of the TEA1064A, data sheet characteristics: typical values
// for R6 = 93.1 kohm, its choice for a 48 V exchange with a 600 ohm bridge. Maximum gain
// below 24 mA, 1.4 dB less at 35 mA, 6.1 dB less above 61 mA. Between them is interpolated.
constexpr double AGC_POINTS[][2] = { { 24.0, 0.0 }, { 35.0, -1.4 }, { 61.0, -6.1 } };
// and its direct voltage on the line, with the two diodes of the bridge in front of it
constexpr double SPEECH_VOLTAGE = 3.3;
constexpr double SPEECH_CURRENT = 0.00155;
constexpr double SPEECH_R9 = 20.0;
constexpr double BRIDGE_VOLTAGE = 1.4;

// The program gates two tones, what makes them has not been identified. The frequencies
// and levels are stand-ins.
constexpr uint32_t BEEP_FREQUENCY = 425;
constexpr uint32_t ALARM_FREQUENCY = 512;

// The display has not been identified. These are the dimensions and the optical
// data of a Hitachi LM016L, a gray 16 by 2 module with an HD44780 (Hitachi Liquid
// Crystal Display Modules, 1987, pages 15 and 177): dots of 0.56 by 0.66 mm, 0.04 mm
// apart, characters 3.55 by 5.94 mm apart, 61 by 15.8 mm in view, contrast 3 to 1.
// Units are 0.01 mm, a pixel is 0.1 mm.
constexpr int LCD_PIXEL = 10;
constexpr int LCD_WIDTH = 6100;
constexpr int LCD_HEIGHT = 1580;
constexpr int LCD_DOT_WIDTH = 56;
constexpr int LCD_DOT_HEIGHT = 66;
constexpr int LCD_DOT_X = 60;
constexpr int LCD_DOT_Y = 70;
constexpr int LCD_CHAR_X = 355;
constexpr int LCD_CHAR_Y = 594;
constexpr int LCD_MARGIN_X = (LCD_WIDTH - 15 * LCD_CHAR_X - 4 * LCD_DOT_X - LCD_DOT_WIDTH) / 2;
constexpr int LCD_MARGIN_Y = (LCD_HEIGHT - LCD_CHAR_Y - 7 * LCD_DOT_Y - LCD_DOT_HEIGHT) / 2;
constexpr uint32_t LCD_LEVELS = 256;
constexpr double LCD_CONTRAST = 3.0;

class icatel_state : public driver_device
{
public:
	icatel_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_lcdc(*this, "hd44780")
		, m_eeprom(*this, "eeprom")
		, m_rtc(*this, "rtc")
		, m_modem(*this, "modem")
		, m_line(*this, "line")
		, m_ring_beep(*this, "ringer")
		, m_ear_beep(*this, "ear_beep")
		, m_alarm(*this, "alarm")
		, m_mic_gain(*this, "mic_gain")
		, m_txa_gain(*this, "txa_gain")
		, m_ear_gain(*this, "ear_gain")
		, m_confidence_gain(*this, "confidence_gain")
		, m_beep_gain(*this, "beep_gain")
		, m_reader(*this, "reader")
		, m_keypad(*this, "COL%u", 0U)
		, m_inputs(*this, "CI15")
		, m_polarity(0)
		, m_ring(false)
		, m_warble(false)
		, m_rtc_int(0)
		, m_rxd(1)
		, m_charge(0)
	{ }

	void icatel(machine_config &config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	uint8_t i80c31_p1_r();
	uint8_t i80c31_p3_r();
	void i80c31_p1_w(uint8_t data);
	void i80c31_p3_w(uint8_t data);

	uint8_t cn8_extension_r();
	void cn8_extension_w(uint8_t data);

	void ci8_w(uint8_t data);
	void ci12_w(uint8_t data);
	double line_gain() const;
	uint8_t ci15_r();
	void ring_w(int state);
	TIMER_CALLBACK_MEMBER(ring_hold);
	TIMER_CALLBACK_MEMBER(ring_warble);
	void charge_w(uint32_t data);
	TIMER_CALLBACK_MEMBER(charge_cycle);
	void ci16_w(uint8_t data);

	void icatel_palette(palette_device &palette) const ATTR_COLD;

	HD44780_PIXEL_UPDATE(icatel_pixel_update);

	void i80c31_data(address_map &map) ATTR_COLD;
	void i80c31_prg(address_map &map) ATTR_COLD;

	required_device<i80c31_device> m_maincpu;
	required_device<hd44780_device> m_lcdc;
	required_device<i2c_24c04_device> m_eeprom;
	required_device<mc68hc68t1_device> m_rtc;
	required_device<tdk73k222al_device> m_modem;
	required_device<phoneline_device> m_line;
	required_device<beep_device> m_ring_beep;
	required_device<beep_device> m_ear_beep;
	required_device<beep_device> m_alarm;
	required_device<filter_volume_device> m_mic_gain;
	required_device<filter_volume_device> m_txa_gain;
	required_device<filter_volume_device> m_ear_gain;
	required_device<filter_volume_device> m_confidence_gain;
	required_device<filter_volume_device> m_beep_gain;
	required_device<icatel_reader_device> m_reader;
	required_ioport_array<4> m_keypad;
	required_ioport m_inputs;

	uint8_t m_ci8;
	uint8_t m_ci12;
	uint8_t m_polarity;
	bool m_ring;
	emu_timer *m_ring_timer;
	emu_timer *m_warble_timer;
	bool m_warble;
	uint8_t m_rtc_int;
	uint8_t m_rxd;
	emu_timer *m_charge_timer;
	uint8_t m_charge;
};

void icatel_state::i80c31_prg(address_map &map)
{
	map(0x0000, 0x7fff).mirror(0x8000).rom();
}

void icatel_state::i80c31_data(address_map &map)
{
	map(0x0000, 0x1fff).mirror(0x2000).ram().share("nvram");
	map(0x8000, 0x8001).mirror(0x3f1c).w(m_lcdc, FUNC(hd44780_device::write));
	map(0x8002, 0x8003).mirror(0x3f1c).r(m_lcdc, FUNC(hd44780_device::read));
	map(0x8040, 0x8040).mirror(0x3f1f).w(FUNC(icatel_state::ci12_w)); // 74LS273
	map(0x8060, 0x8060).mirror(0x3f1f).w(FUNC(icatel_state::ci8_w));
	map(0x8080, 0x8080).mirror(0x3f1f).w(FUNC(icatel_state::ci16_w)); // 74LS273, card reader
	map(0x80c0, 0x80c0).mirror(0x3f1f).r(FUNC(icatel_state::ci15_r)); // 74LS244 (tristate buffer)
	map(0xc000, 0xcfff).rw(FUNC(icatel_state::cn8_extension_r), FUNC(icatel_state::cn8_extension_w));
	map(0xe000, 0xe007).mirror(0x0ff8).rw(m_modem, FUNC(tdk73k222al_device::read), FUNC(tdk73k222al_device::write));
}

void icatel_state::machine_start()
{
	m_ring_timer = timer_alloc(FUNC(icatel_state::ring_hold), this);
	m_warble_timer = timer_alloc(FUNC(icatel_state::ring_warble), this);

	m_charge_timer = timer_alloc(FUNC(icatel_state::charge_cycle), this);

	save_item(NAME(m_charge));
	save_item(NAME(m_ci12));
	save_item(NAME(m_ci8));
	save_item(NAME(m_polarity));
	save_item(NAME(m_ring));
	save_item(NAME(m_warble));
	save_item(NAME(m_rtc_int));
	save_item(NAME(m_rxd));
}

void icatel_state::machine_reset()
{
	// the reset line clears the 74LS273 latches
	ci8_w(0);
	ci12_w(0);
	ci16_w(0);
}

uint8_t icatel_state::i80c31_p1_r()
{
	// rows of the keypad, active low
	uint8_t data = 0x7f;
	for (int i = 0; i < 4; i++)
		if (!BIT(m_ci12, i))
			data &= m_keypad[i]->read() | 0x70;

	// the EEPROM and the clock share the data line
	return data | ((m_eeprom->read_sda() && m_rtc->sdo_r()) ? 0x80 : 0x00);
}

uint8_t icatel_state::i80c31_p3_r()
{
	// RXD comes from the modem, T0 from the card reader
	return 0xee | m_rxd | (m_reader->sense_r() << 4);
}

void icatel_state::i80c31_p1_w(uint8_t data)
{
	m_eeprom->write_sda(BIT(data, 7));
	m_rtc->ce_w(BIT(data, 4));
	m_rtc->sdi_w(BIT(data, 6));
	m_rtc->sck_w(BIT(data, 5));
}

void icatel_state::i80c31_p3_w(uint8_t data)
{
	m_eeprom->write_scl(BIT(data, 3));
	m_modem->txd_w(BIT(data, 1));
}

//----------------------------------------

uint8_t icatel_state::cn8_extension_r()
{
	// TODO: expansion connector CN8, not emulated
	LOG("read: cn8_extension\n");
	return 0;
}

void icatel_state::cn8_extension_w(uint8_t data)
{
	LOG("write: cn8_extension [%02x]\n", data);
}

//----------------------------------------

double icatel_state::line_gain() const
{
	const double current = 1000.0 * (m_line->feed_voltage() - BRIDGE_VOLTAGE - SPEECH_VOLTAGE + SPEECH_CURRENT * SPEECH_R9)
			/ (m_line->feed_resistance() + SPEECH_R9);

	double gain = AGC_POINTS[0][1];
	for (uint32_t i = 1; i < std::size(AGC_POINTS); i++)
	{
		const double part = (current - AGC_POINTS[i - 1][0]) / (AGC_POINTS[i][0] - AGC_POINTS[i - 1][0]);
		gain += std::clamp(part, 0.0, 1.0) * (AGC_POINTS[i][1] - AGC_POINTS[i - 1][1]);
	}
	return pow(10.0, gain / 20.0);
}

void icatel_state::ci8_w(uint8_t data)
{
	// Bit 0 closes the line's loop, the program pulses it to dial. The other
	// bits are inferred from when the program uses them, the circuit is not drawn:
	// bit 1 is set while the modem sends, like the MUTE input of the speech circuit,
	// bit 6 is set while there is speech and cleared while dialing pulses, the
	// schematic has it on CN8.16,
	// bit 7 is cleared when a call may be spoken in.
	// bits 4 (high) and 5 (low) are the volume, stepped with the keys, 3 is the lowest.
	// TODO: bits 2 and 3
	LOG("ci8 %02x\n", data);
	m_ci8 = data;

	// TEA1064A data sheet, the pin for pin equivalent: MUTE stops the microphone
	// and the line's signal, enables the DTMF input, and lets it through to the
	// earpiece as a confidence tone
	const bool speech = BIT(data, 6);
	const bool mute = BIT(data, 1);
	const double agc = line_gain();
	m_mic_gain->set_gain((speech && !mute && !BIT(data, 7)) ? agc : 0.0);
	const double volume = pow(10.0, (3 - bitswap<2>(data, 4, 5)) * VOLUME_STEP_DB / 20.0);
	m_ear_gain->set_gain((speech && !mute) ? volume * agc : 0.0);
	m_beep_gain->set_gain(volume);
	m_txa_gain->set_gain(mute ? 1.0 : 0.0);
	m_confidence_gain->set_gain(mute ? CONFIDENCE_GAIN : 0.0);

	m_line->loop_w(BIT(data, 0));
}

//----------------------------------------

void icatel_state::ci12_w(uint8_t data)
{
	// bits 0 to 3 select the keypad's columns, active low
	// bit 4 goes to the card reader (CN7.13)
	// bit 5 is set for 500 ms when a card is left in (0x02fe), the service menu calls it ALARME CARTAO,
	// bit 7 makes six beeps of 51 ms when a card runs out (0x18fa), with the volume at its first step
	// TODO: bit 6
	m_alarm->set_state(BIT(data, 5));
	m_ear_beep->set_state(BIT(data, 7));
	m_ci12 = data;
	LOG("ci12 %02x\n", data);
}

//----------------------------------------

uint8_t icatel_state::ci15_r()
{
	// the program takes bits 6 and 7 for the two directions of the line's current,
	// which of them is the normal one makes no difference to it
	// and both high for a loop without current
	const uint8_t current = BIT(m_ci8, 0) ? (m_polarity ? 0x40 : 0x80) : 0xc0;
	// lifting the handset with bit 5 low answers a call
	return (m_inputs->read() & 0x17) | current | (m_rtc_int << 3) | (m_ring ? 0x00 : 0x20);
}

//----------------------------------------

void icatel_state::ring_w(int state)
{
	// The detector's circuit is not known. The program looks at it only when the
	// handset is lifted, so it is assumed to bridge the pause between two rings.
	m_ring_beep->set_state(state);
	if (state)
	{
		m_warble = false;
		m_ring_beep->set_clock(RINGER_LOW);
	}
	const attotime half = attotime::from_hz(RINGER_WARBLE * 2);
	m_warble_timer->adjust(state ? half : attotime::never, 0, half);
	m_ring_timer->adjust(state ? attotime::never : attotime::from_seconds(5));
	if (state)
		m_ring = true;
}

TIMER_CALLBACK_MEMBER(icatel_state::ring_warble)
{
	m_warble = !m_warble;
	m_ring_beep->set_clock(m_warble ? RINGER_HIGH : RINGER_LOW);
}

TIMER_CALLBACK_MEMBER(icatel_state::ring_hold)
{
	m_ring = false;
}

//----------------------------------------

// The detector is not drawn. The program counts 445 to 499 cycles on T1 in 39 ms for a
// 12 kHz pulse, so T1 gets the cycles.
void icatel_state::charge_w(uint32_t data)
{
	m_charge = 0;
	m_maincpu->set_input_line(MCS51_T1_LINE, CLEAR_LINE);
	const attotime half = data ? attotime::from_hz(2 * data) : attotime::never;
	m_charge_timer->adjust(half, 0, half);
}

TIMER_CALLBACK_MEMBER(icatel_state::charge_cycle)
{
	// the line reaches the detector through the closed loop
	m_charge ^= 1;
	m_maincpu->set_input_line(MCS51_T1_LINE, (m_charge && BIT(m_ci8, 0)) ? ASSERT_LINE : CLEAR_LINE);
}

//----------------------------------------

void icatel_state::ci16_w(uint8_t data)
{
	m_reader->select_w(data);
}

static INPUT_PORTS_START( icatel )
	PORT_START("COL0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_1) PORT_CHAR('1')
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_4) PORT_CHAR('4')
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_7) PORT_CHAR('7')
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_MINUS) PORT_CHAR('*')

	PORT_START("COL1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_2) PORT_CHAR('2')
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_5) PORT_CHAR('5')
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_8) PORT_CHAR('8')
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_0) PORT_CHAR('0')

	PORT_START("COL2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_3) PORT_CHAR('3')
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_6) PORT_CHAR('6')
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_9) PORT_CHAR('9')
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_EQUALS) PORT_CHAR('#')

	// the program steps the volume with these (0x1a2f), the arrows are on photos of the related TP-5000 C
	PORT_START("COL3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_A) PORT_NAME("Volume Up")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_CODE(KEYCODE_B) PORT_NAME("Volume Down")
	PORT_BIT(0x0c, IP_ACTIVE_LOW, IPT_UNUSED)

	// the program's own messages name bits 1 and 4
	PORT_START("CI15")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_H) PORT_NAME("Handset off hook") PORT_TOGGLE
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_D) PORT_NAME("Door open") PORT_TOGGLE
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_SERVICE) PORT_TOGGLE // CN7.10
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_CUSTOM) // clock interrupt, see ci15_r
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_OTHER) PORT_CODE(KEYCODE_C) PORT_NAME("Handset cord broken") PORT_TOGGLE
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_CUSTOM) // ring, see ci15_r
	PORT_BIT(0xc0, IP_ACTIVE_HIGH, IPT_CUSTOM) // line current, see ci15_r
INPUT_PORTS_END

//----------------------------------------

void icatel_state::icatel_palette(palette_device &palette) const
{
	// the glass as on photos of the related TP-5000 C, the contrast is in brightness
	static constexpr uint8_t GLASS[3] = { 169, 168, 159 };
	for (uint32_t level = 0; level < LCD_LEVELS; level++)
	{
		const double brightness = 1.0 - (1.0 - 1.0 / LCD_CONTRAST) * level / (LCD_LEVELS - 1);
		uint8_t color[3];
		for (uint32_t i = 0; i < 3; i++)
			color[i] = uint8_t(lround(GLASS[i] * pow(brightness, 1.0 / 2.2)));
		palette.set_pen_color(level, rgb_t(color[0], color[1], color[2]));
	}
}

static const gfx_layout prot_charlayout =
{
	5, 8,                   /* 5 x 8 characters */
	256,                    /* 256 characters */
	1,                      /* 1 bits per pixel */
	{ 0 },                  /* no bitplanes */
	{ 3, 4, 5, 6, 7},
	{ 0, 8, 2*8, 3*8, 4*8, 5*8, 6*8, 7*8},
	8*8                     /* 8 bytes */
};

static GFXDECODE_START( gfx_icatel )
	GFXDECODE_ENTRY( "hd44780:cgrom", 0x0000, prot_charlayout, 0, 1 )
GFXDECODE_END

HD44780_PIXEL_UPDATE(icatel_state::icatel_pixel_update)
{
	if (!state || (line >= 2) || (pos >= 16) || (y >= 8))
		return;

	// shade each pixel by the part of it that the dot covers
	const int left = LCD_MARGIN_X + pos * LCD_CHAR_X + x * LCD_DOT_X;
	const int top = LCD_MARGIN_Y + line * LCD_CHAR_Y + y * LCD_DOT_Y;
	const int right = left + LCD_DOT_WIDTH;
	const int bottom = top + LCD_DOT_HEIGHT;
	for (int py = top / LCD_PIXEL; py * LCD_PIXEL < bottom; py++)
	{
		const int height = std::min(bottom, (py + 1) * LCD_PIXEL) - std::max(top, py * LCD_PIXEL);
		uint16_t *const row = &bitmap.pix(py);
		for (int px = left / LCD_PIXEL; px * LCD_PIXEL < right; px++)
		{
			const int width = std::min(right, (px + 1) * LCD_PIXEL) - std::max(left, px * LCD_PIXEL);
			const double coverage = double(width * height) / (LCD_PIXEL * LCD_PIXEL);
			row[px] += uint16_t(lround(coverage * (LCD_LEVELS - 1)));
		}
	}
}

void icatel_state::icatel(machine_config &config)
{
	/* basic machine hardware */
	I80C31(config, m_maincpu, 2'097'152); // TODO: what clocks it is not known
	m_maincpu->set_addrmap(AS_PROGRAM, &icatel_state::i80c31_prg);
	m_maincpu->set_addrmap(AS_DATA, &icatel_state::i80c31_data);
	m_maincpu->port_in_cb<1>().set(FUNC(icatel_state::i80c31_p1_r));
	m_maincpu->port_out_cb<1>().set(FUNC(icatel_state::i80c31_p1_w));
	m_maincpu->port_in_cb<3>().set(FUNC(icatel_state::i80c31_p3_r));
	m_maincpu->port_out_cb<3>().set(FUNC(icatel_state::i80c31_p3_w));

	// speech circuit (TEA1063 in the schematic)
	MICROPHONE(config, "mic").front_center().add_route(0, "send", 1.0);
	PHONE_SEND(config, "send").add_route(0, m_mic_gain, 1.0);
	FILTER_VOLUME(config, m_mic_gain).add_route(0, m_line, 1.0, 0).add_route(0, "sidetone", 1.0);
	ICATEL_SIDETONE(config, "sidetone").add_route(0, m_ear_gain, 1.0);
	FILTER_VOLUME(config, m_txa_gain).add_route(0, m_line, 1.0, 0);
	FILTER_VOLUME(config, m_ear_gain).add_route(0, "receive", 1.0);
	FILTER_VOLUME(config, m_confidence_gain).add_route(0, "receive", 1.0);
	PHONE_RECEIVE(config, "receive").add_route(0, "earpiece", 0.5); // leaves room for the volume
	FILTER_VOLUME(config, m_beep_gain).add_route(0, "receive", 1.0);
	SPEAKER(config, "earpiece").front_center();
	SPEAKER(config, "bell").front_center();

	BEEP(config, m_ring_beep, RINGER_LOW).add_route(ALL_OUTPUTS, "bell", 0.05);
	BEEP(config, m_ear_beep, BEEP_FREQUENCY).add_route(ALL_OUTPUTS, m_beep_gain, 0.1);
	BEEP(config, m_alarm, ALARM_FREQUENCY).add_route(ALL_OUTPUTS, "bell", 0.05);

	TDK73K222AL(config, m_modem, 11.0592_MHz_XTAL);
	m_modem->rxd_callback().set([this] (int state) { m_rxd = state; });
	m_modem->int_callback().set_inputline(m_maincpu, MCS51_INT0_LINE).invert();
	m_modem->add_route(ALL_OUTPUTS, m_txa_gain, 1.0);
	m_modem->add_route(ALL_OUTPUTS, m_confidence_gain, 1.0);

	ICATEL_READER(config, m_reader);

	PHONELINE(config, m_line, phoneline_devices, "exchange");
	m_line->add_route(1, m_ear_gain, 1.0);
	m_line->add_route(1, m_modem, 1.0);
	m_line->ring_callback().set(FUNC(icatel_state::ring_w));
	m_line->charge_callback().set(FUNC(icatel_state::charge_w));
	m_line->polarity_callback().set([this] (int state) { m_polarity = state; });

	I2C_24C04(config, m_eeprom); // X24C04, A1 and A2 low
	MC68HC68T1(config, m_rtc, 32.768_kHz_XTAL); // not drawn in the schematic, inferred from the program
	m_rtc->int_wr_callback().set([this] (int state) { m_rtc_int = state; });
	NVRAM(config, "nvram", nvram_device::DEFAULT_ALL_0);

	/* video hardware */
	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(50);
	screen.set_vblank_time(ATTOSECONDS_IN_USEC(2500)); /* not accurate */
	screen.set_screen_update(m_lcdc, FUNC(hd44780_device::screen_update));
	screen.set_size(LCD_WIDTH / LCD_PIXEL, LCD_HEIGHT / LCD_PIXEL);
	screen.set_visarea_full();
	screen.set_physical_aspect(610, 158);
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(icatel_state::icatel_palette), LCD_LEVELS);
	GFXDECODE(config, "gfxdecode", "palette", gfx_icatel);

	HD44780(config, m_lcdc, 270'000); // TODO: clock not measured, datasheet typical clock used
	m_lcdc->set_lcd_size(2, 16);
	m_lcdc->set_pixel_update_cb(FUNC(icatel_state::icatel_pixel_update));

	config.set_default_layout(layout_icatel);
}

ROM_START( icatel )
	ROM_REGION( 0x8000, "maincpu", 0 )
	ROM_LOAD( "icatel_tpci_em._4_v16.05.ci14",  0x00000, 0x8000, CRC(d310586e) SHA1(21736ad5a06cf9695f8cc5ff2dc2d19b101504f5) )
ROM_END

} // anonymous namespace


//    YEAR  NAME    PARENT  COMPAT  MACHINE  INPUT  CLASS         INIT         COMPANY   FULLNAME                            FLAGS
SYST( 1995, icatel, 0,      0,      icatel,  icatel, icatel_state, empty_init, "Icatel", "TPCI (Brazilian public payphone)", MACHINE_IMPERFECT_GRAPHICS | MACHINE_IMPERFECT_SOUND)
/*The hardware was clearly manufactured in 1995. There's no evidence of the actual date of the firmware.*/
