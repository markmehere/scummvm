/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Playing a retained stack's MCHcsnd sounds: the same sample layout the
// AIFF dump writes out (8-bit signed, 16-bit big-endian, rate already
// pitch-adjusted Hz at import), fed to ScummVM's mixer as a raw stream
// on the stage window's DirectorSound. Also the real play sink behind
// the OXT `play` statement: one sequential queue on the HC channel,
// notes rendered with hcnotes (hc/hcnotes.cpp), the synthesised
// boing/harpsichord/flute instruments as fallback sources.

#include <cctype>
#include <cstdio>
#include <cstring>

#include "common/debug.h"
#include "common/queue.h"
#include "audio/audiostream.h" // complete AudioStream: raw.h only forward-declares it, and playStream() needs the derived-to-base conversion
#include "audio/decoders/raw.h"

#include "director/director.h"
#include "director/sound.h"
#include "director/window.h"
#include "hc_sound.h"
#include "hc/hcnb.h"
#include "hc/hcplay-sink.h"
#include "hc/hcnotes.h"

namespace Director {

const int kHCSoundChannel = 255;

namespace {

// The sound's name as in the stack ("" when unnamed), same extraction
// as soundFileStem() in hc_stack_dump.cpp.
Common::String hcSoundName(const MCHcsnd *snd) {
	Common::String name;
	if (snd->m_name) {
		MCAutoStringRefAsCString t_name_str;
		/* UNCHECKED */ t_name_str.Lock(MCNameGetString(snd->m_name));
		const char *t_name = *t_name_str;
		if (t_name)
			name = t_name;
	}
	return name;
}

bool isAllDigits(const Common::String &s) {
	if (s.empty())
		return false;
	for (uint i = 0; i < s.size(); ++i)
		if (!isdigit((unsigned char)s[i]))
			return false;
	return true;
}

// HyperCard sound names are case-insensitive ("clock" in a script finds
// "Clock"/"CLOCK" in the stack): plain equalsIgnoreCase is the whole
// comparison, no trimming/normalising needed.
MCHcsnd *findSound(MCHcstak *stack, const Common::String &name) {
	if (!stack || !stack->snds)
		return nullptr;
	MCHcsnd *first = stack->snds;
	MCHcsnd *snd = first;
	do {
		if (hcSoundName(snd).equalsIgnoreCase(name))
			return snd;
		snd = snd->next();
	} while (snd && snd != first);
	return nullptr;
}

MCHcsnd *findSoundById(MCHcstak *stack, uint32 wantedId) {
	if (!stack || !stack->snds)
		return nullptr;
	MCHcsnd *first = stack->snds;
	MCHcsnd *each = first;
	do {
		if (each->id == wantedId)
			return each;
		each = each->next();
	} while (each && each != first);
	return nullptr;
}

// Name anywhere in the loaded stacks (resource-stack sounds included),
// else a purely numeric name by id in any stack.
MCHcsnd *findSoundAnywhere(const Common::String &name) {
	if (g_director) {
		for (uint i = 0; i < g_director->_hcStacks.size(); ++i) {
			MCHcsnd *snd = findSound(g_director->_hcStacks[i], name);
			if (snd)
				return snd;
		}
	}
	if (isAllDigits(name) && g_director) {
		uint32 wantedId = 0;
		sscanf(name.c_str(), "%u", &wantedId);
		for (uint i = 0; i < g_director->_hcStacks.size(); ++i) {
			MCHcsnd *snd = findSoundById(g_director->_hcStacks[i], wantedId);
			if (snd)
				return snd;
		}
	}
	return nullptr;
}

// Start playing snd's own samples on the HC channel.
bool startSoundStream(MCHcsnd *snd, const Common::String &name) {
	if (!snd->data || snd->size == 0 || snd->rate == 0 ||
	    (snd->channels != 1 && snd->channels != 2) ||
	    (snd->width != 1 && snd->width != 2)) {
		warning("osmo hc sound: sound '%s' (id %u) is unplayable (size %u, rate %u, ch %u, width %u)",
		        name.c_str(), (unsigned)snd->id, (unsigned)snd->size, (unsigned)snd->rate,
		        (unsigned)snd->channels, snd->width * 8);
		return false;
	}
	if (!g_director || !g_director->getStage())
		return false;

	// import() leaves 8-bit samples signed and 16-bit samples big-endian
	// -- exactly a raw stream's defaults (only LITTLE_ENDIAN/UNSIGNED
	// flags would change that). DisposeAfterUse::NO: the stack owns the
	// bytes; the mixer still frees the stream object when done.
	byte flags = 0;
	if (snd->width == 2)
		flags |= Audio::FLAG_16BITS;
	if (snd->channels == 2)
		flags |= Audio::FLAG_STEREO;
	Audio::SeekableAudioStream *stream = Audio::makeRawStream((const byte *)snd->data, snd->size,
	                                                          snd->rate, flags, DisposeAfterUse::NO);
	if (!stream)
		return false;

	debug("osmo hc sound: playing '%s' (id %u, %u Hz, %u ch, %d-bit)",
	      hcSoundName(snd).c_str(), (unsigned)snd->id, (unsigned)snd->rate,
	      (unsigned)snd->channels, snd->width * 8);
	g_director->getStage()->getSoundManager()->playStream(*stream, kHCSoundChannel);
	return true;
}

// Start playing rendered 16-bit samples (copied into a byte buffer the
// stream owns) on the HC channel.
bool startRenderedSound(const int16_t *samples, uint32 count, uint32 rate) {
	if (!g_director || !g_director->getStage() || !samples || count == 0 || rate == 0)
		return false;
	byte *data = new (nothrow) byte[count * 2];
	if (!data)
		return false;
	for (uint32 i = 0; i < count; ++i) {
		uint16 v = (uint16)samples[i];
		data[i * 2] = (byte)(v & 0xff);
		data[i * 2 + 1] = (byte)(v >> 8);
	}
	Audio::SeekableAudioStream *stream = Audio::makeRawStream(data, count * 2, rate,
	                                                          Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN,
	                                                          DisposeAfterUse::YES);
	if (!stream) {
		delete[] data;
		return false;
	}
	g_director->getStage()->getSoundManager()->playStream(*stream, kHCSoundChannel);
	return true;
}

// snd's samples as mono int16 at snd->rate (mixdown when stereo).
// r_samples is new int16_t[]; caller delete[]s it.
bool soundToMonoInt16(MCHcsnd *snd, int16_t *&r_samples, uint32 &r_count, uint32 &r_rate) {
	if (!snd->data || snd->size == 0 || snd->rate == 0 ||
	    (snd->channels != 1 && snd->channels != 2) ||
	    (snd->width != 1 && snd->width != 2))
		return false;
	uint32 frameSize = snd->width * snd->channels;
	r_count = snd->size / frameSize;
	r_samples = new (nothrow) int16_t[r_count];
	if (!r_samples)
		return false;
	for (uint32 i = 0; i < r_count; ++i) {
		int32 acc = 0;
		for (uint32 c = 0; c < snd->channels; ++c) {
			uint32 off = i * frameSize + c * snd->width;
			if (snd->width == 1)
				acc += (int16_t)((int8_t)snd->data[off] * 256);
			else {
				uint16 v = ((uint16)(unsigned char)snd->data[off] << 8) |
				           (unsigned char)snd->data[off + 1];
				acc += (int16_t)v;
			}
		}
		r_samples[i] = (int16_t)(acc / snd->channels);
	}
	r_rate = snd->rate;
	return true;
}

// The real play sink: a single sequential queue on kHCSoundChannel.
class HcRealPlaySink : public HcPlaySink {
public:
	bool enqueue(const HcPlayRequest &request) override {
		if (!_current.empty()) {
			_pending.push(request);
			return true;
		}
		return startRequest(request);
	}

