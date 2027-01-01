// license:BSD-3-Clause
// copyright-holders:Mark Garlanger
/***************************************************************************

  SigmaSoft Interactive Graphics Controller (IGC) for the Heath TLB

    Base class shared by the IGC variants. This header is private
    to bus/heathzenith/h19, drivers should only include tlb.h and cards.h.

****************************************************************************/

#ifndef MAME_BUS_HEATHZENITH_H19_IGC_H
#define MAME_BUS_HEATHZENITH_H19_IGC_H

#pragma once

#include "igc_lightpen.h"
#include "tlbbase.h"

#include "bus/vcs_ctrl/ctrl.h"


namespace bus::heathzenith::h19 {

/**
 * Heath TLB plus SigmaSoft Interactive Graphics Controller
 */
class heath_igc_tlb_device : public heath_tlb_device
{
public:
	heath_igc_tlb_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock = 0);

	virtual u8 sigma_r(u8 offset) override;
	virtual void sigma_w(u8 offset, u8 data) override;

protected:
	heath_igc_tlb_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, u32 clock = 0);

	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual MC6845_UPDATE_ROW(crtc_update_row) override;

private:
	u8 sigma_ctrl_r();
	void sigma_ctrl_w(u8 data);

	u8 sigma_video_mem_r();
	void sigma_video_mem_w(u8 val);

	void sigma_io_lo_addr_w(u8 val);
	void sigma_io_hi_addr_w(u8 val);

	void sigma_window_lo_addr_w(u8 val);
	void sigma_window_hi_addr_w(u8 val);

	u16 video_address(int y, int col) const { return (y * 80 + col + m_window_address) & 0xffff; }

	u8 input_device_r(u32 n);
	void lpstb_w(int state);

	u64 fill_writes_pending() const;
	void update_fill();
	void igc_vsync_w(int val);

	required_device_array<vcs_control_port_device, 2> m_input_device;
	required_device<igc_lightpen_port_device> m_lightpen;

	std::unique_ptr<u8[]> m_p_graphic_ram;

	// Control Register
	bool m_pixel_video_enabled;
	bool m_character_video_disabled;
	bool m_video_invert_enabled;
	bool m_alternate_character_set_enabled;
	bool m_video_fill_enabled;
	bool m_read_address_increment_disabled;
	u8 m_memory_bank_select;

	u8 m_data_reg;

	u16 m_io_address;
	u16 m_window_address;

	// light pen
	u16 m_pen_address;
	bool m_lpstb;

	// automatic video memory fill in progress
	attotime m_fill_start;
	u64 m_fill_count;
};

} // namespace bus::heathzenith::h19

DECLARE_DEVICE_TYPE(HEATH_IGC, device_heath_tlb_card_interface)

#endif // MAME_BUS_HEATHZENITH_H19_IGC_H
