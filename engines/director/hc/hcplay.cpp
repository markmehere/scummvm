/* Copyright (C) 2003-2015 LiveCode Ltd.
 *
 * This file is part of LiveCode.
 *
 * LiveCode is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License v3 as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LiveCode is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * PoC: trimmed HyperCard `play` statement. The reference MCMM
 * (cmdse.cpp) is not imported; this implements only what Cosmic
 * Osmo scripts use:
 *   play stop
 *   play <sound> [tempo <expr>] [note ...]
 * where <sound> is a quoted string, a bare sound name (boing,
 * switch) or an existing variable (play MUSIC), and each note is
 * a parenthesised/quoted expression, a bare note word (c, c7,
 * g#5h, 60e) taken literally, or an existing variable (the loop
 * variable in `play boing tempo (note*15) note`). Evaluation is
 * handed to MCMultimediaExecPlayAudioClip below, which forwards
 * to the registered Director-side sink (hcplay-sink.h).
 */

#include "prefix.h"

#include "globdefs.h"
#include "objdefs.h"
#include "parsedef.h"
#include "filedefs.h"

#include "globals-core.h"

#include "scriptpt.h"
#include "chunk.h"
#include "mcerror.h"
#include "cmds.h"
#include "literal.h"
#include "mcstring.h"
#include "exec.h"
#include "hcplay-sink.h"

#include "common/debug.h" // PoC: ScummVM debug() only

namespace Director {

static HcPlaySink *s_playSink = nullptr;

void hcSetPlaySink(HcPlaySink *sink) {
	s_playSink = sink;
}

HcPlaySink *hcGetPlaySink() {
	return s_playSink;
}

} // namespace Director

