#ifndef SHARPVOX_H
#define SHARPVOX_H

#include <stdbool.h>
#include <stdint.h>

#include "../../include/TtsEngine.h"
#include "../../include/VoiceData.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SharpVoxSpeaker_VoicePreset {
	SharpVoxSpeaker_kBaseline,
	SharpVoxSpeaker_kWhisper,
	SharpVoxSpeaker_kCustom
} SharpVoxSpeaker_VoicePreset;

typedef TtsEngine_PhonemeEvent SharpVoxSpeaker_PhonemeEvent;
typedef TtsEngine_FormantEvent SharpVoxSpeaker_FormantEvent;

typedef struct SharpVoxSpeakerState SharpVoxSpeakerState;

typedef void (*SharpVoxSpeaker_BufferFn)(SharpVoxSpeakerState* speaker, const int16_t* buf, int32_t len, void* userdata);
typedef void (*SharpVoxSpeaker_ChunkFn)(SharpVoxSpeakerState* speaker, const int16_t* buf, int32_t len,
					const SharpVoxSpeaker_PhonemeEvent* events, int32_t count,
					const SharpVoxSpeaker_FormantEvent* formants, int32_t formantCount,
					void* userdata);

// Voice parameters with a getter and setter each, the setter marks the preset Custom
#define SharpVoxSpeaker_PARAMS(X)                                     \
	X(VoicingGain, _voicingGain, 100) /* Voice Definition */      \
	X(AspirationGain, _aspirationGain, 0)                         \
	X(AspirationCycle, _aspirationCycle, 192)                     \
	X(TremoloDepth, _tremoloDepth, 0)                             \
	X(TremoloRate, _tremoloRate, 0)                               \
	X(VibratoDepth1, _vibratoDepth1, 14)                          \
	X(VibratoDepth2, _vibratoDepth2, 16)                          \
	X(VibratoRate, _vibratoRate, 65)                              \
	X(Jitter, _jitter, 0) /* Glottal source */                    \
	X(Shimmer, _shimmer, 0)                                       \
	X(Diplophonia, _diplophonia, 0)                               \
	X(FryAmount, _fryAmount, 0)                                   \
	X(SubglottalAmt, _subglottalAmt, 0)                           \
	X(BreathAmt, _breathAmt, 0)                                   \
	X(IdentityProfile, _identityProfile, 0)                       \
	X(OpenQuotient, _openQuotient, 50)                            \
	X(OQStressLink, _oqStressLink, 0)                             \
	X(OQF0Link, _oqF0Link, 0)                                     \
	X(OnsetHardness, _onsetHardness, 50)                          \
	X(PitchOffsetHz, _pitchOffsetHz, 0) /* Tract articulation */  \
	X(LarynxOffset, _larynxOffset, 0)                             \
	X(PharyngealAmt, _pharyngealAmt, 0)                           \
	X(LipRounding, _lipRounding, 0)                               \
	X(F5Freq, _f5Freq, 4500) /* Formants */                       \
	X(F5BW, _f5BW, 250)                                           \
	X(F4Freq, _f4Freq, 3000)                                      \
	X(F4BW, _f4BW, 200)                                           \
	X(BwGain1, _bwGain1, 150)                                     \
	X(BwGain2, _bwGain2, 100)                                     \
	X(BwGain3, _bwGain3, 100)                                     \
	X(NasalBase, _nasalBase, 330) /* Nasal */                     \
	X(NasalTarg, _nasalTarg, 400)                                 \
	X(NasalBW, _nasalBW, 60)                                      \
	X(NGain, _nGain, 100)                                         \
	X(PitchRange, _pitchRange, 100) /* Intonation */              \
	X(StressGain, _stressGain, 60)                                \
	X(Intonation, _intonation, 100)                               \
	X(RiseAmt, _riseAmt, 29)                                      \
	X(FallAmt, _fallAmt, -29)                                     \
	X(RiseAmt1, _riseAmt1, 100)                                   \
	X(Assertiveness, _assertiveness, 100) /* percent, 100 = 1.0 */ \
	X(BaselineFall, _baselineFall, 25)                            \
	X(UptalkAmt, _uptalkAmt, 0)                                   \
	X(StressEarly, _stressEarly, 0)                               \
	X(BreakStrength, _breakStrength, 50)                          \
	X(EmphasisBoost, _emphasisBoost, 0)                           \
	X(VocalConfidence, _vocalConfidence, 0)

#define SharpVoxSpeaker_FIELD(name, field, init) int32_t field;

struct SharpVoxSpeakerState {
	int32_t SampleRate;

	int32_t Rate;
	int32_t PitchHz;
	float	AudioVolume;

	bool  KlattschMode;
	float KlBaseF0;
	float KlRate;
	float KlAsp;
	float KlTilt;
	float KlEffort;

	float OutputVolume;

	// Fired by PollAbsolute for each due phoneme and formant event
	void (*OnPhoneme)(const SharpVoxSpeaker_PhonemeEvent* event, void* user);
	void* OnPhonemeUser;
	void (*OnFormant)(const SharpVoxSpeaker_FormantEvent* event, void* user);
	void* OnFormantUser;

