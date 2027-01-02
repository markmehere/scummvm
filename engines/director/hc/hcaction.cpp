/* Copyright (C) 2003-2015 LiveCode Ltd.
 *
 * This file is part of LiveCode.
 *
 * LiveCode is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License v3 as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LiveCode is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * PoC: trimmed HyperCard `go` and `visual` statements. The reference
 * implementations (cmdse.cpp / visual.cpp) are not imported; these
 * cover what Cosmic Osmo scripts use:
 *   go to card id <expr> [of|in stack <expr>]
 *   go to card <expr> [of|in stack <expr>]
 *   go to this card | go to next card | go to prev card
 *   visual <effect words to end of line>
 * Evaluation forwards to the registered Director-side action sink
 * (hcaction-sink.h): real in hc_actions.cpp, faked in unit tests.
 */

#include "prefix.h"

#include "globdefs.h"
#include "objdefs.h"
#include "parsedef.h"
#include "filedefs.h"

#include "globals-core.h"

#include "scriptpt.h"
#include "chunk.h"
#include "mcerror.h"
#include "cmds.h"
#include "visual.h"
#include "literal.h"
#include "mcstring.h"
#include "exec.h"
#include "property.h" // PoC: hcResolveButtonTarget/hcParsePointString (exec-core.cpp)
#include "hcaction-sink.h"

#include "common/debug.h" // PoC: ScummVM debug() only

namespace Director {

static HcActionSink *s_actionSink = nullptr;

void hcSetActionSink(HcActionSink *sink) {
	s_actionSink = sink;
}

HcActionSink *hcGetActionSink() {
	return s_actionSink;
}

} // namespace Director

