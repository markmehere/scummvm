/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Poor-man's HyperCard message dispatch to mock scripts.
//
// The real HyperTalk parser is not game-ready, so instead of executing a
// handler we scan its body for whole-word verbs outside quoted strings
// and fake the few we need. Currently only "play" does anything:
//
//   play stop          stop the HC sound channel, keep scanning
//   play MUSIC         ignore, and stop scanning (music is not faked)
//   play <sound>       play the named/numbered stack sound, stop scanning
//
// Other known verbs (goto, show, hide, ...) are logged as not implemented
// and scanning continues, so adding a verb later is a new case in
// mockRunScript() below. This file is where that growth happens; the
// event entry points are hc_on_mouse_down/up() and hc_on_idle().

#include <cctype>
#include <cstring>

#include "common/debug.h"
#include "hc_actions.h"
#include "hc_sound.h"
#include "hc/hcnb.h"

namespace Director {

namespace {

bool isWordChar(char c) {
	return isalnum((unsigned char)c) != 0 || c == '_';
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

// Find handler `name` (e.g. "idle", "mouseup") in a HyperTalk script:
// a line whose first word is "on" and second word is the name, both
// case-insensitive. Returns the body up to the matching "end" line,
// counting block openers ("if ... then" at line end, "repeat", "while",
// "try", nested "on") like the dump's indenter does. False when absent.
bool extractHandler(const char *script, const char *name, Common::String &body) {
	if (!script)
		return false;
	const char *p = script;
	bool inHandler = false;
	int depth = 0;
	body.clear();
	while (*p) {
		const char *lineStart = p;
		while (*p && *p != '\n')
			++p;
		const char *lineEnd = p;
		if (*p == '\n')
			++p;

		const char *w1s, *w1e, *w2s, *w2e;
		firstWord(lineStart, &w1s, &w1e);
		if (!inHandler) {
			if (wordEquals(w1s, w1e, "on")) {
				const char *rest = w1e;
				while (*rest == ' ' || *rest == '\t')
					++rest;
				w2s = rest;
				while (isWordChar(*rest))
					++rest;
				w2e = rest;
				if (wordEquals(w2s, w2e, name)) {
					inHandler = true;
					depth = 1; // the handler itself
				}
			}
			continue;
		}

		if (wordEquals(w1s, w1e, "end")) {
			if (--depth == 0)
				return true;
		} else if (wordEquals(w1s, w1e, "on") ||
		           (wordEquals(w1s, w1e, "if") && lastWordIsThen(lineStart, lineEnd)) ||
		           wordEquals(w1s, w1e, "repeat") || wordEquals(w1s, w1e, "while") ||
		           wordEquals(w1s, w1e, "try")) {
			++depth;
		}
		body += Common::String(lineStart, (uint32)(lineEnd - lineStart));
		body += '\n';
	}
	return inHandler; // unterminated handler: use what was collected
}

// Read the next token after `p`: skip whitespace, then either a quoted
// string ("" inside is an escaped quote, as in HyperTalk) or a bare
// word. False at end of text. `after` continues the scan.
bool nextToken(const char *p, Common::String &token, const char **after) {
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		++p;
	if (*p == '\0')
		return false;
	token.clear();
	if (*p == '"') {
		++p;
		while (*p && *p != '"') {
			token += *p++;
		}
		if (*p == '"') {
			++p;
			if (*p == '"') { // escaped quote: "" -> "
				token += '"';
				++p;
				while (*p && *p != '"')
					token += *p++;
				if (*p == '"')
					++p;
			}
		}
	} else {
		while (isWordChar(*p))
			token += *p++;
		if (token.empty())
			return false;
	}
	*after = p;
	return true;
}

const char *const kKnownVerbs[] = {
	"goto", "show", "hide", "visual", "wait", "answer", "ask", "beep",
	"exit", "return", "do", "send", "unlock", "lock", "pop", "push",
	"next", "prev", "previous", "first", "last", "type",
};

// Scan a handler body for whole-word verbs outside quoted strings and
// comments ("--" to end of line). Only `play` acts; see file header.
void mockRunScript(MCHcstak *stack, MCHccard *card, const Common::String &body, const char *sourceDesc) {
	(void)card;
	const char *p = body.c_str();
	while (*p) {
		// Skip quoted strings: verbs inside quotes are text, not commands.
		if (*p == '"') {
			++p;
			while (*p && *p != '"')
				++p;
			if (*p == '"')
				++p;
			continue;
		}
		// Skip -- comments to end of line.
		if (p[0] == '-' && p[1] == '-') {
			while (*p && *p != '\n')
				++p;
			continue;
		}
		if (!isWordChar(*p)) {
			++p;
			continue;
		}
		const char *wordStart = p;
		while (isWordChar(*p))
			++p;
		Common::String word(wordStart, (uint32)(p - wordStart));

		if (word.equalsIgnoreCase("play")) {
			Common::String token;
			const char *after = nullptr;
			if (!nextToken(p, token, &after))
				return;
			p = after;
			if (token.equalsIgnoreCase("stop")) {
				debug("osmo hc mock: %s: play stop", sourceDesc);
				hc_stop_sound();
				continue; // keep searching for another play
			}
			if (token.equalsIgnoreCase("MUSIC")) {
				debug("osmo hc mock: %s: play MUSIC ignored (music is not faked), stopping scan", sourceDesc);
				return;
			}
			if (hc_play_sound_named(stack, token)) {
				debug("osmo hc mock: %s: played sound '%s'", sourceDesc, token.c_str());
				return; // one play per handler run, for now
			}
			debug("osmo hc mock: %s: play '%s' found no such sound, continuing scan", sourceDesc, token.c_str());
			continue;
		}

		for (uint i = 0; i < sizeof(kKnownVerbs) / sizeof(kKnownVerbs[0]); ++i) {
			if (word.equalsIgnoreCase(kKnownVerbs[i])) {
				debug("osmo hc mock: %s: verb '%s' not implemented yet", sourceDesc, word.c_str());
				break;
			}
		}
	}
}

MCHcbutton *buttonAt(MCHcbutton *buttons, const Common::Point &pos) {
	if (!buttons)
		return nullptr;
	MCHcbutton *first = buttons;
	MCHcbutton *button = first;
	do {
		if (!(button->atts & HC_B_INVISIBLE) &&
		    pos.x >= button->rect.x && pos.x < (int)button->rect.x + button->rect.width &&
		    pos.y >= button->rect.y && pos.y < (int)button->rect.y + button->rect.height)
			return button;
		button = button->next();
	} while (button && button != first);
	return nullptr;
}

// Print a whole script to the debug console, re-indented two spaces
// per level (block openers as in the dump's writeIndentedScript(),
// whose copy is file-local there and writes to FILE*, so this is a
// second copy; the dump one dies with the dump files).
void debugPrintScript(const char *label, const char *script) {
	if (!script || !*script)
		return;
	Common::String out;
	int level = 0;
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
			out += '\n';
			continue;
		}
		const char *w1s, *w1e;
		firstWord(start, &w1s, &w1e);
		const bool isEnd = wordEquals(w1s, w1e, "end");
		const bool isElse = wordEquals(w1s, w1e, "else");
		if ((isEnd || isElse) && level > 0)
			--level;
		for (int i = 0; i < level; ++i)
			out += "  ";
		out += Common::String(start, (uint32)(end - start));
		out += '\n';
		if (isElse)
			++level;
		else if (wordEquals(w1s, w1e, "on") ||
		         (wordEquals(w1s, w1e, "if") && lastWordIsThen(start, end)) ||
		         wordEquals(w1s, w1e, "repeat") || wordEquals(w1s, w1e, "while") ||
		         wordEquals(w1s, w1e, "try"))
			++level;
	}
	debug("osmo hc script (%s):\n%s", label, out.c_str());
}

// Run `handler` from `script` (e.g. the card's, background's or a
// button's script), if it has one. `label` names the owner in logs.
bool runHandler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler, const char *label) {
	Common::String body;
	if (!extractHandler(script, handler, body))
		return false;
	debug("osmo hc: %s on %s (card %u)", label, handler, card ? card->id : 0);
	debugPrintScript(label, script); // full owner script, indented (debug burst aid)
	Common::String sourceDesc = Common::String::format("%s on%s", label, handler);
	mockRunScript(stack, card, body, sourceDesc.c_str());
	return true;
}

} // End of anonymous namespace

