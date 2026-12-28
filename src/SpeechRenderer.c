#include "../include/SpeechRenderer.h"
#include "../include/IdentityProfiles.h"
#include "../include/stb_ds.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define SpeechRenderer_kAspIdx ((int32_t)0)
#define SpeechRenderer_kTiltIdx ((int32_t)1)
#define SpeechRenderer_kEffIdx ((int32_t)2)
#define SpeechRenderer_kVibDIdx ((int32_t)3)
#define SpeechRenderer_kVibRIdx ((int32_t)4)
#define SpeechRenderer_kTremDIdx ((int32_t)5)
#define SpeechRenderer_kTremRIdx ((int32_t)6)

#define SpeechRenderer_kNumOfBlocks ((int32_t)15)

#define SpeechRenderer_kNoValue ((int32_t)-1)
#define SpeechRenderer_kMaxBandWidth ((int32_t)1000)
#define SpeechRenderer_C_V_type ((int32_t)0)
#define SpeechRenderer_V_C_type ((int32_t)1)
#define SpeechRenderer_kFrontR ((int32_t)0)
#define SpeechRenderer_kMiddleR ((int32_t)1)
#define SpeechRenderer_kBackR ((int32_t)2)
#define SpeechRenderer_kRoundR ((int32_t)3)
#define SpeechRenderer_kConsonantR ((int32_t)4)
#define SpeechRenderer_kStepSizeRes ((int32_t)3)
#define SpeechRenderer_k1pct ((int32_t)655)
#define SpeechRenderer_kFrameTime ((int32_t)5)
// sung pressure at 3 Pth, middle of the 2-4 Pth range (Titze and Sundberg 1992), muscles fast enough for
// full swings at six notes a second, lung sag at a third of the speech rate
#define SpeechRenderer_kSingPthMultiple 3.0f
#define SpeechRenderer_kSingPsHz	10.0f
#define SpeechRenderer_kSingPsDamp	0.6f
#define SpeechRenderer_kSingSag		0.99997f
#define SpeechRenderer_kSingPrepMs	100
#define SpeechRenderer_kFormantHeadMs ((int32_t)30) // vowel formant transition length
#define SpeechRenderer_kVowelDriftPct ((int32_t)30) // vowel drift toward the next segment
#define SpeechRenderer_kBreathLevel ((int16_t)36) // HH noise, well under the vowel or it hisses
#define SpeechRenderer_kPullMs (20.0f) // fade of a neighbour's pull across a glide or liquid join
#define SpeechRenderer_kGlideReachMs (80.0f) // AY covers 63% of its movement in this time
#define SpeechRenderer_kVCLocusPct ((int32_t)85) // share of the V-C locus excursion reached at closure
#define SpeechRenderer_kVCTransMs ((int32_t)50) // minimum V-C transition length
#define SpeechRenderer_kVCLabialPct ((int32_t)60) // share of the way to a labial target reached at closure
#define SpeechRenderer_kMinVowelCoreFrames ((int32_t)2)
// Overridable via -D at build time; defaults are the shipped values.
#ifndef SVX_MIN_TRANS_FRAMES
#define SVX_MIN_TRANS_FRAMES 2
#endif
#ifndef SVX_MAX_TRANS_PCT
#define SVX_MAX_TRANS_PCT 40
#endif
#define SpeechRenderer_kMinTransFrames ((int32_t)SVX_MIN_TRANS_FRAMES) // ramp floor: >=N frames so the delta is not stepped in one frame (click)
#define SpeechRenderer_kBreathPauseMs ((int32_t)250) // shortest pause a speaker inhales in
#define SpeechRenderer_kMaxTransPct ((int32_t)SVX_MAX_TRANS_PCT) // each high-rate ramp <= this pct of the phoneme so a steady core survives
#define SpeechRenderer_ReciprocalTableSize ((int32_t)100)
#define SpeechRenderer_kOneHalf ((int32_t)0x8000)

static inline bool SpeechRenderer_IsGlide(int16_t ph) {
    return ph == _Y_ || ph == _W_ || ph == _PT_YN_ || ph == _PT_WN_ || ph == _ES_YOD_ || ph == _ES_W_;
}

static void SpeechRenderer_SetKStep(SpeechRendererState* s, int32_t dur, int32_t idx, uint8_t targetVal) {
    int32_t target	  = targetVal << 16;
    s->_klattschStep[idx] = (target - s->_curKlattsch[idx]) / dur;
}

static void SpeechRenderer_SetPhonContext(SpeechRendererState* s, int32_t index);
static bool SpeechRenderer_IsBreathPause(int32_t pauseFrames);
static int32_t SpeechRenderer_GP(const SpeechRendererState* s, int32_t i);
static uint32_t SpeechRenderer_PF(int32_t p);
static int64_t SpeechRenderer_PC(const SpeechRendererState* s, int32_t i);
static int32_t SpeechRenderer_OvX(int32_t x);
static void SpeechRenderer_InsertBurst(SpeechRendererState* s);
static void SpeechRenderer_InterpolateControls(SpeechRendererState* s);
static Frame SpeechRenderer_SaveFrame(SpeechRendererState* s, int16_t f0);
static void SpeechRenderer_GetLocus(SpeechRendererState* s, int32_t iCons, int32_t iVowel, int32_t bType);
static void SpeechRenderer_FillPhonTargets(SpeechRendererState* s);
static int16_t SpeechRenderer_GetTargetRaw(SpeechRendererState* s, int32_t index);
static int32_t SpeechRenderer_GetFirstTarget(SpeechRendererState* s, int32_t index);
static int32_t SpeechRenderer_GetLastTarget(SpeechRendererState* s, int32_t index);
static int16_t SpeechRenderer_GetVoiceFormantValue(const SpeechRendererState* s, int32_t bi, int32_t phonemeId);
static bool SpeechRenderer_IsLiquidOrGlide(int32_t p) {
    return p == _R_ || p == _RX_ || p == _L_ || p == _LX_ || p == _EL_ || p == _W_ || p == _Y_ || p == _ER_;
}

// English oral sonorants meeting with a liquid or glide on either side
static bool SpeechRenderer_IsGlideJoin(int32_t a, int32_t b) {
    if(a < 0 || b < 0 || a >= _AYX_ || b >= _AYX_ || a == _HH_ || b == _HH_ || a == _SIL_ || b == _SIL_) return false;
    const uint32_t fa = SpeechRenderer_PF(a), fb = SpeechRenderer_PF(b);
    return (fa & fb & kSonorant1F) != 0 && ((fa | fb) & kNasalF) == 0 && (SpeechRenderer_IsLiquidOrGlide(a) || SpeechRenderer_IsLiquidOrGlide(b));
}

static void SpeechRenderer_GetDiphthongs(SpeechRendererState* s, int32_t index);
static int32_t SpeechRenderer_ScalePrcnt(SpeechRendererState* s, int32_t pct);
static int32_t SpeechRenderer_LinearizeTransTime(SpeechRendererState* s, int32_t t);
static int32_t SpeechRenderer_AdjustColored(SpeechRendererState* s, int32_t index, int32_t entry);
static void SpeechRenderer_InitCtrlsForNewPhon(SpeechRendererState* s);
static void SpeechRenderer_HeadRules(SpeechRendererState* s, SpeechRenderer_ControlBlock* cb, int32_t bt);
static void SpeechRenderer_TailRules(SpeechRendererState* s, SpeechRenderer_ControlBlock* cb, int32_t bt);

// Core: Init, RenderStreaming, SetPhonContext, GP, PF, PC, OvX, LogToLin

void SpeechRenderer_Init(SpeechRendererState* s, const VoiceData* voice) {
    memset(s, 0, sizeof(*s));
    s->_voice		   = *voice;
    s->_plan		   = NULL;
    s->_breath		   = 1.0f;
    s->_pulse		   = 0.0f;
    s->_singCmd = s->_singPs = s->_singVel = 0.0f;
    s->_singRef = 1.0f;
    s->_singStarted = false;
    s->_transRateScaleQ16 = 65536;
    s->_pullFade	  = expf(-SpeechRenderer_kFrameTime / SpeechRenderer_kPullMs);
    s->_startingNewPhon   = true;
    s->_bigBang	   = true;
    s->_tractScale	   = 1.0f;
    for(int32_t i = 0; i < SpeechRenderer_kNumOfBlocks; i++) {
        s->_cb[i].ptrToTargetList = -1;
    }

    s->_male			    = (voice->VoiceType == 0);
    s->_envelopeListTable	    = s->_male ? Tables_MaleEnvelopeTable : Tables_FemaleEnvelopeTable;
    s->_locusTable		    = s->_male ? Tables_MaleLocusTable : Tables_FemaleLocusTable;
    s->_voiceAmplitudeVoicingTable = s->_male ? Tables_MaleAmplitudeVoicingVolumeTable
                        : Tables_FemaleAmplitudeVoicingVolumeTable;
    s->_voiceNoiseAmplitudeTable   = s->_male ? Tables_MaleNoiseAmplitudeTable : Tables_FemaleNoiseAmplitudeTable;
    s->_locusOffset		    = voice->Locus;
    s->_voiceBWgain1		    = (voice->BwGain1 << 16) / 100;
    s->_voiceBWgain2		    = (voice->BwGain2 << 16) / 100;
    s->_voiceBWgain3		    = (voice->BwGain3 << 16) / 100;
    s->_tractScale		    = voice->TractScale > 0 ? voice->TractScale : 1.0f;
    s->_voiceTremDepth		    = (uint8_t)ClampI(voice->TremoloDepth, 0, 100);
    s->_voiceTremRate		    = (uint8_t)ClampI(voice->TremoloRate, 0, 200);
    // Seed tremolo state so it is active from the very first frame
    s->_curKlattsch[SpeechRenderer_kTremDIdx] = s->_voiceTremDepth << 16;
    s->_curKlattsch[SpeechRenderer_kTremRIdx] = s->_voiceTremRate << 16;
}

void SpeechRenderer_RenderStreaming(SpeechRendererState* s, const ClausePlan* plan, bool (*onFrame)(const Frame* frame, void* user), void* user) {
    s->_plan		   = plan;
    s->_transRateScaleQ16 = RateLin_EventScaleQ16(s->_plan->Pitch.SpeechRate);
    // only above the normal rate  so slower speech renders without compensation
    s->_vowCoreFrames	 = (s->_plan->Pitch.SpeechRate > RateLin_kNormalRate) ? SpeechRenderer_kMinVowelCoreFrames : 0;
    s->_curPhonBufIndex = 0;
    s->_durDoneInPhon	 = 0;
    s->_startingNewPhon = true;

    // Seed curP_END_Targ from the first phoneme so envelope ramps have a prior target
    if(s->_bigBang) {
        s->_bigBang = false;
        SpeechRenderer_SetPhonContext(s, 0);
        for(s->_curBlockIndex = 0; s->_curBlockIndex < SpeechRenderer_kNumOfBlocks; s->_curBlockIndex++) {
            s->_cb[s->_curBlockIndex].curP_END_Targ = (int16_t)SpeechRenderer_GetFirstTarget(s, 0);
        }
    }

    PitchInterpolatorState pitchInterp;
    PitchInterpolator_Init(&pitchInterp, plan);
    int32_t		  totalFrames = 0;
    for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
        totalFrames += plan->DurBuf[i];
    }

    for(int32_t i = 0; i < totalFrames; i++) {
        if(s->_durDoneInPhon >= s->_plan->DurBuf[s->_curPhonBufIndex]) {
            s->_curPhonBufIndex++;
            s->_durDoneInPhon	 = 0;
            s->_startingNewPhon = true;
        }
        if(s->_startingNewPhon) {
            // voicing and F1 of the preceding sound, used by tap and trill
            s->_tapOpenAv = s->_controlData[SpeechRenderer_kAV];
            s->_tapOpenF1 = s->_controlData[SpeechRenderer_kF1];
            SpeechRenderer_InitCtrlsForNewPhon(s);
            PitchInterpolator_DoNote(&pitchInterp, s->_curPhonBufIndex);
            s->_startingNewPhon = false;
        }

        int16_t f0 = PitchInterpolator_Step(&pitchInterp);
        SpeechRenderer_InterpolateControls(s);
        if(s->_curPhon == _ES_R_ && s->_tapOpenAv - 10 > s->_controlData[SpeechRenderer_kAV]) {
            // tap is a partial contact, voicing dips about 10 dB but never stops
            s->_controlData[SpeechRenderer_kAV] = s->_tapOpenAv - 10;
        }
        if(s->_curPhon == _ES_R_ && (s->_nextPhonFlags & kVowelF) == 0) {
            // tap before a consonant is a firm 15 ms contact then a brief voiced release
            if(s->_durDoneInPhon * SpeechRenderer_kFrameTime < 15) {
                s->_controlData[SpeechRenderer_kAV] = s->_tapOpenAv - 18;
            } else {
                s->_controlData[SpeechRenderer_kAV] = s->_tapOpenAv - 6;
                s->_controlData[SpeechRenderer_kF1] = (s->_controlData[SpeechRenderer_kF1] + s->_tapOpenF1) / 2;
            }
        }
        if(s->_curPhon == _ES_RR_ && s->_durDoneInPhon * SpeechRenderer_kFrameTime % 40 >= 20 && s->_tapOpenAv > s->_controlData[SpeechRenderer_kAV]) {
            // trill alternates 20 ms contacts with 20 ms voiced openings
            s->_controlData[SpeechRenderer_kAV] = s->_tapOpenAv - 2;
            s->_controlData[SpeechRenderer_kF1] = s->_tapOpenF1;
        }
        Frame frame = SpeechRenderer_SaveFrame(s, f0);
        if(!onFrame(&frame, user)) {
            break;
        }

        s->_durDoneInPhon++;
    }
    PitchInterpolator_Free(&pitchInterp);
}

static void SpeechRenderer_SetPhonContext(SpeechRendererState* s, int32_t index) {
    s->_curPhon	= SpeechRenderer_GP(s, index);
    s->_curPhonFlags	= SpeechRenderer_PF(s->_curPhon);
    s->_curPhonCtrl	= SpeechRenderer_PC(s, index);
    s->_nextPhon	= SpeechRenderer_GP(s, index + 1);
    s->_nextPhonFlags	= SpeechRenderer_PF(s->_nextPhon);
    s->_nextPhonCtrl	= SpeechRenderer_PC(s, index + 1);
    s->_prevPhon	= SpeechRenderer_GP(s, index - 1);
    s->_prevPhonFlags	= SpeechRenderer_PF(s->_prevPhon);
    s->_prevPhonCtrl	= SpeechRenderer_PC(s, index - 1);
    s->_prev2Phon	= SpeechRenderer_GP(s, index - 2);
    s->_prev2PhonFlags = SpeechRenderer_PF(s->_prev2Phon);
    s->_prev2PhonCtrl	= SpeechRenderer_PC(s, index - 2);
    s->_curPhonDur	= (index >= 0 && index < (int32_t)arrlenu(s->_plan->DurBuf)) ? s->_plan->DurBuf[index] : 0;
    s->_nextPhonDur	= (index + 1 < (int32_t)arrlenu(s->_plan->DurBuf)) ? s->_plan->DurBuf[index + 1] : 0;
}

// Pause long enough to inhale, a missing pause (end of input) counts as one
static bool SpeechRenderer_IsBreathPause(int32_t pauseFrames) {
    return pauseFrames <= 0 || pauseFrames * SpeechRenderer_kFrameTime >= SpeechRenderer_kBreathPauseMs;
}

// Safe phoneme buffer access; returns SIL for out-of-range indices
static int32_t SpeechRenderer_GP(const SpeechRendererState* s, int32_t i) {
    if(i >= 0 && i < (int32_t)arrlenu(s->_plan->PhonBuf)) {
        return s->_plan->PhonBuf[i];
    }
    return _SIL_;
}

// Phoneme feature flags; returns 0 for out-of-range phoneme indices
static uint32_t SpeechRenderer_PF(int32_t p) {
    return p >= 0 ? Tables_GetFeatureFlags(p) : 0u;
}

// Phoneme control field; returns 0 for out-of-range indices
static int64_t SpeechRenderer_PC(const SpeechRendererState* s, int32_t i) {
    if(i >= 0 && i < (int32_t)arrlenu(s->_plan->PhonCtrlBuf)) {
        return s->_plan->PhonCtrlBuf[i];
    }
    return 0;
}

// One-over-x from reciprocal table for small x, or computed directly for large x
static int32_t SpeechRenderer_OvX(int32_t x) {
    if(x <= 0) {
        return 0;
    }
    if(x < SpeechRenderer_ReciprocalTableSize) {
        return (int32_t)Tables_ReciprocalTable[x];
    }
    return (int32_t)(65536L / x);
}

// Converts 6-bit log-domain amplitude (Klatt 1980) to a linear multiplier via lookup.
int16_t SpeechRenderer_LogToLin(int16_t v) {
    if(v > 63) {
        v = 63;
    }
    if(v < 0) {
        return 0;
    }
    return Tables_LogarithmicToLinearTable[v >> 1];
}

