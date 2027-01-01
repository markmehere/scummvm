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

enum HcHiliteTargetKind {
	kHcHiliteMe,
	kHcHiliteBgButtonNumber,
	kHcHiliteBgButtonId,
	kHcHiliteCardButtonNumber,
	kHcHiliteCardButtonId,
};

class HcActionSink {
public:
	virtual ~HcActionSink() {}
	// stackName empty = current stack. False = destination not found.
	virtual bool goToCard(HcGoMode mode, const Common::String &stackName, int32_t cardId, const Common::String &cardName) = 0;
	virtual void visualEffect(const Common::String &effect) = 0;
	virtual void setCursor(const Common::String &cursor) = 0;
	virtual void setLockMessages(bool lock) = 0;
	virtual bool lockMessages() const = 0;
	// ref is the evaluated button number/id from the script.
	virtual bool setHilite(HcHiliteTargetKind kind, const Common::String &ref, bool value) = 0;
};

void hcSetActionSink(HcActionSink *sink);
HcActionSink *hcGetActionSink();

} // namespace Director

#endif
