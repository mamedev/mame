// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Angelo Salese

#include "emu.h"
#include "mga2064w.h"

#define LOG_WARN      (1U << 1)
#define LOG_ALIAS     (1U << 2) // log mgabase1 index setups thru the back door
#define LOG_DRAW      (1U << 3) // log drawing engine accesses
#define LOG_PIXELXFER (1U << 4) // log drawing pixel writes

#define VERBOSE (LOG_GENERAL | LOG_WARN | LOG_DRAW)
//#define LOG_OUTPUT_FUNC osd_printf_info
#include "logmacro.h"

#define LOGWARN(...)            LOGMASKED(LOG_WARN, __VA_ARGS__)
#define LOGALIAS(...)           LOGMASKED(LOG_ALIAS, __VA_ARGS__)
#define LOGDRAW(...)            LOGMASKED(LOG_DRAW, __VA_ARGS__)
#define LOGPIXELXFER(...)       LOGMASKED(LOG_PIXELXFER, __VA_ARGS__)

DEFINE_DEVICE_TYPE(MGA2064W, mga2064w_device, "mga2064w", "Matrox Millennium \"IS-STORM / MGA-2064W\"")

mga2064w_device::mga2064w_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: pci_card_device(mconfig, MGA2064W, tag, owner, clock)
	, device_memory_interface(mconfig, *this)
	, m_vga(*this, "vga")
	, m_bios(*this, "bios")
	, m_option(0)
{
	// TODO: class code strapped thru vgaboot strap pin MDQ<5>
	// i.e. can be 0x038000 if that's off
	set_ids(0x102b0519, 0x01, 0x030000, 0x00000000);
	m_mgabase1_real_space_config = address_space_config("mgabase1_regs", ENDIANNESS_LITTLE, 32, 14, 0, address_map_constructor(FUNC(mga2064w_device::mgabase1_map), this));
}

ROM_START( mga2064w )
	ROM_REGION32_LE( 0x10000, "bios", ROMREGION_ERASEFF )
	ROM_SYSTEM_BIOS( 0, "rev3", "Matrox Power Graphics Accelerator V2.4 IS-MGA-2064W R3" )
	ROMX_LOAD( "rev3.bin",     0x000000, 0x010000, CRC(cb623dab) SHA1(4dc10755613a8fa9599331d78995cfb15145440b), ROM_BIOS(0) )
	// TODO: verify label naming for these
	ROM_SYSTEM_BIOS( 1, "rev2", "Matrox Power Graphics Accelerator V1.9 IS-MGA-2064W R2 2MB" )
	ROMX_LOAD( "rev2_2mb.bin", 0x000000, 0x010000, CRC(253c352b) SHA1(a5cd7e1c4903fcc89ea04cc1911b8d010e6513d1), ROM_BIOS(1) )
	ROM_SYSTEM_BIOS( 2, "rev2_storm", "Matrox Power Graphics Accelerator V1.9 IS-STORM R2 (vbi)" )
	ROMX_LOAD( "rev2_storm4mb.vbi", 0x000000, 0x008000, CRC(35660abe) SHA1(36ec630507548e1ef5fa7fdd07852d936fb614e5), ROM_BIOS(2) )
	ROM_SYSTEM_BIOS( 3, "rev2_isstorm", "Matrox Power Graphics Accelerator V1.9 IS-STORM R2" )
	ROMX_LOAD( "matroxisstormr2.bin", 0x000000, 0x010000, CRC(0cfceda4) SHA1(26a4fe291c738b4b138b522beb37b7db1b639634), ROM_BIOS(3) )
	ROM_SYSTEM_BIOS( 4, "rev2_r2", "Matrox Power Graphics Accelerator V1.9 IS-MGA-2064W R2" )
	ROMX_LOAD( "matrox2064wr2.bin", 0x000000, 0x010000, CRC(79920e74) SHA1(d62d6a57c75f2266e3d0f85916f366d62ad56ce4), ROM_BIOS(4) )
ROM_END

const tiny_rom_entry *mga2064w_device::device_rom_region() const
{
	return ROM_NAME(mga2064w);
}

void mga2064w_device::device_add_mconfig(machine_config &config)
{
	screen_device &screen(SCREEN(config, "screen"));
	screen.set_raw(XTAL(25'174'800), 900, 0, 640, 526, 0, 480);
	screen.set_screen_update(m_vga, FUNC(matrox_vga_device::screen_update));

	MATROX_VGA(config, m_vga);
	m_vga->set_screen("screen");
	m_vga->set_vram_size(8*1024*1024);
}

void mga2064w_device::device_start()
{
	pci_card_device::device_start();
	// NOTE: following is swapped on G400
	add_map(    16*1024, M_MEM,          FUNC(mga2064w_device::mgabase1_map));
	add_map(8*1024*1024, M_MEM | M_PREF, FUNC(mga2064w_device::mgabase2_map));
	//  add_rom_from_region();

	add_rom((u8 *)m_bios->base(), 0x10000);

	save_item(NAME(m_option));
	save_item(NAME(m_mgabase1_real_index));
}

