#include "util-core.h"
#include "sysdefs.h"
#include "libfoundation/foundation-filters.h"
#include "globals-core.h"
#include "exec.h"
#include "handler.h"
#include "common/debug.h"

bool MCU_offset(const MCString &part, const MCString &whole,
                   uint32 &offset, bool casesensitive)
{
	uint32 tl = part.getlength();
	uint32 sl = whole.getlength();
	offset = 0;

	if (tl > sl || tl == 0 || sl == 0)
		return False;
	uint32 length = sl - tl;
	uint32 i;
	const uint8 *pptr = (uint8 *)part.getstring();
	const uint8 *wptr = (uint8 *)whole.getstring();
	if (casesensitive)
		for (i = 0 ; i <= length ; i++)
		{
			const uint8 *sptr = pptr;
			const uint8 *dptr = wptr + i;
			if (*sptr != *dptr)
				continue;
			int32 diff = 0;
			uint32 n = tl;
			while (n--)
				if (*dptr++ != *sptr++)
				{
					diff = 1;
					break;
				}
			if (diff == 0)
			{
				offset = i;
				return True;
			}
		}
	else
		for (i = 0 ; i <= length ; i++)
		{
			int32 diff = 0;

			char t_p, t_w;
			t_p = *pptr;
			t_w = *(wptr + i);

			t_p = MCS_tolower(t_p);
			t_w = MCS_tolower(t_w);

			if (t_p != t_w)
				continue;
			else
				diff = MCU_strncasecmp((char *)pptr, (char *)wptr + i, tl);

			if (diff == 0)
			{
				offset = i;
				return True;
			}
		}
	return False;
}


void MCU_realloc(char **data, uint32 osize, uint32 nsize, uint32 csize)
{
	char *ndata = new (nothrow) char[nsize * csize];
	if (data != NULL)
	{
		if (nsize > osize)
			memcpy(ndata, *data, osize * csize);
		else
			memcpy(ndata, *data, nsize * csize);
		delete[] *data;
	}
	*data = ndata;
}

// MW-2004-11-26: Replace strcpy with strmov - overalapping regions (VG)
void MCU_fix_path(MCStringRef in, MCStringRef& r_out)
{
    unichar_t *t_unicode_str;
    uindex_t t_length;
    t_length = MCStringGetLength(in);

    t_unicode_str = new (nothrow) unichar_t[t_length + 1];
    t_length = MCStringGetChars(in, MCRangeMake(0, t_length), t_unicode_str);
    t_unicode_str[t_length] = 0;

    unichar_t *fptr = t_unicode_str; //pointer to search forward in curdir
    while (*fptr)
	{
		if (*fptr == '/' && *(fptr + 1) == '.'
		        && *(fptr + 2) == '.' && *(fptr + 3) == '/')
		{//look for "/../" pattern
            if (fptr == t_unicode_str)
				/* Delete "/.." component */
				t_length -= strmove(fptr, fptr + 3, true);
			else
			{
				unichar_t *bptr = fptr - 1;
				while (True)
				{ //search backword for '/'
					if (*bptr == '/')
					{
                        // Leave "/../.." unchanged
                        if (fptr-bptr == 3 && bptr[1] == '.' && bptr[2] == '.')
                        {
                            // Ignore this "/../" sequence and move to next component
                            fptr += 3;
                            break;
                        }

                        /* Delete "/xxx/.." component */
                        t_length -= strmove(bptr, fptr + 3, true);
                        fptr = bptr;
						break;
					}
					else if (bptr == t_unicode_str)
					{
                        // Leave "../../" unchanged
                        if (fptr-bptr == 2 && bptr[0] == '.' && bptr[1] == '.')
                        {
                            // Ignore this "/../" sequence and move to next component
                            fptr += 3;
                            break;
                        }

                        /* Delete "xxx/../" component */
						t_length -= strmove (bptr, fptr + 4, true);
						fptr = bptr;
						break;
					}
					else
						bptr--;
				}
			}
		}
		else
			if (*fptr == '/' && *(fptr + 1) == '.' && *(fptr + 2) == '/')
				t_length -= strmove(fptr, fptr + 2, true); //erase the '/./'
			else
#ifdef _MACOSX
				if (*fptr == '/' && *(fptr + 1) == '/')
#else
                if (fptr != t_unicode_str && *fptr == '/' && *(fptr + 1) == '/')
#endif

					t_length -= strmove(fptr, fptr + 1, true); //erase the extra '/'
				else
					fptr++;
	}

    /* UNCHECKED */ MCStringCreateWithChars(t_unicode_str, t_length, r_out);
    delete[] t_unicode_str;
}

