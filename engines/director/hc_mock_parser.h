/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_MOCK_PARSER_H
#define DIRECTOR_HC_MOCK_PARSER_H

#include "common/rect.h" // Common::Point (clickPos)

class MCHcstak;
class MCHccard;

namespace Director {

// Find handler `handler` (e.g. "idle", "mouseup") in `script` and, if it
// has one, run its body through the poor-man's HyperTalk interpreter
// (hc_mock_parser.cpp): real globals, put/add, if/else on variables,
// and the play / go to card id commands faked against the stack's
// sounds and cards. `label` names the script owner ("card",
// "background", "button") in logs. Simplified contract (the real
// parser replaces this): the first "go to card" ends the handler and
// the whole dispatch -- statements after it do not run in anybody's
// context -- while the first named "play" sounds ("play stop"
// re-arms that) and the first real "playMovie" plays a Director movie
// over the card ("moviepreload" only remembers the name for a later
// nameless playMovie in the same run; tempo/range and other options
// are ignored, "movielocation" centres the movie on clickPos).
// Returns true when a goto halted execution.
bool hc_mock_run_handler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler, const char *label, const Common::Point &clickPos = Common::Point(0, 0));

} // End of namespace Director

#endif
