// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/**
 * nld_9316_ser.hxx
 *
 *  DM9316 x3 position counter with the sprite serializer of an Atari
 *  Indy 4 car board behind it; the Crash 'n Score board has the same circuit.
 *
 *  H3/J2/H2 count up to 0xFFF. Only RC0/RC2 reach the board logic; the
 *  other outputs feed the pixel stream of the car:
 *
 *      QD0       -> K2 82S115 STROBE   (high: transparent, low: hold)
 *      QA1       -> K2 A0
 *      QA0..QC0  -> L2 DM9312 select A..C
 *      K2 O1     --CAP_DELAY--> L2 D0
 *      K2 O2..O8 ----------> L2 D1..D7
 *      G         ----------> L2 G (car window)
 *      Y, YQ     ----------> L2 Y, YQ
 *
 *  The four boards count 57 million times per second, but the window
 *  strobe G only lets the last sixteen counts of a line through to the
 *  picture. The device keeps the state of the chips with absolute
 *  timestamps and spends time on a count only when it can reach the
 *  picture:
 *
 *  - While G is high the outputs of the multiplexer are 0. The changes
 *    of the PROM inputs are booked in a short list and the PROM is read
 *    lazily, in time order, its output changes stamped with the times
 *    they have in the discrete circuit. What is not due to be delivered
 *    when it is booked is advanced by the next clock edge, or when the
 *    window opens.
 *  - After the load at the end of the window the clock is not listened
 *    to up to the edge which counts to 0xFF0: a timer skips the count
 *    cycles in between, whole ones in one go. An input which changes
 *    earlier wakes the device by its handler and the edges since are
 *    replayed. A clock net without any listener does not keep the
 *    transitions pushed in that time, so the edge the clock was about
 *    to deliver when the device woke up between two edges can go
 *    missing: a second timer (TG, wired to TG_I) guards that edge and
 *    counts it if the clock did not deliver it.
 *  - While G is low a timer net (T_I, wired to T) delivers every change
 *    of the select inputs, of the PROM inputs and of the PROM and delay
 *    outputs at its timestamp.
 *
 *  The outputs are event-exact against the discrete chips, except for
 *  the pulses of RC0 between the windows: H1, the NAND of RC0 and RC2,
 *  does not change its output on them. The device does not sleep: its
 *  timer nets always have a listener.
 *
 *  CLRQ clears the first chip and CLRQ2 the other two. The Indy 4 board
 *  clears all three with one signal; the Crash 'n Score car II board
 *  clears the first chip with car I and the other two with car II.
 *
 *  The timing constants are those of the discrete models: counter
 *  20/27/36 ns, PROM 2 ns on a strobe edge and 40 ns on an address
 *  change, delay CAP_DELAY (12 ns on Indy 4), multiplexer Y 33 ns and YQ 19/28 ns.
 *
 *  CLK_DELAY (ns) is the propagation of the gate chain the netlist saves:
 *  the counting edge lies that long after the rising edge delivered to
 *  CLK, and shorter than the clock period. The timer TC (wired to TC_I)
 *  processes the edge at its time. CLK_HIGH (ns) makes CLKQ the clock of
 *  the pixel flip-flop behind the chain, high from the counting edge for
 *  that long; the timer TF (wired to TF_I) ends the pulse.
 */

#ifndef NLDEV_9316_SER_HXX_
#define NLDEV_9316_SER_HXX_

#include "nl_base.h"
#include "nl_factory.h"

#include <algorithm>
#include <array>

namespace netlist::devices
{

