/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_ACTIONS_H
#define DIRECTOR_HC_ACTIONS_H

#include "common/rect.h"

class MCHcstak;
class MCHccard;

namespace Director {

// HyperCard message dispatch, poor-man's edition: events.cpp hands mouse
// actions here when a stack/card is showing, and card advances run
// onIdle once. Handlers are found by scanning the script text (between
// "on <name>" and its matching "end", case-insensitively outside quotes)
// and their bodies are scanned for a small set of verbs (see
// hc_actions.cpp) instead of being parsed by the real HyperTalk engine,
// which is not game-ready yet. stack/card are borrowed (run() owns the
// stacks); cardPos is in card coordinates (stage surface space).

void hc_on_mouse_down(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos);
void hc_on_mouse_up(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos);
void hc_on_idle(MCHcstak *stack, MCHccard *card);

} // End of namespace Director

#endif
