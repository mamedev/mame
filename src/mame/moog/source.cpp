// license:BSD-3-Clause
// copyright-holders:m1macrophage

/*
The Moog Source is a CPU-controlled analog monosynth. It lacks knobs and
sliders. Sound parameters are modified by pressing a button for a specific
parameter and using the encoder wheel to modify it.

The architecture of this synthesizer is typical of digitally-controlled analog
synthesizers. The firmware is responsible for:
* Scanning and reacting to membrane button presses. This is a typical key
  matrix setup (see buttons_latch_w(), buttons_a_r(), buttons_b_r()).
* Detecting which key is pressed on the keyboard (see keyboard_r()).
* Setting Control Voltages (aka CVs). Detailed info in cv_w().
* Configuring audio and modulation routing through 4016 switches. See
  output_latch_a_w(), output_latch_b_w().
* Controlling the Loudness and Filter envelope generators (EGs). Starts the
  Attack phase when a key is pressed, detects when an EG peaks and transitions
  it to the Decay phase, and transitions EGs to the Release phase when a key is
  released.
* Controlling the LED displays and cassette I/O.

The 16 sound programs are stored in battery-backed NVRAM, and can also be stored
to (and loaded from) a cassette.

This driver is based on the Source's schematics. Most of the circuitry
relevant to this driver is on Board 3 (digital board). Component designations in
comments refer to Board 3, unless otherwise noted.

This driver attempts to accurately emulate the digital and digital-analog
interface of the synthesizer, including all analog behavior that is relevant to
the firmware. The analog audio circuit is not emulated. The driver includes an
interactive layout, and is intended as an educational tool.
*/

#include "emu.h"

#include "cpu/z80/z80.h"
#include "machine/7474.h"
#include "machine/nvram.h"
#include "machine/quadmouse.h"
#include "machine/rescap.h"
#include "machine/timer.h"
#include "sound/va_eg.h"
#include "sound/va_ops.h"
#include "corefloat.h"

#include "moog_source.lh"

#define LOG_CV                  (1U << 1)
#define LOG_BUTTONS             (1U << 2)
#define LOG_ENCODER             (1U << 3)
#define LOG_KEYBOARD            (1U << 4)
#define LOG_CV_KEYBOARD_APPROX  (1U << 5)
#define LOG_LFO                 (1U << 6)
#define LOG_LFO_TIMER           (1U << 7)
#define LOG_CONTOUR             (1U << 8)
#define LOG_DAC                 (1U << 9)

#define VERBOSE (LOG_GENERAL | LOG_CV)
//#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"

namespace {

constexpr const char MAINCPU_TAG[] = "z80";
constexpr const char NVRAM_TAG[] = "nvram";

constexpr double VPLUS = 15.0;
constexpr double VMINUS = -15.0;

// Maps the port's current value to the specified range.
// It is OK for `new_end` to be smaller than `new_start`.
double map_port_range(ioport_port *port, double new_start, double new_end)
{
	return fmaprange<double>(
		port->read(), port->field(1)->minval(), port->field(1)->maxval(), new_start, new_end);
}

// Returns the bottom and top (or left and right) resistance of a potentiometer.
std::pair<double, double> pot_r(ioport_port *port, double r_max)
{
	const double bottom = map_port_range(port, 0.0, r_max);
	return std::make_pair(bottom, r_max - bottom);
}


class moogsource_audio_device : public device_t
{
public:
	enum contour_index
	{
		CONTOUR_FILTER = 0,
		CONTOUR_LOUDNESS
	};

	moogsource_audio_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0) ATTR_COLD;

	int loud_cntr_state() { return m_contour_comp[CONTOUR_LOUDNESS]->state(); }
	int flt_cntr_state() { return m_contour_comp[CONTOUR_FILTER]->state(); }
	int lfo_state() const { return m_lfo_state; }

	void loud_cntr_rate_cv_w(double cv);
	void loud_cntr_level_cv_w(double cv);
	void flt_cntr_rate_cv_w(double cv);
	void flt_cntr_level_cv_w(double cv);
	void lfo_rate_cv_w(double cv);

	DECLARE_INPUT_CHANGED_MEMBER(contour_trimmer_changed)  { update_contour(param); }
	DECLARE_INPUT_CHANGED_MEMBER(lfo_trimmer_changed) { update_lfo(); }

protected:
	void device_add_mconfig(machine_config &config) override ATTR_COLD;
	void device_start() override ATTR_COLD;
	void device_reset() override ATTR_COLD;

private:
	static double rate_cv_to_cc(double rate_cv, ioport_port *range_trimmer, double r_cv);

	void update_contour(int which);
	void update_lfo();
	TIMER_DEVICE_CALLBACK_MEMBER(lfo_timer_tick);

	required_device_array<va_ota_eg_device, 2> m_contour;
	required_device_array<va_comparator_device, 2> m_contour_comp;
	required_ioport_array<2> m_contour_range;

	required_device<timer_device> m_lfo_timer;
	required_ioport m_lfo_range;
	output_finder<> m_lfo_rate_led;

	// control voltages
	std::array<double, 2> m_contour_level_cv;
	std::array<double, 2> m_contour_rate_cv;
	double m_lfo_rate_cv;

	bool m_lfo_state;  // Square output of the LFO. -14V (false) to 14V (true).

	// Used for logging. Not needed in save state.
	std::array<attotime, 2> m_contour_event_time;
};

}  // anonymous namespace

DEFINE_DEVICE_TYPE(MOOGSOURCE_AUDIO, moogsource_audio_device, "moogsource_audio", "Moog Source audio stack")

moogsource_audio_device::moogsource_audio_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, MOOGSOURCE_AUDIO, tag, owner, clock)
	, m_contour(*this, "contour_%d", 0)
	, m_contour_comp(*this, "contour_comp_%d", 0)
	, m_contour_range(*this, ":trimmer_contour_range_%d", 0)
	, m_lfo_timer(*this, "lfo_timer")
	, m_lfo_range(*this, ":trimmer_lfo_range")
	, m_lfo_rate_led(*this, "mod_rate_led")
	, m_contour_level_cv({0.0, 0.0})
	, m_contour_rate_cv({0.0, 0.0})
	, m_lfo_rate_cv(0.0)
	, m_lfo_state(false)
	, m_contour_event_time({attotime::zero, attotime::zero})
{
}

void moogsource_audio_device::device_add_mconfig(machine_config &config)
{
	constexpr va_comparator_device::comp_oc_hyst_config comp_config =
	{
		.v_minus    = 0,
		.v_pullup   = 5,
		.r_pullup   = RES_K(10),   // filter: R193, loudness: R190
		.v_thresh   = 10,
		.r_thresh   = RES_K(10),   // filter: R191, loudness: R189
		.r_feedback = RES_M(4.7),  // filter: R192, loudness, R188
	};

	for (int i = 0; i < m_contour.size(); ++i)  // All components on board 2.
	{
		// Filter: U44, C57, loudness: U42, C56.
		VA_OTA_EG(config, m_contour[i], va_ota_eg_device::ota_type::CA3080, CAP_U(0.047))
			// Filter: R196, R197, loudness: R183, R184, all 1%
			.configure_plus_divider(RES_K(18.2), RES_R(100))
			// Filter: R195, R194, loudness: R187, R182, all 1%
			.configure_minus_divider(RES_K(20), RES_R(100))
			.add_route(0, m_contour_comp[i], 1.0);

		// Threshold is ~9.984V, with a +-0.005V hysteresis.
		VA_COMPARATOR(config, m_contour_comp[i]).configure(comp_config);
	}

	TIMER(config, m_lfo_timer).configure_generic(FUNC(moogsource_audio_device::lfo_timer_tick));
}

