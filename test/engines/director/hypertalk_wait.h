#include <cxxtest/TestSuite.h>

#include "common/array.h"
#include "common/str.h"
#include "engines/director/hc_exec.h"
#include "engines/director/hc/hcplay-sink.h"
#include "engines/director/hc/hcwait-sink.h"

/**
 * Test suite for the HyperTalk `wait` statement through the imported
 * OXT executor. A recording fake wait sink stands in for the Director
 * pump (engines/director/hc_wait.cpp): each wait() call is one pump
 * slice, and the fake advances the mouse-button / sound state the
 * waited-on condition reads, so no test can spin. Pump counts are
 * asserted and the fake aborts after a hard bound.
 */
class HyperTalkWaitTestSuite : public CxxTest::TestSuite {
	struct FakePlaySink : Director::HcPlaySink {
		Common::String current;

		bool enqueue(const Director::HcPlayRequest &request) override {
			current = request.sound;
			return true;
		}
		void stop() override { current.clear(); }
		Common::String currentSound() const override {
			return current.empty() ? "done" : current;
		}
	};

	struct FakeWaitSink : Director::HcWaitSink {
		Common::Array<double> waits; // one entry per wait() slice, seconds
		bool buttonDown;
		int pumpsUntilButtonUp;   // -1 = never
		int pumpsUntilButtonDown; // -1 = never
		int pumpsUntilAbort;      // -1 = never; reaching it returns abort
		FakePlaySink *playSink;
		int pumpsUntilSoundDone; // -1 = never

		FakeWaitSink() { reset(); }

		void reset() {
			waits.clear();
			buttonDown = false;
			pumpsUntilButtonUp = -1;
			pumpsUntilButtonDown = -1;
			pumpsUntilAbort = -1;
			playSink = nullptr;
			pumpsUntilSoundDone = -1;
		}

		int pumpCount() const { return (int)waits.size(); }

		bool wait(double duration, bool dispatch, bool anyevent) override {
			(void)dispatch;
			(void)anyevent;
			waits.push_back(duration);
			int n = pumpCount();
			if (pumpsUntilAbort >= 0 && n >= pumpsUntilAbort)
				return true;
			if (pumpsUntilButtonUp >= 0 && n >= pumpsUntilButtonUp)
				buttonDown = false;
			if (pumpsUntilButtonDown >= 0 && n >= pumpsUntilButtonDown)
				buttonDown = true;
			if (playSink && pumpsUntilSoundDone >= 0 && n >= pumpsUntilSoundDone)
				playSink->current.clear();
			if (n > 1000)
				return true; // hard bound: a bug must fail, never hang
			return false;
		}

		bool mouseButtonDown() const override { return buttonDown; }
		void setMouseButtonDown(bool down) override { buttonDown = down; }
	};

	FakePlaySink _playSink;
	FakeWaitSink _waitSink;

public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void setUp() override {
		_playSink.current.clear();
		_waitSink.reset();
		_waitSink.playSink = &_playSink;
		Director::hcSetPlaySink(&_playSink);
		Director::hcSetWaitSink(&_waitSink);
	}

