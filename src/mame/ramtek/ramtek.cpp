// license:BSD-3-Clause
// copyright-holders:Fabio Priuli, Andrew Welburn (andys-arcade)
/*********************************************************************************

 Ramtek Discrete Games List

 Game Name                  DATA      ASSY #         P/N
 -------------------------------------------------------------------
 Baseball (1974/10)         YES       550185/550186  0550228/0550229
 Clean Sweep (1974/06)      YES       501082A/B/C/D  501083A/B/C/D
 Deluxe Baseball (1975/06)  YES       550188
 Hockey (1973/11)           YES       500699         500629
 Horoscope (1976/11)        UNKNOWN
 Knock Out (1974/09)        YES       550300
 Lie Detector (1976/11)     UNKNOWN   Unreleased     Unreleased
 Sea Battle (1976/04)       UNKNOWN
 Soccer (1973/11)           YES       500880         500889
 Trivia (1975/11)           YES       550436
 Volly (1973/03?)           YES       500378A        500322A
 Wipe Out (1974/01)         YES       500986B/C      500963B/?

 Volly Industries Discrete Games List
 (Volly was Ramtek's Canada-based affiliate and distributor.)

 Game Name                                       Clone Of
 ---------------------------------------------------------------------------------
 Batter Up (1974/??)                             Baseball (1974/10)
 Countdown (1974/02)                             Wipe Out (Ramtek, 1974/01)
 Crossfire (1974/01) (registered trademark?)     Knock Out (Ramtek, 1974/09)?
 Elimination (1973/12?) (registered trademark?)  unused name for Countdown (1974/02)
 Flip-Out (1974/05?)                             Clean Sweep (Ramtek, 1974/06)
 Hockey (1973/??)                                Hockey (Ramtek, 1973/11)
 Hockey (Cocktail) (1973/??)                     Soccer (Ramtek, 1973/11)
 Scoring (1973/11?)                              Soccer (Ramtek, 1973/11)?
 Tennis (1973/??)                                Volly (Ramtek, 1973/03?)

 *********************************************************************************/


#include "emu.h"

#include "machine/ay31015.h"
#include "machine/netlist.h"
#include "netlist/devices/net_lib.h"
#include "sound/beep.h"
#include "video/fixfreq.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"

#include "rmtrivia.lh"


namespace {

// copied from Pong, not accurate for this driver!
// start
#define MASTER_CLOCK    7159000
#define V_TOTAL         (0x105+1)       // 262
#define H_TOTAL         (0x1C6+1)       // 454

#define HBSTART                 (H_TOTAL)
#define HBEND                   (80)
#define VBSTART                 (V_TOTAL)
#define VBEND                   (16)

#define HRES_MULT                   (1)
// end


class ramtek_state : public driver_device
{
public:
	ramtek_state(const machine_config &mconfig, device_type type, const char *tag)
	: driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_video(*this, "fixfreq")
	{
	}

	void ramtek(machine_config &config);

private:
	// devices
	required_device<netlist_mame_device> m_maincpu;
	required_device<fixedfreq_device> m_video;

	// driver_device overrides
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	virtual void video_start() override ATTR_COLD;
};


static NETLIST_START(ramtek)
{
	SOLVER(Solver, 48000)
//  PARAM(Solver.FREQ, 48000)
	PARAM(Solver.ACCURACY, 1e-4) // works and is sufficient

	// schematics
	//...

//  NETDEV_ANALOG_CALLBACK(sound_cb, sound, exidyttl_state, sound_cb, "")
//  NETDEV_ANALOG_CALLBACK(video_cb, videomix, fixedfreq_device, update_vid, "fixfreq")
}



void ramtek_state::machine_start()
{
}

void ramtek_state::machine_reset()
{
}


void ramtek_state::video_start()
{
}

void ramtek_state::ramtek(machine_config &config)
{
	/* basic machine hardware */
	NETLIST_CPU(config, m_maincpu, netlist::config::DEFAULT_CLOCK()).set_source(netlist_ramtek);

	/* video hardware */
	SCREEN(config, "screen");
	FIXFREQ(config, m_video).set_screen("screen");
	m_video->set_monitor_clock(MASTER_CLOCK);
	m_video->set_horz_params(H_TOTAL-67,H_TOTAL-40,H_TOTAL-8,H_TOTAL);
	m_video->set_vert_params(V_TOTAL-22,V_TOTAL-19,V_TOTAL-12,V_TOTAL);
	m_video->set_fieldcount(1);
	m_video->set_threshold(0.30);
}


/***************************************************************************

  Trivia

  The question tape is played into the UART. The game itself is simulated,
  the TTL logic of the board is not emulated.

***************************************************************************/

class trivia_state : public driver_device
{
public:
	trivia_state(const machine_config &mconfig, device_type type, const char *tag) :
		driver_device(mconfig, type, tag),
		m_uart(*this, "uart"),
		m_tape(*this, "tape"),
		m_proms(*this, "proms"),
		m_chargen(*this, "chargen"),
		m_beep(*this, "beep"),
		m_sw(*this, "SW"),
		m_jumpers(*this, "JUMPERS"),
		m_conf(*this, "CONF"),
		m_category_lamp(*this, "category%u", 0U),
		m_panel_lamp(*this, "panel_lamp")
	{ }

	void trivia(machine_config &config) ATTR_COLD;

