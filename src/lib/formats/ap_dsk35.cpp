// license:BSD-3-Clause
// copyright-holders:O. Galibert, R. Belmont
/*********************************************************************

    ap_dsk35.cpp

    Apple 3.5" disk images

    This code supports 3.5" 400k/800k disks used in early Macintoshes
    and the Apple IIgs, and 3.5" 1440k MFM disks used on most Macintoshes.

    These disks have the following properties:

        400k:   80 tracks, 1 head
        800k:   80 tracks, 2 heads

        Tracks  0-15 have 12 sectors each
        Tracks 16-31 have 11 sectors each
        Tracks 32-47 have 10 sectors each
        Tracks 48-63 have  9 sectors each
        Tracks 64-79 have  8 sectors each

        1440k disks are simply 80 tracks, 2 heads and 18 sectors per track.

    Each sector on 400/800k disks has 524 bytes, 512 of which are really used by the Macintosh

    (80 tracks) * (avg of 10 sectors) * (512 bytes) * (2 sides) = 800 kB

    Data is nibblized : 3 data bytes -> 4 bytes on disk.

    In addition to 512 logical bytes, each sector contains 800 physical
    bytes.  Here is the layout of the physical sector:

        Pos
        0       0xFF (pad byte where head is turned on ???)
        1-35    self synch 0xFFs (7*5) (42 bytes actually written to media)
        36      0xD5
        37      0xAA
        38      0x96
        39      diskbytes[(track number) & 0x3F]
        40      diskbytes[(sector number)]
        41      diskbytes[("side")]
        42      diskbytes[("format byte")]
        43      diskbytes[("sum")]
        44      0xDE
        45      0xAA
        46      pad byte where head is turned off/on (0xFF here)
        47-51   self synch 0xFFs (6 bytes actually written to media)
        52      0xD5
        53      0xAA
        54      0xAD
        55      spare byte, generally diskbytes[(sector number)]
        56-754  "nibblized" sector data ...
        755-758 checksum
        759     0xDE
        760     0xAA
        761     pad byte where head is turned off (0xFF here)

    MFM Track layout for 1440K disks:
        Pos
    --------- track ID
    0   0x4E (x80)
    80  00 (x12)
    92  C2 (x3) Mark byte
    93  FC Index mark
    94  4E (x50)
    --------- sector ID
    144 00 (x12)
    156 A1 (x3) Mark byte
    159 FE Address mark
    160 xx Track number
    161 xx Side number
    162 xx Sector number
    163 xx Sector length
    164/165 xx CRC
    166 4E (x22)
    --------- sector data
    188 00 (x12)
    200 A1 (x3) Mark byte
    203 FB Data address mark
    204 xx (x256) data
    460 4E (x54)
    (repeat from sector ID to fill track; end of track is padded with 4E)

    Note : "Self synch refers to a technique whereby two zeroes are inserted
    between each synch byte written to the disk.", i.e. "0xFF, 0xFF, 0xFF,
    0xFF, 0xFF" is actually "0xFF, 0x3F, 0xCF, 0xF3, 0xFC, 0xFF" on disk.
    Since the IWM assumes the data transfer is complete when the MSBit of its
    shift register is 1, we do read 4 0xFF, even though they are not
    contiguous on the disk media.  Some reflexion shows that 4 synch bytes
    allow the IWM to synchronize with the trailing data.

    Format byte codes:
        0x00    Apple II
        0x01    Lisa
        0x02    Mac MFS (single sided)?
        0x22    Mac MFS (double sided)?

*********************************************************************/

#include "ap_dsk35.h"

#include "ioprocs.h"
#include "multibyte.h"
#include "opresolv.h"

#include "osdcomm.h" // swapendian_int*
#include "osdcore.h" // osd_printf_error

#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>

dc42_format::dc42_format() : floppy_image_format_t()
{
}

const char *dc42_format::name() const noexcept
{
	return "dc42";
}

const char *dc42_format::description() const noexcept
{
	return "DiskCopy 4.2 image";
}

const char *dc42_format::extensions() const noexcept
{
	return "dc42";
}

bool dc42_format::supports_save() const noexcept
{
	return true;
}

