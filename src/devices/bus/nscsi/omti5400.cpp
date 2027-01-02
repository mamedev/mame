// license:BSD-3-Clause
// copyright-holders:Dave L. Rand
/*
 * OMTI 5400 SASI controller: two rigid disks, flexible disks and a QIC-02 streaming tape.
 *
 * The controller is served at SASI command level from the disk and tape images.  Commands, status
 * and sense codes follow the OMTI 5000 Series Reference Manual (Scientific Micro Systems, August
 * 1985), and firmware 5400VD.6011786 where the manual is silent.  The Winchester format is the
 * 9 x 1024 byte jumper setting (W3 and W4 shorted).
 *
 * Units, as the Siemens PC-MX2 boot ROM and SINIX use them: LUN 0 and 1 rigid disk, LUN 2 flexible
 * disk (on the board's NEC 765), LUN 3 QIC-02 streaming tape with 512-byte blocks.
 *
 * The data of a command is staged whole: what the host sends is taken before the command runs, and
 * what the command produces is sent when it ends.  A flexible disk command ends when the 765 does.
 *
 * TODO:
 *  - tape motion takes no time: rewind in progress is never reported
 *  - bad and alternate tracks (07, 0E) and Write ECC (E1) have no counterpart in a disk image
 *  - diskette change (sense 09), retries and link commands are not implemented
 */

#include "emu.h"
#include "omti5400.h"

#include "formats/imd_dsk.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#define VERBOSE (0)
#include "logmacro.h"

DEFINE_DEVICE_TYPE(NSCSI_OMTI5400, nscsi_omti5400_device, "scsi_omti5400", "OMTI 5400 Disk and Tape Controller")

nscsi_omti5400_device::nscsi_omti5400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: nscsi_full_device(mconfig, NSCSI_OMTI5400, tag, owner, clock)
	, m_hd(*this, "hd%u", 0U)
	, m_fdc(*this, "fdc")
	, m_floppy(*this, "fdc:2")
	, m_tape(*this, "tape")
	, m_fdc_timer(nullptr)
	, m_cdb{}
	, m_lun(0)
	, m_type{}
	, m_sense{}
	, m_addr(0)
	, m_buffer{}
	, m_out_len(0)
	, m_in_len(0)
	, m_rst(false)
	, m_copy_src(0)
	, m_copy_dst(0)
	, m_copy_left(0)
	, m_copy_chunk(0)
	, m_copy_write(false)
	, m_fd_format(0)
	, m_fd_spt(0)
	, m_fd_type(0)
	, m_fd_cylinders(0)
	, m_fd_phase(0)
	, m_fd_op(0)
	, m_fd_calibrated(false)
	, m_fd_retried(false)
	, m_fd_local(false)
	, m_fd_lba(0)
	, m_fd_count(0)
	, m_fd_chunk(0)
	, m_fd_bytes(0)
	, m_fd_buf(0)
	, m_fd_first(0)
	, m_fd_sector(0)
	, m_tape_flags(0)
	, m_tape_st{}
	, m_tape_latched(false)
	, m_tape_bot(false)
	, m_tape_pos(0)
	, m_tape_sequence(0)
{
}

void omti5400_floppies(device_slot_interface &device)
{
	device.option_add("525qd", FLOPPY_525_QD);
}

void nscsi_omti5400_device::floppy_formats(format_registration &fr)
{
	fr.add_mfm_containers();
	fr.add(FLOPPY_IMD_FORMAT);
}

void nscsi_omti5400_device::device_add_mconfig(machine_config &config)
{
	HARDDISK(config, m_hd[0], 0);
	HARDDISK(config, m_hd[1], 0);

	UPD765A(config, m_fdc, 8'000'000, false, true);
	m_fdc->intrq_wr_callback().set(FUNC(nscsi_omti5400_device::fdc_line_w));
	m_fdc->drq_wr_callback().set(FUNC(nscsi_omti5400_device::fdc_line_w));
	FLOPPY_CONNECTOR(config, m_floppy, omti5400_floppies, "525qd", nscsi_omti5400_device::floppy_formats);

	SIMH_TAPE_IMAGE(config, m_tape).set_interface("tape");
}

void nscsi_omti5400_device::device_start()
{
	nscsi_full_device::device_start();

	m_fdc_timer = timer_alloc(FUNC(nscsi_omti5400_device::fdc_service), this);
	m_io = std::make_unique<u8 []>(IO_SIZE);

	save_item(NAME(m_cdb));
	save_item(NAME(m_lun));
	save_item(NAME(m_type));
	save_item(NAME(m_sense));
	save_item(NAME(m_addr));
	save_item(NAME(m_buffer));
	save_pointer(NAME(m_io), IO_SIZE);
	save_item(NAME(m_out_len));
	save_item(NAME(m_in_len));
	save_item(NAME(m_rst));
	save_item(NAME(m_copy_src));
	save_item(NAME(m_copy_dst));
	save_item(NAME(m_copy_left));
	save_item(NAME(m_copy_chunk));
	save_item(NAME(m_copy_write));
	save_item(NAME(m_fd_format));
	save_item(NAME(m_fd_spt));
	save_item(NAME(m_fd_type));
	save_item(NAME(m_fd_cylinders));
	save_item(NAME(m_fd_phase));
	save_item(NAME(m_fd_op));
	save_item(NAME(m_fd_calibrated));
	save_item(NAME(m_fd_retried));
	save_item(NAME(m_fd_local));
	save_item(NAME(m_fd_lba));
	save_item(NAME(m_fd_count));
	save_item(NAME(m_fd_chunk));
	save_item(NAME(m_fd_bytes));
	save_item(NAME(m_fd_buf));
	save_item(NAME(m_fd_first));
	save_item(NAME(m_fd_sector));
	save_item(NAME(m_tape_flags));
	save_item(NAME(m_tape_st));
	save_item(NAME(m_tape_latched));
	save_item(NAME(m_tape_bot));
	save_item(NAME(m_tape_pos));
	save_item(NAME(m_tape_sequence));
}

