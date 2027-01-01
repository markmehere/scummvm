#ifndef DIRECTOR_HC_WAIT_H
#define DIRECTOR_HC_WAIT_H

namespace Director {

// Register the real `wait` pump (see hc/hcwait-sink.h). Installed
// from DirectorEngine::run() alongside the play/action sinks.
void hcInstallRealWaitSink();

// Record the physical button state for `the mouseclick` /
// `the mouse`. Called by processEvents() on every button down/up
// (before any HyperTalk dispatch, so a mouseDown handler that
// waits sees the button as down) and by the wait pump itself for
// the events it polls.
void hc_wait_set_mouse_button_down(bool down);

} // namespace Director

#endif
