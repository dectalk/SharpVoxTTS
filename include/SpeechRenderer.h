#ifndef SHARPVOX_SPEECH_RENDERER_H
#define SHARPVOX_SPEECH_RENDERER_H

#include "PhonemeDefs.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "Tables.h"
#include "Frame.h"
#include "PitchInterpolator.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Converts phonemes into Synthesizer frames using Klatt (1980) and Klatt & Klatt (1990) models.
//
// Parallel control blocks with HEAD and TAIL ramps ensure continuous parameter trajectory blending.
//
// Acoustic locus theory (Liberman 1954, Delattre 1955) used for F2 formant transitions.
//
// Diphthong and glide nuclei (Lehiste & Peterson 1961) modeled as 4-point formant trajectories.
//
// Plosive release voicing timed using Voice-Onset-Time (Lisker & Abramson 1964, Klatt 1975).

// Control block indices
#define SpeechRenderer_kF1 ((int32_t)0)
#define SpeechRenderer_kF2 ((int32_t)1)
#define SpeechRenderer_kF3 ((int32_t)2)
#define SpeechRenderer_kBW1 ((int32_t)3)
#define SpeechRenderer_kBW2 ((int32_t)4)
#define SpeechRenderer_kBW3 ((int32_t)5)
#define SpeechRenderer_kFNZ ((int32_t)6)
#define SpeechRenderer_kAV ((int32_t)7)
#define SpeechRenderer_kAF ((int32_t)8)
#define SpeechRenderer_kAp2 ((int32_t)9)
#define SpeechRenderer_kAp3 ((int32_t)10)
#define SpeechRenderer_kAp4 ((int32_t)11)
#define SpeechRenderer_kAp5 ((int32_t)12)
#define SpeechRenderer_kAp6 ((int32_t)13)
#define SpeechRenderer_kAB ((int32_t)14)

// minimum F3-F2 separation in SaveFrame
#define SpeechRenderer_kMinF3F2Separation ((int32_t)300)

// release aspiration for voiceless stops
#define SpeechRenderer_kPostStopAspiration ((uint8_t)12)
#define SpeechRenderer_kReleaseFrication ((uint8_t)8)
#define SpeechRenderer_kAspirationLevel ((uint8_t)38)
#define SpeechRenderer_kBurstBoost ((uint8_t)6)
#define SpeechRenderer_kRejoinReleaseMs ((int32_t)60)
#define SpeechRenderer_kGReleaseLevel ((uint8_t)30)
#define SpeechRenderer_kGReleaseLagMs ((int32_t)15)

// Voicing table cut for nasal murmur (table units, ~0.5 dB each) so nasals dip below neighbouring vowels, pause-final nasals and syllabic EN take a lighter cut.
#define SpeechRenderer_kNasalVoicingCut ((int16_t)16)
#define SpeechRenderer_kFinalNasalVoicingCut ((int16_t)8)
#define SpeechRenderer_kSyllabicNasalVoicingCut ((int16_t)10)
#define SpeechRenderer_kNasalVowelPct ((int32_t)75) // share of the nasal zero shift in a nasal vowel

// Block type constants (match Tables.ControlBlockTypeTable)
#define SpeechRenderer_kFreqType ((int32_t)0)
#define SpeechRenderer_kBWType ((int32_t)1)
#define SpeechRenderer_kFNZType ((int32_t)2)
#define SpeechRenderer_kSourceAmpType ((int32_t)3)
#define SpeechRenderer_kResonAmpType ((int32_t)4)

typedef struct SpeechRenderer_ControlBlock {
    int16_t curP_START_Targ;
    int16_t curP_END_Targ;
    int16_t prevP_END_Targ;
    int16_t nextP_START_Targ;
    int32_t prevTailLevel;
    float   pullPrev, pullNext; // Hz the neighbours add at this frame
    int32_t curTarget_TIME;
    int32_t curTarget_STEP;
    int32_t curTarget_OFFS;
    int32_t HEAD_offs;
    int32_t HEAD_step;
    int32_t TAIL_offs;
    int32_t TAIL_step;
    int32_t TAIL_START_time;
    int32_t onset_END_TIME;
    int16_t onset_VAL;
    int32_t ptrToTargetList; // index into _diphEntries, -1 = no list
} SpeechRenderer_ControlBlock;