void nscsi_omti5400_device::device_reset()
{
	nscsi_full_device::device_reset();

	m_out_len = m_in_len = 0;
	m_rst = false;
}

// the 765 and the drive take their own reset first: the SPECIFY and the motor line must come after it
void nscsi_omti5400_device::device_reset_after_children()
{
	controller_reset(true);
}

// a reset on the bus ends the command in progress and returns the controller to its defaults
void nscsi_omti5400_device::scsi_ctrl_changed()
{
	bool const rst = m_scsi_bus->ctrl_r() & S_RST;
	if (rst && !m_rst)
		controller_reset(false);
	m_rst = rst;

	nscsi_full_device::scsi_ctrl_changed();
}

// six bytes, ten in group 1, twelve for RESTORE CONTINUE
bool nscsi_omti5400_device::scsi_command_done(uint8_t command, uint8_t length)
{
	return length == ((command == 0x26) ? 12 : (command >> 5) == 1 ? 10 : 6);
}

void nscsi_omti5400_device::scsi_command()
{
	std::fill(std::begin(m_cdb), std::end(m_cdb), 0);
	std::copy_n(m_scsi_cmdbuf, std::min<unsigned>(m_scsi_cmdsize, sizeof(m_cdb)), m_cdb);

	m_lun = BIT(m_cdb[1], 5, 2);
	if (m_cdb[0] != 0x03)
	{
		// REQUEST SENSE reports the outcome of the command before it
		m_sense[m_lun] = SENSE_NONE;
		m_addr = cdb24(1) & 0x1fffff;
		if (m_lun == TAPE_LUN)
			m_tape_latched = false;
	}
	tape_check_change();

	LOG("cdb %02x %02x %02x %02x %02x %02x\n", m_cdb[0], m_cdb[1], m_cdb[2], m_cdb[3], m_cdb[4], m_cdb[5]);

	m_in_len = 0;
	m_out_len = out_length();
	if (m_out_len > IO_SIZE)
	{
		logerror("command %02x: %u bytes of data are more than the data buffer holds\n", m_cdb[0], m_out_len);
		finish(SENSE_PARAMETER);
	}
	else if (m_out_len)
		scsi_data_out(BUF_IO, m_out_len);
	else
		run();
}

// bytes the host sends before the command can run
u32 nscsi_omti5400_device::out_length() const
{
	u8 const type = m_type[m_lun];
	u32 const count = m_cdb[4] ? m_cdb[4] : 256;

	switch (m_cdb[0])
	{
	case 0x0a: // WRITE
		return (type == TYPE_TAPE) ? u32(std::min<u64>(u64(cdb24(2)) * TAPE_BLOCK, IO_SIZE + 1)) : count * block_size(m_lun);
	case 0x24: // BACKUP WITH HEADER
		return (type == TYPE_HARD) ? TAPE_BLOCK : 0;
	case 0x48: // WRITE HEADER
		return (type == TYPE_TAPE) ? TAPE_BLOCK : 0;
	case 0x4a: // WRITE BLOCKS
		return (type == TYPE_TAPE) ? count * TAPE_BLOCK : 0;
	case 0xc2: // ASSIGN DISK PARAMETERS
		return (type != TYPE_TAPE) ? 10 : 0;
	case 0xef: // WRITE DATA BUFFER
		return block_size(m_lun);
	default:
		return 0;
	}
}

void nscsi_omti5400_device::run()
{
	u8 const sense = execute();
	if (sense != SENSE_PENDING)
		finish(sense);
}

uint8_t nscsi_omti5400_device::scsi_get_data(int id, int pos)
{
	if (id != BUF_IO)
		return nscsi_full_device::scsi_get_data(id, pos);
	return m_io[pos];
}

void nscsi_omti5400_device::scsi_put_data(int id, int pos, uint8_t data)
{
	if (id != BUF_IO)
	{
		nscsi_full_device::scsi_put_data(id, pos, data);
		return;
	}
	m_io[pos] = data;
	if (u32(pos) == m_out_len - 1)
		run();
}

// power-on defaults of the controller
void nscsi_omti5400_device::controller_reset(bool power_on)
{
	static constexpr char VERSION[] = "5400VD.6011786";

	m_type[0] = m_type[1] = TYPE_HARD;
	m_type[FLOPPY_LUN] = TYPE_FLOPPY;
	m_type[TAPE_LUN] = TYPE_TAPE;
	std::fill(std::begin(m_sense), std::end(m_sense), 0);
	m_addr = 0;
	std::copy_n(VERSION, sizeof(VERSION) - 1, m_buffer);

	m_fd_format = 0x06;
	m_fd_spt = 16;
	m_fd_type = 0;
	m_fd_cylinders = 80;
	m_fd_phase = FD_IDLE;
	m_fd_calibrated = false;
	m_fdc->soft_reset();
	fdc_send({ FDC_SPECIFY, 0xdf, 0x02 });
	if (m_floppy->get_device())
		m_floppy->get_device()->mon_w(0);

	// SINIX resets the controller at every open of a tape node, the no-rewind nodes too: the
	// cartridge keeps its place and the drive its mode, or a second archive would overwrite the first
	m_tape_latched = false;
	if (power_on)
	{
		m_tape_sequence = m_tape->sequence_counter();
		tape_rewind();
	}
}

void nscsi_omti5400_device::put(bool local, u32 addr, u8 data)
{
	if (local)
		m_buffer[addr % BUFFER] = data;
	else if (addr < IO_SIZE)
	{
		m_io[addr] = data;
		m_in_len = std::max(m_in_len, addr + 1);
	}
}

void nscsi_omti5400_device::finish(u8 sense)
{
	if (sense)
		LOG("command %02x lun %u sense %02x addr %06x\n", m_cdb[0], m_lun, sense, m_addr);
	if (m_cdb[0] != 0x03)
		m_sense[m_lun] = sense;

	// whatever the command produced goes to the host, then the completion status byte:
	// bit 1 = check condition, bits 5-6 = LUN (the 5400 firmware sets the LUN on success too)
	if (m_in_len)
		scsi_data_in(BUF_IO, m_in_len);
	scsi_status_complete((m_lun << 5) | (sense ? 0x02 : 0x00));
}

