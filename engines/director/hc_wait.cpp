/* ScummVM - Graphic Adventure Engine
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License, either version 2, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * PoC HyperTalk `wait` pump: the real HcWaitSink. `wait` runs
 * synchronously inside a handler, and handlers run inside
 * processEvents(), so the pump must not call processEvents()
 * (that would dispatch other handlers reentrantly). Instead it
 * polls the raw event queue itself, records only the button
 * state the waited-on condition reads, advances the `play`
 * queue, steps/presents the stage window (so a `go` card switch
 * or a `playmovie` segment is visible during the wait), and
 * sleeps in short slices. Events consumed here --
 * including the button-up that ends a `wait until the mouse is
 * up` -- are not dispatched to handlers afterwards; that is the
 * known PoC limitation of the reentrancy-avoiding pump.
 */

#include "common/events.h"
#include "common/system.h"

#include "director/director.h"
#include "director/window.h"
#include "director/hc/hcwait-sink.h"
#include "director/hc/hcaction-sink.h" // hcGetActionSink(): cursor reveal-on-move during blocking playMovie/waits
#include "director/hc_sound.h"
#include "director/hc_wait.h"

namespace Director {
namespace {

// Slice length while waiting: short enough that a button release
// is noticed promptly, long enough not to spin.
const uint32 kWaitSliceMs = 10;

class HcRealWaitSink : public HcWaitSink {
public:
	bool wait(double durationSeconds, bool dispatch, bool anyevent) override {
		// dispatch is advisory only: never dispatch reentrantly (see header)
		(void)anyevent; // slices are short; the caller re-evaluates anyway
		if (!g_director)
			return true;
		if (durationSeconds < 0.0)
			durationSeconds = 0.0;
		// Floor keeps the 10ms playMovie-blocking slices from
		// flooding the log; real waits are >= WAIT_INTERVAL.
		if (durationSeconds >= 0.1)
			debug("osmo hc wait: %.2fs dispatch=%d", durationSeconds, (int)dispatch);
		uint32 remainingMs = (uint32)(durationSeconds * 1000.0 + 0.5);
		while (true) {
			hc_play_pump(); // advance the sequential play queue
			// Present the current card/movie: without this a `go`
			// before the wait is invisible until the handler returns
			// (the main loop is blocked in us), and a movie segment
			// started before a `wait while the mouseclick` would
			// freeze on its first frame. Window::step() on an HC
			// card only steps the HC movie and renders -- no Lingo,
			// so it cannot reenter script dispatch.
			Window *stage = g_director->getStage();
			if (stage && g_director->_activeCard) {
				stage->step();
				g_director->draw();
			}
			if (pollInput())
				return true; // quit requested
			if (remainingMs == 0)
				return false;
			uint32 slice = remainingMs < kWaitSliceMs ? remainingMs : kWaitSliceMs;
			g_director->delayMillis(slice);
			remainingMs -= slice;
		}
	}

	bool mouseButtonDown() const override {
		return _buttonDown;
	}

	void setMouseButtonDown(bool down) override {
		_buttonDown = down;
	}

private:
	// Drain pending events, recording only button state. Returns
	// true if quitting was requested.
	bool pollInput() {
		Common::Event event;
		while (g_director->pollEvent(event)) {
			switch (event.type) {
			case Common::EVENT_LBUTTONDOWN:
			case Common::EVENT_RBUTTONDOWN:
				_buttonDown = true;
				break;
			case Common::EVENT_LBUTTONUP:
			case Common::EVENT_RBUTTONUP:
				_buttonDown = false;
				break;
			case Common::EVENT_MOUSEMOVE:
				// Moves consumed by a blocking playMovie/wait still
				// reveal a hidden cursor (hideuntilmousemoves).
				if (HcActionSink *t_sink = hcGetActionSink())
					t_sink->cursorMouseMoved();
				break;
			case Common::EVENT_QUIT:
				g_director->quitGame();
				return true;
			default:
				break;
			}
		}
		return g_director->shouldQuit();
	}

	bool _buttonDown = false;
};

HcRealWaitSink s_realWaitSink;

} // End of anonymous namespace

void hcInstallRealWaitSink() {
	hcSetWaitSink(&s_realWaitSink);
}

void hc_wait_set_mouse_button_down(bool down) {
	s_realWaitSink.setMouseButtonDown(down);
}

} // End of namespace Director
