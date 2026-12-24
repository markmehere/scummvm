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

#ifndef __MCUTILITY_H
#define __MCUTILITY_H

#include <ctype.h>
#include <string.h>

#include "libfoundation/foundation-unicode.h"
#include "typedefs.h"


////////////////////////////////////////////////////////////////////////////////

void *memdup(const void *p_src, unsigned int p_src_length);

bool strequal(const char *one, const char *two);
bool strnequal(const char *one, const char *two, size_t n);
char *strclone(const char *one);
char *strclone(const char *one, uint32 length);

int32 MCU_strcasecmp(const char *a, const char *b);
int32 MCU_strncasecmp(const char *one, const char *two, size_t n);
bool MCU_strcaseequal(const char *a, const char *b);
bool MCU_strchr(const char *&sptr, uint32 &l, char target, bool isunicode);

////////////////////////////////////////////////////////////////////////////////

inline char *MCU_empty()
{
	return strclone("");
}

inline void MCU_skip_spaces(MCStringRef p_input, uindex_t& x_offset)
{
    while (MCUnicodeIsWhitespace(MCStringGetCharAtIndex(p_input, x_offset)))
        x_offset++;
}

inline void MCU_skip_spaces(const char *&sptr, uint32 &l)
{
	while (l && isspace((uint8)*sptr))
	{
		sptr++;
		l--;
	}
}

inline void MCU_skip_char(const char *&sptr, uint32 &l)
{
	if (l)
	{
		sptr++;
		l--;
	}
}


inline bool MCU_comparechar(const char *sptr, char target, bool isunicode)
{
	if (isunicode)
	{
		uint16 *uchar = (uint16 *)sptr;
		return *uchar == (uint16)target;
	}
	else
		return *sptr == target;
}

inline uint8 MCU_charsize(bool isunicode)
{
	return isunicode ? 2 : 1;
}

////////////////////////////////////////////////////////////////////////////////

class MCString
{
protected:
	const char *sptr;
	uint32 length;
	
public:
	MCString(void)
	{
			sptr = NULL;
			length = 0;
	}
	
	MCString(const char *s, uint32 l)
	{
		sptr = s;
		length = l;
	}
	
	MCString(const char *s);
	
	~MCString(void)
	{
	}
	
	void set(const char *s, uint32 l)
	{
		sptr = s;
		length = l;
	}
	
	void setstring(const char *s)
	{
		sptr = s;
	}
	
	void setlength(uint32 l)
	{
		length = l;
	}
	
	void get(const char *&s, uint32 &l)
	{
		sptr = s;
		length = l;
	}
	
	const char *getstring() const
	{
		return sptr;
	}
	
	uint32 getlength() const
	{
		return length;
	}
	
	char *clone() const;
	
	// Split this MCString into two at the given character.
	// Returns true if a split is found, otherwise r_head is equal to
	// this and r_tail is empty.
	bool split(char p_char, MCString& r_head, MCString& r_tail);
	
	bool operator=(const char *s);

	bool operator=(const MCString &s)
	{
		sptr = s.sptr;
		length = s.length;
		return True;
	}
	
	bool operator==(const MCString &two) const;
	bool operator!=(const MCString &two) const;
	bool equalexactly(const MCString& other) const;
};

struct MCDictionary
{
public:
	MCDictionary(void);
	~MCDictionary(void);

	void Set(uint32 p_id, MCString p_value);
	bool Get(uint32 p_id, MCString& r_value);

	bool Unpickle(const void *p_buffer, uint32 p_length);
	void Pickle(void*& r_buffer, uint32& r_length);

private:
	struct Node
	{
		Node *next;
		uint32 key;
		void *buffer;
		uint32 length;
	};

	Node *Find(uint32 p_id);
	uint32_t Checksum(const void *p_data, uint32_t p_length);

	Node *m_nodes;
};

extern MCString MCtruemcstring;
extern MCString MCfalsemcstring;
extern MCString MCnullmcstring;

inline const MCString &MCU_btos(uint32 condition)
{
	return condition ? MCtruemcstring : MCfalsemcstring;
}

inline uint32 MCU_abs(int32 source)
{
	return uint32(source > 0 ? source : -source);
}

inline int32 MCU_min(int32 one, int32 two) {return one > two ? two : one;}
inline uint32 MCU_min(uint32 one, uint32 two) {return one > two ? two : one;}

inline int32 MCU_max(int32 one, int32 two) {return one > two ? one : two;}
inline uint32 MCU_max(uint32 one, uint32 two) {return one > two ? one : two;}

inline float32_t MCU_max(float32_t one, float32_t two) {return one > two ? one : two;}
inline float32_t MCU_min(float32_t one, float32_t two) {return one > two ? two : one;}

inline float64_t MCU_max(float64_t one, float64_t two) {return one > two ? one : two;}
inline float64_t MCU_min(float64_t one, float64_t two) {return one > two ? two : one;}

inline int32 MCU_clamp(int32 v, int32 lower, int32 upper) {return v < lower ? lower : (v > upper ? upper : v);}

inline real8 MCU_fmin(real8 one, real8 two)
{
	return one > two ? two : one;
}

inline real8 MCU_fmax(real8 one, real8 two)
{
	return one > two ? one : two;
}

extern bool MCswapbytes;

inline uint32 swap_uint4(uint32 *dest)
{
	if (MCswapbytes)
	{
        *dest = MCSwapInt32(*dest);
	}
	return *dest;
}

inline int32 swap_int4(int32 *dest)
{
	if (MCswapbytes)
	{
        *dest = int32(MCSwapInt32(uint32_t(*dest)));
	}
	return *dest;
}

inline uint16 swap_uint2(uint16 *dest)
{
	if (MCswapbytes)
	{
        *dest = MCSwapInt16(*dest);
	}
	return *dest;
}

inline int16 swap_int2(int16 *dest)
{
	if (MCswapbytes)
	{
        *dest = int16(MCSwapInt16(uint16_t(*dest)));
	}
	return *dest;
}

inline uint16 get_uint2(char *source)
{
	uint16 result;
    MCMemoryCopy(&result, source, sizeof(result));
    return swap_uint2(&result);
}

inline uint32 get_uint4(char *source)
{
	uint32 result;
    MCMemoryCopy(&result, source, sizeof(result));
    return swap_uint4(&result);
}

inline int16 swap_int2(int16 x)
{
	if (MCswapbytes)
		return int16(MCSwapInt16(uint16_t(x)));
	return x;
}

inline int16 swap_int2(uint16 x)
{
	if (MCswapbytes)
        return int16(MCSwapInt16(x));
	return int16(x);
}

inline char *MC_strchr(const char *s, int c) // HACK for bug in GCC 2.5.x
{
	return strchr((char *)s, c);
}

inline bool MCU_ispunct(uint8 x)
{
	return ispunct(x) != 0 && x != 39 && x != 212 && x != 213;
}

#endif
