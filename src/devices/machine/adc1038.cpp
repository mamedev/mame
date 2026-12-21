// license:BSD-3-Clause
// copyright-holders:Fabio Priuli
/***************************************************************************

    National Semiconductor ADC1038

    10-Bit Serial I/O A/D Converters with Analog Multiplexer and
    Track/hold Function

    DI is latched on the rising edges of the serial clock (CLK here): the
    multiplexer address (A2, A1, A0), then the output format bit (not
    emulated: left-justified, 10 bits MSB first). DO shifts out the result
    of the previous conversion, the next bit on each falling edge. The
    conversion starts 4.5 clocks after the fourth rising edge, once the
    channel has been sampled, and takes 41 periods of the conversion clock
    (the device clock), during which SARS is high; when SARS goes low, the
    result is in the output register and its MSB on DO, and the next frame
    starts. While CS is high, CLK is ignored; CS going low starts a frame
    (drivers that leave CS low synchronise on SARS).

***************************************************************************/

#include "emu.h"
#include "adc1038.h"


DEFINE_DEVICE_TYPE(ADC1038, adc1038_device, "adc1038", "ADC1038")

adc1038_device::adc1038_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, ADC1038, tag, owner, clock)
	, m_cycle(0)
	, m_clk(0)
	, m_adr(0)
	, m_data_in(0)
	, m_data_out(0)
	, m_adc_data(0)
	, m_sars(0)
	, m_cs(0)
	, m_conversion_timer(nullptr)
	, m_input_cb(*this)
{
}

//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void adc1038_device::device_start()
{
	m_input_cb.resolve();
	m_conversion_timer = timer_alloc(FUNC(adc1038_device::conversion_done), this);

	save_item(NAME(m_cycle));
	save_item(NAME(m_clk));
	save_item(NAME(m_adr));
	save_item(NAME(m_data_in));
	save_item(NAME(m_data_out));
	save_item(NAME(m_adc_data));
	save_item(NAME(m_sars));
	save_item(NAME(m_cs));
}

//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void adc1038_device::device_reset()
{
	// CLK, DI and CS are inputs: they keep their levels
	m_cycle = 0;
	m_adr = 0;
	m_data_out = 0;
	m_adc_data = 0;
	m_sars = 0;
	m_conversion_timer->adjust(attotime::never);
}

/*****************************************************************************
    DEVICE HANDLERS
*****************************************************************************/

int adc1038_device::do_read()
{
	return m_data_out;
}

int adc1038_device::sars_read()
{
	return m_sars;
}

void adc1038_device::di_write(int state)
{
	m_data_in = state;
}

void adc1038_device::clk_write(int state)
{
	// while not selected, the clock is ignored
	if (!m_cs)
	{
		if (state && !m_clk)
		{
			// the multiplexer address on the first three rising edges
			if (m_cycle < 3)
				m_adr = (m_cycle == 0) ? (m_data_in << 2) : (m_adr | (m_data_in << (2 - m_cycle)));
			m_cycle++;
		}
		else if (!state && m_clk)
		{
			// the next bit of the result on the falling edges
			m_adc_data <<= 1;
			m_data_out = BIT(m_adc_data, 9);

			// 4.5 clocks after the fourth rising edge: the conversion starts
			if ((m_cycle == 8) && !m_sars)
			{
				m_sars = 1;
				m_conversion_timer->adjust(clocks_to_attotime(41));
			}
		}
	}

	m_clk = state;
}

void adc1038_device::cs_write(int state)
{
	// selected: a frame starts
	if (m_cs && !state)
		m_cycle = 0;
	m_cs = state ? 1 : 0;
}

TIMER_CALLBACK_MEMBER(adc1038_device::conversion_done)
{
	// the result in the output register, the next frame starts
	m_adc_data = m_input_cb(m_adr);
	m_data_out = BIT(m_adc_data, 9);
	m_sars = 0;
	m_cycle = 0;
}
