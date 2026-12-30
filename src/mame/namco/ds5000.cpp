// license:BSD-3-Clause
// copyright-holders:John Bennett, Phil Bennett

/*
Namco/Mitsubishi DS-5000 Driving Simulator

This is an absolute monster. It drives six displays, with a DSP, OBJ and PGN PCB dedicated to each.
That's 30 TMS320C25 DSPs in total.

The 'CPU020' board is the same type as used in Galaxian 3. The OBJ board appears to be slightly different
to the other System 21 titles and the ROM and sound / CPU68K boards are unique.

The metal rack contains a total of 21 PCBs (020, 68K, ROM, 6x DSP, 6x OBJ and 6x PGN).

TODO/NOTES: Point data is manually copied from ROM into RAM. C67 DSP code would require modifying to allow it to
interface to the bus and self-load its data.
This will stop the second ROMset course from loading correctly
I/O PCBs undumped, so high-level-emulated
Still some LED outputs to add for output PCB
3D for the mirrors is manually H-flipped in here until understood where the hardware should perform the flip.
Clock dividers not verified
No laserdisc is dumped or emulated. The laserdisc appears selectable via a manual switchover
rather than any sort of interactive in-game overlay. It very likely contains instructional videos.

Operation notes
---------------
The game will take a while to boot (at least 30 seconds)
Emulation is slow due to the high number of DSPs
As there is no default EEPROM, you will need to calibrate first.
- Hold down the service button, then toggle the test switch
- This should go to the 'volume adjust' page
- Press the service button again and it should save the central positions of all analogues
- Try all controls before exiting
- The normal test page also allows testing of all buttons

A layout is included as the screen order is muddled-up.
In addition no dials/lights/gear are on-screen (all via Mitsubishi Galant dashboard).

To start, press the start (keypad Enter on the system) then type a keypad 1 (or other numbers) to select a stage
A second highway course can be selected by pressing Teaching Materials on the title screen then keypad 5 and keypad enter.
This is however scrambled until the point rom copying is automated.

Driving is difficult.
Recommended to set the machine to automatic via DIP switches.
Turn on ACC, IGN, and hold the START whilst revving in neutral then change into drive and it should start to move



CPU68K
---------------------
8623961304
(8623963304)

HD68HC000P12 CPU
49.1520 MHz XTAL
HN58C65P-25 EEPROM
2x HM65256BLSP-12 RAM
4x HM628128ALP-8 RAM
2x 84256A-10L RAM
HD68B09P CPU
Namco C137 clock generator IC
Namco C165
38.7692 MHz XTAL
HM628128ALP-8 RAM
MB8464A-15L RAM
MB8422-12LP dual port RAM
Namco C140 sound chip
4x HM628128ALP-8 RAM
2x CY7C128A-35PC RAM
Namco C148 interrupt controller
Namco C197
Namco C327
2x Namco C139 SCI
2x M5M5179P-45 RAM
LC7881 DAC
M51568FP audio amplifier
bank of 8 switches
reset (?) button


8623961202 CPU020
---------------------
(8623963202)

MC68020RP25E CPU
49.1520 MHz XTAL
Namco C165
38.7692 MHz XTAL
8x HM6708AP-20 RAM
Namco C139 SCI
MSM5179P-45 RAM
MC68681P DUART
3.6864 MHz XTAL
HN58C65P-25 EEPROM
Namco C197
Namco C137 clock generator IC
bank of 4 switches
2x banks of 8 switches
reset push button

8623961401 ROM
---------------------
(8623963401)

MB89352AP SCSI protocol controller
empty socket marked keycus
bank of 8 switches
bank of 4 switches

8623961703 DSP
---------------------
(8623963703) TSK-A

4x Namco C342
5x TMS320C25 (marked 67, 1 master and 4 slaves)
5x Namco C197 (1 for each DSP)
4x M5M5189BP-20 (for the master DSP)
16x HM6268P-25 RAM (4x for each slave DSP)
Namco C317
6x HM628128LP-7
Namco C195
Namco C327
Namco C197
2x HM62832HP-25
40.000 MHz XTAL
bank of 4 switches
empty socket marked keycus
empty sockets for 2 ROMs for each DSP

8623961600 PGN
---------------------
(8623963600) TSK-A

Namco C167
4x 84256A-10L RAM
CY7C128A-35PC
16x Namco C157
8x 84256A-10L RAM
2x L7A0564
4x CY7C128A-35PC
2x M5M5178P-33 RAM
MB8422-12LP dual port RAM
2x 84256A-10L RAM
L7A0564
Namco C150
2x M5M5178P-33
20.000 MHz XTAL


8623961505 OBJ
---------------------
(8623963505)

Namco C165
38.76922 MHz XTAL
Namco C138
3x LH52B256-70LL RAM
Namco C187
32x 65256BLFP-10T RAM
Namco C355
2x M5M5256BP-70L
4x HM628128LP-10
empty sockets for 4 OBJ ROMs
*/


#include "emu.h"

#include "namco_c139.h"
#include "namco_c148.h"
#include "namco_c355spr.h"
#include "namcos21_3d.h"
#include "namcos21_dsp_c67.h"

#include "cpu/m68000/m68000.h"
#include "cpu/m68000/m68020.h"
#include "cpu/m6809/m6809.h"
#include "sound/c140.h"
#include "machine/nvram.h"

#include "emupal.h"
#include "screen.h"
#include "speaker.h"
#include "ds5000.lh"

namespace {

class ds5000_state : public driver_device
{
public:
	ds5000_state(const machine_config& mconfig, device_type type, const char* tag) :
		driver_device(mconfig, type, tag),
		m_maincpu(*this, "maincpu"),
		m_subcpu(*this, "subcpu"),
		m_audiocpu(*this, "audiocpu"),
		m_main_intc(*this, "main_intc"),
		m_screen(*this, "screen_%u", 1u),
		m_c355spr(*this, "c355spr_%u", 1U),
		m_palette(*this, "palette_%u", 1U),
		m_namcos21_3d(*this, "namcos21_3d_%u", 1U),
		m_namcos21_dsp_c67(*this, "namcos21dsp_c67_%u", 1U),
		m_68k_rom(*this, "romboard_68k"),
		m_68k_bank(*this, "68k_bank"),
		m_shared_ram(*this, "shared_ram"),
		m_objram(*this, "c355spr_%u", 1U),
		m_sound_dpram(*this, "sound_dpram"),
		m_sndprog_ram(*this, "sndram", 0x20000, ENDIANNESS_BIG),
		m_sndbank(*this, "sndbank"),
		m_c140(*this, "c140"),
		m_c140_region(*this, "c140_region"),
		m_sci_main(*this, "sci_main_%u", 1U),
		m_sci_io(*this, "sci_iopcb"),
		m_sci_option(*this, "sci_optionpcb"),
		m_analog_ip(*this, "AN_IP%u", 0U),
		m_io_keypad(*this, "IO_KEYPAD"),
		m_io_sw(*this, "IO_SW%u", 16U),
		m_speedo_out(*this, "speedo"),
		m_tacho_out(*this, "tacho"),
		m_gear_out(*this, "gear"),
		m_68k_led_out(*this, "68K_LED%u",0U),
		m_68020_led_out(*this, "68020_LED%u",0U)
	{
	}

