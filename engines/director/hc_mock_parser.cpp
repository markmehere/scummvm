/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Poor-man's HyperCard script interpreter.
//
// The real HyperTalk parser is not game-ready, so a handler body is run
// line by line against a small variable system instead of being parsed:
//
//   global A, B        declare globals (persist across handlers/cards)
//   put <expr> into V  V := quoted string | empty | number | word |
//                      another variable's value | literal multi-word text
//   add/subtract N to V,  add/subtract N to last word of V
//   if V is [not] <expr> then ... else ... end if   (nested, evaluated)
//   play <sound>       stop / MUSIC / a stack sound, see hc_sound.cpp.
//                      Only the first named play in a handler run sounds
//                      (later plays skipped until a "play stop"), but
//                      execution always continues: a sound must not block
//                      a following "go to", nor be stopped by one
//   go to card id <expr> [of stack "NAME"],  go to this card
//   playMovie "NAME" [, options]  play NAME as a Director movie over
//                      the card (see Window::playHCMovie); movielocation
//                      centres it on the click, h/v and every other
//                      option (loop/tempo/range/...) are ignored, and
//                      only the first real play in a handler run plays.
//                      moviepreload just remembers NAME for a later
//                      nameless playMovie in the same run.
//
// Bare words that name a variable substitute its current value in
// play/go to/if expressions; quoted strings are literal. Fallback: the
// first non-empty put of each variable anywhere in the handler body is
// prescanned, and used when the variable itself is still empty at the
// point of use (so "go to card id nextCard" still works when the branch
// that would have set nextCard was not taken). A goto shows the target
// card, runs its onIdle once, and halts the dispatch: nothing after it
// runs, and no background handler follows it. (Continuing after a goto
// in the new card's context was tried and regressed navigation: the
// old card's remaining handlers still fired against the new card.)

#include <cctype>
#include <cstring>

#include "common/debug.h"
#include "director/director.h" // g_director: _hcStacks lookup, showHCCard()
#include "director/window.h" // stage window: playHCMovie()/stopHCMovie()
#include "hc_actions.h" // hc_on_idle(), run by gotoShowCard()
#include "hc_mock_parser.h"
#include "hc_sound.h"
#include "hc/hcnb.h"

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

// Read one token at *p (skipping spaces/tabs): a quoted string ("" inside
// is an escaped quote, as in HyperTalk) or a bare token of letters,
// digits, '_', '.', '-'. Advances *p past the token.
bool parseToken(const char **p, Common::String &token, bool &quoted) {
	const char *s = *p;
	while (*s == ' ' || *s == '\t' || *s == '\r')
		++s;
	token.clear();
	quoted = false;
	if (*s == '\0')
		return false;
	if (*s == '"') {
		quoted = true;
		++s;
		while (*s) {
			if (*s == '"') {
				if (s[1] == '"') {
					token += '"';
					s += 2;
					continue;
				}
				++s;
				break;
			}
			token += *s++;
		}
	} else {
		while (isTokenChar(*s))
			token += *s++;
		if (token.empty())
			return false;
	}
	*p = s;
	return true;
}

bool isAllDigits(const Common::String &s) {
	if (s.empty())
		return false;
	for (uint i = 0; i < s.size(); ++i)
		if (!isdigit((unsigned char)s[i]))
			return false;
	return true;
}

bool parseIntStrict(const Common::String &s, int &value) {
	if (s.empty())
		return false;
	uint i = 0;
	bool neg = false;
	if (s[i] == '-') {
		neg = true;
		++i;
	}
	if (i >= s.size())
		return false;
	int v = 0;
	for (; i < s.size(); ++i) {
		if (!isdigit((unsigned char)s[i]))
			return false;
		v = v * 10 + (s[i] - '0');
	}
	value = neg ? -v : v;
	return true;
}

MCHccard *findCardById(MCHcstak *stack, uint32 id) {
	if (!stack || !stack->hccards)
		return nullptr;
	MCHccard *first = stack->hccards;
	MCHccard *card = first;
	do {
		if (card->id == id)
			return card;
		card = card->next();
	} while (card && card != first);
	return nullptr;
}