bool MCU_urlencode(MCStringRef p_url, bool p_use_utf8, MCStringRef &r_encoded)
{
	return MCFiltersUrlEncode(p_url, r_encoded);
}

struct get_array_extent_context_t
{
	index_t minimum;
	index_t maximum;
};

template<typename CharAt>
static bool get_chars_as_index(const CharAt& p_char_at, uindex_t p_length, index_t& r_index)
{
    // A key is an index only when it is an integer written the way
    // MCArrayFetchValueAtIndex looks it up: digits, after a '-' for a
    // negative number, with no leading zero. Other keys are keys of their
    // own, even when they have the same numeric value: "01" (AL-2015-01-05:
    // [[ Bug 14303 ]]), "1.5", "2.00", "+1" or " 1". (The number the engine
    // may have stored for the key isn't used, as it can come from such text:
    // a "1.5" written as a number in a script, or "2.00" used in arithmetic.)
    uindex_t t_start;
    t_start = 0;
    if (p_length > 1 && p_char_at(0) == '-')
        t_start = 1;

    if (p_length == t_start || p_length - t_start > 18)
        return false;

    if (p_length > 1 && p_char_at(t_start) == '0')
        return false;

    int64_t t_value;
    t_value = 0;
    for (uindex_t i = t_start; i < p_length; i++)
    {
        codepoint_t t_char;
        t_char = p_char_at(i);
        if (t_char < '0' || t_char > '9')
            return false;
        t_value = t_value * 10 + (t_char - '0');
    }

    if (t_start == 1)
        t_value = -t_value;

    if (t_value < INDEX_MIN || t_value > INDEX_MAX)
        return false;

    r_index = (index_t)t_value;
    return true;
}

static bool get_name_as_index(MCNameRef p_name, index_t& r_index)
{
    MCStringRef t_key;
    t_key = MCNameGetString(p_name);

    uindex_t t_length;
    t_length = MCStringGetLength(t_key);

    // OXT-Beyond: a key in native characters, as nearly every one is, is
    //  read from its characters. Asking the string for each codepoint took
    //  most of the time of "repeat for each key" in a numerical array, which
    //  reads every key twice. The answer is the same: a native character is
    //  a digit or a '-' only where its codepoint is.
    const char_t *t_native;
    t_native = MCStringGetNativeCharPtr(t_key);
    if (t_native != nil)
        return get_chars_as_index([t_native](uindex_t i) -> codepoint_t { return t_native[i]; },
                                  t_length, r_index);

    return get_chars_as_index([t_key](uindex_t i) -> codepoint_t { return MCStringGetCodepointAtIndex(t_key, i); },
                              t_length, r_index);
}


bool MCArrayIsSequence(MCArrayRef self)
{
    int32_t t_start_index;

    // IsSequence returns true if the sequence starts with 1 only
    return MCArrayIsNumericSequence(self, t_start_index) && t_start_index == 1;
}

static bool get_array_extent(void *context, MCArrayRef p_array, MCNameRef p_key, MCValueRef p_value)
{
	get_array_extent_context_t *ctxt;
	ctxt = (get_array_extent_context_t *)context;

	index_t t_index;
	if (!get_name_as_index(p_key, t_index))
		return false;

	ctxt -> minimum = MCMin(ctxt -> minimum, t_index);
	ctxt -> maximum = MCMax(ctxt -> maximum, t_index);

	return true;
}

bool MCArrayIsNumericSequence(MCArrayRef self, int32_t &r_start_index)
{
    get_array_extent_context_t ctxt;
    ctxt . minimum = INDEX_MAX;
    ctxt . maximum = INDEX_MIN;

    if (MCArrayApply(self, get_array_extent, &ctxt) &&
            (ctxt . maximum - ctxt . minimum + 1) == MCArrayGetCount(self))
    {
        r_start_index = ctxt . minimum;
        return true;
    }

    return false;
}

uint32_t MCCStringLength(const char *p_string)
{
	if (p_string == nil)
		return 0;
	return strlen(p_string);
}

