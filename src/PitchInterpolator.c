#include "../include/PitchInterpolator.h"
#include "../include/Tables.h"
#include "../include/stb_ds.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define PitchInterpolator_kFrameTime  ((int32_t)5)
#define PitchInterpolator_kPct	      ((int32_t)655)
#define PitchInterpolator_k100percent ((int32_t)0x10000)
// accent pulse length window, Japanese accents last as long as the high moras
#define PitchInterpolator_kMinAccentPulseFrames ((int32_t)9)
#define PitchInterpolator_kMaxAccentPulseFrames ((int32_t)52)

// Japanese accents rise before first high mora and fall after last
#define PitchInterpolator_kJapaneseAccentHang ((int32_t)24)
static const double PitchInterpolator_kJapaneseAccentScale = 1.6;
static const double PitchInterpolator_kJapanesePhraseScale = 0.3;

// phrase filter rise time, 65 frames = 325 ms (alpha ~3.1/s), in the range fitted to English read speech, the TGSpeechBox default of 39 frames made the phrase hump peak and decay too early.
#define PitchInterpolator_kPhraseLenFrames ((int32_t)65)

// yes/no question nuclear accent scale
static const double PitchInterpolator_kQuestionNuclearScale = 0.4;
// Spanish marks stress mostly by pitch, prenuclear peaks are larger and the nuclear accent is low
static const double PitchInterpolator_kSpanishHeadScale	   = 1.8;
static const double PitchInterpolator_kSpanishNuclearScale = 0.3;

// level drop per continuation clause (after a comma), pitch units ~1.1 semitones at the default range, capped at two clauses.
#define PitchInterpolator_kContinuationClauseLevel ((int32_t)-24)

// clause start deaccenting, scale early accents by (1 - scale*humpFrac) where humpFrac tracks the phrase hump, so the first word doesn't stack
// phrase lift + accent into a near octave spike.
static const double PitchInterpolator_kPhraseStartAccentScale = 0.70;
#define PitchInterpolator_kPhraseHumpFrames (2 * FujisakiPitchModel_kDefaultPhraseLenFrames) // 78 = ~390 ms

// Pitch units per neper: 256/ln(2) ~= 369.3 (256 units/octave)
static const double PitchInterpolator_kPitchUnitsPerNeper = 369.3246;

static const double PitchInterpolator_kUnitsPerSemitone = 256.0 / 12.0 / 1.2; // range 120 gives table size
#define PitchInterpolator_kPullLead    ((int32_t)3)			      // frames the output smoother lags
#define PitchInterpolator_kCommandLead ((int32_t)9)			      // smoother plus level filter

// std::max and std::min order, so NaN handling matches
static inline double PitchInterpolator_MaxD(double a, double b) {
    return (a < b) ? b : a;
}
static inline double PitchInterpolator_MinD(double a, double b) {
    return (b < a) ? b : a;
}
static inline int32_t PitchInterpolator_MaxI32(int32_t a, int32_t b) {
    return (a < b) ? b : a;
}
static inline int32_t PitchInterpolator_MinI32(int32_t a, int32_t b) {
    return (b < a) ? b : a;
}

// stb_ds array of n zeroed int32
static void PitchInterpolator_AssignI32(int32_t** a, size_t n) {
    arrsetlen(*a, n);
    if(n > 0 && *a) {
        memset(*a, 0, n * sizeof(int32_t));
    }
}

static void PitchInterpolator_FirePitchEvents(PitchInterpolatorState* s);
static int32_t PitchInterpolator_ComputeIntonationOffset(PitchInterpolatorState* s, int32_t userPitch);
static void PitchInterpolator_FireAccentEvent(PitchInterpolatorState* s, int16_t flags, int32_t durationFrames);
static void PitchInterpolator_BuildFujiProsody(PitchInterpolatorState* s);
static void PitchInterpolator_BuildCommands(PitchInterpolatorState* s, const double* standing);
static double PitchInterpolator_CommandAt(const PitchInterpolatorState* s, int32_t frame);
static double PitchInterpolator_PullAt(const PitchInterpolatorState* s, int32_t frame);
static void PitchInterpolator_RestorePitchState(PitchInterpolatorState* s);
static void PitchInterpolator_FirePhraseCommand(PitchInterpolatorState* s);
static void PitchInterpolator_Interpolate_Pitch(PitchInterpolatorState* s);

void PitchInterpolator_Init(PitchInterpolatorState* s, const ClausePlan* plan) {
    memset(s, 0, sizeof(*s));
    s->_plan = plan;
    FujisakiPitchModel_Init(&s->_fuji);
    const PitchState* ps = &plan->Pitch;

    s->_nextPitchBufTime = ps->NextPitchBufTime;
    s->_pitchBufOutIndex = ps->PitchBufOutIndex;
    s->_curPitchBufTime  = ps->CurPitchBufTime;

    s->_phonIndexTarg	 = ps->PhonIndexTarg;
    s->_timeIntoPhonTarg = ps->TimeIntoPhonTarg;
    s->_curPhonDurCc	 = ps->CurPhonDurCc;
    s->_phonDurDelay	 = ps->PhonDurDelay;

    s->_uvPhonPitchTarg	 = 0;
    s->_phonPitchOffset1 = ps->PhonPitchOffset1;

    s->_baselineStartOffset = ps->BaselineStartOffset;
    s->_baselineEndOffset   = ps->BaselineEndOffset;
    s->_downRampOffset	    = ps->DownRampOffset;
    s->_downRampStep	    = ps->DownRampStep;
    arrsetlen(s->_rampSteps, PitchState_kNumRampSteps);
    memcpy(s->_rampSteps, ps->RampSteps, PitchState_kNumRampSteps * sizeof(*s->_rampSteps));
    s->_curRamp = ps->CurRamp;

    s->_vpIntonation	= ps->VpIntonation;
    s->_vpPitchRange	= ps->VpPitchRange;
    s->_vpBaselinePitch = ps->VpBaselinePitch;

    s->_vibratoDepth1 = ps->VibratoDepth1;
    s->_vibratoDepth2 = ps->VibratoDepth2;
    s->_vibratoFreq   = ps->VibratoFreq;
    s->_vibNoteFreq   = s->_vibratoFreq;
    s->_vibratoPhase1 = ps->VibratoPhase1;

    s->_singing		  = ps->Singing != 0;
    s->_hzGlide		  = ps->HzGlide != 0;
    s->_musicalNoteActive = ps->MusicalNoteActive != 0;
    s->_portamentoAccum	  = ps->PortamentoAccum;
    s->_portamentoStep	  = ps->PortamentoStep;
    s->_newPortaTarget	  = ps->NewPortaTarget != 0;
    s->_newSentence	  = ps->NewSentence != 0;
    s->_speechRate	  = ps->SpeechRate;

    s->_voiceNaturalPitch = ps->VpBaselinePitch;

    // Fujisaki model knobs
    s->_vpFujiPhraseAmp		 = ps->FujisakiPhraseAmpQ16;
    s->_vpFujiPrimaryAccentAmp	 = ps->FujisakiPrimaryAccentAmpQ16;
    s->_vpFujiSecondaryAccentAmp = ps->FujisakiSecondaryAccentAmpQ16;
    s->_vpFujiEmphaticAccentAmp	 = ps->FujisakiEmphaticAccentAmpQ16;
    s->_vpFujiMonoAccentDurScale = (double)ps->FujisakiMonoAccentDurScalePct / 100.0;
    VoiceData base;
    VoiceData_Init(&base);
    s->_headScale      = (double)ps->FujisakiHeadAccentAmpQ16 / base.FujisakiHeadAccentAmpQ16;
    s->_nuclearScale   = (double)ps->FujisakiPrimaryAccentAmpQ16 / base.FujisakiPrimaryAccentAmpQ16;
    s->_finalFallScale = (double)ps->FujisakiFinalDropPct / base.FujisakiFinalDropPct;
    s->_moraFallPitch  = 0;

    // clauses after a comma sit lower carrying declination across the sentence instead of recentering each clause on the same mean
    s->_clauseLevel = PitchInterpolator_kContinuationClauseLevel * PitchInterpolator_MinI32((int32_t)ps->ClauseInSentence, 2);

    FujisakiPitchModel_Reset(&s->_fuji);
    s->_punctSmooth	= 0;
    s->_f0Smooth	= 0;
    s->_f0SmoothPrime	= true;
    s->_clauseFrame	= 0;
    s->_phraseFireFrame = 0;

    s->_controlF0	   = 0;
    s->_curPhonCtrlSinging = 0;
    s->_dbgFujiExcursion   = 0;
    s->_dbgPhraseResp	   = 0;
    s->_dbgAccentResp	   = 0;
    s->_dbgBaselineOffset  = 0;
    s->_dbgTotalOffset	   = 0;
    s->_punctOffset	   = 0;
    s->_fujiMeanOffset	   = 0;

    PitchInterpolator_BuildFujiProsody(s);

    // Fire the clause-start phrase command
    PitchInterpolator_FirePhraseCommand(s);
}

