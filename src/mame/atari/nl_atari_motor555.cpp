// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 * nl_atari_motor555.cpp
 *
 *  NETDEV_ATARI_MOTOR555: NE555 astable whose timing capacitor is charged
 *  by a current source that a resistor D/A on five logic inputs controls:
 *  the motor sound oscillator B3 of the Atari Indy 4 car board and D10
 *  and M10 of the Crash 'n Score car boards.
 *
 *      A ---|>o--- RA ---+
 *      B ---|>o--- RB ---+
 *      C ---|>o--- RC ---+---- base of Q1 (PNP)        +5V
 *      D ---|>o--- RD ---+     |                  R22 + RPOT (emitter)
 *      E ----------- RE ---+     |                       |
 *          +5V -- RG -- CR1 ----+                  Q1   |
 *          C3 from the node to GND                   collector
 *                                              R21    |
 *      THRES -----------------------------------------+--- C5 --- GND
 *
 *  A..E are the inverted speed bits 1..5 (TTL level high when the bit
 *  is clear); bit 5 needs no inverter, its flip-flop has a Q-bar output.
 *  The node voltage is the conductance-weighted mean of the input levels
 *  and of VCC less the CR1 drop; C3 low-passes it
 *  with the node's source resistance. Q1's emitter current follows from the
 *  diode equation. C5 charges linearly with it from VCC/3 - V_CR2 (CR2 sits
 *  in series with the trigger input) to 2 VCC/3 and discharges through R21
 *  into the open collector DIS pin. Q is high while charging.
 *
 *  After power-up Q is high until C5 has reached the threshold once.
 *  RESET is pin 4: while it is low Q is low and the discharge pin holds
 *  C5 empty; when it goes high again Q sets and C5 charges from the
 *  discharge level.
 *
 *  The periods are timed by the loopback net T/T_I: a tick at the end of
 *  a period flips Q and schedules the next one.
 */

#include "nl_atari_motor555.h"

#include "netlist/nl_base.h"
#include "netlist/nl_factory.h"
#include "netlist/nl_setup.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace netlist::devices {
namespace {

