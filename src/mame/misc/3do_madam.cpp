// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Wilbert Pol

#include "emu.h"
#include "3do_madam.h"

#define LOG_FENCE   (1U << 1)
#define LOG_MMU     (1U << 2)
#define LOG_DMA     (1U << 3)
#define LOG_VDLP    (1U << 4)
#define LOG_CEL     (1U << 5)
#define LOG_REGIS   (1U << 6)
#define LOG_MULT    (1U << 8) // MULT matrix ops
#define LOG_MULTV   (1U << 9) // MULT register access (verbose)

//#include "input.h"

#define VERBOSE (LOG_GENERAL | LOG_MMU)
//#define VERBOSE (LOG_VDLP)
//#define VERBOSE (LOG_CEL | LOG_REGIS)
//#define VERBOSE (LOG_MULT)
//#define LOG_OUTPUT_FUNC osd_printf_info

#include "logmacro.h"

#define LOGFENCE(...)   LOGMASKED(LOG_FENCE,   __VA_ARGS__)
#define LOGMMU(...)     LOGMASKED(LOG_MMU,     __VA_ARGS__)
#define LOGDMA(...)     LOGMASKED(LOG_DMA,     __VA_ARGS__)
#define LOGMULT(...)    LOGMASKED(LOG_MULT,    __VA_ARGS__)
#define LOGVDLP(...)    LOGMASKED(LOG_VDLP,    __VA_ARGS__)
#define LOGCEL(...)     LOGMASKED(LOG_CEL,     __VA_ARGS__)
#define LOGREGIS(...)   LOGMASKED(LOG_REGIS,   __VA_ARGS__)
#define LOGMULTV(...)   LOGMASKED(LOG_MULTV,   __VA_ARGS__)

DEFINE_DEVICE_TYPE(MADAM, madam_device, "madam", "3DO MN7A020UDA \"Madam\" Address Decoder")

madam_device::madam_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, MADAM, tag, owner, clock)
	, m_amy(*this, finder_base::DUMMY_TAG)
	, m_diag_cb(*this)
	, m_dma8_read_cb(*this, 0)
	, m_dma32_read_cb(*this, 0)
	, m_dma32_write_cb(*this)
	, m_dma_exp_read_cb(*this, 0)
	, m_arm_ctl_cb(*this)
	, m_irq_dexp_cb(*this)
	, m_playerbus_read_cb(*this, 0)
	, m_irq_dply_cb(*this)
	, m_dspp_dma_read_cb(*this, 0)
	, m_dspp_dma_write_cb(*this)
	, m_memory_config_cb(*this)
	, m_is_pal(false)
{
}

void madam_device::device_start()
{
	// bit 31-16 Green Madam (0x0102)
	// bit 23 Internal ARM
	// bit 15-8 manufacturer ID (0x02: MEC -> Panasonic, 0x09: Sanyo, 0x0b: Goldstar)
	// bit 0 wirewrap system
	m_revision = 0x01020200;
	m_msysbits = 0x51;

	m_dma_exp_timer = timer_alloc(FUNC(madam_device::dma_exp_cb), this);
	m_dma_playerbus_timer = timer_alloc(FUNC(madam_device::dma_playerbus_cb), this);
	m_cel_timer = timer_alloc(FUNC(madam_device::cel_tick_cb), this);

	m_display_hclocks = m_is_pal ? 384 : 320;

	// max vcnt x max tlhpcnt, for Packed stuff
	// TODO: reduce footprint
	// - a possible Cel this big should tank the system a lot
	// - there's just not enough work RAM in base system
	// - this is hinted to be really FIFO based in documentation
	m_cel.buffer.resize(PACKED_PITCH * 0x800);

	save_item(NAME(m_pip));
	save_item(NAME(m_fence));
	save_item(NAME(m_mmu));
	save_item(NAME(m_dma));

	save_item(NAME(m_msysbits));
	save_item(NAME(m_mctl));
	save_item(NAME(m_sltime));
	save_item(NAME(m_abortbits));
	save_item(NAME(m_privbits));
	save_item(NAME(m_statbits));
	save_item(NAME(m_diag));
	save_item(NAME(m_ccobctl0));
	save_item(NAME(m_ppmpc));
	save_item(NAME(m_regctl0));
	save_item(STRUCT_MEMBER(m_regis, fb_pitch));
	save_item(NAME(m_regctl1));
	save_item(STRUCT_MEMBER(m_regis, xclip));
	save_item(STRUCT_MEMBER(m_regis, yclip));
	save_item(NAME(m_regctl2));
	save_item(NAME(m_regctl3));
	save_item(NAME(m_xyposh));
	save_item(NAME(m_xyposl));
	save_item(NAME(m_linedxyh));
	save_item(NAME(m_linedxyl));
	save_item(NAME(m_dxyh));
	save_item(NAME(m_dxyl));
	save_item(NAME(m_ddxyh));
	save_item(NAME(m_ddxyl));

	save_item(NAME(m_mult));
	save_item(NAME(m_mult_control));
	save_item(NAME(m_mult_status));

	save_item(STRUCT_MEMBER(m_vdlp, address));
	save_item(STRUCT_MEMBER(m_vdlp, scanlines));
	save_item(STRUCT_MEMBER(m_vdlp, modulo));
	save_item(STRUCT_MEMBER(m_vdlp, fb_address));
	save_item(STRUCT_MEMBER(m_vdlp, fetch));
	save_item(STRUCT_MEMBER(m_vdlp, y_dest));
	save_item(STRUCT_MEMBER(m_vdlp, y_src));
	save_item(STRUCT_MEMBER(m_vdlp, link));
	save_item(STRUCT_MEMBER(m_vdlp, video_dma));
}

void madam_device::device_reset()
{
	m_vdlp.address = 0x20'0000;

	m_mctl = 0;
	m_cel.state = IDLE;
	m_statbits = 0;
	m_dma_exp_enable = false;
	m_arm_ctl_cb(1);
	m_dma_exp_timer->adjust(attotime::never);
	m_dma_playerbus_timer->adjust(attotime::never);
	m_cel_timer->adjust(attotime::never);

	std::fill(m_cel.buffer.begin(), m_cel.buffer.end(), CEL_TRANSPARENT);
	// TODO: unknown init value
	std::fill_n(m_mult, 40, 0);
}

// $0330'0000 base
void madam_device::map(address_map &map)
{
	map(0x0000, 0x0003).lrw32(
		NAME([this] () { return m_revision; }),
		NAME([this] (u32 data) {
			m_diag_cb(data & 0xff);
		})
	);

	// 03300004 - Memory configuration 29 = 2MB DRAM, 1MB VRAM
	// ---- ---- ---- ---- ---- ---- -xx- ---- DRAM set 0 size (0 none, 1 1MB, 2 4MB)
	// ---- ---- ---- ---- ---- ---- ---x x--- DRAM set 1 size (0 none, 1 1MB, 2 4MB, 3 16MB)
	// ---- ---- ---- ---- ---- ---- ---- -xxx VRAM size in MB
	// The sets are decoded back to back from address zero with these sizes, fitted or not,
	// which is what the boot ROM relies on to find out how much memory there is.
	map(0x0004, 0x0007).lrw32(
		NAME([this] () { return m_msysbits; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOG("msysbits: %08x & %08x\n", data, mem_mask);
			const u8 old_config = memory_config();
			COMBINE_DATA(&m_msysbits);
			if (memory_config() != old_config)
				m_memory_config_cb(memory_config());
		})
	);
	map(0x0008, 0x000b).rw(FUNC(madam_device::mctl_r), FUNC(madam_device::mctl_w));
	map(0x000c, 0x000f).lrw32(
		NAME([this] () { return m_sltime; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOG("sltime: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_sltime);
		})
	);
	map(0x0020, 0x0023).lrw32(
		NAME([this] () { return m_abortbits; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOG("abortbits: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_abortbits);
		})
	);
	map(0x0024, 0x0027).lrw32(
		NAME([this] () { return m_privbits; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOG("privbits: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_privbits);
		})
	);
	map(0x0028, 0x002b).lrw32(
		NAME([this] () { return m_statbits; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOG("statbits: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_statbits);
		})
	);
	// 0x0040, 0x0047 madam diag 0/1
	map(0x0040, 0x0043).lrw32(
		NAME([this] () { return m_diag; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// TODO: correct?
			LOG("diag: %08x & %08x (forced to 1)\n", data, mem_mask);
			m_diag = 1;
		})
	);
	// 0x0044: Anvil "feature"

	// CEL engine
	// SPRSTRT - Start the CEL engine (W)
	map(0x0100, 0x0103).w(FUNC(madam_device::cel_start_w));
	// SPRSTOP - Stop the CEL engine (W)
	map(0x0104, 0x0107).w(FUNC(madam_device::cel_stop_w));
	// SPRCNTU - Continue the CEL engine (W)
	map(0x0108, 0x010b).w(FUNC(madam_device::cel_continue_w));
//  map(0x010c, 0x010f)  SPRPAUS - Pause the CEL engine (W)
	map(0x0110, 0x0113).lr32(NAME([this] () { return m_ccobctl0; })).w(FUNC(madam_device::ccobctl0_w));
	map(0x0120, 0x0123).lrw32(
		NAME([this] () { return m_ppmpc; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGCEL("ppmpc: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_ppmpc);
		})
	);

	// Regis
	map(0x0130, 0x0133).rw(FUNC(madam_device::regctl0_r), FUNC(madam_device::regctl0_w));
	map(0x0134, 0x0137).lrw32(
		NAME([this] () { return m_regctl1; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("regctl1 (X and Y clip values): %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_regctl1);
			m_regis.xclip = m_regctl1 & 0xffff;
			m_regis.yclip = m_regctl1 >> 16;
		})
	);
	map(0x0138, 0x013b).lrw32(
		NAME([this] () { return m_regctl2; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("regctl2 (read base address): %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_regctl2);
		})
	);
	// Write base address
	map(0x013c, 0x013f).lrw32(
		NAME([this] () { return m_regctl3; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("regctl3 (write base address): %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_regctl3);
		})
	);
	// TODO: these really smells as actually r/w some CEL engine parameters
	// documentation just claims to *not* access it while running
	map(0x0140, 0x0143).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("xyposh R\n");
			return m_xyposh;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("xyposh: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_xyposh);
		})
	);
	map(0x0144, 0x0147).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("xyposl R\n");
			return m_xyposl;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("xyposl: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_xyposl);
		})
	);
	map(0x0148, 0x014b).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("linedxyh R\n");
			return m_linedxyh;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("linedxyh: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_linedxyh);
		})
	);
	map(0x014c, 0x014f).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("linedxyl R\n");
			return m_linedxyl;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("linedxyl: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_linedxyl);
		})
	);
	map(0x0150, 0x0153).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("dxyh R\n");
			return m_dxyh;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("dxyh: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dxyh);
		})
	);
	map(0x0154, 0x0157).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("dxyl R\n");
			return m_dxyl;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("dxyl: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dxyl);
		})
	);
	map(0x0158, 0x015b).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("ddxyh R\n");
			return m_ddxyh;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("ddxyh: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_ddxyh);
		})
	);
	map(0x015c, 0x015f).lrw32(
		NAME([this] () {
			if (!machine().side_effects_disabled())
				LOGREGIS("ddxyl R\n");
			return m_ddxyl;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGREGIS("ddxyl: %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_ddxyl);
		})
	);
	// PIP: Pen Index Palette (or PLT: Palette Look-up Table)
	// Reads are split in words, but writes are dword (cutting at 0x1bf)
	map(0x0180, 0x01ff).lrw32(
		NAME([this] (offs_t offset) {
			const u16 reg = offset >> 1;
			if (!machine().side_effects_disabled())
				LOGREGIS("PIP[%d]: R\n", reg);
			if (offset & 1)
				return m_pip[reg & 0x0f] >> 16;

			return m_pip[reg & 0x0f] & 0xffff;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// TODO: does writing to 0x1c0-0x1ff go to mirror or they are just ignored?
			if (offset & 0x10)
			{
				LOG("Warning: write to PIP at %04x (ignored)\n", (offset * 4) + 0x180);
				return;
			}
			LOGREGIS("PIP[%d]: %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_pip[offset & 0xf]);
		})
	);
	// part 1 of fence
	map(0x0218, 0x021f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGFENCE("fence [%d]: %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_fence[offset]);
		})
	);
	map(0x0230, 0x023f).lr32(
		NAME([this] (offs_t offset) {
			const u16 reg = offset >> 1;
			if (offset & 1)
				return m_fence[reg] >> 16;

			return m_fence[reg] & 0xffff;
		})
	);
	// part 2 of fence
	map(0x0238, 0x023f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGFENCE("fence [%d]: %08x & %08x\n", offset | 2, data, mem_mask);
			COMBINE_DATA(&m_fence[offset | 2]);
		})
	);
	map(0x0270, 0x027f).lr32(
		NAME([this] (offs_t offset) {
			const u16 reg = offset >> 1;
			if (offset & 1)
				return m_fence[reg | 2] >> 16;

			return m_fence[reg | 2] & 0xffff;
		})
	);
	map(0x0300, 0x03ff).lrw32(
		NAME([this] (offs_t offset) { return m_mmu[offset & 0x3f]; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGMMU("MMU [%d]: %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_mmu[offset & 0x3f]);
		})
	);
	map(0x0400, 0x05ff).lrw32(
		NAME([this] (offs_t offset) {
			const u16 channel = (offset >> 2) & 0x1f;
			const u8 reg = offset & 3;
			if (channel <= DMA_RAM_TO_DSPP12 || (channel >= DMA_DSPP_TO_RAM0 && channel <= DMA_DSPP_TO_RAM3))
				return m_dspp_dma_read_cb(offset & 0x7f) & 0x3f'fffc;
			return m_dma[channel][reg] & 0x3f'fffc;
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			const u16 channel = (offset >> 2) & 0x1f;
			const u8 reg = offset & 3;
			LOGDMA("DMA [%d] reg [%02x]: %08x & %08x\n", channel, reg, data, mem_mask);
			if (channel <= DMA_RAM_TO_DSPP12 || (channel >= DMA_DSPP_TO_RAM0 && channel <= DMA_DSPP_TO_RAM3))
			{
				m_dspp_dma_write_cb(offset & 0x7f, data & 0x3f'fffc);
				return;
			}
			COMBINE_DATA(&m_dma[channel][reg]);
			// TODO: despite documentation mask really depends on what channel is
			// (video DMA definitely sets it with 0x20'0000 high)
			m_dma[channel][reg] &= 0x3f'fffc;
		})
	);
	/* Hardware multiplier */
	// NOTE: only 40 registers, cutoff beyond that
	map(0x0600, 0x069f).lrw32(
		NAME([this] (offs_t offset) {
			LOGMULTV("Mult [%d] R\n", offset);
			return m_mult[offset & 0x3f];
		}),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGMULTV("Mult [%d]: %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_mult[offset & 0x3f]);
		})
	);
	map(0x07f0, 0x07f3).lrw32(
		NAME([this] () {
			LOGMULTV("Control R\n");
			return m_mult_control; }),
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_mult_control |= data;
			LOGMULTV("Mult control set: %08x & %08x -> %08x\n", data, mem_mask, m_mult_control);
		})
	);
	map(0x07f4, 0x07f7).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGMULTV("Mult control clear: %08x & %08x -> %08x\n", data, mem_mask, m_mult_control);
			m_mult_control &= ~data;
		})
	);
	map(0x07f8, 0x07fb).lr32(NAME([this] () {
		LOGMULTV("Status R\n");
		return m_mult_status;
	}));
	map(0x07fc, 0x07ff).w(FUNC(madam_device::mult_start_process_w));
}