	void ds5000(machine_config& config) ATTR_COLD;

protected:
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

private:
	required_device<cpu_device> m_maincpu;
	required_device<cpu_device> m_subcpu;
	required_device<cpu_device> m_audiocpu;
	required_device<namco_c148_device> m_main_intc;
	required_device_array<screen_device, 6> m_screen;
	required_device_array<namco_c355spr_device, 6> m_c355spr;
	required_device_array<palette_device, 6> m_palette;
	required_device_array<namcos21_3d_device, 6> m_namcos21_3d;
	required_device_array<namcos21_dsp_c67_device, 6> m_namcos21_dsp_c67;
	required_memory_region m_68k_rom;
	required_memory_bank m_68k_bank;
	required_shared_ptr<u16> m_shared_ram;
	required_region_ptr_array<u8, 6> m_objram;
	required_shared_ptr<u8> m_sound_dpram; // 2Kx8
	memory_share_creator<u8> m_sndprog_ram; // HM628128, 128K x 8
	required_memory_bank m_sndbank;
	required_device<c140_device> m_c140;
	required_region_ptr<u16> m_c140_region;
	required_device_array<namco_c139_device, 2> m_sci_main;
	required_device<namco_c139_device> m_sci_io;
	required_device<namco_c139_device> m_sci_option;
	// IO ports needed for HLE of I/O PCBs, as no CPUs emulated
	required_ioport_array<6> m_analog_ip;
	required_ioport m_io_keypad;
	required_ioport_array<8> m_io_sw; // Eight external IO word addresses on I/O PCB (16 to 23)
	output_finder<> m_speedo_out;
	output_finder<> m_tacho_out;
	output_finder<> m_gear_out;
	output_finder<16> m_68k_led_out;
	output_finder<16> m_68020_led_out;

	bitmap_ind16 m_mirror_bitmap;
	uint32_t m_led_68k = 0;
	uint32_t m_led_68020 = 0;
	bool m_dsp_running = false;
	emu_timer* m_dsp_kick_timer = nullptr;

	TIMER_CALLBACK_MEMBER(dsp_kick);

	template<int screen_index>
	uint32_t screen_update(screen_device& screen, bitmap_ind16& bitmap, const rectangle& cliprect);
	bool sprite_mix_callback(u16& dest, u8& destpri, u16 colbase, u16 src, int srcpri, int pri);
	void main_program_map(address_map& map) ATTR_COLD;
	void sub_program_map(address_map& map) ATTR_COLD;
	void sound_program_map(address_map& map) ATTR_COLD;
	template<int screen_index>
	void obj_ram_write_upper(offs_t offset, uint16_t data, uint16_t mem_mask);
	template<int screen_index>
	uint16_t obj_ram_read_upper(offs_t offset);
	template<int screen_index>
	void obj_ram_write_lower(offs_t offset, uint16_t data, uint16_t mem_mask);
	template<int screen_index>
	uint16_t obj_ram_read_lower(offs_t offset);
	void reset_all_dsps(int state);
	void c140_map(address_map& map) ATTR_COLD;
	void dsp_reset_w(uint8_t data);
	void led_68k_w(offs_t offset, uint16_t data, uint16_t mem_mask);
	void led_68020_w(offs_t offset, uint16_t data, uint16_t mem_mask);


	/* Functions for HLE of I/O PCBs */
	void iopcb_rx_irq(int state);
	void optpcb_rx_irq(int state);
	void iopcb_send_reply();
	void optpcb_send_reply();
	static void c139_send(namco_c139_device& sci, const u8* data, unsigned count);

	u16 dpram_word_r(offs_t offset)
	{
		return m_sound_dpram[offset];
	}

	void dpram_word_w(offs_t offset, u16 data, u16 mem_mask)
	{
		if (ACCESSING_BITS_0_7)
		{
			m_sound_dpram[offset] = data & 0xff;
		}
	}

	u8 dpram_byte_r(offs_t offset)
	{
		return m_sound_dpram[offset];
	}

	void dpram_byte_w(offs_t offset, u8 data)
	{
		m_sound_dpram[offset] = data;
	}

	void sound_reset_w(u8 data)
	{
		m_audiocpu->set_input_line(INPUT_LINE_RESET, BIT(data, 2) ? CLEAR_LINE : ASSERT_LINE);
	}

	u16 c140_rom_r(offs_t offset)
	{
		return m_c140_region[offset & 0x1FFFFF];
	}

	void sound_bankselect_w(u8 data)
	{
		m_sndbank->set_entry(data >> 4);
	}

	void screen_vblank(int state);
};


void ds5000_state::led_68k_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_led_68k);
	for (int i = 0; i < 16; i++)
	{
		m_68k_led_out[i] = !BIT(m_led_68k, i);
	}
}


void ds5000_state::led_68020_w(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	COMBINE_DATA(&m_led_68020);
	for (int i = 0; i < 16; i++)
	{
		m_68020_led_out[i] = !BIT(m_led_68020, i);
	}
}


/* Object RAM is split over two address locations with a gap in between
*  We will refer to these as upper and lower
*/
template<int screen_index>
uint16_t ds5000_state::obj_ram_read_upper(offs_t offset)
{
	const u8* p = &m_objram[screen_index][0x100000 + offset * 4 + 2];
	return p[0] | (p[1] << 8);
}


template<int screen_index>
void ds5000_state::obj_ram_write_upper(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	u8* p = &m_objram[screen_index][0x100000 + offset * 4 + 2];
	if (ACCESSING_BITS_0_7)
	{
		p[0] = data & 0xff;
	}
	if (ACCESSING_BITS_8_15)
	{
		p[1] = data >> 8;
	}
}


template<int screen_index>
uint16_t ds5000_state::obj_ram_read_lower(offs_t offset)
{
	const u8* p = &m_objram[screen_index][0x100000 + offset * 4];
	return p[0] | (p[1] << 8);
}


template<int screen_index>
void ds5000_state::obj_ram_write_lower(offs_t offset, uint16_t data, uint16_t mem_mask)
{
	u8* p = &m_objram[screen_index][0x100000 + offset * 4];
	if (ACCESSING_BITS_0_7)
	{
		p[0] = data & 0xff;
	}
	if (ACCESSING_BITS_8_15)
	{
		p[1] = data >> 8;
	}
}


void ds5000_state::reset_all_dsps(int state)
{
	for (int i = 0; i < 6; i++)
	{
		m_namcos21_dsp_c67[i]->reset_dsps(state);
	}
}


void ds5000_state::dsp_reset_w(uint8_t data)
{
	if (data & 1)
	{
		if (!m_dsp_running)
		{
			// First entry. Release reset, so DSPs boot and take uploads
			reset_all_dsps(CLEAR_LINE);
			m_dsp_running = true;
		}
		else
		{
			// Second Entry.
			// The 68020 has finished loading the DSPs, so kick off a 2 frame delay before starting the video
			m_dsp_kick_timer->adjust(m_screen[0]->frame_period() * 2);

		}

	}
	else
	{
		reset_all_dsps(ASSERT_LINE);
		m_dsp_running = false;
		m_dsp_kick_timer->adjust(attotime::never); // No need to kick again
	}
}


/**
* Required for sprites to appear correctly
* (copy / pasted from namcos21_c67.cpp)
**/
bool ds5000_state::sprite_mix_callback(u16& dest, u8& destpri, u16 colbase, u16 src, int srcpri, int pri)
{
	if (srcpri == pri)
	{
		src ^= 0xf00;

		switch (src & 0xff)
		{
		case 0xff:
			if (dest == 0xff)
				dest = (src & 0xf00) | 0xff;
			else
				return false;
			break;

		case 0x00:
			if (dest != 0xff)
				dest = 0x4000 | (dest & 0x1fff);
			else
				dest = (src & 0xf00) | 0x00;
			break;

		case 0x01:
			if (dest != 0xff)
				dest = 0x6000 | (dest & 0x1fff);
			else
				dest = (src & 0xf00) | 0x01;
			break;

		default:
			dest = colbase | src;
			break;
		}
		return true;
	}

	return false;
}


void ds5000_state::c140_map(address_map& map)
{
	map.global_mask(0x7fffff);
	map(0x000000, 0x7fffff).r(FUNC(ds5000_state::c140_rom_r));
}


