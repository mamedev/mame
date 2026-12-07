// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
#include "emu.h"
#include "scspdsp.h"

#include <algorithm>
#include <cstring>


namespace {

// 24-bit value to the 16-bit floating point format used in sound memory
u16 pack(s32 val)
{
	int const sign = BIT(val, 23);
	u32 temp = (val ^ (val << 1)) & 0xffffff;
	int exponent = 0;
	for (int k = 0; k < 12; k++)
	{
		if (temp & 0x800000)
			break;
		temp <<= 1;
		exponent += 1;
	}
	if (exponent < 12)
		val = (val << exponent) & 0x3fffff;
	else
		val <<= 11;
	val >>= 11;
	val &= 0x7ff;
	val |= sign << 15;
	val |= exponent << 11;

	return u16(val);
}

// 16-bit floating point value from sound memory to 24 bits
s32 unpack(u16 val)
{
	int const sign = BIT(val, 15);
	int exponent = (val >> 11) & 0xf;
	int const mantissa = val & 0x7ff;
	s32 uval = mantissa << 11;
	if (exponent > 11)
	{
		exponent = 11;
		uval |= sign << 22;
	}
	else
	{
		uval |= (sign ^ 1) << 22;
	}
	uval |= sign << 23;
	uval = util::sext(uval, 24);
	uval >>= exponent;

	return uval;
}

} // anonymous namespace


void scsp_dsp::init()
{
	std::memset(this, 0, sizeof(*this));
	rbl = 0x2000; // RBL = 0
	update_program_length();
}

