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
#include "gui/message.h"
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
	if (_stage)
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

	// osmo: the HC stacks in the EXE folder (the 'CO'-prefixed siblings),
	// whose interesting cards browseAdvance() in events.cpp steps through
	// on a right click, or when the intro movie ends. _hcInterestingCards,
	// _browseIndex and _activeStack/_activeCard are members now, consumed there.
	Common::Array<Common::String> browseExcluded;
	Common::Array<Common::Path> hcStackPaths;
	Common::Array<Common::Path> hcStackOkPaths; // parallel to _hcStacks (imports that succeeded)

	if (_gameDescription->desc.gameId == Common::String("osmo")) {
		Common::Path rawPath(_gameDescription->desc.filesDescriptions[0].fileName);
		Common::Archive *container = nullptr; // CHANGED: capture owning archive
		Common::ArchiveMemberPtr member = SearchMan.getMember(rawPath, &container); // CHANGED: container overload
		if (!member || !container) {
			debug("osmo browse: SearchMan cannot find %s", rawPath.toString(g_director->_dirSeparator).c_str());
		} else {
			Common::Path arcPath = member->getPathInArchive();
			Common::Path parentPath = arcPath.getParent();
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

					} else if (name.contains(".") && !name.hasSuffix(".")) {
						// A trailing dot is a legit movie name (vwCastleInstru.):
						// treat it as a plain movie, not an exclusion.
						excludedReason = "'.' in name";
					}

					if (excludedReason) {
						browseExcluded.push_back(Common::String::format("'%s' (%s)", siblings[i].c_str(), excludedReason));
					}
					// Anything else is a plain Director movie: not browsed
					// any more, and played only if a script asks for it.
				}
				Common::sort(browseExcluded.begin(), browseExcluded.end());

				debug("osmo browse: %d files in '%s': %d HC stack(s) to import, %d excluded",
				      siblings.size(), parentPath.toString('/').c_str(), hcStackPaths.size(), browseExcluded.size());
				for (uint i = 0; i < browseExcluded.size(); ++i)
					debug("osmo browse: excluded %s", browseExcluded[i].c_str());
			} else {
				debug("osmo browse: getChildren failed for parent '%s'", parentPath.toString('/').c_str());
			}
		}

		// "CO.Hard Disk" lives outside "Cosmic Osmo Files" on the CD, so
		// the sibling scan above can miss it. ScummVM only searches
		// archives it has been given, never parent folders, so look it
		// up by name: it is in an archive if the game path is the CD
		// root, if it was copied into "Cosmic Osmo Files" (then the
		// scan above already queued it: dedup below), or if the CD
		// root is set as the game's Extra path, which the core adds
		// to SearchMan before the engine runs.
		// Second, lower-priority pass: a Finder copy of the stack is
		// still the stack, so accept "Copy of CO.Hard Disk" if the
		// exact name is nowhere to be found.
		Common::ArchiveMemberPtr hardDisk;
		Common::Path hardDiskPath;
		const char *hardDiskCandidates[] = { "CO.Hard Disk", "Copy of CO.Hard Disk" };
		for (uint c = 0; c < 2 && !hardDisk; ++c) {
			hardDisk = SearchMan.getMember(Common::Path(hardDiskCandidates[c]));
			if (hardDisk)
				hardDiskPath = hardDisk->getPathInArchive();
		}
		if (hardDisk) {
			bool queued = false;
			for (uint i = 0; i < hcStackPaths.size(); ++i)
				if (hcStackPaths[i] == hardDiskPath)
					queued = true;
			if (!queued)
				hcStackPaths.push_back(hardDiskPath);
			warning("osmo browse: CO.Hard Disk queued from '%s'", hardDiskPath.toString('/').c_str());
		} else {
			warning("osmo browse: CO.Hard Disk not found - copy it into 'Cosmic Osmo Files', or set the game's Extra path (Game Options > Paths) to the folder containing it");
			// warning() is log-only; this is the on-screen version.
			// The stack is required, so quit straight away rather
			// than carrying on without it (error() would also exit,
			// but without unwinding run()). Dialog skipped for
			// fewframesonly, cf. LB::b_alert, so automated runs
			// never block on it.
			if (!debugChannelSet(-1, kDebugFewFramesOnly)) {
				GUI::MessageDialog dialog("CO.Hard Disk was not found.\n\n"
					"Copy it into 'Cosmic Osmo Files' then restart.");
				dialog.runModal();
			}
			return Common::kNoGameDataFoundError;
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
	// Collected by hc_dump_stack_json() while dumping (deduped background
	// bitmaps). Nothing consumes it any more -- browsing uses
	// _hcInterestingCards -- but the dump API takes the array.
	Common::Array<MCHcbmap *> backgrounds;
	for (uint i = 0; i < hcStackPaths.size(); ++i) {
		MCHcstak *stack = nullptr; // owned by _hcStacks from here on
		IO_stat stat = hc_import_buffer(hcStackPaths[i], stack);
		// Print every stack we load: path, result, and the stack's own
		// name, so illegitimate arrivals (e.g. via the Extra path
		// archive, from which only CO.Hard Disk is ever queued) are
		// visible in the log.
		warning("osmo import: '%s' stat=%d stack=%p name='%s'", hcStackPaths[i].toString('/').c_str(), (int)stat, (void *)stack, (stack && stack->name) ? stack->name : "(null)");
		if (stack) {
			_hcStacks.push_back(stack);
			hcStackOkPaths.push_back(hcStackPaths[i]);
			// Dumps run at startup on purpose: the BMP/JSON/aiff dump is
			// our debugging reference for stack contents, even though
			// nothing consumes it while browsing.
			hc_dump_stack_bmaps(stack, hcStackPaths[i], i);
			hc_dump_stack_json(stack, hcStackPaths[i], i, backgrounds);
			hc_populate_interesting(stack, hcStackPaths[i], i, _hcInterestingCards);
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
	debug("osmo hc cards: %u interesting card(s) collected for browsing", _hcInterestingCards.size());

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

	// _browseIndex starts at -1: the first right click (or the intro movie
	// ending) shows card #1, and the advance loop wraps around the cards.
	while (!shouldQuit()) {
		processEvents();

		setCurrentWindow(_stage);
		g_lingo->switchStateFromWindow();
		_inStep = true; // browseAdvance() defers while set (see events.cpp)
		loop = _currentWindow->step();
		_inStep = false;
		_movieEnded = !loop; // consumed by next processEvents() -> browseAdvance()

		if (loop) {
			for (auto &it : _windowList) {
				setCurrentWindow(it);
				g_lingo->switchStateFromWindow();
				_inStep = true;
				_currentWindow->step();
				_inStep = false;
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

	// The stacks lived in _hcStacks for the whole run; the stage window only
	// borrows its current one, so detach it before deleting them. Deliberately
	// no second MCInitialize() here: that reinstalls LiveCode's signal
	// handlers and appeared to hang exit (only SIGKILL got out). And a plain
	// delete crashes after MCFinalize() (MCValueRelease needs the value
	// type registry), so hc_delete_stack() detaches the values first.
	if (_stage)
		_stage->setHCCard(nullptr, nullptr); // clears any borrowed stack/card too
	for (uint i = 0; i < _hcStacks.size(); ++i) {
		hc_delete_stack(_hcStacks[i]);
	}
	_hcStacks.clear();
	_hcInterestingCards.clear(); // card/stack pointers into the stacks just deleted
	_activeStack = nullptr; // ditto: the active card was one of those stacks'
	_activeCard = nullptr;
	hc_reset_quit_signals();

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
