#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "Synthesizer.h"
#include "VoiceData.h"
#include "stb_ds.h"

#include <string>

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

#endif // SHARPVOX_TEMP_CPP_TOOLS_HPP