bool MCListAppendCString(MCListRef self, const char *p_cstring)
{
	return MCListAppendNativeChars(self, (const char_t *)p_cstring, MCCStringLength(p_cstring));
}

MCStringLineEndingStyle MCFilesTextLineEndingStyle(void)
{
	switch (MCtextlineendings)
	{
		case 1:
			return kMCStringLineEndingStyleLF;
		case 2:
			return kMCStringLineEndingStyleCR;
		case 3:
			return kMCStringLineEndingStyleCRLF;
		default:
			return kMCStringLineEndingStyleLegacyNative;
	}
}

bool MCStringToDouble(MCStringRef p_string, double& r_real)
{
	char *t_end;
	t_end = nil;

    MCAutoStringRefAsCString t_string;
    t_string . Lock(p_string);

	double t_value;
	t_value = strtod(*t_string, &t_end);

	if (t_end != *t_string + strlen(*t_string))
		return false;

	r_real = t_value;
	return true;
}

bool MCStringToInteger(MCStringRef p_string, integer_t& r_integer)
{
	// OXT-Beyond: The number is read from a native copy of the string.
	//   MCStringGetCString made the string itself native, a character with
	//   no native form becoming "?", and the string is the caller's: a
	//   script's resource or control name, whose every holder then saw the
	//   "?". A string with such a character is no integer either way.
	MCAutoStringRef t_native;
	if (!MCStringNativeCopy(p_string, &t_native))
		return false;

	const char *t_chars;
	t_chars = MCStringGetCString(*t_native);
	if (t_chars == nil)
		return false;

	char *t_end;
	t_end = nil;

	integer_t t_value;
	t_value = strtol(t_chars, &t_end, 10);

	if (t_end != t_chars + strlen(t_chars))
		return false;

	r_integer = t_value;
	return true;
}

void MCCoreImageRegister(void) {
}

void MCCoreImageUnregister(void) {
}

bool MCNotifyIsInitialized(void) {
	return false;
}

// Most of the numbers which get turned into text are whole numbers: counters,
// indices, lengths. This formats one directly, producing exactly the text
// that sprintf("%0*.*f") followed by MCU_strip gives for the same number
// format, and returns false (leaving d untouched) if n is not a whole number
// it can handle.
static bool MCU_r8tos_whole(char *d, real8 n, uint16 fw, uint16 trailing, uint16 force)
{
	// Every whole number up to 2^53 in magnitude is represented exactly.
	if (!(n >= -9007199254740992.0 && n <= 9007199254740992.0))
		return false;

	int64_t t_integer = (int64_t)n;
	if ((real8)t_integer != n)
		return false;

	// Anything but a modest number format is left to sprintf.
	if (fw > 64 || trailing > 64)
		return false;

	// Minus zero is formatted with its sign, as sprintf does; the caller
	// takes the sign off again.
	bool t_negative = std::signbit(n);
	uint64_t t_magnitude = t_negative ? (uint64_t)-t_integer : (uint64_t)t_integer;

	char t_digits[20];
	uint32 t_digit_count = 0;
	do
	{
		t_digits[t_digit_count++] = (char)('0' + t_magnitude % 10);
		t_magnitude /= 10;
	}
	while (t_magnitude != 0);

	// The field width applies to the full text - sign, digits, point and all
	// the trailing places - and is made up with zeros after the sign.
	uint32 t_full_length = (t_negative ? 1 : 0) + t_digit_count + (trailing != 0 ? 1 + trailing : 0);
	uint32 t_padding = fw > t_full_length ? fw - t_full_length : 0;

	// Every trailing place of a whole number is a zero, so stripping leaves
	// only the forced places, and no point if there are none of those.
	uint32 t_places = trailing == 0 ? 0 : (force < trailing ? force : trailing);

	if (t_negative)
		*d++ = '-';
	while (t_padding-- != 0)
		*d++ = '0';
	while (t_digit_count != 0)
		*d++ = t_digits[--t_digit_count];
	if (t_places != 0)
	{
		*d++ = '.';
		while (t_places-- != 0)
			*d++ = '0';
	}
	*d = '\0';

	return true;
}