	DECLARE_INPUT_CHANGED_MEMBER(motor_changed);
	DECLARE_INPUT_CHANGED_MEMBER(answer_button);
	DECLARE_INPUT_CHANGED_MEMBER(category_button);
	DECLARE_INPUT_CHANGED_MEMBER(start_button);
	DECLARE_INPUT_CHANGED_MEMBER(coin_inserted);

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	// character codes on the tape, top bit removed
	enum : u8
	{
		CODE_ANSWER_A = 0x41,
		CODE_ANSWER_B = 0x42,
		CODE_ANSWER_C = 0x44,
		CODE_ANSWER_D = 0x48,
		CODE_NEWLINE  = 0x50,
		CODE_QUESTION = 0x60
	};

	enum : u8
	{
		IDLE,           // switched on, no game played yet
		WAIT_QUESTION,  // waiting for a start of question code
		LOADING,        // question is being written
		ASKING,         // question is complete, waiting for an answer
		PENALTY,        // wrong answer: buzzer on, buttons ignored
		REVEAL,         // question is over, right answer shown
		GAME_END        // final score, until the next game
	};

	// lines in the message PROMs at C4 and D4
	enum : u8
	{
		MSG_TURKEY, MSG_INTELLECTUAL, MSG_WRONG, MSG_GENIUS,
		MSG_GAME_END, MSG_TIME_POINTS, MSG_CORRECT, MSG_BONUS
	};

	// order on the light-up panel
	enum : u8 { ENTERTAINMENT, SPORTS, GENERAL, POTPOURRI };

	static constexpr unsigned BAUD = 400;
	static constexpr unsigned SPLICE_BITS = 15 * BAUD;  // idle tone where the ends of the loop meet, about 15s
	static constexpr unsigned TAPE_SIZE = 0x10000;
	static constexpr unsigned COLS = 32, CHAR_WIDTH = 8;
	static constexpr unsigned STRIPS = 32, STRIP_HEIGHT = 8; // PROM at E3
	static constexpr unsigned WIDTH = 264; // guess
	static constexpr unsigned HEIGHT = STRIPS * STRIP_HEIGHT;
	static constexpr unsigned PAGE_LINES = 8;           // PROM pages, RAM and questions are all 8 lines of 32
	static constexpr int LEFT = (WIDTH - COLS * CHAR_WIDTH) / 2 + 1;
	static constexpr unsigned TRACE_BITS = WIDTH / 2;

	static constexpr unsigned START_POINTS = 100;    // manual
	static constexpr unsigned PENALTY_POINTS = 25;   // from the message PROMs
	static constexpr unsigned REVEAL_SECONDS = 5;    // manual

	static constexpr unsigned BUZZER_HZ = 120;       // guess
	static constexpr unsigned CORRECT_HZ = 1000;     // guess: the manual only says there is a sound
	static constexpr unsigned COLLECT_HZ = 120;      // guess

	// last question and instructions alternate between games
	static constexpr unsigned LAST_QUESTION_MS = 25000;               // manual: about 25 seconds
	static constexpr unsigned SCAN_MS = 2000, SCAN_HOLD_MS = 8000;    // guess

	static const u32 s_tape_bits[4];

	required_device<ay51013_device> m_uart;
	required_region_ptr<u8> m_tape;
	required_region_ptr<u8> m_proms;
	required_region_ptr<u8> m_chargen;
	required_device<beep_device> m_beep;
	required_ioport m_sw;
	required_ioport m_jumpers;
	required_ioport m_conf;
	output_finder<4> m_category_lamp;
	output_finder<> m_panel_lamp;

	emu_timer *m_uart_clock = nullptr;
	emu_timer *m_tape_timer = nullptr;
	emu_timer *m_show_timer = nullptr;
	emu_timer *m_points_timer = nullptr;

	bool m_coin = false;        // a coin allows one game
	u16 m_score = 0;
	u8 m_ratings = 0; // scores reached: d0 = intellectual, d1 = genius, d2 = bonus
	u8 m_time_points = 0;       // what a right answer is worth now
	u8 m_questions = 0;         // questions finished in this game
	attotime m_time_limit;      // when the playing time is over
	attotime m_end_time;        // when the last game ended
	bool m_bonus = false;       // bonus round: a wrong answer ends the game
	u8 m_category = SPORTS;
	u8 m_program = 0;           // index in s_tape_bits
	bool m_tape_running = false;
	u32 m_tape_pos = 0;         // in bits
	u8 m_trace[TRACE_BITS]{};   // latest bits from the tape

	u8 m_state = IDLE;
	u8 m_ram[256]{};            // the board has two 2101, enough for one question
	u8 m_ram_count = 0;
	u8 m_lines_after_answer = 0;
	u8 m_answer = 0;            // 0 = not received yet
	u8 m_picked = 0;            // 0 = no button pressed