u32 madam_device::mctl_r()
{
	return m_mctl;
}

/*
 * $0330'0008 MCTL (Green)
 * ---- ---- --x- ---- ---- ---- ---- ---- CPUVEN enable CPU write to H counter
 * ---- ---- ---P ---- ---- ---- ---- ---- NTSC/PAL (on Preen chipset, unused on Green)
 * ---- ---- ---- x--- ---- ---- ---- ---- FENCOP non-system option in fence
 * ---- ---- ---- --x- ---- ---- ---- ---- SLIPXEN SlipStream enable
 * ---- ---- ---- ---x ---- ---- ---- ---- FENCEEN Fence enable
 * ---- ---- ---- ---- x--- ---- ---- ---- PLAYXEN enable Player DMA
 * ---- ---- ---- ---- -x-- ---- ---- ---- VSCTXEN enable video transfers
 * ---- ---- ---- ---- --x- ---- ---- ---- CLUTXEN enable Clut transfers
 */
void madam_device::mctl_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (ACCESSING_BITS_8_15)
	{
		if (!BIT(m_mctl, 15) && BIT(data, 15))
		{
			m_dma_playerbus_timer->adjust(attotime::from_ticks(2, this->clock()));
			// HACK: Fake inputs here
			// Madam can access Player bus from DMA only, and the port(s) are daisy chained thru
			// bidirectional serial i/f (which also handle headphone jack and ROM device transfers)
			// Smells a lot like an internal MCU doing the job ...
			for (int i = 0; i < 3; i++)
				m_dma32_write_cb(m_dma[DMA_CONTROL_PORT][2] + (i + 1) * 4, m_playerbus_read_cb(i));
		}
		if (BIT(m_mctl, 15) && !BIT(data, 15))
		{
			LOG("mctl: Player bus DMA abort?\n");
			m_dma_playerbus_timer->adjust(attotime::never);
		}

		m_amy->dac_enable(!!BIT(data, 13));
	}

	if (data & 0xffee'1fff)
		LOG("mctl: %08x & %08x\n", data, mem_mask);
	COMBINE_DATA(&m_mctl);
}

/******************
 *
 * Player bus DMA
 *
 ******************/

TIMER_CALLBACK_MEMBER(madam_device::dma_playerbus_cb)
{
	if (!BIT(m_mctl, 15))
		return;

	u32 count = m_dma[DMA_CONTROL_PORT][1];

	if (BIT(count, 31))
	{
		m_mctl &= ~(1 << 15);
		m_irq_dply_cb(1);
		m_dma_playerbus_timer->adjust(attotime::never);
		return;
	}

	// TODO: should cause a privbits exception if mask outside bounds
	u32 src = m_dma[DMA_CONTROL_PORT][2];
	u32 dst = m_dma[DMA_CONTROL_PORT][0];

	const u32 data = m_dma32_read_cb(src);
	m_dma32_write_cb(dst, data);

	count -= 4;
	src += 4;
	dst += 4;
	m_dma[DMA_CONTROL_PORT][0] = dst;
	m_dma[DMA_CONTROL_PORT][1] = count;
	m_dma[DMA_CONTROL_PORT][2] = src;

	m_dma_playerbus_timer->adjust(attotime::from_ticks(2, this->clock()));
}

/******************
 *
 * Exp DMA
 *
 ******************/

void madam_device::exp_dma_req_w(int state)
{
	// printf("exp_dma_req_w %d\n", state);
	m_dma_exp_enable = state;
	m_irq_dexp_cb(0);
	if (state)
	{
		//printf("%08x %08x\n", m_dma[DMA_EXP0][0], m_dma[DMA_EXP0][1]);
		m_arm_ctl_cb(0);
		m_dma_exp_timer->adjust(attotime::from_ticks(8, this->clock()));
	}
	else
	{
		m_arm_ctl_cb(1);
		m_dma_exp_timer->adjust(attotime::never);
	}
}

TIMER_CALLBACK_MEMBER(madam_device::dma_exp_cb)
{
	if (!m_dma_exp_enable)
	{
		return;
	}

	u32 count = m_dma[DMA_EXP0][1];

	if (BIT(count, 31))
	{
		m_dma_exp_enable = false;
		m_arm_ctl_cb(1);
		m_irq_dexp_cb(1);
		m_dma_exp_timer->adjust(attotime::never);
		return;
	}

	u32 dst = m_dma[DMA_EXP0][0];

	// TODO: decrement Clio xfercnt from here
	u32 data = (m_dma_exp_read_cb() << 24) | (m_dma_exp_read_cb() << 16) | (m_dma_exp_read_cb() << 8) | (m_dma_exp_read_cb() << 0);

	m_dma32_write_cb(dst, data);

	count -= 4;
	dst += 4;
	m_dma[DMA_EXP0][0] = dst;
	m_dma[DMA_EXP0][1] = count;

	m_dma_exp_timer->adjust(attotime::from_ticks(8, this->clock()));
}


/******************
 *
 * VDLP engine
 *
 ******************/

void madam_device::vdlp_start_w(int state)
{
	// PLAYXEN
	if (state || !BIT(m_mctl, 14))
	{
		m_vdlp.fetch = false;
		return;
	}

#if 0
	if (m_vdlp.address == m_dma[DMA_CLUT_MID][0])
	{
		m_vdlp.fetch = false;
		return;
	}
#endif

	// 0: control
	// 1: video
	// 2: mid-line
	m_vdlp.address = m_dma[DMA_CLUT_MID][0];
	m_vdlp.scanlines = 0;
	m_vdlp.fetch = true;
	m_vdlp.y_dest = 6;

	LOGVDLP("VDLP start %08x\n", m_vdlp.address);
}