bool nscsi_omti5400_device::floppy_ready(unsigned lun)
{
	floppy_image_device *const drive = m_floppy->get_device();
	return lun == FLOPPY_LUN && drive && drive->exists();
}

u32 nscsi_omti5400_device::block_size(unsigned lun) const
{
	switch (m_type[lun])
	{
	case TYPE_FLOPPY: return 128 << BIT(m_fd_format, 2, 2);
	case TYPE_TAPE:   return TAPE_BLOCK;
	default:          return BLOCK;
	}
}

u8 nscsi_omti5400_device::execute()
{
	u8 const op = m_cdb[0];
	u8 const type = m_type[m_lun];
	u32 const lba = m_addr;
	u32 const count = m_cdb[4] ? m_cdb[4] : 256;

	switch (op)
	{
	case 0x00: // TEST UNIT READY
		if (type == TYPE_TAPE)
			return m_tape->get_file() ? SENSE_NONE : SENSE_NOT_READY;
		return (type == TYPE_FLOPPY ? floppy_ready(m_lun) : hard_ready(m_lun)) ? SENSE_NONE : SENSE_NOT_READY;

	case 0x01: // RECALIBRATE, or REWIND
		if (type == TYPE_TAPE)
			return tape_command();
		if (type == TYPE_FLOPPY)
			return floppy_start(m_lun, FDC_RECALIBRATE, 0, 0, 0);
		return hard_ready(m_lun) ? SENSE_NONE : SENSE_NOT_READY;

	case 0x03: // REQUEST SENSE: four bytes, up to twelve for tape; reading the code clears it
		put(false, 0, m_sense[m_lun]);
		put(false, 1, (m_lun << 5) | BIT(m_addr, 16, 5));
		put(false, 2, BIT(m_addr, 8, 8));
		put(false, 3, BIT(m_addr, 0, 8));
		m_sense[m_lun] = SENSE_NONE;
		if (type == TYPE_TAPE)
		{
			tape_refresh_status();
			for (unsigned i = 4; i < std::min<unsigned>(m_cdb[4], 12); i++)
				put(false, i, m_tape_st[i - 4]);
			LOG("tape sense %02x %02x %02x %02x %02x %02x %02x %02x blocks %u\n", m_tape_st[0], m_tape_st[1], m_tape_st[2], m_tape_st[3],
					m_tape_st[4], m_tape_st[5], m_tape_st[6], m_tape_st[7], m_addr);
			m_tape_latched = false;
		}
		return SENSE_NONE;

	case 0x04: // FORMAT UNIT
	case 0x06: // FORMAT TRACK
		if (type == TYPE_TAPE)
			return SENSE_WRONG_DRIVE;
		if (type == TYPE_FLOPPY)
		{
			u32 const heads = 1 + BIT(m_fd_format, 0);
			if (op == 0x06)
				return floppy_start(m_lun, FDC_FORMAT, lba - lba % m_fd_spt, 1, 0);
			m_fd_calibrated = false;
			return floppy_start(m_lun, FDC_FORMAT, 0, m_fd_cylinders * heads, 0);
		}
		if (!hard_ready(m_lun))
			return SENSE_NOT_READY;
		return op == 0x06 ? hard_format(m_lun, lba / BLOCKS_PER_TRACK, 1) : hard_format(m_lun, 0, ~u32(0));

	case 0x08: // READ
	case 0x0a: // WRITE
		if (type == TYPE_TAPE)
			return tape_command();
		if (type == TYPE_FLOPPY)
			return floppy_start(m_lun, (op == 0x0a) ? FDC_WRITE : FDC_READ, lba, count, 0);
		return block_rw(m_lun, lba, count, 0, op == 0x0a);

	case 0x0b: // SEEK
		if (type == TYPE_TAPE)
			return SENSE_WRONG_DRIVE;
		if (type == TYPE_FLOPPY)
			return floppy_start(m_lun, FDC_SEEK, lba, 0, 0);
		return hard_ready(m_lun) ? SENSE_NONE : SENSE_NOT_READY;

	case 0x05: // CHECK TRACK FORMAT
		if (type != TYPE_HARD)
			return SENSE_WRONG_DRIVE;
		return hard_ready(m_lun) ? SENSE_NONE : SENSE_NOT_READY;

	case 0x1b: // CHANGE CARTRIDGE: no removable rigid disk
		return SENSE_WRONG_DRIVE;

	case 0x20: // COPY
	{
		unsigned const dst = BIT(m_cdb[5], 5, 2);
		if (type == TYPE_TAPE || m_type[dst] == TYPE_TAPE)
			return SENSE_WRONG_DRIVE;
		if (block_size(m_lun) != block_size(dst))
			return SENSE_PARAMETER;
		m_copy_src = lba;
		m_copy_dst = cdb24(5) & 0x1fffff;
		m_copy_left = count;
		m_copy_write = false;
		return copy_run();
	}

	case 0x22: // BACKUP
	case 0x23: // RESTORE
	case 0x24: // BACKUP WITH HEADER
	case 0x26: // RESTORE CONTINUE
		return type == TYPE_HARD ? tape_command() : u8(SENSE_WRONG_DRIVE);

	case 0x02: case 0x44: // RETENSION
	case 0x10: case 0x4c: // WRITE FILE MARK
	case 0x11: case 0x4d: // SPACE FORWARD
	case 0x13: case 0x45: // VERIFY
	case 0x19: case 0x4e: // ERASE
	case 0x46: // READ SENSE
	case 0x48: // WRITE HEADER
	case 0x49: // READ HEADER
	case 0x4a: // WRITE BLOCKS
	case 0x4b: // READ BLOCKS
	case 0x4f: // REWIND
		return type == TYPE_TAPE ? tape_command() : u8(SENSE_WRONG_DRIVE);

	case 0xc0: // DEFINE FLEXIBLE DISK FORMAT
		if (type == TYPE_HARD)
			return SENSE_WRONG_DRIVE;
		if (type == TYPE_FLOPPY)
		{
			static constexpr u8 SECTORS[2][4] = { { 16, 16, 8, 4 }, { 26, 26, 15, 8 } };
			m_fd_format = m_cdb[5];
			m_fd_spt = m_cdb[4] ? m_cdb[4] : SECTORS[BIT(m_fd_type, 7)][BIT(m_fd_format, 2, 2)];
		}
		return SENSE_NONE;

	case 0xc2: // ASSIGN DISK PARAMETERS
		if (type == TYPE_TAPE)
			return SENSE_WRONG_DRIVE;
		assign_parameters(m_lun);
		return SENSE_NONE;

	case 0xe0: // RAM DIAGNOSTIC
		return SENSE_NONE;

	case 0xe2: // READ IDENTIFIER
		if (type == TYPE_TAPE)
			return SENSE_WRONG_DRIVE;
		if (type == TYPE_FLOPPY)
			return floppy_start(m_lun, FDC_READ_ID, lba, 0, 0);
		if (!hard_ready(m_lun))
			return SENSE_NOT_READY;
		else
		{
			u32 const track = lba / BLOCKS_PER_TRACK;
			u32 const heads = m_hd[m_lun]->get_info().heads;
			put(false, 0, (track / heads) >> 8);
			put(false, 1, (track / heads) & 0xff);
			put(false, 2, track % heads);
			put(false, 3, lba % BLOCKS_PER_TRACK);
		}
		return SENSE_NONE;

	case 0xec: // READ DATA BUFFER
		for (u32 i = 0; i < block_size(m_lun); i++)
			put(false, i, m_buffer[i]);
		return SENSE_NONE;

	case 0xef: // WRITE DATA BUFFER
		for (u32 i = 0; i < block_size(m_lun); i++)
			m_buffer[i] = get(false, i);
		return SENSE_NONE;

	case 0x07: // FORMAT BAD TRACK
	case 0x0e: // ASSIGN ALTERNATE TRACK
	case 0xe1: // WRITE ECC
		if (type != TYPE_HARD)
			return SENSE_WRONG_DRIVE;
		[[fallthrough]];
	default:
		logerror("unimplemented command %02x lun %u\n", op, m_lun);
		return SENSE_INVALID;
	}
}

