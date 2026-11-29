// license:BSD-3-Clause
// copyright-holders:Andrei I. Holub
/*
 * nld_9316_chain.hxx
 *
 *  DM9316 x3: three DM9316 synchronous 4-bit counters in the ripple-carry
 *  cascade used for the Indy 4 car position divider, fused into a single
 *  device:
 *
 *      H3 (ENP = ENT = VCC, loads A..D)
 *          RC --> J2.ENP        J2 (ENT = VCC, loads LOAD1)
 *          RC --> H2.ENP            RC --> H2.ENT
 *                                   H2 (loads LOAD2)
 *      /LOAD and /CLR common to all three.
 *
 *  The device is event-exact against the three discrete TTL_9316: every
 *  output change carries the same value at the same time as the net push
 *  of the chip it replaces, and simultaneous changes are delivered in the
 *  same order. Three properties of the discrete chain have to be kept:
 *
 *  - Queue entries of equal time are processed last-in first-out. On the
 *    clock net J2's clock handler runs before H3's, so at a count
 *    rollover H3.QD (the strobe of the sprite ROM) is delivered before
 *    J2.QA (its address bit A0) and the ROM latches the old address.
 *
 *  - H2's ripple carry is pushed twice around a carry: by H2's clock
 *    handler, with the J2 carry latched before the edge, for +27 ns, and
 *    again for +54 ns once the new J2 carry has reached H2.ENT. When the
 *    J2 carry changes on that edge the second push replaces the pending
 *    first one, so the +27 ns value is never delivered.
 *
 *  - On /CLR the chips are handled in the order H3, J2, H2, i.e. the
 *    reverse of the clock handler order.
 *
 *  Only outputs with external consumers are provided: H3 QA..QD, J2 QA
 *  and the three ripple carries.
 */

#include "nl_base.h"
#include "nl_factory.h"

namespace netlist::devices
{

	NETLIB_OBJECT(9316_x3)
	{
		NETLIB_CONSTRUCTOR(9316_x3)
		, m_CLK(*this, "CLK", NETLIB_DELEGATE(clk))
		, m_CLRQ(*this, "CLRQ", NETLIB_DELEGATE(clrq))
		, m_LOADQ(*this, "LOADQ", NETLIB_DELEGATE(loadq))
		, m_ABCD(*this, {"A", "B", "C", "D"}, NETLIB_DELEGATE(abcd))
		, m_Q0(*this, {"QA0", "QB0", "QC0", "QD0"})
		, m_QA1(*this, "QA1")
		, m_RC0(*this, "RC0")
		, m_RC1(*this, "RC1")
		, m_RC2(*this, "RC2")
		, m_cnt0(*this, "m_cnt0", 0)
		, m_cnt1(*this, "m_cnt1", 0)
		, m_cnt2(*this, "m_cnt2", 0)
		, m_abcd(*this, "m_abcd", 0)
		, m_power_pins(*this)
		{
		}

	private:
		// upper nibbles load the board's strap constants
		static constexpr const unsigned LOAD1 = 7;
		static constexpr const unsigned LOAD2 = 12;

		static constexpr netlist_time tLDCNT = NLTIME_FROM_NS(20);
		static constexpr netlist_time tRC     = NLTIME_FROM_NS(27);
		static constexpr netlist_time tCLR    = NLTIME_FROM_NS(36);

		NETLIB_RESETI()
		{
			m_CLK.set_state(logic_t::STATE_INP_LH);
			m_cnt0 = 0;
			m_cnt1 = 0;
			m_cnt2 = 0;
			m_abcd = 0;
		}

		// A chip counts on an edge only if its enables were high for that
		// edge. With the synchronous cascade that is exactly the carry
		// condition of the previous (pre-edge) counts.
		NETLIB_HANDLERI(clk)
		{
			const bool r0(m_cnt0 == 15);   // carries as delivered before this edge
			const bool r1(m_cnt1 == 15);
			unsigned n0, n1, n2;
			bool h2;
			if (m_LOADQ())
			{
				n0 = (m_cnt0 + 1) & 15;
				n1 = r0 ? ((m_cnt1 + 1) & 15) : m_cnt1;
				h2 = r0 && r1;
				n2 = h2 ? ((m_cnt2 + 1) & 15) : m_cnt2;
			}
			else
			{
				n0 = m_abcd & 15;
				n1 = LOAD1;
				n2 = LOAD2;
				h2 = true;
			}
			const bool rc0(n0 == 15);
			const bool rc1(n1 == 15);
			const bool rc2(rc1 && (n2 == 15));
			const bool rc2_clk(r1 && (n2 == 15));

			// Insertion order is the reverse of the delivery order of the
			// discrete chain: +27 ns RC0, RC1, RC2; +20 ns QD0..QA0, QA1.
			// rc2_clk is the push of H2's clock handler. It is a no-op
			// unless H2's clock is active, and then it is replaced by the
			// rc2 push whenever the two differ.
			if (!(h2 && (rc2_clk != rc2)))
				m_RC2.push(rc2_clk, tRC);
			if (rc2 != rc2_clk)
				m_RC2.push(rc2, tRC + tRC);
			m_RC1.push(rc1, tRC);
			m_RC0.push(rc0, tRC);
			m_QA1.push(n1 & 1, tLDCNT);
			m_Q0.push(n0, tLDCNT);

			m_cnt0 = n0;
			m_cnt1 = n1;
			m_cnt2 = n2;
		}

		NETLIB_HANDLERI(clrq)
		{
			if (!m_CLRQ())
			{
				// asynchronous clear
				m_CLK.inactivate();
				m_cnt0 = 0;
				m_cnt1 = 0;
				m_cnt2 = 0;
				m_RC0.push(0, tRC);
				m_RC1.push(0, tRC);
				m_RC2.push(0, tRC);
				m_Q0.push(0, tCLR);
				m_QA1.push(0, tCLR);
			}
			else
			{
				m_CLK.activate_lh();
			}
		}

		NETLIB_HANDLERI(loadq)
		{
			// sampled live at the clock edge
		}

		NETLIB_HANDLERI(abcd)
		{
			m_abcd = static_cast<unsigned>(m_ABCD());
		}

		logic_input_t m_CLK;
		logic_input_t m_CLRQ;
		logic_input_t m_LOADQ;
		object_array_t<logic_input_t, 4> m_ABCD;

		object_array_t<logic_output_t, 4> m_Q0;
		logic_output_t m_QA1;
		logic_output_t m_RC0;
		logic_output_t m_RC1;
		logic_output_t m_RC2;

		state_var<unsigned> m_cnt0;
		state_var<unsigned> m_cnt1;
		state_var<unsigned> m_cnt2;
		state_var<unsigned> m_abcd;
		nld_power_pins m_power_pins;
	};

} // namespace netlist::devices
