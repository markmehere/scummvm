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

#ifndef DIRECTOR_HC_BMAP_DUMP_H
#define DIRECTOR_HC_BMAP_DUMP_H

#include "common/path.h"
#include "common/scummsys.h"
#include "common/str.h"

class MCHcbmap;
class MCHcstak;
class MCHccard;

namespace Graphics {
class ManagedSurface;
}

namespace Director {

// The per-stack dump directory, created if needed:
// $TMPDIR/scummvm-hc-dump/<stack>-<index>/ (ids are only unique within a
// stack, and several stacks are imported in one run). Shared by the BMP
// dump here and the JSON dump in hc_stack_dump.cpp, so a stack's images
// and metadata always land together; subdirectories are per type.
Common::String hc_dump_dir_for_stack(const Common::Path &stackPath, uint stackIndex);

// A bitmap is a background bitmap when some background's bmapid names it.
// Those are not dumped into bitmaps/ (hc_dump_stack_bmaps below): the JSON
// dump copies each one alongside every card using that background instead,
// so a card's picture is next to the card. Everything else (card pictures,
// unreferenced bitmaps) stays in bitmaps/.
bool hc_is_background_bmap(MCHcstak *stack, uint32 bmapid);

// Sequence number of a non-background bitmap within the bitmaps/ dump
// (compact: background bitmaps don't consume a number), or -1 when the
// bitmap is a background bitmap or doesn't exist. Shared so the BMP and
// JSON dumps name the same file for a bitmap.
int32 hc_bmap_dump_seq_for_id(MCHcstak *stack, uint32 bmapid);

// Write one bitmap as an 8-bit BMP at an explicit path (used for the
// copies relocated alongside cards). False when it has no pixels.
bool hc_write_bmap_bmp(MCHcbmap *bmap, const Common::String &path);

// Debug aid only: write every bitmap in the (copied) hcbmaps list returned
// by hc_import() as an 8-bit BMP under hc_dump_dir_for_stack()/bitmaps/.
// Unmasked pixels are pink. Returns the number of files written. Does not
// take ownership of the list. Unlike hc_dump_stack_bmaps(), this list-only
// form cannot tell background bitmaps apart, so it writes them all.
uint32 hc_dump_bmaps(MCHcbmap *bmaps, const Common::Path &stackPath, uint stackIndex);

// Delete a list returned by MCHcstak::dumpbmaps(), and its bitmaps.
void hc_free_bmaps(MCHcbmap *bmaps);

// Delete a retained stack at exit. The LiveCode runtime was finalized
// after import and its values cannot be destroyed without it (see
// MCHcstak::detachvalues()), so detach first, then delete: every buffer
// is freed, only the small MCValue objects leak until process exit.
void hc_delete_stack(MCHcstak *stack);

// Dump a retained stack's non-background bitmaps (via its dumpbmaps()
// copy, freed here) to bitmaps/, and its icons and cursors, when it
// has any, to icons/ and cursors/ as "<name>-<id>.bmp" (id alone when
// unnamed). Background bitmaps are omitted here; hc_dump_stack_json()
// copies those alongside their cards instead.
// Returns the total number of files written across all three.
uint32 hc_dump_stack_bmaps(MCHcstak *stack, const Common::Path &stackPath, uint stackIndex);

// Drawing bitmaps/cards to a surface lives in hc_render.h, not here:
// this header is debug-dump only and will go away with its .cpp.

} // End of namespace Director

#endif