void madam_device::vdlp_continue_w(int state)
{
	if (!state || !BIT(m_mctl, 14) || !m_vdlp.fetch)
		return;

	// zero length entries (the OS "pre-display" stuff point is one) apply their settings and
	// chain straight to the next VDL without consuming a scanline
	for (int hops = 0; m_vdlp.scanlines == 0; hops++)
	{
		if (hops >= 16)
		{
			m_vdlp.fetch = false;
			LOGVDLP("line=%d too many zero length VDL entries\n", m_vdlp.y_dest);
			return;
		}

		// abort if we are out of VRAM space
		if (!(m_vdlp.address & 0x20'0000))
		{
			m_vdlp.fetch = false;
			LOGVDLP("line=%d abort with address %08x\n", m_vdlp.address);
			return;
		}

		const u32 control_word = m_dma32_read_cb(m_vdlp.address);

		m_vdlp.scanlines = (control_word & 0x1ff);

		// upper limit of 34 due of hblank
		const u16 clut_words = std::min<u16>((control_word >> 9) & 0x3f, 34) << 2;
		static const u16 modulo_values[8] = { 320, 384, 512, 640, 1024, 1, 1, 1 };
		m_vdlp.modulo = modulo_values[(control_word >> 23) & 7] >> 1;
		if (m_vdlp.modulo == 0)
		{
			m_vdlp.fetch = false;
			popmessage("3do_madam.cpp: undocumented modulo fetch %08x", (control_word >> 23) & 7);
			return;
		}

		const bool current_fb = !!BIT(control_word, 16);
		m_vdlp.video_dma = !!BIT(control_word, 21);

		LOGVDLP("%08x: line=%d Control word %08x\n", m_vdlp.address, m_vdlp.y_dest, control_word);
		LOGVDLP("    scanline length %d mode=%d| CLUT words %02x FB mode %d|%d|%d|%d video DMA %d| modulo %d\n"
			, m_vdlp.scanlines
			, BIT(control_word, 19) ? 480 : 240
			, clut_words
			, !!BIT(control_word, 15) // previous FB
			, current_fb
			, !!BIT(control_word, 17) // previous modulo
			, !!BIT(control_word, 18) // type of address
			// 20: reserved
			, m_vdlp.video_dma
			// 22: reserved
			, m_vdlp.modulo
		);

		if (current_fb)
		{
			m_vdlp.fb_address = m_dma32_read_cb(m_vdlp.address + 0x04);
			LOGVDLP("Current fb %08x\n", m_vdlp.fb_address);
		}

		// TODO: previous fb handling

		// CLUT transfers
		for (int c = 0; c < clut_words; c+= 4)
			m_amy->clut_write(m_dma32_read_cb(m_vdlp.address + 0x10 + c));

		m_vdlp.link = m_dma32_read_cb(m_vdlp.address + 0x0c);
		// - virtuoso does this per-scanline setup where even/odd selection needs to be taken
		//   into account from the get-go.
		m_vdlp.y_src = (m_vdlp.fb_address & 2) >> 1;

		if (m_vdlp.scanlines == 0)
			m_vdlp.address = m_vdlp.link;
	}

	if (m_vdlp.video_dma)
	{
		u32 y_base = (m_vdlp.y_src & ~1) * (m_vdlp.modulo);
		u8 shift = (~m_vdlp.y_src & 1) * 16;
		for (int x = 0; x < m_display_hclocks; x++)
		{
			const u32 dot = m_dma32_read_cb(m_vdlp.fb_address + ((x + y_base) << 2));
			m_amy->pixel_xfer(x, m_vdlp.y_dest, dot >> shift);
		}
	}
	else
		m_amy->blank_line(m_vdlp.y_dest);

	m_vdlp.scanlines --;
	m_vdlp.y_dest ++;
	m_vdlp.y_src ++;
	if (m_vdlp.scanlines == 0)
	{
		m_vdlp.address = m_vdlp.link;
	}
}

/******************
 *
 * CEL engine
 *
 *****************/

u32 madam_device::regctl0_r()
{
	return m_regctl0;
}

void madam_device::regctl0_w(offs_t offset, u32 data, u32 mem_mask)
{
	LOGREGIS("regctl0 (control word): %08x & %08x\n", data, mem_mask);
	if (ACCESSING_BITS_0_15 && data != m_regctl0)
	{
		COMBINE_DATA(&m_regctl0);
		for (int i = 0; i < 2; i ++)
		{
			const u8 bit_base = i << 8;
			u16 g1 = 0, g2 = 0;
			bool illegal = false;
			switch ((m_regctl0 >> bit_base) & 0xf)
			{
				case 0x00:  break;
				case 0x01:  g1 += 32; break;
				case 0x04:  g1 += 256; break;
				case 0x08:  g1 += 1024; break;
				default:    illegal = true; break;
			}

			switch ((m_regctl0 >> bit_base) & 0xf0)
			{
				case 0x00:  break;
				case 0x10:  g2 += 64; break;
				case 0x20:  g2 += 128; break;
				case 0x40:  g2 += 256; break;
				default:    illegal = true; break;
			}

			// TODO: verify these two statements
			// - bit 1 and 7 are undefined;
			// - multiple bits set in a nibble are illegal;
			// these would be rejected by Portfolio, so we won't see this on normal means ...
			if (illegal)
			{
				popmessage("3do_madam.cpp: illegal regctl0 setup %04x", m_regctl0);
				return;
			}

			m_regis.fb_pitch[i] = (g1 + g2) >> 1;
		}
	}
}


void madam_device::cel_start_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_cel.state = FETCH_PARAMS;
	// 0: control
	// 1: first CCoB
	// 2: PIP
	// 3: data start
	m_cel.address = m_dma[DMA_CEL_CONTROL][1];
	LOGCEL("Start CEL engine control %08x first CCoB %08x PIP %08x data start %08x\n", m_dma[DMA_CEL_CONTROL][0], m_dma[DMA_CEL_CONTROL][1], m_dma[DMA_CEL_CONTROL][2], m_dma[DMA_CEL_CONTROL][3]);
	m_statbits |= 1 << 4;
	m_statbits &= ~(1 << 6);
	// TODO: remove me, cfr. npabs
	m_cel.next_ptr = 0;
	m_cel_timer->adjust(attotime::from_ticks(1, this->clock()));
}

void madam_device::cel_stop_w(offs_t offset, u32 data, u32 mem_mask)
{
	LOGCEL("Stop CEL engine\n");
	m_cel.state = IDLE;
	m_statbits &= ~(1 << 4);
	m_cel_timer->adjust(attotime::never);
}

// TODO: just a stub to avoid tanking performance with debugger
void madam_device::cel_continue_w(offs_t offset, u32 data, u32 mem_mask)
{
	// ...
}

// These contains CEL master switches
// xx-- ---- ---- ---- PPMP bit 15 out selector
// --xx ---- ---- ---- PPMP bit 0 out selector
// ---- x--- ---- ---- SWAPHV swap H/V before entering PPMP
// ---- -x-- ---- ---- ASCALL Allow super clipping
// ---- ---x ---- ---- CFBDSUB Use HV from CEL source
// ---- ---- xx-- ---- CFBDLSB PPMP Blue LSB source
// ---- ---- --xx ---- IPNLSB PPMP Blue LSB source
// - <most SWs>: 0xe150'0000
// - virtuoso:   0xc800'0000
// - goalfh:     0xe550'0000 (enables ASCALL at startup, disables it in story mode)
void madam_device::ccobctl0_w(offs_t offset, u32 data, u32 mem_mask)
{
	// cache the effect, will often be pinged with same value
	if (ACCESSING_BITS_16_31 && data != m_ccobctl0)
	{
		LOGREGIS("ccobtcl0: %08x & %08x\n", data, mem_mask);
		const u8 b15pos = BIT(data, 30, 2);
		const u8 b0pos = BIT(data, 28, 2);

		m_cel_master_sw.v_output_force_high = b15pos == 1 ? 1 : 0;
		m_cel_master_sw.v_output_mask = b15pos == 0 ? 0 : 1;

		const bool swaphv = BIT(data, 27);
		m_cel_master_sw.v_output_bit = swaphv ? 0 : 15;
		//m_cel_master_sw.h_output_bit = swaphv ? 15 : 0;

		LOGREGIS("    b15pos=%d b0pos=%d swaphv=%d\n", b15pos, b0pos, swaphv);

		m_cel_master_sw.ascall = BIT(data, 26);
	}
	COMBINE_DATA(&m_ccobctl0);
}

// TODO: timings are sketchy and not known
// ARM lock line is directly tied to Madam, which is raised when CEL engine is running.
// CEL is paused when any irq is issued at the end of current CEL (so during fetch phase)
// resumed by triggering SPRCNTU port (manually in SW);
// cfr. 3do_try alternating Sanyo/3do logos spins (way too fast)

// Test cases for the timings:
// - ssf2xj (roughly in sync with intro);
// - bam (seems too fast now);
// - cfodder (gameplay);
TIMER_CALLBACK_MEMBER(madam_device::cel_tick_cb)
{
	u32 tick_time;

	switch(m_cel.state)
	{
		case IDLE:
			break;
		case FETCH_PARAMS:
		{
			tick_time = 1;

			m_cel.current_ccb = m_dma32_read_cb(m_cel.address);
			LOGCEL("CEL fetch params [%08x] flags=%08x\n", m_cel.address, m_cel.current_ccb);
			m_cel.skip = !!BIT(m_cel.current_ccb, 31);
			m_cel.last = !!BIT(m_cel.current_ccb, 30);
			const bool npabs = !!BIT(m_cel.current_ccb, 29);

			const u32 next_addr = m_dma32_read_cb(m_cel.address + 0x04);

			if (npabs)
				m_cel.next_ptr = next_addr;
			else
			{
				// - crshburn uses this as soon as it starts using the engine
				// - madden wants this at +8 for helmets in main menu
				// NOTE: this, spabs and ppabs are offset against the address where they fetch
				// i.e. address would be internally incrementing at every single enabled iteraction
				LOGCEL("    RELNEXT %08x\n", next_addr);
				m_cel.next_ptr = m_cel.address + (s32)next_addr + 8;
			}

			// safety net for potentially errand pointer(s) that would cause very bad side effects.
			// TODO: it should cause an ARM ABORT with PrivBits set (if ever implemented by HW)
			if (!m_cel.last && (!m_cel.next_ptr || m_cel.next_ptr & ~0x3F'FFFF))
			{
				// - orbatak: npabs=1, essentially everywhere
				LOGCEL("CEL engine bad next_ptr at %08x with npabs %d (current %08x next_addr %08x)\n", m_cel.address, npabs, m_cel.next_ptr, next_addr);
				m_cel.last = 1;
			}

			if (m_cel.skip && m_cel.last)
			{
				LOGCEL("Skip + Last, done\n");
				m_statbits |= (1 << 6);
				cel_stop_w(0, 0, 0xffffffff);
				return;
			}
			else if (m_cel.skip)
			{
				LOGCEL("Skip, move to next CCB\n");
				m_cel.state = FETCH_PARAMS;
				m_cel.address = m_cel.next_ptr;
				m_cel_timer->adjust(attotime::from_ticks(1 * 2, this->clock()));
				return;
			}
			else if (!m_cel.last)
			{
				// add an extra tick for actually fetching next ptr
				tick_time += 1;
			}

			const bool spabs = !!BIT(m_cel.current_ccb, 28);
			const bool ppabs = !!BIT(m_cel.current_ccb, 27);
			const bool ldsize = !!BIT(m_cel.current_ccb, 26);
			const bool ldprs = !!BIT(m_cel.current_ccb, 25);
			const bool ldpixc = !!BIT(m_cel.current_ccb, 24);
			LOGCEL("    CCB skip=%d last=%d npabs=%d spabs=%d ppabs=%d ldsize=%d ldprs=%d ldpixc=%d\n"
				, m_cel.skip
				, m_cel.last
				, npabs
				, spabs
				, ppabs
				, ldsize
				, ldprs
				, ldpixc
			);
			const bool ldplut = !!BIT(m_cel.current_ccb, 23);
			m_cel.ccbpre = !!BIT(m_cel.current_ccb, 22);
			const bool yoxy = !!BIT(m_cel.current_ccb, 21);
			LOGCEL("        ldplut=%d ccbpre=%d yoxy=%d |acsc=%d alsc=%d & ascall=%d| acw=%d accw=%d twd=%d\n"
				, ldplut
				, m_cel.ccbpre
				, yoxy
				// ACSC/ALSC: CEL super clipping/line super clipping
				// (both needs ASCALL to be enabled first)
				, BIT(m_cel.current_ccb, 20)
				, BIT(m_cel.current_ccb, 19)
				, m_cel_master_sw.ascall
				// ACW/ACCW: enable clockwise/counterclockwise rendering
				// applies at CEL level
				, BIT(m_cel.current_ccb, 18)
				, BIT(m_cel.current_ccb, 17)
				// TWD: terminate CEL if wrong direction is encountered
				// i.e. backface culling, per-pixel
				, BIT(m_cel.current_ccb, 16)
			);
			m_cel.pxor = !!BIT(m_cel.current_ccb, 11);
			m_cel.useav = !!BIT(m_cel.current_ccb, 10);
			m_cel.packed = !!BIT(m_cel.current_ccb, 9);
			LOGCEL("        lce=%d ace=%d maria=%d pxor=%d useav=%d packed=%d\n"
				// LCE: Lock the 2 corner engines
				, BIT(m_cel.current_ccb, 15)
				// ACE: Allow second corner option
				, BIT(m_cel.current_ccb, 14)
				//, BIT(m_cel.current_ccb, 13) spare
				// MARIA: '1' Regional fill '0' Speed fill (i.e. disable Projector action?)
				, BIT(m_cel.current_ccb, 12)
				, m_cel.pxor
				, m_cel.useav
				, m_cel.packed
			);

			m_cel.bgnd = !!BIT(m_cel.current_ccb, 5);
			m_cel.pluta = (m_cel.current_ccb & 0xe);

			// selects P-Mode behaviour (matters for alt_multiply)
			// 00=from decoder 01=<reserved> 10=P-Mode forced to zero 11=P-Mode forced to one
			// - aquawrld forces PIXC to use the upper nibble in Mermaid mode, cfr. below
			const u8 pover = (m_cel.current_ccb & 0x180) >> 7;

			m_cel.plutpos = !!BIT(m_cel.current_ccb, 6);
			// cache rather than storing the raw value for performance,
			// assume reserved setting to read from decoder.
			m_cel.pover_force_high = pover == 3 ? 0x0000'8000 : 0x0000'0000;
			m_cel.pover_mask = pover == 2 ? 0xffff'7fff : 0xffff'ffff;

			LOGCEL("        pover=%d plutpos=%d bgnd=%d noblk=%d pluta=%d\n"
				, pover
				, m_cel.plutpos
				, m_cel.bgnd
				, BIT(m_cel.current_ccb, 4)
				, m_cel.pluta
			);

			// should be easy to implement
			if (m_cel.pluta)
				popmessage("3do_madam.cpp: unsupported PLUTA CEL %d", m_cel.pluta);

			// relative spabs/ppabs offsets are trusted against orbatak
			// - bam uses negative PLUT addresses
			const u32 source_addr = m_dma32_read_cb(m_cel.address + 0x08);
			if (spabs)
				m_cel.source_ptr = source_addr;
			else
			{
				LOGCEL("    RELSOURCE %08x\n", source_addr);
				m_cel.source_ptr = m_cel.address + (s32)source_addr + 0xc;
			}
			tick_time ++;

			LOGCEL("    NEXTPTR %08x SOURCEPTR %08x ", m_cel.next_ptr, m_cel.source_ptr, m_cel.plut_ptr);

			// plut fetch is optional
			// TODO: find use cases when not
			if (ldplut)
			{
				const u32 plut_addr = m_dma32_read_cb(m_cel.address + 0x0c);
				if (ppabs)
					m_cel.plut_ptr = plut_addr;
				else
				{
					LOGCEL("RELPLUT %08x -> ", plut_addr);
					m_cel.plut_ptr = m_cel.address + (s32)plut_addr + 0x10;
				}
				// PLUTPTR tends to hold garbage when unused, avoid printing to make it less confusing.
				LOGCEL("PLUTPTR %08x", m_cel.plut_ptr);
				tick_time ++;
			}
			LOGCEL("\n");

			// TODO: verify what "current" means in context of X/Y base positions
			// is it the previously CEL loaded address or the actual pointer at the end of a CEL drawing?
			if (yoxy)
			{
				// +0x10 normal base
				const s32 xpos = (s32)(m_dma32_read_cb(m_cel.address + 0x10));
				const s32 ypos = (s32)(m_dma32_read_cb(m_cel.address + 0x14));
				// TODO: can be in 17.15 format (?)
				m_cel.xpos = (double)xpos / 65536.0;
				m_cel.ypos = (double)ypos / 65536.0;

				tick_time += 2;
			}
			LOGCEL("    xpos=%f ypos=%f\n", m_cel.xpos, m_cel.ypos );

			// from here onward the params are marked optional in "Working With a CCB"
			// - cpquazar uses all the !ldsize/!ldprs/!ldpixc in gameplay, minus !yoxy
			// - fifa, srmp4 and srmp5 depends on adjust base accordingly to not throw illegal setup
			//   glitches
			u32 opt_base = 0x18;

			if (ldsize)
			{
				// +0x18 normal base
				const s32 hdx = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x00);
				const s32 hdy = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x04);
				const s32 vdx = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x08);
				const s32 vdy = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x0c);
				m_cel.hdx = (double)hdx / 1048576.0;
				m_cel.hdy = (double)hdy / 1048576.0;
				m_cel.vdx = (double)vdx / 65536.0;
				m_cel.vdy = (double)vdy / 65536.0;

				tick_time += 4;
				opt_base += 0x10;
			}
			LOGCEL("    hdx=%f hdy=%f vdx=%f vdy=%f\n"
				, m_cel.hdx, m_cel.hdy
				, m_cel.vdx, m_cel.vdy
			);

			if (ldprs)
			{
				// +0x28 normal base
				const s32 hddx = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x00);
				const s32 hddy = (s32)m_dma32_read_cb(m_cel.address + opt_base + 0x04);
				m_cel.hddx = (double)hddx / 1048576.0;
				m_cel.hddy = (double)hddy / 1048576.0;

				tick_time += 2;
				opt_base += 8;
			}
			LOGCEL("    hddx=%f hddy=%f\n", m_cel.hddx, m_cel.hddy);

			if (ldpixc)
			{
				// +0x30 normal base
				m_cel.pixc = m_dma32_read_cb(m_cel.address + opt_base);
				tick_time += 1;
				LOGCEL("    pixc=%08x\n", m_cel.pixc);

				// NOTE: [0] / [1] are P-bits settings, by default selectable with MSB of the decoder data.
				// doc contradicts itself with the nibble format,
				// cfr. pover == 2 aquawrld definitely wants high nibble = [1] sets pixc=1f003f00.

				// - doom sets pixc=0000xxxx, marking basically everything with MF/DF settings as 0.
				constexpr u8 df_table[4] = { 4, 1, 2, 3 };

				for (int i = 0; i < 2; i++)
				{
					const u8 nibble = i * 16;

					// 31 / 15 1S: primary source (0=decoder 1=fb pixel)
					m_cel.pixc_1s[i] = BIT(m_cel.pixc, 15 + nibble);

					// MS: PMV source 00=CCB 01=decoder AMV, 10=decoder PMV & PDV 11=decoder PMV
					m_cel.pixc_ms[i] = BIT(m_cel.pixc, 13 + nibble, 2);
					// MF: sets PMV if MS == 0
					m_cel.pixc_mf[i] = BIT(m_cel.pixc, 10 + nibble, 3) + 1;

					// DF: sets PDV if MS != 2
					m_cel.pixc_df[i] = df_table[BIT(m_cel.pixc, 8 + nibble, 2)];

					// 23-22 / 7-6: 2S secondary source 00=0 01=CCB 10=fb pixel 11=from decoder
					m_cel.pixc_2s[i] = BIT(m_cel.pixc, 6 + nibble, 2);

					// 21-17 / 5-1: AV secondary source starting value with 2S=1
					//              alternatively used as OP selector with useav=1 (cfr. below)
					m_cel.pixc_av[i] = BIT(m_cel.pixc, 1 + nibble, 4);

					// 16 / 0: 2D secondary divider value (value + 1)
					m_cel.pixc_2d[i] = BIT(m_cel.pixc, 0 + nibble);
					LOGCEL("    P[%d] 1S: %d MS %d MF %d DF %d | 2S: %d AV %02x 2D %d\n"
						, i
						, m_cel.pixc_1s[i], m_cel.pixc_ms[i], m_cel.pixc_mf[i], m_cel.pixc_df[i]
						, m_cel.pixc_2s[i], m_cel.pixc_av[i], m_cel.pixc_2d[i]
					);

					// TODO: definitely need an use case
					if (m_cel.useav && (m_cel.pixc_av[i] & 0x18) == 0x18)
						popmessage("3do_madam.cpp: unemulated USEAV with PIXC AV[%d] SDV == 3", i);
				}

				opt_base += 4;
			}

			// fetch the Preamble words
			// May as well do it here because ...
			if (m_cel.ccbpre)
			{
				// +0x34/+0x38 normal bases
				m_cel.pre0 = m_dma32_read_cb(m_cel.address + opt_base);
				tick_time ++;
				opt_base += 4;
				LOGCEL("    pre0=%08x ", m_cel.pre0);
				if (!m_cel.packed)
				{
					m_cel.pre1 = m_dma32_read_cb(m_cel.address + opt_base);
					LOGCEL("pre1=%08x", m_cel.pre1);
					tick_time ++;
					opt_base += 4;
				}
				LOGCEL("\n");
			}
			else
			{
				m_cel.pre0 = m_dma32_read_cb(m_cel.source_ptr + 0x00);
				m_cel.source_ptr += 4;
				tick_time ++;
				LOGCEL("    pre0=%08x ", m_cel.pre0);
				if (!m_cel.packed)
				{
					m_cel.pre1 = m_dma32_read_cb(m_cel.source_ptr + 0x00);
					m_cel.source_ptr += 4;
					tick_time ++;
					LOGCEL("pre1=%08x", m_cel.pre1);
				}
				LOGCEL("\n");
			}

			// ... we have to take an intermediate step in case the CEL is compressed
			m_cel.state = m_cel.packed ? DECOMPRESS : DRAW;
			m_cel_timer->adjust(attotime::from_ticks(1 + (tick_time >> 2), this->clock()));

			break;
		}
		case DECOMPRESS:
		{
			tick_time = cel_decompress();
			if (tick_time)
			{
				m_cel.state = DRAW;
				m_cel_timer->adjust(attotime::from_ticks(1 + (tick_time >> 2), this->clock()));
			}
			break;
		}
		case DRAW:
		{
			tick_time = 1;

			// bits 31-28, 23-16 and 5 are <reserved>

			// vcnt is 15-6
			// - soccerkd sets reserved part for background in gamemplay, causing corruption
			//   if not masked properly.
			const u16 vcnt = ((m_cel.pre0 >> 6) & 0x3ff) + 1;
			const bool uncoded = !!BIT(m_cel.pre0, 4);
			const u8 bpp = (m_cel.pre0 >> 0) & 0x7;
			static const char *const BPP_VALUES[8] = { "<0 reserved>", "1bpp", "2bpp", "4bpp", "6bpp", "8bpp", "16bpp", "<7 reserved>" };

			// - ssf2xj "Select Game Speed" in Arcade mode
			// - fifa text kerning
			const u8 skipx = (m_cel.pre0 >> 24) & 0xf;

			LOGCEL("    skipx=%d vcnt=%d uncoded=%d rep8=%d bpp=%d (%s)\n"
				, skipx
				, vcnt
				, uncoded
				, BIT(m_cel.pre0, 3)
				, bpp
				, BPP_VALUES[bpp]
			);
			// woffset8 should be bits 31-24 -> 7-0
			// (doc claims integer, signed?)
			// - demoman triggers this on flame transitions with 0xff, no noticeable difference (?)
			const u16 woffset8 =  ((m_cel.pre1 >> 24) & 0xff) + 2;
			const u16 woffset10 = ((m_cel.pre1 >> 16) & 0x3ff) + 2;
			// NOTE: matters only for unpacked CELs
			const u16 woffset = bpp >= 5 ? woffset10 : woffset8;
			const bool lrform = !!BIT(m_cel.pre1, 11);
			const u16 tlhpcnt = ((m_cel.pre1 >> 0) & 0x7ff) + 1;
			LOGCEL("    woffset(%d)=%d noswap=%d unclsb=%d lrform=%d tlhpcnt=%d\n"
				, 8 + ((bpp >= 5) * 2)
				, woffset
				, BIT(m_cel.pre1, 14)
				, (m_cel.pre1 >> 12) & 3
				, lrform
				, tlhpcnt
			);

			//const u16 xclip = m_regis.xclip;
			//const u16 yclip = m_regis.yclip;
			//const u16 src_pitch = m_regis.fb_pitch[0];
			//const u16 dst_pitch = m_regis.fb_pitch[1];

			// encode source addressing in an easy to digest inner loop form
			const u8 actual_src_mode = m_cel.packed ? 32 : (bpp << 2) | (uncoded << 1) | lrform;

			{
				double actual_hdx = m_cel.hdx;
				double actual_hdy = m_cel.hdy;

				u8 pixc_mode_setting[2];

				pixc_mode_setting[0] = (m_cel.pixc_1s[0] << 2) | (m_cel.pixc_2s[0] << 0);
				pixc_mode_setting[1] = (m_cel.pixc_1s[1] << 2) | (m_cel.pixc_2s[1] << 0);

				const u8 op_mode = (m_cel.pxor << 1) | m_cel.useav;

				// Determine Projector fill action outside the loop
				// TODO: rectangle fills only for now
				// - cpubach uses "hdx=0 hdy=-1 vdx=256 vdy=1" for musical score horizontal lines
				// - eyetyph HP bars becomes hdx=~1.6, which won't hit this
				// - virtuoso definitely wants to disable this thru ACCW=0 "hdx=-10 hdy=0 vdx=0 vdy=8.75"
				//   when player is very close to walls behind him.
				const double abs_hdx = std::abs(m_cel.hdx);
				const double abs_vdy = std::abs(m_cel.vdy);
				const bool projector_fill = (abs_hdx >= 2.0 || abs_vdy >= 2.0) && m_cel.hddx == 0.0 && m_cel.hddy == 0.0;

				const double proj_x_max = projector_fill ? std::max<double>(abs_hdx, 1.0) : 0.0;
				const double proj_y_max = projector_fill ? std::max<double>(abs_vdy, 1.0) : 0.0;

				const double proj_x_dir = m_cel.hdx >= 0.0 ? 1 : -1;
				const double proj_y_dir = m_cel.vdy >= 0.0 ? 1 : -1;

				// lrform enabled doubles vcnt
				// - plumber choice screen
				// - conandl FMV playbacks
				// - retfire main menu
				for (int y = 0; y < vcnt << lrform; y++)
				{
					for (int x = 0; x < tlhpcnt - skipx; x++)
					{
						// According to "The Projector" section this floors down,
						// discarding the fractional part
						int ypos = (s32)(m_cel.ypos + y * m_cel.vdy + x * actual_hdy);
						if (!check_y_clip_normal(ypos))
							continue;

						int xpos = (s32)(m_cel.xpos + x * actual_hdx + y * m_cel.vdx);
						if (!check_x_clip_normal(xpos))
							continue;

						u32 src_data = (this->*get_pixel_table[actual_src_mode])(x + skipx, y, woffset);

						// opaque check, don't draw if resulting pen is pure black or
						// if packed CEL discarded it.
						// TODO: is it really pure black for PLUT based CELs, or index=0?
						if ((!(src_data & 0x7fff) && !m_cel.bgnd) || src_data & CEL_TRANSPARENT)
							continue;

						src_data |= m_cel.pover_force_high;
						src_data &= m_cel.pover_mask;

						const bool p_mode = BIT(src_data, 15);
						const u8 pixc_mode = pixc_mode_setting[p_mode];

						u16 res_data = (this->*pixc_mix_table[pixc_mode])(xpos, ypos, src_data, p_mode, op_mode);
						// NOTE: x/y may be the CEL origin not the fb destination ...
						res_data = (this->*vh_interpolate_table[m_cel.plutpos])(xpos, ypos, src_data, res_data);

						set_fb_pixel(xpos, ypos, res_data);

						// Projector fill from here if we have a CEL
						// Essentially similar as above minus that we already have a source pixel
						// TODO: handle cases where CEL would cross over clipping range
						// i.e. something around screen pixel X=-100.0 HDX=200.0
						for (double yi = 0; yi < proj_y_max; yi+= 1.0)
						{
							for (double xi = 0; xi < proj_x_max; xi+= 1.0)
							{
								int ypos_i = (s32)(ypos + yi * proj_y_dir);
								if (!check_y_clip_normal(ypos_i))
									continue;

								int xpos_i = (s32)(xpos + xi * proj_x_dir);
								if (!check_x_clip_normal(xpos_i))
									continue;

								u16 res_data = (this->*pixc_mix_table[pixc_mode])(xpos_i, ypos_i, src_data, p_mode, op_mode);

								res_data = (this->*vh_interpolate_table[m_cel.plutpos])(xpos_i, ypos_i, src_data, res_data);

								set_fb_pixel(xpos_i, ypos_i, res_data);
							}
						}

						// TODO: add extra timing depending on mixing mode use at least
						tick_time += 3;
					}

					actual_hdx += m_cel.hddx;
					actual_hdy += m_cel.hddy;
				}

				LOGCEL("CEL Time drawing %d\n", tick_time);
			}

			if (m_cel.last)
			{
				m_statbits |= (1 << 6);
				cel_stop_w(0, 0, 0xffffffff);
			}
			else
			{
				m_cel.state = FETCH_PARAMS;
				m_cel.address = m_cel.next_ptr;
				m_cel_timer->adjust(attotime::from_ticks(1 + (tick_time >> 2), this->clock()));
			}

			break;
		}
	}
}