namespace {

// The current token's text as a ScummVM string ("" if none).
Common::String hcTokenText(MCScriptPoint &sp) {
	Common::String text;
	MCAutoStringRefAsCString t_cstr;
	/* UNCHECKED */ t_cstr.Lock(MCNameGetString(sp.gettoken_nameref()));
	const char *t_name = *t_cstr;
	if (t_name)
		text = t_name;
	return text;
}

// A literal string expression holding text.
MCExpression *hcMakeLiteralTerm(const Common::String &text) {
	MCStringRef t_ref = nullptr;
	if (!MCStringCreateWithCString(text.c_str(), t_ref))
		return nullptr;
	MCExpression *t_term = new (nothrow) MCLiteral(t_ref);
	MCValueRelease(t_ref);
	return t_term;
}

// Parse one destination expression term: a number word taken
// literally, anything else as a full expression.
Parse_stat hcParseDestExp(MCScriptPoint &sp, MCExpression *&r_exp) {
	Symbol_type type;
	if (sp.next(type) != PS_NORMAL)
		return PS_ERROR;
	Common::String t_text = hcTokenText(sp);
	bool t_numeric = !t_text.empty() && t_text[0] >= '0' && t_text[0] <= '9';
	if (t_numeric && type != ST_LIT)
		r_exp = hcMakeLiteralTerm(t_text);
	else {
		sp.backup();
		if (sp.parseexp(False, True, &r_exp) != PS_NORMAL)
			return PS_ERROR;
	}
	return r_exp != nullptr ? PS_NORMAL : PS_ERROR;
}

bool hcEvalAsString(MCExecContext &ctxt, MCExpression *expr, Common::String &r_value) {
	MCStringRef t_ref = nullptr;
	if (!ctxt.EvalExprAsStringRef(expr, EE_GO_BADCARDEXP, t_ref))
		return false;
	const char *t_cstr = t_ref ? MCStringGetCString(t_ref) : nullptr;
	r_value = t_cstr ? t_cstr : "";
	MCValueRelease(t_ref);
	return true;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////
// MCGo

MCGo::~MCGo() {
	delete background;
	delete stack;
	delete card;
	delete window;
	delete widget;
}

Parse_stat MCGo::parse(MCScriptPoint &sp) {
	initpoint(sp);
	thisstack = True;

	Symbol_type type;
	// HyperTalk allows the "to" to be dropped (go card id 1283,
	// go next, go back), so consume it only when present.
	if (sp.next(type) != PS_NORMAL) {
		MCperror->add(PE_GO_NODEST, sp);
		return PS_ERROR;
	}
	if (sp.token_is_cstring("to")) {
		if (sp.next(type) != PS_NORMAL) {
			MCperror->add(PE_GO_NODEST, sp);
			return PS_ERROR;
		}
	}

	// Directional destinations, with or without a trailing "card".
	Chunk_term t_direction = CT_UNDEFINED;
	if (sp.token_is_cstring("this"))
		t_direction = CT_THIS;
	else if (sp.token_is_cstring("next"))
		t_direction = CT_NEXT;
	else if (sp.token_is_cstring("prev") || sp.token_is_cstring("previous"))
		t_direction = CT_PREV;
	else if (sp.token_is_cstring("back") || sp.token_is_cstring("backward"))
		t_direction = CT_BACKWARD;
	else if (sp.token_is_cstring("first"))
		t_direction = CT_FIRST;
	else if (sp.token_is_cstring("last"))
		t_direction = CT_LAST;
	if (t_direction != CT_UNDEFINED) {
		direction = t_direction;
		if (sp.next(type) == PS_NORMAL && !sp.token_is_cstring("card"))
			sp.backup();
		return PS_NORMAL;
	}
	// "cd" is HyperCard's abbreviation of "card".
	if (!sp.token_is_cstring("card") && !sp.token_is_cstring("cd")) {
		MCperror->add(PE_GO_BADCHUNKTYPE, sp);
		return PS_ERROR;
	}

	card = new (nothrow) MCCRef();
	card->etype = CT_CARD;
	if (sp.next(type) != PS_NORMAL) {
		MCperror->add(PE_GO_NOID, sp);
		return PS_ERROR;
	}
	if (sp.token_is_cstring("id")) {
		card->ptype = CT_ID;
		if (hcParseDestExp(sp, card->startpos) != PS_NORMAL) {
			MCperror->add(PE_GO_BADCHUNKEXP, sp);
			return PS_ERROR;
		}
	} else {
		sp.backup();
		if (hcParseDestExp(sp, card->startpos) != PS_NORMAL) {
			MCperror->add(PE_GO_BADCHUNKEXP, sp);
			return PS_ERROR;
		}
		card->ptype = CT_EXPRESSION;
	}

	// Optional "of stack <expr>" / "in stack <expr>" / "from stack <expr>".
	if (sp.next(type) == PS_NORMAL) {
		if (sp.token_is_cstring("of") || sp.token_is_cstring("in") || sp.token_is_cstring("from")) {
			thisstack = False;
			if (sp.next(type) != PS_NORMAL || !sp.token_is_cstring("stack")) {
				MCperror->add(PE_GO_BADCHUNKTYPE, sp);
				return PS_ERROR;
			}
			stack = new (nothrow) MCCRef();
			stack->etype = CT_STACK;
			if (hcParseDestExp(sp, stack->startpos) != PS_NORMAL) {
				MCperror->add(PE_GO_BADCHUNKEXP, sp);
				return PS_ERROR;
			}
		} else
			sp.backup();
	}
	return PS_NORMAL;
}

void MCGo::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc go: no action sink installed");
		ctxt.Throw();
		return;
	}

	Director::HcGoMode t_mode = Director::kHcGoCardId;
	int32_t t_cardId = 0;
	Common::String t_cardName;
	Common::String t_stackName;

	// A card destination wins: MCGo's default direction is
	// CT_BACKWARD, set only meaningfully by the directional forms
	// (which leave card null).
	if (card == nullptr && direction == CT_THIS)
		t_mode = Director::kHcGoThisCard;
	else if (card == nullptr && direction == CT_NEXT)
		t_mode = Director::kHcGoNextCard;
	else if (card == nullptr && direction == CT_PREV)
		t_mode = Director::kHcGoPrevCard;
	else if (card == nullptr && direction == CT_BACKWARD)
		t_mode = Director::kHcGoBack;
	else if (card == nullptr && direction == CT_FIRST)
		t_mode = Director::kHcGoFirstCard;
	else if (card == nullptr && direction == CT_LAST)
		t_mode = Director::kHcGoLastCard;
	else if (card != nullptr) {
		if (card->ptype == CT_ID) {
			double t_id = 0;
			if (!ctxt.EvalExprAsDouble(card->startpos, EE_GO_BADCARDEXP, t_id))
				return;
			t_cardId = (int32_t)t_id;
			t_mode = Director::kHcGoCardId;
		} else {
			if (!hcEvalAsString(ctxt, card->startpos, t_cardName))
				return;
			t_mode = Director::kHcGoCardName;
		}
	}
	if (stack != nullptr && stack->startpos != nullptr) {
		if (!hcEvalAsString(ctxt, stack->startpos, t_stackName))
			return;
	}

