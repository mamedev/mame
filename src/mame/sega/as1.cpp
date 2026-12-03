// license:BSD-3-Clause
// copyright-holders:Aaron Giles, OM3GAZX
/***************************************************************************

    Sega AS-1 motion simulator hardware
    Sega System Multi 32-based

****************************************************************************

	System 32 base by Aaron Giles.
	AS-1 emulation by OM3GAZX.

    Games on this hardware
    An "X" indicates that part is dumped/preserved.
	Dates were taken from Sega Retro's page on the AS-1.
	[https://segaretro.org/AS-1]

    TITLE                                         ROM    DISC

    Sega SuperCoaster (prototype, 1992)
    Muggo! (1992)                                  X
    Scramble Training (1993?)                      X
    Michael Jackson's Scramble Training (1993)     X       X
    Megalopolis: Tokyo City Battle (1994)          X

    Note on Michael Jackson's Scramble Training: the CHD was crafted from the
    recovered master tape sent to Sega of Europe in 1995. It contains the full
    contents that would've been on a pressed laserdisc shipped with the unit
    and game.

	NOTES:
    Michael Jackson's Scramble Training and Scramble Training are two different
    revisions: the latter doesn't feature Jackson's endorsement.
	Sega SuperCoaster was a tech demo showcased with prototype AS-1 units 
	and was most likely never intended to be a full release.
	Muggo! was repurposed for a different, much cheaper and widespread motion
	simulator known as the "Venture S-2". It was retitled to "Muggo's Revenge".

*/

#include "emu.h"
#include "segas32.h"

#include "machine/clock.h"
#include "machine/eepromser.h"
#include "machine/i8251.h"
#include "machine/ldv4200hle.h"

#include "speaker.h"

#include <algorithm>
#include <iterator>

#include "as1.lh"

namespace {

// The AS-1 communication board is reached through the second USART (8E2 framing).
// The controller sends a poll byte 0-5 and stores each reply in a status table;
// poll 5 is a self-test whose reply must be zero. Other bytes are commands, which are acknowledged.
class sega_as1_commboard_device : public device_t, public device_serial_interface
{
public:
	sega_as1_commboard_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	auto txd_handler() { return m_txd.bind(); }
	auto poll_callback() { return m_poll.bind(); }
	void set_serial_rate(uint32_t rate) { m_serial_rate = rate; }
	using device_serial_interface::rx_w;

protected:
	virtual void device_start() override ATTR_COLD
	{
		save_item(NAME(m_queue));
		save_item(NAME(m_queue_head));
		save_item(NAME(m_queue_count));
		save_item(NAME(m_replying));
	}

	virtual void device_reset() override ATTR_COLD
	{
		set_data_frame(1, 8, PARITY_EVEN, STOP_BITS_2);
		set_tra_rate(attotime::from_hz(m_serial_rate));
		set_rcv_rate(attotime::from_hz(m_serial_rate));
		std::fill_n(m_queue, std::size(m_queue), 0);
		m_queue_head = m_queue_count = 0;
		m_replying = false;
		m_txd(1);
	}

	virtual void rcv_complete() override
	{
		receive_register_extract();
		uint8_t const request = get_received_char();
		// Polls 0-3 report the players' inputs, poll 4 is the status (provisionally always 0xff) and the self-test (5) must read zero.
		uint8_t const reply = (request <= 3) ? m_poll(request) : (request == 4) ? 0xff : 0x00;
		if (m_queue_count < std::size(m_queue))
			m_queue[(m_queue_head + m_queue_count++) % std::size(m_queue)] = reply;
		else
			logerror("%s: AS-1 communication board reply queue overflow for request %02x\n", machine().describe_context(), request);
		send_next();
	}

	virtual void tra_complete() override
	{
		m_replying = false;
		send_next();
	}

	virtual void tra_callback() override
	{
		m_txd(transmit_register_get_data_bit());
	}

private:
	void send_next()
	{
		if (m_replying || !m_queue_count)
			return;
		m_replying = true;
		transmit_register_setup(m_queue[m_queue_head]);
		m_queue_head = (m_queue_head + 1) % std::size(m_queue);
		m_queue_count--;
	}

