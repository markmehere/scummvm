#include <cxxtest/TestSuite.h>

#include "common/str.h"
#include "engines/director/hc_exec.h"

/**
 * Test suite for running HyperTalk scripts through the imported
 * OXT executor (engines/director/hc_exec.cpp).
 *
 * Each test runs a script and asserts on the resulting global
 * variable. Globals persist for the process, so every script
 * assigns before it reads.
 */
class HyperTalkTestSuite : public CxxTest::TestSuite {
public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
	}

	void test_putAndChunks() {
		const char *scriptText = "global MUSIC, BASS, PIANO\n"
			"put \"Bass\" into BASS\n"
			"put \"Piano\" into PIANO\n"
			"put \"Jazz\" && BASS && PIANO into MUSIC\n"
			"put \"Blues\" into word 1 of MUSIC\n"
			"put \" Sax\" after last word of MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("Blues Bass Piano Sax"));
	}

	void test_repeatWithAndIf() {
		const char *scriptText = "global MUSIC, BASS, PIANO, N\n"
			"repeat with n = 1 to 3\n"
			"  if n = 2 then put \"Tuba\" into BASS\n"
			"end repeat\n"
			"if 5 > 2 then\n"
			"  put \"Piano\" into PIANO\n"
			"else\n"
			"  put \"Wrong\" into PIANO\n"
			"end if\n"
			"put \"Jazz\" && BASS && PIANO into MUSIC\n"
			"put \"Blues\" into word 1 of MUSIC\n"
			"put \" Sax\" after last word of MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("Blues Tuba Piano Sax"));
	}
};
