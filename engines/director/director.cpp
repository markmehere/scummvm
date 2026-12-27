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

#include <csignal>

#include "backends/modular-backend.h"
#include "backends/graphics/graphics.h"

#include "common/config-manager.h"
#include "common/debug-channels.h"
#include "common/events.h"
#include "common/tokenizer.h"

#include "graphics/macgui/macwindowmanager.h"
#include "graphics/wincursor.h"

#include "director/director.h"
#include "director/debugger.h"
#include "director/archive.h"
#include "director/cast.h"
#include "director/movie.h"
#include "director/picture.h"
#include "director/score.h"
#include "director/sound.h"
#include "director/window.h"
#include "director/lingo/lingo-profiler.h"
#include "director/debugger/debugtools.h"

#include "hc/hc.h"
#include "hc/osspec.h"
#include "hc_bmap_dump.h"
#include "hc_import_bridge.h"
#include "hc_stack_dump.h"
#include "util.h"
#include "hc/globals-core.h"
#include "hc/exec.h"
#include "hc/variable.h"
#include "hc/hndlrlst.h"


/**
 * When detection is compiled dynamically, directory globs end up in detection plugin and
 * engine cannot link to them so duplicate them in the engine in this case
 */
#ifndef DETECTION_STATIC
#include "director/detection_paths.h"
#endif

