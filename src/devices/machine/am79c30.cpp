// license:BSD-3-Clause
// copyright-holders:AJR, vdmkenny
/****************************************************************************

    AMD Am79C30A Digital Subscriber Controller (DSC)

    References: AMD publication 09893, rev. E (1992/93 Telecommunications
    Products data book) and rev. H (December 1998); CCITT Recommendation
    I.430 (1988); ITU-T Recommendation G.711

    The S interface is exchanged at the level of INFO signals and D-channel
    bits, and B-channel bytes; the pseudo-ternary line code isn't modelled.
    The peripheral port exchanges the octets of each frame: Bd, Be and Bf in
    SBP mode; B1, B2, monitor 0, D and C/I0, IC1, IC2, monitor 1, C/I1 and
    the third subframe in IOM-2 modes.

    Assumptions where the data sheet is silent:
    - INFO 0 is recognized after one frame without a signal. (The data sheet
      asks for at least 250 us with the receiver enabled before activation
      is requested.)
    - FRAR4/SRAR4 are enabled by default. (The table of DMR1 gives no
      default for bit 7, and these registers default to the broadcast address.)
    - The transmit threshold counts free positions. (The FIFO can't empty to
      a threshold of 8 bytes when it holds 8 bytes.)
    - The transmit FIFO is flushed when a packet is aborted or collides.
      (The data sheet says that the complete frame must be sent again. After
      a collision, the Eurit 30 writes up to 16 bytes without checking for
      free positions, and the Linux driver for this chip starts over.)
    - The phase of the 125 us period at which INT is updated is arbitrary.
    - The address and end of packet status of a second packet appears when
      DRCR of the first has been read.
    - Received bits are examined after passing an eight-bit flag detector.
    - With flag idle, a packet starts without waiting for the E channel.
    - D-channel loopback at the DSC works without an activated line.
    - The polynomial of the random number generator is unknown.
    - The Bb/Bc interrupt occurs in each frame if Bb or Bc is connected.
    - GER gain is (1 + A0)(1 + A1)(1 + A2)(1 + A3), GR, GX and sidetone gain
      is 1 + h and the amplitude of a tone is A1(1 + A0), with Ai and h as
      given for the X and R filters. (The formulas aren't in the data sheet,
      but they give the gains in its tables.)
    - The tone generators produce sine waves. (A full scale sine wave has the
      level of +3 dBm0 that the data sheet gives for a 0 dB tone.)
    - Sidetone is added before GER, and analog sidetone after GA.
    - Digital loopback 2 has no gain.
    - Nothing is received from a channel that isn't connected.
    - The audio processor isn't limited in precision.
    - The band limits of the codec are simple filters that meet the limits in
      the data sheet. The ADC has no offset for the auto-zero function to remove.
    - Enabling a PP or multiframe interrupt whose status is already set raises it.
    - All status bits of MFSB are cleared when it is read.
    - S data of zero that is filtered is available, but doesn't interrupt.
    - FA is sent as 0 if multiframing is disabled, and as 1 (no mark) if LMR1
      bit 3 disables it. Without F, the signal isn't framed.
    - PPSR bit 1 is set when the monitor channel is enabled.
    - An EOM request without a message in progress is ignored.
    - In IOM-2 slave mode with bus reversal, the third subframe isn't reversed.
    - In IOM-2 slave mode with TIC bus, the stop bit within a packet is a
      collision.
    - In IOM-2 master mode, S/G is set to stop by a mismatch of D and E bits,
      and while the DLC has a packet to send.

****************************************************************************/

#include "emu.h"
#include "am79c30.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

//#define VERBOSE 1
#include "logmacro.h"

//**************************************************************************
//  GLOBAL VARIABLES
//**************************************************************************

// device type definitions
DEFINE_DEVICE_TYPE(AM79C30A, am79c30a_device, "am79c30a", "Am79C30A DSC")
//DEFINE_DEVICE_TYPE(AM79C32A, am79c32a_device, "am79c32a", "Am79C32A IDC")


//**************************************************************************
//  DEVICE CONSTRUCTION AND INITIALIZATION
//**************************************************************************

//-------------------------------------------------
//  am79c30a_device - constructor
//-------------------------------------------------