/**
    Draw six screens of sprites and 3D.
    Flip the three mirror screens horizontally.
*/
template<int screen_index>
uint32_t ds5000_state::screen_update(screen_device& screen, bitmap_ind16& bitmap, const rectangle& cliprect)
{
	bitmap.fill(0xff, cliprect);
	screen.priority().fill(0, cliprect);

	m_c355spr[screen_index]->build_sprite_list_and_render_sprites(cliprect);

	if (screen_index >= 3)   // mirrors need 3D flipping
	{
		// Not modifying the 3D driver until more is understood, so run it then flip X pixels here
		m_mirror_bitmap.fill(0xff, cliprect);
		m_namcos21_3d[screen_index]->copy_visible_poly_framebuffer(m_mirror_bitmap, cliprect);

		const int width = m_namcos21_3d[screen_index]->width();
		for (int y = cliprect.top(); y <= cliprect.bottom(); y++)
		{
			for (int x = cliprect.left(); x <= cliprect.right() && x < width; x++)
			{
				const u16 pen = m_mirror_bitmap.pix(y, width - 1 - x);
				if (pen != 0xff)
					bitmap.pix(y, x) = pen;
			}
		}
	}
	else
	{
		m_namcos21_3d[screen_index]->copy_visible_poly_framebuffer(bitmap, cliprect);
	}

	m_c355spr[screen_index]->draw(screen, bitmap, cliprect, 0);

	return 0;
}


/**
*   High Level emulation of control PCBs
*   The I/O PCB is critical as this provides inputs from the control panel and the vehicle dashboard
*   It also outputs to the dashboard, including speedo and tacho
*   Option PCB has no obvious functions
*/

// I/O PCB SCI frame receive IRQ - acknowledge and send response
void ds5000_state::iopcb_rx_irq(int state)
{
	if (!state)
	{
		return;
	}

	u16 const len = m_sci_io->reg_r(namco_c139_device::REG_RXOFFSET) - 0x1000;

	if (len == 0x39)
	{
		// Main Packet type, written at zero offset. contains speedo and tacho
		// Has no constant characters in it, but should be 0x39 words in length with csum at 0x37

		// Checksum
		u8 sum = 0;
		for (int i = 0; i < 0x37; i++)
		{
			sum += m_sci_io->ram_r(0x1000 + i) & 0xff;
		}

		if (sum == (m_sci_io->ram_r(0x1000 + 0x37) & 0xff))
		{
			m_speedo_out = (m_sci_io->ram_r(0x1000) & 0xff);
			m_tacho_out = m_sci_io->ram_r(0x1001) & 0xff;
			// For A/T
			// 0,1,2,5,4,3
			// P,R,N,D,2,L
			m_gear_out = m_sci_io->ram_r(0x102A) & 0xf;
		}

	}
	else
	{
		// Second packet type. Written at 0x200 offset Has constant ID bytes 0x00FE, 0x00DC at the start. Unknown use
	}

	// Now set register values for comms back to 68000
	m_sci_io->reg_w(namco_c139_device::REG_STATUS, namco_c139_device::STATUS_ACK);   // Status reg to zero (acknowledge)
	m_sci_io->reg_w(namco_c139_device::REG_MODE, ~namco_c139_device::MODE_NOT_RXSYNC & 0xF);    // re-arm with Mode '0xD' (IRQ on RX frame)
	m_sci_io->reg_w(namco_c139_device::REG_RXOFFSET, 0);   // Reset RX offset back to $1000 (9-bit words)
	iopcb_send_reply();
}


/**
* Option PCB frame receive IRQ - acknowledge and send response
* No functions observed or emulated
*/
void ds5000_state::optpcb_rx_irq(int state)
{
	if (!state)
	{
		return;
	}

	// Just return serial data to the 68000
	m_sci_option->reg_w(namco_c139_device::REG_STATUS, namco_c139_device::STATUS_ACK);   // Status reg to zero (acknowledge)
	m_sci_option->reg_w(namco_c139_device::REG_MODE, ~namco_c139_device::MODE_NOT_RXSYNC & 0xF);    // re-arm with Mode '0xD' (IRQ on RX frame)
	m_sci_option->reg_w(namco_c139_device::REG_RXOFFSET, 0);   // Reset RX offset back to $1000 (9-bit words)


	optpcb_send_reply();
}


/**
*   Build the IO PCB reply by reading dashboard and control panel buttons
*/
void ds5000_state::iopcb_send_reply()
{
	u8 w[34];

	// Read in six analogue channels (int w[0] to w[11])
	for (int ch = 0; ch < 6; ch++)
	{
		u16 const raw = m_analog_ip[ch]->read();
		w[ch * 2] = raw >> 8;
		w[(ch * 2) + 1] = raw & 0xff;
	}

	// two raw 12-bit values, purpose unknown
	w[12] = 0x08;
	w[13] = 0x00;
	w[14] = 0x08;
	w[15] = 0x00;

	// Button/switch inputs in words 16-23
	// Copy straight from the ports (word 20 reads 0)
	for (int i = 0; i < 8; i++)
	{
		w[16 + i] = m_io_sw[i]->read();
	}

	// Not used
	for (int i = 24; i < 34; i++)
	{
		w[i] = 0x00;
	}

	// Keypad is decoded by hardware and sent as a bitfield alongside other inputs
	u8 sw19 = m_io_sw[3]->read();       // Read bits set in code above
	u16 const keys = m_io_keypad->read();

	if (BIT(keys, 0))
	{
		sw19 &= ~0x10;                  // the 0 key has its own dedicated bit
	}
	else
	{
		// The number keys are a binary code
		for (int n = 1; n <= 9; n++)
		{
			if (BIT(keys, n))
			{
				sw19 &= ~n;             // binary code, active low
				break;                  // first key wins, like an encoder
			}
		}
	}
	w[19] = sw19;

	c139_send(*m_sci_io, w, 34);
}


/**
*   Option PCB doesn't do anything here, so just respond with zeros
*/
void ds5000_state::optpcb_send_reply()
{
	u8 const w[2] = { 0x00, 0x00 };
	c139_send(*m_sci_option, w, 2);
}


// write data, checksum and 0x100 end-word into a C139 TX RAM and send
void ds5000_state::c139_send(namco_c139_device& sci, const u8* data, unsigned count)
{
	u8 csum = 0;

	sci.reg_w(namco_c139_device::REG_CONTROL, namco_c139_device::CONTROL_BIT8_OVERRIDE);    // data words, bit 8 clear

	for (unsigned i = 0; i < count; i++)
	{
		sci.ram_w(i, data[i]);
		csum += data[i];
	}

	sci.ram_w(count, csum);                              // checksum word
	sci.reg_w(namco_c139_device::REG_CONTROL,
			namco_c139_device::CONTROL_BIT8_OVERRIDE | namco_c139_device::CONTROL_BIT8_VALUE);// next word in buffer sets bit 8 (end of message)
	sci.ram_w(count + 1, 0xff);                          // end word
	sci.reg_w(namco_c139_device::REG_CONTROL, 0);

	sci.reg_w(namco_c139_device::REG_TXOFFSET, 0);       // TX offset of zero
	sci.reg_w(namco_c139_device::REG_TXSIZE, count + 2); // Words to send (MODE $D, START 0)
}


