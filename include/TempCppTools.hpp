#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "AudioProcessor.h"
#include "KlattschParser.h"
#include "TextCommands.h"
#include "Phonemizer.h"
#include "Synthesizer.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "stb_ds.h"

#include <exception>
#include <string>
#include <vector>

// Tokenizes and compiles a Klattsch block into a vector
inline std::vector<PhonemeToken> TempCppTools_CompileKlattsch(KlattschParserState* s, const std::string& text) {
	KlattschParser_Token*	  toks = KlattschParser_Tokenize(text.data(), text.size());
	PhonemeToken*		  phon = KlattschParser_CompileToTokens(s, toks, arrlenu(toks));
	std::vector<PhonemeToken> out(phon, phon + arrlenu(phon));
	arrfree(toks);
	arrfree(phon);
	return out;
}

// Runs the phonemizer with a C++ sink. A sink exception (a stop request) must not unwind
// through C frames, so it stops the phonemizer and is rethrown here.
template <class Sink>
inline void TempCppTools_SentenceTokens(PhonemizerState* fe, const std::string& text, Sink&& sink) {
	struct Ctx {
		Sink* sink;
#if defined(__cpp_exceptions)
		std::exception_ptr failure;
#endif
	} ctx;
	ctx.sink = &sink;
	auto call = [](const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user) -> bool {
		Ctx* c = (Ctx*)user;
#if defined(__cpp_exceptions)
		try {
			(*c->sink)(std::vector<PhonemeToken>(tokens, tokens + count), endPunct, isLast);
		} catch(...) {
			c->failure = std::current_exception();
			return false;
		}
#else
		(*c->sink)(std::vector<PhonemeToken>(tokens, tokens + count), endPunct, isLast);
#endif
		return true;
	};
	Phonemizer_TextToSentenceTokens(fe, text.data(), text.size(), call, &ctx);
#if defined(__cpp_exceptions)
	if(ctx.failure) {
		std::rethrow_exception(ctx.failure);
	}
#endif
}

// Owns parsed text segments, freed even when a callback throws
struct TempCppTools_Segments {
	TextCommands_Segment* p;
	TempCppTools_Segments(const std::string& text, KlattschParserState* klattsch = NULL)
	    : p(TextCommands_ParseSegments(text.data(), text.size(), klattsch)) {}
	~TempCppTools_Segments() {
		TextCommands_FreeSegments(p);
	}
	TempCppTools_Segments(const TempCppTools_Segments&)	       = delete;
	TempCppTools_Segments& operator=(const TempCppTools_Segments&) = delete;
	size_t size() const {
		return arrlenu(p);
	}
	const TextCommands_Segment& operator[](size_t i) const {
		return p[i];
	}
	const TextCommands_Segment* begin() const {
		return p;
	}
	const TextCommands_Segment* end() const {
		return p + arrlenu(p);
	}
};

// Plain or Klattsch text of a segment
inline std::string TempCppTools_SegText(const TextCommands_Segment& seg) {
	return seg.Text ? std::string(seg.Text, arrlenu(seg.Text)) : std::string();
}

// Baseline VoiceData as a value, for constructor delegation and member initializers
inline VoiceData TempCppTools_BaselineVoice() {
	VoiceData v;
	VoiceData_Init(&v);
	return v;
}

// Owns a SynthesizerState for C++ classes that are copied by value
struct TempCppTools_Synth {
	SynthesizerState s;
	explicit TempCppTools_Synth(int32_t sampleRate = Synthesizer_kDefaultSampleRate) {
		Synthesizer_Init(&s, sampleRate);
	}
	TempCppTools_Synth(const TempCppTools_Synth& o) {
		Synthesizer_Copy(&s, &o.s);
	}
	TempCppTools_Synth& operator=(const TempCppTools_Synth& o) {
		if(this != &o) {
			Synthesizer_Free(&s);
			Synthesizer_Copy(&s, &o.s);
		}
		return *this;
	}
	~TempCppTools_Synth() {
		Synthesizer_Free(&s);
	}
};

// Owns a ClausePlan returned by value from C++ code, move-only
struct TempCppTools_ClausePlan {
	ClausePlan p;
	TempCppTools_ClausePlan() {
		ClausePlan_Init(&p);
	}
	TempCppTools_ClausePlan(TempCppTools_ClausePlan&& o) {
		p = o.p;
		ClausePlan_Init(&o.p);
	}
	TempCppTools_ClausePlan& operator=(TempCppTools_ClausePlan&& o) {
		if(this != &o) {
			ClausePlan_Free(&p);
			p = o.p;
			ClausePlan_Init(&o.p);
		}
		return *this;
	}
	TempCppTools_ClausePlan(const TempCppTools_ClausePlan&)		   = delete;
	TempCppTools_ClausePlan& operator=(const TempCppTools_ClausePlan&) = delete;
	~TempCppTools_ClausePlan() {
		ClausePlan_Free(&p);
	}
};

// Owns an AudioProcessorState for C++ classes that are copied by value
struct TempCppTools_AudioProcessor {
	AudioProcessorState s;
	explicit TempCppTools_AudioProcessor(const VoiceData& voice) {
		AudioProcessor_Init(&s, &voice);
	}
	TempCppTools_AudioProcessor(const TempCppTools_AudioProcessor& o) {
		AudioProcessor_Copy(&s, &o.s);
	}
	TempCppTools_AudioProcessor& operator=(const TempCppTools_AudioProcessor& o) {
		if(this != &o) {
			AudioProcessor_Free(&s);
			AudioProcessor_Copy(&s, &o.s);
		}
		return *this;
	}
	~TempCppTools_AudioProcessor() {
		AudioProcessor_Free(&s);
	}
};

#endif // SHARPVOX_TEMP_CPP_TOOLS_HPP