	devcb_write_line m_txd;
	devcb_read8 m_poll;
	uint32_t m_serial_rate;
	uint8_t m_queue[16];
	uint8_t m_queue_head;
	uint8_t m_queue_count;
	bool m_replying;
};

DEFINE_DEVICE_TYPE_PRIVATE(SEGA_AS1_COMMBOARD, sega_as1_commboard_device, sega_as1_commboard_device, "segas32_as1_commboard", "Sega AS-1 Communication Board (HLE)")

sega_as1_commboard_device::sega_as1_commboard_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, SEGA_AS1_COMMBOARD, tag, owner, clock)
	, device_serial_interface(mconfig, *this)
	, m_txd(*this)
	, m_poll(*this, 0xff)
	, m_serial_rate(9600)
{
}

class sega_as1_state : public sega_multi32_state
{
public:
	sega_as1_state(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	void as1_map(address_map &map) ATTR_COLD;
	void as1_videoram_w(offs_t offset, uint16_t data, uint16_t mem_mask = ~0);
	void update_overlay_clip();
	uint8_t external_inputs_r(offs_t offset);
	uint8_t interlocks_r(offs_t offset);
	uint8_t floor_mats_r();
	uint8_t player_poll_r(offs_t offset) { return m_players[offset]->read(); }
	bool ldp_control_active();
	bool game_mode_active();
	uint8_t menu_select_workaround(uint8_t menu);
	uint32_t screen_update_overlay(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect);
	template <uint32_t Which> void uart_w(offs_t offset, uint8_t data);

	required_ioport m_menu;
	required_ioport m_options;
	required_ioport m_start;
	required_ioport_array<4> m_players;
	required_device_array<i8251_device, 2> m_uart;
	required_device<pioneer_ldv8000hle_device> m_player;
};

DEFINE_DEVICE_TYPE_PRIVATE(SEGA_AS1_DEVICE, sega_as1_state, sega_as1_state, "segas32_pcb_as1", "Sega AS-1 Multi 32 PCB")

sega_as1_state::sega_as1_state(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: sega_multi32_state(mconfig, SEGA_AS1_DEVICE, tag, owner, clock)
	, m_menu(*this, "AS1_MENU")
	, m_options(*this, "AS1_CONFIG")
	, m_start(*this, "AS1_START")
	, m_players(*this, "PLAYERS%u", 0U)
	, m_uart(*this, "uart%u", 0U)
	, m_player(*this, "ldp")
{
}

void sega_as1_state::update_overlay_clip()
{
	int const width = BIT(m_videoram[0x1ff00/2], 15) ? 52*8 : 40*8;
	m_player->set_overlay_clip(0, width - 1, 0, 28*8 - 1);
}

void sega_as1_state::as1_videoram_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	uint16_t const old = m_videoram[offset];
	bool const mode_changed = offset == 0x1ff00/2 && BIT((old ^ data) & mem_mask, 15);
	if (mode_changed)
		m_player->screen().update_partial(m_player->screen().vpos());
	videoram_w(offset, data, mem_mask);
	if (mode_changed)
		update_overlay_clip();
}

// The System 32 video code uses the operator screen for its overlay-sized visible area.
uint32_t sega_as1_state::screen_update_overlay(screen_device &screen, bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	int const width = BIT(m_videoram[0x1ff00/2], 15) ? 52*8 : 40*8;
	rectangle clip(cliprect);
	clip &= rectangle(0, width - 1, 0, 28*8 - 1);
	multi32_update(*m_screen, bitmap, clip, 1);

	// Black is the transparent colour
	for (int y = clip.top(); y <= clip.bottom(); y++)
	{
		uint32_t *dst = &bitmap.pix(y);
		for (int x = clip.left(); x <= clip.right(); x++)
			dst[x] = (dst[x] & 0x00ffffff) ? (dst[x] | 0xff000000) : 0;
	}
	return 0;
}

void sega_as1_state::as1_map(address_map &map)
{
	multi32_map(map);
	map(0x300000, 0x31ffff).mirror(0x0e0000).w(FUNC(sega_as1_state::as1_videoram_w));
	map(0x800000, 0x80000b).umask32(0x00ff00ff).r(FUNC(sega_as1_state::external_inputs_r));
	map(0x800100, 0x800103).umask32(0x00ff00ff).r(FUNC(sega_as1_state::interlocks_r));
	map(0x800104, 0x800109).umask32(0x00ff00ff).r(FUNC(sega_as1_state::floor_mats_r));
	map(0x800200, 0x800203).umask32(0x00ff00ff).r(m_uart[0], FUNC(i8251_device::read)).w(FUNC(sega_as1_state::uart_w<0>));
	map(0x800300, 0x800303).umask32(0x00ff00ff).r(m_uart[1], FUNC(i8251_device::read)).w(FUNC(sega_as1_state::uart_w<1>));
}

uint8_t sega_as1_state::external_inputs_r(offs_t offset)
{
	uint8_t const data = m_s32comm->share_r(offset);
	switch (offset)
	{
	case 0: return (data & 0xfc) | 0x01 | (m_start->read() & 0x02); // emergency stop circuit inactive; Start button
	case 1: return data | 0x1c; // cabin emergency stop and step mat switches inactive
	case 4: // shutdown input inactive
	{
		uint8_t menu = m_menu->read() & 0x17;
		if (BIT(m_options->read(), 0))
			menu = menu_select_workaround(menu);
		return (data & 0xe0) | 0x08 | menu;
	}
	default: return data;
	}
}

// HACK: firmware-dependent polarity compensation until the actual operator interface is understood.
uint8_t sega_as1_state::menu_select_workaround(uint8_t menu)
{
	if (ldp_control_active() || game_mode_active())
		menu ^= 0x04;
	return menu;
}

// LDP CONTROL's task table has 0x80-byte entries at 0x204000, with the handler pointer at +2.
bool sega_as1_state::ldp_control_active()
{
	address_space &space = maincpu()->space(AS_PROGRAM);
	for (offs_t task = 0x204000; task < 0x204000 + 0x40 * 0x80; task += 0x80)
	{
		if (space.read_word(task) && space.read_dword_unaligned(task + 2) == 0x1f312)
			return true;
	}
	return false;
}

// True while the firmware is outside every test/privileged mode (70B0 and 7122 are both zero).
bool sega_as1_state::game_mode_active()
{
	address_space &space = maincpu()->space(AS_PROGRAM);
	return !space.read_word(0x20f0b0) && !space.read_word(0x20f122);
}

uint8_t sega_as1_state::interlocks_r(offs_t offset)
{
	uint8_t const data = m_s32comm->share_r(0x80 + offset);
	// Idle levels the monitor routine (0x1BD38) expects: no oil warnings, pump sequencer
	// feedback released, and the other protective inputs inactive.
	return offset == 1 ? data | 0x3b : 0xca;
}

// Floor mat switches 1-8 (and the unused word after them) idle high: nobody is seated.
uint8_t sega_as1_state::floor_mats_r()
{
	return 0xff;
}

template <uint32_t Which>
void sega_as1_state::uart_w(offs_t offset, uint8_t data)
{
	if (!offset && !machine().side_effects_disabled())
		logerror("%s: AS-1 USART %u data write %02X\n", machine().describe_context(), Which, data);
	m_uart[Which]->write(offset, data);
}

void sega_as1_state::device_add_mconfig(machine_config &config)
{
	sega_multi32_state::device_add_mconfig(config);
	m_maincpu->set_addrmap(AS_PROGRAM, &sega_as1_state::as1_map);

	// Both speakers belong to the game display, not the operator monitor.
	SPEAKER(config.replace(), "sleft").front_left();
	SPEAKER(config.replace(), "sright").front_right();

	I8251(config, m_uart[0], 0);
	I8251(config, m_uart[1], 0);

	// The AS-1 appears to use an LD-V8000. According to Phil Bennett, it is a "clone" of LD-V4200.
	PIONEER_LDV8000HLE(config, m_player);
	m_player->set_serial_rate(9600);

	// Polls USART once each frame
	m_player->set_reply_delay(attotime::from_msec(20));

	// AS-1 plays the video with swapped reds and blues. I'm guessing those mysterious Register H commands
	// swap them? The LD-V8000 manual doesn't mention such a thing.
	m_player->set_swap_red_blue(true);

	// The game graphics are overlaid on top of the 16:9 laserdisc video.
	config.device_remove("screen2");
	screen_device &gamescreen(SCREEN(config, "gamescreen"));
	m_player->set_screen("gamescreen");
	gamescreen.set_video_attributes(VIDEO_SELF_RENDER);
	gamescreen.set_raw(XTAL(14'318'181)*2, 910, 0, 704, 525, 44, 524);
	gamescreen.set_screen_update(m_player, FUNC(laserdisc_device::screen_update));
	gamescreen.set_physical_aspect(16, 9);
	m_player->set_overlay(52*8, 28*8, FUNC(sega_as1_state::screen_update_overlay));
	config.set_default_layout(layout_as1);

	m_player->add_route(0, "sleft", 0.4);
	m_player->add_route(1, "sright", 0.4);
	m_uart[0]->txd_handler().set(m_player, FUNC(pioneer_ldv4200hle_device::rx_w));
	m_player->serial_tx().set(m_uart[0], FUNC(i8251_device::write_rxd));

	sega_as1_commboard_device &commboard(SEGA_AS1_COMMBOARD(config, "commboard"));
	m_uart[1]->txd_handler().set(commboard, FUNC(sega_as1_commboard_device::rx_w));
	commboard.txd_handler().set(m_uart[1], FUNC(i8251_device::write_rxd));
	commboard.poll_callback().set(FUNC(sega_as1_state::player_poll_r));

	// The serial clocks and external connections are unknown; assume 9600 baud at x16.
	clock_device &serial_clock(CLOCK(config, "serial_clock", 153'600));
	serial_clock.signal_handler().set(m_uart[0], FUNC(i8251_device::write_txc));
	serial_clock.signal_handler().append(m_uart[0], FUNC(i8251_device::write_rxc));
	serial_clock.signal_handler().append(m_uart[1], FUNC(i8251_device::write_txc));
	serial_clock.signal_handler().append(m_uart[1], FUNC(i8251_device::write_rxc));
}

void sega_as1_state::device_reset()
{
	sega_multi32_state::device_reset();
	update_overlay_clip();
	// Allow transmission while the unknown external handshakes are unconnected.
	m_uart[0]->write_cts(0);
	m_uart[1]->write_cts(0);
}


class as1_driver_state : public driver_device
{
public:
	as1_driver_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_mainpcb(*this, "mainpcb")
	{
	}

	void sega_as1(machine_config &config);
	void init_holo() { m_mainpcb->init_holo(); }

private:
	required_device<sega_as1_state> m_mainpcb;
};

void as1_driver_state::sega_as1(machine_config &config)
{
	SEGA_AS1_DEVICE(config, m_mainpcb);
}

static INPUT_PORTS_START( as1 )
	// The standard System 32 controls aren't connected; only the board's DIP switches and EEPROM data line remain.
	PORT_START("mainpcb:P1_A")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:P2_A")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:PORTC_A")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:SERVICE12_A")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:SERVICE34_A")
	PORT_DIPNAME( 0x01, 0x01, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, DEF_STR( Unknown ) ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_BIT( 0x70, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("mainpcb:eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	PORT_START("mainpcb:P1_B")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:P2_B")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:PORTC_B")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:SERVICE12_B")
	PORT_BIT( 0xff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START("mainpcb:SERVICE34_B")
	PORT_BIT( 0x7f, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_CUSTOM ) PORT_READ_LINE_DEVICE_MEMBER("mainpcb:eeprom", FUNC(eeprom_serial_93cxx_device::do_read))

	PORT_START("mainpcb:AS1_MENU")
	PORT_BIT( 0x01, IP_ACTIVE_LOW,  IPT_OTHER ) PORT_NAME("AS-1 Menu Previous") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT( 0x02, IP_ACTIVE_LOW,  IPT_OTHER ) PORT_NAME("AS-1 Menu Next") PORT_CODE(KEYCODE_2_PAD)
	// P.O.M. selects on assertion; T.O.M. selects on release.  End the pulse
	// before T.O.M. starts so entering it doesn't also select its default EXIT.
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("AS-1 Menu Select") PORT_CODE(KEYCODE_ENTER_PAD) PORT_IMPULSE(1)
	// Read at boot: when low the firmware starts in Special Test Mode instead of the game.
	PORT_BIT( 0x10, IP_ACTIVE_LOW,  IPT_SERVICE1 ) PORT_NAME("AS-1 Special Test Mode") PORT_CODE(KEYCODE_0_PAD) PORT_TOGGLE
	PORT_BIT( 0xe8, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START("mainpcb:AS1_CONFIG")
	PORT_CONFNAME( 0x01, 0x01, "Menu Select Polarity Workaround" )
	PORT_CONFSETTING( 0x00, DEF_STR( Off ) )
	PORT_CONFSETTING( 0x01, DEF_STR( On ) )

	// Operator's Start button; reads low while pressed (bit 1 of the first external input word).
	PORT_START("mainpcb:AS1_START")
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0xfd, IP_ACTIVE_HIGH, IPT_UNUSED )

	// Player inputs arrive through the communication board (polls 0-3), eight players per poll byte.
	// Poll 0 is the seatbelts (latching, as a belt stays fastened); poll 1 drives the per-seat FIRE check (bit n = seat n+1).
	PORT_START("mainpcb:PLAYERS0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 1 Seatbelt") PORT_CODE(KEYCODE_A) PORT_TOGGLE
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 2 Seatbelt") PORT_CODE(KEYCODE_S) PORT_TOGGLE
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 3 Seatbelt") PORT_CODE(KEYCODE_D) PORT_TOGGLE
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 4 Seatbelt") PORT_CODE(KEYCODE_F) PORT_TOGGLE
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 5 Seatbelt") PORT_CODE(KEYCODE_G) PORT_TOGGLE
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 6 Seatbelt") PORT_CODE(KEYCODE_H) PORT_TOGGLE
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 7 Seatbelt") PORT_CODE(KEYCODE_J) PORT_TOGGLE
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 8 Seatbelt") PORT_CODE(KEYCODE_K) PORT_TOGGLE

	PORT_START("mainpcb:PLAYERS1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 1 Fire") PORT_CODE(KEYCODE_Q)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 2 Fire") PORT_CODE(KEYCODE_W)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 3 Fire") PORT_CODE(KEYCODE_E)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 4 Fire") PORT_CODE(KEYCODE_R)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 5 Fire") PORT_CODE(KEYCODE_T)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 6 Fire") PORT_CODE(KEYCODE_Y)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 7 Fire") PORT_CODE(KEYCODE_U)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 8 Fire") PORT_CODE(KEYCODE_I)

	// Polls 2 and 3 carry two bits per player (players 1-4 and 5-8): the landing left/right inputs.
	PORT_START("mainpcb:PLAYERS2")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 1 Landing L") PORT_CODE(KEYCODE_Z)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 1 Landing R")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 2 Landing L") PORT_CODE(KEYCODE_X)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 2 Landing R")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 3 Landing L") PORT_CODE(KEYCODE_C)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 3 Landing R")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 4 Landing L") PORT_CODE(KEYCODE_V)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 4 Landing R")

	PORT_START("mainpcb:PLAYERS3")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 5 Landing L") PORT_CODE(KEYCODE_B)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 5 Landing R")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 6 Landing L") PORT_CODE(KEYCODE_N)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 6 Landing R")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 7 Landing L") PORT_CODE(KEYCODE_M)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 7 Landing R")
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 8 Landing L") PORT_CODE(KEYCODE_COMMA)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_OTHER ) PORT_NAME("Player 8 Landing R")
INPUT_PORTS_END