	TIMER_CALLBACK_MEMBER(uart_clock);
	TIMER_CALLBACK_MEMBER(tape_bit);
	TIMER_CALLBACK_MEMBER(show_done);
	TIMER_CALLBACK_MEMBER(count_points);
	void data_available_w(int state);
	void start_tape();
	void select_program();
	void next_question();
	void question_done();
	bool game_over() const;
	void set_state(u8 state);
	void update_motor();
	void draw_dots(bitmap_ind16 &bitmap, const rectangle &cliprect, int x, int y, u8 code, unsigned row, unsigned width = 1, u16 pen = 1) const;
	void palette(palette_device &palette) const ATTR_COLD;
	u8 instruction_char(offs_t offset) const;
	u8 message_char(offs_t offset) const;
	void draw_number(bitmap_ind16 &bitmap, const rectangle &cliprect, int y, unsigned row, int number) const;
	void question_page(u8 (&page)[PAGE_LINES * COLS]) const;
	u32 screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
};

// programs 1 to 4
const u32 trivia_state::s_tape_bits[4] = { 358609, 358610, 358611, 358605 };

void trivia_state::machine_start()
{
	m_uart_clock = timer_alloc(FUNC(trivia_state::uart_clock), this);
	m_tape_timer = timer_alloc(FUNC(trivia_state::tape_bit), this);
	m_show_timer = timer_alloc(FUNC(trivia_state::show_done), this);
	m_points_timer = timer_alloc(FUNC(trivia_state::count_points), this);

	save_item(NAME(m_coin));
	save_item(NAME(m_score));
	save_item(NAME(m_ratings));
	save_item(NAME(m_time_points));
	save_item(NAME(m_questions));
	save_item(NAME(m_time_limit));
	save_item(NAME(m_end_time));
	save_item(NAME(m_bonus));
	save_item(NAME(m_category));
	save_item(NAME(m_program));
	save_item(NAME(m_tape_running));
	save_item(NAME(m_tape_pos));
	save_item(NAME(m_trace));
	save_item(NAME(m_state));
	save_item(NAME(m_ram));
	save_item(NAME(m_ram_count));
	save_item(NAME(m_lines_after_answer));
	save_item(NAME(m_answer));
	save_item(NAME(m_picked));
}

void trivia_state::machine_reset()
{
	// 8 data bits, no parity, 1 stop bit, as wired on the board
	m_uart->write_swe(0);
	m_uart->write_np(1);
	m_uart->write_tsb(0);
	m_uart->write_nb1(1);
	m_uart->write_nb2(1);
	m_uart->write_eps(1);
	m_uart->write_cs(1);

	m_uart_clock->adjust(attotime::from_hz(BAUD * 16), 0, attotime::from_hz(BAUD * 16));
	m_coin = false;
	m_score = 0;
	m_ratings = 0;
	m_time_points = 0;
	m_questions = 0;
	m_bonus = false;
	m_category = SPORTS;
	m_points_timer->adjust(attotime::never);
	set_state(IDLE);
	start_tape();
	m_panel_lamp = 1; // wired straight to 6.3V
}

TIMER_CALLBACK_MEMBER(trivia_state::uart_clock)
{
	m_uart->write_rcp(1);
	m_uart->write_rcp(0);
}


// tape

void trivia_state::start_tape()
{
	select_program();
	m_tape_pos = s_tape_bits[m_program] + SPLICE_BITS - BAUD; // 1 second before the first character
	std::fill(std::begin(m_trace), std::end(m_trace), 1);

	m_uart->write_si(1);
	m_uart->write_xr(1);
	m_uart->write_xr(0);

	m_tape_timer->adjust(attotime::from_hz(BAUD), 0, attotime::from_hz(BAUD));
}

void trivia_state::select_program()
{
	// The programs lie side by side, so the position is kept. Order worked out from the questions.
	static constexpr u8 CATEGORY_PROGRAM[4] = { 3, 0, 1, 2 };

	m_program = CATEGORY_PROGRAM[m_category];
	if (m_tape_pos >= s_tape_bits[m_program] + SPLICE_BITS)
		m_tape_pos = 0;

	for (int i = 0; i < 4; i++)
		m_category_lamp[i] = (i == m_category) ? 1 : 0;
}

TIMER_CALLBACK_MEMBER(trivia_state::tape_bit)
{
	if (!m_tape_running)
		return;

	// 1 bit per cell, d7 first, 1 = mark. The unused end of the region reads as mark (idle).
	int const bit = BIT(m_tape[m_program * TAPE_SIZE + (m_tape_pos >> 3)], ~m_tape_pos & 7);

	m_uart->write_si(bit);

	std::copy(std::begin(m_trace) + 1, std::end(m_trace), std::begin(m_trace));
	m_trace[TRACE_BITS - 1] = bit;

	// endless loop
	if (++m_tape_pos >= s_tape_bits[m_program] + SPLICE_BITS)
	{
		m_tape_pos = 0;
	}
}

INPUT_CHANGED_MEMBER(trivia_state::category_button)
{
	// locked while a question is being written
	if (!newval || m_state == LOADING)
		return;

	m_category = (m_category + 1) & 3;
	select_program();
}


// received data

void trivia_state::data_available_w(int state)
{
	if (!state)
		return;

	u8 const data = m_uart->receive() & 0x7f;

	if (m_state == WAIT_QUESTION && data == CODE_QUESTION)
	{
		set_state(LOADING);
		return;
	}

	if (m_state != LOADING)
		return;

	if (data == CODE_QUESTION)
	{
		// next question before four answers have been seen
		if (m_answer)
			set_state(ASKING);
		else
			set_state(LOADING);
		return;
	}

	m_ram[m_ram_count] = data;
	if (m_ram_count < std::size(m_ram) - 1)
		m_ram_count++;

	if (m_answer)
	{
		if (data == CODE_NEWLINE && ++m_lines_after_answer == 4)
			set_state(ASKING);
	}
	else if (data == CODE_ANSWER_A || data == CODE_ANSWER_B || data == CODE_ANSWER_C || data == CODE_ANSWER_D)
		m_answer = data;
}

void trivia_state::set_state(u8 state)
{
	m_state = state;
	m_show_timer->adjust(attotime::never);
	if (state == PENALTY || (state == REVEAL && m_picked == m_answer))
	{
		m_beep->set_clock((state == PENALTY) ? BUZZER_HZ : CORRECT_HZ);
		m_beep->set_state(1);
	}
	else
		m_beep->set_state(0);

	if (state == GAME_END)
		m_end_time = machine().time();
	else if (state == IDLE || state == WAIT_QUESTION || state == LOADING)
	{
		m_ram_count = 0;
		m_lines_after_answer = 0;
		m_answer = 0;
		m_picked = 0;
	}
	else if (state == PENALTY)
		m_show_timer->adjust(attotime::from_msec(500 * (1 + BIT(m_conf->read(), 8, 2))));
	else if (state == REVEAL && m_picked != m_answer)
		m_show_timer->adjust(attotime::from_seconds(REVEAL_SECONDS));

	// The points fall until there is a right answer, then they go to the score one by one (guess)
	if (state == REVEAL && m_picked == m_answer)
		m_points_timer->adjust(attotime::from_hz(COLLECT_HZ), 0, attotime::from_hz(COLLECT_HZ));
	else if (state != ASKING && state != PENALTY)
		m_points_timer->adjust(attotime::never);
	else if (m_points_timer->expire().is_never() && m_time_points)
	{
		static constexpr u8 RATE[4] = { 4, 5, 8, 10 };
		attotime const step = attotime::from_hz(RATE[BIT(m_conf->read(), 6, 2)]);
		m_points_timer->adjust(step, 0, step);
	}

	update_motor();
}

void trivia_state::next_question()
{
	m_time_points = START_POINTS;
	set_state(WAIT_QUESTION);
}

void trivia_state::question_done()
{
	// a right answer, or no points left
	m_questions++;
	if (m_bonus)
	{
		if (m_picked == m_answer)
			next_question();
		else
			set_state(GAME_END);
	}
	else if (!game_over())
		next_question();
	else if (BIT(m_ratings, 2))
	{
		m_bonus = true;
		next_question();
	}
	else
		set_state(GAME_END);
}

bool trivia_state::game_over() const
{
	if (BIT(m_sw->read(), 0))
		return machine().time() >= m_time_limit;
	else
		return m_questions >= 1 + BIT(m_sw->read(), 1, 4);
}

void trivia_state::update_motor()
{
	// The tape runs on while the player thinks, which picks the next question at random
	switch (BIT(m_conf->read(), 11, 2))
	{
	case 0:  m_tape_running = m_state != IDLE && m_state != GAME_END; break;
	case 1:  m_tape_running = true; break;
	default: m_tape_running = m_state == WAIT_QUESTION || m_state == LOADING; break;
	}
}

INPUT_CHANGED_MEMBER(trivia_state::motor_changed)
{
	update_motor();
}

TIMER_CALLBACK_MEMBER(trivia_state::show_done)
{
	if (m_state == PENALTY)
	{
		if (m_bonus)
			set_state(GAME_END);
		else
			set_state(m_time_points ? ASKING : REVEAL); // choose again, if there is still time
	}
	else
		question_done();
}

TIMER_CALLBACK_MEMBER(trivia_state::count_points)
{
	if (m_time_points)
	{
		m_time_points--;
		if (m_state == REVEAL)
		{
			// three 74192 decimal counters, so 999 is followed by 0
			m_score = (m_score + 1) % 1000;
			u16 const jumpers = m_jumpers->read();
			for (int i = 0; i < 3; i++)
			{
				if (m_score / 100 == BIT(jumpers, i * 4, 4))
					m_ratings |= 1 << i;
			}
		}
	}

	if (!m_time_points)
	{
		m_points_timer->adjust(attotime::never);
		if (m_state == REVEAL)
		{
			m_beep->set_state(0);
			m_show_timer->adjust(attotime::from_seconds(REVEAL_SECONDS));
		}
		else if (m_state == ASKING)
		{
			m_picked = 0;
			set_state(REVEAL);
		}
	}
}


// game

INPUT_CHANGED_MEMBER(trivia_state::coin_inserted)
{
	if (newval)
		m_coin = true;
}

INPUT_CHANGED_MEMBER(trivia_state::start_button)
{
	if (!newval || (m_state != IDLE && m_state != GAME_END) || !m_coin)
		return;

	m_coin = false;
	m_score = 0;
	m_ratings = 0;
	m_questions = 0;
	m_bonus = false;
	m_time_limit = machine().time() + attotime::from_seconds(15 * (1 + BIT(m_sw->read(), 1, 4)));
	next_question();
}

INPUT_CHANGED_MEMBER(trivia_state::answer_button)
{
	if (!newval || m_state != ASKING)
		return;

	m_picked = 0x40 | (1 << param);
	if (m_picked != m_answer)
	{
		m_score -= std::min<u16>(m_score, PENALTY_POINTS); // that it stops at 0 is a guess
		set_state(PENALTY);
		return;
	}

	set_state(REVEAL);
}


// video

void trivia_state::palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t::black());
	palette.set_pen_color(1, rgb_t::white());
	palette.set_pen_color(2, rgb_t(0xff, 0xe0, 0x00)); // tape diagnostic only
}

