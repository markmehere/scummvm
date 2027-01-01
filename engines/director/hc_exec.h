#ifndef DIRECTOR_HC_EXEC_H
#define DIRECTOR_HC_EXEC_H

#include "common/str.h"

namespace Director {

// One-time OXT bring-up (MCInitialize/MCS_init/X_open). Safe to call
// repeatedly; the engine and the unit tests both go through here so the
// signal handlers installed by MCInitialize() are only installed once.
void hcEnsureHyperTalkInit();

// Run a handlerless HyperTalk script through the imported executor.
// Returns false if the script failed to parse or execute.
bool hcRunHyperTalkScript(const char *scriptText);

// Fetch a HyperTalk global variable as a string. Returns false if the
// global does not exist or cannot be converted.
bool hcGetGlobalString(const char *name, Common::String &value);

// Parse scriptText's handlers (cached per script pointer) and run the
// named message handler (e.g. "mouseDown") with no parameters.
// found is set false when the script has no such handler (the message
// passes on); otherwise returns true when it ran without error.
bool hcRunHyperTalkHandler(const char *scriptText, const char *handlerName, bool &found);

// Record the position of the mouseDown/Up being dispatched, for
// HyperTalk's `the clickLoc`.
void hcSetClickLoc(int32_t x, int32_t y);

// Record the id of the card being dispatched to (and after a
// mid-handler `go`), for `the short id of this card`.
void hcSetCurrentCardId(int32_t id);

} // namespace Director

#endif