void PitchInterpolator_Free(PitchInterpolatorState* s) {
    arrfree(s->_rampSteps);
    arrfree(s->_wordNuclei);
    arrfree(s->_phonStartFrame);
    arrfree(s->_commands);
    arrfree(s->_pulls);
}

// fires the clause phrase command
static void PitchInterpolator_FirePhraseCommand(PitchInterpolatorState* s) {
    double amp = (double)s->_vpFujiPhraseAmp / PitchInterpolator_k100percent;
    if(s->_japanese) amp *= PitchInterpolator_kJapanesePhraseScale;
    FujisakiPitchModel_Phrase(&s->_fuji, amp, PitchInterpolator_kPhraseLenFrames);
}

int16_t PitchInterpolator_Step(PitchInterpolatorState* s) {
    PitchInterpolator_Interpolate_Pitch(s);
    return (int16_t)s->_controlF0;
}

static int32_t PitchInterpolator_HzToPitch(int32_t hz) {
    if(hz <= 0) {
        return 0;
    }
    int32_t freq, fk;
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

    int32_t ratio = ((freq - 400) * 2621) >> 11;
    if(ratio < 0) {
        ratio = 0;
    }
    if(ratio >= Tables_kLogarithmBase2TableLength) {
        ratio = Tables_kLogarithmBase2TableLength - 1;
    }
    return Tables_LogarithmBase2Table[ratio] + fk;
}

static int16_t PitchInterpolator_GetPhon(const PitchInterpolatorState* s, int32_t index) {
    if(index >= 0 && index < s->_plan->PhonBufInIndex) {
        return s->_plan->PhonBuf[index];
    }
    return _SIL_;
}

static int64_t PitchInterpolator_GetPhonCtrl(const PitchInterpolatorState* s, int32_t index) {
    if(index >= 0 && index < s->_plan->PhonBufInIndex) {
        return s->_plan->PhonCtrlBuf[index];
    }
    return 0;
}

static int16_t PitchInterpolator_GetNote(const PitchInterpolatorState* s, int32_t index) {
    if(index >= 0 && index < s->_plan->PhonBufInIndex) {
        return s->_plan->UserNoteBuf[index];
    }
    return 0;
}

// Singers time note changes in phase with vibrato, loosely (Prame 1994, citing Sundberg 1979), and the
// pitch heard on a short tone follows its final phase (d'Alessandro and Castellengo 1994). A note enters
// 45 deg past its mean toward the step in and aims to leave at 350 deg toward the next note.
static void PitchInterpolator_LockVibrato(PitchInterpolatorState* s, int32_t phonIndex, int32_t pitch) {
    int32_t frames = 0, k = phonIndex;
    do {
        frames += s->_plan->DurBuf[k++];
    } while(k < s->_plan->PhonBufInIndex && PitchInterpolator_GetNote(s, k) == 0 && PitchInterpolator_GetPhon(s, k) != _SIL_);
    int16_t next = PitchInterpolator_GetNote(s, k);
    int32_t dir	 = pitch >= s->_vpBaselinePitch ? 1 : -1, out = next > 0 ? PitchInterpolator_HzToPitch(next) - pitch : 0;

    // half a turn more when the melody turns back
    double base = (double)s->_vibratoFreq, fastest = 8.7 * 0.005 * 16777216.0, cycles = (out * dir < 0 ? 125.0 : 305.0) / 360.0;
    cycles += floor(frames * base / 16777216.0 - cycles + 0.5);
    if(cycles < 1.0) {
        cycles += 1.0;
    }
    // rate bends 4% toward the target so phase error follows note length, notes under two cycles may
    // reach the fastest single cycle measured (8.7 Hz), and shorter ones get no vibrato
    double rate	    = cycles * 16777216.0 / frames;
    s->_vibNoteFreq = rate > fastest ? 0 : (int64_t)fmin(fmax(rate, base * 0.96), cycles < 2.0 ? fastest : base * 1.04);
    // phase advances before use, so back off one step to land on the start
    s->_vibratoPhase1 = (int32_t)(((dir > 0 ? 0x200000 : 0xA00000) - s->_vibNoteFreq) & 0xFFFFFF);
}

void PitchInterpolator_DoNote(PitchInterpolatorState* s, int32_t phonIndex) {
    const ClausePlan* plan = s->_plan;
    s->_hzGlide		   = false;
    s->_curPhonCtrlSinging = PitchInterpolator_GetPhonCtrl(s, phonIndex);

    int64_t ctrl = (phonIndex >= 0 && phonIndex < (int32_t)arrlenu(plan->PhonCtrlBuf))
                       ? plan->PhonCtrlBuf[phonIndex]
                       : 0;

    if((ctrl & kSingingPhon) == 0) {
        s->_musicalNoteActive = false;
    }

    int16_t note = PitchInterpolator_GetNote(s, phonIndex);

    if(note != 0 && (ctrl & kSilenceDuration) == 0) {
        if((ctrl & kSingingPhon) != 0) {
            if(note < 0) {
                int32_t targetPitch = PitchInterpolator_HzToPitch(-note);
                int32_t curPitch    = (int32_t)(s->_portamentoAccum >> 16);
                int32_t frames	    = (phonIndex < (int32_t)arrlenu(plan->DurBuf)) ? plan->DurBuf[phonIndex] : 1;
                if(frames < 1) {
                    frames = 1;
                }
                s->_vpBaselinePitch = targetPitch;
                // multiply, a left shift of a falling (negative) glide is undefined
                s->_portamentoStep = ((int64_t)(targetPitch - curPitch) * 65536) / frames;
                s->_newPortaTarget = true;
                s->_hzGlide	   = true;
            } else {
                int32_t targetPitch   = PitchInterpolator_HzToPitch(note);
                PitchInterpolator_LockVibrato(s, phonIndex, targetPitch);
                s->_vpBaselinePitch   = targetPitch;
                s->_portamentoStep    = 0;
                s->_newPortaTarget    = true;
                s->_musicalNoteActive = true;
            }
        } else {
            int32_t n = (note & 0xFF) << 8;
            if(n != 0x7F00) {
                s->_vpBaselinePitch = s->_voiceNaturalPitch + ((n * 0x1555) >> 16);
                if(s->_vpBaselinePitch < 0) {
                    s->_vpBaselinePitch = 0;
                }
            }
        }
    } else if((ctrl & kSilenceDuration) == 0 && (ctrl & kSingingPhon) != 0 && (ctrl & kSingingDuration) != 0 && PitchInterpolator_GetPhon(s, phonIndex) != _SIL_) {
        // if no pitch specified, hold the last pitch
        s->_vibNoteFreq	      = s->_vibratoFreq;
        s->_vpBaselinePitch   = s->_voiceNaturalPitch;
        s->_portamentoStep    = 0;
        s->_newPortaTarget    = true;
        s->_musicalNoteActive = true;
    }
}

