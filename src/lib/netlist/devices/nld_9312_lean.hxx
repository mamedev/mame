// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 * nld_9312_lean.hxx
 *
 *  DM9312: One of Eight Line Data Selectors Multiplexers, as a lean
 *  variant of the TTL_9312 truth table device for netlists which are
 *  too slow with the table device.
 *
 *          +--------------+
 *       D0 |1     ++    16| VCC
 *       D1 |2           15| Y
 *       D2 |3           14| YQ
 *       D3 |4    9312   13| C
 *       D4 |5           12| B
 *       D5 |6           11| A
 *       D6 |7           10| G
 *      GND |8            9| D7
 *          +--------------+
 *
 *  A is the least significant of the select inputs A..C, G is the strobe:
 *  Y is the data input selected by A..C while G is low, else 0, and YQ is
 *  the inverse of Y. Outputs and timings are those of the table device.
 *
 *  The table device deactivates its don't care inputs after each evaluation
 *  and activates them again before the next one, a dozen list operations
 *  per call, with a state dependent set of don't cares. This device tracks
 *  the active inputs in m_sel: only the strobe and, while it is low, the
 *  select inputs and the selected data input are active, so that a change
 *  of the selected data input costs the two output pushes only.
 *
 *  This is not a drop in replacement of TTL_9312. A passive input frees
 *  its driver to sleep, so the two devices keep different drivers awake
 *  and outputs of the surrounding logic can appear at other times. The
 *  netlist using it has to be verified against the table device, atari/
 *  nl_indy4 is frame by frame.
 */

#include "nl_base.h"

#include <algorithm>
#include <initializer_list>

namespace netlist::devices
{

	NETLIB_OBJECT(9312_lean)
	{
		NETLIB_CONSTRUCTOR(9312_lean)
		, m_D(*this, {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7"}, NETLIB_DELEGATE(do_data))
		, m_A(*this, "A", NETLIB_DELEGATE(do_select))
		, m_B(*this, "B", NETLIB_DELEGATE(do_select))
		, m_C(*this, "C", NETLIB_DELEGATE(do_select))
		, m_G(*this, "G", NETLIB_DELEGATE(do_select))
		, m_Y(*this, "Y")
		, m_YQ(*this, "YQ")
		, m_sel(*this, "m_sel", 0)
		, m_power_pins(*this)
		{
			// sleep while no input listens to an output, as the table device does
			m_activate = activate_delegate(&NETLIB_NAME(9312_lean)::incdec_active, this);
			set_hint_deactivate(true);
		}

	private:
		// the strobe is high: neither a select nor a data input is active
		static constexpr unsigned NONE = 8;
		// the active inputs are not tracked: after reset and asleep all of
		// them are passive
		static constexpr unsigned UNKNOWN = 9;

		NETLIB_RESETI()
		{
			int active_outputs = 0;
			m_sel = UNKNOWN;
			for (auto *q : {&m_Y, &m_YQ})
				if (q->has_net() && !q->net().core_terms_empty())
					active_outputs++;
			set_active_outputs(active_outputs);
		}

		// The startup of the netlist runs every delegate once, whatever the
		// state of the device is, so each delegate has to cope with any
		// state. Only the inputs the output depends on are kept active:
		// the strobe and, when it is low, the select inputs and the
		// selected data input.
		NETLIB_HANDLERI(do_select)
		{
			if (m_sel == UNKNOWN)
			{
				// first evaluation after reset or sleep: as the table
				// device, start with all inputs active and deactivate
				// the don't cares
				activate_inputs();
				const unsigned sel(selected());
				push_outputs(sel < NONE ? m_D[sel]() : 0);
				deactivate_ignored(sel);
				m_sel = sel;
				return;
			}
			if (m_G())
			{
				// the strobe is high: the select inputs are don't care
				if (m_sel != NONE)
				{
					// the strobe went high
					push_outputs(0);
					m_C.inactivate();
					m_B.inactivate();
					m_A.inactivate();
					m_D[m_sel].inactivate();
					m_sel = NONE;
				}
				return;
			}
			if (m_sel == NONE)
			{
				// the strobe went low
				m_C.activate();
				m_B.activate();
				m_A.activate();
				const unsigned sel(selected());
				m_D[sel].activate();
				push_outputs(m_D[sel]());
				m_sel = sel;
				return;
			}
			const unsigned sel(selected());
			if (sel != m_sel)
			{
				// activate before the input is read: a passive input may
				// have a pending update which is applied on activation
				m_D[sel].activate();
				push_outputs(m_D[sel]());
				m_D[m_sel].inactivate();
				m_sel = sel;
			}
		}

		NETLIB_HANDLERI(do_data)
		{
			if (m_sel == UNKNOWN)
				do_select();
			else if (m_sel < NONE)
				push_outputs(m_D[m_sel]());
		}

		void incdec_active(bool a) noexcept
		{
			if (a)
				inc_active();
			else
				dec_active();
		}

		// An input listens to an output again. As on a cold start, the
		// outputs appear after the latest time an input is scheduled at.
		void inc_active() noexcept
		{
			const netlist_time_ext mt(activate_inputs());
			const unsigned sel(selected());
			const netlist_sig_t y(sel < NONE ? m_D[sel]() : 0);
			m_Y.set_Q_time(y, mt + NLTIME_FROM_NS(33));
			m_YQ.set_Q_time(1 - y, mt + (m_G() ? NLTIME_FROM_NS(19) : NLTIME_FROM_NS(28)));
			deactivate_ignored(sel);
			m_sel = sel;
		}

		// no input listens to the outputs any more
		void dec_active() noexcept
		{
			for (auto *i : {&m_C, &m_B, &m_A, &m_G})
				i->inactivate();
			for (auto &d : m_D)
				d.inactivate();
			m_sel = UNKNOWN;
		}

		unsigned selected() const noexcept
		{
			return m_G() ? NONE : (m_A() | (m_B() << 1) | (m_C() << 2));
		}

		void push_outputs(netlist_sig_t y)
		{
			m_Y.push(y, NLTIME_FROM_NS(33));
			m_YQ.push(1 - y, m_G() ? NLTIME_FROM_NS(19) : NLTIME_FROM_NS(28));
		}

		// activates all inputs, returns the latest time an input is scheduled at
		netlist_time_ext activate_inputs() noexcept
		{
			netlist_time_ext mt(netlist_time_ext::zero());
			auto activate = [&mt](logic_input_t &i)
			{
				i.activate();
				mt = std::max(i.net().next_scheduled_time(), mt);
			};
			for (auto *i : {&m_C, &m_B, &m_A, &m_G})
				activate(*i);
			for (auto &d : m_D)
				activate(d);
			return mt;
		}

		// the output does not depend on these inputs
		void deactivate_ignored(unsigned sel) noexcept
		{
			if (sel == NONE)
			{
				m_C.inactivate();
				m_B.inactivate();
				m_A.inactivate();
			}
			for (unsigned i = 0; i < NONE; i++)
				if (i != sel)
					m_D[i].inactivate();
		}

		object_array_t<logic_input_t, 8> m_D;
		logic_input_t m_A;
		logic_input_t m_B;
		logic_input_t m_C;
		logic_input_t m_G;

		logic_output_t m_Y;
		logic_output_t m_YQ;

		// the active data input, NONE or UNKNOWN
		state_var<unsigned> m_sel;

		nld_power_pins m_power_pins;
	};

} // namespace netlist::devices
