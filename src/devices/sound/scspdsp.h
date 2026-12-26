// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
#ifndef MAME_SOUND_SCSPDSP_H
#define MAME_SOUND_SCSPDSP_H

#pragma once

// SCSP effect DSP: 128 program steps per sample
struct scsp_dsp
{
	// configuration
	address_space *space;   // sound memory, holds the ring buffer
	u32 rbp;                // ring buffer start, in 4K word units
	u32 rbl;                // ring buffer length, in words

	// programmable state
	s16 coef[64];           // coefficients, 13 bits in bits 15-3
	u16 madrs[32];          // memory address offsets, in words
	u16 mpro[128 * 4];      // microprogram, 64 bits per step
	s32 temp[128];          // work buffer, 24 bit signed
	s32 mems[32];           // memory read buffer, 24 bit signed
	u32 dec;                // ring buffer / work buffer pointer, decremented every sample

	// internal registers, these keep their values across samples
	s32 acc;                // accumulator, 26 bit
	s32 inputs;             // 24 bit
	s32 frc_reg;            // 13 bit
	s32 y_reg;              // 24 bit
	u32 adrs_reg;           // 12 bit, signed when added to the address

	// sound memory access pipeline
	s32 mem_val;            // data of the last memory read, stored into MEMS by IWT
	u32 mem_addr;           // latched memory address, in bytes
	u16 mem_wdata;          // latched memory write data
	bool mrd_pending;
	bool mrd_nofl;
	bool mwt_pending;

	// inputs
	s32 mixs[16];           // slot mix, 20 bit signed
	s16 exts[2];            // external input (CD-DA)

	// outputs
	s16 efreg[16];

	int last_step;          // number of steps worth running

	void init() ATTR_COLD;
	void step();
	void update_program_length();
};

#endif // MAME_SOUND_SCSPDSP_H