	if (!t_sink->goToCard(t_mode, t_stackName, t_cardId, t_cardName)) {
		warning("osmo hc go: destination not found (mode %d, stack '%s', card %d '%s')",
		        (int)t_mode, t_stackName.c_str(), t_cardId, t_cardName.c_str());
		ctxt.Throw();
	}
}

////////////////////////////////////////////////////////////////////////////////
// MCVisualEffect (trimmed: the effect phrase is kept as one string
// for the sink; hc/visual.cpp's structured parse is not imported)

MCVisualEffect::~MCVisualEffect() {
	while (parameters != NULL) {
		KeyValue *t_kv = parameters;
		parameters = t_kv->next;
		MCMemoryDeleteArray(const_cast<char *>(t_kv->key));
		delete t_kv->value;
		delete t_kv;
	}
	delete nameexp;
	delete soundexp;
}

Parse_stat MCVisualEffect::parse(MCScriptPoint &sp) {
	initpoint(sp);
	Symbol_type type;
	Common::String t_effect;
	while (sp.next(type) == PS_NORMAL) {
		if (!t_effect.empty())
			t_effect += ' ';
		t_effect += hcTokenText(sp);
	}
	if (t_effect.empty()) {
		MCperror->add(PE_VISUAL_NOTVISUAL, sp);
		return PS_ERROR;
	}
	nameexp = hcMakeLiteralTerm(t_effect);
	return nameexp != nullptr ? PS_NORMAL : PS_ERROR;
}

void MCVisualEffect::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc visual: no action sink installed");
		ctxt.Throw();
		return;
	}
	Common::String t_effect;
	if (!hcEvalAsString(ctxt, nameexp, t_effect))
		return;
	debug("osmo hc visual: %s", t_effect.c_str());
	t_sink->visualEffect(t_effect);
}

////////////////////////////////////////////////////////////////////////////////
// MCShow / MCHide (trimmed from cmdss.cpp in DONOTUSEhccomplete)
//
// Reference parse kept, minus the OXT-Beyond "show <path> in finder"
// reveal form. SO_OBJECT (a button chunk) and the card picture
// execute, through the sink; the other targets (background
// picture, palette, menu bar, all cards, ...) parse as in the
// reference but exec as loud stubs -- there are no such objects
// in the no-build layer yet. Reference
// exec (exec-interface.cpp) sets P_LOCATION when an `at` point is
// given, then P_VISIBLE; visibility on an MCHcbutton is its
// HC_B_INVISIBLE atts bit, toggled by the sink. An optional
// `with [visual] <effect>` runs the trimmed visual statement
// (log-only, as everywhere in this PoC) before the visibility set.

namespace {

// Optional `with [visual] <effect>` after a show/hide object.
Parse_stat hcParseShowHideEffect(MCScriptPoint &sp, MCVisualEffect *&effect) {
	effect = nullptr;
	Symbol_type type;
	MCScriptPoint save(sp);
	if (sp.next(type) != PS_NORMAL || !sp.token_is_cstring("with")) {
		sp.restore(save);
		return PS_NORMAL;
	}
	if (sp.next(type) == PS_NORMAL && sp.token_is_cstring("visual")) {
		// effect words follow
	} else
		sp.backup();
	effect = new (nothrow) MCVisualEffect;
	if (effect == nullptr || effect->parse(sp) != PS_NORMAL)
		return PS_ERROR;
	return PS_NORMAL;
}

bool hcExecShowHideObject(MCExecContext &ctxt, MCChunk *chunk,
                          MCExpression *location, MCVisualEffect *effect,
                          bool show) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc show/hide: no action sink installed");
		ctxt.Throw();
		return false;
	}
	Director::HcLocTargetKind t_kind;
	Common::String t_ref;
	if (!hcResolveButtonTarget(ctxt, chunk, t_kind, t_ref)) {
		debug("osmo hc %s: target not resolved", show ? "show" : "hide");
		ctxt.Throw();
		return false;
	}
	if (location != nullptr) {
		Common::String t_point;
		int32_t t_x = 0, t_y = 0;
		if (!hcEvalAsString(ctxt, location, t_point) || !hcParsePointString(t_point, t_x, t_y)
		        || !t_sink->setButtonLoc(t_kind, t_ref, t_x, t_y)) {
			debug("osmo hc show: bad location '%s'", t_point.c_str());
			ctxt.Throw();
			return false;
		}
	}
	if (effect != nullptr) {
		effect->exec_ctxt(ctxt);
		if (ctxt.GetExecStat() != ES_NORMAL)
			return false;
	}
	if (!t_sink->setButtonVisible(t_kind, t_ref, show)) {
		debug("osmo hc %s: target not resolved", show ? "show" : "hide");
		ctxt.Throw();
		return false;
	}
	return true;
}

} // namespace

