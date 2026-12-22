#include "../include/AudioProcessor.h"
#include "../include/stb_ds.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// Private implementation constants
#define AudioProcessor_kFrameTime ((int32_t)(5))
#define AudioProcessor_kNormalPitch ((int32_t)(579))
#define AudioProcessor_kDur_One ((int32_t)(0x100))
#define AudioProcessor_kDurStepRes ((int32_t)(8))
#define AudioProcessor_kNormal_Speech_Rate ((int32_t)(194)) // wpm the unscaled English duration model speaks at
#define AudioProcessor_kMora_Speech_Rate ((int32_t)(160)) // wpm the Japanese mora targets were tuned at
#define AudioProcessor_kMinRate ((int32_t)(40))
// Portuguese tap vowels, before tap in obstruent clusters and after coda tap
#define AudioProcessor_kClusterVowelMs ((int32_t)(20))
#define AudioProcessor_kCodaVowelMs ((int32_t)(30))
// Post-scale duration floor for sonorant consonants (Klatt 1976
// incompressibility). Below this a nasal/liquid/glide has no time for its
// formant target to register at extreme rate. Overridable via -D at build time.
#ifndef SVX_MIN_SONORANT_FRAMES
#define SVX_MIN_SONORANT_FRAMES 2
#endif
#define AudioProcessor_kMinSonorantFrames ((int32_t)(SVX_MIN_SONORANT_FRAMES))
#define AudioProcessor_k1pct ((int32_t)(655))

// Hz-based pitch offsets from kNormalPitch
#define AudioProcessor_kHZ_4 ((int32_t)(591 - AudioProcessor_kNormalPitch)) // 12
#define AudioProcessor_kHZ_6 ((int32_t)(597 - AudioProcessor_kNormalPitch)) // 18
#define AudioProcessor_kHZ_7 ((int32_t)(600 - AudioProcessor_kNormalPitch)) // 21
#define AudioProcessor_kHZ_9 ((int32_t)(606 - AudioProcessor_kNormalPitch)) // 27
#define AudioProcessor_kHZ_10 ((int32_t)(608 - AudioProcessor_kNormalPitch)) // 29
#define AudioProcessor_kHZ_12 ((int32_t)(614 - AudioProcessor_kNormalPitch)) // 35
#define AudioProcessor_kHZ_14 ((int32_t)(620 - AudioProcessor_kNormalPitch)) // 41
#define AudioProcessor_kHZ_18 ((int32_t)(630 - AudioProcessor_kNormalPitch)) // 51
#define AudioProcessor_kHZ_20 ((int32_t)(636 - AudioProcessor_kNormalPitch)) // 57
#define AudioProcessor_kHZ_28 ((int32_t)(656 - AudioProcessor_kNormalPitch)) // 77

// accent and boundary tone placement,  Onsets are frames relative to the vowel start
// accent commands lead the stressed vowel by 15-20 ms
#define AudioProcessor_kJapaneseAccentOnset ((int16_t)(-8))
// boundary tone targets in pitch units, yes/no question rise
// start end and comma continuation rise.
#define AudioProcessor_kQuestRiseStart ((int16_t)(39))
#define AudioProcessor_kQuestRiseEnd ((int16_t)(85))
#define AudioProcessor_kContRiseStart ((int16_t)(20))
#define AudioProcessor_kContRiseEnd ((int16_t)(57))

typedef enum AudioProcessor_Manner { AudioProcessor_kVoicedStop, AudioProcessor_kVoicelessStop, AudioProcessor_kVoicedFric, AudioProcessor_kVoicelessFric, AudioProcessor_kFlap, AudioProcessor_kVoicedAffricate, AudioProcessor_kVoicelessAffricate, AudioProcessor_kNasal, AudioProcessor_kLiquid, AudioProcessor_kGlide, AudioProcessor_kNoManner } AudioProcessor_Manner;

// std::min and std::max order
static inline int32_t AudioProcessor_MinI32(int32_t a, int32_t b) {
    return (b < a) ? b : a;
}
static inline int32_t AudioProcessor_MaxI32(int32_t a, int32_t b) {
    return (a < b) ? b : a;
}

// std::vector assign, resize and copy on stb_ds arrays
#define AudioProcessor_Assign(a, n, v)                         \
    do {                                                       \
        arrsetlen((a), (n));                                   \
        for(int32_t assignI = 0; assignI < (n); assignI++) {   \
            (a)[assignI] = (v);                                \
        }                                                      \
    } while(0)
// moves the array into dst resized to n, new slots zeroed like std::vector::resize
#define AudioProcessor_Move(dst, a, n)                                                \
    do {                                                                              \
        size_t moveOld = arrlenu(a);                                                  \
        arrsetlen((a), (n));                                                          \
        if((size_t)(n) > moveOld) {                                                   \
            memset((a) + moveOld, 0, ((size_t)(n) - moveOld) * sizeof(*(a)));         \
        }                                                                             \
        (dst) = (a);                                                                  \
        (a)   = NULL;                                                                 \
    } while(0)
#define AudioProcessor_Dup(dst, a)                                                    \
    do {                                                                              \
        (dst) = NULL;                                                                 \
        if(arrlenu(a) > 0) {                                                          \
            arrsetlen((dst), arrlenu(a));                                             \
            memcpy((dst), (a), arrlenu(a) * sizeof(*(a)));                            \
        }                                                                             \
    } while(0)

static void AudioProcessor_InitFromVoice(AudioProcessorState* s, const VoiceData* vd);
static void AudioProcessor_ClearBuffers(AudioProcessorState* s, int32_t tokenCount);
static void AudioProcessor_InitRateParams(AudioProcessorState* s);
static void AudioProcessor_InitPitchParams(AudioProcessorState* s);
static int16_t AudioProcessor_HzToPitch(int16_t hz);
static void AudioProcessor_BuildClausePlan(AudioProcessorState* s, ClausePlan* out);
static int16_t AudioProcessor_GetPhon2(AudioProcessorState* s, int32_t i);
static int64_t AudioProcessor_GetCtrl2(AudioProcessorState* s, int32_t i);
static uint32_t AudioProcessor_GetPhonFlags1(AudioProcessorState* s, int32_t i);
static void AudioProcessor_LoadPhonemes(AudioProcessorState* s, const PhonemeToken* tokens, int32_t count);
static void AudioProcessor_FlagPhonBuf1(AudioProcessorState* s);
static void AudioProcessor_MarkSyllable(AudioProcessorState* s);
static void AudioProcessor_MarkBoundry(AudioProcessorState* s);
static void AudioProcessor_MarkSyllableStart(AudioProcessorState* s);
static int32_t AudioProcessor_FindNextWordBound(AudioProcessorState* s, int32_t index);
static bool AudioProcessor_IfConsonantCluster(int16_t c1, int16_t c2);
static void AudioProcessor_FillPhonBuf2(AudioProcessorState* s);
static AudioProcessor_Manner AudioProcessor_MannerOf(int16_t p);
static int32_t AudioProcessor_StressOf(int64_t ctrl);
static bool AudioProcessor_SilentAt(AudioProcessorState* s, int32_t i);
static bool AudioProcessor_VowelAt(AudioProcessorState* s, int32_t i);
static bool AudioProcessor_WordStartAt(AudioProcessorState* s, int32_t i);
static double AudioProcessor_EnglishDurationMs(AudioProcessorState* s, int32_t i);
static double AudioProcessor_PortugueseVowelMs(int16_t phon, bool stressed, int32_t phrase, int32_t toPause);
static void AudioProcessor_ModDuration(AudioProcessorState* s);
static bool AudioProcessor_UseRateTimeline(AudioProcessorState* s);
static void AudioProcessor_Rescale(AudioProcessorState* s, bool pauses, int32_t target, int32_t source);
static void AudioProcessor_ApplyRateTimeline(AudioProcessorState* s);
static void AudioProcessor_FlushJapaneseClause(AudioProcessorState* s, const int32_t* vowelIdx, int32_t* vowelCount, bool* inJp, bool* assigned);
static void AudioProcessor_JapanesePitchAssign(AudioProcessorState* s);
static void AudioProcessor_PitchRaiseAndFall(AudioProcessorState* s);
static int32_t AudioProcessor_CountVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex);
static int32_t AudioProcessor_CountStressVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex);
static int32_t AudioProcessor_CountAnyStressVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex);
static bool AudioProcessor_AnyStressVowelsRemain(AudioProcessorState* s, int32_t curIndex);
static uint32_t AudioProcessor_PhonemeFeatureFlagsSafe(int16_t p);
static void AudioProcessor_CalcRampSteps(AudioProcessorState* s);
static void AudioProcessor_FillPitchBuf(AudioProcessorState* s);
static void AudioProcessor_StorePitchEvent(AudioProcessorState* s, int16_t amplitude, int32_t duration, int16_t time, int16_t flags);
static void AudioProcessor_StartNewPitchClause(AudioProcessorState* s);
static void AudioProcessor_StretchLastWordForTilde(AudioProcessorState* s);
static void AudioProcessor_InsertSlot(AudioProcessorState* s, int32_t at);
static void AudioProcessor_CopyKlattsch(AudioProcessorState* s, int32_t dst, int32_t src);
static void AudioProcessor_InsertPlosiveRelease(AudioProcessorState* s);
static void AudioProcessor_InsertClusterVowel(AudioProcessorState* s);

// Slots that have no name are NULL.
const char* const AudioProcessor_PhonemeNamesTable[] = {
    /* 0 */ "IY",
    /* 1 */ "IH",
    /* 2 */ "EH",
    /* 3 */ "AE",
    /* 4 */ "IX",
    /* 5 */ "AX",
    /* 6 */ "ER",
    /* 7 */ "AH",
    /* 8 */ "AA",
    /* 9 */ "AO",
    /* 10 */ "UH",
    /* 11 */ "UW",
    /* 12 */ "EY",
    /* 13 */ "AY",
    /* 14 */ "OY",
    /* 15 */ "AW",
    /* 16 */ "OW",
    /* 17 */ "YU",
    /* 18 */ "IR",
    /* 19 */ "XR",
    /* 20 */ "AR",
    /* 21 */ "OR",
    /* 22 */ "UR",
    /* 23 SIL */ NULL,
    /* 24 */ "M",
    /* 25 */ "N",
    /* 26 */ "NG",
    /* 27 */ "W",
    /* 28 */ "Y",
    /* 29 */ "R",
    /* 30 */ "L",
    /* 31 */ "RX",
    /* 32 */ "LX",
    /* 33 */ "EL",
    /* 34 */ "EN",
    /* 35 */ "F",
    /* 36 */ "V",
    /* 37 */ "TH",
    /* 38 */ "DH",
    /* 39 */ "S",
    /* 40 */ "Z",
    /* 41 */ "SH",
    /* 42 */ "ZH",
    /* 43 */ "HH",
    /* 44 */ "P",
    /* 45 */ "B",
    /* 46 */ "T",
    /* 47 */ "D",
    /* 48 */ "K",
    /* 49 */ "G",
    /* 50 */ "CH",
    /* 51 */ "JH",
    /* 52 */ "TX",
    /* 53 */ "DX",
    /* 54 */ "QX",
    /* 55 */ "DD",
    /* 56 */ "AYX",
    /* 57 */ "EYX",
    /* 58 */ "OYX",
    /* 59 */ "AWX",
    /* 60 */ "OWX",
    /* 61 */ "YUX",
    /* 62 */ "JP_A",
    /* 63 */ "JP_I",
    /* 64 */ "JP_U",
    /* 65 */ "JP_E",
    /* 66 */ "JP_O",
    /* 67 */ NULL,
    /* 68 */ NULL,
    /* 69 */ NULL,
    /* 70 */ NULL,
    /* 71 */ NULL,
    /* 72 */ NULL,
    /* 73 */ NULL,
    /* 74 */ NULL,
    /* 75 */ NULL,
    /* 76 */ NULL,
    /* 77 */ NULL,
    /* 78 */ NULL,
    /* 79 */ NULL,
    /* 80 */ NULL,
    /* 81 */ NULL,
    /* 82 */ NULL,
    /* 83 */ NULL,
    /* 84 */ NULL,
    /* 85 */ NULL,
    /* 86 */ NULL,
    /* 87 */ NULL,
    /* 88 */ NULL,
    /* 89 */ NULL,
    /* 90 */ NULL,
    /* 91 */ NULL,
    /* 92 */ NULL,
    /* 93 */ NULL,
    /* 94 */ "PT_AA",
    /* 95 */ "PT_EY",
    /* 96 */ "PT_EH",
    /* 97 */ "PT_IY",
    /* 98 */ "PT_OW",
    /* 99 */ "PT_AO",
    /* 100 */ "PT_UW",
    /* 101 */ "PT_AX",
    /* 102 */ "PT_IH",
    /* 103 */ "PT_UH",
    /* 104 */ "PT_AXN",
    /* 105 */ "PT_EYN",
    /* 106 */ "PT_IYN",
    /* 107 */ "PT_OWN",
    /* 108 */ "PT_UWN",
    /* 109 */ "PT_YN",
    /* 110 */ "PT_WN",
    /* 111 */ "PT_DX",
    /* 112 */ "PT_KH",
    /* 113 */ "ES_AA",
    /* 114 */ "ES_EY",
    /* 115 */ "ES_IY",
    /* 116 */ "ES_OW",
    /* 117 */ "ES_UW",
    /* 118 */ "ES_P",
    /* 119 */ "ES_B",
    /* 120 */ "ES_T",
    /* 121 */ "ES_D",
    /* 122 */ "ES_K",
    /* 123 */ "ES_G",
    /* 124 */ "ES_F",
    /* 125 */ "ES_V",
    /* 126 */ "ES_TH",
    /* 127 */ "ES_DH",
    /* 128 */ "ES_S",
    /* 129 */ "ES_Z",
    /* 130 */ "ES_SH",
    /* 131 */ "ES_ZH",
    /* 132 */ "ES_CH",
    /* 133 */ "ES_JH",
    /* 134 */ "ES_X",
    /* 135 */ "ES_M",
    /* 136 */ "ES_N",
    /* 137 */ "ES_NY",
    /* 138 */ "ES_NG",
    /* 139 */ "ES_L",
    /* 140 */ "ES_LY",
    /* 141 */ "ES_R",
    /* 142 */ "ES_RR",
    /* 143 */ "ES_Y",
    /* 144 */ "ES_W",
    /* 145 */ "ES_BETA",
    /* 146 */ "ES_GAMMA",
    /* 147 */ "ES_YOD",
};
const int32_t AudioProcessor_PhonemeNamesCount = sizeof(AudioProcessor_PhonemeNamesTable) / sizeof(AudioProcessor_PhonemeNamesTable[0]);

// Init

void AudioProcessor_Init(AudioProcessorState* s, const VoiceData* voice) {
    // CalcRampSteps only fills one entry per phrase reset; zero the rest so
    // PitchInterpolator never reads garbage when resets outnumber ramps.
    memset(s, 0, sizeof(*s));
    s->_endPunctuation	    = _Period_;
    s->_prevEndPunctuation = _Period_;
    AudioProcessor_InitFromVoice(s, voice);
}

void AudioProcessor_Free(AudioProcessorState* s) {
    arrfree(s->_phonBuf1);
    arrfree(s->_phonCtrlBuf1);
    arrfree(s->_userPitchBuf1);
    arrfree(s->_userDurBuf1);
    arrfree(s->_userNoteBuf1);
    arrfree(s->_userRateBuf1);
    arrfree(s->_aspirationBuf1);
    arrfree(s->_tiltBuf1);
    arrfree(s->_effortBuf1);
    arrfree(s->_vibDepthBuf1);
    arrfree(s->_vibRateBuf1);
    arrfree(s->_tremDepthBuf1);
    arrfree(s->_tremRateBuf1);
    arrfree(s->_phonBuf2);
    arrfree(s->_phonCtrlBuf2);
    arrfree(s->_userPitchBuf2);
    arrfree(s->_userDurBuf2);
    arrfree(s->_userNoteBuf2);
    arrfree(s->_userRateBuf2);
    arrfree(s->_aspirationBuf2);
    arrfree(s->_tiltBuf2);
    arrfree(s->_effortBuf2);
    arrfree(s->_vibDepthBuf2);
    arrfree(s->_vibRateBuf2);
    arrfree(s->_tremDepthBuf2);
    arrfree(s->_tremRateBuf2);
    arrfree(s->_durBuf);
    arrfree(s->_pitchBufFreq);
    arrfree(s->_pitchBufTime);
    arrfree(s->_pitchBufFlags);
    arrfree(s->_pitchBufDuration);
}

