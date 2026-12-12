// license:BSD-3-Clause
// copyright-holders:R. Belmont
/***************************************************************************

    Motorola M68HC05 synchronous serial interface (SSI)
	Emulation by R. Belmont

	This has many similarities to the SPI module implemented in other HC05s but
	the differences are numerous enough that a separate implementation is cleaner.

    TODO: slave mode (this code will logerror() if it's used).

***************************************************************************/

#include "emu.h"
#include "m68hc05_ssi.h"

#define LOG_SSI     (1U << 1)

#define VERBOSE 	(0)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(M68HC05_SSI, m68hc05_ssi_device, "m68hc05_ssi", "Motorola M68HC05 SSI")


m68hc05_ssi_device::m68hc05_ssi_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, M68HC05_SSI, tag, owner, clock),
	m_sck_cb(*this),
	m_sdio_cb(*this),
	m_sdio_in_cb(*this, 1),
	m_tipl_in_cb(*this, 1),
	m_irq_cb(*this),
	m_timer(nullptr),
	m_scr(SCR_CPOL),
	m_ssr(0x00), m_ssr_seen(0x00),
	m_sdr(0x00),
	m_half_clocks(0),
	m_busy(false),
	m_irq_state(false),
	m_sck(1),
	m_sdio(1)
{
}


void m68hc05_ssi_device::map(address_map &map)
{
	map(0x0, 0x0).rw(FUNC(m68hc05_ssi_device::scr_r), FUNC(m68hc05_ssi_device::scr_w));
	map(0x1, 0x1).r(FUNC(m68hc05_ssi_device::ssr_r));
	map(0x2, 0x2).rw(FUNC(m68hc05_ssi_device::sdr_r), FUNC(m68hc05_ssi_device::sdr_w));
}


void m68hc05_ssi_device::device_start()
{
	m_timer = timer_alloc(FUNC(m68hc05_ssi_device::tick), this);

	save_item(NAME(m_scr));
	save_item(NAME(m_ssr));
	save_item(NAME(m_ssr_seen));
	save_item(NAME(m_sdr));
	save_item(NAME(m_half_clocks));
	save_item(NAME(m_busy));
	save_item(NAME(m_irq_state));
	save_item(NAME(m_sck));
	save_item(NAME(m_sdio));
}

void m68hc05_ssi_device::device_reset()
{
	// 12.4: reset clears SCR except CPOL and clears SSR; SDR is unknown
	m_scr = SCR_CPOL;
	m_ssr = 0x00;
	m_ssr_seen = 0x00;

	m_busy = false;
	m_timer->adjust(attotime::never);
	m_sck = 1;

	m_irq_state = false;
	m_irq_cb(0);
}


u8 m68hc05_ssi_device::scr_r()
{
	return m_scr;
}

void m68hc05_ssi_device::scr_w(u8 data)
{
	if ((data & SCR_SE) && !(data & SCR_MSTR) && !machine().side_effects_disabled())
	{
		logerror("%s: SSI slave mode selected, not yet implemented\n", machine().describe_context());
	}

	// clearing SE or MSTR aborts a transfer in progress
	m_scr = data;
	if (!enabled() || !(m_scr & SCR_MSTR))
	{
		abort_transfer();
	}
	update_pins();
	update_irq();
}

u8 m68hc05_ssi_device::ssr_r()
{
	if (!machine().side_effects_disabled())
	{
		m_ssr_seen = m_ssr;
	}
	return m_ssr;
}

u8 m68hc05_ssi_device::sdr_r()
{
	if (!machine().side_effects_disabled())
	{
		acknowledge();
	}
	return m_sdr;
}

