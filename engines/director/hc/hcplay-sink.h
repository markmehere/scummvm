#ifndef HCPLAY_SINK_H
#define HCPLAY_SINK_H

#include "common/str.h"

// The narrow boundary between the OXT `play` statement and the
// Director side. One request is one HyperTalk play command: a sound
// name, an optional notes string ("c d e", "60e", ...) in HyperCard
// notation, and a tempo in quarter notes per minute (0 = default).
// The sink owns the single sequential queue: requests play in order,
// stop() clears the queue and silences the channel, currentSound()
// backs HyperTalk's `the sound` ("done" when idle). Unit tests
// register a recording fake; the engine registers the real mixer
// sink from hc_sound.cpp.

namespace Director {

struct HcPlayRequest {
	Common::String sound;
	Common::String notes;
	double tempo;

	HcPlayRequest() : tempo(0) {}
};

class HcPlaySink {
public:
	virtual ~HcPlaySink() {}
	virtual bool enqueue(const HcPlayRequest &request) = 0;
	virtual void stop() = 0;
	virtual Common::String currentSound() const = 0;
};

void hcSetPlaySink(HcPlaySink *sink);
HcPlaySink *hcGetPlaySink();

} // namespace Director

#endif
