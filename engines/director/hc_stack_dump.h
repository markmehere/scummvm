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

#ifndef DIRECTOR_HC_STACK_DUMP_H
#define DIRECTOR_HC_STACK_DUMP_H

#include "common/array.h"
#include "common/path.h"
#include "common/scummsys.h"

class MCHcbmap;
class MCHcstak;
class MCHccard;

namespace Director {

// One collected HyperCard card, paired with the stack that owns it: a
// card alone cannot resolve its background (bkgdid) or its own picture
// (bmapid), both of which are ids into its stack's lists. Non-owning;
// the stacks live in DirectorEngine::run() for the whole session.
struct HCInterestingCard {
	MCHcstak *stack;
	MCHccard *card;
};

// Debug aid only: dump a retained stack's metadata as tab-indented JSON
// alongside the BMPs from hc_dump_stack_bmaps(), in the same per-stack
// directory (hc_dump_dir_for_stack()):
//   stack.json                      the stack itself (rect, script, fonts)
//   cards/NNN_card-<id>.json        one per card (buttons/fields/texts nested;
//                                   no "objects" array: it is not renderable)
//   cards/NNN_card-bkgd-<id>.json   the card's background, copied alongside
//                                   the card (again in backgrounds/, below)
//   cards/NNN_card-bkgd-<id>-bmp-<bmapid>.{bmp,json}
//                                   that background's bitmap + its metadata,
//                                   relocated here from bitmaps/
//   cards/NNN_card-<id>-scripts.txt         card + button/field scripts,
//                                           re-indented for reading
//   cards/NNN_card-<id>-bkg-<bkgdid>-scripts.txt  likewise for its background
//   backgrounds/NNN_bkgd-<id>.json  one per background, likewise
//   snds/<name>-<id>.aiff           one per sound in stack->snds (<id>.aiff
//                                   when unnamed); sample bytes as imported
//   bitmaps/NNN_bmap-<id>.json      one per non-background bitmap: rect/mrect
//                                   are where its data/mask planes go on the
//                                   card, canvas is their union; NNN is the
//                                   BMP sequence number among non-background
//                                   bitmaps, so .json pairs with same-stemmed .bmp
// Background bitmaps (hc_is_background_bmap()) appear only alongside their
// cards, so bitmaps/ is left with just the rest. Deliberately not exhaustive:
// no raw bitmap/mask bytes (the BMPs have them) and no MCValueRef internals.
// Returns the number of JSON and script files written (not relocated BMPs).
//
// While dumping, also appends to backgroundBitmaps the background bitmap
// of every card's background: a deduplicated set of pointers (two cards
// sharing a background add it once), owned by the caller via the stacks
// in hcStacks. Cards with no background, and backgrounds with no bitmap,
// add nothing. Excluded, by design: every background of the CO.Intro and
// CO.Resource stacks, and the specific background/bitmap ids listed in
// hc_stack_dump.cpp (debug curation of which backgrounds are wanted).
uint32 hc_dump_stack_json(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex,
                          Common::Array<MCHcbmap *> &backgroundBitmaps);

// Append this stack's interesting cards to cards: the first card using
// each of its non-excluded background bitmaps (see addBackgroundBitmap()
// in hc_stack_dump.cpp, and the exclusions described above). The
// background bitmaps themselves are no longer collected separately:
// the card is the browsing unit now, and rendering resolves its
// background through the stack (hc_render_card()).
void hc_populate_interesting(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex,
							   Common::Array<HCInterestingCard> &cards);

} // End of namespace Director

#endif