// One scan line of one character. The 2513 gives 8 lines a character, the first of them blank.
void trivia_state::draw_dots(bitmap_ind16 &bitmap, const rectangle &cliprect, int x, int y, u8 code, unsigned row, unsigned width, u16 pen) const
{
	u8 const dots = m_chargen[((code & 0x3f) << 3) | row];
	for (int dx = 0; dx < 5 * width; dx++)
	{
		if (BIT(dots, 4 - dx / width) && cliprect.contains(x + dx, y))
			bitmap.pix(y, x + dx) ^= pen; // dark on the white bar
	}
}

u8 trivia_state::instruction_char(offs_t offset) const
{
	return ((m_proms[0x000 + offset] & 0x0f) << 2) | BIT(m_proms[0x100 + offset], 2, 2); // A4, B4
}

u8 trivia_state::message_char(offs_t offset) const
{
	return (m_proms[0x200 + offset] & 0x0f) | ((m_proms[0x300 + offset] & 0x03) << 4); // C4, D4
}

void trivia_state::draw_number(bitmap_ind16 &bitmap, const rectangle &cliprect, int y, unsigned row, int number) const
{
	// in the columns marked by d2 of the PROM at D4, one character later
	for (int col = COLS - 2; col >= 0; col--)
	{
		if (BIT(m_proms[0x300 + col], 2) && !BIT(col, 0))
		{
			draw_dots(bitmap, cliprect, LEFT + (col + 1) * CHAR_WIDTH, y, 0x30 | (number % 10), row, 2);
			number /= 10;
		}
	}
}