uint32 MCU_r8tos(char *&d, uint32 &s, real8 n,
                uint16 fw, uint16 trailing, uint16 force)
{
	if (d == NULL || s <  R8L)
	{
		delete d;
		d = new (nothrow) char[R8L];
		s = R8L;
	}
	if (n < 0.0 && n >= -MC_EPSILON)
		n = 0.0;

    if (MCS_isfinite(n))
    {
        if (!MCU_r8tos_whole(d, n, fw, trailing, force))
        {
            sprintf(d, "%0*.*f", fw, trailing, n);
            MCU_strip(d, trailing, force);
        }
    }
    else
    {
        sprintf(d, "%f", n);
    }

	// 2007-09-11: [[ Bug 5321 ]] If the first character is '-', we must check
	//   to see if the value is actually '0', and if it is remove the '-'.
	if (*d == '-')
	{
		bool t_is_zero;
		t_is_zero = true;
		for(char *dptr = d + 1; *dptr != '\0'; ++dptr)
			if (*dptr == 'e')
				break;
			else if (*dptr != '.' && *dptr != '0')
			{
				t_is_zero = false;
				break;
			}

		if (t_is_zero)
			memmove(d, d + 1, strlen(d));
	}

	return strlen(d);
}

bool MCU_r8tos(real8 n, uint16 fw, uint16 trailing, uint16 force, MCStringRef &r_string)
{
	// An outsize number format is left to format into a buffer on the heap,
	// as every format used to.
	if (fw > 64 || trailing > 64)
	{
		char *t_heap_str = nil;
		uint32 t_heap_s = 0;
		if (MCU_r8tos(t_heap_str, t_heap_s, n, fw, trailing, force) == 0)
		{
			delete[] t_heap_str;
			return false;
		}

		MCAutoStringRef t_heap_string;
		if (!MCStringCreateWithCStringAndRelease(t_heap_str, &t_heap_string))
		{
			delete[] t_heap_str;
			return false;
		}

		return MCStringSetNumericValue(*t_heap_string, n) &&
				MCStringCopy(*t_heap_string, r_string);
	}

	// Otherwise the text is formatted into a local buffer: as it is R8L bytes
	// long, the buffer-based MCU_r8tos uses it as it stands rather than
	// allocating one. (The longest text a number can give with at most 64
	// trailing places is 309 digits, a sign, the point and the places.)
	char t_buffer[R8L];
	char *t_str = t_buffer;
	uint32 t_s = R8L;
	uint32 t_length = MCU_r8tos(t_str, t_s, n, fw, trailing, force);
	if (t_length == 0)
		return false;

	MCAutoStringRef t_string;
	if (!MCStringCreateWithNativeChars((const char_t *)t_str, t_length, &t_string))
		return false;

	if (!MCStringSetNumericValue(*t_string, n))
		return false;

	return MCStringCopy(*t_string, r_string);
}

// PoC number-format parse/format for the numberFormat property:
// fw = digits before the point, trailing = digits after it, force =
// trailing plus one when an exponent marker is present. Good enough
// for round-tripping a HyperCard-style format such as "0.00".
bool MCU_setnumberformat(MCStringRef p_format, uint16& r_fw, uint16& r_trailing, uint16& r_force)
{
	MCAutoStringRefAsCString t_cstring;
	if (!t_cstring.Lock(p_format))
		return false;
	const char *t_str = *t_cstring;
	uint16 t_fw = 0, t_trailing = 0, t_force = 0;
	bool t_after_point = false;
	for (const char *p = t_str; *p != '\0'; ++p)
	{
		if (*p == '.')
			t_after_point = true;
		else if (*p >= '0' && *p <= '9')
		{
			if (t_after_point)
				t_trailing++;
			else
				t_fw++;
		}
		else if (*p == 'E' || *p == 'e')
			t_force = t_trailing + 1;
	}
	if (t_fw == 0 && t_trailing == 0)
		return false;
	r_fw = t_fw;
	r_trailing = t_trailing;
	r_force = t_force != 0 ? t_force : t_trailing;
	return true;
}

bool MCU_getnumberformat(uint16 p_fw, uint16 p_trailing, uint16 p_force, MCStringRef& r_format)
{
	char t_buffer[128];
	char *t_out = t_buffer;
	for (uint16 i = 0; i < p_fw && t_out < t_buffer + sizeof(t_buffer) - 1; ++i)
		*t_out++ = '0';
	if (p_trailing > 0)
	{
		*t_out++ = '.';
		for (uint16 i = 0; i < p_trailing && t_out < t_buffer + sizeof(t_buffer) - 1; ++i)
			*t_out++ = '0';
	}
	if (p_force > p_trailing)
		*t_out++ = 'E';
	*t_out = '\0';
	return MCStringCreateWithCString(t_buffer, r_format);
}