// Frame assembly: InsertBurst, InterpolateControls, SaveFrame

// Inserts burst and aspiration events at plosive boundaries.
//
// During a plosive closure, amplitude control blocks (Ap2 through AB) are held at
// zero until the burst onset, modeling the silent closure interval visible in
// spectrograms of stop consonants. Liberman, Delattre, Cooper & Gerstman (1954)
// showed that the burst of noise following the closure interval is an acoustic cue
// for stop place (its frequency position separating bilabial, alveolar, and velar
// stops), and that the silent interval before the vowel onset is essential to the
// stop percept.
//
// After a voiceless stop release into a sonorant, aspiration noise (AF) and an AV
// delay model the aspirated release. Lisker & Abramson (1964) established voice-
// onset time (VOT) as the interval between stop release and the onset of periodic
// voicing; this is the primary acoustic dimension separating voiced from voiceless
// stops in English and cross-linguistically. English prevocalic voiceless stops
// have VOT values of approximately 40-80 ms, with the exact value depending on
// place of articulation and the following vowel. Klatt (1975) measured VOT in
// word-initial consonant clusters and found that:
//   (1) VOT is longer before sonorant consonants and high vowels than before mid
//       and low vowels.
//   (2) Aspiration is strongly reduced in /s/-stop clusters: the VOT for /sp-/,
//       /st-/, and /sk-/ is near zero because the /s/ provides the frication burst
//       and the stop is released into the sonorant without a separate aspiration
//       interval.
//   (3) The remaining aspiration duration after the frication burst is
//       approximately constant across place for comparable environments.
// These findings motivate the cluster-context check (_prev2Phon == _S_) that
// sharply reduces VOT when a voiceless stop follows /s/, and the front-vowel
// AF amplitude difference (front vowels receive a 6 dB lower aspirate level
// because the high F2 requires less noise excitation to be perceptually salient).
//
// Bandwidth widening of BW1 and BW2 during the aspirated interval reflects the
// spread-glottis configuration: with the arytenoids abducted, glottal damping
// increases and formant bandwidths rise. Klatt & Klatt (1990) describe aspiration
// noise as generated at the glottis and replacing higher harmonic energy; wider
// bandwidths are the passive correlate of this source change.
static void SpeechRenderer_InsertBurst(SpeechRendererState* s) {
    if((s->_curPhonFlags & kPlosiveF) != 0) {
        // T or D before a word in T lets go in a breath, else the tongue never seems to move between them
        const bool rejoin   = (s->_curPhon == _T_ || s->_curPhon == _D_) && s->_nextPhon == _T_ && (s->_nextPhonCtrl & kWord_Start) != 0;
        int32_t	   burstDur = (rejoin ? SpeechRenderer_kRejoinReleaseMs : Tables_BurstDurationTable[Tables_Analog(s->_curPhon)]) / SpeechRenderer_kFrameTime;
        if(s->_curPhon == _G_) {
            // a weak burst loses the place cue, G reads as B or D
            for(int32_t i = SpeechRenderer_kAp2; i <= SpeechRenderer_kAB; i++) {
                if(s->_cb[i].curP_START_Targ > 0) {
                    s->_cb[i].curP_START_Targ += SpeechRenderer_kBurstBoost;
                    s->_cb[i].curP_END_Targ += SpeechRenderer_kBurstBoost;
                }
            }
        }
        // Shrink the fixed burst toward the linear tempo at high rates.
        if(s->_transRateScaleQ16 != 65536) {
            burstDur = (int32_t)(((int64_t)burstDur * s->_transRateScaleQ16) >> 16);
            if(burstDur < 1) burstDur = 1;
        }
        if(rejoin) {
            burstDur = MinI(burstDur, s->_curPhonDur * 2 / 3);
        } else if((s->_curPhonFlags & kStopF) != 0 && (s->_curPhonFlags & kVoicedF) == 0) {
            if((s->_nextPhonFlags & kNasalF) != 0) {
                burstDur = (s->_nextPhonCtrl & kPrimOrEmphStress) != 0 ? 0 : burstDur >> 1;
            } else if((s->_nextPhonFlags & kStopF) != 0 && (s->_nextPhonCtrl & kPrimOrEmphStress) != 0) {
                // half burst before a stressed stop, full burst otherwise
                burstDur >>= 1;
            }
        } else if((s->_curPhonFlags & kStopF) != 0 && (s->_nextPhonFlags & kStopF) != 0) {
            // voiced stop before a stop is unreleased, its burst would mask the next release
            burstDur = 0;
        }
        int32_t closureDur = s->_curPhonDur - burstDur;
        if((s->_curPhonFlags & kAffricateF) != 0) {
            if(closureDur > 60 / SpeechRenderer_kFrameTime) {
                closureDur = 60 / SpeechRenderer_kFrameTime;
            }
        }
        for(int32_t i = SpeechRenderer_kAp2; i <= SpeechRenderer_kAB; i++) {
            s->_cb[i].onset_END_TIME = closureDur;
            s->_cb[i].onset_VAL      = 0;
            s->_cb[i].TAIL_START_time = s->_curPhonDur;
            s->_cb[i].TAIL_offs       = 0;
            s->_cb[i].TAIL_step       = 0;
        }
        // AF silent through the closure
        s->_cb[SpeechRenderer_kAF].onset_END_TIME = closureDur;
        s->_cb[SpeechRenderer_kAF].onset_VAL      = 0;
        s->_cb[SpeechRenderer_kAF].curP_START_Targ = (int16_t)SpeechRenderer_kReleaseFrication;
        s->_cb[SpeechRenderer_kAF].TAIL_START_time = s->_curPhonDur;
        s->_cb[SpeechRenderer_kAF].TAIL_offs       = 0;
        s->_cb[SpeechRenderer_kAF].TAIL_step       = 0;

        if((s->_curPhonFlags & kAffricateF) != 0 || rejoin) {
            // Abrupt onset, flat to 35% (60% voiced, one frame for a stop), linear decay to zero at the boundary
            // voiced frication runs on into the vowel onset where its voicing takes over
            int32_t fricFrames = s->_curPhonDur - closureDur;
            int32_t holdFrames = rejoin ? 1 : (fricFrames * ((s->_curPhonFlags & kVoicedF) != 0 ? 60 : 35)) / 100;
            int32_t tailFrames = fricFrames - holdFrames;
            if(tailFrames < 1) {
                tailFrames = 1;
            }
            // ending on 0 also stops the next phonemes head ramp re-igniting it
            for(int32_t i = SpeechRenderer_kAp2; i <= SpeechRenderer_kAB; i++) {
                SpeechRenderer_ControlBlock* cb   = &s->_cb[i];
                int32_t	      lvl  = cb->curP_START_Targ;
                cb->TAIL_START_time = closureDur + holdFrames;
                cb->TAIL_offs	   = 0;
                cb->TAIL_step	   = -(((lvl << SpeechRenderer_kStepSizeRes) + tailFrames - 1) / tailFrames);
                cb->curP_END_Targ   = 0;
            }
            s->_cb[SpeechRenderer_kAF].TAIL_START_time = closureDur + holdFrames;
            s->_cb[SpeechRenderer_kAF].TAIL_offs	 = 0;
            s->_cb[SpeechRenderer_kAF].TAIL_step	 = -(((SpeechRenderer_kReleaseFrication << SpeechRenderer_kStepSizeRes) + tailFrames - 1) / tailFrames);
            s->_cb[SpeechRenderer_kAF].curP_END_Targ	 = 0;
            if((s->_curPhonFlags & kVoicedF) != 0) {
                // voice bar through the closure, voicing proper resumes with the frication
                s->_cb[SpeechRenderer_kAV].onset_END_TIME = closureDur;
                s->_cb[SpeechRenderer_kAV].onset_VAL	= Tables_GetAmplitudeVoicing(s->_male, _D_);
            }
        }
    }

    if(s->_prevPhon == _G_ && (s->_curPhonFlags & kLiqGlideF) != 0) {
        // voicing lags the G release, without the gap glue reads as blue
        s->_cb[SpeechRenderer_kAV].onset_VAL = 0;
        s->_cb[SpeechRenderer_kAF].onset_VAL = (int16_t)SpeechRenderer_kGReleaseLevel;
        s->_cb[SpeechRenderer_kAV].onset_END_TIME = s->_cb[SpeechRenderer_kAF].onset_END_TIME = MinI(SpeechRenderer_kGReleaseLagMs / SpeechRenderer_kFrameTime, s->_curPhonDur >> 1);
    }

    if((s->_prevPhonFlags & kStopF) != 0 && (s->_prevPhonFlags & kVoicedF) == 0 && (s->_curPhonFlags & kSonorant1F) != 0) {
        // Aspirated release from a preceding voiceless stop into this sonorant.
        // Lisker & Abramson (1964) isolated words give /p/ 58 /t/ 70 /k/ 80 ms. Connected
        // speech runs shorter, so these use ~48 ms instead.
        // Front vowels use a lower AF amplitude because the high-frequency spectral
        // tilt of the front vocal tract already emphasizes the aspiration region.
        int32_t rel;
        if((s->_prevPhonFlags & kLabialF) != 0) {
            rel = 45 / SpeechRenderer_kFrameTime;
        } else if((s->_prevPhonFlags & kVelar) != 0) {
            rel = 52 / SpeechRenderer_kFrameTime;
        } else {
            rel = 48 / SpeechRenderer_kFrameTime;
        }
        s->_cb[SpeechRenderer_kAV].onset_VAL = 0;
        // audible aspiration noise through the VOT window, a near silent gap loses the place cue
        s->_cb[SpeechRenderer_kAF].onset_VAL = (int16_t)SpeechRenderer_kAspirationLevel;
        if((s->_curPhonFlags & kVowelF) == 0) {
            // Non-vowel sonorant context: Lisker & Abramson measured VOT before vowels;
            // Klatt (1975) found longer VOT before sonorant consonants, but the absolute
            // values are not tabulated by place, so the window is reset and extended below.
            rel = 25 / SpeechRenderer_kFrameTime;
            s->_cb[SpeechRenderer_kAF].onset_VAL -= 3;
        }
        if((s->_curPhonFlags & kLiqGlideF) != 0 || s->_curPhon == _ER_) {
            s->_cb[SpeechRenderer_kAF].onset_VAL += 3;
        }
        // /s/-stop cluster: Klatt (1975) Table 1 cluster VOT by stop place of articulation.
        // The /s/ frication serves as the burst, reducing the post-release aspiration window.
        // /sp/ 12ms  /st/ 23ms  /sk/ 30ms
        // Function-word /s/ (syllable type 0) receives the full reduction;
        // content-word /s/ retains some aspiration after the stop.
        if(s->_prev2Phon == _S_) {
            if((s->_prev2PhonCtrl & kSyllableTypeField) == 0) {
                if((s->_prevPhonFlags & kLabialF) != 0) {
                    rel = 12 / SpeechRenderer_kFrameTime;
                } else if((s->_prevPhonFlags & kVelar) != 0) {
                    rel = 30 / SpeechRenderer_kFrameTime;
                } else {
                    rel = 23 / SpeechRenderer_kFrameTime;
                }
            }
        } else if((s->_curPhonFlags & kVowelF) == 0) {
            if((s->_curPhonFlags & kLiqGlideF) != 0 && s->_curPhon < _AYX_ && s->_nextPhon < _AYX_) {
                // most of the aspiration is in the stop, voicing has to start before the vowel or L and R sound whispered
                rel = 20 / SpeechRenderer_kFrameTime;
            } else {
                rel += 60 / SpeechRenderer_kFrameTime;
            }
        }
        if((s->_curPhonCtrl & kBoundryTypeField) != 0) {
            // word-final stop into the next word is unaspirated
            rel = 10 / SpeechRenderer_kFrameTime;
        } else if((s->_curPhonFlags & kVowelF) != 0 && (s->_curPhonCtrl & kPrimOrEmphStress) == 0) {
            // unstressed vowels get half the VOT
            rel >>= 1;
        }
        // Shrink the fixed aspiration/VOT window toward the linear tempo at high
        // rates, unless a full plosive release already forced rel below.
        if(s->_transRateScaleQ16 != 65536 && (s->_curPhonCtrl & kPlosive_Release) == 0) {
            rel = (int32_t)(((int64_t)rel * s->_transRateScaleQ16) >> 16);
            if(rel < 1) rel = 1;
        }
        if(rel >= s->_curPhonDur) {
            rel = s->_curPhonDur - 1;
        }
        if(rel > (s->_curPhonDur >> 1) && (s->_curPhonFlags & kVowelF) != 0) {
            rel = s->_curPhonDur >> 1;
        }
        if(s->_prevPhon >= _ES_AA_) {
            // Spanish voiceless stops are unaspirated, VOT /p/ 4 /t/ 9 /k/ 29 ms [Lisker & Abramson 1964]
            rel = ((s->_prevPhonFlags & kLabialF) != 0 ? 4 : (s->_prevPhonFlags & kVelar) != 0 ? 29 : 9) / SpeechRenderer_kFrameTime;
            if(rel < 1) rel = 1;
        }
        if((s->_curPhonCtrl & kPlosive_Release) != 0) {
            rel		   = s->_curPhonDur;
            s->_cb[SpeechRenderer_kAF].onset_VAL = 0;
        }
        s->_cb[SpeechRenderer_kAV].onset_END_TIME = s->_cb[SpeechRenderer_kAF].onset_END_TIME = s->_cb[SpeechRenderer_kBW1].onset_END_TIME = s->_cb[SpeechRenderer_kBW2].onset_END_TIME = rel;
        // Bandwidth widening during aspiration: spread-glottis coupling raises
        // formant damping (Klatt & Klatt 1990). BW1 receives the larger increase
        // because F1 is most sensitive to subglottal coupling changes.
        s->_cb[SpeechRenderer_kBW1].onset_VAL = (int16_t)(s->_cb[SpeechRenderer_kBW1].curP_START_Targ + 250);
        s->_cb[SpeechRenderer_kBW2].onset_VAL = (int16_t)(s->_cb[SpeechRenderer_kBW2].curP_START_Targ + 70);
    }
}

// Steps the 15 control blocks forward by one frame, applying HEAD and TAIL ramps
// and diphthong trajectory stepping.
//
// Frequency blocks (F1-FNZ) sum the diphthong step, HEAD ramp, and TAIL ramp
// offsets in the accumulator before a single final shift, preserving fixed-point
// accuracy. Amplitude blocks (AV-AB) apply HEAD and TAIL independently, then
// overlay the onset_VAL burst or aspiration window if still active.
static void SpeechRenderer_InterpolateControls(SpeechRendererState* s) {
    // Advance Klattsch parameters by one linear step
    for(int32_t i = 0; i < 7; i++) {
        s->_curKlattsch[i] += s->_klattschStep[i];
    }

    // Frequency and FNZ blocks: combined offset accumulator, shifted at end
    for(int32_t i = SpeechRenderer_kF1; i <= SpeechRenderer_kFNZ; i++) {
        SpeechRenderer_ControlBlock* cb = &s->_cb[i];
        if(cb->ptrToTargetList >= 0 && s->_durDoneInPhon > cb->curTarget_TIME) {
            int32_t p	   = cb->ptrToTargetList;
            cb->curTarget_TIME  = s->_diphEntries[p++];
            cb->curTarget_STEP  = s->_diphEntries[p++];
            cb->ptrToTargetList = p;
            cb->curP_START_Targ += (int16_t)(cb->curTarget_OFFS >> SpeechRenderer_kStepSizeRes);
            cb->curTarget_OFFS = 0;
        }
        cb->curTarget_OFFS += cb->curTarget_STEP;

        int32_t offset = cb->curTarget_OFFS + cb->HEAD_offs;
        if(cb->HEAD_offs != 0) {
            cb->HEAD_offs -= cb->HEAD_step;
        }
        if(s->_durDoneInPhon >= cb->TAIL_START_time) {
            offset += cb->TAIL_offs;
            cb->TAIL_offs += cb->TAIL_step;
        }

        s->_controlData[i] = (int16_t)(cb->curP_START_Targ + (offset >> SpeechRenderer_kStepSizeRes) + cb->pullPrev + cb->pullNext);
        cb->pullPrev *= s->_pullFade;
        cb->pullNext /= s->_pullFade;
    }

    // Amplitude blocks: HEAD and TAIL applied independently
    for(int32_t i = SpeechRenderer_kAV; i <= SpeechRenderer_kAB; i++) {
        SpeechRenderer_ControlBlock* cb  = &s->_cb[i];
        int32_t	      val = cb->curP_START_Targ + (cb->HEAD_offs >> SpeechRenderer_kStepSizeRes);
        if(cb->HEAD_offs != 0) {
            cb->HEAD_offs -= cb->HEAD_step;
        }
        if(s->_durDoneInPhon >= cb->TAIL_START_time) {
            val += cb->TAIL_offs >> SpeechRenderer_kStepSizeRes;
            cb->TAIL_offs += cb->TAIL_step;
        }
        if(i == SpeechRenderer_kAV && val > 0 && (s->_avOffs || s->_avDrop)) {
            val += s->_avOffs - (s->_avDrop * s->_durDoneInPhon) / (s->_curPhonDur > 0 ? s->_curPhonDur : 1);
        }
        s->_controlData[i] = (int16_t)val;

        // Override with burst/aspiration value during the onset window
        if(cb->onset_END_TIME > 0) {
            if(s->_durDoneInPhon < cb->onset_END_TIME) {
                s->_controlData[i] = cb->onset_VAL;
            } else if(i >= SpeechRenderer_kAp2 && s->_durDoneInPhon == cb->onset_END_TIME + 1 && s->_controlData[i] > 10) {
                s->_controlData[i] -= 10;
            }
        }
    }
}

