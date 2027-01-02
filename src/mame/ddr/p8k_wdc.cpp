// license:BSD-3-Clause
// copyright-holders:Oliver Lehmann
/***************************************************************************

    P8000 WDC (Winchester disk controller), software emulation

    Author: Oliver Lehmann <lehmann@ans-netz.de>

    See p8k_wdc.h for a description of the interface.

***************************************************************************/

#include "emu.h"
#include "p8k_wdc.h"

#include <algorithm>
#include <cstring>


DEFINE_DEVICE_TYPE(P8K_WDC, p8k_wdc_device, "p8k_wdc", "P8000 WDC (software emulation)")

void p8k_wdc_device::device_add_mconfig(machine_config &config)
{
	HARDDISK(config, m_hdd);
}

void p8k_wdc_device::device_start()
{
	m_buf = std::make_unique<uint8_t []>(BUFSIZE);
	m_ram = std::make_unique<uint8_t []>(RAMSIZE);
	std::fill_n(m_ram.get(), RAMSIZE, 0);
	m_timer = timer_alloc(FUNC(p8k_wdc_device::timer_cb), this);

	save_item(NAME(m_status));
	save_item(NAME(m_tr));
	save_item(NAME(m_te));
	save_item(NAME(m_dummy_pending));
	save_item(NAME(m_in_reset));
	save_item(NAME(m_phase));
	save_item(NAME(m_cmd));
	save_item(NAME(m_cmd_idx));
	save_item(NAME(m_len));
	save_item(NAME(m_pos));
	save_item(NAME(m_err_code));
	save_item(NAME(m_par));
	save_item(NAME(m_disk_valid));
	save_item(NAME(m_initialized));
	save_item(NAME(m_btt_cleared));
	save_item(NAME(m_blocks));
	save_pointer(NAME(m_buf), BUFSIZE);
	save_pointer(NAME(m_ram), RAMSIZE);
}

void p8k_wdc_device::device_reset()
{
	// the PIO outputs are floating after a reset, the RESET line is pulled up
	m_timer->adjust(attotime::never);
	m_in_reset = true;
	m_te = false;
	m_tr = false;
	m_phase = PH_HELD;
	set_status(ST_IDLE);
}

void p8k_wdc_device::wdc_reset()
{
	m_timer->adjust(attotime::never);
	m_te = false;
	m_tr = false;
	m_dummy_pending = false;
	m_btt_cleared = false;
	init_disk();
	m_initialized = true;
	enter_cmd();
}

void p8k_wdc_device::enter_cmd()
{
	m_phase = PH_CMD;
	m_cmd_idx = 0;
	m_tr = false;
	set_status(ST_GCMD);
}

void p8k_wdc_device::begin_busy(int tm, const attotime &delay)
{
	m_phase = PH_BUSY;
	m_tr = false;
	set_status(ST_IDLE);
	m_timer->adjust(delay, tm);
}

TIMER_CALLBACK_MEMBER(p8k_wdc_device::timer_cb)
{
	switch (param)
	{
	case TM_EXEC:      execute(); break;
	case TM_ENTER_CMD: enter_cmd(); break;
	case TM_RX_DONE:   rx_done(); break;
	case TM_ERROR:
		m_buf[0] = m_err_code;
		start_tx(1);
		set_status(ST_ERROR);
		break;
	}
}

void p8k_wdc_device::start_tx(uint32_t len)
{
	m_phase = PH_TX;
	m_len = len;
	m_pos = 0;
	m_tr = true;
	m_dummy_pending = m_te;
	set_status(ST_WDATA);
}

void p8k_wdc_device::start_rx(uint32_t len)
{
	m_len = len;
	m_pos = 0;
	if (len == 0)
	{
		begin_busy(TM_RX_DONE, attotime::from_usec(100));
		return;
	}
	m_phase = PH_RX;
	set_status(ST_RDATA);
}