void AudioProcessor_Copy(AudioProcessorState* dst, const AudioProcessorState* src) {
    *dst = *src;
    AudioProcessor_Dup(dst->_phonBuf1, src->_phonBuf1);
    AudioProcessor_Dup(dst->_phonCtrlBuf1, src->_phonCtrlBuf1);
    AudioProcessor_Dup(dst->_userPitchBuf1, src->_userPitchBuf1);
    AudioProcessor_Dup(dst->_userDurBuf1, src->_userDurBuf1);
    AudioProcessor_Dup(dst->_userNoteBuf1, src->_userNoteBuf1);
    AudioProcessor_Dup(dst->_userRateBuf1, src->_userRateBuf1);
    AudioProcessor_Dup(dst->_aspirationBuf1, src->_aspirationBuf1);
    AudioProcessor_Dup(dst->_tiltBuf1, src->_tiltBuf1);
    AudioProcessor_Dup(dst->_effortBuf1, src->_effortBuf1);
    AudioProcessor_Dup(dst->_vibDepthBuf1, src->_vibDepthBuf1);
    AudioProcessor_Dup(dst->_vibRateBuf1, src->_vibRateBuf1);
    AudioProcessor_Dup(dst->_tremDepthBuf1, src->_tremDepthBuf1);
    AudioProcessor_Dup(dst->_tremRateBuf1, src->_tremRateBuf1);
    AudioProcessor_Dup(dst->_phonBuf2, src->_phonBuf2);
    AudioProcessor_Dup(dst->_phonCtrlBuf2, src->_phonCtrlBuf2);
    AudioProcessor_Dup(dst->_userPitchBuf2, src->_userPitchBuf2);
    AudioProcessor_Dup(dst->_userDurBuf2, src->_userDurBuf2);
    AudioProcessor_Dup(dst->_userNoteBuf2, src->_userNoteBuf2);
    AudioProcessor_Dup(dst->_userRateBuf2, src->_userRateBuf2);
    AudioProcessor_Dup(dst->_aspirationBuf2, src->_aspirationBuf2);
    AudioProcessor_Dup(dst->_tiltBuf2, src->_tiltBuf2);
    AudioProcessor_Dup(dst->_effortBuf2, src->_effortBuf2);
    AudioProcessor_Dup(dst->_vibDepthBuf2, src->_vibDepthBuf2);
    AudioProcessor_Dup(dst->_vibRateBuf2, src->_vibRateBuf2);
    AudioProcessor_Dup(dst->_tremDepthBuf2, src->_tremDepthBuf2);
    AudioProcessor_Dup(dst->_tremRateBuf2, src->_tremRateBuf2);
    AudioProcessor_Dup(dst->_durBuf, src->_durBuf);
    AudioProcessor_Dup(dst->_pitchBufFreq, src->_pitchBufFreq);
    AudioProcessor_Dup(dst->_pitchBufTime, src->_pitchBufTime);
    AudioProcessor_Dup(dst->_pitchBufFlags, src->_pitchBufFlags);
    AudioProcessor_Dup(dst->_pitchBufDuration, src->_pitchBufDuration);
}

static void AudioProcessor_InitFromVoice(AudioProcessorState* s, const VoiceData* vd) {
    s->_speechRate	   = vd->Rate;
    s->_vpRiseAmt	   = vd->RiseAmt;
    s->_vpAssertiveness   = vd->Assertiveness;
    s->_vpBaselineFall	   = vd->BaselineFall;
    s->_stressDurTime	   = vd->StressDurTime;
    s->_vpPitchRange	   = ((int64_t)vd->PitchRange << 16) / 100;
    s->_vpStressGain	   = ((int64_t)vd->StressGain << 16) * 3 / 2 / 100;
    s->_vibratoDepth1	   = ((int64_t)vd->VibratoDepth1Raw << 16) / 1000;
    s->_vibratoDepth2	   = ((int64_t)vd->VibratoDepth2Raw << 16) / 1000;
    int64_t vf	   = ((int64_t)vd->VibratoFreqRaw << 16) / 10;
    s->_vibratoFreq	   = (vf * 256) / 200;
    s->_vpIntonation	   = ((int64_t)vd->Intonation << 16) / 100;
    s->_voiceNaturalPitch = AudioProcessor_HzToPitch(vd->PitchHz);
    s->_vpUptalkAmt	   = vd->UptalkAmt;
    s->_vpBreakStrength   = vd->BreakStrength;
    s->_vpEmphasisBoost   = vd->EmphasisBoost;
    s->_vocalConfidence   = vd->VocalConfidence;

    s->_vpFujiPhraseAmp	     = vd->FujisakiPhraseAmpQ16;
    s->_vpFujiPrimaryAccentAmp	     = vd->FujisakiPrimaryAccentAmpQ16;
    s->_vpFujiHeadAccentAmp	     = vd->FujisakiHeadAccentAmpQ16;
    s->_vpFujiSecondaryAccentAmp    = vd->FujisakiSecondaryAccentAmpQ16;
    s->_vpFujiEmphaticAccentAmp     = vd->FujisakiEmphaticAccentAmpQ16;
    s->_vpFujiMonoAccentDurScalePct = vd->FujisakiMonoAccentDurScalePct;
    s->_vpFujiFinalDropPct	     = vd->FujisakiFinalDropPct;
}

// Public entry point.
// Runs the full pipeline and returns a ClausePlan ready for SpeechRenderer.

void AudioProcessor_Process(AudioProcessorState* s, const PhonemeToken* tokens, int32_t count, int16_t endPunctuation, ClausePlan* out) {
    s->_endPunctuation = endPunctuation;
    s->_singing	= false;
    // a clause continues the sentence when the previous one ended on a comma or break
    if(s->_prevEndPunctuation == _Comma_ || s->_prevEndPunctuation == 0) {
        if(s->_clauseInSentence < 16) s->_clauseInSentence++;
    } else {
        s->_clauseInSentence = 0;
    }
    s->_prevEndPunctuation = endPunctuation;

    AudioProcessor_ClearBuffers(s, count);
    AudioProcessor_InitRateParams(s);
    AudioProcessor_InitPitchParams(s);

    AudioProcessor_LoadPhonemes(s, tokens, count);
    AudioProcessor_FlagPhonBuf1(s);
    AudioProcessor_FillPhonBuf2(s);
    AudioProcessor_JapanesePitchAssign(s);
    AudioProcessor_PitchRaiseAndFall(s);
    AudioProcessor_ModDuration(s);
    AudioProcessor_StretchLastWordForTilde(s);
    AudioProcessor_CalcRampSteps(s);
    AudioProcessor_FillPitchBuf(s);
    AudioProcessor_StartNewPitchClause(s);
    AudioProcessor_InsertPlosiveRelease(s);
    AudioProcessor_InsertClusterVowel(s);

    AudioProcessor_BuildClausePlan(s, out);
}

// Pipeline setup helpers

static void AudioProcessor_ClearBuffers(AudioProcessorState* s, int32_t tokenCount) {
    // Size buffers to the actual clause length plus a safety margin:
    //   buf1:   raw phoneme slots  tokens + initial SIL + trailing SIL + lookahead writes
    //   buf2:   allophone output  2 buf1 to absorb insertions (glottal stop, plosive release)
    //   pitch:  prosody events  6 buf1, matching the historical kPitchBufSize ratio
    const int32_t buf1N  = tokenCount + 16;
    const int32_t buf2N  = tokenCount * 2 + 16;
    const int32_t pitchN = tokenCount * 6 + 16;

    // Limits replace the old static kPhonBuf_Red_Zone / (kPitchBufSize-1) guards.
    s->_phonBuf1Limit = buf1N - 10;
    s->_phonBuf2Limit = buf2N - 10;
    s->_pitchBufLimit = pitchN - 1;

    AudioProcessor_Assign(s->_phonBuf1, buf1N, (int16_t)_SIL_);
    AudioProcessor_Assign(s->_phonCtrlBuf1, buf1N, (int64_t)0);
    AudioProcessor_Assign(s->_userDurBuf1, buf1N, (int32_t)AudioProcessor_kDur_One);
    AudioProcessor_Assign(s->_userPitchBuf1, buf1N, (int16_t)0);
    AudioProcessor_Assign(s->_userNoteBuf1, buf1N, (int16_t)0);
    AudioProcessor_Assign(s->_userRateBuf1, buf1N, (int16_t)0);
    AudioProcessor_Assign(s->_aspirationBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_tiltBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_effortBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_vibDepthBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_vibRateBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_tremDepthBuf1, buf1N, (uint8_t)0);
    AudioProcessor_Assign(s->_tremRateBuf1, buf1N, (uint8_t)0);

    AudioProcessor_Assign(s->_phonBuf2, buf2N, (int16_t)_SIL_);
    AudioProcessor_Assign(s->_phonCtrlBuf2, buf2N, (int64_t)0);
    AudioProcessor_Assign(s->_userDurBuf2, buf2N, (int32_t)AudioProcessor_kDur_One);
    AudioProcessor_Assign(s->_userPitchBuf2, buf2N, (int16_t)0);
    AudioProcessor_Assign(s->_userNoteBuf2, buf2N, (int16_t)0);
    AudioProcessor_Assign(s->_userRateBuf2, buf2N, (int16_t)0);
    AudioProcessor_Assign(s->_aspirationBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_tiltBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_effortBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_vibDepthBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_vibRateBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_tremDepthBuf2, buf2N, (uint8_t)0);
    AudioProcessor_Assign(s->_tremRateBuf2, buf2N, (uint8_t)0);

    AudioProcessor_Assign(s->_durBuf, buf2N, (int32_t)0);
    AudioProcessor_Assign(s->_pitchBufFreq, pitchN, (int16_t)0);
    AudioProcessor_Assign(s->_pitchBufTime, pitchN, (int16_t)0);
    AudioProcessor_Assign(s->_pitchBufFlags, pitchN, (int16_t)0);
    AudioProcessor_Assign(s->_pitchBufDuration, pitchN, (int16_t)0);
}

static void AudioProcessor_InitRateParams(AudioProcessorState* s) {
    if(s->_speechRate < AudioProcessor_kMinRate) {
        s->_speechRate = AudioProcessor_kMinRate;
    }
    // _rateRatio: how much to scale durations relative to the normal rate (16.16 fixed).
    s->_rateRatio = ((int64_t)AudioProcessor_kNormal_Speech_Rate << 16) / s->_speechRate;
    if(s->_speechRate <= AudioProcessor_kNormal_Speech_Rate) {
        // Linear below natural tempo.
        s->_rateRatioLowGain = s->_rateRatio;
    } else {
        // _rateRatioLowGain: compressed ratio used for the rate-sensitive part of durations
        // (phoneme intrinsic durations compress less than fixed additions at extreme speeds).
        int64_t denominator = (((s->_speechRate - AudioProcessor_kNormal_Speech_Rate) * (int64_t)(AudioProcessor_k1pct * 60)) >> 16) + AudioProcessor_kNormal_Speech_Rate;
        s->_rateRatioLowGain   = ((int64_t)AudioProcessor_kNormal_Speech_Rate << 16) / denominator;
        // Blend the compressed core ratio toward the linear ratio at high rates so
        // segment cores stop lagging the tempo (Janse et al. 2003).
        int32_t linFrac = RateLin_FracQ16(s->_speechRate);
        if(linFrac != 0) {
            s->_rateRatioLowGain += ((s->_rateRatio - s->_rateRatioLowGain) * linFrac) >> 16;
        }
    }
    s->_stressDuration = (int16_t)((s->_rateRatio * s->_stressDurTime) >> 16);
}

static void AudioProcessor_InitPitchParams(AudioProcessorState* s) {
    s->_vpBaselinePitch      = s->_voiceNaturalPitch;
    s->_baselineFallStart    = (int16_t)(AudioProcessor_kHZ_7 + s->_vpBaselineFall);
    s->_baselineFallEnd      = (int16_t)(AudioProcessor_kHZ_7 - s->_vpBaselineFall);
    s->_pitchClauseStartTime = (int16_t)(10 / AudioProcessor_kFrameTime);
}

static int16_t AudioProcessor_HzToPitch(int16_t hz) {
    const int32_t ratioK = 2621;
    if(hz <= 0) {
        return 0;
    }
    int64_t freq, fk;
    if(hz < 50) {
        freq = hz << 4;
        fk   = 0x000;
    } else if(hz < 100) {
        freq = hz << 3;
        fk   = 0x100;
    } else if(hz < 200) {
        freq = hz << 2;
        fk   = 0x200;
    } else if(hz < 400) {
        freq = hz << 1;
        fk   = 0x300;
    } else if(hz < 800) {
        freq = hz;
        fk   = 0x400;
    } else if(hz < 1600) {
        freq = hz >> 1;
        fk   = 0x500;
    } else if(hz < 3200) {
        freq = hz >> 2;
        fk   = 0x600;
    } else {
        freq = hz >> 3;
        fk   = 0x700;
    }
    int64_t ratio = ((freq - 400) * ratioK) >> 11;
    if(ratio < 0) {
        ratio = 0;
    }
    if(ratio >= (int64_t)Tables_kLogarithmBase2TableLength) {
        ratio = (int64_t)Tables_kLogarithmBase2TableLength - 1;
    }
    return (int16_t)(Tables_LogarithmBase2Table[ratio] + fk);
}