void mga2064w_device::device_reset()
{
	pci_card_device::device_reset();

	// bit 7 (PCI reserved) hardwired to 1 for continouous address/data stepping for read access
	command = 0x0080;
	// VGA snoop enabled only if OPTION vgaioen is enabled
	command_mask = 0x0023;
	// fast back-to-back capable, medium DEVSEL#
	status = 0x0280;

	// INTA#
	intr_pin = 1;

	// TODO: strapped
	m_option = (1 << 30) | (1 << 8);
	m_vga->set_option_interleave(0);

	// TODO: under soft reset
	m_mgabase1_real_index = 0;
	m_dwgreg.state = DRAW_IDLE;

	remap_cb();
}

device_memory_interface::space_config_vector mga2064w_device::memory_space_config() const
{
	return space_config_vector {
		std::make_pair(AS_IO, &m_mgabase1_real_space_config)
	};
}

void mga2064w_device::config_map(address_map &map)
{
	pci_card_device::config_map(map);
	map(0x40, 0x43).rw(FUNC(mga2064w_device::option_r), FUNC(mga2064w_device::option_w));
	map(0x44, 0x47).rw(FUNC(mga2064w_device::mga_index_r), FUNC(mga2064w_device::mga_index_w));
	map(0x48, 0x4b).rw(FUNC(mga2064w_device::mga_data_r), FUNC(mga2064w_device::mga_data_w));
}

void mga2064w_device::mgabase1_map(address_map &map)
{
	map(0x0000, 0x1bff).rw(FUNC(mga2064w_device::dmawin_idump_r), FUNC(mga2064w_device::dmawin_iload_w));
	// TODO: Power PC endian mode applies to ranges $1c00 ~ $1eff
	map(0x1c00, 0x1cff).m(FUNC(mga2064w_device::dwgreg_map));
	map(0x1d00, 0x1dff).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			space(AS_IO).write_dword(0x1c00 + offset * 4, data, mem_mask);
			draw_trigger();
		})
	);
//  map(0x1e00, 0x1eff) HSTREG Host registers
	map(0x1e10, 0x1e13).r(FUNC(mga2064w_device::fifo_status_r));
	map(0x1e14, 0x1e17).r(FUNC(mga2064w_device::status_r));
//  map(0x1e18, 0x1e1b) ICLEAR
//  map(0x1e1c, 0x1e1f) IEN
	map(0x1e20, 0x1e23).r(m_vga, FUNC(matrox_vga_device::vcount_r));
//  map(0x1e40, 0x1e43) Reset
//  map(0x1e54, 0x1e57) OPMODE
//  map(0x1f00, 0x1fff) VGA CRTC linear I/O
	map(0x1fb0, 0x1fdf).m(m_vga, FUNC(matrox_vga_device::io_map));
	map(0x3c00, 0x3c1f).m(m_vga, FUNC(matrox_vga_device::ramdac_ext_map));
//  map(0x3e00, 0x3fff) EXPDEV Expansion bus
}

void mga2064w_device::mgabase2_map(address_map &map)
{
	map(0x000000, 0x7fffff).rw(m_vga, FUNC(matrox_vga_device::mem_linear_r), FUNC(matrox_vga_device::mem_linear_w));
}

// assume all registers to work with dword accesses only
// all signed registers are in two's complement.
// Accessing 0x1dxx mirrors this map and starts the drawing engine
// will otherwise treat iload / idump access as register access,
// it's also necessary for anything like BMONOLEF to work at least.
void mga2064w_device::dwgreg_map(address_map &map)
{
	// DWGCTL
	map(0x0000, 0x0003).w(FUNC(mga2064w_device::dwgctl_w));
	// MACCESS
	map(0x0004, 0x0007).w(FUNC(mga2064w_device::maccess_w));
//  map(0x0008, 0x000b) <reserved> MCTLWTST
	// ZORG
	map(0x000c, 0x000f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// must be multiple of 512
			m_dwgreg.zorg = data & 0x7fffff;
			LOGDRAW("dwgreg: ZORG %08x & %08x\n", data, mem_mask);
		})
	);
	// PAT0 / PAT1
	map(0x0010, 0x0017).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: PAT%d %08x & %08x\n", offset, data, mem_mask);
			// TODO: alternate way to load SRC registers, in 8x8 Windows format
		})
	);
	// PLNWT
	map(0x001c, 0x001f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: PLNWT %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dwgreg.plnwt);
		})
	);
	// BCOL / backcol
	map(0x0020, 0x0023).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: BCOL %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dwgreg.bcol);
		})
	);
	// FCOL / forcol
	map(0x0024, 0x0027).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: FCOL %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dwgreg.fcol);
		})
	);