#define ROM_LOAD_x4(name, base, length, crc) \
	ROM_LOAD( name, base + 0 * length, length, crc ) \
	ROM_RELOAD(     base + 1 * length, length ) \
	ROM_RELOAD(     base + 2 * length, length ) \
	ROM_RELOAD(     base + 3 * length, length )

#define ROM_LOAD32_WORD_x4(name, base, length, crc) \
	ROM_LOAD32_WORD( name, base + 0 * length, length, crc ) \
	ROM_RELOAD(     base + 2 * length, length ) \
	ROM_RELOAD(     base + 4 * length, length ) \
	ROM_RELOAD(     base + 6 * length, length )

/**************************************************************************************************************************
 **************************************************************************************************************************
 **************************************************************************************************************************
    AS-1 - Multi-32
    not protected?

	Each ROMset was identified from the title that is shown on the operator screen.

*/
ROM_START( as1 ) // 'AS-1 CONTROLLER FOR SYSTEM 32 MULTI' 'with Muggo!' ("Muggo" on AS-1 operator screen)
	ROM_REGION( 0x200000, "mainpcb:maincpu", 0 ) /* v60 code */
	ROM_LOAD32_WORD_x4( "epr-15420.ic37", 0x000000, 0x20000, CRC(1f9747b0) SHA1(51d1fbccf6960967d4458ba26fad42ac51978c67) )
	ROM_LOAD32_WORD_x4( "epr-15421.ic40", 0x000002, 0x20000, CRC(aa96422a) SHA1(21cf327d102f5c7c4a4e41d889d9b4d10c44de35) )

	ROM_REGION( 0x80000, "mainpcb:soundcpu", 0 ) /* sound CPU */
	ROM_LOAD_x4( "epr-15367.ic31", 0x00000, 0x20000, CRC(0220f078) SHA1(9fab79fc91764ecf678bfa4d38d1b4054e258b76) )

	ROM_REGION( 0x100000, "mainpcb:tiles", 0 ) /* tiles */
	ROM_LOAD16_BYTE( "epr-15422.ic3",  0x000000, 0x080000, CRC(6c61ba6d) SHA1(b41237ced4a2e8741ae0339c333bea4221903690) )
	ROM_LOAD16_BYTE( "epr-15423.ic11", 0x000001, 0x080000, CRC(5178912a) SHA1(b637451c28877ddc93c9920bea356888b4c8eea3) )

	ROM_REGION32_BE( 0x1000000, "mainpcb:sprites", ROMREGION_ERASEFF ) /* sprites */
	// empty

	ROM_REGION( 0x400000, "mainpcb:sega", ROMREGION_ERASEFF ) /* Sega PCM sound data */
	// empty

	DISK_REGION( "mainpcb:ldp" )
	DISK_IMAGE_READONLY( "as1", 0, NO_DUMP )
