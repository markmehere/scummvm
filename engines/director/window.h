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

#ifndef DIRECTOR_STAGE_H
#define DIRECTOR_STAGE_H

#include "graphics/macgui/macwindow.h"

#include "director/lingo/lingo-object.h"

namespace Common {
class Error;
}

namespace Graphics {
class ManagedSurface;
class MacWindow;
class MacWindowManager;
}

// LiveCode-side type, global like its definition in hc/hcnb.h. Declaring it
// inside namespace Director below would create a distinct Director::MCHcstak.
class MCHcbmap;
class MCHcstak;
class MCHccard;

namespace Director {

class Channel;
class MacArchive;
class Window;
struct MacShape;
struct LingoState;

struct TransParams {
	TransitionType type;
	uint frame;
	uint duration;
	uint chunkSize;
	uint area;

	int steps;
	int stepDuration;

	int xStepSize;
	int yStepSize;

	int xpos, ypos;

	int stripSize;

	const byte *sourcePal;
	uint16 sourcePalLength;
	const byte *targetPal;
	uint16 targetPalLength;
	byte tempPal[768];

	TransParams() : tempPal() {
		type = kTransNone;
		frame = 0;
		duration = 250;
		chunkSize = 1;
		area = 0;
		steps = 0;
		stepDuration = 0;
		stripSize = 0;

		xStepSize = yStepSize = 0;
		xpos = ypos = 0;

		sourcePal = nullptr;
		sourcePalLength = 0;
		targetPal = nullptr;
		targetPalLength = 0;
	}

	TransParams(uint16 d, uint16 a, uint16 c, TransitionType t) :
			duration(d), area(a), chunkSize(c), type(t), tempPal() {
		frame = 0;
		steps = 0;
		stepDuration = 0;
		stripSize = 0;

		xStepSize = yStepSize = 0;
		xpos = ypos = 0;

		sourcePal = nullptr;
		sourcePalLength = 0;
		targetPal = nullptr;
		targetPalLength = 0;
	}
};

class Window : public Object<Window> {
public:
	Window(int id, bool scrollable, bool resizable, bool editable, Graphics::MacWindowManager *wm, DirectorEngine *vm, bool isStage);
	~Window();

	bool render(bool forceRedraw = false, Graphics::ManagedSurface *blitTo = nullptr);
	void renderChannel(Channel *channel, const Common::Rect &rect, Graphics::ManagedSurface *blitTo = nullptr, bool invert = false);
	void invertChannel(Channel *channel, const Common::Rect &destRect);

	bool needsAppliedColor(DirectorPlotData *pd);
	void setStageColor(uint32 stageColor, bool forceReset = false);
	uint32 getStageColor() { return _stageColor; }

	void reset();

	// transitions.cpp
	void exitTransition(TransParams &t, Graphics::ManagedSurface *nextFrame, Common::Rect clipRect);
	void stepTransition(TransParams &t, int step);
	void playTransition(uint frame, RenderMode mode, uint16 transDuration, uint8 transArea, uint8 transChunkSize, TransitionType transType, CastMemberID paletteId);
	void initTransParams(TransParams &t, Common::Rect &clipRect);
	void dissolveTrans(TransParams &t, Common::Rect &clipRect, Graphics::ManagedSurface *tmpSurface);
	void dissolvePatternsTrans(TransParams &t, Common::Rect &clipRect, Graphics::ManagedSurface *tmpSurface);
	void transMultiPass(TransParams &t, Common::Rect &clipRect, Graphics::ManagedSurface *tmpSurface);
	void transZoom(TransParams &t, Common::Rect &clipRect, Graphics::ManagedSurface *currentFrame, Graphics::ManagedSurface *nextFrame);

	// window.cpp
	Common::Point getMousePos();

	DirectorEngine *getVM() const { return _vm; }
	Graphics::MacWindow *getMacWindow() const { return _window; }
	Movie *getCurrentMovie() const { return _currentMovie; }
	// Temporarily retarget the current movie when stepping an embedded movie
	// so getCurrentMovie()-based context (go, globals, events) points at it.
	void setCurrentMovie(Movie *movie) { _currentMovie = movie; }
	Common::String getCurrentPath() const { return _currentPath; }
	// Sound channels are shared by the Stage and every MIAW (Director in a Nutshell),
	// so route every window through the Stage's manager.
	DirectorSound *getSoundManager() const {
		Window *stage = g_director->getStage();
		if (stage && stage != this)
			return stage->getSoundManager();
		return _soundManager;
	}

