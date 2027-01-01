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