void ds5000_state::machine_start()
{
	save_item(NAME(m_dsp_running));
	save_item(NAME(m_led_68k));
	save_item(NAME(m_led_68020));


	m_dsp_kick_timer = timer_alloc(FUNC(ds5000_state::dsp_kick), this);

	u8* ROM = m_68k_rom->base();
	m_68k_bank->configure_entries(0, 0x20, &ROM[0], 0x100000);

	// Sound CPU program RAM is banked
	m_sndbank->configure_entries(0, 8, &m_sndprog_ram[0], 0x4000);
	m_sndbank->set_entry(1);   // page 1  (uploaded program code offset $4000 )

	m_mirror_bitmap.allocate(496, 480); // Bitmap used for flipping the mirrors

	/**
	* TODO: the master DSPs fill their point RAM from the ROM board (IO port 3 = address,
	* port 0 = bits 15-0, port 1 = bits 23-16), which namcos21_dsp_c67 doesn't handle yet.
	* Until it does, copy the point data here.
	*/
	const u16* w = reinterpret_cast<const u16*>(memregion("rom_1")->base());   // native 16-bit words
	auto rd16 = [w](offs_t a) { return u32(w[a >> 1]); };
	auto rd32 = [&rd16](offs_t a) { return (rd16(a) << 16) | rd16(a + 2); };
	auto rd8 = [&rd16](offs_t a) { return (a & 1) ? (rd16(a & ~1) & 0xff) : (rd16(a) >> 8); };

	/**
	* The polygon data header points to two tables : high bytes(bits 23 - 16) and low words(bits 15 - 0) of each 24 - bit point.
	* With the current ROMs: high table at +$207F0 (starts with the point count, $366DC),
	* low table at +$56ED0.
	*/
	const offs_t poly = 0x100000;
	const offs_t hi = poly + rd32(poly + 0x50);   // $207F0
	const offs_t lo = poly + rd32(poly + 0x54);   // $56ED0
	const u32 count = rd32(hi);                   // $366DC = 222,940

	for (int ch = 0; ch < 6; ch++)
	{
		u32* pt = reinterpret_cast<u32*>(memregion(util::string_format("namcos21dsp_c67_%d:point24", ch + 1))->base());
		for (u32 i = 0; i < count && i < 0x100000; i++)
			pt[i] = (rd8(hi + 4 + i) << 16) | rd16(lo + i * 2);
	}
}


void ds5000_state::machine_reset()
{
	reset_all_dsps(ASSERT_LINE);
	m_dsp_kick_timer->adjust(attotime::never);
	m_dsp_running = false;

	/**
	*  Initialise the C139 registers on the remote PCBs
	*  Need to do this as high-level-emulation only due to no CPU code dumps available
	*/
	for (namco_c139_device* sci : { m_sci_io.target(), m_sci_option.target() })
	{
		sci->reg_w(namco_c139_device::REG_MODE, ~namco_c139_device::MODE_NOT_RXSYNC & 0xF);   // MODE $D, as the main board uses TXSIZE for writing with no TX-complete IRQ
		sci->reg_w(namco_c139_device::REG_START, 0);      // Go. Don't hold transmit.
		sci->reg_w(namco_c139_device::REG_RXOFFSET, 0);   // RX buffer starts at 0x1000th 9-bit word location
	}
}


/* 68000 Main CPU */
void ds5000_state::main_program_map(address_map& map)
{
	map(0x000000, 0x03ffff).rom();
	map(0x100000, 0x10ffff).ram(); // stack area
	map(0x180000, 0x183fff).ram().share("nvmem");
	map(0x1c0000, 0x1fffff).m(m_main_intc, FUNC(namco_c148_device::map));
	map(0x200000, 0x200fff).mirror(0x00f000).rw(FUNC(ds5000_state::dpram_word_r), FUNC(ds5000_state::dpram_word_w));
	map(0x300000, 0x33ffff).lrw8(
		NAME([this](offs_t offset) { return m_sndprog_ram[offset]; }),
		NAME([this](offs_t offset, u8 data) { m_sndprog_ram[offset] = data; })).umask16(0x00ff);

	map(0x340000, 0x343fff).ram();
	map(0x400000, 0x43ffff).ram(); // code executed from here
	map(0x480000, 0x4bffff).ram();
	map(0x500000, 0x50ffff).ram().share(m_shared_ram);
	map(0x600000, 0x600001).lw16(NAME([this](offs_t offset, u16 data, u16 mem_mask) {
		if (ACCESSING_BITS_0_7) m_68k_bank->set_entry(data & 0x1f); }));
	map(0x680000, 0x680001).w(FUNC(ds5000_state::led_68k_w));
	map(0x700000, 0x700001).portr("DSW_CPU_68K");
	map(0xc00000, 0xc0000f).m(m_sci_main[0], FUNC(namco_c139_device::regs_map));   // C139 I/O-LINK
	map(0xc40000, 0xc43fff).m(m_sci_main[0], FUNC(namco_c139_device::data_map));
	map(0xc80000, 0xc8000f).m(m_sci_main[1], FUNC(namco_c139_device::regs_map));   // C139 OPTION-LINK
	map(0xcc0000, 0xcc3fff).m(m_sci_main[1], FUNC(namco_c139_device::data_map));
	map(0xd00000, 0xdfffff).bankr(m_68k_bank);
}