// ten bytes out.  The rigid disk images carry their own geometry
void nscsi_omti5400_device::assign_parameters(unsigned lun)
{
	bool const floppy = BIT(get(false, 7), 7);
	m_type[lun] = floppy ? TYPE_FLOPPY : TYPE_HARD;
	if (floppy && lun == FLOPPY_LUN)
	{
		m_fd_cylinders = get(false, 2) + 1;
		m_fd_type = get(false, 8);
	}
}

//-------------------------------------------------
//  rigid disk
//-------------------------------------------------

// the medium as a flat array of 1024-byte blocks, whatever sector size the image file declares
u8 nscsi_omti5400_device::block_rw(unsigned lun, u32 lba, u32 count, u32 buf, bool write, bool local)
{
	if (!hard_ready(lun))
		return SENSE_NOT_READY;
	auto const &info = m_hd[lun]->get_info();
	u32 const sb = info.sectorbytes ? info.sectorbytes : 512;
	u64 const size = u64(info.cylinders) * info.heads * info.sectors * sb;
	if ((u64(lba) + count) * BLOCK > size || BLOCK % sb)
		return SENSE_OVERFLOW;

	std::vector<u8> sec(sb);
	u32 s = u32(u64(lba) * BLOCK / sb);
	for (u32 done = 0; done < count * BLOCK; done += sb, s++)
	{
		if (write)
		{
			for (u32 k = 0; k < sb; k++)
				sec[k] = get(local, buf + done + k);
			m_hd[lun]->write(s, sec.data());
		}
		else
		{
			if (!m_hd[lun]->read(s, sec.data()))
				std::fill(sec.begin(), sec.end(), 0);
			for (u32 k = 0; k < sb; k++)
				put(local, buf + done + k, sec[k]);
		}
	}
	return SENSE_NONE;
}

// every data field is filled with E5
u8 nscsi_omti5400_device::hard_format(unsigned lun, u32 track, u32 tracks)
{
	auto const &info = m_hd[lun]->get_info();
	std::vector<u8> const fill(info.sectorbytes, 0xe5);
	u64 const total = u64(info.cylinders) * info.heads * info.sectors;
	u64 const per_track = BLOCKS_PER_TRACK * BLOCK / info.sectorbytes;
	u64 const first = track * per_track;
	if (first >= total)
		return SENSE_PARAMETER;
	u64 const last = std::min(total, first + tracks * per_track);
	for (u64 s = first; s < last; s++)
		m_hd[lun]->write(s, fill.data());
	return SENSE_NONE;
}

//-------------------------------------------------
//  COPY: through the buffer, a chunk at a time; a
//  flexible disk side resumes in floppy_done
//-------------------------------------------------

u8 nscsi_omti5400_device::copy_run()
{
	while (m_copy_left)
	{
		unsigned const lun = BIT(m_cdb[m_copy_write ? 5 : 1], 5, 2);
		u32 const lba = m_copy_write ? m_copy_dst : m_copy_src;
		if (!m_copy_write)
			m_copy_chunk = std::min(m_copy_left, BUFFER / block_size(lun));

		m_lun = lun;
		m_addr = lba;
		u8 const sense = (m_type[lun] == TYPE_FLOPPY)
				? floppy_start(lun, m_copy_write ? FDC_WRITE : FDC_READ, lba, m_copy_chunk, 0, true)
				: block_rw(lun, lba, m_copy_chunk, 0, m_copy_write, true);
		if (sense)
			return sense;
		copy_step();
	}
	return SENSE_NONE;
}

void nscsi_omti5400_device::copy_step()
{
	if (m_copy_write)
	{
		m_copy_src += m_copy_chunk;
		m_copy_dst += m_copy_chunk;
		m_copy_left -= m_copy_chunk;
	}
	m_copy_write = !m_copy_write;
}