// Octaves to move F1 to F3 of open voiced sounds, none for nasals, stops and fricatives
static void SpeechRenderer_FormantShift(const SpeechRendererState* s, const IdentityProfiles_Predictor* pred, float octaves[3]) {
    enum { kNasal = 0x80, kStop = 0x200, kFricative = 0x400, kVoiced = 0x800 };
    static const float kCentre[3] = {4.32f, 5.9f, 6.64f}, kLow[3] = {-0.85f, -1.1f, -0.7f}, kHigh[3] = {0.6f, 0.5f, 0.25f}; // trained range
    static const float kMaxOctaves = 0.1375f; // 10%, more flattens diphthongs
    octaves[0] = octaves[1] = octaves[2] = 0.0f;
    if(s->_curPhon < 0 || s->_curPhon >= IdentityProfiles_kNumPhonFeatures) return;
    const uint16_t bits = IdentityProfiles_kPhonFeatures[s->_curPhon];
    if((bits & (kNasal | kStop | kFricative | kVoiced)) != kVoiced) return;

    float keys[IdentityProfiles_kNumShapeKeys];
    float* formant = keys + IdentityProfiles_kNumFeatures;
    for(int i = 0; i < IdentityProfiles_kNumFeatures; ++i) keys[i] = (float)((bits >> i) & 1);
    for(int i = 0; i < 3; ++i) formant[i] = fmaxf(kLow[i], fminf(kHigh[i], Frame_HzToPitch(s->_controlData[SpeechRenderer_kF1 + i]) / 256.0f - kCentre[i]));
    formant[3] = formant[0] * formant[0];
    formant[4] = formant[1] * formant[1];
    formant[5] = formant[0] * formant[1];
    formant[6] = 1.0f;
    for(int k = 0; k < IdentityProfiles_kNumShapeKeys; ++k)
        for(int i = 0; i < 3; ++i) octaves[i] += keys[k] * pred->ShiftStep * pred->FormantShift[k][i];
    for(int i = 0; i < 3; ++i) octaves[i] = fmaxf(-kMaxOctaves, fminf(kMaxOctaves, octaves[i]));
}

// Assembles one output Frame from the current control block values and Klattsch state.
//
// Formant frequencies are scaled by TractScale to shift the resonator pattern for
// different vocal tract lengths. Klatt (1980) describes the cascade/parallel
// synthesizer architecture in which formant frequencies are independent control
// parameters; scaling all three formants by a constant factor approximates the
// effect of a shorter or longer vocal tract while preserving inter-formant
// relationships. Minimum inter-formant separations (F2-F1 >= 200 Hz,
// F3-F2 >= 300 Hz) prevent resonator crossing and the spectral artifacts that
// result from pole-zero near-cancellations.
//
// Bandwidths are gain-scaled per voice-> Klatt & Klatt (1990) show that formant
// bandwidths vary with voice type: breathier voices have wider bandwidths due to
// increased subglottal coupling and open-quotient source characteristics.
//
// Amplitude parameters are converted from log to linear scale (LogToLin), matching
// the Klatt (1980) convention where amplitude parameters are specified in a
// compressed decibel-like range and the synthesizer expects linear multipliers.
static Frame SpeechRenderer_SaveFrame(SpeechRendererState* s, int16_t f0) {
    Frame f;
    Frame_Init(&f);
    f.F0 = f0;

    float shift[3] = {1.0f, 1.0f, 1.0f};
    const IdentityProfiles_Predictor* pred = IdentityProfiles_GetPredictor(s->_voice.IdentityProfile);
    if(pred) {
        float octaves[3];
        SpeechRenderer_FormantShift(s, pred, octaves);
        for(int i = 0; i < 3; ++i) {
            // eases over about 15 ms
            s->_formantShift[i] += 0.28f * (octaves[i] - s->_formantShift[i]);
            shift[i] = exp2f(s->_formantShift[i]);
        }
    }
    int16_t curF1 = (int16_t)(s->_controlData[SpeechRenderer_kF1] * shift[0] * s->_tractScale);
    int16_t curF2 = (int16_t)(s->_controlData[SpeechRenderer_kF2] * shift[1] * s->_tractScale);
    int16_t curF3 = (int16_t)(s->_controlData[SpeechRenderer_kF3] * shift[2] * s->_tractScale);
    bool    singing = s->_plan && s->_plan->Pitch.Singing != 0;

    if(s->_curPhon == _NG_ && (s->_curPhonCtrl & kJapaneseMora) == 0) {
        // tongue seals high, then mouth resonances sink into the hum until just before release
        float in  = s->_durDoneInPhon * (float)SpeechRenderer_kFrameTime / 45.0f;
        float out = (s->_curPhonDur - s->_durDoneInPhon - 1) * (float)SpeechRenderer_kFrameTime / 20.0f;
        float w	  = fmaxf(0.0f, fminf(1.0f, fminf(in, out)));
        w *= w * (3.0f - 2.0f * w);
        curF2 += (int16_t)((1250.0f * s->_tractScale - curF2) * w);
        curF3 += (int16_t)((2380.0f * s->_tractScale - curF3) * w);
    }

    // Singers raise F1 with the note once pitch passes it (Joliveau et al. 2004), just below keeps loudness even
    if(singing && f0 > 0) {
        curF1 = (int16_t)MaxI(curF1, (int32_t)(0.9f * Frame_PitchToHz(f0)));
    }

    while(curF2 - curF1 < 200) {
        curF1 -= 10;
    }
    // rhotics bring F3 to within ~300 Hz of F2
    while(curF3 - curF2 < SpeechRenderer_kMinF3F2Separation) {
        curF3 += 10;
    }

    f.F1	   = Frame_HzToPitch(curF1);
    f.F2	   = Frame_HzToPitch(curF2);
    f.F3	   = Frame_HzToPitch(curF3);
    f.Bw1	   = (int16_t)((s->_controlData[SpeechRenderer_kBW1] * s->_voiceBWgain1) >> 16);
    f.Bw2	   = (int16_t)((s->_controlData[SpeechRenderer_kBW2] * s->_voiceBWgain2) >> 16);
    f.Bw3	   = (int16_t)((s->_controlData[SpeechRenderer_kBW3] * s->_voiceBWgain3) >> 16);
    f.FNZ	   = Frame_HzToPitch((int16_t)(s->_controlData[SpeechRenderer_kFNZ] * s->_tractScale));
    f.Av	   = (int16_t)(SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAV]) * s->_tractScale);
    f.Af	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAF]);
    f.A2	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAp2]);
    f.A3	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAp3]);
    f.A4	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAp4]);
    f.A5	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAp5]);
    f.A6	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAp6]);
    f.AB	   = SpeechRenderer_LogToLin(s->_controlData[SpeechRenderer_kAB]);
    f.PhonEdge = (int16_t)(s->_durDoneInPhon == 0 ? 1 : 0);
    f.Phon	   = s->_curPhon;
    f.PrevPhon   = s->_prevPhon;
    f.NextPhon   = s->_nextPhon;
    f.FramesDone = (int16_t)s->_durDoneInPhon;
    f.FramesLeft = (int16_t)MaxI(0, s->_curPhonDur - s->_durDoneInPhon - 1);
    f.StressBits = (uint8_t)(((s->_curPhonCtrl & kPrimOrEmphStress) != 0) | ((s->_prevPhonCtrl & kPrimOrEmphStress) != 0) << 1 | ((s->_nextPhonCtrl & kPrimOrEmphStress) != 0) << 2);

    f.Aspiration = (uint8_t)(s->_curKlattsch[SpeechRenderer_kAspIdx] >> 16);
    f.Tilt	     = (uint8_t)(s->_curKlattsch[SpeechRenderer_kTiltIdx] >> 16);
    f.Effort     = (uint8_t)(s->_curKlattsch[SpeechRenderer_kEffIdx] >> 16);
    f.VibDepth   = (uint8_t)(s->_curKlattsch[SpeechRenderer_kVibDIdx] >> 16);
    f.VibRate    = (uint8_t)(s->_curKlattsch[SpeechRenderer_kVibRIdx] >> 16);
    f.TremDepth  = (uint8_t)(s->_curKlattsch[SpeechRenderer_kTremDIdx] >> 16);
    f.TremRate   = (uint8_t)(s->_curKlattsch[SpeechRenderer_kTremRIdx] >> 16);
    f.Singing    = singing ? 1 : 0;
    f.TimeScale  = 4096;
    if(!singing && s->_plan->RateScaleBuf && s->_curPhonBufIndex < (int32_t)arrlenu(s->_plan->RateScaleBuf)) {
        f.TimeScale = s->_plan->RateScaleBuf[s->_curPhonBufIndex];
    }

    // Pressure decays 0.3 dB/s of level while speaking. A pause long enough to inhale refills it, a shorter one
    // lets the speaker rebuild it to 97%. It is released over the last 150 ms before a breath pause, down to 36%
    // (Strik and Boves 1995), only to 80% before a shorter one, and stays released through the pause.
    int32_t left = (s->_curPhonDur - s->_durDoneInPhon) * SpeechRenderer_kFrameTime;
    if(f.Singing) {
        // Singers command pressure per note at a multiple of threshold Pth = 0.14 + 0.06 (F0/F0mean)^2 kPa
        // (Titze and Sundberg 1992). Breathing muscles reach it with a second-order lag, fast enough for six
        // notes a second (Leanderson et al. 1987). Support makes up most of the recoil lost with lung volume
        // (Sundberg et al. 1993). Short rests are stopped at the glottis with pressure held (Leanderson et al. 1987),
        // only a breath drops it, and it builds again over the last 100 ms before the next note. Any rest refills
        // the lungs in proportion to its length, a full breath per breath pause, so short catch breaths add up.
        bool rest = s->_curPhon == _SIL_;
        if(rest) {
            s->_breath = fminf(1.0f, s->_breath + (float)SpeechRenderer_kFrameTime / SpeechRenderer_kBreathPauseMs);
            if(SpeechRenderer_IsBreathPause(s->_curPhonDur) && left > SpeechRenderer_kSingPrepMs) {
                s->_singCmd = 0.0f;
            }
        }
        if(f0 > 0 && (!rest || s->_singCmd > 0.0f || left <= SpeechRenderer_kSingPrepMs)) {
            float r   = (float)Frame_PitchToHz(f0) / (float)MaxI(1, s->_voice.PitchHz);
            float cmd = SpeechRenderer_kSingPthMultiple * (0.14f + 0.06f * r * r) / 0.96f;
            if(cmd != s->_singCmd) {
                s->_singRef = s->_singCmd > 0.0f ? cmd * s->_singRef / s->_singCmd : cmd * s->_breath;
            }
            // pressure for the first note was built in the pause before the clause
            if(!s->_singStarted) {
                s->_singPs	    = cmd * s->_breath;
                s->_singStarted = true;
            }
            s->_singCmd = cmd;
        }
        if(!rest) {
            s->_breath *= SpeechRenderer_kSingSag;
        }
        float dt  = SpeechRenderer_kFrameTime * 0.001f, wn = 2.0f * 3.14159265f * SpeechRenderer_kSingPsHz;
        s->_singVel += (wn * wn * (s->_singCmd * s->_breath - s->_singPs) - 2.0f * SpeechRenderer_kSingPsDamp * wn * s->_singVel) * dt;
        s->_singPs  = fmaxf(0.0f, s->_singPs + s->_singVel * dt);
        f.Drive	    = (uint16_t)fminf(65535.0f, 100.0f * s->_singPs + 0.5f);
        // hearing corrects slow pitch drift by retuning the folds to the pressure they get, within about 200 ms
        if(s->_singCmd > 0.0f) {
            s->_singRef += (s->_singPs - s->_singRef) * (SpeechRenderer_kFrameTime / 200.0f);
        }
        f.DriveRef = (uint16_t)fminf(65535.0f, 100.0f * s->_singRef + 0.5f);
        return f;
    }
    if(s->_curPhon == _SIL_) {
        s->_breath = SpeechRenderer_IsBreathPause(s->_curPhonDur) ? 1.0f : fmaxf(s->_breath, 0.97f);
    } else {
        s->_breath *= 0.99990f;
    }
    float	depth	= SpeechRenderer_IsBreathPause(s->_curPhon == _SIL_ ? s->_curPhonDur : s->_nextPhonDur) ? 0.64f : 0.2f;
    float	release = s->_curPhon == _SIL_ ? 1.0f - depth : (s->_nextPhon == _SIL_ && left < 150) ? 1.0f - depth * (1.0f - left / 150.0f) : 1.0f;
    // stressed vowels get a 4% pressure pulse, rising and falling over about 30 ms
    bool stressedVowel = (s->_curPhonFlags & kVowelF) != 0 && (s->_curPhonCtrl & kStressField) != 0;
    s->_pulse += ((stressedVowel ? 0.04f : 0.0f) - s->_pulse) * 0.15f;
    f.Drive		= (uint16_t)fminf(65535.0f, 100.0f * s->_breath * release * (1.0f + s->_pulse) + 0.5f);

    return f;
}

// Formant locus: GetLocus