MCShow::~MCShow() {
	delete ton;
	delete location;
	delete effect;
}

Parse_stat MCShow::parse(MCScriptPoint &sp) {
	Symbol_type type;
	const LT *te;

	initpoint(sp);
	if (sp.next(type) == PS_NORMAL) {
		if (sp.lookup(SP_SHOW, te) == PS_NORMAL) {
			which = (Show_object)te->which;
			switch (which) {
			case SO_CARD:
			case SO_BACKGROUND:
				if (sp.skip_token(SP_SHOW, TT_UNDEFINED, SO_PICTURE) == PS_NORMAL) {
					card = which == SO_CARD;
					which = SO_PICTURE;
					return PS_NORMAL;
				}
				if (sp.skip_token(SP_SHOW, TT_UNDEFINED, SO_WINDOW) == PS_NORMAL) {
					which = SO_PALETTE;
					return PS_NORMAL;
				}
				sp.backup();
				which = SO_OBJECT;
				break;
			case SO_ALL:
			case SO_MARKED:
				if (sp.skip_token(SP_FACTOR, TT_CLASS, CT_CARD) != PS_NORMAL) {
					MCperror->add(PE_SHOW_BADTARGET, sp);
					return PS_ERROR;
				}
				return PS_NORMAL;
			case SO_GROUPS:
				return PS_NORMAL;
			case SO_PICTURE:
				card = False; // PoC: the reference leaves this unset here
				sp.skip_token(SP_FACTOR, TT_OF);
				break;
			case SO_WINDOW:
				sp.backup();
				which = SO_OBJECT;
				break;
			default:
				while (sp.skip_token(SP_SHOW, TT_UNDEFINED) == PS_NORMAL)
					;
				if (sp.skip_token(SP_FACTOR, TT_PREP, PT_AT) == PS_NORMAL) {
					if (sp.parseexp(False, True, &location) != PS_NORMAL) {
						MCperror->add(PE_SHOW_BADLOCATION, sp);
						return PS_ERROR;
					}
				}
				return PS_NORMAL;
			}
		} else
			sp.backup();
	} else {
		MCperror->add(PE_SHOW_BADTARGET, sp);
		return PS_ERROR;
	}
	ton = new (nothrow) MCChunk(False);
	if (ton->parse(sp, False) != PS_NORMAL) {
		MCperror->add(PE_SHOW_BADTARGET, sp);
		return PS_ERROR;
	}
	if (sp.skip_token(SP_FACTOR, TT_PREP, PT_AT) == PS_NORMAL) {
		if (sp.parseexp(False, True, &location) != PS_NORMAL) {
			MCperror->add(PE_SHOW_BADLOCATION, sp);
			return PS_ERROR;
		}
	} else if (sp.skip_token(SP_FACTOR, TT_CHUNK, CT_CARD) == PS_NORMAL
	           || sp.skip_token(SP_FACTOR, TT_CLASS, CT_CARD) == PS_NORMAL)
		which = SO_CARD;
	if (hcParseShowHideEffect(sp, effect) != PS_NORMAL) {
		MCperror->add(PE_SHOW_BADEFFECT, sp);
		return PS_ERROR;
	}
	return PS_NORMAL;
}