// Snapshots computed buffers and PitchState into a ClausePlan for minimal allocation replay.
static void AudioProcessor_BuildClausePlan(AudioProcessorState* s, ClausePlan* out) {
    int32_t count = s->_phonBuf2InIndex + 1; // +1 for lookahead SIL slot

    // Move the working buffers out instead of copying; ClearBuffers
    // re-assigns them at the start of the next Process() call.
    out->PhonBufInIndex = s->_phonBuf2InIndex;
    AudioProcessor_Move(out->PhonBuf, s->_phonBuf2, count);
    AudioProcessor_Move(out->PhonCtrlBuf, s->_phonCtrlBuf2, count);
    AudioProcessor_Move(out->DurBuf, s->_durBuf, count);
    AudioProcessor_Move(out->UserPitchBuf, s->_userPitchBuf2, count);
    AudioProcessor_Move(out->UserNoteBuf, s->_userNoteBuf2, count);
    AudioProcessor_Move(out->AspirationBuf, s->_aspirationBuf2, count);
    AudioProcessor_Move(out->TiltBuf, s->_tiltBuf2, count);
    AudioProcessor_Move(out->EffortBuf, s->_effortBuf2, count);
    AudioProcessor_Move(out->VibDepthBuf, s->_vibDepthBuf2, count);
    AudioProcessor_Move(out->VibRateBuf, s->_vibRateBuf2, count);
    AudioProcessor_Move(out->TremDepthBuf, s->_tremDepthBuf2, count);
    AudioProcessor_Move(out->TremRateBuf, s->_tremRateBuf2, count);

    int32_t pitchCount    = s->_pitchBufInIndex + 1;
    out->PitchBufInIndex  = (uint32_t)s->_pitchBufInIndex;
    AudioProcessor_Move(out->PitchBufFreq, s->_pitchBufFreq, pitchCount);
    AudioProcessor_Move(out->PitchBufTime, s->_pitchBufTime, pitchCount);
    AudioProcessor_Move(out->PitchBufFlags, s->_pitchBufFlags, pitchCount);
    AudioProcessor_Move(out->PitchBufDuration, s->_pitchBufDuration, pitchCount);
    out->EndPunctuation   = s->_endPunctuation;

    PitchState pitch;
    PitchState_Init(&pitch);
    pitch.NextPitchBufTime = pitchCount > 0 ? out->PitchBufTime[0] : (int16_t)0;
    pitch.PitchBufOutIndex = 0;
    pitch.CurPitchBufTime  = (int16_t)(s->_pitchClauseStartTime >> 1);

    pitch.PhonIndexTarg    = -1;
    pitch.TimeIntoPhonTarg = s->_pitchClauseStartTime;
    pitch.CurPhonDurCc     = 0;
    pitch.PhonDurDelay     = 0;

    pitch.PhonPitchOffset1 = 0;

    pitch.BaselineStartOffset = s->_baselineStartOffset;
    pitch.BaselineEndOffset	  = s->_baselineEndOffset;

    pitch.DownRampOffset = 0;
    pitch.DownRampStep   = (AudioProcessor_kMaxRamps > 0) ? s->_rampSteps[0] : 0;
    memcpy(pitch.RampSteps, s->_rampSteps, sizeof(s->_rampSteps));
    pitch.CurRamp = s->_curRamp;

    pitch.VpIntonation    = s->_vpIntonation;
    pitch.VpPitchRange    = s->_vpPitchRange;
    pitch.VpBaselinePitch = s->_vpBaselinePitch;

    pitch.FujisakiPhraseAmpQ16	    = s->_vpFujiPhraseAmp;
    pitch.FujisakiPrimaryAccentAmpQ16   = s->_vpFujiPrimaryAccentAmp;
    pitch.FujisakiHeadAccentAmpQ16	    = s->_vpFujiHeadAccentAmp;
    pitch.FujisakiSecondaryAccentAmpQ16 = s->_vpFujiSecondaryAccentAmp;
    pitch.FujisakiEmphaticAccentAmpQ16  = s->_vpFujiEmphaticAccentAmp;
    pitch.FujisakiMonoAccentDurScalePct = s->_vpFujiMonoAccentDurScalePct;
    pitch.FujisakiFinalDropPct	    = s->_vpFujiFinalDropPct;
    pitch.ClauseInSentence		    = s->_clauseInSentence;

    pitch.VibratoDepth1 = s->_vibratoDepth1;
    pitch.VibratoDepth2 = s->_vibratoDepth2;
    pitch.VibratoFreq   = s->_vibratoFreq;
    pitch.VibratoPhase1 = 0;

    pitch.Singing		= (int16_t)(s->_singing ? 1 : 0);
    pitch.HzGlide		= 0;
    pitch.MusicalNoteActive = 0;
    pitch.PortamentoAccum	= 0;
    pitch.PortamentoStep	= 0;
    pitch.NewPortaTarget	= 0;
    pitch.NewSentence	= 1;
    pitch.SpeechRate	= s->_speechRate;

    out->Pitch = pitch;
}

// Sung slots track written time and frames used, a timed slot rounds so it ends on its written time.
// Untimed slots add their frame time to writtenMs themselves.
static int32_t AudioProcessor_TimedFrames(int32_t* writtenMs, int32_t frames, int32_t ms) {
    *writtenMs += ms;
    return AudioProcessor_MaxI32(1, (*writtenMs + AudioProcessor_kFrameTime / 2) / AudioProcessor_kFrameTime - frames);
}

// ProcessSinging  zero-large-buffer path for singing segments.
//
// All tokens in a singing segment carry explicit timing (UserDur for the
// note vowel) and pitch (UserNote), so the entire allophone, duration, and
// pitch-contour pipeline can be bypassed.  The plan is built directly from
// the token list, using the same slot layout as the full Process() path:
//   slot 0          : initial SIL (1 frame, from ClearBuffers / LoadPhonemes)
//   slots 1..n      : one entry per input token
//   slot n+1        : lookahead SIL sentinel (for SpeechRenderer GP(index+1))
//
// Duration mirrors ModDuration's kSingingPhon branch exactly.
// The pitch buffer is left empty; PitchInterpolator's singing branch uses
// only _portamentoAccum and UserNote, never the pitch event queue.
void AudioProcessor_ProcessSinging(AudioProcessorState* s, const PhonemeToken* tokens, int32_t tokenCount, ClausePlan* out) {
    const int32_t n	      = tokenCount;
    const int32_t count   = n + 2;	   // slot 0 = initial SIL, n tokens, terminal SIL
    const int32_t vecSize = count + 1; // +1 lookahead SIL sentinel

    int16_t* phonBuf = NULL;
    AudioProcessor_Assign(phonBuf, vecSize, (int16_t)_SIL_);
    int64_t* controls = NULL;
    AudioProcessor_Assign(controls, vecSize, (int64_t)0);
    int32_t* durBuf = NULL;
    AudioProcessor_Assign(durBuf, vecSize, (int32_t)0);
    int16_t* userPitchBuf = NULL;
    AudioProcessor_Assign(userPitchBuf, vecSize, (int16_t)0);
    int16_t* userNoteBuf = NULL;
    AudioProcessor_Assign(userNoteBuf, vecSize, (int16_t)0);
    uint8_t* aspirationBuf = NULL;
    AudioProcessor_Assign(aspirationBuf, vecSize, (uint8_t)0);
    uint8_t* tiltBuf = NULL;
    AudioProcessor_Assign(tiltBuf, vecSize, (uint8_t)0);
    uint8_t* effortBuf = NULL;
    AudioProcessor_Assign(effortBuf, vecSize, (uint8_t)0);
    uint8_t* vibDepthBuf = NULL;
    AudioProcessor_Assign(vibDepthBuf, vecSize, (uint8_t)0);
    uint8_t* vibRateBuf = NULL;
    AudioProcessor_Assign(vibRateBuf, vecSize, (uint8_t)0);
    uint8_t* tremDepthBuf = NULL;
    AudioProcessor_Assign(tremDepthBuf, vecSize, (uint8_t)0);
    uint8_t* tremRateBuf = NULL;
    AudioProcessor_Assign(tremRateBuf, vecSize, (uint8_t)0);

    // Slot 0: initial SIL, always 1 frame (matches ModDuration line: _durBuf[0] = 1).
    durBuf[0] = 1;
    int32_t writtenMs = AudioProcessor_kFrameTime, frames = 1;

    for(int32_t i = 0; i < n; i++) {
        const PhonemeToken* tok	 = &tokens[i];
        const int32_t	    slot = i + 1;

        phonBuf[slot]	    = tok->Phon;
        controls[slot]	    = tok->Ctrl;
        userPitchBuf[slot]  = tok->UserPitch;
        userNoteBuf[slot]   = tok->UserNote;
        aspirationBuf[slot] = tok->Aspiration;
        tiltBuf[slot]	    = tok->Tilt;
        effortBuf[slot]	    = tok->Effort;
        vibDepthBuf[slot]   = tok->VibDepth;
        vibRateBuf[slot]    = tok->VibRate;
        tremDepthBuf[slot]  = tok->TremDepth;
        tremRateBuf[slot]   = tok->TremRate;

        // Duration mirrors ModDuration's kSingingPhon branch.
        // LoadPhonemes normalises UserDur=0 to kDur_One before passing to
        // ModDuration, so we do the same here.
        const int32_t userDur = tok->UserDur == 0 ? (int32_t)AudioProcessor_kDur_One : tok->UserDur;
        int32_t	      dd      = 0;
        bool	      timed   = (tok->Ctrl & kSingingDuration) != 0 && ((tok->Ctrl & kSingingPhon) != 0 || tok->Phon == _SIL_);

        if((tok->Ctrl & kSingingPhon) != 0) {
            if(tok->Phon == _SIL_ && (tok->Ctrl & kSingingDuration) == 0) {
                // SIL from unrecognised phoneme letter inside a note group.
                dd = 1;
            } else if((tok->Ctrl & kSingingDuration) != 0) {
                // Note-timed vowel: use the explicit duration directly (ms  frames).
                dd = AudioProcessor_TimedFrames(&writtenMs, frames, userDur);
            } else {
                // Consonant bracketing a note vowel: minimum duration.
                dd = Tables_GetMinimumDuration(tok->Phon) / AudioProcessor_kFrameTime;
                if(dd < 1) {
                    dd = 1;
                }
            }
        } else if(tok->Phon == _SIL_) {
            // Non-kSingingPhon SIL (e.g. rest with pitch=0):
            // if kSingingDuration is set, honour the explicit millisecond count;
            // otherwise treat it as a 1-frame gap.
            if((tok->Ctrl & kSingingDuration) != 0) {
                dd = AudioProcessor_TimedFrames(&writtenMs, frames, userDur);
            } else {
                dd = 1;
            }
        } else {
            // Non-kSingingPhon consonant in singing context: minimum duration.
            dd = Tables_GetMinimumDuration(tok->Phon) / AudioProcessor_kFrameTime;
            if(dd < 1) {
                dd = 1;
            }
        }
        writtenMs += timed ? 0 : dd * AudioProcessor_kFrameTime;
        frames += dd;
        durBuf[slot] = dd;
    }
    // Terminal SIL so the final note's amplitude can ramp fully down to
    // silence (a gentle release) instead of being cut off at the note
    // boundary, plus a little trailing silence. kTerm_End makes
    // SpeechRenderer treat it as a clean clause end.
    {
        const int32_t kTailMs  = 150;
        const int32_t termSlot = n + 1;
        int32_t	      td       = kTailMs / AudioProcessor_kFrameTime;
        if(td < 1) {
            td = 1;
        }
        phonBuf[termSlot]  = _SIL_;
        controls[termSlot] = kSingingPhon | kSingingDuration | kTerm_End | kWord_End;
        durBuf[termSlot]   = td;
    }

    // Slots [count] and beyond stay SIL / 0 (already initialised).

    // PitchState for singing: portamento seeded at the voice's natural pitch.
    // The baseline fields are set for consistency even though the singing
    // branch of PitchInterpolator doesn't use them.
    PitchState pitch;
    PitchState_Init(&pitch);
    pitch.PhonIndexTarg	  = -1;
    pitch.BaselineStartOffset = (int16_t)(AudioProcessor_kHZ_7 + s->_vpBaselineFall);
    pitch.BaselineEndOffset	  = (int16_t)(AudioProcessor_kHZ_7 - s->_vpBaselineFall);
    pitch.VpIntonation	  = s->_vpIntonation;
    pitch.VpPitchRange	  = s->_vpPitchRange;
    pitch.VpBaselinePitch	  = s->_voiceNaturalPitch;
    pitch.VibratoDepth1	  = s->_vibratoDepth1;
    pitch.VibratoDepth2	  = s->_vibratoDepth2;
    pitch.VibratoFreq	  = s->_vibratoFreq;
    pitch.Singing		  = 1;
    pitch.NewSentence	  = 1;
    pitch.SpeechRate	  = s->_speechRate;
    for(int32_t r = 0; r < PitchState_kNumRampSteps; r++) {
        pitch.RampSteps[r] = 0;
    }

    // Pitch buffer: empty  PitchInterpolator's singing branch uses only
    // UserNote / portamento state and never reads pitch events.
    // Pass a one-entry sentinel vector so the PitchBufTime[index] access
    // inside the collect-loop remains in bounds even if PitchBufInIndex were
    // erroneously non-zero.

    out->PhonBufInIndex = count;
    out->PhonBuf	    = phonBuf;
    out->PhonCtrlBuf    = controls;
    out->DurBuf	    = durBuf;
    out->UserPitchBuf   = userPitchBuf;
    out->UserNoteBuf    = userNoteBuf;
    out->AspirationBuf  = aspirationBuf;
    out->TiltBuf	    = tiltBuf;
    out->EffortBuf	    = effortBuf;
    out->VibDepthBuf    = vibDepthBuf;
    out->VibRateBuf	    = vibRateBuf;
    out->TremDepthBuf   = tremDepthBuf;
    out->TremRateBuf    = tremRateBuf;

    out->PitchBufInIndex  = 0;
    out->PitchBufFreq     = NULL;
    out->PitchBufTime     = NULL;
    out->PitchBufFlags    = NULL;
    out->PitchBufDuration = NULL;
    AudioProcessor_Assign(out->PitchBufFreq, 1, (int16_t)0);
    AudioProcessor_Assign(out->PitchBufTime, 1, (int16_t)0);
    AudioProcessor_Assign(out->PitchBufFlags, 1, (int16_t)0);
    AudioProcessor_Assign(out->PitchBufDuration, 1, (int16_t)0);
    out->EndPunctuation = 0;
    out->Pitch	    = pitch;
}

// Inline helpers

static int16_t AudioProcessor_GetPhon2(AudioProcessorState* s, int32_t i) {
    if(i < 0 || i >= s->_phonBuf2InIndex) {
        return _SIL_;
    }
    return s->_phonBuf2[i];
}

static int64_t AudioProcessor_GetCtrl2(AudioProcessorState* s, int32_t i) {
    if(i < 0 || i >= s->_phonBuf2InIndex) {
        return 0;
    }
    return s->_phonCtrlBuf2[i];
}

static uint32_t AudioProcessor_GetPhonFlags1(AudioProcessorState* s, int32_t i) {
    if(i < 0 || i >= s->_phonBuf1InIndex) {
        return 0;
    }
    return Tables_GetFeatureFlags(s->_phonBuf1[i]);
}

// LoadPhonemes

static void AudioProcessor_LoadPhonemes(AudioProcessorState* s, const PhonemeToken* tokens, int32_t count) {
    // Slot 0 is the initial SIL which is already filled by ClearBuffers
    s->_phonBuf1InIndex = 1;

    for(int32_t t = 0; t < count; t++) {
        const PhonemeToken* tok = &tokens[t];
        if(s->_phonBuf1InIndex >= s->_phonBuf1Limit) {
            break;
        }
        s->_phonBuf1[s->_phonBuf1InIndex]	  = tok->Phon;
        s->_phonCtrlBuf1[s->_phonBuf1InIndex]	  = tok->Ctrl;
        s->_userPitchBuf1[s->_phonBuf1InIndex]  = tok->UserPitch;
        s->_userDurBuf1[s->_phonBuf1InIndex]	  = tok->UserDur == 0 ? (int32_t)AudioProcessor_kDur_One : tok->UserDur;
        s->_userNoteBuf1[s->_phonBuf1InIndex]	  = tok->UserNote;
        s->_userRateBuf1[s->_phonBuf1InIndex]	  = tok->UserRate;
        s->_aspirationBuf1[s->_phonBuf1InIndex] = tok->Aspiration;
        s->_tiltBuf1[s->_phonBuf1InIndex]	  = tok->Tilt;
        s->_effortBuf1[s->_phonBuf1InIndex]	  = tok->Effort;
        s->_vibDepthBuf1[s->_phonBuf1InIndex]	  = tok->VibDepth;
        s->_vibRateBuf1[s->_phonBuf1InIndex]	  = tok->VibRate;
        s->_tremDepthBuf1[s->_phonBuf1InIndex]  = tok->TremDepth;
        s->_tremRateBuf1[s->_phonBuf1InIndex]	  = tok->TremRate;
        if((tok->Ctrl & kSingingDuration) != 0) {
            s->_singing = true;
        }
        s->_phonBuf1InIndex++;
    }

    // Add trailing boundary SIL, but only if the last phoneme isn't already a
    // terminal SIL (sentence-final comma from FrontEnd). If one is already
    // there, upgrade its boundary type to match the sentence-ending punctuation.
    if(s->_phonBuf1InIndex < s->_phonBuf1Limit && s->_endPunctuation != 0) {
        int32_t bndType;
        if(s->_endPunctuation == _Period_) {
            bndType = kBND_Decl;
        } else if(s->_endPunctuation == _Quest_) {
            bndType = kBND_Quest;
        } else if(s->_endPunctuation == _Exclam_) {
            bndType = kBND_Emph;
        } else if(s->_endPunctuation == _Ellipsis_) {
            bndType = kBND_Ellipsis;
        } else {
            bndType = kBND_Pause;
        }
        int32_t lastIdx		  = s->_phonBuf1InIndex - 1;
        bool	lastIsSilBoundary = lastIdx >= 1 &&
                        s->_phonBuf1[lastIdx] == _SIL_ &&
                        (s->_phonCtrlBuf1[lastIdx] & kTerm_Bound) != 0;

        if(lastIsSilBoundary) {
            // Replace the existing boundary type with the sentence-final type
            s->_phonCtrlBuf1[lastIdx] = (s->_phonCtrlBuf1[lastIdx] & ~kSilenceTypeField) | ((int64_t)bndType << kSilenceTypeShift);
        } else {
            s->_phonCtrlBuf1[s->_phonBuf1InIndex] |= kTerm_Bound;
            s->_phonCtrlBuf1[s->_phonBuf1InIndex] |= ((int64_t)bndType << kSilenceTypeShift);
            // _phonBuf1[index] is already _SIL_ from ClearBuffers
            s->_phonBuf1InIndex++;
        }
    }

    // compute kWord_Initial_Consonant for each word.
    // Any boundary bit (kWord_Start, kTerm_Bound, kVerb_Start, kPrep_Start) resets
    // wordInitial=true. kWord_Start is on the first real phoneme of a word, so we
    // must NOT skip it, it may itself be a word-initial consonant. SIL phonemes
    // (sentence boundaries with kTerm_Bound) are skipped since they're not consonants.
    bool wordInitial = true;
    for(int32_t i = 1; i < s->_phonBuf1InIndex; i++) {
        int64_t ctrl = s->_phonCtrlBuf1[i];
        if((ctrl & kBoundryTypeField) != 0) {
            wordInitial = true;
        }
        if(s->_phonBuf1[i] == _SIL_) {
            continue;
        }
        uint32_t flags = AudioProcessor_GetPhonFlags1(s, i);
        if(wordInitial) {
            if((flags & kVowelF) != 0) {
                wordInitial = false;
            } else {
                s->_phonCtrlBuf1[i] |= kWord_Initial_Consonant;
            }
        }
    }
}