// Computes the formant transition target (_transLevel) and duration (_transTime)
// for consonant-vowel or vowel-consonant boundaries using acoustic locus theory.
//
// Locus theory (Liberman, Delattre, Cooper & Gerstman 1954) proposes that each
// consonant has a characteristic frequency, the locus, toward which adjacent vowel
// formants appear to transition. The transition reflects the articulatory movement
// from the consonant's fixed place of production to the vowel position, and its
// direction and extent are the primary perceptual cues for stop and nasal place.
//
// Delattre, Liberman & Cooper (1955) determined specific second-formant loci from
// synthetic speech experiments. The best b/p/m was heard with F2 near 720 Hz,
// the best d/t/n near 1800 Hz, and the best g/k near 3000 Hz for front vowels
// (with an abrupt shift to lower values before back vowels). The F1 locus is near
// or below 240 Hz for all stop places; the first formant locus is the same for
// b, d, and g, suggesting it is tied to manner rather than place. Crucially,
// Delattre et al. (1955) showed that the transition cannot begin at the locus and
// travel all the way to the vowel steady state; the voiced portion begins partway
// through, so the transition "points to" the locus without originating there. The
// best results in synthesis require a silent interval of approximately half the
// total locus-to-nucleus span before the voiced transition begins.
//
// Locus equations (Sussman, McCaffrey & Matthews 1991) formalize this relationship
// as a linear regression of F2 transition onset against F2 vowel nucleus frequency.
// For each place of articulation the regression has a distinct slope and y-intercept
// that are invariant across vowel contexts, yielding near-perfect discrimination of
// stop place from the locus equation parameters alone. The percentage interpolation
// used here (lFreq + lPcnt/100 * (v1Targ - lFreq)) is a linearized approximation
// of the same relationship: lPcnt = 0 places the onset at the bare locus frequency,
// lPcnt = 100 places it at the vowel nucleus, and intermediate values correspond to
// points along the regression line between the two.
//
// Only applies to frequency blocks (F1, F2, F3). If the consonant or vowel rank
// lookup fails the transition values are left unchanged.
//
// iCons: phoneme buffer index of the consonant
// iVowel: phoneme buffer index of the adjacent vowel
// bType: C_V_type (consonant precedes vowel) or V_C_type (vowel precedes consonant)
static void SpeechRenderer_GetLocus(SpeechRendererState* s, int32_t iCons, int32_t iVowel, int32_t bType) {
    if(s->_curBlockIndex < SpeechRenderer_kF1 || s->_curBlockIndex > SpeechRenderer_kF3) {
        return;
    }

    int32_t cons = SpeechRenderer_GP(s, iCons);
    int32_t vow  = SpeechRenderer_GP(s, iVowel);
    int32_t vowRank, consRank;

    if(bType == SpeechRenderer_C_V_type) {
        vowRank	 = Tables_GetForwardRank(vow);
        consRank = Tables_GetBackwardRank(cons);
    } else {
        vowRank	 = Tables_GetBackwardRank(vow);
        consRank = Tables_GetForwardRank(cons);
    }

    // Only apply locus adjustment when the adjacent segment is a consonant at a
    // known place of articulation and the current segment is a vowel-like sound
    if(consRank != SpeechRenderer_kConsonantR || vowRank == SpeechRenderer_kConsonantR) {
        return;
    }

    // Portuguese and Spanish consonants share the transitions of the English ones at the same place
    if(cons == _ES_GAMMA_) {
        cons = _G_;
    }
    cons = Tables_Analog(cons);
    if(cons == _PT_DX_) {
        cons = _DX_;
    } else if(cons == _PT_KH_) {
        cons = _K_;
    }
    if(cons < 0 || cons >= Tables_kFrontLocusTableLength) {
        return;
    }

    uint32_t vf  = SpeechRenderer_PF(vow);
    uint32_t cf  = SpeechRenderer_PF(cons);
    bool	 f2y = (vf & kYGlideStartF) != 0;

    int32_t v1Targ = (bType == SpeechRenderer_C_V_type) ? SpeechRenderer_GetFirstTarget(s, iVowel) : SpeechRenderer_GetLastTarget(s, iVowel);

    // Select locus table entry based on vowel height/backness category.
    // Delattre et al. (1955) found that the g/k locus is well-defined only for
    // front vowels; for back vowels the locus relationship breaks down, so separate
    // front, middle, and back entries capture this place-vowel interaction.
    int32_t lociIdx;
    if(vowRank == SpeechRenderer_kFrontR) {
        lociIdx = Tables_FrontLocusTable[cons];
    } else if(vowRank == SpeechRenderer_kMiddleR) {
        lociIdx = Tables_MiddleLocusTable[cons];
    } else {
        lociIdx = Tables_BackLocusTable[cons];
    }

    if(lociIdx == SpeechRenderer_kNoValue) {
        return;
    }

    // Each entry occupies two consecutive slots per formant: [F1, F2, F3] x 3 fields
    lociIdx	      = (lociIdx >> 1) + (s->_curBlockIndex - SpeechRenderer_kF1) * 3;
    int32_t lFreq = s->_locusTable[lociIdx++] + s->_locusOffset;
    int32_t lPcnt = s->_locusTable[lociIdx++];
    s->_transTime    = s->_locusTable[lociIdx] / SpeechRenderer_kFrameTime;

    if(s->_curBlockIndex == SpeechRenderer_kF2) {
        // Sussman, McCaffrey & Matthews (1991) Table I group means, N=20 speakers:
        //   F2_onset = slope * F2_nucleus + intercept  (all in Hz)
        //   Labial:   slope=0.89  intercept=99 Hz   (slopeQ15=29163)
        //   Alveolar: slope=0.42  intercept=1211 Hz (slopeQ15=13763)
        //   Velar:    slope=0.71  intercept=792 Hz  (slopeQ15=23266)
        int32_t slopeQ15, intercept;
        if((cf & kLabialF) != 0) {
            slopeQ15  = 29163;
            intercept = 99 + s->_locusOffset;
            // Lehiste & Peterson (1961) Table III: labials ~5.1 cs
            s->_transTime = 55 / SpeechRenderer_kFrameTime;
        } else if((cf & kVelar) != 0) {
            slopeQ15  = 23266;
            intercept = 792 + s->_locusOffset;
            if(vowRank != SpeechRenderer_kFrontR) {
                intercept -= 200;
            }
            // Lehiste & Peterson (1961) Table III: velars ~7.8-8.8 cs
            s->_transTime = 80 / SpeechRenderer_kFrameTime;
        } else if((cf & kDentalF) != 0) {
            // Dentals: the alveolar equation gives a glide-like /j/ onset
            slopeQ15   = 19661;
            intercept  = 700 + s->_locusOffset;
            s->_transTime = 70 / SpeechRenderer_kFrameTime;
        } else {
            slopeQ15  = 13763;
            intercept = 1211 + s->_locusOffset;
            // Lehiste & Peterson (1961) Table III: alveolars ~6.8-7.9 cs
            s->_transTime = 70 / SpeechRenderer_kFrameTime;
        }
        s->_transLevel = ((slopeQ15 * v1Targ) >> 15) + intercept;
        if((cf & kLabialF) == 0 && (cf & (kNasalF | kVelar)) != (kNasalF | kVelar)) {
            // connected speech undershoots citation loci, reaching ~45% of the deviation
            s->_transLevel = v1Targ + ((s->_transLevel - v1Targ) * 45) / 100;
        }
        // Nasals: velum opening is gradual; Lehiste & Peterson (1961) Table III
        // shows 4-5 cs for nasals vs. 3-4 cs for labial stops at the same place.
        if((cf & kNasalF) != 0) {
            s->_transTime += s->_transTime >> 2;
        }
        return;
    }

    // F1 and F3: table-based locus interpolation (Delattre, Liberman & Cooper 1955).
    // Sussman et al. (1991) found F3 locus equations unreliable across vowel contexts,
    // so the table approach is retained for F1 and F3.
    if((cf & kNasalF) == 0 && !f2y) {
        // Oral stops have faster onsets than nasals (Lehiste & Peterson 1961 Table III)
        s->_transTime -= s->_transTime >> 2;
    }

    // Rounded vowels in dental/palatal context: rounding shifts the front cavity
    // resonances and partially decouples the F3 trajectory from the constriction locus.
    if(vowRank == SpeechRenderer_kRoundR && s->_curBlockIndex != SpeechRenderer_kF1 && (cf & (kDentalF | kPalatalF)) != 0) {
        lPcnt = (lPcnt >> 1) + 50;
    }

    s->_transLevel = lFreq + (lPcnt * (v1Targ - lFreq)) / 100;
    if(bType != SpeechRenderer_C_V_type && (cf & kNasalF) != 0 && s->_curBlockIndex == SpeechRenderer_kF1) {
        // the velum lowers during the vowel, nasal coupling keeps F1 up until the closure
        s->_transLevel = (s->_transLevel + 3 * v1Targ) >> 2;
    }
}

// Phoneme targets: FillPhonTargets, GetTargetRaw, GetFirstTarget, GetLastTarget,
// GetVoiceFormantValue, GetDiphthongs, ScalePrcnt, AdjustColored

// Initializes per-phoneme duration ratios used to scale transition times.
//
// The ratio of actual duration to canonical maximum duration is a key factor in
// vowel reduction: shorter (unstressed) phonemes undershoot their formant targets
// because the articulators do not have time to fully reach them.
static void SpeechRenderer_FillPhonTargets(SpeechRendererState* s) {
    for(int32_t i = 0; i < SpeechRenderer_kNumOfBlocks; i++) {
        s->_cb[i].onset_END_TIME = 0;
    }
    s->_nextDiphEntryIdx = 0;

    if((s->_curPhonFlags & kPlosFricF) != 0 || s->_curPhon == _SIL_) {
        return;
    }

    int32_t maxDur = Tables_GetMaximumDuration(s->_curPhon) / SpeechRenderer_kFrameTime;
    s->_curPhonMaxDur = maxDur > 0 ? maxDur : 1;

    // 16.16 fixed-point ratio of actual duration to canonical max duration.
    // Used to scale head/tail ramp times so stressed vowels get longer transitions
    // and unstressed (short) ones get proportionally shorter ones.
    s->_curPhonPctOfMaxDur  = ((int64_t)s->_curPhonDur << 16) / s->_curPhonMaxDur;
    s->_curPhonPctOfMaxDur1 = (s->_curPhonPctOfMaxDur >> 1) + SpeechRenderer_kOneHalf;
    s->_curPhonPctOfMaxDur2 = s->_curPhonPctOfMaxDur1 - (10L * SpeechRenderer_k1pct);
}

// Returns the raw table value for the current block at the given phoneme index.
// Values >= 0 are direct Hz targets; kNoValue (-1) means no target for this phoneme;
// values < kNoValue are diphthong envelope indices encoded as negative offsets.
static int16_t SpeechRenderer_GetTargetRaw(SpeechRendererState* s, int32_t index) {
    int32_t	 bt   = Tables_ControlBlockTypeTable[s->_curBlockIndex];
    int32_t	 cur  = SpeechRenderer_GP(s, index);
    uint32_t cf   = SpeechRenderer_PF(cur);
    int64_t	 ctrl = SpeechRenderer_PC(s, index);
    int32_t	 next = SpeechRenderer_GP(s, index + 1);
    uint32_t nf   = SpeechRenderer_PF(next);
    int32_t	 prev = SpeechRenderer_GP(s, index - 1);
    uint32_t pf   = SpeechRenderer_PF(prev);
    int16_t	 tv   = -1;

    if(bt == SpeechRenderer_kFreqType || bt == SpeechRenderer_kBWType) {
        tv = SpeechRenderer_GetVoiceFormantValue(s, s->_curBlockIndex, cur);
        if(s->_curBlockIndex == SpeechRenderer_kF1 && tv > 0) {
            if(cur == _AE_ && next == _NG_) {
                // raised before a velar nasal
                tv = tv * 80 / 100;
            } else if(cur == _AX_ && prev == _SIL_) {
                // opens more after a pause, a close one melts into a following nasal
                tv = tv * 125 / 100;
            }
        }

        // Negative below kNoValue means diphthong envelope; return raw index
        if(tv < SpeechRenderer_kNoValue) {
            return tv;
        }

        // No target for this phoneme: borrow from neighbors in priority order
        if(tv == SpeechRenderer_kNoValue) {
            tv = SpeechRenderer_GetVoiceFormantValue(s, s->_curBlockIndex, next);
            if(tv == SpeechRenderer_kNoValue) {
                tv = SpeechRenderer_GetVoiceFormantValue(s, s->_curBlockIndex, SpeechRenderer_GP(s, index + 2));
                if(tv == SpeechRenderer_kNoValue) {
                    tv = SpeechRenderer_GetVoiceFormantValue(s, s->_curBlockIndex, prev);
                    if(tv < 0 && tv != SpeechRenderer_kNoValue) {
                        tv = s->_envelopeListTable[(tv & 0x7FFF) + 2];
                    }
                    if(tv == SpeechRenderer_kNoValue) {
                        tv = Tables_DefaultTargetFrequenciesTable[s->_curBlockIndex];
                    }
                }
            }
            if(tv < SpeechRenderer_kNoValue) {
                tv = s->_envelopeListTable[tv & 0x7FFF];
            }
            if(s->_curBlockIndex == SpeechRenderer_kF1 && (cf & kPlosFricF) != 0 && (cf & kObstF) == 0 && (pf & kVowelF) != 0) {
                tv += 40;
            }
        }

        // stop before a liquid moves F2 and F3 halfway to the liquid
        if((cf & kStopF) != 0 && (nf & kLiqGlideF) != 0 && (s->_curBlockIndex == SpeechRenderer_kF2 || s->_curBlockIndex == SpeechRenderer_kF3)) {
            int16_t lv = SpeechRenderer_GetVoiceFormantValue(s, s->_curBlockIndex, next);
            if(lv >= 0 && (cf & kVelar) != 0 && (next == _R_ || next == _W_) && s->_curBlockIndex == SpeechRenderer_kF2) {
                // velar before R or W is rounded, the burst sits near its F2 instead of the front velar's
                tv = (int16_t)((tv + 3 * lv) >> 2);
            } else if(lv >= 0 && next == _R_ && s->_curBlockIndex == SpeechRenderer_kF3 && (cf & kVelar) != 0) {
                // velars keep their own F3 into R, the falling F3 transition carries place
            } else if(lv >= 0) {
                tv = (int16_t)((tv + lv) >> 1);
            }
        }
        // velar stop before a back vowel is articulated further back, its F2 tracks the vowel
        if((cf & (kStopF | kVelar)) == (kStopF | kVelar) && s->_curBlockIndex == SpeechRenderer_kF2 && (nf & kVowelF) != 0 &&
           Tables_GetForwardRank(next) == SpeechRenderer_kBackR) {
            int32_t vf = SpeechRenderer_GetVoiceFormantValue(s, SpeechRenderer_kF2, next);
            if(vf < SpeechRenderer_kNoValue) {
                vf = s->_envelopeListTable[vf & 0x7FFF];
            }
            if(vf > 0 && vf != SpeechRenderer_kNoValue && tv > vf + 400) {
                tv = (int16_t)(vf + 400);
            }
        }
        // N before a front vowel: the tongue body is already fronted, a rising F2 from the murmur reads as M
        if(cur == _N_ && s->_curBlockIndex == SpeechRenderer_kF2 && (nf & kVowelF) != 0 && Tables_GetForwardRank(next) == SpeechRenderer_kFrontR) {
            int32_t vf = SpeechRenderer_GetVoiceFormantValue(s, SpeechRenderer_kF2, next);
            if(vf < SpeechRenderer_kNoValue) {
                vf = s->_envelopeListTable[vf & 0x7FFF];
            }
            if(vf > tv && vf != SpeechRenderer_kNoValue) {
                tv = (int16_t)(tv + (vf - tv) / 3);
            }
        }
        // N/EN before non-front vowels: BW2 is wider due to nasal coupling
        if((cur == _N_ || cur == _EN_) && s->_curBlockIndex == SpeechRenderer_kBW2 && Tables_GetForwardRank(next) != SpeechRenderer_kFrontR) {
            tv += 60;
        }
        // Before/after a Y-glide, NG raises BW3 to full nasal bandwidth
        if((cur == _N_ || cur == _EN_ || cur == _NG_) && s->_curBlockIndex == SpeechRenderer_kBW3 &&
           ((nf & kYGlideStartF) != 0 || (pf & kYGlideEndF) != 0)) {
            tv = (int16_t)SpeechRenderer_kMaxBandWidth;
        }
    } else if(bt == SpeechRenderer_kFNZType) {
        tv = (int16_t)(((cf & kNasalF) != 0) ? kNasalZeroHz : kNasalPoleHz);
        if((cf & kNasalVowelF) != 0) {
            // a nasal vowel couples the nasal cavity only partly, the zero moves part of the way
            tv = (int16_t)(kNasalPoleHz + (kNasalZeroHz - kNasalPoleHz) * SpeechRenderer_kNasalVowelPct / 100);
        }
    } else if(bt == SpeechRenderer_kSourceAmpType) {
        if(s->_curBlockIndex == SpeechRenderer_kAV) {
            tv = Tables_GetAmplitudeVoicing(s->_male, cur);
            // nasal murmur sits well below the vowels. the
            // pause final nasals ("-ing.") hold their target level for their whole length, so they take a lighter cut, as does syllabic EN.
            if((ctrl & kJapaneseMora) == 0) {
                if(cur >= _M_ && cur <= _NG_) {
                    tv -= (next == _SIL_) ? SpeechRenderer_kFinalNasalVoicingCut : SpeechRenderer_kNasalVoicingCut;
                } else if(cur == _EN_) {
                    tv -= SpeechRenderer_kSyllabicNasalVoicingCut;
                }
            }
            if(cur == _DH_ && (pf & (kStopF | kAffricateF)) != 0) {
                // DH out of a stop closure is weakly voiced, a strong murmur reads as a schwa
                tv -= 8;
            }
            if((ctrl & kPlosive_Release) != 0) {
                tv -= (int16_t)(((pf & kNasalF) != 0) ? 6 : 20);
                // final stop release is unvoiced
                if((pf & kStopF) != 0) {
                    tv = 0;
                }
            }
            if((cf & kStopF) != 0 && (pf & kVoicedF) == 0) {
                tv = 0;
            }
            if(cur == _HH_ && (pf & kVoicedF) != 0 && (ctrl & kPrimOrEmphStress) == 0 && (ctrl & kJapaneseMora) == 0) {
                tv = 40;
            }
        } else if(cur == _HH_) {
            tv = SpeechRenderer_kBreathLevel;
            if((ctrl & kJapaneseMora) != 0) {
                tv = (int16_t)(Tables_GetForwardRank(next) == SpeechRenderer_kFrontR ? 48 : 62);
            }
            if((ctrl & kStressField) == 0) {
                tv -= 1;
            }
            // quieter HH noise after a voiced phone
            if((pf & kVoicedF) != 0 && (ctrl & kJapaneseMora) == 0) {
                tv -= 2;
            }
        } else {
            tv = 0;
        }
    } else if(bt == SpeechRenderer_kResonAmpType) {
        tv = Tables_GetNoiseIndex(cur);
        if(tv == SpeechRenderer_kNoValue) {
            tv = 0;
        } else {
            int32_t rank = (next == _SIL_) ? Tables_GetBackwardRank(prev) : Tables_GetForwardRank(next);
            // only four rows exist: round vowels share the back row, row 3 holds the variant before a consonant
            if(rank == SpeechRenderer_kRoundR) {
                rank = SpeechRenderer_kBackR;
            } else if(rank == SpeechRenderer_kConsonantR) {
                rank = SpeechRenderer_kRoundR;
            }
            int32_t idx2 = tv + (s->_curBlockIndex - SpeechRenderer_kAp2) + rank * 6;
            tv	     = s->_voiceNoiseAmplitudeTable[idx2];
            if(cur == _T_ && (next == _S_ || next == _Z_) && s->_curBlockIndex <= SpeechRenderer_kAp6) {
                // T released into S shares its groove, so the burst is all high frequency
                tv = 0;
            }
            if(cur == _D_ && (nf & kConsonantF) != 0 && (nf & kLiqGlideF) == 0 && tv > 0) {
                // a coda D is barely released, a strong burst reads as a second stop
                tv = (int16_t)MaxI(0, tv - 18);
            }
            if((cf & kVelar) != 0 && (((nf & kLiqGlideF) != 0 && next != _Y_) || ((nf & kVowelF) != 0 && Tables_GetForwardRank(next) == SpeechRenderer_kBackR)) && s->_curBlockIndex >= SpeechRenderer_kAp3) {
                // velar burst before a liquid or back vowel is compact near 1-1.5 kHz (lip rounding), before Y it stays fronted and high
                tv = 0;
            }
            if((SpeechRenderer_PC(s, index + 1) & kPlosive_Release) != 0 && tv >= 4) {
                tv -= 4;
            }
        }
    }
    return tv;
}

