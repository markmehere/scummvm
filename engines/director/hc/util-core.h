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

//
// utility functions
//

#ifndef UTIL_H
#define UTIL_H

#include "parsedef.h"
#include "sysdefs.h"
#include "typedefs.h"

// SN-2014-01-09: Same as above, handling unicode chars
// Returns the characters suppressed in case the string is the same
inline index_t strmove(unichar_t *p_dest, const unichar_t *p_src, bool p_same_string)
{
	while(*p_src != 0)
		*p_dest++ = *p_src++;
	*p_dest = 0;

    if (p_same_string)
        return p_src - p_dest;
    else
        return 0;
}
// Sort node copied from upstream util.h (used by exec-strings.cpp).
struct MCSortnode
{
	union
	{
		MCStringRef svalue;
		MCNumberRef nvalue;
		MCDataRef dvalue;
	};
	const void *data;
	MCSortnode() : svalue(nil), data(nullptr) {}
	~MCSortnode()
	{
		if (svalue != nil)
			MCValueRelease(svalue);
	}
};

extern bool MCListAppendCString(MCListRef list, const char *cstring);
extern void MCU_fix_path(MCStringRef in, MCStringRef& r_out);
extern bool MCU_urlencode(MCStringRef p_url, bool p_use_utf8, MCStringRef &r_encoded);
extern bool MCU_offset(const MCString &p, const MCString &w,
	                          uint32 &offset, bool casesensitive = False);

#ifndef _DEBUG_MEMORY
extern void MCU_realloc(char **data, uint32 osize, uint32 nsize, uint32 csize);
#endif

bool MCStringToDouble(MCStringRef p_string, double& r_real);
bool MCStringToInteger(MCStringRef p_string, integer_t& r_integer);

extern uint32 MCU_r8tos(char *&sptr, uint32 &s, real8 n,uint16 fw, uint16 trailing, uint16 force);
extern bool MCU_r8tos(real8 n, uint16 fw, uint16 trailing, uint16 force, MCStringRef &r_string);
extern bool MCU_setnumberformat(MCStringRef p_format, uint16& r_fw, uint16& r_trailing, uint16& r_force);
extern bool MCU_getnumberformat(uint16 p_fw, uint16 p_trailing, uint16 p_force, MCStringRef& r_format);
extern real8 MCU_drand(void);
extern void MCU_srand(void);
extern int32 MCU_any(int32 max);
extern bool MCSRandomData(uindex_t p_size, MCDataRef& r_data);
extern bool MCU_stoi2(MCStringRef, int16 &r_d);
extern bool MCU_stoi2(const MCString&, int16 &d);
extern bool MCU_stoui2(MCStringRef p_string, uint16 &r_d);
extern bool MCU_stoui2(const MCString&, uint16 &d);
extern bool MCU_stoi2x2(MCStringRef p_string, int16_t& r_d1, int16_t& r_d2);
extern bool MCU_stoi2x2(const MCString&, int16 &d1, int16 &d2);
extern bool MCU_stoi2x4(MCStringRef p_string, int16_t& r_d1, int16_t& r_d2, int16_t& r_d3, int16_t& r_d4);
extern bool MCU_stoi2x4(const MCString&, int16 &d1, int16 &d2, int16 &d3, int16 &d4);
extern bool MCU_stoi4x4(MCStringRef p_string, int32_t& r_d1, int32_t& r_d2, int32_t& r_d3, int32_t& r_d4);
extern bool MCU_stoi4x4(const MCString&, int32_t &d1, int32_t &d2, int32_t &d3, int32_t &d4);
extern bool MCU_stoi4x2(const MCString &s, int32_t &d1, int32_t &d2);
extern bool MCU_stobxb(const MCString& p_string, bool &r_left, bool& r_right);
extern bool MCU_stoi4(MCStringRef p_string, int32& r_d);
extern bool MCU_stoi4(const MCString&, int32& d);
extern bool MCU_stoui4(MCStringRef p_string, uint32 &r_d);
extern bool MCU_stoui4(const MCString&, uint32& d);
extern bool MCU_stoui4x2(MCStringRef p_string, uint32 &r_d1, uint32 &r_d2);
extern int32 MCU_strtol(const char *&, uint32 &, int8, bool &done,
	                       bool reals = False, bool octals = False);
extern void MCU_strip(char *sptr, uint16 trailing, uint16 force);
extern real8 MCU_fwrap(real8 p_x, real8 p_y);
extern bool MCB_error(MCExecContext &ctxt, uint16 line, uint16 pos, uint16 id);

extern bool MCU_format_color(const MCColor p_color, MCStringRef& r_string);
extern bool MCU_parsepoints(MCPoint *&oldpoints, uindex_t &n, MCStringRef p_data);

#endif