ROM_END

// 837-9414-04 sticker
ROM_START( as1a ) // 'AS-1 CONTROLLER FOR SYSTEM MULTI 32' 'with Megalopolis: Tokyo City Battle' ("Megalo Police." on AS-1 operator screen)
	ROM_REGION( 0x200000, "mainpcb:maincpu", 0 ) /* v60 code */
	ROM_LOAD32_WORD_x4( "epr-16631.ic37", 0x000000, 0x20000, CRC(fef1a8ef) SHA1(faf530b909e936f980c1a3030aceba878d3ff191) )
	ROM_LOAD32_WORD_x4( "epr-16632.ic40", 0x000002, 0x20000, CRC(e41dbf85) SHA1(1009c923a7c64eb419f62e499f5ee05eed525699) )

	ROM_REGION( 0x80000, "mainpcb:soundcpu", 0 ) /* sound CPU */
	ROM_LOAD_x4( "epr-15367.ic31", 0x00000, 0x20000, CRC(0220f078) SHA1(9fab79fc91764ecf678bfa4d38d1b4054e258b76) )

	ROM_REGION( 0x100000, "mainpcb:tiles", 0 ) /* tiles */
	ROM_LOAD16_BYTE( "epr-15422.ic3",  0x000000, 0x080000, CRC(6c61ba6d) SHA1(b41237ced4a2e8741ae0339c333bea4221903690) )
	ROM_LOAD16_BYTE( "epr-15423.ic11", 0x000001, 0x080000, CRC(5178912a) SHA1(b637451c28877ddc93c9920bea356888b4c8eea3) )

	ROM_REGION32_BE( 0x1000000, "mainpcb:sprites", ROMREGION_ERASEFF ) /* sprites */
	// empty

	ROM_REGION( 0x400000, "mainpcb:sega", ROMREGION_ERASEFF ) /* Sega PCM sound data */
	// empty

	DISK_REGION( "mainpcb:ldp" )
	DISK_IMAGE_READONLY( "as1", 0, NO_DUMP )
