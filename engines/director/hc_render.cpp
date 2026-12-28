/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Drawing retained HyperCard stacks' bitmaps and cards onto a surface.
// This is the real renderer window.cpp calls; the *_dump.* files only
// write BMP/JSON debug output and will go away. The canvas/pixel helpers
// below therefore duplicate hc_bmap_dump.cpp's copies (same plane layout
// rules) rather than calling into a dump file; delete the dump copies
// with the dump files.

#include "common/debug.h"
#include "common/rect.h"
#include "graphics/managed_surface.h"

#include "hc_render.h"
#include "hc/hcnb.h"

// Debug: outline button rects on shown cards so click targets are visible
// while button hit-testing is exercised. Off by default (frames left the
// cards looking wrong); set to 1 to bring them back.
#define HC_SHOW_BUTTON_FRAMES 0

namespace Director {

namespace {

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

// Draw one bitmap at its canvas position in card coordinates, following
// MCHcbmap::build() in the full importer. Net effect of its plane
// arithmetic (data ORed into mask, black = data, white = mask-minus-
// data, set mask bits opaque): a pixel is opaque iff data OR mask is
// set, black iff data is set, white iff only mask is set, transparent
// iff both are clear. The mask in the file is really the picture's
// white plane, which is why solid backgrounds carry a full-size mask.
// With NO mask plane build() copies data itself as the mask and applies
// no white plane, so white is transparent: such a bitmap (a card picture
// stencil) can only be black or transparent, never white. The formula
// below covers both cases, maskBit being false when there is no mask.
// clearFirst whites the whole surface first (solid white for now; this
// will sometimes be black).
bool drawBmap(MCHcbmap *bmap, Graphics::ManagedSurface *blitTo,
              const byte *palette, uint paletteSize, bool clearFirst) {
	if (!bmap || !blitTo)
		return false;
	int32 left, top;
	uint32 width, height;
	bool hasData, hasMask;
	if (!bmapCanvas(bmap, left, top, width, height, hasData, hasMask))
		return false;

	uint32 white = colourFor(blitTo, palette, paletteSize, 0xff, 0xff, 0xff);
	uint32 black = colourFor(blitTo, palette, paletteSize, 0, 0, 0);
	if (clearFirst)
		blitTo->clear(white);

	for (uint32 row = 0; row < height; ++row) {
		const int32 dstY = top + (int32)row;
		if (dstY < 0 || dstY >= (int32)blitTo->h)
			continue;
		const int32 y = top + (int32)row; // card coordinate
		uint32 runColour = 0;
		int32 runStart = 0;
		bool inRun = false;
		const int32 xBegin = MAX(left, 0);
		const int32 xEnd = MIN(left + (int32)width, (int32)blitTo->w); // MIN needs matching types: w is int16
		for (int32 dstX = xBegin; dstX < xEnd; ++dstX) {
			const bool dataBit = hasData && planeBit(bmap->data, bmap->rect, dstX, y);
			const bool maskBit = hasMask && planeBit(bmap->mask, bmap->mrect, dstX, y);
			if (!dataBit && !maskBit) { // transparent (incl. white with no mask plane)
				if (inRun) {
					blitTo->fillRect(Common::Rect(runStart, dstY, dstX, dstY + 1), runColour);
					inRun = false;
				}
				continue;
			}
			uint32 colour = dataBit ? black : white;
			if (!inRun) {
				inRun = true;
				runStart = dstX;
				runColour = colour;
			} else if (colour != runColour) {
				blitTo->fillRect(Common::Rect(runStart, dstY, dstX, dstY + 1), runColour);
				runStart = dstX;
				runColour = colour;
			}
		}
		if (inRun)
			blitTo->fillRect(Common::Rect(runStart, dstY, xEnd, dstY + 1), runColour);
	}
	debug("osmo hc render: bitmap %u (%ux%u) drawn", bmap->id, width, height);
	return true;
}

#if HC_SHOW_BUTTON_FRAMES
// Outline a button list's rects (invisible ones skipped). Styles,
// titles and icons are not drawn yet: this only makes the clickable
// areas visible while button hit-testing/scripting is exercised.
// Transparent-style buttons get a frame too, so they can be found;
// in a real card they would be invisible.
void drawButtonFrames(MCHcbutton *buttons, Graphics::ManagedSurface *blitTo, uint32 black) {
	if (!buttons)
		return;
	MCHcbutton *first = buttons;
	MCHcbutton *button = first;
	do {
		if (!(button->atts & HC_B_INVISIBLE))
			blitTo->frameRect(Common::Rect(button->rect.x, button->rect.y,
			                                (int)button->rect.x + button->rect.width,
			                                (int)button->rect.y + button->rect.height), black);
		button = button->next();
	} while (button && button != first);
}
#endif // HC_SHOW_BUTTON_FRAMES

} // End of anonymous namespace

bool hc_render_bmap(MCHcbmap *bmap, Graphics::ManagedSurface *blitTo,
                    const byte *palette, uint paletteSize) {
	return drawBmap(bmap, blitTo, palette, paletteSize, true);
}

bool hc_render_first_bmap(MCHcstak *stack, Graphics::ManagedSurface *blitTo,
                          const byte *palette, uint paletteSize) {
	if (!stack || stack->hcbmaps == NULL)
		return false;
	return hc_render_bmap(stack->hcbmaps, blitTo, palette, paletteSize); // first bitmap in the list
}

bool hc_render_card(MCHcstak *stack, MCHccard *card, Graphics::ManagedSurface *blitTo,
                    const byte *palette, uint paletteSize) {
	if (!stack || !card || !blitTo)
		return false;

	// Background first, on solid white (its unmasked parts, usually none,
	// show the white through)...
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	MCHcbmap *bkgdBmap = bkgd ? stack->getbmap(bkgd->bmapid) : NULL;
	bool drawn = bkgdBmap && hc_render_bmap(bkgdBmap, blitTo, palette, paletteSize);

	// ...then the card's own picture, correctly placed and with its mask
	// absolutely obeyed, so the background shows through wherever the
	// card picture is unmasked.
	MCHcbmap *cardBmap = card->bmapid ? stack->getbmap(card->bmapid) : NULL;
	if (cardBmap && cardBmap != bkgdBmap)
		drawn = drawBmap(cardBmap, blitTo, palette, paletteSize, !drawn) || drawn;

#if HC_SHOW_BUTTON_FRAMES
	// Button outlines last, so every button is visible as a click target
	// (hit-testing itself lives in hc_actions.cpp). Card buttons over
	// background buttons, as in HyperCard layering.
	if (drawn) {
		uint32 black = colourFor(blitTo, palette, paletteSize, 0, 0, 0);
		if (bkgd)
			drawButtonFrames(bkgd->hcbuttons, blitTo, black);
		drawButtonFrames(card->hcbuttons, blitTo, black);
	}
#endif

	debug("osmo hc render: card %u (bkgd %u, bmap %u) drawn=%d", card->id, card->bkgdid, card->bmapid, drawn);
	return drawn;
}

} // End of namespace Director