void p8k_wdc_device::fail(uint8_t code)
{
	// the real WDC takes a while before it reports an error; reporting it
	// too early makes the host lose the handshake
	m_err_code = code;
	begin_busy(TM_ERROR, attotime::from_msec(70));
}

uint8_t p8k_wdc_device::status_r()
{
	// bits 5/6 only matter while the PIO port is an input: they show the pin levels
	return ((~m_status) & 0x07) | (m_tr ? 0x80 : 0x00) | (m_in_reset ? 0x20 : 0x00) | (m_te ? 0x40 : 0x00);
}

void p8k_wdc_device::control_w(uint8_t data)
{
	const bool te = BIT(data, 6);
	if (te && !m_te)
		m_dummy_pending = true; // the host's dummy read before the first byte

	m_te = te;

	if (BIT(data, 5))
	{
		// controller held in reset: it ignores everything the host does
		if (!m_in_reset)
		{
			m_in_reset = true;
			m_timer->adjust(attotime::never);
			m_tr = false;
			m_phase = PH_HELD;
			set_status(ST_IDLE);
		}
	}
	else if (m_in_reset)
	{
		m_in_reset = false;
		wdc_reset();
	}
}

uint8_t p8k_wdc_device::data_r()
{
	if (m_phase != PH_TX || !m_te)
		return 0xff;

	if (m_dummy_pending)
	{
		m_dummy_pending = false;
		return 0xff;
	}

	const uint8_t data = m_buf[m_pos++];
	if (m_pos >= m_len)
		begin_busy(TM_ENTER_CMD, attotime::from_usec(100));
	return data;
}

void p8k_wdc_device::data_w(uint8_t data)
{
	switch (m_phase)
	{
	case PH_CMD:
		m_cmd[m_cmd_idx++] = data;
		if (m_cmd_idx >= sizeof(m_cmd))
			begin_busy(TM_EXEC, attotime::from_usec(200));
		break;

	case PH_RX:
		m_buf[m_pos++] = data;
		if (m_pos >= m_len)
			begin_busy(TM_RX_DONE, attotime::from_usec(100));
		break;

	default:
		break;
	}
}

//-------------------------------------------------
//  disk access and parameter table
//-------------------------------------------------

// With "skip_bad" set, the tracks of the bad track table do not count: every block is
// mapped on its own, so a transfer can go across bad tracks.
// The firmware always handles whole sectors, also if the length (in bytes) is not a multiple
// of the sector size: WEGA swaps in units of 256 bytes.
bool p8k_wdc_device::read_blocks(uint32_t lba, uint32_t len, bool skip_bad)
{
	for (uint32_t i = 0; i * BLOCKLEN < len; i++)
		if (!read_sector(skip_bad ? skip_bad_tracks(lba + i) : lba + i, &m_buf[i * BLOCKLEN]))
			return false;
	return true;
}

bool p8k_wdc_device::write_blocks(uint32_t lba, uint32_t len, bool skip_bad)
{
	for (uint32_t i = 0; i * BLOCKLEN < len; i++)
		if (!write_sector(skip_bad ? skip_bad_tracks(lba + i) : lba + i, &m_buf[i * BLOCKLEN]))
			return false;
	return true;
}

// Bad track table (BTT): byte count (16 bit, 3 per entry), then the entries (cylinder
// high/low, head) of the tracks that are bad, sorted, and 0xff 0xff 0xff after the last one.
// The tracks are numbered cylinder * heads + head, the entries beyond the first
// cylinder (it holds PAR and BTT) are skipped by the P8000 block addressing.
uint32_t p8k_wdc_device::btt_tracks(uint32_t *tracks) const
{
	const uint8_t *btt = &m_par[POS_PAR_WDC_BTT];
	const uint32_t entries = std::min<uint32_t>((btt[0] | (btt[1] << 8)) / 3, 40);
	uint32_t count = 0;

	for (uint32_t i = 0; i < entries; i++)
	{
		const uint32_t cyl = (btt[2 + i * 3] << 8) | btt[3 + i * 3];
		const uint32_t head = btt[4 + i * 3];
		if (cyl == 0 || cyl >= hdd_cylinders() || head >= hdd_heads())
			continue;
		tracks[count++] = cyl * hdd_heads() + head;
	}

	std::sort(tracks, tracks + count);
	return std::unique(tracks, tracks + count) - tracks;
}

