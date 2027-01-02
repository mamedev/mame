// license:BSD-3-Clause
// copyright-holders:Dave L. Rand
#ifndef MAME_BUS_NSCSI_OMTI5400_H
#define MAME_BUS_NSCSI_OMTI5400_H

#pragma once

#include "imagedev/floppy.h"
#include "imagedev/harddriv.h"
#include "imagedev/simh_tape_image.h"
#include "machine/nscsi_hle.h"
#include "machine/upd765.h"

#include <initializer_list>
#include <memory>

class nscsi_omti5400_device : public nscsi_full_device
{
public:
	nscsi_omti5400_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;
	virtual void device_reset_after_children() override ATTR_COLD;
	virtual void device_add_mconfig(machine_config &config) override ATTR_COLD;

	virtual void scsi_ctrl_changed() override;
	virtual bool scsi_command_done(uint8_t command, uint8_t length) override;
	virtual void scsi_command() override;
	virtual uint8_t scsi_get_data(int id, int pos) override;
	virtual void scsi_put_data(int id, int pos, uint8_t data) override;

private:
	static constexpr u32 BLOCK = 1024;      // W3/W4: 9 sectors of 1024 bytes
	static constexpr u32 BLOCKS_PER_TRACK = 9;
	static constexpr u32 TAPE_BLOCK = 512;
	static constexpr unsigned FLOPPY_LUN = 2;
	static constexpr unsigned TAPE_LUN = 3;

	enum : u8
	{
		SENSE_NONE           = 0x00,
		SENSE_NOT_READY      = 0x04,
		SENSE_NO_TRACK_0     = 0x06,
		SENSE_TAPE_EXCEPTION = 0x10,
		SENSE_TAPE_FAILURE   = 0x1f,
		SENSE_INVALID        = 0x20,
		SENSE_PARAMETER      = 0x21,
		SENSE_WRONG_DRIVE    = 0x22,
		SENSE_OVERFLOW       = 0x23,
		SENSE_PROTECTED      = 0x97,
		SENSE_FDC            = 0x31,
		SENSE_PENDING        = 0xff     // not a sense code: the 765 is still working on the command
	};

	enum : u8 { TYPE_HARD, TYPE_FLOPPY, TYPE_TAPE };

	// NEC 765 base command codes
	enum : u8
	{
		FDC_SPECIFY = 0x03, FDC_WRITE = 0x05, FDC_READ = 0x06, FDC_RECALIBRATE = 0x07,
		FDC_SENSE_INT = 0x08, FDC_READ_ID = 0x0a, FDC_FORMAT = 0x0d, FDC_SEEK = 0x0f,
		FDC_MFM = 0x40
	};
	enum : u8 { FD_IDLE, FD_RECALIBRATE, FD_SEEK, FD_TRANSFER };

	// tape state; all but TAPE_MARK are the bits of tape sense byte 7
	enum : u8 { TAPE_ONLINE = 0x01, TAPE_WRITING = 0x02, TAPE_MARK = 0x04, TAPE_EOD = 0x08 };

	static void floppy_formats(format_registration &fr);

	u32 out_length() const;
	void run();
	u8 execute();
	void finish(u8 sense);
	void controller_reset(bool power_on);

	// the data of the command in progress, or the controller's own sector buffer
	u8 get(bool local, u32 addr) { return local ? m_buffer[addr % BUFFER] : m_io[addr % IO_SIZE]; }
	void put(bool local, u32 addr, u8 data);

	bool hard_ready(unsigned lun) { return lun < 2 && m_type[lun] == TYPE_HARD && m_hd[lun]->exists(); }
	bool floppy_ready(unsigned lun);
	u32 block_size(unsigned lun) const;
	u32 cdb24(unsigned i) const { return (u32(m_cdb[i]) << 16) | (u32(m_cdb[i + 1]) << 8) | m_cdb[i + 2]; }