	void setVisible(bool visible, bool silent = false);
	bool setNextMovie(Common::String &movieFilenameRaw);

	// HyperCard browsing: while a stack is set (non-owning; Director::run()
	// owns and deletes the stacks), step()/render() draw its first bitmap
	// instead of playing the current movie (setHCCard() below draws a
	// specific card instead). setNextMovie() clears it.
	void setHCStack(MCHcstak *stack);
	MCHcstak *getHCStack() const { return _hcStack; }

	// Same, but showing one collected card (the browse sequence in
	// Director::run() steps through those now): the card and its stack,
	// since the card's ids resolve only within its stack. Pure Director
	// windows have neither set and play their movie as usual. Setting
	// either supersedes the other and any queued movie.
	void setHCCard(MCHcstak *stack, MCHccard *card);
	MCHccard *getHCCard() const { return _hcCard; }

	// HyperCard lockscreen (boolean, owned by the action sink in
	// hc_actions.cpp and mirrored here): while true, render() presents
	// nothing new -- the surface keeps the pre-lock card, _hcDirty
	// stays set, and everything accumulated appears at unlock.
	void setHCScreenLocked(bool locked) { _hcScreenLocked = locked; }
	bool getHCScreenLocked() const { return _hcScreenLocked; }

	// HyperCard playMovie: play a Director movie as an overlay on the
	// showing card (embedded, so it neither replaces the card nor resizes
	// the stage). Only valid while a card/stack is showing; pure Director
	// windows have neither set and play their movie as before. One at a time,
	// played once (no looping, except movieloop with an explicit range end:
	// it restarts at the range start). centerAt centres it on atPos (the
	// click), otherwise it plays at (0, 0). hasRange plays frames
	// rangeStart..rangeEnd inclusive (rangeEnd < 1, HyperCard's `r`/empty,
	// means to the last frame; both are clamped to the score), starting
	// at rangeStart.
	bool playHCMovie(const Common::String &name, bool centerAt, const Common::Point &atPos, bool persistAfterFinish = false, bool noClear = false, bool hasRange = false, int rangeStart = 1, int rangeEnd = -1, bool loop = false, bool noSound = false, bool hasTempo = false, double tempo = 0);
	void stopHCMovie(bool keepPersistedFrame = false);
	// Drop a persisted final movie frame (movienoupdate) without
	// stopping a playing movie or its sounds. No-op mid-playback
	// (no frame is captured yet) or when none is persisted.
	void clearHCPersistSurface();
	bool hcMovieIsPlaying() const { return _hcMovie != nullptr; }

	void ensureMovieIsLoaded();

	void setWindowType(int type) { _windowType = type; updateBorderType(); }
	int getWindowType() const { return _windowType; }
	void setTitleVisible(bool titleVisible);
	Graphics::ManagedSurface *getSurface();
	void addDirtyRect(const Common::Rect &r);
	void resizeInner(int w, int h);
	int getId();
	void setDirty(bool dirty);
	void disableBorder();
	void center(bool toCenter = true);
	Common::Point getAbsolutePos();
	void setTitle(const Common::String &title);
	void move(int x, int y);

	Datum getStageRect();
	void setStageRect(Datum datum);
	void setModal(bool modal);
	bool getModal() { return _isModal; };
	void setFileName(Common::String filename);
	Common::String getFileName() { return _fileName.toString(g_director->_dirSeparator); }

	void updateBorderType();

	bool step();
	bool loadNextMovie();
	void loadNewSharedCast(Cast *previousSharedCast);

	Common::Path getSharedCastPath();

	LingoState *getLingoState() { return _lingoState; };
	LingoState *getLingoPlayState() { return _lingoPlayState; };
	uint32 frozenLingoStateCount() { return _frozenLingoStates.size(); };
	uint32 frozenLingoRecursionCount();
	void freezeLingoState();
	void thawLingoState();
	void freezeLingoPlayState();
	bool requeueLingoPlayState();
	LingoState *getLastFrozenLingoState() { return _frozenLingoStates.empty() ? nullptr : _frozenLingoStates[_frozenLingoStates.size() - 1]; }
	void moveLingoState(Window *target);