//  map(0x002c, 0x002f) <reserved> SRCBLT
	// SRC0-3
	map(0x0030, 0x003f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: SRC[%01d] -> %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_dwgreg.src[offset]);
		})
	);
	// XYSTRT
	// alternate way to load up XDST/YDST/AR[5]/AR[6]
	map(0x0040, 0x0043).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: XYSTRT %08x & %08x\n", data, mem_mask);
			if (ACCESSING_BITS_0_15)
			{
				const s32 lo_data = util::sext(data & 0xffff, 16);
				m_dwgreg.xdst = lo_data;
				m_dwgreg.ar[5] = lo_data;
			}

			if (ACCESSING_BITS_16_31)
			{
				const s32 hi_data = util::sext(data >> 16, 16);
				m_dwgreg.ydst = hi_data;
				m_dwgreg.ar[6] = hi_data;
			}
		})
	);
	// XYEND
	map(0x0044, 0x0047).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: XYEND %08x & %08x\n", data, mem_mask);
			// TODO: alternate way to load AR0 / AR2
		})
	);
	// SHIFT
	map(0x0050, 0x0053).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: SHIFT %08x & %08x\n", data, mem_mask);
			LOGDRAW("\tfuncnt %d|x_off %d|y_off %d|stylelen %d|funoff %d\n"
				, data & 0x7f
				// funcnt and x_off / y_off are shared, x_off must really be with bit 3 off
				, data & 0x0f
				, (data & 0x30) >> 4
				// stylelen and funoff are shared
				, (data >> 16) & 0x7f
				, (data >> 16) & 0x3f
			);
			// TODO: related to PAT0 / PAT1 registers
		})
	);
	// SGN
	map(0x0058, 0x005b).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: SGN %08x & %08x\n", data, mem_mask);
			COMBINE_DATA(&m_dwgreg.sgn);

			LOGDRAW("\tsdydxl %s|scanleft %d|sdxl %s|sdy %s|sdxr %d\n"
				, BIT(data, 0) ? "x major axis" : "y major axis"
				// sdydxl and scanleft are shared
				, BIT(data, 0)
				, BIT(data, 1) ? "-x delta" : "+x delta"
				, BIT(data, 2) ? "-y delta" : "+y delta"
				, BIT(data, 5) ? "-x delta" : "+x delta"
			);
		})
	);
	// LEN
	map(0x005c, 0x005f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.len = data & 0xffff;
			LOGDRAW("dwgreg: LEN %08x & %08x %d\n", data, mem_mask, m_dwgreg.len);
		})
	);
	// AR0-6
	// TODO: documentation for each reg
	map(0x0060, 0x007b).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: AR[%01d] -> %08x & %08x\n", offset, data, mem_mask);
			COMBINE_DATA(&m_dwgreg.ar[offset]);
		})
	);
	// CXBNDRY
	map(0x0080, 0x0083).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.cxleft = data & 0x7ff;
			m_dwgreg.cxright = (data >> 16) & 0x7ff;
			LOGDRAW("dwgreg: CXBNDRY %08x & %08x (CXLEFT %d|CXRIGHT %d)\n"
				, data, mem_mask
				, m_dwgreg.cxleft, m_dwgreg.cxright
			);
		})
	);
	// FXBNDRY
	map(0x0084, 0x0087).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// signed 16-bit
			m_dwgreg.fxleft = (s16)(data & 0xffff);
			m_dwgreg.fxright = (s16)(data >> 16);
			LOGDRAW("dwgreg: FXBNDRY %08x & %08x (FXLEFT %d|FXRIGHT %d)\n"
				, data, mem_mask
				, m_dwgreg.fxleft, m_dwgreg.fxright
			);
		})
	);
	// YDSTLEN
	// alternative way to access YDST (bits 31-16) and LEN (15-0) with a single dword
	map(0x0088, 0x008b).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.len = data & 0xffff;
			m_dwgreg.ydst = util::sext(data >> 16, 16);
			LOGDRAW("dwgreg: YDSTLEN %08x & %08x (YDST %d|LEN %d)\n"
				, data, mem_mask
				, data >> 16, m_dwgreg.len
			);
		})
	);
	// PITCH
	map(0x008c, 0x008f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.pitch = data & 0xfff;
			m_dwgreg.ylin = BIT(data, 15);
			LOGDRAW("dwgreg: PITCH %08x & %08x %d|ylin %d %s\n"
				, data, mem_mask
				, m_dwgreg.pitch
				, m_dwgreg.ylin, m_dwgreg.ylin ? "linear format" : "xy format"
			);
		})
	);
	// YDST
	map(0x0090, 0x0093).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// signed 22-bits here
			m_dwgreg.ydst = util::sext(data & 0x3fffff, 22);
			m_dwgreg.sellin = (data >> 29) & 7;
			// TODO: depends on ylin for bit meaning
			LOGDRAW("dwgreg: YDST %08x & %08x|ydst %08x|sellin %d\n"
				, data, mem_mask
				, m_dwgreg.ydst
				, m_dwgreg.sellin
			);
		})
	);
	// YDSTORG
	map(0x0094, 0x0097).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// unsigned 23-bit
			m_dwgreg.ydstorg = data & 0x7fffff;
			LOGDRAW("dwgreg: YDSTORG %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.ydstorg
			);
		})
	);
	// YTOP / cytop
	map(0x0098, 0x009b).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// unsigned 23-bit
			m_dwgreg.cytop = data & 0x7fffff;
			LOGDRAW("dwgreg: YTOP %08x & %08x\n", data, mem_mask);
		})
	);
	// YBOT / cybot
	map(0x009c, 0x009f).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// unsigned 23-bit
			m_dwgreg.cybot = data & 0x7fffff;
			LOGDRAW("dwgreg: YBOT %08x & %08x\n", data, mem_mask);
		})
	);
	// CXLEFT
	map(0x00a0, 0x00a3).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.cxleft = data & 0x7ff;
			LOGDRAW("dwgreg: CXLEFT %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.cxleft
			);
		})
	);
	// CXRIGHT
	map(0x00a4, 0x00a7).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			m_dwgreg.cxright = data & 0x7ff;
			LOGDRAW("dwgreg: CXRIGHT %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.cxright
			);
		})
	);
	// FXLEFT
	map(0x00a8, 0x00ab).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// signed 16-bit
			m_dwgreg.fxleft = (s16)(data & 0xffff);
			LOGDRAW("dwgreg: FXLEFT %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.fxleft
			);
		})
	);
	// FXRIGHT
	map(0x00ac, 0x00af).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// signed 16-bit
			m_dwgreg.fxright = (s16)(data & 0xffff);
			LOGDRAW("dwgreg: FXRIGHT %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.fxright
			);
		})
	);
	// XDST
	map(0x00b0, 0x00b3).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			// signed 16-bit
			m_dwgreg.xdst = (s16)(data & 0xffff);
			LOGDRAW("dwgreg: XDST %08x & %08x %d\n"
				, data, mem_mask
				, m_dwgreg.xdst
			);
		})
	);
	// DR0-DR15 (DR1-5-9-13 <reserved>)
	map(0x00c0, 0x00ff).lw32(
		NAME([this] (offs_t offset, u32 data, u32 mem_mask) {
			LOGDRAW("dwgreg: DR[%01d] -> %08x\n", offset, data, mem_mask);
			if ((offset & 3) == 1)
			{
				LOGWARN("dwgreg: attempt to setup reserved DR%01d (ignored)\n", offset);
				return;
			}
			COMBINE_DATA(&m_dwgreg.dr[offset]);
		})
	);
}

