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

#endif
