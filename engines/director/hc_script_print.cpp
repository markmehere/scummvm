/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Print a whole script to the debug console, re-indented two spaces
// per level (block openers as in the dump's writeIndentedScript()).
// Formerly debugPrintScript() in hc_mock_parser.cpp; shared by the
// mock parser and the OXT dispatch (hc_actions.cpp) so there is one
// formatter to read.

#include <cctype>
#include <cstring>

#include "common/debug.h"
#include "common/str.h"

#include "hc_script_print.h"

namespace Director {

namespace {

bool isWordChar(char c) {
	return isalnum((unsigned char)c) != 0 || c == '_';
}

bool isTokenChar(char c) {
	return isWordChar(c) || c == '.' || c == '-';
}

// The first word of the line starting at lineStart, as [wordStart,wordEnd).
void firstWord(const char *lineStart, const char **wordStart, const char **wordEnd) {
	const char *p = lineStart;
	while (*p == ' ' || *p == '\t')
		++p;
	*wordStart = p;
	while (isWordChar(*p))
		++p;
	*wordEnd = p;
}

bool wordEquals(const char *start, const char *end, const char *word) {
	size_t len = strlen(word);
	if ((size_t)(end - start) != len)
		return false;
	for (size_t i = 0; i < len; ++i)
		if (tolower((unsigned char)start[i]) != word[i])
			return false;
	return true;
}

// Does this line end with whole word "then" (so an "if" opens a block)?
bool lastWordIsThen(const char *lineStart, const char *lineEnd) {
	const char *end = lineEnd;
	while (end > lineStart && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
		--end;
	const char *w = end - 4;
	if (w < lineStart)
		return false;
	const char *thenWord = "then";
	for (int i = 0; i < 4; ++i)
		if (tolower((unsigned char)w[i]) != thenWord[i])
			return false;
	return w == lineStart || !isWordChar(w[-1]);
}

} // End of anonymous namespace

Common::String hc_indent_script(const char *script) {
	if (!script)
		return "";
	Common::String out;
	int level = 0;
	// Emit one logical line at the current indent level, then adjust
	// the level for the next line. `line` is already trimmed at the
	// start; trailing whitespace (only possible before a removed
	// continuation backslash at end of input) is trimmed here.
	auto emitLine = [&](const Common::String &line) {
		const char *start = line.c_str();
		const char *end = start + line.size();
		while (end > start && isspace((unsigned char)end[-1]))
			--end;
		const char *w1s, *w1e;
		firstWord(start, &w1s, &w1e);
		const bool isEnd = wordEquals(w1s, w1e, "end");
		const bool isElse = wordEquals(w1s, w1e, "else");
		// A bare "else" outdents to its "if"; "else <statement>" is
		// a one-line clause and stays at the current level.
		bool elseAlone = false;
		if (isElse) {
			elseAlone = true;
			for (const char *q = w1e; q < end; ++q)
				if (*q != ' ' && *q != '\t')
					elseAlone = false;
		}
		if ((isEnd || (isElse && elseAlone)) && level > 0)
			--level;
		for (int i = 0; i < level; ++i)
			out += "  ";
		out += Common::String(start, (uint32)(end - start));
		out += '\n';
		if (isElse && elseAlone)
			++level;
		else if (wordEquals(w1s, w1e, "on") ||
		         (wordEquals(w1s, w1e, "if") && lastWordIsThen(start, end)) ||
		         wordEquals(w1s, w1e, "repeat") || wordEquals(w1s, w1e, "while") ||
		         wordEquals(w1s, w1e, "try"))
			++level;
	};
	Common::String logical; // physical lines joined at a trailing '\'
	bool continuing = false;
	const char *p = script;
	while (*p) {
		const char *start = p;
		while (*p && *p != '\n' && *p != '\r')
			++p;
		const char *end = p;
		if (*p == '\r' && p[1] == '\n')
			p += 2;
		else if (*p)
			++p;
		while (start < end && isspace((unsigned char)*start))
			++start;
		while (end > start && isspace((unsigned char)end[-1]))
			--end;
		if (start == end) {
			if (!continuing) {
				out += '\n';
			} else { // continuation into a blank line ends the logical line
				emitLine(logical);
				logical.clear();
				continuing = false;
			}
			continue;
		}
		// A trailing '\' (after any trailing whitespace) continues the
		// logical line: drop it, keep any space before it, and append
		// the next physical line with its leading whitespace trimmed.
		const bool cont = end[-1] == '\\';
		logical += Common::String(start, (uint32)((cont ? end - 1 : end) - start));
		if (cont) {
			continuing = true;
			continue;
		}
		emitLine(logical);
		logical.clear();
		continuing = false;
	}
	if (continuing)
		emitLine(logical);
	return out;
}

void hc_debug_print_script(const char *label, const char *script) {
	if (!script || !*script)
		return;
	debug("osmo hc script (%s):\n%s", label, hc_indent_script(script).c_str());
}

} // End of namespace Director