// Flag_PhonBuf_1

static void AudioProcessor_FlagPhonBuf1(AudioProcessorState* s) {
    s->_isCompoundNoun = false;
    for(s->_scanIndex = 0; s->_scanIndex < s->_phonBuf1InIndex; s->_scanIndex++) {
        int64_t ctrl = s->_phonCtrlBuf1[s->_scanIndex];
        if((ctrl & kCompoundNoun) != 0) {
            s->_isCompoundNoun = true;
        } else if((ctrl & kBoundryTypeField) != 0) {
            s->_isCompoundNoun = false;
        }

        uint32_t phonFlags = AudioProcessor_GetPhonFlags1(s, s->_scanIndex);
        if((phonFlags & kVowelF) != 0) {
            AudioProcessor_MarkSyllable(s);
        }

        AudioProcessor_MarkBoundry(s);
    }
    AudioProcessor_MarkSyllableStart(s);
}

static void AudioProcessor_MarkSyllable(AudioProcessorState* s) {
    int64_t order = 0;

    // scan backward for another vowel in same word
    for(int32_t idx = s->_scanIndex - 1; idx > 0; idx--) {
        int64_t syl = s->_phonCtrlBuf1[idx] & kSyllableTypeField;
        if(syl >= kWord_End) {
            break;
        }
        uint32_t flags = AudioProcessor_GetPhonFlags1(s, idx);
        if((flags & kVowelF) != 0) {
            order = kLast_Syllable_In_Word;
            break;
        }
    }

    // scan forward for another vowel in same word
    for(int32_t idx = s->_scanIndex + 1; idx < s->_phonBuf1InIndex; idx++) {
        int64_t	 bnd   = s->_phonCtrlBuf1[idx] & kBoundryTypeField;
        uint32_t flags = AudioProcessor_GetPhonFlags1(s, idx);
        if(bnd != 0) {
            s->_phonCtrlBuf1[s->_scanIndex] |= order;
            break;
        }
        if((flags & kVowelF) != 0) {
            if(order == kLast_Syllable_In_Word) {
                order = kMid_Syllable_In_Word;
            } else if(order == 0) {
                order = kFirst_Syllable_In_Word;
            }
        }
    }
}

static void AudioProcessor_MarkBoundry(AudioProcessorState* s) {
    for(int32_t idx = s->_scanIndex + 1; idx < s->_phonBuf1InIndex; idx++) {
        int64_t	 bnd   = s->_phonCtrlBuf1[idx] & kBoundryTypeField;
        uint32_t flags = AudioProcessor_GetPhonFlags1(s, idx);
        if(bnd != 0) {
            int64_t boundType = 0;
            if((bnd & kTerm_Bound) != 0) {
                boundType |= kTerm_End | kWord_End;
            }
            if((bnd & kPrep_Start) != 0) {
                boundType |= kPrep_End | kWord_End;
            }
            if((bnd & kVerb_Start) != 0) {
                boundType |= kVerb_End | kWord_End;
            }
            if((bnd & kWord_Start) != 0) {
                boundType |= kWord_End;
            }
            s->_phonCtrlBuf1[s->_scanIndex] |= boundType;
            break;
        }
        if((flags & kVowelF) != 0) {
            break;
        }
    }
}

static void AudioProcessor_MarkSyllableStart(AudioProcessorState* s) {
    int32_t syllIdx = 0;
    int32_t idx	= 0;
    while(idx < s->_phonBuf1InIndex) {
        while(idx < s->_phonBuf1InIndex && s->_phonBuf1[idx] == _SIL_) {
            syllIdx++;
            idx++;
        }
        if(idx >= s->_phonBuf1InIndex) {
            break;
        }

        uint32_t flags = AudioProcessor_GetPhonFlags1(s, idx);
        if((flags & kVowelF) != 0) {
            s->_phonCtrlBuf1[syllIdx] |= kSyllable_Start;
            int64_t syllOrder = s->_phonCtrlBuf1[idx] & kSyllableOrderField;
            if(syllOrder == 0 || syllOrder == kLast_Syllable_In_Word) {
                idx	= AudioProcessor_FindNextWordBound(s, idx);
                syllIdx = idx;
            } else {
                // scan forward to next vowel counting consonants
                int32_t dist	 = -1;
                int32_t startIdx = idx;
                (void)startIdx;
                do {
                    idx++;
                    dist++;
                    if(idx >= s->_phonBuf1InIndex) {
                        goto SYLL_DONE;
                    }
                } while((AudioProcessor_GetPhonFlags1(s, idx) & kVowelF) == 0);

                if(dist == 0) {
                    syllIdx = idx;
                } else if(dist == 1) {
                    idx--;
                    syllIdx = idx;
                } else if(dist == 2) {
                    int16_t p2 = s->_phonBuf1[idx - 1];
                    int16_t p1 = s->_phonBuf1[idx - 2];
                    if(AudioProcessor_IfConsonantCluster(p1, p2)) {
                        idx -= 2;
                    } else {
                        idx--;
                    }
                    syllIdx = idx;
                } else if(dist == 3) {
                    int16_t p2 = s->_phonBuf1[idx - 1];
                    int16_t p1 = s->_phonBuf1[idx - 2];
                    if(AudioProcessor_IfConsonantCluster(p1, p2)) {
                        if(s->_phonBuf1[idx - 3] == _S_) {
                            idx -= 3;
                        } else {
                            idx -= 2;
                        }
                    } else {
                        idx--;
                    }
                    syllIdx = idx;
                } else {
                    int16_t p1 = s->_phonBuf1[idx - dist];
                    int16_t p2 = s->_phonBuf1[idx - dist + 1];
                    if(AudioProcessor_IfConsonantCluster(p1, p2)) {
                        idx -= dist - 2;
                    } else {
                        idx -= dist >> 1;
                    }
                    syllIdx = idx;
                }
            }
        } else {
            idx++;
        }
    }
SYLL_DONE:;
}

static int32_t AudioProcessor_FindNextWordBound(AudioProcessorState* s, int32_t index) {
    for(int32_t i = index + 1; i < s->_phonBuf1InIndex; i++) {
        if((s->_phonCtrlBuf1[i] & (kBoundryTypeField | kWord_Start)) != 0) {
            return i;
        }
    }
    return s->_phonBuf1InIndex;
}

static bool AudioProcessor_IfConsonantCluster(int16_t c1, int16_t c2) {
    if(c1 == _F_ && (c2 == _R_ || c2 == _L_)) {
        return true;
    }
    if(c1 == _V_ && (c2 == _R_ || c2 == _L_)) {
        return true;
    }
    if(c1 == _TH_ && (c2 == _R_ || c2 == _W_)) {
        return true;
    }
    if(c1 == _S_ && (c2 == _W_ || c2 == _L_ || c2 == _P_ || c2 == _T_ || c2 == _K_ || c2 == _M_ || c2 == _N_ || c2 == _F_)) {
        return true;
    }
    if(c1 == _SH_ && (c2 == _W_ || c2 == _L_ || c2 == _P_ || c2 == _T_ || c2 == _R_ || c2 == _M_ || c2 == _N_)) {
        return true;
    }
    if(c1 == _P_ && (c2 == _R_ || c2 == _L_)) {
        return true;
    }
    if(c1 == _B_ && (c2 == _R_ || c2 == _L_)) {
        return true;
    }
    if(c1 == _T_ && (c2 == _R_ || c2 == _W_)) {
        return true;
    }
    if(c1 == _D_ && (c2 == _R_ || c2 == _W_)) {
        return true;
    }
    if(c1 == _K_ && (c2 == _R_ || c2 == _L_ || c2 == _W_)) {
        return true;
    }
    if(c1 == _G_ && (c2 == _R_ || c2 == _L_ || c2 == _W_)) {
        return true;
    }
    return false;
}