// Random generator copied from upstream util.cpp (needed by
// MCMathEvalRandom / the randomSeed property).
#define MC_RAND_N 16
#define MC_RAND_RMASK ((uint32)(1 << (MC_RAND_N - 1)) + (1 << (MC_RAND_N - 1)) - 1)
#define MC_RAND_LOW(x) ((uint32)(x) & MC_RAND_RMASK)
#define MC_RAND_HIGH(x) MC_RAND_LOW((x) >> MC_RAND_N)
#define MC_RAND_MUL(x, y, z) { uint32 l = (uint32)(x) * (uint32)(y); (z)[0] = MC_RAND_LOW(l); (z)[1] = MC_RAND_HIGH(l); }
#define MC_RAND_CARRY(x, y) ((uint32)(x) + (uint32)(y) > MC_RAND_RMASK)
#define MC_RAND_ADDEQU(x, y, z) (z = MC_RAND_CARRY(x, (y)), x = MC_RAND_LOW(x + (y)))
static uint32 s_mc_rand_x[3] = { 0x330E, 0xABCD, 0x1234 };
static uint32 s_mc_rand_a[3] = { 0xE66D, 0xDEEC, 0x5 };
static uint32 s_mc_rand_c = 0xB;

void MCU_srand(void)
{
	s_mc_rand_x[0] = 0x330E;
	s_mc_rand_x[1] = MC_RAND_LOW(MCrandomseed);
	s_mc_rand_x[2] = MC_RAND_HIGH(MCrandomseed);
	s_mc_rand_a[0] = 0xE66D;
	s_mc_rand_a[1] = 0xDEEC;
	s_mc_rand_a[2] = 0x5;
	s_mc_rand_c = 0xB;
}

real8 MCU_drand(void)
{
	static real8 two16m = 1.0 / (1L << MC_RAND_N);
	uint32 p[2], q[2], r[2], carry0, carry1;
	uint32 *x = s_mc_rand_x;
	uint32 *a = s_mc_rand_a;
	uint32 *c_ptr = &s_mc_rand_c;
	MC_RAND_MUL(a[0], x[0], p);
	MC_RAND_ADDEQU(p[0], *c_ptr, carry0);
	MC_RAND_ADDEQU(p[1], carry0, carry1);
	MC_RAND_MUL(a[0], x[1], q);
	MC_RAND_ADDEQU(p[1], q[0], carry0);
	MC_RAND_MUL(a[1], x[0], r);
	x[2] = MC_RAND_LOW(carry0 + carry1 + MC_RAND_CARRY(p[1], r[0]) + q[1] + r[1] + a[0] * x[2] + a[1] * x[1] + a[2] * x[0]);
	x[1] = MC_RAND_LOW(p[1] + r[0]);
	x[0] = MC_RAND_LOW(p[0]);
	return (two16m * (two16m * (two16m * x[0] + x[1]) + x[2]));
}


bool MCMathConvertFromBase10(uint32_t p_value, bool p_negative, integer_t p_dest_base, MCStringRef& r_result)
{
    char_t result[64];
    char_t *dptr = &result[63];
    do
    {
        uint16_t digit = p_value % p_dest_base;
        p_value /= p_dest_base;
        if (digit >= 10)
            *dptr-- = digit - 10 + 'A';
        else
            *dptr-- = digit + '0';
    }
    while (p_value);
    if (p_negative)
        *dptr-- = '-';
    dptr++;

    return MCStringCreateWithNativeChars(dptr, 64 - (dptr - result), r_result);
}

