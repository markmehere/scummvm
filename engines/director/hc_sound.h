/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

#ifndef DIRECTOR_HC_SOUND_H
#define DIRECTOR_HC_SOUND_H

#include "common/str.h"

class MCHcstak;

namespace Director {

// Sound channel (DirectorSound key) reserved for HyperCard sounds, so HC
// play/stop never disturbs a movie's own channels. Any positive int is
// valid; movies use small numbers.
extern const int kHCSoundChannel;

// Find a sound by name (case-insensitive; a purely numeric name also
// matches by sound id) in stack->snds and play it on the stage window's
// sound manager. The sample rate the importer stored is post-transpose
// Hz, so handing it to the mixer as the raw stream's rate gives both the
// HyperCard pitch and tempo. The stack owns the sample bytes for the
// whole run, so the stream must not free them (the mixer still frees
// the stream object itself). False when not found or unplayable.
bool hc_play_sound_named(MCHcstak *stack, const Common::String &name);

// Stop the HyperCard sound channel, if anything is playing there.
void hc_stop_sound();

// True while a HyperCard sound is playing on kHCSoundChannel. Backs
// the mock parser's `the sound is "done"` test (see hc_mock_parser.cpp).
bool hc_sound_is_playing();

// Register the real (mixer-backed) play sink used by the OXT `play`
// statement, with its sequential queue on kHCSoundChannel.
void hcInstallRealPlaySink();

// Advance the real play sink's queue: when the current sound has
// finished, start the next queued request. Called once per engine
// frame from DirectorEngine::run().
void hc_play_pump();

} // End of namespace Director

#endif
