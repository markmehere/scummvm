#ifndef HCWAIT_SINK_H
#define HCWAIT_SINK_H

// The narrow boundary between the OXT `wait` statement and the
// Director side. There is no script thread: `wait` is a synchronous
// loop in the executor, and this sink is the pump it blocks on.
// wait() must advance movies/sounds and poll input for up to
// `duration` seconds (in slices), returning true only when the
// wait should abort (quit requested). The real pump also steps
// and presents the stage window so card switches/movies are
// visible during the wait. It must NOT dispatch events
// to HyperTalk handlers reentrantly: handlers run inside
// processEvents(), so a full dispatch from here would recurse into
// other handlers. `dispatch` ("with messages") is therefore
// advisory only in the PoC pump. mouseButtonDown() backs
// `the mouseclick` and `the mouse is up/down` (the single Mac
// button; both ScummVM buttons map to it).
//
// No sink registered => MCUIDCMock::wait() returns true (abort),
// so a wait in tools/tests can never busy-spin. Unit tests
// register a recording fake; the engine registers the real pump
// from hc_wait.cpp.

namespace Director {

class HcWaitSink {
public:
	virtual ~HcWaitSink() {}
	virtual bool wait(double durationSeconds, bool dispatch, bool anyevent) = 0;
	virtual bool mouseButtonDown() const = 0;
	virtual void setMouseButtonDown(bool down) = 0;
};

void hcSetWaitSink(HcWaitSink *sink);
HcWaitSink *hcGetWaitSink();

} // namespace Director

#endif