// A Finder copy ("Copy of CO.Hard Disk") is the same stack, whichever
// side carries the prefix: the file may be named for the copy while
// the stack's internal name is the original, or vice versa.
Common::String stripCopyPrefix(const Common::String &s) {
	if (s.size() > 8 && s.substr(0, 8).equalsIgnoreCase("Copy of "))
		return s.substr(8);
	return s;
}

// Stack names as stored may carry a path; scripts name stacks bare
// ("CO.1"), so match the full name or its base name.
bool stackNameMatches(const char *stackName, const Common::String &wanted) {
	if (!stackName)
		return false;
	if (Common::String(stackName).equalsIgnoreCase(wanted))
		return true;
	const char *base = stackName;
	for (const char *p = stackName; *p; ++p)
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	if (Common::String(base).equalsIgnoreCase(wanted))
		return true;
	return stripCopyPrefix(Common::String(base)).equalsIgnoreCase(stripCopyPrefix(wanted));
}

MCHcstak *findStackByName(const Common::String &name) {
	warning("osmo findStackByName: searching for '%s' among %u stack(s):", name.c_str(), g_director->_hcStacks.size());
	for (uint i = 0; i < g_director->_hcStacks.size(); ++i)
		warning("osmo findStackByName:   [%u] '%s'", i, g_director->_hcStacks[i]->name ? g_director->_hcStacks[i]->name : "(null)");
	for (uint i = 0; i < g_director->_hcStacks.size(); ++i)
		if (stackNameMatches(g_director->_hcStacks[i]->name, name)) {
			warning("osmo findStackByName: matched [%u] '%s'", i, g_director->_hcStacks[i]->name);
			return g_director->_hcStacks[i];
		}
	// Lower priority: a Finder copy of the stack file imports under
	// the name "Copy of CO.Hard Disk"; it is still that stack.
	for (uint i = 0; i < g_director->_hcStacks.size(); ++i)
		if (stackNameMatches(g_director->_hcStacks[i]->name, Common::String("Copy of ") + name)) {
			warning("osmo findStackByName: matched [%u] '%s' as copy of '%s'", i, g_director->_hcStacks[i]->name, name.c_str());
			return g_director->_hcStacks[i];
		}
	warning("osmo findStackByName: no stack matches '%s'", name.c_str());
	return nullptr;
}

// A goto target's onIdle may itself goto, and so on: cap the chain so a
// card pair bouncing between each other cannot recurse forever.
int gotoDepth = 0;
const int kMaxGotoDepth = 8;

// Dead cards: cards we must never land on. Purely a navigation list --
// a "go to" naming one is skipped and execution continues with the
// next statement, so the script's following goto (if any) still fires.
// EDIT ME: add a card id per line as new dead cards are found.
//
// 21267 (CO.4): the wait card. CO.4/20894's background script is
//   go to card id 21267
//   wait 20
//   visual dissolve
//   go to card id 22264
// i.e. 21267 is a momentary pass-through (full-screen bitmap, no
// script, no buttons): in HyperCard the wait+dissolve carries straight
// on to 22264, but halt-on-first-goto strands us on it forever.
const uint32 kDeadCardIds[] = {
	21267, 10349, 8284, 11622, 4093, 13699, 10463, 6891, 29337
};

bool isDeadCard(uint32 cardId) {
	for (uint i = 0; i < sizeof(kDeadCardIds) / sizeof(kDeadCardIds[0]); ++i)
		if (kDeadCardIds[i] == cardId)
			return true;
	return false;
}

// ---- the variable system -------------------------------------------------

// Globals outlive handlers and cards, as in HyperCard. Keys are
// lowercased names (HyperTalk is case-insensitive outside quotes).
Common::HashMap<Common::String, Common::String> gMockGlobals;

Common::String lowerCopy(const Common::String &s) {
	Common::String r = s;
	for (uint i = 0; i < r.size(); ++i)
		r.setChar((char)tolower((unsigned char)r[i]), i);
	return r;
}

struct MockVars {
	Common::HashMap<Common::String, Common::String> locals;
	Common::HashMap<Common::String, bool> globalNames;
	Common::HashMap<Common::String, Common::String> firstPut; // prescanned fallback
};