void p8k_wdc_device::clear_btt()
{
	std::fill_n(&m_par[POS_PAR_WDC_BTT], 125, 0x00);
	std::fill_n(&m_par[POS_PAR_WDC_BTT + 2], 3, 0xff);
}

// The firmware (sc_def) moves a requested track up by one for every bad track which
// is at or before it.
uint32_t p8k_wdc_device::skip_bad_tracks(uint32_t lba) const
{
	// the host can write a parameter table without sectors
	if (!hdd_sectors())
		return lba;

	uint32_t track = lba / hdd_sectors();
	const uint32_t sector = lba % hdd_sectors();

	if (m_disk_valid)
	{
		uint32_t tracks[40];
		const uint32_t count = btt_tracks(tracks);
		for (uint32_t i = 0; i < count; i++)
			if (tracks[i] <= track)
				track++;
	}
	return track * hdd_sectors() + sector;
}

// Checks like the firmware's t_btt: a multiple of 3 bytes, at most 40 entries, sorted
// and inside the geometry, the end mark behind the last entry. An empty table is valid
// whatever follows (images of the AVR emulator have no end mark).
bool p8k_wdc_device::btt_valid() const
{
	const uint8_t *btt = &m_par[POS_PAR_WDC_BTT];
	const uint32_t bytes = btt[0] | (btt[1] << 8);
	if (bytes == 0)
		return true;
	if (bytes % 3 || bytes > 120)
		return false;

	int last = -1;
	for (uint32_t i = 0; i < bytes; i += 3)
	{
		const uint32_t cyl = (btt[2 + i] << 8) | btt[3 + i];
		const uint32_t head = btt[4 + i];
		if (cyl >= hdd_cylinders() || head >= hdd_heads())
			return false;
		const int track = int(cyl * hdd_heads() + head);
		if (track <= last)
			return false;
		last = track;
	}
	return btt[2 + bytes] == 0xff && btt[3 + bytes] == 0xff && btt[4 + bytes] == 0xff;
}

uint8_t p8k_wdc_device::validate_block(uint32_t block) const
{
	if (!m_disk_valid)
		return 0;

	// block is the P8000 block number; the bad tracks are not available
	uint32_t tracks[40];
	const uint32_t usable = m_blocks - btt_tracks(tracks) * hdd_sectors();
	return (block + uint32_t(hdd_heads()) * hdd_sectors() > usable) ? ERR_PAR_BLOCK_TO_HIGH : 0;
}

uint8_t p8k_wdc_device::validate_sector() const
{
	bool const bad = cmd_cyl() > hdd_cylinders() || m_cmd[4] > hdd_heads() || cmd_sector() > m_blocks;
	return (m_disk_valid && bad) ? ERR_PAR_BLOCK_TO_HIGH : 0;
}

// The firmware enters a bad track in sorted order; a track which is there already is
// not entered again.
uint8_t p8k_wdc_device::add_btt_entry(uint16_t cyl, uint8_t head)
{
	uint8_t *btt = &m_par[POS_PAR_WDC_BTT];
	uint32_t count = btt[0] | (btt[1] << 8);
	if (count > 39 * 3)
		return ERR_BTT_FULL;

	uint32_t pos = 0;
	for (; pos < count; pos += 3)
	{
		const uint32_t c = (btt[2 + pos] << 8) | btt[3 + pos];
		if (c > cyl || (c == cyl && btt[4 + pos] >= head))
		{
			if (c == cyl && btt[4 + pos] == head)
				return 0;
			break;
		}
	}

	// shift the rest of the table and the end mark
	std::copy_backward(&btt[2 + pos], &btt[2 + count + 3], &btt[2 + count + 6]);
	btt[2 + pos] = cyl >> 8;
	btt[3 + pos] = uint8_t(cyl);
	btt[4 + pos] = head;
	count += 3;
	btt[0] = uint8_t(count);
	btt[1] = count >> 8;
	return 0;
}

