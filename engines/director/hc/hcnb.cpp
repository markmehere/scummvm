/* Copyright (C) 2003-2015 LiveCode Ltd.

This file is part of LiveCode.

LiveCode is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License v3 as published by the Free
Software Foundation.

LiveCode is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
for more details.

You should have received a copy of the GNU General Public License
along with LiveCode.  If not see <http://www.gnu.org/licenses/>.  */

/* Modified from LiveCode Community. This copy, OpenXTalk-Beyond's
   (https://github.com/SethMorrowSoftware/OpenXTalk-Beyond), has changes by
   Seth Morrow (2026); its Git history and CHANGELOG.md say what changed. */

#include "globdefs.h"
#include "filedefs.h"
#include "objdefs.h"
#include "mcio.h"

#include "hcnb.h"
#include "font-core.h"
#include "hcnotes.h"
#include "hcpict.h"

#include "osspec.h"
#include "sysdefs.h"
#include "util-core.h"
#include "common/debug.h"

static uint32 maxid;
// The HyperCard instruments (hcnotes.h) the stack's scripts name, a bit
// each, gathered by convert_script
static uint32_t s_hc_instruments;
static uint32 version;

static uint16 iconx, icony;
static uint16 cursorx, cursory;
MCStringRef MChcstat;

static const uint16 hc_icons[HC_NICONS] =
    {
        24694, 2002, 1000, 1001, 1002, 1003,
        1004, 1005, 1006, 1007, 1008, 1019, 26884, 18814, 27056, 15420,
        16560, 6720, 16692, 3584, 24317, 29903, 1014, 1013, 1012, 29019,
        2730, 30557, 26865, 9301, 27009, 2162, 32488, 2335, 5472, 766, 902,
        26425, 29114, 4895, 6724, 21449, 24830, 17779, 8419, 7417, 26020,
        15279, 19381, 22308, 14953, 6464, 6179, 3835, 29484, 9120, 19162,
        1016, 32650, 1011, 11045, 20098, 21700, 20689, 21847, 1017, 10610,
        20696, 17481, 3430, 11645, 4432, 20965, 17357, 21209, 8961, 22855,
        4263, 15972, 20186, 32670, 26635, 25002, 32462, 21060, 2507, 31685,
        1020, 23078, 19678, 2478, 14767, 1018, 1015, 1009, 8538, 9761, 7012,
        13149, 16344, 17343, 12195, 28023, 28024, 28022, 18222, 18223, 290,
        25309, 24753, 21437, 31885, 29589, 16735, 21711, 17214, 6544, 11260,
        7142, 18607, 21573, 21574, 21575, 21576, 24694, 6560, 6491, 12722,
        24081, 27328, 22978, 15993, 2181, 13744, 13745, 8323, 10935, 17838,
        17896, 17890, 17937, 23613, 8348, 8347, 8979, 8964, 8980, 6044,
        6043, 28811, 28810, 8350, 8349, 23717, 23718, 29654, 27774, 3071,
        3358, 27969, 9104, 10181, 12411, 19638, 17264, 11714, 17169, 3333,
        11216, 16321, 2101, 2102, 2103, 2104, 2105, 2106, 26665, 49012,
        59013, 49014, 49044, 49045, 49046, 49047, 49048, 49049, 49056,
        49124, 65535, 1, 2, 59457 };

static const uint16 mc_icons[HC_NICONS] =
    {
        330, 361, 344, 344, 379, 379, 342, 343,
        359, 335, 336, 359, 379, 339, 356, 320, 321, 396, 325, 324, 319,
        322, 320, 321, 396, 325, 324, 319, 322, 320, 321, 396, 325, 324,
        319, 322, 320, 321, 396, 325, 324, 319, 322, 367, 368, 396, 365,
        366, 367, 368, 396, 601, 602, 601, 602, 601, 602, 601, 602, 351,
        352, 350, 353, 352, 353, 387, 388, 387, 345, 345, 346, 337, 369,
        369, 338, 338, 338, 338, 337, 348, 344, 330, 330, 330, 361, 361,
        361, 361, 330, 362, 363, 364, 370, 328, 354, 378, 370, 358, 330,
        395, 380, 342, 360, 360, 360, 358, 358, 395, 383, 339, 371, 343,
        330, 357, 344, 356, 605, 606, 395, 389, 805, 806, 807, 808, 361,
        384, 389, 338, 341, 350, 350, 350, 353, 352, 352, 352, 352, 387,
        388, 387, 387, 388, 321, 320, 368, 367, 361, 321, 320, 368, 367,
        368, 367, 368, 367, 378, 370, 304, 385, 368, 368, 348, 361, 361,
        330, 330, 330, 330, 330, 330, 372, 373, 374, 375, 376, 377, 394,
        386, 394, 386, 394, 394, 393, 392, 391, 390, 339, 348, 605, 604,
        331, 349 };

void hcstat_append(const char *msg, ...)
{
	// Build the new message string (msg is printf format string)
	va_list t_args;
	va_start(t_args, msg);
	MCAutoStringRef t_new_line;
	/* UNCHECKED */ MCStringFormatV(&t_new_line, msg, t_args);
	va_end(t_args);

	// Turn the current MChcstat stringref into a mutable stringref
	MCAutoStringRef t_mutable_hcstat;
	/* UNCHECKED */ MCStringMutableCopyAndRelease(MChcstat, &t_mutable_hcstat);

	// If the string isn't empty, it needs a return char
	if (!MCStringIsEmpty(*t_mutable_hcstat))
		/* UNCHECKED */ MCStringAppendChar(*t_mutable_hcstat, '\n');

	// Append the new line
	/* UNCHECKED */ MCStringAppend(*t_mutable_hcstat, *t_new_line);

	// We've released the previous MChcstat var above so just copy as immutable into MChcstat.
	/* UNCHECKED */ MCStringCopy(*t_mutable_hcstat, MChcstat);
}

static uint32_t MCHCBitmapStride(uint32_t p_width)
{
	// rows are padded to a multiple of 4 bytes
	return ((p_width + 31) & ~0x1F ) / 8;
}

// Big-endian reads that leave the block in place: the parsers below used to
// swap fields in the block itself, which made reading a field twice (or
// reading the size of a record another parser had swapped) depend on the
// order the parsers ran in.
static uint16 hc_get_uint2(const char *p_ptr)
{
	const uint8 *t_ptr = (const uint8 *)p_ptr;
	return uint16((t_ptr[0] << 8) | t_ptr[1]);
}

static int16 hc_get_int2(const char *p_ptr)
{
	return int16(hc_get_uint2(p_ptr));
}

static uint32 hc_get_uint4(const char *p_ptr)
{
	const uint8 *t_ptr = (const uint8 *)p_ptr;
	return (uint32(t_ptr[0]) << 24) | (uint32(t_ptr[1]) << 16) | (uint32(t_ptr[2]) << 8) | uint32(t_ptr[3]);
}

// Every block is read into a buffer with this many zero bytes after it, so
// that the name and script strings at the end of a block are always
// terminated and a short fixed-size header near its end reads zeros rather
// than whatever follows in memory.
#define HC_BLOCK_PADDING 64

// XOR each bit of a row with the bit p_distance bits to its left, from left
// to right, so that each result feeds the next (the "dh" step of the bitmap
// format: p_distance is 1, 2, 8 or 16).
static void hcbitmap_apply_dh(uint8 *p_row, uint32_t p_stride, uint32_t p_distance)
{
	uint32_t t_bits = p_stride * 8;
	for (uint32_t k = p_distance ; k < t_bits ; k++)
	{
		uint32_t s = k - p_distance;
		if (p_row[s >> 3] & (0x80 >> (s & 7)))
			p_row[k >> 3] ^= (0x80 >> (k & 7));
	}
}

// Decode one plane (image or mask) of a BMAP block: Bill Atkinson's
// "WOBA" compression, as documented by the HyperCard format notes of
// Rebecca Bettencourt and implemented by HyperCardPreview and stackimport.
// p_top is the plane's top edge on the card: the pattern rows of opcodes
// 0x83 and 0x84 are indexed by the card row, not the plane's.
// IM-2014-04-08: [[ Bug 12101 ]] Modify to return decoded bitmap data directly
static bool convert_hcbitmap_data(const uint8 *sptr, uint32 p_length, uint16 width, uint16 height, int16 p_top, uint8_t *&r_bitmapdata)
{
	uint8_t *t_data;
	uint32_t t_stride;

	t_stride = MCHCBitmapStride(width);

	if (!MCMemoryNewArray(t_stride * height + 1, t_data))
		return false;

	r_bitmapdata = t_data;

	if (t_stride == 0)
		return true;

	const uint8 *startptr = sptr;
	const uint8 *eptr = sptr + p_length;

	// The pattern bytes start as a 50% grey, for each decode.
	uint8 t_patterns[8] = {0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55};
	uint32_t dh = 0;
	uint32_t dv = 0;
	uint32_t y = 0;
	while (y < height)
	{
		uint8 *t_row = t_data + y * t_stride;
		uint32_t x = 0;
		uint32_t t_repeat = 1;
		bool t_whole_rows = false;
		while (x < t_stride && !t_whole_rows)
		{
			if (sptr >= eptr)
			{
				hcstat_append("Error: ran out of bitmap data at offset %d, line %d",
				              (int)(sptr - startptr), (int)y);
				return true;
			}
			uint8 opcode = *sptr++;
			if (opcode < 0x80)
			{
				// z zero bytes followed by d data bytes
				uint32_t t_zeros = opcode & 0x0F;
				uint32_t t_bytes = opcode >> 4;
				if ((uint32_t)(eptr - sptr) < t_bytes)
					t_bytes = (uint32_t)(eptr - sptr);
				while (t_repeat--)
				{
					x += t_zeros;
					for (uint32_t i = 0 ; i < t_bytes ; i++, x++)
						if (x < t_stride)
							t_row[x] = sptr[i];
				}
				sptr += t_bytes;
				t_repeat = 1;
			}
			else if (opcode >= 0xA0 && opcode < 0xC0)
				t_repeat = opcode & 0x1F;
			else if (opcode >= 0xC0 && opcode < 0xE0)
			{
				// (opcode & 0x1F) * 8 data bytes
				uint32_t t_bytes = (opcode & 0x1F) << 3;
				if ((uint32_t)(eptr - sptr) < t_bytes)
					t_bytes = (uint32_t)(eptr - sptr);
				while (t_repeat--)
					for (uint32_t i = 0 ; i < t_bytes ; i++, x++)
						if (x < t_stride)
							t_row[x] = sptr[i];
				sptr += t_bytes;
				t_repeat = 1;
			}
			else if (opcode >= 0xE0)
			{
				// (opcode & 0x1F) * 16 zero bytes
				x += ((opcode & 0x1F) << 4) * t_repeat;
				t_repeat = 1;
			}
			else if (opcode >= 0x88 && opcode <= 0x8F)
			{
				static const uint8 s_dh[8] = {16, 0, 0, 0, 1, 1, 2, 8};
				static const uint8 s_dv[8] = {0, 0, 1, 2, 0, 1, 2, 0};
				dh = s_dh[opcode - 0x88];
				dv = s_dv[opcode - 0x88];
			}
			else if (opcode <= 0x86)
			{
				// Whole rows, repeated t_repeat times: these are stored as
				// they are, with no dh or dv step.
				uint8 t_value = 0;
				if (opcode == 0x83)
				{
					if (sptr >= eptr)
						return true;
					t_value = *sptr++;
					t_patterns[(p_top + y) & 7] = t_value;
				}
				if (opcode == 0x80 && (uint32_t)(eptr - sptr) < t_stride)
				{
					hcstat_append("Error: ran out of bitmap data at offset %d, line %d",
					              (int)(sptr - startptr), (int)y);
					return true;
				}
				while (t_repeat-- && y < height)
				{
					t_row = t_data + y * t_stride;
					switch (opcode)
					{
					case 0x80:
						memcpy(t_row, sptr, t_stride);
						break;
					case 0x81:
						break;
					case 0x82:
						memset(t_row, 0xFF, t_stride);
						break;
					case 0x83:
						memset(t_row, t_value, t_stride);
						break;
					case 0x84:
						memset(t_row, t_patterns[(p_top + y) & 7], t_stride);
						break;
					case 0x85:
						if (y >= 1)
							memcpy(t_row, t_row - t_stride, t_stride);
						break;
					case 0x86:
						if (y >= 2)
							memcpy(t_row, t_row - 2 * t_stride, t_stride);
						break;
					}
					y++;
				}
				if (opcode == 0x80)
					sptr += t_stride;
				t_whole_rows = true;
			}
			else
			{
				// 0x87 and 0x90-0x9F are not opcodes: the data is over.
				hcstat_append("Unknown BMAP opcode %x at offset %d, line %d",
				              opcode, (int)(sptr - startptr), (int)y);
				return true;
			}
		}
		if (t_whole_rows)
			continue;

		if (dh != 0)
			hcbitmap_apply_dh(t_row, t_stride, dh);
		if (dv != 0 && y >= dv)
		{
			const uint8 *t_above = t_row - dv * t_stride;
			for (uint32_t i = 0 ; i < t_stride ; i++)
				t_row[i] ^= t_above[i];
		}
		y++;
	}
	return true;
}