	u8 block_rw(unsigned lun, u32 lba, u32 count, u32 buf, bool write, bool local = false);
	u8 hard_format(unsigned lun, u32 track, u32 tracks);
	void assign_parameters(unsigned lun);
	void copy_step();
	u8 copy_run();

	u8 floppy_start(unsigned lun, u8 op, u32 lba, u32 count, u32 buf, bool local = false);
	void floppy_seek();
	void floppy_issue();
	void floppy_byte();
	void floppy_result();
	void floppy_done(u8 sense);
	u8 fdc_error(u8 const *result) const;
	void fdc_send(std::initializer_list<u8> bytes) { for (u8 b : bytes) m_fdc->fifo_w(b); }
	u8 fdc_sense_interrupt();
	void fdc_line_w(int state) { if (state) m_fdc_timer->adjust(attotime::zero); }
	TIMER_CALLBACK_MEMBER(fdc_service);

	void tape_check_change();
	void tape_refresh_status();
	u8 tape_exception(u8 st0, u8 st1);
	void tape_rewind();
	void tape_skip_header();
	u8 tape_read(u8 *data);
	u8 tape_write(u8 const *data);
	u8 tape_mark();
	u8 tape_erase();
	u8 tape_write_header();
	u8 tape_advance(u32 blocks);
	u8 tape_command();
	u8 tape_transfer(bool write, u32 count, bool count_position);
	u8 tape_space();
	u8 tape_disk();
	bool tape_may_read() const { return !(m_tape_flags & TAPE_WRITING); }
	bool tape_may_write() const { return !(m_tape_flags & TAPE_ONLINE) || (m_tape_flags & (TAPE_WRITING | TAPE_MARK | TAPE_EOD)); }

	static constexpr u32 BUFFER = 8192;
	static constexpr u32 IO_SIZE = 0x100000;
	enum : int { BUF_IO = 2 };

	required_device_array<harddisk_image_device, 2> m_hd;
	required_device<upd765a_device> m_fdc;
	required_device<floppy_connector> m_floppy;
	required_device<simh_tape_image_device> m_tape;

	emu_timer *m_fdc_timer;
	u8 m_cdb[12];
	u8 m_lun;                   // unit the completion status names
	u8 m_type[4];
	u8 m_sense[4];                // sense code of each unit
	u32 m_addr;                 // sense bytes 2 to 4
	u8 m_buffer[BUFFER];
	std::unique_ptr<u8 []> m_io; // data phase of the command in progress
	u32 m_out_len;                // bytes the host sends
	u32 m_in_len;                 // bytes the host is sent
	bool m_rst;

	// COPY
	u32 m_copy_src;
	u32 m_copy_dst;
	u32 m_copy_left;
	u32 m_copy_chunk;
	bool m_copy_write;

	// flexible disk
	u8 m_fd_format;             // DEFINE FLEXIBLE DISK FORMAT byte 6
	u8 m_fd_spt;
	u8 m_fd_type;               // ASSIGN DISK PARAMETERS byte 9
	u16 m_fd_cylinders;
	u8 m_fd_phase;
	u8 m_fd_op;
	bool m_fd_calibrated;
	bool m_fd_retried;
	bool m_fd_local;
	u32 m_fd_lba;
	u32 m_fd_count;             // blocks, or tracks when formatting
	u32 m_fd_chunk;
	u32 m_fd_bytes;
	u32 m_fd_buf;
	u8 m_fd_first;              // interleave
	u8 m_fd_sector;

	// tape
	u8 m_tape_flags;
	u8 m_tape_st[8];
	bool m_tape_latched;    // the drive holds its status until it is read
	bool m_tape_bot;
	u32 m_tape_pos;             // logical block address, file marks counted
	s32 m_tape_sequence;
};

DECLARE_DEVICE_TYPE(NSCSI_OMTI5400, nscsi_omti5400_device)

#endif // MAME_BUS_NSCSI_OMTI5400_H
