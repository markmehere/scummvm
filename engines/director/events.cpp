/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "common/events.h"
#include "common/keyboard.h"
#include "common/system.h"
#include "common/translation.h"

#include "audio/mixer.h"

#include "gui/message.h"

#include "graphics/macgui/macwindowmanager.h"

#include "director/director.h"
#include "director/movie.h"
#include "director/score.h"
#include "director/sound.h"
#include "director/channel.h"
#include "director/sprite.h"
#include "director/window.h"
#include "director/castmember/castmember.h"
#include "director/debugger/debugtools.h"
#include "hc/hcnb.h" // MCHccard completeness for _hcInterestingCards entries in browseAdvance()
#include "hc_actions.h" // hc_on_mouse_down/up(), hc_on_idle() pass-off
#include "hc/hcaction-sink.h" // hcGetActionSink(): cursor re-apply on card show
#include "hc_wait.h" // hc_wait_set_mouse_button_down() for `the mouseclick`/`the mouse`

namespace Director {

int DirectorEngine::getMacTicks() { return (int)(g_system->getMillis() * 60 / 1000.) - _tickBaseline; }

bool DirectorEngine::pollEvent(Common::Event &event) {
	// used by UnitTest XObject
	if (!_injectedEvents.empty()) {
		event = _injectedEvents.remove_at(0);
		return true;
	}
	return g_system->getEventManager()->pollEvent(event);
}

bool DirectorEngine::processEvents(bool captureClick, bool skipWindowManager) {
	debugC(9, kDebugEvents, "\n@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@");
	debugC(9, kDebugEvents, "@@@@   Processing events");
	debugC(9, kDebugEvents, "@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@\n");

	Common::Event event;
	while (pollEvent(event)) {
		if (event.type == Common::EVENT_RBUTTONDOWN) {
			_rightButtonDown = true; // before the DT-ignore continue below, so ImGui mouse capture cannot swallow a card advance
			_hcRightClickSuppressGoto = true; // cleared after the HC dispatch below
		} else if (event.type == Common::EVENT_RBUTTONUP) {
			_hcRightClickSuppressGoto = true; // cleared after the HC dispatch below
		}

		// HyperTalk `the mouseclick` / `the mouse`: record the physical
		// button state before any dispatch below, so a mouseDown
		// handler that waits sees the button as down. Both ScummVM
		// buttons map to the single Mac button.
		if (event.type == Common::EVENT_LBUTTONDOWN)
			hc_wait_set_mouse_button_down(true);
		else if (event.type == Common::EVENT_LBUTTONUP)
			hc_wait_set_mouse_button_down(false);

		// HyperCard pass-off: while a stack/card is showing, mouse actions
		// go to hc_actions (mock onMouseDown/onMouseUp, incl. button hits)
		// instead of/in addition to Director handling. Mac had one button,
		// so both ScummVM buttons map to the same HC messages; the right
		// button additionally advances the browse sequence after this loop.
		if (_activeCard &&
		    (event.type == Common::EVENT_LBUTTONDOWN ||
		     event.type == Common::EVENT_LBUTTONUP ||
		     event.type == Common::EVENT_MOUSEMOVE)) {
			Common::Rect inner = _stage->getMacWindow()->getInnerDimensions();
			Common::Point cardPos(event.mouse.x - inner.left, event.mouse.y - inner.top);
			if (event.type == Common::EVENT_MOUSEMOVE)
				hc_on_mouse_move(_activeStack, _activeCard, cardPos);
			else if (event.type == Common::EVENT_LBUTTONDOWN)
				hc_on_mouse_down(_activeStack, _activeCard, cardPos);
			else
				hc_on_mouse_up(_activeStack, _activeCard, cardPos);
		}
		_hcRightClickSuppressGoto = false; // dispatch is synchronous: the suppression covered exactly this event

		if (Director::DT::isMouseInputIgnored()) {
			if (Common::isMouseEvent(event)) {
				if (event.type == Common::EVENT_LBUTTONDOWN) {
					Window *window = g_director->getCurrentWindow();
					Score *score = window->getCurrentMovie()->getScore();
					uint16 spriteId = 0;

					if (g_director->getVersion() < 400)
						spriteId = score->getActiveSpriteIDFromPos(event.mouse);
					else
						spriteId = score->getMouseSpriteIDFromPos(event.mouse);

					Director::DT::setSelectedChannel(spriteId);
					window->render(true);
				}
				continue;
			}
		}

		if (skipWindowManager || !_wm->processEvent(event)) {
			// We only want to handle these events if the event
			// wasn't handled by the window manager.
			switch (event.type) {
			case Common::EVENT_MOUSEMOVE:
				if (_cursorWindow) {
					// The cursor is no longer in a window: restore the
					// default arrow, or the HC sink's current cursor
					// while a card is showing (matching showHCCard()).
					if (_stage && _stage->getHCCard()) {
						if (Director::HcActionSink *t_sink = Director::hcGetActionSink())
							t_sink->applyCursor();
						else
							_wm->replaceCursor(Graphics::kMacCursorHand);
					} else {
						_wm->replaceCursor(Graphics::kMacCursorArrow);
					}
					_cursorWindow = nullptr;
				}
				break;
			default:
				break;
			}
		}

		// We want to handle these events regardless.
		switch (event.type) {
			case Common::EVENT_QUIT:
				processEventQUIT();
				if (captureClick)
					return true;
				break;
			case Common::EVENT_LBUTTONDOWN:
			case Common::EVENT_RBUTTONDOWN:
			case Common::EVENT_KEYDOWN:
				if (captureClick)
					return true;
				break;
			default:
				break;
		}
	}

	// Osmo browsing: a right click, or the intro movie ending last step(),
	// shows the next card via browseAdvance(). On a right click the script
	// goto suppression stays on through browseAdvance()'s onIdle, so the
	// browse advance is the only card change (idle sounds still play).
	// Deferred while inside step() (re-entrant calls from Lingo hooks only
	// record _rightButtonDown), and skipped on the captureClick early
	// returns above, so palette/transitions/loads never advance mid-effect.
	if (!_inStep && !shouldQuit() && (_rightButtonDown || _movieEnded)) {
		bool movieEnded = _movieEnded;
		bool rightClick = _rightButtonDown;
		_rightButtonDown = false;
		_movieEnded = false;
		if (rightClick && !movieEnded)
			_hcRightClickSuppressGoto = true;
		browseAdvance();
		_hcRightClickSuppressGoto = false;
	}

	return false;
}

void DirectorEngine::showHCCard(MCHcstak *stack, MCHccard *card) {
	if (!_stage)
		return;
	setCurrentWindow(_stage);
	g_lingo->switchStateFromWindow();
	// prev <- active, except under lockscreen: the first locked go
	// freezes _prev at the pre-lock card (the fade source), later
	// locked gos move only _active, so _prev/_active stay true at
	// unlock however many cards were shown in between.
	if (!_stage->getHCScreenLocked()) {
		_prevStack = _activeStack;
		_prevCard = _activeCard;
	} else if (!_hcLockPrevFrozen) {
		_prevStack = _activeStack;
		_prevCard = _activeCard;
		_hcLockPrevFrozen = true;
	}
	_activeStack = stack;
	_activeCard = card;
	_currentWindow->setHCCard(stack, card); // supersedes any queued movie and stops its sound
	// The cursor is global HyperCard state owned by the action
	// sink (default: the hand, no stack ships a default): re-apply
	// its current spec rather than forcing a shape, so a script's
	// `set cursor to none` survives a `go to this card`. Director
	// movies have no card up (Window::setNextMovie restores the
	// arrow), so this never leaks into a movie.
	if (Director::HcActionSink *t_sink = Director::hcGetActionSink())
		t_sink->applyCursor();
	else
		_wm->replaceCursor(Graphics::kMacCursorHand);
}

void DirectorEngine::browseAdvance() {
	if (!_stage || _hcInterestingCards.empty())
		return;

	// One sequence to step through: the interesting HC cards, collected by
	// hc_populate_interesting(). Pure Director movies are no longer
	// browsed: a window without a card plays its movie as usual.
	//
	// Advancing always continues from _browseIndex, the last interesting
	// position reached by advancing -- whatever card is currently showing
	// (_activeCard, reached by left-click navigation to any card, in any
	// stack) does not move it. So if the next interesting card is already
	// showing, this simply reloads it (and reruns its onIdle below).
	_browseIndex = (_browseIndex + 1) % (int)_hcInterestingCards.size();
	const HCInterestingCard &next = _hcInterestingCards[_browseIndex];
	// Right-click/movie-end advance stops the previous card's sound (all
	// channels, as Window::setHCCard used to). Script gotos must not:
	// showHCCard() itself stops nothing.
	_stage->getSoundManager()->stopSound();
	// Card lifecycle around the present, as for a script go
	// (hc_actions.cpp): closeCard to the card being left (none on
	// the very first present), openCard to the new one. This is
	// also the first card a run presents, so its openCard fires
	// here. Both are suppressed while lockmessages is on.
	if (_activeCard)
		hc_on_close_card(_activeStack, _activeCard);
	showHCCard(next.stack, next.card);
	debug("osmo browse: card #%d id %u (bkgd %u, bmap %u) shown", _browseIndex + 1,
	      next.card ? next.card->id : 0, next.card ? next.card->bkgdid : 0, next.card ? next.card->bmapid : 0);

	// A freshly shown card gets its onOpenCard, then its onIdle
	// exactly once (card script, then background's): this is where
	// its per-card setup and music/sound start.
	if (!hc_on_open_card(next.stack, next.card))
		hc_on_idle(next.stack, next.card);
}

void DirectorEngine::processEventQUIT() {
	if (g_lingo->_exitLock) {
		Common::U32String message = _("The game prevents quitting at this moment. Are you sure you want to quit anyway?");
		GUI::MessageDialog dialog(message, _("Yes"), _("No"));

		g_system->getEventManager()->resetQuit(); // Clear the quit event
		_mixer->pauseAll(true);

		int result = dialog.runModal();
		if (result == GUI::kMessageOK) {
			_stage->getCurrentMovie()->getScore()->_playState = kPlayStopped;
			quitGame();
		}
		_mixer->pauseAll(false);
	} else {
		_stage->getCurrentMovie()->getScore()->_playState = kPlayStopped;
		quitGame();
	}
}

bool Window::processSysEvent(Common::Event &event) {
	bool flag = false;

	if (g_lingo) {
		Window *prev = g_director->getCurrentWindow();
		prev->incRefCount();
		g_director->setCurrentWindow(this);
		g_lingo->switchStateFromWindow();

		if (_currentMovie && _currentMovie->processSysEvent(event))
			flag = true;

		g_director->setCurrentWindow(prev);
		prev->decRefCount();
		g_lingo->switchStateFromWindow();
	}

	return flag;
}

bool Movie::processSysEvent(Common::Event &event) {
	// When in GUI message box is being shown, movie may record clicking on the message box as a movie event
	// Make sure that these events (mouseUp, mouseDown) are not recorded in the movie
	if (_inGuiMessageBox) {
		return false;
	}

	Score *sc = getScore();
	if (sc->getCurrentFrameNum() > sc->getFramesNum()) {
		warning("Movie::processSysEvent: request to access frame %d of %d", sc->getCurrentFrameNum(), sc->getFramesNum());
		return false;
	}
	uint16 spriteId = 0;
	bool result = true;

	if (event.mouse != Common::Point(-1, -1)) {
		if (g_director->getVersion() < 400)
			spriteId = _score->getActiveSpriteIDFromPos(event.mouse);
		else
			spriteId = _score->getMouseSpriteIDFromPos(event.mouse);

		_currentHoveredSpriteId = spriteId;
		_lastMousePos = event.mouse;
	}

	Common::Point pos;

	switch (event.type) {
	case Common::EVENT_MOUSEMOVE:
		pos = event.mouse;

		_lastEventTime = g_director->getMacTicks();
		_lastRollTime =	 _lastEventTime;

		if (_vm->getCursorWindow() != _window) {
			// Cursor just entered this window. Force a cursor update.
			_vm->setCursorWindow(_window);
			sc->renderCursor(pos, true);
		} else {
			sc->renderCursor(pos);
		}

		// hiliteChannelId is specified for BitMap castmember, so we deal with them separately with other castmember
		// if we are moving out of bounds, then we don't hilite it anymore
		if (_currentHiliteChannelId && (sc->_channels[_currentHiliteChannelId]->isMouseIn(pos) != kCollisionYes)) {
			g_director->getCurrentWindow()->setDirty(true);
			sc->_channels[_currentHiliteChannelId]->setDirty();
			_currentHiliteChannelId = 0;
		}

		// for the list style button, we still have chance to trigger events though button.
		if (!(g_director->_wm->_mode & Graphics::kWMModeButtonDialogStyle) && g_director->_wm->_mouseDown && g_director->_wm->_hilitingWidget) {
			if (spriteId > 0 && sc->_channels[spriteId]->_sprite->shouldHilite()) {
				_currentHiliteChannelId = spriteId;
				g_director->getCurrentWindow()->setDirty(true);
				sc->_channels[_currentHiliteChannelId]->setDirty();
			}
		}

		if (_currentDraggedChannel) {
			if (_currentDraggedChannel->_sprite->_moveable) {
				pos = _draggingSpriteOffset + event.mouse;
				_currentDraggedChannel->setPosition(pos.x, pos.y, true);
				_currentDraggedChannel->setDirty();
			} else {
				_currentDraggedChannel = nullptr;
			}
		}

		// TODO: In the original, these events are generated only
		// along with the kEventIdle event which depends on the idleHandlerPeriod property
		if (g_director->getVersion() >= 500) {

			// In D5, these events are only generated if a mouse button is pressed
			if (g_director->getVersion() < 600)
				if (g_system->getEventManager()->getButtonState() == 0)
					return true;

			if (spriteId > 0) {
				if (spriteId != _lastEnteredChannelId) {
					if (_lastEnteredChannelId) {
						processEvent(kEventMouseLeave, _lastEnteredChannelId);
					}

					_lastEnteredChannelId = spriteId;
					processEvent(kEventMouseEnter, spriteId);
				}
			} else {
				if (_lastEnteredChannelId) {
					processEvent(kEventMouseLeave, _lastEnteredChannelId);
					_lastEnteredChannelId = 0;
				}
			}
		}
		return result;

	case Common::EVENT_LBUTTONDOWN:
	case Common::EVENT_RBUTTONDOWN:
		pos = event.mouse;
		if (sc->_waitForClick) {
			sc->_waitForClick = false;
			sc->renderCursor(pos, true);
		} else {
			pos = event.mouse;

			if (g_director->getVersion() >= 600) {
				if (_lastClickedSpriteId && _lastClickedSpriteId != spriteId) {
					processInputEvent(kEventMouseUpOutSide, _lastClickedSpriteId, pos);
				}
			}

			// FIXME: Check if these are tracked with the right mouse button
			_lastEventTime = g_director->getMacTicks();
			_lastClickTime2 = _lastClickTime;
			_lastClickTime = _lastEventTime;
			_lastClickPos = pos;
			if (_timeOutMouse)
				_lastTimeOut = _lastEventTime;

			LEvent ev = kEventMouseDown;
			// In D5 and up, right mouse clicks don't trigger the mouseDown handler.
			// They are caught by the rightMouseDown handler only.
			if ((g_director->getVersion() >= 500) && event.type == Common::EVENT_RBUTTONDOWN)
				ev = kEventRightMouseDown;

			if (g_director->getVersion() >= 500 && event.type == Common::EVENT_LBUTTONDOWN && _vm->_emulateMultiButtonMouse) {
				if (g_director->getPlatform() == Common::kPlatformMacintosh) {
					// On Mac, when the mouse button and Control key are pressed
					// at the same time, this simulates right button click
					if (_vm->_keyFlags & Common::KBD_CTRL) {
						ev = kEventRightMouseDown;
					}
				}
			}

			debugC(3, kDebugEvents, "Movie::processSysEvent(): Button Down @(%d, %d), movie '%s'", pos.x, pos.y, _macName.c_str());
			result = processInputEvent(ev, 0, pos);

			// D5 has special behavior here
			if (g_director->getVersion() >= 500 && g_director->getVersion() < 600) {
				if (_lastClickedSpriteId)
					processInputEvent(kEventMouseEnter, _lastClickedSpriteId, pos);
			}
		}

		return result;

	case Common::EVENT_LBUTTONUP:
	case Common::EVENT_RBUTTONUP:
		{
			pos = event.mouse;

			debugC(3, kDebugEvents, "Movie::processSysEvent(): Button Up @(%d, %d), movie '%s'", pos.x, pos.y, _macName.c_str());

			LEvent ev = kEventMouseUp;
			// In D5 and up, right mouse clicks don't trigger the mouseUp handler.
			// They are caught by the rightMouseUp handler only.
			if ((g_director->getVersion() >= 500) && event.type == Common::EVENT_RBUTTONUP)
				ev = kEventRightMouseUp;

			if (g_director->getVersion() >= 500 && event.type == Common::EVENT_LBUTTONUP && _vm->_emulateMultiButtonMouse) {
				if (g_director->getPlatform() == Common::kPlatformMacintosh) {
					// On Mac, when the mouse button and Control key are pressed
					// at the same time, this simulates right button click
					if (_vm->_keyFlags & Common::KBD_CTRL) {
						ev = kEventRightMouseUp;
					}
				}
			}

			result = processInputEvent(ev, 0, pos);

			// D5 has special behavior here
			if (g_director->getVersion() >= 500 && g_director->getVersion() < 600) {
				if (spriteId)
					processInputEvent(kEventMouseLeave, spriteId, pos);
			}

			sc->renderCursor(pos);
		}
		return result;

	case Common::EVENT_KEYDOWN:
		_vm->_keyCode = _vm->_KeyCodes.contains(event.kbd.keycode) ? _vm->_KeyCodes[event.kbd.keycode] : 0;
		_vm->_key = event.kbd.ascii;
		// While most non-letter keys don't affect "the keyPress", there
		// are some that do and (sadly) we have to account for that.
		switch (event.kbd.keycode) {
		case Common::KEYCODE_LEFT:
			_vm->_key = 28;
			break;
		case Common::KEYCODE_RIGHT:
			_vm->_key = 29;
			break;
		case Common::KEYCODE_UP:
			_vm->_key = 30;
			break;
		case Common::KEYCODE_DOWN:
			_vm->_key = 31;
			break;
		default:
			break;
		}
		_vm->_keyFlags = event.kbd.flags;

		if (event.kbd.keycode == Common::KEYCODE_LSHIFT || event.kbd.keycode == Common::KEYCODE_RSHIFT ||
			event.kbd.keycode == Common::KEYCODE_LCTRL || event.kbd.keycode == Common::KEYCODE_RCTRL ||
			event.kbd.keycode == Common::KEYCODE_LALT || event.kbd.keycode == Common::KEYCODE_RALT ||
			event.kbd.keycode == Common::KEYCODE_LSUPER || event.kbd.keycode == Common::KEYCODE_RSUPER) {
			// modifier keys don't trigger a KEYDOWN event
			return true;
		}

		debugC(1, kDebugEvents, "Movie::processEvent(): movie '%s', keycode: %d", _macName.c_str(), _vm->_keyCode);

		_lastEventTime = g_director->getMacTicks();
		_lastKeyTime = _lastEventTime;
		if (_timeOutKeyDown)
			_lastTimeOut = _lastEventTime;

		result = processInputEvent(kEventKeyDown, sc->getSpriteIDOfActiveWidget());
		g_director->loadSlowdownCooloff();
		return result;

	case Common::EVENT_KEYUP:
		result = processInputEvent(kEventKeyUp, sc->getSpriteIDOfActiveWidget());
		_vm->_keyFlags = event.kbd.flags;
		return result;

	default:
		break;
	}

	return false;
}

bool Window::processWMEvent(Graphics::WindowClick click, Common::Event &event) {
	bool flag = false;
	switch (click) {
	case Graphics::kBorderCloseButton:
		if (_currentMovie && event.type == Common::EVENT_LBUTTONUP) {
			_currentMovie->processEvent(kEventCloseWindow, 0);
			setVisible(false);

			flag = true;
		}
		break;

	case Graphics::kBorderActivate:
		sendWindowEvent(kEventActivateWindow);
		flag = true;
		break;

	case Graphics::kBorderDeactivate:
		sendWindowEvent(kEventDeactivateWindow);
		flag = true;
		break;

	case Graphics::kBorderDragged:
		sendWindowEvent(kEventMoveWindow);
		flag = true;
		break;

	case Graphics::kBorderResized:
		sendWindowEvent(kEventResizeWindow);
		flag = true;
		break;

	case Graphics::kBorderMaximizeButton:
		if (event.type == Common::EVENT_LBUTTONUP) {
			sendWindowEvent(kEventZoomWindow);

			flag = true;
			break;
		}
		break;
	default:
		break;
	}

	flag |= processSysEvent(event);
	return flag;
}

void Window::sendWindowEvent(LEvent event) {
	// Built-in window events introduced in D5.
	// Could fire if lower-version has a similarly named event.
	if (_vm->getVersion() < 500)
		return;

	if (_currentMovie && _window->isVisible() && !_isStage) {
		// We cannot call processEvent here directly because it might
		// be called from within another event processing (like 'on startMovie'	)
		// which would mess up the Lingo state.
		_currentMovie->queueInputEvent(event, 0, Common::Point(-1, -1));
	}
}


} // End of namespace Director