// Fires all pitch-buffer events due this frame (speech and singing alike)
static void PitchInterpolator_FirePitchEvents(PitchInterpolatorState* s) {
    const ClausePlan* plan    = s->_plan;
    bool	      collect = true;
    do {
        if(s->_curPitchBufTime >= s->_nextPitchBufTime && s->_pitchBufOutIndex < (int32_t)plan->PitchBufInIndex) {
            int32_t evAmp      = plan->PitchBufFreq[s->_pitchBufOutIndex];
            int32_t evFlags    = plan->PitchBufFlags[s->_pitchBufOutIndex];
            int32_t evDuration = plan->PitchBufDuration[s->_pitchBufOutIndex];

            s->_curPitchBufTime -= s->_nextPitchBufTime;
            s->_pitchBufOutIndex++;
            s->_nextPitchBufTime = plan->PitchBufTime[s->_pitchBufOutIndex];

            if((evFlags & kResetDecline) != 0) {
                s->_downRampOffset = 0;
            } else if((evFlags & kPhraseReset) != 0) {
                // multiply, the offset span can be negative
                s->_downRampOffset = (int64_t)(s->_baselineStartOffset - s->_baselineEndOffset) * 16384;
                if(s->_curRamp < PitchState_kNumRampSteps - 1) {
                    s->_curRamp++;
                }
                s->_downRampStep = s->_rampSteps[s->_curRamp];
                // Fresh phrase command; filters start from rest
                FujisakiPitchModel_Reset(&s->_fuji);
                FujisakiPitchModel_PrimeLevel(&s->_fuji, PitchInterpolator_CommandAt(s, s->_clauseFrame + PitchInterpolator_kCommandLead));
                PitchInterpolator_FirePhraseCommand(s);
                s->_phraseFireFrame = s->_clauseFrame;
                s->_punctSmooth	    = 0;
                s->_f0Smooth	    = 0;
                s->_f0SmoothPrime   = true;
                s->_punctOffset	    = 0;
            } else if((evFlags & kPitchBoundry_Flg) != 0) {
                s->_punctOffset = evAmp;
            } else {
                PitchInterpolator_FireAccentEvent(s, (int16_t)evFlags, evDuration);
            }
        } else {
            collect = false;
        }
    } while(collect);
}

// One frame of intonation: declination + userPitch + Fujisaki phrase/accent
// + smoothed boundary tone + clause-final shaping (raw log-pitch offset).
static int32_t PitchInterpolator_ComputeIntonationOffset(PitchInterpolatorState* s, int32_t userPitch) {
    // Declination ramp (linear in log-pitch = exponential F0 decay)
    int32_t baseLineOffset = s->_baselineStartOffset - (int32_t)(s->_downRampOffset >> 16) + userPitch;
    if(s->_japanese) baseLineOffset = userPitch; // no declination ramp
    s->_dbgBaselineOffset = baseLineOffset - userPitch;
    if(baseLineOffset > s->_baselineEndOffset) {
        s->_downRampOffset += s->_downRampStep;
    }

    // Fujisaki phrase + accent filter responses (nepers -> pitch units)
    FujisakiPitchModel_Level(&s->_fuji, PitchInterpolator_CommandAt(s, s->_clauseFrame + PitchInterpolator_kCommandLead));
    double  ySum	  = FujisakiPitchModel_Step(&s->_fuji);
    int32_t fujiExcursion = (int32_t)(ySum * PitchInterpolator_kPitchUnitsPerNeper);
    s->_dbgPhraseResp	  = (int32_t)(FujisakiPitchModel_PhraseResp(&s->_fuji) * PitchInterpolator_kPitchUnitsPerNeper);
    s->_dbgAccentResp	  = (int32_t)(FujisakiPitchModel_AccentResp(&s->_fuji) * PitchInterpolator_kPitchUnitsPerNeper);

    // Japanese statements fall from last stressed mora, English falls by command
    int32_t shaping = 0;
    int16_t punct   = s->_plan->EndPunctuation;
    if(s->_moraFallPitch != 0 && (punct == 0 || punct == _Period_) && s->_lastVowelDur > 0 && s->_clauseFrame >= s->_lastVowelStartFrame) {
        // fall completes at 80% of span then holds
        int32_t span = PitchInterpolator_MaxI32(1, s->_lastVowelDur * 80 / 100);
        int32_t frac = PitchInterpolator_MinI32(65536, ((s->_clauseFrame - s->_lastVowelStartFrame) << 16) / span);
        shaping	     = ((s->_moraFallPitch * frac) >> 16) / 2; // Japanese sentence ends fall about half as far
    }

    s->_punctSmooth   = (s->_punctSmooth * 7 + (s->_punctOffset + shaping)) >> 3;
    int32_t excursion = fujiExcursion + s->_punctSmooth + (int32_t)(PitchInterpolator_PullAt(s, s->_clauseFrame + PitchInterpolator_kPullLead) * PitchInterpolator_kUnitsPerSemitone);
    s->_dbgFujiExcursion = excursion;

    return baseLineOffset + excursion;
}

// semitones at vowel start and end
typedef struct PitchInterpolator_VowelRule {
    double onset;
    double end;
} PitchInterpolator_VowelRule;

