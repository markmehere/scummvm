#include <cxxtest/TestSuite.h>

#include "common/array.h"
#include "common/str.h"
#include "engines/director/hc_exec.h"
#include "engines/director/hc/hcaction-sink.h"
#include "engines/director/hc/hcplay-sink.h"
#include "engines/director/hc/globals-core.h"
#include "engines/director/hc/mcerror.h"

/**
 * Test suite for the HC action statements (go, visual,
 * set cursor/lockmessages/hilite) through the imported OXT
 * executor. A recording fake sink captures calls at the Director
 * boundary; the real sink is in hc_actions.cpp.
 */
class HCActionsTestSuite : public CxxTest::TestSuite {
	struct FakeActionSink : Director::HcActionSink {
		struct GoCall {
			Director::HcGoMode mode;
			Common::String stackName;
			int32_t cardId;
			Common::String cardName;
		};
		struct HiliteCall {
			Director::HcHiliteTargetKind kind;
			Common::String ref;
			bool value;
		};
		struct LocCall {
			Director::HcLocTargetKind kind;
			Common::String ref;
			int32_t x;
			int32_t y;
		};
		struct VisibleCall {
			Director::HcLocTargetKind kind;
			Common::String ref;
			bool value;
		};

		Common::Array<GoCall> gos;
		Common::Array<Director::HcPlayMovieRequest> movies;
		Common::Array<Common::String> visuals;
		Common::Array<int32_t> customCursors;
		int cursorReveals = 0;
		Common::Array<HiliteCall> hilites;
		Common::Array<LocCall> locGets;
		Common::Array<LocCall> locSets;
		Common::Array<VisibleCall> visibleGets;
		Common::Array<VisibleCall> visibleSets;
		int32_t locX = 123;
		int32_t locY = 456;
		Common::String cursor;
		bool lockmessages;
		bool lockrecent;
		bool lockscreen;

		FakeActionSink() : lockmessages(false), lockrecent(false), lockscreen(false) {}

		void reset() {
			idleScript = nullptr;
			goReturn = true;
			gos.clear();
			movies.clear();
			visuals.clear();
			customCursors.clear();
			cursorReveals = 0;
			hilites.clear();
			locGets.clear();
			locSets.clear();
			visibleGets.clear();
			visibleSets.clear();
			buttonCountRequests.clear();
			cardPictureSets.clear();
			fakeCardButtons = 3;
			fakeBgButtons = 2;
			locX = 123;
			locY = 456;
			cursor.clear();
			lockmessages = false;
			lockrecent = false;
			lockscreen = false;
		}

		const char *idleScript = nullptr;
		bool goReturn = true;

		bool goToCard(Director::HcGoMode mode, const Common::String &stackName, int32_t cardId, const Common::String &cardName) override {
			GoCall call;
			call.mode = mode;
			call.stackName = stackName;
			call.cardId = cardId;
			call.cardName = cardName;
			gos.push_back(call);
			// Simulate the real sink: go shows a card and runs its idle.
			if (idleScript && mode == Director::kHcGoThisCard) {
				bool found = false;
				bool saved = goReturn;
				goReturn = false; // the idle handler's own go fails
				Director::hcRunHyperTalkHandler(idleScript, "idle", found);
				goReturn = saved;
			}
			return goReturn;
		}

		bool playMovie(const Director::HcPlayMovieRequest &request) override {
			movies.push_back(request);
			return true;
		}

		void visualEffect(const Common::String &effect) override {
			visuals.push_back(effect);
		}

		void setCursor(const Common::String &c) override {
			cursor = c;
		}

		bool setCustomCursor(int32_t cursorId) override {
			customCursors.push_back(cursorId);
			return true;
		}

		void applyCursor() override {}
		void cursorMouseMoved() override { cursorReveals++; }

		void setLockMessages(bool lock) override {
			lockmessages = lock;
		}

		bool lockMessages() const override {
			return lockmessages;
		}

		void setLockRecent(bool lock) override {
			lockrecent = lock;
		}

		bool lockRecent() const override {
			return lockrecent;
		}

		void lockScreen() override { lockscreen = true; }
		void unlockScreen() override { lockscreen = false; }
		bool screenLocked() const override { return lockscreen; }
		void resetLocks() override { lockscreen = false; lockmessages = false; lockrecent = false; }

		bool getButtonLoc(Director::HcLocTargetKind kind, const Common::String &ref, int32_t &x, int32_t &y) override {
			LocCall call;
			call.kind = kind;
			call.ref = ref;
			call.x = locX;
			call.y = locY;
			locGets.push_back(call);
			x = locX;
			y = locY;
			return true;
		}

		bool setButtonLoc(Director::HcLocTargetKind kind, const Common::String &ref, int32_t x, int32_t y) override {
			LocCall call;
			call.kind = kind;
			call.ref = ref;
			call.x = x;
			call.y = y;
			locSets.push_back(call);
			return true;
		}