// TODO: these are fns because we eventually need to branch thru various clipping modes
// Line Super Clipping, CEL Super Clipping and perhaps ACW/ACCW/TWD for Projector
bool madam_device::check_y_clip_normal(int ypos)
{
	return ypos == std::clamp<unsigned>(ypos, 0, m_regis.yclip);
}

bool madam_device::check_x_clip_normal(int xpos)
{
	return xpos == std::clamp<unsigned>(xpos, 0, m_regis.xclip);
}

u16 madam_device::get_fb_pixel(int xpos, int ypos)
{
	const u16 fb_pitch = m_regis.fb_pitch[0];

	u32 fb_address = m_regctl2;
	fb_address += ((ypos & ~1) * fb_pitch) << 2;
	fb_address += (xpos << 2);

	u32 dst_data = m_dma32_read_cb(fb_address);
	u8 dst_shift = (~ypos & 1) * 16;
	return (dst_data >> dst_shift) & 0x7fff;
}

void madam_device::set_fb_pixel(int xpos, int ypos, u16 pix_data)
{
	const u16 fb_pitch = m_regis.fb_pitch[1];

	u32 dst_address = m_regctl3;
	dst_address += ((ypos & ~1) * fb_pitch) << 2;
	dst_address += (xpos << 2);

	u32 dst_data = m_dma32_read_cb(dst_address);
	u8 dst_shift = (~ypos & 1) * 16;
	dst_data &= dst_shift ? 0xffff : 0xffff0000;

	m_dma32_write_cb(dst_address, (pix_data << dst_shift) | dst_data);
}