int dc42_format::identify(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants) const
{
	uint64_t size;
	if(io.length(size) || (size < 0x54))
		return 0;

	uint8_t h[0x54];
	auto const [err, actual] = read_at(io, 0, h, 0x54);
	if(err || (0x54 != actual))
		return 0;

	uint32_t const dsize = get_u32be(&h[0x40]);
	uint32_t const tsize = get_u32be(&h[0x44]);

	uint8_t const encoding = h[0x50];
	uint8_t const format = h[0x51];
	// if it's a 1.44MB DC42 image, reject it so the generic PC MFM handler picks it up
	if((encoding == 0x03) && (format == 0x02))
		return 0;

	// Twiggy.  Images out there are slightly broken, size-wise
	if(size == 0xda000 && dsize == 0xd4c00 && tsize == 0x4fc8 && h[0] < 64 && h[0x52] == 1 && h[0x53] == 0)
		return FIFID_STRUCT;

	return (size == 0x54+tsize+dsize && h[0] < 64 && h[0x52] == 1 && h[0x53] == 0) ? FIFID_STRUCT : 0;
}

bool dc42_format::load(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants, floppy_image &image) const
{
	uint8_t h[0x54];
	read_at(io, 0, h, 0x54); // FIXME: check for errors and premature EOF
	int dsize = get_u32be(&h[0x40]);
	int tsize = get_u32be(&h[0x44]);

	uint8_t encoding = h[0x50];
	uint8_t format = h[0x51];

	if((encoding != 0x00 || format != 0x02) && ((encoding != 0x01 && encoding != 0x03) || (format != 0x22 && format != 0x24)) && (encoding != 0x54 || format != 0x01)) {
		osd_printf_error("dc42: Unsupported encoding/format combination %02x/%02x\n", encoding, format);
		return false;
	}

	switch(dsize) {
		case 409600:    // Mac 400K
			image.set_form_variant(floppy_image::FF_35, floppy_image::SSDD);
			break;

		case 737280:    // PC 720K
		case 819200:    // Mac/A2 800K
			image.set_form_variant(floppy_image::FF_35, floppy_image::DSDD);
			break;

		case 1474560:   // PC or Mac 1.44M
			image.set_form_variant(floppy_image::FF_35, floppy_image::DSHD);
			break;

		case 871424:    // Apple Twiggy 851KiB
			image.set_form_variant(floppy_image::FF_TWIG, floppy_image::DSHD);
			break;

		default:
			osd_printf_error("dc42: dsize is %d, unknown form factor\n");
			break;
	}

	uint8_t sector_data[(512+12)*12];
	memset(sector_data, 0, sizeof(sector_data));

	if(dsize != 871424) {
		desc_gcr_sector sectors[12];

		int pos_data = 0x54;
		int pos_tag = 0x54+dsize;

		int head_count = encoding == 1 ? 2 : 1;

		for(int track=0; track < 80; track++) {
			for(int head=0; head < head_count; head++) {
				int ns = 12 - (track/16);
				int si = 0;
				for(int i=0; i<ns; i++) {
					uint8_t *data = sector_data + (512+12)*i;
					sectors[si].track = track;
					sectors[si].head = head;
					sectors[si].sector = i;
					sectors[si].info = format;
					if(tsize) {
						read_at(io, pos_tag, data, 12); // FIXME: check for errors and premature EOF
						sectors[si].tag = data;
						pos_tag += 12;
					} else {
						sectors[si].tag = nullptr;
					}
					sectors[si].data = data+12;
					read_at(io, pos_data, data+12, 512); // FIXME: check for errors and premature EOF
					pos_data += 512;
					si = (si + 2) % ns;
					if(si == 0)
						si++;
				}
				build_mac_track_gcr(track, head, image, sectors);
			}
		}
	} else {
		// Twiggy
		fprintf(stderr, "twiggy\n");
	}
	return true;
}

void dc42_format::update_chk(const uint8_t *data, int size, uint32_t &chk)
{
	for(int i=0; i<size; i+=2) {
		chk += get_u16be(&data[i]);
		chk = std::rotr(chk, 1);
	}
}