typedef struct SpeechRendererState {
    VoiceData	      _voice;
    const ClausePlan* _plan;

    SpeechRenderer_ControlBlock _cb[15];
    int16_t		        _controlData[15];
    int32_t		        _diphEntries[4096];
    int32_t		        _nextDiphEntryIdx;

    // Current-phoneme context
    int32_t  _curPhon, _prevPhon, _nextPhon, _prev2Phon;
    int32_t  _nextPhonDur;
    float    _breath; // lung pressure, runs down while speaking and refills on a breath
    float    _pulse;  // stress pulse on top of it
    bool     _singStarted;
    float    _singCmd, _singPs, _singVel, _singRef; // sung pressure, intended, actual and its rate (drive units), last note's intent
    uint32_t _curPhonFlags, _prevPhonFlags, _nextPhonFlags, _prev2PhonFlags;
    int64_t  _curPhonCtrl, _prevPhonCtrl, _nextPhonCtrl, _prev2PhonCtrl;
    int32_t  _curPhonDur;
    int32_t  _curPhonMaxDur;
    int64_t  _curPhonPctOfMaxDur;
    int64_t  _curPhonPctOfMaxDur1;
    int64_t  _curPhonPctOfMaxDur2;

    // Shared state written by InitCtrlsForNewPhon and consumed by HeadRules/TailRules
    int32_t _transLevel;
    int32_t _transTime;
    int32_t _curBlockIndex;

    // Q16 scale for fixed-length events (formant transition ramps and stop
    // bursts) so they shrink toward the linear tempo at high rates instead of
    // holding their textbook length. 1.0 (65536) below the linearization threshold.
    int32_t _transRateScaleQ16;
    float   _pullFade; // per frame

    int32_t _vowCoreFrames;

    int32_t _durDoneInPhon;
    int16_t _tapOpenAv, _tapOpenF1;
    int32_t _avOffs, _avDrop;
    int32_t _curPhonBufIndex;
    bool    _startingNewPhon;
    bool    _bigBang;

    // Klattsch parameters in 16.16 fixed point, linearly interpolated per frame.
    // Parameterization follows the KLSYN88 source model (Klatt & Klatt 1990).
    int32_t _curKlattsch[7];
    int32_t _klattschStep[7];

    // Voice-dependent tables and parameters
    const int16_t* _envelopeListTable;
    const int16_t* _locusTable;
    const int16_t* _voiceAmplitudeVoicingTable;
    const int16_t* _voiceNoiseAmplitudeTable;
    int32_t	   _locusOffset;
    int32_t	   _voiceBWgain1;
    int32_t	   _voiceBWgain2;
    int32_t	   _voiceBWgain3;
    float	   _tractScale;
    float	   _formantShift[3]; // octaves, eased toward the current phoneme
    uint8_t	   _voiceTremDepth;
    uint8_t	   _voiceTremRate;
    bool	   _male;
} SpeechRendererState;

// Owns no heap memory, so a plain struct copy is a full copy
void SpeechRenderer_Init(SpeechRendererState* s, const VoiceData* voice);

// Converts 6-bit log-domain amplitude (Klatt 1980) to a linear multiplier via lookup.
int16_t SpeechRenderer_LogToLin(int16_t v);

// Renders a clause frame by frame, onFrame returns false to stop early.
// Clause state is always released before return, so callers must not unwind through it.
void SpeechRenderer_RenderStreaming(SpeechRendererState* s, const ClausePlan* plan, bool (*onFrame)(const Frame* frame, void* user), void* user);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_SPEECH_RENDERER_H