/******************
 *
 * PIXC mixing/math fns
 *
 *****************/

std::tuple<u8, u8, u8> madam_device::convert_cel_primary_source(u32 cel_data, bool p_mode)
{
	u8 ms_mode = m_cel.pixc_ms[p_mode];
	s16 r = (cel_data & 0x7c00) >> 10;
	s16 g = (cel_data & 0x03e0) >> 5;
	s16 b = (cel_data & 0x001f) >> 0;

	u8 pmv_r, pmv_g, pmv_b, pdv;
	std::tie(pmv_r, pmv_g, pmv_b, pdv) = (this->*pixc_ms_table[ms_mode])(cel_data, p_mode);
	const u8 sdv = m_cel.pixc_2d[p_mode];

	// NOTE: the primary source also needs to be scaled down by the secondary divider
	// - gex sets 2D 1 in one of the P ends (i.e. 0x1f001f01) for background shading
	// - cpquazar needs it for status bar to not look too bright
	r = std::min(std::max((r * pmv_r) >> (pdv + sdv), 0), 0x1f);
	g = std::min(std::max((g * pmv_g) >> (pdv + sdv), 0), 0x1f);
	b = std::min(std::max((b * pmv_b) >> (pdv + sdv), 0), 0x1f);

	return std::make_tuple(r, g, b);
}

std::tuple<u8, u8, u8> madam_device::convert_secondary_source(u16 pix_data, bool p_mode)
{
	const u8 sdv = m_cel.pixc_2d[p_mode];

	const u8 r = (pix_data & 0x7c00) >> (10 + sdv);
	const u8 g = (pix_data & 0x03e0) >> (5 + sdv);
	const u8 b = (pix_data & 0x001f) >> (0 + sdv);

	return std::make_tuple(r, g, b);
}

std::tuple<u8, u8, u8> madam_device::convert_fb_primary_source(u16 fb_data, u32 cel_data, bool p_mode)
{
	const u8 ms_mode = m_cel.pixc_ms[p_mode];

	u8 pmv_r, pmv_g, pmv_b, pdv;
	std::tie(pmv_r, pmv_g, pmv_b, pdv) = (this->*pixc_ms_table[ms_mode])(cel_data, p_mode);
	const u8 sdv = m_cel.pixc_2d[p_mode];

	s16 r = (fb_data & 0x7c00) >> 10;
	s16 g = (fb_data & 0x03e0) >> 5;
	s16 b = (fb_data & 0x001f) >> 0;

	r = std::min(std::max((r * pmv_r) >> (pdv + sdv), 0), 0x1f);
	g = std::min(std::max((g * pmv_g) >> (pdv + sdv), 0), 0x1f);
	b = std::min(std::max((b * pmv_b) >> (pdv + sdv), 0), 0x1f);

	return std::make_tuple(r, g, b);
}

/******************
 * Multiply Primary Source
 *****************/

const madam_device::pixc_ms_func madam_device::pixc_ms_table[4] =
{
	&madam_device::pixc_ms_0,
	&madam_device::pixc_ms_1,
	&madam_device::pixc_ms_2,
	&madam_device::pixc_ms_3
};

std::tuple<u8, u8, u8, u8> madam_device::pixc_ms_0(u32 cel_data, bool p_mode)
{
	const u8 pmv = m_cel.pixc_mf[p_mode];
	const u8 pdv = m_cel.pixc_df[p_mode];

	return std::make_tuple(pmv, pmv, pmv, pdv);
}

