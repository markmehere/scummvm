#include <cxxtest/TestSuite.h>

#include "common/array.h"
#include "common/str.h"
#include "engines/director/hc_exec.h"
#include "engines/director/hc/hcaction-sink.h"

/**
 * Test suite for the HyperTalk action statements (go, visual,
 * set cursor/lockmessages/hilite) through the imported OXT
 * executor. A recording fake sink captures calls at the Director
 * boundary; the real sink is in hc_actions.cpp.
 */
class HyperTalkActionsTestSuite : public CxxTest::TestSuite {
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

		Common::Array<GoCall> gos;
		Common::Array<Common::String> visuals;
		Common::Array<HiliteCall> hilites;
		Common::String cursor;
		bool lockmessages;

		FakeActionSink() : lockmessages(false) {}

		void reset() {
			gos.clear();
			visuals.clear();
			hilites.clear();
			cursor.clear();
			lockmessages = false;
		}

		bool goToCard(Director::HcGoMode mode, const Common::String &stackName, int32_t cardId, const Common::String &cardName) override {
			GoCall call;
			call.mode = mode;
			call.stackName = stackName;
			call.cardId = cardId;
			call.cardName = cardName;
			gos.push_back(call);
			return true;
		}

		void visualEffect(const Common::String &effect) override {
			visuals.push_back(effect);
		}

		void setCursor(const Common::String &c) override {
			cursor = c;
		}

		void setLockMessages(bool lock) override {
			lockmessages = lock;
		}

		bool lockMessages() const override {
			return lockmessages;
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

	FakeActionSink _sink;

public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void setUp() override {
		_sink.reset();
		Director::hcSetActionSink(&_sink);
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

	void test_goThisCard() {
		TS_ASSERT(Director::hcRunHyperTalkScript("go to this card"));
		TS_ASSERT_EQUALS(_sink.gos.size(), 1u);
		TS_ASSERT_EQUALS(_sink.gos[0].mode, Director::kHcGoThisCard);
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
