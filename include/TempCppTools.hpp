#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "AudioProcessor.h"
#include "KlattschParser.h"
#include "TextCommands.h"
#include "TextTokenizer.h"
#include "Synthesizer.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "stb_ds.h"

#include <string>
#include <vector>

// Runs a C AppendWord on a vector, passing its last token along as context
inline void TempCppTools_AppendWord(std::vector<PhonemeToken>& tokens, void (*append)(PhonemeToken**, const char*, size_t),
				    const std::string& word) {
	PhonemeToken* tmp = NULL;
	if(!tokens.empty()) {
		arrput(tmp, tokens.back());
	}
	size_t had = arrlenu(tmp);
	append(&tmp, word.data(), word.size());
	tokens.insert(tokens.end(), tmp + had, tmp + arrlenu(tmp));
	arrfree(tmp);
}

// Tokenizes and compiles a Klattsch block into a vector
inline std::vector<PhonemeToken> TempCppTools_CompileKlattsch(KlattschParserState* s, const std::string& text) {
	KlattschParser_Token*	  toks = KlattschParser_Tokenize(text.data(), text.size());
	PhonemeToken*		  phon = KlattschParser_CompileToTokens(s, toks, arrlenu(toks));
	std::vector<PhonemeToken> out(phon, phon + arrlenu(phon));
	arrfree(toks);
	arrfree(phon);
	return out;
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

// Tokens as a vector so the array is freed even when a sink throws
inline std::vector<TextTokenizer_Token> TempCppTools_Tokenize(const std::string& text, bool latin) {
	TextTokenizer_Token*		 t = TextTokenizer_Tokenize(text.data(), text.size(), latin);
	std::vector<TextTokenizer_Token> out(t, t + arrlenu(t));
	arrfree(t);
	return out;
}

// Copies an stb_ds byte array into a vector and frees it, NULL gives an empty vector
inline std::vector<uint8_t> TempCppTools_TakeBytes(uint8_t* array) {
	std::vector<uint8_t> out;
	if(array != NULL) {
		out.assign(array, array + arrlenu(array));
		arrfree(array);
	}
	return out;
}

// Copies an stb_ds char array into a string and frees it, NULL gives an empty string
inline std::string TempCppTools_TakeString(char* array) {
	std::string out;
	if(array != NULL) {
		out.assign(array, arrlenu(array));
		arrfree(array);
	}
	return out;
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
