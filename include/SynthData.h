#ifndef SHARPVOX_SYNTH_DATA_H
#define SHARPVOX_SYNTH_DATA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// High-rate intelligibility. Janse et al. (2003) found that at extreme
// speech rates uniform (linear) time-scaling is more intelligible than
// the natural non-linear pattern, so these helpers blend the duration model
// toward linear as the rate climbs. Frac is 0 at/below kStart and 1.0 (65536)
// at/above kFull; between, the natural incompressible timing is kept.

// kStart/kFull overridable via -D at build time; defaults are the shipped values.
#ifndef SVX_LIN_START
#define SVX_LIN_START 150
#endif
#ifndef SVX_LIN_FULL
#define SVX_LIN_FULL 350
#endif
#define RateLin_kNormalRate ((int32_t)194)	     // matches AudioProcessor baseline
#define RateLin_kStart	    ((int32_t)SVX_LIN_START) // wpm: below this, natural timing
#define RateLin_kFull	    ((int32_t)SVX_LIN_FULL)  // wpm: at/above this, fully linear

// Q16 blend fraction in [0, 65536].
static inline int32_t RateLin_FracQ16(int32_t rate) {
    if(rate <= RateLin_kStart) return 0;
    if(rate >= RateLin_kFull) return 65536;
    return (int32_t)(((int64_t)(rate - RateLin_kStart) << 16) / (RateLin_kFull - RateLin_kStart));
}

// Q16 multiplier for fixed-length events (formant transition ramps, stop
// bursts) so they shrink toward the linear tempo ratio kNormalRate/rate at
// high rates instead of keeping their absolute textbook length. 1.0 when
// the blend is inactive.
static inline int32_t RateLin_EventScaleQ16(int32_t rate) {
    int32_t frac = RateLin_FracQ16(rate);
    if(frac == 0 || rate <= 0) return 65536;
    int64_t ratioQ16 = ((int64_t)RateLin_kNormalRate << 16) / rate;
    return (int32_t)(65536 + (((ratioQ16 - 65536) * frac) >> 16));
}

static inline uint64_t RateLin_Isqrt64(uint64_t x) {
    uint64_t res = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while(bit > x) bit >>= 2;
    while(bit != 0) {
        if(x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

static inline int32_t RateLin_PauseKeepQ16(int32_t rate) {
    if(rate <= RateLin_kNormalRate || rate <= 0) return 65536;
    // sqrt(kNormalRate / rate) in Q16, via a Q32 ratio and integer sqrt.
    return (int32_t)RateLin_Isqrt64(((int64_t)RateLin_kNormalRate << 32) / rate);
}

#define PitchState_kNumRampSteps 256

typedef struct PitchState {
    int16_t NextPitchBufTime;
    int16_t PitchBufOutIndex;
    int16_t CurPitchBufTime;

    int16_t PhonIndexTarg;
    int16_t TimeIntoPhonTarg;
    int32_t CurPhonDurCc;
    int32_t PhonDurDelay;

    int16_t PhonPitchOffset1;

    int16_t BaselineStartOffset;
    int16_t BaselineEndOffset;

    int64_t DownRampOffset;
    int64_t DownRampStep;
    int64_t RampSteps[PitchState_kNumRampSteps];
    int16_t CurRamp;

    int64_t VpIntonation;
    int64_t VpPitchRange;
    int16_t VpBaselinePitch;

    // Fujisaki intonation model knobs (Q16 neper amplitudes / percent scales)
    int64_t FujisakiPhraseAmpQ16;
    int64_t FujisakiPrimaryAccentAmpQ16;
    int64_t FujisakiHeadAccentAmpQ16;
    int64_t FujisakiSecondaryAccentAmpQ16;
    int64_t FujisakiEmphaticAccentAmpQ16;
    int32_t FujisakiMonoAccentDurScalePct;
    int32_t FujisakiFinalDropPct;
    // index of this clause within the sentence (0 = sentence-initial)
    int16_t ClauseInSentence;

    int64_t VibratoDepth1;
    int64_t VibratoDepth2;
    int64_t VibratoFreq;
    int32_t VibratoPhase1;

    int16_t Singing;
    int16_t HzGlide;
    int16_t MusicalNoteActive;
    int64_t PortamentoAccum;
    int64_t PortamentoStep;
    int16_t NewPortaTarget;
    int16_t NewSentence;
    int16_t SpeechRate;
} PitchState;

// Zeroes every field
void PitchState_Init(PitchState* p);

// One clause ready to render, buffers are stb_ds arrays owned by the plan
typedef struct ClausePlan {
    int32_t  PhonBufInIndex;
    int16_t* PhonBuf;
    int64_t* PhonCtrlBuf;
    int32_t* DurBuf;
    int16_t* UserPitchBuf;
    int16_t* UserNoteBuf;
    uint8_t* AspirationBuf;
    uint8_t* TiltBuf;
    uint8_t* EffortBuf;
    uint8_t* VibDepthBuf;
    uint8_t* VibRateBuf;
    uint8_t* TremDepthBuf;
    uint8_t* TremRateBuf;

    uint32_t PitchBufInIndex;
    int16_t* PitchBufFreq;
    int16_t* PitchBufTime;
    int16_t* PitchBufFlags;
    int16_t* PitchBufDuration;

    // Clause-terminating punctuation (_Period_, _Quest_, ...; 0 = none)
    int16_t EndPunctuation;

    PitchState Pitch;
} ClausePlan;

// Zeroes every field, buffers start unallocated
void ClausePlan_Init(ClausePlan* plan);
// Releases the buffers, the plan needs Init before reuse
void ClausePlan_Free(ClausePlan* plan);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_SYNTH_DATA_H