bool varExists(MockVars &vars, const Common::String &name) {
	Common::String key = lowerCopy(name);
	return vars.locals.contains(key) || gMockGlobals.contains(key);
}

// Current value, "" when unset. A name declared global in this handler
// reads/writes the global store.
Common::String varValue(MockVars &vars, const Common::String &name) {
	Common::String key = lowerCopy(name);
	if (vars.globalNames.contains(key))
		return gMockGlobals.getValOrDefault(key, Common::String(""));
	if (vars.locals.contains(key))
		return vars.locals[key];
	return gMockGlobals.getValOrDefault(key, Common::String(""));
}

void putVar(MockVars &vars, const Common::String &name, const Common::String &value) {
	Common::String key = lowerCopy(name);
	if (vars.globalNames.contains(key))
		gMockGlobals[key] = value;
	else
		vars.locals[key] = value;
}

// Resolve a token used as a value: quoted is literal; bare "empty" is
// ""; a bare word naming a set variable substitutes its (non-empty)
// value, falling back to the prescanned first non-empty put of it; any
// other bare word is literal text.
Common::String resolveToken(MockVars &vars, const Common::String &tok, bool quoted) {
	if (quoted)
		return tok;
	if (tok.equalsIgnoreCase("empty"))
		return Common::String("");
	Common::String key = lowerCopy(tok);
	Common::String value = varValue(vars, tok);
	if (!value.empty())
		return value;
	if (vars.firstPut.contains(key))
		return vars.firstPut[key];
	if (varExists(vars, tok))
		return value; // declared/set but empty
	return tok;
}

// Trimmed [start,end) of a line, as a fresh string.
Common::String trimmedLine(const char *start, const char *end) {
	while (start < end && isspace((unsigned char)*start))
		++start;
	while (end > start && isspace((unsigned char)end[-1]))
		--end;
	return Common::String(start, (uint32)(end - start));
}

// Parse a put line: "put <expr> into <var>". On success varNameOut is
// the target word and valuePartOut the raw (still unresolved) value
// text before "into", found outside quoted strings.
bool parsePutLine(const Common::String &line, Common::String &valuePartOut, Common::String &varNameOut) {
	const char *p = line.c_str();
	const char *w1s, *w1e;
	firstWord(p, &w1s, &w1e);
	const char *rest = w1e;
	bool inQuote = false;
	for (const char *s = rest; *s; ++s) {
		if (*s == '"')
			inQuote = !inQuote;
		if (!inQuote && (s[0] == ' ' || s[0] == '\t') &&
		    tolower((unsigned char)s[1]) == 'i' && tolower((unsigned char)s[2]) == 'n' &&
		    tolower((unsigned char)s[3]) == 't' && tolower((unsigned char)s[4]) == 'o' &&
		    (s[5] == ' ' || s[5] == '\t')) {
			valuePartOut = trimmedLine(rest, s);
			const char *v = s + 5;
			const char *vs, *ve;
			firstWord(v, &vs, &ve);
			varNameOut = Common::String(vs, (uint32)(ve - vs));
			return !varNameOut.empty();
		}
	}
	return false;
}

// Resolve a put's raw value text: a lone quoted string, a lone token
// (variable substitution / empty / literal), or literal multi-word text.
Common::String resolvePutValue(MockVars &vars, const Common::String &valuePart) {
	const char *p = valuePart.c_str();
	Common::String tok;
	bool quoted = false;
	const char *save = p;
	if (parseToken(&p, tok, quoted)) {
		// Anything left after the token makes it multi-word literal text
		// (unless the token was quoted and nothing follows).
		const char *q = p;
		while (*q == ' ' || *q == '\t')
			++q;
		if (*q == '\0')
			return resolveToken(vars, tok, quoted);
	}
	(void)save;
	return valuePart;
}

