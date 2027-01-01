#include <cxxtest/TestSuite.h>

#include "common/str.h"
#include "engines/director/hc_exec.h"

/**
 * Test suite for HyperCard handler invocation through the imported
 * OXT executor: parsing `on <message>` handlers from a script and
 * running one by name, with real handler locals and globals.
 */
class HyperTalkHandlersTestSuite : public CxxTest::TestSuite {
public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void test_dispatchMouseDown() {
		const char *scriptText = "on mouseDown\n"
			"  global MUSIC\n"
			"  put \"down\" into MUSIC\n"
			"  exit mouseDown\n"
			"  put \"bad\" into MUSIC\n"
			"end mouseDown";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseDown", found));
		TS_ASSERT(found);

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("down"));
	}

	void test_implicitLocalNamedMovie() {
		// From a real stack script: `movie` is never declared, yet
		// HyperCard creates it implicitly on first put.
		const char *scriptText = "on mouseUp\n"
			"  global moviePath, COversion\n"
			"  put \"P:\" into moviePath\n"
			"  put moviePath & \"HowDo?\" into movie\n"
			"  put movie & \"!\" into COversion\n"
			"end mouseUp";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseUp", found));
		TS_ASSERT(found);

		Common::String version;
		TS_ASSERT(Director::hcGetGlobalString("COversion", version));
		TS_ASSERT_EQUALS(version, Common::String("P:HowDo?!"));
	}

	void test_unsetGlobalReadsEmpty() {
		// COversion-style check from a real stack script: declared
		// global, never assigned by any handler we ran. HyperCard
		// reads it as empty (with a one-time warning from the engine),
		// so the "11" branch is not taken.
		const char *scriptText = "on mouseUp\n"
			"  global COversion, OUT\n"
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

	void test_clickLoc() {
		Director::hcSetClickLoc(123, 45);
		const char *scriptText = "on mouseDown\n"
			"  global H, V, OUT\n"
			"  get the clickloc\n"
			"  put item 1 of it into H\n"
			"  put item 2 of it into V\n"
			"  put the clickLoc into OUT\n"
			"end mouseDown";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptText, "mouseDown", found));
		TS_ASSERT(found);

		Common::String h, v, out;
		TS_ASSERT(Director::hcGetGlobalString("H", h));
		TS_ASSERT(Director::hcGetGlobalString("V", v));
		TS_ASSERT(Director::hcGetGlobalString("OUT", out));
		TS_ASSERT_EQUALS(h, Common::String("123"));
		TS_ASSERT_EQUALS(v, Common::String("45"));
		TS_ASSERT_EQUALS(out, Common::String("123,45"));
	}

	void test_handlerNotFound() {
		const char *scriptText = "on mouseUp\n"
			"  global MUSIC\n"
			"  put \"up\" into MUSIC\n"
			"end mouseUp";
		bool found = true;
		TS_ASSERT(!Director::hcRunHyperTalkHandler(scriptText, "mouseDown", found));
		TS_ASSERT(!found);
	}

	void test_handlerLocalsAndSharedGlobals() {
		const char *scriptA = "on mouseDown\n"
			"  global MUSIC\n"
			"  put \"secret\" into LOCALONLY\n"
			"  put LOCALONLY into MUSIC\n"
			"end mouseDown";
		bool found = false;
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptA, "mouseDown", found));

		// A separately parsed script's handler sees the global, but
		// not the first handler's local: here LOCALONLY is a fresh
		// uninitialized local, which reads empty (HyperCard semantics).
		const char *scriptB = "on mouseUp\n"
			"  global MUSIC\n"
			"  put MUSIC & \"|\" & LOCALONLY into MUSIC\n"
			"end mouseUp";
		TS_ASSERT(Director::hcRunHyperTalkHandler(scriptB, "mouseUp", found));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("secret|"));
	}
};
