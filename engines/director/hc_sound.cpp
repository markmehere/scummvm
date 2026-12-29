/* ScummVM - Graphic Adventure Engine (see COPYRIGHT file in the root of this source tree) */

// Playing a retained stack's MCHcsnd sounds: the same sample layout the
// AIFF dump writes out (8-bit signed, 16-bit big-endian, rate already
// pitch-adjusted Hz at import), fed to ScummVM's mixer as a raw stream
// on the stage window's DirectorSound.

#include <cctype>
#include <cstdio>

#include "common/debug.h"
#include "audio/audiostream.h" // complete AudioStream: raw.h only forward-declares it, and playStream() needs the derived-to-base conversion
#include "audio/decoders/raw.h"

#include "director/director.h"
#include "director/sound.h"
#include "director/window.h"
#include "hc_sound.h"
#include "hc/hcnb.h"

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
	return nullptr; // a purely numeric name is matched by id in hc_play_sound_named()
}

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
		if (stack->snds) {
			MCHcsnd *first = stack->snds;
			MCHcsnd *each = first;
			do {
				if (each->id == wantedId)
					snd = each;
				each = each->next();
			} while (!snd && each && each != first);
		}
	}
	if (!snd) {
		warning("osmo hc sound: no sound named '%s' in stack '%s' or any other loaded stack", name.c_str(), stack->name ? stack->name : "(noname)");
		return false;
	}
	if (!snd->data || snd->size == 0 || snd->rate == 0 ||
	    (snd->channels != 1 && snd->channels != 2) ||
	    (snd->width != 1 && snd->width != 2)) {
		warning("osmo hc sound: sound '%s' (id %u) is unplayable (size %u, rate %u, ch %u, width %u)",
		        name.c_str(), (unsigned)snd->id, (unsigned)snd->size, (unsigned)snd->rate,
		        (unsigned)snd->channels, (unsigned)snd->width);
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

} // End of namespace Director