void MCShow::exec_ctxt(MCExecContext &ctxt) {
	if (which == SO_OBJECT) {
		hcExecShowHideObject(ctxt, ton, location, effect, true);
		return;
	}
	if (which == SO_PICTURE && card) {
		// `show card picture`: the current card's own bitmap.
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		if (t_sink == nullptr || !t_sink->setCardPictureVisible(true)) {
			debug("osmo hc show: card picture target not resolved");
			ctxt.Throw();
		}
		return;
	}
	debug("osmo hc stub: MCShow target kind %d not supported", (int)which);
	ctxt.Throw();
}

MCHide::~MCHide() {
	delete object;
	delete effect;
}

Parse_stat MCHide::parse(MCScriptPoint &sp) {
	Symbol_type type;
	const LT *te;

	initpoint(sp);
	if (sp.next(type) == PS_NORMAL) {
		if (sp.lookup(SP_SHOW, te) == PS_NORMAL) {
			if (te->which == SO_CARD || te->which == SO_BACKGROUND) {
				MCScriptPoint oldsp(sp);
				// PoC: `hide card picture` -- the reference parse
				// misses this (it only tries the class word below,
				// then falls through to object resolution, where
				// the card's picture is an object). Take the same
				// SO_PICTURE branch MCShow takes, for the same
				// semantics through the sink.
				if (sp.skip_token(SP_SHOW, TT_UNDEFINED, SO_PICTURE) == PS_NORMAL) {
					card = (Show_object)te->which == SO_CARD;
					which = SO_PICTURE;
					return PS_NORMAL;
				}
				if (sp.skip_token(SP_FACTOR, TT_CLASS, CT_CARD) == PS_NORMAL) {
					card = (Show_object)te->which == SO_CARD;
					which = SO_PICTURE;
					return PS_NORMAL;
				}
				if (sp.skip_token(SP_SHOW, TT_UNDEFINED, SO_WINDOW) == PS_NORMAL) {
					which = SO_PALETTE;
					return PS_NORMAL;
				}
				sp = oldsp;
				sp.backup();
			} else {
				which = (Show_object)te->which;
				if (which == SO_GROUPS)
					return PS_NORMAL;
				if (which == SO_WINDOW) {
					sp.backup();
					which = SO_OBJECT;
				} else if (which == SO_PICTURE) {
					card = False; // PoC: the reference leaves this unset here
					sp.skip_token(SP_FACTOR, TT_OF);
				}
				else {
					while (sp.skip_token(SP_SHOW, TT_UNDEFINED) == PS_NORMAL)
						;
					return PS_NORMAL;
				}
			}
		} else
			sp.backup();
	} else {
		MCperror->add(PE_HIDE_BADTARGET, sp);
		return PS_ERROR;
	}
	object = new (nothrow) MCChunk(False);
	if (object->parse(sp, False) != PS_NORMAL) {
		MCperror->add(PE_HIDE_BADTARGET, sp);
		return PS_ERROR;
	}
	if (hcParseShowHideEffect(sp, effect) != PS_NORMAL) {
		MCperror->add(PE_HIDE_BADEFFECT, sp);
		return PS_ERROR;
	}
	return PS_NORMAL;
}

void MCHide::exec_ctxt(MCExecContext &ctxt) {
	if (which == SO_OBJECT) {
		hcExecShowHideObject(ctxt, object, nullptr, effect, false);
		return;
	}
	if (which == SO_PICTURE && card) {
		// `hide card picture`: the current card's own bitmap.
		Director::HcActionSink *t_sink = Director::hcGetActionSink();
		if (t_sink == nullptr || !t_sink->setCardPictureVisible(false)) {
			debug("osmo hc hide: card picture target not resolved");
			ctxt.Throw();
		}
		return;
	}
	debug("osmo hc stub: MCHide target kind %d not supported", (int)which);
	ctxt.Throw();
}

////////////////////////////////////////////////////////////////////////////////
// MCLock / MCUnlock (trimmed: screen, messages and recent only;
// the other lock targets were no-ops before and stay no-ops, logged)

