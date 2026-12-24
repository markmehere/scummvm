#include "util-core.h"
#include "sysdefs.h"
#include "libfoundation/foundation-filters.h"
#include "globals-core.h"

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