void moogsource_audio_device::device_start()
{
	save_item(NAME(m_contour_level_cv));
	save_item(NAME(m_contour_rate_cv));
	save_item(NAME(m_lfo_rate_cv));
	save_item(NAME(m_lfo_state));
}

void moogsource_audio_device::device_reset()
{
	update_contour(CONTOUR_LOUDNESS);
	update_contour(CONTOUR_FILTER);
	update_lfo();
}

void moogsource_audio_device::loud_cntr_rate_cv_w(double cv)
{
	m_contour_rate_cv[CONTOUR_LOUDNESS] = cv;
	update_contour(CONTOUR_LOUDNESS);
}

void moogsource_audio_device::loud_cntr_level_cv_w(double cv)
{
	m_contour_level_cv[CONTOUR_LOUDNESS] = cv;
	update_contour(CONTOUR_LOUDNESS);
}

void moogsource_audio_device::flt_cntr_rate_cv_w(double cv)
{
	m_contour_rate_cv[CONTOUR_FILTER] = cv;
	update_contour(CONTOUR_FILTER);
}

void moogsource_audio_device::flt_cntr_level_cv_w(double cv)
{
	m_contour_level_cv[CONTOUR_FILTER] = cv;
	update_contour(CONTOUR_FILTER);
}

void moogsource_audio_device::lfo_rate_cv_w(double cv)
{
	m_lfo_rate_cv = cv;
	update_lfo();
}

// Voltage-to-exponential-current converter for the contour generators, glide
// generator and LFO. Converts the CV to the control current (Iabc) fed to the
// corresponding OTAs.
double moogsource_audio_device::rate_cv_to_cc(double rate_cv, ioport_port *range_trimmer, double r_cv)
{
	// Other than a single resistor (r_cv), the circuit and resistor values are
	// identical for the 4 circuits. The component designations below refer to
	// the filter contour generator on board 2.

	//          CV                 Q35                        Q36
	//          |      +15V --- |--NPN->|---+      GND --- |->PNP--| --- OTA Iabc
	//          |                   |       |                  |
	//  (r_cv) R199 -----+------+---+       +------------------+
	//          |        |      |           |
	//         R200     R202   R203        R204
	//          |        |      |           |
	// GND --- R201 --- -15V   GND        -15V
	//        (range)

	// The service manual suggests changes to the component values of the LFO
	// circuit, which lowers its max frequency. These are not implemented for now.

	// Compute Thevenin equivalents at the wiper of the "range" trimmer, looking
	// towards said potentiometer.
	const auto [r_range_left, r_range_right] = pot_r(range_trimmer, RES_K(100));  // R201
	const double v_range = VMINUS * RES_VOLTAGE_DIVIDER(r_range_right, r_range_left);
	const double r_range = RES_2_PARALLEL(r_range_right, r_range_left);

	// Compute voltage at the base of Q35 (2N3904), if there was no current
	// flowing through the base.
	constexpr double G202 = 1.0 / RES_M(1.0);  // R202
	constexpr double G203 = 1.0 / RES_K(1);  // R203 (1%)
	const double gcv = 1.0 / r_cv;  // R199 (1%)
	const double g200 = 1.0 / (r_range + RES_K(470));  // R200
	const double vin = (gcv * rate_cv + g200 * v_range + G202 * VMINUS) / (gcv + g200 + G202 + G203);

	// Compute approximate voltage at the emitter of Q35, correcting the "no
	// base current" assumption above. The constants below were obtained from a
	// simulation at rate_CV = 5V. They only change minimally across the CV
	// range (0-10V).
	constexpr double V_IN_DROP = 1.397E-3;  // Voltage drop due to base current.
	constexpr double VBE1 = 604.865E-3;  // Base-emitter voltage drop.
	const double ve1 = vin - V_IN_DROP - VBE1;

	// Compute approximate current at the collector of Q36 (2N3906).
	//
	// This part of the circuit (the exponential converter) is very sensitive to
	// the transistor's parameters (e.g. Is). Netlist and falstad simulations
	// (using the default SPICE model for the 2N3906) cannot be calibrated to
	// produce the rates in the service manual. The approximation below uses a
	// typical Is value, which also seems closer to what can be inferred from
	// datasheets. This calculation won't be "exact", but it allows proper
	// calibration and it matches the LFO frequency in the service manual (
	// advertised: 0.25 - 325 Hz, achieved: 0.18 - 372 Hz).
	constexpr double VT = 25.7E-3;
	constexpr double IS = 1E-14;
	return IS * exp(-ve1 / VT);  // Vb2 = Ve1. Veb2 = 0 - Vb2 = -Ve1.
}

void moogsource_audio_device::update_contour(int which)
{
	// Each of the voltage-controlled envelope generators (called "contours" on
	// the schematic) are based on a CA3080 OTA configured as a current-controlled
	// resistor. This configuration is explained in the first 10 minutes of
	// https://www.youtube.com/watch?v=pTHHzFsa4Ss

	// The OTA (dis)charges a capacitor to the level set by the firmware.
	// Charge rate is controlled by the Iabc current into the OTA, which is
	// also controlled by the firmware (see cv_w()).

	constexpr double R_CV = RES_K(43.2);  // Filter: R199 (1%), Loudness: R177 (1%).
	const double rate_cv = m_contour_rate_cv[which];
	const double rate_cc = rate_cv_to_cc(rate_cv, m_contour_range[which], R_CV);
	m_contour[which]->set_iabc(rate_cc);

	const double level_cv = m_contour_level_cv[which];
	m_contour[which]->set_target_v(level_cv);

	if (VERBOSE & LOG_CONTOUR)
	{
		// Measuring time between contour state changes. Needed for calibrating
		// the contour generator trimmers: Attack should last 8 seconds when set
		// to max.
		const attotime now = machine().time();
		const double interval = (now - m_contour_event_time[which]).as_double();
		m_contour_event_time[which] = now;
		LOGMASKED(LOG_CONTOUR, "%s EG update - Level CV: %f, Rate CV: %f, CC: %e, Interval: %f sec.\n",
				  (which ? "Loudness" : "Filter"), level_cv, rate_cv, rate_cc, interval);
	}
}

