// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 *  NETDEV_ATARI_CREDITLATCH: the "Q" latch of the coin circuit on the
 *  Crash 'n Score board (PCB schematic sheet 2, zones C6 to D6; service
 *  manual 3.4.6).
 *
 *  Q-bar is the collector of Q8, pulled up by R75 100 and R78 330; the
 *  inverter E10 turns it into Q. A coin pulse forward-biases D25 or D26
 *  and pulls Q-bar low at once. Q8 pulls it low while it conducts: it
 *  gets its base current from pin 3 of B5 through R77 100, and C49 at
 *  its base turns it on and off in about two microseconds. Q7, at the
 *  antenna wire, takes the base current when the cabinet is energized:
 *  Q8 is off and Q-bar high after power-up.
 *
 *  B5 = NAND(END GAME, 1 OR 2 CREDIT-bar): pin 3 goes low when a game
 *  ends without credits. P10, the game timer counter, is set to nine by
 *  Q-bar, so END GAME stays active without credits and holds the latch
 *  off.
 *
 *  The analog parts are not simulated. Q is Q-bar: low while COIN1n or
 *  COIN2n is low and while HOLD has been high for T_SW.
 */

#include "nl_atari_creditlatch.h"

#include "netlist/nl_base.h"
#include "netlist/nl_factory.h"
#include "netlist/nl_setup.h"

namespace netlist::devices {
namespace {

	NETLIB_OBJECT(creditlatch)
	{
		NETLIB_CONSTRUCTOR(creditlatch)
		, m_COIN1n(*this, "COIN1n", NETLIB_DELEGATE(coin))
		, m_COIN2n(*this, "COIN2n", NETLIB_DELEGATE(coin))
		, m_HOLD(*this, "HOLD", NETLIB_DELEGATE(hold))
		, m_Q(*this, "Q")
		, m_T(*this, "T")
		, m_T_I(*this, "T_I", NETLIB_DELEGATE(tick))
		, m_T_SW(*this, "T_SW", nlconst::magic(2.5e-6))
		, m_q8(*this, "m_q8", false)
		, m_power_pins(*this)
		{
			connect("T", "T_I");
		}

	private:
		NETLIB_UPDATE_PARAMI()
		{
			if (m_T_SW() <= nlconst::zero()
				|| netlist_time::from_double(m_T_SW()) == netlist_time::zero())
				plib::terminate("NETDEV_ATARI_CREDITLATCH: T_SW must be positive\n");
		}

		NETLIB_RESETI()
		{
			update_param();
			// Q7 has kept Q8 off: Q-bar is high
			m_q8 = false;
			m_Q.initial(1);
		}

		NETLIB_HANDLERI(coin)
		{
			m_Q.push((!m_COIN1n() || !m_COIN2n() || m_q8()) ? 0 : 1, netlist_time::zero());
		}

		// C49 at the base of Q8: Q8 follows HOLD with a delay
		NETLIB_HANDLERI(hold)
		{
			if (m_HOLD() != m_q8())
				arm(exec().time() + netlist_time::from_double(m_T_SW()));
		}

		// The end of the delay, and once at the startup sweep of the netlist
		// at time zero, which runs every handler. HOLD is low at the sweep:
		// all gates start at zero, so nothing happens there.
		NETLIB_HANDLERI(tick)
		{
			if (m_HOLD() == m_q8())
				return;
			m_q8 = m_HOLD();
			if (m_COIN1n() && m_COIN2n())
				m_Q.push(m_q8() ? 0 : 1, netlist_time::zero());
		}

		// schedules the tick which turns Q8, replacing any still queued
		void arm(netlist_time_ext at) noexcept
		{
			gsl_Expects(at > exec().time());
			const auto dt(static_cast<netlist_time::internal_type>((at - exec().time()).as_raw()));
			const netlist_sig_t cur(m_T_I());
			if (m_T.net().is_queued())
				m_T.push(cur, netlist_time::zero());
			m_T.push(cur ^ 1, netlist_time::from_raw(dt));
		}

		logic_input_t m_COIN1n;
		logic_input_t m_COIN2n;
		logic_input_t m_HOLD;
		logic_output_t m_Q;
		logic_output_t m_T;
		logic_input_t m_T_I;

		param_fp_t m_T_SW;

		// Q8 conducts
		state_var<bool> m_q8;

		nld_power_pins m_power_pins;
	};

} // anonymous namespace
} // namespace netlist::devices

namespace atari_ttl {

void register_creditlatch(netlist::nlparse_t &setup)
{
	const pstring name(CREDIT_LATCH);
	if (!setup.factory().exists(name))
		setup.factory().add<netlist::devices::NETLIB_NAME(creditlatch)>(
			name, netlist::factory::properties("", PSOURCELOC()));
}

} // namespace atari_ttl