// Returns the onset (first) target Hz value for the given phoneme index
static int32_t SpeechRenderer_GetFirstTarget(SpeechRendererState* s, int32_t index) {
    int16_t t = SpeechRenderer_GetTargetRaw(s, index);
    if(t < SpeechRenderer_kNoValue) {
        int32_t i = t & 0x7FFF;
        t	  = s->_envelopeListTable[i];
        if(Tables_ControlBlockTypeTable[s->_curBlockIndex] == SpeechRenderer_kFreqType) {
            t += (int16_t)SpeechRenderer_AdjustColored(s, index, 0);
        }
    }
    return t;
}

// Returns the final target Hz value for the given phoneme index
static int32_t SpeechRenderer_GetLastTarget(SpeechRendererState* s, int32_t index) {
    int16_t t = SpeechRenderer_GetTargetRaw(s, index);
    if(t < SpeechRenderer_kNoValue) {
        int32_t i = (t & 0x7FFF) + 2;
        t	  = s->_envelopeListTable[i];
        if(Tables_ControlBlockTypeTable[s->_curBlockIndex] == SpeechRenderer_kFreqType) {
            t += (int16_t)SpeechRenderer_AdjustColored(s, index, 1);
        }
    }
    return t;
}

static int16_t SpeechRenderer_GetVoiceFormantValue(const SpeechRendererState* s, int32_t bi, int32_t phonemeId) {
    bool male = (s->_voice.VoiceType == 0);
    switch(bi) {
        case SpeechRenderer_kF1:
            return male ? Tables_GetMaleFormant1(phonemeId) : Tables_GetFemaleFormant1(phonemeId);
        case SpeechRenderer_kF2:
            return male ? Tables_GetMaleFormant2(phonemeId) : Tables_GetFemaleFormant2(phonemeId);
        case SpeechRenderer_kF3:
            return male ? Tables_GetMaleFormant3(phonemeId) : Tables_GetFemaleFormant3(phonemeId);
        case SpeechRenderer_kBW1:
            return male ? Tables_GetMaleBandwidth1(phonemeId) : Tables_GetFemaleBandwidth1(phonemeId);
        case SpeechRenderer_kBW2:
            return male ? Tables_GetMaleBandwidth2(phonemeId) : Tables_GetFemaleBandwidth2(phonemeId);
        case SpeechRenderer_kBW3:
            return male ? Tables_GetMaleBandwidth3(phonemeId) : Tables_GetFemaleBandwidth3(phonemeId);
        default:
            return 0;
    }
}

// Sets up a 4-point interpolated formant trajectory for diphthong and glide phonemes.
//
// Diphthongs are characterized by continuous formant movement between two targets;
// the trajectory is stored as a pair (p1,t1) -> (p2,t2) in the _diphEntries buffer.
// [Lehiste & Peterson 1961]
//
// Coarticulatory adjustments are applied to both endpoints so that the glide into
// and out of adjacent phonemes is smooth.
static void SpeechRenderer_GetDiphthongs(SpeechRendererState* s, int32_t index) {
    SpeechRenderer_ControlBlock* cb = &s->_cb[s->_curBlockIndex];
    int32_t	      bt = Tables_ControlBlockTypeTable[s->_curBlockIndex];

    int16_t p1 = s->_envelopeListTable[index];
    int16_t t1 = s->_envelopeListTable[index + 1];
    int16_t p2 = s->_envelopeListTable[index + 2];
    int16_t t2 = s->_envelopeListTable[index + 3];

    t1 = (int16_t)SpeechRenderer_ScalePrcnt(s, t1);
    t2 = (int16_t)SpeechRenderer_ScalePrcnt(s, t2);

    if(bt == SpeechRenderer_kFreqType) {
        int32_t artic = SpeechRenderer_k1pct * 10;
        if(cb->prevP_END_Targ > 0) {
            p1 += (int16_t)(((cb->prevP_END_Targ - p1) * artic) >> 16);
        }
        p1 += (int16_t)SpeechRenderer_AdjustColored(s, s->_curPhonBufIndex, 0);
        if(cb->nextP_START_Targ > 0) {
            p2 += (int16_t)(((cb->nextP_START_Targ - p2) * artic) >> 16);
        }
        p2 += (int16_t)SpeechRenderer_AdjustColored(s, s->_curPhonBufIndex, 1);
    }

    if(bt == SpeechRenderer_kFreqType && s->_curPhon == _AY_) {
        // a short glide falls short of its end [Lindblom 1963]
        p2 = (int16_t)(p1 + (p2 - p1) * (1.0f - expf(-s->_curPhonDur * (float)SpeechRenderer_kFrameTime / SpeechRenderer_kGlideReachMs)));
    }

    int32_t rampTime = t2 - t1;
    int32_t diff	 = (p2 - p1) * (1 << SpeechRenderer_kStepSizeRes); // multiply, the step can fall
    int32_t step	 = rampTime > 0
                   ? (rampTime < SpeechRenderer_ReciprocalTableSize
                      ? (int32_t)(((int64_t)SpeechRenderer_OvX(rampTime) * diff) >> 16)
                      : diff / rampTime)
                   : 0;

    cb->curP_START_Targ = p1;
    cb->curTarget_TIME  = t1;
    cb->curTarget_STEP  = 0;
    cb->curP_END_Targ   = p2;

    cb->ptrToTargetList		  = s->_nextDiphEntryIdx;
    s->_diphEntries[s->_nextDiphEntryIdx++] = t2;
    s->_diphEntries[s->_nextDiphEntryIdx++] = step;
    s->_diphEntries[s->_nextDiphEntryIdx++] = s->_curPhonDur;
    s->_diphEntries[s->_nextDiphEntryIdx++] = 0;
}

// Scales a duration percentage by the ratio of actual-to-canonical phoneme duration.
// Produces a frame count proportional to how long this phoneme actually lasts.
static int32_t SpeechRenderer_ScalePrcnt(SpeechRendererState* s, int32_t pct) {
    int64_t t = (pct * s->_curPhonPctOfMaxDur) >> 8;
    t	  = (s->_curPhonMaxDur * t / 100) >> 8;
    return t <= 0 ? 1 : (int32_t)t;
}

// High-rate intelligibility (Janse et al. 2003). See RateLin in SynthData.h.
// Scales a fixed transition length toward the linear tempo. Full or zero-length
// transitions pass through so held segments are not disturbed.
static int32_t SpeechRenderer_LinearizeTransTime(SpeechRendererState* s, int32_t t) {
    if(t <= 0 || t >= s->_curPhonDur) return t;
    // At/below normal rate the scale is identity; leave the ramp untouched so the
    // baseline output stays bit-identical to the unscaled path.
    if(s->_transRateScaleQ16 >= 65536) return t;
    int64_t sc = ((int64_t)t * s->_transRateScaleQ16) >> 16;
    // Cap each ramp at kMaxTransPct of the phoneme so a steady-state core always
    // survives. Without this the floored head+tail ramps consume short high-rate
    // phonemes whole, so formants never reach target (undershoot, "muddy" glides).
    int32_t cap = (s->_curPhonDur * SpeechRenderer_kMaxTransPct) / 100;
    // Keep a minimum ramp so the delta is not stepped in a single frame (click),
    // unless the cap is tighter (very short phoneme wins to preserve the core).
    int32_t lo = t < SpeechRenderer_kMinTransFrames ? t : SpeechRenderer_kMinTransFrames;
    if(lo > cap) lo = cap;
    if(sc < lo) sc = lo;
    if(sc > cap) sc = cap;
    return (int32_t)sc;
}

// Applies vowel-context coloring adjustments to diphthong endpoint formants.
//
// F3 is lowered before or after a liquid consonant (/r/-colored context).
//
// F2 adjustments model several coarticulatory effects:
//   /l/ following a front vowel lowers F2 (dark-L effect). [Sproat & Fujimura 1993]
//   /uw/ after an alveolar raises F2 (fronting by place assimilation).
//   Stressed context halves the adjustment; unstressed context amplifies it.
//
// The entry parameter selects start (0) or end (1) of the trajectory.
static int32_t SpeechRenderer_AdjustColored(SpeechRendererState* s, int32_t index, int32_t entry) {
    int32_t	 cur  = SpeechRenderer_GP(s, index);
    int32_t	 next = SpeechRenderer_GP(s, index + 1);
    int32_t	 prev = SpeechRenderer_GP(s, index - 1);
    uint32_t cf   = SpeechRenderer_PF(cur);
    uint32_t nf   = SpeechRenderer_PF(next);
    uint32_t pf   = SpeechRenderer_PF(prev);
    int64_t	 ctrl = SpeechRenderer_PC(s, index);
    int32_t	 adj  = 0;

    if(s->_curBlockIndex == SpeechRenderer_kF3) {
        if((cf & kVowel1F) != 0 && cur != _ER_ && ((pf & kLiqGlide2F) != 0 || (nf & kLiqGlide2F) != 0)) {
            adj = -150;
        }
    } else if(s->_curBlockIndex == SpeechRenderer_kF2) {
        if(next == _LX_) {
            if((cf & kFrontF) != 0) {
                adj = -150;
            } else if((cur == _AY_ || cur == _OY_) && entry > 0) {
                adj = -250;
            }
        }
        if((prev == _LX_ || prev == _L_ || prev == _W_) && (cf & kFrontF) != 0) {
            adj = -150;
        }
        if(cur == _UW_ && (pf & kAlveolarF) != 0) {
            adj = 200;
        }
        if(entry > 0 && (cur == _UW_ || cur == _YU_) && (nf & kAlveolarF) != 0) {
            adj += 200;
        }
        if((ctrl & kStressField) != 0) {
            adj >>= 1;
        } else {
            adj += adj >> 1;
            if(entry > 0 && cur == _YU_) {
                adj = 400;
            }
        }
        if(adj > 400) {
            adj = 400;
        } else if(adj < -400) {
            adj = -400;
        }
    }
    return adj;
}

// Transitions: InitCtrlsForNewPhon, HeadRules, TailRules