//-------------------------------------------------
//  flexible disk, on the 765
//-------------------------------------------------

u8 nscsi_omti5400_device::floppy_start(unsigned lun, u8 op, u32 lba, u32 count, u32 buf, bool local)
{
	if (!floppy_ready(lun))
		return SENSE_NOT_READY;
	if (lba / (m_fd_spt * (1 + BIT(m_fd_format, 0))) >= m_fd_cylinders)
		return SENSE_PARAMETER;

	m_fd_op = op;
	m_fd_lba = lba;
	m_fd_count = count;
	m_fd_buf = buf;
	m_fd_local = local;
	m_fd_retried = false;
	m_fdc->set_rate(BIT(m_fd_type, 7) ? 500'000 : 250'000);

	if (op == FDC_READ_ID)          // reads whatever is under the head, no seek
		floppy_issue();
	else if (op == FDC_RECALIBRATE || !m_fd_calibrated)
	{
		m_fd_phase = FD_RECALIBRATE;
		fdc_send({ FDC_RECALIBRATE, FLOPPY_LUN });
	}
	else
		floppy_seek();
	return SENSE_PENDING;
}

void nscsi_omti5400_device::floppy_seek()
{
	// ASSIGN DISK PARAMETERS byte 9 bits 4-5: one, two or four step pulses to a cylinder
	u8 const steps = 1 + BIT(m_fd_type, 4, 2);
	u8 const cylinder = m_fd_lba / (m_fd_spt * (1 + BIT(m_fd_format, 0)));
	m_fd_phase = FD_SEEK;
	fdc_send({ FDC_SEEK, FLOPPY_LUN, u8(cylinder * steps) });
}

// the head is in place: one track's worth of the command
void nscsi_omti5400_device::floppy_issue()
{
	static constexpr u8 GAP[2][4][2] =      // read/write, format; from the firmware
	{
		{ { 0x10, 0x19 }, { 0x20, 0x32 }, { 0x20, 0x32 }, { 0x80, 0xf0 } },
		{ { 0x07, 0x1b }, { 0x0e, 0x36 }, { 0x10, 0x36 }, { 0x35, 0x74 } }
	};

	u32 const heads = 1 + BIT(m_fd_format, 0);
	u8 const cylinder = m_fd_lba / (m_fd_spt * heads);
	u8 const head = (m_fd_lba / m_fd_spt) % heads;
	u8 const sector = m_fd_lba % m_fd_spt;
	u8 const unit = (head << 2) | FLOPPY_LUN;

	// double density throughout, on every track but cylinder 0 side 0, or nowhere
	bool const mfm = BIT(m_fd_format, 7) || (BIT(m_fd_format, 1) && (cylinder || head));
	u8 const size = mfm ? BIT(m_fd_format, 2, 2) : 0;
	u8 const density = mfm ? FDC_MFM : 0;
	u8 const *const gap = GAP[BIT(m_fd_type, 7)][size];

	m_fd_phase = FD_TRANSFER;
	switch (m_fd_op)
	{
	case FDC_READ:
	case FDC_WRITE:
		m_fd_chunk = std::min<u32>(m_fd_count, m_fd_spt - sector);
		m_fd_bytes = m_fd_chunk * (128 << size);
		fdc_send({ u8(m_fd_op | density), unit, cylinder, head, u8(sector + 1), size,
				u8(sector + m_fd_chunk), gap[0], u8(size ? 0xff : 0x80) });
		break;
	case FDC_FORMAT:
		m_fd_chunk = m_fd_spt;
		m_fd_bytes = m_fd_spt * 4;
		m_fd_first = m_fd_sector = 1;
		fdc_send({ u8(FDC_FORMAT | density), unit, size, m_fd_spt, gap[1], 0xe5 });
		break;
	case FDC_READ_ID:
		m_fd_bytes = 0;
		fdc_send({ u8(FDC_READ_ID | density), unit });
		break;
	}
}

// one data request
void nscsi_omti5400_device::floppy_byte()
{
	if (m_fd_op == FDC_READ)
		put(m_fd_local, m_fd_buf++, m_fdc->dma_r());
	else if (m_fd_op == FDC_WRITE)
		m_fdc->dma_w(get(m_fd_local, m_fd_buf++));
	else
	{
		u32 const heads = 1 + BIT(m_fd_format, 0);
		bool const mfm = BIT(m_fd_format, 7) || (BIT(m_fd_format, 1) && m_fd_lba >= m_fd_spt);
		switch (m_fd_bytes % 4)
		{
		case 0: m_fdc->dma_w(m_fd_lba / (m_fd_spt * heads)); break;
		case 3: m_fdc->dma_w((m_fd_lba / m_fd_spt) % heads); break;
		case 2: m_fdc->dma_w(m_fd_sector); break;
		case 1:
			m_fdc->dma_w(mfm ? BIT(m_fd_format, 2, 2) : 0);
			m_fd_sector += m_cdb[4] ? m_cdb[4] : 1;
			if (m_fd_sector > m_fd_spt)
				m_fd_sector = ++m_fd_first;
			break;
		}
	}

	if (!--m_fd_bytes && m_fd_op != FDC_FORMAT)
	{
		m_fdc->tc_w(true);
		m_fdc->tc_w(false);
	}
}

// the 765 reports one status per drive, among them ready changes; return the one that ended a seek
u8 nscsi_omti5400_device::fdc_sense_interrupt()
{
	u8 seek = 0;
	for (;;)
	{
		m_fdc->fifo_w(FDC_SENSE_INT);
		u8 const st0 = m_fdc->fifo_r();
		if (st0 == 0x80)
			return seek;
		m_fdc->fifo_r();
		if (BIT(st0, 5))
			seek = st0;
	}
}

