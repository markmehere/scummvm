/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// HyperCard message dispatch: events.cpp hands mouse actions here when a
// stack/card is showing, and card advances run onIdle once. Which
// handler runs is decided here (button under the click first, then
// card, then background, as HyperCard's message path); running it is
// the real OXT executor's job (hcRunHyperTalkHandler), with go /
// visual / set-property statements bridged to the real action sink
// below. (The mock parser in hc_mock_parser.cpp drove this dispatch
// until the OXT cutover; it is no longer called from here.)

#include "common/debug.h"
#include "common/hashmap.h"
#include "common/str.h"

#include "director/director.h"
#include "director/window.h"
#include "hc_actions.h"
#include "hc_exec.h"
#include "hc_script_print.h"
#include "hc/hcnb.h"
#include "hc/hcaction-sink.h"
#include "hc/hcwait-sink.h" // blocking playMovie pump slices below

namespace Director {

namespace {

// Hit-test order (the whole click dispatch stops at the first hit):
// card buttons from the last list index backwards to the first, then
// background buttons the same way, tail first. The imported lists are
// in file order, back-to-front (later controls draw on top), so
// walking forward from the head would grab the backmost button first
// -- fatal for the common full-card backdrop button (e.g. id 9,
// 0,0,513,343 at list index 0), which would swallow every click meant
// for the buttons drawn over it. Hence tail-first via prev().
// Invisible buttons never hit (HC_B_INVISIBLE): a hidden full-card
// button would otherwise swallow the click exactly like the backdrop.
MCHcbutton *buttonAt(MCHcbutton *buttons, const Common::Point &pos) {
	if (!buttons)
		return nullptr;
	MCHcbutton *start = (MCHcbutton *)buttons->prev(); // tail = frontmost
	MCHcbutton *button = start;
	do {
		if (!(button->atts & HC_B_INVISIBLE) &&
		    pos.x >= button->rect.x && pos.x < (int)button->rect.x + button->rect.width &&
		    pos.y >= button->rect.y && pos.y < (int)button->rect.y + button->rect.height)
			return button;
		button = (MCHcbutton *)button->prev();
	} while (button && button != start);
	return nullptr;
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

MCHccard *findCardByName(MCHcstak *stack, const Common::String &name) {
	if (!stack || !stack->hccards)
		return nullptr;
	MCHccard *first = stack->hccards;
	MCHccard *card = first;
	do {
		if (card->name && Common::String(card->name).equalsIgnoreCase(name))
			return card;
		card = card->next();
	} while (card && card != first);
	return nullptr;
}

// A Finder copy ("Copy of CO.Hard Disk") is the same stack, whichever
// side carries the prefix; stack names as stored may carry a path
// while scripts name stacks bare ("CO.1").
bool stackNameMatches(const char *stackName, const Common::String &wanted) {
	if (!stackName)
		return false;
	Common::String name(stackName);
	const char *base = stackName;
	for (const char *p = stackName; *p; ++p)
		if (*p == '/' || *p == '\\' || *p == ':')
			base = p + 1;
	Common::String baseName(base);
	if (name.equalsIgnoreCase(wanted) || baseName.equalsIgnoreCase(wanted))
		return true;
	if (baseName.size() > 8 && baseName.substr(0, 8).equalsIgnoreCase("Copy of "))
		baseName = baseName.substr(8);
	Common::String want(wanted);
	if (want.size() > 8 && want.substr(0, 8).equalsIgnoreCase("Copy of "))
		want = want.substr(8);
	return baseName.equalsIgnoreCase(want);
}

MCHcstak *findStackByName(const Common::String &name) {
	if (!g_director)
		return nullptr;
	for (uint i = 0; i < g_director->_hcStacks.size(); ++i)
		if (stackNameMatches(g_director->_hcStacks[i]->name, name))
			return g_director->_hcStacks[i];
	for (uint i = 0; i < g_director->_hcStacks.size(); ++i)
		if (stackNameMatches(g_director->_hcStacks[i]->name, Common::String("Copy of ") + name))
			return g_director->_hcStacks[i];
	warning("osmo hc go: no stack matches '%s'", name.c_str());
	return nullptr;
}

// A goto target's onIdle may itself goto, and so on: cap the chain so a
// card pair bouncing between each other cannot recurse forever.
int gotoDepth = 0;
const int kMaxGotoDepth = 8;
// Handler nesting (a go runs the new card's idle inside the outer
// handler): the lockscreen safety reset fires only at the outermost
// dispatch, so a lock spanning a go/idle is not cut short.
int handlerDepth = 0;


// The nth (1-based) button in list order, or by id when byId.
MCHcbutton *buttonByRef(MCHcbutton *buttons, const Common::String &ref, bool byId) {
	if (!buttons || ref.empty())
		return nullptr;
	int wanted = atoi(ref.c_str());
	MCHcbutton *first = buttons;
	MCHcbutton *button = first;
	int index = 0;
	do {
		++index;
		if (byId ? (int)button->id == wanted : index == wanted)
			return button;
		button = button->next();
	} while (button && button != first);
	return nullptr;
}

// The first button with this name (case-insensitive), or by number
// when the ref is all digits and no button carries that name.
MCHcbutton *buttonByName(MCHcbutton *buttons, const Common::String &name) {
	if (!buttons || name.empty())
		return nullptr;
	MCHcbutton *first = buttons;
	MCHcbutton *button = first;
	do {
		if (button->name && Common::String(button->name).equalsIgnoreCase(name))
			return button;
		button = button->next();
	} while (button && button != first);
	return nullptr;
}

// The real action sink: go/visual/set cursor, lockmessages, hilite,
// resolved against the stack/card/object dispatch currently running.
class HcRealActionSink : public HcActionSink {
public:
	MCHcstak *stack = nullptr;
	MCHccard *card = nullptr;
	MCHcbutton *meButton = nullptr;
	bool meIsBackground = false;
	bool navigated = false;
	Common::Point clickPos;
	bool lockmessages = false;
	bool lockrecent = false;
	bool lockscreen = false; // boolean, per design: double lock/unlock idempotent
	// Cursor spec + visibility, owned here (showHCCard re-applies
	// via applyCursor() instead of forcing a shape). The spec
	// survives `set cursor to none`: hiding only flips visibility,
	// and the next mouse move reveals the same spec again.
	Graphics::MacCursorType cursorType = Graphics::kMacCursorHand;
	int32_t customCursorId = -1; // >= 0: custom CURS spec wins over cursorType
	bool cursorHidden = false;

	bool goToCard(HcGoMode mode, const Common::String &stackName, int32_t cardId, const Common::String &cardName) override {
		MCHcstak *targetStack = stackName.empty() ? stack : findStackByName(stackName);
		if (!targetStack)
			return false;
		MCHccard *target = nullptr;
		switch (mode) {
		case kHcGoThisCard:
			target = card;
			break;
		case kHcGoNextCard:
			target = card ? (MCHccard *)card->next() : nullptr;
			break;
		case kHcGoPrevCard:
			target = card ? (MCHccard *)card->prev() : nullptr;
			break;
		case kHcGoBack:
			// One level of history (showHCCard keeps _prevCard):
			// repeated `go back` toggles between the two cards.
			targetStack = g_director ? g_director->_prevStack : nullptr;
			target = g_director ? g_director->_prevCard : nullptr;
			break;
		case kHcGoFirstCard:
			target = targetStack ? targetStack->hccards : nullptr;
			break;
		case kHcGoLastCard:
			target = (targetStack && targetStack->hccards) ? (MCHccard *)targetStack->hccards->prev() : nullptr;
			break;
		case kHcGoCardId:
			target = findCardById(targetStack, (uint32)cardId);
			break;
		case kHcGoCardName:
			target = findCardByName(targetStack, cardName);
			break;
		}
		if (!target) {
			warning("osmo hc go: no such card (stack '%s', id %d, name '%s')",
			        targetStack->name ? targetStack->name : "(noname)", cardId, cardName.c_str());
			return false;
		}

		if (!g_director)
			return false;
		if (g_director->_hcRightClickSuppressGoto) {
			debug("osmo hc go: suppressed (right click) to card %u", target->id);
			return true;
		}
		if (gotoDepth >= kMaxGotoDepth) {
			warning("osmo hc go: goto chain too deep, onIdle skipped on card %u", target->id);
			return true;
		}
		debug("osmo hc go: card id %u", target->id);
		// Card lifecycle, inside the gotoDepth guard so an
		// openCard/closeCard handler that itself goes cannot
		// recurse without bound: closeCard to the card being left
		// (still current, before presenting), then showHCCard,
		// then openCard to the new card, then its pseudo-idle.
		// Both messages are suppressed while lockmessages is on
		// (checked at dispatch time in hc_on_close/open_card, so
		// a lock set by the closeCard handler itself applies).
		++gotoDepth;
		hc_on_close_card(stack, card);
		g_director->showHCCard(targetStack, target);
		// The sink's current card is the new one from here on, so
		// statements after the go in this handler (`hide card
		// picture`, button loc/show) resolve against it even when
		// the openCard/idle dispatch below is lockmessages-
		// suppressed (those handlers would otherwise leave the
		// sink pointing at the card just left).
		stack = targetStack;
		card = target;
		// A following `the short id of this card` in the same
		// handler (or the new card's idle below) is the new card
		hcSetCurrentCardId((int32_t)target->id);
		navigated = true;
		if (!hc_on_open_card(targetStack, target))
			hc_on_idle(targetStack, target);
		--gotoDepth;
		return true;
	}

	bool playMovie(const HcPlayMovieRequest &req) override {
		Window *stage = g_director ? g_director->getStage() : nullptr;
		if (req.stopMovie) {
			if (stage)
				stage->stopHCMovie();
			return true;
		}
		if (req.preloadOnly) {
			debug("osmo hc movie: preloading '%s' (movies are resident now, nothing to do)", req.movie.c_str());
			return true;
		}
		if (!stage)
			return false;
		// movierange (and movieloop at a range end), movienosound and
		// movietempo are applied by the movie bridge; a loop with no
		// explicit range end is not yet. Blocking below.
		if (req.loop && !(req.hasRange && req.rangeEnd > 0))
			debug("osmo hc movie: movieloop not applied yet");
		Common::Point at = req.hasLocation ? Common::Point(req.locX, req.locY) : clickPos;
		bool centre = req.hasLocation || req.centreAtClick;
		if (!stage->playHCMovie(req.movie, centre, at, req.persistAfterFinish, req.noClear,
		                        req.hasRange, req.rangeStart, req.rangeEnd, req.loop, req.noSound,
				                        req.hasTempo, req.tempo))
			return false;

		// HyperCard playMovie BLOCKS until the movie finishes --
		// unlike the sound `play`, which is non-blocking and stays
		// that way. Exceptions: `moviebackground` returns at once,
		// and `movieclick` blocks only until the next click (a
		// fresh press; a button already down at entry, e.g. from
		// mouseDown, does not count). Pump in slices via the wait
		// sink, which steps/presents the stage and polls input --
		// clicks are consumed here, not dispatched to handlers.
		if (req.background)
			return true;
		HcWaitSink *t_wait = hcGetWaitSink();
		bool t_armed = !(t_wait && t_wait->mouseButtonDown());
		while (stage->hcMovieIsPlaying()) {
			if (!t_wait) { // no pump registered: step directly, still bounded by movie end
				stage->step();
				g_director->draw();
				g_director->delayMillis(10);
				continue;
			}
			if (t_wait->mouseButtonDown()) {
				if (req.clickBlocking && t_armed) {
					stage->stopHCMovie();
					break;
				}
			} else {
				t_armed = true;
			}
			if (t_wait->wait(0.01, false, false)) { // quit requested
				stage->stopHCMovie();
				return false;
			}
		}
		return true;
	}

	void visualEffect(const Common::String &effect) override {
		// Recorded only: Director transition rendering for HC visual
		// effects is not wired up yet (the mock ignored these too).
		debug("osmo hc visual: '%s' (not rendered yet)", effect.c_str());
	}

	void applyCursor() override {
		if (!g_director || !g_director->_wm)
			return;
		if (cursorHidden) {
			g_director->_wm->replaceCursor(Graphics::kMacCursorOff);
			return;
		}
		if (customCursorId >= 0 && applyCustomNow(customCursorId))
			return;
		// A custom spec whose CURS id the current stack lacks (the
		// stack changed under the spec) falls back to the builtin.
		g_director->_wm->replaceCursor(cursorType);
	}

	void cursorMouseMoved() override {
		// hidecursoruntilmousemoves: any mouse movement reveals a
		// hidden cursor, shape unchanged.
		if (!cursorHidden)
			return;
		cursorHidden = false;
		debug("osmo hc cursor: reappearing on mouse move");
		applyCursor();
	}

	void setCursor(const Common::String &cursor) override {
		// OXT evaluates the cursor constants to integers (lextable
		// constant_table): none=0, busy=6, cross=7, ibeam=9, plus=13,
		// clock=14, help=15, hand=28, arrow=29. The reference
		// remaps 28/29 to its PI_HAND/PI_ARROW; raw PI ids 1 (arrow)
		// and 8 (hand) are accepted too. Ids >= 31 are custom CURS
		// resources. Names still arrive as written when a variable
		// holds one.
		if (!g_director || !g_director->_wm)
			return;
		Common::String t_text = cursor;
		t_text.toLowercase();
		if (t_text == "none" || t_text == "0") {
			cursorHidden = true; // spec retained, see cursorMouseMoved
			applyCursor();
			return;
		}
		Graphics::MacCursorType t_type;
		bool t_known = true;
		if (t_text == "hand")
			t_type = Graphics::kMacCursorHand;
		else if (t_text == "arrow")
			t_type = Graphics::kMacCursorArrow;
		else if (t_text == "crosshair" || t_text == "cross")
			t_type = Graphics::kMacCursorCrossHair;
		else if (t_text == "watch" || t_text == "clock" || t_text == "busy")
			t_type = Graphics::kMacCursorWatch;
		else if (t_text == "ibeam" || t_text == "beam")
			t_type = Graphics::kMacCursorBeam;
		else if (!t_text.empty() && t_text[0] >= '0' && t_text[0] <= '9') {
			int32 t_id = atoi(t_text.c_str());
			switch (t_id) {
			case 28: case 8:  t_type = Graphics::kMacCursorHand; break;
			case 29: case 1:  t_type = Graphics::kMacCursorArrow; break;
			case 9:           t_type = Graphics::kMacCursorBeam; break;
			case 7: case 13:  t_type = Graphics::kMacCursorCrossHair; break;
			case 14: case 6:  t_type = Graphics::kMacCursorWatch; break;
			case 15:          t_type = Graphics::kMacCursorArrow; break; // help: no '?' builtin
			default:
				if (t_id >= 31)
					setCustomCursor(t_id);
				else
					debug("osmo hc cursor: unknown cursor id %d, ignored", (int)t_id);
				return;
			}
		} else {
			t_known = false;
			t_type = Graphics::kMacCursorArrow;
		}
		if (!t_known) {
			debug("osmo hc cursor: unknown cursor '%s', ignored", cursor.c_str());
			return;
		}
		cursorType = t_type;
		customCursorId = -1;
		cursorHidden = false;
		applyCursor();
	}

	bool setCustomCursor(int32_t cursorId) override {
		if (!applyCustomNow(cursorId))
			return false;
		customCursorId = cursorId;
		cursorHidden = false;
		return true;
	}

private:
	// Decode and apply one CURS bitmap now (no state change).
	bool applyCustomNow(int32_t cursorId) {
		// CURS resources are 16x16 1-bit shape+mask (hcnb cursor()):
		// rows padded to a multiple of 4 bytes, bits MSB first.
		// Encode to the MacWindowManager's indexed form against its
		// 2-entry cursor palette (0 black, 1 white, 3 transparent):
		// mask=0 is transparent (classic XOR pixels, mask=0/shape=1,
		// collapse to transparent -- acceptable at 16x16).
		if (!g_director || !g_director->_wm || !stack || !stack->cursors)
			return false;
		MCHcbmap *t_first = stack->cursors;
		MCHcbmap *t_cur = t_first;
		MCHcbmap *t_found = nullptr;
		do {
			if ((int32_t)t_cur->id == cursorId) {
				t_found = t_cur;
				break;
			}
			t_cur = t_cur->next();
		} while (t_cur && t_cur != t_first);
		if (!t_found || !t_found->data || !t_found->mask) {
			warning("osmo hc cursor: no cursor id %d in stack '%s'", (int)cursorId,
			        stack->name ? stack->name : "(none)");
			return false;
		}
		const int t_w = t_found->rect.width;
		const int t_h = t_found->rect.height;
		const uint32 t_stride = ((t_w + 31) & ~31) / 8;
		byte *t_bytes = new byte[t_w * t_h];
		for (int y = 0; y < t_h; ++y) {
			for (int x = 0; x < t_w; ++x) {
				byte t_bit = 0x80 >> (x & 7);
				bool t_shape = (t_found->data[y * t_stride + (x >> 3)] & t_bit) != 0;
				bool t_mask = (t_found->mask[y * t_stride + (x >> 3)] & t_bit) != 0;
				t_bytes[y * t_w + x] = !t_mask ? 3 : (t_shape ? 0 : 1);
			}
		}
		g_director->_wm->replaceCustomCursor(t_bytes, t_w, t_h, t_found->xhot, t_found->yhot, 3);
		delete[] t_bytes;
		debug("osmo hc cursor: custom %d (%dx%d, hotspot %u,%u)", (int)cursorId, t_w, t_h,
		      (unsigned)t_found->xhot, (unsigned)t_found->yhot);
		return true;
	}

public:
	void setLockMessages(bool lock) override {
		lockmessages = lock;
		debug("osmo hc set: lockmessages to %s", lock ? "true" : "false");
	}

	bool lockMessages() const override {
		return lockmessages;
	}

	void setLockRecent(bool lock) override {
		lockrecent = lock;
		debug("osmo hc set: lockrecent to %s", lock ? "true" : "false");
	}

	bool lockRecent() const override {
		return lockrecent;
	}

	void lockScreen() override {
		if (lockscreen) {
			debug("osmo hc lock: lock screen while already locked, ignored");
			return;
		}
		// Catch-up (reference: MCRedrawCatchUpScreen): present the
		// current card once so the frozen image is up to date.
		Window *stage = g_director ? g_director->getStage() : nullptr;
		if (stage && (stage->getHCCard() || stage->getHCStack())) {
			stage->render(true);
			g_director->draw();
		}
		lockscreen = true;
		syncLockGate();
		debug("osmo hc lock: screen locked");
	}

	void unlockScreen() override {
		// Unlocking presents whatever accumulated under the lock,
		// but a persisted movie frame is a full-window copy from
		// before those changes (e.g. a card picture hidden under
		// lock) and would cover them -- drop it. Done even when
		// not locked, for a bare `unlock screen` after a
		// persisting movie; syncLockGate covers the reset path.
		if (Window *stage = g_director ? g_director->getStage() : nullptr)
			stage->clearHCPersistSurface();
		if (!lockscreen) {
			debug("osmo hc lock: unlock screen while unlocked, ignored");
			return;
		}
		lockscreen = false;
		syncLockGate();
		debug("osmo hc lock: screen unlocked");
	}

	bool screenLocked() const override {
		return lockscreen;
	}

	void resetLocks() override {
		// All three locks clear together at handler end (see
		// hcaction-sink.h); syncLockGate only fires if the screen
		// lock was actually on.
		if (!lockscreen && !lockmessages && !lockrecent)
			return;
		warning("osmo hc lock: locks still on at end of handler (screen=%d messages=%d recent=%d), forcing unlock",
		        (int)lockscreen, (int)lockmessages, (int)lockrecent);
		lockmessages = false;
		lockrecent = false;
		if (lockscreen) {
			lockscreen = false;
			syncLockGate();
		}
	}

private:
	void syncLockGate() {
		Window *stage = g_director ? g_director->getStage() : nullptr;
		if (stage)
			stage->setHCScreenLocked(lockscreen);
		// Dropping the gate re-arms the _prev freeze in showHCCard:
		// the next lock freezes at that lock's pre-go card. It also
		// presents the accumulated card, so any persisted movie
		// frame (a stale full-window copy) goes -- covers the
		// handler-end resetLocks force-unlock, which does not
		// come through unlockScreen().
		if (!lockscreen) {
			if (stage)
				stage->clearHCPersistSurface();
			if (g_director)
				g_director->_hcLockPrevFrozen = false;
		}
	}

public:

	bool setHilite(HcHiliteTargetKind kind, const Common::String &ref, bool value) override {
		MCHcbutton *button = nullptr;
		MCHcbkgd *bkgd = (stack && card) ? stack->getbkgd(card->bkgdid) : nullptr;
		switch (kind) {
		case kHcHiliteMe:
			button = meButton;
			break;
		case kHcHiliteBgButtonNumber:
			button = bkgd ? buttonByRef(bkgd->hcbuttons, ref, false) : nullptr;
			break;
		case kHcHiliteBgButtonId:
			button = bkgd ? buttonByRef(bkgd->hcbuttons, ref, true) : nullptr;
			break;
		case kHcHiliteCardButtonNumber:
			button = card ? buttonByRef(card->hcbuttons, ref, false) : nullptr;
			break;
		case kHcHiliteCardButtonId:
			button = card ? buttonByRef(card->hcbuttons, ref, true) : nullptr;
			break;
		}
		if (!button) {
			debug("osmo hc set: hilite target kind %d ref '%s' unresolved", (int)kind, ref.c_str());
			return false;
		}
		Common::String key = Common::String::format("%s|%u|%u",
			stack && stack->name ? stack->name : "", card ? card->id : 0, button->id);
		_hilite[key] = value;
		debug("osmo hc set: hilite of button id %u to %s", button->id, value ? "true" : "false");
		return true;
	}

	// `loc of ...`: the rect centre in, the rect moved (size kept)
	// out, on the loaded stack's own button object. For an
	// ephemeral (protected) stack the move does not stick:
	// revertEphemeralStack() restores origrect at card close.
	bool getButtonLoc(HcLocTargetKind kind, const Common::String &ref, int32_t &x, int32_t &y) override {
		if (kind == kHcLocTargetCardWindow) {
			x = cardWindowLoc.x;
			y = cardWindowLoc.y;
			return true;
		}
		MCHcbutton *button = buttonForLoc(kind, ref);
		if (!button)
			return false;
		x = (int)button->rect.x + button->rect.width / 2;
		y = (int)button->rect.y + button->rect.height / 2;
		return true;
	}

	bool setButtonLoc(HcLocTargetKind kind, const Common::String &ref, int32_t x, int32_t y) override {
		if (kind == kHcLocTargetCardWindow) {
			// State only: scripts save/restore the window loc around
			// stack switches; the PoC stage window itself never moves.
			cardWindowLoc = Common::Point(x, y);
			return true;
		}
		MCHcbutton *button = buttonForLoc(kind, ref);
		if (!button)
			return false;
		button->rect.x = (int16)(x - (int)button->rect.width / 2);
		button->rect.y = (int16)(y - (int)button->rect.height / 2);
		return true;
	}

	// Visibility is the HC_B_INVISIBLE bit in the button's atts
	// (reference hc.cpp build: atts & HC_B_INVISIBLE clears
	// F_VISIBLE). Toggling it here is enough for the rest of the
	// engine: buttonAt's hit test and the debug frame drawing
	// both already skip HC_B_INVISIBLE buttons, so a hidden
	// button stops receiving events with no dispatch changes.
	bool getButtonVisible(HcLocTargetKind kind, const Common::String &ref, bool &visible) override {
		MCHcbutton *button = buttonForLoc(kind, ref);
		if (!button)
			return false;
		visible = !(button->atts & HC_B_INVISIBLE);
		return true;
	}

	bool setButtonVisible(HcLocTargetKind kind, const Common::String &ref, bool visible) override {
		MCHcbutton *button = buttonForLoc(kind, ref);
		if (!button)
			return false;
		if (visible)
			button->atts &= ~HC_B_INVISIBLE;
		else
			button->atts |= HC_B_INVISIBLE;
		return true;
	}

	bool setCardPictureVisible(bool visible) override {
		if (!card)
			return false;
		card->bmapvisible = visible;
		return true;
	}

	bool getButtonCount(bool background, uint32_t &count) override {
		MCHcbkgd *bkgd = (stack && card) ? stack->getbkgd(card->bkgdid) : nullptr;
		MCHcbutton *buttons = background ? (bkgd ? bkgd->hcbuttons : nullptr)
		                                 : (card ? card->hcbuttons : nullptr);
		count = 0;
		if (!buttons)
			return (stack && card) || background;
		MCHcbutton *first = buttons;
		MCHcbutton *button = first;
		do {
			++count;
			button = button->next();
		} while (button && button != first);
		return true;
	}

	Common::Point cardWindowLoc;

private:
	MCHcbutton *buttonForLoc(HcLocTargetKind kind, const Common::String &ref) {
		MCHcbkgd *bkgd = (stack && card) ? stack->getbkgd(card->bkgdid) : nullptr;
		switch (kind) {
		case kHcLocTargetMe:
			return meButton;
		case kHcLocTargetCardButtonNumber:
			return card ? buttonByRef(card->hcbuttons, ref, false) : nullptr;
		case kHcLocTargetCardButtonId:
			return card ? buttonByRef(card->hcbuttons, ref, true) : nullptr;
		case kHcLocTargetCardButtonName:
			return card ? buttonByName(card->hcbuttons, ref) : nullptr;
		case kHcLocTargetBgButtonNumber:
			return bkgd ? buttonByRef(bkgd->hcbuttons, ref, false) : nullptr;
		case kHcLocTargetBgButtonId:
			return bkgd ? buttonByRef(bkgd->hcbuttons, ref, true) : nullptr;
		case kHcLocTargetBgButtonName:
			return bkgd ? buttonByName(bkgd->hcbuttons, ref) : nullptr;
		case kHcLocTargetCardWindow:
			return nullptr;
		}
		return nullptr;
	}

public:
	Common::HashMap<Common::String, bool> _hilite;
};

HcRealActionSink s_actionSink;


// Does this script text contain an `on <handler>` line?
bool scriptHasHandler(const char *script, const char *handler) {
	const char *p = script;
	while (*p) {
		while (*p == ' ' || *p == '\t' || *p == '\r')
			++p;
		const char *lineEnd = p;
		while (*lineEnd && *lineEnd != '\n')
			++lineEnd;
		if ((lineEnd - p > 2) && (p[0] == 'o' || p[0] == 'O') && (p[1] == 'n' || p[1] == 'N') && isspace((unsigned char)p[2])) {
			const char *w = p + 2;
			while (w < lineEnd && isspace((unsigned char)*w))
				++w;
			const char *wend = w;
			while (wend < lineEnd && !isspace((unsigned char)*wend))
				++wend;
			if (Common::String(w, wend - w).equalsIgnoreCase(handler))
				return true;
		}
		p = lineEnd;
		if (*p == '\n')
			++p;
	}
	return false;
}

// Run one object's handler through the OXT executor. Returns true
// when the handler navigated (a goto fired), which stops the
// dispatch: no outer handler runs against the new card.
bool runOxtHandler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler,
                   const char *label, MCHcbutton *meButton, bool meIsBackground, const Common::Point &clickPos) {
	if (!script || !*script)
		return false;
	s_actionSink.stack = stack;
	s_actionSink.card = card;
	s_actionSink.meButton = meButton;
	s_actionSink.meIsBackground = meIsBackground;
	s_actionSink.clickPos = clickPos;
	s_actionSink.navigated = false;
	const bool outermostHandler = handlerDepth == 0;
	++handlerDepth;
	// `the short id of this card` reads the dispatched card
	hcSetCurrentCardId(card ? (int32_t)card->id : 0);
	if (Common::String(handler).equalsIgnoreCase("mouseDown") ||
	    Common::String(handler).equalsIgnoreCase("mouseUp"))
		hcSetClickLoc(clickPos.x, clickPos.y);

	// Like the mock parser did: show the script being executed,
	// re-indented so nested blocks are readable. Except
	// mouseWithin/mouseLeave: they fire on (nearly) every mouse
	// move, so dumping their scripts floods the log and buries
	// real errors. A failure there still gets the marked-script
	// dump from hcLogLastError; successes stay quiet.
	const bool t_scriptHasHandler = scriptHasHandler(script, handler);
	const bool t_moveNoise = Common::String(handler).equalsIgnoreCase("mouseWithin") ||
	                         Common::String(handler).equalsIgnoreCase("mouseLeave");
	if (t_scriptHasHandler && !t_moveNoise)
		hc_debug_print_script(label, script);

	bool found = false;
	bool ok = hcRunHyperTalkHandler(script, handler, found);
	--handlerDepth;
	if (outermostHandler)
		s_actionSink.resetLocks();
	if (!found) {
		// The message passing on is silent by design -- unless the
		// script textually has this handler, in which case the
		// executor failing to find it means its parse failed.
		// Say so instead of vanishing (the carrotLoc scare).
		if (t_scriptHasHandler)
			warning("osmo hc: %s on %s (card %u): handler text present but not found -- script parse failed?", label, handler, card ? card->id : 0);
		return false;
	}
	debug("osmo hc: %s on %s (card %u)%s", label, handler, card ? card->id : 0, ok ? "" : " (error)");
	return s_actionSink.navigated;
}

bool runOxtHandler(MCHcstak *stack, MCHccard *card, const char *script, const char *handler, const char *label) {
	return runOxtHandler(stack, card, script, handler, label, nullptr, false, Common::Point(0, 0));
}

} // End of anonymous namespace

void hcInstallRealActionSink() {
	hcSetActionSink(&s_actionSink);
}

void hc_on_mouse_down(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos) {
	if (!stack || !card)
		return;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	MCHcbutton *button = buttonAt(card->hcbuttons, cardPos);
	bool fromBackground = false;
	if (!button && bkgd) {
		button = buttonAt(bkgd->hcbuttons, cardPos);
		fromBackground = button != nullptr;
	}
	if (button) {
		const char *btnName = button->name ? button->name : "(noname)";
		debug("osmo hc: mouseDown on button '%s' (id %u) at %d,%d", btnName, button->id, cardPos.x, cardPos.y);
		runOxtHandler(stack, card, button->script, "mouseDown", "button", button, fromBackground, cardPos);
		return;
	}
	debug("osmo hc: mouseDown on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	if (runOxtHandler(stack, card, card->script, "mouseDown", "card"))
		return; // a goto fired: the background handler must not run against the new card
	if (bkgd)
		runOxtHandler(stack, card, bkgd->script, "mouseDown", "background");
}

void hc_on_mouse_up(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos) {
	if (!stack || !card)
		return;
	if (s_actionSink.lockmessages) {
		debug("osmo hc: mouseUp suppressed (lockmessages)");
		return;
	}
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	MCHcbutton *button = buttonAt(card->hcbuttons, cardPos);
	bool fromBackground = false;
	if (!button && bkgd) {
		button = buttonAt(bkgd->hcbuttons, cardPos);
		fromBackground = button != nullptr;
	}
	if (button) {
		const char *btnName = button->name ? button->name : "(noname)";
		debug("osmo hc: mouseUp on button '%s' (id %u) at %d,%d", btnName, button->id, cardPos.x, cardPos.y);
		runOxtHandler(stack, card, button->script, "mouseUp", "button", button, fromBackground, cardPos);
		return;
	}
	debug("osmo hc: mouseUp on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	if (runOxtHandler(stack, card, card->script, "mouseUp", "card"))
		return; // a goto fired: the background handler must not run against the new card
	if (bkgd)
		runOxtHandler(stack, card, bkgd->script, "mouseUp", "background");
}

// The object the mouse was last over, for mouseEnter/Leave edge
// detection. A button (card or background) or the card itself;
// tracked by identity, and silently dropped when the card changes
// (a `go` sends no mouseLeave to the card being left).
struct HoverTarget {
	MCHccard *card;
	MCHcbutton *button;
	bool fromBackground;
};
HoverTarget s_hover = {nullptr, nullptr, false};

bool hoverSame(const HoverTarget &a, const HoverTarget &b) {
	return a.card == b.card && a.button == b.button && a.fromBackground == b.fromBackground;
}

// One move message to a hover target, following the message path:
// a button only, else the card then its background (as idle does).
// Returns true when a handler navigated (a goto fired).
bool dispatchMoveHandler(MCHcstak *stack, MCHccard *card, const HoverTarget &target, const char *handler, const Common::Point &pos) {
	if (target.button)
		return runOxtHandler(stack, card, target.button->script, handler, "button", target.button, target.fromBackground, pos);
	if (runOxtHandler(stack, card, card->script, handler, "card", nullptr, false, pos))
		return true;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	if (bkgd)
		return runOxtHandler(stack, card, bkgd->script, handler, "background", nullptr, false, pos);
	return false;
}

void hc_on_mouse_move(MCHcstak *stack, MCHccard *card, const Common::Point &cardPos) {
	// Any mouse movement reveals a cursor hidden with
	// `set cursor to none` (hidecursoruntilmousemoves).
	s_actionSink.cursorMouseMoved();
	if (!stack || !card) {
		s_hover.card = nullptr;
		s_hover.button = nullptr;
		return;
	}
	HoverTarget t_target;
	t_target.card = card;
	t_target.button = buttonAt(card->hcbuttons, cardPos);
	t_target.fromBackground = false;
	if (!t_target.button) {
		MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
		if (bkgd) {
			t_target.button = buttonAt(bkgd->hcbuttons, cardPos);
			t_target.fromBackground = t_target.button != nullptr;
		}
	}
	if (!hoverSame(t_target, s_hover)) {
		if (s_hover.card == card) {
			// Leaving the old target on this same card.
			if (dispatchMoveHandler(stack, card, s_hover, "mouseLeave", cardPos)) {
				s_hover.card = nullptr;
				s_hover.button = nullptr;
				return; // navigated: no enter/within on the card just left
			}
		}
		// s_hover.card != card: the card changed under us (a go);
		// no mouseLeave is sent, per above.
		s_hover = t_target;
		if (dispatchMoveHandler(stack, card, t_target, "mouseEnter", cardPos)) {
			s_hover.card = nullptr;
			s_hover.button = nullptr;
			return;
		}
	}
	// mouseWithin fires on every move while over the target (HC
	// sends it continuously; move-driven is the PoC approximation).
	dispatchMoveHandler(stack, card, t_target, "mouseWithin", cardPos);
}

// PoC ephemeral stacks: every button in the stack (all cards
// and backgrounds) goes back to its imported rect/atts, and
// every card's picture becomes visible again. Runs on every
// navigation away from a card of the stack, after the
// closeCard handler, whether or not messages were locked:
// protected stacks never keep a script's button or card-
// picture changes, not even for a brief redirection elsewhere
// and back.
static void revertEphemeralStack(MCHcstak *stack) {
	if (!stack || !stack->ephemeral)
		return;
	auto revertButtons = [](MCHcbutton *buttons) {
		if (!buttons)
			return;
		MCHcbutton *first = buttons;
		MCHcbutton *button = first;
		do {
			button->revert();
			button = button->next();
		} while (button && button != first);
	};
	if (stack->hccards) {
		MCHccard *first = stack->hccards;
		MCHccard *card = first;
		do {
			card->revert();
			revertButtons(card->hcbuttons);
			card = card->next();
		} while (card && card != first);
	}
	if (stack->hcbkgds) {
		MCHcbkgd *first = stack->hcbkgds;
		MCHcbkgd *bkgd = first;
		do {
			revertButtons(bkgd->hcbuttons);
			bkgd = bkgd->next();
		} while (bkgd && bkgd != first);
	}
}

bool hc_on_close_card(MCHcstak *stack, MCHccard *card) {
	if (!stack)
		return false;
	bool t_navigated = false;
	if (card && !s_actionSink.lockmessages) {
		// Card first, then background (the message path, as idle):
		// most open/close handlers live on the card script, but
		// background scripts carry them too. A goto in the card
		// handler stops the background one (it belongs to the
		// card being left).
		if (runOxtHandler(stack, card, card->script, "closeCard", "card"))
			t_navigated = true;
		else {
			MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
			if (bkgd && runOxtHandler(stack, card, bkgd->script, "closeCard", "background"))
				t_navigated = true;
		}
	}
	revertEphemeralStack(stack);
	return t_navigated;
}

bool hc_on_open_card(MCHcstak *stack, MCHccard *card) {
	if (!stack || !card || s_actionSink.lockmessages)
		return false;
	if (runOxtHandler(stack, card, card->script, "openCard", "card"))
		return true;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	if (bkgd)
		return runOxtHandler(stack, card, bkgd->script, "openCard", "background");
	return false;
}

void hc_on_idle(MCHcstak *stack, MCHccard *card) {
	if (!stack || !card)
		return;
	if (s_actionSink.lockmessages)
		return;
	// Card first, then background: both may carry an on idle handler
	// (in real HyperCard the message passes card -> background -> stack
	// until handled). Called once after every card advance, so a
	// card's idle music/sound starts when it shows. (Real HyperCard
	// re-sends idle whenever nothing else is pending; per-frame idle
	// is future work -- see the cutover notes.)
	// A goto in the card handler halts: the background handler below
	// belongs to the card we just left.
	if (runOxtHandler(stack, card, card->script, "idle", "card"))
		return;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	if (bkgd)
		runOxtHandler(stack, card, bkgd->script, "idle", "background");
}

} // End of namespace Director
