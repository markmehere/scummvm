/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_RENDER_H
#define DIRECTOR_HC_RENDER_H

#include "common/scummsys.h"

class MCHcbmap;
class MCHcstak;
class MCHccard;

namespace Graphics {
class ManagedSurface;
}

namespace Director {

// Draw one HyperCard bitmap onto blitTo: the surface is first cleared to
// solid white (this may one day be black, or the stack's background
// colour), then the bitmap is drawn at its rect/mrect position in card
// coordinates, following MCHcbmap::build(): a pixel is black where the
// data plane is set (even if mask is clear there), white where only mask
// is set, and transparent where both are clear -- or, with no mask plane
// at all, wherever data is clear (build() uses data itself as the mask,
// so white is transparent and such a bitmap is never white).
// False when the bitmap has no pixels.
bool hc_render_bmap(MCHcbmap *bmap, Graphics::ManagedSurface *blitTo,
                    const byte *palette, uint paletteSize);

// Draw the first bitmap of a retained stack onto blitTo, as above.
// False when the stack has none.
bool hc_render_first_bmap(MCHcstak *stack, Graphics::ManagedSurface *blitTo,
                          const byte *palette, uint paletteSize);

// Draw one card of a retained stack onto blitTo: solid white first, then
// the card's background bitmap, then the card's own bitmap (when it has
// one and it is not the background's) over it. Both layers are placed at
// their rect/mrect position in card coordinates and both obey their
// masks absolutely: unmasked pixels never overwrite what is beneath.
// Buttons, fields and texts are not drawn yet: no renderer for them
// exists. False when neither bitmap has pixels. (See hc_render_bmap()
// for the exact data/mask rule.)
bool hc_render_card(MCHcstak *stack, MCHccard *card, Graphics::ManagedSurface *blitTo,
                    const byte *palette, uint paletteSize);

} // End of namespace Director

#endif