void hc_on_mouse_down(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos) {
	if (!stack || !card)
		return;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	MCHcbutton *button = buttonAt(card->hcbuttons, cardPos);
	if (!button && bkgd)
		button = buttonAt(bkgd->hcbuttons, cardPos);
	if (button) {
		const char *btnName = button->name ? button->name : "(noname)";
		debug("osmo hc: mouseDown on button '%s' (id %u) at %d,%d", btnName, button->id, cardPos.x, cardPos.y);
		runHandler(stack, card, button->script, "mousedown", "button");
		return;
	}
	debug("osmo hc: mouseDown on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	runHandler(stack, card, card->script, "mousedown", "card");
	if (bkgd)
		runHandler(stack, card, bkgd->script, "mousedown", "background");
}

void hc_on_mouse_up(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos) {
	if (!stack || !card)
		return;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	MCHcbutton *button = buttonAt(card->hcbuttons, cardPos);
	if (!button && bkgd)
		button = buttonAt(bkgd->hcbuttons, cardPos);
	if (button) {
		const char *btnName = button->name ? button->name : "(noname)";
		debug("osmo hc: mouseUp on button '%s' (id %u) at %d,%d", btnName, button->id, cardPos.x, cardPos.y);
		runHandler(stack, card, button->script, "mouseup", "button");
		return;
	}
	debug("osmo hc: mouseUp on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	runHandler(stack, card, card->script, "mouseup", "card");
	if (bkgd)
		runHandler(stack, card, bkgd->script, "mouseup", "background");
}

void hc_on_idle(MCHcstak *stack, MCHccard *card) {
	if (!stack || !card)
		return;
	// Card first, then background: both may carry an on idle handler
	// (in real HyperCard the message passes card -> background -> stack
	// until handled; the mock simply runs both). Called once after every
	// card advance, so a card's idle music/sound starts when it shows.
	runHandler(stack, card, card->script, "idle", "card");
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	if (bkgd)
		runHandler(stack, card, bkgd->script, "idle", "background");
}

} // End of namespace Director