namespace {

Lock_constants hcLockTarget(const Common::String &word) {
	if (word.equalsIgnoreCase("screen"))
		return LC_SCREEN;
	if (word.equalsIgnoreCase("messages"))
		return LC_MSGS;
	if (word.equalsIgnoreCase("moves"))
		return LC_MOVES;
	if (word.equalsIgnoreCase("recent"))
		return LC_RECENT;
	if (word.equalsIgnoreCase("cursor"))
		return LC_CURSOR;
	if (word.equalsIgnoreCase("menus"))
		return LC_MENUS;
	if (word.equalsIgnoreCase("clipboard"))
		return LC_CLIPBOARD;
	if (word.equalsIgnoreCase("colormap"))
		return LC_COLORMAP;
	if (word.equalsIgnoreCase("error") || word.equalsIgnoreCase("dialog") || word.equalsIgnoreCase("dialogs"))
		return LC_ERRORS;
	return LC_UNDEFINED;
}

void hcConsumeRestOfLine(MCScriptPoint &sp) {
	Symbol_type type;
	while (sp.next(type) == PS_NORMAL) {
	}
}

} // namespace

MCLock::~MCLock() {
	delete rect;
}

Parse_stat MCLock::parse(MCScriptPoint &sp) {
	initpoint(sp);
	Symbol_type type;
	if (sp.next(type) != PS_NORMAL)
		return PS_ERROR;
	which = hcLockTarget(hcTokenText(sp));
	// `lock screen for visual effect in <rect>` is a LiveCode-ism, not
	// in the 1990s stacks; if it appears, plain-lock the screen.
	if (which == LC_SCREEN && sp.next(type) == PS_NORMAL && sp.token_is_cstring("for"))
		which = LC_SCREEN_FOR_EFFECT;
	hcConsumeRestOfLine(sp);
	return PS_NORMAL;
}

void MCLock::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc lock: no action sink installed");
		ctxt.Throw();
		return;
	}
	switch (which) {
	case LC_SCREEN_FOR_EFFECT:
		debug("osmo hc lock: lock screen for visual effect treated as plain lock");
		// fall through
	case LC_SCREEN:
		t_sink->lockScreen();
		break;
	case LC_MSGS:
		t_sink->setLockMessages(true);
		break;
	case LC_RECENT:
		t_sink->setLockRecent(true);
		break;
	default:
		debug("osmo hc lock: lock target %d not supported, ignored", (int)which);
		break;
	}
}

MCUnlock::~MCUnlock() {
	delete effect;
}

Parse_stat MCUnlock::parse(MCScriptPoint &sp) {
	initpoint(sp);
	Symbol_type type;
	if (sp.next(type) != PS_NORMAL)
		return PS_ERROR;
	which = hcLockTarget(hcTokenText(sp));
	if (which == LC_SCREEN && sp.next(type) == PS_NORMAL && sp.token_is_cstring("with")) {
		// The trimmed MCVisualEffect parse consumes the effect phrase
		// to end of line and keeps it as one literal string.
		effect = new (nothrow) MCVisualEffect;
		if (effect == nullptr || effect->parse(sp) != PS_NORMAL)
			return PS_ERROR;
	}
	hcConsumeRestOfLine(sp);
	return PS_NORMAL;
}

void MCUnlock::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc lock: no action sink installed");
		ctxt.Throw();
		return;
	}
	switch (which) {
	case LC_SCREEN:
		// Reference order: run the effect first (it queues there;
		// here it dispatches to the visual sink, still log-only),
		// then unlock so the accumulated card presents. A bad effect
		// aborts the unlock, as in the reference.
		if (effect != nullptr) {
			effect->exec_ctxt(ctxt);
			if (ctxt.GetExecStat() != ES_NORMAL) {
				debug("osmo hc lock: unlock screen with bad effect");
				return;
			}
		}
		t_sink->unlockScreen();
		break;
	case LC_MSGS:
		t_sink->setLockMessages(false);
		break;
	case LC_RECENT:
		t_sink->setLockRecent(false);
		break;
	case LC_SCREEN_FOR_EFFECT:
		debug("osmo hc lock: unlock screen for visual effect not supported, ignored");
		break;
	default:
		debug("osmo hc lock: unlock target %d not supported, ignored", (int)which);
		break;
	}
}

////////////////////////////////////////////////////////////////////////////////
// MCPlayMovie (trimmed)