// Prescan: first non-empty literal put of each variable in the body,
// regardless of if/else nesting (used only as a fallback, see header).
void prescanFirstPuts(const Common::String &body, MockVars &vars) {
	const char *p = body.c_str();
	while (*p) {
		const char *lineStart = p;
		while (*p && *p != '\n')
			++p;
		const char *lineEnd = p;
		if (*p == '\n')
			++p;
		Common::String line = trimmedLine(lineStart, lineEnd);
		const char *w1s, *w1e;
		firstWord(line.c_str(), &w1s, &w1e);
		if (!wordEquals(w1s, w1e, "put"))
			continue;
		Common::String valuePart, varName;
		if (!parsePutLine(line, valuePart, varName))
			continue;
		Common::String literal;
		const char *vp = valuePart.c_str();
		bool quoted = false;
		Common::String tok;
		if (parseToken(&vp, tok, quoted)) {
			const char *q = vp;
			while (*q == ' ' || *q == '\t')
				++q;
			if (*q == '\0' && quoted)
				literal = tok;
		}
		if (literal.empty() && !quoted) {
			// Bare multi-word or single word: take the trimmed text
			// itself, unless it is the empty keyword.
			if (!valuePart.equalsIgnoreCase("empty"))
				literal = valuePart;
		}
		Common::String key = lowerCopy(varName);
		if (!literal.empty() && !vars.firstPut.contains(key))
			vars.firstPut[key] = literal;
	}
}

// Evaluate `if <var> is [not] <value>`: the variable's raw current
// value (no first-put fallback: "if MUSIC is empty" must be honest),
// compared case-insensitively, numerically when both sides are ints.
// Anything else ("if the Time is not OLDTIME", properties such as
// `the short id of this card is 12722 or ...`, functions) is NOT
// evaluated: flow control is beyond this mock's scope, so the
// condition is assumed TRUE and the branch runs. That is the
// "first goto / first play mentioned wins" rule -- e.g. a button
// guarded by a card-id test still goes to the first card in its
// script instead of falling through to a later goto. (Assuming
// false was tried: it silently skipped exactly those guarded
// gotos and sounds, Cow included.) Only the simple variable form
// above is evaluated honestly. One property is also evaluated for
// real: `the sound`, which guards the common
// `if the sound is "done" then play ...` idiom -- "done" when the
// HyperCard channel is idle, so a Cow-style one-shot plays exactly
// when nothing else is sounding.
bool evalCondition(MockVars &vars, const char *line, const char *sourceDesc) {
	const char *p = line;
	const char *w1s, *w1e;
	firstWord(p, &w1s, &w1e);
	p = w1e;
	Common::String varTok, kwTok, valTok;
	bool quoted = false;
	{ // `if the sound is [not] <value>`: the one supported property.
		const char *q = p;
		Common::String t1, t2, t3, val;
		bool q1 = false, q2 = false, q3 = false, qv = false;
		if (parseToken(&q, t1, q1) && t1.equalsIgnoreCase("the") &&
		    parseToken(&q, t2, q2) && t2.equalsIgnoreCase("sound") &&
		    parseToken(&q, t3, q3) && t3.equalsIgnoreCase("is")) {
			bool negated = false;
			if (!parseToken(&q, val, qv))
				return true; // malformed: assume taken, as below
			if (!qv && val.equalsIgnoreCase("not")) {
				negated = true;
				if (!parseToken(&q, val, qv))
					return true;
			}
			Common::String left = hc_sound_is_playing() ? "playing" : "done";
			bool result = left.equalsIgnoreCase(resolveToken(vars, val, qv));
			return negated ? !result : result;
		}
	}
	if (!parseToken(&p, varTok, quoted) || !parseToken(&p, kwTok, quoted) ||
	    !kwTok.equalsIgnoreCase("is")) {
		// Unsupported condition (properties, `or`/`and`, functions,
		// line continuations): do not evaluate flow control, assume
		// the branch is taken so its goto/play -- the first mentioned
		// in the script -- still fires.
		debug("osmo hc mock: %s: unsupported if condition '%s', assuming true", sourceDesc, line);
		return true;
	}
	bool neg = false;
	if (!parseToken(&p, valTok, quoted))
		return true; // malformed: assume taken, as above
	if (valTok.equalsIgnoreCase("not") && !quoted) {
		neg = true;
		if (!parseToken(&p, valTok, quoted))
			return true;
	}
	Common::String left = varValue(vars, varTok);
	bool result;
	if (!quoted && valTok.equalsIgnoreCase("empty")) {
		result = left.empty();
	} else {
		Common::String right = resolveToken(vars, valTok, quoted);
		int li, ri;
		if (parseIntStrict(left, li) && parseIntStrict(right, ri))
			result = li == ri;
		else
			result = left.equalsIgnoreCase(right);
	}
	return neg ? !result : result;
}

