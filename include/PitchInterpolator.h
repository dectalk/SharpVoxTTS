#ifndef SHARPVOX_PITCH_INTERPOLATOR_H
#define SHARPVOX_PITCH_INTERPOLATOR_H

#include "PhonemeDefs.h"
#include "SynthData.h"
#include "VoiceData.h"
#include "FujisakiPitchModel.h"

#include <stdbool.h>
#include <stdint.h>

// windows builds lack M_PI
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Generates F0 via the Fujisaki-Bartman model (phrase + accent commands,
// ported from TGSpeechBox) or portamento for singing.  Pitch-buffer events
// fire the phrase/accent filters; the clause is centered on its voiced-frame
// mean so Intonation/PitchRange scale the movement, not the level.

typedef struct PitchInterpolator_PitchPoint {
    int32_t frame;
    double  level;
} PitchInterpolator_PitchPoint;

typedef struct PitchInterpolatorState {
    const ClausePlan* _plan;

    // Pitch buffer tracking
    int16_t _nextPitchBufTime;
    int32_t _pitchBufOutIndex;
    int32_t _curPitchBufTime;

    // Phoneme advance (Targ path - lookahead for phoneme pitch offsets)
    int32_t _phonIndexTarg;
    int32_t _timeIntoPhonTarg;
    int32_t _curPhonDurCc;
    int32_t _phonDurDelay;

    // Phoneme pitch offsets
    int32_t _uvPhonPitchTarg;
    int32_t _phonPitchOffset1;

    // Declination ramp (linear in log-pitch = exponential F0 decay)
    int32_t _baselineStartOffset;
    int32_t _baselineEndOffset;
    int64_t _downRampOffset;
    int64_t _downRampStep;
    int64_t* _rampSteps; // stb_ds, heap so the state stays small on embedded stacks
    int32_t _curRamp;

    // Voice parameters
    int64_t _vpIntonation;
    int64_t _vpPitchRange;
    int32_t _vpBaselinePitch;

    // Fujisaki model knobs (from plan.Pitch)
    int64_t _vpFujiPhraseAmp;	       // Q16 nepers
    int64_t _vpFujiPrimaryAccentAmp;   // Q16 nepers
    int64_t _vpFujiSecondaryAccentAmp; // Q16 nepers
    int64_t _vpFujiEmphaticAccentAmp;  // Q16 nepers
    double  _vpFujiMonoAccentDurScale; // mono-syllable accent duration scale
    double  _headScale;		       // accent sizes relative to default voice
    double  _nuclearScale;
    double  _finalFallScale;
    int32_t _moraFallPitch; // pitch units

    // Vibrato
    int64_t _vibratoDepth1;
    int64_t _vibratoDepth2;
    int64_t _vibratoFreq;
    int32_t _vibratoPhase1;
    int64_t _vibNoteFreq; // sung rate fitted to current note, 0 when too short

    // Flutter: two fixed-freq oscillators (~5 Hz, ~3 Hz), difference applied post-range-scale

    // Singing state
    bool    _singing;
    bool    _hzGlide;
    bool    _musicalNoteActive;
    int64_t _portamentoAccum;
    int64_t _portamentoStep;
    bool    _newPortaTarget;
    bool    _newSentence;
    int32_t _speechRate;

    // Fujisaki-Bartman filter state (phrase + accent command filters)
    FujisakiPitchModel _fuji;
    // Smoothed boundary-tone offset (one-pole IIR over _punctOffset steps)
    int32_t _punctSmooth;
    int32_t _f0Smooth;
    bool    _f0SmoothPrime;

    // Clause-final shaping data: last vowel window for the statement drop,
    // per-word vowel counts / primary tracking, frame->phoneme lookup.
    int32_t* _wordNuclei;     // stb_ds, vowel-nucleus count per phoneme's word
    int32_t* _phonStartFrame; // stb_ds, cumulative start frame per phoneme (frame->phoneme lookup)
    int32_t  _lastVowelStartFrame;
    int32_t  _lastVowelDur;
    int32_t  _clauseFrame;
    bool     _japanese;
    int32_t  _phraseFireFrame; // clause frame of the last phrase command fire

    // Continuation-clause level offset (pitch units, pre-scaling)
    int32_t _clauseLevel;

    // Voiced-frame mean offset, precomputed in BuildFujiProsody; subtracted
    // before Intonation/PitchRange scaling so PitchHz is the clause average.
    int32_t _fujiMeanOffset;

    // Boundary tone pitch offset (comma, question, tilde), smoothed by the IIR
    int32_t _punctOffset;

    int32_t _controlF0;
    int32_t _voiceNaturalPitch;
    int64_t _curPhonCtrlSinging;

    // Debug snapshot populated each Step() - zero during singing.
    int32_t _dbgFujiExcursion;
    int32_t _dbgPhraseResp;
    int32_t _dbgAccentResp;
    int32_t _dbgBaselineOffset;
    int32_t _dbgTotalOffset;

    PitchInterpolator_PitchPoint* _commands; // stb_ds, accent level commands, nepers
    PitchInterpolator_PitchPoint* _pulls;    // stb_ds, consonant and vowel pull, semitones
} PitchInterpolatorState;

// Builds the clause prosody, plan must outlive the state
void PitchInterpolator_Init(PitchInterpolatorState* s, const ClausePlan* plan);
// Releases the buffers, the state needs Init before reuse
void PitchInterpolator_Free(PitchInterpolatorState* s);

int16_t PitchInterpolator_Step(PitchInterpolatorState* s);

void PitchInterpolator_DoNote(PitchInterpolatorState* s, int32_t phonIndex);

// Debug accessors - valid immediately after Step().
int32_t PitchInterpolator_DbgF0(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgFujiExcursion(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgPhraseResp(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgAccentResp(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgBaselineOffset(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgTotalOffset(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgPitchBufTime(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgNextPitchBufTime(const PitchInterpolatorState* s);
int32_t PitchInterpolator_DbgPitchBufOutIndex(const PitchInterpolatorState* s);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PITCH_INTERPOLATOR_H