void trivia_state::question_page(u8 (&page)[PAGE_LINES * COLS]) const
{
	// The question has the first four lines. The code that ends it moves on to the fifth, where answer A goes.
	int col = 0, line = 0;
	bool answers = false;

	std::fill(std::begin(page), std::end(page), 0x20);
	for (int i = 0; i < m_ram_count; i++)
	{
		u8 const data = m_ram[i];
		if (data >= 0x40)
		{
			col = 0;
			if (data == m_answer && !answers)
			{
				answers = true;
				line = PAGE_LINES / 2;
			}
			else
				line++;
		}
		else if (col < COLS && line < (answers ? PAGE_LINES : PAGE_LINES / 2))
			page[line * COLS + col++] = data;
	}
}

u32 trivia_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	bitmap.fill(0, cliprect);

	bool const playing = m_state != IDLE && m_state != GAME_END;

	// comments appear under the score
	int comment = -1;
	if (m_state == PENALTY)
		comment = MSG_WRONG;
	else if (m_state == REVEAL && m_picked == m_answer)
		comment = MSG_CORRECT;
	else if (playing && m_bonus)
		comment = MSG_BONUS;
	else if (m_state == GAME_END)
		comment = BIT(m_ratings, 1) ? MSG_GENIUS : BIT(m_ratings, 0) ? MSG_INTELLECTUAL : MSG_TURKEY;

	// white bar over the right answer at the end of a question
	int bar = -1;
	if ((m_state == REVEAL || m_state == GAME_END) && !m_time_points && m_answer)
		bar = PAGE_LINES / 2 + ((m_answer == CODE_ANSWER_A) ? 0 : (m_answer == CODE_ANSWER_B) ? 1 : (m_answer == CODE_ANSWER_C) ? 2 : 3);

	// question, or between games the last question taking turns with the instructions
	u8 page[PAGE_LINES * COLS];
	question_page(page);
	bool instructions = m_state == IDLE;
	int scan = PAGE_LINES * STRIP_HEIGHT * 2; // the new page comes in from the top, down to this line
	if (m_state == GAME_END)
	{
		s64 const elapsed = (machine().time() - m_end_time).as_ticks(1000) - LAST_QUESTION_MS;
		if (elapsed >= 0)
		{
			s64 const phase = elapsed % (2 * (SCAN_MS + SCAN_HOLD_MS));
			instructions = phase < SCAN_MS + SCAN_HOLD_MS;
			scan = std::min<int>(scan, (phase % (SCAN_MS + SCAN_HOLD_MS)) * scan / SCAN_MS);
		}
	}

	// The PROM at E3 lays out the screen, from top to bottom, in 32 strips of 8 lines
	for (int y = cliprect.min_y; y <= cliprect.max_y; y++)
	{
		unsigned const strip = (y / STRIP_HEIGHT) & 0x1f;
		unsigned const row = y % STRIP_HEIGHT;
		u8 const layout = m_proms[0x400 + strip];
		if (!BIT(layout, 7))
			continue;

		bool const lower = BIT(strip, 4); // the score is in the upper half, the time points in the lower half
		switch (BIT(layout, 5, 2))
		{
		case 0: // stars
			for (int col = 0; col < COLS; col++)
				draw_dots(bitmap, cliprect, LEFT + col * CHAR_WIDTH, y, '*', row);
			break;

		case 1: // digits, d4 = double height, over two strips
			{
				bool const second = BIT(m_proms[0x400 + ((strip - 1) & 0x1f)], 4);
				draw_number(bitmap, cliprect, y, BIT(layout, 4) ? ((second ? STRIP_HEIGHT : 0) + row) / 2 : row, lower ? m_time_points : m_score);
			}
			break;

		case 2: // message PROMs, d3 = heading, d2 = comment
			{
				int const line = BIT(layout, 3) ? (lower ? MSG_TIME_POINTS : MSG_GAME_END) : BIT(layout, 2) ? comment : -1;
				if (line < 0)
					break;

				// "GAME END  TRIVIA SCORE  GAME END", only the middle of it during a game
				bool const middle = line == MSG_GAME_END && playing;
				for (int col = middle ? 10 : 0; col < (middle ? 22 : COLS); col++)
					draw_dots(bitmap, cliprect, LEFT + col * CHAR_WIDTH, y, message_char(line * COLS + col), row);
			}
			break;

		case 3: // question and answers, or instructions
			{
				unsigned const line = ((strip >> 1) - PAGE_LINES / 2) % PAGE_LINES;
				bool const from_prom = (line * STRIP_HEIGHT * 2 + row < scan) == instructions;
				if (!from_prom && BIT(layout, 1) && line == bar) // d1 = answers
				{
					rectangle white(LEFT - 2, LEFT + COLS * CHAR_WIDTH - 1, y, y);
					white &= cliprect;
					if (!white.empty())
						bitmap.fill(1, white);
				}
				for (int col = 0; col < COLS; col++)
				{
					offs_t const offset = line * COLS + col;
					draw_dots(bitmap, cliprect, LEFT + col * CHAR_WIDTH, y, from_prom ? instruction_char(offset) : page[offset], row);
				}
			}
			break;
		}
	}

	// diagnostic, not part of the game: tape motor and signal
	if (BIT(m_conf->read(), 10))
	{
		static constexpr int TEXT_Y = 234, TRACE_Y = 249, TRACE_HEIGHT = 6;

		int x0 = LEFT;
		for (const char *text = m_tape_running ? "TAPE RUNNING" : "TAPE STOPPED"; *text; text++, x0 += CHAR_WIDTH)
			for (int row = 0; row < 8; row++)
				draw_dots(bitmap, cliprect, x0, TEXT_Y + row, *text, row, 1, 2);

		for (int x = 0; x < TRACE_BITS * 2; x++)
		{
			int const now = m_trace[x / 2], before = m_trace[(x ? x - 1 : x) / 2];
			for (int y = TRACE_Y; y <= TRACE_Y + TRACE_HEIGHT; y++)
				if ((y == (now ? TRACE_Y : TRACE_Y + TRACE_HEIGHT) || now != before) && cliprect.contains(x, y))
					bitmap.pix(y, x) = 2;
		}
	}

	return 0;
}