		bool getButtonVisible(Director::HcLocTargetKind kind, const Common::String &ref, bool &visible) override {
			// Last set for this target wins; buttons start visible.
			visible = true;
			for (int i = (int)visibleSets.size() - 1; i >= 0; --i) {
				if (visibleSets[i].kind == kind && visibleSets[i].ref == ref) {
					visible = visibleSets[i].value;
					break;
				}
			}
			VisibleCall call;
			call.kind = kind;
			call.ref = ref;
			call.value = visible;
			visibleGets.push_back(call);
			return true;
		}

		bool setButtonVisible(Director::HcLocTargetKind kind, const Common::String &ref, bool visible) override {
			if (kind == Director::kHcLocTargetCardWindow)
				return false; // mirror the real sink: no button there
			VisibleCall call;
			call.kind = kind;
			call.ref = ref;
			call.value = visible;
			visibleSets.push_back(call);
			return true;
		}

		Common::Array<bool> buttonCountRequests;
		uint32_t fakeCardButtons = 3;
		uint32_t fakeBgButtons = 2;

		bool getButtonCount(bool background, uint32_t &count) override {
			buttonCountRequests.push_back(background);
			count = background ? fakeBgButtons : fakeCardButtons;
			return true;
		}

		Common::Array<bool> cardPictureSets;

		bool setCardPictureVisible(bool visible) override {
			cardPictureSets.push_back(visible);
			return true;
		}

		bool setHilite(Director::HcHiliteTargetKind kind, const Common::String &ref, bool value) override {
			HiliteCall call;
			call.kind = kind;
			call.ref = ref;
			call.value = value;
			hilites.push_back(call);
			return true;
		}
	};

	struct FakePlaySink : Director::HcPlaySink {
		bool enqueue(const Director::HcPlayRequest &) override { return true; }
		void stop() override {}
		Common::String currentSound() const override { return "done"; }
	};

	FakeActionSink _sink;
	FakePlaySink _playSink;

public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void setUp() override {
		_sink.reset();
		Director::hcSetActionSink(&_sink);
		Director::hcSetPlaySink(&_playSink);
	}

