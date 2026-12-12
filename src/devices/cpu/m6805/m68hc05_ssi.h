// license:BSD-3-Clause
// copyright-holders:R. Belmont
/***************************************************************************

    Motorola M68HC05 synchronous serial interface (SSI)

    The 2-wire SSI of the MC68HC05E5 and MC68HC05X1: SCR, SSR and SDR at
    $0A-$0C of the host MCU, with one bidirectional data pin (SDIO).  The
    master bit rate is derived from the MCU's internal processor clock,
    which is this device's clock.

***************************************************************************/

#ifndef MAME_CPU_M6805_M68HC05_SSI_H
#define MAME_CPU_M6805_M68HC05_SSI_H

#pragma once


class m68hc05_ssi_device : public device_t
{
public:
	m68hc05_ssi_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);

	// SCK and SDIO output levels, called when a level or the pin ownership may have changed;
	// the SDIO input pin, PB3 (latched into TIPL), and the interrupt request (level)
	auto sck_cb() { return m_sck_cb.bind(); }
	auto sdio_cb() { return m_sdio_cb.bind(); }
	auto sdio_in_cb() { return m_sdio_in_cb.bind(); }
	auto tipl_in_cb() { return m_tipl_in_cb.bind(); }
	auto irq_cb() { return m_irq_cb.bind(); }

	void map(address_map &map) ATTR_COLD;

	// with SE set the SSI owns SCK in master mode and drives SDIO when SDIR is set
	bool enabled() const { return m_scr & SCR_SE; }
	bool sck_driven() const { return enabled() && (m_scr & SCR_MSTR); }
	bool sdio_driven() const { return enabled() && (m_scr & SCR_SDIR); }
	int sck() const { return m_sck; }
	int sdio() const { return m_sdio; }

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	enum : u8
	{
		SCR_SIE  = 0x80,
		SCR_SE   = 0x40,
		SCR_LSBF = 0x20,
		SCR_MSTR = 0x10,
		SCR_CPOL = 0x08,
		SCR_SDIR = 0x04,
		SCR_SR   = 0x03,

		SSR_SF   = 0x80,
		SSR_DCOL = 0x40,
		SSR_TIPL = 0x01
	};

	u8 scr_r();
	void scr_w(u8 data);
	u8 ssr_r();
	u8 sdr_r();
	void sdr_w(u8 data);

	TIMER_CALLBACK_MEMBER(tick);

	bool cpol() const { return m_scr & SCR_CPOL; }
	bool lsbf() const { return m_scr & SCR_LSBF; }
	attotime half_period() const;

	void acknowledge();
	void update_irq();
	void update_pins();
	void present_bit();
	void abort_transfer();

	devcb_write_line    m_sck_cb;
	devcb_write_line    m_sdio_cb;
	devcb_read_line     m_sdio_in_cb;
	devcb_read_line     m_tipl_in_cb;
	devcb_write_line    m_irq_cb;
	emu_timer           *m_timer;

	u8                  m_scr;
	u8                  m_ssr, m_ssr_seen;
	u8                  m_sdr;              // transmit and receive, shifted in place
	u8                  m_half_clocks;      // SCK edges elapsed in the transfer
	bool                m_busy;
	bool                m_irq_state;
	u8                  m_sck;
	u8                  m_sdio;
};

DECLARE_DEVICE_TYPE(M68HC05_SSI, m68hc05_ssi_device)

#endif // MAME_CPU_M6805_M68HC05_SSI_H