static INPUT_PORTS_START( trivia )
	PORT_START("IN0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_NAME("Answer A") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::answer_button), 0)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_NAME("Answer B") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::answer_button), 1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_NAME("Answer C") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::answer_button), 2)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_NAME("Answer D") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::answer_button), 3)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_NAME("Category Select") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::category_button), 0)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_START1 )  PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::start_button), 0)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_COIN1 )   PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::coin_inserted), 0)

	PORT_START("SW")    // set for 120 seconds when shipped
	PORT_DIPNAME( 0x01, 0x01, "Game Length Set By" ) PORT_DIPLOCATION("2R:1")
	PORT_DIPSETTING(    0x00, "Questions" )
	PORT_DIPSETTING(    0x01, "Time" )
	PORT_DIPNAME( 0x1e, 0x0e, "Game Length" ) PORT_DIPLOCATION("2R:2,3,4,5")
	PORT_DIPSETTING(    0x0a, "6 questions / 90 seconds" )
	PORT_DIPSETTING(    0x0c, "7 questions / 105 seconds" )
	PORT_DIPSETTING(    0x0e, "8 questions / 120 seconds" )
	PORT_DIPSETTING(    0x10, "9 questions / 135 seconds" )
	PORT_DIPSETTING(    0x12, "10 questions / 150 seconds" )
	PORT_DIPSETTING(    0x14, "11 questions / 165 seconds" )
	PORT_DIPSETTING(    0x16, "12 questions / 180 seconds" )
	PORT_DIPSETTING(    0x18, "13 questions / 195 seconds" )
	PORT_DIPSETTING(    0x1a, "14 questions / 210 seconds" )
	PORT_DIPSETTING(    0x1c, "15 questions / 225 seconds" )
	PORT_DIPSETTING(    0x1e, "16 questions / 240 seconds" )
	PORT_DIPUNKNOWN_DIPLOC( 0x20, 0x00, "2R:6" )    // 6 to 8 are not in the manual
	PORT_DIPUNKNOWN_DIPLOC( 0x40, 0x00, "2R:7" )
	PORT_DIPUNKNOWN_DIPLOC( 0x80, 0x00, "2R:8" )

	PORT_START("JUMPERS")   // wires from I, G and B to one of 9 numbered pads at 4M
	PORT_CONFNAME( 0x00f, 0x005, "Score For Intellectual" )
	PORT_CONFSETTING(     0x001, "100" )
	PORT_CONFSETTING(     0x002, "200" )
	PORT_CONFSETTING(     0x003, "300" )
	PORT_CONFSETTING(     0x004, "400" )
	PORT_CONFSETTING(     0x005, "500" )
	PORT_CONFSETTING(     0x006, "600" )
	PORT_CONFSETTING(     0x007, "700" )
	PORT_CONFSETTING(     0x008, "800" )
	PORT_CONFSETTING(     0x009, "900" )
	PORT_CONFNAME( 0x0f0, 0x070, "Score For Genius" )
	PORT_CONFSETTING(     0x010, "100" )
	PORT_CONFSETTING(     0x020, "200" )
	PORT_CONFSETTING(     0x030, "300" )
	PORT_CONFSETTING(     0x040, "400" )
	PORT_CONFSETTING(     0x050, "500" )
	PORT_CONFSETTING(     0x060, "600" )
	PORT_CONFSETTING(     0x070, "700" )
	PORT_CONFSETTING(     0x080, "800" )
	PORT_CONFSETTING(     0x090, "900" )
	PORT_CONFNAME( 0xf00, 0x800, "Score For Bonus Play" )
	PORT_CONFSETTING(     0x100, "100" )
	PORT_CONFSETTING(     0x200, "200" )
	PORT_CONFSETTING(     0x300, "300" )
	PORT_CONFSETTING(     0x400, "400" )
	PORT_CONFSETTING(     0x500, "500" )
	PORT_CONFSETTING(     0x600, "600" )
	PORT_CONFSETTING(     0x700, "700" )
	PORT_CONFSETTING(     0x800, "800" )
	PORT_CONFSETTING(     0x900, "900" )

	PORT_START("CONF")
	PORT_CONFNAME( 0x1800, 0x0000, "Diagnostic: Tape Motor" ) PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(trivia_state::motor_changed), 0)
	PORT_CONFSETTING(      0x0000, "Runs During A Game (normal)" )
	PORT_CONFSETTING(      0x1000, "Stops While A Question Is Shown" )
	PORT_CONFSETTING(      0x0800, "Always Runs" )
	PORT_CONFNAME( 0x0c0, 0x0c0, "Time Points Lost Per Second (guess)" )
	PORT_CONFSETTING(     0x000, "4" )
	PORT_CONFSETTING(     0x040, "5" )
	PORT_CONFSETTING(     0x080, "8" )
	PORT_CONFSETTING(     0x0c0, "10" )
	PORT_CONFNAME( 0x300, 0x200, "Buzzer Time (guess)" )
	PORT_CONFSETTING(     0x000, "0.5 seconds" )
	PORT_CONFSETTING(     0x100, "1 second" )
	PORT_CONFSETTING(     0x200, "1.5 seconds" )
	PORT_CONFSETTING(     0x300, "2 seconds" )
	PORT_CONFNAME( 0x400, 0x000, "Diagnostic: Show Tape Status And Signal" )
	PORT_CONFSETTING(     0x000, DEF_STR( Off ) )
	PORT_CONFSETTING(     0x400, DEF_STR( On ) )
