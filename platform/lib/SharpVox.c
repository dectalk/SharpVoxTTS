#include "SharpVox.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../include/AssetArchive.h"
#include "../../include/JapaneseTokenizer.h"
#include "../../include/KlattschParser.h"
#include "../../include/LibraryData.h"
#include "../../include/stb_ds.h"

static void SharpVoxSpeaker_MakeEngine(SharpVoxSpeakerState* s, const VoiceData* voice) {
	Asset dict = Asset_Find("english.dict");
	TtsEngine_Init(&s->_engine, voice, dict.data, dict.size, LibraryData_FindSymbol, s->SampleRate);
}

static void SharpVoxSpeaker_MarkCustom(SharpVoxSpeakerState* s) {
	if(!s->_applyingPreset) {
		s->_preset = SharpVoxSpeaker_kCustom;
	}
}

// yep, make a new one
static VoiceData SharpVoxSpeaker_BuildVoice(const SharpVoxSpeakerState* s) {
	VoiceData v;
	VoiceData_Init(&v);
	switch(s->_preset) {
		case SharpVoxSpeaker_kWhisper:
			VoiceData_InitWhisper(&v);
			break;
		case SharpVoxSpeaker_kCustom:
			VoiceData_Init(&v);
			v.VGain		   = (int16_t)s->_voicingGain;
			v.AGain		   = (int16_t)s->_aspirationGain;
			v.ACycle	   = (int16_t)s->_aspirationCycle;
			v.TremoloDepth	   = (int16_t)s->_tremoloDepth;
			v.TremoloRate	   = (int16_t)s->_tremoloRate;
			v.VibratoDepth1Raw = (int16_t)s->_vibratoDepth1;
			v.VibratoDepth2Raw = (int16_t)s->_vibratoDepth2;
			v.VibratoFreqRaw   = (int16_t)s->_vibratoRate;
			v.Jitter	   = (int16_t)s->_jitter;
			v.Shimmer	   = (int16_t)s->_shimmer;
			v.Diplophonia	   = (int16_t)s->_diplophonia;
			v.FryAmount	   = (int16_t)s->_fryAmount;
			v.SubglottalAmt	   = (int16_t)s->_subglottalAmt;
			v.BreathAmt	   = (int16_t)s->_breathAmt;
			v.IdentityProfile  = (int16_t)s->_identityProfile;
			v.OpenQuotient	   = (int16_t)s->_openQuotient;
			v.OQStressLink	   = (int16_t)s->_oqStressLink;
			v.OQF0Link	   = (int16_t)s->_oqF0Link;
			v.OnsetHardness	   = (int16_t)s->_onsetHardness;
			v.PitchOffsetHz	   = (int16_t)s->_pitchOffsetHz;
			v.LarynxOffset	   = (int16_t)s->_larynxOffset;
			v.PharyngealAmt	   = (int16_t)s->_pharyngealAmt;
			v.LipRounding	   = (int16_t)s->_lipRounding;
			v.TractScale	   = s->_tractScale;
			v.F5Freq	   = (int16_t)s->_f5Freq;
			v.F5BW		   = (int16_t)s->_f5BW;
			v.F4Freq	   = (int16_t)s->_f4Freq;
			v.F4BW		   = (int16_t)s->_f4BW;
			v.BwGain1	   = (int16_t)s->_bwGain1;
			v.BwGain2	   = (int16_t)s->_bwGain2;
			v.BwGain3	   = (int16_t)s->_bwGain3;
			v.NasalBase	   = (int16_t)s->_nasalBase;
			v.NasalTarg	   = (int16_t)s->_nasalTarg;
			v.NasalBW	   = (int16_t)s->_nasalBW;
			v.NGain		   = (int16_t)s->_nGain;
			v.PitchRange	   = (int16_t)s->_pitchRange;
			v.StressGain	   = (int16_t)s->_stressGain;
			v.Intonation	   = (int16_t)s->_intonation;
			v.RiseAmt	   = (int16_t)s->_riseAmt;
			v.FallAmt	   = (int16_t)s->_fallAmt;
			v.RiseAmt1	   = (int16_t)s->_riseAmt1;
			v.Assertiveness	   = (int32_t)(((int64_t)s->_assertiveness << 16) / 100);
			v.BaselineFall	   = (int16_t)s->_baselineFall;
			v.UptalkAmt	   = (int16_t)s->_uptalkAmt;
			v.StressEarly	   = (int16_t)s->_stressEarly;
			v.BreakStrength	   = (int16_t)s->_breakStrength;
			v.EmphasisBoost	   = (int16_t)s->_emphasisBoost;
			v.VocalConfidence  = (int16_t)s->_vocalConfidence;
			break;
		default:
			VoiceData_Init(&v);
			break;
	}
	v.Rate	     = (int16_t)s->Rate;
	v.PitchHz    = (int16_t)s->PitchHz;
	v.TractScale = s->_tractScale;
	v.VoiceType  = (int16_t)(s->_female ? 1 : 0);
	return v;
}