	void test_nestedIdleErrorDoesNotPoisonOuter() {
		// Real sink runs onIdle after a go; an error there must not
		// abort the outer handler's next statement.
		_sink.idleScript = "on idle\n"
			"  go to card id 999999\n"
			"end idle";
		const char *scriptText = "on mouseUp\n"
			"  global COversion, OUT\n"
			"  go to this card\n"
			"  if COversion is \"11\" then put \"eleven\" into OUT\n"
			"  else put \"other\" into OUT\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);

		Common::String out;
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("other"));
	}

	void test_preIfLinesThenUnsetGlobalIf() {
		const char *scriptText = "on mouseUp\n"
			"  global moviePath, COversion, OUT\n"
			"  put moviePath & \"HowDo?\" into movie\n"
			"  play stop\n"
			"  set the cursor to none\n"
			"  visual dissolve very fast\n"
			"  go to this card\n"
			"  if COversion is \"11\" then put \"eleven\" into OUT\n"
			"  else put \"other\" into OUT\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);

		Common::String out;
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("other"));

		// The inner idle error must not leak into the shared error
		// buffer: a later outer failure would otherwise be
		// misattributed to the idle script's error and line.
		MCStringRef t_err = nullptr;
		Common::String t_eerr;
		if (MCeerror && MCeerror->copyasstringref(t_err) && t_err) { t_eerr = MCStringGetCString(t_err); MCValueRelease(t_err); }
		TS_ASSERT_EQUALS(t_eerr, Common::String(""));
	}

	void test_carrotsMouseUp() {
		// The reported in-game failure: handler prints, never goes.
		const char *scriptText = "on mouseUp\n"
			"  play stop\n"
			"  set cursor to none\n"
			"  global carrotFall\n"
			"  lock screen\n"
			"  go to card id 13468 of stack \"CO.8\"\n"
			"  if carrotFall is true then\n"
			"    set loc of bg button id 4 to 80,100\n"
			"    hide bg button id 5\n"
			"    show card picture\n"
			"    show background button paint\n"
			"  end if\n"
			"  unlock screen with dissolve\n"
			"  wait while the mouseclick\n"
			"  set cursor to hand\n"
			"end mouseUp";
		bool found = false;
		// Execution currently stops at the stubbed `wait` near the end
		// (after the go), so only the navigation is asserted here.
		Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found);
		TS_ASSERT(found);
		TS_ASSERT_EQUALS(_sink.gos.size(), 1u);
		if (_sink.gos.size() != 1)
			return;
		TS_ASSERT_EQUALS(_sink.gos[0].cardId, 13468);
		TS_ASSERT_EQUALS(_sink.gos[0].stackName, Common::String("CO.8"));
	}

	void test_mouseUpShortIdOfThisCard() {
		// Regression: `the short id of this card` used to throw
		// (object resolution is stubbed), aborting the handler on
		// its first line so neither go fired. The current card id
		// is recorded by dispatch (hcSetCurrentCardId).
		Director::hcSetCurrentCardId(11877);
		const char *scriptText = "on mouseUp\n"
			"  if the short id of this card is 11877 then\n"
			"    visual barn door close\n"
			"    go to card id 15095\n"
			"    play stop\n"
			"    play CloseCabinet\n"
			"  end if\n"
			"  visual scroll right\n"
			"  go to card id 13599\n"
			"  wait while the mouseclick\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);
		Director::hcSetCurrentCardId(0);

		TS_ASSERT_EQUALS(_sink.gos.size(), 2u);
		if (_sink.gos.size() != 2)
			return;
		TS_ASSERT_EQUALS(_sink.gos[0].cardId, 15095);
		TS_ASSERT_EQUALS(_sink.gos[1].cardId, 13599);
	}

	void test_goCardId() {
		const char *scriptText = "go to card id 14561\n"
			"go to card id 18601 of stack \"CO.1\"";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.gos.size(), 2u);
		TS_ASSERT_EQUALS(_sink.gos[0].mode, Director::kHcGoCardId);
		TS_ASSERT_EQUALS(_sink.gos[0].cardId, 14561);
		TS_ASSERT(_sink.gos[0].stackName.empty());
		TS_ASSERT_EQUALS(_sink.gos[1].cardId, 18601);
		TS_ASSERT_EQUALS(_sink.gos[1].stackName, Common::String("CO.1"));
	}

	void test_goSyntaxMatrix() {
		// Every form HyperCard accepts for the same destinations.
		struct GoCase {
			const char *script;
			Director::HcGoMode mode;
			int32_t cardId;
			const char *stackName;
		};
		const GoCase cases[] = {
			{"go to card id 1283 from stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go card id 1283 of stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go card id 1283", Director::kHcGoCardId, 1283, ""},
			{"go to card id 1283", Director::kHcGoCardId, 1283, ""},
			{"go to card id 1283 in stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go to card id 1283 of stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go cd id 1283 of stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go to cd id 1283 of stack \"CO.2\"", Director::kHcGoCardId, 1283, "CO.2"},
			{"go next", Director::kHcGoNextCard, 0, ""},
			{"go to next card", Director::kHcGoNextCard, 0, ""},
			{"go prev", Director::kHcGoPrevCard, 0, ""},
			{"go previous", Director::kHcGoPrevCard, 0, ""},
			{"go to previous card", Director::kHcGoPrevCard, 0, ""},
			{"go back", Director::kHcGoBack, 0, ""},
			{"go backward", Director::kHcGoBack, 0, ""},
			{"go first", Director::kHcGoFirstCard, 0, ""},
			{"go last", Director::kHcGoLastCard, 0, ""},
		};
		for (uint i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
			_sink.reset();
			// On failure hcRunHyperTalkScript prints the script and error to stderr.
			TS_ASSERT(Director::hcRunHyperTalkScript(cases[i].script));
			TS_ASSERT_EQUALS(_sink.gos.size(), 1u);
			if (_sink.gos.size() != 1)
				continue;
			TS_ASSERT_EQUALS(_sink.gos[0].mode, cases[i].mode);
			TS_ASSERT_EQUALS(_sink.gos[0].cardId, cases[i].cardId);
			TS_ASSERT_EQUALS(_sink.gos[0].stackName, Common::String(cases[i].stackName));
		}
	}

	void test_goThisCard() {
		TS_ASSERT(Director::hcRunHyperTalkScript("go to this card"));
		TS_ASSERT_EQUALS(_sink.gos.size(), 1u);
		TS_ASSERT_EQUALS(_sink.gos[0].mode, Director::kHcGoThisCard);
	}

	void test_playMovieSimple() {
		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie \"Dice\", movienoclear"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 1u);
		TS_ASSERT_EQUALS(_sink.movies[0].movie, Common::String("Dice"));
		TS_ASSERT(_sink.movies[0].noClear);
		TS_ASSERT(!_sink.movies[0].preloadOnly);
		// Blocking is the real sink's job (see hc_actions.cpp);
		// the request defaults to it: neither background nor click.
		TS_ASSERT(!_sink.movies[0].background);
		TS_ASSERT(!_sink.movies[0].clickBlocking);
	}

	void test_playMoviePreloadThenPlay() {
		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie \"Dice\", moviepreload"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 1u);
		TS_ASSERT(_sink.movies[0].preloadOnly);
		TS_ASSERT_EQUALS(_sink.movies[0].movie, Common::String("Dice"));

		// A later, nameless playMovie uses the preloaded name, even
		// from a different script run (preload is not immediate-only).
		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie movienoclear, movienoupdate, movietempo, 10"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 2u);
		TS_ASSERT_EQUALS(_sink.movies[1].movie, Common::String("Dice"));
		TS_ASSERT(_sink.movies[1].persistAfterFinish);
		TS_ASSERT(_sink.movies[1].hasTempo);
		TS_ASSERT_EQUALS(_sink.movies[1].tempo, 10.0);
	}

	void test_playMovieTempoAndRange() {
		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie \"osmoscope\", movienoclear, movienoupdate, movietempo, 12, movierange, 5, 8"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 1u);
		const Director::HcPlayMovieRequest &req = _sink.movies[0];
		TS_ASSERT_EQUALS(req.movie, Common::String("osmoscope"));
		TS_ASSERT(req.hasTempo);
		TS_ASSERT_EQUALS(req.tempo, 12.0);
		TS_ASSERT(req.hasRange);
		TS_ASSERT_EQUALS(req.rangeStart, 5);
		TS_ASSERT_EQUALS(req.rangeEnd, 8);
		TS_ASSERT(req.persistAfterFinish);
	}

	void test_playMovieLocationAndSoundOptions() {
		const char *scriptText = "global X, Y\n"
			"put 40 into X\n"
			"put 49 into Y\n"
			"playMovie \"tinyship\", movienoclear, movierange, 78, 121, movienosound\n"
			"playMovie movienoclear, movienoUpdate, movierange, 2, r, movielocation, x - 5, 49";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT(_sink.movies.size() >= 1u);
		TS_ASSERT_EQUALS(_sink.movies[0].movie, Common::String("tinyship"));
		TS_ASSERT(_sink.movies[0].noSound);
		TS_ASSERT_EQUALS(_sink.movies[0].rangeStart, 78);
		TS_ASSERT_EQUALS(_sink.movies[0].rangeEnd, 121);
	}

	void test_playMovieLocationWithPreload() {
		const char *scriptText = "global x, y\n"
			"put 40 into x\n"
			"put 49 into y\n"
			"playMovie \"locmovie\", moviepreload\n"
			"playMovie movienoclear, movienoUpdate, movierange, 2, r, movielocation, x - 5, 49, moviebackground";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT_EQUALS(_sink.movies.size(), 2u);
		const Director::HcPlayMovieRequest &req = _sink.movies[1];
		TS_ASSERT_EQUALS(req.movie, Common::String("locmovie"));
		TS_ASSERT(req.hasRange);
		TS_ASSERT_EQUALS(req.rangeStart, 2);
		TS_ASSERT_EQUALS(req.rangeEnd, -1);
		TS_ASSERT(req.hasLocation);
		TS_ASSERT_EQUALS(req.locX, 35);
		TS_ASSERT_EQUALS(req.locY, 49);
		TS_ASSERT(req.background);
	}

	void test_playMovieLampAndStop() {
		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie \"Lamp\", movienoclear"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 1u);
		TS_ASSERT(!_sink.movies[0].noClear); // the Lamp exception

		TS_ASSERT(Director::hcRunHyperTalkScript("playMovie movieclose"));
		TS_ASSERT_EQUALS(_sink.movies.size(), 2u);
		TS_ASSERT(_sink.movies[1].stopMovie);
	}

	void test_playMovieClickBlocking() {
		const char *scriptText = "playMovie \"clickmovie\", moviepreload\n"
			"playMovie movienoclear, movieclick, movierange, 1, 6";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT_EQUALS(_sink.movies.size(), 2u);
		TS_ASSERT(_sink.movies[1].clickBlocking);
		TS_ASSERT_EQUALS(_sink.movies[1].movie, Common::String("clickmovie"));
		TS_ASSERT_EQUALS(_sink.movies[1].rangeEnd, 6);
	}

	void test_lockScreen() {
		// Statements: lock, read the property, unlock with an effect
		// (the effect reaches the visual sink, as a visual statement).
		const char *scriptText = "on mouseUp\n"
			"  global OUT\n"
			"  lock screen\n"
			"  put the lockScreen into OUT\n"
			"  unlock screen with dissolve fast\n"
			"  put the lockScreen into OUT\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);
		Common::String out;
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("false"));
		TS_ASSERT(!_sink.screenLocked());
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
		if (_sink.visuals.size())
			TS_ASSERT_EQUALS(_sink.visuals[0], Common::String("dissolve fast"));

		// Property mish-mash: set lockscreen true, unlock by statement.
		// (global OUT must be redeclared: a handlerless script otherwise
		// writes a local and the global keeps its previous value.)
		TS_ASSERT(Director::hcRunHyperTalkScript("global OUT\n"
			"set lockscreen to true\n"
			"put the lockScreen into OUT"));
		TS_ASSERT(_sink.screenLocked());
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("true"));
		TS_ASSERT(Director::hcRunHyperTalkScript("unlock screen"));
		TS_ASSERT(!_sink.screenLocked());
	}

	void test_xmemoryNoOp() {
		// HyperCard XCMD relied on by Osmo scripts (76 calls, all
		// bare `xmemory(1)`): a deliberate no-op, so the statement
		// after it must still run.
		TS_ASSERT(Director::hcRunHyperTalkScript("xmemory(1)\nvisual dissolve"));
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
		if (_sink.visuals.size() == 1)
			TS_ASSERT_EQUALS(_sink.visuals[0], Common::String("dissolve"));

		// The conditional form seen in the dump:
		// `if ... then xmemory(1)` on one line.
		_sink.reset();
		TS_ASSERT(Director::hcRunHyperTalkScript("if true then xmemory(1)\nvisual dissolve"));
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
	}

	void test_lockMessagesAndRecentProperties() {
		// Both properties set, then read back through `the ...`.
		const char *scriptText = "on mouseUp\n"
			"  global OUTM, OUTR\n"
			"  set lockmessages to true\n"
			"  set lockrecent to true\n"
			"  put the lockmessages into OUTM\n"
			"  put the lockrecent into OUTR\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);
		TS_ASSERT(_sink.lockmessages);
		TS_ASSERT(_sink.lockrecent);
		Common::String out;
		TS_ASSERT(Director::hcGetGlobalString("OUTM", out));
		TS_ASSERT_EQUALS(out, Common::String("true"));
		TS_ASSERT(Director::hcGetGlobalString("OUTR", out));
		TS_ASSERT_EQUALS(out, Common::String("true"));

		// Cleared again by properties and by the unlock commands.
		TS_ASSERT(Director::hcRunHyperTalkScript("global OUTM, OUTR\n"
			"set lockmessages to false\n"
			"unlock recent\n"
			"put the lockmessages into OUTM\n"
			"put the lockrecent into OUTR"));
		TS_ASSERT(!_sink.lockmessages);
		TS_ASSERT(!_sink.lockrecent);
		TS_ASSERT(Director::hcGetGlobalString("OUTM", out));
		TS_ASSERT_EQUALS(out, Common::String("false"));
		TS_ASSERT(Director::hcGetGlobalString("OUTR", out));
		TS_ASSERT_EQUALS(out, Common::String("false"));
	}

	void test_lockMessagesAndRecentCommands() {
		// The full lock/unlock snippet as scripts spell it, in both
		// forms; the statement after it must still run.
		const char *scriptText = "on mouseUp\n"
			"  set lockmessages to true\n"
			"  set lockrecent to true\n"
			"  lock messages\n"
			"  lock recent\n"
			"  set lockmessages to false\n"
			"  set lockrecent to false\n"
			"  unlock messages\n"
			"  unlock recent\n"
			"  visual dissolve\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);
		TS_ASSERT(!_sink.lockmessages);
		TS_ASSERT(!_sink.lockrecent);
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
	}

	void test_xCursor() {
		// Osmo's xCursor XCMD, both spellings; the statement after
		// it must still run.
		TS_ASSERT(Director::hcRunHyperTalkScript("xCursor 18335\nvisual dissolve"));
		TS_ASSERT_EQUALS(_sink.customCursors.size(), 1u);
		if (_sink.customCursors.size() == 1)
			TS_ASSERT_EQUALS(_sink.customCursors[0], 18335);
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);

		_sink.reset();
		TS_ASSERT(Director::hcRunHyperTalkScript("xCursor(6069)"));
		TS_ASSERT_EQUALS(_sink.customCursors.size(), 1u);
		if (_sink.customCursors.size() == 1)
			TS_ASSERT_EQUALS(_sink.customCursors[0], 6069);
	}

	void test_cursorConstants() {
		// OXT evaluates cursor names to integer constants (the
		// real sink maps them back: hand=28, arrow=29, ibeam=9).
		TS_ASSERT(Director::hcRunHyperTalkScript("set cursor to hand"));
		TS_ASSERT_EQUALS(_sink.cursor, Common::String("28"));
		_sink.reset();
		TS_ASSERT(Director::hcRunHyperTalkScript("set cursor to arrow"));
		TS_ASSERT_EQUALS(_sink.cursor, Common::String("29"));
		_sink.reset();
		TS_ASSERT(Director::hcRunHyperTalkScript("set cursor to ibeam"));
		TS_ASSERT_EQUALS(_sink.cursor, Common::String("9"));
	}

	void test_putLocOfBgButton() {
		// Regression (the silent carrotLoc scare):
		// `put loc of bg button carrot into X` -- property chunk
		// with no leading "the" -- used to fail the whole handler
		// parse (trimmed MCProperty::parse gated the target on
		// `the`), so the handler vanished: not found, no error,
		// no go. It must parse, be found, and now actually run:
		// the sink answers the loc, and the following statement
		// runs. The bare name `carrot` arrives as a name ref.
		const char *getScripts[] = {
			"on mouseUp\n  global CARROTLOC\n  put loc of bg button carrot into CARROTLOC\n  set cursor to CARROTLOC\n  visual dissolve\nend mouseUp",
			"on mouseUp\n  global CARROTLOC\n  put the loc of bg button carrot into CARROTLOC\n  set cursor to CARROTLOC\n  visual dissolve\nend mouseUp",
		};
		for (uint i = 0; i < ARRAYSIZE(getScripts); ++i) {
			_sink.reset();
			bool found = false;
			bool ok = Director::hcRunHyperTalkHandler(getScripts[i], "mouseUp", found);
			TS_ASSERT(found);
			TS_ASSERT(ok);
			TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
			TS_ASSERT_EQUALS(_sink.locGets.size(), 1u);
			if (_sink.locGets.size() == 1) {
				TS_ASSERT_EQUALS(_sink.locGets[0].kind, Director::kHcLocTargetBgButtonName);
				TS_ASSERT_EQUALS(_sink.locGets[0].ref, Common::String("carrot"));
			}
			// The "x,y" string the sink answered reached the variable.
			TS_ASSERT_EQUALS(_sink.cursor, Common::String("123,456"));
		}

		_sink.reset();
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(
			"on mouseUp\n  global CARROTLOC\n  set loc of bg button carrot to 80,100\n  visual dissolve\nend mouseUp", "mouseUp", found));
		TS_ASSERT(found);
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
		TS_ASSERT_EQUALS(_sink.locSets.size(), 1u);
		if (_sink.locSets.size() == 1) {
			TS_ASSERT_EQUALS(_sink.locSets[0].kind, Director::kHcLocTargetBgButtonName);
			TS_ASSERT_EQUALS(_sink.locSets[0].ref, Common::String("carrot"));
			TS_ASSERT_EQUALS(_sink.locSets[0].x, 80);
			TS_ASSERT_EQUALS(_sink.locSets[0].y, 100);
		}
	}

	void test_locForms() {
		// The forms the Cosmic Osmo dumps use: card/bg by number,
		// by id (literal and via variable) and by name (bare,
		// quoted, and through a variable holding a point), plus
		// me/the target and the card window save/restore pair.
		TS_ASSERT(Director::hcRunHyperTalkScript("set loc of card button 2 to 434,323"));
		TS_ASSERT(Director::hcRunHyperTalkScript("put \"434,323\" into xy\nset loc of background button tape to xy"));
		TS_ASSERT(Director::hcRunHyperTalkScript("set loc of background button \"piano\" to 434,323"));
		TS_ASSERT(Director::hcRunHyperTalkScript("put 4242 into bid\nset loc of bg button id bid to 1,2"));
		TS_ASSERT(Director::hcRunHyperTalkScript("set loc of the target to 10,20"));
		TS_ASSERT(Director::hcRunHyperTalkScript("put the loc of card window into W"));
		TS_ASSERT(Director::hcRunHyperTalkScript("set loc of card window to 5,6"));

		TS_ASSERT_EQUALS(_sink.locSets.size(), 6u);
		if (_sink.locSets.size() != 6)
			return;
		TS_ASSERT_EQUALS(_sink.locSets[0].kind, Director::kHcLocTargetCardButtonNumber);
		TS_ASSERT_EQUALS(_sink.locSets[0].ref, Common::String("2"));
		TS_ASSERT_EQUALS(_sink.locSets[0].x, 434);
		TS_ASSERT_EQUALS(_sink.locSets[0].y, 323);
		TS_ASSERT_EQUALS(_sink.locSets[1].kind, Director::kHcLocTargetBgButtonName);
		TS_ASSERT_EQUALS(_sink.locSets[1].ref, Common::String("tape"));
		TS_ASSERT_EQUALS(_sink.locSets[2].kind, Director::kHcLocTargetBgButtonName);
		TS_ASSERT_EQUALS(_sink.locSets[2].ref, Common::String("piano"));
		TS_ASSERT_EQUALS(_sink.locSets[3].kind, Director::kHcLocTargetBgButtonId);
		TS_ASSERT_EQUALS(_sink.locSets[3].ref, Common::String("4242"));
		TS_ASSERT_EQUALS(_sink.locSets[3].x, 1);
		TS_ASSERT_EQUALS(_sink.locSets[3].y, 2);
		TS_ASSERT_EQUALS(_sink.locSets[4].kind, Director::kHcLocTargetMe);
		TS_ASSERT_EQUALS(_sink.locSets[5].kind, Director::kHcLocTargetCardWindow);
		TS_ASSERT_EQUALS(_sink.locSets[5].x, 5);
		TS_ASSERT_EQUALS(_sink.locSets[5].y, 6);
		TS_ASSERT_EQUALS(_sink.locGets.size(), 1u);
		if (_sink.locGets.size() == 1)
			TS_ASSERT_EQUALS(_sink.locGets[0].kind, Director::kHcLocTargetCardWindow);
	}

	void test_showHideButtons() {
		// The dump forms: card/bg by quoted name, bare name, id
		// and number (loop variable), `at <point>` (which sets the
		// loc first, per the reference exec), and the target.
		TS_ASSERT(Director::hcRunHyperTalkScript("show card button \"Xmark\""));
		TS_ASSERT(Director::hcRunHyperTalkScript("hide background button \"paint\""));
		TS_ASSERT(Director::hcRunHyperTalkScript("show button eraser"));
		TS_ASSERT(Director::hcRunHyperTalkScript("hide card button id 2"));
		TS_ASSERT(Director::hcRunHyperTalkScript("hide bkgnd button id 3"));
		TS_ASSERT(Director::hcRunHyperTalkScript("show card button bug1"));
		{
			bool found = false;
			TS_ASSERT(Director::hcRunHyperTalkHandler(
				"on mouseUp\n  get \"10,20\"\n  show card button bug1 at it\nend mouseUp", "mouseUp", found));
			TS_ASSERT(found);
		}
		TS_ASSERT(Director::hcRunHyperTalkScript("repeat with x = 1 to 2\n  hide card button x\nend repeat"));
		TS_ASSERT(Director::hcRunHyperTalkScript("hide the target"));

		TS_ASSERT_EQUALS(_sink.visibleSets.size(), 10u);
		if (_sink.visibleSets.size() != 10)
			return;
		TS_ASSERT_EQUALS(_sink.visibleSets[0].kind, Director::kHcLocTargetCardButtonName);
		TS_ASSERT_EQUALS(_sink.visibleSets[0].ref, Common::String("Xmark"));
		TS_ASSERT(_sink.visibleSets[0].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[1].kind, Director::kHcLocTargetBgButtonName);
		TS_ASSERT_EQUALS(_sink.visibleSets[1].ref, Common::String("paint"));
		TS_ASSERT(!_sink.visibleSets[1].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[2].kind, Director::kHcLocTargetCardButtonName);
		TS_ASSERT_EQUALS(_sink.visibleSets[2].ref, Common::String("eraser"));
		TS_ASSERT(_sink.visibleSets[2].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[3].kind, Director::kHcLocTargetCardButtonId);
		TS_ASSERT_EQUALS(_sink.visibleSets[3].ref, Common::String("2"));
		TS_ASSERT(!_sink.visibleSets[3].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[4].kind, Director::kHcLocTargetBgButtonId);
		TS_ASSERT_EQUALS(_sink.visibleSets[4].ref, Common::String("3"));
		TS_ASSERT(!_sink.visibleSets[4].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[5].kind, Director::kHcLocTargetCardButtonName);
		TS_ASSERT_EQUALS(_sink.visibleSets[5].ref, Common::String("bug1"));
		TS_ASSERT(_sink.visibleSets[5].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[6].kind, Director::kHcLocTargetCardButtonName);
		TS_ASSERT_EQUALS(_sink.visibleSets[6].ref, Common::String("bug1"));
		TS_ASSERT(_sink.visibleSets[6].value);
		TS_ASSERT_EQUALS(_sink.visibleSets[7].ref, Common::String("1"));
		TS_ASSERT_EQUALS(_sink.visibleSets[8].ref, Common::String("2"));
		TS_ASSERT_EQUALS(_sink.visibleSets[9].kind, Director::kHcLocTargetMe);
		TS_ASSERT(!_sink.visibleSets[9].value);
		// `at it` moved bug1 to the point before showing it.
		TS_ASSERT_EQUALS(_sink.locSets.size(), 1u);
		if (_sink.locSets.size() == 1) {
			TS_ASSERT_EQUALS(_sink.locSets[0].kind, Director::kHcLocTargetCardButtonName);
			TS_ASSERT_EQUALS(_sink.locSets[0].ref, Common::String("bug1"));
			TS_ASSERT_EQUALS(_sink.locSets[0].x, 10);
			TS_ASSERT_EQUALS(_sink.locSets[0].y, 20);
		}
	}

	void test_numberOfButtonsShowHide() {
		// The dump idiom: sweep every card (or bg) button.
		TS_ASSERT(Director::hcRunHyperTalkScript(
			"repeat with x = 1 to the number of buttons\n"
			"  show card button x\n"
			"end repeat\n"
			"repeat with y = 1 to the number of bg buttons\n"
			"  hide bg button y\n"
			"end repeat"));
		TS_ASSERT_EQUALS(_sink.buttonCountRequests.size(), 2u);
		if (_sink.buttonCountRequests.size() == 2) {
			TS_ASSERT(!_sink.buttonCountRequests[0]);
			TS_ASSERT(_sink.buttonCountRequests[1]);
		}
		TS_ASSERT_EQUALS(_sink.visibleSets.size(), 5u);
		if (_sink.visibleSets.size() != 5)
			return;
		for (uint i = 0; i < 3; ++i) {
			TS_ASSERT_EQUALS(_sink.visibleSets[i].kind, Director::kHcLocTargetCardButtonNumber);
			TS_ASSERT_EQUALS(_sink.visibleSets[i].ref, Common::String::format("%u", i + 1));
			TS_ASSERT(_sink.visibleSets[i].value);
		}
		for (uint i = 0; i < 2; ++i) {
			TS_ASSERT_EQUALS(_sink.visibleSets[3 + i].kind, Director::kHcLocTargetBgButtonNumber);
			TS_ASSERT_EQUALS(_sink.visibleSets[3 + i].ref, Common::String::format("%u", i + 1));
			TS_ASSERT(!_sink.visibleSets[3 + i].value);
		}
	}

	void test_visibleProperty() {
		// `visible of` / `set the visible of`: the same atts bit
		// show/hide toggle, including the dump's toggle idiom.
		TS_ASSERT(Director::hcRunHyperTalkScript(
			"global OUT\n"
			"hide card button 2\n"
			"put the visible of card button 2 into OUT"));
		Common::String out;
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("false"));

		TS_ASSERT(Director::hcRunHyperTalkScript(
			"global OUT\n"
			"set the visible of bg button \"exit\" to not the visible of bg button \"exit\"\n"
			"put the visible of bg button \"exit\" into OUT"));
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(out, Common::String("false"));

		TS_ASSERT_EQUALS(_sink.visibleGets.size(), 3u);
		TS_ASSERT_EQUALS(_sink.visibleSets.size(), 2u);
		if (_sink.visibleSets.size() == 2) {
			TS_ASSERT_EQUALS(_sink.visibleSets[1].kind, Director::kHcLocTargetBgButtonName);
			TS_ASSERT_EQUALS(_sink.visibleSets[1].ref, Common::String("exit"));
			TS_ASSERT(!_sink.visibleSets[1].value);
		}
	}

	void test_showHideCardPicture() {
		TS_ASSERT(Director::hcRunHyperTalkScript("hide card picture"));
		TS_ASSERT(Director::hcRunHyperTalkScript("show card picture"));
		// The dump pattern: go, then set the new card's picture
		// visibility from script state, all under lock screen.
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(
			"on mouseUp\n"
			"  lock screen\n"
			"  go to card id 7528\n"
			"  hide card picture\n"
			"  unlock screen\n"
			"end mouseUp", "mouseUp", found));
		TS_ASSERT(found);
		// Background picture is not wired up: loud stub, no record.
		TS_ASSERT(!Director::hcRunHyperTalkScript("show background picture"));

		TS_ASSERT_EQUALS(_sink.cardPictureSets.size(), 3u);
		if (_sink.cardPictureSets.size() == 3) {
			TS_ASSERT(!_sink.cardPictureSets[0]);
			TS_ASSERT(_sink.cardPictureSets[1]);
			TS_ASSERT(!_sink.cardPictureSets[2]);
		}
	}

	void test_visual() {
		TS_ASSERT(Director::hcRunHyperTalkScript("visual dissolve very fast to white"));
		TS_ASSERT_EQUALS(_sink.visuals.size(), 1u);
		TS_ASSERT_EQUALS(_sink.visuals[0], Common::String("dissolve very fast to white"));
	}

	void test_setCursorAndLockMessages() {
		const char *scriptText = "set cursor to none\n"
			"set lockmessages to true";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		// OXT evaluates the `none` constant to integer 0.
		TS_ASSERT_EQUALS(_sink.cursor, Common::String("0"));
		TS_ASSERT(_sink.lockmessages);
	}

	void test_setHilite() {
		const char *scriptText = "global X\n"
			"repeat with x = 3 to 4\n"
			"  set hilite of bg button x to false\n"
			"end repeat\n"
			"set hilite of me to true";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.hilites.size(), 3u);
		TS_ASSERT_EQUALS(_sink.hilites[0].kind, Director::kHcHiliteBgButtonNumber);
		TS_ASSERT_EQUALS(_sink.hilites[0].ref, Common::String("3"));
		TS_ASSERT(!_sink.hilites[0].value);
		TS_ASSERT_EQUALS(_sink.hilites[1].ref, Common::String("4"));
		TS_ASSERT_EQUALS(_sink.hilites[2].kind, Director::kHcHiliteMe);
		TS_ASSERT(_sink.hilites[2].value);
	}
};