// first, middle, last content word
static const PitchInterpolator_VowelRule PitchInterpolator_kAccent[3]	  = {{2.61, 2.95}, {2.08, 1.95}, {2.35, 1.82}};
static const PitchInterpolator_VowelRule PitchInterpolator_kAfterAccent[3]  = {{2.50, 1.63}, {1.68, 0.56}, {-0.06, -0.05}};
static const PitchInterpolator_VowelRule PitchInterpolator_kBeforeAccent[3] = {{0.87, 0.28}, {1.25, 0.76}, {1.12, 0.66}};
static const PitchInterpolator_VowelRule PitchInterpolator_kFunction[3]	  = {{0.82, 0.34}, {0.97, 0.30}, {0.14, 0.30}}; // before, between, after content words
static const PitchInterpolator_VowelRule PitchInterpolator_kDecline	  = {-1.94, -1.72};				// pressure decay supplies the rest
static const PitchInterpolator_VowelRule PitchInterpolator_kAccentDecline	  = {0.37, -0.57};
static const PitchInterpolator_VowelRule PitchInterpolator_kFinalFall	  = {-0.90, -2.40}; // pressure release supplies the rest of the drop
static const PitchInterpolator_VowelRule PitchInterpolator_kEmphatic	  = {-0.50, -2.50}; // emphatic syllable starts on its effort peak and glides down
static const double    PitchInterpolator_kEffortAccentRange = 2.0;	    // accent size gain per unit of effort above conversational
// context
static const PitchInterpolator_VowelRule PitchInterpolator_kOpening[4]  = {{0.73, 0.76}, {0.82, 0.94}, {0.89, 0.88}, {0.49, 0.49}}; // first unaccented syllables
static const PitchInterpolator_VowelRule PitchInterpolator_kLongOpening = {0.30, 0.42}; // second and third syllable, scaled by syllables past ten per eight, negative when shorter
static const PitchInterpolator_VowelRule PitchInterpolator_kObject      = {-0.69, -0.60};
static const PitchInterpolator_VowelRule PitchInterpolator_kNegative    = {0.39, 1.23};
static const PitchInterpolator_VowelRule PitchInterpolator_kTo	      = {0.88, 0.47};
static const PitchInterpolator_VowelRule PitchInterpolator_kWordEnd[3]  = {{-0.61, -0.37}, {-0.76, -0.51}, {-1.28, -0.85}}; // last syllable of words of two, three, four or more
static const PitchInterpolator_VowelRule PitchInterpolator_kFarAccent   = {0.03, 0.17};
static const PitchInterpolator_VowelRule PitchInterpolator_kLongRun     = {-0.18, -0.26}; // third or later content word in a row
static const PitchInterpolator_VowelRule PitchInterpolator_kFarNext     = {0.24, 0.22};	// three or more syllables to next accent
static const PitchInterpolator_VowelRule PitchInterpolator_kSecondWord  = {0.34, 0.11};

// held up to last syllable before comma, which drops, then low restart
static const PitchInterpolator_VowelRule PitchInterpolator_kBeforeComma[3] = {{0.26, -0.75}, {0.72, 0.78}, {0.39, 0.69}}; // last, second and third from last
static const PitchInterpolator_VowelRule PitchInterpolator_kAfterComma[3]	 = {{-0.66, -0.73}, {-0.63, -0.51}, {-0.08, -0.03}};

// consonant and vowel pull on F0, on top of phoneme pitch table
static const PitchInterpolator_VowelRule PitchInterpolator_kAfterVoiceless = {0.58, 0.20};
static const PitchInterpolator_VowelRule PitchInterpolator_kAfterSonorant	 = {-0.42, -0.10}; // liquid, glide, nasal or vowel
static const PitchInterpolator_VowelRule PitchInterpolator_kAfterSilence	 = {-0.33, -0.53};
static const PitchInterpolator_VowelRule PitchInterpolator_kLowDiphthong	 = {-0.25, -0.24}; // AY EY AW
static const PitchInterpolator_VowelRule PitchInterpolator_kLowFront	 = {-0.20, -0.22}; // AE
static const PitchInterpolator_VowelRule PitchInterpolator_kSchwa		 = {0.31, 0.35};

// semitones off vowel after accent, sharpens post-accent fall, share of it falls inside accent
static const double PitchInterpolator_kPostAccentDrop  = 2.2;
static const double PitchInterpolator_kAccentFallShare = 0.5;
// level vowel arch, semitones and share of vowel
static const double PitchInterpolator_kArchLevelSpan = 0.5, PitchInterpolator_kArchBase = 0.5, PitchInterpolator_kArchPerMs = 0.01,
                    PitchInterpolator_kArchMax = 2.5, PitchInterpolator_kArchPeak = 0.75;

typedef struct PitchInterpolator_Vowel {
    int32_t phon, word;
    bool    primary;
} PitchInterpolator_Vowel;

static inline void PitchInterpolator_AddRule(PitchInterpolator_VowelRule* rule, const PitchInterpolator_VowelRule* r, double amount) {
    rule->onset += amount * r->onset;
    rule->end += amount * r->end;
}

// default voice phrase and ramp are part of table level
static inline double PitchInterpolator_Level(const double* standing, int32_t frame, double st) {
    return (st * PitchInterpolator_kUnitsPerSemitone - standing[frame]) / PitchInterpolator_kPitchUnitsPerNeper;
}

static inline void PitchInterpolator_PushPoint(PitchInterpolator_PitchPoint** a, int32_t frame, double level) {
    PitchInterpolator_PitchPoint p;
    p.frame = frame;
    p.level = level;
    arrput(*a, p);
}

// stable by frame, points arrive almost in order
static void PitchInterpolator_SortByFrame(PitchInterpolator_PitchPoint* a, size_t n) {
    for(size_t i = 1; i < n; i++) {
        PitchInterpolator_PitchPoint p = a[i];
        size_t			     j = i;
        while(j > 0 && p.frame < a[j - 1].frame) {
            a[j] = a[j - 1];
            j--;
        }
        a[j] = p;
    }
}