void SharpVoxSpeaker_Init(SharpVoxSpeakerState* s) {
	memset(s, 0, sizeof(*s));
	s->SampleRate	= 22050;
	s->Rate		= 200;
	s->PitchHz	= 122;
	s->AudioVolume	= 1.0f;
	s->KlBaseF0	= 120.0f;
	s->KlRate	= 110.0f;
	s->KlEffort	= 0.5f;
	s->OutputVolume = 1.0f;
	s->_preset	= SharpVoxSpeaker_kBaseline;
	s->_tractScale	= 1.0f;
#define SharpVoxSpeaker_DEFAULT(name, field, init) s->field = init;
	SharpVoxSpeaker_PARAMS(SharpVoxSpeaker_DEFAULT)
#undef SharpVoxSpeaker_DEFAULT

	VoiceData v = SharpVoxSpeaker_BuildVoice(s);
	SharpVoxSpeaker_MakeEngine(s, &v);
	JapaneseTokenizer_Init();
}

void SharpVoxSpeaker_Free(SharpVoxSpeakerState* s) {
	TtsEngine_Free(&s->_engine);
	arrfree(s->_phonemeEvents);
	arrfree(s->_formantEvents);
	arrfree(s->_scaleScratch);
}

// Klattsch mode wraps the text in its block, a malloc'd string
static char* SharpVoxSpeaker_PrepareText(SharpVoxSpeakerState* s, const char* text) {
	size_t textLen = strlen(text);
	if(!s->KlattschMode) {
		char* out = (char*)malloc(textLen + 1);
		memcpy(out, text, textLen + 1);
		return out;
	}
	char buf[256];
	snprintf(buf, sizeof(buf),
		 "b%.0f r%.0f v%.2f w%.1f h%.2f t%.2f g%.2f",
		 (double)s->KlBaseF0, (double)s->KlRate,
		 (double)SharpVoxSpeaker_VibratoDepthToKlattschHz(s), (double)s->_vibratoRate / 10.0,
		 (double)s->KlAsp, (double)s->KlTilt, (double)s->KlEffort);
	s->KlattschMode = false;
	const char* head = "[:klattsch on] ";
	const char* tail = " [:klattsch off]";
	size_t	    size = strlen(head) + strlen(buf) + 1 + textLen + strlen(tail) + 1;
	char*	    out	 = (char*)malloc(size);
	snprintf(out, size, "%s%s %s%s", head, buf, text, tail);
	return out;
}

typedef struct SharpVoxSpeaker_SpeakCtx {
	SharpVoxSpeakerState*	 speaker;
	SharpVoxSpeaker_BufferFn userOnBuffer;
	SharpVoxSpeaker_ChunkFn	 userOnChunk;
	void*			 userdata;
} SharpVoxSpeaker_SpeakCtx;

