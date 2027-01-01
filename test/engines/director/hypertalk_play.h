#include <cxxtest/TestSuite.h>

#include "common/array.h"
#include "common/str.h"
#include "engines/director/hc_exec.h"
#include "engines/director/hc/hcplay-sink.h"

/**
 * Test suite for the HyperTalk `play` statement through the imported
 * OXT executor. A recording fake sink captures enqueue/stop calls at
 * the Director boundary (the real sink is hc_sound.cpp's queue on
 * the mixer); `the sound` is checked through the script itself.
 */
class HyperTalkPlayTestSuite : public CxxTest::TestSuite {
	struct FakePlaySink : Director::HcPlaySink {
		Common::Array<Director::HcPlayRequest> requests;
		int stopCount;
		bool failEnqueue;
		Common::String current;

		FakePlaySink() : stopCount(0), failEnqueue(false) {}

		void reset() {
			requests.clear();
			stopCount = 0;
			failEnqueue = false;
			current.clear();
		}

		bool enqueue(const Director::HcPlayRequest &request) override {
			requests.push_back(request);
			if (!failEnqueue && current.empty())
				current = request.sound;
			return !failEnqueue;
		}

		void stop() override {
			++stopCount;
			current.clear();
		}

		Common::String currentSound() const override {
			return current.empty() ? "done" : current;
		}
	};

	FakePlaySink _sink;

public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void setUp() override {
		_sink.reset();
		Director::hcSetPlaySink(&_sink);
	}

	void test_playSimpleAndSequential() {
		const char *scriptText = "play \"boing\"\n"
			"play \"alice\"";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.requests.size(), 2u);
		TS_ASSERT_EQUALS(_sink.requests[0].sound, Common::String("boing"));
		TS_ASSERT_EQUALS(_sink.requests[1].sound, Common::String("alice"));
		TS_ASSERT(_sink.requests[0].notes.empty());
		TS_ASSERT_EQUALS(_sink.stopCount, 0);
	}

	void test_playMissingSoundContinues() {
		// Sounds from not-yet-loaded stacks must not abort the handler.
		_sink.failEnqueue = true;
		const char *scriptText = "global MUSIC\n"
			"play \"nosuchsound\"\n"
			"put \"after\" into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("after"));
	}

	void test_playStop() {
		const char *scriptText = "play boing\n"
			"play stop";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.requests.size(), 1u);
		TS_ASSERT_EQUALS(_sink.requests[0].sound, Common::String("boing"));
		TS_ASSERT_EQUALS(_sink.stopCount, 1);
		TS_ASSERT_EQUALS(_sink.currentSound(), Common::String("done"));
	}

	void test_theSound() {
		const char *scriptText = "global MUSIC\n"
			"play boing\n"
			"put the sound into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("boing"));
	}

	void test_playTempoAndBareNotes() {
		const char *scriptText = "play \"shoot bell\" tempo 400 c d e f g";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.requests.size(), 1u);
		TS_ASSERT_EQUALS(_sink.requests[0].sound, Common::String("shoot bell"));
		TS_ASSERT_EQUALS(_sink.requests[0].tempo, 400.0);
		TS_ASSERT_EQUALS(_sink.requests[0].notes, Common::String("c d e f g"));
	}

	void test_playMidiNotesFromLoopVariable() {
		const char *scriptText = "global NOTE\n"
			"repeat with note = 72 down to 70\n"
			"  play boing tempo (note*15) note\n"
			"end repeat";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.requests.size(), 3u);
		TS_ASSERT_EQUALS(_sink.requests[0].sound, Common::String("boing"));
		TS_ASSERT_EQUALS(_sink.requests[0].tempo, 1080.0);
		TS_ASSERT_EQUALS(_sink.requests[0].notes, Common::String("72"));
		TS_ASSERT_EQUALS(_sink.requests[1].notes, Common::String("71"));
		TS_ASSERT_EQUALS(_sink.requests[2].notes, Common::String("70"));
		TS_ASSERT_EQUALS(_sink.requests[2].tempo, 1050.0);
	}

	void test_playVariableSoundAndNote() {
		const char *scriptText = "global SND, NOTE\n"
			"put \"guitarStrum\" into SND\n"
			"put \"e4\" into NOTE\n"
			"play SND tempo 30 NOTE";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		TS_ASSERT_EQUALS(_sink.requests.size(), 1u);
		TS_ASSERT_EQUALS(_sink.requests[0].sound, Common::String("guitarStrum"));
		TS_ASSERT_EQUALS(_sink.requests[0].tempo, 30.0);
		TS_ASSERT_EQUALS(_sink.requests[0].notes, Common::String("e4"));
	}
};