ROM_END

// 837-9414-01 sticker
ROM_START( as1b ) // 'AS-1 CONTROLLER FOR SYSTEM MULTI 32' 'with Scramble training' ("Scramble Training." on AS-1 operator screen)
	ROM_REGION( 0x200000, "mainpcb:maincpu", 0 ) /* v60 code */
	ROM_LOAD32_WORD_x4( "epr-17881.ic37", 0x000000, 0x20000, CRC(4f69cb5b) SHA1(c69404ff3885e28d5f44aaec15348f3cf39b037a) )
	ROM_LOAD32_WORD_x4( "epr-17882.ic40", 0x000002, 0x20000, CRC(06de75f5) SHA1(a4bae6c60f003c402354d538752ce977bcdcbbd5) )
	ROM_LOAD32_WORD( "epr-15357.ic36",    0x100000, 0x80000, CRC(5e7a4d40) SHA1(ad5ce4175bf146e32b389d159d885221ffece3f4) )
	ROM_LOAD32_WORD( "epr-15358.ic39",    0x100002, 0x80000, CRC(b262a1ab) SHA1(9457a00b92ad5718baff30c71f73340ade9fbc52) )

	ROM_REGION( 0x80000, "mainpcb:soundcpu", 0 ) /* sound CPU */
	ROM_LOAD_x4( "epr-15367.ic31", 0x00000, 0x20000, CRC(0220f078) SHA1(9fab79fc91764ecf678bfa4d38d1b4054e258b76) )

	ROM_REGION( 0x100000, "mainpcb:tiles", 0 ) /* tiles */
	ROM_LOAD16_BYTE( "epr-15363.ic3",  0x000000, 0x080000, CRC(1586b05c) SHA1(053e665afaace36337dc59356d2b81f492440486) )
	ROM_LOAD16_BYTE( "epr-15364.ic11", 0x000001, 0x080000, CRC(ec751e99) SHA1(09b09ebff5063c7a95b49704f915955fe0f74b04) )

	ROM_REGION32_BE( 0x400000, "mainpcb:sprites", 0 ) /* sprites */
	ROM_LOAD64_WORD( "epr-15359.ic14", 0x000000, 0x100000, CRC(39b5f9c6) SHA1(c2df9daed4c52625b3620a2c740d37369d54dbf4) )
	ROM_LOAD64_WORD( "epr-15360.ic15", 0x000002, 0x100000, CRC(1cb862d6) SHA1(25bc3f4ff57cb0cd13e12c19dac3d4641f40063e) )
	ROM_LOAD64_WORD( "epr-15361.ic10", 0x000004, 0x100000, CRC(0f45174c) SHA1(61d4c8c89c7a525a6fe4f407890f479ee4479f17) )
	ROM_LOAD64_WORD( "epr-15362.ic38", 0x000006, 0x100000, CRC(09f713db) SHA1(bf4c824c882f7c85e5b3e1102463e0d1a6abf405) )

	ROM_REGION( 0x400000, "mainpcb:sega", ROMREGION_ERASEFF ) /* Sega PCM sound data */
	ROM_LOAD( "epr-15365.ic1", 0x000000, 0x100000, CRC(56d47661) SHA1(c36426fcbdd3b4315be66f64c088ad3573cf28a3) )
	ROM_LOAD( "epr-15366.ic2", 0x100000, 0x100000, CRC(9ac14e99) SHA1(ad934860f2da74e0308a1f6dff664c9fac9a0e0b) )

	DISK_REGION( "mainpcb:ldp" )
	DISK_IMAGE_READONLY( "as1", 0, NO_DUMP )