	void stop() override {
		_pending.clear();
		_current.clear();
		hc_stop_sound();
	}

	Common::String currentSound() const override {
		if (_current.empty() || !hc_sound_is_playing())
			return "done";
		return _current;
	}

	// Called once per engine frame: advance the queue when idle.
	void pump() {
		if (_current.empty() || hc_sound_is_playing())
			return;
		_current.clear();
		while (!_pending.empty()) {
			HcPlayRequest next = _pending.pop();
			if (startRequest(next))
				break;
		}
	}

private:
	bool startRequest(const HcPlayRequest &request) {
		if (request.sound.empty())
			return false;
		MCHcsnd *snd = findSoundAnywhere(request.sound);
		bool ok = false;
		if (!request.notes.empty()) {
			// Pitch the sound (stack sample, or a synthesised HC
			// instrument) through the notes at middle C.
			int16_t *src = nullptr;
			uint32 srcCount = 0, srcRate = 0;
			if (snd)
				ok = soundToMonoInt16(snd, src, srcCount, srcRate);
			if (!ok) {
				int idx = MCHcInstrumentIndex(request.sound.c_str(), request.sound.size());
				if (idx >= 0)
					ok = MCHcSynthInstrument(idx, src, srcCount, srcRate);
			}
			if (!ok) {
				warning("osmo hc sound: no sound named '%s' in any loaded stack", request.sound.c_str());
				return false;
			}
			int16_t *rendered = nullptr;
			uint32 renderedCount = 0;
			ok = MCHcRenderNotes(src, srcCount, srcRate, request.notes.c_str(),
			                     request.tempo, rendered, renderedCount);
			delete[] src;
			if (!ok) {
				warning("osmo hc sound: notes '%s' for '%s' rendered nothing",
				        request.notes.c_str(), request.sound.c_str());
				return false;
			}
			ok = startRenderedSound(rendered, renderedCount, srcRate);
			delete[] rendered;
		} else if (snd) {
			ok = startSoundStream(snd, request.sound);
		} else {
			int idx = MCHcInstrumentIndex(request.sound.c_str(), request.sound.size());
			if (idx >= 0) {
				int16_t *src = nullptr;
				uint32 srcCount = 0, srcRate = 0;
				if (MCHcSynthInstrument(idx, src, srcCount, srcRate)) {
					ok = startRenderedSound(src, srcCount, srcRate);
					delete[] src;
				}
			}
		}
		if (!ok)
			warning("osmo hc sound: could not play '%s'", request.sound.c_str());
		else
			_current = request.sound;
		return ok;
	}