INPUT_PORTS_END


void trivia_state::trivia(machine_config &config)
{
	AY51013(config, m_uart);
	m_uart->set_auto_rdav(true);
	m_uart->write_dav_callback().set(FUNC(trivia_state::data_available_w));


	// placeholder, real video timing is not known
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_refresh_hz(60);
	screen.set_size(WIDTH, HEIGHT);
	screen.set_visarea_full();
	screen.set_screen_update(FUNC(trivia_state::screen_update));
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(trivia_state::palette), 3);

	config.set_default_layout(layout_rmtrivia);

	SPEAKER(config, "mono").front_center();
	BEEP(config, m_beep, BUZZER_HZ).add_route(ALL_OUTPUTS, "mono", 0.25);
}


/***************************************************************************

 Game driver(s)

 ***************************************************************************/


ROM_START( vollyrmt )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ramtek2.e0",     0x0000, 0x0020, CRC(205bf9a1) SHA1(3014d226d8afebc6a52e5adb84f1846dd1c0b01c) )
ROM_END

ROM_START( hockyrmt )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ramtek5.g9",     0x0000, 0x0020, CRC(205bf9a1) SHA1(3014d226d8afebc6a52e5adb84f1846dd1c0b01c) )
ROM_END

ROM_START( soccrrmt )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ramtek3.g8",     0x0000, 0x0020, CRC(f14416f8) SHA1(413f051c73f05c3c5c2ec1dd8620e03c43835e10) )
	ROM_LOAD( "ramtek3.b3",     0x0000, 0x0020, CRC(205bf9a1) SHA1(3014d226d8afebc6a52e5adb84f1846dd1c0b01c) )
ROM_END

ROM_START( wipeormt )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ramtek6.a4",     0x0000, 0x0020, CRC(205bf9a1) SHA1(3014d226d8afebc6a52e5adb84f1846dd1c0b01c) )
	ROM_LOAD( "ramtek6.g7",     0x0000, 0x0020, CRC(215437e1) SHA1(635f98d8a890b3ddb72a2f764ef007b5f40fcd7f) )
ROM_END

// The board number for Clean Sweep is 501082, and the letter to the right would be the revision letter (A, B, C, D).
// Ramtek had revisions A, B, C, D, noted with a sticker that shows the letter for each specific revision.
// Revisions A,B,C have been dumped and rom content is the same (only diff is the location of some chips on the rev B pcb)
ROM_START( cleanswp )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "501075.c6",     0x0000, 0x0020, CRC(be02b5f5) SHA1(f1c616a73c6c2915ea3d0252543b0806704ab2e9) )   // shape of paddle
	ROM_LOAD( "501076.d7",     0x0000, 0x0020, CRC(be40b153) SHA1(07fb64ea8caee601e3e3bd6c69beea619dd0489d) )   // ball control memory
	ROM_LOAD( "501074.k3",     0x0000, 0x0020, CRC(515a34ba) SHA1(471ca9d99851591ff11a87d18b88871edd7fd268) )   // number character generation
ROM_END

ROM_START( bballrmt )
	ROM_REGION( 0x10000, "maincpu", ROMREGION_ERASE00 )

	ROM_REGION( 0x0020, "roms", ROMREGION_ERASE00 )
	ROM_LOAD( "ramtek.a1",     0x0000, 0x0020, CRC(3d505672) SHA1(aba7d80f97f2a1584ffee4e3bde2501b267e071b) )
	ROM_LOAD( "ramtek.a3",     0x0000, 0x0020, CRC(bb2c75a0) SHA1(809d48dfdc966c3aff7498b0c866707796dc646b) )
	ROM_LOAD( "ramtek.a4",     0x0000, 0x0020, CRC(3e449889) SHA1(ddba70b0e9721b60f4846397517b59e900be9dc6) )
	ROM_LOAD( "ramtek.f8",     0x0000, 0x0020, CRC(205bf9a1) SHA1(3014d226d8afebc6a52e5adb84f1846dd1c0b01c) )
	ROM_LOAD( "ramtek.h1",     0x0000, 0x0020, CRC(5d13db19) SHA1(384822aaf55423c7c8736d86c6376f3eab44a5a3) )
	ROM_LOAD( "ramtek.h2",     0x0000, 0x0020, CRC(24d8716c) SHA1(152dae056ced91723059f2debfd0e132383a80c6) )
	ROM_LOAD( "ramtek.h6",     0x0000, 0x0020, CRC(0ead8f9f) SHA1(d84a203221e3bd669ed301643450c6f86bf0f790) )
	ROM_LOAD( "ramtek.h7",     0x0000, 0x0020, CRC(cd19c9ff) SHA1(d9867db0b1b1023d9fb6440b9d20f8417e1da6a7) )
	ROM_LOAD( "ramtek.j9",     0x0000, 0x0020, CRC(4b86eb32) SHA1(07823d59d658911ba4b96ceb87e1f8dc7b27180d) )
	ROM_LOAD( "ramtek.j10",    0x0000, 0x0020, CRC(9e825d0c) SHA1(20c18d152d0b9135cd1fefd62b8bf58d03023529) )
