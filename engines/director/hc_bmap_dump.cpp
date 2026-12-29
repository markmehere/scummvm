/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License that published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// Debug dump of HyperCard bitmaps to plain BMP files, with standard
// C/C++ only: ScummVM has no temporary directory of its own to offer.
// This is for inspecting what the importer produced; remove it (and the
// call site) once the bitmaps are displayed properly.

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
#include "common/rect.h"
#include "common/str.h"
#include "graphics/managed_surface.h"

#include "hc_bmap_dump.h"
#include "hc/hcnb.h"

namespace Director {

namespace {

// Palette indices in the BMPs written below.
const byte kPixelWhite = 0;
const byte kPixelBlack = 1;
const byte kPixelPink = 2; // transparent (both planes clear, or white with no mask plane)

// The planes in MCHcbmap pad their rows the way MCHCBitmapStride() in
// hcnb.cpp does: up to a whole number of 32-bit words.
uint32 planeStride(uint32 width) {
	return ((width + 31) & ~31u) / 8;
}

bool planeBit(const uint8_t *plane, const MCRectangle &rect, int32 x, int32 y) {
	int32 lx = x - rect.x;
	int32 ly = y - rect.y;
	if (!plane || lx < 0 || ly < 0 || lx >= rect.width || ly >= rect.height)
		return false;
	uint32 stride = planeStride(rect.width);
	return (plane[ly * stride + (lx >> 3)] & (0x80 >> (lx & 7))) != 0;
}

void makeDir(const Common::String &path) {
#ifdef _WIN32
	_mkdir(path.c_str());
#else
	mkdir(path.c_str(), 0777);
#endif
}

Common::String sanitisedStackName(const Common::Path &stackPath, uint stackIndex) {
	Common::String name = stackPath.baseName();
	for (uint i = 0; i < name.size(); ++i) {
		char c = name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
			name.setChar('_', i);
	}
	if (name.empty())
		name = "stack";
	return Common::String::format("%s", name.c_str());
}

void put16(byte *p, uint16 v) {
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
}

void put32(byte *p, uint32 v) {
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
}

// The canvas a bitmap is drawn on: the union of its data and mask
// rectangles, matched up in card coordinates, as the full importer's
// MCHcbmap::build() does. False when neither plane has pixels.
bool bmapCanvas(const MCHcbmap *bmap, int32 &left, int32 &top,
                uint32 &width, uint32 &height, bool &hasData, bool &hasMask) {
	hasData = bmap->data != NULL && bmap->rect.width != 0 && bmap->rect.height != 0;
	hasMask = bmap->mask != NULL && bmap->mrect.width != 0 && bmap->mrect.height != 0;
	if (!hasData && !hasMask)
		return false;

	int32 right, bottom;
	if (hasData && hasMask) {
		left = bmap->rect.x < bmap->mrect.x ? bmap->rect.x : bmap->mrect.x;
		top = bmap->rect.y < bmap->mrect.y ? bmap->rect.y : bmap->mrect.y;
		int32 dataRight = bmap->rect.x + bmap->rect.width;
		int32 maskRight = bmap->mrect.x + bmap->mrect.width;
		right = dataRight > maskRight ? dataRight : maskRight;
		int32 dataBottom = bmap->rect.y + bmap->rect.height;
		int32 maskBottom = bmap->mrect.y + bmap->mrect.height;
		bottom = dataBottom > maskBottom ? dataBottom : maskBottom;
	} else if (hasData) {
		left = bmap->rect.x; top = bmap->rect.y;
		right = left + bmap->rect.width; bottom = top + bmap->rect.height;
	} else {
		left = bmap->mrect.x; top = bmap->mrect.y;
		right = left + bmap->mrect.width; bottom = top + bmap->mrect.height;
	}
	width = right - left;
	height = bottom - top;
	return width != 0 && height != 0;
}

// One canvas pixel, following MCHcbmap::build() in the full importer:
// black wherever data is set (even if mask is clear there), white where
// only mask is set, pink (transparent) where both are clear. With no
// mask plane, build() uses data itself as the mask, so white is
// transparent too: black or pink only, never white.
byte bmapPixel(const MCHcbmap *bmap, bool hasData, bool hasMask, int32 x, int32 y) {
	if (hasData && planeBit(bmap->data, bmap->rect, x, y))
		return kPixelBlack;
	if (hasMask && planeBit(bmap->mask, bmap->mrect, x, y))
		return kPixelWhite;
	return kPixelPink;
}

// Write one bitmap as an 8-bit BMP (bottom-up rows, 4-byte row padding).
bool writeBmp(const MCHcbmap *bmap, const Common::String &path) {
	int32 left, top;
	uint32 width, height;
	bool hasData, hasMask;
	if (!bmapCanvas(bmap, left, top, width, height, hasData, hasMask))
		return false;

	uint32 rowBytes = (width + 3) & ~3u;
	uint32 imageSize = rowBytes * height;
	uint32 dataOffset = 14 + 40 + 256 * 4;

	byte header[14 + 40 + 256 * 4];
	memset(header, 0, sizeof(header));
	header[0] = 'B'; header[1] = 'M';
	put32(header + 2, dataOffset + imageSize);
	put32(header + 10, dataOffset);
	put32(header + 14, 40);
	put32(header + 18, width);
	put32(header + 22, height); // positive: rows are bottom-up
	put16(header + 26, 1);
	put16(header + 28, 8);
	put32(header + 34, imageSize);
	// Palette entries are B, G, R, reserved.
	byte *pal = header + 14 + 40;
	pal[kPixelWhite * 4 + 0] = pal[kPixelWhite * 4 + 1] = pal[kPixelWhite * 4 + 2] = 0xff;
	pal[kPixelBlack * 4 + 0] = pal[kPixelBlack * 4 + 1] = pal[kPixelBlack * 4 + 2] = 0x00;
	pal[kPixelPink * 4 + 0] = 0xff; pal[kPixelPink * 4 + 1] = 0x00; pal[kPixelPink * 4 + 2] = 0xff;

	FILE *f = fopen(path.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(header, 1, sizeof(header), f) == sizeof(header);

	byte *row = new byte[rowBytes];
	for (int32 iy = 0; ok && iy < (int32)height; ++iy) {
		int32 y = top + (height - 1 - iy); // BMP stores the last row first
		memset(row, 0, rowBytes);
		for (uint32 x = 0; x < width; ++x)
			row[x] = bmapPixel(bmap, hasData, hasMask, left + x, y);
		ok = fwrite(row, 1, rowBytes, f) == rowBytes;
	}
	delete[] row;
	ok = fclose(f) == 0 && ok;
	return ok;
}

// Write a bitmap list to bitmaps/, skipping background bitmaps when
// filterStack is given (see hc_is_background_bmap). Sequence numbers are
// compact over what is actually written, and are the numbers the JSON
// dump uses (hc_bmap_dump_seq_for_id counts the same way).
uint32 dumpBmapsFiltered(MCHcbmap *bmaps, const Common::Path &stackPath, uint stackIndex,
                         MCHcstak *filterStack) {
	Common::String dir = hc_dump_dir_for_stack(stackPath, stackIndex) + "/bitmaps";
	makeDir(dir);

	uint32 written = 0;
	uint32 seq = 0;
	MCHcbmap *bmap = bmaps;
	do {
		if (!filterStack || !hc_is_background_bmap(filterStack, bmap->id)) {
			Common::String path = Common::String::format("%s/%03u_bmap-%u.bmp",
				dir.c_str(), seq, bmap->id);
			if (writeBmp(bmap, path))
				written++;
			else
				warning("hc_dump_bmaps: no pixels to write for bitmap %u of '%s'",
					bmap->id, stackPath.toString('/').c_str());
			seq++;
		}
		bmap = bmap->next();
	} while (bmap && bmap != bmaps);

	debug("osmo hc bmaps: wrote %u BMP file(s) for '%s' to '%s'",
		written, stackPath.toString('/').c_str(), dir.c_str());
	return written;
}

// "name-id" ("id" alone when unnamed), sanitised the same way as
// soundFileStem() in hc_stack_dump.cpp: HyperCard finds icons and
// cursors by name, so the name leads and the id only disambiguates
// (and guarantees uniqueness: ids are unique per type in the fork).
Common::String bmapFileStem(const MCHcbmap *bmap) {
	Common::String name;
	if (bmap->m_name) {
		MCAutoStringRefAsCString t_name_str;
		/* UNCHECKED */ t_name_str.Lock(MCNameGetString(bmap->m_name));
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
		return Common::String::format("%u", (unsigned)bmap->id);
	return Common::String::format("%s-%u", name.c_str(), (unsigned)bmap->id);
}

// Write an icons or cursors list to its own subdirectory, named by
// bmapFileStem(). Borrowed, like hc_dump_bmaps(): the stack's lists
// are not touched, and no directory is created for an empty list.
// Icons have no mask plane, so they come out black on pink; cursors
// carry both planes (image and mask), so black/white/pink. A cursor's
// hot spot (xhot/yhot) has no BMP representation and is not recorded.
uint32 dumpNamedBmaps(MCHcbmap *bmaps, const char *subDir, const char *kind,
                      const Common::Path &stackPath, uint stackIndex) {
	Common::String dir = hc_dump_dir_for_stack(stackPath, stackIndex) + "/" + subDir;
	makeDir(dir);

	uint32 written = 0;
	MCHcbmap *first = bmaps;
	MCHcbmap *bmap = first;
	do {
		Common::String path = dir + "/" + bmapFileStem(bmap) + ".bmp";
		if (writeBmp(bmap, path))
			written++;
		else
			warning("hc_dump_stack_bmaps: no pixels to write for %s %u of '%s'",
				kind, bmap->id, stackPath.toString('/').c_str());
		bmap = bmap->next();
	} while (bmap && bmap != first);

	debug("osmo hc %ss: wrote %u BMP file(s) for '%s' to '%s'",
		kind, written, stackPath.toString('/').c_str(), dir.c_str());
	return written;
}

} // End of anonymous namespace

Common::String hc_dump_dir_for_stack(const Common::Path &stackPath, uint stackIndex) {
	const char *tmp = getenv("TMPDIR");
	Common::String root = Common::String::format("%s/scummvm-hc-dump", tmp ? tmp : "/tmp");
	Common::String dir = root + "/" + sanitisedStackName(stackPath, stackIndex);
	makeDir(root);
	makeDir(dir);
	return dir;
}

bool hc_is_background_bmap(MCHcstak *stack, uint32 bmapid) {
	if (!stack || !stack->hcbkgds || bmapid == 0)
		return false;
	MCHcbkgd *first = stack->hcbkgds;
	MCHcbkgd *bkgd = first;
	do {
		if (bkgd->bmapid == bmapid)
			return true;
		bkgd = bkgd->next();
	} while (bkgd && bkgd != first);
	return false;
}

int32 hc_bmap_dump_seq_for_id(MCHcstak *stack, uint32 bmapid) {
	if (!stack || !stack->hcbmaps || bmapid == 0 || hc_is_background_bmap(stack, bmapid))
		return -1;
	int32 seq = 0;
	MCHcbmap *first = stack->hcbmaps;
	MCHcbmap *bmap = first;
	do {
		if (!hc_is_background_bmap(stack, bmap->id)) {
			if (bmap->id == bmapid)
				return seq;
			seq++;
		}
		bmap = bmap->next();
	} while (bmap && bmap != first);
	return -1;
}

bool hc_write_bmap_bmp(MCHcbmap *bmap, const Common::String &path) {
	return bmap && writeBmp(bmap, path);
}

uint32 hc_dump_bmaps(MCHcbmap *bmaps, const Common::Path &stackPath, uint stackIndex) {
	if (!bmaps)
		return 0;
	return dumpBmapsFiltered(bmaps, stackPath, stackIndex, NULL);
}

void hc_free_bmaps(MCHcbmap *bmaps) {
	while (bmaps) {
		MCHcbmap *bmap = bmaps->remove(bmaps);
		delete bmap;
	}
}

void hc_delete_stack(MCHcstak *stack) {
	if (!stack)
		return;
	stack->detachvalues();
	delete stack;
}

uint32 hc_dump_stack_bmaps(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex) {
	if (!stack)
		return 0;
	MCHcbmap *copies = stack->dumpbmaps();
	uint32 written = copies ? dumpBmapsFiltered(copies, stackPath, stackIndex, stack) : 0;
	hc_free_bmaps(copies);
	if (stack->icons)
		written += dumpNamedBmaps(stack->icons, "icons", "icon", stackPath, stackIndex);
	if (stack->cursors)
		written += dumpNamedBmaps(stack->cursors, "cursors", "cursor", stackPath, stackIndex);
	return written;
}

} // End of namespace Director