namespace {

bool hcIsMovieOptionWord(const Common::String &text) {
	static const char *const kOptions[] = {
		"movienoclear", "movienoupdate", "moviepreload", "movieclose",
		"moviestop", "movielocation", "movierange", "movietempo",
		"movieloop", "movienosound", "moviebackground", "movieclick",
	};
	for (uint i = 0; i < sizeof(kOptions) / sizeof(kOptions[0]); ++i)
		if (text.equalsIgnoreCase(kOptions[i]))
			return true;
	return false;
}

// The movie named by an earlier `playMovie ..., moviepreload`,
// process-wide: preloads are routinely not followed by the play in
// the same script block (1990s loading delays; harmless now).
Common::String s_preloadedMovie;

bool hcEvalPlayString(MCExecContext &ctxt, MCExpression *expr, Common::String &r_value) {
	MCStringRef t_ref = nullptr;
	if (!ctxt.EvalExprAsStringRef(expr, EE_PLAY_BADCLIP, t_ref))
		return false;
	const char *t_cstr = t_ref ? MCStringGetCString(t_ref) : nullptr;
	r_value = t_cstr ? t_cstr : "";
	MCValueRelease(t_ref);
	return true;
}

} // namespace

MCPlayMovie::~MCPlayMovie() {
	for (uint32 i = 0; i < m_argcount; ++i)
		delete m_args[i];
	delete[] m_args;
}

Parse_stat MCPlayMovie::parse(MCScriptPoint &sp) {
	initpoint(sp);
	auto appendArg = [this](MCExpression *p_term) {
		MCExpression **t_args = new (nothrow) MCExpression *[m_argcount + 1];
		for (uint32 i = 0; i < m_argcount; ++i)
			t_args[i] = m_args[i];
		delete[] m_args;
		m_args = t_args;
		m_args[m_argcount++] = p_term;
	};

	Symbol_type type;
	while (sp.next(type) == PS_NORMAL) {
		if (sp.token_is_cstring(","))
			continue;
		Common::String t_text = hcTokenText(sp);
		bool t_number = !t_text.empty() && t_text[0] >= '0' && t_text[0] <= '9';
		MCExpression *t_term = nullptr;
		if (hcIsMovieOptionWord(t_text) || t_number) {
			t_term = hcMakeLiteralTerm(t_text);
		} else {
			sp.backup();
			// items=false: commas separate playMovie terms, they are
			// not part of the preceding expression.
			if (sp.parseexp(False, False, &t_term) != PS_NORMAL) {
				MCperror->add(PE_PLAY_BADCLIP, sp);
				return PS_ERROR;
			}
		}
		if (t_term == nullptr) {
			MCperror->add(PE_PLAY_BADCLIP, sp);
			return PS_ERROR;
		}
		appendArg(t_term);
	}
	return PS_NORMAL;
}

void MCPlayMovie::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc playmovie: no action sink installed");
		ctxt.Throw();
		return;
	}

	Common::Array<Common::String> t_vals;
	for (uint32 i = 0; i < m_argcount; ++i) {
		Common::String t_value;
		if (!hcEvalPlayString(ctxt, m_args[i], t_value))
			return;
		t_vals.push_back(t_value);
	}

	Director::HcPlayMovieRequest t_req;
	uint32 t_idx = 0;
	if (!t_vals.empty() && !hcIsMovieOptionWord(t_vals[0]))
		t_req.movie = t_vals[t_idx++];

	for (; t_idx < t_vals.size(); ++t_idx) {
		const Common::String &t_word = t_vals[t_idx];
		if (t_word.equalsIgnoreCase("movienoclear"))
			t_req.noClear = true;
		else if (t_word.equalsIgnoreCase("movienoupdate"))
			t_req.persistAfterFinish = true;
		else if (t_word.equalsIgnoreCase("moviepreload"))
			t_req.preloadOnly = true;
		else if (t_word.equalsIgnoreCase("movieclose") || t_word.equalsIgnoreCase("moviestop"))
			t_req.stopMovie = true;
		else if (t_word.equalsIgnoreCase("movieloop"))
			t_req.loop = true;
		else if (t_word.equalsIgnoreCase("movienosound"))
			t_req.noSound = true;
		else if (t_word.equalsIgnoreCase("moviebackground"))
			t_req.background = true;
		else if (t_word.equalsIgnoreCase("movieclick"))
			t_req.clickBlocking = true;
		else if (t_word.equalsIgnoreCase("movielocation")) {
			t_req.centreAtClick = true;
			t_req.hasLocation = true;
			if (t_idx + 1 < t_vals.size())
				t_req.locX = atoi(t_vals[++t_idx].c_str());
			if (t_idx + 1 < t_vals.size())
				t_req.locY = atoi(t_vals[++t_idx].c_str());
		} else if (t_word.equalsIgnoreCase("movietempo")) {
			t_req.hasTempo = true;
			if (t_idx + 1 < t_vals.size())
				t_req.tempo = atof(t_vals[++t_idx].c_str());
		} else if (t_word.equalsIgnoreCase("movierange")) {
			t_req.hasRange = true;
			if (t_idx + 1 < t_vals.size()) {
				const Common::String &t_start = t_vals[++t_idx];
				t_req.rangeStart = t_start.empty() ? 0 : atoi(t_start.c_str());
			}
			if (t_idx + 1 < t_vals.size()) {
				const Common::String &t_end = t_vals[++t_idx];
				// HyperCard's `r` (and an empty end) means to the end.
				t_req.rangeEnd = (t_end.empty() || t_end.equalsIgnoreCase("r")) ? -1 : atoi(t_end.c_str());
			}
		}
		// Stray terms are ignored, as in the mock parser.
	}

	if (!t_req.stopMovie) {
		if (t_req.movie.empty())
			t_req.movie = s_preloadedMovie;
		if (t_req.movie.empty()) {
			debug("osmo hc playmovie: no movie named and none preloaded, ignoring");
			return;
		}
		// The Lamp exception (mock parity): a movie named exactly
		// "Lamp" never gets movienoclear, even when specified.
		if (t_req.movie == "Lamp")
			t_req.noClear = false;
		if (t_req.preloadOnly)
			s_preloadedMovie = t_req.movie;
	}

	if (!t_sink->playMovie(t_req))
		warning("osmo hc playmovie: '%s' could not play", t_req.movie.c_str());
}