namespace {

// The current token's text as a ScummVM string ("" if none).
Common::String hcTokenText(MCScriptPoint &sp) {
	Common::String text;
	MCAutoStringRefAsCString t_cstr;
	/* UNCHECKED */ t_cstr.Lock(MCNameGetString(sp.gettoken_nameref()));
	const char *t_name = *t_cstr;
	if (t_name)
		text = t_name;
	return text;
}

// A bare HyperCard note word: a letter a-g (or r for a rest), then
// any of accidental, octave digits, duration letter, dots.
bool hcIsNoteWord(const Common::String &text) {
	if (text.empty() || text.size() > 8)
		return false;
	char t_first = text[0];
	if (!((t_first >= 'a' && t_first <= 'g') || (t_first >= 'A' && t_first <= 'G') ||
	      t_first == 'r' || t_first == 'R'))
		return false;
	for (uint i = 1; i < text.size(); ++i) {
		char t_c = text[i];
		bool t_ok = (t_c >= '0' && t_c <= '9') || t_c == '#' || t_c == '.' ||
		            (t_c >= 'a' && t_c <= 'g') || (t_c >= 'A' && t_c <= 'G') ||
		            t_c == 'b' || t_c == 'B' ||
		            t_c == 'w' || t_c == 'h' || t_c == 'q' || t_c == 'e' ||
		            t_c == 's' || t_c == 't' || t_c == 'x' || t_c == 'W' ||
		            t_c == 'H' || t_c == 'Q' || t_c == 'E' || t_c == 'S' ||
		            t_c == 'T' || t_c == 'X';
		if (!t_ok)
			return false;
	}
	return true;
}

// A literal string expression holding text.
MCExpression *hcMakeLiteralTerm(const Common::String &text) {
	MCStringRef t_ref = nullptr;
	if (!MCStringCreateWithCString(text.c_str(), t_ref))
		return nullptr;
	MCExpression *t_term = new (nothrow) MCLiteral(t_ref);
	MCValueRelease(t_ref);
	return t_term;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////

MCMM::~MCMM() {
	delete clip;
	delete hcclip;
	delete tempo;
	delete loc;
	delete options;
	delete stack;
	for (uint32 i = 0; i < m_note_count; ++i)
		delete m_notes[i];
	delete[] m_notes;
}

Parse_stat MCMM::parse(MCScriptPoint &sp) {
	initpoint(sp);

	Symbol_type type;
	auto appendNote = [this](MCExpression *p_term) {
		MCExpression **t_notes = new (nothrow) MCExpression *[m_note_count + 1];
		for (uint32 i = 0; i < m_note_count; ++i)
			t_notes[i] = m_notes[i];
		delete[] m_notes;
		m_notes = t_notes;
		m_notes[m_note_count++] = p_term;
	};

	// `play stop` stops whatever is playing.
	if (sp.next(type) == PS_NORMAL && sp.token_is_cstring("stop")) {
		stop = True;
		return PS_NORMAL;
	}
	sp.backup();

	// The sound: quoted/bracketed expression, existing variable
	// (play MUSIC, play it) or bare sound name (play boing).
	if (sp.next(type) != PS_NORMAL) {
		MCperror->add(PE_PLAY_BADCLIP, sp);
		return PS_ERROR;
	}
	if (type == ST_LIT || sp.token_is_cstring("(")) {
		sp.backup();
		if (sp.parseexp(False, True, &clip) != PS_NORMAL) {
			MCperror->add(PE_PLAY_BADCLIP, sp);
			return PS_ERROR;
		}
	} else {
		Common::String t_text = hcTokenText(sp);
		MCVarref *t_var = nullptr;
		if (!t_text.empty() && sp.findvar(sp.gettoken_nameref(), &t_var) == PS_NORMAL)
			clip = t_var;
		else
			clip = hcMakeLiteralTerm(t_text);
		if (clip == nullptr) {
			MCperror->add(PE_PLAY_BADCLIP, sp);
			return PS_ERROR;
		}
	}

	// Optional tempo and note terms, to end of line.
	while (sp.next(type) == PS_NORMAL) {
		if (sp.token_is_cstring("tempo")) {
			if (sp.parseexp(False, True, &tempo) != PS_NORMAL) {
				MCperror->add(PE_PLAY_BADTEMPO, sp);
				return PS_ERROR;
			}
			continue;
		}
		MCExpression *t_term = nullptr;
		if (type == ST_LIT || sp.token_is_cstring("(")) {
			sp.backup();
			if (sp.parseexp(False, True, &t_term) != PS_NORMAL) {
				MCperror->add(PE_PLAY_BADCLIP, sp);
				return PS_ERROR;
			}
		} else {
			Common::String t_text = hcTokenText(sp);
			bool t_numeric = !t_text.empty() && t_text[0] >= '0' && t_text[0] <= '9';
			if (t_numeric || hcIsNoteWord(t_text)) {
				t_term = hcMakeLiteralTerm(t_text);
			} else {
				MCVarref *t_var = nullptr;
				if (!t_text.empty() && sp.findvar(sp.gettoken_nameref(), &t_var) == PS_NORMAL)
					t_term = t_var;
				else
					t_term = hcMakeLiteralTerm(t_text);
			}
		}
		if (t_term == nullptr) {
			MCperror->add(PE_PLAY_BADCLIP, sp);
			return PS_ERROR;
		}
		appendNote(t_term);
	}
	return PS_NORMAL;
}

void MCMM::exec_ctxt(MCExecContext &ctxt) {
	// Only `play` is wired up (see MCN_new_statement); `prepare`
	// and the video/player forms of the reference MCMM stay out.
	if (prepare) {
		debug("osmo hc play: prepare not implemented");
		ctxt.Throw();
		return;
	}
	if (stop) {
		MCMultimediaExecPlayStopAudio(ctxt);
		return;
	}

	MCStringRef t_clip = nullptr;
	if (!ctxt.EvalExprAsStringRef(clip, EE_PLAY_BADCLIP, t_clip))
		return;

	double t_tempo = 0.0;
	if (tempo != NULL && !ctxt.EvalExprAsDouble(tempo, EE_PLAY_BADOPTIONS, t_tempo))
		return;

	MCStringRef t_notes = nullptr;
	if (m_note_count > 0) {
		Common::String t_notes_str;
		for (uint32 i = 0; i < m_note_count; ++i) {
			MCStringRef t_note = nullptr;
			if (!ctxt.EvalExprAsStringRef(m_notes[i], EE_PLAY_BADCLIP, t_note))
				return;
			if (!t_notes_str.empty())
				t_notes_str += ' ';
			const char *t_cstr = t_note ? MCStringGetCString(t_note) : nullptr;
			if (t_cstr)
				t_notes_str += t_cstr;
			MCValueRelease(t_note);
		}
		if (!MCStringCreateWithCString(t_notes_str.c_str(), t_notes))
			t_notes = nullptr;
	}

	MCMultimediaExecPlayAudioClip(ctxt, nullptr, CT_CARD, t_clip, False,
	                              t_notes != nullptr ? t_notes : nil, t_tempo);
	MCValueRelease(t_clip);
	MCValueRelease(t_notes);
}

////////////////////////////////////////////////////////////////////////////////

void MCMultimediaExecPlayAudioClip(MCExecContext &ctxt, MCStack *p_target, int p_chunk_type, MCStringRef p_clip, bool p_looping, MCStringRef p_notes, double p_tempo) {
	(void)p_target;
	(void)p_chunk_type;
	(void)p_looping;
	Director::HcPlaySink *t_sink = Director::hcGetPlaySink();
	if (t_sink == nullptr) {
		debug("osmo hc play: no play sink installed");
		ctxt.Throw();
		return;
	}
	const char *t_clip_cstr = p_clip ? MCStringGetCString(p_clip) : nullptr;
	Common::String t_clip = t_clip_cstr ? t_clip_cstr : "";
	Common::String t_notes;
	if (p_notes != nullptr) {
		const char *t_notes_cstr = MCStringGetCString(p_notes);
		if (t_notes_cstr)
			t_notes = t_notes_cstr;
	}
	// `play stop` spelt with an expression evaluating to "stop".
	if (t_notes.empty() && p_tempo == 0 && t_clip.equalsIgnoreCase("stop")) {
		t_sink->stop();
		return;
	}
	Director::HcPlayRequest t_request;
	t_request.sound = t_clip;
	t_request.notes = t_notes;
	t_request.tempo = p_tempo;
	if (!t_sink->enqueue(t_request)) {
		// A missing sound must not abort the handler (mock parity):
		// stacks routinely play sounds from not-yet-loaded stacks.
		warning("osmo hc play: enqueue of '%s' failed, continuing", t_clip.c_str());
	}
}

void MCMultimediaExecPlayStopAudio(MCExecContext &ctxt) {
	Director::HcPlaySink *t_sink = Director::hcGetPlaySink();
	if (t_sink == nullptr) {
		debug("osmo hc play: play stop with no sink installed");
		ctxt.Throw();
		return;
	}
	t_sink->stop();
}

void MCMultimediaEvalSound(MCExecContext &ctxt, MCStringRef &r_sound) {
	Director::HcPlaySink *t_sink = Director::hcGetPlaySink();
	if (t_sink == nullptr) {
		debug("osmo hc play: the sound with no sink installed");
		ctxt.Throw();
		return;
	}
	if (!MCStringCreateWithCString(t_sink->currentSound().c_str(), r_sound))
		ctxt.Throw();
}