TIMER_CALLBACK_MEMBER(nscsi_omti5400_device::fdc_service)
{
	while (m_fd_phase == FD_TRANSFER && m_fd_bytes && m_fdc->get_drq())
		floppy_byte();
	if (!m_fdc->get_irq())
		return;

	if (m_fd_phase == FD_TRANSFER)
	{
		floppy_result();
		return;
	}

	u8 const st0 = fdc_sense_interrupt();
	if (m_fd_phase == FD_IDLE || !st0)
		return;
	if (st0 & 0xd8)
	{
		// one recalibrate steps 77 times, the drive has more cylinders than that
		if (m_fd_phase == FD_RECALIBRATE && !m_fd_retried)
		{
			m_fd_retried = true;
			fdc_send({ FDC_RECALIBRATE, FLOPPY_LUN });
		}
		else
			floppy_done(BIT(st0, 3) ? SENSE_NOT_READY : SENSE_NO_TRACK_0);
	}
	else if (m_fd_phase == FD_RECALIBRATE)
	{
		m_fd_calibrated = true;
		if (m_fd_op == FDC_RECALIBRATE)
			floppy_done(SENSE_NONE);
		else
			floppy_seek();
	}
	else if (m_fd_op == FDC_SEEK)
		floppy_done(SENSE_NONE);
	else
		floppy_issue();
}

// 765 status registers to sense code, in the firmware's order
u8 nscsi_omti5400_device::fdc_error(u8 const *result) const
{
	static constexpr struct { u8 reg, mask, sense; } CODES[] =
	{
		{ 2, 0x40, 0x94 }, { 2, 0x20, 0x91 }, { 2, 0x10, 0x95 }, { 2, 0x02, 0x99 }, { 2, 0x01, 0x93 },
		{ 0, 0x08, SENSE_NOT_READY }, { 0, 0x10, SENSE_NO_TRACK_0 },
		{ 1, 0x80, SENSE_OVERFLOW }, { 1, 0x20, 0x90 }, { 1, 0x10, 0x96 }, { 1, 0x04, 0x94 },
		{ 1, 0x02, SENSE_PROTECTED }, { 1, 0x01, 0x92 }
	};
	if (!(result[0] & 0xc0))
		return SENSE_NONE;
	for (auto const &code : CODES)
		if (result[code.reg] & code.mask)
			return code.sense;
	return SENSE_FDC;
}

void nscsi_omti5400_device::floppy_result()
{
	u8 result[7];
	for (u8 &r : result)
		r = m_fdc->fifo_r();

	u8 const sense = fdc_error(result);
	if (sense)
	{
		LOG("765 op %02x lba %u result %02x %02x %02x %02x %02x %02x %02x left %u\n", m_fd_op, m_fd_lba, result[0], result[1], result[2], result[3], result[4], result[5], result[6], m_fd_bytes);
		// the address of the block in error
		if (m_fd_op != FDC_FORMAT && m_fd_op != FDC_READ_ID && result[5])
			m_fd_lba += std::min<u32>(result[5] - 1, m_fd_spt - 1) - m_fd_lba % m_fd_spt;
		m_addr = m_fd_lba;
		floppy_done(sense);
		return;
	}

	if (m_fd_op == FDC_READ_ID)
	{
		put(false, m_fd_buf, 0);
		for (unsigned i = 0; i < 3; i++)
			put(false, m_fd_buf + 1 + i, result[3 + i]);
		floppy_done(SENSE_NONE);
		return;
	}

	m_fd_lba += m_fd_chunk;
	m_fd_count -= (m_fd_op == FDC_FORMAT) ? 1 : m_fd_chunk;
	if (!m_fd_count)
		floppy_done(SENSE_NONE);
	else if (m_fd_lba / (m_fd_spt * (1 + BIT(m_fd_format, 0))) >= m_fd_cylinders)
	{
		m_addr = m_fd_lba;
		floppy_done(SENSE_OVERFLOW);
	}
	else
		floppy_seek();
}

void nscsi_omti5400_device::floppy_done(u8 sense)
{
	m_fd_phase = FD_IDLE;
	if (!sense && m_cdb[0] == 0x20)
	{
		copy_step();
		sense = copy_run();
		if (sense == SENSE_PENDING)
			return;
	}
	finish(sense);
}

//-------------------------------------------------
//  tape
//-------------------------------------------------

void nscsi_omti5400_device::tape_check_change()
{
	if (m_tape_sequence != m_tape->sequence_counter())
	{
		m_tape_sequence = m_tape->sequence_counter();
		m_tape_latched = false;
		tape_rewind();
	}
}

// QIC-02 status bytes 0 and 1, retry and underrun counts (always zero), then two controller bytes
void nscsi_omti5400_device::tape_refresh_status()
{
	if (!m_tape_latched)
	{
		simh_tape_file const *const file = m_tape->get_file();
		std::fill(std::begin(m_tape_st), std::end(m_tape_st), 0);
		if (!file)
			m_tape_st[0] = 0x40;                            // no cartridge
		else
		{
			m_tape_st[0] = file->is_read_only() ? 0x10 : 0; // write protected
			m_tape_st[1] = m_tape_bot ? 0x08 : 0;           // beginning of media
		}
	}
	m_tape_st[7] = m_tape_flags & (TAPE_ONLINE | TAPE_WRITING | TAPE_EOD);
	for (unsigned i : { 0, 1, 6, 7 })
		m_tape_st[i] = (m_tape_st[i] & 0x7f) ? (m_tape_st[i] | 0x80) : 0;
}

u8 nscsi_omti5400_device::tape_exception(u8 st0, u8 st1)
{
	m_tape_latched = false;
	tape_refresh_status();
	m_tape_st[0] |= st0;
	m_tape_st[1] |= st1;
	m_tape_latched = true;
	return SENSE_TAPE_EXCEPTION;
}

void nscsi_omti5400_device::tape_rewind()
{
	if (m_tape->get_file())
		m_tape->get_file()->rewind(false);
	m_tape_flags = 0;
	m_tape_bot = true;
	m_tape_pos = 0;
}