static const int16_t* SharpVoxSpeaker_ScaleForVolume(SharpVoxSpeakerState* s, const int16_t* buf, int32_t len) {
	float vol = s->AudioVolume;
	if(fabsf(vol - 1.0f) < 0.001f || len <= 0) {
		return buf;
	}
	arrsetlen(s->_scaleScratch, (size_t)len);
	for(int32_t i = 0; i < len; ++i) {
		float v = buf[i] * vol;
		if(v > 32767.0f) v = 32767.0f;
		if(v < -32768.0f) v = -32768.0f;
		s->_scaleScratch[i] = (int16_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
	}
	return s->_scaleScratch;
}

static bool SharpVoxSpeaker_SpeakBufAdapter(const int16_t* buf, int32_t len, void* ud) {
	SharpVoxSpeaker_SpeakCtx* c   = (SharpVoxSpeaker_SpeakCtx*)ud;
	const int16_t*		  out = SharpVoxSpeaker_ScaleForVolume(c->speaker, buf, len);
	c->userOnBuffer(c->speaker, out, len, c->userdata);
	return !c->speaker->_stopRequested;
}

static bool SharpVoxSpeaker_SpeakChunkAdapter(const int16_t* buf, int32_t len,
					      const SharpVoxSpeaker_PhonemeEvent* events, int32_t count,
					      const SharpVoxSpeaker_FormantEvent* formants, int32_t formantCount, void* ud) {
	SharpVoxSpeaker_SpeakCtx* c = (SharpVoxSpeaker_SpeakCtx*)ud;
	SharpVoxSpeakerState*	  s = c->speaker;
	for(int32_t i = 0; i < count; i++) {
		arrput(s->_phonemeEvents, events[i]);
	}
	for(int32_t i = 0; i < formantCount; i++) {
		arrput(s->_formantEvents, formants[i]);
	}
	const int16_t* out = SharpVoxSpeaker_ScaleForVolume(s, buf, len);
	c->userOnChunk(s, out, len, events, count, formants, formantCount, c->userdata);
	return !s->_stopRequested;
}

void SharpVoxSpeaker_Speak(SharpVoxSpeakerState* s, const char* text, SharpVoxSpeaker_BufferFn onBuffer, void* userdata) {
	s->_isSpeaking		     = true;
	s->_stopRequested	     = false;
	SharpVoxSpeaker_SpeakCtx ctx = {s, onBuffer, NULL, userdata};
	char*			 prepared = SharpVoxSpeaker_PrepareText(s, text);
	TtsEngine_Speak(&s->_engine, prepared, strlen(prepared), SharpVoxSpeaker_SpeakBufAdapter, &ctx);
	free(prepared);
	s->_isSpeaking = false;
}

void SharpVoxSpeaker_SpeakWithEvents(SharpVoxSpeakerState* s, const char* text, SharpVoxSpeaker_ChunkFn onChunk, void* userdata) {
	s->_isSpeaking	  = true;
	s->_stopRequested = false;
	if(s->_phonemeEvents) stbds_header(s->_phonemeEvents)->length = 0;
	if(s->_formantEvents) stbds_header(s->_formantEvents)->length = 0;
	s->_nextPhonemeIndex	     = 0;
	s->_nextFormantIndex	     = 0;
	s->_pollElapsed		     = 0.0f;
	SharpVoxSpeaker_SpeakCtx ctx = {s, NULL, onChunk, userdata};
	char*			 prepared = SharpVoxSpeaker_PrepareText(s, text);
	TtsEngine_SpeakWithEvents(&s->_engine, prepared, strlen(prepared), SharpVoxSpeaker_SpeakChunkAdapter, &ctx);
	free(prepared);
	s->_isSpeaking = false;
}

void SharpVoxSpeaker_Stop(SharpVoxSpeakerState* s) {
	s->_stopRequested = true;
}

void SharpVoxSpeaker_PollAbsolute(SharpVoxSpeakerState* s, float absoluteSeconds) {
	int32_t nPhon = (int32_t)arrlen(s->_phonemeEvents);
	int32_t nForm = (int32_t)arrlen(s->_formantEvents);
	if(s->_nextPhonemeIndex >= nPhon && s->_nextFormantIndex >= nForm) {
		return;
	}
	s->_pollElapsed = absoluteSeconds;
	while(s->_nextPhonemeIndex < nPhon && s->_phonemeEvents[s->_nextPhonemeIndex].TimeSeconds <= s->_pollElapsed) {
		if(s->OnPhoneme) {
			s->OnPhoneme(&s->_phonemeEvents[s->_nextPhonemeIndex], s->OnPhonemeUser);
		}
		s->_nextPhonemeIndex++;
	}
	while(s->_nextFormantIndex < nForm && s->_formantEvents[s->_nextFormantIndex].TimeSeconds <= s->_pollElapsed) {
		if(s->OnFormant) {
			s->OnFormant(&s->_formantEvents[s->_nextFormantIndex], s->OnFormantUser);
		}
		s->_nextFormantIndex++;
	}
}

const char* SharpVoxSpeaker_PhonemeName(int16_t phoneme) {
	return KlattschParser_PhonemeName(phoneme);
}

char* SharpVoxSpeaker_PhonemizeWord(SharpVoxSpeakerState* s, const char* word, int32_t* count) {
	char* names = TtsEngine_PhonemizeWord(&s->_engine, word, strlen(word));
	*count	    = 0;
	for(size_t i = 0; i < arrlenu(names); i++) {
		*count += names[i] == 0;
	}
	return names;
}

void SharpVoxSpeaker_FreePhonemes(char* names) {
	arrfree(names);
}

const SharpVoxSpeaker_PhonemeEvent* SharpVoxSpeaker_PhonemeEvents(const SharpVoxSpeakerState* s, int32_t* count) {
	*count = (int32_t)arrlen(s->_phonemeEvents);
	return s->_phonemeEvents;
}

const SharpVoxSpeaker_FormantEvent* SharpVoxSpeaker_FormantEvents(const SharpVoxSpeakerState* s, int32_t* count) {
	*count = (int32_t)arrlen(s->_formantEvents);
	return s->_formantEvents;
}

void SharpVoxSpeaker_SetVoice(SharpVoxSpeakerState* s, VoiceData voice) {
	voice.Rate    = (int16_t)s->Rate;
	voice.PitchHz = (int16_t)s->PitchHz;
	// a copy was assigned here before the port, so the voice never reached the engine
	(void)voice;
}

void SharpVoxSpeaker_ApplyVoice(SharpVoxSpeakerState* s) {
	VoiceData v = SharpVoxSpeaker_BuildVoice(s);
	TtsEngine_Free(&s->_engine);
	SharpVoxSpeaker_MakeEngine(s, &v);
}

void SharpVoxSpeaker_ApplyVoiceInPlace(SharpVoxSpeakerState* s) {
	s->_engine.SampleRate = s->SampleRate;
	VoiceData v	      = SharpVoxSpeaker_BuildVoice(s);
	TtsEngine_SetVoice(&s->_engine, &v);
}

void SharpVoxSpeaker_ApplyVoiceData(SharpVoxSpeakerState* s, const VoiceData* v) {
	TtsEngine_Free(&s->_engine);
	SharpVoxSpeaker_MakeEngine(s, v);
}

SharpVoxSpeaker_VoicePreset SharpVoxSpeaker_GetPreset(const SharpVoxSpeakerState* s) {
	return s->_preset;
}

// yep, it's a preset
void SharpVoxSpeaker_SetPreset(SharpVoxSpeakerState* s, SharpVoxSpeaker_VoicePreset value) {
	s->_preset = value;
	if(value == SharpVoxSpeaker_kCustom) {
		return;
	}
	s->_applyingPreset = true;
	VoiceData v;
	VoiceData_Init(&v);
	if(value == SharpVoxSpeaker_kWhisper) {
		VoiceData_InitWhisper(&v);
	} else {
		VoiceData_Init(&v);
	}
	SharpVoxSpeaker_SetFemale(s, v.VoiceType == 1);
	s->_tractScale	    = v.TractScale;
	s->_f5Freq	    = v.F5Freq;
	s->_f5BW	    = v.F5BW;
	s->_voicingGain	    = v.VGain;
	s->_aspirationGain  = v.AGain;
	s->_aspirationCycle = v.ACycle;
	s->_tremoloDepth    = v.TremoloDepth;
	s->_tremoloRate	    = v.TremoloRate;
	s->_vibratoDepth1   = v.VibratoDepth1Raw;
	s->_vibratoDepth2   = v.VibratoDepth2Raw;
	s->_vibratoRate	    = v.VibratoFreqRaw;
	s->_jitter	    = v.Jitter;
	s->_shimmer	    = v.Shimmer;
	s->_diplophonia	    = v.Diplophonia;
	s->_fryAmount	    = v.FryAmount;
	s->_subglottalAmt   = v.SubglottalAmt;
	s->_breathAmt	    = v.BreathAmt;
	s->_identityProfile = v.IdentityProfile;
	s->_openQuotient    = v.OpenQuotient;
	s->_oqStressLink    = v.OQStressLink;
	s->_oqF0Link	    = v.OQF0Link;
	s->_onsetHardness   = v.OnsetHardness;
	s->_pitchOffsetHz   = v.PitchOffsetHz;
	s->_larynxOffset    = v.LarynxOffset;
	s->_pharyngealAmt   = v.PharyngealAmt;
	s->_lipRounding	    = v.LipRounding;
	s->_f4Freq	    = v.F4Freq;
	s->_f4BW	    = v.F4BW;
	s->_bwGain1	    = v.BwGain1;
	s->_bwGain2	    = v.BwGain2;
	s->_bwGain3	    = v.BwGain3;
	s->_nasalBase	    = v.NasalBase;
	s->_nasalTarg	    = v.NasalTarg;
	s->_nasalBW	    = v.NasalBW;
	s->_nGain	    = v.NGain;
	s->_pitchRange	    = v.PitchRange;
	s->_stressGain	    = v.StressGain;
	s->_intonation	    = v.Intonation;
	s->_riseAmt	    = v.RiseAmt;
	s->_fallAmt	    = v.FallAmt;
	s->_riseAmt1	    = v.RiseAmt1;
	s->_assertiveness   = (int32_t)(((int64_t)v.Assertiveness * 100) >> 16);
	s->_baselineFall    = v.BaselineFall;
	s->_uptalkAmt	    = v.UptalkAmt;
	s->_stressEarly	    = v.StressEarly;
	s->_breakStrength   = v.BreakStrength;
	s->_emphasisBoost   = v.EmphasisBoost;
	s->_vocalConfidence = v.VocalConfidence;
	s->Rate		    = v.Rate;
	s->PitchHz	    = v.PitchHz;
	s->_applyingPreset  = false;
}

bool SharpVoxSpeaker_GetFemale(const SharpVoxSpeakerState* s) {
	return s->_female;
}

void SharpVoxSpeaker_SetFemale(SharpVoxSpeakerState* s, bool v) {
	s->_female = v;
	SharpVoxSpeaker_MarkCustom(s);
}

float SharpVoxSpeaker_GetTractScale(const SharpVoxSpeakerState* s) {
	return s->_tractScale;
}

void SharpVoxSpeaker_SetTractScale(SharpVoxSpeakerState* s, float v) {
	s->_tractScale = v;
	SharpVoxSpeaker_MarkCustom(s);
}

int32_t SharpVoxSpeaker_GetVibratoDepth(const SharpVoxSpeakerState* s) {
	return s->_vibratoDepth1;
}

void SharpVoxSpeaker_SetVibratoDepth(SharpVoxSpeakerState* s, int32_t v) {
	s->_vibratoDepth1 = v;
	s->_vibratoDepth2 = v;
	SharpVoxSpeaker_MarkCustom(s);
}

float SharpVoxSpeaker_VibratoDepthToKlattschHz(const SharpVoxSpeakerState* s) {
	double peakUnits = 0.128 * (double)s->_vibratoDepth1;
	return (float)(s->KlBaseF0 * (pow(2.0, peakUnits / 256.0) - 1.0));
}

#define SharpVoxSpeaker_ACCESSORS(name, field, init)                            \
	int32_t SharpVoxSpeaker_Get##name(const SharpVoxSpeakerState* s) { \
		return s->field;                                           \
	}                                                                  \
	void SharpVoxSpeaker_Set##name(SharpVoxSpeakerState* s, int32_t v) { \
		s->field = v;                                              \
		SharpVoxSpeaker_MarkCustom(s);                             \
	}
SharpVoxSpeaker_PARAMS(SharpVoxSpeaker_ACCESSORS)
#undef SharpVoxSpeaker_ACCESSORS