void scsp_dsp::step()
{
	// ACC, INPUTS, FRC_REG, Y_REG, ADRS_REG, EFREG and the memory access
	// pipeline are not reset between samples: on hardware they simply carry
	// over from step 127 to step 0 of the next sample.
	for (int pc = 0; pc < last_step; ++pc)
	{
		u16 const *const iptr = mpro + (pc * 4);

		u32 const tra       = (iptr[0] >>  8) & 0x7f;
		u32 const twt       = (iptr[0] >>  7) & 0x01;
		u32 const twa       = (iptr[0] >>  0) & 0x7f;

		u32 const xsel      = (iptr[1] >> 15) & 0x01;
		u32 const ysel      = (iptr[1] >> 13) & 0x03;
		u32 const ira       = (iptr[1] >>  6) & 0x3f;
		u32 const iwt       = (iptr[1] >>  5) & 0x01;
		u32 const iwa       = (iptr[1] >>  0) & 0x1f;

		u32 const table     = (iptr[2] >> 15) & 0x01;
		u32 const mwt       = (iptr[2] >> 14) & 0x01;
		u32 const mrd       = (iptr[2] >> 13) & 0x01;
		u32 const ewt       = (iptr[2] >> 12) & 0x01;
		u32 const ewa       = (iptr[2] >>  8) & 0x0f;
		u32 const adrl      = (iptr[2] >>  7) & 0x01;
		u32 const frcl      = (iptr[2] >>  6) & 0x01;
		u32 const shift     = (iptr[2] >>  4) & 0x03;
		u32 const yrl       = (iptr[2] >>  3) & 0x01;
		u32 const negb      = (iptr[2] >>  2) & 0x01;
		u32 const zero      = (iptr[2] >>  1) & 0x01;
		u32 const bsel      = (iptr[2] >>  0) & 0x01;

		// FIXME: NOFL's bit is unverified, Mednafen's notes put it at bit 8
		u32 const nofl      = (iptr[3] >> 15) & 0x01;
		u32 const coef_sel  = (iptr[3] >>  9) & 0x3f;
		u32 const masa      = (iptr[3] >>  2) & 0x1f;
		u32 const adreb     = (iptr[3] >>  1) & 0x01;
		u32 const nxadr     = (iptr[3] >>  0) & 0x01;

		// INPUTS: reserved IRA values (0x32-0x3f) don't load it, it keeps
		// its previous value. It's read before this step's IWT, so
		// IRA == IWA sees the old MEMS value.
		if (ira <= 0x1f)
			inputs = mems[ira];
		else if (ira <= 0x2f)
			inputs = mixs[ira - 0x20] << 4; // MIXS is 20 bit
		else if (ira <= 0x31)
			inputs = exts[ira - 0x30] << 8; // EXTS is 16 bit
		inputs = util::sext(inputs, 24);

		// operand selection
		s32 b; // 26 bit
		if (!zero)
		{
			if (bsel)
				b = acc;
			else
				b = util::sext(temp[(tra + dec) & 0x7f], 24);
			if (negb)
				b = 0 - b;
		}
		else
		{
			b = 0;
		}

		s32 x; // 24 bit
		if (xsel)
			x = inputs;
		else
			x = util::sext(temp[(tra + dec) & 0x7f], 24);

		s32 y = 0; // 13 bit
		if (ysel == 0)
			y = frc_reg;
		else if (ysel == 1)
			y = coef[coef_sel] >> 3;
		else if (ysel == 2)
			y = (y_reg >> 11) & 0x1fff;
		else if (ysel == 3)
			y = (y_reg >> 4) & 0x0fff;

		if (yrl)
			y_reg = inputs;

		// shifter, working on the previous step's result
		s32 shifted = 0; // 24 bit
		if (shift == 0)
			shifted = std::clamp<s32>(acc, -0x00800000, 0x007fffff);
		else if (shift == 1)
			shifted = std::clamp<s32>(acc * 2, -0x00800000, 0x007fffff);
		else if (shift == 2)
			shifted = util::sext(acc * 2, 24);
		else if (shift == 3)
			shifted = util::sext(acc, 24);

		// multiply-accumulate
		y = util::sext(y, 13);
		s64 const v = (s64(x) * s64(y)) >> 12;
		acc = util::sext(s32(v + b), 26);

		if (twt)
			temp[(twa + dec) & 0x7f] = shifted;

		if (frcl)
		{
			if (shift == 3)
				frc_reg = shifted & 0x0fff;
			else
				frc_reg = (shifted >> 11) & 0x1fff;
		}

		// Sound memory access is pipelined:
		// - MRD/MWT on step N only latch the address (and the write data),
		//   the memory access itself happens on step N+1
		// - IWT on step N+1 runs before that read completes and still stores
		//   the previous data, the new data reaches MEMS with IWT on step N+2
		//   or later
		// Both reads and writes are accepted on any step. There is a single
		// address latch, loaded on every step; when a read and a write are
		// pending at the same time the read goes first and the write waits
		// for the next step (and uses the address latched meanwhile).
		if (iwt)
			mems[iwa] = mem_val;

		if (mrd_pending)
		{
			if (mrd_nofl)
				mem_val = space->read_word(mem_addr) << 8;
			else
				mem_val = unpack(space->read_word(mem_addr));
			mrd_pending = false;
		}
		else if (mwt_pending)
		{
			space->write_word(mem_addr, mem_wdata);
			mwt_pending = false;
		}

		u32 addr = madrs[masa] + nxadr;
		if (adreb)
			addr += util::sext(adrs_reg, 12);
		if (!table)
			addr = (addr + dec) & (rbl - 1);
		else
			addr &= 0xffff;
		addr += rbp << 12;
		mem_addr = addr << 1;
		if (mrd)
		{
			mrd_pending = true;
			mrd_nofl = nofl;
		}
		if (mwt)
		{
			mwt_pending = true;
			mem_wdata = nofl ? u16(shifted >> 8) : pack(shifted);
		}

		// takes effect from the next step, this step's address already used
		// the old value
		if (adrl)
		{
			if (shift == 3)
				adrs_reg = (shifted >> 12) & 0xfff;
			else
				adrs_reg = (inputs >> 16) & 0xfff;
		}

		if (ewt)
			efreg[ewa] = shifted >> 8;
	}
	--dec;
	std::fill(std::begin(mixs), std::end(mixs), 0);
}

void scsp_dsp::update_program_length()
{
	int i;
	for (i = 127; i >= 0; --i)
	{
		u16 const *const iptr = mpro + (i * 4);
		if (iptr[0] || iptr[1] || iptr[2] || iptr[3])
			break;
	}
	// The hardware always runs all 128 steps. Past the last instruction only
	// NOPs remain: the first two complete the memory accesses still in the
	// pipeline (a read, then a write held back by it), and every NOP leaves
	// the same ACC behind, so any further NOPs change nothing.
	last_step = std::min(i + 3, 128);
}