am79c30a_device::am79c30a_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, AM79C30A, tag, owner, clock)
	, device_sdlc_consumer_interface(mconfig, *this)
	, device_sound_interface(mconfig, *this)
	, m_int_callback(*this)
	, m_mclk_callback(*this)
	, m_info_callback(*this)
	, m_dch_in_callback(*this, 0x03) // no signal is received as ones
	, m_dch_out_callback(*this)
	, m_mf_in_callback(*this, 0)
	, m_fa_out_callback(*this)
	, m_bch_in_callback(*this, 0xff)
	, m_bch_out_callback(*this)
	, m_sbin_in_callback(*this, 0xff)
	, m_sbin_out_callback(*this)
	, m_sbout_in_callback(*this, 0xff)
	, m_sbout_out_callback(*this)
	, m_sclk_callback(*this)
	, m_sbin_low_callback(*this)
	, m_map_stream(nullptr)
	, m_str_stream(nullptr)
	, m_int_timer(nullptr)
	, m_power_down_timer(nullptr)
	, m_hsw_timer(nullptr)
	, m_dch_timer(nullptr)
	, m_frame_timer(nullptr)
	, m_init(0)
	, m_init2(0)
	, m_init2_seq(0)
	, m_powered_down(false)
	, m_mclk(0)
	, m_ir(0)
	, m_int(false)
	, m_lsr(0)
	, m_lpr(0)
	, m_lmr1(0)
	, m_lmr2(0)
	, m_mf(0)
	, m_mfsb(0)
	, m_mfqb(0)
	, m_hsw(0)
	, m_hsw_report(false)
	, m_info_in(INFO_0)
	, m_info_frames(0)
	, m_synced(false)
	, m_info_out(INFO_0)
	, m_slot(0)
	, m_e_ones(0)
	, m_low_priority(false)
	, m_mf_frame(0)
	, m_mf_count(0)
	, m_mf_bad(false)
	, m_mf_s(0)
	, m_mf_q(0)
	, m_mfqb_full(false)
	, m_mcr{0, 0, 0}
	, m_mcr4(0)
	, m_mpi_rx{0xff, 0xff}
	, m_mpi_tx{0xff, 0xff}
	, m_ba_rx(0xff)
	, m_ba_tx(0xff)
	, m_ba_connected(false)
	, m_x_delay{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}
	, m_r_delay{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}
	, m_hp_state{{0.0, 0.0}, {0.0, 0.0}}
	, m_lp_state{{0.0, 0.0}, {0.0, 0.0}}
	, m_map_out(0.0)
	, m_tone_phase{0.0, 0.0}
	, m_str_count(0)
	, m_str_out(false)
	, m_x_coeff{0, 0, 0, 0, 0, 0, 0, 0}
	, m_r_coeff{0, 0, 0, 0, 0, 0, 0, 0}
	, m_gx_coeff(0)
	, m_gr_coeff(0)
	, m_ger_coeff(0)
	, m_stgr(0)
	, m_ftgr{0, 0}
	, m_atgr{0, 0}
	, m_mmr1(0)
	, m_mmr2(0)
	, m_mmr3(0)
	, m_stra(0)
	, m_strf(0)
	, m_peakx(0)
	, m_peakr(0)
	, m_tar(0)
	, m_frar{0, 0, 0, 0}
	, m_srar{0, 0, 0, 0}
	, m_drlr(0)
	, m_dtcr(0)
	, m_rngr(0)
	, m_rng_running(false)
	, m_dmr1(0)
	, m_dmr2(0)
	, m_dmr3(0)
	, m_dmr4(0)
	, m_dsr1(0)
	, m_dsr2(0)
	, m_der(0)
	, m_efcr(0)
	, m_rx_fifo{}
	, m_rx_count(0)
	, m_rx_hold{}
	, m_rx_held(0)
	, m_rx_shift(0)
	, m_rx_bits(0)
	, m_rx_stored(0)
	, m_rx_in_packet(false)
	, m_rx_queued(0)
	, m_rx_drcr{}
	, m_rx_asr{}
	, m_rx_status{}
	, m_rx_ones(0)
	, m_rx_flags(0)
	, m_rx_flag_shift(0)
	, m_rx_flag_bits(0)
	, m_tx_fifo{}
	, m_tx_count(0)
	, m_tx_state(TX_IDLE)
	, m_tx_start(false)
	, m_tx_shift(0)
	, m_tx_left(0)
	, m_tx_ones(0)
	, m_tx_address(0)
	, m_tx_end(false)
	, m_tx_fcs(0)
	, m_tx_last(0)
	, m_tx_check(false)
	, m_ppcr1(0)
	, m_ppsr(0)
	, m_ppier(0)
	, m_mtdr(0)
	, m_mrdr(0)
	, m_citdr0(0)
	, m_citdr1(0)
	, m_cirdr{0, 0}
	, m_ppcr2(0)
	, m_ppcr3(0)
	, m_pp_enabled(false)
	, m_sclk_in(false)
	, m_sclk_out(false)
	, m_sbin_in(true)
	, m_sbin_low(false)
	, m_iom_in{}
	, m_ci_last{0, 0}
	, m_mtdr_full(false)
	, m_mon_tx_state(MON_TX_IDLE)
	, m_mon_tx_data(0xff)
	, m_mon_tx_frames(0)
	, m_mon_mr_off(0)
	, m_mon_rx_state(MON_RX_IDLE)
	, m_mon_rx_next(0xff)
	, m_mon_rx_first(false)
	, m_mon_rx_full(false)
	, m_mon_rx_acknowledge(false)
	, m_mon_rx_frames(0)
	, m_mon_rx_gap(0)
	, m_tic_state(TIC_IDLE)
	, m_tic_free(0)
	, m_tic_again(false)
	, m_stop(true)
	, m_iom_d_down(0xff)
	, m_iom_d_up(0xff)
	, m_cr(0)
	, m_byte_seq(0)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void am79c30a_device::device_start()
{
	m_int_timer = timer_alloc(FUNC(am79c30a_device::int_update), this);
	m_power_down_timer = timer_alloc(FUNC(am79c30a_device::power_down), this);
	m_hsw_timer = timer_alloc(FUNC(am79c30a_device::hsw_debounce), this);
	m_dch_timer = timer_alloc(FUNC(am79c30a_device::dch_tick), this);
	m_frame_timer = timer_alloc(FUNC(am79c30a_device::frame_tick), this);

	m_map_stream = stream_alloc(2, 2, clock() / FRAME_DIVIDER);
	m_str_stream = stream_alloc(0, 1, clock() / STR_DIVIDER);

	// FRAR4 and SRAR4 are given a default by the data sheet
	m_frar[3] = 0xfe;
	m_srar[3] = 0xff;

	// Save state
	save_item(NAME(m_init));
	save_item(NAME(m_init2));
	save_item(NAME(m_ir));
	save_item(NAME(m_lsr));
	save_item(NAME(m_lpr));
	save_item(NAME(m_lmr1));
	save_item(NAME(m_lmr2));
	save_item(NAME(m_mf));
	save_item(NAME(m_mfsb));
	save_item(NAME(m_mfqb));
	save_item(NAME(m_mcr));
	save_item(NAME(m_mcr4));
	save_item(NAME(m_x_coeff));
	save_item(NAME(m_r_coeff));
	save_item(NAME(m_gx_coeff));
	save_item(NAME(m_gr_coeff));
	save_item(NAME(m_ger_coeff));
	save_item(NAME(m_stgr));
	save_item(NAME(m_ftgr));
	save_item(NAME(m_atgr));
	save_item(NAME(m_mmr1));
	save_item(NAME(m_mmr2));
	save_item(NAME(m_mmr3));
	save_item(NAME(m_stra));
	save_item(NAME(m_strf));
	save_item(NAME(m_peakx));
	save_item(NAME(m_peakr));
	save_item(NAME(m_tar));
	save_item(NAME(m_frar));
	save_item(NAME(m_srar));
	save_item(NAME(m_drlr));
	save_item(NAME(m_dtcr));
	save_item(NAME(m_rngr));
	save_item(NAME(m_dmr1));
	save_item(NAME(m_dmr2));
	save_item(NAME(m_dmr3));
	save_item(NAME(m_dmr4));
	save_item(NAME(m_dsr1));
	save_item(NAME(m_dsr2));
	save_item(NAME(m_der));
	save_item(NAME(m_efcr));
	save_item(NAME(m_ppcr1));
	save_item(NAME(m_ppsr));
	save_item(NAME(m_ppier));
	save_item(NAME(m_mtdr));
	save_item(NAME(m_mrdr));
	save_item(NAME(m_citdr0));
	save_item(NAME(m_citdr1));
	save_item(NAME(m_cirdr));
	save_item(NAME(m_ppcr2));
	save_item(NAME(m_ppcr3));
	save_item(NAME(m_cr));
	save_item(NAME(m_byte_seq));
	save_item(NAME(m_init2_seq));
	save_item(NAME(m_powered_down));
	save_item(NAME(m_mclk));
	save_item(NAME(m_int));
	save_item(NAME(m_hsw));
	save_item(NAME(m_hsw_report));
	save_item(NAME(m_info_in));
	save_item(NAME(m_info_frames));
	save_item(NAME(m_synced));
	save_item(NAME(m_info_out));
	save_item(NAME(m_slot));
	save_item(NAME(m_e_ones));
	save_item(NAME(m_low_priority));
	save_item(NAME(m_mf_frame));
	save_item(NAME(m_mf_count));
	save_item(NAME(m_mf_bad));
	save_item(NAME(m_mf_s));
	save_item(NAME(m_mf_q));
	save_item(NAME(m_mfqb_full));
	save_item(NAME(m_rng_running));
	save_item(NAME(m_rx_fifo));
	save_item(NAME(m_rx_count));
	save_item(NAME(m_rx_hold));
	save_item(NAME(m_rx_held));
	save_item(NAME(m_rx_shift));
	save_item(NAME(m_rx_bits));
	save_item(NAME(m_rx_stored));
	save_item(NAME(m_rx_in_packet));
	save_item(NAME(m_rx_queued));
	save_item(NAME(m_rx_drcr));
	save_item(NAME(m_rx_asr));
	save_item(NAME(m_rx_status));
	save_item(NAME(m_rx_ones));
	save_item(NAME(m_rx_flags));
	save_item(NAME(m_rx_flag_shift));
	save_item(NAME(m_rx_flag_bits));
	save_item(NAME(m_tx_fifo));
	save_item(NAME(m_tx_count));
	save_item(NAME(m_tx_state));
	save_item(NAME(m_tx_start));
	save_item(NAME(m_tx_shift));
	save_item(NAME(m_tx_left));
	save_item(NAME(m_tx_ones));
	save_item(NAME(m_tx_address));
	save_item(NAME(m_tx_end));
	save_item(NAME(m_tx_fcs));
	save_item(NAME(m_tx_last));
	save_item(NAME(m_tx_check));
	save_item(NAME(m_mpi_rx));
	save_item(NAME(m_mpi_tx));
	save_item(NAME(m_ba_rx));
	save_item(NAME(m_ba_tx));
	save_item(NAME(m_ba_connected));
	save_item(NAME(m_x_delay));
	save_item(NAME(m_r_delay));
	save_item(NAME(m_hp_state));
	save_item(NAME(m_lp_state));
	save_item(NAME(m_map_out));
	save_item(NAME(m_tone_phase));
	save_item(NAME(m_str_count));
	save_item(NAME(m_str_out));
	save_item(NAME(m_pp_enabled));
	save_item(NAME(m_sclk_in));
	save_item(NAME(m_sclk_out));
	save_item(NAME(m_sbin_in));
	save_item(NAME(m_sbin_low));
	save_item(NAME(m_iom_in));
	save_item(NAME(m_ci_last));
	save_item(NAME(m_mtdr_full));
	save_item(NAME(m_mon_tx_state));
	save_item(NAME(m_mon_tx_data));
	save_item(NAME(m_mon_tx_frames));
	save_item(NAME(m_mon_mr_off));
	save_item(NAME(m_mon_rx_state));
	save_item(NAME(m_mon_rx_next));
	save_item(NAME(m_mon_rx_first));
	save_item(NAME(m_mon_rx_full));
	save_item(NAME(m_mon_rx_acknowledge));
	save_item(NAME(m_mon_rx_frames));
	save_item(NAME(m_mon_rx_gap));
	save_item(NAME(m_tic_state));
	save_item(NAME(m_tic_free));
	save_item(NAME(m_tic_again));
	save_item(NAME(m_stop));
	save_item(NAME(m_iom_d_down));
	save_item(NAME(m_iom_d_up));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void am79c30a_device::device_reset()
{
	m_map_stream->update();
	m_str_stream->update();

	// Clear init registers
	m_init = 0;
	m_init2 = 0;
	m_init2_seq = 0;
	m_powered_down = false;
	m_power_down_timer->adjust(attotime::never);

	// Clear interrupt register and deactivate INT
	m_ir = 0;
	m_int = false;
	m_int_timer->adjust(attotime::never);
	m_int_callback(CLEAR_LINE);

	// Clear LIU registers (except HSW bit)
	m_lsr = STATE_F2 | (m_hsw << 6);
	m_hsw_report = false;
	m_hsw_timer->adjust(attotime::never);
	m_info_frames = 0;
	m_synced = false;
	m_e_ones = 0;
	m_low_priority = false;
	m_lpr = 0;
	m_lmr1 = 0;
	m_lmr2 = 0;
	m_mf = 0;
	m_mfsb = 0x40;
	m_mfqb = 0x0f;
	m_mf_frame = 0;
	m_mf_count = 0;
	m_mf_bad = false;
	m_mf_s = 0;
	m_mf_q = 0x0f;
	m_mfqb_full = false;

	// Clear MUX registers
	m_mcr[0] = m_mcr[1] = m_mcr[2] = 0;
	m_mcr4 = 0;
	m_mpi_rx[0] = m_mpi_rx[1] = 0xff;
	m_mpi_tx[0] = m_mpi_tx[1] = 0xff;
	m_ba_connected = false;

	// Clear MAP registers
	m_ftgr[0] = m_ftgr[1] = 0;
	m_mmr1 = 0;
	m_mmr2 = 0;
	m_mmr3 = 0;
	m_stra = 0;
	m_strf = 0;

	// Clear DLC registers
	m_frar[3] = 0xfe;
	m_srar[3] = 0xff;
	m_dtcr = 0;
	m_rngr = 0;
	m_rng_running = true;
	m_dmr1 = 0x80;
	m_dmr2 = 0;
	m_dmr3 = 0x03;
	m_dmr4 = 0;
	m_efcr = 0;
	dlc_reset();

	// Set PP register defaults
	m_ppcr1 = 0x01;
	port_reset();
	m_ppsr = 0x02;
	m_ppier = 0x80;
	m_ppcr2 = 0xc0; // revision-level dependent
	m_ppcr3 = 0x17;
	m_pp_enabled = false;

	m_dch_timer->adjust(attotime::never);
	m_frame_timer->adjust(attotime::never);
	update_info();
	update_mclk();
	update_port();
}


//-------------------------------------------------
//  device_clock_changed - handle a new XTAL2
//  frequency
//-------------------------------------------------

void am79c30a_device::device_clock_changed()
{
	if (m_dch_timer != nullptr)
	{
		m_map_stream->set_sample_rate(clock() / FRAME_DIVIDER);
		m_str_stream->set_sample_rate(clock() / STR_DIVIDER);
		update_mclk();
	}
}


//**************************************************************************
//  GLOBAL INITIALIZATION
//**************************************************************************

//-------------------------------------------------
//  set_init - indirect write to INIT register
//-------------------------------------------------

void am79c30a_device::set_init(u8 data)
{
	// Power-down isn't available unless it is enabled in INIT2
	if ((data & 0x03) == MODE_POWER_DOWN && !BIT(m_init2, 5))
		data &= 0xfc;

	if ((m_init & 0x03) != (data & 0x03))
		LOG("%s: %s mode\n", machine().describe_context(),
					(data & 0x03) == MODE_ACTIVE_VOICE_DATA ? "Active voice and data" :
					(data & 0x03) == MODE_ACTIVE_DATA ? "Active data only" :
					(data & 0x03) == MODE_POWER_DOWN ? "Power-down" : "Idle");
	if (BIT(m_init, 2) != BIT(data, 2))
		LOG("%s: INT output %sabled\n", machine().describe_context(), BIT(data, 2) ? "dis" : "en");
	if (BIT(m_init, 6) != BIT(data, 6))
		LOG("%s: DLC receiver abort %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(m_init, 7) != BIT(data, 7))
		LOG("%s: DLC transmitter abort %sabled\n", machine().describe_context(), BIT(data, 7) ? "en" : "dis");

	m_map_stream->update();
	m_str_stream->update();

	bool const was_active = dlc_active();
	u8 const old = std::exchange(m_init, data);

	if (dlc_active())
		m_hsw_report = true;
	else if (was_active)
		dlc_reset();

	// Power-down is entered after at least 250 cycles of MCLK
	if ((data & 0x03) != MODE_POWER_DOWN)
		m_power_down_timer->adjust(attotime::never);
	else if ((old & 0x03) != MODE_POWER_DOWN)
		m_power_down_timer->adjust(m_mclk != 0 ? attotime::from_hz(m_mclk) * 250 : attotime::zero);

	if (dlc_active())
	{
		if (BIT(data, 6) && !BIT(old, 6))
		{
			// Discard the part of an unfinished packet
			if (m_rx_in_packet)
			{
				while (m_rx_count > 0 && !(m_rx_fifo[m_rx_count - 1] & RX_LAST))
					m_rx_count--;
				if (m_rx_queued > 0 && !BIT(m_rx_status[m_rx_queued - 1], 1))
					m_rx_queued--;
				if (m_rx_count == 0)
					m_dsr2 &= 0xfd;
				if (rx_packets() < 2)
					m_dsr2 &= 0x7f;
			}
			m_rx_in_packet = false;
			m_dsr1 &= 0xfb;
			rx_reset();
		}
		if (BIT(data, 7) && !BIT(old, 7))
			tx_abort();
	}

	update_dch_timer();
	update_mclk();
	update_port();
	update_int();
}


//-------------------------------------------------
//  set_init2 - indirect write to INIT2 register
//-------------------------------------------------

void am79c30a_device::set_init2(u8 data)
{
	if (BIT(m_init2, 5) != BIT(data, 5))
		LOG("%s: Power-down %sabled\n", machine().describe_context(), BIT(data, 5) ? "en" : "dis");
	if (BIT(m_init2, 4) != BIT(data, 4))
		LOG("%s: Multiframe interrupt filter %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_init2, 3) != BIT(data, 3))
		LOG("%s: Clock speed-up option %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if ((data & 0xc0) != 0 && !machine().side_effects_disabled())
		logerror("%s: Writing %02XH to INIT2 reserved bits\n", machine().describe_context(), data & 0xc0);

	m_init2 = data & 0x3f;
	update_mclk();
}


//-------------------------------------------------
//  update_mclk - update MCLK output
//-------------------------------------------------

void am79c30a_device::update_mclk()
{
	u32 mclk;
	if (m_powered_down)
		mclk = 0;
	else switch (m_init2 & 0x07)
	{
	case 1:
	case 2:
	case 3:
		mclk = clock() / (4 << (m_init2 & 0x07));
		break;

	case 4:
		mclk = 0;
		break;

	default:
		switch (m_init & 0x38)
		{
		case 0x08: mclk = clock(); break;
		case 0x10: mclk = clock() / 4; break;
		case 0x20: mclk = clock() / 3; break;
		default:   mclk = clock() / 2; break;
		}
		break;
	}

	if (m_mclk != mclk)
	{
		LOG("%s: MCLK frequency = %u Hz\n", machine().describe_context(), mclk);
		m_mclk = mclk;
		m_mclk_callback(mclk);
	}
}


//-------------------------------------------------
//  clock_speedup - restore MCLK frequency given
//  by INIT if this option is enabled
//-------------------------------------------------

void am79c30a_device::clock_speedup()
{
	if (BIT(m_init2, 3) && (BIT(m_dmr1, 1) || BIT(m_efcr, 1)))
	{
		m_init2 &= 0xf0;
		update_mclk();
	}
}


//-------------------------------------------------
//  power_down - countdown of Power-down mode has
//  ended
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(am79c30a_device::power_down)
{
	m_powered_down = true;
	update_mclk();
	update_port();
}


//-------------------------------------------------
//  wake_up - leave Power-down mode, or cancel the
//  countdown
//-------------------------------------------------

void am79c30a_device::wake_up()
{
	if ((m_init & 0x03) == MODE_POWER_DOWN)
	{
		m_init &= 0xfc;
		m_powered_down = false;
		m_power_down_timer->adjust(attotime::never);
		update_mclk();
		update_port();
	}
}


//**************************************************************************
//  INTERRUPT HANDLING
//**************************************************************************

//-------------------------------------------------
//  raise_ir - set interrupt register bits
//-------------------------------------------------

void am79c30a_device::raise_ir(u8 mask)
{
	m_ir |= mask;
	update_int();
}


//-------------------------------------------------
//  update_int - update INT output
//-------------------------------------------------

void am79c30a_device::update_int()
{
	if (m_ir != 0 && !m_int && !BIT(m_init, 2))
	{
		// INT is updated once every 125 us
		if (m_int_timer->expire().is_never())
			m_int_timer->adjust(next_frame());
	}
	else if (m_int && (m_ir == 0 || BIT(m_init, 2)))
	{
		m_int = false;
		m_int_callback(CLEAR_LINE);
	}
}


//-------------------------------------------------
//  int_update - periodic update of INT output
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(am79c30a_device::int_update)
{
	if (m_ir != 0 && !m_int && !BIT(m_init, 2))
	{
		wake_up();
		m_int = true;
		m_int_callback(ASSERT_LINE);
	}
}


//-------------------------------------------------
//  raise_lsr - set LIU status register bits
//-------------------------------------------------

void am79c30a_device::raise_lsr(u8 bits)
{
	m_lsr |= bits;

	if ((BIT(bits, 3) && BIT(m_lmr2, 3)) || (BIT(bits, 4) && BIT(m_lmr2, 6)) ||
			(BIT(bits, 5) && BIT(m_lmr2, 4)) || (BIT(bits, 7) && BIT(m_lmr2, 5)))
		raise_ir(0x20);
}


//-------------------------------------------------
//  raise_dsr1 - set bits of D-channel status
//  register 1
//-------------------------------------------------

void am79c30a_device::raise_dsr1(u8 bits)
{
	m_dsr1 |= bits;

	if ((BIT(bits, 0) && BIT(m_dmr3, 0)) || (BIT(bits, 1) && BIT(m_dmr1, 3)) || (BIT(bits, 6) && BIT(m_dmr3, 1)))
		raise_ir(0x04);
}


//-------------------------------------------------
//  raise_dsr2 - set bits of D-channel status
//  register 2
//-------------------------------------------------

void am79c30a_device::raise_dsr2(u8 bits)
{
	m_dsr2 |= bits;

	if ((BIT(bits, 0) && BIT(m_dmr3, 2)) || (BIT(bits, 1) && BIT(m_dmr3, 3)) ||
			(BIT(bits, 3) && BIT(m_dmr3, 4)) || (BIT(bits, 4) && BIT(m_dmr3, 5)) || (BIT(bits, 7) && BIT(m_efcr, 1)))
		raise_ir(0x40);
	if (BIT(bits, 2) && BIT(m_dmr3, 6))
		raise_ir(0x08);
}


//-------------------------------------------------
//  raise_der - set bits of D-channel error
//  register
//-------------------------------------------------

void am79c30a_device::raise_der(u8 bits)
{
	m_der |= bits;

	if ((bits & m_dmr2) != 0)
		raise_ir(0x08);
}


//-------------------------------------------------
//  ir_r - direct read from interrupt register
//-------------------------------------------------

u8 am79c30a_device::ir_r()
{
	u8 ir = m_ir;

	if (ir != 0 && !machine().side_effects_disabled())
	{
		// Clear register and deactivate INT output
		m_ir = 0;
		update_int();
	}

	return ir;
}


//**************************************************************************
//  LINE INTERFACE UNIT (LIU)
//**************************************************************************

//-------------------------------------------------
//  hsw_w - hookswitch input
//-------------------------------------------------

void am79c30a_device::hsw_w(int state)
{
	if (m_hsw != (state ? 1 : 0))
	{
		m_hsw = state ? 1 : 0;

		// 16 ms debounce, with about 3 ms more for the clock to start in Power-down mode
		if (started())
			m_hsw_timer->adjust(m_hsw == BIT(m_lsr, 6) ? attotime::never : attotime::from_msec(m_powered_down ? 19 : 16));
	}
}


//-------------------------------------------------
//  hsw_debounce - hookswitch has been stable
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(am79c30a_device::hsw_debounce)
{
	m_lsr = (m_lsr & 0xbf) | (m_hsw << 6);
	if (m_hsw_report)
	{
		if (BIT(m_lmr2, 5))
			wake_up();
		raise_lsr(0x80);
	}
}


//-------------------------------------------------
//  info_w - signal from the S interface
//-------------------------------------------------

void am79c30a_device::info_w(u8 info)
{
	if (m_info_in != info)
	{
		LOG("INFO %u from NT\n", info);
		m_info_in = info;
		m_info_frames = 0;
	}
}


//-------------------------------------------------
//  set_liu_state - change activation state
//-------------------------------------------------

void am79c30a_device::set_liu_state(u8 state)
{
	u8 const old = m_lsr & 0x07;
	if (old == state)
		return;

	LOG("LIU state F%u\n", state + 2);
	m_lsr = (m_lsr & 0xf8) | state;
	update_info();

	// Transmission is terminated if synchronization is lost
	if (old == STATE_F7 && m_tx_state != TX_IDLE && !BIT(m_lmr2, 0) && !dlc_on_iom())
		tx_flush();

	if (state == STATE_F7 && BIT(m_lmr2, 6) && !BIT(m_init, 2))
		wake_up();

	u8 bits = 0;
	if (state == STATE_F3)
		bits |= 0x08;
	if (state == STATE_F7 || old == STATE_F7)
		bits |= 0x10;
	if (state == STATE_F8 || old == STATE_F8)
		bits |= 0x20;
	if (bits != 0)
		raise_lsr(bits);
}


//-------------------------------------------------
//  update_info - update signal sent to the S
//  interface (I.430 table C-1)
//-------------------------------------------------

void am79c30a_device::update_info()
{
	u8 info = INFO_0;
	if ((m_lsr & 0x07) == STATE_F4)
		info = INFO_1;
	else if ((m_lsr & 0x07) == STATE_F6 || (m_lsr & 0x07) == STATE_F7)
		info = BIT(m_lmr1, 2) ? INFO_UNFRAMED : INFO_3;

	if (m_info_out != info)
	{
		m_info_out = info;
		m_info_callback(info);
	}
}


//-------------------------------------------------
//  liu_tick - activation procedure, once per
//  frame (I.430 table C-1)
//-------------------------------------------------

void am79c30a_device::liu_tick()
{
	if (m_info_frames < 3)
		m_info_frames++;

	// Alignment is found after three frames, and lost after two frames without framing
	bool const framed = m_info_in == INFO_2 || m_info_in == INFO_4;
	bool lost = false;
	if (framed && m_info_frames >= 3)
		m_synced = true;
	else if (!framed && m_info_frames >= (m_info_in == INFO_0 ? 1 : 2))
	{
		lost = m_synced;
		m_synced = false;
	}

	u8 state = m_lsr & 0x07;
	if (m_info_in == INFO_0 && m_info_frames >= 1)
	{
		if (state != STATE_F4 && state != STATE_F5)
			state = STATE_F3;
	}
	else if (framed && m_synced)
		state = m_info_in == INFO_4 ? STATE_F7 : STATE_F6;
	else if (lost && (state == STATE_F6 || state == STATE_F7))
		state = STATE_F8;
	else if (m_info_in != INFO_0 && state == STATE_F4)
		state = STATE_F5;

	// PH-AR and the transition from F8 to F3 are levels in LMR1
	if (state == STATE_F8 && BIT(m_lmr1, 5))
		state = STATE_F3;
	if (state == STATE_F3 && BIT(m_lmr1, 4) && (m_lsr & 0x07) == STATE_F3)
		state = STATE_F4;

	set_liu_state(state);
	mf_tick();
}


//-------------------------------------------------
//  mf_tick - multiframe synchronization, S and Q
//  bits, once per frame
//-------------------------------------------------

void am79c30a_device::mf_tick()
{
	u8 const state = m_lsr & 0x07;
	bool const framed = state == STATE_F6 || state == STATE_F7;
	u8 const in = framed ? m_mf_in_callback() : 0;
	u8 const fa = BIT(in, 0), m = BIT(in, 1), s = BIT(in, 2);
	u8 q = 0;

	if (!framed || !BIT(m_mf, 0))
	{
		m_mf_frame = 0;
		m_mf_count = 0;
		m_mf_bad = false;
		if (BIT(m_mf, 7))
		{
			m_mf &= 0x7f;
			raise_mfsb(0x80);
		}
	}
	else
	{
		bool const valid = fa == (m_mf_frame % 5 == 0 ? 1 : 0) && m == (m_mf_frame == 0 ? 1 : 0);
		if (BIT(m_mf, 7))
		{
			if (!valid)
				m_mf_bad = true;

			// Q bits are sent in frames 1, 6, 11 and 16, and S bits are received in groups of five
			if (m_mf_frame == 0 && m_mfqb_full)
			{
				m_mf_q = m_mfqb & 0x0f;
				m_mfqb_full = false;
				raise_mfsb(0x40);
			}
			if (m_mf_frame % 5 == 0)
				q = BIT(m_mf_q, m_mf_frame / 5);

			m_mf_s = (m_mf_s >> 1) | (s << 4);
			if (m_mf_frame % 5 == 4)
			{
				m_mfsb = (m_mfsb & 0xe0) | m_mf_s;
				m_mf = (m_mf & 0xef) | (m_mf_frame == 4 ? 0x10 : 0x00);
				if (BIT(m_init2, 4) && m_mf_s == 0)
					m_mfsb |= 0x20;
				else
				{
					if (BIT(m_mf, 1))
						m_init2 &= 0xef;
					raise_mfsb(0x20);
				}
			}
		}
		else
		{
			if (fa)
				q = BIT(m_mfqb, 4);
			if (!valid)
			{
				// Look for the start of a multiframe
				m_mf_count = 0;
				m_mf_frame = 0;
			}
		}

		if (BIT(m_mf, 7) || valid || (fa && m))
			m_mf_frame++;
		if (m_mf_frame == 20)
		{
			m_mf_frame = 0;
			if (BIT(m_mf, 7))
			{
				m_mf_count = m_mf_bad ? (m_mf_count + 1) : 0;
				m_mf_bad = false;
				if (m_mf_count == 3)
				{
					m_mf &= 0x7f;
					m_mf_count = 0;
					raise_mfsb(0x80);
				}
			}
			else if (++m_mf_count == 3)
			{
				m_mf |= 0x80;
				m_mf_count = 0;
				raise_mfsb(0x80);
			}
		}
	}

	if (framed)
		m_fa_out_callback(BIT(m_lmr1, 3) ? 1 : q);
}


//-------------------------------------------------
//  raise_mfsb - set status bits of multiframe
//  S-bit/status buffer
//-------------------------------------------------

void am79c30a_device::raise_mfsb(u8 bits)
{
	m_mfsb |= bits;

	if (BIT(m_ppier, 7) && (BIT(bits, 5, 3) & BIT(m_mf, 1, 3)) != 0)
		raise_ir(0x80);
}


//-------------------------------------------------
//  get_mfsb - indirect read from multiframe
//  S-bit/status buffer
//-------------------------------------------------

u8 am79c30a_device::get_mfsb()
{
	u8 const mfsb = m_mfsb;

	// Status bits are cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_mfsb &= 0x1f;

	return mfsb;
}


//-------------------------------------------------
//  get_lsr - indirect read from LIU status
//  register
//-------------------------------------------------

u8 am79c30a_device::get_lsr()
{
	u8 lsr = m_lsr;

	// Bits 3, 4, 5 and 7 are cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_lsr &= 0x47;

	return lsr;
}


//-------------------------------------------------
//  set_lpr - indirect write to LIU D-channel
//  priority register
//-------------------------------------------------

void am79c30a_device::set_lpr(u8 data)
{
	if ((data & 0xf0) != 0)
	{
		logerror("%s: Writing %X to LPR reserved upper bits\n", machine().describe_context(), data);
		data &= 0x0f;
	}

	LOG("%s: LIU D-channel access priority level set to %d\n", machine().describe_context(), data);

	m_lpr = data;
	m_low_priority = false;
}


//-------------------------------------------------
//  set_lmr1 - indirect write to LIU mode register
//  1
//-------------------------------------------------

void am79c30a_device::set_lmr1(u8 data)
{
	if (BIT(data, 0) != BIT(m_lmr1, 0))
		LOG("%s: B1 transmit %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(data, 1) != BIT(m_lmr1, 1))
		LOG("%s: B2 transmit %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(data, 2) != BIT(m_lmr1, 2))
		LOG("%s: F transmit %sabled\n", machine().describe_context(), BIT(data, 2) ? "dis" : "en");
	if (BIT(data, 3) != BIT(m_lmr1, 3))
		LOG("%s: Fa transmit %sabled\n", machine().describe_context(), BIT(data, 3) ? "dis" : "en");
	if (BIT(data, 4) != BIT(m_lmr1, 4))
		LOG("%s: %sctivation request\n", machine().describe_context(), BIT(data, 4) ? "A" : "No a");
	if (BIT(data, 5) != BIT(m_lmr1, 5))
		LOG("%s: %sF8 to F3 transition %s\n", machine().describe_context(), BIT(data, 5) ? "" : "No ");
	if (BIT(data, 6) != BIT(m_lmr1, 6))
		LOG("%s: LIU receiver/transmitter %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(data, 7))
		logerror("%s: LMR1 reserved bit 7 set\n", machine().describe_context());

	u8 const old = std::exchange(m_lmr1, data);
	u8 const state = m_lsr & 0x07;

	if (!BIT(data, 6))
	{
		m_info_frames = 0;
		m_synced = false;
		// State F8 is left for F3 by LMR1 bit 5 even if the receiver is disabled
		if (state == STATE_F8 && BIT(data, 5))
			set_liu_state(STATE_F3);
		else if (BIT(old, 6))
			set_liu_state(STATE_F2);
		mf_tick();
	}
	else if (!BIT(old, 6))
	{
		m_info_frames = 0;
	}
	else if (BIT(old, 4) && !BIT(data, 4))
	{
		// Expiry of timer T3
		if (state == STATE_F4 || state == STATE_F5 || state == STATE_F6)
			set_liu_state(STATE_F3);
	}

	update_info();
	update_dch_timer();
}


//-------------------------------------------------
//  set_lmr2 - indirect write to LIU mode register
//  2
//-------------------------------------------------

void am79c30a_device::set_lmr2(u8 data)
{
	if (BIT(data, 0) != BIT(m_lmr2, 0))
		LOG("%s: D-channel loopback at DSC %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(data, 1) != BIT(m_lmr2, 1))
		LOG("%s: D-channel loopback at LIU %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(data, 2) != BIT(m_lmr2, 2))
		LOG("%s: D-channel back-off %sabled\n", machine().describe_context(), BIT(data, 2) ? "dis" : "en");
	if (BIT(data, 3) != BIT(m_lmr2, 3))
		LOG("%s: F3 change of state interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(data, 4) != BIT(m_lmr2, 4))
		LOG("%s: F8 change of state interrupt %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(data, 5) != BIT(m_lmr2, 5))
		LOG("%s: HSW interrupt %sabled\n", machine().describe_context(), BIT(data, 5) ? "en" : "dis");
	if (BIT(data, 6) != BIT(m_lmr2, 6))
		LOG("%s: F7 change of state interrupt %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(data, 7))
		logerror("%s: LMR2 reserved bit 7 set\n", machine().describe_context());

	if (BIT(data, 5))
		m_hsw_report = true;

	m_lmr2 = data;
	update_dch_timer();
}


//-------------------------------------------------
//  set_mf - indirect write to multiframe register
//-------------------------------------------------

void am79c30a_device::set_mf(u8 data)
{
	if (BIT(data, 0) != BIT(m_mf, 0))
		LOG("%s: Multiframe sync %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(data, 1) != BIT(m_mf, 1))
		LOG("%s: S-data available interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(data, 2) != BIT(m_mf, 2))
		LOG("%s: Q-bit buffer available interrupt %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(data, 3) != BIT(m_mf, 3))
		LOG("%s: Multiframe change of state interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(data, 4) != BIT(m_mf, 4))
		LOG("%s: %sirst subframe\n", machine().describe_context(), BIT(data, 4) ? "F" : "Not f");

	// Bit 7 is read-only
	u8 const old = std::exchange(m_mf, (data & 0x1f) | (m_mf & 0x80));

	if (BIT(m_ppier, 7) && (BIT(m_mfsb, 5, 3) & BIT(data & ~old, 1, 3)) != 0)
		raise_ir(0x80);
}


//-------------------------------------------------
//  set_mfqb - indirect write to multiframe Q-bit
//  buffer
//-------------------------------------------------

void am79c30a_device::set_mfqb(u8 data)
{
	LOG("%s: Multiframe Q-bit buffer = %02XH\n", machine().describe_context(), data);

	// Bits 5, 6, 7 not used
	m_mfqb = data & 0x1f;
	m_mfqb_full = true;
}


//**************************************************************************
//  MULTIPLEXER (MUX)
//**************************************************************************

const char *const am79c30a_device::s_mcr_channels[16] = {
	"No connection",
	"B1 (LIU)",
	"B2 (LIU)",
	"Ba (MAP)",
	"Bb (MPI)",
	"Bc (MPI)",
	"Bd (PP channel 1)",
	"Be (PP channel 2)",
	"Bf (PP channel 3)",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved"
};


//-------------------------------------------------
//  set_mcr - indirect write to MUX control
//  register 1, 2 or 3 (bidirectional paths)
//-------------------------------------------------

void am79c30a_device::set_mcr(unsigned n, u8 data)
{
	if (m_mcr[n] != data)
	{
		if (data == 0)
			LOG("%s: No connect (MCR%d)\n", machine().describe_context(), n + 1);
		else if ((data & 0xf0) >> 4 == (data & 0x0f))
			LOG("%s: %s loopback (MCR%d)\n", machine().describe_context(), s_mcr_channels[data & 0x0f], n + 1);
		else
			LOG("%s: %s <-> %s (MCR%d)\n", machine().describe_context(), s_mcr_channels[(data & 0xf0) >> 4], s_mcr_channels[data & 0x0f], n + 1);
	}

	m_mcr[n] = data;
	m_hsw_report = true;

	// SBP mode is the default, but the port isn't enabled until a connection is made
	if (data != 0 && (m_ppcr1 & 0x03) == PORT_SBP)
		m_pp_enabled = true;
	update_port();
}


//-------------------------------------------------
//  set_mcr4 - indirect write to MUX control
//  register 4
//-------------------------------------------------

void am79c30a_device::set_mcr4(u8 data)
{
	if (BIT(data, 3) != BIT(m_mcr4, 3))
		LOG("%s: Bb-/Bc-channel byte available interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(data, 4) != BIT(m_mcr4, 4))
		LOG("%s: Bb bit order %sreversed (%cSB first)\n", machine().describe_context(), BIT(data, 4) ? "" : "not ", BIT(data, 4) ? 'L' : 'M');
	if (BIT(data, 5) != BIT(m_mcr4, 5))
		LOG("%s: Bc bit order %sreversed (%cSB first)\n", machine().describe_context(), BIT(data, 5) ? "" : "not ", BIT(data, 5) ? 'L' : 'M');
	if ((data & 0xc7) != 0)
		logerror("%s: Writing %02XH to MCR4 reserved bits\n", machine().describe_context(), data & 0xc7);

	m_mcr4 = data;
}


//-------------------------------------------------
//  next_frame - time left until the next 125 us
//  frame
//-------------------------------------------------

attotime am79c30a_device::next_frame() const
{
	return clocks_to_attotime(FRAME_DIVIDER - machine().time().as_ticks(clock()) % FRAME_DIVIDER);
}


//-------------------------------------------------
//  update_frame_timer - start or stop the exchange
//  of B-channel data
//-------------------------------------------------

void am79c30a_device::update_frame_timer()
{
	bool const mux = m_mcr[0] != 0 || m_mcr[1] != 0 || m_mcr[2] != 0;
	if (!dlc_active() || (!mux && port_mode() != PORT_SBP && !iom_running()))
	{
		m_map_stream->update();
		m_ba_connected = false;
		m_frame_timer->adjust(attotime::never);
	}
	else if (m_frame_timer->expire().is_never())
		m_frame_timer->adjust(next_frame(), 0, clocks_to_attotime(FRAME_DIVIDER));
}


//-------------------------------------------------
//  frame_tick - exchange one byte of each B channel
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(am79c30a_device::frame_tick)
{
	m_map_stream->update();

	bool const activated = (m_lsr & 0x07) == STATE_F7;
	u8 from[CHANNEL_BF + 1], to[CHANNEL_BF + 1];
	bool connected[CHANNEL_BF + 1];
	for (unsigned i = CHANNEL_NONE; i <= CHANNEL_BF; i++)
	{
		from[i] = to[i] = 0xff;
		connected[i] = false;
	}

	if (activated)
	{
		from[CHANNEL_B1] = m_bch_in_callback(0);
		from[CHANNEL_B2] = m_bch_in_callback(1);
	}
	from[CHANNEL_BA] = m_ba_tx;
	from[CHANNEL_BB] = m_mpi_tx[0];
	from[CHANNEL_BC] = m_mpi_tx[1];
	if (port_mode() == PORT_SBP)
	{
		for (unsigned i = 0; i < 3; i++)
			from[CHANNEL_BD + i] = port_read(i, true);
	}
	else if (iom_running())
		iom_receive(from);

	// Connections in later registers have priority over those in earlier ones
	for (u8 const mcr : m_mcr)
	{
		u8 const port1 = mcr >> 4, port2 = mcr & 0x0f;
		if (port1 != CHANNEL_NONE && port1 <= CHANNEL_BF && port2 != CHANNEL_NONE && port2 <= CHANNEL_BF)
		{
			to[port1] = from[port2];
			to[port2] = from[port1];
			connected[port1] = connected[port2] = true;
		}
	}

	if (activated)
	{
		m_bch_out_callback(0, BIT(m_lmr1, 0) ? to[CHANNEL_B1] : 0xff);
		m_bch_out_callback(1, BIT(m_lmr1, 1) ? to[CHANNEL_B2] : 0xff);
	}
	m_ba_rx = to[CHANNEL_BA];
	m_ba_connected = connected[CHANNEL_BA];
	m_mpi_rx[0] = to[CHANNEL_BB];
	m_mpi_rx[1] = to[CHANNEL_BC];
	if (port_mode() == PORT_SBP)
	{
		for (unsigned i = 0; i < 3; i++)
			port_write(i, to[CHANNEL_BD + i], false);
	}
	else if (iom_running())
		iom_transmit(to);

	if ((connected[CHANNEL_BB] || connected[CHANNEL_BC]) && BIT(m_mcr4, 3))
	{
		m_ir |= 0x10;
		int_update(0);
	}
}


//**************************************************************************
//  MAIN AUDIO PROCESSOR (MAP)
//**************************************************************************

//-------------------------------------------------
//  set_x_coeff - indirect write to X-filter
//  coefficient register (16 bytes)
//-------------------------------------------------

void am79c30a_device::set_x_coeff(unsigned n, u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to X h%u %cSB\n", machine().describe_context(), data, n, msb ? 'M' : 'L');

	if (msb)
		m_x_coeff[n] = (m_x_coeff[n] & 0x00ff) | u16(data) << 8;
	else
		m_x_coeff[n] = (m_x_coeff[n] & 0xff00) | data;
}


//-------------------------------------------------
//  set_r_coeff - indirect write to R-filter
//  coefficient register (16 bytes)
//-------------------------------------------------

void am79c30a_device::set_r_coeff(unsigned n, u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to R h%u %cSB\n", machine().describe_context(), data, n, msb ? 'M' : 'L');

	if (msb)
		m_r_coeff[n] = (m_r_coeff[n] & 0x00ff) | u16(data) << 8;
	else
		m_r_coeff[n] = (m_r_coeff[n] & 0xff00) | data;

}


//-------------------------------------------------
//  set_gx_coeff - indirect write to GX-gain
//  coefficient register (2 bytes)
//-------------------------------------------------

void am79c30a_device::set_gx_coeff(u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to GX %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_gx_coeff = (m_gx_coeff & 0x00ff) | u16(data) << 8;
	else
		m_gx_coeff = (m_gx_coeff & 0xff00) | data;
}


//-------------------------------------------------
//  set_gr_coeff - indirect write to GR-gain
//  coefficient register (2 bytes)
//-------------------------------------------------

void am79c30a_device::set_gr_coeff(u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to GR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_gr_coeff = (m_gr_coeff & 0x00ff) | u16(data) << 8;
	else
		m_gr_coeff = (m_gr_coeff & 0xff00) | data;
}


//-------------------------------------------------
//  set_ger_coeff - indirect write to GER-gain
//  coefficient register (2 bytes)
//-------------------------------------------------

void am79c30a_device::set_ger_coeff(u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to GER %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_ger_coeff = (m_ger_coeff & 0x00ff) | u16(data) << 8;
	else
		m_ger_coeff = (m_ger_coeff & 0xff00) | data;
}


//-------------------------------------------------
//  set_stgr - indirect write to sidetone-gain
//  coefficient register (2 bytes)
//-------------------------------------------------

void am79c30a_device::set_stgr(u8 data, bool msb)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to STGR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_stgr = (m_stgr & 0x00ff) | u16(data) << 8;
	else
		m_stgr = (m_stgr & 0xff00) | data;
}


//-------------------------------------------------
//  set_ftgr - indirect write to frequency
//  tone generator register 1 or 2
//-------------------------------------------------

void am79c30a_device::set_ftgr(unsigned n, u8 data)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to FTGR%u\n", machine().describe_context(), data, n + 1);

	m_ftgr[n] = data;
}


//-------------------------------------------------
//  set_atgr - indirect write to amplitude
//  tone generator register 1 or 2
//-------------------------------------------------

void am79c30a_device::set_atgr(unsigned n, u8 data)
{
	m_map_stream->update();

	LOG("%s: Writing %02XH to ATGR%u\n", machine().describe_context(), data, n + 1);

	m_atgr[n] = data;
}


//-------------------------------------------------
//  set_mmr1 - indirect write to MAP mode register
//  1
//-------------------------------------------------

void am79c30a_device::set_mmr1(u8 data)
{
	m_map_stream->update();

	if (BIT(m_mmr1, 0) != BIT(data, 0))
		LOG("%s: %s-law\n", machine().describe_context(), BIT(data, 0) ? "A" : "u");
	if (BIT(m_mmr1, 1) != BIT(data, 1))
		LOG("%s: GX %s\n", machine().describe_context(), BIT(data, 1) ? "coefficient loaded" : "bypassed");
	if (BIT(m_mmr1, 2) != BIT(data, 2))
		LOG("%s: GR %s\n", machine().describe_context(), BIT(data, 2) ? "coefficient loaded" : "bypassed");
	if (BIT(m_mmr1, 3) != BIT(data, 3))
		LOG("%s: GER %s\n", machine().describe_context(), BIT(data, 3) ? "coefficient loaded" : "bypassed");
	if (BIT(m_mmr1, 4) != BIT(data, 4))
		LOG("%s: X %s\n", machine().describe_context(), BIT(data, 4) ? "coefficient loaded" : "bypassed");
	if (BIT(m_mmr1, 5) != BIT(data, 5))
		LOG("%s: R %s\n", machine().describe_context(), BIT(data, 5) ? "coefficient loaded" : "bypassed");
	if (BIT(m_mmr1, 6) != BIT(data, 6))
		LOG("%s: Sidetone gain %s\n", machine().describe_context(), BIT(data, 6) ? "coefficient loaded" : "= -18 dB");
	if (BIT(m_mmr1, 7) != BIT(data, 7))
		LOG("%s: Digital loopback at MAP #1 %sabled\n", machine().describe_context(), BIT(data, 7) ? "en" : "dis");

	m_mmr1 = data;
}


//-------------------------------------------------
//  set_mmr2 - indirect write to MAP mode register
//  2
//-------------------------------------------------

void am79c30a_device::set_mmr2(u8 data)
{
	m_map_stream->update();

	if (BIT(m_mmr2, 0) != BIT(data, 0))
		LOG("%s: AIN%c selected\n", machine().describe_context(), BIT(data, 0) ? 'B' : 'A');
	if (BIT(m_mmr2, 1) != BIT(data, 1))
		LOG("%s: %s selected\n", machine().describe_context(), BIT(data, 1) ? "LS1/LS2" : "EAR1/EAR2");
	if (BIT(m_mmr2, 2) != BIT(data, 2))
		LOG("%s: DTMF %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_mmr2, 3) != BIT(data, 3))
		LOG("%s: Tone generator %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(m_mmr2, 4) != BIT(data, 4))
		LOG("%s: Tone ringer %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_mmr2, 5) != BIT(data, 5))
		LOG("%s: High pass filter %sabled\n", machine().describe_context(), BIT(data, 5) ? "dis" : "en");
	if (BIT(m_mmr2, 6) != BIT(data, 6))
		LOG("%s: ADC auto-zero function %sabled\n", machine().describe_context(), BIT(data, 6) ? "dis" : "en");
	if (BIT(data, 7))
		logerror("%s: MMR2 reserved bit 7 set\n", machine().describe_context());

	m_mmr2 = data;
}


//-------------------------------------------------
//  set_mmr3 - indirect write to MAP mode register
//  3
//-------------------------------------------------

void am79c30a_device::set_mmr3(u8 data)
{
	m_map_stream->update();
	m_str_stream->update();

	if (BIT(data, 7))
		logerror("%s: MMR3 reserved bit 7 set\n", machine().describe_context());
	if ((m_mmr3 & 0x70) != (data & 0x70))
	{
		if ((data & 0x70) > 0x40)
			logerror("%s: Reserved pre-amplifier setting\n", machine().describe_context());
		else
			LOG("%s: +%d-dB pre-amplifier gain (%.3f-V maximum peak input voltage)\n", machine().describe_context(),
				((data & 0x70) >> 4) * 6,
				1.250 / (1 << ((data & 0x70) >> 4)));
	}
	if (BIT(m_mmr3, 3) != BIT(data, 3))
		LOG("%s: Mute %s\n", machine().describe_context(), BIT(data, 3) ? "on" : "off");
	if (BIT(m_mmr3, 2) != BIT(data, 2))
		LOG("%s: Digital loopback 2 %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_mmr3, 1) != BIT(data, 1))
		LOG("%s: EAR %s LS %sly enabled\n", machine().describe_context(), BIT(data, 1) ? "and" : "or", BIT(data, 1) ? "simultaneous" : "exclusive");
	if (BIT(m_mmr3, 0) != BIT(data, 0))
		LOG("%s: Secondary tone ringer %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");

	m_mmr3 = data;
}


//-------------------------------------------------
//  set_stra - indirect write to secondary tone
//  ringer amplitude register
//-------------------------------------------------

void am79c30a_device::set_stra(u8 data)
{
	m_str_stream->update();

	if ((data & 0x0f) != 0)
		logerror("%s: STRA reserved bits %02XH set\n", machine().describe_context(), data & 0x0f);
	if ((m_stra & 0xf0) != (data & 0xf0))
	{
		if ((data & 0xf0) == 0)
			LOG("%s: Secondary tone ringer silent\n", machine().describe_context());
		else if ((data & 0xf0) < 0x60)
			logerror("%s: Secondary tone ringer reserved setting\n", machine().describe_context());
		else
		{
			u8 a = 15 - ((data & 0xf0) >> 4);
			LOG("%s: Secondary tone ringer %.2f V peak-to-peak, %d dB relative\n", machine().describe_context(),
				5.0 * pow(2.0, a * -0.5),
				a * -3);
		}
	}

	m_stra = data;
}


//-------------------------------------------------
//  set_strf - indirect write to secondary tone
//  ringer frequency register
//-------------------------------------------------

void am79c30a_device::set_strf(u8 data)
{
	m_str_stream->update();

	if (m_strf != data)
		LOG("%s: Secondary tone ringer frequency control = %02XH\n", machine().describe_context(), data);

	m_strf = data;
}


//-------------------------------------------------
//  alaw_decode, alaw_encode - ITU-T G.711 A-law
//-------------------------------------------------

double am79c30a_device::alaw_decode(u8 data)
{
	data ^= 0x55;
	int const segment = BIT(data, 4, 3);
	int const value = ((data & 0x0f) << 1) | 1;
	int const magnitude = (segment != 0) ? (value + 32) << (segment - 1) : value;
	return (BIT(data, 7) ? magnitude : -magnitude) / 4096.0;
}

u8 am79c30a_device::alaw_encode(double sample)
{
	int const magnitude = std::min(int(std::abs(sample) * 4096.0), 4095);
	int segment = 0;
	while ((magnitude >> segment) >= 32)
		segment++;
	u8 const code = (segment != 0) ? (segment << 4) | ((magnitude >> segment) & 0x0f) : magnitude >> 1;
	return (code | (sample < 0 ? 0x00 : 0x80)) ^ 0x55;
}


//-------------------------------------------------
//  ulaw_decode, ulaw_encode - ITU-T G.711 u-law
//-------------------------------------------------

double am79c30a_device::ulaw_decode(u8 data)
{
	data = ~data;
	int const magnitude = ((((data & 0x0f) << 1) + 33) << BIT(data, 4, 3)) - 33;
	return (BIT(data, 7) ? -magnitude : magnitude) / 8192.0;
}

u8 am79c30a_device::ulaw_encode(double sample)
{
	int const magnitude = std::min(int(std::abs(sample) * 8192.0), 8158) + 33;
	int segment = 0;
	while ((magnitude >> segment) >= 64)
		segment++;
	return ~((sample < 0 ? 0x80 : 0x00) | (segment << 4) | ((magnitude >> (segment + 1)) & 0x0f));
}


//-------------------------------------------------
//  coefficient - value of a sign and exponent
//-------------------------------------------------

double am79c30a_device::coefficient(unsigned nibble)
{
	return std::ldexp(BIT(nibble, 3) ? -1.0 : 1.0, -int(nibble & 0x07));
}


//-------------------------------------------------
//  fir_coefficient - coefficient of the X and R
//  filters, which is also the GX, GR and sidetone
//  gain minus one
//-------------------------------------------------

double am79c30a_device::fir_coefficient(u16 data)
{
	double const a0 = coefficient(BIT(data, 0, 4));
	double const a1 = coefficient(BIT(data, 4, 4));
	double const a2 = coefficient(BIT(data, 8, 4));
	double const a3 = coefficient(BIT(data, 12, 4));
	return a3 * (1.0 + a2 * (1.0 + a1 * (1.0 + a0)));
}


//-------------------------------------------------
//  ger_gain - GER gain
//-------------------------------------------------

double am79c30a_device::ger_gain(u16 data)
{
	double gain = 1.0;
	for (int i = 0; i < 16; i += 4)
		gain *= 1.0 + coefficient(BIT(data, i, 4));
	return gain;
}


//-------------------------------------------------
//  tone_gain - amplitude of a tone generator
//-------------------------------------------------

double am79c30a_device::tone_gain(u8 data)
{
	return coefficient(BIT(data, 4, 4)) * (1.0 + coefficient(BIT(data, 0, 4)));
}


//-------------------------------------------------
//  next_tone - one sample of a tone
//-------------------------------------------------

double am79c30a_device::next_tone(double &phase, double frequency)
{
	if (frequency == 0.0)
		phase = 0.0;

	double const sample = std::sin(phase * 2.0 * std::numbers::pi);
	phase += frequency * FRAME_DIVIDER;
	phase -= std::floor(phase);
	return sample;
}


//-------------------------------------------------
//  tone_frequency - frequency of the tone generator
//  and tone ringer relative to XTAL2
//-------------------------------------------------

double am79c30a_device::tone_frequency() const
{
	return (m_ftgr[0] != 0) ? 1.0 / (FRAME_DIVIDER * (512 / m_ftgr[0] + 1)) : 0.0;
}


//-------------------------------------------------
//  dtmf_frequency - frequency of one tone of the
//  DTMF generator relative to XTAL2
//-------------------------------------------------

double am79c30a_device::dtmf_frequency(unsigned n) const
{
	return (m_ftgr[n] != 0) ? 8.0 / (FRAME_DIVIDER * (8192 / m_ftgr[n] + 1)) : 0.0;
}


//-------------------------------------------------
//  str_half_period - half period of the secondary
//  tone ringer, in samples (0 if not valid)
//-------------------------------------------------

unsigned am79c30a_device::str_half_period() const
{
	// The frequency is given as the state of a shift register
	u8 state = 0x3f;
	for (unsigned count = 2; count < 256; count++)
	{
		if (state == m_strf)
			return (count >= 4) ? count * 2 : 0;
		state = (state >> 1) | ((BIT(state, 0) ^ BIT(state, 2) ^ BIT(state, 3) ^ BIT(state, 4)) << 7);
	}
	return 0;
}


//-------------------------------------------------
//  sound_stream_update - handle a stream update
//-------------------------------------------------

void am79c30a_device::sound_stream_update(sound_stream &stream)
{
	if (&stream == m_str_stream)
		str_update(stream);
	else
		map_update(stream);
}


//-------------------------------------------------
//  filter - one sample through a filter section
//-------------------------------------------------

// Third-order Butterworth filter, 182 Hz
const am79c30a_device::filter_section am79c30a_device::s_high_pass[2] =
{
	{ 0.933189965625, -0.933189965625, 0.0, -0.866379931250, 0.0 },
	{ 0.928747633241, -1.857495266482, 0.928747633241, -1.847974520337, 0.867016012627 }
};

// Second-order Chebyshev filter, 3400 Hz with 0.2 dB ripple
const am79c30a_device::filter_section am79c30a_device::s_low_pass =
	{ 0.819162814440, 1.638325628880, 0.819162814440, 1.598259283896, 0.678391973864 };

double am79c30a_device::filter(double (&state)[2], const filter_section &section, double sample)
{
	double const result = section.b0 * sample + state[0];
	state[0] = section.b1 * sample - section.a1 * result + state[1];
	state[1] = section.b2 * sample - section.a2 * result;
	return result;
}


//-------------------------------------------------
//  map_update - run the main audio processor
//-------------------------------------------------

void am79c30a_device::map_update(sound_stream &stream)
{
	if (!map_active())
	{
		m_map_out = 0.0;
		return;
	}

	bool const alaw = BIT(m_mmr1, 0);
	bool const loopback1 = BIT(m_mmr1, 7);
	bool const loopback2 = BIT(m_mmr3, 2);
	bool const ear = !loopback2 && (BIT(m_mmr3, 1) || !BIT(m_mmr2, 1));
	bool const ls = !loopback2 && (BIT(m_mmr3, 1) || BIT(m_mmr2, 1)) && !str_active();
	double const ga = 1 << std::min<int>(BIT(m_mmr3, 4, 3), 4);
	double const gx = BIT(m_mmr1, 1) ? 1.0 + fir_coefficient(m_gx_coeff) : 1.0;
	double const gr = BIT(m_mmr1, 2) ? 1.0 + fir_coefficient(m_gr_coeff) : 1.0;
	double const ger = BIT(m_mmr1, 3) ? ger_gain(m_ger_coeff) : 1.0;
	double const stg = BIT(m_mmr1, 6) ? 1.0 + fir_coefficient(m_stgr) : pow(10.0, -18.0 / 20.0);
	double const loopback1_gain = pow(10.0, 2.5 / 20.0);

	// Analog sidetone is programmed in steps of 1.5 dB
	unsigned const astg = BIT(m_efcr, 3, 4);
	double const analog_sidetone = (astg != 0) ? pow(10.0, (astg * 1.5 - 28.5) / 20.0) : 0.0;

	// Only one of the tone generators may be enabled
	u8 const tone = BIT(m_mmr2, 2, 3);

	auto const limit = [] (double sample) { return std::clamp(sample, -1.0, 1.0); };
	auto const fir =
			[] (double (&delay)[8], const u16 (&coeff)[8], double sample)
			{
				std::copy_backward(&delay[0], &delay[7], &delay[8]);
				delay[0] = sample;
				double result = 0.0;
				for (int i = 0; i < 8; i++)
					result += fir_coefficient(coeff[i]) * delay[i];
				return result;
			};

	for (int i = 0; i < stream.samples(); i++)
	{
		// Transmitter
		double const input = BIT(m_mmr3, 3) ? 0.0 : stream.get(BIT(m_mmr2, 0) ? INPUT_AINB : INPUT_AINA, i);
		double const analog = limit((loopback2 ? m_map_out : input) * ga);
		double tx = loopback1 ? limit(m_map_out * loopback1_gain) : analog;
		if (tone == 1)
		{
			for (int n = 0; n < 2; n++)
				tx += next_tone(m_tone_phase[n], dtmf_frequency(n)) * tone_gain(m_atgr[n]);
			tx = limit(tx);
		}
		if (!BIT(m_mmr2, 5))
		{
			for (int n = 0; n < 2; n++)
				tx = filter(m_hp_state[n], s_high_pass[n], tx);
		}
		tx = limit(filter(m_lp_state[0], s_low_pass, tx));
		if (BIT(m_mmr1, 4))
			tx = limit(fir(m_x_delay, m_x_coeff, tx));
		m_peakx = std::max<u8>(m_peakx, alaw_encode(std::abs(tx)) ^ 0xd5);
		double const sidetone = tx * stg;
		tx = limit(tx * gx);
		m_ba_tx = alaw ? alaw_encode(tx) : ulaw_encode(tx);

		// Receiver
		double rx = !m_ba_connected ? 0.0 : alaw ? alaw_decode(m_ba_rx) : ulaw_decode(m_ba_rx);
		m_peakr = std::max<u8>(m_peakr, alaw_encode(std::abs(rx)) ^ 0xd5);
		rx = limit(rx * gr + sidetone);
		if (tone == 2)
			rx = limit(rx + next_tone(m_tone_phase[0], tone_frequency()) * tone_gain(m_atgr[0]));
		rx = limit(rx * ger);
		if (tone == 4)
			rx = next_tone(m_tone_phase[0], tone_frequency()) * tone_gain(m_atgr[1]);
		if (BIT(m_mmr1, 5))
			rx = limit(fir(m_r_delay, m_r_coeff, rx));
		rx = limit(filter(m_lp_state[1], s_low_pass, rx));
		m_map_out = rx;

		// The earpiece has twice the full scale voltage of the inputs
		if (ear)
			stream.put(OUTPUT_EAR, i, limit(rx + analog * 0.5 * analog_sidetone));
		if (ls)
			stream.put(OUTPUT_LS, i, rx);
	}
}


//-------------------------------------------------
//  str_update - run the secondary tone ringer
//-------------------------------------------------

void am79c30a_device::str_update(sound_stream &stream)
{
	unsigned const half_period = str_half_period();
	if (!str_active() || half_period == 0 || (m_stra & 0xf0) < 0x60)
		return;

	sound_stream::sample_t const level = pow(2.0, (int(BIT(m_stra, 4, 4)) - 15) * 0.5);
	for (int i = 0; i < stream.samples(); i++)
	{
		if (++m_str_count >= half_period)
		{
			m_str_count = 0;
			m_str_out = !m_str_out;
		}
		stream.put(0, i, m_str_out ? level : -level);
	}
}


//**************************************************************************
//  DATA LINK CONTROLLER (DLC)
//**************************************************************************

// Distance from each D-channel bit to the next one, in bits of the S interface frame
const u8 am79c30a_device::s_dch_slot[4] = { 13, 11, 11, 13 };

// FIFO thresholds in normal and extended mode
const u8 am79c30a_device::s_rx_threshold[2][4] = { { 1, 2, 4, 8 }, { 1, 16, 24, 30 } };
const u8 am79c30a_device::s_tx_threshold[2][4] = { { 1, 2, 4, 8 }, { 1, 6, 10, 14 } };


//-------------------------------------------------
//  update_dch_timer - run the D-channel if the LIU
//  is enabled or looped back
//-------------------------------------------------

void am79c30a_device::update_dch_timer()
{
	if (BIT(m_lmr1, 6) || (dlc_active() && BIT(m_lmr2, 0)))
	{
		if (m_dch_timer->expire().is_never())
		{
			m_slot = 0;
			m_dch_timer->adjust(clocks_to_attotime(64 * 12));
		}
	}
	else
		m_dch_timer->adjust(attotime::never);
}


//-------------------------------------------------
//  dch_tick - exchange a D-channel bit
//-------------------------------------------------

TIMER_CALLBACK_MEMBER(am79c30a_device::dch_tick)
{
	m_dch_timer->adjust(clocks_to_attotime(64 * s_dch_slot[m_slot]));

	bool const activated = (m_lsr & 0x07) == STATE_F7;
	u8 const in = activated ? m_dch_in_callback() : 0x03;
	bool const loop_dsc = BIT(m_lmr2, 0);
	bool const loop_liu = BIT(m_lmr2, 1);
	bool out = true;

	if (dlc_active() && !dlc_on_iom())
	{
		// The last bit sent is echoed in the next E-channel bit
		bool const echo = activated ? BIT(in, 1) : m_tx_last;
		if (echo != bool(m_tx_last))
		{
			m_stop = true;
			if (m_tx_check && !BIT(m_lmr2, 2))
			{
				raise_der(0x04);
				tx_flush();
			}
		}

		if (echo)
		{
			if (m_e_ones < 0xff)
				m_e_ones++;
		}
		else
			m_e_ones = 0;

		// The lower priority is left when its count is reached
		if (m_low_priority && m_e_ones >= 9 + 2 * m_lpr)
			m_low_priority = false;
		if (m_e_ones >= 8 + 2 * m_lpr + (m_low_priority ? 1 : 0))
			m_stop = false;

		// A downstream device that accesses the TIC bus sends its D-channel data
		bool const downstream = tic_master() && !(m_iom_in[IOM_TIC] & TIC_BAC) && !tx_busy();
		if (loop_liu)
			m_tx_check = false;
		else if (downstream && !loop_dsc)
		{
			m_tx_check = false;
			if (activated && !m_stop)
				out = BIT(m_iom_d_up, 7);
		}
		else if (activated || loop_dsc)
			out = tx_bit();
		else
			m_tx_check = false;
		m_iom_d_up = (m_iom_d_up << 1) | 1;
		m_tx_last = out;

		m_iom_d_down = (m_iom_d_down << 1) | BIT(in, 0);

		bool const rx = loop_dsc ? out : BIT(in, 0);
		if (!BIT(m_init, 6))
		{
			rx_idle_detect(rx);
			rx_bit(rx);
		}
	}

	if (loop_liu)
		out = BIT(in, 0);
	if (activated)
		m_dch_out_callback(out ? 1 : 0);

	m_slot = (m_slot + 1) & 3;
	if (m_slot == 0 && BIT(m_lmr1, 6))
		liu_tick();
}


//-------------------------------------------------
//  dlc_reset - clear read-only registers and
//  buffers
//-------------------------------------------------

void am79c30a_device::dlc_reset()
{
	m_dsr1 = 0;
	m_dsr2 = 0x10;
	m_der = 0;

	m_rx_count = 0;
	m_rx_held = 0;
	m_rx_bits = 0;
	m_rx_in_packet = false;
	m_rx_queued = 0;
	m_rx_ones = 0;
	m_rx_flags = 0;
	m_rx_flag_shift = 0xff;
	m_rx_flag_bits = 0;
	rx_reset();

	m_tx_count = 0;
	m_tx_state = TX_IDLE;
	m_tx_start = false;
	m_tx_last = 1;
	m_tx_check = false;
}


//-------------------------------------------------
//  rx_idle_detect - detect mark idle and flag idle
//-------------------------------------------------

void am79c30a_device::rx_idle_detect(bool bit)
{
	if (!bit)
	{
		m_rx_ones = 0;
		m_dsr2 &= 0xdf;
	}
	else if (m_rx_ones < 15 && ++m_rx_ones == 15)
		m_dsr2 |= 0x20;

	m_rx_flag_shift = (m_rx_flag_shift >> 1) | (bit ? 0x80 : 0x00);
	if (m_rx_flag_bits < 0xff)
		m_rx_flag_bits++;
	if (m_rx_flag_shift == 0x7e)
	{
		// Flags may share a zero; the first one might close a packet
		if (m_rx_flag_bits == 7 || m_rx_flag_bits == 8)
		{
			if (m_rx_flags < 3 && ++m_rx_flags == 3)
				m_dsr2 |= 0x40;
		}
		else
			m_rx_flags = 0;
		m_rx_flag_bits = 0;
	}
	else if (m_rx_flag_bits > 8)
	{
		m_rx_flags = 0;
		m_dsr2 &= 0xbf;
	}
}


//-------------------------------------------------
//  rx_packets - number of packets in the receive
//  FIFO
//-------------------------------------------------

unsigned am79c30a_device::rx_packets() const
{
	unsigned packets = 0;
	for (unsigned n = 0; n < m_rx_count; n++)
		if ((m_rx_fifo[n] & RX_LAST) || n + 1 == m_rx_count)
			packets++;
	return packets;
}


//-------------------------------------------------
//  frame_start - opening flag has been received
//-------------------------------------------------

void am79c30a_device::frame_start()
{
	m_rx_in_packet = true;
	m_rx_bits = 0;
	m_rx_held = 0;
	m_rx_stored = 0;
}


//-------------------------------------------------
//  data_bit - data bit of a packet
//-------------------------------------------------

void am79c30a_device::data_bit(bool value)
{
	m_rx_shift = (m_rx_shift >> 1) | (value ? 0x80 : 0x00);
	m_rx_bits++;
	if ((m_rx_bits & 7) != 0)
		return;

	// Packet reception is in progress
	if (m_rx_bits == 8)
		m_dsr1 |= 0x04;

	if (!m_rx_in_packet)
		return;

	// Bytes reach the FIFO after a delay of three bytes
	if (m_rx_held == 3)
	{
		u8 const data = m_rx_hold[0];
		m_rx_hold[0] = m_rx_hold[1];
		m_rx_hold[1] = m_rx_hold[2];
		m_rx_held--;

		// Keep the byte to mark the end of the packet if the FIFO has been emptied
		if (m_rx_stored >= m_drlr)
		{
			if (m_rx_count == 0)
				rx_push(data);
			rx_finish(0x10);
			return;
		}
		if (!rx_push(data))
		{
			rx_finish(0x40);
			return;
		}
	}
	m_rx_hold[m_rx_held++] = m_rx_shift;

	if (m_rx_bits == 16)
		rx_address();
}


//-------------------------------------------------
//  rx_address - first two bytes of a packet have
//  been received
//-------------------------------------------------

void am79c30a_device::rx_address()
{
	u8 asr = 0;
	if ((m_dmr1 & 0xf0) != 0)
	{
		u8 const mask = BIT(m_dmr4, 6) ? 0xff : 0xfd;
		for (int n = 0; n < 4; n++)
		{
			bool const first = ((m_rx_hold[0] ^ m_frar[n]) & mask) == 0;
			bool const second = m_rx_hold[1] == m_srar[n];
			bool const match = !BIT(m_dmr4, 5) ? (first && second) : BIT(m_dmr4, 7) ? second : first;
			if (BIT(m_dmr1, n + 4) && match)
				asr |= 1 << n;
		}
		if (asr == 0)
		{
			m_rx_in_packet = false;
			return;
		}
	}

	// A third packet is lost
	if (m_rx_queued == 2 || rx_packets() >= 2)
	{
		m_rx_in_packet = false;
		raise_dsr2(0x04);
		return;
	}

	unsigned const n = m_rx_queued++;
	m_rx_drcr[n] = 0;
	m_rx_asr[n] = asr;
	m_rx_status[n] = 0x01;
	rx_report(n);
}


//-------------------------------------------------
//  rx_report - set status of the packet whose
//  count is at the output of DRCR
//-------------------------------------------------

void am79c30a_device::rx_report(unsigned n)
{
	if (n == 0 && m_rx_queued != 0)
	{
		// Each status is given only once
		u8 const status = m_rx_status[0] & 0x03 & ~(m_rx_status[0] >> 4);
		m_rx_status[0] |= status << 4;
		if (status != 0)
			raise_dsr1(status);
	}
}


//-------------------------------------------------
//  drcr_next - advance DRCR and ASR
//-------------------------------------------------

void am79c30a_device::drcr_next()
{
	// The count isn't valid until the packet has ended
	if (m_rx_queued == 0 || !BIT(m_rx_status[0], 1))
		return;

	m_dsr1 &= 0xfc;
	m_der &= 0x84;
	m_rx_queued--;
	m_rx_drcr[0] = m_rx_drcr[1];
	m_rx_asr[0] = m_rx_asr[1];
	m_rx_status[0] = m_rx_status[1];
	rx_report(0);
}


//-------------------------------------------------
//  rx_push - put a byte of a packet into the
//  receive FIFO
//-------------------------------------------------

bool am79c30a_device::rx_push(u8 data)
{
	if (m_rx_count >= rx_fifo_size())
		return false;

	bool const second = m_rx_count != 0 && (m_rx_fifo[m_rx_count - 1] & RX_LAST) != 0;
	m_rx_fifo[m_rx_count++] = data;
	m_rx_stored++;
	raise_dsr2(second ? 0x82 : 0x02);

	bool const threshold = m_rx_count == s_rx_threshold[BIT(m_efcr, 0)][m_dmr4 & 0x03];
	if (threshold && BIT(m_dmr1, 1))
		raise_ir(0x02);
	if (threshold || second)
		clock_speedup();

	return true;
}


//-------------------------------------------------
//  rx_finish - end of a packet
//-------------------------------------------------

void am79c30a_device::rx_finish(u8 errors)
{
	m_rx_in_packet = false;

	if (m_rx_count != 0 && !(m_rx_fifo[m_rx_count - 1] & RX_LAST))
	{
		m_rx_fifo[m_rx_count - 1] |= RX_LAST | (u16(errors) << 9);
		m_rx_drcr[m_rx_queued - 1] = m_rx_stored;
		m_rx_status[m_rx_queued - 1] |= 0x02;
		rx_report(m_rx_queued - 1);
	}
	else if (m_rx_queued != 0)
	{
		// None of its bytes fit into the FIFO
		m_rx_queued--;
	}
}


//-------------------------------------------------
//  frame_end - closing flag has been received
//-------------------------------------------------

void am79c30a_device::frame_end()
{
	m_dsr1 &= 0xfb;
	if (!m_rx_in_packet || m_rx_bits < 16)
	{
		m_rx_in_packet = false;
		return;
	}

	u8 errors = 0;
	if ((m_rx_bits & 7) != 0)
		errors |= 0x02;
	if (!is_frame_check_good())
		errors |= 0x08;
	if (m_rx_bits < 5 * 8)
		errors |= 0x20;

	// The frame check sequence is only stored if this is enabled
	unsigned const bytes = BIT(m_dmr3, 7) ? m_rx_held : (m_rx_held > 2) ? (m_rx_held - 2) : 1;
	for (unsigned n = 0; n < bytes; n++)
	{
		if (m_rx_stored >= m_drlr)
		{
			if (m_rx_count == 0)
				rx_push(m_rx_hold[n]);
			errors |= 0x10;
			break;
		}
		if (!rx_push(m_rx_hold[n]))
		{
			errors |= 0x40;
			break;
		}
	}
	rx_finish(errors);
}


//-------------------------------------------------
//  frame_abort - seven ones have been received
//-------------------------------------------------

void am79c30a_device::frame_abort()
{
	m_dsr1 &= 0xfb;
	if (m_rx_in_packet && m_rx_bits >= 16)
	{
		// The oldest byte that is held marks the end of the packet
		rx_push(m_rx_hold[0]);
		rx_finish(0x01);
	}
	m_rx_in_packet = false;
}


//-------------------------------------------------
//  tx_flush - stop transmission
//-------------------------------------------------

void am79c30a_device::tx_flush()
{
	m_tx_state = TX_IDLE;
	m_tx_start = false;
	m_tx_check = false;
	m_tx_count = 0;
	m_dsr2 |= 0x10;
}


//-------------------------------------------------
//  tx_abort - abort a packet
//-------------------------------------------------

void am79c30a_device::tx_abort()
{
	bool const active = m_tx_state != TX_IDLE && m_tx_state != TX_IDLE_FLAG;
	tx_flush();
	if (active)
	{
		m_tx_state = TX_ABORT;
		m_tx_shift = 0x7f;
		m_tx_left = 8;
	}
}


//-------------------------------------------------
//  tx_next_byte - get the next byte of a packet
//-------------------------------------------------

bool am79c30a_device::tx_next_byte(u8 &data)
{
	if (m_tx_address != 0)
	{
		data = (m_tx_address == 2) ? (m_tar & 0xff) : (m_tar >> 8);
		m_tx_address--;
		return true;
	}
	if (m_tx_count == 0)
		return false;

	data = m_tx_fifo[0];
	m_tx_count--;
	std::copy_n(&m_tx_fifo[1], m_tx_count, &m_tx_fifo[0]);
	if (--m_dtcr == 0)
	{
		// DTCR can be loaded for the next packet from now on
		m_tx_end = true;
		raise_dsr2(0x08);
	}
	raise_dsr2(0x10);
	if (tx_fifo_size() - m_tx_count == s_tx_threshold[BIT(m_efcr, 0)][(m_dmr4 >> 2) & 0x03] && BIT(m_dmr1, 0))
		raise_ir(0x01);
	return true;
}


//-------------------------------------------------
//  tx_clear - whether a packet may be started
//-------------------------------------------------

bool am79c30a_device::tx_clear() const
{
	if (dlc_on_iom())
		return !BIT(m_ppcr3, 3) || (m_tic_state == TIC_OWNER && !(m_iom_in[IOM_TIC] & TIC_STOP));

	// With TIC bus, the D channel may be in use by a downstream device
	if (tic_master() && !(m_iom_in[IOM_TIC] & TIC_BAC))
		return false;

	return BIT(m_dmr4, 4) || m_e_ones >= 8 + 2 * m_lpr + (m_low_priority ? 1 : 0);
}


//-------------------------------------------------
//  tx_bit - get the next bit to transmit
//-------------------------------------------------

bool am79c30a_device::tx_bit()
{
	if (m_tx_state == TX_IDLE || m_tx_state == TX_IDLE_FLAG)
	{
		bool const flags = BIT(m_dmr4, 4);
		bool const between = m_tx_state == TX_IDLE || m_tx_left == 0;
		if (between && m_tx_start && tx_clear())
		{
			m_tx_state = TX_OPENING_FLAG;
			m_tx_shift = 0x7e;
			m_tx_left = 8;
		}
		else if (between && flags)
		{
			m_tx_state = TX_IDLE_FLAG;
			m_tx_shift = 0x7e;
			m_tx_left = 8;
		}
		else if (between)
		{
			m_tx_state = TX_IDLE;
			m_tx_check = false;
			return true;
		}
	}

	// Insert a zero after five ones
	if ((m_tx_state == TX_DATA || m_tx_state == TX_FCS) && m_tx_ones == 5)
	{
		m_tx_ones = 0;
		return false;
	}

	if (m_tx_left == 0)
	{
		u8 data;
		switch (m_tx_state)
		{
		case TX_OPENING_FLAG:
			m_tx_start = false;
			m_tx_address = BIT(m_dmr1, 2) ? 2 : 0;
			m_tx_end = m_dtcr == 0;
			m_tx_fcs = 0xffff;
			m_tx_ones = 0;
			m_tx_state = TX_DATA;
			[[fallthrough]];

		case TX_DATA:
			if (m_tx_address == 0 && m_tx_end)
			{
				// The frame check sequence is sent MSB first
				m_tx_state = TX_FCS;
				m_tx_shift = bitswap<16>(u16(~m_tx_fcs), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
				m_tx_left = 16;
			}
			else if (tx_next_byte(data))
			{
				m_tx_shift = data;
				m_tx_left = 8;
			}
			else
			{
				tx_abort();
				raise_der(0x80);
			}
			break;

		case TX_FCS:
			m_tx_state = TX_CLOSING_FLAG;
			m_tx_shift = 0x7e;
			m_tx_left = 8;
			break;

		default:
			break;
		}
	}

	bool const bit = BIT(m_tx_shift, 0);
	m_tx_shift >>= 1;
	m_tx_left--;

	// Idle flags can't collide, since no packet is being sent
	m_tx_check = m_tx_state != TX_IDLE_FLAG;

	switch (m_tx_state)
	{
	case TX_DATA:
		m_tx_fcs = update_frame_check(POLY_SDLC, m_tx_fcs, bit);
		[[fallthrough]];

	case TX_FCS:
		m_tx_ones = bit ? (m_tx_ones + 1) : 0;
		break;

	case TX_CLOSING_FLAG:
		if (m_tx_left == 0)
		{
			m_low_priority = true;
			if (m_tx_start)
			{
				// The flag also opens the next packet
				m_tx_state = TX_OPENING_FLAG;
			}
			else
			{
				m_tx_state = TX_IDLE;
				raise_dsr1(0x40);
			}
		}
		break;

	case TX_ABORT:
		if (m_tx_left == 0)
		{
			raise_dsr1(0x80);
			if (BIT(m_init, 7))
			{
				m_tx_shift = 0x7f;
				m_tx_left = 8;
			}
			else
				m_tx_state = TX_IDLE;
		}
		break;

	default:
		break;
	}

	return bit;
}


//-------------------------------------------------
//  set_tar - indirect write to transmit address
//  register
//-------------------------------------------------

void am79c30a_device::set_tar(u8 data, bool msb)
{
	LOG("%s: Writing %02XH to TAR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_tar = (m_tar & 0x00ff) | u16(data) << 8;
	else
		m_tar = (m_tar & 0xff00) | data;
}


//-------------------------------------------------
//  set_frar - indirect write to first received
//  byte address register
//-------------------------------------------------

void am79c30a_device::set_frar(unsigned n, u8 data)
{
	LOG("%s: Writing %02XH to FRAR%u\n", machine().describe_context(), data, n + 1);

	m_frar[n] = data;
}


//-------------------------------------------------
//  set_srar - indirect write to second received
//  byte address register
//-------------------------------------------------

void am79c30a_device::set_srar(unsigned n, u8 data)
{
	LOG("%s: Writing %02XH to SRAR%u\n", machine().describe_context(), data, n + 1);

	m_srar[n] = data;
}


//-------------------------------------------------
//  set_drlr - indirect write to D-channel receive
//  byte limit register
//-------------------------------------------------

void am79c30a_device::set_drlr(u8 data, bool msb)
{
	LOG("%s: Writing %02XH to DRLR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_drlr = (m_drlr & 0x00ff) | u16(data) << 8;
	else
		m_drlr = (m_drlr & 0xff00) | data;
}


//-------------------------------------------------
//  set_dtcr - indirect write to D-channel transmit
//  byte count register
//-------------------------------------------------

void am79c30a_device::set_dtcr(u8 data, bool msb)
{
	LOG("%s: Writing %02XH to DTCR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_dtcr = (m_dtcr & 0x00ff) | u16(data) << 8;
	else
		m_dtcr = (m_dtcr & 0xff00) | data;

	m_dsr1 &= 0x3f;
	m_der &= 0x7b;

	// Loading the MSB starts transmission
	if (msb && dlc_active() && (m_dtcr != 0 || BIT(m_dmr1, 2)))
		m_tx_start = true;
}


//-------------------------------------------------
//  set_rngr - indirect write to random number
//  generator register
//-------------------------------------------------

void am79c30a_device::set_rngr(u8 data, bool msb)
{
	LOG("%s: Writing %02XH to RNGR %cSB\n", machine().describe_context(), data, msb ? 'M' : 'L');

	if (msb)
		m_rngr = (m_rngr & 0x00ff) | u16(data) << 8;
	else
		m_rngr = (m_rngr & 0xff00) | data;

	// Loading the MSB stops the generator, and loading the LSB starts it
	m_rng_running = !msb;
}


//-------------------------------------------------
//  dctb_w - direct write to D-channel transmit
//  buffer register (FIFO)
//-------------------------------------------------

void am79c30a_device::dctb_w(u8 data)
{
	LOG("%s: Writing %02XH to DCTB\n", machine().describe_context(), data);

	if (dlc_active() && m_tx_count < tx_fifo_size())
	{
		m_tx_fifo[m_tx_count++] = data;
		if (m_tx_count == tx_fifo_size())
			m_dsr2 &= 0xef;
	}
}


//-------------------------------------------------
//  dcrb_r - direct read from D-channel receive
//  buffer register (FIFO)
//-------------------------------------------------

u8 am79c30a_device::dcrb_r()
{
	if (m_rx_count == 0)
		return 0;

	u16 const data = m_rx_fifo[0];
	if (!machine().side_effects_disabled())
	{
		LOG("%s: Reading %02XH from DCRB\n", machine().describe_context(), data & 0xff);

		m_rx_count--;
		std::copy_n(&m_rx_fifo[1], m_rx_count, &m_rx_fifo[0]);
		if (m_rx_count == 0)
			m_dsr2 &= 0xfd;
		if (rx_packets() < 2)
			m_dsr2 &= 0x7f;

		// Errors are given when the last byte of the packet is read
		if (data & RX_LAST)
		{
			raise_dsr2(0x01);
			raise_der(data >> 9);
		}
	}

	return data & 0xff;
}


//-------------------------------------------------
//  set_dmr1 - indirect write to D-channel mode
//  register 1
//-------------------------------------------------

void am79c30a_device::set_dmr1(u8 data)
{
	if (BIT(m_dmr1, 0) != BIT(data, 0))
		LOG("%s: D-channel transmit threshold interrupt %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(m_dmr1, 1) != BIT(data, 1))
		LOG("%s: D-channel receive threshold interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(m_dmr1, 2) != BIT(data, 2))
		LOG("%s: Transmit Address Register %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_dmr1, 3) != BIT(data, 3))
		LOG("%s: End of receive packet interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	for (int n = 0; n < 4; n++)
		if (BIT(m_dmr1, n + 4) != BIT(data, n + 4))
			LOG("%s: FRAR%d/SRAR%d %sabled\n", machine().describe_context(), n + 1, n + 1, BIT(data, n + 4) ? "en" : "dis");

	m_dmr1 = data;
}


//-------------------------------------------------
//  set_dmr2 - indirect write to D-channel mode
//  register 2
//-------------------------------------------------

void am79c30a_device::set_dmr2(u8 data)
{
	if (BIT(m_dmr2, 0) != BIT(data, 0))
		LOG("%s: Receiver abort interrupt %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(m_dmr2, 1) != BIT(data, 1))
		LOG("%s: Non-integer number of bytes receive interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(m_dmr2, 2) != BIT(data, 2))
		LOG("%s: Collision abort detected interrupt %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_dmr2, 3) != BIT(data, 3))
		LOG("%s: FCS error interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(m_dmr2, 4) != BIT(data, 4))
		LOG("%s: Overflow error interrupt %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_dmr2, 5) != BIT(data, 5))
		LOG("%s: Underflow error interrupt %sabled\n", machine().describe_context(), BIT(data, 5) ? "en" : "dis");
	if (BIT(m_dmr2, 6) != BIT(data, 6))
		LOG("%s: Overrun error interrupt %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(m_dmr2, 7) != BIT(data, 7))
		LOG("%s: Underrun error interrupt %sabled\n", machine().describe_context(), BIT(data, 7) ? "en" : "dis");

	m_dmr2 = data;
}


//-------------------------------------------------
//  set_dmr3 - indirect write to D-channel mode
//  register 3
//-------------------------------------------------

void am79c30a_device::set_dmr3(u8 data)
{
	if (BIT(m_dmr3, 0) != BIT(data, 0))
		LOG("%s: Valid address/end of address interrupt %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(m_dmr3, 1) != BIT(data, 1))
		LOG("%s: End of valid transmit packet interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(m_dmr3, 2) != BIT(data, 2))
		LOG("%s: Last byte of received packet interrupt %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_dmr3, 3) != BIT(data, 3))
		LOG("%s: Receive byte available interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(m_dmr3, 4) != BIT(data, 4))
		LOG("%s: Last byte transmitted interrupt %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_dmr3, 5) != BIT(data, 5))
		LOG("%s: Transmit buffer available interrupt %sabled\n", machine().describe_context(), BIT(data, 5) ? "en" : "dis");
	if (BIT(m_dmr3, 6) != BIT(data, 6))
		LOG("%s: Received packet lost interrupt %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(m_dmr3, 7) != BIT(data, 7))
		LOG("%s: FCS transfer to FIFO %sabled\n", machine().describe_context(), BIT(data, 7) ? "en" : "dis");

	m_dmr3 = data;
}


//-------------------------------------------------
//  set_dmr4 - indirect write to D-channel mode
//  register 4
//-------------------------------------------------

void am79c30a_device::set_dmr4(u8 data)
{
	if ((m_dmr4 & 0x03) != (data & 0x03))
	{
		if ((data & 0x03) == 0)
			LOG("%s: Receiver threshold = 1 byte\n", machine().describe_context());
		else
			LOG("%s: Receiver threshold = %d/%d bytes\n", machine().describe_context(), 1 << (data & 0x03), std::min((data & 0x03) * 8 + 8, 30));
	}
	if ((m_dmr4 & 0x0c) != (data & 0x0c))
	{
		if ((data & 0x0c) == 0)
			LOG("%s: Transmitter threshold = 1 byte\n", machine().describe_context());
		else
			LOG("%s: Transmitter threshold = %d/%d bytes\n", machine().describe_context(), 1 << ((data & 0x0c) >> 2), (data & 0x0c) + 2);
	}
	if (BIT(m_dmr4, 4) != BIT(data, 4))
		LOG("%s: Interframe fill = %s idle\n", machine().describe_context(), BIT(data, 4) ? "flag" : "mark");
	if ((m_dmr4 & 0xa0) != (data & 0xa0))
	{
		if (BIT(data, 5))
			LOG("%s: Address recognition on %s received byte only\n", machine().describe_context(), BIT(data, 7) ? "second" : "first");
		else
			LOG("%s: 2-byte address recognition\n", machine().describe_context());
	}
	if (BIT(m_dmr4, 6) != BIT(data, 6))
		LOG("%s: FRAR bit 1 compare %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");

	// Thresholds can only be changed in Idle mode
	if (dlc_active())
		data = (data & 0xf0) | (m_dmr4 & 0x0f);

	m_dmr4 = data;
}


//-------------------------------------------------
//  dsr1_r - direct read from D-channel status
//  register 1
//-------------------------------------------------

u8 am79c30a_device::dsr1_r()
{
	u8 dsr1 = m_dsr1;

	// Loopback and back-off status reflect LMR2
	if (dlc_active())
		dsr1 |= (m_lmr2 & 0x07) << 3;

	// Bits 0, 1, 6, 7 cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_dsr1 &= 0x04;

	return dsr1;
}


//-------------------------------------------------
//  dsr2_r - direct read from D-channel status
//  register 2
//-------------------------------------------------

u8 am79c30a_device::dsr2_r()
{
	u8 dsr2 = m_dsr2;

	// Bits 0, 2, 3 cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_dsr2 &= 0xf2;

	return dsr2;
}


//-------------------------------------------------
//  der_r - direct read from D-channel error
//  register
//-------------------------------------------------

u8 am79c30a_device::der_r()
{
	u8 der = m_der;

	// All bits cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_der = 0;

	return der;
}


//-------------------------------------------------
//  set_efcr - indirect write to extended FIFO
//  control register
//-------------------------------------------------

void am79c30a_device::set_efcr(u8 data)
{
	m_map_stream->update();

	if ((m_efcr & 0x78) != (data & 0x78))
	{
		if ((data & 0x78) == 0)
			LOG("%s: Analog sidetone = <inf>\n", machine().describe_context());
		else
			LOG("%s: Analog sidetone = %.1f dB\n", machine().describe_context(), (19 - ((data & 0x78) >> 3)) * 1.5);
	}
	if (BIT(m_efcr, 1) != BIT(data, 1))
		LOG("%s: Start of second received packet in FIFO interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(m_efcr, 0) != BIT(data, 0))
		LOG("%s: %s mode of FIFO operation\n", machine().describe_context(), BIT(data, 0) ? "Extended" : "Normal");
	if ((data & 0x84) != 0)
		logerror("%s: Writing %02XH to EFCR reserved bits\n", machine().describe_context(), data & 0x84);

	m_efcr = data;
}


//**************************************************************************
//  PERIPHERAL PORT (PP)
//**************************************************************************

//-------------------------------------------------
//  iom_running - whether IOM-2 frames are sent
//  and received
//-------------------------------------------------

bool am79c30a_device::iom_running() const
{
	return (port_mode() == PORT_IOM_MASTER && BIT(m_ppcr1, 2)) || (port_mode() == PORT_IOM_SLAVE && m_sclk_in);
}


//-------------------------------------------------
//  update_port - update clocks and activation
//  request
//-------------------------------------------------

void am79c30a_device::update_port()
{
	u8 const mode = port_mode();

	bool const sclk = !m_powered_down && (mode == PORT_SBP || (mode == PORT_IOM_MASTER && BIT(m_ppcr1, 2)));
	if (m_sclk_out != sclk)
	{
		m_sclk_out = sclk;
		m_sclk_callback(sclk ? 1 : 0);
	}

	bool const low = mode == PORT_IOM_SLAVE && BIT(m_ppcr1, 2);
	if (m_sbin_low != low)
	{
		m_sbin_low = low;
		m_sbin_low_callback(low ? 1 : 0);
	}

	if (!iom_running())
	{
		std::fill(std::begin(m_iom_in), std::end(m_iom_in), 0xff);
		m_iom_d_down = m_iom_d_up = 0xff;
		m_tic_state = TIC_IDLE;
		m_tic_free = 0;
	}
	update_frame_timer();
}


//-------------------------------------------------
//  port_reset - set defaults of the registers when
//  the port is disabled
//-------------------------------------------------

void am79c30a_device::port_reset()
{
	m_citdr0 = 0x0f;
	m_citdr1 = 0x3f;
	m_cirdr[0] = m_ci_last[0] = 0x0f;
	m_cirdr[1] = m_ci_last[1] = 0x3f;
	m_ppsr &= 0x0f;
	m_tic_again = false;
	mon_reset();
}


//-------------------------------------------------
//  mon_reset - monitor channel has been enabled or
//  disabled
//-------------------------------------------------

void am79c30a_device::mon_reset()
{
	m_mtdr = 0xff;
	m_mrdr = 0;
	m_mtdr_full = false;
	m_mon_tx_state = MON_TX_IDLE;
	m_mon_mr_off = 0;
	m_mon_rx_state = MON_RX_IDLE;
	m_mon_rx_full = false;
	m_mon_rx_acknowledge = false;
	m_mon_rx_gap = 0;

	m_ppsr &= 0xf0;
	if (BIT(m_ppcr1, 6))
		raise_ppsr(0x02);
}


//-------------------------------------------------
//  raise_ppsr - set bits of peripheral port status
//  register
//-------------------------------------------------

void am79c30a_device::raise_ppsr(u8 bits)
{
	m_ppsr |= bits;

	if (BIT(m_ppier, 7) && (bits & m_ppier & 0x7f) != 0)
		raise_ir(0x80);
}


//-------------------------------------------------
//  sbin_w - SBIN level without clocks
//-------------------------------------------------

void am79c30a_device::sbin_w(int state)
{
	if (m_sbin_in && !state && port_mode() == PORT_IOM_MASTER && !BIT(m_ppcr1, 2))
		raise_ppsr(0x40);
	m_sbin_in = state != 0;
}


//-------------------------------------------------
//  sclk_w - clocks from the IOM-2 master
//-------------------------------------------------

void am79c30a_device::sclk_w(int state)
{
	if (m_sclk_in != bool(state))
	{
		m_sclk_in = state != 0;
		if (started())
		{
			if (state && port_mode() == PORT_IOM_SLAVE)
				raise_ppsr(0x40);
			update_port();
		}
	}
}


//-------------------------------------------------
//  port_read, port_write - octets on SBIN or SBOUT
//-------------------------------------------------

u8 am79c30a_device::port_read(unsigned octet, bool sbin)
{
	return sbin ? m_sbin_in_callback(octet) : m_sbout_in_callback(octet);
}

void am79c30a_device::port_write(unsigned octet, u8 data, bool sbin)
{
	if (sbin)
		m_sbin_out_callback(octet, m_sbin_low ? 0x00 : data);
	else
		m_sbout_out_callback(octet, data);
}


//-------------------------------------------------
//  iom_up - whether an octet is sent on SBIN and
//  received on SBOUT
//-------------------------------------------------

bool am79c30a_device::iom_up(unsigned octet) const
{
	return port_mode() == PORT_IOM_SLAVE && (!BIT(m_ppcr3, 4) || octet < IOM_IC1 || octet == IOM_TIC);
}


//-------------------------------------------------
//  iom_receive - receive an IOM-2 frame
//-------------------------------------------------

void am79c30a_device::iom_receive(u8 (&from)[CHANNEL_BF + 1])
{
	for (unsigned i = 0; i < IOM_OCTETS; i++)
		m_iom_in[i] = port_read(i, !iom_up(i));

	from[CHANNEL_BD] = m_iom_in[0];
	from[CHANNEL_BE] = m_iom_in[1];
	from[CHANNEL_BF] = m_iom_in[IOM_IC1 + BIT(m_ppcr1, 3)];

	ci_receive(0, BIT(m_iom_in[IOM_DCI0], 2, 4));
	ci_receive(1, BIT(m_iom_in[IOM_CI1], 2, 6));

	if (BIT(m_ppcr1, 6))
	{
		u8 const handshake = m_iom_in[BIT(m_ppcr1, 5) ? IOM_CI1 : IOM_DCI0];
		mon_receive(m_iom_in[BIT(m_ppcr1, 5) ? IOM_MON1 : IOM_MON0], !BIT(handshake, 0), !BIT(handshake, 1));
	}

	// D-channel bits are exchanged with the DLC or with the LIU
	u8 const d = m_iom_in[IOM_DCI0] & 0xc0;
	if (port_mode() == PORT_IOM_SLAVE)
	{
		bool const loop_dsc = BIT(m_lmr2, 0);
		if (BIT(m_ppcr3, 3) && m_tx_check && (m_iom_in[IOM_TIC] & TIC_STOP) && !BIT(m_lmr2, 2))
		{
			raise_der(0x04);
			tx_flush();
		}
		for (int i = 7; i >= 6; i--)
		{
			bool const out = tx_bit();
			m_tx_last = out;
			m_iom_d_up = (m_iom_d_up << 1) | (out ? 1 : 0);
			if (!BIT(m_init, 6))
			{
				rx_idle_detect(loop_dsc ? out : BIT(d, i));
				rx_bit(loop_dsc ? out : BIT(d, i));
			}
		}
	}
	else
		m_iom_d_up = d | 0x3f;
}


//-------------------------------------------------
//  iom_transmit - transmit an IOM-2 frame
//-------------------------------------------------

void am79c30a_device::iom_transmit(const u8 (&to)[CHANNEL_BF + 1])
{
	bool const slave = port_mode() == PORT_IOM_SLAVE;
	u8 out[IOM_OCTETS];
	std::fill(std::begin(out), std::end(out), 0xff);

	out[0] = to[CHANNEL_BD];
	out[1] = to[CHANNEL_BE];
	out[IOM_IC1 + BIT(m_ppcr1, 3)] = to[CHANNEL_BF];

	// With TIC bus, a slave only sends C/I0 and D after accessing the bus
	bool const tic = BIT(m_ppcr3, 3);
	bool const access = !slave || !tic || m_tic_state == TIC_OWNER;
	if (access)
	{
		u8 const d = slave ? BIT(m_iom_d_up, 0, 2) : BIT(m_iom_d_down, 0, 2);
		u8 const ci0 = (!slave || !tic || BIT(m_citdr0, 7)) ? (m_citdr0 & 0x0f) : 0x0f;
		out[IOM_DCI0] = (d << 6) | (ci0 << 2) | 0x03;
	}
	out[IOM_CI1] = ((m_citdr1 & 0x3f) << 2) | 0x03;

	if (BIT(m_ppcr1, 6))
	{
		unsigned const mon = BIT(m_ppcr1, 5) ? IOM_MON1 : IOM_MON0;
		mon_transmit();
		if (m_mon_tx_state != MON_TX_IDLE && m_mon_tx_state != MON_TX_END)
		{
			out[mon] = m_mon_tx_data;
			if (m_mon_tx_state != MON_TX_NEW)
				out[mon + 1] &= ~0x01;
		}
		if ((m_mon_rx_state == MON_RX_BYTE || m_mon_rx_state == MON_RX_GAP) && !BIT(m_ppcr1, 7))
		{
			if (m_mon_rx_gap != 0)
				m_mon_rx_gap--;
			else
				out[mon + 1] &= ~0x02;
		}
	}

	if (tic && !slave && (m_stop || tx_busy()))
		out[IOM_TIC] |= TIC_STOP;
	else if (tic && !slave)
		out[IOM_TIC] &= ~TIC_STOP;

	for (unsigned i = 0; i < IOM_TIC; i++)
		port_write(i, out[i], iom_up(i));

	if (tic && slave)
		tic_tick();
	else
		port_write(IOM_TIC, out[IOM_TIC], iom_up(IOM_TIC));
}


//-------------------------------------------------
//  tic_tick - arbitration of the TIC bus, in the
//  last octet of each frame
//-------------------------------------------------

void am79c30a_device::tic_tick()
{
	u8 const address = (m_ppcr3 & 0x07) << 2;
	auto const access =
			[this, address] (bool bac)
			{
				u8 const data = 0xc3 | (bac ? 0 : TIC_BAC) | address;
				port_write(IOM_TIC, data, true);
				return ((port_read(IOM_TIC, true) & data) & 0x1c) == address;
			};
	bool const request = BIT(m_citdr0, 7) || tx_busy();

	// BAC must be inactive before access, and in two frames if the bus has been accessed before
	bool const bac = !(port_read(IOM_TIC, true) & TIC_BAC);
	if (m_tic_state == TIC_IDLE)
		m_tic_free = bac ? 0 : std::min(m_tic_free + 1, 2);

	switch (m_tic_state)
	{
	case TIC_IDLE:
		if (request && m_tic_free >= (m_tic_again ? 2 : 1))
		{
			if (access(false))
				m_tic_state = TIC_CLAIM;
		}
		else
			port_write(IOM_TIC, 0xff, true);
		break;

	case TIC_CLAIM:
	case TIC_OWNER:
		if (m_tic_state == TIC_OWNER && !request)
		{
			m_tic_state = TIC_IDLE;
			m_tic_free = 0;
			m_tic_again = true;
			port_write(IOM_TIC, 0xff, true);
		}
		else if (access(true))
			m_tic_state = TIC_OWNER;
		else if (m_tic_state == TIC_CLAIM)
		{
			m_tic_state = TIC_IDLE;
			m_tic_free = 0;
			port_write(IOM_TIC, 0xff, true);
		}
		break;
	}
}


//-------------------------------------------------
//  ci_receive - receive a C/I channel
//-------------------------------------------------

void am79c30a_device::ci_receive(unsigned n, u8 data)
{
	// Data must be valid for two frames
	if (m_ci_last[n] == data && m_cirdr[n] != data)
	{
		m_cirdr[n] = data;
		raise_ppsr(0x10 << n);
	}
	m_ci_last[n] = data;
}


//-------------------------------------------------
//  mon_receive - receive a monitor channel and its
//  handshake bits
//-------------------------------------------------

void am79c30a_device::mon_receive(u8 data, bool mx, bool mr)
{
	// Receiver
	if (BIT(m_ppcr1, 7) && (m_mon_rx_state == MON_RX_BYTE || m_mon_rx_state == MON_RX_GAP))
	{
		m_mon_rx_state = MON_RX_ABORT;
		m_mon_rx_frames = 0;
		m_mon_rx_full = false;
		m_mon_rx_acknowledge = false;
	}

	switch (m_mon_rx_state)
	{
	case MON_RX_IDLE:
		if (mx && !BIT(m_ppsr, 0) && !BIT(m_ppcr1, 7))
		{
			m_mon_rx_state = MON_RX_BYTE;
			m_mon_rx_first = true;
			m_mon_rx_gap = 0;
			mon_load(data);
		}
		break;

	case MON_RX_BYTE:
		if (!mx)
		{
			m_mon_rx_state = MON_RX_GAP;
			m_mon_rx_next = data;
		}
		break;

	case MON_RX_GAP:
		if (mx)
		{
			m_mon_rx_state = MON_RX_BYTE;
			m_mon_rx_first = false;
			if (BIT(m_ppsr, 0))
				m_mon_rx_full = true;
			else
				mon_load(m_mon_rx_next);
		}
		else
		{
			m_mon_rx_state = MON_RX_IDLE;
			m_mon_rx_acknowledge = false;
			raise_ppsr(0x04);
		}
		break;

	case MON_RX_ABORT:
		m_mon_rx_frames = mx ? 0 : (m_mon_rx_frames + 1);
		if (m_mon_rx_frames == 2)
			m_mon_rx_state = MON_RX_IDLE;
		break;
	}

	// Transmitter
	m_mon_mr_off = mr ? 0 : std::min(m_mon_mr_off + 1, 2);
	switch (m_mon_tx_state)
	{
	case MON_TX_IDLE:
		break;

	case MON_TX_FIRST:
		if (mr && !mon_next())
			m_mon_tx_state = MON_TX_READY;
		break;

	case MON_TX_NEW:
		m_mon_tx_state = MON_TX_BYTE;
		break;

	case MON_TX_BYTE:
	case MON_TX_READY:
		if (m_mon_mr_off == 2)
		{
			// Abort request
			m_mon_tx_state = MON_TX_END;
			m_mon_tx_frames = 0;
			m_mtdr_full = false;
			raise_ppsr(0x0a);
		}
		else if ((m_mon_tx_state == MON_TX_READY || m_mon_mr_off == 1) && !mon_next())
			m_mon_tx_state = MON_TX_READY;
		break;

	case MON_TX_END:
		if (++m_mon_tx_frames == 2)
		{
			m_mon_tx_state = MON_TX_IDLE;
			m_ppcr1 &= ~0x10;
		}
		break;
	}
}


//-------------------------------------------------
//  mon_load - load monitor receive data register
//-------------------------------------------------

void am79c30a_device::mon_load(u8 data)
{
	m_mrdr = data;
	m_mon_rx_acknowledge = !m_mon_rx_first;
	raise_ppsr(0x01);
}


//-------------------------------------------------
//  mon_next - present the next byte, or end the
//  message
//-------------------------------------------------

bool am79c30a_device::mon_next()
{
	if (m_mtdr_full)
	{
		m_mon_tx_state = MON_TX_NEW;
		m_mon_tx_data = m_mtdr;
		m_mtdr_full = false;
		raise_ppsr(0x02);
		return true;
	}
	else if (BIT(m_ppcr1, 4))
	{
		m_mon_tx_state = MON_TX_END;
		m_mon_tx_frames = 0;
		return true;
	}
	return false;
}


//-------------------------------------------------
//  mon_transmit - start a message, or complete its
//  end
//-------------------------------------------------

void am79c30a_device::mon_transmit()
{
	if (m_mon_tx_state != MON_TX_IDLE)
		return;

	if (m_mtdr_full)
	{
		// The channel is idle after two frames without MR
		if (m_mon_mr_off == 2)
		{
			m_mon_tx_state = MON_TX_FIRST;
			m_mon_tx_data = m_mtdr;
			m_mtdr_full = false;
			raise_ppsr(0x02);
		}
	}
	else
		m_ppcr1 &= ~0x10;
}


//-------------------------------------------------
//  set_ppcr1 - indirect write to peripheral port
//  control register 1
//-------------------------------------------------

void am79c30a_device::set_ppcr1(u8 data)
{
	if (BIT(m_ppcr1, 7) != BIT(data, 7))
		LOG("%s: Monitor channel abort request %s\n", machine().describe_context(), BIT(data, 7) ? "on" : "off");
	if ((m_ppcr1 & 0x60) != (data & 0x60))
		LOG("%s: Monitor channel %d %sabled\n", machine().describe_context(), (data & 0x20) >> 5, BIT(data, 6) ? "en" : "dis");
	if (BIT(m_ppcr1, 4) != BIT(data, 4))
		LOG("%s: Monitor end-of-message request %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_ppcr1, 2) != BIT(data, 2))
		LOG("%s: IOM-2 activation/deactivation bit %sset\n", machine().describe_context(), BIT(data, 2) ? "" : "re");
	if ((m_ppcr1 & 0x03) != (data & 0x03))
	{
		if ((data & 0x03) == 0x00)
			LOG("%s: Peripheral port disabled\n", machine().describe_context());
		else if ((data & 0x03) == 0x01)
			LOG("%s: Serial Bus Port mode enabled\n", machine().describe_context());
		else
			LOG("%s: IOM-2 %s mode enabled\n", machine().describe_context(), BIT(data, 0) ? "master" : "slave");
	}

	u8 const old = std::exchange(m_ppcr1, data);
	if ((old & 0x03) != (data & 0x03))
	{
		if (old & 0x03)
			port_reset();
		m_pp_enabled = (data & 0x03) != PORT_DISABLED;
	}
	if ((old & 0x60) != (data & 0x60))
		mon_reset();
	update_port();
}


//-------------------------------------------------
//  get_ppsr - indirect read from peripheral port
//  status register
//-------------------------------------------------

u8 am79c30a_device::get_ppsr()
{
	u8 ppsr = m_ppsr;

	// Bits 6, 3 and 2 are cleared when read by microprocessor
	if (!machine().side_effects_disabled())
		m_ppsr &= 0xb3;

	return ppsr;
}


//-------------------------------------------------
//  set_ppier - indirect write to peripheral port
//  interrupt enable register
//-------------------------------------------------

void am79c30a_device::set_ppier(u8 data)
{
	if (BIT(m_ppier, 0) != BIT(data, 0))
		LOG("%s: Monitor receive data available interrupt %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");
	if (BIT(m_ppier, 1) != BIT(data, 1))
		LOG("%s: Monitor transmit buffer available interrupt %sabled\n", machine().describe_context(), BIT(data, 1) ? "en" : "dis");
	if (BIT(m_ppier, 2) != BIT(data, 2))
		LOG("%s: Monitor EOM received interrupt %sabled\n", machine().describe_context(), BIT(data, 2) ? "en" : "dis");
	if (BIT(m_ppier, 3) != BIT(data, 3))
		LOG("%s: Monitor abort received interrupt %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if (BIT(m_ppier, 4) != BIT(data, 4))
		LOG("%s: C/I channel 0 data change interrupt %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_ppier, 5) != BIT(data, 5))
		LOG("%s: C/I channel 1 data change interrupt %sabled\n", machine().describe_context(), BIT(data, 5) ? "en" : "dis");
	if (BIT(m_ppier, 6) != BIT(data, 6))
		LOG("%s: IOM-2 timing request interrupt %sabled\n", machine().describe_context(), BIT(data, 6) ? "en" : "dis");
	if (BIT(m_ppier, 7) != BIT(data, 7))
		LOG("%s: Peripheral port/multiframing interrupt %sabled\n", machine().describe_context(), BIT(data, 7) ? "en" : "dis");

	u8 const old = std::exchange(m_ppier, data);

	// Interrupts may be disabled while they are handled
	if (BIT(data, 7))
	{
		u8 const pp = m_ppsr & data & 0x7f;
		if (!BIT(old, 7) ? (pp != 0 || (BIT(m_mfsb, 5, 3) & BIT(m_mf, 1, 3)) != 0) : (pp & ~old) != 0)
			raise_ir(0x80);
	}
}


//-------------------------------------------------
//  set_mtdr - indirect write to monitor transmit
//  data register
//-------------------------------------------------

void am79c30a_device::set_mtdr(u8 data)
{
	// The register can only be loaded while the monitor channel is enabled
	if (BIT(m_ppcr1, 6))
	{
		m_ppsr &= 0xfd;
		m_mtdr = data;
		m_mtdr_full = true;
	}
}


//-------------------------------------------------
//  get_mrdr - indirect read from monitor receive
//  data register
//-------------------------------------------------

u8 am79c30a_device::get_mrdr()
{
	// Clear Monitor Channel Receive Buffer Available bit
	u8 const data = m_mrdr;
	if (!machine().side_effects_disabled() && BIT(m_ppsr, 0))
	{
		m_ppsr &= 0xfe;

		// MR is inactive for one frame to acknowledge any byte except the first
		if (m_mon_rx_acknowledge)
			m_mon_rx_gap = 1;
		m_mon_rx_acknowledge = false;
		if (m_mon_rx_full)
		{
			m_mon_rx_full = false;
			mon_load(m_mon_rx_next);
		}
	}

	return data;
}


//-------------------------------------------------
//  get_cirdr - indirect read from C/I receive data
//  register 0 or 1
//-------------------------------------------------

u8 am79c30a_device::get_cirdr(unsigned n)
{
	// Clear Change in C/I Channel Status bit
	if (!machine().side_effects_disabled())
		m_ppsr &= ~(0x10 << n);

	return m_cirdr[n];
}


//-------------------------------------------------
//  set_citdr0 - indirect write to C/I transmit
//  data register 0
//-------------------------------------------------

void am79c30a_device::set_citdr0(u8 data)
{
	LOG("%s: C/I Transmit Data Register 0 = %02XH\n", machine().describe_context(), data);

	m_citdr0 = data;
}


//-------------------------------------------------
//  set_citdr1 - indirect write to C/I transmit
//  data register 1
//-------------------------------------------------

void am79c30a_device::set_citdr1(u8 data)
{
	LOG("%s: C/I Transmit Data Register 1 = %02XH\n", machine().describe_context(), data);

	m_citdr1 = data;
}


//-------------------------------------------------
//  set_ppcr2 - indirect write to peripheral port
//  control register 2
//-------------------------------------------------

void am79c30a_device::set_ppcr2(u8 data)
{
	if (BIT(m_ppcr2, 0) != BIT(data, 0))
		LOG("%s: SCLK inversion %sabled\n", machine().describe_context(), BIT(data, 0) ? "en" : "dis");

	// Hardware revision code is read-only
	m_ppcr2 = (data & 0x1f) | (m_ppcr2 & 0xe0);
}


//-------------------------------------------------
//  set_ppcr3 - indirect write to peripheral port
//  control register 3
//-------------------------------------------------

void am79c30a_device::set_ppcr3(u8 data)
{
	if (BIT(m_ppcr3, 4) != BIT(data, 4))
		LOG("%s: IOM-2 slave mode bus reversal %sabled\n", machine().describe_context(), BIT(data, 4) ? "en" : "dis");
	if (BIT(m_ppcr3, 3) != BIT(data, 3))
		LOG("%s: TIC bus %sabled\n", machine().describe_context(), BIT(data, 3) ? "en" : "dis");
	if ((m_ppcr3 & 0x07) != (data & 0x07))
		LOG("%s: TIC bus address = %d\n", machine().describe_context(), data & 0x07);

	m_ppcr3 = data;
	if (!BIT(data, 3))
		m_tic_state = TIC_IDLE;
}


//**************************************************************************
//  MICROPROCESSOR INTERFACE (MPI)
//**************************************************************************

//-------------------------------------------------
//  cr_w - write to command register
//-------------------------------------------------

void am79c30a_device::cr_w(u8 data)
{
	m_cr = data;
	m_byte_seq = 0;

	// INIT2 must be written twice in a row
	m_init2_seq = (data == 0x20 && m_init2_seq == 1) ? 2 : 0;
}


//-------------------------------------------------
//  dr_r - read from data register
//-------------------------------------------------

u8 am79c30a_device::dr_r()
{
	u8 data = 0;

	if (!machine().side_effects_disabled())
		m_init2_seq = 0;

	switch (m_cr)
	{
	case 0x20:
		data = m_init2;
		break;

	case 0x21:
		data = m_init;
		break;

	case 0x41: case 0x42: case 0x43:
		data = m_mcr[m_cr - 0x41];
		break;

	case 0x44:
		data = m_mcr4;
		break;

	case 0x45:
		data = (m_byte_seq & 0x03) == 0x03 ? m_mcr4 : m_mcr[m_byte_seq & 0x03];
		break;

	case 0x61:
		data = (m_x_coeff[(m_byte_seq & 0x0e) >> 1] >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x62:
		data = (m_r_coeff[(m_byte_seq & 0x0e) >> 1] >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x63:
		data = (m_gx_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x64:
		data = (m_gr_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x65:
		data = (m_ger_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x66:
		data = (m_stgr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x67:
		data = m_ftgr[m_byte_seq & 1];
		break;

	case 0x68:
		data = m_atgr[m_byte_seq & 1];
		break;

	case 0x69:
		data = m_mmr1;
		break;

	case 0x6a:
		data = m_mmr2;
		break;

	case 0x6b:
		switch (m_byte_seq % 46)
		{
		case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
		case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15:
			data = (m_x_coeff[(m_byte_seq % 46) >> 1] >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 16: case 17: case 18: case 19: case 20: case 21: case 22: case 23:
		case 24: case 25: case 26: case 27: case 28: case 29: case 30: case 31:
			data = (m_r_coeff[((m_byte_seq % 46) - 16) >> 1] >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 32: case 33:
			data = (m_gx_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 34: case 35:
			data = (m_gr_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 36: case 37:
			data = (m_ger_coeff >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 38: case 39:
			data = (m_stgr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 40: case 41:
			data = m_ftgr[m_byte_seq & 1];
			break;

		case 42: case 43:
			data = m_atgr[m_byte_seq & 1];
			break;

		case 44:
			data = m_mmr1;
			break;

		case 45:
			data = m_mmr2;
			break;
		}
		break;

	case 0x6c:
		data = m_mmr3;
		break;

	case 0x6d:
		data = m_stra;
		break;

	case 0x6e:
		data = m_strf;
		break;

	case 0x70:
		if (!machine().side_effects_disabled())
			m_map_stream->update();
		data = m_peakx;
		if (!machine().side_effects_disabled())
			m_peakx = 0;
		break;

	case 0x71:
		if (!machine().side_effects_disabled())
			m_map_stream->update();
		data = m_peakr;
		if (!machine().side_effects_disabled())
			m_peakr = 0;
		break;

	case 0x72:
	{
		u8 &peak = BIT(m_byte_seq, 0) ? m_peakr : m_peakx;
		if (!machine().side_effects_disabled())
			m_map_stream->update();
		data = peak;
		if (!machine().side_effects_disabled())
			peak = 0;
		break;
	}

	case 0x81:
		data = m_frar[m_byte_seq % 3];
		break;

	case 0x82:
		data = m_srar[m_byte_seq % 3];
		break;

	case 0x83:
		data = (m_tar >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x84:
		data = (m_drlr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x85:
		data = (m_dtcr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x86:
		data = m_dmr1;
		break;

	case 0x87:
		data = m_dmr2;
		break;

	case 0x88:
		switch (m_byte_seq % 14)
		{
		case 0: case 1: case 2:
			data = m_frar[m_byte_seq % 14];
			break;

		case 3: case 4: case 5:
			data = m_srar[(m_byte_seq % 14) - 3];
			break;

		case 6: case 7:
			data = (m_tar >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 8: case 9:
			data = (m_drlr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 10: case 11:
			data = (m_dtcr >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
			break;

		case 12:
			data = m_dmr1;
			break;

		case 13:
			data = m_dmr2;
			break;
		}
		break;

	case 0x89:
		data = ((m_rx_queued != 0 ? m_rx_drcr[0] : 0) >> (BIT(m_byte_seq, 0) ? 8 : 0)) & 0xff;
		if (BIT(m_byte_seq, 0) && !machine().side_effects_disabled())
			drcr_next();
		break;

	case 0x8a: case 0x8b:
		// Reading stops the generator
		if (m_rng_running && !machine().side_effects_disabled())
		{
			m_rngr = machine().rand() & 0xffff;
			m_rng_running = false;
		}
		data = (m_rngr >> (BIT(m_cr, 0) ? 8 : 0)) & 0xff;
		break;

	case 0x8c:
		data = m_frar[3];
		break;

	case 0x8d:
		data = m_srar[3];
		break;

	case 0x8e:
		data = m_dmr3;
		break;

	case 0x8f:
		data = m_dmr4;
		break;

	case 0x90:
		switch (m_byte_seq & 0x03)
		{
		case 0:
			data = m_frar[3];
			break;

		case 1:
			data = m_srar[3];
			break;

		case 2:
			data = m_dmr3;
			break;

		case 3:
			data = m_dmr4;
			break;
		}
		break;

	case 0x91:
		data = m_rx_queued != 0 ? m_rx_asr[0] : 0;
		break;

	case 0x92:
		data = m_efcr;
		break;

	case 0xa1:
		data = get_lsr();
		break;

	case 0xa2:
		data = m_lpr;
		break;

	case 0xa3:
		data = m_lmr1;
		break;

	case 0xa4:
		data = m_lmr2;
		break;

	case 0xa5:
		switch (m_byte_seq % 3)
		{
		case 0:
			data = m_lpr;
			break;

		case 1:
			data = m_lmr1;
			break;

		case 2:
			data = m_lmr2;
			break;
		}
		break;

	case 0xa6:
		data = m_mf;
		break;

	case 0xa7:
		data = get_mfsb();
		break;

	case 0xc0:
		data = m_ppcr1;
		break;

	case 0xc1:
		data = get_ppsr();
		break;

	case 0xc2:
		data = m_ppier;
		break;

	case 0xc3:
		data = get_mrdr();
		break;

	case 0xc4:
		data = get_cirdr(0);
		break;

	case 0xc5:
		data = get_cirdr(1);
		break;

	case 0xc8:
		data = m_ppcr2;
		break;

	case 0xc9:
		data = m_ppcr3;
		break;

	default:
		if (!machine().side_effects_disabled())
			logerror("%s: Indirect read from unimplemented/write-only register %02XH\n", machine().describe_context(), m_cr);
		break;
	}

	if (!machine().side_effects_disabled())
		m_byte_seq++;
	return data;
}


//-------------------------------------------------
//  dr_w - write to data register
//-------------------------------------------------

void am79c30a_device::dr_w(u8 data)
{
	switch (m_cr)
	{
	case 0x20:
		if (m_init2_seq == 2)
		{
			set_init2(data);
			m_init2_seq = 0;
		}
		else
			m_init2_seq = 1;
		break;

	case 0x21:
		set_init(data);
		break;

	case 0x41: case 0x42: case 0x43:
		set_mcr(m_cr - 0x41, data);
		break;

	case 0x44:
		set_mcr4(data);
		break;

	case 0x45:
		if ((m_byte_seq & 0x03) == 0x03)
			set_mcr4(data);
		else
			set_mcr(m_byte_seq & 0x03, data);
		break;

	case 0x61:
		set_x_coeff((m_byte_seq & 0x0e) >> 1, data, BIT(m_byte_seq, 0));
		break;

	case 0x62:
		set_r_coeff((m_byte_seq & 0x0e) >> 1, data, BIT(m_byte_seq, 0));
		break;

	case 0x63:
		set_gx_coeff(data, BIT(m_byte_seq, 0));
		break;

	case 0x64:
		set_gr_coeff(data, BIT(m_byte_seq, 0));
		break;

	case 0x65:
		set_ger_coeff(data, BIT(m_byte_seq, 0));
		break;

	case 0x66:
		set_stgr(data, BIT(m_byte_seq, 0));
		break;

	case 0x67:
		set_ftgr(m_byte_seq & 1, data);
		break;

	case 0x68:
		set_atgr(m_byte_seq & 1, data);
		break;

	case 0x69:
		set_mmr1(data);
		break;

	case 0x6a:
		set_mmr2(data);
		break;

	case 0x6b:
		switch (m_byte_seq % 46)
		{
		case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
		case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15:
			set_x_coeff((m_byte_seq % 46) >> 1, data, BIT(m_byte_seq, 0));
			break;

		case 16: case 17: case 18: case 19: case 20: case 21: case 22: case 23:
		case 24: case 25: case 26: case 27: case 28: case 29: case 30: case 31:
			set_r_coeff(((m_byte_seq % 46) - 16) >> 1, data, BIT(m_byte_seq, 0));
			break;

		case 32: case 33:
			set_gx_coeff(data, BIT(m_byte_seq, 0));
			break;

		case 34: case 35:
			set_gr_coeff(data, BIT(m_byte_seq, 0));
			break;

		case 36: case 37:
			set_ger_coeff(data, BIT(m_byte_seq, 0));
			break;

		case 38: case 39:
			set_stgr(data, BIT(m_byte_seq, 0));
			break;

		case 40: case 41:
			set_ftgr(m_byte_seq & 1, data);
			break;

		case 42: case 43:
			set_atgr(m_byte_seq & 1, data);
			break;

		case 44:
			set_mmr1(data);
			break;

		case 45:
			set_mmr2(data);
			break;
		}
		break;

	case 0x6c:
		set_mmr3(data);
		break;

	case 0x6d:
		set_stra(data);
		break;

	case 0x6e:
		set_strf(data);
		break;

	case 0x81:
		set_frar(m_byte_seq % 3, data);
		break;

	case 0x82:
		set_srar(m_byte_seq % 3, data);
		break;

	case 0x83:
		set_tar(data, BIT(m_byte_seq, 0));
		break;

	case 0x84:
		set_drlr(data, BIT(m_byte_seq, 0));
		break;

	case 0x85:
		set_dtcr(data, BIT(m_byte_seq, 0));
		break;

	case 0x86:
		set_dmr1(data);
		break;

	case 0x87:
		set_dmr2(data);
		break;

	case 0x88:
		switch (m_byte_seq % 14)
		{
		case 0: case 1: case 2:
			set_frar(m_byte_seq % 14, data);
			break;

		case 3: case 4: case 5:
			set_srar((m_byte_seq % 14) - 3, data);
			break;

		case 6: case 7:
			set_tar(data, BIT(m_byte_seq, 0));
			break;

		case 8: case 9:
			set_drlr(data, BIT(m_byte_seq, 0));
			break;

		case 10: case 11:
			set_dtcr(data, BIT(m_byte_seq, 0));
			break;

		case 12:
			set_dmr1(data);
			break;

		case 13:
			set_dmr2(data);
			break;
		}
		break;

	case 0x8a: case 0x8b:
		set_rngr(data, BIT(m_cr, 0));
		break;

	case 0x8c:
		set_frar(3, data);
		break;

	case 0x8d:
		set_srar(3, data);
		break;

	case 0x8e:
		set_dmr3(data);
		break;

	case 0x8f:
		set_dmr4(data);
		break;

	case 0x90:
		switch (m_byte_seq & 0x03)
		{
		case 0:
			set_frar(3, data);
			break;

		case 1:
			set_srar(3, data);
			break;

		case 2:
			set_dmr3(data);
			break;

		case 3:
			set_dmr4(data);
			break;
		}
		break;

	case 0x92:
		set_efcr(data);
		break;

	case 0xa2:
		set_lpr(data);
		break;

	case 0xa3:
		set_lmr1(data);
		break;

	case 0xa4:
		set_lmr2(data);
		break;

	case 0xa5:
		switch (m_byte_seq % 3)
		{
		case 0:
			set_lpr(data);
			break;

		case 1:
			set_lmr1(data);
			break;

		case 2:
			set_lmr2(data);
			break;
		}
		break;

	case 0xa6:
		set_mf(data);
		break;

	case 0xa8:
		set_mfqb(data);
		break;

	case 0xc0:
		set_ppcr1(data);
		break;

	case 0xc2:
		set_ppier(data);
		break;

	case 0xc3:
		set_mtdr(data);
		break;

	case 0xc4:
		set_citdr0(data);
		break;

	case 0xc5:
		set_citdr1(data);
		break;

	case 0xc8:
		set_ppcr2(data);
		break;

	case 0xc9:
		set_ppcr3(data);
		break;

	default:
		if (!machine().side_effects_disabled())
			logerror("%s: Indirect write of %02XH to unimplemented/read-only register %02XH\n", machine().describe_context(), data, m_cr);
		break;
	}

	if (!machine().side_effects_disabled())
		m_byte_seq++;
}


//-------------------------------------------------
//  bbrb_r - direct read from Bb-channel receive
//  buffer
//-------------------------------------------------

u8 am79c30a_device::bbrb_r()
{
	return BIT(m_mcr4, 4) ? bitswap<8>(m_mpi_rx[0], 0, 1, 2, 3, 4, 5, 6, 7) : m_mpi_rx[0];
}


//-------------------------------------------------
//  bbtb_w - direct write to Bb-channel transmit
//  buffer
//-------------------------------------------------

void am79c30a_device::bbtb_w(u8 data)
{
	m_mpi_tx[0] = BIT(m_mcr4, 4) ? bitswap<8>(data, 0, 1, 2, 3, 4, 5, 6, 7) : data;
}


//-------------------------------------------------
//  bcrb_r - direct read from Bc-channel receive
//  buffer
//-------------------------------------------------

u8 am79c30a_device::bcrb_r()
{
	return BIT(m_mcr4, 5) ? bitswap<8>(m_mpi_rx[1], 0, 1, 2, 3, 4, 5, 6, 7) : m_mpi_rx[1];
}


//-------------------------------------------------
//  bctb_w - direct write to Bc-channel transmit
//  buffer
//-------------------------------------------------

void am79c30a_device::bctb_w(u8 data)
{
	m_mpi_tx[1] = BIT(m_mcr4, 5) ? bitswap<8>(data, 0, 1, 2, 3, 4, 5, 6, 7) : data;
}


//-------------------------------------------------
//  read - microprocessor direct read
//-------------------------------------------------

u8 am79c30a_device::read(offs_t offset)
{
	switch (offset & 7)
	{
	case 0:
		return ir_r();

	case 1:
		return dr_r();

	case 2:
		return dsr1_r();

	case 3:
		return der_r();

	case 4:
		return dcrb_r();

	case 5:
		return bbrb_r();

	case 6:
		return bcrb_r();

	case 7:
		return dsr2_r();

	default: // can't happen despite what compilers believe
		return 0;
	}
}


//-------------------------------------------------
//  write - microprocessor direct write
//-------------------------------------------------

void am79c30a_device::write(offs_t offset, u8 data)
{
	// A write strobe ends Power-down mode without transferring data
	if (m_powered_down)
	{
		wake_up();
		return;
	}

	switch (offset & 7)
	{
	case 0:
		cr_w(data);
		break;

	case 1:
		dr_w(data);
		break;

	case 4:
		dctb_w(data);
		break;

	case 5:
		bbtb_w(data);
		break;

	case 6:
		bctb_w(data);
		break;

	default:
		logerror("%s: Writing %02XH to unknown/reserved address %d\n", machine().describe_context(), data, offset & 7);
		break;
	}
}
