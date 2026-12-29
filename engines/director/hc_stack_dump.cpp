/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the GNU General
 * Public License v3 as published by the Free Software Foundation.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License that published by
 * the Free Software Foundation.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// Debug dump of HyperCard stack/card/bitmap metadata to pretty-printed
// (tab-indented) JSON, with standard C/C++ only: no JSON library needed
// for fprintf(). Sits alongside the BMP dump in hc_bmap_dump.cpp, in the
// same per-stack directory; see hc_stack_dump.h for the layout.
//
// Where a bitmap goes on screen: a card's own picture is the bitmap its
// bmapid names (a background's picture likewise), and that bitmap's rect
// (its data plane) / mrect (its mask plane) are already in card
// coordinates against the stack's rect, so canvas.left/top is simply
// where to blit the BMP. Background bitmaps are copied alongside each of
// their cards (cards/NNN_card-bkgd-...-bmp-....{bmp,json}) and omitted
// from bitmaps/, which keeps only the rest. Stack sounds go to snds/ as
// AIFFs. Deliberately omitted: the
// raw data/mask bytes (in the BMPs), the card "objects" arrays, text
// style runs beyond nruns, and MCValueRef internals.

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

#include "common/debug.h"
#include "common/path.h"
#include "common/str.h"

#include "hc_bmap_dump.h"
#include "hc_stack_dump.h"
#include "hc/hcnb.h"