////////////////////////////////////////////////////////////////////////////////
// MCXMemory (trimmed: HyperCard's xmemory XCMD as a deliberate no-op.
// It asked 1990s HyperCard to free/compact memory; there is nothing
// equivalent to do now, and scripts use no result from it, so it logs
// and returns normally. Developer-directed exception to the stub
// rule: see HANDOFF.md. The `(1)` argument is consumed, not evaluated.)

Parse_stat MCXMemory::parse(MCScriptPoint &sp) {
	initpoint(sp);
	hcConsumeRestOfLine(sp);
	return PS_NORMAL;
}

void MCXMemory::exec_ctxt(MCExecContext &) {
	debug("osmo hc: xmemory(1) ignored");
}

////////////////////////////////////////////////////////////////////////////////
// MCXCursor (trimmed: Osmo's xCursor XCMD. Both spellings occur in
// the stacks, `xCursor 18335` and `xCursor(18335)`; the argument is
// always a CURS resource id literal. The sink resolves it against
// the current stack's cursors.)

Parse_stat MCXCursor::parse(MCScriptPoint &sp) {
	initpoint(sp);
	Symbol_type type;
	while (sp.next(type) == PS_NORMAL) {
		Common::String t_text = hcTokenText(sp);
		// Strip surrounding parens (the `xCursor(18335)` spelling).
		while (!t_text.empty() && (t_text[0] == '(' || t_text[0] == ')'))
			t_text = t_text.substr(1);
		while (!t_text.empty() && t_text[t_text.size() - 1] == ')')
			t_text = t_text.substr(0, t_text.size() - 1);
		bool t_numeric = !t_text.empty();
		for (uint32 i = 0; i < t_text.size(); ++i)
			if (t_text[i] < '0' || t_text[i] > '9')
				t_numeric = false;
		if (t_numeric && m_cursorId < 0)
			m_cursorId = atoi(t_text.c_str());
	}
	if (m_cursorId < 0) {
		MCperror->add(PE_PLAY_BADCLIP, sp);
		return PS_ERROR;
	}
	return PS_NORMAL;
}

void MCXCursor::exec_ctxt(MCExecContext &ctxt) {
	Director::HcActionSink *t_sink = Director::hcGetActionSink();
	if (t_sink == nullptr) {
		debug("osmo hc cursor: no action sink installed");
		ctxt.Throw();
		return;
	}
	if (!t_sink->setCustomCursor(m_cursorId)) {
		debug("osmo hc cursor: xCursor %d not found", (int)m_cursorId);
		ctxt.Throw();
	}
}