// Applies allophone substitution rules to convert the canonical phoneme stream (PhonBuf1)
// into the allophone stream (PhonBuf) used for synthesis. This is where context-sensitive
// phonological rules are applied: syllabic consonant collapsing, flapping, glide insertion,
// vowel assimilation, DH vowel harmony, and glottal stop insertion.
//
// CompiledLetterToSoundRules are applied in priority order. Many rules merge or delete the current phoneme
// (delFwd=true) or insert an extra phoneme, so the output index (_phonBuf2InIndex) can
// diverge from the input index (outIdx).
static void AudioProcessor_FillPhonBuf2(AudioProcessorState* s) {
    s->_phonBuf2InIndex       = 0;
    int16_t lastStoredPhon = _SIL_;
    int16_t lastUserPitch  = 0;

    for(int32_t outIdx = 0; outIdx < s->_phonBuf1InIndex; outIdx++) {
        int16_t	 curPhon  = s->_phonBuf1[outIdx];
        int64_t	 curCtrl  = s->_phonCtrlBuf1[outIdx];

        // next
        int16_t nextPhon, next2Phon, next3Phon;
        int64_t nextCtrl, next2Ctrl;
        if(outIdx < s->_phonBuf1InIndex - 1) {
            nextPhon = s->_phonBuf1[outIdx + 1];
            nextCtrl = s->_phonCtrlBuf1[outIdx + 1];
        } else {
            nextPhon = _SIL_;
            nextCtrl = 0;
        }
        if(outIdx < s->_phonBuf1InIndex - 2) {
            next2Phon = s->_phonBuf1[outIdx + 2];
            next2Ctrl = s->_phonCtrlBuf1[outIdx + 2];
        } else {
            next2Phon = _SIL_;
            next2Ctrl = 0;
        }
        next3Phon = outIdx < s->_phonBuf1InIndex - 3 ? s->_phonBuf1[outIdx + 3] : (int16_t)(_SIL_);

        uint32_t nextFlags  = Tables_GetFeatureFlags(nextPhon);
        uint32_t next2Flags = Tables_GetFeatureFlags(next2Phon);
        (void)next2Flags;

        // prev
        int16_t prevPhon, prev2Phon, prev3Phon;
        int64_t prevCtrl;
        if(outIdx > 0) {
            prevPhon = s->_phonBuf1[outIdx - 1];
            prevCtrl = s->_phonCtrlBuf1[outIdx - 1];
        } else {
            prevPhon = _SIL_;
            prevCtrl = 0;
        }
        prev2Phon = outIdx > 1 ? s->_phonBuf1[outIdx - 2] : (int16_t)(_SIL_);
        prev3Phon = outIdx > 2 ? s->_phonBuf1[outIdx - 3] : (int16_t)(_SIL_);

        uint32_t prevFlags  = Tables_GetFeatureFlags(prevPhon);
        uint32_t prev2Flags = Tables_GetFeatureFlags(prev2Phon);
        uint32_t prev3Flags = Tables_GetFeatureFlags(prev3Phon);

        if(s->_phonBuf2InIndex == 0) {
            lastStoredPhon = _SIL_;
        } else {
            lastStoredPhon = s->_phonBuf2[s->_phonBuf2InIndex - 1];
        }
        uint32_t lastPhonFlags = Tables_GetFeatureFlags(lastStoredPhon);

        int16_t userPitch  = s->_userPitchBuf1[outIdx];
        int32_t userDur	   = s->_userDurBuf1[outIdx];
        int16_t userNote   = s->_userNoteBuf1[outIdx];
        int16_t userRate   = s->_userRateBuf1[outIdx];
        uint8_t aspiration = s->_aspirationBuf1[outIdx];
        uint8_t tilt	   = s->_tiltBuf1[outIdx];
        uint8_t effort	   = s->_effortBuf1[outIdx];
        uint8_t vibDepth   = s->_vibDepthBuf1[outIdx];
        uint8_t vibRate	   = s->_vibRateBuf1[outIdx];
        uint8_t tremDepth  = s->_tremDepthBuf1[outIdx];
        uint8_t tremRate   = s->_tremRateBuf1[outIdx];

        int16_t targetPhon = curPhon;
        bool	delFwd	   = false;
        bool	insertGlot = false;

        // Skip all allophone transformation rules for explicit singing/klattsch tokens.
        // These modes give the user direct phoneme control; any substitution would
        // override intended phoneme identity, pitch boundaries, and durations.
        bool isSinging = (curCtrl & kSingingPhon) != 0 || (prevCtrl & kSingingPhon) != 0;
        if(isSinging || (curCtrl & (kPortugueseWord | kSpanishWord)) != 0) {
            goto STUFF_BUFF;
        }

        // EN rule: IX+N -> EN (syllabic N). "button" IX N -> EN, collapses the schwa into the syllabic nasal
        // not applied when the stop before IX is B or G or when the stop is D preceded by a vowel
        if(!isSinging && curPhon == _N_ && prevPhon == _IX_ &&
           (prevCtrl & kWord_Start) == 0) {
            if((prev2Flags & kPlosFricF) != 0 && prev2Phon != _B_ && prev2Phon != _G_) {
                if(!(prev2Phon == _D_ && (prev3Flags & kVowelF) != 0)) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _EN_;
                    delFwd				= true;
                }
            }
        }

        // EL rule: AX/UH + L -> EL (syllabic L) in unstressed non-word-initial position.
        // "bottle" AX L -> EL; "petal" UH L -> EL.
        // skip when L is followed by a vowel
        if(!isSinging && curPhon == _L_ && (curCtrl & (kPrimOrEmphStress | kWord_Initial_Consonant)) == 0) {
            if((prevPhon == _AX_ || prevPhon == _UH_) && (nextFlags & kVowelF) == 0) {
                s->_phonBuf2[s->_phonBuf2InIndex - 1] = _EL_;
                delFwd				= true;
                goto STUFF_BUFF;
            }
        }

        // LX / RX rules: post-vocalic L and R in unstressed non-initial position become
        // dark-L (LX) and syllabic-R (RX). The R rule also merges vowel+R into a rhotic
        // vowel (UR, OR, AR, ER, IR, XR) so the resulting segment has a single set of formant targets.
        if(!isSinging &&
           (curCtrl & (kPrimOrEmphStress | kWord_Initial_Consonant)) == 0 &&
           (prevFlags & kVowel1F) != 0) {
            if(curPhon == _L_ && ((nextFlags & kVowelF) == 0 ||
                          Tables_GetForwardRank(nextPhon) >= Tables_kBackR)) {
                targetPhon = _LX_;
            } else if(curPhon == _R_) {
                targetPhon = _RX_;
                if(prevPhon == _UW_ || prevPhon == _UH_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _UR_;
                    delFwd				= true;
                } else if(prevPhon == _AO_ || prevPhon == _OW_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _OR_;
                    delFwd				= true;
                } else if(prevPhon == _AA_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _AR_;
                    delFwd				= true;
                } else if(prevPhon == _AH_ || prevPhon == _AX_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _ER_;
                    delFwd				= true;
                } else if(prevPhon == _IH_ || prevPhon == _IY_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _IR_;
                    delFwd				= true;
                } else if(prevPhon == _AE_ || prevPhon == _EH_ || prevPhon == _EY_) {
                    s->_phonBuf2[s->_phonBuf2InIndex - 1] = _XR_;
                    delFwd				= true;
                }
            }
        }

        // DHAH -> DHIY rule, "the" before a vowel is said as "thee", but before a consonant is "thuh"
        if((nextFlags & kVowelF) != 0 && (curPhon == _AH_ || curPhon == _AX_) &&
           (curCtrl & kSyllableTypeField) >= kWord_End && prevPhon == _DH_ &&
           (prevCtrl & kWord_Initial_Consonant) != 0) {
            targetPhon = _IY_;
        }

        // unstressed "to" before a consonant reduces to "tuh", stressed "two"/"too" keep UW
        if(curPhon == _UW_ && prevPhon == _T_ && (prevCtrl & kWord_Initial_Consonant) != 0 &&
           (curCtrl & kSyllableTypeField) >= kWord_End && (curCtrl & kPrimOrEmphStress) == 0 &&
           (nextFlags & kVowelF) == 0 && nextPhon != _SIL_) {
            targetPhon = _AX_;
        }

        // EHnd -> AEnd rule: stressed "end" is commonly realized as [AEnd] in connected speech.
        if(curPhon == _SIL_ && nextPhon == _EH_ && next2Phon == _N_ &&
           next3Phon == _D_ && (nextCtrl & kPrimOrEmphStress) != 0) {
            s->_phonBuf1[outIdx + 1] = _AE_;
            nextPhon	      = _AE_;
            nextFlags	      = Tables_GetFeatureFlags(_AE_);
        }

        // glottal stop before stressed vowel-initial word, after sound like "see' Ann", "seem' able"
        // unstressed words link instead, a glottal there read as an extra stop like "pot of"
        if((curCtrl & kJapaneseMora) == 0 && curPhon != _SIL_ && (nextFlags & kVowelF) != 0 &&
           (nextCtrl & kWord_Start) != 0 && (nextCtrl & kPrimOrEmphStress) != 0) {
            insertGlot = true;
        }

        // D -> JH before YU or Y (yod coalescence): "did you" -> "did-JHoo".
        // Only applies in unstressed context; stressed YU keeps the D separate.
        if((nextPhon == _YU_ || nextPhon == _Y_) && (nextCtrl & kPrimOrEmphStress) == 0) {
            if(curPhon == _D_) {
                targetPhon = _JH_;
                goto STUFF_BUFF;
            }
        }

        // word final T before T word is held and released into glottal stop like "sheet' to"
        // after obstruent the first release is the only cue like "parked truck"
        if(curPhon == _T_ && nextPhon == _T_ && (nextCtrl & kWord_Start) != 0 &&
           (prevFlags & (kPlosFricF | kNasalF)) == 0) {
            insertGlot = true;
        }

        // T rules: glottalization and flap selection.
        if(curPhon == _T_) {
            // tUH -> tUW
            if(nextPhon == _UW_ && (nextCtrl & kSyllableTypeField) >= kWord_End &&
               (curCtrl & kPrimOrEmphStress) == 0 &&
               (next2Phon == _SIL_ || (Tables_GetFeatureFlags(next2Phon) & kVowelF) != 0)) {
                s->_phonBuf1[outIdx + 1] = _UW_;
            } else {
                // Glottalize t before l or DH
                if(nextPhon == _L_ || nextPhon == _DH_) {
                    goto SUB_T_GLOT;
                } else if((curCtrl & kSyllableTypeField) >= kWord_End) { // At word end before sonorant/h

                    if(((nextFlags & kSonorConsonF) != 0 && nextPhon != _EN_) || nextPhon == _HH_) {
                        goto SUB_T_GLOT;
                    }
                } else if(nextPhon == _EN_ || (nextPhon == _IX_ && next2Phon == _N_)) {
                    goto SUB_T_GLOT;
                }
                goto SKIP_T_GLOT;
            SUB_T_GLOT:
                targetPhon = _TX_;
                goto STUFF_BUFF;
            SKIP_T_GLOT:;
            }
        }

        // Flapping: T or D -> DX (alveolar tap) between a sonorant and a vowel in
        // unstressed position. "butter" T -> DX, "ladder" D -> DX. Not triggered
        // before syllabic N (to avoid collapsing the burst into the nasal onset).
        if(curPhon == _D_ || curPhon == _T_) {
            // Don't flap before syllabic n
            if(nextPhon == _IX_ && next2Phon == _N_) {
                if(curPhon == _T_) {
                    goto SKIP_FLAP;
                }
                if((prevFlags & kVowelF) == 0) {
                    goto SKIP_FLAP;
                }
            }

            // word final T and D keep their closure and burst across word boundary
            if((nextFlags & kVowelF) != 0 && (nextCtrl & kWord_Start) == 0 &&
               (lastPhonFlags & kSonorantF) != 0 && (lastPhonFlags & kNasalF) == 0) {
                if((curCtrl & kPrimOrEmphStress) == 0) {
                    if((curCtrl & kWord_Initial_Consonant) != 0) {
                        if(nextPhon == _AX_ || nextPhon == _IX_ || nextPhon == _UH_) {
                            targetPhon = _DX_;
                        }
                    } else if(curPhon == _T_) {
                        // T flap rules
                        if(nextPhon == _OW_) {
                            if((s->_phonCtrlBuf2[s->_phonBuf2InIndex - 1] & kStressField) != 0 &&
                               (next2Phon != _R_ || (next2Ctrl & kWord_Initial_Consonant) != 0)) {
                                targetPhon = _DX_;
                            }
                        } else if((nextPhon == _AH_ || nextPhon == _AX_) &&
                              next2Phon == _R_ && (nextCtrl & kPrimaryStress) == 0) {
                            if((curCtrl & kWord_Initial_Consonant) == 0 && (nextCtrl & kPrimaryStress) == 0) {
                                targetPhon = _DX_;
                            }
                        } else if(nextPhon == _ER_) {
                            if((curCtrl & kWord_Initial_Consonant) == 0) {
                                targetPhon = _DX_;
                            }
                        } else if((nextPhon == _AX_ || nextPhon == _IY_ || nextPhon == _IX_ || nextPhon == _EL_) && (next2Phon != _R_ || (next2Ctrl & kWord_Initial_Consonant) != 0) && (nextCtrl & kPrimaryStress) == 0) {
                            targetPhon = _DX_;
                        }
                    } else { // curPhon == _D_
                        if(nextPhon == _OW_) {
                            if((s->_phonCtrlBuf2[s->_phonBuf2InIndex - 1] & kStressField) != 0) {
                                targetPhon = _DX_;
                            }
                        } else if(nextPhon == _AX_ || nextPhon == _IY_ || nextPhon == _IX_ ||
                              nextPhon == _EL_ || nextPhon == _ER_ || nextPhon == _IH_ ||
                              nextPhon == _AH_ || nextPhon == _AA_) {
                            targetPhon = _DX_;
                        }
                    }
                }
            }
        }
    SKIP_FLAP:

        // H deletion (Hertz 1982 rule 9): non-word-initial HH before an unstressed vowel
        // is typically elided in connected speech ("tell him" -> "tell-im").
        // Never applies to Japanese: every mora's /h/ is phonemic regardless of position.
        if(curPhon == _HH_ && (curCtrl & kWord_Initial_Consonant) == 0 && (curCtrl & kJapaneseMora) == 0 && (nextFlags & kVowelF) != 0 && (nextCtrl & kPrimOrEmphStress) == 0) {
            delFwd = true;
            goto STUFF_BUFF;
        }

    STUFF_BUFF:
        if(!delFwd) {
            s->_phonBuf2[s->_phonBuf2InIndex]	  = targetPhon;
            s->_phonCtrlBuf2[s->_phonBuf2InIndex]	  = curCtrl;
            s->_userPitchBuf2[s->_phonBuf2InIndex]  = (int16_t)(userPitch + lastUserPitch);
            s->_userDurBuf2[s->_phonBuf2InIndex]	  = userDur;
            s->_userNoteBuf2[s->_phonBuf2InIndex]	  = userNote;
            s->_userRateBuf2[s->_phonBuf2InIndex]	  = userRate;
            s->_aspirationBuf2[s->_phonBuf2InIndex] = aspiration;
            s->_tiltBuf2[s->_phonBuf2InIndex]	  = tilt;
            s->_effortBuf2[s->_phonBuf2InIndex]	  = effort;
            s->_vibDepthBuf2[s->_phonBuf2InIndex]	  = vibDepth;
            s->_vibRateBuf2[s->_phonBuf2InIndex]	  = vibRate;
            s->_tremDepthBuf2[s->_phonBuf2InIndex]  = tremDepth;
            s->_tremRateBuf2[s->_phonBuf2InIndex]	  = tremRate;

            if(s->_phonBuf2InIndex < s->_phonBuf2Limit) {
                s->_phonBuf2InIndex++;
            }
        } else {
            s->_userPitchBuf2[s->_phonBuf2InIndex - 1] += userPitch;
            if(userDur != AudioProcessor_kDur_One) {
                s->_userDurBuf2[s->_phonBuf2InIndex - 1] = userDur;
            }
            if(userRate != 0) {
                s->_userRateBuf2[s->_phonBuf2InIndex - 1] = userRate;
            }

            if(aspiration > 0) {
                s->_aspirationBuf2[s->_phonBuf2InIndex - 1] = aspiration;
            }
            if(tilt > 0) {
                s->_tiltBuf2[s->_phonBuf2InIndex - 1] = tilt;
            }
            if(effort > 0) {
                s->_effortBuf2[s->_phonBuf2InIndex - 1] = effort;
            }
            if(vibDepth > 0) {
                s->_vibDepthBuf2[s->_phonBuf2InIndex - 1] = vibDepth;
            }
            if(vibRate > 0) {
                s->_vibRateBuf2[s->_phonBuf2InIndex - 1] = vibRate;
            }
            if(tremDepth > 0) {
                s->_tremDepthBuf2[s->_phonBuf2InIndex - 1] = tremDepth;
            }
            if(tremRate > 0) {
                s->_tremRateBuf2[s->_phonBuf2InIndex - 1] = tremRate;
            }

            if((curCtrl & kSyllable_Start) != 0) {
                s->_phonCtrlBuf1[outIdx + 1] |= kSyllable_Start;
            }
        }
        if(insertGlot) {
            s->_phonBuf2[s->_phonBuf2InIndex]	  = _QX_;
            s->_phonCtrlBuf2[s->_phonBuf2InIndex]	  = 0;
            s->_userPitchBuf2[s->_phonBuf2InIndex]  = s->_userPitchBuf2[s->_phonBuf2InIndex - 1];
            s->_userDurBuf2[s->_phonBuf2InIndex]	  = AudioProcessor_kDur_One;
            s->_userNoteBuf2[s->_phonBuf2InIndex]	  = 0;
            s->_userRateBuf2[s->_phonBuf2InIndex]	  = 0;
            s->_aspirationBuf2[s->_phonBuf2InIndex] = aspiration;
            s->_tiltBuf2[s->_phonBuf2InIndex]	  = tilt;
            s->_effortBuf2[s->_phonBuf2InIndex]	  = effort;
            s->_vibDepthBuf2[s->_phonBuf2InIndex]	  = vibDepth;
            s->_vibRateBuf2[s->_phonBuf2InIndex]	  = vibRate;
            s->_tremDepthBuf2[s->_phonBuf2InIndex]  = tremDepth;
            s->_tremRateBuf2[s->_phonBuf2InIndex]	  = tremRate;

            if(s->_phonBuf2InIndex < s->_phonBuf2Limit) {
                s->_phonBuf2InIndex++;
            }
        }

        lastUserPitch += userPitch;
    }
}

// Per-class duration balance applied on top of the Klatt/Hertz rules.

static AudioProcessor_Manner AudioProcessor_MannerOf(int16_t p) {
    p = (int16_t)Tables_Analog(p);
    if(p == _DX_) return AudioProcessor_kFlap;
    if(p >= _F_ && p <= _HH_) return (Tables_GetFeatureFlags(p) & kVoicedF) != 0 ? AudioProcessor_kVoicedFric : AudioProcessor_kVoicelessFric;
    if(p == _CH_) return AudioProcessor_kVoicelessAffricate;
    if(p == _JH_) return AudioProcessor_kVoicedAffricate;
    if(p == _B_ || p == _D_ || p == _G_ || p == _DD_) return AudioProcessor_kVoicedStop;
    if(p == _P_ || p == _T_ || p == _K_ || p == _TX_) return AudioProcessor_kVoicelessStop;
    if(p >= _M_ && p <= _NG_) return AudioProcessor_kNasal;
    if(p == _R_ || p == _L_ || p == _RX_ || p == _LX_) return AudioProcessor_kLiquid;
    if(p == _W_ || p == _Y_) return AudioProcessor_kGlide;
    return AudioProcessor_kNoManner;
}

static int32_t AudioProcessor_StressOf(int64_t ctrl) {
    return (ctrl & kPrimOrEmphStress) != 0 ? 2 : (ctrl & kSecondaryStress) != 0 ? 1 : 0;
}

static bool AudioProcessor_SilentAt(AudioProcessorState* s, int32_t i) {
    return AudioProcessor_GetPhon2(s, i) == _SIL_;
}

static bool AudioProcessor_VowelAt(AudioProcessorState* s, int32_t i) {
    int16_t p = (int16_t)Tables_Analog(AudioProcessor_GetPhon2(s, i));
    return (p >= _IY_ && p <= _UR_) || p == _EL_ || p == _EN_ || (p >= _PT_AA_ && p <= _PT_UWN_);
}

static bool AudioProcessor_WordStartAt(AudioProcessorState* s, int32_t i) {
    return !AudioProcessor_SilentAt(s, i) && ((AudioProcessor_GetCtrl2(s, i) & kWord_Start) != 0 || AudioProcessor_SilentAt(s, i - 1));
}

