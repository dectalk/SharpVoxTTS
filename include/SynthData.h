#ifndef SHARPVOX_SYNTH_DATA_H
#define SHARPVOX_SYNTH_DATA_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// High-rate pause compression for speed split
#define RateLin_kNormalRate ((int32_t)194) // matches AudioProcessor baseline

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

typedef struct PitchState {
    int16_t PhonIndexTarg;
    int16_t TimeIntoPhonTarg;
    int32_t CurPhonDurCc;
    int32_t PhonDurDelay;

    int16_t PhonPitchOffset1;

    int16_t BaselineTilt; // pitch units at clause start, opposite at end
    bool    PronounAccent;

    int64_t VpIntonation;
    int64_t VpPitchRange;
    int16_t VpBaselinePitch;

    // index of this clause within the sentence (0 = sentence-initial)
    int16_t ClauseInSentence;

    int64_t VibratoDepth;
    int64_t VibratoFreq;
    int32_t VibratoPhase1;

    int16_t Singing;
    int16_t HzGlide;
    int16_t MusicalNoteActive;
    int64_t PortamentoAccum;
    int64_t PortamentoStep;
    int16_t NewPortaTarget;
    int16_t NewSentence;
} PitchState;

// Zeroes every field
void PitchState_Init(PitchState* p);

// One clause ready to render, buffers are stb_ds arrays owned by the plan
typedef struct ClausePlan {
    int32_t  PhonBufInIndex;
    int16_t* PhonBuf;
    int64_t* PhonCtrlBuf;
    int32_t* DurBuf;
    uint16_t* RateScaleBuf; // per phoneme frame-length scale, Q12 (4096 = planned pace); NULL = 4096
    int16_t* UserPitchBuf;
    int16_t* UserNoteBuf;
    uint8_t* AspirationBuf;
    uint8_t* TiltBuf;
    uint8_t* EffortBuf;
    uint8_t* VibDepthBuf;
    uint8_t* VibRateBuf;
    uint8_t* TremDepthBuf;
    uint8_t* TremRateBuf;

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