	NETLIB_OBJECT(motor555)
	{
		NETLIB_CONSTRUCTOR(motor555)
		, m_I(*this, {"A", "B", "C", "D", "E"}, NETLIB_DELEGATE(inputs))
		, m_RESET(*this, "RESET", NETLIB_DELEGATE(resetin))
		, m_Q(*this, "Q")
		, m_T(*this, "T")
		, m_T_I(*this, "T_I", NETLIB_DELEGATE(tick))
		, m_VCC(*this, "VCC", nlconst::magic(5.0))
		, m_RA(*this, "RA", nlconst::magic(4.7e6))
		, m_RB(*this, "RB", nlconst::magic(2.2e6))
		, m_RC(*this, "RC", nlconst::magic(1.0e6))
		, m_RD(*this, "RD", nlconst::magic(470e3))
		, m_RE(*this, "RE", nlconst::magic(220e3))
		, m_RG(*this, "RG", nlconst::magic(68e3))
		, m_C3(*this, "C3", nlconst::magic(10e-6))
		, m_VD(*this, "VD", nlconst::magic(0.45))       // CR1
		, m_VOH(*this, "VOH", nlconst::magic(3.7))
		, m_VOL(*this, "VOL", nlconst::magic(0.15))
		, m_REMIT(*this, "REMIT", nlconst::magic(10e3)) // R22
		, m_RPOT(*this, "RPOT", nlconst::magic(62.5e3)) // MOTOR FREQ pot
		, m_IS(*this, "IS", nlconst::magic(8.2e-15))    // Q1, VBE 0.6 V at 100 uA
		, m_C5(*this, "C5", nlconst::magic(10e-9))
		, m_R21(*this, "R21", nlconst::magic(10e3))
		, m_VD2(*this, "VD2", nlconst::magic(0.4))      // CR2
		, m_VDIS(*this, "VDIS", nlconst::magic(0.1))
		, m_target(*this, "m_target", nlconst::zero())
		, m_VB(*this, "m_VB", nlconst::zero())
		, m_t_last(*this, "m_t_last", netlist_time_ext())
		, m_started(*this, "m_started", NOT_STARTED)
		, m_in_reset(*this, "m_in_reset", false)
		, m_restart(*this, "m_restart", false)
		, m_pending_at(*this, "m_pending_at", netlist_time_ext())
		, m_high(*this, "m_high", 1U)
		{
			// the period timer is a loopback net
			connect("T", "T_I");
		}

	private:
		// m_started: the oscillator has not run yet, the startup sweep has
		// been served, the oscillator runs
		static constexpr std::uint8_t NOT_STARTED = 0;
		static constexpr std::uint8_t SWEPT = 1;
		static constexpr std::uint8_t RUNNING = 2;

		// called on every parameter change, also from outside the queue
		NETLIB_UPDATE_PARAMI()
		{
			// the trigger level has to lie above the discharge level
			if (m_VCC() <= nlconst::zero() || m_IS() <= nlconst::zero()
				|| m_C3() <= nlconst::zero() || m_C5() <= nlconst::zero()
				|| m_RA() <= nlconst::zero() || m_RB() <= nlconst::zero()
				|| m_RC() <= nlconst::zero() || m_RD() <= nlconst::zero()
				|| m_RE() <= nlconst::zero() || m_RG() <= nlconst::zero()
				|| m_REMIT() <= nlconst::zero() || m_RPOT() <= nlconst::zero()
				|| m_R21() <= nlconst::zero() || m_VD2() >= m_VCC() / nlconst::three()
				|| m_VDIS() >= m_VCC() / nlconst::three() - m_VD2())
			{
				plib::terminate("NETDEV_ATARI_MOTOR555: needs positive VCC, IS, C3, C5 and"
					" resistors, and the trigger level VCC/3 - VD2 above VDIS\n");
			}
			bool wired = true;
			for (std::size_t i = 0; i < 5; i++)
				wired = wired && m_I[i].has_net();
			if (wired)
			{
				if (m_started() == RUNNING)
					advance();
				m_target = da_voltage();
			}
		}

		NETLIB_RESETI()
		{
			update_param();
			m_VB = m_target = da_voltage();
			m_t_last = netlist_time_ext();
			m_started = NOT_STARTED;
			m_in_reset = false;
			m_restart = false;
			m_pending_at = netlist_time_ext();
			m_high = 1;
			m_Q.initial(1);
		}

		NETLIB_HANDLERI(inputs)
		{
			advance();
			m_target = da_voltage();
		}

		// The end of a period, and once at the startup sweep of the netlist
		// at time zero, which runs every handler.
		NETLIB_HANDLERI(tick)
		{
			const netlist_time_ext now(exec().time());
			if (now < m_pending_at())
				return;
			advance();
			m_pending_at = netlist_time_ext();
			if (m_started() == NOT_STARTED)
			{
				// the sweep: the output is high, the first period lasts a
				// charge and gives the inputs time to settle
				m_started = SWEPT;
				if (m_in_reset())
					return;
				arm(now + charge_time(false));
				return;
			}
			if (m_in_reset())
				// C5 stays empty until the reset is released
				return;
			if (m_started() == SWEPT)
			{
				// The first period ends: the node starts at the D/A voltage
				// and the output, high since power-up, falls.
				m_VB = m_target;
				m_started = RUNNING;
				m_high = 1;
			}
			m_high = 1 - m_high();
			m_Q.push(m_high(), netlist_time::zero());
			// after a reset C5 charges from the discharge level
			const bool restart(m_restart());
			m_restart = false;
			arm(now + (m_high() ? charge_time(restart) : discharge_time()));
		}

		NETLIB_HANDLERI(resetin)
		{
			if (m_RESET())
			{
				if (!m_in_reset())
					return;
				m_in_reset = false;
				const netlist_time_ext now(exec().time());
				if (m_started() == SWEPT)
				{
					// the oscillator has not run yet: the node starts at
					// the D/A voltage
					m_started = RUNNING;
					m_VB = m_target;
					m_high = 0;
				}
				m_restart = true;
				arm(now + netlist_time::from_nsec(100));
			}
			else if (!m_in_reset())
			{
				m_in_reset = true;
				m_pending_at = netlist_time_ext();
				if (m_T.net().is_queued())
					m_T.push(m_T_I(), netlist_time::zero());
				if (m_high())
				{
					m_high = 0;
					m_Q.push(0, netlist_time::from_nsec(100));
				}
			}
		}

		// the base node moves towards the D/A voltage with tau = C3 / G
		void advance() noexcept
		{
			const netlist_time_ext now(exec().time());
			const double dt((now - m_t_last()).as_double());
			if (dt > 0.0)
				m_VB = static_cast<nl_fptype>(m_target() + (m_VB() - m_target()) * std::exp(-dt * node_g() / double(m_C3())));
			m_t_last = now;
		}

		// conductance of the base node
		double node_g() const noexcept
		{
			double g(1.0 / double(m_RG()));
			for (double const r : { double(m_RA()), double(m_RB()), double(m_RC()), double(m_RD()), double(m_RE()) })
				g += 1.0 / r;
			return g;
		}

		// conductance-weighted mean of the five input levels and the RG branch
		nl_fptype da_voltage() const noexcept
		{
			double num((m_VCC() - m_VD()) / double(m_RG()));
			const double r[5] = { double(m_RA()), double(m_RB()), double(m_RC()), double(m_RD()), double(m_RE()) };
			for (std::size_t i = 0; i < 5; i++)
				num += (m_I[i]() ? m_VOH() : m_VOL()) / r[i];
			return static_cast<nl_fptype>(num / node_g());
		}

		// (VCC - VB) = VBE(I) + I * (R22 + RPOT), VBE from the diode equation
		double emitter_current() const noexcept
		{
			constexpr double VT = 0.02585;
			const double avail(m_VCC() - m_VB());
			const double re(m_REMIT() + m_RPOT());
			const double vbe0 = VT * std::log(100e-6 / double(m_IS()));
			double i((avail - vbe0) / re);
			if (i <= 0.0)
				return 1e-9;
			// Newton on VT ln(i/Is) + i re - avail, concave: converges from any start
			for (int n = 0; n < 4; n++)
			{
				const double vbe(VT * std::log(i / double(m_IS())));
				i -= (vbe + i * re - avail) / (VT / i + re);
				i = std::max(i, 1e-12);
			}
			return i;
		}

		// the time C5 needs from the trigger level, or after a reset from
		// the discharge level, up to the threshold
		netlist_time charge_time(bool restart) const noexcept
		{
			const double vth(2.0 * double(m_VCC()) / 3.0);
			const double from(restart ? double(m_VDIS()) : double(m_VCC()) / 3.0 - double(m_VD2()));
			return netlist_time::from_double(double(m_C5()) * (vth - from) / emitter_current());
		}

		// the time C5 needs from the threshold down to the trigger level
		netlist_time discharge_time() const noexcept
		{
			const double vth(2.0 * double(m_VCC()) / 3.0);
			const double vtr(double(m_VCC()) / 3.0 - double(m_VD2()));
			return netlist_time::from_double(double(m_R21()) * double(m_C5()) * std::log((vth - double(m_VDIS())) / (vtr - double(m_VDIS()))));
		}

		// schedules the tick which ends the period running, replacing any still queued
		void arm(netlist_time_ext at) noexcept
		{
			gsl_Expects(at > exec().time());
			m_pending_at = at;
			const auto dt(static_cast<netlist_time::internal_type>((at - exec().time()).as_raw()));
			const netlist_sig_t cur(m_T_I());
			if (m_T.net().is_queued())
				m_T.push(cur, netlist_time::zero());
			m_T.push(cur ^ 1, netlist_time::from_raw(dt));
		}

		object_array_t<logic_input_t, 5> m_I;
		logic_input_t m_RESET;
		logic_output_t m_Q;
		logic_output_t m_T;
		logic_input_t  m_T_I;

		param_fp_t m_VCC;
		param_fp_t m_RA;
		param_fp_t m_RB;
		param_fp_t m_RC;
		param_fp_t m_RD;
		param_fp_t m_RE;
		param_fp_t m_RG;
		param_fp_t m_C3;
		param_fp_t m_VD;
		param_fp_t m_VOH;
		param_fp_t m_VOL;
		param_fp_t m_REMIT;
		param_fp_t m_RPOT;
		param_fp_t m_IS;
		param_fp_t m_C5;
		param_fp_t m_R21;
		param_fp_t m_VD2;
		param_fp_t m_VDIS;

		// the D/A voltage, and the base node which follows it through C3
		state_var<nl_fptype> m_target;
		state_var<nl_fptype> m_VB;
		state_var<netlist_time_ext> m_t_last;
		state_var<std::uint8_t> m_started;
		state_var<bool> m_in_reset;
		// the next high period starts from the discharge level
		state_var<bool> m_restart;
		// the time of the tick which is due
		state_var<netlist_time_ext> m_pending_at;
		// the level last put on Q
		state_var<netlist_sig_t> m_high;
	};

} // anonymous namespace
} // namespace netlist::devices

namespace atari_ttl {

void register_motor555(netlist::nlparse_t &setup)
{
	const pstring name(MOTOR_555);
	if (!setup.factory().exists(name))
		setup.factory().add<netlist::devices::NETLIB_NAME(motor555)>(
			name, netlist::factory::properties("", PSOURCELOC()));
}

} // namespace atari_ttl