void moogsource_audio_device::update_lfo()
{
	// The LFO ("MOD OSC" in the schematic) is a triangle core oscillator based
	// on a CA3080 OTA (U49). The OTA's Iabc is determined by a voltage-to-exponential-current
	// converter, whose voltage is set by the firmware.
	// The OTA is configured to (dis)charges the capacitor (C58) with a constant
	// current, resulting in a triangle wave (-/+ ~1.5V). The oscillator also
	// produces a square wave (-/+ ~14V) as part of its operation.

	// All components on board 2.
	constexpr double R219 = RES_K(100);
	constexpr double R220 = RES_K(12);
	constexpr double C58 = CAP_U(0.33);

	// Approximate max magnitude of opamp output, according to schematic (supply voltage is 15V).
	constexpr double V_PEAK_SQUARE = 14.0;
	constexpr double V_PEAK_TRIANGLE = V_PEAK_SQUARE * RES_VOLTAGE_DIVIDER(R219, R220);  // ~1.5V

	// The differential input at the OTA will be +/- V_PEAK_TRIANGLE. This is well
	// beyond the "linear" range (-/+ ~10-20mV), so the output current will be
	// saturated to (almost) +/- Iabc.
	const double i_out = rate_cv_to_cc(m_lfo_rate_cv, m_lfo_range, RES_K(49.9));  // R221 (1%)

	// Time it takes to charge the capacitor from -V_PEAK_TRIANGLE to +V_PEAK_TRIANGLE
	// with a constant current. This is the half-period of the LFO, which is the
	// timeout needed for the timer.
	const double t_half = 2.0 * V_PEAK_TRIANGLE * C58 / i_out;

	// Continue from the current position in the cycle.
	const double t_remaining = t_half * m_lfo_timer->remaining().as_double() / m_lfo_timer->period().as_double();

	if (i_out > 0)
		m_lfo_timer->adjust(attotime::from_double(t_remaining), 0, attotime::from_double(t_half));
	else
		m_lfo_timer->reset();

	LOGMASKED(LOG_LFO, "LFO frequency updated - CV: %f, Icharge: %e, t_remaining: %f, t_half: %f, f: %f\n",
			  m_lfo_rate_cv, i_out, t_remaining, t_half, 1.0F / (2.0F * t_half));
}

TIMER_DEVICE_CALLBACK_MEMBER(moogsource_audio_device::lfo_timer_tick)
{
	m_lfo_state = !m_lfo_state;
	m_lfo_rate_led = !m_lfo_state;  // LED (LED 3, board 5) is active low.
	LOGMASKED(LOG_LFO_TIMER, "LFO Timer ticked: %d\n", m_lfo_state);
}


namespace {

constexpr const char AUDIO_TAG[] = "moogsource_audio";

class source_state : public driver_device
{
public:
	static constexpr feature_type unemulated_features() { return feature::TAPE; }

	source_state(const machine_config &mconfig, device_type type, const char *tag) ATTR_COLD;