namespace Director {

namespace {

void makeDir(const Common::String &path) {
#ifdef _WIN32
	_mkdir(path.c_str());
#else
	mkdir(path.c_str(), 0777);
#endif
}

void indent(FILE *f, int level) {
	for (int i = 0; i < level; ++i)
		fputc('\t', f);
}

// A quoted, escaped JSON string, or null for a NULL char*. Non-ASCII
// (MacRoman) bytes become \u00xx: valid JSON, if not the original byte.
void writeString(FILE *f, const char *s) {
	if (!s) {
		fputs("null", f);
		return;
	}
	fputc('"', f);
	for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
		unsigned char c = *p;
		switch (c) {
		case '"': fputs("\\\"", f); break;
		case '\\': fputs("\\\\", f); break;
		case '\n': fputs("\\n", f); break;
		case '\r': fputs("\\r", f); break;
		case '\t': fputs("\\t", f); break;
		case '\b': fputs("\\b", f); break;
		case '\f': fputs("\\f", f); break;
		default:
			if (c < 0x20 || c >= 0x7f)
				fprintf(f, "\\u%04x", c);
			else
				fputc(c, f);
			break;
		}
	}
	fputc('"', f);
}

void writeBool(FILE *f, bool v) {
	fputs(v ? "true" : "false", f);
}

// { "x": .., "y": .., "width": .., "height": .. } at the given level.
void writeRect(FILE *f, int level, const MCRectangle &r) {
	fputs("{\n", f);
	indent(f, level + 1); fprintf(f, "\"x\": %d,\n", (int)r.x);
	indent(f, level + 1); fprintf(f, "\"y\": %d,\n", (int)r.y);
	indent(f, level + 1); fprintf(f, "\"width\": %u,\n", (unsigned)r.width);
	indent(f, level + 1); fprintf(f, "\"height\": %u\n", (unsigned)r.height);
	indent(f, level);
	fputc('}', f);
}

// One MCHctext list as retained by the no-build (hcnb) layer: a card's
// or background's texts, and any per-button/field text list. Last field of its
// object: no trailing comma.
void writeTextList(FILE *f, int level, const char *name, MCHctext *list) {
	indent(f, level); fprintf(f, "\"%s\": [", name);
	if (!list) {
		fputs("]\n", f);
		return;
	}
	MCHctext *first = list;
	bool isFirst = true;
	do {
		if (!isFirst)
			fputc(',', f);
		isFirst = false;
		fputc('\n', f);
		indent(f, level + 1); fputs("{\n", f);
		indent(f, level + 2); fprintf(f, "\"id\": %u,\n", (unsigned)list->id);
		indent(f, level + 2); fputs("\"card\": ", f); writeBool(f, list->card); fputs(",\n", f);
		indent(f, level + 2); fprintf(f, "\"cid\": %u,\n", (unsigned)list->cid);
		indent(f, level + 2); fprintf(f, "\"nruns\": %u,\n", (unsigned)list->nruns);
		indent(f, level + 2); fputs("\"string\": ", f); writeString(f, list->string); fputc('\n', f);
		indent(f, level + 1); fputc('}', f);
		list = list->next();
	} while (list && list != first);
	fputc('\n', f);
	indent(f, level); fputs("]\n", f);
}

void writeButtons(FILE *f, int level, MCHcstak *stack, MCHcbutton *list) {
	indent(f, level); fputs("\"buttons\": [", f);
	if (!list) {
		fputs("],\n", f);
		return;
	}
	MCHcbutton *first = list;
	bool isFirst = true;
	do {
		if (!isFirst)
			fputc(',', f);
		isFirst = false;
		fputc('\n', f);
		indent(f, level + 1); fputs("{\n", f);
		indent(f, level + 2); fprintf(f, "\"id\": %u,\n", (unsigned)list->id);
		indent(f, level + 2); fputs("\"name\": ", f); writeString(f, list->name); fputs(",\n", f);
		indent(f, level + 2); fputs("\"script\": ", f); writeString(f, list->script); fputs(",\n", f);
		indent(f, level + 2); fputs("\"rect\": ", f); writeRect(f, level + 2, list->rect); fputs(",\n", f);
		indent(f, level + 2); fprintf(f, "\"icon\": %u,\n", (unsigned)list->icon);
		indent(f, level + 2); fprintf(f, "\"titlewidth\": %u,\n", (unsigned)list->titlewidth);
		indent(f, level + 2); fprintf(f, "\"atts\": %u,\n", (unsigned)list->atts);
		indent(f, level + 2); fprintf(f, "\"style\": %u,\n", (unsigned)list->style);
		indent(f, level + 2); fprintf(f, "\"tfont\": %u,\n", (unsigned)list->tfont);
		indent(f, level + 2); fputs("\"tfont_name\": ", f); writeString(f, stack->getfont(list->tfont)); fputs(",\n", f);
		indent(f, level + 2); fprintf(f, "\"tsize\": %u,\n", (unsigned)list->tsize);
		indent(f, level + 2); fprintf(f, "\"tstyle\": %u,\n", (unsigned)list->tstyle);
		indent(f, level + 2); fprintf(f, "\"talign\": %u,\n", (unsigned)list->talign);
		indent(f, level + 2); fprintf(f, "\"hctstyle\": %u,\n", (unsigned)list->hctstyle);
		writeTextList(f, level + 2, "text", list->text);
		indent(f, level + 1); fputc('}', f);
		list = list->next();
	} while (list && list != first);
	fputc('\n', f);
	indent(f, level); fputs("],\n", f);
}

void writeFields(FILE *f, int level, MCHcstak *stack, MCHcfield *list) {
	indent(f, level); fputs("\"fields\": [", f);
	if (!list) {
		fputs("],\n", f);
		return;
	}
	MCHcfield *first = list;
	bool isFirst = true;
	do {
		if (!isFirst)
			fputc(',', f);
		isFirst = false;
		fputc('\n', f);
		indent(f, level + 1); fputs("{\n", f);
		indent(f, level + 2); fprintf(f, "\"id\": %u,\n", (unsigned)list->id);
		indent(f, level + 2); fputs("\"name\": ", f); writeString(f, list->name); fputs(",\n", f);
		indent(f, level + 2); fputs("\"script\": ", f); writeString(f, list->script); fputs(",\n", f);
		indent(f, level + 2); fputs("\"rect\": ", f); writeRect(f, level + 2, list->rect); fputs(",\n", f);
		indent(f, level + 2); fprintf(f, "\"atts\": %u,\n", (unsigned)list->atts);
		indent(f, level + 2); fprintf(f, "\"style\": %u,\n", (unsigned)list->style);
		indent(f, level + 2); fprintf(f, "\"tfont\": %u,\n", (unsigned)list->tfont);
		indent(f, level + 2); fputs("\"tfont_name\": ", f); writeString(f, stack->getfont(list->tfont)); fputs(",\n", f);
		indent(f, level + 2); fprintf(f, "\"tsize\": %u,\n", (unsigned)list->tsize);
		indent(f, level + 2); fprintf(f, "\"tstyle\": %u,\n", (unsigned)list->tstyle);
		indent(f, level + 2); fprintf(f, "\"talign\": %u,\n", (unsigned)list->talign);
		indent(f, level + 2); fprintf(f, "\"theight\": %u,\n", (unsigned)list->theight);
		indent(f, level + 2); fprintf(f, "\"hctstyle\": %u,\n", (unsigned)list->hctstyle);
		writeTextList(f, level + 2, "text", list->text);
		indent(f, level + 1); fputc('}', f);
		list = list->next();
	} while (list && list != first);
	fputc('\n', f);
	indent(f, level); fputs("],\n", f);
}

// "bmap_file": the bitmaps/ BMP for a non-background bitmap, else null
// (background bitmaps live alongside their cards; see the card writer).
void writeBmapFileField(FILE *f, int level, MCHcstak *stack, uint32 bmapid, bool last) {
	int32 seq = hc_bmap_dump_seq_for_id(stack, bmapid);
	indent(f, level); fputs("\"bmap_file\": ", f);
	if (seq >= 0)
		writeString(f, Common::String::format("bitmaps/%03d_bmap-%u.bmp", seq, bmapid).c_str());
	else
		fputs("null", f);
	fputs(last ? "\n" : ",\n", f);
}

// The canvas union of a bitmap's present planes, as in hc_bmap_dump.cpp's
// bmapCanvas() -- where its pixels belong in card coordinates.
bool bmapCanvas(const MCRectangle &rect, const MCRectangle &mrect, bool hasData, bool hasMask,
                int32 &left, int32 &top, int32 &right, int32 &bottom) {
	if (hasData && hasMask) {
		left = rect.x < mrect.x ? rect.x : mrect.x;
		top = rect.y < mrect.y ? rect.y : mrect.y;
		int32 dataRight = rect.x + rect.width;
		int32 maskRight = mrect.x + mrect.width;
		right = dataRight > maskRight ? dataRight : maskRight;
		int32 dataBottom = rect.y + rect.height;
		int32 maskBottom = mrect.y + mrect.height;
		bottom = dataBottom > maskBottom ? dataBottom : maskBottom;
	} else if (hasData) {
		left = rect.x; top = rect.y;
		right = left + rect.width; bottom = top + rect.height;
	} else if (hasMask) {
		left = mrect.x; top = mrect.y;
		right = left + mrect.width; bottom = top + mrect.height;
	} else {
		return false;
	}
	return right > left && bottom > top;
}

FILE *openJson(const Common::String &path) {
	FILE *f = fopen(path.c_str(), "wb");
	if (!f)
		warning("hc_dump_stack_json: cannot open '%s'", path.c_str());
	return f;
}

bool closeJson(FILE *f) {
	return fclose(f) == 0;
}

void put16BE(FILE *f, uint16 v) {
	fputc((v >> 8) & 0xff, f);
	fputc(v & 0xff, f);
}

void put32BE(FILE *f, uint32 v) {
	fputc((v >> 24) & 0xff, f);
	fputc((v >> 16) & 0xff, f);
	fputc((v >> 8) & 0xff, f);
	fputc(v & 0xff, f);
}

// AIFF sample rates are 80-bit IEEE extended (sign, biased exponent,
// 64-bit mantissa with explicit integer bit); here only integer Hz.
void putRateBE(FILE *f, uint32 rate) {
	if (rate == 0) {
		for (int i = 0; i < 10; ++i)
			fputc(0, f);
		return;
	}
	int exp = 0;
	for (uint32 t = rate; t > 1; t >>= 1)
		exp++;
	uint64 mantissa = (uint64)rate << (63 - exp);
	put16BE(f, (uint16)(16383 + exp));
	for (int i = 7; i >= 0; --i)
		fputc((mantissa >> (i * 8)) & 0xff, f);
}

// "name-id" (“id” alone when unnamed); HyperCard finds sounds by name,
// so the name leads and the (usually irrelevant) id only disambiguates.
Common::String soundFileStem(const MCHcsnd *snd) {
	Common::String name;
	if (snd->m_name) {
		MCAutoStringRefAsCString t_name_str;
		/* UNCHECKED */ t_name_str.Lock(MCNameGetString(snd->m_name));
		const char *t_name = *t_name_str;
		if (t_name)
			name = t_name;
	}
	for (uint i = 0; i < name.size(); ++i) {
		char c = name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
			name.setChar('_', i);
	}
	if (name.size() > 200)
		name.erase(200);
	if (name.empty())
		return Common::String::format("%u", (unsigned)snd->id);
	return Common::String::format("%s-%u", name.c_str(), (unsigned)snd->id);
}

// One MCHcsnd as an AIFF file. import() leaves 8-bit samples signed and
// 16-bit samples big-endian -- exactly AIFF's layout -- so the bytes go
// out unchanged; routing them through host-order int16s would byte-swap
// the 16-bit sounds on little-endian hosts.
bool writeSoundAiff(const Common::String &path, const MCHcsnd *snd) {
	if (!snd->data || snd->size == 0 || snd->rate == 0 ||
	    (snd->channels != 1 && snd->channels != 2) ||
	    (snd->width != 1 && snd->width != 2)) {
		warning("hc_dump_stack_json: skipping sound id %u in '%s'", (unsigned)snd->id, path.c_str());
		return false;
	}
	uint32 frameSize = (uint32)snd->channels * snd->width;
	uint32 frames = snd->size / frameSize;
	if (frames == 0)
		return false;
	uint32 dataSize = frames * frameSize;
	uint32 pad = dataSize & 1; // chunks are even-sized

	FILE *f = fopen(path.c_str(), "wb");
	if (!f) {
		warning("hc_dump_stack_json: cannot open '%s'", path.c_str());
		return false;
	}
	fwrite("FORM", 1, 4, f);
	put32BE(f, 4 + (8 + 18) + (8 + 8 + dataSize) + pad);
	fwrite("AIFF", 1, 4, f);
	fwrite("COMM", 1, 4, f);
	put32BE(f, 18);
	put16BE(f, snd->channels);
	put32BE(f, frames);
	put16BE(f, snd->width * 8);
	putRateBE(f, snd->rate);
	fwrite("SSND", 1, 4, f);
	put32BE(f, 8 + dataSize);
	put32BE(f, 0); // offset
	put32BE(f, 0); // block size
	fwrite(snd->data, 1, dataSize, f);
	if (pad)
		fputc(0, f);
	bool ok = ferror(f) == 0;
	if (fclose(f) != 0)
		ok = false;
	if (!ok)
		warning("hc_dump_stack_json: cannot write '%s'", path.c_str());
	return ok;
}

// A background as one JSON object; written both to backgrounds/ and,
// with seq = the owning card's sequence and cardId set, alongside it.
// No "objects" array (not renderable). "text" last: no trailing comma.
void writeBackgroundJson(FILE *f, MCHcstak *stack, MCHcbkgd *bkgd, uint32 seq, int32 cardId) {
	fputs("{\n", f);
	indent(f, 1); fputs("\"type\": \"background\",\n", f);
	indent(f, 1); fprintf(f, "\"seq\": %u,\n", seq);
	if (cardId >= 0) {
		indent(f, 1); fprintf(f, "\"card_id\": %d,\n", (int)cardId);
	}
	indent(f, 1); fprintf(f, "\"id\": %u,\n", (unsigned)bkgd->id);
	indent(f, 1); fputs("\"name\": ", f); writeString(f, bkgd->name); fputs(",\n", f);
	indent(f, 1); fputs("\"script\": ", f); writeString(f, bkgd->script); fputs(",\n", f);
	indent(f, 1); fprintf(f, "\"atts\": %u,\n", (unsigned)bkgd->atts);
	indent(f, 1); fprintf(f, "\"bkgdid\": %u,\n", (unsigned)bkgd->bkgdid);
	indent(f, 1); fprintf(f, "\"nextid\": %u,\n", (unsigned)bkgd->nextid);
	indent(f, 1); fprintf(f, "\"bmapid\": %u,\n", (unsigned)bkgd->bmapid);
	writeBmapFileField(f, 1, stack, bkgd->bmapid, false);
	indent(f, 1); fprintf(f, "\"nobjects\": %u,\n", (unsigned)bkgd->nobjects);
	writeButtons(f, 1, stack, bkgd->hcbuttons);
	writeFields(f, 1, stack, bkgd->hcfields);
	writeTextList(f, 1, "texts", bkgd->hctexts);
	fputs("}\n", f);
}

// One bitmap's metadata JSON. bmpFile is the stack-relative BMP path
// (empty = none); cardId/bkgdId >= 0 mark a copy relocated alongside a
// card, whose seq is then the card's sequence.
bool writeBitmapJsonFile(const Common::String &path, MCHcstak *stack, const MCHcbmap *bmap,
                         uint32 seq, const Common::String &bmpFile, int32 cardId, int32 bkgdId) {
	FILE *f = openJson(path);
	if (!f)
		return false;
	bool hasData = bmap->data != NULL && bmap->rect.width != 0 && bmap->rect.height != 0;
	bool hasMask = bmap->mask != NULL && bmap->mrect.width != 0 && bmap->mrect.height != 0;
	int32 left = 0, top = 0, right = 0, bottom = 0;
	bool hasPixels = bmapCanvas(bmap->rect, bmap->mrect, hasData, hasMask, left, top, right, bottom);

	fputs("{\n", f);
	indent(f, 1); fputs("\"type\": \"bitmap\",\n", f);
	indent(f, 1); fprintf(f, "\"seq\": %u,\n", seq);
	indent(f, 1); fprintf(f, "\"id\": %u,\n", (unsigned)bmap->id);
	if (cardId >= 0) {
		indent(f, 1); fprintf(f, "\"card_id\": %d,\n", (int)cardId);
	}
	if (bkgdId >= 0) {
		indent(f, 1); fprintf(f, "\"bkgd_id\": %d,\n", (int)bkgdId);
	}
	indent(f, 1); fputs("\"visible\": ", f); writeBool(f, bmap->visible); fputs(",\n", f);
	indent(f, 1); fprintf(f, "\"xhot\": %u,\n", (unsigned)bmap->xhot);
	indent(f, 1); fprintf(f, "\"yhot\": %u,\n", (unsigned)bmap->yhot);
	indent(f, 1); fputs("\"has_data\": ", f); writeBool(f, hasData); fputs(",\n", f);
	indent(f, 1); fputs("\"has_mask\": ", f); writeBool(f, hasMask); fputs(",\n", f);
	indent(f, 1); fputs("\"bmp_file\": ", f);
	if (hasPixels && !bmpFile.empty())
		writeString(f, bmpFile.c_str());
	else
		fputs("null", f);
	fputs(",\n", f);
	indent(f, 1); fputs("\"data_rect\": ", f); writeRect(f, 1, bmap->rect); fputs(",\n", f);
	indent(f, 1); fputs("\"mask_rect\": ", f); writeRect(f, 1, bmap->mrect); fputs(",\n", f);
	indent(f, 1); fputs("\"canvas\": ", f);
	if (hasPixels) {
		fputs("{\n", f);
		indent(f, 2); fprintf(f, "\"left\": %d,\n", (int)left);
		indent(f, 2); fprintf(f, "\"top\": %d,\n", (int)top);
		indent(f, 2); fprintf(f, "\"width\": %d,\n", (int)(right - left));
		indent(f, 2); fprintf(f, "\"height\": %d,\n", (int)(bottom - top));
		indent(f, 2); fprintf(f, "\"right\": %d,\n", (int)right);
		indent(f, 2); fprintf(f, "\"bottom\": %d\n", (int)bottom);
		indent(f, 1); fputc('}', f);
	} else {
		fputs("null", f);
	}
	fputs(",\n", f);

	indent(f, 1); fputs("\"referenced_by_cards\": [", f);
	bool isFirst = true;
	if (stack->hccards) {
		MCHccard *cfirst = stack->hccards;
		MCHccard *card = cfirst;
		do {
			if (card->bmapid == bmap->id) {
				fprintf(f, "%s%u", isFirst ? "" : ", ", (unsigned)card->id);
				isFirst = false;
			}
			card = card->next();
		} while (card && card != cfirst);
	}
	fputs("],\n", f);
	indent(f, 1); fputs("\"referenced_by_backgrounds\": [", f);
	isFirst = true;
	if (stack->hcbkgds) {
		MCHcbkgd *bfirst = stack->hcbkgds;
		MCHcbkgd *bkgd = bfirst;
		do {
			if (bkgd->bmapid == bmap->id) {
				fprintf(f, "%s%u", isFirst ? "" : ", ", (unsigned)bkgd->id);
				isFirst = false;
			}
			bkgd = bkgd->next();
		} while (bkgd && bkgd != bfirst);
	}
	fputs("]\n", f);
	fputs("}\n", f);
	return closeJson(f);
}

bool scriptHasText(const char *s) {
	if (!s)
		return false;
	for (; *s; ++s) {
		if (!isspace((unsigned char)*s))
			return true;
	}
	return false;
}

// Does the trimmed line [start,end) begin with this exact word (case-
// insensitive, so "on", "if", "else", "end" as whole first words)?
bool firstWordIs(const char *start, const char *end, const char *word) {
	size_t len = strlen(word);
	if ((size_t)(end - start) < len)
		return false;
	for (size_t i = 0; i < len; ++i) {
		if (tolower((unsigned char)start[i]) != word[i])
			return false;
	}
	return end - start == (ptrdiff_t)len || !isalpha((unsigned char)start[len]);
}

// Does the trimmed line [start,end) end with this exact word (case-
// insensitive, so "then" as a whole last word)?
bool lastWordIs(const char *start, const char *end, const char *word) {
	size_t len = strlen(word);
	if ((size_t)(end - start) < len)
		return false;
	const char *w = end - len;
	for (size_t i = 0; i < len; ++i) {
		if (tolower((unsigned char)w[i]) != word[i])
			return false;
	}
	return w == start || !isalpha((unsigned char)w[-1]);
}

// Re-indent a raw HyperTalk script (two spaces per level): indent after
// a line beginning "on", "if" ending in "then" (a trailing
// "then <statement>" is a single-line if, so no indent and no matching
// "end"), and the other block openers ("repeat", "while", "try"),
// deindent before "end", and deindent before then re-indent after
// "else" (the else line sits shallower).
void writeIndentedScript(FILE *f, const char *script) {
	int level = 0;
	const char *p = script;
	while (*p) {
		const char *start = p;
		while (*p && *p != '\n' && *p != '\r')
			++p;
		const char *end = p;
		if (*p == '\r' && p[1] == '\n')
			p += 2;
		else if (*p)
			++p;
		while (start < end && isspace((unsigned char)*start))
			++start;
		while (end > start && isspace((unsigned char)end[-1]))
			--end;
		if (start == end) {
			fputc('\n', f);
			continue;
		}
		bool isEnd = firstWordIs(start, end, "end");
		bool isElse = firstWordIs(start, end, "else");
		if ((isEnd || isElse) && level > 0)
			--level;
		for (int i = 0; i < level; ++i)
			fputs("  ", f);
		fwrite(start, 1, (size_t)(end - start), f);
		fputc('\n', f);
		if (isElse)
			++level;
		else if (firstWordIs(start, end, "on") ||
		         (firstWordIs(start, end, "if") && lastWordIs(start, end, "then")) ||
		         firstWordIs(start, end, "repeat") || firstWordIs(start, end, "while") ||
		         firstWordIs(start, end, "try"))
			++level;
	}
}

bool writeScriptSection(FILE *f, const char *label, const char *script, bool &isFirst) {
	if (!scriptHasText(script))
		return false;
	if (!isFirst)
		fputc('\n', f);
	isFirst = false;
	fprintf(f, "// %s\n", label);
	writeIndentedScript(f, script);
	return true;
}

// One layer's scripts as a readable .txt: the owner ("card" or
// "background") first, then its buttons, then its fields, skipping
// null/empty scripts. No file at all when nothing was written.
bool writeScriptsFile(const Common::String &path, const char *ownerLabel, const char *ownerScript,
                      MCHcbutton *buttons, MCHcfield *fields) {
	FILE *f = fopen(path.c_str(), "wb");
	if (!f) {
		warning("hc_dump_stack_json: cannot open '%s'", path.c_str());
		return false;
	}
	bool isFirst = true;
	bool any = false;
	if (writeScriptSection(f, ownerLabel, ownerScript, isFirst))
		any = true;
	if (buttons) {
		uint32 index = 0;
		MCHcbutton *first = buttons;
		MCHcbutton *button = first;
		do {
			if (writeScriptSection(f, Common::String::format("buttons[%u]", index).c_str(), button->script, isFirst))
				any = true;
			index++;
			button = button->next();
		} while (button && button != first);
	}
	if (fields) {
		uint32 index = 0;
		MCHcfield *first = fields;
		MCHcfield *field = first;
		do {
			if (writeScriptSection(f, Common::String::format("fields[%u]", index).c_str(), field->script, isFirst))
				any = true;
			index++;
			field = field->next();
		} while (field && field != first);
	}
	bool ok = closeJson(f);
	if (!any) {
		remove(path.c_str());
		return false;
	}
	return ok;
}

// Backgrounds whose bitmap must NOT join the collected array (see
// hc_dump_stack_json): specific background ids, and specific bitmap ids
// (the last entry's 9153 is a bitmap id; its background 28607 is already
// listed). Ids are filtered across all stacks: they are effectively
// unique, and this curation is debug-only, not correctness-critical.
const uint32 kExcludedBkgdIds[] = {
	11239, 2538, 7727, 4149, 2792, 18770, 6577, 2520, 28607, 37476, 2537, 8159, 16273
};
const uint32 kExcludedBmapIds[] = {
	4491, 5568, 7014, 5165, 6851, 2645, 10188, 13939, 30317, 37776, 5142, 10794, 16643, 9153
};

bool idInList(uint32 id, const uint32 *ids, uint count) {
	for (uint i = 0; i < count; ++i) {
		if (ids[i] == id)
			return true;
	}
	return false;
}

// The CO.Intro and CO.Resource stacks contribute no backgrounds at all.
// Matched on the stack file's base name, and on its dump directory name
// ("CO.Intro-1", "CO.Resource-0") in case of odd paths.
bool isExcludedStack(const Common::Path &stackPath, uint stackIndex) {
	Common::String base = stackPath.baseName();
	if (base == "CO.Intro" || base == "CO.Resource")
		return true;
	Common::String dumpName = Common::String::format("%s", base.c_str());
	return dumpName == "CO.Intro" || dumpName == "CO.Resource";
}

// Add a card's background bitmap to the collected set, once only. A card
// with no background (bkgd NULL) or a background with no bitmap (bmap
// NULL) changes nothing, as do the excluded stacks/backgrounds above.
bool addBackgroundBitmap(Common::Array<MCHcbmap *> &backgrounds, MCHcbkgd *bkgd, MCHcbmap *bmap,
                         bool stackExcluded) {
	if (stackExcluded || !bkgd || !bmap)
		return false;
	if (idInList(bkgd->id, kExcludedBkgdIds, sizeof(kExcludedBkgdIds) / sizeof(kExcludedBkgdIds[0])) ||
	    idInList(bkgd->bmapid, kExcludedBmapIds, sizeof(kExcludedBmapIds) / sizeof(kExcludedBmapIds[0])))
		return false;
	for (uint i = 0; i < backgrounds.size(); ++i) {
		if (backgrounds[i] == bmap)
			return false; // already collected (e.g. via another card sharing this background)
	}
	backgrounds.push_back(bmap);
	return true;
}

} // End of anonymous namespace