static const char *convert_font(char *sptr)
{
	return sptr;  // pass font names directly through: will be ugly on Windows systems!
}

static uint16 convert_style(uint16 istyle)
{
	uint16 ostyle = FA_DEFAULT_STYLE;
	if (istyle != 0xFFFF)
	{
		if (istyle & HC_TSTYLE_BOLD)
			ostyle = (FE_NORMAL << 4) + MCFW_BOLD;
		if (istyle & HC_TSTYLE_ITALIC)
			ostyle |= FA_ITALIC;
		if (istyle & HC_TSTYLE_UNDERLINE)
			ostyle |= FA_UNDERLINE;
		if (istyle & HC_TSTYLE_GROUP)
			ostyle |= FA_LINK;
	}
	return ostyle;
}

// HyperCard's text, names and scripts are MacRoman. convert_string and
// convert_script keep them MacRoman (with line ends and HyperTalk's
// operators changed), and hc_string and hc_name decode them, so each comes
// in as the character HyperCard showed on every platform. (Off the Mac the
// importer used to translate the bytes with MCisotranslations, which goes
// from native to MacRoman, the wrong way, so a curly quote came in as "n"
// with a tilde; Windows-1252 and ISO 8859-1, the native encodings there,
// have no place for some MacRoman characters at all.) One MacRoman byte
// is one character, so the offsets of style runs stay right.
// (libfoundation decodes kMCStringEncodingMacRoman only on the Mac, so the
// importer has its own table: the upper half of MacRoman, as Apple's
// ROMAN.TXT maps it and libfoundation's MacRoman table does.)
#ifndef _MACOSX
static const unichar_t kHcMacRomanUpper[128] =
{
	0x00c4, 0x00c5, 0x00c7, 0x00c9, 0x00d1, 0x00d6, 0x00dc, 0x00e1, 0x00e0, 0x00e2, 0x00e4, 0x00e3,
	0x00e5, 0x00e7, 0x00e9, 0x00e8, 0x00ea, 0x00eb, 0x00ed, 0x00ec, 0x00ee, 0x00ef, 0x00f1, 0x00f3,
	0x00f2, 0x00f4, 0x00f6, 0x00f5, 0x00fa, 0x00f9, 0x00fb, 0x00fc, 0x2020, 0x00b0, 0x00a2, 0x00a3,
	0x00a7, 0x2022, 0x00b6, 0x00df, 0x00ae, 0x00a9, 0x2122, 0x00b4, 0x00a8, 0x2260, 0x00c6, 0x00d8,
	0x221e, 0x00b1, 0x2264, 0x2265, 0x00a5, 0x00b5, 0x2202, 0x2211, 0x220f, 0x03c0, 0x222b, 0x00aa,
	0x00ba, 0x03a9, 0x00e6, 0x00f8, 0x00bf, 0x00a1, 0x00ac, 0x221a, 0x0192, 0x2248, 0x2206, 0x00ab,
	0x00bb, 0x2026, 0x00a0, 0x00c0, 0x00c3, 0x00d5, 0x0152, 0x0153, 0x2013, 0x2014, 0x201c, 0x201d,
	0x2018, 0x2019, 0x00f7, 0x25ca, 0x00ff, 0x0178, 0x2044, 0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02,
	0x2021, 0x00b7, 0x201a, 0x201e, 0x2030, 0x00c2, 0x00ca, 0x00c1, 0x00cb, 0x00c8, 0x00cd, 0x00ce,
	0x00cf, 0x00cc, 0x00d3, 0x00d4, 0xf8ff, 0x00d2, 0x00da, 0x00db, 0x00d9, 0x0131, 0x02c6, 0x02dc,
	0x00af, 0x02d8, 0x02d9, 0x02da, 0x00b8, 0x02dd, 0x02db, 0x02c7
};
#endif

static bool hc_string(const char *p_macroman, uindex_t p_length, MCStringRef &r_string)
{
#ifdef _MACOSX
	// MacRoman is native: as before
	return MCStringCreateWithNativeChars((const char_t *)p_macroman, p_length, r_string);
#else
	MCAutoArray<unichar_t> t_chars;
	if (!t_chars.New(p_length))
		return false;
	for (uindex_t i = 0; i < p_length; i++)
	{
		uint8 t_byte = (uint8)p_macroman[i];
		t_chars[i] = t_byte < 0x80 ? (unichar_t)t_byte : kHcMacRomanUpper[t_byte - 0x80];
	}
	return MCStringCreateWithChars(t_chars.Ptr(), p_length, r_string);
#endif
}

static bool hc_string(const char *p_macroman, MCStringRef &r_string)
{
	return hc_string(p_macroman, strlen(p_macroman), r_string);
}

static void hc_setname(MCObject *p_object, const char *p_macroman)
{
	MCAutoStringRef t_string;
	MCNewAutoNameRef t_name;
	if (hc_string(p_macroman, &t_string) && MCNameCreate(*t_string, &t_name))
		p_object->setname(*t_name);
}

static char *convert_string(const char *string)
{
	const uint8 *sptr = (const uint8 *)string;
	char *newstring = new (nothrow) char[strlen(string) + 1];
	uint8 *dptr = (uint8 *)newstring;
	while (*sptr)
	{
		if (*sptr == 0x0D)
			*dptr = '\n';
		else
			*dptr = *sptr;

		dptr++;
		sptr++;
	}
	*dptr = *sptr;
	return newstring;
}

static char *convert_script(const char *string)
{
	if (!*string)
		return NULL;
	s_hc_instruments |= MCHcInstrumentsNamedIn(string);

	const uint8 *sptr = (const uint8 *)string;
	uint16 conversions = 0;
	uint16 length = 0;

	while (*sptr)
	{
		switch (*sptr)
		{
		case 0xB2:
		case 0xB3:
		case 0xAD:
			conversions++;
			break;
		default:
			break;
		}
		length++;
		sptr++;
	}
	sptr = (const uint8 *)string;
	char *newstring = new (nothrow) char[length + conversions + 1];
	uint8 *dptr = (uint8 *)newstring;
	while (*sptr)
	{
		switch (*sptr)
		{
		case 0x0D:
			*dptr = '\n';
			break;
		case 0xC2:
			*dptr = '\\';
			break;
		case 0xB2:
			*dptr++ = '<';
			*dptr = '=';
			break;
		case 0xB3:
			*dptr++ = '>';
			*dptr = '=';
			break;
		case 0xAD:
			*dptr++ = '<';
			*dptr = '>';
			break;
		default:
			*dptr = *sptr;

			break;
		}
		dptr++;
		sptr++;
	}
	*dptr = *sptr;
	return newstring;
}

// Read the name and the script that end a part, card or background record:
// the name, its terminating zero, (for a part) one more byte, then the
// script. Both are bounded by p_avail, the bytes left in the record, and
// the name is converted from MacRoman as the text and scripts are.
static void hc_read_name_and_script(const char *sptr, uint32 p_avail, uint32 p_gap, char *&r_name, char *&r_script)
{
	r_name = NULL;
	r_script = NULL;
	uint32 t_name_length = 0;
	while (t_name_length < p_avail && sptr[t_name_length] != '\0')
		t_name_length++;
	if (t_name_length != 0)
	{
		char *t_name = new (nothrow) char[t_name_length + 1];
		memcpy(t_name, sptr, t_name_length);
		t_name[t_name_length] = '\0';
		r_name = convert_string(t_name);
		delete[] t_name;
	}
	uint32 t_script_offset = t_name_length + p_gap;
	if (t_script_offset >= p_avail)
		return;
	uint32 t_script_length = 0;
	while (t_script_offset + t_script_length < p_avail && sptr[t_script_offset + t_script_length] != '\0')
		t_script_length++;
	char *t_script = new (nothrow) char[t_script_length + 1];
	memcpy(t_script, &sptr[t_script_offset], t_script_length);
	t_script[t_script_length] = '\0';
	r_script = convert_script(t_script);
	delete[] t_script;
}

// Read a part's rectangle (top, left, bottom, right at offset 6).
static MCRectangle hc_read_part_rect(const char *sptr)
{
	MCRectangle t_rect;
	int32 t_top = hc_get_int2(&sptr[6]);
	int32 t_left = hc_get_int2(&sptr[8]);
	int32 t_bottom = hc_get_int2(&sptr[10]);
	int32 t_right = hc_get_int2(&sptr[12]);
	t_rect.x = t_left;
	t_rect.y = t_top;
	t_rect.width = MCU_max(t_right - t_left + 1, 0);
	t_rect.height = MCU_max(t_bottom - t_top + 1, 0);
	return t_rect;
}

static MCHcfield *findfield(MCHcfield *flist, uint16 fid)
{
	if (flist != NULL)
	{
		MCHcfield *fptr = flist;
		do
		{
			if (fptr->id == fid)
				return fptr;
			fptr = (MCHcfield *)fptr->next();
		}
		while (fptr != flist);
	}
	return NULL;
}

static MCHcbutton *findbutton(MCHcbutton *blist, uint16 bid)
{
	if (blist != NULL)
	{
		MCHcbutton *bptr = blist;
		do
		{
			if (bptr->id == bid)
				return bptr;
			bptr = (MCHcbutton *)bptr->next();
		}
		while (bptr != blist);
	}
	return NULL;
}

MCHcsnd::MCHcsnd()
{
    m_name = MCValueRetain(kMCEmptyName);
	data = NULL;
	size = 0;
	rate = 0;
	channels = 1;
	width = 1;
	refusal = NULL;
}

MCHcsnd::~MCHcsnd()
{
    MCValueRelease(m_name);
	if (data != NULL)
		delete[] data;
}