	void source(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(key_state_changed);
	DECLARE_INPUT_CHANGED_MEMBER(octave_button_pressed);
	DECLARE_INPUT_CHANGED_MEMBER(dac_trimmer_changed) { update_dac_calibration(); }

protected:
	void machine_start() override ATTR_COLD;
	void machine_reset() override ATTR_COLD;

private:
	// All MUXes are CD4051B.
	// Component designations refer to board 2 (synthesizer board).
	// The enum names match the CV labels in the schematic.
	enum cv_index
	{
		// U2
		CV_CUTOFF_COARSE = 0,  // "C.O. (COARSE)" in the schematic.
		CV_AUTO_TUNE_2,
		CV_INT_COARSE,
		CV_CUTOFF_FINE,  // "C.O. (FINE)" in the schematic.
		CV_PW_1,
		CV_PW_2,
		CV_INT_FINE,
		CV_OCT_2,

		// U4
		CV_FLT_CNTR_LEVEL,
		CV_OCT_1,
		CV_GLIDE,
		CV_LOUD_CNTR_LEVEL,
		CV_OSC_2,
		CV_NOISE,
		CV_UNUSED,  // Sampled in (C22, U10A), but not used.
		CV_OSC_1,

		// U5
		CV_EMPH,  // Emphasis (aka resonance).
		CV_NOT_CONNECTED,  // U5, Y1 (pin 14) is not connected.
		CV_AMT,  // Filter contour amount.
		CV_RATE,  // Modulation (LFO) rate.
		CV_KYBD_APPROX,
		CV_KYBD_CV,
		CV_FLT_CNTR_RATE,
		CV_LOUD_CNTR_RATE,

		CV_COUNT
	};

	static double rate_cv_to_cc(double rate_cv, ioport_port *range_trimmer, double r_cv);

	void update_octave_leds();

	void enc_ph2_changed(int state);
	void enc_ph1_changed(int state);

	void edit_latch_w(u8 data);
	void output_latch_a_w(u8 data);
	void output_latch_b_w(u8 data);
	void buttons_latch_w(u8 data);
	void program_latch_w(u8 data);
	void cassette_w(u8 data);

	void cv_w(offs_t offset, u8 data);

	u8 keyboard_r();
	u8 buttons_r(const required_ioport_array<6> &button_io, const char *name) const;
	u8 buttons_a_r();
	u8 buttons_b_r();
	u8 encoder_r();

	double dac_vout(u8 data) const;
	void update_dac_calibration();

	void memory_map(address_map &map) ATTR_COLD;
	void io_map(address_map &map) ATTR_COLD;

	required_device<z80_device> m_maincpu;
	required_device<moogsource_audio_device> m_audio;

	required_device<quadencoder_device> m_encoder;  // Board 6
	required_device<ttl7474_device> m_enc_ff_top;  // Board 3 U20A (CD4013B)
	required_device<ttl7474_device> m_enc_ff_bottom;  // Board 3 U20B (CD4013B)
	required_device<ttl7474_device> m_enc_ff_irq;  // Board 3 U15A (74LS74)

	required_ioport m_10v_adj;
	required_ioport m_dac_zero;
	required_ioport m_dac_full_scale;

	required_ioport m_octave_io;
	required_ioport_array<6> m_button_a_io;
	required_ioport_array<6> m_button_b_io;
	required_ioport_array<4> m_keyboard_io;
	required_ioport m_trigger_io;

	output_finder<2> m_octave_led;
	output_finder<2> m_program_display;
	output_finder<2> m_edit_display;
	output_finder<> m_edit_led;
	output_finder<> m_kb_track;
	output_finder<2> m_osc_waveform;
	output_finder<> m_sync;
	output_finder<> m_lfo_to_filter;
	output_finder<> m_lfo_to_osc;
	output_finder<> m_lfo_shape;
	output_finder<> m_trigger_out;

	// DAC calibration.
	double m_dac_i_refp;
	double m_dac_i_bias;

	bool m_octave_hi;
	u8 m_button_row_latch;
	double m_kbd_v;  // Voltage produced by the keyboard circuit.
	std::array<double, CV_COUNT> m_cv;

	static inline constexpr u8 PATTERNS_7447[16] =
	{
		0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7c, 0x07,
		0x7f, 0x67, 0x58, 0x4c, 0x62, 0x69, 0x78, 0x00,
	};
};

source_state::source_state(const machine_config &mconfig, device_type type, const char *tag)
	: driver_device(mconfig, type, tag)
	, m_maincpu(*this, MAINCPU_TAG)
	, m_audio(*this, AUDIO_TAG)
	, m_encoder(*this, "encoder")
	, m_enc_ff_top(*this, "encoder_flipflop_top")
	, m_enc_ff_bottom(*this, "encoder_flipflop_bottom")
	, m_enc_ff_irq(*this, "encoder_flipflop_irq")
	, m_10v_adj(*this, "trimmer_10v_adj")
	, m_dac_zero(*this, "trimmer_dac_zero")
	, m_dac_full_scale(*this, "trimmer_dac_full_scale")
	, m_octave_io(*this, "octave_buttons")
	, m_button_a_io(*this, "button_group_a_%d", 0U)
	, m_button_b_io(*this, "button_group_b_%d", 0U)
	, m_keyboard_io(*this, "keyboard_oct_%d", 1U)
	, m_trigger_io(*this, "trigger_in")
	, m_octave_led(*this, "octave_led_%d", 0U)
	, m_program_display(*this, "program_digit_%d", 0U)
	, m_edit_display(*this, "edit_digit_%d", 0U)
	, m_edit_led(*this, "edit_led")
	, m_kb_track(*this, "kb_track")
	, m_osc_waveform(*this, "osc_%d_waveform", 1U)
	, m_sync(*this, "sync")
	, m_lfo_to_filter(*this, "lfo_to_filter")
	, m_lfo_to_osc(*this, "lfo_to_osc")
	, m_lfo_shape(*this, "lfo_shape")
	, m_trigger_out(*this, "trigger_out")
	, m_dac_i_refp(0.0)
	, m_dac_i_bias(0.0)
	, m_octave_hi(false)
	, m_button_row_latch(0xff)
	, m_kbd_v(0.0)
	, m_cv()
{
	std::fill(m_cv.begin(), m_cv.end(), 0.0);
}

void source_state::update_octave_leds()
{
	m_octave_led[0] = m_octave_hi ? 0 : 1;
	m_octave_led[1] = m_octave_hi ? 1 : 0;
}

void source_state::enc_ph2_changed(int state)
{
	// U19: CD40106B Schmitt-trigger inverter.
	// U21: 74LS386 XOR.

	const bool ph2_inv = !state;  // Inverted by U19B.
	const bool ph2 = !ph2_inv;  // Inverted again by U19F.
	const bool ph1_inv = !m_encoder->pl_r();  // Inverted by U19C.

	m_enc_ff_top->clock_w(ph2_inv);
	m_enc_ff_bottom->clock_w(ph2);
	m_enc_ff_irq->clock_w(ph1_inv != ph2_inv);  // U21A XOR, ph2 inverted again by U19E.
}

void source_state::enc_ph1_changed(int state)
{
	const bool ph1_inv = !state;  // Inverted by U19C.
	const bool ph2_inv = !!!m_encoder->mn_r();  // Inverted by U19B, U19F, U19E.

	m_enc_ff_top->d_w(ph1_inv);
	m_enc_ff_bottom->d_w(ph1_inv);
	m_enc_ff_irq->clock_w(ph1_inv != ph2_inv);  // U21A XOR
}

void source_state::edit_latch_w(u8 data)
{
	// U3 (74LS378) 0-4 (D0-D4) -> U3 (7447, Board 4) A-D -> U4 (MAN 3610A).
	// U3 4-5 not connected.
	m_edit_display[0] = PATTERNS_7447[data & 0x0f];

	// U4 (74LS378) 0-4 (D4-D7)-> U5 (7447, Board 4) A-D -> U6 (MAN 3610A).
	m_edit_display[1] = PATTERNS_7447[(data >> 4) & 0x0f];

	// U4 (74LS378) 5, 6 (D0, D7) -> J1-5 (cassette interface, "cassette out").
	// TODO: Add cassette support.
}

void source_state::output_latch_a_w(u8 data)
{
	// Latch is U11, 74LS378 (Board 3). 6-bit latch, top 2 bits ignored.
	// All component designations are for Board 2.

	// Keyboard tracking for filter, bits D0 and D1.
	const u8 kb_track = data & 0x03;
	if (kb_track == 1)
	{
		// 1/2 tracking. U36C on and U36B off.
		// Keyboard CV mixed in via 342Kohm resistance (2 x 121K: R142, R143).
		m_kb_track = 1;
	}
	else if (kb_track == 2 || kb_track == 3)
	{
		// Full tracking.
		// Only U36B on (kb_track == 2), or both U36B and U36C on
		// (kb_track == 3).
		// In both cases, keyboard CV is mixed in via a 121KOhm resistor (R142).
		m_kb_track = 2;
	}
	else
	{
		// Both U36B and U36B are off. Keyboard CV does not make it through.
		m_kb_track = 0;
	}

	// Osc 2 waveform, bits D2 and D3.
	// 0 - Sawtooth (U32A closed, U32B open, U32C closed, U32D closed).
	// 1 - Triangle (U32A closed, U32B closed, U32D open, U32C open).
	// 2 - Square/pulse (U32A open, U32B closed, U32C open, U32D closed).
	// 3 - Mix of Triangle and Square/Pulse (probably unused)
	//     (U32A open, U32B closed, U32C open, U32D open).
	m_osc_waveform[1] = (data >> 2) & 0x03;

	// Osc 1 waveform, bits D4 and D5.
	// Same swithc configuration as above, but replace U32 with U23.
	m_osc_waveform[0] = (data >> 4) & 0x03;
}

void source_state::output_latch_b_w(u8 data)
{
	// Latch is U12, 74LS378 (Board 3). 6-bit latch, top 2 bits ignored.

	// D0 -> S21-16 -> Sync. Synchronizes osc 2 to osc 1.
	// When sync is on, the pitch wheel is only routed to Osc 2.
	// When 1, Q2 is "off", U18B and C are off, U18A on, pitch wheel routed
	// to osc 2 only.
	// When 0, Q2 is "on", U18B is on (routes pitch wheel to central pitch),
	// U18C is "on", which turns off U18A (disables direct route to osc 2).
	m_sync = BIT(data, 0);

	// D1 -> inverted by U2A (Board 3), and connected to cathode of led.
	// The led is active low, but the inverter presents it as active high.
	m_edit_led = BIT(data, 1);

	// D2 -> J2 S-TRIG OUT, inverted via Q1, R21, R20 (Board 3).
	m_trigger_out = BIT(data, 2) ? 0 : 1;

	// Component designations below refer to Board 2.

	// D3 -> S22-4 -> U46A (inverted and level-shifted to -5-5V through 4007B
	// and R213): mod to filter.
	m_lfo_to_filter = BIT(data, 3) ? 0 : 1;

	// D4 -> S22-3 -> U18D (inverted and level-shifted to -5-5V through 4007B
	// and R61): mod to osc.
	m_lfo_to_osc = BIT(data, 4) ? 0 : 1;

	// D5 -> S22-2 (level shifted & inverted to -5-5V through 4007B and R214)
	//       0 - Triangle (U46C on, U46B on, turns off U46D). -1.5V - 1.5V.
	//       1 - Square (U46C off, U46B off, U46D on/off controlled by square
	//           wave. Translates -14V - 14V wave to 0-5V.
	m_lfo_shape = BIT(data, 5);
}

void source_state::buttons_latch_w(u8 data)
{
	// U5, 74LS378. All output connected to diode cathodes.
	// Connected to "Membrane switch interface", P1, "top left".
	// (D0, D1, D2, D3, D4, D5) -> (P1-1, P1-5, P1-6, P1-2, P1-4, P1-3)
	m_button_row_latch = data & 0x3f;  // Only D0-D5 connected.
}

void source_state::program_latch_w(u8 data)
{
	// U1, 74LS378
	// D0-D3 -> U1 (7447, Board 4) A-D -> right digit of MAN6630.
	// D4 -> inverted (U2E, U2D, 7404) -> left 1/2 digit of MAN6630
	//       (inputs a and b).
	// D5 -> inverted (U2A, 7404) -> HOLD ->"plus" sign of MAN6630.
	// Note that MAN6630 has 3 "digits". From right to left:
	// - 7-segment digit.
	// - 2-segment digit (can represent a "1").
	// - "+" sign.
	// Here, we simulate this with two 7-segment digits.

	m_program_display[0] = PATTERNS_7447[data & 0x0f];

	u8 digit1 = PATTERNS_7447[15];  // All segments off.
	if (BIT(data, 4))
	{
		digit1 |= PATTERNS_7447[1];  // Turn on segments for "1".
	}
	if (BIT(data, 5))
	{
		// This enables two segments on the MAN6630 that display a "+" symbol.
		// Since 7-segment displays don't support that, enable the segment for
		// "-" instead.
		digit1 |= 0x40;
	}
	m_program_display[1] = digit1;
}

void source_state::cassette_w(u8 data)
{
	// Z80 D4 controlls a normally-open relay (K1) through U22A (74LS74).
	// A low D4 powers the relay, which connects cassette jack J1-1 to J1-3.
	// TODO: Add cassette support.
}

void source_state::cv_w(offs_t offset, u8 data)
{
	constexpr const char *CV_NAMES[CV_COUNT] =
	{
		"CUTOFF_COARSE", "AUTO_TUNE_2", "INT_COARSE", "CUTOFF_FINE",
		"PW_1", "PW_2", "INT_FINE", "OCT_2",
		"FLT_CNTR_LEVEL", "OCT_1", "GLIDE", "LOUD_CNTRL_LEVEL",
		"OSC_2", "NOISE", "UNUSED", "OSC_1",
		"EMPH", "NOT_CONNECTED", "AMT", "RATE",
		"KYBD_APPROX", "KYBD_CV", "FLT_CNTR_RATE", "LOUD_CNTR_RATE",
	};

	// CVs are generated by writing to an AM6012 12-bit DAC, but only 8 bits are
	// used: the 8 MSBs are connected to the data bus, and the 4 LSBs are
	// grounded. The DAC is mapped to the Z80's port IO space.
	// The DAC and support circuitry convert the 8 bit data (0-255) to a voltage
	// (0-10V). That voltage is routed to the Sample & Hold circuit (a
	// capacitor and a buffer) of a specific CV, controlled by A0-A4.

	// Interesting tidbit: In most designs, the DAC inputs are
	// latched. In the Source, the DAC inputs are directly connected to the data
	// bus. This means the DAC output voltage is constantly changing, in an
	// attempt to track the data bus.

	if (!machine().side_effects_disabled())
	{
		// U14, U15B, U16D,E and U17D generate WAIT states whenever there is
		// an IO write. This lasts 32 cycles.
		// For the first 8 cycles, no MUX is selected, to allow the DAC to
		// settle. Then a specific channel in a specific MUX is enabled (based
		// on the port address), and there's a WAIT for another 24 cycles, to
		// allow the selected Sample & Hold capacitor to (dis)charge.
		m_maincpu->adjust_icount(-(8 + 24));
	}

	// Z80 A0,A1,A2 connected to the A,B,C inputs (respectively) of all MUXes.
	// Z80 A3,A4 select which MUX to enable via decoder 74LS155.
	// The fourth output of the decoder is not connected. There are 3 muxes.

	if (offset >= CV_COUNT)
		return;

	const double cv = dac_vout(data);
	if (cv == m_cv[offset])
		return;
	m_cv[offset] = cv;

	if (offset == CV_KYBD_APPROX)
		LOGMASKED(LOG_CV_KEYBOARD_APPROX, "CV %2d (%16s): 0x%02x, %f\n", offset, CV_NAMES[offset], data, cv);
	else
		LOGMASKED(LOG_CV, "CV %2d (%16s): 0x%02x, %f\n", offset, CV_NAMES[offset], data, cv);

	switch (offset)
	{
		case CV_LOUD_CNTR_RATE:  m_audio->loud_cntr_rate_cv_w(cv); break;
		case CV_LOUD_CNTR_LEVEL: m_audio->loud_cntr_level_cv_w(cv); break;
		case CV_FLT_CNTR_RATE:   m_audio->flt_cntr_rate_cv_w(cv); break;
		case CV_FLT_CNTR_LEVEL:  m_audio->flt_cntr_level_cv_w(cv); break;
		case CV_RATE:            m_audio->lfo_rate_cv_w(cv); break;
	}
}

u8 source_state::keyboard_r()
{
	// U32: 74LS367
	// U18: 74LS125

	// D0 <- U32, KEYBD.
	// Output of comparator U31A. Compares the "KYBD APPROX" CV with the voltage
	// generated by the keyboard (see key_state_changed()). This bit is used by a
	// successive approximation algorithm to detect the keyboard voltage. The
	// firmware does a binary search by checking the result of the comparison
	// and updating the "KYBD APPROX" CV accordingly.
	const u8 d0 = (m_kbd_v >= m_cv[CV_KYBD_APPROX]) ? 1 : 0;

	// D1 - Filter contour peak reached (active low).
	// D1 <- U32, FILT CNTR <- S22-11 <- Comparator (U41B, LM393).
	const u8 d1 = m_audio->flt_cntr_state();

	// D2 - Loudness contour peak reached (active low).
	// D2 <- U32, LOUD CNTR <- S22-10 <- Comparator (U41A, LM393).
	const u8 d2 = m_audio->loud_cntr_state();

	// D3: Octave. <- U32, OCT (P34-2 (octave 0 button) and P34-1 (octave +1
	//                button) via U2B and U2C).
	const u8 d3 = m_octave_hi ? 1 : 0;

	// D4 <- J1-4, CASSETTE IN (through "cassette return" circuit and U18D).
	const u8 d4 = 1;  // TODO: Implement.

	// D5 <- U32 D5 <- MOD.
	// The square wave output of the LFO (~ -14V - 14V, connection S33-5) is
	// inverted and level-shifted by Q5, R85, R86. The emitter of Q4 (signal
	// name "MOD") is connected to U32's D5, and to the cathode of the "MOD
	// RATE" LED (connection P34-5).
	const u8 d5 = m_audio->lfo_state() ? 0 : 1;

	// D6 <- J2-5, S-TRIG IN, through U18C, pulled up by R23 and protected by
	//       R22.
	const u8 d6 = BIT(m_trigger_io->read(), 0);

	// D7 <- U32, N.C. <- 1 (data bus is pulled high).
	const u8 d7 = 1;

	return (d7 << 7) | (d6 << 6) | (d5 << 5) | (d4 << 4) |
		   (d3 << 3) | (d2 << 2) | (d1 << 1) | d0;
}

u8 source_state::buttons_r(const required_ioport_array<6> &button_io, const char *name) const
{
	// Button presses are active low, but the result is inverted by a CD4502.
	// So they look active high to the firmware.
	u8 pressed = 0x00;
	for (int i = 0; i < 6; ++i)
	{
		if (!BIT(m_button_row_latch, i))
			pressed |= u8(~button_io[i]->read() & 0xff);
	}
	// Bits 6 and 7 are not connected to the button input and pulled high.
	pressed |= 0xc0;
	if (pressed & 0x3f)
	{
		LOGMASKED(LOG_BUTTONS, "Button read %s - %02X: %02X\n",
				  name, m_button_row_latch, pressed);
	}
	return pressed;
}

u8 source_state::buttons_a_r()
{
	// U8, CD4502B (connceted to "Membrane switch interface", P2, "Bottom left")
	// (D0, D1, D2, D3, D4, D5) <- (P2-1, P2-3, P2-2, P2-6, P2-5, P2-4)
	return buttons_r(m_button_a_io, "A");
}

u8 source_state::buttons_b_r()
{
	// U9, CD4502B (connected to "Membrane switch interface", P3, "Bottom right")
	// (D0, D1, D2, D3, D4, D5, D6, D7) <- (P3-2, P3-1, P3-3, P3-6, P3-5, P3-4)
	return buttons_r(m_button_b_io, "B");
}

u8 source_state::encoder_r()
{
	// Reading the encoder's state also clears /INT (via U21B, U7A and U15A).
	if (!machine().side_effects_disabled())
	{
		// Strobed on port read.
		m_enc_ff_irq->clear_w(0);
		m_enc_ff_irq->clear_w(1);
	}

	bool incr = false;
	if (!m_encoder->mn_r())  // Inverted by U19B.
		incr = m_enc_ff_top->output_comp_r();
	else
		incr = m_enc_ff_bottom->output_r();
	LOGMASKED(LOG_ENCODER, "Encoder read - increment: %d\n", incr);

	// D0: encoder incremented.
	return incr ? 1 : 0;
}

double source_state::dac_vout(u8 data) const
{
	// The DAC (12 bits, AM6012, U29, board 3) uses the "unipolar in straight
	// binary" configuration from the datasheet.

	// The 8 MSBits of the DAC are connected to the data bus and the 4 LSBits
	// are connected to GND.
	const double dac_input = double(u16(data) << 4);

	// Formula from the datasheet. Negative because current is flowing into the DAC.
	const double i_out = -(dac_input / 4096.0) * 4.0 * m_dac_i_refp;

	// An inverting current-to-voltage converter (U2A (LM383) and R1 (1%) on
	// board 2) generates the voltage routed to the CV sample & holds.
	return (i_out + m_dac_i_bias) * -RES_K(3.01);
}

void source_state::update_dac_calibration()
{
	// Compute +10V reference.
	const auto [r_adj_bottom, r_adj_top] = pot_r(m_10v_adj, RES_K(10));  // R12 board 2
	const double v10 = VPLUS * RES_VOLTAGE_DIVIDER(RES_K(47.5) + r_adj_top, r_adj_bottom + RES_K(100));  // R11 (1%), R13 (1%), board 2

	// Compute REF-, voltage at U29 pin 15.
	const auto [r_fs_bottom, r_fs_top] = pot_r(m_dac_full_scale, RES_K(10));  // R62 board 3
	const double v_refm = v10 * RES_VOLTAGE_DIVIDER(RES_K(75) + r_fs_top, r_fs_bottom);  // R61 (1%)

	// Compute REF+, current at U29 pin 14.
	m_dac_i_refp = (v10 - v_refm) / RES_K(11.5);  // R58 (1%)

	// Compute Iout bias, the current that gets added to the DAC's Iout.
	const auto [r_zero_bottom, r_zero_top] = pot_r(m_dac_zero, RES_K(100));  // R60 board 3.
	const double v_w = (VPLUS - VMINUS) * RES_VOLTAGE_DIVIDER(r_zero_top, r_zero_bottom) + VMINUS;
	const double r_w = RES_2_PARALLEL(r_zero_top, r_zero_bottom);
	m_dac_i_bias = v_w / (r_w + RES_M(4.7));  // R59

	// "+10V adj" should be calibrated to 10V.
	// "zero" should be calibrated for a DAC output of 0V +/-2mV when input == 0x00.
	// "full scale" should be calibrated for a DAC output of 10V +/-2mV when input == 0xff.
	LOGMASKED(LOG_DAC, "DAC Calibration - 10V: %f V, REF(-): %f V, REF(+): %f A, Ibias: %f A - min: %f, max: %f\n",
			  v10, v_refm, m_dac_i_refp, m_dac_i_bias, dac_vout(0x00), dac_vout(0xff));
}

void source_state::memory_map(address_map &map)
{
	// Address decoding done through U26, 74LS138, E1=E2=0, E3=1,
	// A0-A2 = Z80 A13-A15.
	// Z80 A12 is not connected.
	// The signal names below (e.g. "ROM /EN", "RAM /EN") match those in the
	// schematics.

	// ROM /EN: 0x0000-0x1fff.
	// 1 x 2532 (4K, 8bit) ROM, U23.
	map(0x0000, 0x0fff).mirror(0x1000).rom();
	// 2 x 74LS378. Z80 and latch data lines are not connected in order.
	map(0x0000, 0x0000).mirror(0x1fff).w(FUNC(source_state::edit_latch_w));

	// RAM /EN: 0x2000-0x3fff.
	// 2 x 6514 (1K, 4bit) NVRAMs. U27: D0-D3, U28: D4-D7.
	// Z80 A0-A1 -> RAM A0-A1. Z80 A2-A8 -> RAM A3-A9. Z80 A9 -> RAM A2.
	map(0x2000, 0x23ff).mirror(0x1c00).ram().share(NVRAM_TAG);

	// OUTPUT /EN: 0x4000-0x5fff.
	// 2 output latches (74LS378, U11 and U12) enabled by 74LS155 (U13B),
	// with Z80 A3-A4 as inputs to A0-A1. O2 and O3 are not connected, so
	// A4=1 does not enable anything.
	map(0x4000, 0x4000).mirror(0x1fe7).w(FUNC(source_state::output_latch_a_w));
	map(0x4008, 0x4008).mirror(0x1fe7).w(FUNC(source_state::output_latch_b_w));

	// KYBD /EN: 0x6000-0x7fff.
	// 74LS367, U32
	map(0x6000, 0x6000).mirror(0x1fff).r(FUNC(source_state::keyboard_r));
	// 74LS74, U22A. D <- Z80 D4.
	map(0x6000, 0x6000).mirror(0x1fff).w(FUNC(source_state::cassette_w));

	// FRONT PANEL /EN1: 0x8000-0x9fff.
	// CD4502, U8.
	map(0x8000, 0x8000).mirror(0x1fff).r(FUNC(source_state::buttons_a_r));
	// 74LS378, U5.
	map(0x8000, 0x8000).mirror(0x1fff).w(FUNC(source_state::buttons_latch_w));

	// FRONT PANEL /EN2: 0xa000-0xbfff.
	// CD4502, U9
	map(0xa000, 0xa000).mirror(0x1fff).r(FUNC(source_state::buttons_b_r));

	// DISPLAY /EN: 0xc000-0xdfff.
	// 74LS378, U1.
	map(0xc000, 0xc000).mirror(0x1fff).w(FUNC(source_state::program_latch_w));

	// CNTRL /EN: 0xe000-0xffff. (typo in schematic: 0xefff-0xffff).
	map(0xe000, 0xe000).mirror(0x1fff).r(FUNC(source_state::encoder_r));
}

void source_state::io_map(address_map &map)
{
	map.global_mask(0xff);
	map(0x00, 0x1f).mirror(0xe0).w(FUNC(source_state::cv_w));
}

void source_state::machine_start()
{
	save_item(NAME(m_dac_i_refp));
	save_item(NAME(m_dac_i_bias));
	save_item(NAME(m_octave_hi));
	save_item(NAME(m_button_row_latch));
	save_item(NAME(m_kbd_v));
	save_item(NAME(m_cv));
}

void source_state::machine_reset()
{
	update_octave_leds();
	update_dac_calibration();
}

void source_state::source(machine_config &config)
{
	// /M1, /RFSH not Connected.
	// /HALT, /NMI pulled up to 5V, with no other connection.
	Z80(config, m_maincpu, 4_MHz_XTAL / 2);  // Divided by 2 through U22B.
	m_maincpu->set_addrmap(AS_PROGRAM, &source_state::memory_map);
	m_maincpu->set_addrmap(AS_IO, &source_state::io_map);

	NVRAM(config, NVRAM_TAG, nvram_device::DEFAULT_ALL_0);  // 2x6514: U27, U28.

	// The encoder assembly is a custom design. There is a radial transparent
	// film with black stripes attached to the wheel. 2 MCT8 optocouplers and
	// supporting components generate the quadrature pulses. Logic gates and
	// flipflops process those to produce the IRQ signal and a direction bit.
	QUADENCODER(config, m_encoder);
	m_encoder->write_mn().set(FUNC(source_state::enc_ph2_changed));
	m_encoder->write_pl().set(FUNC(source_state::enc_ph1_changed));
	TTL7474(config, m_enc_ff_top);
	TTL7474(config, m_enc_ff_bottom);
	TTL7474(config, m_enc_ff_irq).comp_output_cb().set_inputline(m_maincpu, INPUT_LINE_IRQ0).invert();

	config.set_default_layout(layout_moog_source);

	MOOGSOURCE_AUDIO(config, m_audio);
}

DECLARE_INPUT_CHANGED_MEMBER(source_state::octave_button_pressed)
{
	// Inverters U2B and U2C (Board 3) are configured as an SR flip-flop, with
	// SW1 and SW2 (Board 5) as Reset and Set respectively.

	// Inputs are active low.
	const u8 input = m_octave_io->read();
	const bool octave_0 = (input & 0x01) == 0;  // "0", SW1 (Board 5).
	const bool octave_p1 = (input & 0x02) == 0;  // "+1", SW2 (Board 5).
	if (!octave_0 && octave_p1)
	{
		m_octave_hi = true;
	}
	else if (octave_0 && !octave_p1)
	{
		m_octave_hi = false;
	}
	else if (octave_0 && octave_p1)
	{
		// The selected octave is undefined in this case, so it is not updated.
		// An octave will be selected when one of the two buttons is released.
	}
	else
	{
		// No buttons pressed. No change in selected octave.
	}
	update_octave_leds();
}

DECLARE_INPUT_CHANGED_MEMBER(source_state::key_state_changed)
{
	// Detect which key is pressed, if any.

	constexpr int OCTAVES = 4;
	constexpr int KEYS_PER_OCTAVE = 12;
	constexpr int KEYS = 3 * KEYS_PER_OCTAVE + 1;
	constexpr int OCTAVE_KEYS[4] =
	{
		KEYS_PER_OCTAVE, KEYS_PER_OCTAVE, KEYS_PER_OCTAVE, 1
	};

	// The circuit is structured such that the lowest note has priority.
	// Scan from lowest, and exit the loop once a pressed key is found.
	int pressed_key = -1;
	for (int octave = 0; octave < OCTAVES; ++octave)
	{
		const u32 keys = m_keyboard_io[octave]->read();
		for (int key = 0; key < OCTAVE_KEYS[octave]; ++key)
		{
			if (BIT(keys, key))
			{
				pressed_key = octave * KEYS_PER_OCTAVE + key;
				break;
			}
		}
		if (pressed_key >= 0)
			break;
	}

	// Convert pressed key to a voltage.

	constexpr double KEYBOARD_VREF = 8.24F;  // From schematic.
	constexpr double RKEY = RES_R(100);
	constexpr double R74 = RES_R(150);
	constexpr double R76 = RES_K(220);
	constexpr double R77 = RES_K(2.2);

	m_kbd_v = 0.0;
	if (pressed_key >= 0)
	{
		// Pressing a key forms a voltage divider consisting of the lower and
		// upper resistances as shown below. The resulting voltage is further
		// reduced by another voltage divider (R77-R76) before being fed to
		// comparator U31A.
		const double lower_r = R74 + pressed_key * RKEY;
		const double upper_r = (KEYS - pressed_key - 1) * RKEY;
		const double v = KEYBOARD_VREF * RES_VOLTAGE_DIVIDER(upper_r, lower_r);
		m_kbd_v = v * RES_VOLTAGE_DIVIDER(R77, R76);
		LOGMASKED(LOG_KEYBOARD, "Key: %d - %f - %f\n", pressed_key, v, m_kbd_v);
	}
	else
	{
		LOGMASKED(LOG_KEYBOARD, "key: None - %f\n", m_kbd_v);
	}
}

#define KEY_BIT(_mask) \
	PORT_BIT(_mask, IP_ACTIVE_HIGH, IPT_OTHER) \
	PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::key_state_changed), 0)