void mga2064w_device::dwgctl_w(offs_t offset, u32 data, u32 mem_mask)
{
	COMBINE_DATA(&m_dwgreg.dwgctl);
	LOGDRAW("dwgreg: DWGCTL -> %08x & %08x\n", data, mem_mask);
	if (BIT(m_dwgreg.dwgctl, 12))
		std::fill(std::begin(m_dwgreg.ar), std::end(m_dwgreg.ar), 0);
	if (BIT(m_dwgreg.dwgctl, 13))
		m_dwgreg.sgn = 0;
	// TODO: handle once we have SHIFT handling
	//if (BIT(m_dwgreg.dwgctl, 14))
	//	m_dwgreg.shift = 0;

	const char *const opcode_mnemonics[16] = {
		"LINE_OPEN", "AUTOLINE_OPEN", "LINE_CLOSE", "AUTOLINE_CLOSE",
		"TRAP",      "TEXTURE_TRAP",  "<reserved>", "<reserved>",
		"BITBLT",    "ILOAD",         "IDUMP",      "<reserved>",
		"FBITBLIT",  "ILOAD_SCALE",   "<reserved>", "ILOAD_FILTER"
	};
	const char *const atype_mnemonics[8] = {
		"RPL", "RSTR",       "<reserved>", "ZI",
		"BLK", "<reserved>", "<reserved>", "I"
	};
	const char *const zmode_mnemonics[8] = {
		"NOZCMP", "<reserved>", "ZE",  "ZNE",
		"ZLT",    "ZLTE",       "ZGT", "ZGTE"
	};
	const char *const bop_mnemonics[16] = {
		"0",        "~(D | S)", "D & ~S", "~S",
		"(~D) & S", "~D",       "D ^ S",  "~(D & S)",
		"D & S",    "~(D ^ S)", "D",      "D | ~S",
		"S",        "(~D) | S", "D | S",  "1"
	};
	const char *const bltmod_mnemonics[16] = {
		"BMONOLEF",   "BPLAN",      "BFCOL",      "BU32BGR",
		"BMONOWF",    "<reserved>", "<reserved>", "BU32RGB",
		"<reserved>", "<reserved>", "<reserved>", "BU24BGR",
		"<reserved>", "<reserved>", "BUYUV",      "BU24RGB"
	};
	LOGDRAW("\topcod %02x %s|atype %02x %s|%s mode|zmode %02x %s|\n"
		, m_dwgreg.dwgctl & 0xf, opcode_mnemonics[m_dwgreg.dwgctl & 0xf]
		, (m_dwgreg.dwgctl >> 4) & 7, atype_mnemonics[(m_dwgreg.dwgctl >> 4) & 7]
		, BIT(m_dwgreg.dwgctl, 7) ? "linear bitblt" : "xy bitblt"
		, (m_dwgreg.dwgctl >> 8) & 7, zmode_mnemonics[(m_dwgreg.dwgctl >> 8) & 7]
	);
	LOGDRAW("\tbop %02x %s|bltmod %02x %s|pattern %d|transc %d|\n"
		, (m_dwgreg.dwgctl >> 16) & 0xf, bop_mnemonics[(m_dwgreg.dwgctl >> 16) & 0xf]
		, (m_dwgreg.dwgctl >> 25) & 0xf, bltmod_mnemonics[(m_dwgreg.dwgctl >> 25) & 0xf]
		, BIT(m_dwgreg.dwgctl, 29)
		, BIT(m_dwgreg.dwgctl, 30)
	);
	LOGDRAW("\tsolid %d|arzero %d|sgnzero %d|shftzero %d|trans %02x|\n"
		, BIT(m_dwgreg.dwgctl, 11)
		, BIT(m_dwgreg.dwgctl, 12)
		, BIT(m_dwgreg.dwgctl, 13)
		, BIT(m_dwgreg.dwgctl, 14)
		, (m_dwgreg.dwgctl >> 20) & 0xf
	);
}