bool dc42_format::save(util::random_read_write &io, const std::vector<uint32_t> &variants, const floppy_image &image) const
{
	int g_tracks, g_heads;
	image.get_actual_geometry(g_tracks, g_heads);

	if(g_heads == 0)
		g_heads = 1;

	uint8_t h[0x54];
	memset(h, 0, 0x54);
	strcpy((char *)h+1, "Unnamed");
	h[0] = 7;
	int nsect = 16*(12+11+10+9+8)*g_heads;
	uint32_t dsize = nsect*512;
	uint32_t tsize = nsect*12;
	put_u32be(&h[0x40], dsize);
	put_u32be(&h[0x44], tsize);
	h[0x50] = g_heads == 2 ? 0x01 : 0x00;
	h[0x51] = g_heads == 2 ? 0x22 : 0x02;
	h[0x52] = 0x01;
	h[0x53] = 0x00;

	uint32_t dchk = 0;
	uint32_t tchk = 0;

	int pos_data = 0x54;
	int pos_tag = 0x54+dsize;

	for(int track=0; track < 80; track++) {
		for(int head=0; head < g_heads; head++) {
			auto sectors = extract_sectors_from_track_mac_gcr6(head, track, image);
			for(unsigned int i=0; i < sectors.size(); i++) {
				auto &sdata = sectors[i];
				sdata.resize(512+12);
				write_at(io, pos_tag, &sdata[0], 12); // FIXME: check for errors
				write_at(io, pos_data, &sdata[12], 512); // FIXME: check for errors
				pos_tag += 12;
				pos_data += 512;
				if(track || head || i)
					update_chk(&sdata[0], 12, tchk);
				update_chk(&sdata[12], 512, dchk);
			}
		}
	}

	put_u32be(&h[0x48], dchk);
	put_u32be(&h[0x4c], tchk);

	write_at(io, 0, h, 0x54); // FIXME: check for errors
	return true;
}

const dc42_format FLOPPY_DC42_FORMAT;


apple_gcr_format::apple_gcr_format() : floppy_image_format_t()
{
}

const char *apple_gcr_format::name() const noexcept
{
	return "apple_gcr";
}

const char *apple_gcr_format::description() const noexcept
{
	return "Apple GCR 400/800K raw sector image";
}

const char *apple_gcr_format::extensions() const noexcept
{
	return "img,po";
}

bool apple_gcr_format::supports_save() const noexcept
{
	return true;
}

int apple_gcr_format::identify(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants) const
{
	uint64_t size;
	if(io.length(size))
		return 0;

	if(size == 409600 || (size == 819200 && (variants.empty() || has_variant(variants, floppy_image::DSDD))))
		return FIFID_SIZE;

	return 0;
}

bool apple_gcr_format::load(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants, floppy_image &image) const
{
	desc_gcr_sector sectors[12];
	uint8_t sdata[512*12];

	int pos_data = 0;

	uint8_t header[64];
	read_at(io, 0, header, 64); // FIXME: check for errors and premature EOF

	uint64_t size;
	if(io.length(size))
		return false;
	int head_count = size == 409600 ? 1 : size == 819200 ? 2 : 0;

	image.set_form_variant(floppy_image::FF_35, head_count == 2 ? floppy_image::DSDD : floppy_image::SSDD);

	if(!head_count)
		return false;
	for(int track=0; track < 80; track++) {
		for(int head=0; head < head_count; head++) {
			int ns = 12 - (track/16);
			read_at(io, pos_data, sdata, 512*ns); // FIXME: check for errors and premature EOF
			pos_data += 512*ns;

			int si = 0;
			for(int i=0; i<ns; i++) {
				sectors[si].track = track;
				sectors[si].head = head;
				sectors[si].sector = i;
				sectors[si].info = head_count == 2 ? 0x22 : 0x02;
				sectors[si].tag = nullptr;
				sectors[si].data = sdata + 512*i;
				si = (si + 2) % ns;
				if(si == 0)
					si++;
			}
			build_mac_track_gcr(track, head, image, sectors);
		}
	}
	return true;
}

bool apple_gcr_format::save(util::random_read_write &io, const std::vector<uint32_t> &variants, const floppy_image &image) const
{
	int g_tracks, g_heads;
	image.get_actual_geometry(g_tracks, g_heads);

	if(g_heads == 0)
		g_heads = 1;

	int pos_data = 0;

	for(int track=0; track < 80; track++) {
		for(int head=0; head < g_heads; head++) {
			auto sectors = extract_sectors_from_track_mac_gcr6(head, track, image);
			for(unsigned int i=0; i < sectors.size(); i++) {
				auto &sdata = sectors[i];
				sdata.resize(512+12);
				/*auto const [err, actual] =*/ write_at(io, pos_data, &sdata[12], 512); // FIXME: check for errors
				pos_data += 512;
			}
		}
	}

	return true;
}