const char *const kKnownVerbs[] = {
	"show", "hide", "visual", "wait", "answer", "ask", "beep",
	"exit", "return", "do", "send", "unlock", "lock", "pop", "push",
	"next", "prev", "previous", "first", "last", "type",
	"set", "resetcd",
};

// playMovie option keywords: a first bare token in this list means the
// nameless form (play the moviepreload remembered earlier in the run:
// `playMovie movieNoUpdate, movienoclear, movielocation, h, v`).
bool isMovieOption(const Common::String &tok) {
	static const char *const kMovieOptions[] = {
		"moviebackground", "movieclick", "movieclose", "movielocation",
		"movieloop", "movienoclear", "movienoupdate", "movienosound",
		"moviepreload", "movierange", "moviestop", "movietempo",
	};
	for (uint i = 0; i < sizeof(kMovieOptions) / sizeof(kMovieOptions[0]); ++i)
		if (tok.equalsIgnoreCase(kMovieOptions[i]))
			return true;
	return false;
}

struct IfFrame {
	bool parentActive;
	bool condTrue;
	bool inElse;
};

// Show a card reached by goto and run its onIdle once (depth-capped).
// Suppressed while a right click is being dispatched (see
// DirectorEngine::_hcRightClickSuppressGoto): the handler still halts
// as if the goto had fired, but the card does not change.
void gotoShowCard(MCHcstak *stack, MCHccard *card, const char *sourceDesc) {
	if (g_director->_hcRightClickSuppressGoto) {
		debug("osmo hc mock: %s: goto suppressed (right click) to card %u", sourceDesc, card ? card->id : 0);
		return;
	}
	if (gotoDepth >= kMaxGotoDepth) {
		warning("osmo hc mock: %s: goto chain too deep, onIdle skipped on card %u", sourceDesc, card ? card->id : 0);
		return;
	}
	g_director->showHCCard(stack, card);
	++gotoDepth;
	hc_on_idle(stack, card);
	--gotoDepth;
}