// Sets up envelope ramps for all 15 control blocks at the start of a new phoneme.
//
// For each block:
//   1. Retrieve the phoneme's target (static Hz or diphthong trajectory).
//   2. Apply coarticulatory undershoot to static frequency targets.
//   3. Compute HEAD (onset) ramp parameters via HeadRules.
//   4. Compute TAIL (offset) ramp parameters via TailRules.
//   5. Apply onset-hardness scaling to the AV voicing block.
//
// Klattsch parameters (aspiration, tilt, effort, vibrato, tremolo) are linearly
// interpolated across the phoneme duration from their previous values.
static void SpeechRenderer_InitCtrlsForNewPhon(SpeechRendererState* s) {
    SpeechRenderer_SetPhonContext(s, s->_curPhonBufIndex);
    SpeechRenderer_FillPhonTargets(s);

    // Vowel Av staircase
    // per-vowel base relative to the mean plus a linear decline across the vowel, larger for schwa
    // stress needs no level rule, longer and higher stressed vowels already come out louder
    s->_avOffs = 0;
    s->_avDrop = 0;
    if((s->_curPhonFlags & kVowelF) != 0) {
        static const int8_t kVowelAvBase[23] = {1, 3, 0, -5, 0, 0, 0, 0, -4, -2, 3, 5, 1, -4, -2, -4, 2, 5, 0, 0, -4, -2, 3};
        bool		    schwa	     = (s->_curPhon == _AX_ || s->_curPhon == _IX_);
        s->_avOffs				     = schwa ? -3 : 0;
        s->_avDrop				     = schwa ? 3 : 2;
        if(s->_curPhon >= 0 && s->_curPhon < 23) s->_avOffs += kVowelAvBase[s->_curPhon];
    }

    int32_t dur = s->_curPhonDur;
    if(dur < 1) {
        dur = 1;
    }

    if(s->_curPhonBufIndex < s->_plan->PhonBufInIndex) {
        uint8_t aspTarg = s->_plan->AspirationBuf[s->_curPhonBufIndex];
        // the formants give it the following vowels colour
        if(aspTarg == 0 && (s->_prevPhonFlags & kStopF) != 0 && (s->_prevPhonFlags & kVoicedF) == 0 &&
           (s->_curPhonFlags & kSonorant1F) != 0) {
            aspTarg = SpeechRenderer_kPostStopAspiration;
        }
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kAspIdx, aspTarg);
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kTiltIdx, s->_plan->TiltBuf[s->_curPhonBufIndex]);
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kEffIdx, s->_plan->EffortBuf[s->_curPhonBufIndex] != 0 ? s->_plan->EffortBuf[s->_curPhonBufIndex] : 50); // unset is conversational
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kVibDIdx, s->_plan->VibDepthBuf[s->_curPhonBufIndex]);
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kVibRIdx, s->_plan->VibRateBuf[s->_curPhonBufIndex]);
        // Tremolo falls back to voice-level baseline when no explicit value is set
        uint8_t tremD = s->_plan->TremDepthBuf[s->_curPhonBufIndex] > 0 ? s->_plan->TremDepthBuf[s->_curPhonBufIndex] : s->_voiceTremDepth;
        uint8_t tremR = (s->_voiceTremDepth > 0 && s->_plan->TremRateBuf[s->_curPhonBufIndex] == 0) ? s->_voiceTremRate : s->_plan->TremRateBuf[s->_curPhonBufIndex];
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kTremDIdx, tremD);
        SpeechRenderer_SetKStep(s, dur, SpeechRenderer_kTremRIdx, tremR);
    } else {
        for(int32_t i = 0; i < 7; i++) {
            s->_klattschStep[i] = (0 - s->_curKlattsch[i]) / dur;
        }
    }

    for(s->_curBlockIndex = 0; s->_curBlockIndex < SpeechRenderer_kNumOfBlocks; s->_curBlockIndex++) {
        SpeechRenderer_ControlBlock* cb = &s->_cb[s->_curBlockIndex];
        int32_t	      bt = Tables_ControlBlockTypeTable[s->_curBlockIndex];

        cb->prevP_END_Targ   = cb->curP_END_Targ;
        cb->nextP_START_Targ = (int16_t)SpeechRenderer_GetFirstTarget(s, s->_curPhonBufIndex + 1);
        cb->curTarget_OFFS   = 0;
        cb->ptrToTargetList  = -1;
        cb->onset_END_TIME = 0;
        cb->onset_VAL	  = 0;

        int16_t rawTarg = SpeechRenderer_GetTargetRaw(s, s->_curPhonBufIndex);
        if(rawTarg < SpeechRenderer_kNoValue) {
            // Diphthong: store the multi-point trajectory rather than a scalar target
            SpeechRenderer_GetDiphthongs(s, rawTarg & 0x7FFF);
        } else {
            cb->curP_START_Targ = rawTarg;
            cb->curTarget_STEP  = 0;
            cb->curTarget_TIME  = s->_curPhonDur;

            if(bt == SpeechRenderer_kFreqType) {
                // Duration-dependent formant undershoot (Lindblom 1963; the durational
                // dependence is confirmed for connected speech by Stalhammar, Karlsson &
                // Fant 1973). The tract approaches a formant target as a first-order system,
                // so the value reached at mid-vowel falls short of the canonical target by
                // an exponential factor of segment duration: short (hence unstressed) vowels
                // undershoot more because the articulators have less time to reach target.
                int32_t locusMid = (cb->prevP_END_Targ + cb->nextP_START_Targ) >> 1;

                if((s->_curPhonFlags & kVowelF) != 0) {
                    // u = uMax * exp(-D/tau): Lindblom undershoot fraction in 16.16.
                    const float kUndershootMax	 = 0.35f; // ceiling on undershoot, lowered with the shorter vowels
                    const float kUndershootTauMs = 90.0f; // articulatory time constant
                    const float kStressedScale	 = 0.5f;  // stressed vowels hyperarticulate
                    const float kCentralFrac	 = 0.5f;  // weight of neutral-vowel pull
                    float		durMs		 = (float)s->_curPhonDur * SpeechRenderer_kFrameTime;
                    float		u		 = kUndershootMax * expf(-durMs / kUndershootTauMs);
                    if((s->_curPhonCtrl & kStressField) != 0) {
                        u *= kStressedScale;
                    }
                    // unstressed er stays r colored in American English, keep the
                    // F2/F3 of rhotic vowels out of the undershoot pull
                    if((s->_curBlockIndex == SpeechRenderer_kF2 || s->_curBlockIndex == SpeechRenderer_kF3) &&
                       (s->_curPhon == _ER_ || (s->_curPhon >= _IR_ && s->_curPhon <= _UR_))) {
                        u = 0.0f;
                    }
                    int32_t uq = (int32_t)(u * 65536.0f);
                    // Coarticulatory undershoot toward the adjacent-segment locus.
                    cb->curP_START_Targ += (int16_t)((locusMid - cb->curP_START_Targ) * uq >> 16);
                    // Centralization toward the neutral vowel (F1=500 Hz, F2=1350 Hz,
                    // Stalhammar et al. 1973), in the target reference domain; per-voice
                    // tract scaling is applied downstream in SaveFrame.
                    int32_t neutral = (s->_curBlockIndex == SpeechRenderer_kF1) ? 500 : (s->_curBlockIndex == SpeechRenderer_kF2) ? 1350
                                                          : -1;
                    if(neutral >= 0) {
                        int32_t uc = (int32_t)(u * kCentralFrac * 65536.0f);
                        cb->curP_START_Targ += (int16_t)((neutral - cb->curP_START_Targ) * uc >> 16);
                    }
                } else {
                    // Non-vowel frequency blocks keep the original fixed coarticulatory blend.
                    cb->curP_START_Targ += (int16_t)((locusMid - cb->curP_START_Targ) * (SpeechRenderer_k1pct * 10) >> 16);
                }
            }
            cb->curP_END_Targ = cb->curP_START_Targ;
        }

        if(bt == SpeechRenderer_kFreqType) {
            // Pull nextP_START_Targ 10% back toward the current end target so the
            // tail ramp meets the following phoneme at a blend rather than a hard step
            cb->nextP_START_Targ += (int16_t)((cb->curP_END_Targ - cb->nextP_START_Targ) * (SpeechRenderer_k1pct * 10) >> 16);
        }

        // HEAD envelope: onset ramp from transLevel to curP_START_Targ over transTime
        s->_transLevel = (cb->prevP_END_Targ + cb->curP_START_Targ) >> 1;
        s->_transTime  = 32 / SpeechRenderer_kFrameTime;
        SpeechRenderer_HeadRules(s, cb, bt);
        s->_transTime = SpeechRenderer_LinearizeTransTime(s, s->_transTime);

        // Capture the onset ramp. The offset ramp is computed next so the combined
        // transition cap can be applied before either envelope is built.
        int32_t headLevel = s->_transLevel;
        int32_t headTime  = s->_transTime;

        // TAIL envelope: offset ramp from curP_END_Targ toward the following target
        s->_transLevel = (cb->curP_END_Targ + cb->nextP_START_Targ) >> 1;
        s->_transTime  = 25 / SpeechRenderer_kFrameTime;
        SpeechRenderer_TailRules(s, cb, bt);
        s->_transTime	  = SpeechRenderer_LinearizeTransTime(s, s->_transTime);
        int32_t tailLevel = s->_transLevel;
        int32_t tailTime  = s->_transTime;

        // Short-vowel coarticulatory undershoot: as a vowel shortens, scale the
        // onset/offset excursion toward the vowel's own target so it keeps a steady
        // nucleus instead of blurring (AH -> EH) or snapping through a halfway shape.
        // Vowel frequency blocks only; consonant place transitions are untouched.
        if(bt == SpeechRenderer_kFreqType && (s->_curPhonFlags & kVowelF) != 0) {
            // cap each formant ramp at kMaxTransPct of the vowel at every rate
            int32_t cap = (s->_curPhonDur * SpeechRenderer_kMaxTransPct) / 100;
            if(cap < 1) cap = 1;
            if(headTime > cap) headTime = cap;
            if(tailTime > cap) tailTime = cap;

            // Full excursion at/above kRefDurFrames; below it scale down, floored.
            const int32_t kRefDurFrames = 12; // ~60ms at 5ms/frame
            const int32_t kMinScaleQ16	= (65536 * 30) / 100;
            int32_t		  scaleQ16	= 65536;
            if(s->_curPhonDur < kRefDurFrames) {
                scaleQ16 = (s->_curPhonDur << 16) / kRefDurFrames;
                if(scaleQ16 < kMinScaleQ16) {
                    scaleQ16 = kMinScaleQ16;
                }
            }
            headLevel = cb->curP_START_Targ +
                    (int32_t)(((int64_t)(headLevel - cb->curP_START_Targ) * scaleQ16) >> 16);
            tailLevel = cb->curP_END_Targ +
                    (int32_t)(((int64_t)(tailLevel - cb->curP_END_Targ) * scaleQ16) >> 16);
        }

        if(bt == SpeechRenderer_kFreqType && (s->_curPhonFlags & kSonorant1F) != 0 && (s->_prevPhonFlags & kSonorant1F) != 0 &&
           ((s->_curPhonFlags | s->_prevPhonFlags) & kLiqGlideF) != 0 && s->_prevPhon != _SIL_) {
            headLevel = cb->prevTailLevel;
        }
        cb->prevTailLevel = tailLevel;

        // the transition sits at the start of each segment, from the last emitted value
        // vowels then drift 30% toward the next segment and no segment has a tail.
        if(bt == SpeechRenderer_kFreqType) {
            int32_t last = (s->_prevPhon == _SIL_) ? cb->prevP_END_Targ : s->_controlData[s->_curBlockIndex];
            if((s->_curPhonFlags & kVowelF) != 0) {
                headLevel = last;
                headTime  = SpeechRenderer_kFormantHeadMs / SpeechRenderer_kFrameTime;
                if((s->_prevPhonFlags & (kStopF | kLabialF | kVoicedF)) == (kStopF | kLabialF | kVoicedF)) {
                    // labial release: lips open fast, keep the transition short so it does not read as /l/
                    headTime = headTime / 2;
                }
                if((s->_prevPhonFlags & kFric) != 0 && (s->_prevPhonFlags & (kLabialF | kDentalF)) != 0) {
                    // labiodental/dental fricatives barely constrain the tongue, the vowel starts near target
                    headLevel = (last + cb->curP_START_Targ) / 2;
                }
                if(s->_prevPhon == _P_ && s->_curBlockIndex == SpeechRenderer_kF2) {
                    // P release: F2 moves during aspiration, a rise after voicing reads as /l/
                    headLevel = (last + cb->curP_START_Targ) / 2;
                }
                if((s->_curPhonCtrl & kWord_Start) != 0 && s->_curBlockIndex == SpeechRenderer_kF1) {
                    // word-initial vowel opens near its F1, a low F1 onset reads as a DH before it
                    headLevel = (last + cb->curP_START_Targ) / 2;
                }
                if((s->_prevPhonFlags & kNasalF) != 0 && s->_curBlockIndex == SpeechRenderer_kF1) {
                    // nasal release is abrupt, F1 jumps to the vowel as the velum closes
                    headLevel = cb->curP_START_Targ;
                }
                if((s->_prevPhonFlags & kNasalF) != 0 && (s->_curBlockIndex == SpeechRenderer_kF2 || (s->_curBlockIndex == SpeechRenderer_kF3 && s->_curPhon < _AYX_))) {
                    // F2 and F3 move during the murmur, the vowel starts partway to its target
                    headLevel = (last + cb->curP_START_Targ) / 2;
                }
                if(s->_prevPhon == _N_ && s->_curBlockIndex == SpeechRenderer_kF2 && cb->curP_START_Targ > 1900) {
                    // IY after N opens at its full F2, a rising start reads as an L or NG release
                    headLevel = cb->curP_START_Targ;
                }
                if((s->_prevPhon == _DX_ || Tables_Analog(s->_prevPhon) == _PT_DX_) && s->_curBlockIndex == SpeechRenderer_kF1) {
                    // F1 jumps back as the tap releases
                    headLevel = (last + 2 * cb->curP_START_Targ) / 3;
                    headTime  = 15 / SpeechRenderer_kFrameTime;
                }
                if(s->_prevPhon == _ES_R_ && (s->_curBlockIndex == SpeechRenderer_kF1 || s->_curBlockIndex == SpeechRenderer_kAV)) {
                    // Spanish tap releases over 20 ms, a snap back leaves it inaudible
                    headLevel = last;
                    headTime  = 20 / SpeechRenderer_kFrameTime;
                }
                if(s->_prevPhon == _SIL_ && s->_curPhon == _AX_ && s->_curBlockIndex == SpeechRenderer_kF1) {
                    // a glottal onset opens with a high F1, a low one reads as DH
                    headLevel = cb->curP_START_Targ * 112 / 100;
                    headTime  = 25 / SpeechRenderer_kFrameTime;
                }
                if(s->_prevPhon == _W_ && s->_curBlockIndex == SpeechRenderer_kF2) {
                    // gradual glide release, an abrupt F2 rise is the cue for /l/
                    headTime = 80 / SpeechRenderer_kFrameTime;
                }
                if(s->_prevPhon == _R_ && s->_curBlockIndex == SpeechRenderer_kF3) {
                    // slower F3 rise out of R
                    headTime = 100 / SpeechRenderer_kFrameTime;
                }
                bool flatVowel = s->_curPhon >= Tables_kJapaneseBase && s->_curPhon < Tables_kJapaneseBase + Tables_kJapaneseCoreSize;
                // Portuguese and Spanish vowels are flat too, the nasal glides PT_YN and PT_WN keep their movement
                flatVowel = flatVowel || (s->_curPhon >= _PT_AA_ && s->_curPhon <= _PT_UWN_) || (s->_curPhon >= _ES_AA_ && s->_curPhon <= _ES_UW_);
                // Portuguese vowels still glide fully into and out of j and w, flattening hides glide
                bool flatHead = flatVowel && !(s->_curPhon >= _PT_AA_ && SpeechRenderer_IsGlide(s->_prevPhon));
                bool flatTail = flatVowel && !(s->_curPhon >= _PT_AA_ && SpeechRenderer_IsGlide(s->_nextPhon));
                if(flatHead) {
                    // Japanese and Portuguese vowels start near their target, a long glide in from the consonant sounds like a diphthong
                    headLevel = headLevel + (cb->curP_START_Targ - headLevel) * 3 / 4;
                    if(headTime > 30 / SpeechRenderer_kFrameTime) headTime = 30 / SpeechRenderer_kFrameTime;
                }
                if(headTime > s->_curPhonDur / 2) headTime = s->_curPhonDur / 2;
                int32_t core = s->_vowCoreFrames;
                if(core > s->_curPhonDur - 1) core = s->_curPhonDur - 1;
                if(core < 0) core = 0;
                if(headTime > s->_curPhonDur - core) headTime = s->_curPhonDur - core;
                if(headTime < 0) headTime = 0;
                int32_t room = s->_curPhonDur - headTime - core;
                bool	vcLocus = s->_nextPhon != _SIL_ && (s->_nextPhonFlags & kVowelF) == 0 && Tables_GetForwardRank(s->_nextPhon) == SpeechRenderer_kConsonantR;
                if(vcLocus) {
                    // VC: run the locus transition inside the vowel so it lands before the closure
                    // diphthongs too, else the place cue for "drapes" falls in the silent closure
                    tailLevel = cb->curP_END_Targ + (tailLevel - cb->curP_END_Targ) * SpeechRenderer_kVCLocusPct / 100;
                    if((s->_nextPhonFlags & kLabialF) != 0) {
                        // labial closure lowers every formant, aim at the consonant target itself
                        tailLevel = cb->curP_END_Targ + (cb->nextP_START_Targ - cb->curP_END_Targ) * SpeechRenderer_kVCLabialPct / 100;
                    }
                    tailTime  = MinI(MaxI(tailTime, (int32_t)(SpeechRenderer_kVCTransMs / SpeechRenderer_kFrameTime)), room);
                    if((s->_nextPhonFlags & (kLabialF | kNasalF)) == kLabialF && s->_curBlockIndex == SpeechRenderer_kF2 && cb->curP_END_Targ > 1500) {
                        // front vowels hold F2 until the lips close, an early fall reads as a dark L
                        tailLevel = cb->curP_END_Targ + (tailLevel - cb->curP_END_Targ) * 60 / 100;
                        tailTime  = MinI(tailTime, (int32_t)(20 / SpeechRenderer_kFrameTime));
                    }
                    if((s->_nextPhonFlags & kStopF) != 0 || s->_nextPhon == _M_) {
                        // formants hold until just before a stop or M closure, an early fall reads as a liquid
                        int32_t vcMs = (s->_curBlockIndex == SpeechRenderer_kF1) ? 10 : (s->_curBlockIndex == SpeechRenderer_kF2) ? 30 : 25;
                        tailTime     = MinI(tailTime, vcMs / SpeechRenderer_kFrameTime);
                    }
                    if((s->_nextPhon == _N_ || s->_nextPhon == _NG_) && rawTarg >= SpeechRenderer_kNoValue &&
                       s->_curPhon >= _IY_ && s->_curPhon <= _UR_) {
                        // shorten the vowel tail and hold the target so the F1-nasal/F2-rise glide does not read as a schwa offglide
                        int32_t vcMs = (s->_curBlockIndex == SpeechRenderer_kF1) ? 10 : (s->_curBlockIndex == SpeechRenderer_kF2) ? 30 : 25;
                        tailTime     = MinI(tailTime, vcMs / SpeechRenderer_kFrameTime);
                        tailLevel    = cb->curP_END_Targ + (tailLevel - cb->curP_END_Targ) / 2;
                    }
                    if(s->_nextPhon == _NG_ && s->_curBlockIndex == SpeechRenderer_kF1 && (s->_curPhon == _AH_ || s->_curPhon == _AO_ || s->_curPhon == _AA_)) {
                        // back vowels close gradually, a snap hides the place of the nasal
                        tailLevel = cb->curP_END_Targ + (cb->nextP_START_Targ - cb->curP_END_Targ) * 75 / 100;
                        tailTime  = MinI(s->_curPhonDur / 2, 70 / SpeechRenderer_kFrameTime);
                    } else if(s->_nextPhon == _NG_ && s->_curBlockIndex == SpeechRenderer_kF2 && s->_curPhon == _AE_) {
                        // tongue slides forward through the vowel
                        tailLevel = cb->curP_END_Targ * 118 / 100;
                        tailTime  = MinI(s->_curPhonDur * 3 / 4, 150 / SpeechRenderer_kFrameTime);
                        headTime  = MinI(headTime, s->_curPhonDur - tailTime);
                    }
                    if((s->_nextPhon == _DX_ || Tables_Analog(s->_nextPhon) == _PT_DX_) && s->_curBlockIndex == SpeechRenderer_kF1) {
                        // a tap barely disturbs the vowel, F1 holds until contact
                        tailLevel = cb->curP_END_Targ;
                    }
                    if(s->_curBlockIndex == SpeechRenderer_kF3 && cb->curP_END_Targ < 1800) {
                        // r-coloring holds into the coda, the tongue leaves the retroflex shape late
                        tailLevel = cb->curP_END_Targ + (tailLevel - cb->curP_END_Targ) / 2;
                        tailTime  = MinI(tailTime, (int32_t)(25 / SpeechRenderer_kFrameTime));
                    }
                } else if(rawTarg >= SpeechRenderer_kNoValue) {
                    tailLevel = cb->curP_END_Targ + (cb->nextP_START_Targ - cb->curP_END_Targ) * SpeechRenderer_kVowelDriftPct / 100;
                    tailTime  = room;
                } else {
                    tailTime = 0;
                }
                if(flatTail) {
                    // and move only halfway toward the next sound
                    tailLevel = cb->curP_END_Targ + (tailLevel - cb->curP_END_Targ) / 2;
                }
                if(s->_curPhon >= _PT_AA_ && s->_curPhon <= _PT_UWN_) {
                    // one continuous path from last value through target toward next sound
                    // F1 moves faster than F2/F3 at onset as jaw opens
                    const bool f1 = s->_curBlockIndex == SpeechRenderer_kF1;
                    headLevel     = cb->curP_START_Targ + (last - cb->curP_START_Targ) * (f1 ? 35 : 60) / 100;
                    headTime      = s->_curPhonDur * (f1 ? 20 : 50) / 100;
                    tailTime      = s->_curPhonDur * (f1 ? 40 : 50) / 100;
                    tailLevel     = cb->curP_END_Targ;
                    if(s->_nextPhon != _SIL_) {
                        tailLevel = cb->curP_END_Targ + (cb->nextP_START_Targ - cb->curP_END_Targ) * (f1 ? 60 : 70) / 100;
                    }
                    const bool nasal = s->_curPhon >= _PT_AXN_;
                    if(nasal && (s->_nextPhon == _PT_YN_ || s->_nextPhon == _PT_WN_)) {
                        // nasal vowel glides into its offglide over most of its length
                        tailLevel = cb->nextP_START_Targ;
                        tailTime  = s->_curPhonDur * 80 / 100;
                        headTime  = MinI(headTime, s->_curPhonDur - tailTime);
                    } else if(nasal && f1 && s->_nextPhon != _SIL_ && (s->_nextPhonFlags & kVowelF) == 0) {
                        // before consonant F1 falls as nasal closes
                        tailLevel = cb->curP_END_Targ * 60 / 100;
                        tailTime  = s->_curPhonDur / 2;
                    }
                    if(f1 && (s->_nextPhon == _DX_ || Tables_Analog(s->_nextPhon) == _PT_DX_)) {
                        // tap barely disturbs vowel, F1 holds until contact
                        tailLevel = cb->curP_END_Targ;
                    }
                }
            } else {
                if(headTime > 0) headLevel = last;
                if(s->_curPhon == _R_ && (s->_prevPhonFlags & kStopF) != 0 && s->_curBlockIndex == SpeechRenderer_kF3 && headTime > 20 / SpeechRenderer_kFrameTime) {
                    // the tongue curls during the closure, a slow F3 fall after release reads as a schwa
                    headTime = 20 / SpeechRenderer_kFrameTime;
                }
                if((s->_curPhonFlags & (kLiqGlideF | kNasalF)) != 0 && s->_curPhon != _W_ && (s->_prevPhonFlags & kPlosFricF) != 0 && ((s->_prevPhonFlags & kStopF) == 0 || (s->_curPhonCtrl & kWord_Start) != 0) && headTime > 15 / SpeechRenderer_kFrameTime) {
                    // the tongue is in place when voicing starts, a glide out of the fricative reads as a schwa
                    headTime = 15 / SpeechRenderer_kFrameTime;
                }
                if((s->_curPhon == _DX_ || Tables_Analog(s->_curPhon) == _PT_DX_) && s->_curBlockIndex == SpeechRenderer_kF1 && headTime > 10 / SpeechRenderer_kFrameTime) {
                    // F1 drops with the contact
                    headTime = 10 / SpeechRenderer_kFrameTime;
                }
                if((s->_curPhonFlags & kNasalF) != 0 && ((s->_prevPhonFlags & kVowelF) != 0 || ((s->_prevPhonFlags & kNasalF) != 0 && (s->_curPhonCtrl & kJapaneseMora) == 0)) && headTime > 20 / SpeechRenderer_kFrameTime) {
                    // oral closure is abrupt, a slow F2 glide through the murmur reads as NG
                    headTime = 20 / SpeechRenderer_kFrameTime;
                }
                tailTime = 0;
                if(s->_prevPhon >= _PT_AA_ && s->_prevPhon <= _PT_UWN_ && (s->_curPhonFlags & (kSonorConsonF | kNasalF)) != 0) {
                    // after Portuguese vowel consonant settles quickly since vowel already moved toward it
                    headTime = MinI((int32_t)(10 / SpeechRenderer_kFrameTime), s->_curPhonDur / 2);
                }
                if(s->_nextPhon >= _PT_AA_ && s->_nextPhon <= _PT_UWN_ && (s->_curPhonFlags & kSonorConsonF) != 0 && (s->_curPhonFlags & kNasalF) == 0 && s->_curPhonDur > 2) {
                    // oral sonorants start moving early toward following Portuguese vowel, nasals hold or they read as v
                    tailLevel = cb->curP_END_Targ + (cb->nextP_START_Targ - cb->curP_END_Targ) / 2;
                    tailTime  = MinI((int32_t)(25 / SpeechRenderer_kFrameTime), s->_curPhonDur / 2);
                }
            }
        }

        cb->pullPrev = cb->pullNext = 0.0f;
        if(s->_curBlockIndex >= SpeechRenderer_kF1 && s->_curBlockIndex <= SpeechRenderer_kF3) {
            // each side leans halfway to the other at the join, fading over a fixed time, pulls add [Broad & Clermont 2014]
            if(SpeechRenderer_IsGlideJoin(s->_curPhon, s->_nextPhon)) {
                tailTime     = 0;
                cb->pullNext = 0.5f * (cb->nextP_START_Targ - cb->curP_END_Targ) * powf(s->_pullFade, s->_curPhonDur - 0.5f);
            }
            if(SpeechRenderer_IsGlideJoin(s->_prevPhon, s->_curPhon)) {
                headTime     = 0;
                cb->pullPrev = (s->_controlData[s->_curBlockIndex] - cb->curP_START_Targ - cb->pullNext) * s->_pullFade;
            }
        }

        cb->HEAD_offs = 0;
        cb->HEAD_step = 0;
        if(headTime > 0) {
            cb->HEAD_offs = (headLevel - cb->curP_START_Targ) * (1 << SpeechRenderer_kStepSizeRes); // multiply, the ramp can fall
            if(cb->HEAD_offs != 0) {
                int32_t hs   = (int32_t)(((int64_t)SpeechRenderer_OvX(headTime) * cb->HEAD_offs) / 65536);
                cb->HEAD_step = hs;
                cb->HEAD_offs = hs * headTime;
            }
        }

        // Keep the TAIL start in sync with the (possibly capped) transition length,
        // else the ramp accumulates for more frames than its step is sized for and
        // overshoots badly at high rate, swamping the diphthong's own trajectory.
        cb->TAIL_START_time = s->_curPhonDur - tailTime;
        if(cb->TAIL_START_time < 0) {
            cb->TAIL_START_time = 0;
        }
        cb->TAIL_offs = 0;
        cb->TAIL_step = 0;
        if(tailTime > 0) {
            int32_t ts = (tailLevel - cb->curP_END_Targ) * (1 << SpeechRenderer_kStepSizeRes); // multiply, the ramp can fall
            if(ts != 0) {
                cb->TAIL_step = (int32_t)(((int64_t)SpeechRenderer_OvX(tailTime) * ts) >> 16);
            }
        }
    }

    SpeechRenderer_InsertBurst(s);
}