	Common::Queue<HcPlayRequest> _pending;
	Common::String _current;
};

HcRealPlaySink s_realPlaySink;

} // End of anonymous namespace

void hc_stop_sound() {
	if (g_director && g_director->getStage())
		g_director->getStage()->getSoundManager()->stopSound(kHCSoundChannel);
}

bool hc_sound_is_playing() {
	if (g_director && g_director->getStage())
		return g_director->getStage()->getSoundManager()->isChannelActive(kHCSoundChannel);
	return false;
}

void hcInstallRealPlaySink() {
	hcSetPlaySink(&s_realPlaySink);
}

void hc_play_pump() {
	s_realPlaySink.pump();
}

bool hc_play_sound_named(MCHcstak *stack, const Common::String &name) {
	if (!stack || name.empty())
		return false;

	MCHcsnd *snd = findSound(stack, name);
	if (!snd && g_director) {
		// Not in the script's own stack: HyperCard scripts routinely play
		// sounds that live in a resource stack (CO.Hard_Disk scripts play
		// "DogLaugh", which ships in CO.Resource). Search every other
		// loaded stack by name before giving up. (Numeric ids are not
		// searched cross-stack: ids are only unique within a stack.)
		for (uint i = 0; i < g_director->_hcStacks.size() && !snd; ++i)
			if (g_director->_hcStacks[i] != stack)
				snd = findSound(g_director->_hcStacks[i], name);
	}
	if (!snd && isAllDigits(name)) {
		uint32 wantedId = 0;
		sscanf(name.c_str(), "%u", &wantedId);
		snd = findSoundById(stack, wantedId);
	}
	if (!snd) {
		warning("osmo hc sound: no sound named '%s' in stack '%s' or any other loaded stack", name.c_str(), stack->name ? stack->name : "(noname)");
		return false;
	}
	if (!g_director || !g_director->getStage())
		return false;
	return startSoundStream(snd, name);
}

} // End of namespace Director