u8 nscsi_omti5400_device::tape_read(u8 *data)
{
	auto const [status, length] = m_tape->get_file()->read_block(data, TAPE_BLOCK);
	m_tape_flags = TAPE_ONLINE;
	switch (status)
	{
	case tape_status::OK:
		std::fill(data + length, data + TAPE_BLOCK, 0);
		m_tape_bot = false;
		m_tape_pos++;
		return SENSE_NONE;
	case tape_status::FILEMARK:
	case tape_status::FILEMARK_EW:
		m_tape_flags |= TAPE_MARK;
		m_tape_bot = false;
		m_tape_pos++;
		return tape_exception(0x01, 0);
	case tape_status::EOD:
	case tape_status::EOD_EW:
		m_tape_flags |= TAPE_EOD;
		return tape_exception(0x06, 0x20);      // block not located, no data detected
	default:
		return tape_exception(0x08, 0);         // end of media
	}
}

u8 nscsi_omti5400_device::tape_write(u8 const *data)
{
	if (m_tape_bot)
	{
		// the drive erases the full width of the tape while it writes the first track
		// shortcut: only from the beginning; data written after a file mark leaves older blocks behind it
		m_tape->get_file()->erase(true);
		m_tape->get_file()->rewind(false);
	}
	tape_status const status = m_tape->get_file()->write_block(data, TAPE_BLOCK);
	m_tape_flags = TAPE_ONLINE | TAPE_WRITING | TAPE_EOD;
	m_tape_bot = false;
	if (status == tape_status::EOM)
		return tape_exception(0x08, 0);
	m_tape_pos++;
	// at the early warning the block is written and the drive stops
	return (status == tape_status::EW) ? tape_exception(0x08, 0) : u8(SENSE_NONE);
}

u8 nscsi_omti5400_device::tape_mark()
{
	if (m_tape_bot)
	{
		m_tape->get_file()->erase(true);
		m_tape->get_file()->rewind(false);
	}
	tape_status const status = m_tape->get_file()->write_filemarks(1);
	m_tape_flags = TAPE_ONLINE | TAPE_MARK | TAPE_EOD;
	m_tape_bot = false;
	if (status == tape_status::EOM)
		return tape_exception(0x08, 0);
	m_tape_pos++;
	return SENSE_NONE;
}

u8 nscsi_omti5400_device::tape_erase()
{
	tape_rewind();
	m_tape->get_file()->erase(true);
	tape_rewind();
	return SENSE_NONE;
}

// header: file mark, one block, file mark
u8 nscsi_omti5400_device::tape_write_header()
{
	u8 data[TAPE_BLOCK];
	for (u32 i = 0; i < TAPE_BLOCK; i++)
		data[i] = get(false, i);
	tape_erase();
	u8 sense = tape_mark();
	if (!sense)
		sense = tape_write(data);
	if (!sense)
		sense = tape_mark();
	m_tape_pos = 0;
	return sense;
}

// block addresses start after the header, if there is one
void nscsi_omti5400_device::tape_skip_header()
{
	u8 data[TAPE_BLOCK];
	tape_rewind();
	bool header = tape_read(data) && (m_tape_flags & TAPE_MARK);
	header = header && !tape_read(data);
	header = header && tape_read(data) && (m_tape_flags & TAPE_MARK);
	if (header)
		m_tape_pos = 0;
	else
		tape_rewind();
	m_tape_latched = false;
}

// forward over blocks and file marks alike
u8 nscsi_omti5400_device::tape_advance(u32 blocks)
{
	u8 data[TAPE_BLOCK];
	while (blocks--)
	{
		u8 const sense = tape_read(data);
		if (sense && !(m_tape_flags & TAPE_MARK))
			return sense;
	}
	m_tape_latched = false;
	return SENSE_NONE;
}

u8 nscsi_omti5400_device::tape_transfer(bool write, u32 count, bool count_position)
{
	// shortcut: a transfer is staged whole in the data buffer, 2048 blocks at most; move it in parts if a host asks for more
	if (u64(count) * TAPE_BLOCK > IO_SIZE)
	{
		logerror("tape transfer of %u blocks is more than the data buffer holds\n", count);
		return SENSE_PARAMETER;
	}

	u8 data[TAPE_BLOCK];
	u8 sense = SENSE_NONE;
	u32 const start = m_tape_pos;
	u32 done = 0;
	for (u32 buf = 0; done < count; done++, buf += TAPE_BLOCK)
	{
		if (write)
		{
			for (u32 i = 0; i < TAPE_BLOCK; i++)
				data[i] = get(false, buf + i);
			sense = tape_write(data);
		}
		else
			sense = tape_read(data);
		if (sense)
			break;
		if (!write)
			for (u32 i = 0; i < TAPE_BLOCK; i++)
				put(false, buf + i, data[i]);
	}
	// sense bytes 2 to 4: blocks done, or for the block commands the next address
	m_addr = (count_position ? m_tape_pos : write ? (m_tape_pos - start) : done) & 0x1fffff;
	return sense;
}

u8 nscsi_omti5400_device::tape_space()
{
	u8 data[TAPE_BLOCK];
	unsigned const mode = m_cdb[1] & 0x1f;
	bool const offline = mode == 1 && BIT(m_cdb[5], 7);     // the outcome shows only in the sense bytes
	u32 const count = offline ? 1 : (mode == 3) ? ~u32(0) : cdb24(2);
	if (mode > 3 || mode == 2)
		return SENSE_INVALID;

	u8 sense = SENSE_NONE;
	u32 done = 0;
	while (done < count && !sense)
	{
		sense = tape_read(data);
		bool const mark = sense && (m_tape_flags & TAPE_MARK);
		if (mode && mark)
			sense = SENSE_NONE;
		if (mode ? mark : !sense)
			done++;
	}
	m_addr = done & 0x1fffff;
	if (offline || (mode == 3 && (m_tape_flags & TAPE_EOD)))
		return SENSE_NONE;
	return sense;
}