std::tuple<u8, u8, u8, u8> madam_device::pixc_ms_1(u32 cel_data, bool p_mode)
{
	const u8 pdv = m_cel.pixc_df[p_mode];

	u16 amv_data = (cel_data >> CEL_AMV_SHIFT) & 0x1ff;

	const u8 r_amv = ((amv_data >> 6) & 7) + 1;
	const u8 g_amv = ((amv_data >> 3) & 7) + 1;
	const u8 b_amv = ((amv_data >> 0) & 7) + 1;

	return std::make_tuple(r_amv, g_amv, b_amv, pdv);
}

std::tuple<u8, u8, u8, u8> madam_device::pixc_ms_2(u32 cel_data, bool p_mode)
{
	const u8 pmv = (cel_data & 0x7) + 1;
	// "the top 2 bits" ... demoman flame mask wants 10-11 not 13-14 ...
	const u8 pdv = (cel_data >> 10) & 3;

	return std::make_tuple(pmv, pmv, pmv, pdv);
}

// doc claims "set the bottom 3 bits as color decoder", which can't work with shanghtt ramping,
// and in turn definitely wants individual gun control for gameplay to have arbitrary tinted BGs
// cfr. https://www.youtube.com/watch?v=ScbGhNnxJdE for real HW ref.
// PDV = 2 is a guess.
std::tuple<u8, u8, u8, u8> madam_device::pixc_ms_3(u32 cel_data, bool p_mode)
{
	const u8 pmv_r = ((cel_data >> 12) & 7) + 1;
	const u8 pmv_g = ((cel_data >> 7) & 7) + 1;
	const u8 pmv_b = ((cel_data >> 2) & 7) + 1;
	const u8 pdv = 2;

	return std::make_tuple(pmv_r, pmv_g, pmv_b, pdv);
}

/******************
 * Mixing
 *****************/

const madam_device::pixc_mix_func madam_device::pixc_mix_table[8] =
{
	// 1S: 0 2S: 0
	&madam_device::pixc_cel_0,
	// 1S: 0 2S: 1
	&madam_device::pixc_cel_ccb,
	// 1S: 0 2S: 2
	&madam_device::pixc_cel_fb,
	// 1S: 0 2S: 3
	&madam_device::pixc_cel_cel,

	// 1S: 1 2S: 0
	&madam_device::pixc_fb_0,
	// 1S: 1 2S: 1
	&madam_device::pixc_fb_ccb,
	// 1S: 1 2S: 2
	&madam_device::pixc_fb_fb,
	// 1S: 1 2S: 3
	&madam_device::pixc_fb_cel
};

// the standard replace mode, just make sure to convert potential AMV here
u16 madam_device::pixc_cel_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	std::tie(r, g, b) = convert_cel_primary_source(cel_data, p_mode);

	if (!op_mode)
		return (r << 10) | (g << 5) | b;

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, r, g, b, 0, 0, 0);
}

// TODO: find use cases
u16 madam_device::pixc_cel_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	std::tie(r, g, b) = convert_cel_primary_source(cel_data, p_mode);
	const u8 sdv = m_cel.pixc_2d[p_mode];
	const u8 av = m_cel.pixc_av[p_mode] >> sdv;

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, r, g, b, av, av, av);
}

// - retfire gameplay
// - roadrash main menu blend
// - waywarr character select
// - cpquazar gameplay status bar (denote slightly transparent)
// - plumber choice screen
u16 madam_device::pixc_cel_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 cel_r, cel_g, cel_b;
	std::tie(cel_r, cel_g, cel_b) = convert_cel_primary_source(cel_data, p_mode);

	u8 fb_r, fb_g, fb_b;
	std::tie(fb_r, fb_g, fb_b) = convert_secondary_source(get_fb_pixel(xpos, ypos), p_mode);

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], !m_cel.pixc_2d[p_mode], cel_r, cel_g, cel_b, fb_r, fb_g, fb_b);
}

// TODO: broken
// - doom gameplay
u16 madam_device::pixc_cel_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r_1s, g_1s, b_1s;
	std::tie(r_1s, g_1s, b_1s) = convert_cel_primary_source(cel_data, p_mode);
	u8 r_2s, g_2s, b_2s;
	std::tie(r_2s, g_2s, b_2s) = convert_secondary_source(cel_data, p_mode);

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, r_1s, g_1s, b_1s, r_2s, g_2s, b_2s);
}

// 1S: 1 (framebuffer "CFBD")

// - shadows in fighting games
// TODO: waywarr shadows, enables useav
u16 madam_device::pixc_fb_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	std::tie(r, g, b) = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode);

	if (!op_mode)
		return (r << 10) | (g << 5) | b;

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, r, g, b, 0, 0, 0);
}

// - shanghtt (fade-in/-outs, gameplay)
u16 madam_device::pixc_fb_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	std::tie(r, g, b) = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode);

	const u8 sdv = m_cel.pixc_2d[p_mode];
	const u8 av = m_cel.pixc_av[p_mode] >> sdv;

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 1, r, g, b, av, av, av);
}

// TODO: find use cases
u16 madam_device::pixc_fb_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	const u16 fb_data = get_fb_pixel(xpos, ypos);
	u8 r_1s, g_1s, b_1s;
	std::tie(r_1s, g_1s, b_1s) = convert_fb_primary_source(fb_data, cel_data, p_mode);
	u8 r_2s, g_2s, b_2s;
	std::tie(r_2s, g_2s, b_2s) = convert_secondary_source(fb_data, p_mode);

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, r_1s, g_1s, b_1s, r_2s, g_2s, b_2s);
}

// - sailormn title screen blink
// TODO: megarace useav for blended score bar in gameplay
u16 madam_device::pixc_fb_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 fb_r, fb_g, fb_b;
	std::tie(fb_r, fb_g, fb_b) = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode);

	u8 cel_r, cel_g, cel_b;
	std::tie(cel_r, cel_g, cel_b) = convert_secondary_source(cel_data, p_mode);

	return (this->*pixc_math_table[op_mode])(m_cel.pixc_av[p_mode], 0, fb_r, fb_g, fb_b, cel_r, cel_g, cel_b);
}

/******************
 * PIXC Math
 *****************/

const madam_device::pixc_math_func madam_device::pixc_math_table[4] =
{
	&madam_device::pixc_math_normal,
	&madam_device::pixc_math_useav,
	&madam_device::pixc_math_pxor,
	// TODO: not exactly sure how this would work
//  &madam_device::pixc_math_useav_pxor
	&madam_device::pixc_math_pxor
};

// TODO: not entirely clear how to select avg
// doesn't seem from a setting, rather depends on what are the two sources and maybe PIXC 2D?
// - roadrash (main menu) and waywarr (character select) are the two opposing examples
u16 madam_device::pixc_math_normal(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	const u16 r = std::min((r1s + r2s) >> avg, 0x1f);
	const u16 g = std::min((g1s + g2s) >> avg, 0x1f);
	const u16 b = std::min((b1s + b2s) >> avg, 0x1f);

	return (r & 0x1f) << 10 | (g & 0x1f) << 5 | (b & 0x1f);
}

// useav=1
// ---x x--- SDV
// ---0 0--- x >> 0
// ---0 1--- x >> 1
// ---1 0--- x >> 2
// ---1 1--- use src bottom two bits (and potentially enable >> 3?)
// ---- -x-- 1: disables wrapping
// ---- --x- 1: enable sign extension of secondary source
// ---- ---x 1: subtractive blending 0: additive blending
// TODO: verify most of this
// so far seen in the wild is either AV = 0 or 8
u16 madam_device::pixc_math_useav(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	s16 res_r = (s16)r1s;
	s16 res_g = (s16)g1s;
	s16 res_b = (s16)b1s;

	s16 second_r = (s16)r2s;
	s16 second_g = (s16)g2s;
	s16 second_b = (s16)b2s;

	// AV_SEX_2S: extend sign extension
	if (BIT(av_mode, 1))
	{
		second_r = util::sext(second_r, 4);
		second_g = util::sext(second_g, 4);
		second_b = util::sext(second_b, 4);
	}

	// AV_INVERT_2S: subtract instead of add
	if (BIT(av_mode, 0))
	{
		res_r -= second_r;
		res_g -= second_g;
		res_b -= second_b;
	}
	else
	{
		res_r += second_r;
		res_g += second_g;
		res_b += second_b;
	}

	const u8 sdv = (av_mode >> 3) & 3;

	// don't also use the avg for normal mode, sailormn blink cares.
	res_r >>= sdv;
	res_g >>= sdv;
	res_b >>= sdv;

	// /AV_DOWRAP: disable wrapping if '1'
	if (!BIT(av_mode, 2))
	{
		res_r = std::min(std::max<int>(res_r, 0), 0x1f);
		res_g = std::min(std::max<int>(res_g, 0), 0x1f);
		res_b = std::min(std::max<int>(res_b, 0), 0x1f);
	}

	res_r &= 0x1f;
	res_g &= 0x1f;
	res_b &= 0x1f;

	return res_r << 10 | res_g << 5 | res_b;
}

// - slayer SSI logo
u16 madam_device::pixc_math_pxor(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	const u8 r = (r1s ^ r2s);
	const u8 g = (g1s ^ g2s);
	const u8 b = (b1s ^ b2s);

	return r << 10 | g << 5 | b;
}

/******************
 *
 * VH interpolator
 *
 *****************/

const madam_device::vh_interpolate_func madam_device::vh_interpolate_table[2] =
{
	&madam_device::vh_interpolate_subposition,
	&madam_device::vh_interpolate_plut
};

// TODO: stub
u16 madam_device::vh_interpolate_subposition(int xpos, int ypos, u16 cel_data, u16 pix_data)
{
	return pix_data;
}

// TODO: enough for virtuoso and not much else
// wants bit 15 as CLUT separator for the player avatar, which goes in AMY fixed at 0 due of swaphv
u16 madam_device::vh_interpolate_plut(int xpos, int ypos, u16 cel_data, u16 pix_data)
{
	bool v_bit = BIT(cel_data, m_cel_master_sw.v_output_bit);
	v_bit |= m_cel_master_sw.v_output_force_high;
	v_bit &= m_cel_master_sw.v_output_mask;

	return (v_bit << 15) | (pix_data & 0x7fff);
}

/******************
 *
 * Decompression
 *
 *****************/

const madam_device::get_woffset_func madam_device::get_woffset_table[2] =
{
	&madam_device::get_woffset8,
	&madam_device::get_woffset10
};

// TODO: verify rollover i.e. if a max woffset10 goes at 0x401 or goes back at +1
u16 madam_device::get_woffset8(u32 ptr)
{
	return m_dma8_read_cb(ptr) + 2;
}

u16 madam_device::get_woffset10(u32 ptr)
{
	const u8 vh = m_dma8_read_cb(ptr);
	const u8 vl = m_dma8_read_cb(ptr + 1);
	return ((vh << 8 | vl) & 0x3ff) + 2;
}

std::tuple<u8, u32> madam_device::fetch_byte(u32 ptr, u8 frac)
{
	u16 res = m_dma8_read_cb(ptr) << frac;
	if (frac)
	{
		const u8 shift = (8 - frac);
		const u8 mask = 0xff >> shift;
		ptr ++;
		res |= (m_dma8_read_cb(ptr) >> shift) & mask;
	}
	return std::make_tuple(res & 0xff, ptr);
}