static void PitchInterpolator_BuildCommands(PitchInterpolatorState* s, const double* standing) {
    const ClausePlan* plan     = s->_plan;
    int16_t	      punct    = plan->EndPunctuation;
    bool	      question = punct == _Quest_ || punct == _Tilde_;

    PitchInterpolator_Vowel* vowels  = NULL;
    uint8_t*		     content = NULL;
    for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
        int64_t ctrl = PitchInterpolator_GetPhonCtrl(s, i);
        if((ctrl & kJapaneseMora) != 0 || PitchInterpolator_GetPhon(s, i) == _SIL_) {
            continue;
        }
        if(arrlenu(content) == 0 || (ctrl & kBoundryTypeField) == kWord_Start) {
            arrput(content, (uint8_t)((ctrl & kContent_Word) != 0));
        }
        if((Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, i)) & kVowelF) != 0) {
            PitchInterpolator_Vowel v;
            v.phon    = i;
            v.word    = (int32_t)arrlenu(content) - 1;
            v.primary = (ctrl & kPrimOrEmphStress) != 0;
            arrput(vowels, v);
        }
    }
    const size_t numVowels = arrlenu(vowels);
    if(numVowels == 0) {
        arrfree(vowels);
        arrfree(content);
        return;
    }
    int32_t first = -1, last = -1;
    for(size_t k = 0; k < numVowels; k++) {
        const PitchInterpolator_Vowel* v = &vowels[k];
        if(content[v->word]) {
            first = first < 0 ? v->word : first;
            last  = v->word;
        }
    }

    // content word order in clause and in its unbroken run
    const size_t numWords  = arrlenu(content);
    int32_t*	 order	   = NULL;
    int32_t*	 run	   = NULL;
    int32_t*	 syllables = NULL;
    PitchInterpolator_AssignI32(&order, numWords);
    PitchInterpolator_AssignI32(&run, numWords);
    PitchInterpolator_AssignI32(&syllables, numWords);
    for(size_t w = 0, seen = 0; w < numWords; w++) {
        if(content[w]) {
            order[w] = (int32_t)++seen;
            run[w]   = w > 0 ? run[w - 1] + 1 : 1;
        }
    }

    for(size_t k = 0; k < numVowels; k++) {
        syllables[vowels[k].word]++;
    }

    int32_t accented   = -1; // word whose accent has passed
    size_t  lastAccent = numVowels;
    int32_t inWord     = 0;
    for(size_t n = 0; n < numVowels; n++) {
        const PitchInterpolator_Vowel* v    = &vowels[n];
        double			       pos  = numVowels > 1 ? (double)n / (double)(numVowels - 1) : 0.0;
        int32_t			       zone = v->word == last ? 2 : v->word == first ? 0 : 1;
        PitchInterpolator_VowelRule		       rule;
        PitchInterpolator_VowelRule		       pull = {0.0, 0.0};
        inWord				    = n > 0 && vowels[n - 1].word == v->word ? inWord + 1 : 0;
        bool accent			    = content[v->word] && v->primary && accented != v->word;
        if(!content[v->word]) {
            rule	 = PitchInterpolator_kFunction[first < 0 ? 1 : v->word < first ? 0 : v->word > last ? 2 : 1];
            int64_t kind = PitchInterpolator_GetPhonCtrl(s, v->phon) & kPitchWordField;
            if(kind != 0) {
                PitchInterpolator_AddRule(&rule, kind == kPitchObject ? &PitchInterpolator_kObject : kind == kPitchNegative ? &PitchInterpolator_kNegative : &PitchInterpolator_kTo, 1.0);
            }
        } else if(accent) {
            rule	= PitchInterpolator_kAccent[zone];
            size_t next = n + 1;
            while(next < numVowels && !(content[vowels[next].word] && vowels[next].primary && vowels[next].word != v->word)) {
                next++;
            }
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kLongRun, run[v->word] >= 3 ? 1.0 : 0.0);
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kFarNext, next < numVowels && next - n >= 3 ? 1.0 : 0.0);
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kSecondWord, order[v->word] == 2 ? 1.0 : 0.0);
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kFarAccent, lastAccent < n && n - lastAccent >= 4 ? 1.0 : 0.0);
            // accent size follows voice, yes/no questions get low nuclear accent
            double size = zone == 2 ? s->_nuclearScale * (question ? PitchInterpolator_kQuestionNuclearScale : 1.0) : s->_headScale;
            if((PitchInterpolator_GetPhonCtrl(s, v->phon) & kSpanishWord) != 0) {
                size *= zone == 2 ? (question ? 1.0 : PitchInterpolator_kSpanishNuclearScale) : PitchInterpolator_kSpanishHeadScale;
            }
            // effort widens accent range, loud speech swings further and soft speech flattens
            int32_t eff = v->phon < (int32_t)arrlenu(plan->EffortBuf) && plan->EffortBuf[v->phon] != 0 ? plan->EffortBuf[v->phon] : 50;
            size *= PitchInterpolator_MaxD(0.5, 1.0 + PitchInterpolator_kEffortAccentRange * (eff - 50) / 50.0);
            rule.onset = PitchInterpolator_kFunction[1].onset + size * (rule.onset - PitchInterpolator_kFunction[1].onset);
            rule.end   = PitchInterpolator_kFunction[1].end + size * (rule.end - PitchInterpolator_kFunction[1].end);
            accented   = v->word;
            lastAccent = n;
        } else {
            rule = accented == v->word ? PitchInterpolator_kAfterAccent[zone] : PitchInterpolator_kBeforeAccent[zone];
            if(accented == v->word && inWord + 1 == syllables[v->word]) {
                PitchInterpolator_AddRule(&rule, &PitchInterpolator_kWordEnd[PitchInterpolator_MinI32(syllables[v->word], 4) - 2], 1.0);
            }
        }
        int32_t	 before	     = v->phon > 0 ? PitchInterpolator_GetPhon(s, v->phon - 1) : (int16_t)_SIL_;
        uint32_t beforeFlags = Tables_GetFeatureFlags(before);
        int32_t	 vowel	     = PitchInterpolator_GetPhon(s, v->phon);
        if(before == _SIL_) {
            pull = PitchInterpolator_kAfterSilence;
        } else if((beforeFlags & kVoicedF) == 0) {
            pull = PitchInterpolator_kAfterVoiceless;
        } else if((beforeFlags & (kVowelF | kSonorantF | kNasalF | kLiqGlideF)) != 0) {
            pull = PitchInterpolator_kAfterSonorant;
        }
        if(vowel == _AY_ || vowel == _EY_ || vowel == _AW_) {
            pull.onset = pull.onset + PitchInterpolator_kLowDiphthong.onset;
            pull.end   = pull.end + PitchInterpolator_kLowDiphthong.end;
        } else if(vowel == _AE_) {
            pull.onset = pull.onset + PitchInterpolator_kLowFront.onset;
            pull.end   = pull.end + PitchInterpolator_kLowFront.end;
        } else if(vowel == _AX_) {
            pull.onset = pull.onset + PitchInterpolator_kSchwa.onset;
            pull.end   = pull.end + PitchInterpolator_kSchwa.end;
        }
        size_t left = numVowels - 1 - n;
        if(punct == _Comma_ && left < 3) {
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kBeforeComma[left], 1.0);
        }
        if(plan->Pitch.ClauseInSentence > 0 && n < 3 && !(punct == _Comma_ && left == 0)) {
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kAfterComma[n], 1.0);
        }
        bool opening = plan->Pitch.ClauseInSentence == 0;
        if(opening && !accent && n < 4) {
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kOpening[n], 1.0);
        }
        if(opening && (n == 1 || n == 2)) {
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kLongOpening, PitchInterpolator_MaxD(-1.0, PitchInterpolator_MinD(1.0, ((double)numVowels - 10.0) / 8.0)));
        }
        bool   isFinal = n + 1 == numVowels;
        double fall    = isFinal && !question && punct != _Comma_ ? s->_finalFallScale : 0.0; // boundary rise takes over
        double on      = rule.onset + pos * (PitchInterpolator_kDecline.onset + (accent ? PitchInterpolator_kAccentDecline.onset : 0.0)) + fall * PitchInterpolator_kFinalFall.onset;
        double end     = rule.end + pos * (PitchInterpolator_kDecline.end + (accent ? PitchInterpolator_kAccentDecline.end : 0.0)) + fall * PitchInterpolator_kFinalFall.end;
        if(!isFinal && !accent && n > 0 && lastAccent == n - 1) {
            on -= PitchInterpolator_kPostAccentDrop;
            end -= PitchInterpolator_kPostAccentDrop;
        }
        bool emphatic = accent && (PitchInterpolator_GetPhonCtrl(s, v->phon) & kStressField) == kEmphaticStress;
        if(emphatic) {
            on += PitchInterpolator_kEmphatic.onset;
            end += PitchInterpolator_kEmphatic.end;
        }
        if(accent && !isFinal && n + 1 < numVowels) {
            // fall starts inside accented vowel
            end -= PitchInterpolator_kAccentFallShare * PitchInterpolator_kPostAccentDrop;
        }
        int32_t from = s->_phonStartFrame[v->phon], to = s->_phonStartFrame[v->phon + 1];
        int32_t mid  = (from + to) / 2;
        PitchInterpolator_PushPoint(&s->_commands, from, PitchInterpolator_Level(standing, from, on));
        if(emphatic) {
            // lengthened emphatic vowel glides down across its length instead of stepping at the middle
            for(int32_t k = 1; k <= 4; k++) {
                int32_t f = from + (to - from) * k / 4;
                PitchInterpolator_PushPoint(&s->_commands, f, PitchInterpolator_Level(standing, f, on + (end - on) * k / 4.0));
            }
        } else {
            PitchInterpolator_PushPoint(&s->_commands, mid, PitchInterpolator_Level(standing, mid, end));
        }
        int32_t inset = (to - from) / 8; // pulls are quarter averages
        PitchInterpolator_PushPoint(&s->_pulls, from + inset, pull.onset);
        PitchInterpolator_PushPoint(&s->_pulls, to - inset, pull.end);
        if(!accent && fabs(end + pull.end - on - pull.onset) < PitchInterpolator_kArchLevelSpan) {
            // level vowel arches up, peak past middle, larger on longer vowel and sonorant coda
            int32_t stop = to;
            if((Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, v->phon + 1)) & (kLiqGlideF | kNasalF)) != 0 && v->phon + 2 < plan->PhonBufInIndex &&
               (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, v->phon + 2)) & kVowelF) == 0) {
                stop = s->_phonStartFrame[v->phon + 2];
            }
            double  ms	 = (double)(stop - from) * PitchInterpolator_kFrameTime;
            double  arch = PitchInterpolator_MinD(PitchInterpolator_kArchMax, PitchInterpolator_kArchBase + PitchInterpolator_kArchPerMs * ms);
            int32_t peak = from + (int32_t)((stop - from) * PitchInterpolator_kArchPeak);
            double  t	 = PitchInterpolator_MaxD(0.0, PitchInterpolator_MinD(1.0, (double)(peak - from - inset) / PitchInterpolator_MaxI32(1, to - from - 2 * inset)));
            PitchInterpolator_PushPoint(&s->_pulls, peak, pull.onset + t * (pull.end - pull.onset) + arch);
        }
    }
    // Japanese stretches run on pulses alone
    for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
        bool mora = (PitchInterpolator_GetPhonCtrl(s, i) & kJapaneseMora) != 0;
        if(mora && (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, i)) & kVowelF) != 0) {
            PitchInterpolator_PushPoint(&s->_commands, s->_phonStartFrame[i], 0.0);
            PitchInterpolator_PushPoint(&s->_pulls, s->_phonStartFrame[i], 0.0);
        }
    }
    PitchInterpolator_SortByFrame(s->_commands, arrlenu(s->_commands));
    PitchInterpolator_SortByFrame(s->_pulls, arrlenu(s->_pulls));

    arrfree(vowels);
    arrfree(content);
    arrfree(order);
    arrfree(run);
    arrfree(syllables);
}

