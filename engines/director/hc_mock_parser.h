/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_MOCK_PARSER_H
#define DIRECTOR_HC_MOCK_PARSER_H

class MCHcstak;
class MCHccard;

namespace Director {

// Find handler `handler` (e.g. "idle", "mouseup") in `script` and, if it
// has one, run its body through the poor-man's HyperTalk interpreter
// (hc_mock_parser.cpp): real globals, put/add, if/else on variables,
// and the play / go to card id commands faked against the stack's
// sounds and cards. `label` names the script owner ("card",
// "background", "button") in logs. Returns true when execution must
// halt entirely (a "go to" fired): no further handler runs for the
// current event.
bool hc_mock_run_handler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler, const char *label);

} // End of namespace Director

#endif