bool MCMathConvertToBase10(MCStringRef p_source, integer_t p_source_base, bool& r_negative, uinteger_t& r_result, bool& r_error)
{
    // Accumulate in 64 bits so that a number too large for 32 bits is an
    // error instead of wrapping around (hex 100000000 used to give 0).
    uint64_t t_value;
    t_value = 0;

    bool t_negative;
    t_negative = false;

    MCAutoStringRefAsNativeChars t_auto_native;
    const char_t* t_native;
    uindex_t t_length;

    if (!t_auto_native . Lock(p_source, t_native, t_length))
        return false;

    // MW-2008-01-31: [[ Bug 5841 ]] Added in some more strict error checking to
    //   stop baseConvert attempting to convert strings with digits outside the
    //   source-base.
    bool t_error;
    t_error = false;

    if (!t_error && t_length == 0)
        t_error = true;

    uint32_t i;
    if (!t_error)
    {
        if (t_native[0] == '+')
            i = 1;
        else if (t_native[0] == '-')
        {
            i = 1;
            t_negative = true;
        }
        else
            i = 0;
    }

    while(!t_error && i < t_length)
    {
        t_value *= p_source_base;
        char_t source = (t_native[i] >= 'a' && t_native[i] <= 'z') ? (char_t)(t_native[i] - 'a' + 'A') : t_native[i]; // PoC: was MCNativeCharUppercase (foundation-private)
        if (isdigit((uint8_t)source))
        {
            if (source - '0' >= p_source_base)
                t_error = true;
            else
                t_value += source - '0';
        }
        else if (source >= 'A' && source < 'A' + p_source_base - 10)
            t_value += source - 'A' + 10;
        else
            t_error = true;

        if (t_value > UINT32_MAX)
            t_error = true;

        i += 1;
    }

    if (t_error)
    {
        r_error = true;
        return false;
    }

    r_negative = t_negative;
    r_result = (uinteger_t)t_value;
    return true;
}

bool MCSRandomData(uindex_t p_size, MCDataRef& r_data)
{
	MCDataRef t_data = nil;
	if (!MCDataCreateMutable(p_size, t_data))
		return false;
	for (uindex_t i = 0; i < p_size; ++i)
	{
		if (!MCDataAppendByte(t_data, (byte_t)(MCU_drand() * 256)))
		{
			MCValueRelease(t_data);
			return false;
		}
	}
	return MCDataMutableCopyAndRelease(t_data, r_data);
}

int32 MCU_any(int32 max)
{
	return (int32)(MCU_drand() * (real8)max);
}

/* WRAPPER */ bool MCU_stoi2(MCStringRef p_string, int16 &r_d)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoi2(MCString(*t_cstring, strlen(*t_cstring)), r_d);
}

bool MCU_stoi2(const MCString &s, int16 &d)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d = MCU_strtol(sptr, l, '\0', done, True, False);
	if (!done || l != 0)
		return False;
	return True;
}

/* WRAPPER */ bool MCU_stoui2(MCStringRef p_string, uint16 &r_d)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoui2(MCString(*t_cstring, strlen(*t_cstring)), r_d);
}

bool MCU_stoui2(const MCString &s, uint16 &d)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d = MCU_strtol(sptr, l, '\0', done, True, False);
	if (!done || l != 0)
		return False;
	return True;
}

bool MCU_stoi2x2(const MCString &s, int16 &d1, int16 &d2)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d1 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	d2 = MCU_strtol(sptr, l, '\0', done, True, False);
	if (!done || l != 0)
		return False;
	return True;
}

/* WRAPPER */ bool MCU_stoi2x2(MCStringRef p_string, int16_t& r_d1, int16_t& r_d2)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoi2x2(MCString(*t_cstring, strlen(*t_cstring)), r_d1, r_d2);
}

bool MCU_stoi2x4(const MCString &s, int16 &d1, int16 &d2, int16 &d3, int16 &d4)
{
	int32_t t_d1, t_d2, t_d3, t_d4;
	if (!MCU_stoi4x4(s, t_d1, t_d2, t_d3, t_d4))
		return False;

	d1 = t_d1;
	d2 = t_d2;
	d3 = t_d3;
	d4 = t_d4;

	return True;
}

/* WRAPPER */ bool MCU_stoi2x4(MCStringRef p_string, int16_t& r_d1, int16_t& r_d2, int16_t& r_d3, int16_t& r_d4)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoi2x4(MCString(*t_cstring, strlen(*t_cstring)), r_d1, r_d2, r_d3, r_d4);
}

/* WRAPPER */ bool MCU_stoi4x4(MCStringRef p_string, int32_t& r_d1, int32_t& r_d2, int32_t& r_d3, int32_t& r_d4)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoi4x4(MCString(*t_cstring, strlen(*t_cstring)), r_d1, r_d2, r_d3, r_d4);
}

