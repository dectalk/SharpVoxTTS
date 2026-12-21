#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "Synthesizer.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "stb_ds.h"

#include <string>
#include <vector>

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

// Copies a vector into a new stb_ds array of the same length
template<typename T>
inline T* TempCppTools_ToArray(const std::vector<T>& v) {
	T* out = NULL;
	if(!v.empty()) {
		arrsetlen(out, v.size());
		for(size_t i = 0; i < v.size(); ++i) out[i] = v[i];
	}
	return out;
}

// Builds a plan from AudioProcessor's vectors, they are released when the arguments go out of scope
inline TempCppTools_ClausePlan TempCppTools_MakePlan(
    int32_t phonBufInIndex, std::vector<int16_t> phonBuf, std::vector<int64_t> controls, std::vector<int32_t> durBuf,
    std::vector<int16_t> userPitchBuf, std::vector<int16_t> userNoteBuf, std::vector<uint8_t> aspirationBuf,
    std::vector<uint8_t> tiltBuf, std::vector<uint8_t> effortBuf, std::vector<uint8_t> vibDepthBuf,
    std::vector<uint8_t> vibRateBuf, std::vector<uint8_t> tremDepthBuf, std::vector<uint8_t> tremRateBuf,
    uint32_t pitchBufInIndex, std::vector<int16_t> pitchBufFreq, std::vector<int16_t> pitchBufTime,
    std::vector<int16_t> pitchBufFlags, std::vector<int16_t> pitchBufDuration, PitchState pitch, int16_t endPunctuation) {
	TempCppTools_ClausePlan d;
	d.p.PhonBufInIndex   = phonBufInIndex;
	d.p.PhonBuf	     = TempCppTools_ToArray(phonBuf);
	d.p.PhonCtrlBuf	     = TempCppTools_ToArray(controls);
	d.p.DurBuf	     = TempCppTools_ToArray(durBuf);
	d.p.UserPitchBuf     = TempCppTools_ToArray(userPitchBuf);
	d.p.UserNoteBuf	     = TempCppTools_ToArray(userNoteBuf);
	d.p.AspirationBuf    = TempCppTools_ToArray(aspirationBuf);
	d.p.TiltBuf	     = TempCppTools_ToArray(tiltBuf);
	d.p.EffortBuf	     = TempCppTools_ToArray(effortBuf);
	d.p.VibDepthBuf	     = TempCppTools_ToArray(vibDepthBuf);
	d.p.VibRateBuf	     = TempCppTools_ToArray(vibRateBuf);
	d.p.TremDepthBuf     = TempCppTools_ToArray(tremDepthBuf);
	d.p.TremRateBuf	     = TempCppTools_ToArray(tremRateBuf);
	d.p.PitchBufInIndex  = pitchBufInIndex;
	d.p.PitchBufFreq     = TempCppTools_ToArray(pitchBufFreq);
	d.p.PitchBufTime     = TempCppTools_ToArray(pitchBufTime);
	d.p.PitchBufFlags    = TempCppTools_ToArray(pitchBufFlags);
	d.p.PitchBufDuration = TempCppTools_ToArray(pitchBufDuration);
	d.p.EndPunctuation   = endPunctuation;
	d.p.Pitch	     = pitch;
	return d;
}

#endif // SHARPVOX_TEMP_CPP_TOOLS_HPP