// Parameter table of an unformatted / absent disk (all unused bytes are 0x81)
static constexpr uint8_t wdc_par_unformatted[128] =
{
	'W', 'D', 'C', '_', '4', '.', '2', 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x64, 0x00, 0x02, 0x12, 0x64, 0x00, 0x01, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0xeb, 0x0d, 0x00, 0x00, 0x41, 0x00,
	0x01, 0x01, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0xeb, 0x0d, 0x00, 0x00, 0x24, 0x00, 0x00, 0x81, 0x81, 0x81, 0x81,
	0x00, 0x81, 0x00, 0x80, 0xfe, 0x00, 0x00, 0x00, 0x01, 0x81, 0x81, 0x73, 0x00, 0x12, 0x81, 0x01,
	0x00, 0x02, 0x00, 0x00, 0x81, 0x81, 0x81, 0x00, 0x41, 0xd7, 0x28, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81
};

static constexpr uint8_t wdc_par_no_disk[128] =
{
	'W', 'D', 'C', '_', '4', '.', '2', 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x64, 0x00, 0x02, 0x12, 0x64, 0x00, 0x01, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x40, 0x00,
	0x00, 0x00, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x00, 0x81, 0x00, 0x80, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x33, 0x00, 0x12, 0x81, 0x00,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x00, 0x40, 0xd7, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81,
	0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81
};

void p8k_wdc_device::set_disk_valid()
{
	m_blocks = uint32_t(hdd_sectors()) * hdd_heads() * hdd_cylinders();
	const uint32_t useful = m_blocks - uint32_t(hdd_sectors()) * hdd_heads();
	const uint16_t zw0 = useful / 65536;
	const uint16_t zw1 = (useful % 65536) - 1;
	m_disk_valid = true;
	m_par[42] = uint8_t(zw1);
	m_par[43] = zw1 >> 8;
	m_par[44] = uint8_t(zw0);
	m_par[45] = zw0 >> 8;
	m_par[46] = 0x01;
	m_par[47] = 0x09;
	m_par[48] = 0x00;
	m_par[69] = 0x83;
	m_par[70] = 0x59;
	m_par[71] = 0x01;
	m_par[73] = 0x6c;
	m_par[91] = 0x33;
	m_par[95] = 0x00;
}

void p8k_wdc_device::init_disk()
{
	std::fill(std::begin(m_par), std::end(m_par), 0x81);
	m_disk_valid = true;
	m_blocks = 0;

	// the parameter table lives in sector 0 of the drive
	uint8_t sector[BLOCKLEN];
	if (!read_sector(0, sector))
	{
		m_disk_valid = false;
		std::copy_n(wdc_par_no_disk, 128, m_par);
		return;
	}

	if (memcmp(sector, "WDC_4.2", 7) == 0)
	{
		std::copy_n(sector, BLOCKLEN, m_par);
		set_disk_valid();
		if (!btt_valid())
			clear_btt();
	}
	else
	{
		// disk found but not initialised: the host has to run sa.format
		m_disk_valid = false;
		std::copy_n(wdc_par_unformatted, 128, m_par);
	}
}

//-------------------------------------------------
//  command execution
//-------------------------------------------------