// Run a handler body line by line (see file header). Returns true when
// execution must halt entirely: the first "go to card" ends the handler
// (and, via hc_actions, the dispatch), so no statement after it runs
// and no outer handler (background after card) follows the switch.
bool mockRunScript(MCHcstak *stack, MCHccard *card, const Common::String &body, const char *sourceDesc, const Common::Point &clickPos) {
	MockVars vars;
	prescanFirstPuts(body, vars);
	bool playedSound = false; // one named play per handler run (until play stop)
	bool playedMovie = false; // one playMovie per handler run
	Common::String preloadedMovie; // moviepreload name, for a nameless follow-up
	Common::Array<IfFrame> frames;

	const char *p = body.c_str();
	while (*p) {
		const char *lineStart = p;
		while (*p && *p != '\n')
			++p;
		const char *lineEnd = p;
		if (*p == '\n')
			++p;
		Common::String line = trimmedLine(lineStart, lineEnd);
		if (line.empty())
			continue;
		const char *lp = line.c_str();
		const char *w1s, *w1e;
		firstWord(lp, &w1s, &w1e);

		// Block structure first, whatever the branch state.
		if (wordEquals(w1s, w1e, "end")) {
			const char *rest = w1e;
			while (*rest == ' ' || *rest == '\t')
				++rest;
			const char *w2s, *w2e;
			firstWord(rest, &w2s, &w2e);
			if (wordEquals(w2s, w2e, "if") && !frames.empty())
				frames.pop_back();
			continue;
		}

		bool active = true;
		for (uint i = 0; i < frames.size(); ++i) {
			bool branchActive = frames[i].inElse ? !frames[i].condTrue : frames[i].condTrue;
			if (!frames[i].parentActive || !branchActive)
				active = false;
		}
		if (!active)
			continue;

		// Trailing -- comments are not stripped; the token parsers below
		// simply stop before them in the statements we handle.

		if (wordEquals(w1s, w1e, "global")) {
			const char *q = w1e;
			Common::String name;
			bool quoted = false;
			while (*q) {
				while (*q == ' ' || *q == '\t' || *q == ',')
					++q;
				if (!*q)
					break;
				if (!parseToken(&q, name, quoted))
					break;
				Common::String key = lowerCopy(name);
				vars.globalNames[key] = true;
				if (!gMockGlobals.contains(key))
					gMockGlobals[key] = Common::String("");
			}
			continue;
		}

		if (wordEquals(w1s, w1e, "put")) {
			Common::String valuePart, varName;
			if (parsePutLine(line, valuePart, varName)) {
				Common::String value = resolvePutValue(vars, valuePart);
				putVar(vars, varName, value);
				debug("osmo hc mock: %s: put %s into %s", sourceDesc, value.c_str(), varName.c_str());
			}
			continue;
		}

		if (wordEquals(w1s, w1e, "add") || wordEquals(w1s, w1e, "subtract")) {
			const bool subtract = wordEquals(w1s, w1e, "subtract");
			const char *q = w1e;
			Common::String numTok, kwTok, varTok;
			bool quoted = false;
			int delta = 0;
			if (!parseToken(&q, numTok, quoted) || !parseIntStrict(numTok, delta) ||
			    !parseToken(&q, kwTok, quoted) || !kwTok.equalsIgnoreCase("to"))
				continue;
			if (subtract)
				delta = -delta;
			// Optional "last word of" before the variable name.
			const char *saveQ = q;
			Common::String t1, t2, t3;
			bool q1 = false, q2 = false, q3 = false;
			bool lastWord = false;
			if (parseToken(&q, t1, q1) && t1.equalsIgnoreCase("last") &&
			    parseToken(&q, t2, q2) && t2.equalsIgnoreCase("word") &&
			    parseToken(&q, t3, q3) && t3.equalsIgnoreCase("of") &&
			    parseToken(&q, varTok, quoted)) {
				lastWord = true;
			} else {
				q = saveQ;
				if (!parseToken(&q, varTok, quoted))
					continue;
			}
			Common::String current = varValue(vars, varTok);
			Common::String updated;
			if (lastWord) {
				// Increment/decrement the last whitespace-separated word
				// (numeric), keeping any prefix ("Interlude 0" -> "Interlude 1").
				int split = -1;
				for (int i = (int)current.size() - 1; i >= 0; --i) {
					if (current[i] == ' ' || current[i] == '\t') {
						split = i;
						break;
					}
				}
				Common::String last = split >= 0 ? Common::String(current.c_str() + split + 1) : current;
				int lastNum = 0;
				if (!parseIntStrict(last, lastNum))
					continue;
				updated = split >= 0 ? Common::String(current.c_str(), (uint32)split + 1) : Common::String("");
				updated += Common::String::format("%d", lastNum + delta);
			} else {
				int curNum = 0;
				parseIntStrict(current, curNum);
				updated = Common::String::format("%d", curNum + delta);
			}
			putVar(vars, varTok, updated);
			debug("osmo hc mock: %s: %s %d -> %s", sourceDesc, varTok.c_str(), delta, updated.c_str());
			continue;
		}

		if (wordEquals(w1s, w1e, "play")) {
			const char *q = w1e;
			Common::String tok;
			bool quoted = false;
			if (!parseToken(&q, tok, quoted))
				continue;
			Common::String resolved = resolveToken(vars, tok, quoted);
			if (resolved.equalsIgnoreCase("stop")) {
				debug("osmo hc mock: %s: play stop", sourceDesc);
				hc_stop_sound();
				playedSound = false; // a later named play may sound again
				continue;
			}
			if (resolved.empty() || resolved.equalsIgnoreCase("MUSIC")) {
				// No music faked: an unset MUSIC (or empty) plays nothing,
				// but execution continues (a following go to must still run).
				debug("osmo hc mock: %s: play %s ignored (no sound named, MUSIC not faked)",
				      sourceDesc, tok.c_str());
				continue;
			}
			if (playedSound) {
				debug("osmo hc mock: %s: play '%s' skipped (a sound already played in this handler)", sourceDesc, resolved.c_str());
				continue;
			}
			if (hc_play_sound_named(stack, resolved)) {
				debug("osmo hc mock: %s: played sound '%s'", sourceDesc, resolved.c_str());
				playedSound = true;
				continue; // execution continues: a following go to must still run
			}
			debug("osmo hc mock: %s: play '%s' found no such sound, continuing", sourceDesc, resolved.c_str());
			continue;
		}

		if (wordEquals(w1s, w1e, "playmovie")) {\
			const char *q = w1e;
			Common::String movieName;
			bool centreAtClick = false, preloadOnly = false, stopMovie = false, persistAfterFinish = false, noClear = false;
			bool firstToken = true;
			for (;;) {
				while (*q == ' ' || *q == '\t' || *q == ',' || *q == '\r')
					++q;
				if (!*q)
					break;
				Common::String tok;
				bool quoted = false;
				if (!parseToken(&q, tok, quoted))
					break;
				if (firstToken && (quoted || !isMovieOption(tok))) {
					// Quoted name, or a variable holding one (incl. a
					// variable literally called "movie").
					movieName = resolveToken(vars, tok, quoted);
				} else if (!quoted) {
					if (tok.equalsIgnoreCase("movielocation"))
						centreAtClick = true;
					else if (tok.equalsIgnoreCase("movienoupdate"))
						persistAfterFinish = true;
					else if (tok.equalsIgnoreCase("movienoclear"))
						noClear = true;
					else if (tok.equalsIgnoreCase("moviepreload"))
						preloadOnly = true;
					else if (tok.equalsIgnoreCase("movieclose") || tok.equalsIgnoreCase("moviestop"))
						stopMovie = true;
				}
				firstToken = false;
			}
			Window *stage = g_director ? g_director->getStage() : nullptr;
			if (stopMovie && movieName.empty()) {
				debug("osmo hc mock: %s: playMovie movieclose/moviestop", sourceDesc);
				if (stage)
					stage->stopHCMovie();
				playedMovie = false;
				continue;
			}
			if (movieName.empty())
				movieName = preloadedMovie; // nameless follow-up to a preload
			// Special case: a movie named exactly "Lamp" (case-sensitive)
			// never gets movienoclear, even when specified; "lamp"/"LAMP"
			// do. Applied after name resolution, so token order and the
			// nameless/preload form do not matter.
			if (movieName == "Lamp")
				noClear = false;
			if (movieName.empty()) {
				debug("osmo hc mock: %s: playMovie with no movie and no preload in this run, ignored", sourceDesc);
				continue;
			}
			if (preloadOnly) {
				preloadedMovie = movieName; // remembered only; not played yet
				debug("osmo hc mock: %s: playMovie '%s' preloaded (not played)", sourceDesc, movieName.c_str());
				continue;
			}
			if (playedMovie) {
				debug("osmo hc mock: %s: playMovie '%s' skipped (a movie already played in this handler)", sourceDesc, movieName.c_str());
				continue;
			}
			if (stage && stage->playHCMovie(movieName, centreAtClick, clickPos, persistAfterFinish, noClear)) {
				playedMovie = true;
				preloadedMovie.clear();
				continue; // execution continues; the overlay plays on the card
			}
			debug("osmo hc mock: %s: playMovie '%s' could not play, continuing", sourceDesc, movieName.c_str());
			continue;
		}

		if (wordEquals(w1s, w1e, "go") || wordEquals(w1s, w1e, "goto")) {
			const char *q = w1e;
			Common::String tok;
			bool quoted = false;
			if (wordEquals(w1s, w1e, "go")) {
				if (!parseToken(&q, tok, quoted) || !tok.equalsIgnoreCase("to"))
					continue; // some other "go ..." phrase
			}
			const char *saveQ = q;
			if (!parseToken(&q, tok, quoted))
				continue;
			if (tok.equalsIgnoreCase("this")) {
				Common::String tok2;
				bool q2 = false;
				if (parseToken(&q, tok2, q2) && tok2.equalsIgnoreCase("card")) {
					if (card && isDeadCard(card->id)) {
						debug("osmo hc mock: %s: go to this card (%u) blocked: dead card, continuing", sourceDesc, card->id);
					} else {
						debug("osmo hc mock: %s: go to this card (%u)", sourceDesc, card ? card->id : 0);
						gotoShowCard(stack, card, sourceDesc);
					}
				}
				continue;
			}
			if (!tok.equalsIgnoreCase("card")) {
				debug("osmo hc mock: %s: 'go to %s' not implemented (only card id / this card)", sourceDesc, tok.c_str());
				continue;
			}
			if (!parseToken(&q, tok, quoted) || !tok.equalsIgnoreCase("id")) {
				debug("osmo hc mock: %s: 'go to card %s' not implemented (only card id)", sourceDesc, tok.c_str());
				continue;
			}
			if (!parseToken(&q, tok, quoted)) {
				debug("osmo hc mock: %s: go to card id: missing id", sourceDesc);
				continue;
			}
			Common::String idText = resolveToken(vars, tok, quoted);
			if (!isAllDigits(idText)) {
				debug("osmo hc mock: %s: go to card id %s is not a card id number", sourceDesc, idText.c_str());
				continue;
			}
			uint32 cardId = 0;
			for (uint i = 0; i < idText.size(); ++i)
				cardId = cardId * 10 + (uint32)(idText[i] - '0');
			(void)saveQ;
			if (isDeadCard(cardId)) {
				// Dead card: do not land on it and do not halt -- the
				// script's next statements (wait/visual/next goto) run.
				debug("osmo hc mock: %s: go to card id %u blocked: dead card, continuing", sourceDesc, cardId);
				continue;
			}

			MCHcstak *targetStack = stack; // no "of": the active stack
			Common::String stackName;
			Common::String maybeOf;
			bool maybeQuoted = false;
			if (parseToken(&q, maybeOf, maybeQuoted) && (maybeOf.equalsIgnoreCase("of") || maybeOf.equalsIgnoreCase("in"))) {
				if (!parseToken(&q, tok, quoted) || !tok.equalsIgnoreCase("stack")) {
					warning("osmo hc mock: %s: go to card id %u of %s: expected 'stack'", sourceDesc, cardId, tok.c_str());
					return true; // first card mentioned wins, even unresolved: stop here
				}
				if (!parseToken(&q, stackName, quoted)) {
					warning("osmo hc mock: %s: go to card id %u of stack: missing stack name", sourceDesc, cardId);
					return true;
				}
				targetStack = findStackByName(stackName);
				if (!targetStack) {
					warning("osmo hc mock: %s: go to card id %u of stack '%s': no such stack", sourceDesc, cardId, stackName.c_str());
					return true;
				}
			}

			MCHccard *targetCard = findCardById(targetStack, cardId);
			if (!targetCard) {
				warning("osmo hc mock: %s: go to card id %u: no such card in stack '%s'", sourceDesc, cardId,
				        targetStack->name ? targetStack->name : "(noname)");
				return true; // first card mentioned wins, even unresolved: stop here
			}
			debug("osmo hc mock: %s: go to card id %u%s%s", sourceDesc, cardId,
			      stackName.empty() ? "" : " of stack ", stackName.c_str());
			gotoShowCard(targetStack, targetCard, sourceDesc);
			return true; // halt: nothing continues after the switch
		}

		for (uint i = 0; i < sizeof(kKnownVerbs) / sizeof(kKnownVerbs[0]); ++i) {
			if (wordEquals(w1s, w1e, kKnownVerbs[i])) {
				debug("osmo hc mock: %s: verb '%s' not implemented yet", sourceDesc,
				      Common::String(w1s, (uint32)(w1e - w1s)).c_str());
				continue;
			}
		}
	}
	return false;
}

} // End of anonymous namespace

bool hc_mock_run_handler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler, const char *label, const Common::Point &clickPos) {
	Common::String body;
	if (!extractHandler(script, handler, body))
		return false;
	debug("osmo hc: %s on %s (card %u)", label, handler, card ? card->id : 0);
	debugPrintScript(label, script); // full owner script, indented (debug burst aid)
	Common::String sourceDesc = Common::String::format("%s on%s", label, handler);
	return mockRunScript(stack, card, body, sourceDesc.c_str(), clickPos);
}

} // End of namespace Director
