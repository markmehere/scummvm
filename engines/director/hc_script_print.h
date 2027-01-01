/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_SCRIPT_PRINT_H
#define DIRECTOR_HC_SCRIPT_PRINT_H

#include "common/str.h"

namespace Director {

// Re-indent a whole HyperTalk script, two spaces per nesting level.
// Line order (and blank lines) are preserved, except that lines
// continued with a trailing '\\' are joined into one logical line
// first, so line numbers may differ after a continuation.
Common::String hc_indent_script(const char *script);

// Print a whole HyperTalk script to the debug console, re-indented
// two spaces per nesting level, under a label. Shared by the mock
// parser and the OXT dispatch so both read the same way.
void hc_debug_print_script(const char *label, const char *script);

} // End of namespace Director

#endif