INPUT_PORTS_START(source)
	PORT_START("button_group_a_0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Memory STORE") PORT_CODE(KEYCODE_S)  // r2p6
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 13")  // r2p4
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 12")  // r2p5
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 16")  // r2p1
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 15")  // r2p2
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 14")  // r2p3

	PORT_START("button_group_b_0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Level 2") // r1p5
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Level 1")  //r1p6
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Contour Decay")  //r1p4
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Contour Amount")  //r1p1
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Contour Release")  //r1p2
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Contour Sustain")  // r1p3

	PORT_START("button_group_a_1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) //NC
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 3") PORT_CODE(KEYCODE_3)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 2") PORT_CODE(KEYCODE_2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 6") PORT_CODE(KEYCODE_6)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 5") PORT_CODE(KEYCODE_5)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 4") PORT_CODE(KEYCODE_4)

	PORT_START("button_group_b_1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Attack")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Mixer: OSC 2")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Shape: Pulse")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter KB Track: OFF")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Emphasis")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter Cutoff")

	PORT_START("button_group_a_2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) // NC
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 10") PORT_CODE(KEYCODE_0)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 11")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 7") PORT_CODE(KEYCODE_7)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 8") PORT_CODE(KEYCODE_8)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 9") PORT_CODE(KEYCODE_9)

	PORT_START("button_group_b_2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Loudness Decay")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Loudness Attack")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD Rate")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) // NC / PROGRAM 1
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Loudness Release")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Loudness Sustain")

	PORT_START("button_group_a_3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) // NC
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD To Filter: OFF")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Program 1") PORT_CODE(KEYCODE_1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Footage: 32'")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) // NC / PROGRAM 1
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD To Filter: ON")

	PORT_START("button_group_b_3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Mixer: NOISE")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Interval")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Shape: Sawtooth")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Shape: Pulse")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter KB Track: 1/2")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Filter KB Track: FULL")

	PORT_START("button_group_a_4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) // NC
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD to Osc: OFF")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Memory HOLD") PORT_CODE(KEYCODE_H)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("KB Glide")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD Shape: Triangle")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD to Osc: ON")

	PORT_START("button_group_b_4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Shape: Triangle")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Footage: 16'")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("SYNC: ON")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Footage: 32'")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Footage: 16'")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Mixer: OSC 1")

	PORT_START("button_group_a_5")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) // NC
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Trigger MULTI")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Trigger SINGLE")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) // NC / PROGRAM 1
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("MOD Shape: Square")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) // NC / PROGRAM 1

	PORT_START("button_group_b_5")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 2 Footage: 8'")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) // NC / PROGRAM 1
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("SYNC: OFF")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Footage: 8'")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Shape: Triangle")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("OSC 1 Shape: Sawtooth")

	PORT_START("octave_buttons")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Octave 0")  // SW1 (Board 5).
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::octave_button_pressed), 0x01)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Octave +1")  // SW2 (Board 5).
		PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::octave_button_pressed), 0x02)

	// Custom assembly on Board 6. A radial film around the knob has
	// approximately 100 black stripes.
	PORT_START("incremental_controller")
	PORT_BIT(0xff, 0x00, IPT_POSITIONAL_V) PORT_POSITIONS(99) PORT_WRAPS
		PORT_SENSITIVITY(30) PORT_KEYDELTA(5)
		PORT_CODE_DEC(KEYCODE_DOWN) PORT_CODE_INC(KEYCODE_UP) PORT_FULL_TURN_COUNT(100)
		PORT_CHANGED_MEMBER("encoder", FUNC(quadencoder_device::changed), 0)

	PORT_START("keyboard_oct_1")
	KEY_BIT(0x001) PORT_GM_C2
	KEY_BIT(0x002) PORT_GM_CS2
	KEY_BIT(0x004) PORT_GM_D2
	KEY_BIT(0x008) PORT_GM_DS2
	KEY_BIT(0x010) PORT_GM_E2
	KEY_BIT(0x020) PORT_GM_F2
	KEY_BIT(0x040) PORT_GM_FS2
	KEY_BIT(0x080) PORT_GM_G2
	KEY_BIT(0x100) PORT_GM_GS2
	KEY_BIT(0x200) PORT_GM_A2
	KEY_BIT(0x400) PORT_GM_AS2
	KEY_BIT(0x800) PORT_GM_B2

	PORT_START("keyboard_oct_2")
	KEY_BIT(0x001) PORT_GM_C3
	KEY_BIT(0x002) PORT_GM_CS3
	KEY_BIT(0x004) PORT_GM_D3
	KEY_BIT(0x008) PORT_GM_DS3
	KEY_BIT(0x010) PORT_GM_E3
	KEY_BIT(0x020) PORT_GM_F3
	KEY_BIT(0x040) PORT_GM_FS3
	KEY_BIT(0x080) PORT_GM_G3
	KEY_BIT(0x100) PORT_GM_GS3
	KEY_BIT(0x200) PORT_GM_A3 PORT_CODE(KEYCODE_Z)
	KEY_BIT(0x400) PORT_GM_AS3
	KEY_BIT(0x800) PORT_GM_B3

	PORT_START("keyboard_oct_3")
	KEY_BIT(0x001) PORT_GM_C4
	KEY_BIT(0x002) PORT_GM_CS4
	KEY_BIT(0x004) PORT_GM_D4
	KEY_BIT(0x008) PORT_GM_DS4
	KEY_BIT(0x010) PORT_GM_E4
	KEY_BIT(0x020) PORT_GM_F4
	KEY_BIT(0x040) PORT_GM_FS4
	KEY_BIT(0x080) PORT_GM_G4
	KEY_BIT(0x100) PORT_GM_GS4
	KEY_BIT(0x200) PORT_GM_A4
	KEY_BIT(0x400) PORT_GM_AS4
	KEY_BIT(0x800) PORT_GM_B4

	PORT_START("keyboard_oct_4")
	KEY_BIT(0x001) PORT_GM_C5

	PORT_START("trigger_in")  // External trigger input (see keyboard_r()).
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("S TRIG IN") PORT_CODE(KEYCODE_T)

	PORT_START("volume_knob")  // R26 (volume section), 5K, "10% LOG"
	PORT_ADJUSTER(100, "VOLUME")

	PORT_START("pitch_wheel")  // R229 (wheel section), 10K linear.
	PORT_BIT(0xff, 50, IPT_PADDLE) PORT_NAME("PITCH WHEEL") PORT_MINMAX(0, 100)
		PORT_SENSITIVITY(30) PORT_KEYDELTA(15) PORT_CENTERDELTA(30)

	PORT_START("mod_wheel")  // R230 (wheel section), 10K (taper not mentioned in schematic).
	PORT_ADJUSTER(0, "MOD WHEEL")

	// The trimmer default values were obtained by following the calibration
	// instructions in the service manual.

	PORT_START("trimmer_10v_adj")  // R12 (Board 2), 10K trimpot.
	PORT_ADJUSTER(50, "TRIMMER: +10V ADJ") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::dac_trimmer_changed), 0)

	PORT_START("trimmer_dac_zero")  // R60 (Board 3), 100K trimpot.
	PORT_ADJUSTER(50, "TRIMMER: DAC ZERO") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::dac_trimmer_changed), 0)

	PORT_START("trimmer_dac_full_scale")  // R62 (Board 3), 10K trimpot.
	PORT_ADJUSTER(35, "TRIMMER: DAC FULL SCALE") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(source_state::dac_trimmer_changed), 0)

	PORT_START("trimmer_contour_range_0")  // R201 (Board 2), 100K trimpot.
	PORT_ADJUSTER(97, "TRIMMER: FILTER CONTOUR RANGE")
		PORT_CHANGED_MEMBER(AUDIO_TAG, FUNC(moogsource_audio_device::contour_trimmer_changed), moogsource_audio_device::CONTOUR_FILTER)

	PORT_START("trimmer_contour_range_1")  // R179 (Board 2), 100K trimpot.
	PORT_ADJUSTER(97, "TRIMMER: LOUDNESS CONTOUR RANGE")
		PORT_CHANGED_MEMBER(AUDIO_TAG, FUNC(moogsource_audio_device::contour_trimmer_changed), moogsource_audio_device::CONTOUR_LOUDNESS)

	PORT_START("trimmer_lfo_range")  // R223 (Board 2), 100K trimpot.
	PORT_ADJUSTER(74, "TRIMMER: LFO RANGE") PORT_CHANGED_MEMBER(AUDIO_TAG, FUNC(moogsource_audio_device::lfo_trimmer_changed), 0)
INPUT_PORTS_END

// It seems like the Source was launched with firmware Revision 2.2.
// There was also a Revision 3.2, and the last official firmware release was
// Revision 3.3.
ROM_START(moogsource)
	ROM_REGION(0x1000, MAINCPU_TAG, 0)
	ROM_DEFAULT_BIOS("r3.3")

	ROM_SYSTEM_BIOS(0, "r3.3", "Rev 3.3")
	ROMX_LOAD("3p3.u23", 0x000000, 0x001000, CRC(4211331f) SHA1(8767ef6b1cbb032a89a78bdb77bb7dbc1c187974), ROM_BIOS(0))
ROM_END

}  // anonymous namespace.

SYST(1981, moogsource, 0, 0, source, source, source_state, empty_init, "Moog Music", "Moog Source", MACHINE_NOT_WORKING | MACHINE_SUPPORTS_SAVE | MACHINE_NO_SOUND)