/* 68020 SUB CPU */
void ds5000_state::sub_program_map(address_map& map)
{
	map(0x00000000, 0x0003ffff).rom();
	map(0x40000000, 0x40000003).w(FUNC(ds5000_state::dsp_reset_w)).umask32(0x00ff0000);
	map(0x44000000, 0x44000003).portr("DSW_CPU_68020").w(FUNC(ds5000_state::led_68020_w));
	map(0x50000000, 0x50000003).nopr(); // & 0xffff0000
	map(0x54000000, 0x54000003).nopr(); // ? Sent basic toggling 0004/0005. Another dip/led bank?
	map(0x60000000, 0x6000ffff).lrw16(
		NAME([this](offs_t offset) { return m_shared_ram[offset]; }),
		NAME([this](offs_t offset, u16 data, u16 mem_mask) { COMBINE_DATA(&m_shared_ram[offset]); })
	);
	map(0x8000'0000, 0x8003'ffff).ram(); // Program RAM

	// Video chain 1
	map(0xf1200000, 0xf120ffff).rw(m_namcos21_dsp_c67[0], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf1400000, 0xf1400003).w(m_namcos21_dsp_c67[0], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf1440000, 0xf1440003).rw(m_namcos21_dsp_c67[0], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf1440004, 0xf147ffff).nopw();
	map(0xf1480000, 0xf14807ff).rw(m_namcos21_dsp_c67[0], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf1700000, 0xf171ffff).rw(m_c355spr[0], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_1");
	map(0xf1720000, 0xf1720007).rw(m_c355spr[0], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf1740000, 0xf174ffff).rw(m_palette[0], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_1");
	map(0xf1750000, 0xf175ffff).rw(m_palette[0], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_1_ext");
	map(0xf1600000, 0xf163ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<0>), FUNC(ds5000_state::obj_ram_write_lower<0>));
	map(0xf1680000, 0xf16bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<0>), FUNC(ds5000_state::obj_ram_write_upper<0>));

	// Video chain 2
	map(0xf2200000, 0xf220ffff).rw(m_namcos21_dsp_c67[1], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf2400000, 0xf2400003).w(m_namcos21_dsp_c67[1], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf2440000, 0xf2440003).rw(m_namcos21_dsp_c67[1], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf2440004, 0xf247ffff).nopw();
	map(0xf2480000, 0xf24807ff).rw(m_namcos21_dsp_c67[1], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf2700000, 0xf271ffff).rw(m_c355spr[1], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_2");
	map(0xf2720000, 0xf2720007).rw(m_c355spr[1], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf2740000, 0xf274ffff).rw(m_palette[1], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_2");
	map(0xf2750000, 0xf275ffff).rw(m_palette[1], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_2_ext");
	map(0xf2600000, 0xf263ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<1>), FUNC(ds5000_state::obj_ram_write_lower<1>));
	map(0xf2680000, 0xf26bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<1>), FUNC(ds5000_state::obj_ram_write_upper<1>));

	// Video chain 3
	map(0xf3200000, 0xf320ffff).rw(m_namcos21_dsp_c67[2], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf3400000, 0xf3400003).w(m_namcos21_dsp_c67[2], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf3440000, 0xf3440003).rw(m_namcos21_dsp_c67[2], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf3440004, 0xf347ffff).nopw();
	map(0xf3480000, 0xf34807ff).rw(m_namcos21_dsp_c67[2], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf3700000, 0xf371ffff).rw(m_c355spr[2], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_3");
	map(0xf3720000, 0xf3720007).rw(m_c355spr[2], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf3740000, 0xf374ffff).rw(m_palette[2], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_3");
	map(0xf3750000, 0xf375ffff).rw(m_palette[2], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_3_ext");
	map(0xf3600000, 0xf363ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<2>), FUNC(ds5000_state::obj_ram_write_lower<2>));
	map(0xf3680000, 0xf36bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<2>), FUNC(ds5000_state::obj_ram_write_upper<2>));

	// Video chain 4
	map(0xf4200000, 0xf420ffff).rw(m_namcos21_dsp_c67[3], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf4400000, 0xf4400003).w(m_namcos21_dsp_c67[3], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf4440000, 0xf4440003).rw(m_namcos21_dsp_c67[3], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf4440004, 0xf447ffff).nopw();
	map(0xf4480000, 0xf44807ff).rw(m_namcos21_dsp_c67[3], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf4700000, 0xf471ffff).rw(m_c355spr[3], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_4");
	map(0xf4720000, 0xf4720007).rw(m_c355spr[3], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf4740000, 0xf474ffff).rw(m_palette[3], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_4");
	map(0xf4750000, 0xf475ffff).rw(m_palette[3], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_4_ext");
	map(0xf4600000, 0xf463ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<3>), FUNC(ds5000_state::obj_ram_write_lower<3>));
	map(0xf4680000, 0xf46bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<3>), FUNC(ds5000_state::obj_ram_write_upper<3>));

	// Video chain 5
	map(0xf5200000, 0xf520ffff).rw(m_namcos21_dsp_c67[4], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf5400000, 0xf5400003).w(m_namcos21_dsp_c67[4], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf5440000, 0xf5440003).rw(m_namcos21_dsp_c67[4], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf5440004, 0xf547ffff).nopw();
	map(0xf5480000, 0xf54807ff).rw(m_namcos21_dsp_c67[4], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf5700000, 0xf571ffff).rw(m_c355spr[4], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_5");
	map(0xf5720000, 0xf5720007).rw(m_c355spr[4], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf5740000, 0xf574ffff).rw(m_palette[4], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_5");
	map(0xf5750000, 0xf575ffff).rw(m_palette[4], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_5_ext");
	map(0xf5600000, 0xf563ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<4>), FUNC(ds5000_state::obj_ram_write_lower<4>));
	map(0xf5680000, 0xf56bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<4>), FUNC(ds5000_state::obj_ram_write_upper<4>));

	// Video chain 6
	map(0xf6200000, 0xf620ffff).rw(m_namcos21_dsp_c67[5], FUNC(namcos21_dsp_c67_device::dspram16_r), FUNC(namcos21_dsp_c67_device::dspram16_w));
	map(0xf6400000, 0xf6400003).w(m_namcos21_dsp_c67[5], FUNC(namcos21_dsp_c67_device::pointram_control_w));
	map(0xf6440000, 0xf6440003).rw(m_namcos21_dsp_c67[5], FUNC(namcos21_dsp_c67_device::pointram_data_r), FUNC(namcos21_dsp_c67_device::pointram_data_w));
	map(0xf6440004, 0xf647ffff).nopw();
	map(0xf6480000, 0xf64807ff).rw(m_namcos21_dsp_c67[5], FUNC(namcos21_dsp_c67_device::namcos21_depthcue_r), FUNC(namcos21_dsp_c67_device::namcos21_depthcue_w));
	map(0xf6700000, 0xf671ffff).rw(m_c355spr[5], FUNC(namco_c355spr_device::spriteram_r), FUNC(namco_c355spr_device::spriteram_w)).share("objram_6");
	map(0xf6720000, 0xf6720007).rw(m_c355spr[5], FUNC(namco_c355spr_device::position_r), FUNC(namco_c355spr_device::position_w));
	map(0xf6740000, 0xf674ffff).rw(m_palette[5], FUNC(palette_device::read16), FUNC(palette_device::write16)).share("palette_6");
	map(0xf6750000, 0xf675ffff).rw(m_palette[5], FUNC(palette_device::read16_ext), FUNC(palette_device::write16_ext)).share("palette_6_ext");
	map(0xf6600000, 0xf663ffff).rw(FUNC(ds5000_state::obj_ram_read_lower<5>), FUNC(ds5000_state::obj_ram_write_lower<5>));
	map(0xf6680000, 0xf66bffff).rw(FUNC(ds5000_state::obj_ram_read_upper<5>), FUNC(ds5000_state::obj_ram_write_upper<5>));

	map(0xf700'0000, 0xf7ff'ffff).rom().region("romboard_68020", 0);
}

/* 68B09 Sound CPU */
void ds5000_state::sound_program_map(address_map& map)
{
	map(0x0000, 0x3fff).bankr(m_sndbank);
	map(0x4000, 0x4001).ram();
	map(0x5000, 0x51ff).mirror(0x0e00).rw(m_c140, FUNC(c140_device::c140_r), FUNC(c140_device::c140_w));
	map(0x6000, 0x61ff).mirror(0x0e00).rw(m_c140, FUNC(c140_device::c140_r), FUNC(c140_device::c140_w));
	map(0x7000, 0x77ff).mirror(0x0800).rw(FUNC(ds5000_state::dpram_byte_r), FUNC(ds5000_state::dpram_byte_w)).share("sound_dpram");
	map(0x8000, 0x9fff).ram();
	map(0xa000, 0xbfff).ram();
	map(0xc000, 0xffff).lr8(NAME([this](offs_t offset) { return m_sndprog_ram[offset]; }));
	map(0xc000, 0xc001).w(FUNC(ds5000_state::sound_bankselect_w));
	map(0xd001, 0xd001).nopw();
	map(0xe000, 0xe000).nopw();
}

/**
* Start DSPs once 68020 has loaded them
*/
TIMER_CALLBACK_MEMBER(ds5000_state::dsp_kick)
{
	for (int i = 0; i < 6; i++)
	{
		m_namcos21_dsp_c67[i]->reset_kickstart();
	}
}

void ds5000_state::screen_vblank(int state)
{
	if (state)
		m_main_intc->vblank_irq_trigger();
}

void ds5000_state::ds5000(machine_config& config)
{
	config.set_maximum_quantum(attotime::from_hz(60 * 500)); // 500 CPU slices per frame

	M68000(config, m_maincpu, 49.152_MHz_XTAL / 4);
	m_maincpu->set_addrmap(AS_PROGRAM, &ds5000_state::main_program_map);

	M68020(config, m_subcpu, 49.152_MHz_XTAL / 2);
	m_subcpu->set_addrmap(AS_PROGRAM, &ds5000_state::sub_program_map);
	m_subcpu->set_vblank_int("screen_1", FUNC(ds5000_state::irq1_line_hold));

	M6809(config, m_audiocpu, 49.152_MHz_XTAL / 24);
	m_audiocpu->set_addrmap(AS_PROGRAM, &ds5000_state::sound_program_map);

	NVRAM(config, "nvmem", nvram_device::DEFAULT_ALL_1);

	NAMCO_C148(config, m_main_intc, m_maincpu, true);
	m_main_intc->out_ext1_callback().set(FUNC(ds5000_state::sound_reset_w));

	m_main_intc->out_ext2_callback().set([this](u8 data)
		{ m_subcpu->set_input_line(INPUT_LINE_RESET, (data & 1) ? CLEAR_LINE : ASSERT_LINE); });

	for (size_t scn = 0; scn < 6; scn++)
	{
		SCREEN(config, m_screen[scn]);
		m_screen[scn]->set_raw(49.152_MHz_XTAL / 2, 768, 0, 496, 264 * 2, 0, 480);
		m_screen[scn]->set_palette(m_palette[scn]);

		// Palette for 2D/3D
		PALETTE(config, m_palette[scn]).set_format(palette_device::xBRG_888, 0x10000 / 2);
		m_palette[scn]->set_membits(16);

		NAMCO_C355SPR(config, m_c355spr[scn], 0);
		m_c355spr[scn]->set_screen(m_screen[scn]);
		m_c355spr[scn]->set_palette(m_palette[scn]);
		m_c355spr[scn]->set_color_base(0x1000); // TODO : verify palette offset
		m_c355spr[scn]->set_mix_callback(FUNC(ds5000_state::sprite_mix_callback));
		m_c355spr[scn]->set_external_prifill(true);
		m_c355spr[scn]->set_scroll_offsets(10, 40);

		NAMCOS21_3D(config, m_namcos21_3d[scn], 0);
		m_namcos21_3d[scn]->set_depth_reverse(true);
		m_namcos21_3d[scn]->set_num_palettes(0x10);

		m_namcos21_3d[scn]->set_framebuffer_size(496, 480);
		NAMCOS21_DSP_C67(config, m_namcos21_dsp_c67[scn], 0);
	}

	// Trigger interrupt controller of first screen's start-of-vblank
	m_screen[0]->screen_vblank().set(FUNC(ds5000_state::screen_vblank));

	m_screen[0]->set_screen_update(FUNC(ds5000_state::screen_update<0>));
	m_screen[1]->set_screen_update(FUNC(ds5000_state::screen_update<1>));
	m_screen[2]->set_screen_update(FUNC(ds5000_state::screen_update<2>));
	m_screen[3]->set_screen_update(FUNC(ds5000_state::screen_update<3>));
	m_screen[4]->set_screen_update(FUNC(ds5000_state::screen_update<4>));
	m_screen[5]->set_screen_update(FUNC(ds5000_state::screen_update<5>));

	m_namcos21_dsp_c67[0]->set_renderer_tag("namcos21_3d_1");
	m_namcos21_dsp_c67[1]->set_renderer_tag("namcos21_3d_2");
	m_namcos21_dsp_c67[2]->set_renderer_tag("namcos21_3d_3");
	m_namcos21_dsp_c67[3]->set_renderer_tag("namcos21_3d_4");
	m_namcos21_dsp_c67[4]->set_renderer_tag("namcos21_3d_5");
	m_namcos21_dsp_c67[5]->set_renderer_tag("namcos21_3d_6");


	// Sound hardware
	SPEAKER(config, "mono").front_center();

	C140(config, m_c140, 49.152_MHz_XTAL / 8 / 288).add_route(ALL_OUTPUTS, "mono", 0.75); // 21.333kHz, copied from other Namco drivers

	m_c140->set_addrmap(0, &ds5000_state::c140_map);
	m_c140->int1_callback().set_inputline(m_audiocpu, M6809_FIRQ_LINE);

	NAMCO_C139(config, m_sci_main[0], 0U);
	NAMCO_C139(config, m_sci_main[1], 0U);
	NAMCO_C139(config, m_sci_io, 0U);
	NAMCO_C139(config, m_sci_option, 0U);

	// Main <-> IO PCB
	m_sci_io->receive_from(*m_sci_main[0]);
	m_sci_main[0]->receive_from(*m_sci_io);

	// Main <-> Option PCB
	m_sci_option->receive_from(*m_sci_main[1]);
	m_sci_main[1]->receive_from(*m_sci_option);

	// Callbacks on CPUs
	m_sci_main[0]->irq_cb().set([this](int state) { if (state) m_main_intc->cpu_irq_trigger(); });
	m_sci_main[1]->irq_cb().set([this](int state) { if (state) m_main_intc->ex_irq_trigger(); });

	// Callbacks on Option PCBs
	m_sci_io->irq_cb().set(FUNC(ds5000_state::iopcb_rx_irq));
	m_sci_option->irq_cb().set(FUNC(ds5000_state::optpcb_rx_irq));

	// Use a layout to put screens in a useable order
	config.set_default_layout(layout_ds5000);
}

static INPUT_PORTS_START(ds5000)

	PORT_START("DSW_CPU_68K")
	PORT_DIPNAME(0x0001, 0x0001, "Transmission")
	PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x0001, "Automatic")
	PORT_DIPSETTING(0x0000, "Manual")
	PORT_DIPUNKNOWN_DIPLOC(0x0002, 0x0002, "SW1:2")
	PORT_DIPUNKNOWN_DIPLOC(0x0004, 0x0004, "SW1:3")
	PORT_DIPUNKNOWN_DIPLOC(0x0008, 0x0008, "SW1:4")
	PORT_DIPUNKNOWN_DIPLOC(0x0010, 0x0010, "SW1:5")
	PORT_DIPUNKNOWN_DIPLOC(0x0020, 0x0020, "SW1:6")
	PORT_DIPUNKNOWN_DIPLOC(0x0040, 0x0040, "SW1:7")
	PORT_DIPUNKNOWN_DIPLOC(0x0080, 0x0080, "SW1:8")

	PORT_START("DSW_CPU_68020")
	PORT_DIPUNKNOWN_DIPLOC(0x00010000, 0x00010000, "SW3:1")
	PORT_DIPUNKNOWN_DIPLOC(0x00020000, 0x00020000, "SW3:2")
	PORT_DIPUNKNOWN_DIPLOC(0x00040000, 0x00040000, "SW3:3")
	PORT_DIPUNKNOWN_DIPLOC(0x00080000, 0x00080000, "SW3:4")
	PORT_DIPUNKNOWN_DIPLOC(0x00100000, 0x00100000, "SW3:5")
	PORT_DIPUNKNOWN_DIPLOC(0x00200000, 0x00200000, "SW3:6")
	PORT_DIPUNKNOWN_DIPLOC(0x00400000, 0x00400000, "SW3:7")
	PORT_DIPUNKNOWN_DIPLOC(0x00800000, 0x00800000, "SW3:8")

	PORT_DIPNAME(0x01000000, 0x01000000, "Screen Enable 1")
	PORT_DIPLOCATION("SW4:1")
	PORT_DIPSETTING(0x01000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))
	PORT_DIPNAME(0x02000000, 0x02000000, "Screen Enable 2")
	PORT_DIPLOCATION("SW4:2")
	PORT_DIPSETTING(0x02000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))
	PORT_DIPNAME(0x04000000, 0x04000000, "Screen Enable 3")
	PORT_DIPLOCATION("SW4:3")
	PORT_DIPSETTING(0x04000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))
	PORT_DIPNAME(0x08000000, 0x08000000, "Screen Enable 4")
	PORT_DIPLOCATION("SW4:4")
	PORT_DIPSETTING(0x08000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))
	PORT_DIPNAME(0x10000000, 0x10000000, "Screen Enable 5")
	PORT_DIPLOCATION("SW4:5")
	PORT_DIPSETTING(0x10000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))
	PORT_DIPNAME(0x20000000, 0x20000000, "Screen Enable 6")
	PORT_DIPLOCATION("SW4:6")
	PORT_DIPSETTING(0x20000000, DEF_STR(On))
	PORT_DIPSETTING(0x00000000, DEF_STR(Off))

	/* IO PCB inputs */
	PORT_START("AN_IP0")
	PORT_BIT(0xfff, 0x7ff, IPT_PADDLE) PORT_MINMAX(0x000, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(80) PORT_NAME("Steering")

	PORT_START("AN_IP1")
	PORT_BIT(0xfff, 0x7ff, IPT_PEDAL) PORT_MINMAX(0x7ff, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(200) PORT_NAME("Accelerator")

	PORT_START("AN_IP2")
	PORT_BIT(0xfff, 0x7ff, IPT_PEDAL2) PORT_MINMAX(0x7ff, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(200) PORT_NAME("Brake")

	PORT_START("AN_IP3")
	PORT_BIT(0xfff, 0x7ff, IPT_PEDAL3) PORT_MINMAX(0x7ff, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(40) PORT_NAME("Clutch")

	PORT_START("AN_IP4")
	PORT_BIT(0xfff, 0x7ff, IPT_PADDLE_V) PORT_MINMAX(0x000, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(80) PORT_CENTERDELTA(0) PORT_NAME("Transmission")

	PORT_START("AN_IP5")
	PORT_BIT(0xfff, 0x7ff, IPT_AD_STICK_Z) PORT_MINMAX(0x7ff, 0xfff) PORT_SENSITIVITY(100) PORT_KEYDELTA(40) PORT_CENTERDELTA(0)  PORT_NAME("Side/Hand Brake")

	PORT_START("IO_SW16")
	PORT_BIT(0x1, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Stop Play")
	PORT_BIT(0x2, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Pause")
	PORT_BIT(0x4, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Accident")
	PORT_BIT(0x8, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Preset Run")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Course")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Viewpoint")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Playback")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Teaching Materials") PORT_CODE(KEYCODE_M)

	PORT_START("IO_SW17")
	PORT_BIT(0x1, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video FWD")
	PORT_BIT(0x2, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Pause")
	PORT_BIT(0x4, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video RWD")
	PORT_BIT(0x8, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Play")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Stop")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Rev Play")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Frame Search")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Video Scene")

	PORT_START("IO_SW18")
	PORT_BIT(0x1f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Stop")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Expansion")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Data Transfer")

	//The numeric keypad
	PORT_START("IO_KEYPAD")
	PORT_BIT(0x001, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 0") PORT_CODE(KEYCODE_0_PAD)
	PORT_BIT(0x002, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 1") PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x004, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 2") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x008, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 3") PORT_CODE(KEYCODE_3_PAD)
	PORT_BIT(0x010, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 4") PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x020, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 5") PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0x040, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 6") PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT(0x080, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 7") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x100, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 8") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x200, IP_ACTIVE_HIGH, IPT_KEYPAD) PORT_NAME("Keypad 9") PORT_CODE(KEYCODE_9_PAD)

	PORT_START("IO_SW19")
	PORT_BIT(0x1f, IP_ACTIVE_LOW, IPT_UNUSED) // Keypad bitfield
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYPAD) PORT_NAME("Keypad Clear")PORT_CODE(KEYCODE_DEL_PAD)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1) PORT_NAME("Keypad Start") PORT_CODE(KEYCODE_ENTER_PAD) PORT_CODE(KEYCODE_1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START("IO_SW20")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START("IO_SW21")   // b0-7: WIPER AUTO, WIPER 1, WIPER 2, WASHER, WINKER L, WINKER R, HAZARD, HORN
	PORT_BIT(0x1, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Wiper Auto") PORT_TOGGLE
	PORT_BIT(0x2, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Wiper 1") PORT_TOGGLE
	PORT_BIT(0x4, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Wiper 2") PORT_TOGGLE
	PORT_BIT(0x8, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Washer") PORT_TOGGLE
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Winker Left") PORT_TOGGLE
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Winker Right") PORT_TOGGLE
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Hazards") PORT_TOGGLE
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Horn")

	PORT_START("IO_SW22")   // b0-7: SMALL LIGHT, LIGHT, HIBEAM, PASSING, KEY ACC, KEY ON, KEY START, SHIFT LOCK
	PORT_BIT(0x1, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Small Light") PORT_TOGGLE
	PORT_BIT(0x2, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Light") PORT_TOGGLE
	PORT_BIT(0x4, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Hi-Beam") PORT_TOGGLE
	PORT_BIT(0x8, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Passing") PORT_TOGGLE
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("KEY = Acc") PORT_CODE(KEYCODE_K)PORT_TOGGLE
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("KEY = On") PORT_CODE(KEYCODE_O) PORT_TOGGLE
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("KEY = Start") PORT_CODE(KEYCODE_S)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Shift Lock") PORT_TOGGLE

	PORT_START("IO_SW23")
	PORT_BIT(0x1, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Playback Speed Up")
	PORT_BIT(0x2, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Playback Speed Down")
	PORT_BIT(0x4, IP_ACTIVE_LOW, IPT_SERVICE) PORT_TOGGLE PORT_NAME("Test")
	PORT_BIT(0x8, IP_ACTIVE_LOW, IPT_SERVICE1) PORT_NAME("Service")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_TOGGLE PORT_NAME("Video/Drive")
	PORT_BIT(0xE0, IP_ACTIVE_LOW, IPT_UNKNOWN)

INPUT_PORTS_END

ROM_START(ds5000)

	ROM_REGION(0x40000, "maincpu", 0) // DS2 93/11/04 20:39:16 string. On CPU68K board
	ROM_LOAD16_BYTE("dsk1_prgub.9c", 0x00000, 0x20000, CRC(bd205b6a) SHA1(0f8f3cea06f50b6ecdaf0648b275c657bd133c6b)) // 1111xxxxxxxxxxxxx = 0xFF
	ROM_LOAD16_BYTE("dsk1_prglb.9a", 0x00001, 0x20000, CRC(263fc8ac) SHA1(cbb93f3eecbe4f11edf8a03994c391917d965d2c)) // 1111xxxxxxxxxxxxx = 0xFF

	ROM_REGION(0x40000, "subcpu", 0) // DS1 91/07/10 17:11:50 string. On CPU020 board
	ROM_LOAD16_BYTE("dsk1_prog3.18b", 0x00000, 0x20000, CRC(9d55673b) SHA1(23fa73d473a9e02f674426ebd474e5cc0b4f2a44)) // 1111xxxxxxxxxxxxx = 0xFF
	ROM_LOAD16_BYTE("dsk1_prog2.14b", 0x00001, 0x20000, CRC(0245f06f) SHA1(dfd2476aeeba1bd7cd8499762abce00e97c7cca6)) // 1111xxxxxxxxxxxxx = 0xFF
	// prog 0-1 and data 0-3 sockets not populated


	ROM_REGION16_BE(0x400000, "c140_region", ROMREGION_ERASE00) // on CPU68K board. TODO: verify ROM loading
	ROM_LOAD16_BYTE("dsk1-voi0.4t", 0x000000, 0x80000, CRC(273d019e) SHA1(149c2000d27d238ed6de729f162f7b2c1739d9da))
	ROM_LOAD16_BYTE("dsk1-voi1.6t", 0x100000, 0x80000, CRC(c57b8382) SHA1(7d2187fdb410002630fdd60468abf1083825617f))
	ROM_LOAD16_BYTE("dsk1-voi2.7t", 0x200000, 0x80000, CRC(4477e975) SHA1(a78367932309f87952f129ffb407109142d0e722))
	ROM_LOAD16_BYTE("dsk1-voi3.9t", 0x300000, 0x80000, CRC(ca8aeb04) SHA1(340f63cfcf96f2a7a979619fc18132df8d81a8c2))
	// voice 4-7 sockets are populated with RAM instead of ROM

	ROM_REGION16_BE(0x200000, "rom_1", 0) // on ROM board. TODO: verify ROM loading
	// CPU68K
	ROM_LOAD16_BYTE("dss2_a0u.12a", 0x000000, 0x20000, CRC(55755eb3) SHA1(d75fd9139d0783dc75ca2107cccb2612d427e8ba))
	ROM_LOAD16_BYTE("dss2_a0l.8a", 0x000001, 0x20000, CRC(8b53cbe5) SHA1(0c9dba0949399b7d427a618fa1cd6fa890d2862b))
	// CPU020
	ROM_LOAD16_BYTE("dss2_a1u.13a", 0x040000, 0x20000, CRC(a10811ff) SHA1(9ae20aa409d04c2c36a13c1b1f2c2570b891cd06)) // 1xxxxxxxxxxxxxxxx = 0xFF
	ROM_LOAD16_BYTE("dss2_a1l.9a", 0x040001, 0x20000, CRC(c771e9bf) SHA1(acce88e01142f647ee059b196c5eec7832457ff3)) // 1xxxxxxxxxxxxxxxx = 0xFF
	// object
	ROM_LOAD16_BYTE("dss2_a2u.14a", 0x080000, 0x40000, CRC(30c11b0f) SHA1(2c5ecc52e3373106c2cf6c9ddbe1af07e861a827))
	ROM_LOAD16_BYTE("dss2_a2l.10a", 0x080001, 0x40000, CRC(0e787b6b) SHA1(5ecec393e1629f00ab828f810feb79fb14b80563))
	// polygon
	ROM_LOAD16_BYTE("dss2_a3u.15a", 0x100000, 0x80000, CRC(067e4890) SHA1(799ec54cf68a6f5cbe1adefb76de8cccb31aa030))
	ROM_LOAD16_BYTE("dss2_a3l.11a", 0x100001, 0x80000, CRC(01d461f5) SHA1(5858e6ec60e339b39e1875853a91776ea5229214))
	// a4-7u and a4-7l sockets not populated

	ROM_REGION16_BE(0x200000, "rom_2", 0) // on ROM board. TODO: verify ROM loading
	ROM_LOAD16_BYTE("dsw2_b4u.12f", 0x000000, 0x20000, CRC(51951824) SHA1(43a5702b7c2b6aa6a12d9adc4823cc3033db370b))
	ROM_LOAD16_BYTE("dsw2_b4l.8f", 0x000001, 0x20000, CRC(9f889865) SHA1(9326d6981c489d65519ec498560717cf86032dba))
	ROM_LOAD16_BYTE("dsw2_b5u.13f", 0x040000, 0x20000, CRC(b69d9d58) SHA1(146e2e881becef384ceed49033ca30dfeca87f19))
	ROM_LOAD16_BYTE("dsw2_b5l.9f", 0x040001, 0x20000, CRC(11b112dc) SHA1(0ef54786df7d54514619c13ad7eea0ce7815fe42))
	ROM_LOAD16_BYTE("dsw2_b6u.14f", 0x080000, 0x40000, CRC(90609bee) SHA1(dc2cf98f630a86458ee33867401619def2c9bf8f))
	ROM_LOAD16_BYTE("dsw2_b6l.10f", 0x080001, 0x40000, CRC(f2c7200a) SHA1(38232be89cc64b47738b9803f56b88fe2ca0348a))
	ROM_LOAD16_BYTE("dsw2_b7u.15f", 0x100000, 0x80000, CRC(db369aef) SHA1(5d1c90a20de02d65904d21bffc68624c08aa433c))
	ROM_LOAD16_BYTE("dsw2_b7l.11f", 0x100001, 0x80000, CRC(3466bea4) SHA1(7f21b7dec83ce3be8a86696d5a97b61438cde2ec))
	// b0-3u and b0-3l sockets not populated

	// copy the banks for endianness alignment
	// The ROM board is visible to both CPUs; each region covers the CPU's whole window onto it
	// (68000: 32 x 1MB banks, 68020: 16MB), with empty sockets reading $FF.
	ROM_REGION32_BE(0x1000000, "romboard_68020", ROMREGION_ERASEFF)
	ROM_COPY("rom_1", 0x0000000, 0x000000, 0x200000)
	ROM_COPY("rom_2", 0x0000000, 0x200000, 0x200000)

	ROM_REGION16_BE(0x2000000, "romboard_68k", ROMREGION_ERASEFF)
	ROM_COPY("rom_1", 0x0000000, 0x000000, 0x200000)
	ROM_COPY("rom_2", 0x0000000, 0x200000, 0x200000)


	// Object tiles in ROM.
	ROM_REGION(0x200000, "c355spr_1", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	ROM_REGION(0x200000, "c355spr_2", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	ROM_REGION(0x200000, "c355spr_3", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	ROM_REGION(0x200000, "c355spr_4", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	ROM_REGION(0x200000, "c355spr_5", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	ROM_REGION(0x200000, "c355spr_6", ROMREGION_ERASE00)
	ROM_LOAD32_BYTE("dsk1_obj0.9z", 0x000000, 0x40000, CRC(280de1a6) SHA1(c50bcd5c3fa0dc89ac19925b4841fb62480dfcf6))
	ROM_LOAD32_BYTE("dsk1_obj1.9y", 0x000001, 0x40000, CRC(b4e1b412) SHA1(f819fdbadcebe808eab162044e3c5be260ce58b3))
	ROM_LOAD32_BYTE("dsk1_obj2.9w", 0x000002, 0x40000, CRC(26b257fa) SHA1(74dc3ae304bf46d8bfecde2f5d3b2eb1196974e1))
	ROM_LOAD32_BYTE("dsk1_obj3.9t", 0x000003, 0x40000, CRC(481b6880) SHA1(58e0762427bce389e2617df83eca8551f4d75a1c))

	// Point data stored in RAM, Loaded by the 68020 from ROMboard copies
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_1:point24", ROMREGION_ERASE00)
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_2:point24", ROMREGION_ERASE00)
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_3:point24", ROMREGION_ERASE00)
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_4:point24", ROMREGION_ERASE00)
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_5:point24", ROMREGION_ERASE00)
	ROM_REGION32_BE(0x400000, "namcos21dsp_c67_6:point24", ROMREGION_ERASE00)

	ROM_REGION(0x200, "cpu020_plds", ROMREGION_ERASE00)
	ROM_LOAD("3p0201.12r", 0x000, 0x149, NO_DUMP) // AMPAL18P8BPC

	ROM_REGION(0x400, "cpu68k_plds", ROMREGION_ERASE00)
	ROM_LOAD("3p68k1.9k", 0x000, 0x0cc, NO_DUMP) // PAL20L10ACNS
	ROM_LOAD("3p68k2.11r", 0x100, 0x117, NO_DUMP) // PALCE16V8H-15
	ROM_LOAD("3p68k5.9e", 0x300, 0x0cc, NO_DUMP) // PAL20L10ACNS

	ROM_REGION(0xb00, "rom_plds", ROMREGION_ERASE00)
	ROM_LOAD("3prom1.2e", 0x000, 0x0cc, NO_DUMP) // chip type unreadable
	ROM_LOAD("3prom2.5c", 0x100, 0x149, CRC(34d260e8) SHA1(b3d55a77a851316886da04a12b1c28c8d3acaf12)) // PLHS18P8A
	ROM_LOAD("3prom3.5f", 0x300, 0x149, CRC(38836bd3) SHA1(e49578fc606b4fcb0d5e96cb338e217ed32ce0ad)) // PLHS18P8A
	ROM_LOAD("3prom4.6c", 0x500, 0x117, NO_DUMP) // PAL16L8BCN
	ROM_LOAD("3prom5.6f", 0x700, 0x117, NO_DUMP) // PAL16L8BCN
	ROM_LOAD("3prom6.9r", 0x900, 0x149, CRC(582a081c) SHA1(03d8935fed94f9811eb220e1942a047af4118162)) // PLHS18P8A

	ROM_REGION(0x500, "dsp_plds", ROMREGION_ERASE00)
	ROM_LOAD("3pdsp1.17c", 0x000, 0x0cc, NO_DUMP) // PAL.. exact chip type not readable
	ROM_LOAD("3pdsp2.2e", 0x100, 0x117, NO_DUMP) // chip type not readable
	ROM_LOAD("3pdsp5.17d", 0x300, 0x117, NO_DUMP) // GAL16V8A

	ROM_REGION(0x200, "pgn_plds", ROMREGION_ERASE00)
	ROM_LOAD("3ppgn1.4c", 0x000, 0x149, NO_DUMP) // PAL18.. exact chip type not readable

	ROM_REGION(0xa00, "obj_plds", ROMREGION_ERASE00)
	ROM_LOAD("3pobj1.6c", 0x000, 0x149, NO_DUMP) // chip type unreadable
	ROM_LOAD("3pobj2.6b", 0x200, 0x149, NO_DUMP) // chip type unreadable
	ROM_LOAD("3pobj3.21n", 0x400, 0x149, NO_DUMP) // PLHS18P8A
	ROM_LOAD("3pobj4.22j", 0x600, 0x149, NO_DUMP) // PLHS18P8A
	ROM_LOAD("3pobj5.22k", 0x800, 0x149, NO_DUMP) // chip type unreadable

	ROM_END
} // anonymous namespace


GAME(1993, ds5000, 0, ds5000, ds5000, ds5000_state, empty_init, ROT0, "Namco / Mitsubishi", "DS-5000 Driving Simulator", MACHINE_NOT_WORKING)