namespace Director {

DirectorEngine *g_director;

DirectorEngine::DirectorEngine(OSystem *syst, const DirectorGameDescription *gameDesc) : Engine(syst), _gameDescription(gameDesc) {
	g_director = this;
	g_debugger = new Debugger();
	setDebugger(g_debugger);
	_lingoProfiler = new LingoProfiler();

	// parseOptions depends on the _dirSeparator
	_version = getDescriptionVersion();
	if (getPlatform() == Common::kPlatformWindows && _version >= 400) {
		_dirSeparator = '\\';
	} else {
		_dirSeparator = ':';
	}

	parseOptions();

	// Setup mixer
	syncSoundSettings();
	_defaultVolume = _mixer->getVolumeForSoundType(Audio::Mixer::kSFXSoundType);

	// Load Palettes
	loadDefaultPalettes();

	// Load Patterns
	loadPatterns();

	// Load key codes
	loadKeyCodes();

	memset(_currentPalette, 0, 768);
	_currentPaletteLength = 0;
	_stage = nullptr;
	_mainArchive = nullptr;
	_currentWindow = nullptr;
	_cursorWindow = nullptr;
	_lingo = nullptr;
	_clipBoard = nullptr;
	_fixStageSize = false;
	_fixStageRect = Common::Rect();
	_wmMode = 0;
	_primitives = nullptr;

	_wmWidth = 512;
	_wmHeight = 342;

	_fpsLimit = 0;
	_forceDate.tm_sec = -1;
	_forceDate.tm_min = -1;
	_forceDate.tm_hour = -1;
	_forceDate.tm_mday = -1;
	_forceDate.tm_mon = -1;
	_forceDate.tm_year = -1;
	_forceDate.tm_wday = -1;
	_loadSlowdownFactor = 0;
	_loadSlowdownCooldownTime = 0;
	_fileIOType = 0;
	_vfwPaletteHack = false;

	_key = 0;
	_keyCode = 0;
	_keyFlags = 0;

	_wm = nullptr;

	_gameDataDir = Common::FSNode(ConfMan.getPath("path"));

	SearchMan.addDirectory(_gameDataDir, 0, 5);

	for (uint i = 0; Director::directoryGlobs[i]; i++) {
		Common::String directoryGlob = directoryGlobs[i];
		SearchMan.addSubDirectoryMatching(_gameDataDir, directoryGlob, 0, 5);
	}

	// Enable Macintosh gamma correction. This resolves the issue of Mac games appearing too dark.
	// Enabled by default for Macintosh and Pippin games in the detection code.
	// Right now only used in 8-bit mode to adjust the palette.
	// FIXME: How do we add this to true color rendering without a heap of workarounds?
	if ((getPlatform() == Common::kPlatformMacintosh) || (getPlatform() == Common::kPlatformPippin)) {
		_gammaCorrection = ConfMan.getBool("gamma_correction");
	} else {
		// FIXME: It would be good if we could have this option for non-Mac, except not
		// enabled by default.
		_gammaCorrection = false;
	}

	switch (getPlatform()) {
	case Common::kPlatformMacintoshII:
		_machineType = 4;
		break;
	case Common::kPlatformPippin:
		_machineType = 71;
		break;
	case Common::kPlatformWindows:
		_machineType = 256;
		break;
	case Common::kPlatformMacintosh:
	default:
		_machineType = 9;	// Macintosh IIci
	}

	_centerStage = true;

	_surface = nullptr;
	_tickBaseline = 0;

	_emulateMultiButtonMouse = false;
}

DirectorEngine::~DirectorEngine() {
	delete _lingo;
	delete _lingoProfiler;

	clearPalettes();

	for (auto &it : _windowList) {
		it->decRefCount();
	}
	_stage->decRefCount();
	_stage = nullptr;
	if (_currentWindow) {
		_currentWindow->decRefCount();
		_currentWindow = nullptr;
	}
	delete _wm;
	_allSeenResFiles.clear();
	for (uint i = 0; i < _winCursor.size(); i++)
		delete _winCursor[i];

	delete _surface;
	delete _primitives;
}

Movie *DirectorEngine::getCurrentMovie() const { return _currentWindow->getCurrentMovie(); }
Common::String DirectorEngine::getCurrentPath() const { return _currentWindow->getCurrentPath(); }
Common::String DirectorEngine::getCurrentAbsolutePath() {
	Common::String currentPath = getCurrentPath();
	Common::String result;
	result += (getPlatform() == Common::kPlatformWindows && _version >= 400) ? "C:\\" : "@:";
	result += convertPath(currentPath);
	return result;
}

static bool buildbotErrorHandler(const char *msg) { return true; }

Window *DirectorEngine::getOrCreateWindow(Common::String &name) {
	for (auto &it : _windowList) {
		if (it->getName().equalsIgnoreCase(name)) {
			return it;
		}
	}
	Window *window = new Window(_wm->getNextId(), false, false, false, _wm, g_director, false);
	window->setName(name);
	window->setTitle(name);
	window->resizeInner(1, 1);
	window->setVisible(false, true);
	window->move(0, 0);
	window->incRefCount();
	_wm->addWindowInitialized(window->getMacWindow());
	_windowList.push_back(window);
	return window;
}

void DirectorEngine::forgetWindow(Window *window) {
	for (auto &it : _windowsToForget) {
		if (it == window)
			return;
	}
	window->setVisible(false, true);
	window->getSoundManager()->stopSound();
	_windowsToForget.push_back(window);
}

bool DirectorEngine::isWindowRegistered(Window *window) const {
	if (window == _stage) {
		return true;
	}
	for (auto &it : _windowList) {
		if (it == window) {
			return true;
		}
	}
	return false;
}

void DirectorEngine::setCurrentWindow(Window *window) {
	if (_currentWindow == window)
		return;
	window->incRefCount();
	if (_currentWindow)
		_currentWindow->decRefCount();
	_currentWindow = window;
}

void DirectorEngine::setVersion(uint16 version) {
	if (version == _version)
		return;

	debug("Switching to Director v%d", version);
	_version = version;
	_lingo->reloadBuiltIns();
}

#ifndef USE_IMGUI
namespace DT {
bool isMouseInputIgnored() { return false; }
void setSelectedChannel(int channel) { }
void renderPendingWindow() { }
}
#endif

// MCInitialize() installs LiveCode signal handlers (hc/dskmac.cpp,
// hc/dsklnx.cpp) that swallow the quit signals: SIGINT only sets
// MCabortscript, and SIGTERM is handed to a GCD source whose notification
// queue nothing here pumps. MCS_shutdown() does not undo them, so without
// this Ctrl-C / kill do nothing once a stack has been imported. Restore
// the OS defaults (abrupt termination, as before the engine was entered);
// call after every MCS_shutdown().
static void hc_reset_quit_signals() {
	std::signal(SIGINT, SIG_DFL);
	std::signal(SIGTERM, SIG_DFL);
	std::signal(SIGQUIT, SIG_DFL);
	std::signal(SIGHUP, SIG_DFL);
}

Common::Error DirectorEngine::run() {
	debug("Starting v%d Director game", getVersion());

	// Muse ember's initial exploratory changes begin
	debug("Start movie %s", Common::Path(_gameDescription->desc.filesDescriptions[0].fileName).toString(g_director->_dirSeparator).c_str());

	// osmo: movies in the EXE folder to browse through (click, or when one ends)
	Common::Array<Common::String> browseMovies;
	Common::Array<Common::String> browseExcluded;
	int browseIndex = -1;
	Common::Array<Common::Path> hcStackPaths;
	Common::Array<MCHcstak *> hcStacks;
	Common::Array<Common::Path> hcStackOkPaths; // parallel to hcStacks (imports that succeeded)
	// Deduplicated background bitmaps collected while dumping the stacks
	// (see hc_dump_stack_json); pointers into hcStacks, not owned here.
	Common::Array<MCHcbmap *> hcBackgroundBitmaps;

	if (_gameDescription->desc.gameId == Common::String("osmo")) {
		Common::Path rawPath(_gameDescription->desc.filesDescriptions[0].fileName);
		Common::Archive *container = nullptr; // CHANGED: capture owning archive
		Common::ArchiveMemberPtr member = SearchMan.getMember(rawPath, &container); // CHANGED: container overload
		if (!member || !container) {
			debug("osmo browse: SearchMan cannot find %s", rawPath.toString(g_director->_dirSeparator).c_str());
		} else {
			Common::Path arcPath = member->getPathInArchive();
			Common::Path parentPath = arcPath.getParent();
			debug("osmo browse: found in archive as %s", arcPath.toString('/').c_str());
			Common::Array<Common::String> siblings;
			if (container->getChildren(parentPath, siblings, Common::Archive::kListAll, false)) { // CHANGED: container, not SearchMan
				for (uint i = 0; i < siblings.size(); ++i) {
					// Archive paths always use '/', and getChildren() returns
					// plain names, so Common::Path handles every platform here;
					// no hand-rolled separator scanning.
					Common::String name = Common::Path(siblings[i]).baseName();

					Common::ArchiveMemberPtr child = container->getMember(parentPath.join(name));
					const char *excludedReason = nullptr;
					if (child && child->isDirectory()) {
						excludedReason = "directory";
					} else if (name.equalsIgnoreCase("MacroMind Player") || name.equalsIgnoreCase("Macromedia Player")) {
						excludedReason = "player application, not a movie";
					} else if (name.hasPrefix("CO")) {
						// Case-sensitive on purpose: "coconut" is a movie, "CO.1" is not.
						excludedReason = "'CO' prefix (shared data, not a standalone movie)";

						hcStackPaths.push_back(parentPath.join(name));

					} else if (name.contains(".")) {
						excludedReason = "'.' in name";
					}

					if (excludedReason) {
						browseExcluded.push_back(Common::String::format("'%s' (%s)", siblings[i].c_str(), excludedReason));
					} else {
						browseMovies.push_back(siblings[i]);
					}
				}
				Common::sort(browseMovies.begin(), browseMovies.end());
				Common::sort(browseExcluded.begin(), browseExcluded.end());

				// Debug cycle only: keep every tenth movie, so the stacks at
				// the end of the browse loop are reached quickly.
				{
					Common::Array<Common::String> thinnedMovies;
					for (uint i = 0; i < browseMovies.size(); i++)
						thinnedMovies.push_back(browseMovies[i]);
					debug("osmo browse: thinning %d movies to %d (every tenth)", browseMovies.size(), thinnedMovies.size());
					browseMovies = thinnedMovies;
				}

				// Where does browsing start? Match the file that will actually
				// be loaded (the archive member found above, or the description
				// file name) against the browse list. No match means the intro
				// is loaded by the player itself, and browsing starts at the
				// first entry. Either way the advance loop wraps around, so a
				// mid-list start no longer makes the earlier movies unreachable.
				Common::String startCandidates[2];
				startCandidates[0] = arcPath.baseName();
				startCandidates[1] = Common::Path(_gameDescription->desc.filesDescriptions[0].fileName, _dirSeparator).baseName();
				for (uint c = 0; c < 2 && browseIndex < 0; ++c) {
					for (uint i = 0; i < browseMovies.size(); ++i) {
						if (Common::Path(browseMovies[i]).baseName().equalsIgnoreCase(startCandidates[c])) {
							browseIndex = (int)i;
							break;
						}
					}
				}

				// Print the verdict for every file, in playback order: playback
				// starts just after browseIndex and wraps around the list.
				debug("osmo browse: %d files in '%s': %d in, %d out; start movie '%s' is browse #%d",
				      siblings.size(), parentPath.toString('/').c_str(), browseMovies.size(), browseExcluded.size(),
				      startCandidates[0].c_str(), browseIndex + 1);
				for (uint play = 1; play <= browseMovies.size(); ++play) {
					int idx = (browseIndex + (int)play) % (int)browseMovies.size();
					debug("osmo browse: play %3d/%d IN  '%s'", play, browseMovies.size(), browseMovies[idx].c_str());
				}
				for (uint i = 0; i < browseExcluded.size(); ++i) {
					debug("osmo browse:          OUT %s", browseExcluded[i].c_str());
				}
				if (browseIndex < 0)
					debug("osmo browse: start movie is not in the browse list, first click/end plays play #1");
			} else {
				debug("osmo browse: getChildren failed for parent '%s'", parentPath.toString('/').c_str());
			}
		}
	}
	// Muse ember's initial exploratory changes end

	// We want to avoid GUI errors for buildbot, because they hang it
	if (debugChannelSet(-1, kDebugFewFramesOnly))
		Common::setErrorHandler(buildbotErrorHandler);

	if (!_mixer->isReady()) {
		return Common::kAudioDeviceInitFailed;
	}

	memset(_currentPalette, 0, 768);

	//        we run mac-style menus     |   and we will redraw all widgets
	_wmMode = Graphics::kWMModalMenuMode | Graphics::kWMModeManualDrawWidgets;

	if (!debugChannelSet(-1, kDebugDesktop))
		_wmMode |= Graphics::kWMModeFullscreen | Graphics::kWMModeNoDesktop;

	if (ConfMan.getBool("true_color") || (getGameFlags() & GF_TRUECOLOR) || debugChannelSet(-1, kDebug32bpp)) {
		// Both 16bpp and 32bpp formats are supported, but 32bpp is always reported to the scripts.
		_pixelformat = g_system->getSupportedFormats().front();
		_colorDepth = _pixelformat.isCLUT8() ? 8 : 32;
	} else {
		_pixelformat = Graphics::PixelFormat::createFormatCLUT8();
		_colorDepth = 8;
	}

	debugC(1, kDebugImages, "Director pixelformat is: %s", _pixelformat.toString().c_str());

	if (getGameFlags() & GF_DESKTOP)
		_wmMode &= ~Graphics::kWMModeNoDesktop;

	if (getGameFlags() & GF_640x480) {
		_wmWidth = 640;
		_wmHeight = 480;
	}

	_wm = new Graphics::MacWindowManager(_wmMode, &_director3QuickDrawPatterns, getLanguage(), _pixelformat);
	_wm->setEngine(this);

	gameQuirks(_gameDescription->desc.gameId, _gameDescription->desc.platform);
	// Mix in all the saved files for the current target
	// Assign higher priority to save games to load them before original game files
	SearchMan.add(kSavedFilesArchive, new SavedArchive(_targetName), 1);

	_wm->setDesktopMode(_wmMode);

	_wm->printWMMode();

	debugC(1, kDebugImages, "Director pixelformat is: %s", _pixelformat.toString().c_str());

	_stage = new Window(_wm->getNextId(), false, false, false, _wm, this, true);
	_stage->incRefCount();

	// Set this as background so it doesn't come to foreground when multiple windows present
	_wm->setBackgroundWindow(_stage->getMacWindow());

	if (!desktopEnabled())
		_stage->disableBorder();

	_surface = new Graphics::ManagedSurface(1, 1);
	_wm->setScreen(_surface);
	_wm->addWindowInitialized(_stage->getMacWindow());
	_wm->setActiveWindow(_stage->getId());
	setPalette(CastMemberID(kClutSystemMac, -1));

	setCurrentWindow(_stage);

	_lingo = new Lingo(this);
	_lingo->switchStateFromWindow();

	if (getGameGID() == GID_TEST) {
		_currentWindow->runTests();
		return Common::kNoError;
	} else if (getGameGID() == GID_TESTALL) {
		_currentWindow->enqueueAllMovies();
	}

	if (getPlatform() == Common::kPlatformWindows)
		_machineType = 256; // IBM PC-type machine

	Common::Error err = _currentWindow->loadInitialMovie();

	// Exit gracefully when run with buildbot
	if (debugChannelSet(-1, kDebugFewFramesOnly) && err.getCode() == Common::kNoGameDataFoundError)
		return Common::kNoError;

	if (err.getCode() != Common::kNoError)
		return err;

	// Import the CO HyperCard stacks found while browsing, now that the
	// initial movie (and the machinery it needs) is loaded.
	MCInitialize();
	MCS_init();
	X_open(0, nullptr, nullptr);
	for (uint i = 0; i < hcStackPaths.size(); ++i) {
		MCHcstak *stack = nullptr; // owned by hcStacks from here on
		IO_stat stat = hc_import_buffer(hcStackPaths[i], stack);
		debug("osmo hc_import: '%s' stat=%d stack=%p", hcStackPaths[i].toString('/').c_str(), (int)stat, (const void *)stack);
		if (stack) {
			hcStacks.push_back(stack);
			hcStackOkPaths.push_back(hcStackPaths[i]);
			hc_dump_stack_bmaps(stack, hcStackPaths[i], i);
			hc_dump_stack_json(stack, hcStackPaths[i], i, hcBackgroundBitmaps);
		}
	}

	// PoC: run one tiny HyperTalk script through the imported executor.
	// Expected MUSIC: "Blues Bass Piano Sax"
	{
		const char *scriptText = "global MUSIC, BASS, PIANO\n"
			"put \"Bass\" into BASS\n"
			"put \"Piano\" into PIANO\n"
			"put \"Jazz\" && BASS && PIANO into MUSIC\n"
			"put \"Blues\" into word 1 of MUSIC\n"
			"put \" Sax\" after last word of MUSIC";
		MCStringRef script = nullptr;
		if (MCStringCreateWithCString(scriptText, script)) {
			MCExecContext ctxt;
			// doscript runs handlerless: MCScriptPoint takes the handler
			// list from the context, and MCGlobal::parse dereferences it
			// unguarded. Give it a standalone list (intentionally leaked:
			// its globals are also in the MCglobals list, and this PoC
			// runs once).
			MCHandlerlist *handlerList = new MCHandlerlist();
			ctxt.SetHandlerList(handlerList);
			ctxt.doscript(ctxt, script, 1, 0);
			debug("osmo hypertalk: stat=%d hasError=%d", (int)ctxt.GetExecStat(), (int)ctxt.HasError());
			MCVariable *musicVar = MCVariable::lookupglobal_cstring("MUSIC");
			if (musicVar) {
				MCStringRef musicStr = nullptr;
				if (ctxt.ConvertToString(musicVar->getvalueref(), musicStr) && musicStr)
					debug("osmo hypertalk: MUSIC='%s'", MCStringGetCString(musicStr));
				if (musicStr)
					MCValueRelease(musicStr);
			} else {
				debug("osmo hypertalk: MUSIC global not found");
			}
			MCValueRelease(script);
		} else {
			debug("osmo hypertalk: MCStringCreateWithCString failed");
		}
	}
	debug("osmo hc backgrounds: %u background bitmap(s) collected for browsing", hcBackgroundBitmaps.size());

	if (debugChannelSet(-1, kDebugConsole)) {
		g_debugger->attach();
		g_system->updateScreen();
	}
	hc_reset_quit_signals();

#ifdef USE_IMGUI
	ImGuiCallbacks callbacks;
	bool drawImGui = debugChannelSet(-1, kDebugImGui);
	callbacks.init = DT::onImGuiInit;
	callbacks.render = drawImGui ? DT::onImGuiRender : nullptr;
	callbacks.cleanup = DT::onImGuiCleanup;
	_system->setImGuiCallbacks(callbacks);
#endif

	bool loop = true;

	// Muse ember's pre-loop clicking changes begin
	// browseIndex was already set above, next to the IN/OUT listing, by
	// matching the actually-loaded start movie against browseMovies.
	bool browseMouseDown = false;
	// Muse ember's pre-loop clicking changes end

	//
	// the loop we want to advance in the case of an action - we want to go through each of the files excluding "CO" and anything with a "." you listed above
	while (!shouldQuit()) {
		if (_stage->getCurrentMovie())
			processSysEvents();

		setCurrentWindow(_stage);
		g_lingo->switchStateFromWindow();
		loop = _currentWindow->step();

		// Muse ember's in-loop clicking changes begin
		// osmo browsing: a fresh click, or a movie ending, loads the next candidate
		bool mouseDown = (g_system->getEventManager()->getButtonState() & Common::EventManager::LBUTTON) != 0;
		bool clicked = mouseDown && !browseMouseDown;
		browseMouseDown = mouseDown;

		// One sequence to step through: the movies, then the collected HC
		// background bitmaps (shown by the window while one is current).
		uint browseTotal = browseMovies.size() + hcBackgroundBitmaps.size();
		if (browseTotal && (clicked || !loop)) {
			bool advanced = false;

			for (uint tries = 0; tries < browseTotal && !advanced; ++tries) {
				browseIndex = (browseIndex + 1) % (int)browseTotal;
				setCurrentWindow(_stage);
				g_lingo->switchStateFromWindow();
				if (browseIndex >= (int)browseMovies.size()) {
					uint bkgdIdx = browseIndex - browseMovies.size();
					MCHcbmap *bmap = hcBackgroundBitmaps[bkgdIdx];
					_currentWindow->setHCBackgroundBitmap(bmap);
					debug("osmo browse: background #%d bitmap %u shown", bkgdIdx + 1, bmap ? bmap->id : 0);
					advanced = true;
					continue;
				}
				// Browsing does not carry sound across movies like a scripted
				// "go to movie" (changingMovie() would keep a looping sound
				// playing until the new movie replaces it, which may be never).
				_currentWindow->getSoundManager()->stopSound();
				if (!_currentWindow->setNextMovie(browseMovies[browseIndex])) {
					debug("osmo browse: #%d '%s' OUT at load (setNextMovie failed), skipping", browseIndex + 1, browseMovies[browseIndex].c_str());
					continue;
				}
				_currentWindow->ensureMovieIsLoaded();
				Movie *loadedMovie = _stage->getCurrentMovie();
				if (!loadedMovie || loadedMovie->getScore()->_playState == kPlayNotStarted) {
					debug("osmo browse: #%d '%s' OUT at load (did not load as a movie), skipping", browseIndex + 1, browseMovies[browseIndex].c_str());
					continue;
				}
				advanced = true;
			}

			if (advanced)
				loop = true;
			else
				debug("osmo browse: nothing playable found in a full wrap (%d tried)", browseTotal);
		}
		// Muse ember's in-loop clicking changes end

		if (loop) {
			for (auto &it : _windowList) {
				setCurrentWindow(it);
				g_lingo->switchStateFromWindow();
				_currentWindow->step();
			}
		}

		// service a debugger-requested redraw before compositing, so it
		// is visible even when playback is paused and step() renders nothing
		DT::renderPendingWindow();

		draw();
		while (!_windowsToForget.empty()) {
			Window *window = _windowsToForget.back();
			_windowsToForget.pop_back();
			for (size_t i = 0; i < _windowList.size(); i++) {
				if (_windowList[i] == window) {
					_windowList.remove_at(i);
					// FIXME: force window to be removed from WM
					window->decRefCount();
					break;
				}
			}
		}

		g_director->delayMillis(10);
#ifdef USE_IMGUI
		// For performance reasons, disable the renderer callback if the ImGui debug flag isn't set
		if (debugChannelSet(-1, kDebugImGui) != drawImGui) {
			drawImGui = !drawImGui;
			callbacks.render = drawImGui ? DT::onImGuiRender : nullptr;
			_system->setImGuiCallbacks(callbacks);
		}
#endif
	}

#ifdef USE_IMGUI
	_system->setImGuiCallbacks(ImGuiCallbacks());
#endif

	// The stacks lived in hcStacks for the whole run; the stage window only
	// borrows its current one, so detach it before deleting them. Deliberately
	// no second MCInitialize() here: that reinstalls LiveCode's signal
	// handlers and appeared to hang exit (only SIGKILL got out). And a plain
	// delete crashes after MCFinalize() (MCValueRelease needs the value
	// type registry), so hc_delete_stack() detaches the values first.
	debug("osmo exit: main loop ended, deleting %d HC stack(s)", hcStacks.size());
	if (_stage)
		_stage->setHCBackgroundBitmap(nullptr); // clears any borrowed stack too
	for (uint i = 0; i < hcStacks.size(); ++i) {
		debug("osmo exit: deleting HC stack %d/%d", i + 1, hcStacks.size());
		hc_delete_stack(hcStacks[i]);
	}
	hcStacks.clear();
	hcBackgroundBitmaps.clear(); // pointers into the stacks just deleted
	hc_reset_quit_signals();
	debug("osmo exit: HC stacks deleted, returning");

	if (debugChannelSet(10, kDebugSaving)) {
		//_mainArchive->writeToFile(Common::String(""), getCurrentMovie());
	}

	X_close();
	MCS_shutdown();
	MCFinalize();

	return Common::kNoError;
}

Common::CodePage DirectorEngine::getPlatformEncoding() {
	// Returns the default encoding for the platform we're pretending to be.
	// (English Mac OS, Japanese Mac OS, English Windows, etc.)
	return getEncoding(getPlatform(), getLanguage());
}

Common::String DirectorEngine::getRawEXEName() const {
	if (!_gameDescription->desc.filesDescriptions[0].fileName)
		return Common::String();

	// Returns raw executable name (without getting overloaded from --start-movie option)
	return Common::Path(_gameDescription->desc.filesDescriptions[0].fileName).toString(g_director->_dirSeparator);
}

Common::String DirectorEngine::getEXEName() const {
	StartMovie startMovie = getStartMovie();
	if (startMovie.startMovie.size() > 0)
		return startMovie.startMovie;

	return getRawEXEName();
}

void DirectorEngine::parseOptions() {
	_options.startMovie.startFrame = -1;

	if (!ConfMan.hasKey("start_movie"))
		return;

	Common::StringTokenizer tok(ConfMan.get("start_movie"), ",");

	while (!tok.empty()) {
		Common::String part = tok.nextToken();

		int eqPos = part.findLastOf("=");
		Common::String key;
		Common::String value;

		if ((uint)eqPos != Common::String::npos) {
			key = part.substr(0, eqPos);
			value = part.substr(eqPos + 1, part.size());
		} else {
			value = part;
		}

		if (key == "movie" || key.empty()) { // Format is movie[@startFrame]
			if (!_options.startMovie.startMovie.empty()) {
				warning("parseOptions(): Duplicate startup movie: %s", value.c_str());
			}

			int atPos = value.findLastOf("@");

			if ((uint)atPos == Common::String::npos) {
				_options.startMovie.startMovie = value;
			} else {
				_options.startMovie.startMovie = value.substr(0, atPos);
				Common::String tail = value.substr(atPos + 1, value.size());
				if (tail.size() > 0)
					_options.startMovie.startFrame = atoi(tail.c_str());
			}

			_options.startMovie.startMovie = Common::Path(_options.startMovie.startMovie).punycodeDecode().toString(_dirSeparator);

			debug(2, "parseOptions(): Movie is: %s, frame is: %d", _options.startMovie.startMovie.c_str(), _options.startMovie.startFrame);
		} else if (key == "startup") {
			_options.startupPath = value;

			debug(2, "parseOptions(): Startup is: %s", value.c_str());
		} else {
			warning("parseOptions(): unknown option %s", part.c_str());
		}

	}
}

StartMovie DirectorEngine::getStartMovie() const {
	return _options.startMovie;
}

Common::Path DirectorEngine::getStartupPath() const {
	return Common::Path(_options.startupPath, g_director->_dirSeparator);
}

bool DirectorEngine::desktopEnabled() {
	return !(_wmMode & Graphics::kWMModeNoDesktop);
}

PatternTile::~PatternTile() {
	delete img;
}

} // End of namespace Director
