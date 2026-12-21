#ifndef SHARPVOX_AUDIO_PROCESSOR_H
#define SHARPVOX_AUDIO_PROCESSOR_H

#include "PhonemeDefs.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "Tables.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Input unit to AudioProcessor_Process().
// Phon is the phoneme ID (_IY_, _T_, etc.); Ctrl carries prosodic control flags.
// UserPitch/UserDur/UserNote/UserRate are per-phoneme overrides (0 = use defaults), so zero-initialize new tokens.
// The extra byte fields carry Klattsch voice-quality parameters; all zero in normal TTS.
typedef struct PhonemeToken {
    int16_t Phon;
    int64_t Ctrl; // kWord_Start, stress flags, etc.
    int16_t UserPitch;
    int32_t UserDur; // 0 = kDur_One, no scaling
    int16_t UserNote;
    int16_t UserRate;

    // extra parameters for Klattsch support
    uint8_t Aspiration;
    uint8_t Tilt;
    uint8_t Effort;
    uint8_t VibDepth;
    uint8_t VibRate;
    uint8_t TremDepth;
    uint8_t TremRate;
} PhonemeToken;

// PhonemeNamesTable: maps phoneme ID to a short name string.
// Indexed by phoneme ID; returns NULL for unmapped IDs.
extern const char* const AudioProcessor_PhonemeNamesTable[];
extern const int32_t	 AudioProcessor_PhonemeNamesCount;

#define AudioProcessor_kMaxRamps ((int32_t)256)

