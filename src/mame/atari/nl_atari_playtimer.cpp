// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 *  NETDEV_ATARI_PLAYTIMER: the NE555 astable which times a game on the
 *  coin boards of the Atari Indy 4 (L1) and Crash 'n Score (R10).
 *
 *  The timing network is VCC - R1 - DIS - R2 - C on both boards, the
 *  play time pot in series: below DIS with R11 on Crash 'n Score,
 *  above DIS with R43 on Indy 4. RA and RB are R1 and R2, RPOT the
 *  pot, POS the part of it in the circuit and RPOT_DIS the part of it
 *  between DIS and C.
 *
 *  C charges from VCC through RA, RB and the pot up to the threshold
 *  2/3 VCC and discharges through RB, the pot below DIS and the open
 *  discharge transistor.
 *
 *  CR25 (D3) sits between the trigger input and C, its anode at TRIG.
 *  TRIG sources its input current through the diode into C, so it
 *  rests VD, the forward voltage of the diode, above C and fires when
 *  C has come down to VD below 1/3 VCC. VD 0 is the astable without
 *  the diode.
 *
 *  After power-up Q is high until C has reached the threshold once.
 *  RESET is pin 4: while it is low Q is low and C is empty; when it
 *  goes high again Q sets and C charges from zero.
 *
 *  The periods are timed by the loopback net T/T_I: a tick at the end
 *  of a period flips Q and schedules the next one. The analog parts
 *  are not simulated, Q changes when C crosses a level.
 */

#include "nl_atari_playtimer.h"
#include "nl_atari_timer.h"

#include "netlist/nl_base.h"
#include "netlist/nl_factory.h"
#include "netlist/nl_setup.h"

#include <algorithm>
#include <cmath>

namespace netlist::devices {
namespace {

