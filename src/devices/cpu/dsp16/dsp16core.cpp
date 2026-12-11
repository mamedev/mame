// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    WE|AT&T DSP16 series core state

***************************************************************************/

#include "emu.h"
#include "dsp16core.h"


ALLOW_SAVE_TYPE(dsp16_device_base::cache);
ALLOW_SAVE_TYPE(dsp16_device_base::phase);
ALLOW_SAVE_TYPE(dsp16_device_base::flags);

/***********************************************************************
    setup
***********************************************************************/

void dsp16_device_base::core_state::register_save_items(device_t &host)
{
	host.save_item(NAME(cache_mode));
	host.save_item(NAME(exec_phase));
	host.save_item(NAME(int_enable));
	host.save_item(NAME(exec_flags));
	host.save_item(NAME(cache_ptr));
	host.save_item(NAME(cache_limit));
	host.save_item(NAME(cache_iterations));
	host.save_item(NAME(loop_cache));
	host.save_item(NAME(rom_data));

	host.save_item(NAME(int_in));
	host.save_item(NAME(iack_out));

	host.save_item(NAME(xaau_pc));
	host.save_item(NAME(xaau_pt));
	host.save_item(NAME(xaau_pr));
	host.save_item(NAME(xaau_pi));
	host.save_item(NAME(xaau_i));

	host.save_item(NAME(yaau_r));
	host.save_item(NAME(yaau_rb));
	host.save_item(NAME(yaau_re));
	host.save_item(NAME(yaau_j));
	host.save_item(NAME(yaau_k));

	host.save_item(NAME(dau_x));
	host.save_item(NAME(dau_y));
	host.save_item(NAME(dau_p));
	host.save_item(NAME(dau_a));
	host.save_item(NAME(dau_c));
	host.save_item(NAME(dau_auc));
	host.save_item(NAME(dau_psw));
	host.save_item(NAME(dau_temp));

	host.save_item(NAME(sio_sioc));
	host.save_item(NAME(sio_clk));
	host.save_item(NAME(sio_clk_div));
	host.save_item(NAME(sio_clk_res));

	host.save_item(NAME(pio_pioc));
	host.save_item(NAME(pio_pids_cnt));
	host.save_item(NAME(pio_pods_cnt));

	host.save_item(NAME(cache_pcbase));
	host.save_item(NAME(st_pcbase));
}
