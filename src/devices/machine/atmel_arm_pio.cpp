// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/***************************************************************************

    Atmel AT91 Parallel Input/Output Controller

    Integrated in the AT91SAM microcontrollers, one instance per 32-bit port.
    Follows the PIO chapter of the AT91SAM7SE512/256/32 datasheet (doc6222).

    TODO:
    - pull-up disable, input filters, input change interrupts, multi-driver,
      ODSR write enables, peripheral A/B selection and pin functions

***************************************************************************/

#include "emu.h"
#include "atmel_arm_pio.h"


DEFINE_DEVICE_TYPE(AT91_PIO, at91_pio_device, "at91_pio", "Atmel AT91 Parallel I/O Controller")


at91_pio_device::at91_pio_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock) :
	device_t(mconfig, AT91_PIO, tag, owner, clock),
	m_in_cb(*this, 0xffff'ffff),
	m_out_cb(*this)
{
}

void at91_pio_device::regs_map(address_map &map)
{
	map(0x00, 0x03).w(FUNC(at91_pio_device::per_w));
	map(0x04, 0x07).w(FUNC(at91_pio_device::pdr_w));
	map(0x08, 0x0b).lr32(NAME([this] () -> u32 { return m_psr; }));
	map(0x10, 0x13).w(FUNC(at91_pio_device::oer_w));
	map(0x14, 0x17).w(FUNC(at91_pio_device::odr_w));
	map(0x18, 0x1b).lr32(NAME([this] () -> u32 { return m_osr; }));
	map(0x20, 0x27).nopw(); // TODO: PIO_IFER/PIO_IFDR input filters
	map(0x30, 0x33).w(FUNC(at91_pio_device::sodr_w));
	map(0x34, 0x37).w(FUNC(at91_pio_device::codr_w));
	map(0x38, 0x3b).lr32(NAME([this] () -> u32 { return m_odsr; }));
	map(0x3c, 0x3f).r(FUNC(at91_pio_device::pdsr_r));
	map(0x40, 0x47).nopw(); // TODO: PIO_IER/PIO_IDR input change interrupts
	map(0x50, 0x57).nopw(); // TODO: PIO_MDER/PIO_MDDR multi-driver
	map(0x60, 0x67).nopw(); // TODO: PIO_PUDR/PIO_PUER pull-ups
	map(0x70, 0x77).nopw(); // TODO: PIO_ASR/PIO_BSR peripheral A/B selection
	map(0xa0, 0xa7).nopw(); // TODO: PIO_OWER/PIO_OWDR direct ODSR writes
}


void at91_pio_device::device_start()
{
	m_level = 0xffff'ffff;

	save_item(NAME(m_psr));
	save_item(NAME(m_osr));
	save_item(NAME(m_odsr));
	save_item(NAME(m_level));
}

void at91_pio_device::device_reset()
{
	m_psr = 0xffff'ffff;
	m_osr = 0;
	m_odsr = 0;

	update();
}


void at91_pio_device::update()
{
	// lines not driven by the PIO controller read high through the internal
	// pull-ups, which are all enabled after reset
	u32 const drive = m_psr & m_osr;
	u32 const level = (m_odsr & drive) | ~drive;

	if (level != m_level)
	{
		m_level = level;
		m_out_cb(level);
	}
}

void at91_pio_device::per_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_psr |= data & mem_mask;

	update();
}

void at91_pio_device::pdr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_psr &= ~(data & mem_mask);

	update();
}

void at91_pio_device::oer_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_osr |= data & mem_mask;

	update();
}

void at91_pio_device::odr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_osr &= ~(data & mem_mask);

	update();
}

void at91_pio_device::sodr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_odsr |= data & mem_mask;

	update();
}

void at91_pio_device::codr_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_odsr &= ~(data & mem_mask);

	update();
}

u32 at91_pio_device::pdsr_r()
{
	u32 const drive = m_psr & m_osr;

	return (m_in_cb() & ~drive) | (m_odsr & drive);
}