	NETLIB_OBJECT(9316_ser)
	{
		NETLIB_CONSTRUCTOR(9316_ser)
		, m_CLK(*this, "CLK", NETLIB_DELEGATE(clk))
		, m_CLRQ(*this, "CLRQ", NETLIB_DELEGATE(clrq))
		, m_CLRQ2(*this, "CLRQ2", NETLIB_DELEGATE(clrq2))
		, m_LOADQ(*this, "LOADQ", NETLIB_DELEGATE(loadq))
		, m_ABCD(*this, {"A", "B", "C", "D"}, NETLIB_DELEGATE(abcd))
		, m_A1_8(*this, {"A1", "A2", "A3", "A4", "A5", "A6", "A7", "A8"}, NETLIB_DELEGATE(addr))
		, m_G(*this, "G", NETLIB_DELEGATE(g))
		, m_RC0(*this, "RC0")
		, m_RC1(*this, "RC1")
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
		, m_CAP_DELAY(*this, "CAP_DELAY", 12.0)
		, m_CLK_DELAY(*this, "CLK_DELAY", 0.0)
		, m_CLK_HIGH(*this, "CLK_HIGH", 0.0)
		, m_cnt0(*this, "m_cnt0", 0U)
		, m_cnt1(*this, "m_cnt1", 0U)
		, m_cnt2(*this, "m_cnt2", 0U)
		, m_abcd(*this, "m_abcd", 0U)
		, m_q_cur(*this, "m_q_cur", 0U)
		, m_q_new(*this, "m_q_new", 0U)
		, m_q_t(*this, "m_q_t", netlist_time_ext())
		, m_s_new(*this, "m_s_new", 0U)
		, m_a0_new(*this, "m_a0_new", 0U)
		, m_ent_t(*this, "m_ent_t", netlist_time_ext())
		, m_ent_k(*this, "m_ent_k", static_cast<std::uint8_t>(0))
		, m_ent_v(*this, "m_ent_v", static_cast<std::uint8_t>(0))
		, m_nent(*this, "m_nent", 0U)
		, m_k2_strobe(*this, "m_k2_strobe", 0U)
		, m_k2_a0(*this, "m_k2_a0", 0U)
		, m_k2_addr(*this, "m_k2_addr", 0U)
		, m_k2_last_O(*this, "m_k2_last_O", 0U)
		, m_k2_last_strobe(*this, "m_k2_last_strobe", 0U)
		, m_addr_new(*this, "m_addr_new", 0U)
		, m_o_cur(*this, "m_o_cur", 0U)
		, m_o_new(*this, "m_o_new", 0U)
		, m_o_t(*this, "m_o_t", netlist_time_ext())
		, m_o1_done(*this, "m_o1_done", true)
		, m_c_cur(*this, "m_c_cur", 0U)
		, m_c_new(*this, "m_c_new", 0U)
		, m_c_t(*this, "m_c_t", netlist_time_ext())
		, m_sel(*this, "m_sel", UNKNOWN)
		, m_next_due(*this, "m_next_due", netlist_time_ext())
		, m_due(*this, "m_due", false)
		, m_skip(*this, "m_skip", false)
		, m_t_edge(*this, "m_t_edge", netlist_time_ext())
		, m_period(*this, "m_period", netlist_time_ext())
		, m_period_ok(*this, "m_period_ok", false)
		, m_tc_at(*this, "m_tc_at", netlist_time_ext())
		, m_power_pins(*this)
		{
		}

	private:
		// upper nibbles load the board's strap constants
		static constexpr const unsigned LOAD1 = 7;
		static constexpr const unsigned LOAD2 = 12;

		// multiplexer state, as TTL_9312_LEAN
		static constexpr const unsigned NONE    = 8;
		static constexpr const unsigned UNKNOWN = 9;

		// deferred PROM input changes
		static constexpr const unsigned ENT_CAP    = 8;
		static constexpr const unsigned ENT_STROBE = 0;
		static constexpr const unsigned ENT_A0     = 1;
		static constexpr const unsigned ENT_ADDR   = 2;

		static constexpr netlist_time tLDCNT = NLTIME_FROM_NS(20);
		static constexpr netlist_time tRC     = NLTIME_FROM_NS(27);
		static constexpr netlist_time tCLR    = NLTIME_FROM_NS(36);

		static constexpr netlist_time tK2_EDGE = NLTIME_FROM_NS(2);
		static constexpr netlist_time tK2_ADDR = NLTIME_FROM_NS(40);

		static constexpr netlist_time tY      = NLTIME_FROM_NS(33);
		static constexpr netlist_time tYQ_OFF = NLTIME_FROM_NS(19);
		static constexpr netlist_time tYQ_ON  = NLTIME_FROM_NS(28);

		static netlist_time ns_time(nl_fptype ns) noexcept
		{
			return netlist_time::from_fp(ns * nlconst::magic(1e-9));
		}

		NETLIB_RESETI()
		{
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
				t = netlist_time_ext();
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

			// the timer nets have to be wired
			for (auto *t : {&m_T, &m_TS, &m_TG})
				if (!t->has_net() || t->net().core_terms_empty())
					plib::terminate("TTL_9316_SER: timer nets are not wired\n");
			for (auto *t : {&m_TC, &m_TF})
				if (((t == &m_TC) ? m_CLK_DELAY() : m_CLK_HIGH()) != 0.0
					&& (!t->has_net() || t->net().core_terms_empty()))
					plib::terminate("TTL_9316_SER: timer nets are not wired\n");
		}

		// A chip counts on an edge only if its enables were high for that
		// edge. With the synchronous cascade that is exactly the carry
		// condition of the previous (pre-edge) counts.
		NETLIB_HANDLERI(clk)
		{
			if (m_CLK_DELAY() != 0.0)
			{
				// the counting edge lies behind the gate chain
				m_tc_at = exec().time() + ns_time(m_CLK_DELAY());
				arm(m_TC, m_tc_at);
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
			// a cleared first chip does not listen to the clock
			if (m_CLK.is_state(logic_t::STATE_INP_LH) && (m_t_edge.var() < now))
				live_edge(now);
		}

		// CLKQ, the clock of the pixel flip-flop, goes back to low
		NETLIB_HANDLERI(ev_tf)
		{
			m_CLKQ.push(0, netlist_time::zero());
		}

		// One rising clock edge, delivered by the clock or by the guard timer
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
			// the pixel flip-flop's clock behind the chain
			if (m_CLK_HIGH() != 0.0)
			{
				m_CLKQ.push(1, netlist_time::zero());
				arm(m_TF, now + ns_time(m_CLK_HIGH()));
			}
		}

		// The first chip: while it is cleared the clock is not listened to,
		// the other chips cannot count without RC0 and keep their count.
		NETLIB_HANDLERI(clrq)
		{
			if (m_skip)
				wake_at(exec().time(), m_LOADQ());
			if (!m_CLRQ())
			{
				// asynchronous clear
				const netlist_time_ext now(exec().time());
				m_CLK.inactivate();
				m_cnt0 = 0;
				m_RC0.push(0, tRC);
				push_count(0, static_cast<unsigned>(m_cnt1), now, tCLR, true);
			}
			else
			{
				m_CLK.activate_lh();
			}
		}

		// The second and the third chip
		NETLIB_HANDLERI(clrq2)
		{
			if (m_skip)
				wake_at(exec().time(), m_LOADQ());
			if (!m_CLRQ2())
			{
				// asynchronous clear
				const netlist_time_ext now(exec().time());
				m_cnt1 = 0;
				m_cnt2 = 0;
				m_RC1.push(0, tRC);
				m_RC2.push(0, tRC);
				push_count(static_cast<unsigned>(m_cnt0), 0, now, tCLR, true);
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
			m_abcd = static_cast<unsigned>(m_ABCD());
		}

		// A1..A8 of the PROM
		NETLIB_HANDLERI(addr)
		{
			unsigned a = 0;
			for (std::size_t i = 0; i < 8; i++)
				a |= (m_A1_8[i]() << i);
			if (a == m_addr_new)
				return;
			m_addr_new = a;
			if (m_skip)
			{
				// booked ahead of the replay: the list keeps the changes
				// in the order of their times
				book(exec().time(), ENT_ADDR, static_cast<std::uint8_t>(a));
				return;
			}
			add_entry(exec().time(), ENT_ADDR, static_cast<std::uint8_t>(a));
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
			// device which is cleared does not listen to the clock.
			if (m_CLK.is_state(logic_t::STATE_INP_LH) && (m_t_edge.var() < now)
				&& ((m_CLK_DELAY() != 0.0) ? (m_tc_at.var() != now)
					: (m_CLK.net().next_scheduled_time() == now)))
				live_edge(now);
		}

		// Listen to the clock again after a span of skipped edges. The edges
		// up to now are replayed, whole count cycles in one go. An edge at
		// now is processed here as well; clk() ignores it if the clock
		// delivers it once more.
		void wake_at(netlist_time_ext now, bool ldq) noexcept
		{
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
					const bool to_now(at_edge && (t + cycle == now));
					if (m_cnt0 == 0 && !(m_cnt1 == 14 && m_cnt2 == 15)
						&& (to_now || (t + cycle <= last)))
					{
						// A whole count cycle: t is its first edge, which
						// booked the input changes of the cycle. Only the
						// eighth edge changes an input of the PROM, the
						// others just count.
						m_s_new = 1;
						book(t + period * 8 + tLDCNT, ENT_STROBE, 1);
						m_cnt0 = 15;
						if (to_now)
							t = now - period;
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
					t = now;
				}
			}
			m_skip = false;
			m_t_edge = t;
			if (!m_skip)
				m_CLK.activate_lh();
			// woken between two edges: guard the next one
			if (t < now && m_period.var() != netlist_time_ext())
				arm(m_TG, t + m_period.var());
		}

		// One rising clock edge: the three chips count, or they load. The
		// load input of the chain is the NAND of RC0 and RC2 (H1), which is
		// low for the clock edge after a count of 0xFFF. A replayed edge
		// lies between the windows: the ripple carries do not change on it
		// and nothing is scheduled.
		void edge(netlist_time_ext now, bool live, bool ldq) noexcept
		{
			if (m_due && now >= m_next_due.var())
				sync(now);

			const bool r0(m_cnt0 == 15);
			const bool r1(m_cnt1 == 15);
			unsigned n0, n1, n2;
			bool h2;
			if (ldq && !(r0 && r1 && m_cnt2 == 15))
			{
				const bool up(m_CLRQ2());
				n0 = (m_cnt0 + 1) & 15;
				n1 = (r0 && up) ? ((m_cnt1 + 1) & 15) : m_cnt1;
				h2 = r0 && r1;
				n2 = h2 ? ((m_cnt2 + 1) & 15) : m_cnt2;
			}
			else
			{
				n0 = m_abcd & 15;
				// a cleared chip does not load
				const bool up(m_CLRQ2());
				n1 = up ? LOAD1 : 0;
				n2 = up ? LOAD2 : 0;
				h2 = true;
			}
			m_cnt0 = n0;
			m_cnt1 = n1;
			m_cnt2 = n2;
			push_count(n0, n1, now, tLDCNT, live);

			if (!live)
				return;

			const bool rc0(n0 == 15);
			const bool rc1(n1 == 15);
			const bool rc2(rc1 && (n2 == 15));
			const bool rc2_clk(r1 && (n2 == 15));

			// Insertion order is the reverse of the delivery order of the
			// discrete chain: +27 ns RC0, RC1, RC2. rc2_clk is the push of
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
			m_RC1.push(rc1, tRC);
			m_RC0.push(rc0, tRC);
			maybe_sleep(now, n0, n1, n2);
			// the select lines change at m_q_t
			rearm();
		}

		// While the window strobe is high the multiplexer outputs 0, and it
		// can only go low while RC2 is high: the last sixteen counts of a
		// line, from the edge which counts to 0xFF0. Up to that edge nothing
		// reaches the picture, so the clock is not listened to: a timer
		// wakes the device up at the edge, an input which changes earlier
		// by its handler. The edge is only predictable while the second and
		// the third chip count; while they are cleared the clock is heard.
		void maybe_sleep(netlist_time_ext now, unsigned n0, unsigned n1,
			unsigned n2) noexcept
		{
			// the count cycles up to the edge which counts to 0xFF0
			const unsigned cycles((((15 - n2) & 15) << 4) + ((15 - n1) & 15));
			if (!m_period_ok || n0 != 0 || cycles == 0 || !m_G() || !m_CLRQ2())
				return;
			const netlist_time_ext wake(now + m_period.var() * (16 * cycles));
			// a delivery which is booked for earlier is not postponed
			for (auto *t : {&m_T, &m_TS})
				if (t->net().is_queued() && t->net().next_scheduled_time() <= wake)
					return;
			m_skip = true;
			m_CLK.inactivate();
			arm(m_TS, wake);
		}

		// The count outputs change at now + d: the select bits of the
		// multiplexer, strobe and A0 of the PROM
		void push_count(unsigned n0, unsigned n1, netlist_time_ext now,
			netlist_time d, bool live) noexcept
		{
			const netlist_time_ext t(now + d);
			m_q_new = n0;
			m_q_t = t;
			const unsigned s((n0 >> 3) & 1U);
			if (s != m_s_new)
			{
				m_s_new = s;
				if (live)
					add_entry(t, ENT_STROBE, static_cast<std::uint8_t>(s));
				else
					book(t, ENT_STROBE, static_cast<std::uint8_t>(s));
			}
			const unsigned a0(n1 & 1U);
			if (a0 != m_a0_new)
			{
				m_a0_new = a0;
				if (live)
					add_entry(t, ENT_A0, static_cast<std::uint8_t>(a0));
				else
					book(t, ENT_A0, static_cast<std::uint8_t>(a0));
			}
		}

		// Strobe, A0 and A1..A8 of the PROM are always listened to: their
		// changes are booked in time order and the PROM is re-read when
		// they are due, by the timer while the window is open and lazily
		// otherwise.
		void add_entry(netlist_time_ext t, unsigned kind, std::uint8_t v) noexcept
		{
			book(t, kind, v);
			if (t <= exec().time())
			{
				if (listening())
					l2_select();
				else
					sync(exec().time());
			}
			else
				rearm();
		}

		// Put a change of a PROM input into the list
		void book(netlist_time_ext t, unsigned kind, std::uint8_t v) noexcept
		{
			if (m_nent >= ENT_CAP)
				k2_entry();
			unsigned i(m_nent);
			while (i > 0 && m_ent_t[i - 1] > t)
				i--;
			for (unsigned j(m_nent); j > i; j--)
			{
				m_ent_t[j] = m_ent_t[j - 1];
				m_ent_k[j] = m_ent_k[j - 1];
				m_ent_v[j] = m_ent_v[j - 1];
			}
			m_ent_t[i] = t;
			m_ent_k[i] = static_cast<std::uint8_t>(kind);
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
				const bool e(m_nent > 0 && m_ent_t[0] <= now);
				const bool o(!m_o1_done && m_o_t[0] <= now);
				if (o && (!e || m_o_t[0] < m_ent_t[0]))
					deliver_o1();
				else if (e)
					k2_entry();
				else
					break;
			}
			m_due = false;
			if (m_nent > 0)
				set_due(m_ent_t[0]);
			if (!m_o1_done)
				set_due(m_o_t[0]);
		}