ROM_END

// Knockout - believed to be Knockout - XTAL is 10.733 MHz
/* contains 4 proms (soldered in) labelled :
5H - 55030604
9C - 500399
4B - 550306-02
3B - 550306-03
2B - 550306-01 */

/***************************************************************************

Ramtek Trivia

Board is discrete logic.  Reads questions from 8-track tapes.

Contains the following PROMS:

550549-1.A4  MMI      6301-1 256x4
550549-2.B4  MMI      6301-1 256x4
550549-3.C4  MMI      6301-1 256x4
550549-4.D4  MMI      6301-1 256x4
550548.E3    Intersil IM5610 32x8

Other components of note:

1 10.7330Mhz crystal
1 AY-5-1013A UART
1 Signetics 2513N CM2140 character generator
2 2101 Static RAMs (256x4)

A4 and B4 hold the instructions and C4 and D4 the messages, 8 lines of 32 characters each.
E3 holds the screen layout, one byte for each 8 scan lines (from its contents, not traced):
    d7 = display on
    d6-d5 = source: 0 asterisks, 1 digits, 2 messages, 3 question or instructions
    d4 = double size, d3 = heading, d2 = message, d1 = answers, d0 = unknown

On the PCB:
    550549-2.B4 has data bits 0 and 1 not connected.
    550549-4.D4 has data bit 3 not connected

***************************************************************************/

/*
  The tape files hold the four programs of one cartridge, as the bits received by the UART:
  400 baud, d7 first, 1 = mark (4800Hz), 0 = space (6400Hz). 8 data bits, d7 always 1.
    0x00-0x3f = 2513 character, 0x60 = start of question, 0x50 = new line,
    0x41/42/44/48 = end of question, correct answer is A/B/C/D
  They were decoded from audio recordings and are marked BAD_DUMP because damaged parts were
  combined from several readings. Two questions have answers lettered A, B, C, C on the tape.

  The rules come from the operator's manual, the light-up panel and the message PROMs.
  Points speed, sound pitches and buzzer length are guesses.

  More about the hardware and the tape: https://www.andysarcade.net/personal/ramtek_trivia/index.htm

  TODO:
  - emulate the board: tone detector, control logic, video, sound, coin and score
  - unknown: DIP switches 6 to 8, tilt switch, d0 of the PROM at E3
  - tape image device
*/

ROM_START( trivia )
	ROM_REGION( 0x0420, "proms", 0 )
	ROM_LOAD( "550549-1.a4",    0x0000, 0x0100, CRC(89a2dcc8) SHA1(688f8d916d6ade0ffeeaf8d2900db45eb27abe8c) )
	ROM_LOAD( "550549-2.b4",    0x0100, 0x0100, CRC(2405b7a5) SHA1(1e9e658815ae2e31f97cd41861d0fcf415c12963) )
	ROM_LOAD( "550549-3.c4",    0x0200, 0x0100, CRC(496d5e6a) SHA1(fca17f1710169dff98536d13d80f76060860caf5) )
	ROM_LOAD( "550549-4.d4",    0x0300, 0x0100, CRC(6dbc83e9) SHA1(8a4f211cb12e5a5244d213c20a4e2df6288abcab) )
	ROM_LOAD( "550548.e3",      0x0400, 0x0020, CRC(2b7c6a5e) SHA1(943cc3901c651bfe5bf11a40c27801952731b6de) )

	// 2513N CM2140 is a standard part, not dumped from this board
	ROM_REGION( 0x0200, "chargen", 0 )
	ROM_LOAD( "s2513.a2",       0x0000, 0x0200, CRC(a7e567fc) SHA1(b18aae0a2d4f92f5a7e22640719bbc4652f3f4ee) )

	ROM_REGION( 0x40000, "tape", ROMREGION_ERASEFF )
	ROM_LOAD( "trivia_p1.bit",         0x00000, 0xaf1b, BAD_DUMP CRC(3a62e4bc) SHA1(3e49a6d157343f3721b0dc34c062671380122a54) )
	ROM_LOAD( "trivia_p2.bit",         0x10000, 0xaf1b, BAD_DUMP CRC(dd973b2e) SHA1(57fefef8b503c667fb2b986e8fcfe7cf22c52e70) )
	ROM_LOAD( "trivia_p3.bit",         0x20000, 0xaf1b, BAD_DUMP CRC(c5c2e418) SHA1(61c46283934b2efc2bc13709f36926bf6acff03d) )
	ROM_LOAD( "trivia_p4.bit",         0x30000, 0xaf1a, BAD_DUMP CRC(d4e41d54) SHA1(0878f5d391851d3c6af17c156bdc933984150e6a) )
ROM_END

} // anonymous namespace


GAME( 1973, vollyrmt,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Volly (Ramtek)",    MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1973, hockyrmt,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Hockey (Ramtek)",   MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1973, soccrrmt,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Soccer (Ramtek)",   MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1974, wipeormt,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Wipeout (Ramtek)",  MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1974, cleanswp,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Clean Sweep",       MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1974, bballrmt,  0, ramtek, 0, ramtek_state, empty_init, ROT0, "Ramtek", "Baseball (Ramtek)", MACHINE_NO_SOUND | MACHINE_NOT_WORKING )
GAME( 1975, trivia,    0, trivia, trivia, trivia_state, empty_init, ROT0, "Ramtek", "Trivia (Rev B)", MACHINE_IMPERFECT_SOUND | MACHINE_NOT_WORKING | MACHINE_SUPPORTS_SAVE )
