#ifndef SHARPVOX_PITCH_INTERPOLATOR_H
#define SHARPVOX_PITCH_INTERPOLATOR_H

#include "PhonemeDefs.h"
#include "SynthData.h"

#include <stdbool.h>
#include <stdint.h>

// windows builds lack M_PI
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Generates F0, portamento for singing, for speech a glide between pitch levels with
// highest third of clause on PitchHz. Past default Intonation/PitchRange highs stretch more than lows.

typedef struct PitchInterpolator_PitchPoint {
    int32_t frame;
    double  level; // pitch units, pulls are semitones
} PitchInterpolator_PitchPoint;

typedef struct PitchInterpolatorState {
    const ClausePlan* _plan;

    // Phoneme advance (Targ path - lookahead for phoneme pitch offsets)
    int32_t _phonIndexTarg;
    int32_t _timeIntoPhonTarg;
    int32_t _curPhonDurCc;
    int32_t _phonDurDelay;

    // Phoneme pitch offsets
    int32_t _uvPhonPitchTarg;
    int32_t _phonPitchOffset1;

    // Voice parameters
    int64_t _vpIntonation;
    int64_t _vpPitchRange;
    int32_t _vpBaselinePitch;

    // Vibrato
    int64_t _vibratoDepth;
    int64_t _vibratoFreq;
    int32_t _vibratoPhase1;
    int64_t _vibNoteFreq; // sung rate fitted to current note, 0 when too short

    // Singing state
    bool    _singing;
    bool    _hzGlide;
    bool    _musicalNoteActive;
    int64_t _portamentoAccum;
    int64_t _portamentoStep;
    bool    _newPortaTarget;
    bool    _newSentence;

    int32_t _f0Smooth;
    bool    _f0SmoothPrime;

    int16_t* _contour; // stb_ds, pitch units per frame, speech only
    int32_t  _frame;

    // Continuation-clause level offset (pitch units, pre-scaling)
    int32_t _clauseLevel;

    // raw contour level that lands on PitchHz
    int32_t _centre;
    double  _easyBottom; // semitones, lows bend below it

    int32_t _controlF0;
    int32_t _voiceNaturalPitch;
} PitchInterpolatorState;

// Builds the clause prosody, plan must outlive the state
void PitchInterpolator_Init(PitchInterpolatorState* s, const ClausePlan* plan);
// Releases the buffers, the state needs Init before reuse
void PitchInterpolator_Free(PitchInterpolatorState* s);

int16_t PitchInterpolator_Step(PitchInterpolatorState* s);

void PitchInterpolator_DoNote(PitchInterpolatorState* s, int32_t phonIndex);


#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PITCH_INTERPOLATOR_H