// BACKUP, RESTORE, BACKUP WITH HEADER, RESTORE CONTINUE: rigid disk to or from tape, no host data
u8 nscsi_omti5400_device::tape_disk()
{
	static constexpr u32 RATIO = BLOCK / TAPE_BLOCK;
	u8 const op = m_cdb[0];
	unsigned const lun = m_lun;
	bool const write = !BIT(op, 0) && op != 0x26;
	u32 lba = m_addr;
	u32 const count = cdb24(op == 0x26 ? 8 : 6);

	if (count % RATIO || (op == 0x26 && !count))
		return SENSE_PARAMETER;
	if (!hard_ready(lun))
		return SENSE_NOT_READY;

	u8 sense = SENSE_NONE;
	m_lun = TAPE_LUN;               // tape errors are reported against the tape
	if (op == 0x24)
		sense = tape_write_header();
	else if (op == 0x26)
	{
		tape_skip_header();
		sense = tape_advance(cdb24(5));
	}
	else if (m_tape_bot && !(write && BIT(m_cdb[9], 5)))
		tape_skip_header();

	for (u32 done = 0; !sense && done < count; done += RATIO, m_addr = ++lba)
	{
		if (write)
			sense = block_rw(lun, lba, 1, 0, false, true);
		if (sense)
		{
			m_lun = lun;
			break;
		}
		for (u32 i = 0; !sense && i < RATIO; i++)
			sense = write ? tape_write(&m_buffer[i * TAPE_BLOCK]) : tape_read(&m_buffer[i * TAPE_BLOCK]);
		if (sense)
			break;
		if (!write)
			sense = block_rw(lun, lba, 1, 0, true, true);
		if (sense)
			m_lun = lun;
	}
	if (!sense && write && !BIT(m_cdb[9], 5))
		sense = tape_mark();
	if (!sense)
		m_lun = lun;
	return sense;
}

u8 nscsi_omti5400_device::tape_command()
{
	u8 const op = m_cdb[0];

	if (op == 0x46)                 // READ SENSE: the eight tape sense bytes alone
	{
		tape_refresh_status();
		for (unsigned i = 0; i < 8; i++)
			put(false, i, m_tape_st[i]);
		m_tape_latched = false;
		return SENSE_NONE;
	}

	m_tape_latched = false;         // the commands between disk and tape name the disk unit
	if (!m_tape->get_file())
	{
		m_lun = TAPE_LUN;
		return SENSE_NOT_READY;
	}

	bool const writes = op == 0x0a || op == 0x10 || op == 0x4c || op == 0x13 || op == 0x45 || op == 0x19
			|| op == 0x4e || op == 0x48 || op == 0x4a || op == 0x22 || op == 0x24;
	bool allowed = true;
	switch (op)
	{
	case 0x01: case 0x4f:                       // REWIND
	case 0x48:                                  // WRITE HEADER
		break;
	case 0x19: case 0x4e:                       // ERASE
		allowed = !(m_tape_flags & TAPE_ONLINE) || (m_tape_flags & TAPE_MARK);
		break;
	case 0x0a: case 0x10: case 0x4c: case 0x4a: case 0x22: case 0x24:
		allowed = tape_may_write();
		break;
	default:
		allowed = tape_may_read();
		break;
	}
	if (!allowed || (writes && m_tape->get_file()->is_read_only()))
	{
		m_lun = TAPE_LUN;
		return allowed ? u8(SENSE_PROTECTED) : tape_exception(0, 0x40);    // illegal command
	}

	try
	{
		switch (op)
		{
		case 0x01: case 0x4f:       // REWIND
		case 0x02: case 0x44:       // RETENSION
			// a rewind after a write that no file mark has closed writes the mark first
			// (OMTI 5000 Series Reference Manual, 8/85, 8.3.2); SINIX leaves the mark at close to this
			if ((op == 0x01 || op == 0x4f) && (m_tape_flags & TAPE_WRITING) && m_tape->get_file() && !m_tape->get_file()->is_read_only())
				tape_mark();
			tape_rewind();
			return SENSE_NONE;

		case 0x08:                  // READ
		case 0x0a:                  // WRITE
			return tape_transfer(op == 0x0a, cdb24(2), false);

		case 0x10: case 0x4c:       // WRITE FILE MARK
			for (u32 n = cdb24(2); n; n--)
				if (u8 const sense = tape_mark())
					return sense;
			return SENSE_NONE;

		case 0x11: case 0x4d:       // SPACE FORWARD
			return tape_space();

		case 0x13: case 0x45:       // VERIFY: writes a pattern over the whole tape, then erases it
		case 0x19: case 0x4e:       // ERASE
			return tape_erase();

		case 0x48:                  // WRITE HEADER
			return tape_write_header();

		case 0x49:                  // READ HEADER
		{
			tape_skip_header();
			if (m_tape_bot)
			{
				tape_exception(0, 0);
				m_tape_st[6] |= 0x10;   // no header found
				return SENSE_TAPE_EXCEPTION;
			}
			u8 data[TAPE_BLOCK];
			tape_rewind();
			tape_read(data);
			tape_read(data);
			for (u32 i = 0; i < TAPE_BLOCK; i++)
				put(false, i, data[i]);
			tape_read(data);
			m_tape_latched = false;
			m_tape_pos = 0;
			return SENSE_NONE;
		}

		case 0x4a:                  // WRITE BLOCKS: at the end of the data, unless bit 5 of the control byte is set
		case 0x4b:                  // READ BLOCKS: from a block address, unless bit 5 of the control byte is set
		{
			bool const write = op == 0x4a;
			bool const here = BIT(m_cdb[5], 5);
			if (!here && !(write && (m_tape_flags & TAPE_EOD)))
			{
				tape_skip_header();
				u8 const sense = tape_advance(write ? ~u32(0) : m_addr);
				m_tape_latched = m_tape_latched && !write;
				if (sense && !write)
					return sense;
			}
			u8 const sense = tape_transfer(write, m_cdb[4] ? m_cdb[4] : 256, true);
			return (sense || !write || here) ? sense : tape_mark();
		}

		default:
			return tape_disk();
		}
	}
	catch (std::runtime_error const &e)
	{
		// the image holds something a QIC-02 drive cannot: a damaged file or blocks over 512 bytes
		logerror("tape image: %s\n", e.what());
		m_lun = TAPE_LUN;
		return SENSE_TAPE_FAILURE;
	}
}
