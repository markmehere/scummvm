#ifndef HCACTION_SINK_H
#define HCACTION_SINK_H

#include "common/str.h"

// The narrow boundary between OXT navigation/visual/property
// statements (go, visual, set cursor/hilite/lockmessages) and the
// Director side, mirroring hcplay-sink.h for `play`. Unit tests
// register a recording fake; the engine registers the real sink in
// hc_actions.cpp, which knows the current stack/card/button.

namespace Director {

enum HcGoMode {
	kHcGoCardId,
	kHcGoCardName,
	kHcGoThisCard,
	kHcGoNextCard,
	kHcGoPrevCard,
	kHcGoBack,
	kHcGoFirstCard,
	kHcGoLastCard,
};

// What a button target (`loc of ...`, `visible of ...`,
// show/hide) refers to, resolved by the sink against the running
// card/background. The loc of a button is the centre of its rect;
// setting it moves the rect, size unchanged.
enum HcLocTargetKind {
	kHcLocTargetMe,
	kHcLocTargetCardWindow,
	kHcLocTargetCardButtonNumber,
	kHcLocTargetCardButtonId,
	kHcLocTargetCardButtonName,
	kHcLocTargetBgButtonNumber,
	kHcLocTargetBgButtonId,
	kHcLocTargetBgButtonName,
};

enum HcHiliteTargetKind {
	kHcHiliteMe,
	kHcHiliteBgButtonNumber,
	kHcHiliteBgButtonId,
	kHcHiliteCardButtonNumber,
	kHcHiliteCardButtonId,
};

// One HyperCard playMovie command, options already interpreted by
// the statement layer (preload resolution and the Lamp exception
// included). rangeEnd -1 means "to the end" (HyperCard's `r`).
struct HcPlayMovieRequest {
	Common::String movie;
	bool centreAtClick;
	bool hasLocation;
	int32_t locX;
	int32_t locY;
	bool preloadOnly;
	bool stopMovie;
	bool persistAfterFinish;
	bool noClear;
	bool noSound;
	bool loop;
	bool background;
	bool clickBlocking;
	bool hasTempo;
	double tempo;
	bool hasRange;
	int32_t rangeStart;
	int32_t rangeEnd;

	HcPlayMovieRequest() : centreAtClick(false), hasLocation(false), locX(0), locY(0),
	                       preloadOnly(false), stopMovie(false), persistAfterFinish(false),
	                       noClear(false), noSound(false), loop(false), background(false),
	                       clickBlocking(false), hasTempo(false), tempo(0),
	                       hasRange(false), rangeStart(0), rangeEnd(-1) {}
};

class HcActionSink {
public:
	virtual ~HcActionSink() {}
	// stackName empty = current stack. False = destination not found.
	virtual bool goToCard(HcGoMode mode, const Common::String &stackName, int32_t cardId, const Common::String &cardName) = 0;
	// HyperCard playMovie blocks until the movie finishes
	// (movieclick: until the next click; moviebackground: at
	// once). The real sink pumps; test fakes just record.
	virtual bool playMovie(const HcPlayMovieRequest &request) = 0;
	virtual void visualEffect(const Common::String &effect) = 0;
	virtual void setCursor(const Common::String &cursor) = 0;
	// Osmo's xCursor XCMD: a custom CURS resource by id, resolved
	// against the current stack's cursors. False = no such cursor.
	virtual bool setCustomCursor(int32_t cursorId) = 0;
	// Re-apply the current cursor spec (and visibility) to the
	// window manager. showHCCard calls this instead of forcing a
	// shape: the cursor is global and persists across `go`.
	virtual void applyCursor() = 0;
	// The hide-until-mouse-moves quirk (reference:
	// hidecursoruntilmousemoves): a hidden cursor reappears, with
	// its current shape, on the next mouse movement.
	virtual void cursorMouseMoved() = 0;
	virtual void setLockMessages(bool lock) = 0;
	virtual bool lockMessages() const = 0;
	// lockrecent: a plain boolean like lockmessages. In this PoC it
	// is state only: there is no Recent-cards list to keep out of,
	// and (per HyperCard's reference) it must not affect the trail
	// `go back` walks, so nothing consults it.
	virtual void setLockRecent(bool lock) = 0;
	virtual bool lockRecent() const = 0;
	// lockscreen: a plain boolean (the OXT reference counts nestings;
	// Osmo scripts lock once, and double lock/unlock are idempotent
	// here). While locked, presenting is held off in Window::render;
	// changes accumulate against the active card and appear at unlock.
	virtual void lockScreen() = 0;
	virtual void unlockScreen() = 0;
	virtual bool screenLocked() const = 0;
	// Handler-end safety net: clear all three locks (screen,
	// messages, recent) together, as the reference's idle-time
	// resetprops does. Fires only at the outermost handler exit,
	// so a lock spanning a nested go/idle is not cut short, but a
	// script that exits while locked cannot leak state (a frozen
	// screen, suppressed messages) into the next handler.
	virtual void resetLocks() = 0;
	// ref is the evaluated button number/id/name from the script.
	virtual bool setHilite(HcHiliteTargetKind kind, const Common::String &ref, bool value) = 0;
	// `loc of ...` / `set loc of ...`: false = target not resolved.
	virtual bool getButtonLoc(HcLocTargetKind kind, const Common::String &ref, int32_t &x, int32_t &y) = 0;
	virtual bool setButtonLoc(HcLocTargetKind kind, const Common::String &ref, int32_t x, int32_t y) = 0;
	// Visibility (the HC_B_INVISIBLE bit in the button's atts):
	// `visible of ...`, `set the visible of ...`, show and hide.
	// False = target not resolved.
	virtual bool getButtonVisible(HcLocTargetKind kind, const Common::String &ref, bool &visible) = 0;
	virtual bool setButtonVisible(HcLocTargetKind kind, const Common::String &ref, bool visible) = 0;
	// `the number of [bg] buttons`. False = no card showing.
	virtual bool getButtonCount(bool background, uint32_t &count) = 0;
	// `show/hide card picture`: the current card's own bitmap
	// visibility (not its buttons). False = no card showing.
	virtual bool setCardPictureVisible(bool visible) = 0;
};

void hcSetActionSink(HcActionSink *sink);
HcActionSink *hcGetActionSink();

} // namespace Director

#endif