const madam_device::fetch_rle_func madam_device::fetch_rle_table[16] =
{
	&madam_device::get_unemulated,  // 0: illegal
	&madam_device::get_unemulated,
	&madam_device::get_coded_1bpp,  // 1: 1bpp
	&madam_device::get_unemulated,
	&madam_device::get_coded_2bpp,  // 2: 2bpp
	&madam_device::get_unemulated,
	&madam_device::get_coded_4bpp,  // 3: 4bpp
	&madam_device::get_unemulated,
	&madam_device::get_coded_6bpp,  // 4: 6bpp
	&madam_device::get_unemulated,
	&madam_device::get_coded_8bpp,  // 5: 8bpp
	&madam_device::get_uncoded_8bpp,
	&madam_device::get_coded_16bpp, // 6: 16bpp
	&madam_device::get_uncoded_16bpp,
	&madam_device::get_unemulated,  // 7: illegal
	&madam_device::get_unemulated
};

// Stub for unemulated/illegal paths
// bpp = 0 coded: ssf2xj in versus mode
// TODO: verify me again, may be superseded by CEL relative addressing fix
std::tuple<u32, u32> madam_device::get_unemulated(u32 ptr, u8 frac)
{
	return std::make_tuple(0, ptr + 1);
};

// - demoman crosshair in gameplay
std::tuple<u32, u32> madam_device::get_coded_1bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	std::tie(idx, std::ignore) = fetch_byte(ptr, frac);

	// idx >>= 7;
	// idx &= 0x01;
	idx >>= 6;
	idx &= 0x02;

	return std::make_tuple((m_dma8_read_cb(plut_ptr + idx) << 8) | m_dma8_read_cb(plut_ptr + idx + 1), ptr);
}

// - sailormn cursor in character select
// - goalfh copyright lettering
// - orbatak score display
std::tuple<u32, u32> madam_device::get_coded_2bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	std::tie(idx, std::ignore) = fetch_byte(ptr, frac);

	// idx >>= 6;
	// idx &= 0x03;
	idx >>= 5;
	idx &= 0x06;

	return std::make_tuple((m_dma8_read_cb(plut_ptr + idx) << 8) | m_dma8_read_cb(plut_ptr + idx + 1), ptr);
}

// - 3do_try "3" charset
std::tuple<u32, u32> madam_device::get_coded_4bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	std::tie(idx, ptr) = fetch_byte(ptr, frac);

	// idx >>= 4;
	// idx &= 0x0f;
	idx >>= 3;
	idx &= 0x1e;

	return std::make_tuple((m_dma8_read_cb(plut_ptr + idx) << 8) | m_dma8_read_cb(plut_ptr + idx + 1), ptr);
}

// - 3do_fz1 / 3do_fz10
// - orbatak (in particular relative !spabs/!ppabs transitions)
// - shanghtt (for PIXC separation)
std::tuple<u32, u32> madam_device::get_coded_6bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	std::tie(idx, ptr) = fetch_byte(ptr, frac);

	// NOTE: pccc cc-- bitstream
	const u16 p_mode = BIT(idx, 7) << 15;

	// idx >>= 2;
	// idx &= 0x1f;
	idx >>= 1;
	idx &= 0x3e;

	const u16 plut_data = ((m_dma8_read_cb(plut_ptr + idx) << 8) | m_dma8_read_cb(plut_ptr + idx + 1));

	// what the PLUT says should be ignored in this
	return std::make_tuple((plut_data & 0x7fff) | p_mode, ptr);
//  return std::make_tuple(plut_data, ptr);
}

// - sailormn gameplay (DF = 3, used for background shading away from camera)
// - aquawrld (Mermaid mode)
// - oyajihmj versus screen (zoom letters shrink)
std::tuple<u32, u32> madam_device::get_coded_8bpp(u32 ptr, u8 frac)
{
	const u32 plut_ptr = m_cel.plut_ptr;
	u8 idx = m_dma8_read_cb(ptr);

	const u8 amv = (idx & 0xe0) >> 5;
	const u16 amv_extend = (amv << 6) | (amv << 3) | amv;

	idx <<= 1;
	idx &= 0x3e;

	const u16 src_data = (m_dma8_read_cb(plut_ptr + idx) << 8) | m_dma8_read_cb(plut_ptr + idx + 1);

//  const u16 dst_data = convert_8bpp_alt_multiply(src_data, alt_multiply);

	return std::make_tuple(src_data | (amv_extend << CEL_AMV_SHIFT), ptr + 1);
}

// - shanghtt (title background)
std::tuple<u32, u32> madam_device::get_uncoded_8bpp(u32 ptr, u8 frac)
{
	const u16 src_idx = m_dma8_read_cb(ptr);
	const u16 dst_data = (BIT(src_idx, 5, 3) << 12) | (BIT(src_idx, 2, 3) << 7) | (BIT(src_idx, 0, 2) << 3);

	return std::make_tuple(dst_data, ptr + 1);
}

// - 3do_try on Sanyo 3DO logo
// A wasteful use case, sets woffset10 and 2 bytes per color fetch for a PLUT lookup trip.
// TODO: actual SW should actually really use 32 PLUTs and the alternate multiply instead
std::tuple<u32, u32> madam_device::get_coded_16bpp(u32 ptr, u8 frac)
{
	const u32 plut_ptr = m_cel.plut_ptr;
	u8 idx = m_dma8_read_cb(ptr + 1);

	idx <<= 1;
	idx &= 0x7e;

	const u16 src_data = (m_dma8_read_cb(plut_ptr + idx) << 8) | (m_dma8_read_cb(plut_ptr + idx + 1));

	return std::make_tuple(src_data, ptr + 2);
}

// - 3do_gdo101
std::tuple<u32, u32> madam_device::get_uncoded_16bpp(u32 ptr, u8 frac)
{
	const u16 src_data = (m_dma8_read_cb(ptr) << 8) | m_dma8_read_cb(ptr + 1);

	return std::make_tuple(src_data, ptr + 2);
}

// LZ77 / LZSS alike
// NOTE: documentation claims that is actually faster to use packed CEL (RAM overhead?)
u32 madam_device::cel_decompress()
{
	u32 tick_time = 1;
	u32 source_ptr = m_cel.source_ptr;

	// NOTE: Must start at "PDAT" $+8 ($+4 being the calculated size including header)
	LOGCEL("    packed source_ptr: [%08x]\n", source_ptr);

	const u16 vcnt = ((m_cel.pre0 >> 6) & 0x3ff) + 1;
	const bool uncoded = !!BIT(m_cel.pre0, 4);
	const u8 bpp = (m_cel.pre0 >> 0) & 0x7;

	if ((bpp == 7)
		|| (bpp == 1 && uncoded)
		|| (bpp == 2 && uncoded)
		|| (bpp == 3 && uncoded)
		|| (bpp == 4 && uncoded)
		//|| (bpp == 5 && !uncoded)
		)
	{
		popmessage("3do_madam.cpp: unsupported Packed CEL %d %d %08x", bpp, uncoded, source_ptr);
		LOGCEL("Unemulated: bpp=%d uncoded=%d!\n", bpp, uncoded);
		m_statbits |= (1 << 6);
		cel_stop_w(0, 0, 0xffffffff);
		return 0;
	}

	if (bpp == 6 && !uncoded)
		popmessage("3do_madam.cpp: verify use of coded 16bpp (should have bad colors)");

	u16 tlhpcnt = 1;
	const u8 woffset_type = bpp >= 5;
	const u8 woffset_inc = woffset_type + 1;
	// Reminders:
	// - bpp == 0 and bpp == 7 are illegal
	// - bpp == 5 and 6 don't use the fractional part (matters only for anything below that)
	static const u8 frac_bits[8] = { 0, 1, 2, 4, 6, 8, 16, 0 };
	const u8 frac_inc = frac_bits[bpp];
	const u8 actual_rle_mode = (bpp << 1) | uncoded;
	// 1bpp and 2bpp are special: they have more than 1 intermediate byte step when drawing pixels.
	// For now we std::ignore the return pointer and count manually from here instead.
	const bool frac_byte_step = bpp == 1 || bpp == 2;
	u16 eol_markers[PACKED_PITCH]{};

	for (u16 yline = 0; yline < vcnt; yline ++)
	{
		u32 line_ptr = source_ptr;
		u16 woffset = (this->*get_woffset_table[woffset_type])(line_ptr);
		u32 next_ptr = line_ptr + woffset * 4;
		line_ptr += woffset_inc;
		tick_time += 1;

		u16 xpos = 0;
		u8 frac_bit = 0;
		u8 header = 0;
		while (line_ptr < next_ptr)
		{
			std::tie(header, line_ptr) = fetch_byte(line_ptr, frac_bit);

			const u8 packet_type = header >> 6;
			const u8 num_bytes = (header & 0x3f) + 1;
			u8 src;

			//frac_bit += 8;
			//frac_bit &= 7;
			// round up on even address
			if (frac_bit == 0)
				line_ptr ++;
			tick_time ++;
			u32 pixel_data = 0;
			switch (packet_type)
			{
				// PACK_TRANSPARENT
				case 2:
					for (src = 0; src < num_bytes; src++)
						m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = CEL_TRANSPARENT;

					tick_time ++;
					xpos += num_bytes;
					//line_ptr += 2;
					break;
				// PACK_REPEAT
				case 3:
					std::tie(pixel_data, line_ptr) = (this->*fetch_rle_table[actual_rle_mode])(line_ptr, frac_bit);
					frac_bit += frac_inc;
					frac_bit &= 7;

					if (!frac_bit && frac_byte_step)
						line_ptr ++;

					for (src = 0; src < num_bytes; src++)
						m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = pixel_data;

					tick_time ++;
					xpos += num_bytes;
					break;
				// PACK_LITERAL
				case 1:
					for (src = 0; src < num_bytes; src++)
					{
						//pixel_data = (m_dma8_read_cb(line_ptr) << 8) | m_dma8_read_cb(line_ptr + 1);
						std::tie(pixel_data, line_ptr) = (this->*fetch_rle_table[actual_rle_mode])(line_ptr, frac_bit);
						frac_bit += frac_inc;
						frac_bit &= 7;
						if (!frac_bit && frac_byte_step)
							line_ptr ++;

						tick_time ++;
						m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = pixel_data;
					}

					xpos += num_bytes;
					break;
				// PACK_EOL
				case 0:
					line_ptr = next_ptr;
					break;
			}
		}

		eol_markers[yline] = xpos;
		tlhpcnt = std::max<unsigned>(tlhpcnt, xpos);
		source_ptr = next_ptr;
	}

	// setup the preamble so that DRAW state knows what to do
	m_cel.pre1 = (tlhpcnt - 1);

	// A packed CEL is not necessarily rectangle, so we need to clear up a previous setup now that
	// we have the actual line extents. Location here is primarily performance oriented,
	// would tank if we 0-fill the full vector stack on every CEL.
	// - waywarr (in particular Bridge stage and Crimson Glory kick normals)
	// - cpquazar gameplay
	// - icebrk gameplay
	//if (m_cel.bgnd)
	{
		for (u16 yline = 0; yline < vcnt; yline ++)
		{
			const u16 x_marker = eol_markers[yline];
			if (x_marker < tlhpcnt)
			{
				const u32 base_y = yline * PACKED_PITCH;
				for (s16 xpos = x_marker; xpos < tlhpcnt; xpos ++)
					m_cel.buffer[base_y + (xpos % PACKED_PITCH)] = CEL_TRANSPARENT;
			}
		}
	}

	return tick_time;
}