const apple_gcr_format FLOPPY_APPLE_GCR_FORMAT;

// .2MG format
apple_2mg_format::apple_2mg_format() : floppy_image_format_t()
{
}

const char *apple_2mg_format::name() const noexcept
{
	return "apple_2mg";
}

const char *apple_2mg_format::description() const noexcept
{
	return "Apple II .2MG image";
}

const char *apple_2mg_format::extensions() const noexcept
{
	return "2mg";
}

bool apple_2mg_format::supports_save() const noexcept
{
	return true;
}

namespace {

struct format_2mg {
	uint32_t type;
	uint32_t data_length;
	uint32_t form_factor;
	uint32_t variant;
};

const format_2mg s_formats[] = {
	{ 0, 143360, floppy_image::FF_525, floppy_image::SSSD },
	{ 1, 143360, floppy_image::FF_525, floppy_image::SSSD },
	{ 1, 409600, floppy_image::FF_35, floppy_image::SSDD },
	{ 1, 819200, floppy_image::FF_35, floppy_image::DSDD },
	//{ 1, 1474560, floppy_image::FF_35, floppy_image::DSHD },
	//{ 2, 232960, floppy_image::FF_525, floppy_image::SSSD }
};

} // anonymous namespace

int apple_2mg_format::identify(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants) const
{
	uint8_t header[32];
	auto const [err, actual] = read_at(io, 0, header, 32);
	if(err || (32 != actual))
		return 0;

	// Bernie ][ The Rescue wrote 2MGs with the signature byte-flipped, other fields are valid
	if(memcmp(header, "2IMG", 4) && memcmp(header, "GMI2", 4))
		return 0;

	// Some ProDOS images set the block count but not the data length
	uint32_t data_length = get_u32le(&header[0x1c]);
	if(data_length == 0 && header[0x0c] == 1)
		data_length = get_u32le(&header[0x14]) << 9;

	bool found = false;
	for(auto const &format : s_formats) {
		if(form_factor != floppy_image::FF_UNKNOWN && form_factor != format.form_factor)
			continue;
		if(!variants.empty() && !has_variant(variants, format.variant))
			continue;
		if(format.type == header[0xc]) {
			if(format.data_length == data_length) {
				found = true;
				break;
			} else if(format.data_length == swapendian_int32(data_length)) {
				data_length = format.data_length;
				found = true;
				break;
			}
		}
	}
	if(!found)
		return 0;

	uint64_t size;
	if(!io.length(size) && (data_length + get_u32le(&header[0x18]) == size))
		return FIFID_SIGN | FIFID_STRUCT;

	return FIFID_SIGN;
}