static double PitchInterpolator_CommandAt(const PitchInterpolatorState* s, int32_t frame) {
    const size_t count = arrlenu(s->_commands);
    double	 level = count == 0 ? 0.0 : s->_commands[0].level;
    for(size_t i = 0; i < count; i++) {
        if(s->_commands[i].frame > frame) {
            break;
        }
        level = s->_commands[i].level;
    }
    return level;
}

static double PitchInterpolator_PullAt(const PitchInterpolatorState* s, int32_t frame) {
    const size_t count = arrlenu(s->_pulls);
    if(count == 0) {
        return 0.0;
    }
    if(frame <= s->_pulls[0].frame) {
        return s->_pulls[0].level;
    }
    for(size_t i = 1; i < count; i++) {
        const PitchInterpolator_PitchPoint* a = &s->_pulls[i - 1];
        const PitchInterpolator_PitchPoint* b = &s->_pulls[i];
        if(frame < b->frame) {
            double u = (double)(frame - a->frame) / (double)(b->frame - a->frame);
            return a->level + (b->level - a->level) * u * u * (3.0 - 2.0 * u);
        }
    }
    return s->_pulls[count - 1].level;
}

// Precomputes per-word vowel data, the last-vowel window, and the clause
// mean offset by replaying the intonation profile.
static void PitchInterpolator_BuildFujiProsody(PitchInterpolatorState* s) {
    const ClausePlan* plan = s->_plan;
    const int32_t     n	   = plan->PhonBufInIndex;
    for(int32_t i = 0; i < n; ++i) {
        if((PitchInterpolator_GetPhonCtrl(s, i) & kJapaneseMora) != 0) s->_japanese = true;
    }
    PitchInterpolator_AssignI32(&s->_wordNuclei, (size_t)n);
    PitchInterpolator_AssignI32(&s->_phonStartFrame, (size_t)n + 1);
    {
        int32_t acc = 0;
        for(int32_t i = 0; i < n; ++i) {
            s->_phonStartFrame[i] = acc;
            acc += (i < (int32_t)arrlenu(plan->DurBuf)) ? plan->DurBuf[i] : 0;
        }
        s->_phonStartFrame[n] = acc;
    }
    s->_lastVowelStartFrame = 0;
    s->_lastVowelDur	    = 0;

    int32_t lastVowelIdx = -1;
    size_t  wordBegin	 = 0;
    for(int32_t i = 0; i <= n; ++i) {
        bool isEnd = (i == n) ||
                     (i > 0 && (plan->PhonCtrlBuf[i] & kBoundryTypeField) == kWord_Start && plan->PhonBuf[i] != _SIL_);
        if(isEnd) {
            int32_t nuclei = 0;
            for(int32_t j = (int32_t)wordBegin; j < i; ++j) {
                if((Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, j)) & kVowelF) != 0) {
                    ++nuclei;
                }
            }
            for(int32_t j = (int32_t)wordBegin; j < i; ++j) {
                s->_wordNuclei[j] = nuclei;
                int16_t p	  = PitchInterpolator_GetPhon(s, j);
                // anchor the final fall on the last stressed nuclear vowel
                if((Tables_GetFeatureFlags(p) & kVowelF) != 0 && (PitchInterpolator_GetPhonCtrl(s, j) & kPrimOrEmphStress) != 0) {
                    lastVowelIdx = j;
                }
            }
            if(i < n) {
                wordBegin = (size_t)i;
            }
        }
    }

    if(lastVowelIdx >= 0 && lastVowelIdx < (int32_t)arrlenu(plan->DurBuf)) {
        for(int32_t i = 0; i < lastVowelIdx; ++i) {
            if(i < (int32_t)arrlenu(plan->DurBuf)) {
                s->_lastVowelStartFrame += plan->DurBuf[i];
            }
        }
        s->_lastVowelDur = plan->DurBuf[lastVowelIdx];
        if((PitchInterpolator_GetPhonCtrl(s, lastVowelIdx) & kJapaneseMora) != 0) {
            s->_moraFallPitch = (int32_t)(log(1.0 - PitchInterpolator_MinD(0.99, plan->Pitch.FujisakiFinalDropPct / 100.0)) * PitchInterpolator_kPitchUnitsPerNeper);
        }
        // stretch the fall to the end of the last voiced phone
        for(int32_t i = n - 1; i > lastVowelIdx; --i) {
            if(PitchInterpolator_GetPhon(s, i) != _SIL_ && (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, i)) & kVoicedF) != 0) {
                s->_lastVowelDur = s->_phonStartFrame[i + 1] - s->_lastVowelStartFrame;
                break;
            }
        }
    }

    const int32_t totalFrames = s->_phonStartFrame[(size_t)n];
    // phrase command and ramp contribution at default voice size
    double* standing = NULL;
    arrsetlen(standing, (size_t)totalFrames + 1);
    for(int32_t f = 0; f <= totalFrames; ++f) standing[f] = 0.0;
    VoiceData base;
    VoiceData_Init(&base);
    double span	     = s->_baselineStartOffset - s->_baselineEndOffset;
    double rampScale = span > 0.0 ? 2.0 * base.BaselineFall / span : 0.0;
    // default phrase size even when voice has none, so phrase amp 0 is not a special case
    int32_t voicePhraseAmp = (int32_t)s->_vpFujiPhraseAmp;
    s->_vpFujiPhraseAmp	   = base.FujisakiPhraseAmpQ16;
    PitchInterpolator_RestorePitchState(s);
    PitchInterpolator_FirePhraseCommand(s);
    for(int32_t f = 0; f < totalFrames; ++f) {
        PitchInterpolator_FirePitchEvents(s);
        PitchInterpolator_ComputeIntonationOffset(s, 0);
        standing[f] = FujisakiPitchModel_PhraseResp(&s->_fuji) * PitchInterpolator_kPitchUnitsPerNeper + (s->_dbgBaselineOffset - (s->_baselineStartOffset + s->_baselineEndOffset) * 0.5) * rampScale;
        s->_curPitchBufTime++;
        s->_clauseFrame++;
    }
    s->_vpFujiPhraseAmp = voicePhraseAmp;
    PitchInterpolator_BuildCommands(s, standing);
    arrfree(standing);

    // Remove mean intonation so PitchHz stays the average pitch.
    int64_t sum	        = 0;
    int32_t voicedCount = 0;
    int32_t phonIdx	= 0;
    PitchInterpolator_RestorePitchState(s);
    FujisakiPitchModel_PrimeLevel(&s->_fuji, PitchInterpolator_CommandAt(s, 0));
    PitchInterpolator_FirePhraseCommand(s);
    for(int32_t f = 0; f < totalFrames; ++f) {
        PitchInterpolator_FirePitchEvents(s);
        int32_t off = PitchInterpolator_ComputeIntonationOffset(s, 0);
        s->_curPitchBufTime++;
        s->_clauseFrame++;
        // Frame -> phoneme walk (monotonic)
        while(phonIdx + 1 < (int32_t)arrlenu(s->_phonStartFrame) && s->_phonStartFrame[(size_t)phonIdx + 1] <= f) {
            phonIdx++;
        }
        // final fall excluded so mean does not cancel it
        if(phonIdx < plan->PhonBufInIndex && !(s->_lastVowelDur > 0 && f >= s->_lastVowelStartFrame) && (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, phonIdx)) & kVoicedF) != 0) {
            sum += off;
            voicedCount++;
        }
    }
    s->_fujiMeanOffset = voicedCount > 0 ? (int32_t)llround((double)sum / voicedCount) : 0;
    PitchInterpolator_RestorePitchState(s);
    FujisakiPitchModel_PrimeLevel(&s->_fuji, PitchInterpolator_CommandAt(s, 0));
}