	bool _isSpeaking;
	bool _stopRequested;

	SharpVoxSpeaker_PhonemeEvent* _phonemeEvents; // stb_ds arrays
	SharpVoxSpeaker_FormantEvent* _formantEvents;
	int16_t*		      _scaleScratch; // gain staging output buffer
	int32_t			      _nextPhonemeIndex;
	int32_t			      _nextFormantIndex;
	float			      _pollElapsed;

	bool			    _applyingPreset;
	SharpVoxSpeaker_VoicePreset _preset;

	bool  _female;
	float _tractScale;
	SharpVoxSpeaker_PARAMS(SharpVoxSpeaker_FIELD)

	TtsEngineState _engine;
};

#undef SharpVoxSpeaker_FIELD

void SharpVoxSpeaker_Init(SharpVoxSpeakerState* s);
void SharpVoxSpeaker_Free(SharpVoxSpeakerState* s);

static inline bool SharpVoxSpeaker_IsSpeaking(const SharpVoxSpeakerState* s) {
	return s->_isSpeaking;
}

void SharpVoxSpeaker_Speak(SharpVoxSpeakerState* s, const char* text, SharpVoxSpeaker_BufferFn onBuffer, void* userdata);
// Streams audio chunks with the phoneme events whose onsets fall inside each
// chunk, plus the 60 Hz formant stream. The full lists accumulate in
// PhonemeEvents() and FormantEvents() as chunks are delivered.
void SharpVoxSpeaker_SpeakWithEvents(SharpVoxSpeakerState* s, const char* text, SharpVoxSpeaker_ChunkFn onChunk, void* userdata);
// Called from a speak callback, ends that speak call after the callback returns
void SharpVoxSpeaker_Stop(SharpVoxSpeakerState* s);

// Polls pending phoneme events up to absoluteSeconds and fires OnPhoneme for each
void SharpVoxSpeaker_PollAbsolute(SharpVoxSpeakerState* s, float absoluteSeconds);

// Symbolic name for a phoneme id, or NULL if unnamed/unknown
const char* SharpVoxSpeaker_PhonemeName(int16_t phoneme);

// count lowercase phoneme names, each NUL terminated, freed with SharpVoxSpeaker_FreePhonemes
char* SharpVoxSpeaker_PhonemizeWord(SharpVoxSpeakerState* s, const char* word, int32_t* count);
void  SharpVoxSpeaker_FreePhonemes(char* names);

const SharpVoxSpeaker_PhonemeEvent* SharpVoxSpeaker_PhonemeEvents(const SharpVoxSpeakerState* s, int32_t* count);
const SharpVoxSpeaker_FormantEvent* SharpVoxSpeaker_FormantEvents(const SharpVoxSpeakerState* s, int32_t* count);

// Applies voice at once, keeping the speaker Rate and PitchHz
void SharpVoxSpeaker_SetVoice(SharpVoxSpeakerState* s, VoiceData voice);
void SharpVoxSpeaker_ApplyVoice(SharpVoxSpeakerState* s);
void SharpVoxSpeaker_ApplyVoiceInPlace(SharpVoxSpeakerState* s);
void SharpVoxSpeaker_ApplyVoiceData(SharpVoxSpeakerState* s, const VoiceData* v);

// yep, it's a preset
SharpVoxSpeaker_VoicePreset SharpVoxSpeaker_GetPreset(const SharpVoxSpeakerState* s);
void			    SharpVoxSpeaker_SetPreset(SharpVoxSpeakerState* s, SharpVoxSpeaker_VoicePreset value);

bool  SharpVoxSpeaker_GetFemale(const SharpVoxSpeakerState* s);
void  SharpVoxSpeaker_SetFemale(SharpVoxSpeakerState* s, bool v);
float SharpVoxSpeaker_GetTractScale(const SharpVoxSpeakerState* s);
void  SharpVoxSpeaker_SetTractScale(SharpVoxSpeakerState* s, float v);

// Voice vibrato default; seeds both core and klattsch synth vibrato per speak.
// Depth1/Depth2 are the alternating half-cycle depths; the plain depth
// accessor reads depth1 and writes both for symmetric vibrato.
int32_t SharpVoxSpeaker_GetVibratoDepth(const SharpVoxSpeakerState* s);
void	SharpVoxSpeaker_SetVibratoDepth(SharpVoxSpeakerState* s, int32_t v);

// Core vibrato depth is 0.128*raw pitch-units peak (256 units/octave, log).
// Klattsch synth vibrato is additive Hz, so convert at the base F0 to match.
float SharpVoxSpeaker_VibratoDepthToKlattschHz(const SharpVoxSpeakerState* s);

#define SharpVoxSpeaker_ACCESSORS(name, field, init)                                \
	int32_t SharpVoxSpeaker_Get##name(const SharpVoxSpeakerState* s); \
	void	SharpVoxSpeaker_Set##name(SharpVoxSpeakerState* s, int32_t v);
SharpVoxSpeaker_PARAMS(SharpVoxSpeaker_ACCESSORS)
#undef SharpVoxSpeaker_ACCESSORS

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_H