// Computes the onset transition (_transLevel, _transTime) for the current block.
//
// HeadRules determines how quickly and from what level the formant or amplitude
// rises into the phoneme's steady-state target. Rules are organized by block type
// and adjacent phoneme features.
//
// Frequency blocks (kFreqType):
//   Sonorant onsets glide from the previous formant position. [Lehiste & Peterson 1961]
//   Silence holds the previous tract shape for the full duration.
//   Locus theory provides the C-V onset target. [Delattre et al. 1955]
//   Transition times are scaled by phoneme duration ratio (shorter = faster).
//
// FNZ block: nasal zero shifts when entering or leaving a nasal context.
//
// Bandwidth blocks (kBWType): widen at voicing onset and at pause boundaries.
//
// Amplitude blocks: ramp up from below target to model adduction time.
//   Plosive AV onset timing follows voice-onset-time data. [Lisker & Abramson 1964]
//   Frication AF onset after voiced segments is gradual. [Klatt 1975]
static void SpeechRenderer_HeadRules(SpeechRendererState* s, SpeechRenderer_ControlBlock* cb, int32_t bt) {
    if(bt == SpeechRenderer_kFreqType) {
        if((s->_curPhonFlags & kSonorant1F) != 0) {
            if((s->_curPhonFlags & kLiqGlideF) == 0) {
                // Lehiste & Peterson (1961) Table III: average initial transition durations
                // by consonant place of articulation (onset into vowel or nasal).
                // Labials ~5.1 cs, alveolars ~6.8-7.9 cs, velars ~7.8-8.8 cs.
                if((s->_prevPhonFlags & kLabialF) != 0) {
                    s->_transTime = 55 / SpeechRenderer_kFrameTime;
                } else if((s->_prevPhonFlags & kVelar) != 0) {
                    s->_transTime = 80 / SpeechRenderer_kFrameTime;
                } else if((s->_prevPhonFlags & (kAlveolarF | kDentalF)) != 0) {
                    s->_transTime = 70 / SpeechRenderer_kFrameTime;
                } else {
                    s->_transTime = 45 / SpeechRenderer_kFrameTime;
                }
                if((s->_prevPhonFlags & kLiqGlideF) != 0) {
                    // Liquid-to-sonorant: start halfway between liquid endpoint and midpoint
                    s->_transLevel = (cb->prevP_END_Targ + s->_transLevel) >> 1;
                    if((s->_prevPhon == _L_ || s->_prevPhon == _EL_ || s->_prevPhon == _LX_) && s->_curBlockIndex == SpeechRenderer_kF1) {
                        // Dark-L raises F1 noticeably at the following vowel onset
                        s->_transLevel += 80;
                    } else if(s->_prevPhon == _R_ && s->_curBlockIndex != SpeechRenderer_kF1) {
                        s->_transTime = 70 / SpeechRenderer_kFrameTime;
                    }
                } else if(s->_curPhon == _HH_) {
                    // HH is voiceless and inherits the previous tract shape
                    s->_transLevel = (cb->prevP_END_Targ + s->_transLevel) >> 1;
                }
            } else {
                // Liquids and glides glide gently from the previous formant position
                s->_transLevel = (cb->prevP_END_Targ + s->_transLevel) >> 1;
                s->_transTime  = (s->_curPhon == _L_ || s->_curPhon == _EL_ || s->_curPhon == _LX_) ? 50 / SpeechRenderer_kFrameTime : 32 / SpeechRenderer_kFrameTime;
            }
        }

        if(s->_curPhon == _SIL_) {
            // Silence: no vocal tract so hold the previous formant for the full duration
            s->_transLevel = cb->prevP_END_Targ;
            s->_transTime  = s->_curPhonDur;
        } else {
            // Apply C-V locus (consonant on left transitions into this phoneme)
            // and V-C locus (this phoneme as vowel transitioning into a consonant on left)
            SpeechRenderer_GetLocus(s, s->_curPhonBufIndex - 1, s->_curPhonBufIndex, SpeechRenderer_C_V_type);
            SpeechRenderer_GetLocus(s, s->_curPhonBufIndex, s->_curPhonBufIndex - 1, SpeechRenderer_V_C_type);
            if((s->_prevPhonFlags & kStopF) != 0 && (s->_prevPhonFlags & kVoicedF) == 0 && s->_curBlockIndex == SpeechRenderer_kF1) {
                // Aspirated release after a voiceless stop briefly raises F1
                // [Lisker & Abramson 1964]
                s->_transLevel += 100;
            }
            if((s->_curPhonFlags & kPlosFricF) != 0) {
                s->_transTime = (s->_curBlockIndex == SpeechRenderer_kF1) ? 20 / SpeechRenderer_kFrameTime : 30 / SpeechRenderer_kFrameTime;
                if((s->_curPhonFlags & kStopF) != 0) {
                    // Stop closure holds the tract frozen for the full duration
                    s->_transTime = s->_curPhonDur;
                    if((s->_prevPhonFlags & kSonorant1F) != 0) {
                        // shorter closure transition after a sonorant
                        s->_transTime = 30 / SpeechRenderer_kFrameTime;
                    }
                }
            }
            if((s->_curPhonFlags & kNasalF) != 0) {
                // F1 couples to the nasal cavity instantly (velum opens abruptly);
                // F2/F3 require the full phoneme duration to reach nasal resonance position
                s->_transTime = (s->_curBlockIndex == SpeechRenderer_kF1) ? 0 : s->_curPhonDur;
                if((s->_curPhon == _N_ || s->_curPhon == _EN_) && Tables_GetBackwardRank(s->_prevPhon) == SpeechRenderer_kFrontR) {
                    // Front-vowel context shifts N/EN onset F2 and F3 downward
                    if(s->_curBlockIndex == SpeechRenderer_kF2) {
                        s->_transLevel -= (s->_prevPhonFlags & kYGlideEndF) != 0 ? 200 : 100;
                    } else if(s->_curBlockIndex == SpeechRenderer_kF3) {
                        s->_transLevel -= 100;
                    }
                } else if(s->_curPhon == _M_ && s->_curBlockIndex == SpeechRenderer_kF2 && (s->_prevPhonFlags & kYGlideEndF) != 0) {
                    s->_transLevel -= 150;
                }
            }
        }

        if((s->_curPhonFlags & kPlosFricF) == 0 && Tables_GetBackwardRank(s->_prevPhon) != SpeechRenderer_kConsonantR && s->_transTime > 0) {
            // Scale transition time by duration ratio: shorter vowels have faster
            // formant transitions because there is less time to reach the target.
            s->_transTime = 1 + (int32_t)((s->_curPhonPctOfMaxDur1 * s->_transTime) >> 16);
        }
    } else if(bt == SpeechRenderer_kFNZType) {
        if((s->_prevPhonFlags & kNasalF) != 0 && (s->_curPhonFlags & kNasalF) == 0) {
            // Coming from a nasal: FNZ starts halfway between nasal base and target
            s->_transLevel = (kNasalPoleHz + kNasalZeroHz) / 2;
            s->_transTime  = 80 / SpeechRenderer_kFrameTime;
        }
        if((s->_curPhonFlags & kNasalF) != 0) {
            s->_transLevel = kNasalZeroHz;
        }
    } else if(bt == SpeechRenderer_kBWType) {
        // Bandwidths widen at voicing onset because the folds are not yet fully
        // adducted; BW1 widens more than BW2 since F1 is most sensitive to
        // glottal adduction state
        if((s->_curPhonFlags & kVoicedF) != 0) {
            if((s->_prevPhonFlags & kVoicedF) == 0 && s->_curBlockIndex == SpeechRenderer_kBW1) {
                s->_transTime  = 50 / SpeechRenderer_kFrameTime;
                s->_transLevel = (s->_cb[SpeechRenderer_kF1].curP_START_Targ >> 3) + cb->curP_START_Targ;
            } else {
                s->_transTime = 40 / SpeechRenderer_kFrameTime;
            }
        } else {
            s->_transTime = 20 / SpeechRenderer_kFrameTime;
        }

        if(s->_prevPhon == _SIL_) {
            s->_transLevel = (SpeechRenderer_kBW3 - bt) * 50 + cb->curP_START_Targ;
            s->_transTime  = 50 / SpeechRenderer_kFrameTime;
        } else if(s->_curPhon == _SIL_) {
            s->_transLevel = (SpeechRenderer_kBW3 - bt) * 50 + cb->prevP_END_Targ;
            if((s->_prev2PhonFlags & kVoicedF) == 0 && (s->_prevPhonCtrl & kPlosive_Release) != 0 && s->_curBlockIndex == SpeechRenderer_kBW1) {
                s->_transLevel = 250;
            }
            s->_transTime = 50 / SpeechRenderer_kFrameTime;
        }
        if((s->_prevPhonFlags & kNasalF) != 0) {
            // After a nasal, BW1 needs extra widening time because the velum is still
            // partially open at the start of the following oral phoneme
            s->_transLevel = cb->curP_START_Targ;
            if(s->_curBlockIndex == SpeechRenderer_kBW2 && (s->_prevPhon == _N_ || s->_prevPhon == _EN_) && Tables_GetForwardRank(s->_curPhon) != SpeechRenderer_kFrontR) {
                s->_transLevel += 60;
                s->_transTime = 60 / SpeechRenderer_kFrameTime;
            } else if(s->_curBlockIndex == SpeechRenderer_kBW1) {
                s->_transLevel += 70;
                s->_transTime = 100 / SpeechRenderer_kFrameTime;
            }
        }
        if((s->_curPhonFlags & kNasalF) != 0) {
            // Nasal bandwidth is set directly by the target; no onset ramp needed
            s->_transTime = 0;
        }
    } else {
        // Amplitude blocks: ramp from slightly below target to model finite adduction time
        int32_t ampT = cb->curP_START_Targ - 10;
        if(s->_transLevel < ampT || (s->_prevPhonFlags & kStopF) != 0 || s->_prevPhon == _JH_) {
            s->_transLevel = ampT;
            if((s->_curPhonFlags & kPlosFricF) == 0) {
                s->_transTime = 20 / SpeechRenderer_kFrameTime;
            }
            if(s->_curBlockIndex == SpeechRenderer_kAV) {
                if(s->_prevPhon == _SIL_ && (s->_curPhonFlags & kVoicedF) != 0) {
                    // Voiced onset from silence: slow ramp models gradual fold adduction
                    s->_transLevel -= 8;
                    s->_transTime = 45 / SpeechRenderer_kFrameTime;
                }
                if((s->_prevPhonFlags & kPlosFricF) != 0) {
                    s->_transLevel = ampT + 6;
                }
                if((s->_prevPhonFlags & kStopF) != 0) {
                    s->_transLevel = cb->curP_START_Targ - 5;
                }
            }
        }
        if((s->_curPhonFlags & kVoicedF) != 0 && (s->_prevPhonFlags & kNasalF) != 0) {
            // Vowel after a nasal: voicing was already running, no AV ramp needed
            s->_transTime = 0;
        }
        if((s->_prevPhonFlags & kVoicedF) != 0 && (s->_curPhonFlags & kNasalF) != 0 && s->_curBlockIndex == SpeechRenderer_kAV) {
            // Entering a nasal from a voiced segment: velum coupling is immediate
            s->_transTime = 0;
        }
        if(s->_curBlockIndex == SpeechRenderer_kAV && s->_curPhon >= _ES_AA_ && s->_curPhon <= _ES_UW_ && (s->_prevPhonFlags & kVoicedF) == 0 && s->_prevPhon != _SIL_) {
            // Spanish vowel after a voiceless consonant ramps its voicing in, a full-level onset jumps
            s->_transLevel = cb->curP_START_Targ - 24;
            s->_transTime  = 30 / SpeechRenderer_kFrameTime;
        }
        if(s->_curBlockIndex == SpeechRenderer_kAV && (s->_curPhonFlags & kVowelF) != 0 && (s->_curPhonCtrl & kWord_Start) != 0) {
            // word-initial vowel: glottal attack at full level, a rising onset reads as DH
            s->_transTime = 0;
        }
        ampT = cb->prevP_END_Targ - 10;
        if(s->_transLevel < ampT) {
            s->_transLevel = ampT - 3;
            if(s->_curPhon == _SIL_) {
                s->_transTime = 70 / SpeechRenderer_kFrameTime;
            }
        }
        // no head ramp, release steps straight from closure to full
        if(s->_curBlockIndex >= SpeechRenderer_kAp2 && (s->_curPhonFlags & kAffricateF) != 0) {
            s->_transTime  = 0;
            s->_transLevel = cb->curP_START_Targ;
        }
        if(s->_curBlockIndex == SpeechRenderer_kAV && (s->_curPhonFlags & kPlosiveF) != 0) {
            // Plosive AV onset is brief to reach the closure voicing state quickly
            // [Lisker & Abramson 1964]
            s->_transTime = 10 / SpeechRenderer_kFrameTime;
            if((s->_curPhonFlags & kStopF) != 0 && (s->_prevPhonFlags & kSonorant1F) != 0) {
                // voicing carries into the closure after a sonorant
                s->_transLevel = cb->prevP_END_Targ;
                s->_transTime  = ((s->_curPhonFlags & kVoicedF) != 0 ? 30 : 25) / SpeechRenderer_kFrameTime;
                if((s->_curPhonCtrl & kWord_Start) != 0) {
                    // voicing dies quickly at a word juncture, so the closure gap marks the boundary
                    s->_transTime = ((s->_curPhonFlags & kVoicedF) != 0 ? 20 : 10) / SpeechRenderer_kFrameTime;
                }
            }
        }
        if(s->_curBlockIndex == SpeechRenderer_kAF) {
            if(s->_curPhon == _SIL_ || s->_curPhon == _F_ || s->_curPhon == _TH_ || s->_curPhon == _S_ || s->_curPhon == _SH_) {
                if((s->_prevPhonFlags & kVoicedF) != 0 && (s->_prevPhonFlags & kPlosFricF) == 0) {
                    // Frication onset after a voiced sonorant ramps gradually so that
                    // devoicing is not abrupt. [Klatt 1975]
                    // a short exhale into a pause too short to inhale in
                    if(s->_curPhon == _SIL_) {
                        s->_transTime  = (SpeechRenderer_IsBreathPause(s->_curPhonDur) ? 80 : 40) / SpeechRenderer_kFrameTime;
                        s->_transLevel = 52;
                    } else {
                        s->_transTime  = 45 / SpeechRenderer_kFrameTime;
                        s->_transLevel = 48;
                    }
                }
            }
        }
        bool vlFric = (s->_curPhonFlags & (kPlosFricF | kStopF | kVoicedF)) == kPlosFricF;
        if(s->_curBlockIndex == SpeechRenderer_kAV && vlFric && (s->_prevPhonFlags & kVoicedF) != 0) {
            // folds abduct at frication onset, so voicing dies within the first frames
            s->_transTime = 10 / SpeechRenderer_kFrameTime;
        }
        bool prevVlFric = (s->_prevPhonFlags & (kPlosFricF | kStopF | kVoicedF)) == kPlosFricF;
        if(s->_curBlockIndex >= SpeechRenderer_kAF && prevVlFric && (s->_curPhonFlags & kSonorant1F) != 0) {
            // frication ends before voicing takes over
            s->_transTime = 10 / SpeechRenderer_kFrameTime;
        }
    }

    if(s->_transTime > s->_curPhonDur) {
        s->_transTime = s->_curPhonDur;
    }
    if(s->_transTime > 130 / SpeechRenderer_kFrameTime) {
        s->_transTime = 130 / SpeechRenderer_kFrameTime;
    }
    if(s->_transTime < 0) {
        s->_transTime = 0;
    }
}