	NETLIB_OBJECT(playtimer)
	{
		NETLIB_CONSTRUCTOR(playtimer)
		, m_RESET(*this, "RESET", NETLIB_DELEGATE(resetin))
		, m_Q(*this, "Q")
		, m_T(*this, "T")
		, m_T_I(*this, "T_I", NETLIB_DELEGATE(tick))
		, m_VCC(*this, "VCC", nlconst::magic(5.0))
		, m_RA(*this, "RA", nlconst::magic(100e3))
		, m_RB(*this, "RB", nlconst::magic(100e3))
		, m_RPOT(*this, "RPOT", nlconst::magic(1e6))
		, m_RPOT_DIS(*this, "RPOT_DIS", nlconst::magic(1e6))
		, m_POS(*this, "POS", nlconst::magic(0.5))
		, m_C(*this, "C", nlconst::magic(10e-6))
		, m_VD(*this, "VD", nlconst::magic(0.45))
		, m_VDIS(*this, "VDIS", nlconst::magic(0.1))
		, m_high(*this, "m_high", 1)
		, m_in_reset(*this, "m_in_reset", false)
		, m_from_zero(*this, "m_from_zero", true)
		, m_pending_at(*this, "m_pending_at", netlist_time_ext())
		, m_r_chg(*this, "m_r_chg", 0.0)
		, m_r_dis(*this, "m_r_dis", 0.0)
		, m_power_pins(*this)
		{
			connect("T", "T_I");
		}

	private:
		NETLIB_UPDATE_PARAMI()
		{
			// C has to discharge from the threshold down to the trigger level
			if (m_VCC() <= nlconst::zero() || m_RA() <= nlconst::zero()
				|| m_RB() <= nlconst::zero() || m_C() <= nlconst::zero()
				|| m_RPOT() < nlconst::zero() || m_RPOT_DIS() < nlconst::zero()
				|| m_RPOT_DIS() > m_RPOT() || m_POS() < nlconst::zero()
				|| m_POS() > nlconst::one() || m_VD() < nlconst::zero()
				|| m_VDIS() < nlconst::zero() || m_VDIS() >= trigger_level())
			{
				plib::terminate("NETDEV_ATARI_PLAYTIMER: needs positive VCC, RA, RB and C,"
					" RPOT, VD and VDIS not negative, RPOT_DIS within RPOT, POS within 0..1"
					" and VDIS below the trigger level\n");
			}

			const double new_r_chg(charge_r());
			const double new_r_dis(discharge_r());
			const double old_r_chg(m_r_chg());
			const double old_r_dis(m_r_dis());
			m_r_chg = new_r_chg;
			m_r_dis = new_r_dis;

			// If a charge or discharge period is already in progress, keep the
			// capacitor's present charge and scale the remaining time by the
			// new/old RC resistance ratio. Leave the 100 ns reset-release delay
			// (!m_high && m_from_zero) untouched.
			const netlist_time_ext now(exec().time());
			if (!m_in_reset() && m_pending_at() > now && (m_high() || !m_from_zero()))
			{
				const double old_r(m_high() ? old_r_chg : old_r_dis);
				const double new_r(m_high() ? new_r_chg : new_r_dis);
				if (old_r > 0.0 && new_r != old_r)
				{
					const double rem((m_pending_at() - now).as_double() * (new_r / old_r));
					const netlist_time dt(std::max(netlist_time::from_raw(1), netlist_time::from_double(rem)));
					arm(now + dt);
				}
			}
		}

		NETLIB_RESETI()
		{
			m_high = 1;
			m_in_reset = false;
			m_from_zero = true;
			m_pending_at = netlist_time_ext();
			m_Q.initial(1);
			update_param();
		}

		// The end of a period, and once at the startup sweep of the netlist
		// at time zero, which runs every handler.
		NETLIB_HANDLERI(tick)
		{
			const netlist_time_ext now(exec().time());
			if (now < m_pending_at())
				// before the end of the period running
				return;
			m_pending_at = netlist_time_ext();
			if (m_in_reset())
				// C stays empty until the reset is released
				return;
			if (m_high() && m_from_zero())
			{
				// the sweep: Q has been high since power-up and C is empty
				m_from_zero = false;
				arm(now + charge_time(0.0));
				return;
			}
			m_high = 1 - m_high();
			m_Q.push(m_high(), netlist_time::zero());
			netlist_time t(discharge_time());
			if (m_high())
			{
				// a high period starts where the trigger fired, after a
				// reset with an empty C
				t = charge_time(m_from_zero() ? 0.0 : trigger_level());
				m_from_zero = false;
			}
			arm(now + t);
		}

		NETLIB_HANDLERI(resetin)
		{
			if (m_RESET())
			{
				if (m_in_reset())
				{
					const netlist_time_ext now(exec().time());
					m_in_reset = false;
					// Q sets 100 ns later, C charges from zero
					m_from_zero = true;
					arm(now + netlist_time::from_nsec(100));
				}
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

		double threshold() const noexcept { return 2.0 * double(m_VCC()) / 3.0; }

		// the level of C at which the trigger fires
		double trigger_level() const noexcept { return double(m_VCC()) / 3.0 - double(m_VD()); }

		// the part of the pot in the circuit (POS in 0..1)
		double pot() const noexcept { return double(m_RPOT()) * double(m_POS()); }

		double charge_r() const noexcept { return double(m_RA()) + double(m_RB()) + pot(); }
		double discharge_r() const noexcept { return double(m_RB()) + double(m_RPOT_DIS()) * double(m_POS()); }

		// the time C charges from the level v0 up to the threshold
		netlist_time charge_time(double v0) const noexcept
		{
			return netlist_time::from_double(charge_r() * double(m_C())
				* std::log((double(m_VCC()) - v0) / (double(m_VCC()) - threshold())));
		}

		// the time C discharges from the threshold down to the trigger level
		netlist_time discharge_time() const noexcept
		{
			return netlist_time::from_double(discharge_r() * double(m_C())
				* std::log((threshold() - double(m_VDIS())) / (trigger_level() - double(m_VDIS()))));
		}

		// schedules the tick which ends the period running, replacing any still queued
		void arm(netlist_time_ext at) noexcept
		{
			m_pending_at = at;
			atari_ttl::arm_loopback(m_T, m_T_I, exec().time(), at);
		}

		logic_input_t m_RESET;
		logic_output_t m_Q;
		logic_output_t m_T;
		logic_input_t m_T_I;

		param_fp_t m_VCC;
		param_fp_t m_RA;
		param_fp_t m_RB;
		param_fp_t m_RPOT;
		param_fp_t m_RPOT_DIS;
		param_fp_t m_POS;
		param_fp_t m_C;
		param_fp_t m_VD;
		param_fp_t m_VDIS;

		// the level last put on Q
		state_var<netlist_sig_t> m_high;
		state_var<bool> m_in_reset;
		// the high period running started with an empty C
		state_var<bool> m_from_zero;
		// the time of the tick which ends the period running
		state_var<netlist_time_ext> m_pending_at;
		// active charge/discharge resistances used to schedule m_pending_at
		state_var<double> m_r_chg;
		state_var<double> m_r_dis;

		nld_power_pins m_power_pins;
	};

} // anonymous namespace
} // namespace netlist::devices

namespace atari_ttl {

void register_playtimer(netlist::nlparse_t &setup)
{
	const pstring name(PLAY_TIMER);
	if (!setup.factory().exists(name))
		setup.factory().add<netlist::devices::NETLIB_NAME(playtimer)>(
			name, netlist::factory::properties("", PSOURCELOC()));
}

} // namespace atari_ttl