void m68hc05_ssi_device::sdr_w(u8 data)
{
	if (machine().side_effects_disabled())
	{
		m_sdr = data;
		return;
	}

	acknowledge();

	// 12.4.3: writes during a transfer are masked
	if (m_busy)
	{
		LOGMASKED(LOG_SSI, "%s: write SDR %02X during transfer, data collision\n", machine().describe_context(), data);
		m_ssr |= SSR_DCOL;
		return;
	}

	// 12.4.2: SF must be clear before a master can start a transfer
	m_sdr = data;
	if (enabled() && (m_scr & SCR_MSTR) && !(m_ssr & SSR_SF))
	{
		LOGMASKED(LOG_SSI, "%s: start transfer %02X, SDIR %d\n", machine().describe_context(), data, BIT(m_scr, 2));
		m_busy = true;
		m_half_clocks = 0;

		// 12.3.2: with CPOL clear the first bit goes out before the first rising edge
		if (!cpol())
		{
			present_bit();
		}
		m_timer->adjust(half_period());
	}
}


TIMER_CALLBACK_MEMBER(m68hc05_ssi_device::tick)
{
	// 12.3.1: data is always captured on the rising edge of SCK and shifted out on the falling
	// one, so with CPOL set the transfer starts with a falling edge
	const u8 n = m_half_clocks++;
	const u8 bit = n >> 1;

	if (cpol() == BIT(n, 0))
	{
		// SDIO is sampled before the edge: the far end changes it after
		const int in = (m_scr & SCR_SDIR) ? m_sdio : (m_sdio_in_cb() ? 1 : 0);
		m_sdr = lsbf() ? ((m_sdr >> 1) | (in << 7)) : ((m_sdr << 1) | in);
		m_sck = 1;
		m_sck_cb(1);

		if (bit == 7)
		{
			// 12.4.2: SF sets and PB3 is latched into TIPL on the eighth rising edge
			m_ssr = (m_ssr & ~SSR_TIPL) | SSR_SF | (m_tipl_in_cb() ? SSR_TIPL : 0);
			m_ssr_seen &= ~SSR_SF;
			LOGMASKED(LOG_SSI, "SSI: transfer complete, SDR %02X, TIPL %d\n", m_sdr, m_ssr & SSR_TIPL);
			update_irq();
		}
	}
	else
	{
		m_sck = 0;
		m_sck_cb(0);
		if (cpol() || (bit < 7))
		{
			present_bit();
		}
	}

	if (m_half_clocks < 16)
	{
		m_timer->adjust(half_period());
	}
	else
	{
		m_busy = false;
	}
}


attotime m68hc05_ssi_device::half_period() const
{
	// table 12-1: SCK is fop/16, fop/8, fop/4 or fop/2
	return attotime::from_ticks(8 >> (m_scr & SCR_SR), clock());
}


void m68hc05_ssi_device::acknowledge()
{
	// 12.4.2: SF and DCOL clear by an SSR read with SF set followed by an SDR access
	if (m_ssr_seen & SSR_SF)
	{
		m_ssr &= ~(SSR_SF | SSR_DCOL);
		m_ssr_seen = 0x00;
		update_irq();
	}
}

void m68hc05_ssi_device::update_irq()
{
	const bool state = (m_scr & SCR_SIE) && (m_ssr & SSR_SF);
	if (state != m_irq_state)
	{
		m_irq_state = state;
		m_irq_cb(state ? 1 : 0);
	}
}

void m68hc05_ssi_device::update_pins()
{
	// an idle master holds SCK at CPOL
	if (!m_busy)
	{
		m_sck = cpol() ? 1 : 0;
	}
	m_sck_cb(m_sck);
	m_sdio_cb(m_sdio);
}

void m68hc05_ssi_device::present_bit()
{
	m_sdio = lsbf() ? BIT(m_sdr, 0) : BIT(m_sdr, 7);
	m_sdio_cb(m_sdio);
}

void m68hc05_ssi_device::abort_transfer()
{
	if (m_busy)
	{
		LOGMASKED(LOG_SSI, "SSI: transfer aborted\n");
		m_busy = false;
		m_timer->adjust(attotime::never);
	}
}
