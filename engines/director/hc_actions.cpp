/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// HyperCard message dispatch: events.cpp hands mouse actions here when a
// stack/card is showing, and card advances run onIdle once. Which
// handler runs is decided here (button under the click first, then
// card, then background, as HyperCard's message path); running it --
// finding it in the script and mock-executing the body -- is
// hc_mock_parser.cpp's job.

#include "common/debug.h"
#include "hc_actions.h"
#include "hc_mock_parser.h"
#include "hc/hcnb.h"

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
		hc_mock_run_handler(stack, card, button->script, "mousedown", "button", cardPos);
		return;
	}
	debug("osmo hc: mouseDown on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	if (hc_mock_run_handler(stack, card, card->script, "mousedown", "card", cardPos))
		return; // a goto fired: the background handler must not run against the new card
	if (bkgd)
		hc_mock_run_handler(stack, card, bkgd->script, "mousedown", "background", cardPos);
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
		hc_mock_run_handler(stack, card, button->script, "mouseup", "button", cardPos);
		return;
	}
	debug("osmo hc: mouseUp on card %u at %d,%d", card->id, cardPos.x, cardPos.y);
	if (hc_mock_run_handler(stack, card, card->script, "mouseup", "card", cardPos))
		return; // a goto fired: the background handler must not run against the new card
	if (bkgd)
		hc_mock_run_handler(stack, card, bkgd->script, "mouseup", "background", cardPos);
}

void hc_on_idle(MCHcstak *stack, MCHccard *card) {
	if (!stack || !card)
		return;
	// Card first, then background: both may carry an on idle handler
	// (in real HyperCard the message passes card -> background -> stack
	// until handled; the mock simply runs both). Called once after every
	// card advance, so a card's idle music/sound starts when it shows.
	// A goto in the card handler halts: the background handler below
	// belongs to the card we just left.
	if (hc_mock_run_handler(stack, card, card->script, "idle", "card"))
		return;
	MCHcbkgd *bkgd = stack->getbkgd(card->bkgdid);
	if (bkgd)
		hc_mock_run_handler(stack, card, bkgd->script, "idle", "background");
}

} // End of namespace Director