void mga2064w_device::maccess_w(offs_t offset, u32 data, u32 mem_mask)
{
	const char *const pwidth_mnemonics[4] = {
		"PW8", "PW16", "PW32", "PW16"
	};
	COMBINE_DATA(&m_dwgreg.maccess);
	LOGDRAW("dwgreg: MACCESS %08x & %08x\n", data, mem_mask);
	LOGDRAW("\tpwidth %d %s|memreset %d|dither %d|dit555 %d\n"
		, m_dwgreg.maccess & 3, pwidth_mnemonics[m_dwgreg.maccess & 3]
		, BIT(m_dwgreg.maccess, 15)
		// nodither, flipped for convenience
		, !BIT(m_dwgreg.maccess, 30)
		, BIT(m_dwgreg.maccess, 31)
	);
}
/*
 * MGABASE1 + 1e10h FIFO Status (r/o)
 *
 * ---- -x-- ---- ---- BEMPTY Bus FIFO empty
 * ---- --x- ---- ---- BFULL Bus FIFO full
 * ---- ---- ---x xxxx FIFOCOUNT free locations in FIFO (max: 32)
 */
u32 mga2064w_device::fifo_status_r()
{
	return (1 << 9) | 32;
}

/*
 * MGABASE1 + 1e14h Status (r/o)
 *
 * ---- ---- ---- ---x ---- ---- ---- ---- DWGENGSTS
 * ---- ---- ---- ---- ---- ---- -x-- ---- EXTPEN
 * ---- ---- ---- ---- ---- ---- --x- ---- VLINEPEN
 * ---- ---- ---- ---- ---- ---- ---x ---- VSYNCPEN
 * ---- ---- ---- ---- ---- ---- ---- x--- VSYNCSTS
 * ---- ---- ---- ---- ---- ---- ---- -x-- PICKPEN
 */
u32 mga2064w_device::status_r()
{
	return m_vga->vsync_status() << 3;
}