void hc_populate_interesting(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex,
							   Common::Array<HCInterestingCard> &cards) {
	if (!stack)
		return;
	// Collected cards skip this whole stack when excluded.
	const bool stackExcluded = isExcludedStack(stackPath, stackIndex);
	if (stackExcluded || !stack->hccards)
		return;

	// The first card using each background bitmap is the interesting one;
	// later cards on the same background add nothing yet (their own
	// pictures/buttons are not rendered). Deduplication is unchanged from
	// when the bitmaps themselves were collected: seenBackgrounds only
	// ever holds this stack's bitmaps, and pointers from another stack
	// could never have matched anyway.
	Common::Array<MCHcbmap *> seenBackgrounds;
	MCHccard *first = stack->hccards;
	MCHccard *card = first;
	do {
		MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
		MCHcbmap *bkgdBmap = bkgd ? stack->getbmap(bkgd->bmapid) : NULL;
		if (addBackgroundBitmap(seenBackgrounds, bkgd, bkgdBmap, false)) {
			HCInterestingCard interesting;
			interesting.stack = stack;
			interesting.card = card;
			cards.push_back(interesting);
		}
		card = card->next();
	} while (card && card != first);
}

uint32 hc_dump_stack_json(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex,
                          Common::Array<MCHcbmap *> &backgroundBitmaps) {
	if (!stack)
		return 0;

	Common::String dir = hc_dump_dir_for_stack(stackPath, stackIndex);
	Common::String cardsDir = dir + "/cards";
	Common::String bkgdsDir = dir + "/backgrounds";
	Common::String bmapsDir = dir + "/bitmaps";
	Common::String sndsDir = dir + "/snds";
	makeDir(cardsDir);
	makeDir(bkgdsDir);
	makeDir(bmapsDir);
	makeDir(sndsDir);

	// Collected background bitmaps skip this whole stack when excluded.
	const bool stackExcluded = isExcludedStack(stackPath, stackIndex);
	uint32 written = 0;

	// ---- stack.json ----
	{
		FILE *f = openJson(dir + "/stack.json");
		if (f) {
			fputs("{\n", f);
			indent(f, 1); fputs("\"type\": \"stack\",\n", f);
			indent(f, 1); fputs("\"source_path\": ", f); writeString(f, stackPath.toString('/').c_str()); fputs(",\n", f);
			indent(f, 1); fputs("\"name\": ", f); writeString(f, stack->name); fputs(",\n", f);
			indent(f, 1); fputs("\"script\": ", f); writeString(f, stack->script); fputs(",\n", f);
			indent(f, 1); fputs("\"rect\": ", f); writeRect(f, 1, stack->rect); fputs(",\n", f);
			indent(f, 1); fprintf(f, "\"right\": %d,\n", (int)stack->rect.x + stack->rect.width);
			indent(f, 1); fprintf(f, "\"bottom\": %d,\n", (int)stack->rect.y + stack->rect.height);
			indent(f, 1); fprintf(f, "\"npages\": %u,\n", (unsigned)stack->npages);
			indent(f, 1); fprintf(f, "\"pagesize\": %u,\n", (unsigned)stack->pagesize);
			indent(f, 1); fprintf(f, "\"firstbkgd\": %u,\n", (unsigned)stack->firstbkgd);
			indent(f, 1); fprintf(f, "\"nfonts\": %u,\n", (unsigned)stack->nfonts);
			indent(f, 1); fprintf(f, "\"natts\": %u,\n", (unsigned)stack->natts);

			indent(f, 1); fputs("\"fonts\": [", f);
			for (uint16 i = 0; stack->fonts && i < stack->nfonts; ++i) {
				fprintf(f, "%s\n", i ? "," : "");
				indent(f, 2); fputs("{\n", f);
				indent(f, 3); fprintf(f, "\"id\": %u,\n", (unsigned)stack->fonts[i].id);
				indent(f, 3); fputs("\"name\": ", f); writeString(f, stack->fonts[i].name); fputc('\n', f);
				indent(f, 2); fputc('}', f);
			}
			if (stack->nfonts) fputc('\n', f);
			indent(f, 1); fputs("],\n", f);

			indent(f, 1); fputs("\"text_atts\": [", f);
			for (uint16 i = 0; stack->atts && i < stack->natts; ++i) {
				fprintf(f, "%s\n", i ? "," : "");
				indent(f, 2); fputs("{\n", f);
				indent(f, 3); fprintf(f, "\"id\": %u,\n", (unsigned)stack->atts[i].id);
				indent(f, 3); fprintf(f, "\"fid\": %u,\n", (unsigned)stack->atts[i].fid);
				indent(f, 3); fputs("\"font\": ", f); writeString(f, stack->getfont(stack->atts[i].fid)); fputs(",\n", f);
				indent(f, 3); fprintf(f, "\"size\": %u,\n", (unsigned)stack->atts[i].size);
				indent(f, 3); fprintf(f, "\"style\": %u\n", (unsigned)stack->atts[i].style);
				indent(f, 2); fputc('}', f);
			}
			if (stack->natts) fputc('\n', f);
			indent(f, 1); fputs("],\n", f);

			indent(f, 1); fputs("\"list_pages\": [", f);
			for (uint32 i = 0; stack->listpageids && stack->listpagecounts && i < stack->nlistpages; ++i) {
				fprintf(f, "%s\n", i ? "," : "");
				indent(f, 2); fputs("{\n", f);
				indent(f, 3); fprintf(f, "\"page_id\": %u,\n", (unsigned)stack->listpageids[i]);
				indent(f, 3); fprintf(f, "\"card_count\": %u\n", (unsigned)stack->listpagecounts[i]);
				indent(f, 2); fputc('}', f);
			}
			if (stack->nlistpages) fputc('\n', f);
			indent(f, 1); fputs("]\n", f);
			fputs("}\n", f);
			if (closeJson(f))
				written++;
		}
	}

	writeScriptsFile(dir + "/stack-scripts.txt", stack->name, stack->script, nullptr, nullptr);

		// ---- cards/: card JSON, its background + background bitmap alongside
	// it, and the card/background script .txt files ----
	if (stack->hccards) {
		uint32 seq = 0;
		MCHccard *first = stack->hccards;
		MCHccard *card = first;
		do {
			MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
			MCHcbmap *bkgdBmap = bkgd ? stack->getbmap(bkgd->bmapid) : NULL;
			addBackgroundBitmap(backgroundBitmaps, bkgd, bkgdBmap, stackExcluded);
			Common::String cardStem = Common::String::format("%03u_card-%u", seq, card->id);
			Common::String bkgdStem;
			Common::String bkgdBmpStem;
			if (bkgd) {
				bkgdStem = Common::String::format("%03u_card-bkgd-%u", seq, bkgd->id);
				bkgdBmpStem = Common::String::format("%s-bmp-%u", bkgdStem.c_str(), bkgd->bmapid);
			}

			FILE *f = openJson(cardsDir + "/" + cardStem + ".json");
			if (f) {
				fputs("{\n", f);
				indent(f, 1); fputs("\"type\": \"card\",\n", f);
				indent(f, 1); fprintf(f, "\"seq\": %u,\n", seq);
				indent(f, 1); fprintf(f, "\"id\": %u,\n", (unsigned)card->id);
				indent(f, 1); fputs("\"name\": ", f); writeString(f, card->name); fputs(",\n", f);
				indent(f, 1); fputs("\"script\": ", f); writeString(f, card->script); fputs(",\n", f);
				indent(f, 1); fprintf(f, "\"atts\": %u,\n", (unsigned)card->atts);
				indent(f, 1); fprintf(f, "\"bkgdid\": %u,\n", (unsigned)card->bkgdid);
				indent(f, 1); fputs("\"bkgd_file\": ", f);
				writeString(f, bkgd ? Common::String("cards/" + bkgdStem + ".json").c_str() : NULL); fputs(",\n", f);
				indent(f, 1); fprintf(f, "\"bmapid\": %u,\n", (unsigned)card->bmapid);
				writeBmapFileField(f, 1, stack, card->bmapid, false);
				indent(f, 1); fputs("\"bkgd_bmap_file\": ", f);
				writeString(f, bkgdBmap ? Common::String("cards/" + bkgdBmpStem + ".bmp").c_str() : NULL); fputs(",\n", f);
				indent(f, 1); fprintf(f, "\"nobjects\": %u,\n", (unsigned)card->nobjects);
				writeButtons(f, 1, stack, card->hcbuttons);
				writeFields(f, 1, stack, card->hcfields);
				writeTextList(f, 1, "texts", card->hctexts);
				fputs("}\n", f);
				if (closeJson(f))
					written++;
			}

			if (bkgd) {
				FILE *bf = openJson(cardsDir + "/" + bkgdStem + ".json");
				if (bf) {
					writeBackgroundJson(bf, stack, bkgd, seq, (int32)card->id);
					if (closeJson(bf))
						written++;
				}
				if (bkgdBmap) {
					hc_write_bmap_bmp(bkgdBmap, cardsDir + "/" + bkgdBmpStem + ".bmp");
					if (writeBitmapJsonFile(cardsDir + "/" + bkgdBmpStem + ".json", stack, bkgdBmap,
					                       seq, "cards/" + bkgdBmpStem + ".bmp",
					                       (int32)card->id, (int32)bkgd->id))
						written++;
				}
				if (writeScriptsFile(cardsDir + "/" + cardStem + "-bkg-" +
				                       Common::String::format("%u", bkgd->id) + "-scripts.txt",
				                       "background", bkgd->script, bkgd->hcbuttons, bkgd->hcfields))
					written++;
			}
			if (writeScriptsFile(cardsDir + "/" + cardStem + "-scripts.txt",
			                       "card", card->script, card->hcbuttons, card->hcfields))
				written++;
			seq++;
			card = card->next();
		} while (card && card != first);
	}

	// ---- backgrounds/NNN_bkgd-<id>.json ----
	if (stack->hcbkgds) {
		uint32 seq = 0;
		MCHcbkgd *first = stack->hcbkgds;
		MCHcbkgd *bkgd = first;
		do {
			Common::String path = Common::String::format("%s/%03u_bkgd-%u.json",
				bkgdsDir.c_str(), seq, bkgd->id);
			FILE *f = openJson(path);
			if (f) {
				writeBackgroundJson(f, stack, bkgd, seq, -1);
				if (closeJson(f))
					written++;
			}
			seq++;
			bkgd = bkgd->next();
		} while (bkgd && bkgd != first);
	}

	// ---- bitmaps/NNN_bmap-<id>.json: non-background bitmaps only
	// (background ones were copied alongside their cards above; NNN is
	// the compact sequence hc_dump_stack_bmaps() numbers the BMPs with) ----
	if (stack->hcbmaps) {
		uint32 seq = 0;
		MCHcbmap *first = stack->hcbmaps;
		MCHcbmap *bmap = first;
		do {
			if (!hc_is_background_bmap(stack, bmap->id)) {
			Common::String path = Common::String::format("%s/%03u_bmap-%u.json",
				bmapsDir.c_str(), seq, bmap->id);
			FILE *f = openJson(path);
			if (f) {
				bool hasData = bmap->data != NULL && bmap->rect.width != 0 && bmap->rect.height != 0;
				bool hasMask = bmap->mask != NULL && bmap->mrect.width != 0 && bmap->mrect.height != 0;
				int32 left = 0, top = 0, right = 0, bottom = 0;
				bool hasPixels = bmapCanvas(bmap->rect, bmap->mrect, hasData, hasMask, left, top, right, bottom);

				fputs("{\n", f);
				indent(f, 1); fputs("\"type\": \"bitmap\",\n", f);
				indent(f, 1); fprintf(f, "\"seq\": %u,\n", seq);
				indent(f, 1); fprintf(f, "\"id\": %u,\n", (unsigned)bmap->id);
				indent(f, 1); fputs("\"visible\": ", f); writeBool(f, bmap->visible); fputs(",\n", f);
				indent(f, 1); fprintf(f, "\"xhot\": %u,\n", (unsigned)bmap->xhot);
				indent(f, 1); fprintf(f, "\"yhot\": %u,\n", (unsigned)bmap->yhot);
				indent(f, 1); fputs("\"has_data\": ", f); writeBool(f, hasData); fputs(",\n", f);
				indent(f, 1); fputs("\"has_mask\": ", f); writeBool(f, hasMask); fputs(",\n", f);
				indent(f, 1); fputs("\"bmp_file\": ", f);
				if (hasPixels)
					writeString(f, Common::String::format("bitmaps/%03u_bmap-%u.bmp", seq, bmap->id).c_str());
				else
					fputs("null", f);
				fputs(",\n", f);
				indent(f, 1); fputs("\"data_rect\": ", f); writeRect(f, 1, bmap->rect); fputs(",\n", f);
				indent(f, 1); fputs("\"mask_rect\": ", f); writeRect(f, 1, bmap->mrect); fputs(",\n", f);
				indent(f, 1); fputs("\"canvas\": ", f);
				if (hasPixels) {
					fputs("{\n", f);
					indent(f, 2); fprintf(f, "\"left\": %d,\n", (int)left);
					indent(f, 2); fprintf(f, "\"top\": %d,\n", (int)top);
					indent(f, 2); fprintf(f, "\"width\": %d,\n", (int)(right - left));
					indent(f, 2); fprintf(f, "\"height\": %d,\n", (int)(bottom - top));
					indent(f, 2); fprintf(f, "\"right\": %d,\n", (int)right);
					indent(f, 2); fprintf(f, "\"bottom\": %d\n", (int)bottom);
					indent(f, 1); fputc('}', f);
				} else {
					fputs("null", f);
				}
				fputs(",\n", f);

				// Cards/backgrounds whose picture this bitmap is.
				indent(f, 1); fputs("\"referenced_by_cards\": [", f);
				bool isFirst = true;
				if (stack->hccards) {
					MCHccard *cfirst = stack->hccards;
					MCHccard *card = cfirst;
					do {
						if (card->bmapid == bmap->id) {
							fprintf(f, "%s%u", isFirst ? "" : ", ", (unsigned)card->id);
							isFirst = false;
						}
						card = card->next();
					} while (card && card != cfirst);
				}
				fputs("],\n", f);
				indent(f, 1); fputs("\"referenced_by_backgrounds\": [", f);
				isFirst = true;
				if (stack->hcbkgds) {
					MCHcbkgd *bfirst = stack->hcbkgds;
					MCHcbkgd *bkgd = bfirst;
					do {
						if (bkgd->bmapid == bmap->id) {
							fprintf(f, "%s%u", isFirst ? "" : ", ", (unsigned)bkgd->id);
							isFirst = false;
						}
						bkgd = bkgd->next();
					} while (bkgd && bkgd != bfirst);
				}
				fputs("]\n", f);
				fputs("}\n", f);
				if (closeJson(f))
					written++;
			}
			seq++;
			}
			bmap = bmap->next();
		} while (bmap && bmap != first);
	}

	// ---- snds/<name>-<id>.aiff (id alone when unnamed) ----
	uint32 soundsWritten = 0;
	if (stack->snds) {
		MCHcsnd *first = stack->snds;
		MCHcsnd *snd = first;
		do {
			if (writeSoundAiff(sndsDir + "/" + soundFileStem(snd) + ".aiff", snd))
				soundsWritten++;
			snd = snd->next();
		} while (snd && snd != first);
	}

	debug("osmo hc json: wrote %u JSON/script file(s) and %u sound file(s) for '%s' to '%s'",
	      written, soundsWritten, stackPath.toString('/').c_str(), dir.c_str());
	return written;
}

} // End of namespace Director