	// Swap the window's Lingo state (current + frozen stack) with an external
	// one, so an embedded movie runs isolated and its go()/freeze does not
	// block the host's scripts.
	void swapLingoState(LingoState *&state, Common::Array<LingoState *> &frozen) {
		SWAP(_lingoState, state);
		SWAP(_frozenLingoStates, frozen);
	}

	Common::String formatWindowInfo();

	static void inkBlitFrom(Channel *channel, Common::Rect destRect, Graphics::ManagedSurface *blitTo = nullptr);

	// events.cpp
	bool processSysEvent(Common::Event &event);
	bool processWMEvent(Graphics::WindowClick click, Common::Event &event);
	void sendWindowEvent(LEvent event);

	// tests.cpp
	Common::HashMap<Common::String, Movie *> *scanMovies(const Common::Path &folder);
	void testFontScaling();
	void testFonts();
	void enqueueAllMovies();
	MovieReference getNextMovieFromQueue();
	void runTests();

	// resource.cpp
	Common::Error loadInitialMovie();
	void probeResources(Archive *archive);
	void loadINIStream();
	void loadXtrasFromPath();
	void loadStartMovieXLibs();

	// lingo/lingo-object.cpp
	Common::String asString() override;
	bool hasProp(const Common::String &propName) override;
	Datum getProp(const Common::String &propName) override;
	void setProp(const Common::String &propName, const Datum &value, bool force = false) override;
	bool hasField(int field) override;
	Datum getField(int field) override;
	void setField(int field, const Datum &value) override;

	Common::Path _fileName;

public:
	Graphics::MacWindow *_window;
	Graphics::MacWindowManager *_wm;

	TransParams *_puppetTransition;

	MovieReference _nextMovie;
	Common::List<MovieReference> _movieStack;
	bool _newMovieStarted;
	bool _newMovieFirstDraw;
	bool _skipFrameAdvance;
	bool _resetScreen;
	bool _playbackPaused;

private:
	uint32 _stageColor;

	DirectorEngine *_vm;
	DirectorSound *_soundManager;
	LingoState *_lingoState;
	Common::Array<LingoState *> _frozenLingoStates;
	LingoState *_lingoPlayState;
	bool _isStage;
	Movie *_currentMovie;
	MCHcstak *_hcStack;
	MCHccard *_hcCard;
	bool _hcDirty;
	bool _hcScreenLocked;
	// The playMovie overlay (owned, embedded in this window). Origin is
	// where the movie's top-left lands on the card surface.
	Movie *_hcMovie;
	Common::Point _hcMovieOrigin;
	uint16 _hcMovieLastFrame;
	bool _hcMoviePersist;
	bool _hcMovieNoClear; // movienoclear: suppresses the active-rect whitening in render()
	bool _hcMovieHasRange;
	int _hcMovieRangeStart; // first frame to play when _hcMovieHasRange (>= 1)
	int _hcMovieRangeEnd; // inclusive last frame, or -1 for the score end
	bool _hcMovieLoop; // movieloop with an explicit range end: restart at rangeStart
	bool _hcMovieHasTempo;
	double _hcMovieTempo; // movietempo, frames per second (overrides the score tempo channel)
	bool _hcMovieRangeEndPending; // range end reached and rendered: finish/loop on next step
	Common::Rect _hcMovieActiveRect; // union of bboxes of sprites that change between frames (movie coords)
	Graphics::ManagedSurface *_hcPersistSurface;
	Common::String _currentPath;
	Common::StringArray _movieQueue;
	int16 _startFrame;

	int _windowType;
	bool _isModal;
	Common::String _sharedCastFilenameHint;
	Common::String _soundsFilenameHint;

private:
	void stepHCMovie();
	void compositeHCMovie(Graphics::ManagedSurface *blitTo);
	static void drawChannelBox(Director::Movie *currentMovie, Graphics::ManagedSurface *blitTo, int selectedChannel);
	void drawFrameCounter(Graphics::ManagedSurface *blitTo);


};

} // End of namespace Director

#endif
