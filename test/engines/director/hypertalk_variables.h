#include <cxxtest/TestSuite.h>

#include "common/str.h"
#include "engines/director/hc_exec.h"

/**
 * Test suite for HyperTalk variable statements through the imported
 * OXT executor (engines/director/hc_exec.cpp): global, put, && and
 * chunk expressions.
 *
 * Globals persist for the process, so every script assigns before
 * it reads.
 */
class HyperTalkVariablesTestSuite : public CxxTest::TestSuite {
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
};