void mga2064w_device::draw_trigger()
{
	LOGDRAW("\tstart trigger\n");
	const u8 opcod = m_dwgreg.dwgctl & 0xf;
	const u8 bop = (m_dwgreg.dwgctl >> 16) & 0xf;
	const u8 bltmod = (m_dwgreg.dwgctl >> 25) & 0xf;

	const s32 ystart = m_dwgreg.ydst;
	const s32 yend = ystart + m_dwgreg.len;
	const s32 xstart = m_dwgreg.fxleft;
	const s32 xend = m_dwgreg.fxright;
	const bool transc = BIT(m_dwgreg.dwgctl, 30);

	// TODO: we should be out of IDUMP/ILOAD phases over the next trigger most of the time.
	if (m_dwgreg.state != DRAW_IDLE)
		LOGWARN("\t(in-flight! %d)\n", m_dwgreg.state);

	m_dwgreg.state = DRAW_IDLE;

	switch(opcod)
	{
		// TRAP / RECT
		case 4:
		{
			if (BIT(m_dwgreg.dwgctl, 7))
			{
				LOGWARN("\tTRAP in linear mode (unemulated)\n");
				return;
			}
			for (int y = ystart; y < yend; y++)
			{
				const u32 y_base = y * m_dwgreg.pitch;

				if (y_base != std::clamp<u32>(y_base, m_dwgreg.cytop, m_dwgreg.cybot))
					continue;

				for (int x = xstart; x < xend + 1; x++)
				{
					//const u8 src = m_vga->mem_linear_r(y_base + x);
					if (x != std::clamp<s16>(x, m_dwgreg.cxleft, m_dwgreg.cxright))
						continue;
					const u8 dst = m_vga->mem_linear_r(y_base + x);
					const u8 res = bop_table[bop](m_dwgreg.fcol & 0xff, dst);

					m_vga->mem_linear_w(y_base + x, res);
				}
				m_dwgreg.ydst = y;
			}
			break;
		}
		// BITBLT
		case 8:
		{
			if (BIT(m_dwgreg.dwgctl, 7))
			{
				// BMONOLEF only for now
				if (bltmod)
				{
					LOGWARN("\tBITBLT: unemulated bltmod %d\n", bltmod);
					return;
				}

				u32 src_address = m_dwgreg.ar[3] & 0x3ff'ffff;

				//const s32 source_pitch = xend - xstart + 1; //util::sext(m_dwgreg.ar[5], 18);
				//printf("base %08x (left %d right %d sext %d)\n", src_address, s32(m_dwgreg.fxleft), s32(m_dwgreg.fxright), util::sext(m_dwgreg.ar[5], 18));
				//printf("ylin %d ypitch %d SGN %d LSB first %d\n", m_dwgreg.ylin, m_dwgreg.pitch, BIT(m_dwgreg.sgn, 2), ((m_dwgreg.dwgctl >> 25) & 0xf) == 0 );
				//if (source_pitch <= 0)
				//	return;

				for (int y = ystart; y < yend; y++)
				{
					const u32 y_base = m_dwgreg.pitch * y;
					if (y_base != std::clamp<u32>(y_base, m_dwgreg.cytop, m_dwgreg.cybot))
						continue;

					for (int x = xstart; x < xend + 1; x++)
					{
						if (x != std::clamp<s16>(x, m_dwgreg.cxleft, m_dwgreg.cxright))
							continue;

						const u8 char_data = m_vga->mem_linear_r(src_address >> 3);

						const u8 pen_dot = BIT(char_data, src_address & 7);

						if (pen_dot || !transc)
						{
							const u8 color_pen = (pen_dot ? m_dwgreg.fcol : m_dwgreg.bcol) & 0xff;
							const u8 dst = m_vga->mem_linear_r(x + y_base);
							const u8 res = bop_table[bop](color_pen, dst);
							m_vga->mem_linear_w(x + y_base, res);
						}

						src_address++;
					}
					m_dwgreg.ydst = y;
				}
				m_dwgreg.ar[3] = src_address & 0x3ffffff;
			}
			else
			{
				const s32 source_base = util::sext(m_dwgreg.ar[3] & 0xff'ffff, 24);
				const s32 source_pitch = util::sext(m_dwgreg.ar[5], 18);
				int src_x = 0;
				int src_y = 0;
				const int x_dir = BIT(m_dwgreg.sgn, 0);
				for (int y = ystart; y < yend; y++, src_y++)
				{
					const u32 y_base = y * m_dwgreg.pitch;

					if (y_base != std::clamp<u32>(y_base, m_dwgreg.cytop, m_dwgreg.cybot))
						continue;

					const u32 src_base = source_base + (source_pitch * src_y);
					for (int x = xstart; x < xend + 1; x++, src_x++)
					{
						if (x != std::clamp<s16>(x, m_dwgreg.cxleft, m_dwgreg.cxright))
							continue;

						const u8 src = m_vga->mem_linear_r(src_base + src_x * x_dir);
						const u8 dst = m_vga->mem_linear_r(y_base + x);
						const u8 res = bop_table[bop](src, dst);
						m_vga->mem_linear_w(y_base + x, res);
					}
					m_dwgreg.ydst = y;
				}
				m_dwgreg.ar[3] = u32(source_base + source_pitch * src_y);
				m_dwgreg.ar[0] = u32(s32(m_dwgreg.ar[0]) + source_pitch * m_dwgreg.len);
			}
			break;
		}
		// ILOAD
		case 9:
			m_dwgreg.state = DRAW_ILOAD;
			m_dwgreg.current_x = 0;
			m_dwgreg.current_y = 0;
			m_dwgreg.iload_bltmod = bltmod;
			m_dwgreg.iload_bop = bop;
			//printf("ILOAD %08x: %08x %08x %08x\n", m_dwgreg.dwgctl, m_dwgreg.ar[0], m_dwgreg.ar[3], m_dwgreg.ar[5]);
			break;
		// IDUMP
		case 0xa:
			m_dwgreg.state = DRAW_IDUMP;
			m_dwgreg.current_x = 0;
			m_dwgreg.current_y = 0;
			//printf("IDUMP %08x: %08x %08x %08x\n", m_dwgreg.dwgctl, m_dwgreg.ar[0], m_dwgreg.ar[3], m_dwgreg.ar[5]);
			break;
		default:
			LOGWARN("unemulated opcod %d\n", opcod);
			break;
	}

	LOGDRAW("\n");
}

u32 mga2064w_device::dmawin_idump_r(offs_t offset, u32 mem_mask)
{
	u32 res = 0;
	LOGPIXELXFER("dmawin_idump_r [%08x] & %08x %d %d (state %d)\n", offset * 4, mem_mask, m_dwgreg.current_x, m_dwgreg.current_y, m_dwgreg.state);
	switch(m_dwgreg.state)
	{
		case DRAW_IDUMP:
		{
			const u32 y_base = m_dwgreg.pitch * (m_dwgreg.current_y + m_dwgreg.ydst);
			const u32 x_base = m_dwgreg.current_x + m_dwgreg.fxleft;

			for (int xi = 0; xi < 4; xi ++)
				res |= m_vga->mem_linear_r((y_base) + (x_base + xi)) << (xi * 8);
			m_dwgreg.current_x += 4;
			if (m_dwgreg.current_x > m_dwgreg.ar[0])
			{
				m_dwgreg.current_x = 0;
				m_dwgreg.current_y ++;
				if (m_dwgreg.current_y > m_dwgreg.len)
					m_dwgreg.state = DRAW_IDLE;
			}

			return res;
		}
		default:
			LOGWARN("Unemulated IDUMP read state [%08x] mem_mask %08x\n", offset * 4, mem_mask);
			res = machine().rand();
			break;
	}
	return res;
}

void mga2064w_device::dmawin_iload_w(offs_t offset, u32 data, u32 mem_mask)
{
	// assume dword accesses unless something dull proves otherwise
	LOGPIXELXFER("dmawin_iload_w [%08x] %08x & %08x %d %d (state %d)\n", offset * 4, data, mem_mask, m_dwgreg.current_x, m_dwgreg.current_y, m_dwgreg.state);
	switch(m_dwgreg.state)
	{
		case DRAW_ILOAD:
		{
			// TODO: functional programming
			switch (m_dwgreg.iload_bltmod)
			{
				case 4:
				{
					data = swapendian_int32(data);
					for (int xi = 0; xi < 32; xi++)
					{
						const u32 y_base = m_dwgreg.pitch * (m_dwgreg.current_y + m_dwgreg.ydst);
						const u32 x_base = m_dwgreg.current_x + m_dwgreg.fxleft;

						const u8 pat = BIT(data, 31 - xi) ? m_dwgreg.fcol : m_dwgreg.bcol;
						const u8 dst = m_vga->mem_linear_r(y_base + x_base);
						const u8 res = bop_table[m_dwgreg.iload_bop](pat, dst);
						m_vga->mem_linear_w(y_base + x_base, res);

						m_dwgreg.current_x ++;
						if (m_dwgreg.current_x > m_dwgreg.ar[0])
						{
							m_dwgreg.current_x = 0;
							m_dwgreg.current_y ++;
							// Note: this is unnecessary, really changes with OPMODE
							if (m_dwgreg.current_y > m_dwgreg.len)
							{
								m_dwgreg.state = DRAW_IDLE;
								return;
							}
						}
					}

					break;
				}
				// BFCOL
				case 2:
				{
					const u32 y_base = m_dwgreg.pitch * (m_dwgreg.current_y + m_dwgreg.ydst);
					const u32 x_base = m_dwgreg.current_x + m_dwgreg.fxleft;

					for (int xi = 0; xi < 4; xi++)
					{
						u8 color_pen = (data >> (8 * xi)) & 0xff;
						m_vga->mem_linear_w((y_base) + (x_base + xi), color_pen);
					}
					m_dwgreg.current_x += 4;
					if (m_dwgreg.current_x > m_dwgreg.ar[0])
					{
						m_dwgreg.current_x = 0;
						m_dwgreg.current_y ++;
						// Note: this is unnecessary, really changes with OPMODE
						if (m_dwgreg.current_y > m_dwgreg.len)
							m_dwgreg.state = DRAW_IDLE;
					}

					break;
				}
			}
			break;
		}
		default:
			LOGWARN("Unemulated ILOAD write state [%08x] %08x & %08x\n", offset * 4, data, mem_mask);
			break;
	}
}

// TODO: this should really be a subclass of VGA
void mga2064w_device::legacy_memory_map(address_map &map)
{
	map(0xa0000, 0xbffff).rw(FUNC(mga2064w_device::vram_r), FUNC(mga2064w_device::vram_w));
}

void mga2064w_device::legacy_io_map(address_map &map)
{
	map(0x03b0, 0x03df).m(m_vga, FUNC(matrox_vga_device::io_map));
}

uint8_t mga2064w_device::vram_r(offs_t offset)
{
	return downcast<matrox_vga_device *>(m_vga.target())->mem_r(offset);
}

void mga2064w_device::vram_w(offs_t offset, uint8_t data)
{
	downcast<matrox_vga_device *>(m_vga.target())->mem_w(offset, data);
}

void mga2064w_device::map_extra(uint64_t memory_window_start, uint64_t memory_window_end, uint64_t memory_offset, address_space *memory_space,
							uint64_t io_window_start, uint64_t io_window_end, uint64_t io_offset, address_space *io_space)
{
	if (BIT(command, 1))
		memory_space->install_readwrite_handler(0xa0000, 0xbffff, read8sm_delegate(*this, FUNC(mga2064w_device::vram_r)), write8sm_delegate(*this, FUNC(mga2064w_device::vram_w)));

	if (BIT(command, 0) && BIT(m_option, 8))
		io_space->install_device(0x0000, 0xffff, *this, &mga2064w_device::legacy_io_map);
}

/*
 * PCI $40 OPTION
 *
 *    [31]    powerpc: Power PC mode
 *    [30]     biosen: BIOS enable (0 = makes the expansion ROM to disconnect)
 *    [29]    noretry: 1 = disables PCI retries on initial data transfers
 * [28:24]  productid: (r/o) strapped thru MDQ<4:0>
 *    [20]   eepromwt: EEPROM write enable (for a flash ROM?)
 * [19:16]     rfhcnt: refresh counter
 *    [12] interleave: enable memory interleave (0 = 32-bit RAMDAC, 1 = 64-bit)
 *                     effectively changes VRAM calcs in VGA core
 *     [8]    vgaioen: enables VGA I/O range
 */
u32 mga2064w_device::option_r()
{
	if (!machine().side_effects_disabled())
		LOG("OPTION read\n");
	return m_option;
}

void mga2064w_device::option_w(offs_t offset, u32 data, u32 mem_mask)
{
	u32 const old = m_option;
	// TODO: disallow writing to 28:24
	COMBINE_DATA(&m_option);

	if (old ^ m_option)
	{
		LOG("OPTION write %08x & %08x -> %08x\n", data, mem_mask, m_option);
		if (BIT(old ^ m_option, 12))
			m_vga->set_option_interleave(BIT(m_option, 12));

		if (BIT(old ^ m_option, 8))
			remap_cb();
	}

	// TODO: matters for big endian hosts
	if (BIT(m_option, 31))
		popmessage("mga2064w.cpp: unemulated Power PC mode!");
}

/*
 * PCI $44 MGA_INDEX / PCI $48 MGA_DATA
 * aliases for accessing mgabase1 thru PCI config space
 * i.e. a backdoor for x86 in real mode
 */
u32 mga2064w_device::mga_index_r()
{
	if (!machine().side_effects_disabled())
		LOGALIAS("MGA_INDEX read\n");
	return m_mgabase1_real_index & 0x3ffc;
}

void mga2064w_device::mga_index_w(offs_t offset, u32 data, u32 mem_mask)
{
	// VESA BIOS sets up $3c0a while accessing with mask 0x00ff0000
	// bits 0-1 are reserved and don't respond, assume mistake
	LOGALIAS("MGA_INDEX write %08x %08x\n", data, mem_mask);
	COMBINE_DATA(&m_mgabase1_real_index);
	m_mgabase1_real_index &= 0x3ffc;
}

u32 mga2064w_device::mga_data_r(offs_t offset, u32 mem_mask)
{
	return space(AS_IO).read_dword(m_mgabase1_real_index, mem_mask);
}

void mga2064w_device::mga_data_w(offs_t offset, u32 data, u32 mem_mask)
{
	space(AS_IO).write_dword(m_mgabase1_real_index, data, mem_mask);
}

/*
 * BOP functions (2 operands x16)
 */

u8 mga2064w_device::bop00(u8 s, u8 d) { return 0; }
u8 mga2064w_device::bop01(u8 s, u8 d) { return ~(d | s); }
u8 mga2064w_device::bop02(u8 s, u8 d) { return d & (~s); }
u8 mga2064w_device::bop03(u8 s, u8 d) { return ~s; }
u8 mga2064w_device::bop04(u8 s, u8 d) { return (~d) & s; }
u8 mga2064w_device::bop05(u8 s, u8 d) { return ~d; }
u8 mga2064w_device::bop06(u8 s, u8 d) { return d ^ s; }
u8 mga2064w_device::bop07(u8 s, u8 d) { return ~(d & s); }
u8 mga2064w_device::bop08(u8 s, u8 d) { return d & s; }
u8 mga2064w_device::bop09(u8 s, u8 d) { return ~(d ^ s); }
u8 mga2064w_device::bop0a(u8 s, u8 d) { return d; }
u8 mga2064w_device::bop0b(u8 s, u8 d) { return d | (~s); }
u8 mga2064w_device::bop0c(u8 s, u8 d) { return s; }
u8 mga2064w_device::bop0d(u8 s, u8 d) { return (~d) | s; }
u8 mga2064w_device::bop0e(u8 s, u8 d) { return  d | s;}
u8 mga2064w_device::bop0f(u8 s, u8 d) { return 0xff; }


u8 (*const mga2064w_device::bop_table[16])(u8 s, u8 d) = {
	bop00, bop01, bop02, bop03, bop04, bop05, bop06, bop07,
	bop08, bop09, bop0a, bop0b, bop0c, bop0d, bop0e, bop0f
};