bool apple_2mg_format::load(util::random_read &io, uint32_t form_factor, const std::vector<uint32_t> &variants, floppy_image &image) const
{
	uint8_t header[64];
	read_at(io, 0, header, 64); // FIXME: check for errors and premature EOF
	uint8_t secttype = header[0xc];
	uint32_t blocks = get_u32le(&header[0x14]);
	uint32_t pos_data = get_u32le(&header[0x18]);

	if(secttype > 1)
		return false; // nibble images not supported
	if(secttype == 0 && blocks == 0)
		blocks = get_u24le(&header[0x1d]) / 2;
	if(blocks != 280 && blocks != 800 && blocks != 1600 && blocks != 16390)
		return false; // ProDOS 1440K & hard disk images not supported

	if(blocks == 280) {
		uint8_t volume = (secttype == 0 && (header[0x11] & 1)) ? header[0x10] : 0xfe;

		image.set_form_variant(floppy_image::FF_525, floppy_image::SSSD);

		uint8_t sdata[256*16];
		desc_gcr_sector sectors[16];
		for(int track=0; track < 35; track++) {
			read_at(io, pos_data, sdata, 256*16); // FIXME: check for errors and premature EOF
			pos_data += 256*16;

			int si = 0;
			for(int i=0; i<16; i++) {
				sectors[si].track = track;
				sectors[si].head = 0;
				sectors[si].sector = si;
				sectors[si].info = volume;
				sectors[si].tag = nullptr;
				sectors[si].data = sdata + 256*i;
				if(secttype == 1) {
					// ProDOS order
					si = (si + 2) % 16;
					if(si == 0)
						si++;
				} else {
					// DOS 3.3 order
					if(si < 3)
						si += 13;
					else
						si -= 2;
				}
			}
			build_apple_16sect_track_gcr(track, 0, image, sectors);
		}
	} else {
		if(secttype != 1)
			return false;

		image.set_form_variant(floppy_image::FF_35, (blocks > 800) ? floppy_image::DSDD : floppy_image::SSDD);

		uint8_t sdata[512*12];
		desc_gcr_sector sectors[12];
		for(int track=0; track < 80; track++) {
			for(int head=0; head < ((blocks > 800) ? 2 : 1); head++) {
				int ns = 12 - (track/16);
				read_at(io, pos_data, sdata, 512*ns); // FIXME: check for errors and premature EOF
				pos_data += 512*ns;

				int si = 0;
				for(int i=0; i<ns; i++) {
					sectors[si].track = track;
					sectors[si].head = head;
					sectors[si].sector = i;
					sectors[si].info = (blocks > 800) ? 0x22 : 0x02;
					sectors[si].tag = nullptr;
					sectors[si].data = sdata + 512*i;
					si = (si + 2) % ns;
					if(si == 0)
						si++;
				}
				build_mac_track_gcr(track, head, image, sectors);
			}
		}
	}
	return true;
}

bool apple_2mg_format::save(util::random_read_write &io, const std::vector<uint32_t> &variants, const floppy_image &image) const
{
	int g_tracks, g_heads;
	image.get_actual_geometry(g_tracks, g_heads);

	uint8_t header[0x40];
	int pos_data = 0x40;

	memset(header, 0, sizeof(header));
	// file ID
	header[0] = '2'; header[1] = 'I'; header[2] = 'M'; header[3] = 'G';
	// creator program
	header[4] = 'M'; header[5] = 'A'; header[6] = 'M'; header[7] = 'E';
	// header size
	header[8] = 0x40;
	// version
	header[0xa] = 1;
	// offset to sector data
	header[0x18] = 0x40;
	if(image.get_form_factor() == floppy_image::FF_525) {
		// flags
		header[0xc] = 0;    // DOS sector order
		// number of ProDOS blocks
		put_u32le(&header[0x14], 280);
		// bytes of disk data
		put_u32le(&header[0x1c], 143360);

		uint8_t vl;
		for(int track=0; track < 35; track++) {
			auto buf = generate_bitstream_from_track(track, 0, 3915, image);
			auto sectors = extract_sectors_from_track_apple_16sect_gcr6(buf, vl);
			if(vl != 0xfe && header[0x11] == 0) {
				header[0x10] = vl;
				header[0x11] = 1;
			}
			for(int si : {0, 13, 11, 9, 7, 5, 3, 1, 14, 12, 10, 8, 6, 4, 2, 15}) {
				auto &sdata = sectors[si];
				sdata.resize(256);
				write_at(io, pos_data, &sdata[0], 256); // FIXME: check for errors
				pos_data += 256;
			}
		}

		write_at(io, 0, header, 0x40); // FIXME: check for errors
	} else {
		// flags
		header[0xc] = 1;    // ProDOS sector order
		// number of ProDOS blocks
		put_u32le(&header[0x14], 800 * g_heads);
		// bytes of disk data
		put_u32le(&header[0x1c], 409600 * g_heads);
		write_at(io, 0, header, 0x40); // FIXME: check for errors

		for(int track=0; track < 80; track++) {
			for(int head=0; head < g_heads; head++) {
				auto sectors = extract_sectors_from_track_mac_gcr6(head, track, image);
				for(unsigned int i=0; i < sectors.size(); i++) {
					auto &sdata = sectors[i];
					sdata.resize(512+12);
					write_at(io, pos_data, &sdata[12], 512); // FIXME: check for errors
					pos_data += 512;
				}
			}
		}
	}

	return true;
}

const apple_2mg_format FLOPPY_APPLE_2MG_FORMAT;