/******************
 *
 * FB fetch fns
 *
 *****************/

const madam_device::get_pixel_func madam_device::get_pixel_table[32 + 1] =
{
	// 0 <invalid>
	&madam_device::get_pixel_0bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// 1bpp
	&madam_device::get_pixel_1bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// 2bpp
	&madam_device::get_pixel_2bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// 4bpp
	&madam_device::get_pixel_4bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// 6bpp
	&madam_device::get_pixel_6bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// 8bpp
	&madam_device::get_pixel_8bpp_coded_lrform0,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_8bpp_uncoded_lrform0,
	&madam_device::get_pixel_invalid,
	// 16bpp
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_16bpp_uncoded_lrform0,
	&madam_device::get_pixel_16bpp_uncoded_lrform1,
	// 7 <invalid>
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	&madam_device::get_pixel_invalid,
	// packed handling (directly extended from RLE)
	&madam_device::get_pixel_packed
};

u32 madam_device::get_pixel_invalid(int x, int y, u16 woffset)
{
	// arbitrary moire/mesh pattern so it will be obvious if triggered
	// (outputs a yellow-blue checkered flag)
	u16 src_data = BIT(x + y, 0) ? 0x001f : 0x7fe0;
	return src_data;
}

// bpp=0: undocumented/illegal
// - ssf2xj uses this for the 3do logo layer clearance at startup (with Projector rectangle fill)
u32 madam_device::get_pixel_0bpp_coded_lrform0(int x, int y, u16 woffset)
{
//  u32 cel_address = m_cel.source_ptr;
	// assume it would still require a PLUT trip (and probably PLUTA)
	const u32 plut_address = m_cel.plut_ptr;

	u16 src_data = (m_dma8_read_cb(plut_address) << 8) + (m_dma8_read_cb(plut_address + 1));

	return src_data;
}

// - plumber "SCORES" display on choice screens
u32 madam_device::get_pixel_1bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~7) >> 3;
	u8 src_shift = ~x & 7;

	//u16 plut_data = (m_dma32_read_cb(cel_address) >> (src_shift)) & 0x1;
	u16 plut_data = (m_dma8_read_cb(cel_address) >> src_shift) & 0x1;
	plut_data <<= 1;

	u16 src_data = (m_dma8_read_cb(plut_address + plut_data) << 8) + (m_dma8_read_cb(plut_address + plut_data + 1));

	return src_data;
}

// - bam/pbobble in gameplay (1st stage aid marker)
u32 madam_device::get_pixel_2bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~3) >> 2;
	u8 src_shift = ~x & 3;

	//u16 plut_data = (m_dma32_read_cb(cel_address) >> (src_shift * 2)) & 0x3;
	u16 plut_data = (m_dma8_read_cb(cel_address) >> (src_shift * 2)) & 0x3;
	plut_data <<= 1;

	u16 src_data = (m_dma8_read_cb(plut_address + plut_data) << 8) + (m_dma8_read_cb(plut_address + plut_data + 1));

	return src_data;
}

// - fz1/fz10 spinning RGB cube drops
// - Photo CD numerical indices
u32 madam_device::get_pixel_4bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~1) >> 1;
	u8 src_shift = ~x & 1;

	//u16 plut_data = (m_dma32_read_cb(cel_address) >> (src_shift * 4)) & 0xf;
	u16 plut_data = (m_dma8_read_cb(cel_address) >> (src_shift * 4)) & 0xf;
	plut_data <<= 1;

	u16 src_data = (m_dma8_read_cb(plut_address + plut_data) << 8) + (m_dma8_read_cb(plut_address + plut_data + 1));

	return src_data;
}

// - 'R' letter in "Welcome to the REAL world" for fz1
// - crshburn track background
u32 madam_device::get_pixel_6bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	// math would make more sense with / 3 ~ % 3 but the pitch would be off that way (dword boundary?)
	cel_address += (x / 4) * 3;
	u8 src_shift = (~x & 3) * 6;

	u16 plut_data = ((
		(m_dma8_read_cb(cel_address + 0) << 16) |
		(m_dma8_read_cb(cel_address + 1) << 8) |
		(m_dma8_read_cb(cel_address + 2))) >> src_shift) & 0x3f;

	const u16 p_mode = BIT(plut_data, 5) << 15;

	plut_data &= 0x1f;
	plut_data <<= 1;

	const u16 dst_data = (m_dma8_read_cb(plut_address + plut_data) << 8) + (m_dma8_read_cb(plut_address + plut_data + 1));

	return (dst_data & 0x7fff) | p_mode;
}

// - fz10 Storage Managers
// - demoman FMVs (options -> difficulty select, DF = 2)
// - cfodder gameplay (DF = 3)
u32 madam_device::get_pixel_8bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += x;
	//u8 src_shift = ~x & 3;

	const u8 byte_data = m_dma8_read_cb(cel_address);
	u16 plut_data = byte_data & 0x1f;
	plut_data <<= 1;

	const u8 amv = (byte_data & 0xe0) >> 5;
	const u16 amv_extend = (amv << 6) | (amv << 3) | amv;

	const u16 src_data = (m_dma8_read_cb(plut_address + plut_data) << 8) + (m_dma8_read_cb(plut_address + plut_data + 1));

//  const u16 dst_data = convert_8bpp_alt_multiply(src_data, alt_multiply);

	return (src_data) | (amv_extend << CEL_AMV_SHIFT);
}

// - megarace "now loading" / "prepare to race"
u32 madam_device::get_pixel_8bpp_uncoded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += x;
	//u8 src_shift = ~x & 3;
	const u8 src_ram = m_dma8_read_cb(cel_address);

	// extend RGB332 into 555, cfr. Figure 2 of The Pixel Decoder "PDC"
	// rep8 = 0 fills missing bits with 0
	// TODO: rep8 = 1 (unsupported) fills with high order bits.
	u16 src_data = (BIT(src_ram, 5, 3) << 12) | (BIT(src_ram, 2, 3) << 7) | (BIT(src_ram, 0, 2) << 3);

	return src_data;
}

// - BIOSes in general
u32 madam_device::get_pixel_16bpp_uncoded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~1) << 1;
	u8 src_shift = ~x & 1;

	const u16 src_data = m_dma32_read_cb(cel_address) >> (src_shift * 16);

	return src_data;
}

// - plumber choice screen
u32 madam_device::get_pixel_16bpp_uncoded_lrform1(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += ((y & ~1) * woffset) << 1;
	cel_address += x << 2;
	u8 src_shift = ~y & 1;

	const u16 src_data = m_dma32_read_cb(cel_address) >> (src_shift * 16);

	return src_data;
}

u32 madam_device::get_pixel_packed(int x, int y, u16 woffset)
{
	const u32 src_address = x + (y * PACKED_PITCH);

	u32 src_data = m_cel.buffer[src_address];
	return src_data;
}


/******************
 *
 * Mult(iplier) Math stack
 *
 ******************/

// TODO: details of this are sketchy
// in particular timings and what happens with creative use of it.
// - docthauz is reportedly slow on real HW
void madam_device::mult_start_process_w(offs_t offset, u32 data, u32 mem_mask)
{
	// any data > 0xf has kinky behaviour on HW
	if (mem_mask != 0xffff'ffff)
	{
		popmessage("Mult: illegal access attempt %08x & %08x", data, mem_mask);
		return;
	}

	switch(data)
	{
		// 0: swap
		case 0:
		{
			LOGMULT("SWAP\n");
			for (int i = 0; i < 4; i++)
				m_mult[16 + 8 + i] = m_mult[16 + 12 + i];

			break;
		}
		// 1: 4x4 MAC
		// - 3datlas, vgoalsc96 main menu, jparkint Brachiosaur stage
		// 2: 3x3 MAC
		// - slayer, docthauz, retfire
		// 3: 3x3 MAC w/divide and multiply
		// - poed, aitd, vgoalsc96 gameplay, goalfh
		case 1:
		case 2:
		case 3:
		{
			int x, y;
			s64 matrix_stack[4][4];
			const u8 op_size = 3 + (data == 1);
			const std::string op_types[] = { "4x4 MAC", "3x3 MAC", "3x3 MAC with N/Z" };

			// populate the *previous* operation result
			// i.e. perform a swap first
			for (x = 0; x < op_size; x++)
				m_mult[16 + 8 + x] = m_mult[16 + 12 + x];

			LOGMULT("%s: ", op_types[data - 1]);
			for (y = 0; y < op_size; y++)
			{
				for (x = 0; x < op_size; x++)
				{
					matrix_stack[x][y] = m_mult[x + y * 4];
					LOGMULT("%f ", (double)matrix_stack[x][y] / 65536.0);
				}
				LOGMULT("| ");
			}
			LOGMULT("\n");
			s64 b_bank[4];
			s64 result[4] { 0, 0, 0, 0 };

			for (x = 0; x < op_size; x++)
				b_bank[x] = m_mult[16 + x];

			LOGMULT("bank [%d]: %f %f %f\n", 16,
				(double)b_bank[0] / 65536.0, (double)b_bank[1] / 65536.0, (double)b_bank[2] / 65536.0);

			// perform dot product
			for (x = 0; x < op_size; x++)
			{
				for (y = 0; y < op_size; y++)
				{
					result[y] += matrix_stack[x][y] * b_bank[x];
				}
			}

			// perform N/Z normalization here
			// perspective division, scale coordinates by near-clipping plane (N) divided by depth (Z)
			// (x * (N/Z), y * (N/Z), Z)
			if (data == 3)
			{
				s64 n_base = (((s64)m_mult[32] << 32) | ((u32)m_mult[32 + 1]));
				s64 z = result[2];
				// TODO: verify what happens with Z == 0
				// In fixed-point this is application specific.
				// - poed triggers this at game startup
				s64 n_z = 0;

				if (z != 0)
					n_z = n_base / z;
				LOGMULT("N/Z = %f\n", (double)n_z / 65536.0);
				result[0] = (result[0] * n_z) >> 16;
				result[1] = (result[1] * n_z) >> 16;
			}

			LOGMULT("-----\nresult [%d] = ", 16 + 12);

			// TODO: how 4th value gets populated by a 3x3? Untouched? Zero? Other?
			// Requires a SW that mixes 4x4 with 3x3 ops (i.e. one after another)
			for (x = 0; x < op_size; x++)
			{
				m_mult[16 + 12 + x] = (s32)(result[x] >> 16);
				LOGMULT("%f ", (double)result[x] / 65536.0);
				//LOGMULT("%08x ", m_mult[bank_src + 8 + x]);
			}
			LOGMULT("\n\n");
			//m_mult_control ^= 0x10;
			break;
		}

		// 4: 4x1 MAC
		// 5: 1x1 MAC (4 sets)
		// 8: CCoB conversion
		// 9: CCoB conversion w/ pre-divided values
		// c: Small Divide
		// d: Big Divide (not implemented on stock 3do)

		// 6,7,a,b,e,f: <reserved>
		default:
			popmessage("Mult: unemulated or invalid trigger %02x & %08x", data, mem_mask);
			break;
	}
}
