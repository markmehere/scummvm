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

	void test_putConcatSingleAmp() {
		const char *scriptText = "global SRC, DST\n"
			"put \"a\" into SRC\n"
			"put SRC & \"b\" into DST";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String dst;
		TS_ASSERT(Director::hcGetGlobalString("DST", dst));
		TS_ASSERT_EQUALS(dst, Common::String("ab"));
	}

	void test_putIntoUndeclaredVar() {
		// Handlerless doscript: an undeclared destination is an
		// implicit local of the standalone handler list, so read it
		// back inside the same script.
		const char *scriptText = "global SRC2, DST2\n"
			"put \"a\" into SRC2\n"
			"put SRC2 & \"b\" into UNDECLAREDXYZ\n"
			"put UNDECLAREDXYZ into DST2";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String dst;
		TS_ASSERT(Director::hcGetGlobalString("DST2", dst));
		TS_ASSERT_EQUALS(dst, Common::String("ab"));
	}

	void test_putConcatIntoUndeclaredMovie() {
		// `movie` is a LiveCode function token, but in HyperCard
		// scripts it is an ordinary implicit variable name.
		const char *scriptText = "global moviePath, MOVIEOUT\n"
			"put \"P:\" into moviePath\n"
			"put moviePath & \"HowDo?\" into movie\n"
			"put movie into MOVIEOUT";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String movie;
		TS_ASSERT(Director::hcGetGlobalString("MOVIEOUT", movie));
		TS_ASSERT_EQUALS(movie, Common::String("P:HowDo?"));
	}
};