	void test_waitForDurations() {
		// Units convert to seconds at the ExecWaitFor boundary:
		// bare numbers and ticks are 1/60s, seconds are seconds,
		// milliseconds are 1/1000s.
		const char *scriptText = "wait 30 ticks\n"
			"wait 10\n"
			"wait 2 seconds\n"
			"wait 500 milliseconds\n"
			"global MUSIC\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_waitSink.waits.size(), 4u);
		if (_waitSink.waits.size() != 4)
			return;
		TS_ASSERT_DELTA(_waitSink.waits[0], 0.5, 0.001);
		TS_ASSERT_DELTA(_waitSink.waits[1], 10.0 / 60.0, 0.001);
		TS_ASSERT_DELTA(_waitSink.waits[2], 2.0, 0.001);
		TS_ASSERT_DELTA(_waitSink.waits[3], 0.5, 0.001);

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_waitWhileTheMouseClick() {
		_waitSink.buttonDown = true;
		_waitSink.pumpsUntilButtonUp = 3;
		const char *scriptText = "global MUSIC\n"
			"put \"before\" into MUSIC\n"
			"wait while the mouseclick\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		// One WAIT_INTERVAL slice per still-down evaluation.
		TS_ASSERT_EQUALS(_waitSink.pumpCount(), 3);
		for (uint i = 0; i < _waitSink.waits.size(); ++i)
			TS_ASSERT_DELTA(_waitSink.waits[i], 0.25, 0.001);

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_waitUntilTheMouseIsUp() {
		_waitSink.buttonDown = true;
		_waitSink.pumpsUntilButtonUp = 2;
		const char *scriptText = "global MUSIC\n"
			"wait until the mouse is up\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT_EQUALS(_waitSink.pumpCount(), 2);

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_waitUntilTheMouseIsDown() {
		_waitSink.buttonDown = false;
		_waitSink.pumpsUntilButtonDown = 2;
		const char *scriptText = "global MUSIC\n"
			"wait until the mouse is down\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT_EQUALS(_waitSink.pumpCount(), 2);

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_waitUntilTheSoundIsDone() {
		_waitSink.pumpsUntilSoundDone = 3;
		const char *scriptText = "global MUSIC\n"
			"play boing\n"
			"wait until the sound is \"done\"\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT_EQUALS(_waitSink.pumpCount(), 3);
		TS_ASSERT_EQUALS(_playSink.currentSound(), Common::String("done"));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_theMouseAndMouseClick() {
		const char *scriptText = "global MUSIC, STATE\n"
			"if the mouseclick then put \"down\" into STATE\n"
			"if not the mouseclick then put \"up\" into STATE\n"
			"put the mouse into MUSIC";
		_waitSink.buttonDown = true;
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		Common::String music, state;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT(Director::hcGetGlobalString("STATE", state));
		TS_ASSERT_EQUALS(state, Common::String("down"));
		TS_ASSERT_EQUALS(music, Common::String("down"));

		_waitSink.buttonDown = false;
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT(Director::hcGetGlobalString("STATE", state));
		TS_ASSERT_EQUALS(state, Common::String("up"));
		TS_ASSERT_EQUALS(music, Common::String("up"));
	}

	void test_waitAbortStopsScript() {
		_waitSink.pumpsUntilAbort = 1;
		const char *scriptText = "global MUSIC\n"
			"put \"before\" into MUSIC\n"
			"wait 30 ticks\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(!Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("before"));
	}

	void test_theShortIdOfThisCard() {
		// Recorded by dispatch in the engine; set directly here.
		Director::hcSetCurrentCardId(11877);
		const char *scriptText = "global MUSIC, SHORTID, FULLID\n"
			"put the short id of this card into SHORTID\n"
			"put the id of this card into FULLID\n"
			"if the short id of this card is 11877 then put \"match\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Director::hcSetCurrentCardId(0);

		Common::String music, shortId, fullId;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT(Director::hcGetGlobalString("SHORTID", shortId));
		TS_ASSERT(Director::hcGetGlobalString("FULLID", fullId));
		TS_ASSERT_EQUALS(shortId, Common::String("11877"));
		TS_ASSERT_EQUALS(fullId, Common::String("card id 11877"));
		TS_ASSERT_EQUALS(music, Common::String("match"));
	}

	void test_noWaitSinkAborts() {
		// With no pump registered a wait must abort (EE_WAIT_ABORT),
		// never busy-spin: tools and tests cannot hang on `wait`.
		Director::hcSetWaitSink(nullptr);
		const char *scriptText = "global MUSIC\n"
			"put \"before\" into MUSIC\n"
			"wait 30 ticks\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(!Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("before"));
	}
};
