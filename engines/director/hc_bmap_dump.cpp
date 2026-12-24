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
const byte kPixelPink = 2; // unmasked (outside the mask, or mask bit clear)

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
	return Common::String::format("%s-%u", name.c_str(), stackIndex);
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

// One canvas pixel: opaque where the mask is set (black for data, white
// for the rest), pink wherever the mask is not; black/white with no mask.
byte bmapPixel(const MCHcbmap *bmap, bool hasData, bool hasMask, int32 x, int32 y) {
	if (hasMask) {
		if (!planeBit(bmap->mask, bmap->mrect, x, y))
			return kPixelPink;
		return planeBit(bmap->data, bmap->rect, x, y) ? kPixelBlack : kPixelWhite;
	}
	return (hasData && planeBit(bmap->data, bmap->rect, x, y)) ? kPixelBlack : kPixelWhite;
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
	return written;
}

// Colour of (r,g,b) on blitTo: nearest palette index on 8-bit surfaces,
// RGBToColor() elsewhere (on CLUT8 it returns 255 for every colour).
uint32 colourFor(Graphics::ManagedSurface *blitTo, const byte *palette, uint paletteSize,
                 byte r, byte g, byte b) {
	if (blitTo->format.bytesPerPixel == 1 && palette && paletteSize) {
		uint32 best = 0x7fffffff;
		uint32 bestIdx = 0;
		for (uint i = 0; i < paletteSize; ++i) {
			int32 dr = (int32)r - palette[i * 3 + 0];
			int32 dg = (int32)g - palette[i * 3 + 1];
			int32 db = (int32)b - palette[i * 3 + 2];
			uint32 dist = dr * dr + dg * dg + db * db;
			if (dist < best) {
				best = dist;
				bestIdx = i;
			}
		}
		return bestIdx;
	}
	return blitTo->format.RGBToColor(r, g, b);
}

bool hc_render_first_bmap(MCHcstak *stack, Graphics::ManagedSurface *blitTo,
                          const byte *palette, uint paletteSize) {
	if (!stack || stack->hcbmaps == NULL)
		return false;
	return hc_render_bmap(stack->hcbmaps, blitTo, palette, paletteSize); // first bitmap in the list
}

bool hc_render_bmap(MCHcbmap *bmap, Graphics::ManagedSurface *blitTo,
                    const byte *palette, uint paletteSize) {
	if (!bmap || !blitTo)
		return false;
	int32 left, top;
	uint32 width, height;
	bool hasData, hasMask;
	if (!bmapCanvas(bmap, left, top, width, height, hasData, hasMask))
		return false;

	uint32 white = colourFor(blitTo, palette, paletteSize, 0xff, 0xff, 0xff);
	uint32 black = colourFor(blitTo, palette, paletteSize, 0, 0, 0);
	uint32 pink = colourFor(blitTo, palette, paletteSize, 0xff, 0, 0xff);
	debug("osmo hc render: surface bpp=%d palette=%u colours w=%u b=%u p=%u",
	      blitTo->format.bytesPerPixel, paletteSize, white, black, pink);
	blitTo->clear(white);

	uint32 drawW = MIN(width, (uint32)blitTo->w);
	uint32 drawH = MIN(height, (uint32)blitTo->h);
	for (uint32 y = 0; y < drawH; ++y) {
		uint32 runColour = 0;
		uint32 runStart = 0;
		for (uint32 x = 0; x < drawW; ++x) {
			byte pixel = bmapPixel(bmap, hasData, hasMask, left + x, top + y);
			uint32 colour = pixel == kPixelPink ? pink : (pixel == kPixelBlack ? black : white);
			if (x == 0) {
				runColour = colour;
			} else if (colour != runColour) {
				blitTo->fillRect(Common::Rect(runStart, y, x, y + 1), runColour);
				runStart = x;
				runColour = colour;
			}
		}
		if (drawW > 0)
			blitTo->fillRect(Common::Rect(runStart, y, drawW, y + 1), runColour);
	}
	debug("osmo hc render: bitmap %u (%ux%u) drawn", bmap->id, width, height);
	return true;
}

} // End of namespace Director