void p8k_wdc_device::execute()
{
	const uint8_t cmd = m_cmd[0];
	const uint32_t count = m_cmd[6] | (m_cmd[7] << 8);

	if (m_initialized)
	{
		// drive problems are reported with the first command only
		m_initialized = false;
		if (num_drives() == 0)
		{
			fail(ERR_NO_DRIVE_READY);
			return;
		}
		else if (!m_disk_valid)
		{
			fail(ERR_CYL0_NOT_READABLE);
			return;
		}
	}

	const bool block_cmd = cmd == CMD_RD_BLOCK || cmd == CMD_WR_BLOCK || cmd == CMD_RD_SECTOR || cmd == CMD_WR_SECTOR
			|| cmd == CMD_RD_SECTOR_BTT || cmd == CMD_WR_SECTOR_BTT;

	// without a valid disk only maintenance commands are allowed
	if (num_drives() > 0 && !m_disk_valid
			&& cmd != CMD_RD_WDC_RAM && cmd != CMD_FMTRD_TRACK && cmd != CMD_WR_WDC_RAM
			&& cmd != CMD_FMTBTT_TRACK && cmd != CMD_RD_PARTAB && cmd != CMD_RD_WDCERR
			&& cmd != CMD_DL_BTTAB && !(cmd == CMD_RD_BTTAB && m_btt_cleared)
			&& cmd != CMD_WR_BTTAB && cmd != CMD_WR_PARTAB && cmd != CMD_ST_PARBTT)
	{
		if (block_cmd)
			fail(ERR_NO_MARK_FOUND);
		else if (cmd == CMD_RD_BTTAB)
			fail(ERR_BTT_INVALID);
		else if (cmd == CMD_VER_TRACK)
			fail(ERR_DUR_TIM_CONST_CLC);
		else
			fail(ERR_STANDARD);
		return;
	}

	// commands addressing a drive that does not exist
	if (m_cmd[1] >= num_drives()
			&& (block_cmd || cmd == CMD_FMTRD_TRACK || cmd == CMD_FMTBTT_TRACK || cmd == CMD_VER_TRACK
				|| (cmd == CMD_RD_BTTAB && !m_btt_cleared)))
	{
		fail(cmd == CMD_RD_BTTAB ? ERR_BTT_INVALID : ERR_DRIVE_NOT_READY);
		return;
	}

	if (count > BUFSIZE)
	{
		fail(ERR_STANDARD);
		return;
	}

	// commands that name a cylinder, head and sector; there is no cylinder 0 formatting for CMD_FMTBTT_TRACK
	if (cmd == CMD_FMTBTT_TRACK && cmd_cyl() == 0)
	{
		done();
		return;
	}
	if (cmd == CMD_FMTRD_TRACK || cmd == CMD_FMTBTT_TRACK || cmd == CMD_VER_TRACK || (block_cmd && cmd != CMD_RD_BLOCK && cmd != CMD_WR_BLOCK))
	{
		if (uint8_t const err = validate_sector())
		{
			fail(err);
			return;
		}
	}

	bool ok = true;
	switch (cmd)
	{
	case CMD_WR_BLOCK:
	case CMD_WR_SECTOR:
	case CMD_WR_SECTOR_BTT:
	case CMD_WR_WDC_RAM:
	case CMD_WR_PARTAB:
	case CMD_WR_BTTAB:
		start_rx(count);    // continues in rx_done()
		break;

	case CMD_RD_BLOCK:
		if (uint8_t const err = validate_block(cmd_block()))
			fail(err);
		else if (!read_blocks(p8kblock2block(cmd_block()), count, true))
			fail(ERR_STANDARD);
		else
			start_tx(count);
		break;

	case CMD_RD_SECTOR:
	case CMD_RD_SECTOR_BTT:
		if (!read_blocks(cmd_sector(), count, cmd == CMD_RD_SECTOR_BTT))
			fail(ERR_STANDARD);
		else
			start_tx(count);
		break;

	case CMD_RD_WDC_RAM:
		{
			const uint32_t addr = ((m_cmd[2] << 8) | m_cmd[1]) - 0x2000;
			for (uint32_t i = 0; i < count; i++)
				m_buf[i] = m_ram[(addr + i) % RAMSIZE];
			start_tx(count);
		}
		break;

	case CMD_RD_PARTAB:
		std::copy_n(m_par, std::min(count, BLOCKLEN), m_buf.get());
		start_tx(count);
		break;

	case CMD_RD_BTTAB:
		for (uint32_t i = 0; i < count; i++)
			m_buf[i] = m_par[(POS_PAR_WDC_BTT + i) % BLOCKLEN];
		start_tx(count);
		break;

	case CMD_RD_WDCERR:
		std::fill_n(m_buf.get(), count, 0x00);
		start_tx(count);
		break;

	case CMD_DL_BTTAB:
		clear_btt();
		m_btt_cleared = true;
		done();
		break;

	case CMD_FMTRD_TRACK:
	case CMD_FMTBTT_TRACK:
		{
			uint8_t const zero[BLOCKLEN] = { };
			for (uint32_t i = 0; i < hdd_sectors() && ok; i++)
				ok = write_sector(cmd_sector() + i, zero);
		}
		if (ok)
			done();
		else if (cmd == CMD_FMTRD_TRACK)
			fail(ERR_STANDARD);
		else if (uint8_t const err = add_btt_entry(cmd_cyl(), m_cmd[4]))
			fail(err);
		else
		{
			std::copy_n(&m_cmd[2], 3, m_buf.get());
			start_tx(3);
		}
		break;

	case CMD_VER_TRACK:
		for (uint32_t i = 0; i < hdd_sectors() && ok; i++)
			ok = read_sector(cmd_sector() + i, m_buf.get());
		if (ok)
			done();
		else
			fail(ERR_STANDARD);
		break;

	case CMD_ST_PARBTT:
		set_disk_valid();
		if (!btt_valid())
			clear_btt();   // a bad table is replaced by an empty one, as the firmware does
		if (write_sector(0, m_par))
			done();
		else
			fail(ERR_STANDARD);
		break;

	default:
		logerror("unknown WDC command %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
				m_cmd[0], m_cmd[1], m_cmd[2], m_cmd[3], m_cmd[4], m_cmd[5], m_cmd[6], m_cmd[7], m_cmd[8]);
		fail(ERR_STANDARD);
		break;
	}
}

