#include <cxxtest/TestSuite.h>

#include "common/str.h"
#include "engines/director/hc_exec.h"

/**
 * Test suite for HyperTalk loop and conditional statements through
 * the imported OXT executor (engines/director/hc_exec.cpp).
 *
 * Globals persist for the process, so every script assigns before
 * it reads.
 */
class HyperTalkLoopsTestSuite : public CxxTest::TestSuite {
public:
	static void setUpSuite() {
		Director::hcEnsureHyperTalkInit();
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

	void test_repeatUntil() {
		const char *scriptText = "global MUSIC, N, TOTAL\n"
			"put 0 into N\n"
			"put 0 into TOTAL\n"
			"repeat until N >= 3\n"
			"  put N + 1 into N\n"
			"  put TOTAL + N into TOTAL\n"
			"end repeat\n"
			"put \"N=\" & N & \",TOTAL=\" & TOTAL into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("N=3,TOTAL=6"));
	}

	void test_repeatWhile() {
		const char *scriptText = "global MUSIC, N, TOTAL\n"
			"put 0 into N\n"
			"put 0 into TOTAL\n"
			"repeat while N < 3\n"
			"  put N + 1 into N\n"
			"  put TOTAL + N into TOTAL\n"
			"end repeat\n"
			"put \"N=\" & N & \",TOTAL=\" & TOTAL into MUSIC";
		TS_ASSERT(Director::hcRunHyperTalkScript(scriptText));

		Common::String music;
		TS_ASSERT(Director::hcGetGlobalString("MUSIC", music));
		TS_ASSERT_EQUALS(music, Common::String("N=3,TOTAL=6"));
	}
};