// Computes the offset transition (_transLevel, _transTime) for the current block.
//
// TailRules mirrors HeadRules but looks ahead at _nextPhon rather than back at
// _prevPhon. The TAIL envelope governs how the formant or amplitude leaves its
// steady-state value toward the onset of the following phoneme.
//
// Frequency blocks: locus theory provides the V-C departure target.
//   [Delattre et al. 1955], [Liberman et al. 1954]
//   Transition times are scaled by a slightly tighter duration ratio so that
//   offset transitions are a little shorter than onset ones.
//
// Amplitude blocks: plosive and affricate AV tail timing follows VOT conventions.
//   [Lisker & Abramson 1964], [Klatt 1975]
static void SpeechRenderer_TailRules(SpeechRendererState* s, SpeechRenderer_ControlBlock* cb, int32_t bt) {
    if(bt == SpeechRenderer_kFreqType) {
        if((s->_curPhonFlags & kSonorant1F) != 0) {
            // Lehiste & Peterson (1961) Table III: offset transition durations by
            // following consonant place of articulation.
            if((s->_nextPhonFlags & kLabialF) != 0) {
                s->_transTime = 55 / SpeechRenderer_kFrameTime;
            } else if((s->_nextPhonFlags & kVelar) != 0) {
                s->_transTime = 80 / SpeechRenderer_kFrameTime;
            } else if((s->_nextPhonFlags & (kAlveolarF | kDentalF)) != 0) {
                s->_transTime = 70 / SpeechRenderer_kFrameTime;
            } else {
                s->_transTime = 45 / SpeechRenderer_kFrameTime;
            }
            if((s->_curPhonFlags & kLiqGlideF) == 0) {
                if((s->_nextPhonFlags & kLiqGlideF) != 0) {
                    if(s->_curBlockIndex == SpeechRenderer_kF3) {
                        s->_transTime = 60 / SpeechRenderer_kFrameTime;
                    }
                    s->_transLevel = (cb->curP_END_Targ + s->_transLevel) >> 1;
                } else if(s->_nextPhon == _HH_) {
                    s->_transLevel = (cb->curP_END_Targ + s->_transLevel) >> 1;
                }
            } else {
                if((s->_nextPhonFlags & kLiqGlideF) == 0) {
                    s->_transLevel = (cb->curP_END_Targ + s->_transLevel) >> 1;
                    s->_transTime  = (s->_curPhon == _L_ || s->_curPhon == _EL_ || s->_curPhon == _LX_) ? 40 / SpeechRenderer_kFrameTime : 20 / SpeechRenderer_kFrameTime;
                } else {
                    s->_transLevel = (cb->curP_END_Targ + s->_transLevel) >> 1;
                    s->_transTime  = 40 / SpeechRenderer_kFrameTime;
                }
            }
        }

        if(s->_nextPhon == _SIL_) {
            s->_transTime = 0;
        } else {
            // Apply V-C locus (next consonant) and C-V locus (this phoneme as consonant)
            SpeechRenderer_GetLocus(s, s->_curPhonBufIndex + 1, s->_curPhonBufIndex, SpeechRenderer_V_C_type);
            SpeechRenderer_GetLocus(s, s->_curPhonBufIndex, s->_curPhonBufIndex + 1, SpeechRenderer_C_V_type);
            if((s->_curPhonFlags & kPlosFricF) != 0) {
                s->_transTime = (s->_curBlockIndex == SpeechRenderer_kF1) ? 20 / SpeechRenderer_kFrameTime : 30 / SpeechRenderer_kFrameTime;
                if((s->_curPhonFlags & kStopF) != 0) {
                    s->_transTime = s->_curPhonDur;
                    if((s->_curPhonFlags & kVoicedF) == 0 && s->_curBlockIndex == SpeechRenderer_kF1) {
                        s->_transLevel += 100;
                    }
                }
            }
            if((s->_curPhonFlags & kNasalF) != 0) {
                s->_transTime = (s->_curBlockIndex == SpeechRenderer_kF1) ? 0 : s->_curPhonDur;
                if((s->_curPhon == _N_ || s->_curPhon == _EN_) && Tables_GetForwardRank(s->_nextPhon) == SpeechRenderer_kFrontR) {
                    if(s->_curBlockIndex == SpeechRenderer_kF2) {
                        s->_transLevel -= 100;
                        if((s->_nextPhonFlags & kYGlideStartF) != 0) {
                            s->_transLevel -= 100;
                        }
                    } else if(s->_curBlockIndex == SpeechRenderer_kF3) {
                        s->_transLevel -= 100;
                    }
                } else if(s->_curPhon == _M_ && s->_curBlockIndex == SpeechRenderer_kF2 && (s->_nextPhonFlags & kYGlideStartF) != 0) {
                    s->_transLevel -= 150;
                }
            }
        }

        if((s->_curPhonFlags & kPlosFricF) == 0 && Tables_GetForwardRank(s->_nextPhon) != SpeechRenderer_kConsonantR && s->_transTime > 0) {
            s->_transTime = 1 + (int32_t)((s->_curPhonPctOfMaxDur2 * s->_transTime) >> 16);
        }
    } else if(bt == SpeechRenderer_kFNZType) {
        if((s->_nextPhonFlags & kNasalF) != 0 && (s->_curPhonFlags & kNasalF) == 0) {
            s->_transLevel = kNasalZeroHz;
            s->_transTime  = 80 / SpeechRenderer_kFrameTime;
        }
    } else if(bt == SpeechRenderer_kBWType) {
        if((s->_curPhonFlags & kVoicedF) != 0) {
            s->_transTime = 40 / SpeechRenderer_kFrameTime;
            if((s->_nextPhonFlags & kVoicedF) == 0 && s->_curBlockIndex == SpeechRenderer_kBW1) {
                s->_transTime  = 50 / SpeechRenderer_kFrameTime;
                s->_transLevel = (s->_cb[SpeechRenderer_kF1].curP_START_Targ >> 3) + cb->curP_END_Targ;
            }
        } else {
            s->_transTime = 20 / SpeechRenderer_kFrameTime;
        }
        if(s->_nextPhon == _SIL_) {
            // glottis only opens into a breath pause, widening otherwise reads as a nasal
            s->_transLevel = (SpeechRenderer_IsBreathPause(s->_nextPhonDur) ? (SpeechRenderer_kBW3 - bt) * 50 : 0) + cb->curP_END_Targ;
            s->_transTime  = 50 / SpeechRenderer_kFrameTime;
        } else if(s->_curPhon == _SIL_) {
            s->_transLevel = (SpeechRenderer_kBW3 - bt) * 50 + cb->nextP_START_Targ;
            s->_transTime  = 50 / SpeechRenderer_kFrameTime;
        }
        if((s->_nextPhonFlags & kNasalF) != 0) {
            s->_transLevel = cb->curP_END_Targ;
            if(s->_curBlockIndex == SpeechRenderer_kBW2 && (s->_nextPhon == _N_ || s->_nextPhon == _EN_) && Tables_GetForwardRank(s->_curPhon) != SpeechRenderer_kFrontR) {
                s->_transLevel += 60;
                s->_transTime = 60 / SpeechRenderer_kFrameTime;
            } else if(s->_curBlockIndex == SpeechRenderer_kBW1) {
                s->_transLevel += 100;
                s->_transTime = 100 / SpeechRenderer_kFrameTime;
            }
        }
        if((s->_curPhonFlags & kNasalF) != 0) {
            s->_transTime = 0;
        }
    } else {
        int32_t ampT = cb->nextP_START_Targ - 10;
        if(s->_transLevel < ampT) {
            s->_transLevel = ampT;
            if(s->_curPhon == _SIL_) {
                s->_transTime = 70 / SpeechRenderer_kFrameTime;
            }
        }

        bool gotoEnd = false;
        if(s->_curBlockIndex == SpeechRenderer_kAV && s->_transLevel < cb->nextP_START_Targ) {
            if(s->_curPhon != _V_ && s->_curPhon != _DH_ && s->_curPhon != _JH_ && s->_curPhon != _ZH_ && s->_curPhon != _Z_) {
                s->_transTime = 0;
                if((s->_curPhonFlags & (kStopF | kAffricateF)) != 0) {
                    if((s->_curPhonFlags & kVoicedF) != 0) {
                        s->_transLevel = cb->curP_END_Targ - 3;
                        s->_transTime  = 45 / SpeechRenderer_kFrameTime;
                    } else {
                        s->_transTime = 0;
                    }
                    gotoEnd = true;
                }
            }
        }

        if(!gotoEnd) {
            if((s->_curPhonFlags & kVoicedF) != 0 && (s->_nextPhonFlags & kNasalF) != 0) {
                s->_transTime = 0;
            }
            if((s->_curPhonFlags & kNasalF) != 0) {
                bool nextVoicedNonStop = (s->_nextPhonFlags & kVoicedF) != 0 && (s->_curPhonFlags & kPlosFricF) == 0 && (s->_nextPhonCtrl & kPlosive_Release) == 0;
                s->_transTime	       = nextVoicedNonStop ? 0 : 40 / SpeechRenderer_kFrameTime;
            }
            ampT = cb->curP_END_Targ - 10;
            if((s->_curPhonFlags & kPlosiveF) != 0) {
                s->_transTime = 15 / SpeechRenderer_kFrameTime;
                if((s->_curPhonFlags & kStopF) != 0 || s->_curPhon == _DX_ || Tables_Analog(s->_curPhon) == _PT_DX_ || s->_curPhon == _QX_ || s->_curPhon == _DD_) {
                    ampT = cb->curP_END_Targ;
                }
            }
            if(s->_transLevel < ampT) {
                s->_transLevel = ampT - 3;
                s->_transTime  = 20 / SpeechRenderer_kFrameTime;
            }
            if(s->_curBlockIndex == SpeechRenderer_kAV) {
                if(s->_transLevel < ampT || (ampT > 0 && (s->_nextPhonCtrl & kPlosive_Release) != 0)) {
                    s->_transLevel = ampT + 3;
                    if(s->_nextPhon == _SIL_ || (s->_nextPhonCtrl & kPlosive_Release) != 0) {
                        s->_transTime = 75 / SpeechRenderer_kFrameTime;
                    }
                    if(s->_nextPhon == _SIL_ && (s->_curPhon == _LX_ || s->_curPhon == _EL_)) {
                        s->_transTime = s->_curPhonDur;
                    }
                }
            }
            if(s->_nextPhon >= _P_) {
                if((s->_curPhonFlags & kNasalF) == 0 || s->_curBlockIndex != SpeechRenderer_kAV) {
                    s->_transTime = 0;
                }
            }
            if(s->_curBlockIndex == SpeechRenderer_kAF) {
                if(s->_curPhon == _F_ || s->_curPhon == _TH_ || s->_curPhon == _S_ || s->_curPhon == _SH_) {
                    if((s->_nextPhonFlags & kVoicedF) != 0 && (s->_nextPhonFlags & kPlosFricF) == 0) {
                        // Frication offset into a voiced sonorant ramps down gradually
                        // [Klatt 1975]
                        s->_transTime  = 40 / SpeechRenderer_kFrameTime;
                        s->_transLevel = 52;
                    }
                }
                if((s->_curPhonFlags & kVowelF) != 0 && s->_nextPhon == _SIL_ && SpeechRenderer_IsBreathPause(s->_nextPhonDur)) {
                    s->_transTime  = 130 / SpeechRenderer_kFrameTime;
                    s->_transLevel = 52;
                }
            }
        }
    }

    if(s->_transTime > s->_curPhonDur) {
        s->_transTime = s->_curPhonDur;
    }
    if(s->_transTime > 130 / SpeechRenderer_kFrameTime) {
        s->_transTime = 130 / SpeechRenderer_kFrameTime;
    }
    s->_cb[s->_curBlockIndex].TAIL_START_time = s->_curPhonDur - s->_transTime;
    if(s->_transTime < 0) {
        s->_transTime = 0;
    }
}
