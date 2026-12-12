// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 *  nl_atari_creditstore.cpp
 *
 *  NETDEV_ATARI_CREDITSTORE: the credit store of a station on the coin
 *  board of the Atari Indy 4 (coin board schematic; service manual 2.4.1).
 *
 *  The store is the 0.1 uF capacitor at the + input of an LM339 comparator.
 *  Charged, it holds the + input above the reference at the - input and
 *  the open collector output is high: no credit. A coin closes the coin
 *  switch and discharges the capacitor through a resistor; below the
 *  reference the output transistor turns on, the output goes low and
 *  positive feedback keeps the capacitor discharged: the station has
 *  credit until the end of the game. The switch has to stay closed for 6
 *  to 12 ms for that, 10 ms typical. At the end of the game END GAME-bar
 *  pulls the reference low, the output turns off and a diode recharges the
 *  capacitor. A power or static interrupt pulls the reference low as well,
 *  so the store comes up without credit.
 *
 *  The analog parts are not simulated. Q is the output: low with credit.
 *  COIN is low while the switch is closed and ENDGAMEn is the pull-down of
 *  the reference: Q goes low once the switch has been closed for T_COIN
 *  with END GAME-bar high, and high when END GAME-bar goes low.
 */

#include "nl_atari_creditstore.h"

#include "netlist/nl_base.h"
#include "netlist/nl_factory.h"
#include "netlist/nl_setup.h"

namespace netlist::devices {
namespace {

	NETLIB_OBJECT(creditstore)
	{
		NETLIB_CONSTRUCTOR(creditstore)
		, m_COIN(*this, "COIN", NETLIB_DELEGATE(coin))
		, m_ENDGAMEn(*this, "ENDGAMEn", NETLIB_DELEGATE(endgame))
		, m_Q(*this, "Q")
		, m_T(*this, "T")
		, m_T_I(*this, "T_I", NETLIB_DELEGATE(due))
		, m_T_COIN(*this, "T_COIN", nlconst::magic(10e-3))
		, m_due(*this, "m_due", netlist_time_ext())
		{
			connect("T", "T_I");
		}

	private:
		static constexpr netlist_time tPD = netlist_time::from_nsec(1300);

		// called on every parameter change, also from outside the queue
		NETLIB_UPDATE_PARAMI()
		{
			if (m_T_COIN() <= nlconst::zero()
				|| netlist_time::from_double(m_T_COIN()) == netlist_time::zero())
			{
				plib::terminate("NETDEV_ATARI_CREDITSTORE: T_COIN must be positive\n");
			}
		}

		NETLIB_RESETI()
		{
			update_param();
			m_due = netlist_time_ext();
			m_Q.initial(1);
		}

		// The switch closes: the capacitor is empty at m_due. The sweep at
		// time zero runs this with every input low; the switch "opens"
		// nanoseconds later and nothing happens.
		NETLIB_HANDLERI(coin)
		{
			const netlist_time_ext now(exec().time());
			if (m_COIN())
			{
				m_due = netlist_time_ext();
			}
			else
			{
				m_due = now + netlist_time::from_double(m_T_COIN());
				if (m_ENDGAMEn())
					arm(m_due());
			}
		}

		// END GAME-bar pulls the reference below the capacitor: the output
		// returns. When it leaves again with the switch still closed, the
		// capacitor is empty if the switch closed T_COIN ago.
		NETLIB_HANDLERI(endgame)
		{
			const netlist_time_ext now(exec().time());
			if (!m_ENDGAMEn())
			{
				m_Q.push(1, tPD);
			}
			else if (!m_COIN())
			{
				if (now < m_due())
					arm(m_due());
				else
					m_Q.push(0, tPD);
			}
		}

		NETLIB_HANDLERI(due)
		{
			const netlist_time_ext now(exec().time());
			if (now < m_due())
				// queued before the switch closed again
				return;
			if (now == m_due() && !m_COIN() && m_ENDGAMEn())
				m_Q.push(0, tPD);
		}

		// schedules the due tick, replacing any previous one still queued
		void arm(netlist_time_ext at) noexcept
		{
			gsl_Expects(at > exec().time());
			const auto dt(netlist_time::internal_type((at - exec().time()).as_raw()));
			const netlist_sig_t cur(m_T_I());
			if (m_T.net().is_queued())
				m_T.push(cur, netlist_time::zero());
			m_T.push(cur ^ 1, netlist_time::from_raw(dt));
		}

		logic_input_t m_COIN;
		logic_input_t m_ENDGAMEn;
		logic_output_t m_Q;
		logic_output_t m_T;
		logic_input_t m_T_I;

		param_fp_t m_T_COIN;

		state_var<netlist_time_ext> m_due;
	};

} // anonymous namespace
} // namespace netlist::devices

namespace atari_ttl {

void register_creditstore(netlist::nlparse_t &setup)
{
	const pstring name(CREDIT_STORE);
	if (!setup.factory().exists(name))
		setup.factory().add<netlist::devices::NETLIB_NAME(creditstore)>(
			name, netlist::factory::properties("", PSOURCELOC()));
}

} // namespace atari_ttl