		void k2_entry() noexcept
		{
			netlist_time_ext t(m_ent_t[0]);
			const unsigned kind(m_ent_k[0]);
			const unsigned v(m_ent_v[0]);
			m_nent--;
			for (unsigned i = 0; i < m_nent; i++)
			{
				m_ent_t[i] = m_ent_t[i + 1];
				m_ent_k[i] = m_ent_k[i + 1];
				m_ent_v[i] = m_ent_v[i + 1];
			}
			if (kind == ENT_STROBE)
				m_k2_strobe = v;
			else if (kind == ENT_A0)
				m_k2_a0 = v;
			else
				m_k2_addr = v;

			// PROM_82S115: transparent while the strobe is high, holding
			// the last byte while it is low. An output changes 2 ns after
			// a strobe edge and 40 ns after an address change. A push
			// replaces one which is still pending, as on a net.
			const unsigned o(m_k2_strobe ? m_ROM[m_k2_a0 | (m_k2_addr << 1)]
										 : static_cast<unsigned>(m_k2_last_O));
			t += (m_k2_strobe != m_k2_last_strobe) ? tK2_EDGE : tK2_ADDR;
			m_k2_last_strobe = m_k2_strobe;
			m_k2_last_O = o;
			for (unsigned i = 0; i < 8; i++)
			{
				const unsigned b((o >> i) & 1U);
				if (b == ((m_o_new >> i) & 1U))
					continue;
				m_o_new = (m_o_new & ~(1U << i)) | (b << i);
				m_o_t[i] = t;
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
			m_c_t = m_o_t[0] + NLTIME_FROM_NS(static_cast<unsigned>(m_CAP_DELAY()));
		}

		// first evaluation after reset
		void first_eval() noexcept
		{
			sync(exec().time());
			const unsigned sel(m_G() ? NONE : selected());
			push_y(sel < NONE ? d_val(sel) : 0);
			m_sel = sel;
			rearm();
		}

		// The window is open: the outputs of the multiplexer follow its
		// inputs and a change of an input has to be delivered on time.
		bool listening() noexcept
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
			for (unsigned i = 1; i < NONE; i++)
			{
				if ((((m_o_cur ^ m_o_new) >> i) & 1U) && (m_o_t[i] <= now))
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

		// TTL_9312_LEAN: while the strobe is high the outputs are 0, else
		// they follow the input selected by QA0..QC0
		void l2_out() noexcept
		{
			if (m_G())
			{
				// the strobe is high: the outputs are 0
				if (m_sel != NONE)
				{
					push_y(0);
					m_sel = NONE;
				}
				return;
			}
			const unsigned sel(m_q_cur & 7);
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

		netlist_sig_t d_val(unsigned i) const noexcept
		{
			return (i == 0) ? static_cast<netlist_sig_t>(m_c_cur) : ((m_o_cur >> i) & 1U);
		}

		// TTL_9312_LEAN: Y 33 ns, YQ 19 ns disabled and 28 ns enabled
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
				add(m_ent_t[0]);
			if (!m_o1_done)
				add(m_o_t[0]);
			if ((m_sel >= 1) && (((m_o_cur ^ m_o_new) >> m_sel) & 1U))
				add(m_o_t[m_sel]);
			if ((m_sel == 0) && (m_c_cur != m_c_new))
				add(m_c_t);
			if (m_q_cur != m_q_new)
				add(m_q_t);
			if (any)
				arm(m_T, due);
		}

		// Schedule the handler of a timer net at a time in the future. An
		// earlier request wins: its handler delivers everything which is
		// due then and rearms. The net is toggled, so the event is also
		// delivered if it replaces one which is still queued.
		void arm(logic_output_t &t, netlist_time_ext at) noexcept
		{
			// the net belongs to the output
			auto &net(const_cast<logic_net_t &>(t.net()));
			if (net.is_queued() && net.next_scheduled_time() <= at)
				return;
			gsl_Expects(at > exec().time());
			net.toggle_and_push_to_queue(netlist_time::from_raw(
				static_cast<netlist_time::internal_type>(
					(at - exec().time()).as_raw())));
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
		unsigned selected() noexcept
		{
			const netlist_time_ext now(exec().time());
			if (m_q_cur != m_q_new && m_q_t <= now)
				m_q_cur = m_q_new;
			settle(now);
			return m_q_cur & 7;
		}

		logic_input_t m_CLK;
		logic_input_t m_CLRQ;
		logic_input_t m_CLRQ2;
		logic_input_t m_LOADQ;
		object_array_t<logic_input_t, 4> m_ABCD;
		object_array_t<logic_input_t, 8> m_A1_8;
		logic_input_t m_G;

		logic_output_t m_RC0;
		logic_output_t m_RC1;
		logic_output_t m_RC2;
		logic_output_t m_Y;
		logic_output_t m_YQ;
		logic_output_t m_CLKQ;

		logic_output_t m_T;
		logic_input_t  m_T_I;
		logic_output_t m_TS;
		logic_input_t  m_TS_I;
		logic_output_t m_TG;
		logic_input_t  m_TG_I;
		logic_output_t m_TC;
		logic_input_t  m_TC_I;
		logic_output_t m_TF;
		logic_input_t  m_TF_I;

		param_rom_t<std::uint8_t, 9, 8> m_ROM;
		param_fp_t m_CAP_DELAY;
		param_fp_t m_CLK_DELAY;
		param_fp_t m_CLK_HIGH;

		state_var<unsigned> m_cnt0;
		state_var<unsigned> m_cnt1;
		state_var<unsigned> m_cnt2;
		state_var<unsigned> m_abcd;

		// QA0..QC0 as last pushed, and the value the select inputs have
		state_var<unsigned> m_q_cur;
		state_var<unsigned> m_q_new;
		state_var<netlist_time_ext> m_q_t;
		// QD0 and QA1 as last pushed
		state_var<unsigned> m_s_new;
		state_var<unsigned> m_a0_new;
		state_container<std::array<netlist_time_ext, ENT_CAP>> m_ent_t;
		state_container<std::array<std::uint8_t, ENT_CAP>> m_ent_k;
		state_container<std::array<std::uint8_t, ENT_CAP>> m_ent_v;
		state_var<unsigned> m_nent;

		// the PROM as seen at the time of the last re-read
		state_var<unsigned> m_k2_strobe;
		state_var<unsigned> m_k2_a0;
		state_var<unsigned> m_k2_addr;
		state_var<unsigned> m_k2_last_O;
		state_var<unsigned> m_k2_last_strobe;
		state_var<unsigned> m_addr_new;

		// O1..O8 as last pushed and as delivered, the delay output likewise
		state_var<unsigned> m_o_cur;
		state_var<unsigned> m_o_new;
		state_container<std::array<netlist_time_ext, 8>> m_o_t;
		state_var<bool> m_o1_done;
		state_var<unsigned> m_c_cur;
		state_var<unsigned> m_c_new;
		state_var<netlist_time_ext> m_c_t;

		// the multiplexer
		state_var<unsigned> m_sel;

		// what the next clock edge has to advance
		state_var<netlist_time_ext> m_next_due;
		state_var<bool> m_due;

		// the clock edges skipped while the window strobe is high: m_t_edge
		// is the time of the last edge processed, live or replayed, and
		// m_period the clock period once it is known to be periodic
		state_var<bool>             m_skip;
		state_var<netlist_time_ext> m_t_edge;
		state_var<netlist_time_ext> m_period;
		state_var<bool>             m_period_ok;
		state_var<netlist_time_ext> m_tc_at;

		nld_power_pins m_power_pins;
	};

} // namespace netlist::devices

#endif // NLDEV_9316_SER_HXX_