static void PitchInterpolator_RestorePitchState(PitchInterpolatorState* s) {
    const PitchState* ps = &s->_plan->Pitch;
    FujisakiPitchModel_Reset(&s->_fuji);
    s->_punctSmooth	 = 0;
    s->_punctOffset	 = 0;
    s->_curPitchBufTime	 = ps->CurPitchBufTime;
    s->_nextPitchBufTime = ps->NextPitchBufTime;
    s->_pitchBufOutIndex = ps->PitchBufOutIndex;
    s->_downRampOffset	 = ps->DownRampOffset;
    s->_curRamp		 = ps->CurRamp;
    s->_downRampStep	 = ps->DownRampStep;
    s->_clauseFrame	 = 0;
    s->_phraseFireFrame	 = 0;
    s->_f0Smooth	 = 0;
    s->_f0SmoothPrime	 = true;
}

// Fires one accent command from a pitch-buffer event
static void PitchInterpolator_FireAccentEvent(PitchInterpolatorState* s, int16_t flags, int32_t durationFrames) {
    int32_t phon = 0;
    {
        int32_t evFrame = s->_clauseFrame + 1;
        size_t	lo = 0, hi = arrlenu(s->_phonStartFrame);
        while(lo + 1 < hi) {
            size_t mid = (lo + hi) >> 1;
            if(s->_phonStartFrame[mid] <= evFrame) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        phon = (int32_t)lo;
    }

    double     amp	= 0.0;
    const bool japanese = (flags & kPitchJapanese_Flg) != 0;
    if((flags & kPitchRiseFall_Flg) != 0) {
        amp = (double)s->_vpFujiPrimaryAccentAmp / PitchInterpolator_k100percent;
        if(japanese) amp *= PitchInterpolator_kJapaneseAccentScale;
    } else if((flags & kPitchStress_Flg) != 0) {
        // Emphatic vs pronoun accent, told apart via the phoneme's controls
        bool emphatic = (PitchInterpolator_GetPhonCtrl(s, phon) & kEmphaticStress) != 0;
        amp	      = (double)(emphatic ? s->_vpFujiEmphaticAccentAmp : s->_vpFujiSecondaryAccentAmp) / PitchInterpolator_k100percent;
    }
    if(amp <= 0.0) return;

    // Clause-start de-accenting
    if(!japanese) {
        double phraseAmp = (double)s->_vpFujiPhraseAmp / PitchInterpolator_k100percent;
        if(phraseAmp > 0.0) {
            double humpFrac = FujisakiPitchModel_PhraseResp(&s->_fuji) / phraseAmp;
            if(humpFrac > 1.0) humpFrac = 1.0;
            int32_t sincePhrase = s->_clauseFrame - s->_phraseFireFrame;
            double  timeFrac	= 1.0 - (double)sincePhrase / PitchInterpolator_kPhraseHumpFrames;
            if(timeFrac < 0.0) timeFrac = 0.0;
            if(timeFrac > 1.0) timeFrac = 1.0;
            if(humpFrac < timeFrac) humpFrac = timeFrac;
            if(humpFrac > 0.0) {
                amp *= (1.0 - PitchInterpolator_kPhraseStartAccentScale * humpFrac);
            }
        }
    }
    if(amp <= 0.0) return;

    // Pulse length = vowel duration, clamped to a window
    int32_t dur = durationFrames;
    if(japanese) {
        if((flags & kPitchPrePause_Flg) == 0) {
            dur += PitchInterpolator_kJapaneseAccentHang;
        } else if(dur < PitchInterpolator_kJapaneseAccentHang + 1) {
            dur = PitchInterpolator_kJapaneseAccentHang + 1; // a short phrase before a pause still gets its peak
        }
    } else {
        if(dur < PitchInterpolator_kMinAccentPulseFrames) dur = PitchInterpolator_kMinAccentPulseFrames;
        if(dur > PitchInterpolator_kMaxAccentPulseFrames) dur = PitchInterpolator_kMaxAccentPulseFrames;
    }
    if(!japanese && s->_vpFujiMonoAccentDurScale > 0.0 && s->_vpFujiMonoAccentDurScale < 1.0 && phon >= 0 && phon < (int32_t)arrlenu(s->_wordNuclei) && s->_wordNuclei[phon] == 1) {
        dur = (int32_t)(dur * s->_vpFujiMonoAccentDurScale);
        if(dur < 12) dur = 12;
    }

    // English rises over whole pulse so peak lands at vowel onset, Japanese keeps short attack for mora rises
    int32_t attack = dur;
    if(japanese) {
        attack = dur / 4;
        if(attack < 4) attack = 4;
        if(attack > FujisakiPitchModel_kDefaultAccentLenFrames) {
            attack = FujisakiPitchModel_kDefaultAccentLenFrames;
        }
    }

    FujisakiPitchModel_Accent(&s->_fuji, amp, dur, attack);
}

static void PitchInterpolator_Interpolate_Pitch(PitchInterpolatorState* s) {
    const ClausePlan* plan = s->_plan;
    PitchInterpolator_FirePitchEvents(s);

    if(!s->_singing) {
        int32_t userPitch = (s->_phonIndexTarg >= 0 && s->_phonIndexTarg < (int32_t)arrlenu(plan->UserPitchBuf))
                                ? plan->UserPitchBuf[s->_phonIndexTarg]
                                : 0;
        int32_t intonBase = PitchInterpolator_ComputeIntonationOffset(s, userPitch);

        // Phoneme target advance lookahead
        if(s->_timeIntoPhonTarg > s->_curPhonDurCc + s->_phonDurDelay && s->_phonIndexTarg < plan->PhonBufInIndex) {
            s->_timeIntoPhonTarg -= s->_curPhonDurCc;
            s->_phonIndexTarg++;
            s->_curPhonDurCc = (s->_phonIndexTarg < (int32_t)arrlenu(plan->DurBuf)) ? plan->DurBuf[s->_phonIndexTarg] : 0;
            s->_phonDurDelay = 0;

            int32_t  curPhon   = PitchInterpolator_GetPhon(s, s->_phonIndexTarg);
            uint32_t curFlags  = Tables_GetFeatureFlags(curPhon);
            int32_t  nextPhon  = PitchInterpolator_GetPhon(s, s->_phonIndexTarg + 1);
            uint32_t nextFlags = Tables_GetFeatureFlags(nextPhon);

            int32_t phonPitchOffset = Tables_GetPitch(curPhon) >> 1;

            if((nextFlags & kVoicedF) == 0) {
                s->_phonDurDelay = 25 / PitchInterpolator_kFrameTime; // 5
            }

            if((curFlags & kVoicedF) != 0) {
                // multiply, table pitch offsets can be negative
                s->_phonPitchOffset1 = phonPitchOffset * 2;
                s->_uvPhonPitchTarg  = 0;
            } else {
                s->_uvPhonPitchTarg  = phonPitchOffset;
                s->_phonPitchOffset1 = 0;
                if((curFlags & kStopF) != 0) {
                    s->_phonDurDelay = 30 / PitchInterpolator_kFrameTime; // 6
                } else {
                    s->_phonDurDelay = 0;
                }
            }
        }

        // Scale around the clause mean so PitchHz stays the average pitch
        int32_t totalOffset = (int32_t)(((int64_t)(intonBase - s->_fujiMeanOffset + s->_clauseLevel) * s->_vpIntonation) >> 16);
        totalOffset	    = (int16_t)totalOffset; // preserve C short-truncation behaviour
        s->_dbgTotalOffset  = totalOffset;
        s->_controlF0	    = (int32_t)((((int64_t)totalOffset * s->_vpPitchRange) >> 16) + s->_vpBaselinePitch);

        // Phoneme onset spikes (range-independent, applied post-scaling)
        s->_controlF0 += s->_phonPitchOffset1;
        s->_phonPitchOffset1 = (int32_t)(((int64_t)s->_phonPitchOffset1 * 98 * PitchInterpolator_kPct) >> 16);
        s->_controlF0 += s->_uvPhonPitchTarg;
        s->_uvPhonPitchTarg = (int32_t)(((int64_t)s->_uvPhonPitchTarg * 98 * PitchInterpolator_kPct) >> 16);

        // Vibrato
        s->_vibratoPhase1 = (int32_t)(s->_vibratoPhase1 + s->_vibratoFreq) & 0x00FFFFFF;
        double	phaseNorm = (double)s->_vibratoPhase1 / 16777216.0;
        double	angle	  = phaseNorm * 2.0 * M_PI;
        int32_t vibrato	  = (int32_t)(sin(angle) * 128.0);

        if(s->_speechRate >= 100) {
            s->_controlF0 += (int32_t)((vibrato * s->_vibratoDepth1) >> 16);
        } else {
            s->_controlF0 += (int32_t)((vibrato * s->_vibratoDepth2) >> 16);
        }

        // Final backstop smoother (alpha = 0.75, tau ~ 14ms).
        if(s->_f0SmoothPrime) {
            s->_f0Smooth      = s->_controlF0;
            s->_f0SmoothPrime = false;
        } else {
            s->_f0Smooth = (s->_f0Smooth * 3 + s->_controlF0) >> 2;
        }
        s->_controlF0 = s->_f0Smooth;
    } else {
        // Singing mode - portamento between notes
        if(s->_newSentence) {
            s->_portamentoAccum = (int64_t)s->_vpBaselinePitch * 65536;
            s->_newSentence	= false;
            s->_newPortaTarget	= false;
        } else if(s->_newPortaTarget) {
            if(s->_portamentoStep > 0) {
                s->_portamentoAccum += s->_portamentoStep;
                if((s->_portamentoAccum >> 16) >= s->_vpBaselinePitch) {
                    s->_portamentoAccum = (int64_t)s->_vpBaselinePitch * 65536;
                    s->_newPortaTarget	= false;
                }
            } else if(s->_portamentoStep < 0) {
                s->_portamentoAccum += s->_portamentoStep;
                if((s->_portamentoAccum >> 16) < s->_vpBaselinePitch) {
                    s->_portamentoAccum = (int64_t)s->_vpBaselinePitch * 65536;
                    s->_newPortaTarget	= false;
                }
            } else if(s->_singing) {
                int64_t target = (int64_t)s->_vpBaselinePitch * 65536;
                int64_t diff   = target - s->_portamentoAccum;
                s->_portamentoAccum += diff >> 2;
                if(diff > -0x10000L && diff < 0x10000L) {
                    s->_portamentoAccum = target;
                    s->_newPortaTarget	= false;
                }
            } else {
                s->_portamentoAccum = (int64_t)s->_vpBaselinePitch * 65536;
                s->_newPortaTarget  = false;
            }
        }

        s->_controlF0 = (int32_t)(s->_portamentoAccum >> 16);

        s->_vibratoPhase1 = (int32_t)((s->_vibratoPhase1 + s->_vibNoteFreq) & 0xFFFFFF);
        double	phaseNorm = (double)s->_vibratoPhase1 / 16777216.0;
        double	angle	  = phaseNorm * 2.0 * M_PI;
        int32_t vibrato	  = (int32_t)(sin(angle) * 128.0);

        if(!s->_hzGlide && s->_musicalNoteActive && s->_vibNoteFreq > 0) {
            int64_t depth = (s->_curPhonCtrlSinging & kLowVibrato) != 0 ? s->_vibratoDepth2 : s->_vibratoDepth1;
            s->_controlF0 += (int32_t)((vibrato * depth) >> 16);
        }
    }

    if(s->_controlF0 < 0) {
        s->_controlF0 = 0;
    }

    s->_curPitchBufTime++;
    s->_timeIntoPhonTarg++;
    s->_clauseFrame++;
}

int32_t PitchInterpolator_DbgF0(const PitchInterpolatorState* s) {
    return s->_controlF0;
}
int32_t PitchInterpolator_DbgFujiExcursion(const PitchInterpolatorState* s) {
    return s->_dbgFujiExcursion;
}
int32_t PitchInterpolator_DbgPhraseResp(const PitchInterpolatorState* s) {
    return s->_dbgPhraseResp;
}
int32_t PitchInterpolator_DbgAccentResp(const PitchInterpolatorState* s) {
    return s->_dbgAccentResp;
}
int32_t PitchInterpolator_DbgBaselineOffset(const PitchInterpolatorState* s) {
    return s->_dbgBaselineOffset;
}
int32_t PitchInterpolator_DbgTotalOffset(const PitchInterpolatorState* s) {
    return s->_dbgTotalOffset;
}
int32_t PitchInterpolator_DbgPitchBufTime(const PitchInterpolatorState* s) {
    return s->_curPitchBufTime;
}
int32_t PitchInterpolator_DbgNextPitchBufTime(const PitchInterpolatorState* s) {
    return s->_nextPitchBufTime;
}
int32_t PitchInterpolator_DbgPitchBufOutIndex(const PitchInterpolatorState* s) {
    return s->_pitchBufOutIndex;
}