// all data of a host-to-controller transfer has arrived
void p8k_wdc_device::rx_done()
{
	const uint32_t count = m_len;
	bool ok = true;

	switch (m_cmd[0])
	{
	case CMD_WR_BLOCK:
		if (uint8_t const err = validate_block(cmd_block()))
		{
			fail(err);
			return;
		}
		ok = write_blocks(p8kblock2block(cmd_block()), count, true);
		break;

	case CMD_WR_SECTOR:
	case CMD_WR_SECTOR_BTT:
		ok = write_blocks(cmd_sector(), count, m_cmd[0] == CMD_WR_SECTOR_BTT);
		break;

	case CMD_WR_WDC_RAM:
		{
			const uint32_t addr = ((m_cmd[2] << 8) | m_cmd[1]) - 0x2000;
			for (uint32_t i = 0; i < count; i++)
				m_ram[(addr + i) % RAMSIZE] = m_buf[i];
		}
		break;

	case CMD_WR_PARTAB:
		std::copy_n(m_buf.get(), std::min(count, BLOCKLEN - POS_PAR_WDC_PAR), &m_par[POS_PAR_WDC_PAR]);
		break;

	case CMD_WR_BTTAB:
		std::copy_n(m_buf.get(), std::min(count, BLOCKLEN - POS_PAR_WDC_BTT), &m_par[POS_PAR_WDC_BTT]);
		break;
	}

	if (ok)
		enter_cmd();
	else
		fail(ERR_STANDARD);
}
