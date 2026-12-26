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

// Converts PhonemeTokens into a ClausePlan via a multi-stage pipeline (allophones, duration, pitch).
typedef struct AudioProcessorState {
    // Working buffers  sized per-call to actual clause length in Process().
    // Buf1: raw phoneme stream from the front-end (LoadPhonemes).
    // Buf2: allophone-transformed stream (FillPhonBuf2).  Allocated at 2 buf1
    //       capacity to absorb any glottal-stop / plosive-release insertions.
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
    uint16_t* _rateScaleBuf; // stb_ds, Q12 frame-length scale per phoneme

    // Per-call buffer limits: set by ClearBuffers(), replace the old static
    // kPhonBuf_Red_Zone guards.
    int32_t _phonBuf1Limit;
    int32_t _phonBuf2Limit;

    // Voice params, set from VoiceData
    int16_t _speechRate;    // pace the planner works at (clamped to the natural band)
    int16_t _speechRateReq; // pace that was asked for
    int64_t _vpPitchRange; // 16.16 fixed
    int16_t _baselineTilt;
    int64_t _vibratoDepth;
    int64_t _vibratoFreq;
    int64_t _vpIntonation;
    int16_t _voiceNaturalPitch;
    int32_t _vocalConfidence;

    // State computed during pipeline
    int32_t _phonBuf1InIndex;
    int32_t _phonBuf2InIndex;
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
} AudioProcessorState;

void AudioProcessor_Init(AudioProcessorState* s, const VoiceData* voice);
// Releases the working buffers, the state needs Init before reuse
void AudioProcessor_Free(AudioProcessorState* s);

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
