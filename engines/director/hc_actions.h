/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_ACTIONS_H
#define DIRECTOR_HC_ACTIONS_H

#include "common/rect.h"

class MCHcstak;
class MCHccard;

namespace Director {

// HyperCard message dispatch: events.cpp hands mouse actions here
// when a stack/card is showing. Dispatch order is HyperCard's message
// path (button under the click, then card, then background); handlers
// are parsed and run by the real OXT executor (hcRunHyperTalkHandler
// in hc_exec.cpp), with go/visual/set-property statements bridged to
// the real sink below. stack/card are borrowed (run() owns the
// stacks); cardPos is in card coordinates (stage surface space).

void hc_on_mouse_down(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos);
void hc_on_mouse_up(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos);
// Mouse-move messages (mouseEnter/mouseLeave edges, mouseWithin
// per move), dispatched to the button/card/background under the
// pointer. cardPos is in card coordinates.
void hc_on_mouse_move(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos);
void hc_on_idle(MCHcstak *stack, MCHccard *card);

// Register the real (engine-backed) action sink for OXT go/visual/set.
void hcInstallRealActionSink();

} // End of namespace Director

#endif