bool MCU_stoi4x4(const MCString &s, int32_t &d1, int32_t &d2, int32_t &d3, int32_t &d4)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d1 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	d2 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	d3 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	d4 = MCU_strtol(sptr, l, '\0', done, True, False);
	if (!done || l != 0)
		return False;
	return True;
}

bool MCU_stoi4x2(const MCString &s, int32_t &d1, int32_t &d2)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d1 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	d2 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return False;
	return True;
}

/* WRAPPER */ bool MCU_stoi4(MCStringRef p_string, int32& r_d)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoi4(MCString(*t_cstring, strlen(*t_cstring)), r_d);
}

bool MCU_stoi4(const MCString &s, int32 &d)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d = MCU_strtol(sptr, l, '\0', done);
	if (!done || l != 0)
		return False;
	return True;
}
/* WRAPPER */ bool MCU_stoui4(MCStringRef p_string, uint32 &r_d)
{
    MCAutoStringRefAsCString t_cstring;
    t_cstring . Lock(p_string);
	return True == MCU_stoui4(MCString(*t_cstring, strlen(*t_cstring)), r_d);
}

bool MCU_stoui4(const MCString &s, uint32 &d)
{
	const char *sptr = s.getstring();
	uint32 l = s.getlength();
	bool done;
	d = MCU_strtol(sptr, l, '\0', done);
	if (!done || l != 0)
		return False;
	return True;
}

bool MCU_stoui4x2(MCStringRef p_string, uint32 &r_d1, uint32 &r_d2)
{
    MCAutoStringRefAsCString t_string;
    if (!t_string.Lock(p_string))
        return false;
    const char *sptr = *t_string;
    uint32 l = t_string.Size();
	bool done;
	r_d1 = MCU_strtol(sptr, l, ',', done, True, False);
	if (!done || l == 0)
		return false;
	r_d2 = MCU_strtol(sptr, l, '\0', done, True, False);
	if (!done || l != 0)
		return false;
	return true;
}


/* WRAPPER */ bool MCU_strtol(MCStringRef p_string, int32& r_l)
{
	bool t_converted;
	uint32 l = MCStringGetLength(p_string);
	MCAutoStringRefAsCString t_string;
	if (!t_string.Lock(p_string))
		return false;
    const char *sptr = *t_string;
	r_l = MCU_strtol(sptr, l, '\0', t_converted);
	return True == t_converted;
}

int32 MCU_strtol(const char *&sptr, uint32 &l, int8 p_delim, bool &done,
                bool reals, bool octals)
{
	done = False;
	MCU_skip_spaces(sptr, l);
	if (!l)
		return 0;
	bool negative = False;
	int32 value = 0;
	if (*sptr == '-' || *sptr == '+')
	{
		negative = *sptr == '-';
		sptr++;
		l--;
	}
	if (!l)
		return 0;
	uint32 startlength = l;
	uint16 base = 10;
	if (l && *sptr == '0')
    {
		if (l > 2 && MCS_tolower(*(sptr + 1)) == 'x')
		{
			base = 16;
			sptr += 2;
			l -= 2;
		}
		else if (octals)
        {
            base = 8;
            sptr++;
            l--;
        }
    }
	while (l)
	{
		if (isdigit((uint8)*sptr))
		{
			int32 v = *sptr - '0';
			if (base < 16 && value > MAXINT4 / base - v)  // prevent overflow
				return 0;
			value *= base;
			value += v;
		}
		else
			if (isspace((uint8)*sptr))
			{
				MCU_skip_spaces(sptr, l);
				if (l && *sptr == p_delim)
				{
					sptr++;
					l--;
				}
				break;
			}
			else
				if (l && p_delim && *sptr == p_delim)
				{
					sptr++;
					l--;
					break;
				}
				else
					if (*sptr == '.')
					{
						if (startlength > 1)
						{
							if (reals)
							{
								// MDW-2013-06-09: [[ Bug 10964 ]] Round integral values to nearest
								//   (consistent with getuint4() and round()).
								if (*(sptr+1) > '4')
								{
									value++;
								}
								do
								{
									sptr++;
									l--;
								}
								while (l && isdigit((uint8)*sptr));
							}
							else
								do
								{
									sptr++;
									l--;
								}
								while (l && *sptr == '0');
							if (l == 0)
								break;
							if (*sptr == p_delim || isspace((uint8)*sptr))
							{
								sptr++;
								l--;
								break;
							}
						}
						return 0;
					}
					else
					{
						char t_char = MCS_tolower(*sptr);
						if (base == 16 && t_char >= 'a' && t_char <= 'f')
						{
							value *= base;
							value += t_char - 'a' + 10;
						}
						else
							return 0;
					}
		sptr++;
		l--;
	}
	if (negative)
		value = -value;
	MCU_skip_spaces(sptr, l);
	done = True;
	return value;
}

