// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 * nl_atari_carser.cpp
 *
 *  NETDEV_ATARI_CARSER: the position counter cascade of an Atari car
 *  board (Indy 4: H3/J2/H2, Crash 'n Score: N5/M5/L5), three DM9316,
 *  with the circuit which turns the count into the pixel stream of the
 *  car behind it:
 *
 *      QD0       -> K2 82S115 STROBE   (high: transparent, low: hold)
 *      QA1       -> K2 A0
 *      QA0..QC0  -> L2 DM9312 select A..C
 *      K2 O1     --CAP_DELAY--> L2 D0
 *      K2 O2..O8 ----------> L2 D1..D7
 *      G         ----------> L2 G (car window)
 *      Y, YQ     ----------> L2 Y, YQ
 *
 *  On Crash 'n Score the chips are F6, CAP40 and H5 (P6, CAP2 and R5).
 *
 *  The four boards count 57 million times per second, but the window
 *  strobe G only lets the last sixteen counts of a line through to the
 *  picture. The device keeps the state of the chips with absolute
 *  timestamps and spends time on a count only when it can reach the
 *  picture:
 *
 *  - While G is high the multiplexer is disabled (Y is 0, YQ is 1). The changes
 *    of the PROM inputs are queued in a short list and the PROM is read
 *    lazily, in time order, its output changes stamped with the times
 *    they have in the discrete circuit. What is not due to be delivered
 *    when it is queued is advanced by the next clock edge, or when the
 *    window opens.
 *  - After the load at the end of the window the clock is not listened
 *    to up to the edge which counts to 0xff0: a timer skips the count
 *    cycles in between, whole ones in one go. An input which changes
 *    earlier wakes the device by its handler and the edges since are
 *    replayed. A clock net without any listener does not keep the
 *    transitions pushed in that time, so the edge the clock was about
 *    to deliver when the device woke up between two edges can go
 *    missing: a second timer (TG) guards that edge and counts it if the
 *    clock did not deliver it.
 *  - While G is low a timer (T) delivers every change of the select
 *    inputs, of the PROM inputs and of the PROM and delay outputs at
 *    its timestamp.
 *
 *  The outputs match the discrete chain closely, except for the pulses
 *  of RC0 between the windows (H1, the NAND of RC0 and RC2, does not
 *  change its output on them) and the PROM strobe delay (tK2_EDGE is
 *  15 ns, Signetics N82S115 tS typ, whereas MAME's discrete 82S115
 *  uses 40 ns). RC1 only enables the third counter and is not
 *  delivered. The device does not sleep: its timer nets always have a
 *  listener.
 *
 *  The remaining timing constants match the discrete models: counter
 *  20/27/36 ns, PROM 40 ns on an address change, delay CAP_DELAY
 *  (12 ns on Indy 4), multiplexer Y 33 ns and YQ 19/28 ns. LOAD1 and LOAD2 are the levels
 *  strapped to the data inputs of the second and the third counter.
 *  A netlist may take CLK from the crystal instead of from the gates
 *  behind it (see nl_indy4.cpp and nl_crashnscore.cpp). CLK_DELAY (ns)
 *  is the propagation of those gates: the timer TC processes the edge
 *  when the counting edge is due. CLK_HIGH (ns) makes CLKQ the clock of
 *  the pixel flip-flop behind the chain, high from the counting edge
 *  for that long; the timer TF ends the pulse.
 */

#include "nl_atari_carser.h"
#include "nl_atari_timer.h"

#include "netlist/nl_base.h"
#include "netlist/nl_factory.h"
#include "netlist/nl_setup.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace netlist::devices {
namespace {

	NETLIB_OBJECT(carser)
	{
		NETLIB_CONSTRUCTOR(carser)
		, m_CLK(*this, "CLK", NETLIB_DELEGATE(clk))
		, m_CLRQ(*this, "CLRQ", NETLIB_DELEGATE(clrq))
		, m_LOADQ(*this, "LOADQ", NETLIB_DELEGATE(loadq))
		, m_ABCD(*this, {"A", "B", "C", "D"}, NETLIB_DELEGATE(abcd))
		, m_A1_8(*this, {"A1", "A2", "A3", "A4", "A5", "A6", "A7", "A8"}, NETLIB_DELEGATE(addr))
		, m_G(*this, "G", NETLIB_DELEGATE(g))
		, m_RC0(*this, "RC0")
		, m_RC2(*this, "RC2")
		, m_Y(*this, "Y")
		, m_YQ(*this, "YQ")
		, m_CLKQ(*this, "CLKQ")
		, m_T(*this, "T")
		, m_T_I(*this, "T_I", NETLIB_DELEGATE(ev_t))
		, m_TS(*this, "TS")
		, m_TS_I(*this, "TS_I", NETLIB_DELEGATE(ev_ts))
		, m_TG(*this, "TG")
		, m_TG_I(*this, "TG_I", NETLIB_DELEGATE(ev_tg))
		, m_TC(*this, "TC")
		, m_TC_I(*this, "TC_I", NETLIB_DELEGATE(ev_tc))
		, m_TF(*this, "TF")
		, m_TF_I(*this, "TF_I", NETLIB_DELEGATE(ev_tf))
		, m_ROM(*this, "ROM")
		, m_LOAD1(*this, "LOAD1", 7)
		, m_LOAD2(*this, "LOAD2", 12)
		, m_CAP_DELAY(*this, "CAP_DELAY", 12.0)
		, m_CLK_DELAY(*this, "CLK_DELAY", 0.0)
		, m_CLK_HIGH(*this, "CLK_HIGH", 0.0)
		, m_cnt0(*this, "m_cnt0", 0)
		, m_cnt1(*this, "m_cnt1", 0)
		, m_cnt2(*this, "m_cnt2", 0)
		, m_abcd(*this, "m_abcd", 0)
		, m_q_cur(*this, "m_q_cur", 0)
		, m_q_new(*this, "m_q_new", 0)
		, m_q_t(*this, "m_q_t", netlist_time_ext())
		, m_s_new(*this, "m_s_new", 0)
		, m_a0_new(*this, "m_a0_new", 0)
		, m_ent_t(*this, "m_ent_t", 0)
		, m_ent_k(*this, "m_ent_k", 0)
		, m_ent_v(*this, "m_ent_v", 0)
		, m_nent(*this, "m_nent", 0)
		, m_k2_strobe(*this, "m_k2_strobe", 0)
		, m_k2_a0(*this, "m_k2_a0", 0)
		, m_k2_addr(*this, "m_k2_addr", 0)
		, m_k2_last_O(*this, "m_k2_last_O", 0)
		, m_k2_last_strobe(*this, "m_k2_last_strobe", 0)
		, m_addr_new(*this, "m_addr_new", 0)
		, m_o_cur(*this, "m_o_cur", 0)
		, m_o_new(*this, "m_o_new", 0)
		, m_o_t(*this, "m_o_t", 0)
		, m_o1_done(*this, "m_o1_done", true)
		, m_c_cur(*this, "m_c_cur", 0)
		, m_c_new(*this, "m_c_new", 0)
		, m_c_t(*this, "m_c_t", netlist_time_ext())
		, m_sel(*this, "m_sel", UNKNOWN)
		, m_next_due(*this, "m_next_due", netlist_time_ext())
		, m_due(*this, "m_due", false)
		, m_skip(*this, "m_skip", false)
		, m_t_edge(*this, "m_t_edge", netlist_time_ext())
		, m_period(*this, "m_period", netlist_time_ext())
		, m_period_ok(*this, "m_period_ok", false)
		, m_tc_at(*this, "m_tc_at", netlist_time_ext())
		, m_t_cap(netlist_time::zero())
		, m_t_clk_delay(netlist_time::zero())
		, m_t_clk_high(netlist_time::zero())
		, m_power_pins(*this)
		{
			// the timers are loopback nets
			connect("T", "T_I");
			connect("TS", "TS_I");
			connect("TG", "TG_I");
			connect("TC", "TC_I");
			connect("TF", "TF_I");
		}

	private:
		// multiplexer state, as NETDEV_ATARI_SCOREMUX
		static constexpr std::uint8_t NONE = 8;
		static constexpr std::uint8_t UNKNOWN = 9;

		// deferred changes of the PROM inputs
		static constexpr std::uint8_t ENT_CAP = 64;
		static constexpr std::uint8_t ENT_STROBE = 0;
		static constexpr std::uint8_t ENT_A0 = 1;
		static constexpr std::uint8_t ENT_ADDR = 2;

		static constexpr netlist_time tLDCNT = NLTIME_FROM_NS(20);
		static constexpr netlist_time tRC = NLTIME_FROM_NS(27);
		static constexpr netlist_time tCLR = NLTIME_FROM_NS(36);

		static constexpr netlist_time tK2_EDGE = NLTIME_FROM_NS(15);
		static constexpr netlist_time tK2_ADDR = NLTIME_FROM_NS(40);

		static constexpr netlist_time tY = NLTIME_FROM_NS(33);
		static constexpr netlist_time tYQ_OFF = NLTIME_FROM_NS(19);
		static constexpr netlist_time tYQ_ON = NLTIME_FROM_NS(28);
		static netlist_time ns_time(nl_fptype ns) noexcept
		{
			return netlist_time::from_fp(ns * nlconst::magic(1e-9));
		}

		// parameters are validated whenever the netlist sets them
		NETLIB_UPDATE_PARAMI()
		{
			// a delay below the resolution of the netlist would be no delay
			// at all, and a negative one is pushed as a negative time
			if (m_CAP_DELAY() < nlconst::zero() || m_CLK_DELAY() < nlconst::zero()
				|| m_CLK_HIGH() < nlconst::zero())
			{
				plib::terminate("NETDEV_ATARI_CARSER: delays must not be negative\n");
			}
			m_t_cap = ns_time(m_CAP_DELAY());
			m_t_clk_delay = ns_time(m_CLK_DELAY());
			m_t_clk_high = ns_time(m_CLK_HIGH());
			if ((m_CLK_DELAY() != nlconst::zero() && m_t_clk_delay == netlist_time::zero())
				|| (m_CLK_HIGH() != nlconst::zero() && m_t_clk_high == netlist_time::zero()))
			{
				plib::terminate("NETDEV_ATARI_CARSER: a delay must be at least one tick\n");
			}
		}

		NETLIB_RESETI()
		{
			update_param();

			m_CLK.set_state(logic_t::STATE_INP_LH);
			m_cnt0 = 0;
			m_cnt1 = 0;
			m_cnt2 = 0;
			m_abcd = 0;
			m_q_cur = 0;
			m_q_new = 0;
			m_q_t = netlist_time_ext();
			m_s_new = 0;
			m_a0_new = 0;
			m_nent = 0;
			m_k2_strobe = 0;
			m_k2_a0 = 0;
			m_k2_addr = 0;
			m_k2_last_O = 0;
			m_k2_last_strobe = 0;
			m_addr_new = 0;
			m_o_cur = 0;
			m_o_new = 0;
			for (auto &t : m_o_t)
				t = 0;
			m_o1_done = true;
			m_c_cur = 0;
			m_c_new = 0;
			m_c_t = netlist_time_ext();
			m_sel = UNKNOWN;
			m_next_due = netlist_time_ext();
			m_due = false;
			m_skip = false;
			m_t_edge = netlist_time_ext();
			m_period = netlist_time_ext();
			m_period_ok = false;
			m_tc_at = netlist_time_ext();
		}

		// A chip counts on an edge only if its enables were high for that
		// edge. With the synchronous cascade that is exactly the carry
		// condition of the previous (pre-edge) counts.
		NETLIB_HANDLERI(clk)
		{
			if (m_t_clk_delay != netlist_time::zero())
			{
				// the counting edge lies behind the gate chain
				m_tc_at = exec().time() + m_t_clk_delay;
				arm(m_TC, m_TC_I, m_tc_at.var());
				return;
			}
			const netlist_time_ext now(exec().time());
			// The edge at the time of a wake up was processed there. The
			// clock delivers it once more if its transition was still pending.
			if (now == m_t_edge.var())
				return;
			live_edge(now);
		}

		// The counting edge of a clock behind a gate chain (CLK_DELAY)
		NETLIB_HANDLERI(ev_tc)
		{
			const netlist_time_ext now(exec().time());
			// qualify delayed edges with CLRQ so edges already in flight
			// through the gate chain survive clear release
			if (m_CLRQ() && !m_skip && (m_t_edge.var() < now))
				live_edge(now);
		}

		// CLKQ, the clock of the pixel flip-flop, goes back to low
		NETLIB_HANDLERI(ev_tf)
		{
			m_CLKQ.push(0, netlist_time::zero());
		}

		// One rising clock edge, delivered by the clock or by a timer
		void live_edge(netlist_time_ext now) noexcept
		{
			if (m_period.var() != netlist_time_ext())
			{
				// edges are only skipped over a periodic clock
				const auto d((now - m_t_edge.var()).as_raw());
				m_period_ok = (d % m_period.var().as_raw()) == 0;
				if (!m_period_ok)
					m_period = netlist_time_ext();
			}
			else if (m_t_edge.var() != netlist_time_ext())
				m_period = now - m_t_edge.var();
			edge(now, true, m_LOADQ());
			m_t_edge = now;
			pixel_clock(now);
		}

		// The pixel flip-flop behind a gate chain is clocked by the
		// waveform of the chain, not by CLK
		void pixel_clock(netlist_time_ext now) noexcept
		{
			if (m_t_clk_high == netlist_time::zero())
				return;
			m_CLKQ.push(1, netlist_time::zero());
			arm(m_TF, m_TF_I, now + m_t_clk_high);
		}

		// While the chain is cleared the clock is inactivated once its period
		// is known; on release, any delayed edge still in flight through the
		// CLK_DELAY gate chain is reconstructed from the clock lattice.
		NETLIB_HANDLERI(clrq)
		{
			const netlist_time_ext now(exec().time());
			if (m_skip)
				wake_at(now, m_LOADQ());
			if (!m_CLRQ())
			{
				// asynchronous clear: keep m_CLK active until the period is
				// locked so delayed startup edges are never dropped
				if (m_t_clk_delay == netlist_time::zero() || m_period_ok)
					m_CLK.inactivate();
				m_cnt0 = m_cnt1 = m_cnt2 = 0;
				m_RC0.push(0, tRC);
				m_RC2.push(0, tRC);
				// the select lines change even if strobe and A0 do not
				push_count(0, 0, now, tCLR, true);
				rearm();
			}
			else
			{
				m_CLK.activate_lh();
				if (m_period_ok && m_period.var() != netlist_time_ext() && now >= m_t_edge.var())
				{
					const auto period_raw(m_period.var().as_raw());
					const auto elapsed((now - m_t_edge.var()).as_raw());
					const netlist_time_ext t_next(m_t_edge.var()
						+ netlist_time_ext::from_raw(((elapsed / period_raw) + 1) * period_raw));
					if (m_t_clk_delay != netlist_time::zero() && t_next - now <= m_t_clk_delay)
					{
						// source clock edge already fired while cleared and
						// arrives after release
						m_tc_at = t_next;
						arm(m_TC, m_TC_I, t_next);
						arm(m_TG, m_TG_I, t_next + m_period.var());
					}
					else
					{
						arm(m_TG, m_TG_I, t_next);
					}
				}
			}
		}

		NETLIB_HANDLERI(loadq)
		{
			// sampled live at the clock edge; an edge which was skipped has
			// to see the old value
			if (m_skip)
				wake_at(exec().time(), !m_LOADQ());
		}

		NETLIB_HANDLERI(abcd)
		{
			// the data of a skipped load has to be sampled before it is changed
			if (m_skip)
				wake_at(exec().time(), m_LOADQ());
			m_abcd = std::uint8_t(m_ABCD());
		}

		// A1..A8 of the PROM
		NETLIB_HANDLERI(addr)
		{
			std::uint8_t a = 0;
			for (std::size_t i = 0; i < 8; i++)
				a |= std::uint8_t(m_A1_8[i]() << i);
			if (a == m_addr_new)
				return;
			m_addr_new = a;
			if (m_skip)
			{
				// queued ahead of the replay: the list keeps the changes
				// in the order of their times
				enqueue_prom_change(exec().time(), ENT_ADDR, a);
				return;
			}
			add_entry(exec().time(), ENT_ADDR, a);
		}

		// car window strobe of the multiplexer
		NETLIB_HANDLERI(g)
		{
			if (m_skip)
				wake_at(exec().time(), m_LOADQ());
			if (m_sel == UNKNOWN)
				first_eval();
			else
				l2_select();
		}

		// A delivery which was booked while the window is open
		NETLIB_HANDLERI(ev_t)
		{
			if (listening())
				l2_select();
		}

		// The timer which skips the count cycles up to the window
		NETLIB_HANDLERI(ev_ts)
		{
			if (m_skip)
				wake_at(exec().time(), m_LOADQ());
		}

		// The guard timer. An input change can wake the device between two
		// clock edges. While the device slept the clock net may have had no
		// listener at all; the core then delivers a transition which was
		// pushed in that time only if it changes the value the net had
		// when its last listener left. The rising edge the clock was about
		// to deliver can thus be lost. The timer processes it at its time
		// if the clock did not.
		NETLIB_HANDLERI(ev_tg)
		{
			const netlist_time_ext now(exec().time());
			// The clock has not delivered the edge, but had it scheduled:
			// the transition was dropped. The device has to count it; a
			// device which is cleared does not count.
			if (m_CLRQ() && !m_skip && (m_t_edge.var() < now)
				&& ((m_t_clk_delay != netlist_time::zero()) ? (m_tc_at.var() != now)
					: (m_CLK.net().next_scheduled_time() == now)))
			{
				live_edge(now);
			}
		}

		// Listen to the clock again after a span of skipped edges. The edges
		// up to now are replayed, whole count cycles in one go. An edge at
		// now is processed here as well; clk() ignores it if the clock
		// delivers it once more. The edges before now saw the load input at
		// the level ldq: had it changed in between, its handler would have
		// replayed them at that time.
		void wake_at(netlist_time_ext now, bool ldq) noexcept
		{
			// edge() may put the device back to sleep
			m_skip = false;
			netlist_time_ext t(m_t_edge.var());
			if (m_period_ok && m_period.var() != netlist_time_ext())
			{
				const netlist_time_ext period(m_period.var());
				const netlist_time_ext cycle(period * 16);
				// the last edge before now, and whether now is an edge
				const bool at_edge(now != t && ((now - t).as_raw() % period.as_raw()) == 0);
				const netlist_time_ext last(at_edge ? now - period : now);
				while (t + period <= last)
				{
					const bool whole(ldq && m_cnt0 == 0 && !(m_cnt1 == 14 && m_cnt2 == 15));
					const bool to_now(at_edge && (t + cycle == now));
					if (whole && (to_now || (t + cycle <= last)))
					{
						// A whole count cycle: t is its first edge, which
						// queued the input changes of the cycle. Only the
						// eighth edge changes an input of the PROM, the
						// others just count.
						m_s_new = 1;
						enqueue_prom_change(t + period * 8 + tLDCNT, ENT_STROBE, 1);
						m_cnt0 = 15;
						if (to_now)
						{
							t = now - period;
						}
						else
						{
							edge(t + cycle, false, ldq);
							t += cycle;
						}
					}
					else
					{
						t += period;
						edge(t, false, ldq);
					}
				}
				if (at_edge)
				{
					edge(now, true, ldq);
					pixel_clock(now);
					t = now;
				}
			}
			m_t_edge = t;
			if (!m_skip)
				m_CLK.activate_lh();
			// woken between two edges: guard the next one
			if (t < now && m_period.var() != netlist_time_ext())
				arm(m_TG, m_TG_I, t + m_period.var());
		}

		// One rising clock edge: the three chips count, or they load. The
		// load input of the chain is the NAND of RC0 and RC2 (H1), which
		// is low for the clock edge after a count of 0xfff. A replayed edge
		// lies between the windows: the ripple carries do not change on it
		// and nothing is scheduled.
		void edge(netlist_time_ext now, bool live, bool ldq) noexcept
		{
			if (m_due && now >= m_next_due.var())
				sync(now);

			const bool r0(m_cnt0 == 15);
			const bool r1(m_cnt1 == 15);
			std::uint8_t n0 = 0;
			std::uint8_t n1 = 0;
			std::uint8_t n2 = 0;
			bool h2 = false;
			if (ldq && !(r0 && r1 && m_cnt2 == 15))
			{
				n0 = (m_cnt0 + 1) & 15;
				n1 = r0 ? ((m_cnt1 + 1) & 15) : m_cnt1;
				h2 = r0 && r1;
				n2 = h2 ? ((m_cnt2 + 1) & 15) : m_cnt2;
			}
			else
			{
				n0 = m_abcd & 15;
				n1 = std::uint8_t(m_LOAD1() & 15);
				n2 = std::uint8_t(m_LOAD2() & 15);
				h2 = true;
			}
			m_cnt0 = n0;
			m_cnt1 = n1;
			m_cnt2 = n2;
			push_count(n0, n1, now, tLDCNT, live);

			if (!live)
				return;

			const bool rc0(n0 == 15);
			const bool rc2((n1 == 15) && (n2 == 15));
			const bool rc2_clk(r1 && (n2 == 15));

			// Insertion order is the reverse of the delivery order of the
			// discrete chain: +27 ns RC0, RC2. rc2_clk is the push of
			// H2's clock handler. It is a no-op unless H2's clock is active,
			// and then it is replaced by the rc2 push whenever the two differ.
			if (!(h2 && (rc2_clk != rc2)))
			{
				m_RC2.push(rc2_clk, tRC);
			}
			if (rc2 != rc2_clk)
			{
				m_RC2.push(rc2, tRC + tRC);
			}
			m_RC0.push(rc0, tRC);
			maybe_sleep(now, n0, n1, n2);
			// the select lines change at m_q_t
			rearm();
		}

		// While the window strobe is high the multiplexer is disabled (Y=0, YQ=1), and it
		// can only go low while RC2 is high: the last sixteen counts of a
		// line, from the edge which counts to 0xff0. Up to that edge nothing
		// reaches the picture, so the clock is not listened to: a timer
		// wakes the device up at the edge, an input which changes earlier
		// by its handler. The edge is only predictable while the chain counts.
		void maybe_sleep(netlist_time_ext now, std::uint8_t n0, std::uint8_t n1,
			std::uint8_t n2) noexcept
		{
			// the count cycles up to the edge which counts to 0xff0
			const std::uint32_t cycles((((15U - n2) & 15U) << 4) + ((15U - n1) & 15U));
			if (!m_period_ok || n0 != 0 || cycles == 0 || !m_G() || !m_CLRQ() || !m_LOADQ())
				return;
			const netlist_time_ext wake(now + m_period.var() * (16 * cycles));
			// a delivery which is queued for earlier is not postponed
			for (auto *t : {&m_T, &m_TS})
			{
				if (t->net().is_queued() && t->net().next_scheduled_time() <= wake)
					return;
			}
			m_skip = true;
			m_CLK.inactivate();
			arm(m_TS, m_TS_I, wake);
		}

		// The count outputs change at now + d: the select bits of the
		// multiplexer, strobe and A0 of the PROM
		void push_count(std::uint8_t n0, std::uint8_t n1, netlist_time_ext now,
			netlist_time d, bool live) noexcept
		{
			const netlist_time_ext t(now + d);
			m_q_new = n0;
			m_q_t = t;
			const std::uint8_t s((n0 >> 3) & 1U);
			if (s != m_s_new)
			{
				m_s_new = s;
				if (live)
					add_entry(t, ENT_STROBE, s);
				else
					enqueue_prom_change(t, ENT_STROBE, s);
			}
			const std::uint8_t a0(n1 & 1U);
			if (a0 != m_a0_new)
			{
				m_a0_new = a0;
				if (live)
					add_entry(t, ENT_A0, a0);
				else
					enqueue_prom_change(t, ENT_A0, a0);
			}
		}

		// Strobe, A0 and A1..A8 of the PROM are always listened to: their
		// changes are booked in time order and the PROM is re-read when
		// they are due, by the timer while the window is open and lazily
		// otherwise.
		void add_entry(netlist_time_ext t, std::uint8_t kind, std::uint8_t v) noexcept
		{
			enqueue_prom_change(t, kind, v);
			if (t <= exec().time())
			{
				if (listening())
					l2_select();
				else
					sync(exec().time());
			}
			else
			{
				rearm();
			}
		}

		// Put a change of a PROM input into the list in time order
		void enqueue_prom_change(netlist_time_ext t, std::uint8_t kind, std::uint8_t v) noexcept
		{
			if (m_nent >= ENT_CAP)
			{
				if (t < ent_time(0))
				{
					if (!m_o1_done && m_o_t[0] < t.as_raw())
						deliver_o1();
					// due before every change in the list: read it at once
					k2_read(t, kind, v);
					return;
				}
				if (!m_o1_done && m_o_t[0] < m_ent_t[0])
					deliver_o1();
				// the oldest change is due first
				k2_entry();
			}
			std::uint8_t i(m_nent);
			while (i > 0 && m_ent_t[i - 1] > t.as_raw())
				i--;
			for (std::uint8_t j(m_nent); j > i; j--)
			{
				m_ent_t[j] = m_ent_t[j - 1];
				m_ent_k[j] = m_ent_k[j - 1];
				m_ent_v[j] = m_ent_v[j - 1];
			}
			m_ent_t[i] = t.as_raw();
			m_ent_k[i] = kind;
			m_ent_v[i] = v;
			m_nent++;
			set_due(t);
		}

		// Advance the PROM and the delay to "now", in the order of the
		// queue: at the same time the input change was pushed last.
		void sync(netlist_time_ext now) noexcept
		{
			for (;;)
			{
				const bool e(m_nent > 0 && m_ent_t[0] <= now.as_raw());
				const bool o(!m_o1_done && m_o_t[0] <= now.as_raw());
				if (o && (!e || m_o_t[0] < m_ent_t[0]))
					deliver_o1();
				else if (e)
					k2_entry();
				else
					break;
			}
			m_due = false;
			if (m_nent > 0)
				set_due(ent_time(0));
			if (!m_o1_done)
				set_due(o_time(0));
		}

		void k2_entry() noexcept
		{
			const netlist_time_ext t(ent_time(0));
			const std::uint8_t kind(m_ent_k[0]);
			const std::uint8_t v(m_ent_v[0]);
			m_nent--;
			for (std::uint8_t i = 0; i < m_nent; i++)
			{
				m_ent_t[i] = m_ent_t[i + 1];
				m_ent_k[i] = m_ent_k[i + 1];
				m_ent_v[i] = m_ent_v[i + 1];
			}
			k2_read(t, kind, v);
		}

		// The PROM reads the change of one of its inputs at the time t
		void k2_read(netlist_time_ext t, std::uint8_t kind, std::uint8_t v) noexcept
		{
			if (kind == ENT_STROBE)
				m_k2_strobe = v;
			else if (kind == ENT_A0)
				m_k2_a0 = v;
			else
				m_k2_addr = v;

			// PROM_82S115: transparent while the strobe is high, holding
			// the last byte while it is low. An output changes tK2_EDGE
			// after a strobe edge and tK2_ADDR after an address change. A
			// push replaces one which is still pending, as on a net.
			const std::uint8_t o(m_k2_strobe ? m_ROM[m_k2_a0 | (std::size_t(m_k2_addr) << 1)]
				: m_k2_last_O());
			t += (m_k2_strobe != m_k2_last_strobe) ? tK2_EDGE : tK2_ADDR;
			m_k2_last_strobe = m_k2_strobe;
			m_k2_last_O = o;
			for (std::uint8_t i = 0; i < 8; i++)
			{
				const std::uint8_t b((o >> i) & 1U);
				if (b == ((m_o_new >> i) & 1U))
					continue;
				m_o_new = (m_o_new & ~(1U << i)) | (b << i);
				m_o_t[i] = t.as_raw();
				if (i == 0)
				{
					// O1 always reaches the delay
					m_o1_done = false;
					set_due(t);
				}
			}
		}

		void deliver_o1() noexcept
		{
			m_o1_done = true;
			m_o_cur = (m_o_cur & ~1U) | (m_o_new & 1U);

			// NETDEV_DELAY: the input is passed on CAP_DELAY after it changed
			m_c_new = m_o_cur & 1U;
			m_c_t = o_time(0) + m_t_cap;
		}

		// first evaluation after reset
		void first_eval() noexcept
		{
			sync(exec().time());
			const std::uint8_t sel(m_G() ? NONE : selected());
			push_y(sel < NONE ? d_val(sel) : 0);
			m_sel = sel;
			rearm();
		}

		// The window is open: the outputs of the multiplexer follow its
		// inputs and a change of an input has to be delivered on time.
		bool listening() const noexcept
		{
			return m_sel < NONE;
		}

		// The strobe or a select line changed, or something is due while
		// the window is open. The inputs are read once everything which is
		// due has been delivered: the PROM reads which were not due to be
		// delivered while the window was closed are advanced to now.
		void l2_select() noexcept
		{
			const netlist_time_ext now(exec().time());
			sync(now);
			if (m_q_cur != m_q_new && m_q_t <= now)
				m_q_cur = m_q_new;
			settle(now);
			l2_out();
			rearm();
		}

		// The transitions of the PROM outputs and of the delay which are
		// due are applied; one of the selected input changes the output
		void settle(netlist_time_ext now) noexcept
		{
			for (std::uint8_t i = 1; i < NONE; i++)
			{
				if ((((m_o_cur ^ m_o_new) >> i) & 1U) && (m_o_t[i] <= now.as_raw()))
				{
					m_o_cur ^= 1U << i;
					if (m_sel == i)
						l2_data();
				}
			}
			if ((m_c_cur != m_c_new) && (m_c_t <= now))
			{
				m_c_cur = m_c_new;
				if (m_sel == 0)
					l2_data();
			}
		}

		// NETDEV_ATARI_SCOREMUX: while the strobe is high Y is 0 and YQ is 1,
		// else they follow the input selected by QA0..QC0
		void l2_out() noexcept
		{
			if (m_G())
			{
				// the strobe is high: disabled (Y=0, YQ=1)
				if (m_sel != NONE)
				{
					push_y(0);
					m_sel = NONE;
				}
				return;
			}
			const std::uint8_t sel(m_q_cur & 7);
			if (sel != m_sel)
			{
				push_y(d_val(sel));
				m_sel = sel;
			}
		}

		// the selected input changed while the window is open
		void l2_data() noexcept
		{
			if (listening())
				push_y(d_val(m_sel));
		}

		netlist_sig_t d_val(std::uint8_t i) const noexcept
		{
			return (i == 0) ? m_c_cur : ((m_o_cur >> i) & 1U);
		}

		// NETDEV_ATARI_SCOREMUX: Y 33 ns, YQ 19 ns disabled and 28 ns enabled
		void push_y(netlist_sig_t y) noexcept
		{
			m_Y.push(y, tY);
			m_YQ.push(1 - y, m_G() ? tYQ_OFF : tYQ_ON);
		}

		// The changes which are still pending reach the multiplexer at
		// their times: the next one is scheduled.
		void rearm() noexcept
		{
			if (!listening())
				return;
			netlist_time_ext due(netlist_time_ext::zero());
			bool any(false);
			auto add = [&due, &any](netlist_time_ext t)
			{
				if (!any || t < due)
				{
					due = t;
					any = true;
				}
			};
			if (m_nent > 0)
				add(ent_time(0));
			if (!m_o1_done)
				add(o_time(0));
			if ((m_sel >= 1) && (((m_o_cur ^ m_o_new) >> m_sel) & 1U))
				add(o_time(m_sel));
			if ((m_sel == 0) && (m_c_cur != m_c_new))
				add(m_c_t);
			if (m_q_cur != m_q_new)
				add(m_q_t);
			if (any)
				arm(m_T, m_T_I, due);
		}

		// Schedule the handler of a timer net at a time in the future. An
		// earlier request wins: its handler delivers everything which is
		// due then and rearms.
		void arm(logic_output_t &t, logic_input_t &ti,
			netlist_time_ext at) noexcept
		{
			if (t.net().is_queued() && t.net().next_scheduled_time() <= at)
				return;
			atari_ttl::arm_loopback(t, ti, exec().time(), at);
		}

		void set_due(netlist_time_ext t) noexcept
		{
			if (!m_due || t < m_next_due.var())
				m_next_due = t;
			m_due = true;
		}

		// The selected input, with the changes of the select lines which
		// are due applied and the transitions of the inputs which are due
		// delivered.
		std::uint8_t selected() noexcept
		{
			const netlist_time_ext now(exec().time());
			if (m_q_cur != m_q_new && m_q_t <= now)
				m_q_cur = m_q_new;
			settle(now);
			return m_q_cur & 7;
		}

		// the time arrays are saved as raw ticks: a save entry of times
		// is not supported by the netlist interface
		netlist_time_ext ent_time(std::size_t i) const noexcept
		{
			return netlist_time_ext::from_raw(m_ent_t[i]);
		}

		netlist_time_ext o_time(std::size_t i) const noexcept
		{
			return netlist_time_ext::from_raw(m_o_t[i]);
		}

		logic_input_t m_CLK;
		logic_input_t m_CLRQ;
		logic_input_t m_LOADQ;
		object_array_t<logic_input_t, 4> m_ABCD;
		object_array_t<logic_input_t, 8> m_A1_8;
		logic_input_t m_G;

		logic_output_t m_RC0;
		logic_output_t m_RC2;
		logic_output_t m_Y;
		logic_output_t m_YQ;
		logic_output_t m_CLKQ;

		logic_output_t m_T;
		logic_input_t m_T_I;
		logic_output_t m_TS;
		logic_input_t m_TS_I;
		logic_output_t m_TG;
		logic_input_t m_TG_I;
		logic_output_t m_TC;
		logic_input_t m_TC_I;
		logic_output_t m_TF;
		logic_input_t m_TF_I;

		param_rom_t<std::uint8_t, 9, 8> m_ROM;
		param_int_t m_LOAD1;
		param_int_t m_LOAD2;
		param_fp_t m_CAP_DELAY;
		param_fp_t m_CLK_DELAY;
		param_fp_t m_CLK_HIGH;

		state_var<std::uint8_t> m_cnt0;
		state_var<std::uint8_t> m_cnt1;
		state_var<std::uint8_t> m_cnt2;
		state_var<std::uint8_t> m_abcd;

		// QA0..QC0 as last pushed, and the value the select inputs have
		state_var<std::uint8_t> m_q_cur;
		state_var<std::uint8_t> m_q_new;
		state_var<netlist_time_ext> m_q_t;
		// QD0 and QA1 as last pushed
		state_var<std::uint8_t> m_s_new;
		state_var<std::uint8_t> m_a0_new;
		state_container<std::array<netlist_time_ext::internal_type, ENT_CAP>> m_ent_t;
		state_container<std::array<std::uint8_t, ENT_CAP>> m_ent_k;
		state_container<std::array<std::uint8_t, ENT_CAP>> m_ent_v;
		state_var<std::uint8_t> m_nent;

		// the PROM as seen at the time of the last re-read
		state_var<std::uint8_t> m_k2_strobe;
		state_var<std::uint8_t> m_k2_a0;
		state_var<std::uint8_t> m_k2_addr;
		state_var<std::uint8_t> m_k2_last_O;
		state_var<std::uint8_t> m_k2_last_strobe;
		state_var<std::uint8_t> m_addr_new;

		// O1..O8 as last pushed and as delivered, the delay output likewise
		state_var<std::uint8_t> m_o_cur;
		state_var<std::uint8_t> m_o_new;
		state_container<std::array<netlist_time_ext::internal_type, 8>> m_o_t;
		state_var<bool> m_o1_done;
		state_var<std::uint8_t> m_c_cur;
		state_var<std::uint8_t> m_c_new;
		state_var<netlist_time_ext> m_c_t;

		// the multiplexer
		state_var<std::uint8_t> m_sel;

		// what the next clock edge has to advance
		state_var<netlist_time_ext> m_next_due;
		state_var<bool> m_due;

		// the clock edges skipped while the window strobe is high: m_t_edge
		// is the time of the last edge processed, live or replayed, and
		// m_period the clock period once it is known to be periodic
		state_var<bool> m_skip;
		state_var<netlist_time_ext> m_t_edge;
		state_var<netlist_time_ext> m_period;
		state_var<bool> m_period_ok;
		state_var<netlist_time_ext> m_tc_at;

		// the parameters as times
		netlist_time m_t_cap;
		netlist_time m_t_clk_delay;
		netlist_time m_t_clk_high;

		nld_power_pins m_power_pins;
	};

} // anonymous namespace
} // namespace netlist::devices

namespace atari_ttl {

void register_carser(netlist::nlparse_t &setup)
{
	const pstring name(CAR_SERIALIZER);
	if (!setup.factory().exists(name))
		setup.factory().add<netlist::devices::NETLIB_NAME(carser)>(
			name, netlist::factory::properties("", PSOURCELOC()));
}

} // namespace atari_ttl