// IMA 4:1 ADPCM, as QuickTime and the Sound Manager store it ('ima4'): a
// packet of 34 bytes per channel holds 64 samples, the first two bytes the
// predictor (top 9 bits) and the step index (low 7 bits), then the
// samples' 4-bit codes, low nibble first. The tables are the IMA's
// (Recommended Practices for Enhancing Digital Audio Compatibility in
// Multimedia Systems, 1992).
static const int16_t kHcImaSteps[89] =
{
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
	253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
	3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
	11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767
};
static const int8_t kHcImaIndexes[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

// Decode p_packets packets per channel from p_src into big-endian 16-bit
// samples, interleaved, at r_dst (64 * p_packets * p_channels samples).
static void hc_decode_ima4(const uint8 *p_src, uint32 p_packets, uint16 p_channels, uint8 *r_dst)
{
	for (uint32 p = 0 ; p < p_packets ; p++)
		for (uint16 c = 0 ; c < p_channels ; c++)
		{
			const uint8 *t_packet = p_src + (p * p_channels + c) * 34;
			int32_t t_predictor = (int16_t)(((t_packet[0] << 8) | t_packet[1]) & 0xFF80);
			int32_t t_index = t_packet[1] & 0x7F;
			if (t_index > 88)
				t_index = 88;
			for (uint32 n = 0 ; n < 64 ; n++)
			{
				uint8 t_code = t_packet[2 + n / 2];
				t_code = (n & 1) ? (t_code >> 4) : (t_code & 0x0F);
				int32_t t_step = kHcImaSteps[t_index];
				int32_t t_diff = t_step >> 3;
				if (t_code & 4)
					t_diff += t_step;
				if (t_code & 2)
					t_diff += t_step >> 1;
				if (t_code & 1)
					t_diff += t_step >> 2;
				t_predictor += (t_code & 8) ? -t_diff : t_diff;
				t_predictor = MCU_max((int32_t)-32768, MCU_min(t_predictor, (int32_t)32767));
				t_index = MCU_max((int32_t)0, MCU_min(t_index + kHcImaIndexes[t_code & 7], (int32_t)88));
				uint8 *t_out = r_dst + ((p * 64 + n) * p_channels + c) * 2;
				t_out[0] = (uint8)((t_predictor >> 8) & 0xFF);
				t_out[1] = (uint8)(t_predictor & 0xFF);
			}
		}
}

// A 'snd ' resource is format 1 (a list of synthesizers, then commands) or
// format 2 (commands only). Its first command is a bufferCmd whose second
// parameter is the offset of the sound header. Three headers (Inside
// Macintosh: Sound, 2-104 to 2-111): the standard header (encode 0, 8-bit
// mono, the only one imported before), the extended header (encode 0xFF:
// 8 or 16 bits, one or two channels) and the compressed header (encode
// 0xFE: IMA 4:1 is imported; MACE 3:1 and 6:1 are not yet, and are logged).
bool MCHcsnd::import(uint32 inid, MCNameRef inname, char *sptr, uint32 p_length)
{
	id = inid;
	maxid = MCU_max((uint32)id, maxid);
    MCValueAssign(m_name, inname);
	if (p_length < 4)
		return False;
	uint16 type = hc_get_uint2(sptr);
	uint32 t_commands;
	if (type == 1)
		t_commands = 4 + hc_get_uint2(&sptr[2]) * 6;
	else if (type == 2)
		t_commands = 4;
	else
		return False;
	// the number of commands, then the first command: cmd, param1, param2
	if (t_commands + 10 > p_length || hc_get_uint2(&sptr[t_commands]) == 0)
		return False;
	uint32 hsize = hc_get_uint4(&sptr[t_commands + 6]);
	// OXT-Beyond: some sounds start with a nullCmd before the bufferCmd
	// (SoundEdit's, its param1 'ST'); the header is then the param2 of the
	// first soundCmd or bufferCmd (0x50, 0x51; the high bit says param2 is
	// an offset). With none of those, the first command's, as before.
	uint16 t_count = hc_get_uint2(&sptr[t_commands]);
	for (uint32 i = 0; i < t_count && t_commands + 10 + i * 8 <= p_length; i++)
	{
		uint16 t_cmd = hc_get_uint2(&sptr[t_commands + 2 + i * 8]) & 0x7FFF;
		if (t_cmd == 0x50 || t_cmd == 0x51)
		{
			hsize = hc_get_uint4(&sptr[t_commands + 6 + i * 8]);
			break;
		}
	}
	if (hsize > p_length || p_length - hsize < 22)
		return False;
	uint8 t_encode = (uint8)sptr[hsize + 20];
	if (t_encode == 0xFF || t_encode == 0xFE)
		return importextended(sptr, p_length, hsize, t_encode);
	if (t_encode != 0)
	{
		refusal = "an unknown sound header";
		return False;
	}
	size = hc_get_uint4(&sptr[hsize + 4]);
	rate = hc_get_uint2(&sptr[hsize + 8]);
	uint8 t_base = (uint8)sptr[hsize + 21];
	if (t_base == 0)
		t_base = 0x3C;
	real8 baserate = (real8)((int)t_base - 0x3C);
	if (size > p_length - hsize - 22)
		size = p_length - hsize - 22;
	rate = (uint16)((real8)rate / pow(1.05946309434, baserate));
	data = new (nothrow) int8[size];
	if (data == NULL)
		return False;
	memcpy(data, sptr + hsize + 22, size);
	uint8 *dptr = (uint8 *)data;
	uint32 i = size;
	while (i--)
		*dptr++ -= 128;
	return True;
}

// The extended and compressed headers: 64 bytes, then the samples.
bool MCHcsnd::importextended(const char *sptr, uint32 p_length, uint32 hsize, uint8 p_encode)
{
	if (p_length - hsize < 64)
	{
		refusal = "a short sound header";
		return False;
	}
	uint32 t_channels = hc_get_uint4(&sptr[hsize + 4]);
	uint32 t_frames = hc_get_uint4(&sptr[hsize + 22]);
	rate = hc_get_uint2(&sptr[hsize + 8]);
	uint8 t_base = (uint8)sptr[hsize + 21];
	if (t_base == 0)
		t_base = 0x3C;
	rate = (uint16)((real8)rate / pow(1.05946309434, (real8)((int)t_base - 0x3C)));
	if (t_channels != 1 && t_channels != 2)
	{
		refusal = "more than two channels";
		return False;
	}
	channels = (uint16)t_channels;
	const uint8 *t_samples = (const uint8 *)sptr + hsize + 64;
	uint32 t_avail = p_length - hsize - 64;
	if (p_encode == 0xFF)
	{
		uint16 t_bits = hc_get_uint2(&sptr[hsize + 48]);
		if (t_bits != 8 && t_bits != 16)
		{
			refusal = "a sample size other than 8 or 16 bits";
			return False;
		}
		width = t_bits / 8;
		uint32 t_frame_size = width * channels;
		if (t_frames > t_avail / t_frame_size)
			t_frames = t_avail / t_frame_size;
		size = t_frames * t_frame_size;
		data = new (nothrow) int8[size];
		if (data == NULL)
			return False;
		memcpy(data, t_samples, size);
		// 8-bit samples are unsigned, as the standard header's
		if (width == 1)
			for (uint32 i = 0 ; i < size ; i++)
				((uint8 *)data)[i] -= 128;
		return True;
	}
	// compressed: the format, or the compression id of older resources
	uint32 t_format = hc_get_uint4(&sptr[hsize + 40]);
	int16 t_compression = hc_get_int2(&sptr[hsize + 56]);
	if (t_format == 0x696D6134 /* ima4 */)
	{
		uint32 t_packets = t_avail / (34 * channels);
		if (t_frames != 0 && t_frames < t_packets)
			t_packets = t_frames;
		if (t_packets == 0)
		{
			refusal = "no samples";
			return False;
		}
		width = 2;
		size = t_packets * 64 * channels * 2;
		data = new (nothrow) int8[size];
		if (data == NULL)
			return False;
		hc_decode_ima4(t_samples, t_packets, channels, (uint8 *)data);
		return True;
	}
	if (t_format == 0x4D414333 /* MAC3 */ || t_compression == 3)
		refusal = "MACE 3:1 compression";
	else if (t_format == 0x4D414336 /* MAC6 */ || t_compression == 4)
		refusal = "MACE 6:1 compression";
	else
		refusal = "an unknown compression";
	return False;
}

MCHctext::MCHctext()
{
	card = False;
	atts = NULL;
	nruns = 0;
	string = NULL;
}

MCHctext::~MCHctext()
{
	delete[] atts;
	delete[] string;
}

// Parse one content record of a card or background block, given the bytes
// left in the block, and return the record's length in r_length.
IO_stat MCHctext::parse(char *sptr, uint32 p_avail, uint32 &r_length)
{
	if (p_avail < 2)
		return IO_ERROR;
	int16 fid = hc_get_int2(sptr);
	if (fid < 0)
	{
		card = True;
		id = -fid;
	}
	else
		id = fid;
	if (version == 1)
	{
		string = convert_string(&sptr[2]);
		r_length = MCU_min((uint32)strlen(&sptr[2]) + 3, p_avail);
	}
	else
	{
		if (p_avail < 4)
			return IO_ERROR;
		uint32 tsize = hc_get_uint2(&sptr[2]);
		r_length = MCU_min(((tsize + 1) & ~0x01) + 4, p_avail);
		if (tsize > p_avail - 4)
			tsize = p_avail - 4;
		uint32 offset;
		uint8 *uint1ptr = (uint8 *)sptr;
		if (tsize != 0 && uint1ptr[4] & 0x80)
		{
			uint32 natts = 0;
			if (tsize >= 2)
				natts = hc_get_uint2(&sptr[4]) & 0x7FFF;
			if (natts < 2 || natts > tsize)
			{
				hcstat_append("Error: bad text style length %d in part %d", (int)natts, (int)id);
				natts = tsize;
			}
			tsize -= natts;
			offset = natts + 4;
			// The style length counts its own 2 bytes and 4 for each run.
			// A bad one is replaced by tsize above, which can be 1: that
			// holds no run, where (1 >> 1) - 1 wrapped to 0xFFFFFFFF, an
			// empty array was made and the loop wrote past it (a damaged
			// stack crashed the import).
			natts = natts >= 2 ? (natts >> 1) - 1 : 0;
			if (natts != 0)
			{
				atts = new (nothrow) uint16[natts + 1];
				uint16 i;
				for (i = 0 ; i < natts ; i++)
					atts[i] = hc_get_uint2(&sptr[6 + i * 2]);
				atts[natts] = tsize;
				nruns = natts / 2;
			}
		}
		else
		{
			if (tsize != 0)
				tsize--;
			offset = 5;
		}
		char *newstring = new (nothrow) char[tsize + 1];
		strncpy(newstring, &sptr[offset], tsize);
		newstring[tsize] = '\0';
		string = convert_string(newstring);
		delete[] newstring;
	}
	return IO_NORMAL;
}

MCHcfield::MCHcfield()
{
	name = NULL;
	script = NULL;
	text = NULL;
}

MCHcfield::~MCHcfield()
{
	delete[] name;
	delete[] script;
	while (text != NULL)
	{
		MCHctext *tptr = text->remove
		                 (text);
		delete tptr;
	}
}

IO_stat MCHcfield::parse(char *sptr, uint32 p_size)
{
	if (p_size < 30)
		return IO_ERROR;
	id = hc_get_uint2(&sptr[2]);
	rect = hc_read_part_rect(sptr);
	atts = (uint16(uint8(sptr[5])) << 8) | uint8(sptr[14]);
	style = uint8(sptr[15]);
	tfont = hc_get_uint2(&sptr[22]);
	tsize = hc_get_uint2(&sptr[24]);
	hctstyle = hc_get_uint2(&sptr[26]);
	tstyle = convert_style(hctstyle);
	talign = uint8(sptr[21]);
	theight = hc_get_uint2(&sptr[28]);
	hc_read_name_and_script(&sptr[30], p_size - 30, 2, name, script);
	return IO_NORMAL;
}

MCHcbutton::MCHcbutton()
{
	name = NULL;
	script = NULL;
	origrect = kMCEmptyRectangle;
	origatts = 0;
	text = NULL;
}

MCHcbutton::~MCHcbutton()
{
	delete[] name;
	delete[] script;
	while (text != NULL)
	{
		MCHctext *tptr = text->remove
		                 (text);
		delete tptr;
	}
}

IO_stat MCHcbutton::parse(char *sptr, uint32 p_size)
{
	if (p_size < 30)
		return IO_ERROR;
	id = hc_get_uint2(&sptr[2]);
	rect = hc_read_part_rect(sptr);
	atts = (uint16(uint8(sptr[5])) << 8) | uint8(sptr[14]);
	style = uint8(sptr[15]);
	titlewidth = hc_get_uint2(&sptr[16]);
	icon = hc_get_uint2(&sptr[18]);
	tfont = hc_get_uint2(&sptr[22]);
	tsize = hc_get_uint2(&sptr[24]);
	hctstyle = hc_get_uint2(&sptr[26]);
	tstyle = convert_style(hctstyle);
	talign = uint8(sptr[21]);
	hc_read_name_and_script(&sptr[30], p_size - 30, 2, name, script);
	return IO_NORMAL;
}

MCHcbmap::MCHcbmap()
{
    m_name = MCValueRetain(kMCEmptyName);
	mask = nil;
	data = nil;
	visible = True;
	xhot = yhot = 1;
}

MCHcbmap::~MCHcbmap()
{
    MCValueRelease(m_name);
	if (data != nil)
		MCMemoryDeleteArray(data);
	if (mask != nil)
		MCMemoryDeleteArray(mask);
}

void MCHcbmap::setvisible(bool newvis)
{
	visible = newvis;
}

void MCHcbmap::icon(uint32 inid, MCNameRef inname, char *sptr, uint32 p_length)
{
	id = inid;
    MCValueAssign(m_name, inname);
	rect.x = iconx;
	rect.y = icony;
	iconx += 32;
	if (iconx >= 512)
	{
		iconx = 0;
		icony += 32;
	}
	rect.width = rect.height = 32;
	// IM-2014-04-08: [[ Bug 12101 ]] Copy raw bitmap to data
	/* UNCHECKED */ MCMemoryNewArray(128, data);
	if (data != nil)
		MCMemoryCopy(data, sptr, MCU_min(p_length, (uint32)128));
}

void MCHcbmap::cursor(uint32 inid, MCNameRef inname, char *sptr, uint32 p_length)
{
	id = inid;
    MCValueAssign(m_name, inname);
	rect.x = cursorx;
	rect.y = cursory;
	cursorx += 16;
	if (cursorx >= 512)
	{
		cursorx = 0;
		cursory += 16;
	}
	rect.width = rect.height = 16;
	mrect = rect;
	// A CURS resource is 68 bytes: the image, the mask, then the hot spot.
	char t_curs[68];
	memset(t_curs, 0, sizeof(t_curs));
	memcpy(t_curs, sptr, MCU_min(p_length, (uint32)sizeof(t_curs)));
	// IM-2014-04-08: [[ Bug 12101 ]] Copy raw bitmaps to data and mask
	// The cursor's rows are 2 bytes; the bitmaps here pad rows to 4.
	uint32_t t_stride = MCHCBitmapStride(16);
	/* UNCHECKED */ MCMemoryNewArray(t_stride * 16, data);
	/* UNCHECKED */ MCMemoryNewArray(t_stride * 16, mask);
	for (uint32_t y = 0 ; data != nil && mask != nil && y < 16 ; y++)
	{
		memcpy(&data[y * t_stride], &t_curs[y * 2], 2);
		memcpy(&mask[y * t_stride], &t_curs[32 + y * 2], 2);
	}
	xhot = hc_get_uint2(&t_curs[64]);
	yhot = hc_get_uint2(&t_curs[66]);
}

// Read a BMAP rectangle (top, left, bottom, right) as the 32-pixel aligned
// rectangle its bitmap is stored in.
static MCRectangle hc_read_bmap_rect(const char *sptr, MCRectangle &r_exact)
{
	int32 t_top = hc_get_int2(&sptr[0]);
	int32 t_left = hc_get_int2(&sptr[2]);
	int32 t_bottom = hc_get_int2(&sptr[4]);
	int32 t_right = hc_get_int2(&sptr[6]);
	r_exact.x = t_left;
	r_exact.y = t_top;
	r_exact.width = MCU_max(t_right - t_left, 0);
	r_exact.height = MCU_max(t_bottom - t_top, 0);
	MCRectangle t_rect;
	t_rect.x = t_left & 0xFFE0;
	t_rect.y = t_top;
	t_rect.width = MCU_max((t_right - t_rect.x + 31) & 0xFFE0, 0);
	t_rect.height = r_exact.height;
	return t_rect;
}

// Whether a BMAP's aligned rectangle (hc_read_bmap_rect) holds its exact
// one, as it always does unless the edges wrapped around the 16-bit
// coordinates. An empty exact rectangle holds nothing to check.
static bool hc_bmap_rect_holds(const MCRectangle &p_rect, const MCRectangle &p_exact)
{
	if (p_exact.width == 0 || p_exact.height == 0)
		return true;
	return int32_t(p_exact.x) >= int32_t(p_rect.x) &&
	       int32_t(p_exact.x) + int32_t(p_exact.width) <= int32_t(p_rect.x) + int32_t(p_rect.width);
}

IO_stat MCHcbmap::parse(char *sptr, uint32 p_size)
{
	// version 1 blocks have no filler after the id, so every field is 4
	// bytes earlier
	uint32 t_shift = version == 1 ? 4 : 0;
	if (p_size < 64 - t_shift)
		return IO_ERROR;
	id = hc_get_uint4(&sptr[8]);
	maxid = MCU_max(id, maxid);
	MCRectangle t_exact_mask, t_exact_rect;
	mrect = hc_read_bmap_rect(&sptr[32 - t_shift], t_exact_mask);
	rect = hc_read_bmap_rect(&sptr[40 - t_shift], t_exact_rect);
	// A rectangle on a card is far inside the 16-bit coordinates. One whose
	// aligned rectangle does not hold it wrapped around them, which only a
	// damaged block does: its planes would be filled and merged past the
	// memory made for them (a damaged stack crashed the import).
	if (!hc_bmap_rect_holds(mrect, t_exact_mask) || !hc_bmap_rect_holds(rect, t_exact_rect))
	{
		hcstat_append("Error: BMAP id %d has a damaged rectangle", (int)id);
		return IO_ERROR;
	}
	uint32 masksize = hc_get_uint4(&sptr[56 - t_shift]);
	uint32 datasize = hc_get_uint4(&sptr[60 - t_shift]);
	uint32 offset = 64 - t_shift;
	if (masksize > p_size - offset)
		masksize = p_size - offset;
	// IM-2014-04-08: [[ Bug 12101 ]] Decode bitmap to mask
	if (masksize != 0 && mrect.width != 0 && mrect.height != 0)
		/* UNCHECKED */ convert_hcbitmap_data((uint8 *)&sptr[offset], masksize, mrect.width, mrect.height, mrect.y, mask);
	else if (t_exact_mask.width != 0 && t_exact_mask.height != 0)
	{
		// A mask rectangle with no mask data is an opaque rectangle: the
		// white of the picture inside it hides what is behind it.
		uint32_t t_stride = MCHCBitmapStride(mrect.width);
		if (MCMemoryNewArray(t_stride * mrect.height, mask))
		{
			uint32_t t_from = t_exact_mask.x - mrect.x;
			uint32_t t_to = t_from + t_exact_mask.width;
			for (uint32_t y = 0 ; y < mrect.height ; y++)
				for (uint32_t x = t_from ; x < t_to ; x++)
					mask[y * t_stride + (x >> 3)] |= 0x80 >> (x & 7);
		}
	}
	offset += masksize;
	if (datasize > p_size - offset)
		datasize = p_size - offset;
	// IM-2014-04-08: [[ Bug 12101 ]] Decode bitmap to data
	if (rect.width != 0 && rect.height != 0)
		/* UNCHECKED */ convert_hcbitmap_data((uint8 *)&sptr[offset], datasize, rect.width, rect.height, rect.y, data);
	else if (mask != nil)
	{
		// a picture that is only white: no black pixels, in the mask's area
		rect = mrect;
		/* UNCHECKED */ MCMemoryNewArray(MCHCBitmapStride(rect.width) * rect.height, data);
	}
	return IO_NORMAL;
}

MCHcpict::MCHcpict()
{
	m_name = MCValueRetain(kMCEmptyName);
	id = 0;
	pixels = NULL;
	width = height = 0;
}

MCHcpict::~MCHcpict()
{
	MCValueRelease(m_name);
	delete[] pixels;
}

MCHcplte::MCHcplte()
{
	m_name = MCValueRetain(kMCEmptyName);
	id = 0;
	data = NULL;
	size = 0;
}

MCHcplte::~MCHcplte()
{
	MCValueRelease(m_name);
	delete[] data;
}

// The script of a palette substack. A click on one of its buttons does what
// HyperCard did: it records the button as the palette's hilited button
// (HyperCard's "the hilitedButton of window", which is the custom property
// uHCHilitedButton here: hilitedButton is a group property in this engine)
// and sends the button's message to the current card of the stack the
// palette belongs to. "the enabledButton_<n>" of the palette enables or
// disables its nth button.
static const char *kHcPaletteScript =
	"-- HyperCard palette (PLTE resource), made by the HyperCard importer\n"
	"on mouseUp\n"
	"   if word 1 of the name of the target is not \"button\" then pass mouseUp\n"
	"   local tMessage, tDefault\n"
	"   set the uHCHilitedButton of me to the number of the target\n"
	"   put the uHCMessage of the target into tMessage\n"
	"   if tMessage is empty then exit mouseUp\n"
	"   -- a command (put, go, set...) runs as if typed in the message box;\n"
	"   -- anything else is a message to the card\n"
	"   -- \"this card\" and \"this stack\" are the stack beneath the palette,\n"
	"   -- as in HyperCard, not the palette itself\n"
	"   if word 1 of tMessage is among the lines of the commandNames then\n"
	"      put the defaultStack into tDefault\n"
	"      set the defaultStack to the mainStack of me\n"
	"      do tMessage\n"
	"      -- (a one-line if here would take the else below as its own)\n"
	"      if there is a stack tDefault then\n"
	"         set the defaultStack to tDefault\n"
	"      end if\n"
	"   else\n"
	"      send tMessage to this card of stack (the mainStack of me)\n"
	"   end if\n"
	"end mouseUp\n";

MCHcaddcolor::MCHcaddcolor()
{
	id = 0;
	card = false;
	data = NULL;
	size = 0;
	layer = NULL;
	cptr = NULL;
	cafter = NULL;
	gptr = NULL;
	gafter = NULL;
}

MCHcaddcolor::~MCHcaddcolor()
{
	delete[] data;
	delete layer;
}

// Fill p_rect of an AddColor layer with a colour, with AddColor's bevel: a
// lighter top and left edge and a darker bottom and right one, p_bevel
// pixels wide
static void hc_addcolor_fill(uint32_t *p_pixels, uint32_t p_width, uint32_t p_height,
                             int32_t p_top, int32_t p_left, int32_t p_bottom, int32_t p_right,
                             int32_t p_bevel, const uint8 *p_rgb)
{
	uint32_t r = p_rgb[0], g = p_rgb[2], b = p_rgb[4];
	uint32_t t_colour = 0xFF000000 | (r << 16) | (g << 8) | b;
	uint32_t t_light = 0xFF000000 | ((r + (255 - r) / 2) << 16) | ((g + (255 - g) / 2) << 8) | (b + (255 - b) / 2);
	uint32_t t_dark = 0xFF000000 | ((r / 2) << 16) | ((g / 2) << 8) | (b / 2);
	if (p_bevel < 0 || p_bevel > 64)
		p_bevel = 0;
	for (int32_t y = MCU_max(p_top, 0) ; y < MCU_min(p_bottom, (int32_t)p_height) ; y++)
		for (int32_t x = MCU_max(p_left, 0) ; x < MCU_min(p_right, (int32_t)p_width) ; x++)
		{
			uint32_t t_pixel = t_colour;
			int32_t t_from_top = y - p_top, t_from_left = x - p_left;
			int32_t t_from_bottom = p_bottom - 1 - y, t_from_right = p_right - 1 - x;
			if (MCU_min(t_from_bottom, t_from_right) < p_bevel)
				t_pixel = t_dark;
			if (MCU_min(t_from_top, t_from_left) < p_bevel && MCU_min(t_from_top, t_from_left) <= MCU_min(t_from_bottom, t_from_right))
				t_pixel = t_light;
			p_pixels[y * p_width + x] = t_pixel;
		}
}

// Draw an HCcd or HCbg resource into a layer the size of the card. Each
// entry is a type byte (high bit set: hidden), then for a button (1) or a
// field (2) its id, the bevel and the colour as three 16-bit components;
// for a rectangle (3) the rectangle, the bevel and the colour; for a
// picture from a PICT resource (4) or a file (5) the rectangle, a
// transparent flag (white is not drawn) and the name as a Pascal string.
bool MCHcaddcolor::draw(MCHcstak *hcsptr, MCHcbutton *p_buttons, MCHcfield *p_fields)
{
	uint32_t t_width = hcsptr->rect.width, t_height = hcsptr->rect.height;
	if (data == NULL || t_width == 0 || t_height == 0 || layer != NULL)
		return false;
	uint32_t *t_pixels = new (nothrow) uint32_t[t_width * t_height];
	if (t_pixels == NULL)
		return false;
	memset(t_pixels, 0, t_width * t_height * sizeof(uint32_t));
	const char *t_where = card ? "card" : "bkgnd";
	bool t_drawn = false;
	uint32 t_pos = 0;
	while (t_pos < size)
	{
		uint8 t_type = data[t_pos] & 0x7F;
		bool t_hidden = (data[t_pos] & 0x80) != 0;
		t_pos++;
		if (t_type == 1 || t_type == 2)
		{
			if (t_pos + 10 > size)
				break;
			uint16 t_part = hc_get_uint2((const char *)&data[t_pos]);
			int16 t_bevel = hc_get_int2((const char *)&data[t_pos + 2]);
			const uint8 *t_rgb = &data[t_pos + 4];
			t_pos += 10;
			if (t_hidden)
				continue;
			MCRectangle t_rect;
			bool t_found = false;
			if (t_type == 1 && p_buttons != NULL)
			{
				MCHcbutton *t_each = p_buttons;
				do
				{
					if (t_each->id == t_part)
					{
						t_rect = t_each->rect;
						t_found = true;
					}
					t_each = t_each->next();
				}
				while (t_each != p_buttons && !t_found);
			}
			if (t_type == 2 && p_fields != NULL)
			{
				MCHcfield *t_each = p_fields;
				do
				{
					if (t_each->id == t_part)
					{
						t_rect = t_each->rect;
						t_found = true;
					}
					t_each = t_each->next();
				}
				while (t_each != p_fields && !t_found);
			}
			if (!t_found)
				continue;
			hc_addcolor_fill(t_pixels, t_width, t_height, t_rect.y, t_rect.x,
			                 t_rect.y + t_rect.height, t_rect.x + t_rect.width, t_bevel, t_rgb);
			t_drawn = true;
		}
		else if (t_type == 3)
		{
			if (t_pos + 16 > size)
				break;
			const char *t_entry = (const char *)&data[t_pos];
			int16 t_bevel = hc_get_int2(&t_entry[8]);
			t_pos += 16;
			if (t_hidden)
				continue;
			hc_addcolor_fill(t_pixels, t_width, t_height, hc_get_int2(&t_entry[0]), hc_get_int2(&t_entry[2]),
			                 hc_get_int2(&t_entry[4]), hc_get_int2(&t_entry[6]), t_bevel, &data[t_pos - 6]);
			t_drawn = true;
		}
		else if (t_type == 4 || t_type == 5)
		{
			if (t_pos + 10 > size || t_pos + 10 + data[t_pos + 9] > size)
				break;
			const char *t_entry = (const char *)&data[t_pos];
			int32_t t_top = hc_get_int2(&t_entry[0]), t_left = hc_get_int2(&t_entry[2]);
			int32_t t_bottom = hc_get_int2(&t_entry[4]), t_right = hc_get_int2(&t_entry[6]);
			bool t_transparent = t_entry[8] != 0;
			uint8 t_name_length = data[t_pos + 9];
			char t_name[256];
			memcpy(t_name, &t_entry[10], t_name_length);
			t_name[t_name_length] = '\0';
			t_pos += 10 + t_name_length;
			if (t_hidden)
				continue;
			MCHcpict *t_pict = NULL;
			if (t_type == 4 && hcsptr->pictures != NULL)
			{
				MCAutoStringRef t_mac_name;
				MCNewAutoNameRef t_wanted;
				if (MCStringCreateWithNativeChars((const char_t *)t_name, t_name_length, &t_mac_name)
				    && MCNameCreate(*t_mac_name, &t_wanted))
				{
					MCHcpict *t_each = hcsptr->pictures;
					do
					{
						if (t_each->pixels != NULL && MCNameIsEqualToCaseless(t_each->m_name, *t_wanted))
							t_pict = t_each;
						t_each = t_each->next();
					}
					while (t_each != hcsptr->pictures && t_pict == NULL);
				}
			}
			if (t_pict == NULL)
			{
				hcstat_append("AddColor picture %s \"%s\" on %s id %d not drawn: %s", t_type == 4 ? "resource" : "file",
				              t_name, t_where, (int)id, t_type == 4 ? "no such PICT" : "a file outside the stack");
				continue;
			}
			for (int32_t y = MCU_max(t_top, 0) ; y < MCU_min(MCU_min(t_bottom, t_top + (int32_t)t_pict->height), (int32_t)t_height) ; y++)
				for (int32_t x = MCU_max(t_left, 0) ; x < MCU_min(MCU_min(t_right, t_left + (int32_t)t_pict->width), (int32_t)t_width) ; x++)
				{
					uint32_t t_pixel = t_pict->pixels[(y - t_top) * t_pict->width + (x - t_left)];
					if (t_transparent && (t_pixel & 0xFFFFFF) == 0xFFFFFF)
						continue;
					t_pixels[y * t_width + x] = t_pixel | 0xFF000000;
				}
			t_drawn = true;
		}
		else
		{
			hcstat_append("AddColor data on %s id %d not read past an entry of type %d", t_where, (int)id, (int)t_type);
			break;
		}
	}
	if (!t_drawn)
	{
		delete[] t_pixels;
		return false;
	}
	layer = new (nothrow) MCHcpict;
	if (layer == NULL)
	{
		delete[] t_pixels;
		return false;
	}
	layer->pixels = t_pixels;
	layer->width = t_width;
	layer->height = t_height;
	MCValueAssign(layer->m_name, MCNAME("HC AddColor"));
	return true;
}

MCHccard::MCHccard()
{
	name = NULL;
	script = NULL;
	objects = NULL;
	hcbuttons = NULL;
	hcfields = NULL;
	hctexts = NULL;
	bmapvisible = true;
}

MCHccard::~MCHccard()
{
	delete[] name;
	delete[] script;
	delete[] objects;
	while (hcbuttons != NULL)
	{
		MCHcbutton *bptr = hcbuttons->remove
		                   (hcbuttons);
		delete bptr;
	}
	while (hcfields != NULL)
	{
		MCHcfield *fptr = hcfields->remove
		                  (hcfields);
		delete fptr;
	}
	while (hctexts != NULL)
	{
		MCHctext *fptr = hctexts->remove
		                 (hctexts);
		delete fptr;
	}
}

// Parse the parts, contents, name and script of a card or background
// block. p_offset is the offset of the first part. Every record is checked
// against the block size: a record that would run past the end stops the
// parse there, keeping what was read before it.
static void hc_parse_layer(char *sptr, uint32 p_size, uint32 p_offset, uint16 &x_nobjects, uint16 p_ntext,
                           uint32 p_cid, uint16 *&r_objects, MCHcbutton *&x_buttons, MCHcfield *&x_fields,
                           MCHctext *&x_texts, char *&r_name, char *&r_script)
{
	uint32 offset = p_offset;
	uint16 t_wanted = x_nobjects;
	x_nobjects = 0;
	if (t_wanted)
		r_objects = new (nothrow) uint16[t_wanted];
	uint16 i;
	for (i = 0 ; i < t_wanted ; i++)
	{
		if (offset > p_size || p_size - offset < 30)
		{
			hcstat_append("Error: part %d of block %d runs past its end", (int)i + 1, (int)p_cid);
			break;
		}
		uint32 t_part_size = hc_get_uint2(&sptr[offset]);
		if (t_part_size < 30 || t_part_size > p_size - offset)
		{
			hcstat_append("Error: part %d of block %d has a bad size (%d)", (int)i + 1, (int)p_cid, (int)t_part_size);
			break;
		}
		uint16 t_type = uint8(sptr[offset + 4]);
		r_objects[x_nobjects++] = t_type;
		switch (t_type)
		{
		case HC_OTYPE_BUTTON:
			{
				MCHcbutton *newbutton = new (nothrow) MCHcbutton;
				newbutton->appendto(x_buttons);
				newbutton->parse(&sptr[offset], t_part_size);
			}
			break;
		case HC_OTYPE_FIELD:
			{
				MCHcfield *newfield = new (nothrow) MCHcfield;
				newfield->appendto(x_fields);
				newfield->parse(&sptr[offset], t_part_size);
			}
			break;
		default:
			hcstat_append("Error: unknown object type %x", t_type);
			break;
		}
		offset += t_part_size;
	}
	while (p_ntext--)
	{
		if (offset >= p_size)
		{
			hcstat_append("Error: the text of block %d runs past its end", (int)p_cid);
			break;
		}
		MCHctext *newtext = new (nothrow) MCHctext;
		newtext->cid = p_cid;
		newtext->appendto(x_texts);
		uint32 t_length = 0;
		if (newtext->parse(&sptr[offset], p_size - offset, t_length) != IO_NORMAL || t_length == 0)
			break;
		offset += t_length;
	}
	if (offset < p_size)
		hc_read_name_and_script(&sptr[offset], p_size - offset, 1, r_name, r_script);
}

IO_stat MCHccard::parse(char *sptr, uint32 p_size)
{
	// version 1 blocks have no filler after the id
	uint32 t_shift = version == 1 ? 4 : 0;
	if (p_size < 54 - t_shift)
		return IO_ERROR;
	id = hc_get_uint4(&sptr[8]);
	maxid = MCU_max(id, maxid);
	bmapid = hc_get_uint4(&sptr[16 - t_shift]);
	atts = uint8(sptr[20 - t_shift]);
	bkgdid = hc_get_uint4(&sptr[36 - t_shift]);
	nobjects = hc_get_uint2(&sptr[40 - t_shift]);
	uint16 ntext = hc_get_uint2(&sptr[48 - t_shift]);
	hc_parse_layer(sptr, p_size, 54 - t_shift, nobjects, ntext, id, objects, hcbuttons, hcfields, hctexts, name, script);
	return IO_NORMAL;
}

MCHcbkgd::MCHcbkgd()
{
	name = NULL;
	script = NULL;
	objects = NULL;
	hcbuttons = NULL;
	hcfields = NULL;
	hctexts = NULL;
	nextid = 0;
}

MCHcbkgd::~MCHcbkgd()
{
	delete[] name;
	delete[] script;
	delete[] objects;
	while (hcbuttons != NULL)
	{
		MCHcbutton *bptr = hcbuttons->remove
		                   (hcbuttons);
		delete bptr;
	}
	while (hcfields != NULL)
	{
		MCHcfield *fptr = hcfields->remove
		                  (hcfields);
		delete fptr;
	}
	while (hctexts != NULL)
	{
		MCHctext *fptr = hctexts->remove
		                 (hctexts);
		delete fptr;
	}
}

IO_stat MCHcbkgd::parse(char *sptr, uint32 p_size)
{
	// version 1 blocks have no filler after the id
	uint32 t_shift = version == 1 ? 4 : 0;
	if (p_size < 50 - t_shift)
		return IO_ERROR;
	id = hc_get_uint4(&sptr[8]);
	maxid = MCU_max(id, maxid);
	bmapid = hc_get_uint4(&sptr[16 - t_shift]);
	atts = uint8(sptr[20 - t_shift]);
	nextid = hc_get_uint4(&sptr[28 - t_shift]);
	nobjects = hc_get_uint2(&sptr[36 - t_shift]);
	uint16 ntext = hc_get_uint2(&sptr[44 - t_shift]);
	// background contents belong to no card: cid 0
	hc_parse_layer(sptr, p_size, 50 - t_shift, nobjects, ntext, 0, objects, hcbuttons, hcfields, hctexts, name, script);
	return IO_NORMAL;
}

MCHcstak::MCHcstak(char *inname)
	: rect(kMCEmptyRectangle),
	  name(inname),
	  script(nullptr),
	  fullbuffer(nullptr),
	  buffer(nullptr),
	  pages(nullptr),
	  marks(nullptr),
	  npages(0),
	  fonts(nullptr),
	  atts(nullptr),
	  nfonts(0),
	  natts(0),
	  pagesize(0),
	  npbuffers(0),
	  pbuffersizes(nullptr),
	  pbufferids(nullptr),
	  pbuffers(nullptr),
	  nlistpages(0),
	  firstbkgd(0),
	  listpageids(nullptr),
	  listpagecounts(nullptr),
	  nfontbuffers(0),
	  fontbuffers(nullptr),
	  hcbkgds(nullptr),
	  hccards(nullptr),
	  hcbmaps(nullptr),
	  icons(nullptr),
	  cursors(nullptr),
	  snds(nullptr),
	  pictures(nullptr),
	  palettes(nullptr),
	  addcolors(nullptr),
	  resourcelist(nullptr),
	  externallist(nullptr),
	  forksource(nullptr),
	  ephemeral(true)
{
}

MCHcstak::~MCHcstak()
{
	MCValueRelease(resourcelist);
	MCValueRelease(externallist);
	MCValueRelease(forksource);
	delete[] name;
	delete[] script;
	delete[] fullbuffer;
	delete[] pages;
	delete[] marks;
	delete[] fonts;
	delete[] atts;
	uint32 i;
	for (i = 0 ; i < npbuffers ; i++)
		delete[] pbuffers[i];
	if (pbuffers != NULL)
	{
		delete[] pbuffers;
		delete[] pbuffersizes;
		delete[] pbufferids;
	}
	delete[] listpageids;
	delete[] listpagecounts;
	for (i = 0 ; i < nfontbuffers ; i++)
		delete[] fontbuffers[i];
	delete[] fontbuffers;
	while (hcbkgds != NULL)
	{
		MCHcbkgd *bgptr = hcbkgds->remove
		                  (hcbkgds);
		delete bgptr;
	}
	while (hcbmaps != NULL)
	{
		MCHcbmap *bmptr = hcbmaps->remove
		                  (hcbmaps);
		delete bmptr;
	}
	while (hccards != NULL)
	{
		MCHccard *cptr = hccards->remove
		                 (hccards);
		delete cptr;
	}
	while (icons != NULL)
	{
		MCHcbmap *bmptr = icons->remove
		                  (icons);
		delete bmptr;
	}
	while (cursors != NULL)
	{
		MCHcbmap *bmptr = cursors->remove
		                  (cursors);
		delete bmptr;
	}
	while (snds != NULL)
	{
		MCHcsnd *sptr = snds->remove
		                (snds);
		delete sptr;
	}
	while (pictures != NULL)
	{
		MCHcpict *pptr = pictures->remove(pictures);
		delete pptr;
	}
	while (palettes != NULL)
	{
		MCHcplte *pptr = palettes->remove(palettes);
		delete pptr;
	}
	while (addcolors != NULL)
	{
		MCHcaddcolor *aptr = addcolors->remove(addcolors);
		delete aptr;
	}
}

uint32 MCHcstak::geticon(uint16 iid)
{
	if (iid == 0)
		return 0;
	if (icons != NULL)
	{
		MCHcbmap *bptr = icons;
		do
		{
			if (bptr->id == iid)
				return iid;
			bptr = bptr->next();
		}
		while (bptr != icons);
	}
	uint16 i;
	for (i = 0 ; i < HC_NICONS ; i++)
		if (iid == hc_icons[i])
			return mc_icons[i];
	return HC_DEFAULT_ICON;
}

MCHcbmap *MCHcstak::getbmap(uint32 bid)
{
	MCHcbmap *bptr = hcbmaps;
	if (bptr == NULL)
		return NULL;
	do
	{
		if (bptr->id == bid)
			return bptr;
		bptr = bptr->next();
	}
	while (bptr != hcbmaps);
	return NULL;
}

MCHcbmap *MCHcstak::removebmap(uint32 bid)
{
	MCHcbmap *bptr = getbmap(bid);
	if (bptr == NULL)
		return NULL;
	return bptr->remove
	       (hcbmaps);
}

MCHcbkgd *MCHcstak::getbkgd(uint32 bid)
{
	MCHcbkgd *bptr = hcbkgds;
	if (bptr == NULL)
		return NULL;
	do
	{
		if (bptr->id == bid)
			return bptr;
		bptr = bptr->next();
	}
	while (bptr != hcbkgds);
	return NULL;
}

MCHcaddcolor *MCHcstak::getaddcolor(bool p_card, uint32 p_id)
{
	MCHcaddcolor *aptr = addcolors;
	if (aptr == NULL)
		return NULL;
	do
	{
		if (aptr->card == p_card && aptr->id == p_id)
			return aptr;
		aptr = aptr->next();
	}
	while (aptr != addcolors);
	return NULL;
}

const char *MCHcstak::getfont(uint16 fid)
{
	uint16 i;
	for (i = 0 ; i < nfonts ; i++)
		if (fonts[i].id == fid)
			return fonts[i].name;
	return NULL;
}

void MCHcstak::getatts(uint16 aid, const char *&font,
                       uint16 &size, uint16 &style)
{
	uint16 i;
	for (i = 0 ; i < natts ; i++)
		if (atts[i].id == aid)
		{
			if (atts[i].fid != 0xFFFF)
				font = getfont(atts[i].fid);
			else
				font = NULL;
			size = atts[i].size;
			style = atts[i].style;
			return;
		}
	font = NULL;
	size = 0xFFFF;
	style = FA_DEFAULT_STYLE;
}

// Read the resources HyperCard stacks keep in their resource fork: icons,
// cursors and sounds. Every offset is checked against the fork.
// The inventory of the resource fork, which build() stores in the stack's
// custom property set "uHyperCard": one line per resource, "type<tab>id
// <tab>size<tab>name", and the XCMDs and XFCNs alone, "type<tab>name", so
// that a user can see what the stack expected that the import could not
// bring in.
void MCHcstak::noteresource(const char *p_type, uint16 p_id, MCNameRef p_name, uint32 p_size)
{
	MCAutoStringRef t_type;
	if (!hc_string(p_type, 4, &t_type))
		return;
	if (resourcelist == nil && !MCListCreateMutable('\n', resourcelist))
		return;
	MCAutoStringRef t_line;
	if (MCStringFormat(&t_line, "%@\t%d\t%u\t%@", *t_type, (int)(int16)p_id, p_size, MCNameGetString(p_name)))
		/* UNCHECKED */ MCListAppend(resourcelist, *t_line);
	if (memcmp(p_type, "XCMD", 4) == 0 || memcmp(p_type, "XFCN", 4) == 0)
	{
		if (externallist == nil && !MCListCreateMutable('\n', externallist))
			return;
		MCAutoStringRef t_external;
		if (MCStringFormat(&t_external, "%@\t%@", *t_type, MCNameGetString(p_name)))
			/* UNCHECKED */ MCListAppend(externallist, *t_external);
	}
}

void MCHcstak::setforksource(const char *p_source)
{
	MCAutoStringRef t_source;
	if (MCStringCreateWithCString(p_source, &t_source))
		MCValueAssign(forksource, *t_source);
}

void MCHcstak::readresources(const uint8 *p_fork, uint32 p_size)
{
	const char *t_fork = (const char *)p_fork;
	if (p_size < 16)
		return;
	uint32 t_data_offset = hc_get_uint4(&t_fork[0]);
	uint32 t_map_offset = hc_get_uint4(&t_fork[4]);
	uint32 t_map_size = hc_get_uint4(&t_fork[12]);
	if (t_data_offset > p_size || t_map_offset > p_size || t_map_size > p_size - t_map_offset || t_map_size < 30)
	{
		hcstat_append("Error: bad resource fork");
		return;
	}
	const char *t_map = &t_fork[t_map_offset];
	uint32 t_types_offset = hc_get_uint2(&t_map[24]);
	uint32 t_names_offset = hc_get_uint2(&t_map[26]);
	if (t_types_offset + 2 > t_map_size)
		return;
	const char *t_types = &t_map[t_types_offset];
	uint16 typecount = uint16(hc_get_uint2(t_types) + 1);
	iconx = icony = cursorx = cursory = 0;
	for (uint16 i = 0 ; i < typecount ; i++)
	{
		uint32 t_entry = t_types_offset + 2 + i * 8;
		if (t_entry + 8 > t_map_size)
			break;
		uint32 t_type = hc_get_uint4(&t_map[t_entry]);
		uint32 count = uint32(uint16(hc_get_uint2(&t_map[t_entry + 4]) + 1));
		uint32 t_refs = t_types_offset + hc_get_uint2(&t_map[t_entry + 6]);
		for (uint32 j = 0 ; j < count ; j++)
		{
			uint32 t_ref = t_refs + j * 12;
			if (t_ref + 12 > t_map_size)
				break;
			uint16 id = hc_get_uint2(&t_map[t_ref]);
			uint16 soffset = hc_get_uint2(&t_map[t_ref + 2]);
			uint32 offset = hc_get_uint4(&t_map[t_ref + 4]) & 0xFFFFFF;

            MCNewAutoNameRef t_name;
            uint32 t_name_at = t_names_offset + soffset;
            if (soffset == UINT16_MAX || t_name_at >= t_map_size
                || t_name_at + 1 + (uint8)t_map[t_name_at] > t_map_size)
                t_name = kMCEmptyName;
            else
            {
                // a Pascal string, converted from MacRoman as the names of
                // the stack's objects are
                uint8 t_length = (uint8)t_map[t_name_at];
                char *t_raw = new (nothrow) char[t_length + 1];
                memcpy(t_raw, &t_map[t_name_at + 1], t_length);
                t_raw[t_length] = '\0';
                char *t_converted = convert_string(t_raw);
                delete[] t_raw;
                MCAutoStringRef t_string;
                if (!hc_string(t_converted, &t_string) || !MCNameCreate(*t_string, &t_name))
                    t_name = kMCEmptyName;
                delete[] t_converted;
            }

			if (offset > p_size - t_data_offset || p_size - t_data_offset - offset < 4)
				continue;
			char *t_resource = (char *)&t_fork[t_data_offset + offset + 4];
			uint32 t_length = hc_get_uint4(&t_fork[t_data_offset + offset]);
			if (t_length > p_size - t_data_offset - offset - 4)
				t_length = p_size - t_data_offset - offset - 4;
			noteresource(&t_map[t_entry], id, *t_name, t_length);
			switch (t_type)
			{
			case HC_ICON:
				{
					MCHcbmap *newicon = new (nothrow) MCHcbmap;
					newicon->appendto(icons);
					newicon->icon(id, *t_name, t_resource, t_length);
				}
				break;
			case HC_CURS:
				{
					MCHcbmap *newcurs = new (nothrow) MCHcbmap;
					newcurs->appendto(cursors);
					newcurs->cursor(id, *t_name, t_resource, t_length);
				}
				break;
			case HC_SND:
				{
					MCHcsnd *newsnd = new (nothrow) MCHcsnd;
					if (newsnd->import(id, *t_name, t_resource, t_length))
						newsnd->appendto(snds);
					else
					{
						// only the sounds this importer could not read
						// before are named: a damaged one stays quiet
						if (newsnd->refusal != NULL)
						{
							MCAutoStringRefAsCString t_name_str;
							/* UNCHECKED */ t_name_str.Lock(MCNameGetString(*t_name));
							hcstat_append("Not converting snd  id %5d \"%s\": %s",
							              id, *t_name_str, newsnd->refusal);
						}
						delete newsnd;
					}
				}
				break;
			case HC_PICT:
				{
					MCHcpict *t_pict = new (nothrow) MCHcpict;
					uint32_t t_skipped = 0;
					if (t_pict != NULL
					    && MCHcPictDecode((const uint8_t *)t_resource, t_length, t_pict->pixels,
					                      t_pict->width, t_pict->height, t_skipped))
					{
						t_pict->id = id;
						MCValueAssign(t_pict->m_name, *t_name);
						t_pict->appendto(pictures);
						if (t_skipped != 0)
						{
							MCAutoStringRefAsCString t_name_str;
							/* UNCHECKED */ t_name_str.Lock(MCNameGetString(*t_name));
							hcstat_append("PICT id %5d \"%s\": not drawn:%s%s%s", id, *t_name_str,
							              (t_skipped & kHCPictSkippedText) ? " text" : "",
							              (t_skipped & kHCPictSkippedQuickTime) ? " QuickTime image" : "",
							              (t_skipped & (kHCPictSkippedUnknown | kHCPictSkippedPattern)) ? " other operations" : "");
						}
						break;
					}
					else {
						debug("PICT did not load");
					}
					delete t_pict;
				}
				// a picture this decoder cannot read is logged as before
				goto not_converted;
			case HC_PLTE:
				if (t_length >= 24)
				{
					MCHcplte *t_plte = new (nothrow) MCHcplte;
					if (t_plte != NULL)
					{
						t_plte->data = new (nothrow) uint8[t_length];
						if (t_plte->data != NULL)
						{
							memcpy(t_plte->data, t_resource, t_length);
							t_plte->size = t_length;
							t_plte->id = id;
							MCValueAssign(t_plte->m_name, *t_name);
							t_plte->appendto(palettes);
							break;
						}
						delete t_plte;
					}
				}
				goto not_converted;
			case HC_HCCD:
			case HC_HCBG:
				if (t_length > 0)
				{
					MCHcaddcolor *t_color = new (nothrow) MCHcaddcolor;
					if (t_color != NULL)
					{
						t_color->data = new (nothrow) uint8[t_length];
						if (t_color->data != NULL)
						{
							memcpy(t_color->data, t_resource, t_length);
							t_color->size = t_length;
							t_color->id = id;
							t_color->card = t_type == HC_HCCD;
							t_color->appendto(addcolors);
							break;
						}
						delete t_color;
					}
				}
				goto not_converted;
			not_converted:
			default:
                {
                    MCAutoStringRefAsCString t_name_str;
                    /* UNCHECKED */ t_name_str.Lock(MCNameGetString(*t_name));
                    hcstat_append("Not converting %4.4s id %5d \"%s\"",
                                  (char *)&t_map[t_entry], id, *t_name_str);
                }
				break;
			}
		}
	}
}

// The resources a resource fork holds, or -1 if p_fork is not one. Stricter
// than readresources: every offset must be consistent, so a stream that
// merely looks like a fork is never read as one.
static int32_t hc_count_resources(const uint8 *p_fork, uint32 p_size)
{
	const char *t_fork = (const char *)p_fork;
	if (p_size < 16)
		return -1;
	uint32 t_data_offset = hc_get_uint4(&t_fork[0]);
	uint32 t_map_offset = hc_get_uint4(&t_fork[4]);
	uint32 t_data_size = hc_get_uint4(&t_fork[8]);
	uint32 t_map_size = hc_get_uint4(&t_fork[12]);
	if (t_data_offset < 16 || t_data_offset > p_size || t_data_size > p_size - t_data_offset
	    || t_map_offset < 16 || t_map_offset > p_size || t_map_size > p_size - t_map_offset
	    || t_map_size < 30)
		return -1;
	const char *t_map = &t_fork[t_map_offset];
	uint32 t_types_offset = hc_get_uint2(&t_map[24]);
	uint32 t_names_offset = hc_get_uint2(&t_map[26]);
	if (t_types_offset < 28 || t_types_offset + 2 > t_map_size || t_names_offset > t_map_size)
		return -1;
	uint16 t_typecount = uint16(hc_get_uint2(&t_map[t_types_offset]) + 1);
	int32_t t_count = 0;
	for (uint16 i = 0 ; i < t_typecount ; i++)
	{
		uint32 t_entry = t_types_offset + 2 + i * 8;
		if (t_entry + 8 > t_map_size)
			return -1;
		uint32 t_refs = t_types_offset + hc_get_uint2(&t_map[t_entry + 6]);
		uint32 t_n = uint32(uint16(hc_get_uint2(&t_map[t_entry + 4]) + 1));
		if (t_refs + t_n * 12 > t_map_size)
			return -1;
		for (uint32 j = 0 ; j < t_n ; j++)
		{
			uint32 t_offset = hc_get_uint4(&t_map[t_refs + j * 12 + 4]) & 0xFFFFFF;
			if (t_offset > t_data_size || t_data_size - t_offset < 4)
				return -1;
		}
		t_count += t_n;
	}
	return t_count;
}

// Read the resource fork ScummVM handed over in r_stream: the whole
// stream, taken only if it is a resource fork holding a resource.
bool MCHcstak::readresourcefile(IO_handle r_stream)
{
	uint32 t_size = (uint32)MCS_fsize(r_stream);
	if (t_size == 0 || t_size > 0x2000000)
		return false;
	uint8 *t_fork = new (nothrow) uint8[t_size];
	if (t_fork == NULL)
		return false;
	MCS_seek_set(r_stream, 0);
	if (IO_read(t_fork, t_size, r_stream) != IO_NORMAL)
	{
		delete[] t_fork;
		return false;
	}
	bool t_read = hc_count_resources(t_fork, t_size) > 0;
	if (t_read)
	{
		setforksource("the file's resource fork");
		readresources(t_fork, t_size);
	}
	delete[] t_fork;
	return t_read;
}

// Read a HyperCard stack from its two forks. ScummVM has already split
// the file (MacBinary, AppleDouble, sidecars) and hands over the bare
// data fork in p_stream and the bare resource fork in r_stream, if any.
IO_stat MCHcstak::read(IO_handle p_stream, IO_handle r_stream)
{
	if (p_stream == NULL)
		return IO_ERROR;

	uint32 t_data_size = (uint32)MCS_fsize(p_stream);
	if (t_data_size < 8)
		return IO_ERROR;
	uint8 *t_data = new (nothrow) uint8[t_data_size];
	if (t_data == NULL)
		return IO_ERROR;
	MCS_seek_set(p_stream, 0);
	if (IO_read(t_data, t_data_size, p_stream) != IO_NORMAL
	        || hc_get_uint4((const char *)&t_data[4]) != HC_STAK)
	{
		delete[] t_data;
		return IO_ERROR;
	}
	IO_stat t_stat = readblocks(t_data, t_data_size);

	if (t_stat == IO_NORMAL && r_stream != NULL)
		readresourcefile(r_stream);

	delete[] t_data;
	return t_stat;
}

// Parse the blocks of a data fork, up to the TAIL block.
IO_stat MCHcstak::readblocks(const uint8 *p_data, uint32 p_size)
{
	uint32 boffset = 0;
	uint32 type = 0;
	bool t_have_stack = false;
	while (type != HC_TAIL)
	{
		if (boffset >= p_size || p_size - boffset < 8)
		{
			// Some stacks end without a TAIL block.
			if (!t_have_stack)
				return IO_ERROR;
			hcstat_append("Warning: the stack ends without a TAIL block");
			break;
		}
		// The top byte of a block's size can hold flags.
		uint32 size = hc_get_uint4((const char *)&p_data[boffset]) & 0x00FFFFFF;
		type = hc_get_uint4((const char *)&p_data[boffset + 4]);
		if (type == HC_BUGS)
			size = 512;
		if (size < 8)
		{
			if (!t_have_stack)
				return IO_ERROR;
			hcstat_append("Error: bad block size %d at offset %d", (int)size, (int)boffset);
			break;
		}
		if (size > p_size - boffset)
		{
			if (!t_have_stack)
				return IO_ERROR;
			hcstat_append("Warning: the last block runs past the end of the stack");
			size = p_size - boffset;
		}

		char *t_buffer = new (nothrow) char[size + HC_BLOCK_PADDING];
		if (t_buffer == NULL)
			return IO_ERROR;
		memcpy(t_buffer, &p_data[boffset], size);
		memset(&t_buffer[size], 0, HC_BLOCK_PADDING);
		boffset += size;

		if (!t_have_stack && type != HC_STAK)
		{
			delete[] t_buffer;
			return IO_ERROR;
		}

		IO_stat t_stat = IO_NORMAL;
		switch (type)
		{
		case HC_STAK:
			{
				t_have_stack = true;
				// The file format: 1 to 8 is HyperCard 1, 9 and 10 HyperCard 2.
				uint32 t_format = hc_get_uint4(&t_buffer[16]);
				if (t_format >= 1 && t_format <= 8)
					version = 1;
				else if (t_format == 9 || t_format == 10)
					version = 2;
				else
				{
					// An unknown format: go by the version of HyperCard that
					// last changed the stack, as this importer always has.
					version = uint8(t_buffer[108]);
					if (version > 2)
						t_stat = IO_ERROR;
					if (version == 0)
						version = 1;
				}
				firstbkgd = hc_get_uint4(&t_buffer[0x28]);
				if (size > 0x1BC)
				{
					rect.width = hc_get_uint2(&t_buffer[0x1BA]);
					rect.height = hc_get_uint2(&t_buffer[0x1B8]);
				}
				if (version == 1 || rect.width == 0 || rect.height == 0)
				{
					rect.width = 512;
					rect.height = 342;
				}
				if (size > 1536)
					script = convert_script(&t_buffer[1536]);
			}
			break;
		case HC_LIST:
			{
				uint32 t_shift = version == 1 ? 4 : 0;
				pagesize = hc_get_uint2(&t_buffer[0x1C - t_shift]);
				uint32 t_count = hc_get_uint4(&t_buffer[0x10 - t_shift]);
				if (size >= 0x30 && t_count <= (size - 0x30) / 6)
				{
					delete[] listpageids;
					delete[] listpagecounts;
					nlistpages = t_count;
					listpageids = new (nothrow) uint32[t_count + 1];
					listpagecounts = new (nothrow) uint32[t_count + 1];
					for (uint32 i = 0 ; i < t_count ; i++)
					{
						listpageids[i] = hc_get_uint4(&t_buffer[0x30 + i * 6]);
						listpagecounts[i] = hc_get_uint2(&t_buffer[0x30 + i * 6 + 4]);
					}
				}
			}
			break;
		case HC_PAGE:
			MCU_realloc((char **)&pbuffers, npbuffers,
			            npbuffers + 1, sizeof(char *));
			MCU_realloc((char **)&pbuffersizes, npbuffers,
			            npbuffers + 1, sizeof(uint32));
			MCU_realloc((char **)&pbufferids, npbuffers,
			            npbuffers + 1, sizeof(uint32));
			pbuffersizes[npbuffers] = size;
			pbufferids[npbuffers] = hc_get_uint4(&t_buffer[8]);
			pbuffers[npbuffers++] = t_buffer;
			t_buffer = NULL;
			break;
		case HC_BKGD:
			{
				MCHcbkgd *newbkgd = new (nothrow) MCHcbkgd;
				newbkgd->appendto(hcbkgds);
				if (newbkgd->parse(t_buffer, size) != IO_NORMAL)
				{
					hcstat_append("Error: skipping a short BKGD block");
					newbkgd->remove(hcbkgds);
					delete newbkgd;
				}
			}
			break;
		case HC_CARD:
			{
				MCHccard *newcard = new (nothrow) MCHccard;
				newcard->appendto(hccards);
				if (newcard->parse(t_buffer, size) != IO_NORMAL)
				{
					hcstat_append("Error: skipping a short CARD block");
					newcard->remove(hccards);
					delete newcard;
				}
			}
			break;
		case HC_BMAP:
			{
				MCHcbmap *newbmap = new (nothrow) MCHcbmap;
				newbmap->appendto(hcbmaps);
				if (newbmap->parse(t_buffer, size) != IO_NORMAL)
				{
					hcstat_append("Error: skipping a short BMAP block");
					newbmap->remove(hcbmaps);
					delete newbmap;
				}
			}
			break;
		case HC_STBL:
			{
				uint32 t_count = hc_get_uint2(&t_buffer[18]);
				if (size < 24 || t_count > (size - 24) / 24)
					t_count = size < 24 ? 0 : (size - 24) / 24;
				if (t_count != 0)
				{
					delete[] atts;
					natts = t_count;
					atts = new (nothrow) Hcatts[natts];
					for (uint32 i = 0 ; i < natts ; i++)
					{
						const char *t_entry = &t_buffer[24 + i * 24];
						atts[i].id = hc_get_uint2(&t_entry[2]);
						atts[i].fid = hc_get_uint2(&t_entry[12]);
						atts[i].style = convert_style(hc_get_uint2(&t_entry[14]));
						atts[i].size = hc_get_uint2(&t_entry[16]);
					}
				}
			}
			break;
		case HC_FTBL:
			{
				uint32 t_count = hc_get_uint2(&t_buffer[18]);
				if (t_count != 0)
				{
					// The font names are kept in the table's block, which
					// lives as long as the importer does.
					MCU_realloc((char **)&fontbuffers, nfontbuffers,
					            nfontbuffers + 1, sizeof(char *));
					fontbuffers[nfontbuffers++] = t_buffer;
					delete[] fonts;
					fonts = new (nothrow) Hcfont[t_count];
					nfonts = 0;
					uint32 offset = 24;
					while (nfonts < t_count && offset + 2 < size)
					{
						fonts[nfonts].id = hc_get_uint2(&t_buffer[offset]);
						fonts[nfonts].name = convert_font(&t_buffer[offset + 2]);
						nfonts++;
						offset += (strlen(&t_buffer[offset + 2]) + 4) & ~1U;
					}
					t_buffer = NULL;
				}
			}
			break;
		case HC_FREE:
		case HC_MAST:
		case HC_PRNT:
		case HC_PRFT:
		case HC_PRST:
		case HC_TAIL:
			break;
		default:
			hcstat_append("Error: unknown section type -> %x", type);
			break;
		}
		delete[] t_buffer;
		if (t_stat != IO_NORMAL)
			return t_stat;
	}
	return IO_NORMAL;
}

// Ids. Images take the ids of their ICON and CURS resources (scripts say
// "set icon to 7001"), but those ids were never kept apart from each other
// or from the stack's other objects: an ICON and a CURS with one id become
// two images with that id, and an icon can have a card's id. Nothing is
// renumbered (that would break the scripts); the import log says which.
struct HCIdUse
{
	uint32 id;
	MCObject *object;
};

// One plane copied with the same row padding it is stored with, or NULL
// when there is no plane (or the copy could not be made).
static uint8_t *hc_copy_bmap_plane(const uint8_t *p_src, uint16 p_width, uint16 p_height)
{
	if (p_src == NULL || p_width == 0 || p_height == 0)
		return NULL;
	uint32_t t_bytes = MCHCBitmapStride(p_width) * p_height;
	uint8_t *t_copy = NULL;
	if (!MCMemoryNewArray(t_bytes, t_copy))
		return NULL;
	MCMemoryCopy(t_copy, p_src, t_bytes);
	return t_copy;
}

static MCHcbmap *hc_copy_bmap(const MCHcbmap *p_src)
{
	MCHcbmap *t_copy = new (nothrow) MCHcbmap;
	if (t_copy == NULL)
		return NULL;
	t_copy->id = p_src->id;
	t_copy->rect = p_src->rect;
	t_copy->mrect = p_src->mrect;
	t_copy->visible = p_src->visible;
	t_copy->xhot = p_src->xhot;
	t_copy->yhot = p_src->yhot;
	MCValueAssign(t_copy->m_name, p_src->m_name);
	t_copy->data = hc_copy_bmap_plane(p_src->data, p_src->rect.width, p_src->rect.height);
	t_copy->mask = hc_copy_bmap_plane(p_src->mask, p_src->mrect.width, p_src->mrect.height);
	if ((p_src->data != NULL && t_copy->data == NULL) ||
	    (p_src->mask != NULL && t_copy->mask == NULL))
	{
		delete t_copy;
		return NULL;
	}
	return t_copy;
}

static void hc_free_bmap_list(MCHcbmap *p_list)
{
	while (p_list != NULL)
	{
		MCHcbmap *t_bmap = p_list->remove(p_list);
		delete t_bmap;
	}
}

// A deep copy of hcbmaps, detached from this stack. The caller owns the
// returned list (and frees it with hc_free_bmaps(), in hc_bmap_dump.cpp);
// the stack itself now outlives the import (hc_import() hands it over).
MCHcbmap *MCHcstak::dumpbmaps()
{
	MCHcbmap *t_result = NULL;
	if (hcbmaps == NULL)
		return NULL;
	MCHcbmap *t_src = hcbmaps;
	do
	{
		MCHcbmap *t_copy = hc_copy_bmap(t_src);
		if (t_copy == NULL)
		{
			hc_free_bmap_list(t_result);
			return NULL;
		}
		t_copy->appendto(t_result);
		t_src = t_src->next();
	}
	while (t_src != hcbmaps);
	return t_result;
}

void MCHcstak::detachvalues()
{
	resourcelist = nil;
	externallist = nil;
	forksource = nil;
	if (snds != NULL)
	{
		MCHcsnd *t_each = snds;
		do
		{
			t_each->m_name = nil;
			t_each = t_each->next();
		}
		while (t_each != snds);
	}
	if (pictures != NULL)
	{
		MCHcpict *t_each = pictures;
		do
		{
			t_each->m_name = nil;
			t_each = t_each->next();
		}
		while (t_each != pictures);
	}
	if (palettes != NULL)
	{
		MCHcplte *t_each = palettes;
		do
		{
			t_each->m_name = nil;
			t_each = t_each->next();
		}
		while (t_each != palettes);
	}
	if (addcolors != NULL)
	{
		MCHcaddcolor *t_each = addcolors;
		do
		{
			if (t_each->layer != NULL)
				t_each->layer->m_name = nil;
			t_each = t_each->next();
		}
		while (t_each != addcolors);
	}
	// hcbmaps, icons and cursors are all MCHcbmap lists
	MCHcbmap *t_bmaps[3] = {hcbmaps, icons, cursors};
	for (uint32 i = 0 ; i < 3 ; i++)
	{
		if (t_bmaps[i] == NULL)
			continue;
		MCHcbmap *t_each = t_bmaps[i];
		do
		{
			t_each->m_name = nil;
			t_each = t_each->next();
		}
		while (t_each != t_bmaps[i]);
	}
}

IO_stat hc_import(MCStringRef name, IO_handle p_stream, IO_handle r_stream, MCHcstak *&sptr)
{
	sptr = NULL;
	maxid = 0;
	s_hc_instruments = 0;
	MCValueAssign(MChcstat, kMCEmptyString);

    char* t_cname;
    if(!MCStringConvertToCString(name, t_cname))
		return IO_ERROR;

	// The importer frees its names with delete[], so hand it one from new[].
	char *t_name = new (nothrow) char[strlen(t_cname) + 1];
	if (t_name == NULL)
	{
		MCMemoryDeleteArray(t_cname);
		return IO_ERROR;
	}
	strcpy(t_name, t_cname);
	MCMemoryDeleteArray(t_cname);

    MCHcstak *hcstak = new (nothrow) MCHcstak(t_name);
	if (hcstak == NULL)
		return IO_ERROR;

	hcstat_append("Loading stack %s...", t_name);
	uindex_t startlen = MCStringGetLength(MChcstat);
	IO_stat stat = hcstak->read(p_stream, r_stream);
	if (stat == IO_NORMAL) {
		// The caller owns the stack now (hcStacks in Director::run()).
		sptr = hcstak;
	} else {
		delete hcstak;
	}

	return stat;
}