void MCU_strip(char *sptr, uint16 trailing, uint16 force)
{
	if (trailing == 0)
		return;
	char *eptr = &sptr[strlen(sptr)];
	sptr = strchr(sptr, '.');
	uint16 count = force;
	while (count--)
		sptr++;
	while (--eptr > sptr)
		if (*eptr == '0')
		{
			*eptr = '\0';
			if (*(eptr - 1) == '.')
			{
				*(eptr - 1) = '\0';
				break;
			}
		}
		else
			break;
}

/*
This function is defined as follows:
Let x >= 0 and y > 0.
	x wrap y  := ((x - 1) mod y) + 1
	x wrap -y := x wrap y
	-x wrap y := -(x wrap y)
*/
real8 MCU_fwrap(real8 p_x, real8 p_y)
{
	real8 t_y;
	t_y = p_y > 0 ? p_y : -p_y;
	if (p_x >= 0)
		return (fmod(p_x - 1, t_y) + 1);
	else
		return -(fmod(-p_x - 1, t_y) + 1);

}

bool MCB_error(MCExecContext &ctxt, uint16 line, uint16 pos, uint16 id)
{
	MCAutoStringRefAsCString t_name;
	t_name.Lock(MCNameGetString(ctxt.GetHandler()->getname())); // Lock() converts to a native C string
	debug("ERROR: Line %d:%d (%s)", line, pos, t_name ? *t_name : "(unknown)"); // operator*() gives const char*
	return true;
}

bool MCU_format_color(const MCColor p_color, MCStringRef& r_string)
{
    return MCStringFormat(r_string, "%d,%d,%d", p_color.red >> 8, p_color.green >> 8, p_color.blue >> 8);
}

bool MCU_parsepoints(MCPoint *&points, uindex_t &noldpoints, MCStringRef data)
{
    // This method will parse as much as it can from the string, so we need to
    // nativize first.

	bool allvalid = True;
	uindex_t npoints = 0;
	uint32 l = MCStringGetLength(data);
    MCAutoMallocPointer<char> t_data;
    /* UNCHECKED */ MCStringConvertToCString(data, &t_data);
	const char *sptr = *t_data;
	while (l)
	{
		bool done1, done2;
		// MDW-2013-06-09: [[ Bug 11041 ]] Round non-integer values to nearest.
		int16 i1= (int16)MCU_strtol(sptr, l, ',', done1, True);
		int16 i2 = (int16)MCU_strtol(sptr, l, ',', done2, True);
		while (l && !isdigit((uint8)*sptr) && *sptr != '-' && *sptr != '+')
		{
			l--;
			sptr++;
		}
		if (!done1 || !done2)
		{
			i1 = i2 = MININT2;
			allvalid = False;
		}
		// OXT-Beyond: the points are freed by MCMemoryDeleteArray (by the
		//   caller, or by its MCAutoArray), so they are made by
		//   MCMemoryResizeArray, not by MCU_realloc (new[]). (A point that
		//   cannot be added ends the list there.)
		if (npoints + 1 > noldpoints &&
		    !MCMemoryResizeArray(npoints + 1, points, noldpoints))
			break;
		points[npoints].x = i1;
		points[npoints++].y = i2;
        // At this point we have skipped any CRs, so if the previous two chars
        // are CR (and there is room for two previous CRs) then we append a
        // 'non-point' to indicate a break in path. This ensures we preserve
        // a trailing 'non-point'.
		if (sptr - *t_data >= 2 && *(sptr - 1) == '\n' && *(sptr - 2) == '\n')
		{
			if (npoints + 1 > noldpoints &&
			    !MCMemoryResizeArray(npoints + 1, points, noldpoints))
				break;
			points[npoints].x = MININT2;
			points[npoints++].y = MININT2;
			allvalid = False;
		}
	}
	noldpoints = npoints;
	return allvalid;
}