// Converts PhonemeTokens into a ClausePlan via a multi-stage pipeline (allophones, duration, pitch).
typedef struct AudioProcessorState {
    // Working buffers  sized per-call to actual clause length in Process().
    // Buf1: raw phoneme stream from the front-end (LoadPhonemes).
    // Buf2: allophone-transformed stream (FillPhonBuf2).  Allocated at 2 buf1
    //       capacity to absorb any glottal-stop / plosive-release insertions.
    // PitchBuf: prosody events (FillPitchBuf) for PitchInterpolator.  6 buf1.
    // RampSteps: baseline declination steps across phrase resets.  Fixed at
    //            kMaxRamps because that bound is independent of clause length.
    int16_t* _phonBuf1; // stb_ds
    int64_t* _phonCtrlBuf1; // stb_ds
    int16_t* _userPitchBuf1; // stb_ds
    int32_t* _userDurBuf1; // stb_ds
    int16_t* _userNoteBuf1; // stb_ds
    int16_t* _userRateBuf1; // stb_ds
    uint8_t* _aspirationBuf1; // stb_ds
    uint8_t* _tiltBuf1; // stb_ds
    uint8_t* _effortBuf1; // stb_ds
    uint8_t* _vibDepthBuf1; // stb_ds
    uint8_t* _vibRateBuf1; // stb_ds
    uint8_t* _tremDepthBuf1; // stb_ds
    uint8_t* _tremRateBuf1; // stb_ds

    int16_t* _phonBuf2; // stb_ds
    int64_t* _phonCtrlBuf2; // stb_ds
    int16_t* _userPitchBuf2; // stb_ds
    int32_t* _userDurBuf2; // stb_ds
    int16_t* _userNoteBuf2; // stb_ds
    int16_t* _userRateBuf2; // stb_ds
    uint8_t* _aspirationBuf2; // stb_ds
    uint8_t* _tiltBuf2; // stb_ds
    uint8_t* _effortBuf2; // stb_ds
    uint8_t* _vibDepthBuf2; // stb_ds
    uint8_t* _vibRateBuf2; // stb_ds
    uint8_t* _tremDepthBuf2; // stb_ds
    uint8_t* _tremRateBuf2; // stb_ds

    int32_t* _durBuf; // stb_ds
    int16_t* _pitchBufFreq; // stb_ds
    int16_t* _pitchBufTime; // stb_ds
    int16_t* _pitchBufFlags; // stb_ds
    int16_t* _pitchBufDuration; // stb_ds
    int64_t		     _rampSteps[AudioProcessor_kMaxRamps];

    // Per-call buffer limits: set by ClearBuffers(), replace the old static
    // kPhonBuf_Red_Zone / (kPitchBufSize-1) guards.
    int32_t _phonBuf1Limit;
    int32_t _phonBuf2Limit;
    int32_t _pitchBufLimit;

    // Voice params, set from VoiceData
    int16_t _speechRate;
    int64_t _vpPitchRange; // 16.16 fixed
    int64_t _vpStressGain; // 16.16 fixed
    int16_t _vpRiseAmt;
    int32_t _vpAssertiveness; // 16.16 fixed
    int16_t _vpBaselineFall;
    int16_t _stressDurTime; // frames (already >>1 from raw)
    int64_t _vibratoDepth1;
    int64_t _vibratoDepth2;
    int64_t _vibratoFreq;
    int64_t _vpIntonation;
    int16_t _voiceNaturalPitch;
    int16_t _vpUptalkAmt;
    int16_t _vpBreakStrength;
    int16_t _vpEmphasisBoost;
    int32_t _vocalConfidence;

    // Fujisaki intonation model knobs (from VoiceData)
    int64_t _vpFujiPhraseAmp;	   // Q16 nepers
    int64_t _vpFujiPrimaryAccentAmp;   // Q16 nepers
    int64_t _vpFujiHeadAccentAmp;	   // Q16 nepers
    int64_t _vpFujiSecondaryAccentAmp; // Q16 nepers
    int64_t _vpFujiEmphaticAccentAmp;  // Q16 nepers
    int32_t _vpFujiMonoAccentDurScalePct;
    int32_t _vpFujiFinalDropPct;

    // State computed during pipeline
    int32_t _phonBuf1InIndex;
    int32_t _phonBuf2InIndex;
    int32_t _pitchBufInIndex;
    int32_t _scanIndex;
    bool	_isCompoundNoun;
    int16_t _endPunctuation;
    bool	_singing;
    // clauses already spoken in the current sentence
    // 0 for a sentence initial clause
    int16_t _clauseInSentence;
    int16_t _prevEndPunctuation;

    // Rate params
    int64_t _rateRatio;
    int64_t _rateRatioLowGain;
    int16_t _stressDuration;

    // Pitch params
    int16_t _vpBaselinePitch;
    int16_t _baselineFallStart;
    int16_t _baselineFallEnd;
    int16_t _pitchClauseStartTime;

    // Fill_Pitch_Buf helpers
    int32_t _pitchTimeOffset;
    int32_t _lastEventTime;

    // Calc_Ramp_Steps result
    int16_t _curRamp;

    // StartNew_PitchClause output
    int16_t _baselineStartOffset;
    int16_t _baselineEndOffset;
} AudioProcessorState;

void AudioProcessor_Init(AudioProcessorState* s, const VoiceData* voice);
// Releases the working buffers, the state needs Init before reuse
void AudioProcessor_Free(AudioProcessorState* s);
// Deep copy, dst must not hold buffers of its own
void AudioProcessor_Copy(AudioProcessorState* dst, const AudioProcessorState* src);

// Full pipeline: text phonemes  ClausePlan.
// out must be empty (ClausePlan_Init), the caller frees it with ClausePlan_Free.
void AudioProcessor_Process(AudioProcessorState* s, const PhonemeToken* tokens, int32_t count, int16_t endPunctuation, ClausePlan* out);

// Streaming path for singing segments.
// Bypasses all large working buffers  builds the ClausePlan directly
// from the token list in O(n) time and O(n) memory.  All tokens are expected
// to carry kSingingPhon; unrecognised SIL tokens are handled gracefully.
void AudioProcessor_ProcessSinging(AudioProcessorState* s, const PhonemeToken* tokens, int32_t count, ClausePlan* out);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_AUDIO_PROCESSOR_H
