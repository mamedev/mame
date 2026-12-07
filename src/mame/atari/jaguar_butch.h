// license:BSD-3-Clause
// copyright-holders: Angelo Salese

#ifndef MAME_ATARI_JAGUAR_BUTCH_H
#define MAME_ATARI_JAGUAR_BUTCH_H

#pragma once

#include "imagedev/cdromimg.h"
#include "machine/eepromser.h"

#include "cdrom.h"

class jagcd_butch_device : public device_t,
							public device_memory_interface
{
public:
	// construction/destruction
	jagcd_butch_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);

	void iobus_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t iobus_r(offs_t offset, uint32_t mem_mask = ~0);

protected:
	// device-level overrides
	//virtual void device_validity_check(validity_checker &valid) const override;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual space_config_vector memory_space_config() const override;

	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

private:
	const address_space_config m_space_config;

	required_device<cdrom_image_device> m_cdrom;
	required_device<eeprom_serial_93cxx_device> m_eeprom;

	void regs_map(address_map &map) ATTR_COLD;

	emu_timer *m_command_timer = nullptr;
	TIMER_CALLBACK_MEMBER(command_execute_cb);

	uint32_t irq_status_r(offs_t offset);
	void irq_enable_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t ds_control_r(offs_t offset, uint32_t mem_mask = ~0);
	void ds_control_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t ds_data_r(offs_t offset, uint32_t mem_mask);
	void ds_data_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);
	uint32_t i2s_control_r(offs_t offset);
	void i2s_control_w(offs_t offset, uint32_t data, uint32_t mem_mask = ~0);

	enum {
		IRQ_DATA_FIFO = 1 << 9,
		IRQ_FRAME = 1 << 10,
		IRQ_SUBCODE = 1 << 11,
		IRQ_COMMAND = 1 << 12,
		IRQ_RESPONSE = 1 << 13,
		IRQ_ERROR = 1 << 14
	};

	// 512 would be enough leeway to handle 5 * 99 tracks out of the TOC
	static constexpr uint32_t RESPONSE_SIZE = 512;

	uint32_t m_irq_status;
	uint32_t m_irq_enable;
	uint32_t m_ds_control;
	uint16_t m_ds_data;
	uint16_t m_i2s_control;
	// TODO: should be a device_buffered_serial_interface
	uint16_t m_response_data[RESPONSE_SIZE];
	uint16_t m_head, m_tail;
};


DECLARE_DEVICE_TYPE(JAGCD_BUTCH, jagcd_butch_device)


#endif // MAME_ATARI_JAGUAR_BUTCH_H