// Length of an English segment at the normal rate, a log sum of context factors (van Santen 1992, 1994).
// Fitted to four readers and the earlier Klatt rules, negative when a sound has no entry.
static double AudioProcessor_EnglishDurationMs(AudioProcessorState* s, int32_t i) {
    const bool   vowel  = AudioProcessor_VowelAt(s, i);
    const AudioProcessor_Manner manner = vowel ? AudioProcessor_kNoManner : AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i));
    if(!vowel && manner == AudioProcessor_kNoManner) {
        return -1.0;
    }

    // the word
    int32_t first = i, last = i;
    while(!AudioProcessor_WordStartAt(s, first)) first--;
    while(!AudioProcessor_SilentAt(s, last + 1) && !AudioProcessor_WordStartAt(s, last + 1)) last++;
    int32_t vowels = 0, after = 0;
    int64_t wordCtrl = 0;
    for(int32_t k = first; k <= last; k++) {
        wordCtrl |= AudioProcessor_GetCtrl2(s, k);
        if(AudioProcessor_VowelAt(s, k)) {
            vowels++;
            after += k > i ? 1 : 0;
        }
    }
    const int32_t wordType = (wordCtrl & kContent_Word) != 0 ? 0 : (wordCtrl & kPronounWord) != 0 ? 1 : 2;

    // distance to the pause, the last rhyme starts at its vowel
    int32_t toPause = 0;
    for(int32_t k = i + 1; !AudioProcessor_SilentAt(s, k); k++) {
        toPause += AudioProcessor_VowelAt(s, k) ? 1 : 0;
    }
    bool afterVowel = vowel;
    for(int32_t k = i - 1; !afterVowel && !AudioProcessor_SilentAt(s, k); k--) {
        afterVowel = AudioProcessor_VowelAt(s, k);
    }
    const bool    rhyme   = toPause == 0 && afterVowel;
    const int32_t phrase  = rhyme ? 2 : toPause == 1 ? 1 : 0;
    const bool    start   = AudioProcessor_WordStartAt(s, i);
    const bool    prevV   = AudioProcessor_VowelAt(s, i - 1);
    const bool    nextV   = AudioProcessor_VowelAt(s, i + 1);
    const bool    nextNew = AudioProcessor_WordStartAt(s, i + 1);

    if(vowel && AudioProcessor_GetPhon2(s, i) >= _PT_AA_) {
        return AudioProcessor_PortugueseVowelMs(AudioProcessor_GetPhon2(s, i), AudioProcessor_StressOf(AudioProcessor_GetCtrl2(s, i)) != 0, phrase, toPause);
    }
    if(vowel) {
        int32_t before = start ? (AudioProcessor_SilentAt(s, i - 1) ? 0 : prevV ? 1 : 2) : prevV ? 3 : 4 + (int32_t)AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i - 1));
        if(!start && !prevV && AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i - 1)) == AudioProcessor_kNoManner) {
            before = 2;
        }
        const bool closed = !AudioProcessor_SilentAt(s, i + 1) && !nextV && !nextNew;
        int32_t	   follow;
        if(AudioProcessor_SilentAt(s, i + 1)) {
            follow = 1;
        } else if(nextNew) {
            follow = nextV ? 2 : 0;
        } else if(nextV) {
            follow = 3;
        } else {
            const AudioProcessor_Manner m = AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i + 1));
            follow	       = m == AudioProcessor_kNoManner ? 0 : 4 + (int32_t)m;
            if((m == AudioProcessor_kNasal || m == AudioProcessor_kLiquid) && !AudioProcessor_SilentAt(s, i + 2) && !AudioProcessor_WordStartAt(s, i + 2) && !AudioProcessor_VowelAt(s, i + 2)) {
                const AudioProcessor_Manner m2 = AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i + 2));
                const bool   hard = m2 == AudioProcessor_kVoicelessStop || m2 == AudioProcessor_kVoicelessFric || m2 == AudioProcessor_kVoicelessAffricate;
                if(hard || m2 == AudioProcessor_kVoicedStop || m2 == AudioProcessor_kVoicedFric || m2 == AudioProcessor_kVoicedAffricate) {
                    follow = 14 + (m == AudioProcessor_kLiquid ? 2 : 0) + (hard ? 0 : 1);
                }
            }
        }
        const int32_t stress = AudioProcessor_StressOf(AudioProcessor_GetCtrl2(s, i));
        const int32_t sum    = Tables_VowelDuration[AudioProcessor_GetPhon2(s, i)][wordType][stress] +
                    Tables_VowelDurationStress[wordType][stress][vowels == 1 ? 1 : 0] + Tables_VowelDurationBefore[before] +
                    Tables_VowelDurationSyllable[AudioProcessor_MinI32(after, (int32_t)2)][closed ? 1 : 0] + Tables_VowelDurationAfter[phrase][follow];
        return exp(Tables_kVowelDurationBase + sum * 0.01);
    }

    static const int8_t kGroup[8] = {0, 0, 1, 1, 2, 3, 4, 5};
    const bool	    end	      = AudioProcessor_SilentAt(s, i + 1) || nextNew;
    const int32_t	    place     = start ? (nextV ? 0 : 1) : end ? (prevV ? 2 : 3) : prevV ? (nextV ? 4 : 5) : (nextV ? 6 : 7);
    const int32_t	    group     = kGroup[place];
    const AudioProcessor_Manner	    nextM     = AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i + 1));
    const AudioProcessor_Manner	    prevM     = AudioProcessor_MannerOf(AudioProcessor_GetPhon2(s, i - 1));
    int32_t		    next      = 0;
    if(!AudioProcessor_SilentAt(s, i + 1)) {
        next = (nextNew ? 12 : 1) + (nextV ? 0 : nextM == AudioProcessor_kNoManner ? 0 : 1 + (int32_t)nextM);
    }
    const int32_t prev = prevV ? 3 : start ? (AudioProcessor_SilentAt(s, i - 1) ? 0 : 2) : prevM == AudioProcessor_kNoManner ? 2 : 4 + (int32_t)prevM;
    int32_t	      stressPrev = 0, stressNext = 0;
    for(int32_t k = i - 1; !AudioProcessor_SilentAt(s, k); k--) {
        if(AudioProcessor_VowelAt(s, k)) {
            stressPrev = AudioProcessor_StressOf(AudioProcessor_GetCtrl2(s, k));
            break;
        }
    }
    for(int32_t k = i + 1; !AudioProcessor_SilentAt(s, k); k++) {
        if(AudioProcessor_VowelAt(s, k)) {
            stressNext = AudioProcessor_StressOf(AudioProcessor_GetCtrl2(s, k));
            break;
        }
    }
    // Row from the English analog, as MannerOf uses, so Spanish consonants stay inside the table
    const int32_t sum = Tables_ConsonantDuration[Tables_Analog(AudioProcessor_GetPhon2(s, i)) - _M_][place] + Tables_ConsonantDurationAfter[group][next] +
                Tables_ConsonantDurationBefore[group][prev] + Tables_ConsonantDurationStress[group][stressNext][stressPrev] +
                Tables_ConsonantDurationPhrase[phrase][rhyme ? 1 : 0][manner] + Tables_ConsonantDurationWord[wordType];
    return exp(Tables_kConsonantDurationBase + sum * 0.01);
}

// intrinsic length times stress, nasality and nearness to pause
static double AudioProcessor_PortugueseVowelMs(int16_t phon, bool stressed, int32_t phrase, int32_t toPause) {
    const double kUn = 57.2, kSt = 72.6, kFin = 1.6, kFinU = 1.3, kNas = 1.2;
    // Spanish is syllable timed, stress adds only about 11 ms (Ortega-Llebaria and Prieto 2011)
    const double kUnEs = 62.0, kStEs = 70.0;
    const bool	 es	   = phon >= _ES_AA_;
    double		 intrinsic = 1.0;
    if(phon == _PT_AA_ || phon == _PT_AXN_ || phon == _ES_AA_) {
        intrinsic = 1.1;
    } else if(phon == _PT_IY_ || phon == _PT_UW_ || phon == _PT_IYN_ || phon == _PT_UWN_ || phon == _ES_IY_ || phon == _ES_UW_) {
        intrinsic = 0.95;
    } else if(phon == _PT_AX_ || phon == _PT_IH_ || phon == _PT_UH_) {
        intrinsic = 0.85;
    }
    double ms = (stressed ? (es ? kStEs : kSt) : (es ? kUnEs : kUn)) * intrinsic;
    if(phon >= _PT_AXN_ && phon <= _PT_UWN_) {
        ms *= kNas;
    }
    if(stressed && toPause <= 1 && phrase > 0) {
        ms *= kFin; // last stressed vowel before pause
    } else if(!stressed && phrase == 2) {
        ms *= kFinU; // post-tonic vowel at pause
    }
    return ms;
}

static void AudioProcessor_ModDuration(AudioProcessorState* s) {
    s->_durBuf[0] = 1; // initial SIL = 5ms (1 frame)

    const bool    timeline	     = AudioProcessor_UseRateTimeline(s);
    const int64_t savedRateRatio = s->_rateRatio;
    const int64_t savedLowGain   = s->_rateRatioLowGain;
    if(timeline) {
        s->_rateRatio	  = 65536;
        s->_rateRatioLowGain = 65536;
    }

    bool    emphatic = false;
    int32_t singMs = 0, singFrames = 0;
    for(int32_t i = 1; i < s->_phonBuf2InIndex; i++) {
        int16_t	 curPhon    = AudioProcessor_GetPhon2(s, i);
        int64_t	 curCtrl    = AudioProcessor_GetCtrl2(s, i);
        uint32_t curFlags   = Tables_GetFeatureFlags(curPhon);
        bool	 curIsVowel = (curFlags & kVowelF) != 0;

        // Singing duration
        if((curCtrl & kSingingPhon) != 0) {
            if(curPhon == _SIL_ && (curCtrl & kSingingDuration) == 0) {
                // A SIL inside a singing phoneme group (from an unrecognised phoneme letter) must not insert a full 200 ms pause - give it one frame.
                s->_durBuf[i] = 1;
            } else if((curCtrl & kSingingDuration) != 0) {
                // Note-timed vowels use exact user duration
                s->_durBuf[i] = AudioProcessor_TimedFrames(&singMs, singFrames, s->_userDurBuf2[i]);
            } else {
                // Consonants before/after the note vowel use minimum duration
                // so consonants are brief and the vowel sustains the note.
                int32_t dd = Tables_GetMinimumDuration(curPhon) / AudioProcessor_kFrameTime;
                if(dd < 1) {
                    dd = 1;
                }
                s->_durBuf[i] = dd;
            }
            singMs += (curCtrl & kSingingDuration) != 0 ? 0 : s->_durBuf[i] * AudioProcessor_kFrameTime;
            singFrames += s->_durBuf[i];
            continue;
        }

        // Japanese mora-timed duration (Port et al. 1987)
        if((curCtrl & kJapaneseMora) != 0) {
            int32_t targetMs = s->_userDurBuf2[i];
            if(s->_speechRate != AudioProcessor_kMora_Speech_Rate) {
                targetMs = (int32_t)((targetMs * AudioProcessor_kMora_Speech_Rate) / s->_speechRate);
            }
            int32_t d  = targetMs / AudioProcessor_kFrameTime;
            s->_durBuf[i] = AudioProcessor_MaxI32(d, (int32_t)1);
            continue;
        }

        // Pause insertion
        if(curPhon == _SIL_ && (curCtrl & kSingingDuration) == 0) {
            int32_t tempS	= (int32_t)((curCtrl & kSilenceTypeField) >> kSilenceTypeShift);
            int32_t durHold = tempS != 0
                          ? Tables_BoundaryDurationTable[AudioProcessor_MinI32(tempS, (int32_t)Tables_kBoundaryDurationTableLength - 1)]
                          : 200;

            if(tempS == kBND_Pause && (s->_phonCtrlBuf2[i - 1] & kSpanishWord) != 0) {
                // Spanish comma pause runs about half the English one
                durHold = durHold / 2;
            }
            durHold = (int32_t)((durHold * s->_rateRatio) >> 16);

            if(!s->_singing && (curCtrl & kSilenceDuration) != 0) {
                durHold = s->_userNoteBuf2[i];
            }

            if(durHold < 10) {
                durHold = 10;
            }
            {
                int32_t d = (durHold * s->_userDurBuf2[i]) >> AudioProcessor_kDurStepRes;
                d /= AudioProcessor_kFrameTime;
                if(curPhon != _SIL_ && d < 8 / AudioProcessor_kFrameTime) {
                    d = 8 / AudioProcessor_kFrameTime;
                }
                s->_durBuf[i] = AudioProcessor_MaxI32(d, (int32_t)1);
                continue;
            }
        }

        // emphasis runs to the end of its syllable
        if((curCtrl & kWord_Initial_Consonant) != 0 || (curIsVowel && (curCtrl & kStressField) != kEmphaticStress)) {
            emphatic = false;
        }
        if((curCtrl & kStressField) == kEmphaticStress) {
            emphatic = true;
        }
        int32_t emphasis = emphatic ? (curIsVowel ? 60 : 20) : 0;

        // Pronoun emphasis lengthening (VocalConfidence, VoiceData).
        // Applies only to the vowel portion so consonant onsets stay crisp.
        if(s->_vocalConfidence > 0 && (curCtrl & kPronounWord) != 0 && curIsVowel) {
            emphasis += s->_vocalConfidence * 40 / 100;
        }

        // Rate change (Klatt 1979).
        {
            int16_t rateVal = s->_userRateBuf2[i];
            if(rateVal != 0) {
                s->_speechRate = rateVal;
                AudioProcessor_InitRateParams(s);
            }
        }

        {
            double ms = AudioProcessor_EnglishDurationMs(s, i);
            if(ms < 0.0) {
                ms = Tables_GetMinimumDuration(curPhon);
            }
            if((s->_phonCtrlBuf2[i] & kPortugueseWord) != 0 && !AudioProcessor_VowelAt(s, i) && curPhon != _PT_DX_ && curPhon != _PT_YN_ && curPhon != _PT_WN_ && curPhon != _PT_KH_) {
                // Portuguese consonant scale per manner, in AudioProcessor_Manner order
                static const int16_t kPct[] = {100, 87, 108, 85, 100, 100, 100, 88, 65, 80, 100};
                ms = ms * kPct[AudioProcessor_MannerOf(curPhon)] / 100.0;
            }
            // tap before a consonant holds a contact and release, trill about three closures, affricate room for its closure
            if(curPhon == _ES_R_ && !AudioProcessor_VowelAt(s, i + 1)) {
                ms += 20.0;
            } else if(curPhon == _ES_RR_) {
                ms *= 3.0;
            } else if(curPhon == _ES_CH_) {
                ms *= 1.6;
            }
            if(s->_speechRate != AudioProcessor_kNormal_Speech_Rate) {
                ms	 = ms * s->_rateRatioLowGain / 65536.0;
                emphasis = (int32_t)((emphasis * s->_rateRatio) >> 16);
            }
            int32_t durHold = (int32_t)(ms + AudioProcessor_kFrameTime * 0.5) + emphasis;

            int32_t d = (durHold * s->_userDurBuf2[i]) >> AudioProcessor_kDurStepRes;
            d /= AudioProcessor_kFrameTime;
            if(curPhon != _SIL_ && d < 8 / AudioProcessor_kFrameTime) {
                d = 1;
            }
            // 35 ms stop floor.
            if((curFlags & kStopF) != 0 && curPhon != _TX_ && curPhon != _DX_ &&
               d < 35 / AudioProcessor_kFrameTime) {
                d = 35 / AudioProcessor_kFrameTime;
            }
            // 20 ms vowel floor.
            if((curFlags & kVowelF) != 0 && d < 20 / AudioProcessor_kFrameTime) {
                d = 20 / AudioProcessor_kFrameTime;
            }
            // Per-class floor after rate scaling: keep sonorant consonants above
            // one frame so their formant target still registers at extreme rate.
            // Stops and bursts are meant to stay brief and are left alone.
            if((curFlags & kSonorConsonF) != 0 && d < AudioProcessor_kMinSonorantFrames) {
                d = AudioProcessor_kMinSonorantFrames;
            }
            s->_durBuf[i] = AudioProcessor_MaxI32(d, (int32_t)1);
        }
    }

    s->_rateRatio	  = savedRateRatio;
    s->_rateRatioLowGain = savedLowGain;
    AudioProcessor_ApplyRateTimeline(s);
}

static bool AudioProcessor_UseRateTimeline(AudioProcessorState* s) {
    if(s->_singing || s->_speechRate <= AudioProcessor_kNormal_Speech_Rate) {
        return false;
    }
    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        if((s->_phonCtrlBuf2[i] & (kSingingPhon | kJapaneseMora)) != 0) {
            return false;
        }
        if(s->_userRateBuf2[i] != 0) {
            return false;
        }
    }
    return true;
}

static void AudioProcessor_Rescale(AudioProcessorState* s, bool pauses, int32_t target, int32_t source) {
    if(source <= 0) {
        return;
    }
    int32_t seen = 0, done = 0;
    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        if((s->_phonBuf2[i] == _SIL_) != pauses) {
            continue;
        }
        seen += s->_durBuf[i];
        int32_t want = (int32_t)(((int64_t)seen * target) / source);
        s->_durBuf[i]   = AudioProcessor_MaxI32(want - done, (int32_t)1);
        done	     = want;
    }
}