ROM_END

// 837-9414-02 sticker
ROM_START( as1c ) // 'AS-1 CONTROLLER FOR SYSTEM MULTI 32' ' with Michael Jackson Scramble training' ("MJ.Scramble" on AS-1 operator screen)
	ROM_REGION( 0x200000, "mainpcb:maincpu", 0 ) /* v60 code */
	ROM_LOAD32_WORD_x4( "epr-15683.ic37",   0x000000, 0x20000, CRC(323426f0) SHA1(81327c1e846ba06d5869303ea9163ece33d99612) )
	ROM_LOAD32_WORD_SWAP( "epr-15684.ic40", 0x000002, 0x20000, CRC(fc418a55) SHA1(72dfc859c7186b77ce08cd98259af0cf65e045f0) ) // weirdly, word swapped??
	ROM_RELOAD(                             0x040002, 0x20000 )
	ROM_RELOAD(                             0x080002, 0x20000 )
	ROM_RELOAD(                             0x0c0002, 0x20000 )
	ROM_LOAD32_WORD( "epr-15685.ic36",      0x100000, 0x80000, CRC(5da82597) SHA1(c516dc2f223f396412ff1a52f11ca81f3534b525) )
	ROM_LOAD32_WORD( "epr-15686.ic39",      0x100002, 0x80000, CRC(f11a50fd) SHA1(fd9ed2a9dec3ebbf5c72cae69e72b5be88fa4b41) )

	ROM_REGION( 0x80000, "mainpcb:soundcpu", 0 ) /* sound CPU */
	ROM_LOAD_x4( "epr-15695.ic31", 0x00000, 0x20000, CRC(a9760b04) SHA1(7a69d80219c3e5817104d5ca8df08796a63b30a0) )

	ROM_REGION( 0x100000, "mainpcb:tiles", 0 ) /* tiles */
	ROM_LOAD16_BYTE( "epr-15363.ic3",  0x000000, 0x080000, CRC(1586b05c) SHA1(053e665afaace36337dc59356d2b81f492440486) )
	ROM_LOAD16_BYTE( "epr-15364.ic11", 0x000001, 0x080000, CRC(ec751e99) SHA1(09b09ebff5063c7a95b49704f915955fe0f74b04) )

	ROM_REGION32_BE( 0x400000, "mainpcb:sprites", 0 ) /* sprites */
	ROM_LOAD64_WORD( "epr-15689.ic14", 0x000000, 0x100000, CRC(bb8fc39e) SHA1(2ff37ca7745aa1686102f08ea6f2c62a0337a5a3) )
	ROM_LOAD64_WORD( "epr-15690.ic15", 0x000002, 0x100000, CRC(b26fb774) SHA1(3a576d9dfd8c024309abf90094f4a6aee9e02c03) )
	ROM_LOAD64_WORD( "epr-15691.ic10", 0x000004, 0x100000, CRC(b3d2732b) SHA1(d8e741205fd1b749b3720f02733d4600e85bbbbe) )
	ROM_LOAD64_WORD( "epr-15692.ic38", 0x000006, 0x100000, CRC(2c18f008) SHA1(3574cf6202f8158942c71731d8708acd724ae147) )

	ROM_REGION( 0x400000, "mainpcb:sega", ROMREGION_ERASEFF ) /* Sega PCM sound data */
	ROM_LOAD( "epr-15693.ic1", 0x000000, 0x100000, CRC(1bf02938) SHA1(d702ce631f47467c2e59cc25e940c8a59906cd75) )
	ROM_LOAD( "epr-15694.ic2", 0x100000, 0x100000, CRC(831c23cd) SHA1(9dcf789eddccc424becf964cb9a47d7a9d833841) )

	DISK_REGION( "mainpcb:ldp" )
	DISK_IMAGE_READONLY( "as1", 0, BAD_DUMP SHA1(fad0a771f8a35e36914851712e91891915854351) )
ROM_END

} // anonymous namespace

GAME( 1992, as1,       0,        sega_as1,                  as1,  as1_driver_state, init_holo, ROT0, "Sega",   "AS-1 Controller (set 1, with Muggo!)", MACHINE_NOT_WORKING ) // Missing disc, low-quality partial rip exists
GAME( 1994, as1a,      as1,      sega_as1,                  as1,  as1_driver_state, init_holo, ROT0, "Sega",   "AS-1 Controller (set 2, with Megalopolis)", MACHINE_NOT_WORKING ) // Missing disc
GAME( 1993?, as1b,      as1,      sega_as1,                  as1,  as1_driver_state, init_holo, ROT0, "Sega",   "AS-1 Controller (set 3, with Scramble Training, Japanese)", MACHINE_NOT_WORKING ) // Non-MJ version. Different disc.
GAME( 1993, as1c,      as1,      sega_as1,                  as1,  as1_driver_state, init_holo, ROT0, "Sega",   "AS-1 Controller (set 4, with Michael Jackson's Scramble Training, English)", MACHINE_IMPERFECT_SOUND )