static void AudioProcessor_ApplyRateTimeline(AudioProcessorState* s) {
    if(!AudioProcessor_UseRateTimeline(s)) {
        return;
    }

    int32_t speechFrames = 0;
    int32_t pauseFrames  = 0;
    int32_t pauseCount   = 0;
    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        if(s->_phonBuf2[i] == _SIL_) {
            pauseFrames += s->_durBuf[i];
            pauseCount++;
        } else {
            speechFrames += s->_durBuf[i];
        }
    }
    if(speechFrames <= 0) {
        return;
    }

    const int64_t ratioQ16 = ((int64_t)AudioProcessor_kNormal_Speech_Rate << 16) / s->_speechRate;
    // Pauses take one further rate^-0.5 squeeze, so the words gain that time.
    const int64_t pauseKeepQ16 = (ratioQ16 * RateLin_PauseKeepQ16(s->_speechRate)) >> 16;
    int32_t	      pauseAfter   = (int32_t)(((int64_t)pauseFrames * pauseKeepQ16) >> 16);
    if(pauseAfter < pauseCount) {
        pauseAfter = pauseCount; // a frame each, so clause breaks stay audible
    }

    int32_t length = (int32_t)(((int64_t)(speechFrames + pauseFrames) * ratioQ16) >> 16);
    if(length <= pauseAfter) {
        length = pauseAfter + 1;
    }
    const int32_t speechAfter = length - pauseAfter;

    // Rescale each group against its running total, so integer rounding cannot
    // drift the clause away from the pace that was asked for.
    AudioProcessor_Rescale(s, true, pauseAfter, pauseFrames);
    AudioProcessor_Rescale(s, false, speechAfter, speechFrames);
}

// Heiban (flat) default for Japanese mora-timed clauses:
// mora 1 is low, mora 2 onward is high, pitch falls at the clause boundary.
// Clauses are silence-delimited spans where all tokens carry kJapaneseMora.
static void AudioProcessor_FlushJapaneseClause(AudioProcessorState* s, const int32_t* vowelIdx, int32_t* vowelCount, bool* inJp, bool* assigned) {
    if(*inJp && *vowelCount > 0 && !*assigned) {
        if(*vowelCount >= 2) {
            s->_phonCtrlBuf2[vowelIdx[1]] |= kPitchRise;
        }
        s->_phonCtrlBuf2[vowelIdx[*vowelCount - 1]] |= kPitchFall;
    }
    *vowelCount = 0;
    *inJp	    = false;
    *assigned   = false;
}

static void AudioProcessor_JapanesePitchAssign(AudioProcessorState* s) {
    int32_t vowelIdx[64];
    int32_t vowelCount = 0;
    bool	inJp	   = false;
    bool	assigned   = false; // the parser already knows the accents

    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        int64_t	 curCtrl  = s->_phonCtrlBuf2[i];
        uint32_t curFlags = Tables_GetFeatureFlags(s->_phonBuf2[i]);

        if((curCtrl & kSilenceTypeField) != 0) {
            AudioProcessor_FlushJapaneseClause(s, vowelIdx, &vowelCount, &inJp, &assigned);
            continue;
        }

        if((curCtrl & kJapaneseMora) != 0) {
            inJp		   = true;
            if((curCtrl & (kPitchRise | kPitchFall)) != 0) assigned = true;
            bool isPitchBearer = (curFlags & kVowelF) != 0 ||
                         s->_phonBuf2[i] == (int16_t)_N_;
            if(isPitchBearer && vowelCount < 64) {
                vowelIdx[vowelCount++] = i;
            }
        } else {
            AudioProcessor_FlushJapaneseClause(s, vowelIdx, &vowelCount, &inJp, &assigned);
        }
    }
    AudioProcessor_FlushJapaneseClause(s, vowelIdx, &vowelCount, &inJp, &assigned);
}

// Assigns rise/fall pitch markers to vowels in the phoneme buffer.
// The first stressed vowel in the clause starts the nuclear rise.
// The last stressed vowel (or final vowel if none stressed) gets the nuclear fall.
// Content-word vowels in the head get kPitchRise1; function words get kPitchFall1.
// These markers are consumed by FillPitchBuf to place accent events.
static void AudioProcessor_PitchRaiseAndFall(AudioProcessorState* s) {
    const int32_t kFallen = 0, kRaised = 1, kStart = 2, kFinished = 3;

    int32_t pState = kStart, lastState = kStart;
    int32_t wdIndex = 0, firstWord = 0, lastWord = 0;
    int64_t wdType[64];
    int32_t savedWdIndex = 0, savedFirstWord = 0, savedLastWord = 0;

    for(int32_t index = 0; index < s->_phonBuf2InIndex; index++) {
        int16_t	 curPhon  = s->_phonBuf2[index];
        int64_t	 curCtrl  = s->_phonCtrlBuf2[index];
        uint32_t curFlags = Tables_GetFeatureFlags(curPhon);

        if((curCtrl & kSilenceTypeField) != 0) {
            pState	    = kStart;
            wdIndex	    = 0;
            firstWord   = 0;
            lastWord    = 0;
            lastState   = kStart;
            continue;
        }

        if((curCtrl & kJapaneseMora) != 0) continue;

        if(pState == kRaised && (curCtrl & kBoundryTypeField) == kWord_Start) {
            // Function words carry no head accent (Taylor 2000: accents mark content words).
            wdType[wdIndex] = (curCtrl & kContent_Word) != 0 ? kPitchRise1 : 0;
            if(wdIndex < 63) {
                wdIndex++;
            }
            lastWord    = index;
            if(lastState == kStart && pState == kRaised) {
                lastState = kRaised;
                firstWord = index;
            }
        }

        if((curFlags & kVowelF) != 0) {
            if(pState == kStart) {
                if(AudioProcessor_CountVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState = kFinished;
                } else if((curCtrl & kPrimOrEmphStress) != 0 &&
                      AudioProcessor_CountStressVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState = kFinished;
                } else if((curCtrl & kIsStressed) != 0 &&
                      AudioProcessor_CountStressVowelsTillBoundry(s, kTerm_End, index) == 0 &&
                      AudioProcessor_CountAnyStressVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    // No primary stress anywhere: default nucleus is the last stressed vowel.
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState = kFinished;
                } else if((curCtrl & kIsStressed) != 0) {
                    s->_phonCtrlBuf2[index] |= kPitchRise;
                    // Primary stress implies content word (function primaries are demoted),
                    // so the first accentable word also gets a head accent event.
                    if((curCtrl & kPrimOrEmphStress) != 0) {
                        s->_phonCtrlBuf2[index] |= kPitchRise1;
                    }
                    pState = kRaised;
                }
            } else if(pState == kRaised) {
                if(AudioProcessor_CountVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState	       = kFallen;
                    savedWdIndex   = wdIndex;
                    savedFirstWord = firstWord;
                    savedLastWord  = lastWord;
                } else if((curCtrl & kPrimOrEmphStress) != 0 &&
                      AudioProcessor_CountStressVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState	       = kFallen;
                    savedWdIndex   = wdIndex;
                    savedFirstWord = firstWord;
                    savedLastWord  = lastWord;
                } else if((curCtrl & kIsStressed) != 0 &&
                      AudioProcessor_CountStressVowelsTillBoundry(s, kTerm_End, index) == 0 &&
                      AudioProcessor_CountAnyStressVowelsTillBoundry(s, kTerm_End, index) == 0) {
                    // No primary stress anywhere: default nucleus is the last stressed vowel.
                    s->_phonCtrlBuf2[index] |= kPitchFall;
                    pState	       = kFallen;
                    savedWdIndex   = wdIndex;
                    savedFirstWord = firstWord;
                    savedLastWord  = lastWord;
                }
            }
        }
    }

    savedWdIndex -= 1;
    if(savedWdIndex >= 1) {
        bool	action = false;
        int32_t wi     = 0;
        for(int32_t index = savedFirstWord; index < savedLastWord; index++) {
            int16_t	 curPhon  = s->_phonBuf2[index];
            int64_t	 curCtrl  = s->_phonCtrlBuf2[index];
            uint32_t curFlags = Tables_GetFeatureFlags(curPhon);

            if((curCtrl & kJapaneseMora) != 0) continue;

            if((curCtrl & kBoundryTypeField) == kWord_Start) {
                action = true;
            }

            if((curFlags & kVowelF) != 0 && action) {
                if(!AudioProcessor_AnyStressVowelsRemain(s, index)) {
                    action = false;
                    if(wi < savedWdIndex && (curCtrl & kIsStressed) != 0) {
                        s->_phonCtrlBuf2[index] |= wdType[wi];
                    }
                    wi++;
                }
            }
        }
    }
}

static int32_t AudioProcessor_CountVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex) {
    int32_t count = 0;
    for(int32_t i = curIndex; i < s->_phonBuf2InIndex; i++) {
        if(i != curIndex && (AudioProcessor_PhonemeFeatureFlagsSafe(s->_phonBuf2[i]) & kVowelF) != 0) {
            count++;
        }
        if((s->_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
            break;
        }
    }
    return count;
}

static int32_t AudioProcessor_CountStressVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex) {
    int32_t count = 0;
    for(int32_t i = curIndex; i < s->_phonBuf2InIndex; i++) {
        if(i != curIndex &&
           (s->_phonCtrlBuf2[i] & kPrimOrEmphStress) != 0 &&
           (AudioProcessor_PhonemeFeatureFlagsSafe(s->_phonBuf2[i]) & kVowelF) != 0) {
            count++;
        }
        if((s->_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
            break;
        }
    }
    return count;
}

static int32_t AudioProcessor_CountAnyStressVowelsTillBoundry(AudioProcessorState* s, int64_t boundary, int32_t curIndex) {
    int32_t count = 0;
    for(int32_t i = curIndex; i < s->_phonBuf2InIndex; i++) {
        if(i != curIndex &&
           (s->_phonCtrlBuf2[i] & kIsStressed) != 0 &&
           (AudioProcessor_PhonemeFeatureFlagsSafe(s->_phonBuf2[i]) & kVowelF) != 0) {
            count++;
        }
        if((s->_phonCtrlBuf2[i] & kSyllableTypeField) >= boundary) {
            break;
        }
    }
    return count;
}

static bool AudioProcessor_AnyStressVowelsRemain(AudioProcessorState* s, int32_t curIndex) {
    for(int32_t i = curIndex + 1; i < s->_phonBuf2InIndex; i++) {
        if((s->_phonCtrlBuf2[i] & kBoundryTypeField) == kWord_Start) {
            break;
        }
        if((s->_phonCtrlBuf2[i] & kPrimOrEmphStress) != 0 &&
           (AudioProcessor_PhonemeFeatureFlagsSafe(s->_phonBuf2[i]) & kVowelF) != 0) {
            return true;
        }
    }
    return false;
}

static uint32_t AudioProcessor_PhonemeFeatureFlagsSafe(int16_t p) {
    return Tables_GetFeatureFlags(p);
}

// Calc_Ramp_Steps

static void AudioProcessor_CalcRampSteps(AudioProcessorState* s) {
    const int32_t kRampMode = 0;
    int32_t	      rampIndex = 0, mode = kRampMode, accum = 1;

    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        int64_t curCtrl	   = AudioProcessor_GetCtrl2(s, i);
        int64_t curSylType = curCtrl & kSyllableTypeField;
        int32_t curDur	   = s->_durBuf[i];

        if(mode == kRampMode) {
            if((curCtrl & kSilenceTypeField) != 0 || (curSylType & kTerm_End) != 0) {
                int64_t step = ((int64_t)(s->_baselineFallStart - s->_baselineFallEnd) << 16) / accum;
                if((curSylType & kTerm_End) != 0) {
                    if(s->_endPunctuation == _Comma_ || s->_endPunctuation == _Quest_ ||
                       s->_endPunctuation == _Tilde_ || s->_endPunctuation == _Ellipsis_) {
                        step >>= 1;
                    }
                }
                if(rampIndex < AudioProcessor_kMaxRamps) {
                    s->_rampSteps[rampIndex++] = step;
                }
                accum = 1;
            } else {
                accum += curDur;
            }
        }
    }

    s->_curRamp = 0;
}

// Fill_Pitch_Buf - prosody event generation.
//
// Events carry (amplitude, duration); PitchInterpolator maps them
// to Fujisaki phrase/accent/boundary commands.
//
// Nuclear accent (kPitchRise / kPitchFall):
//   kPitchRise marks the start of the nuclear region; no F0 event fires on this vowel.
//   kPitchFall carries the full nuclear accent as a single event.
//   English declaratives: peak-targeting nuclear hat (H* shape).
//   English questions: near-level nuclear before the rising boundary tone.
//   Japanese: one event per accent phrase, held from kPitchRise to kPitchFall.
//
// Pre-nuclear head (kPitchRise1 / kPitchFall1):
//   Smaller accent events on stressed vowels in the pre-nuclear region.
//
// Stress accent (kPrimOrEmphStress):
//   Upward excursion at each stressed syllable.
//
// Boundary tones (at kTerm_End):
//   Rising or falling boundary, stored as a pitch offset (kPitchBoundry_Flg).

static void AudioProcessor_FillPitchBuf(AudioProcessorState* s) {
    bool pitchIsFallen    = true;
    s->_pitchBufInIndex      = 0;
    int32_t stressCounter = 0;
    int32_t curBaseline   = 0;
    s->_pitchTimeOffset      = 0;
    s->_lastEventTime	      = 0;

    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        int16_t	 curPhon    = AudioProcessor_GetPhon2(s, i);
        int64_t	 curCtrl    = AudioProcessor_GetCtrl2(s, i);
        uint32_t curFlags   = Tables_GetFeatureFlags(curPhon);
        int64_t	 curStress  = curCtrl & kStressField;
        int64_t	 curSylType = curCtrl & kSyllableTypeField;
        int32_t	 curDur	    = s->_durBuf[i];

        int64_t prevCtrl = AudioProcessor_GetCtrl2(s, i - 1);

        // Phrase reset after silence - resets the baseline accumulator in PitchInterpolator.
        if(((prevCtrl & kSilenceTypeField) >> kSilenceTypeShift) != 0) {
            int16_t resetAmt = (int16_t)((0 - curBaseline) * s->_vpBreakStrength / 50);
            AudioProcessor_StorePitchEvent(s, resetAmt, 0, 0, kPhraseReset);
            curBaseline += resetAmt;
            pitchIsFallen = true;
        }

        bool isVowelSlot = (curFlags & kVowelF) != 0 ||
                   ((curCtrl & kJapaneseMora) != 0 && (curPhon == _N_ || (curCtrl & (kPitchRise | kPitchFall)) != 0));
        if(isVowelSlot) {
            // NUCLEAR RISE - marks the start of the nuclear region.
            // English: no separate event; the nuclear accent fires as a single H* event
            // at the kPitchFall vowel below (Taylor 2000 single-event-per-nucleus model).
            if((curCtrl & kPitchRise) != 0 && pitchIsFallen) {
                if((curCtrl & kJapaneseMora) != 0) {
                    // one command held to the end of the vowel before the drop
                    int32_t held = curDur;
                    for(int32_t k = i; k + 1 < s->_phonBuf2InIndex && (AudioProcessor_GetCtrl2(s, k) & kPitchFall) == 0; k++) {
                        held += s->_durBuf[k + 1];
                    }
                    // no other accent before the next pause means the phrase ends at it
                    int16_t flags = kPitchRiseFall_Flg | kPitchJapanese_Flg | kPitchPrePause_Flg;
                    for(int32_t k = i + 1; k < s->_phonBuf2InIndex && AudioProcessor_GetPhon2(s, k) != _SIL_; k++) {
                        if((AudioProcessor_GetCtrl2(s, k) & kPitchRise) != 0) {
                            flags &= ~kPitchPrePause_Flg;
                            break;
                        }
                    }
                    AudioProcessor_StorePitchEvent(s, s->_vpRiseAmt, (int16_t)held, AudioProcessor_kJapaneseAccentOnset, flags);
                    curBaseline += s->_vpRiseAmt;
                }
                pitchIsFallen = false;
            }

            // STRESS ACCENT (emphatic only)
            // Per Taylor 2000, all F0 movement comes from assigned accents (nuclear/head).
            // Primary-stressed but unaccented syllables have no F0 event.
            // Only emphatic stress (user-commanded, e.g. ALL CAPS) fires an accent event.
            if(curStress == kEmphaticStress &&
               (curCtrl & (kPitchRise | kPitchFall | kPitchRise1 | kPitchFall1)) == 0) {
                int16_t pitchT = (int16_t)(AudioProcessor_kHZ_28 + (s->_vpEmphasisBoost * AudioProcessor_kHZ_14 / 100));

                switch(stressCounter) {
                    case 0:
                        pitchT += AudioProcessor_kHZ_10;
                        break;
                    case 1:
                        pitchT += AudioProcessor_kHZ_9;
                        break;
                    case 2:
                        pitchT += AudioProcessor_kHZ_6;
                        break;
                    case 3:
                        pitchT += AudioProcessor_kHZ_4;
                        break;
                    default:
                        break;
                }

                if(s->_endPunctuation == _Quest_ || s->_endPunctuation == _Tilde_) {
                    pitchT >>= 1;
                }

                int16_t timeT = (curSylType & kTerm_End) != 0
                            ? (int16_t)((-60) / AudioProcessor_kFrameTime)
                            : (int16_t)0;

                // exclamations widen accents, intonation not pressure
                int32_t stressGain = (s->_endPunctuation == _Exclam_) ? s->_vpStressGain * 3 / 2 : s->_vpStressGain;
                pitchT		   = (int16_t)((stressGain * pitchT) >> 16);

                // Stress accent: brief rise-fall, amplitude pitchT
                AudioProcessor_StorePitchEvent(s, pitchT, curDur, timeT, kPitchStress_Flg);
                stressCounter++;
            }

            // NUCLEAR FALL
            if((curCtrl & kPitchFall) != 0) {
                // Nuclear depth comes from clause type, not nucleus position (Taylor 2000):
                // a mid-clause nucleus falls as far as a clause-final one.
                int16_t fallAmt;
                if((curSylType & kTerm_End) == 0 && (curSylType & kVerb_End) != 0) {
                    fallAmt = 0;
                } else {
                    if(s->_endPunctuation == _Comma_) {
                        // Continuation: moderate fall, boundary rise supplies the L-H%.
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_12);
                    } else if(s->_endPunctuation == _Period_) {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_20);
                    } else if(s->_endPunctuation == _Quest_) {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_7);
                    } else if(s->_endPunctuation == _Exclam_) {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_20);
                    } else if(s->_endPunctuation == _Tilde_) {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_4);
                    } else if(s->_endPunctuation == _Ellipsis_) {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_14);
                    } else {
                        fallAmt = (int16_t)(0 - AudioProcessor_kHZ_12);
                    }
                    if(s->_endPunctuation == _Period_ || s->_endPunctuation == _Exclam_) {
                        fallAmt += (int16_t)(s->_vpUptalkAmt * (AudioProcessor_kHZ_20 + AudioProcessor_kHZ_4) / 100);
                    }
                }

                // English: peak-targeting nuclear hat. The event rises to the same
                // absolute peak line as the head accents (RiseAmt1) and plunges to
                // an absolute floor of fallAmt below the baseline (MITalk Tune A
                // constant terminal value). amp encodes 2*peak+floor.
                if((curCtrl & kJapaneseMora) != 0) {
                    fallAmt = (int16_t)(0 - s->_vpRiseAmt);
                } else {
                    int16_t floorDepth = (int16_t)((int64_t)s->_vpAssertiveness * (0 - fallAmt) >> 16);
                    fallAmt = (int16_t)(0 - floorDepth);
                }
                curBaseline += fallAmt;
                pitchIsFallen = true;
            }

            // PRONOUN ACCENT: mild rise-fall on pronoun vowels, scaled by VocalConfidence.
            // Fires regardless of stress - confident speakers mark I/you/he/she/it/we/they
            // with a subtle peak even when unstressed.
            if(s->_vocalConfidence > 0 && (curCtrl & kPronounWord) != 0 &&
               (curCtrl & (kPitchRise | kPitchFall | kPitchRise1 | kPitchFall1)) == 0) {
                int16_t pronounAmt = (int16_t)(AudioProcessor_kHZ_10 * s->_vocalConfidence / 100);
                if(pronounAmt > 0) {
                    AudioProcessor_StorePitchEvent(s, pronounAmt, curDur, (int16_t)(curDur / 2), kPitchStress_Flg);
                }
            }

            // BOUNDARY TONES (question, tilde, comma).
            // Stored as pitch-offset targets (kPitchBoundry_Flg), not F0 excursions.
            // PitchInterpolator accumulates them into _punctOffset and adds the offset
            // directly to the pitch target - the same mechanism as the original IIR path.
            // Multiple events per clause let the offset ramp across the vowel duration;
            // the last event before the boundary wins and persists until phrase reset.
            if((curSylType & kTerm_End) != 0 &&
               (s->_endPunctuation == _Comma_ || s->_endPunctuation == _Quest_ || s->_endPunctuation == _Tilde_)) {
                if(s->_endPunctuation == _Quest_) {
                    // low start, then the rise lands at 3/4 of the final vowel so it is heard on voicing rather than on a trailing voiceless consonant
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kQuestRiseStart, 0, 0, kPitchBoundry_Flg);
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kQuestRiseEnd, 0, (int16_t)(curDur * 3 / 4), kPitchBoundry_Flg);
                } else if(s->_endPunctuation == _Tilde_) {
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kHZ_7, 0, 0, kPitchBoundry_Flg);
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kHZ_18, 0, (int16_t)(curDur * 2 / 5), kPitchBoundry_Flg);
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kHZ_4, 0, curDur, kPitchBoundry_Flg);
                } else if((curCtrl & kJapaneseMora) != 0) {
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kContRiseStart, 0, 0, kPitchBoundry_Flg);
                    AudioProcessor_StorePitchEvent(s, AudioProcessor_kContRiseEnd, 0, curDur, kPitchBoundry_Flg);
                }
            }
        }

        s->_pitchTimeOffset += curDur;
    }
}

// Stores one prosody event into the pitch buffer.
//
// amplitude: A_event in pitch units (positive = excursion upward from baseline)
// duration:  total event duration in frames
// time:      frame offset relative to current phoneme start (may be negative for early placement)
// flags:     kPitchRiseFall_Flg, kPitchStress_Flg, kPitchBoundry_Flg, kPhraseReset, etc.
static void AudioProcessor_StorePitchEvent(AudioProcessorState* s, int16_t amplitude, int32_t duration, int16_t time, int16_t flags) {
    int32_t absTime = s->_pitchTimeOffset + time;
    int32_t relTime = absTime - s->_lastEventTime;
    // Clamp early events without rewinding the clock, so later events keep their timing.
    if(relTime < 0) relTime = 0;
    s->_pitchBufTime[s->_pitchBufInIndex] = (int16_t)relTime;
    s->_lastEventTime += relTime;
    s->_pitchBufFreq[s->_pitchBufInIndex]	    = amplitude;
    s->_pitchBufDuration[s->_pitchBufInIndex] = (int16_t)AudioProcessor_MinI32(duration, (int32_t)INT16_MAX);
    s->_pitchBufFlags[s->_pitchBufInIndex]    = flags;
    if(s->_pitchBufInIndex < s->_pitchBufLimit) {
        s->_pitchBufInIndex++;
    }
}

// StartNew_PitchClause

static void AudioProcessor_StartNewPitchClause(AudioProcessorState* s) {
    s->_baselineStartOffset = s->_baselineFallStart;
    s->_baselineEndOffset   = s->_baselineFallEnd;
}

static void AudioProcessor_StretchLastWordForTilde(AudioProcessorState* s) {
    int32_t pct = s->_endPunctuation == _Tilde_      ? 110
              : s->_endPunctuation == _Ellipsis_ ? 125
                              : 0;
    if(pct == 0) {
        return;
    }

    int32_t end = s->_phonBuf2InIndex - 1;
    while(end > 0 && s->_phonBuf2[end] == _SIL_) {
        end--;
    }

    int32_t start = 0;
    for(int32_t i = end; i >= 0; i--) {
        if((s->_phonCtrlBuf2[i] & kBoundryTypeField) == kWord_Start) {
            start = i;
            break;
        }
    }

    for(int32_t i = start; i <= end; i++) {
        s->_durBuf[i] = AudioProcessor_MaxI32((int32_t)1, (s->_durBuf[i] * pct + 50) / 100);
    }
}

// Opens slot at in every per-phoneme buffer by shifting the rest one place right
static void AudioProcessor_InsertSlot(AudioProcessorState* s, int32_t at) {
    for(int32_t k = s->_phonBuf2InIndex; k > at; k--) {
        s->_phonBuf2[k]	      = s->_phonBuf2[k - 1];
        s->_phonCtrlBuf2[k]   = s->_phonCtrlBuf2[k - 1];
        s->_durBuf[k]	      = s->_durBuf[k - 1];
        s->_userPitchBuf2[k]  = s->_userPitchBuf2[k - 1];
        s->_userDurBuf2[k]    = s->_userDurBuf2[k - 1];
        s->_userNoteBuf2[k]   = s->_userNoteBuf2[k - 1];
        s->_userRateBuf2[k]   = s->_userRateBuf2[k - 1];
        s->_aspirationBuf2[k] = s->_aspirationBuf2[k - 1];
        s->_tiltBuf2[k]	      = s->_tiltBuf2[k - 1];
        s->_effortBuf2[k]     = s->_effortBuf2[k - 1];
        s->_vibDepthBuf2[k]   = s->_vibDepthBuf2[k - 1];
        s->_vibRateBuf2[k]    = s->_vibRateBuf2[k - 1];
        s->_tremDepthBuf2[k]  = s->_tremDepthBuf2[k - 1];
        s->_tremRateBuf2[k]   = s->_tremRateBuf2[k - 1];
    }
    s->_phonBuf2InIndex++;
}

static void AudioProcessor_CopyKlattsch(AudioProcessorState* s, int32_t dst, int32_t src) {
    s->_aspirationBuf2[dst] = s->_aspirationBuf2[src];
    s->_tiltBuf2[dst]	    = s->_tiltBuf2[src];
    s->_effortBuf2[dst]	    = s->_effortBuf2[src];
    s->_vibDepthBuf2[dst]   = s->_vibDepthBuf2[src];
    s->_vibRateBuf2[dst]    = s->_vibRateBuf2[src];
    s->_tremDepthBuf2[dst]  = s->_tremDepthBuf2[src];
    s->_tremRateBuf2[dst]   = s->_tremRateBuf2[src];
}

static void AudioProcessor_InsertPlosiveRelease(AudioProcessorState* s) {
    if(s->_singing) {
        return;
    }
    for(int32_t i = 0; i < s->_phonBuf2InIndex; i++) {
        int16_t cur  = s->_phonBuf2[i];
        int16_t next = i + 1 < s->_phonBuf2InIndex ? s->_phonBuf2[i + 1] : (int16_t)(_SIL_);
        if(next != _SIL_) {
            continue;
        }

        uint32_t curFlags = Tables_GetFeatureFlags(cur);
        if((curFlags & kHasReleaseF) == 0 || (curFlags & kNasalF) != 0) {
            continue;
        }
        if(s->_phonBuf2InIndex >= s->_phonBuf2Limit) {
            break;
        }

        AudioProcessor_InsertSlot(s, i + 1);

        int16_t	 prevPhon     = i > 0 ? s->_phonBuf2[i - 1] : (int16_t)(_SIL_);
        uint32_t prevFlags    = Tables_GetFeatureFlags(prevPhon);
        bool	 useIX	      = (cur == _T_ || cur == _D_) || ((prevFlags & kFrontF) != 0);
        s->_phonBuf2[i + 1]      = useIX ? _IX_ : _AX_;
        s->_phonCtrlBuf2[i + 1]  = s->_phonCtrlBuf2[i] | kPlosive_Release;
        s->_durBuf[i + 1]	      = 10 / AudioProcessor_kFrameTime;
        s->_userPitchBuf2[i + 1] = s->_userPitchBuf2[i];
        s->_userDurBuf2[i + 1]   = AudioProcessor_kDur_One;
        s->_userNoteBuf2[i + 1]  = 0;
        s->_userRateBuf2[i + 1]  = 0;
        AudioProcessor_CopyKlattsch(s, i + 1, i);

        i++;
    }
}

// Portuguese obstruent + tap clusters get brief vowel before tap with quality of vowel after it.
// Without it tap falls inside release and is not heard.
static void AudioProcessor_InsertClusterVowel(AudioProcessorState* s) {
    if(s->_singing) {
        return;
    }
    for(int32_t i = 0; i + 2 < s->_phonBuf2InIndex; i++) {
        int16_t cur = s->_phonBuf2[i];
        if(s->_phonBuf2[i + 1] != _PT_DX_ || (s->_phonCtrlBuf2[i + 1] & kPortugueseWord) == 0) {
            continue;
        }
        if(cur != _P_ && cur != _B_ && cur != _T_ && cur != _D_ && cur != _K_ && cur != _G_ && cur != _F_ && cur != _V_) {
            continue;
        }
        int16_t vow = s->_phonBuf2[i + 2];
        if((Tables_GetFeatureFlags(vow) & kVowelF) == 0 || s->_phonBuf2InIndex >= s->_phonBuf2Limit) {
            continue;
        }
        AudioProcessor_InsertSlot(s, i + 1);
        s->_phonBuf2[i + 1]      = vow;
        s->_phonCtrlBuf2[i + 1]  = s->_phonCtrlBuf2[i + 2];
        s->_durBuf[i + 1]	      = AudioProcessor_kClusterVowelMs / AudioProcessor_kFrameTime;
        s->_userPitchBuf2[i + 1] = s->_userPitchBuf2[i + 2];
        s->_userDurBuf2[i + 1]   = AudioProcessor_kDur_One;
        s->_userNoteBuf2[i + 1]  = 0;
        s->_userRateBuf2[i + 1]  = 0;
        AudioProcessor_CopyKlattsch(s, i + 1, i + 2);
        i += 2;
    }
    // coda tap is released into short schwa before next consonant or pause (carta, falar)
    for(int32_t i = 1; i < s->_phonBuf2InIndex; i++) {
        if(s->_phonBuf2[i] != _PT_DX_ || (s->_phonCtrlBuf2[i] & kPortugueseWord) == 0) {
            continue;
        }
        if((Tables_GetFeatureFlags(s->_phonBuf2[i - 1]) & kVowelF) == 0) {
            continue;
        }
        int16_t next = i + 1 < s->_phonBuf2InIndex ? s->_phonBuf2[i + 1] : (int16_t)(_SIL_);
        if(next != _SIL_ && (Tables_GetFeatureFlags(next) & kVowelF) != 0) {
            continue;
        }
        if(s->_phonBuf2InIndex >= s->_phonBuf2Limit) {
            break;
        }
        AudioProcessor_InsertSlot(s, i + 1);
        s->_phonBuf2[i + 1]      = _PT_AX_;
        s->_phonCtrlBuf2[i + 1]  = s->_phonCtrlBuf2[i] & ~(int64_t)(kWord_Start | kSyllable_Start);
        s->_durBuf[i + 1]	      = AudioProcessor_kCodaVowelMs / AudioProcessor_kFrameTime;
        s->_userPitchBuf2[i + 1] = s->_userPitchBuf2[i];
        s->_userDurBuf2[i + 1]   = AudioProcessor_kDur_One;
        s->_userNoteBuf2[i + 1]  = 0;
        s->_userRateBuf2[i + 1]  = 0;
        AudioProcessor_CopyKlattsch(s, i + 1, i);
        i++;
    }
}
