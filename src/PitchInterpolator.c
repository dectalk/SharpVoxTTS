#include "../include/PitchInterpolator.h"
#include "../include/Frame.h"
#include "../include/Tables.h"
#include "../include/stb_ds.h"

#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define PitchInterpolator_kFrameTime  ((int32_t)5)
#define PitchInterpolator_kPct	      ((int32_t)655)

// yes/no question nuclear accent scale
static const double PitchInterpolator_kQuestionNuclearScale = 0.4;
// Spanish marks stress mostly by pitch, prenuclear peaks are larger and the nuclear accent is low
static const double PitchInterpolator_kSpanishHeadScale	   = 1.8;
static const double PitchInterpolator_kSpanishNuclearScale = 0.3;

// highest third of clause above PitchHz, pitch units
#define PitchInterpolator_kHighPointLevel ((int32_t)17)

// level drop per continuation clause (after a comma), pitch units ~1.1 semitones at the default range, capped at two clauses.
#define PitchInterpolator_kContinuationClauseLevel ((int32_t)-24)

static const double PitchInterpolator_kUnitsPerSemitone = 256.0 / 12.0 / 1.2; // range 120 gives table size
#define PitchInterpolator_kPullLead ((int32_t)3) // frames the output smoother lags

// levels are reached by a third order critically damped glide, 42 per second
#define PitchInterpolator_kGlideStep 0.1894 // 1 - exp(-42 * 0.005)
#define PitchInterpolator_kGlideLead ((int32_t)17) // glide plus output smoother

// Japanese accents hang past their last vowel, except before a pause, frames
#define PitchInterpolator_kJapaneseHang ((int32_t)24)
#define PitchInterpolator_kJapaneseMinHeld ((int32_t)25)
#define PitchInterpolator_kJapaneseAttack ((int32_t)9)
#define PitchInterpolator_kJapaneseSinkSteps ((int32_t)6)
// boundary tones settle this long after their target time
#define PitchInterpolator_kBoundaryLag ((int32_t)9)

// pitch units
static const double PitchInterpolator_kJapaneseAccent = 106.0, PitchInterpolator_kJapaneseFinalFall = -30.0;
static const double PitchInterpolator_kPronounAccent = 15.0;
static const double PitchInterpolator_kQuestionLow = 39.0, PitchInterpolator_kQuestionHigh = 85.0;
static const double PitchInterpolator_kTildeStart = 21.0, PitchInterpolator_kTildePeak = 51.0, PitchInterpolator_kTildeEnd = 12.0;
static const double PitchInterpolator_kContinueLow = 20.0, PitchInterpolator_kContinueHigh = 57.0;

// stb_ds array of n zeroed int32
static void PitchInterpolator_AssignI32(int32_t** a, size_t n) {
    arrsetlen(*a, n);
    if(n > 0 && *a) {
        memset(*a, 0, n * sizeof(int32_t));
    }
}

static void PitchInterpolator_BuildContour(PitchInterpolatorState* s);
static void PitchInterpolator_Interpolate_Pitch(PitchInterpolatorState* s);

void PitchInterpolator_Init(PitchInterpolatorState* s, const ClausePlan* plan) {
    memset(s, 0, sizeof(*s));
    s->_plan = plan;
    const PitchState* ps = &plan->Pitch;

    s->_phonIndexTarg	 = ps->PhonIndexTarg;
    s->_timeIntoPhonTarg = ps->TimeIntoPhonTarg;
    s->_curPhonDurCc	 = ps->CurPhonDurCc;
    s->_phonDurDelay	 = ps->PhonDurDelay;

    s->_uvPhonPitchTarg	 = 0;
    s->_phonPitchOffset1 = ps->PhonPitchOffset1;

    s->_vpIntonation	= ps->VpIntonation;
    s->_vpPitchRange	= ps->VpPitchRange;
    s->_vpBaselinePitch = ps->VpBaselinePitch;

    s->_vibratoDepth = ps->VibratoDepth;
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

    s->_voiceNaturalPitch = ps->VpBaselinePitch;

    // clauses after a comma sit lower, so pitch keeps falling across the sentence
    s->_clauseLevel = PitchInterpolator_kContinuationClauseLevel * MinI((int32_t)ps->ClauseInSentence, 2);

    s->_f0SmoothPrime = true;
    if(!s->_singing) {
        PitchInterpolator_BuildContour(s);
    }
}

void PitchInterpolator_Free(PitchInterpolatorState* s) {
    arrfree(s->_contour);
}

int16_t PitchInterpolator_Step(PitchInterpolatorState* s) {
    PitchInterpolator_Interpolate_Pitch(s);
    return (int16_t)s->_controlF0;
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
    int32_t dir	 = pitch >= s->_vpBaselinePitch ? 1 : -1, out = next > 0 ? Frame_HzToPitch(next) - pitch : 0;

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
                int32_t targetPitch = Frame_HzToPitch(-note);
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
                int32_t targetPitch   = Frame_HzToPitch(note);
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

// comfort range in semitones around PitchHz, contour bends at easy limits and never passes room beyond them
static const double PitchInterpolator_kDefaultRange = 1.2;
static const double PitchInterpolator_kLivelyGain = 0.76, PitchInterpolator_kLivelyFloor = -2.5;
static const double PitchInterpolator_kEasyTop = 6.0, PitchInterpolator_kTopRoom = 4.0;
static const double PitchInterpolator_kEasyBottom = -3.0, PitchInterpolator_kBottomRoom = 0.9;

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
// between ordinary accents voice stays near the last one and sinks per syllable
static const double PitchInterpolator_kLinkedDrop = 0.8, PitchInterpolator_kLinkedSink = 0.3, PitchInterpolator_kLinkedFall = 0.7;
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

// Moves levels between two frames
static void PitchInterpolator_Shift(PitchInterpolator_PitchPoint** a, int32_t from, int32_t to, double amount) {
    if(arrlen(*a) == 0) {
        PitchInterpolator_PushPoint(a, 0, 0.0);
    }
    const int32_t ends[2] = {to, from};
    for(int32_t e = 0; e < 2; e++) {
        ptrdiff_t i = 0;
        while(i < arrlen(*a) && (*a)[i].frame < ends[e]) {
            i++;
        }
        if(i == arrlen(*a) || (*a)[i].frame != ends[e]) {
            PitchInterpolator_PitchPoint p = {ends[e], (*a)[i > 0 ? i - 1 : 0].level};
            arrins(*a, i, p);
        }
    }
    for(ptrdiff_t i = 0; i < arrlen(*a); i++) {
        if((*a)[i].frame >= from && (*a)[i].frame < to) {
            (*a)[i].level += amount;
        }
    }
}

// Two levels per vowel from stress, word and place in clause, plus consonant and vowel pull
static void PitchInterpolator_BuildLevels(const PitchInterpolatorState* s, const int32_t* start, PitchInterpolator_PitchPoint** levels, PitchInterpolator_PitchPoint** pulls) {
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
    bool    linked     = false; // from ordinary accent to next one
    double  lastEnd    = 0.0;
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
            double size = zone == 2 && question ? PitchInterpolator_kQuestionNuclearScale : 1.0;
            if((PitchInterpolator_GetPhonCtrl(s, v->phon) & kSpanishWord) != 0) {
                size *= zone == 2 ? (question ? 1.0 : PitchInterpolator_kSpanishNuclearScale) : PitchInterpolator_kSpanishHeadScale;
            }
            rule.onset = PitchInterpolator_kFunction[1].onset + size * (rule.onset - PitchInterpolator_kFunction[1].onset);
            rule.end   = PitchInterpolator_kFunction[1].end + size * (rule.end - PitchInterpolator_kFunction[1].end);
            accented   = v->word;
            lastAccent = n;
            // Spanish keeps its own fall between accents
            linked = next < numVowels && (PitchInterpolator_GetPhonCtrl(s, v->phon) & (kSpanishWord | kEmphaticStress)) == 0 &&
                     (PitchInterpolator_GetPhonCtrl(s, vowels[next].phon) & kStressField) != kEmphaticStress;
        } else {
            rule = accented == v->word ? PitchInterpolator_kAfterAccent[zone] : PitchInterpolator_kBeforeAccent[zone];
            if(accented == v->word && inWord + 1 == syllables[v->word]) {
                PitchInterpolator_AddRule(&rule, &PitchInterpolator_kWordEnd[MinI(syllables[v->word], 4) - 2], 1.0);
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
            PitchInterpolator_AddRule(&rule, &PitchInterpolator_kLongOpening, fmax(-1.0, fmin(1.0, ((double)numVowels - 10.0) / 8.0)));
        }
        bool   isFinal = n + 1 == numVowels;
        double fall    = isFinal && !question && punct != _Comma_ ? 1.0 : 0.0; // boundary rise takes over
        double on      = rule.onset + pos * (PitchInterpolator_kDecline.onset + (accent ? PitchInterpolator_kAccentDecline.onset : 0.0)) + fall * PitchInterpolator_kFinalFall.onset;
        double end     = rule.end + pos * (PitchInterpolator_kDecline.end + (accent ? PitchInterpolator_kAccentDecline.end : 0.0)) + fall * PitchInterpolator_kFinalFall.end;
        if(linked && !accent) {
            on  = lastEnd - PitchInterpolator_kLinkedDrop - PitchInterpolator_kLinkedSink * (double)(n - lastAccent - 1);
            end = on - PitchInterpolator_kLinkedFall;
        } else if(!isFinal && !accent && n > 0 && lastAccent == n - 1) {
            on -= PitchInterpolator_kPostAccentDrop;
            end -= PitchInterpolator_kPostAccentDrop;
        }
        bool emphatic = accent && (PitchInterpolator_GetPhonCtrl(s, v->phon) & kStressField) == kEmphaticStress;
        if(accent) lastEnd = end;
        if(emphatic) {
            on += PitchInterpolator_kEmphatic.onset;
            end += PitchInterpolator_kEmphatic.end;
        }
        if(accent && !isFinal && n + 1 < numVowels) {
            // fall starts inside accented vowel
            end -= PitchInterpolator_kAccentFallShare * (linked ? PitchInterpolator_kLinkedDrop : PitchInterpolator_kPostAccentDrop);
        }
        int32_t from = start[v->phon], to = start[v->phon + 1];
        PitchInterpolator_PushPoint(levels, from, on * PitchInterpolator_kUnitsPerSemitone);
        if(emphatic) {
            // lengthened emphatic vowel glides down across its length instead of stepping at the middle
            for(int32_t k = 1; k <= 4; k++) {
                PitchInterpolator_PushPoint(levels, from + (to - from) * k / 4, (on + (end - on) * k / 4.0) * PitchInterpolator_kUnitsPerSemitone);
            }
        } else {
            PitchInterpolator_PushPoint(levels, (from + to) / 2, end * PitchInterpolator_kUnitsPerSemitone);
        }
        int32_t inset = (to - from) / 8; // pulls are quarter averages
        PitchInterpolator_PushPoint(pulls, from + inset, pull.onset);
        PitchInterpolator_PushPoint(pulls, to - inset, pull.end);
        if(!accent && fabs(end + pull.end - on - pull.onset) < PitchInterpolator_kArchLevelSpan) {
            // level vowel arches up, peak past middle, larger on longer vowel and sonorant coda
            int32_t stop = to;
            if((Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, v->phon + 1)) & (kLiqGlideF | kNasalF)) != 0 && v->phon + 2 < plan->PhonBufInIndex &&
               (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, v->phon + 2)) & kVowelF) == 0) {
                stop = start[v->phon + 2];
            }
            double  ms	 = (double)(stop - from) * PitchInterpolator_kFrameTime;
            double  arch = fmin(PitchInterpolator_kArchMax, PitchInterpolator_kArchBase + PitchInterpolator_kArchPerMs * ms);
            int32_t peak = from + (int32_t)((stop - from) * PitchInterpolator_kArchPeak);
            double  t	 = fmax(0.0, fmin(1.0, (double)(peak - from - inset) / MaxI(1, to - from - 2 * inset)));
            PitchInterpolator_PushPoint(pulls, peak, pull.onset + t * (pull.end - pull.onset) + arch);
        }
    }
    // Japanese stretches rest at zero, accents shift them
    for(int32_t i = 0; i < plan->PhonBufInIndex; i++) {
        bool mora = (PitchInterpolator_GetPhonCtrl(s, i) & kJapaneseMora) != 0;
        if(mora && (Tables_GetFeatureFlags(PitchInterpolator_GetPhon(s, i)) & kVowelF) != 0) {
            PitchInterpolator_PushPoint(levels, start[i], 0.0);
            PitchInterpolator_PushPoint(pulls, start[i], 0.0);
        }
    }
    PitchInterpolator_SortByFrame(*levels, arrlenu(*levels));
    PitchInterpolator_SortByFrame(*pulls, arrlenu(*pulls));

    arrfree(vowels);
    arrfree(content);
    arrfree(order);
    arrfree(run);
    arrfree(syllables);
}

static double PitchInterpolator_PullAt(const PitchInterpolator_PitchPoint* pulls, int32_t frame) {
    const size_t count = arrlenu(pulls);
    if(count == 0) {
        return 0.0;
    }
    if(frame <= pulls[0].frame) {
        return pulls[0].level;
    }
    for(size_t i = 1; i < count; i++) {
        const PitchInterpolator_PitchPoint* a = &pulls[i - 1];
        const PitchInterpolator_PitchPoint* b = &pulls[i];
        if(frame < b->frame) {
            double u = (double)(frame - a->frame) / (double)(b->frame - a->frame);
            return a->level + (b->level - a->level) * u * u * (3.0 - 2.0 * u);
        }
    }
    return pulls[count - 1].level;
}

static int PitchInterpolator_Descending(const void* a, const void* b) {
    const int32_t x = *(const int32_t*)a, y = *(const int32_t*)b;
    return (x < y) - (x > y);
}

// Accents carried by markers rather than vowel tables, and tones at the clause end
static void PitchInterpolator_AddTones(const PitchInterpolatorState* s, const int32_t* start, PitchInterpolator_PitchPoint** levels) {
    const ClausePlan* plan  = s->_plan;
    const int32_t     n	    = plan->PhonBufInIndex;
    const int16_t     punct = plan->EndPunctuation;
    int32_t	      low   = 0;  // frame last Japanese accent has fallen by
    int32_t	      next  = 0;  // first sound past that accent
    int32_t	      last  = -1; // stressed vowel nearest the end
    for(int32_t i = 0; i < n; i++) {
        const int64_t ctrl  = PitchInterpolator_GetPhonCtrl(s, i);
        const bool    mora  = (ctrl & kJapaneseMora) != 0;
        const bool    vowel = (Tables_GetFeatureFlags(plan->PhonBuf[i]) & kVowelF) != 0;
        if(vowel && (ctrl & kPrimOrEmphStress) != 0) {
            last = i;
        }
        if(mora && (ctrl & kPitchRise) != 0 && i >= next) {
            int32_t end = i;
            while(end + 1 < n && (PitchInterpolator_GetPhonCtrl(s, end) & kPitchFall) == 0) {
                end++;
            }
            bool pause = true; // no other accent before next pause
            for(int32_t k = i + 1; k < n && plan->PhonBuf[k] != _SIL_; k++) {
                pause = pause && (PitchInterpolator_GetPhonCtrl(s, k) & kPitchRise) == 0;
            }
            const int32_t held	 = start[end + 1] - start[i];
            const int32_t dur	 = pause ? MaxI(held, PitchInterpolator_kJapaneseMinHeld) : held + PitchInterpolator_kJapaneseHang;
            const int32_t attack = MinI(dur / 4, PitchInterpolator_kJapaneseAttack);
            const int32_t rise	 = start[i] + 2 * attack - 6;
            // two halves make long accents move slower than the glide
            const int32_t half = MaxI(0, 3 * (attack - 6)), from = MaxI(rise, low);
            low = MaxI(rise + dur, from);
            PitchInterpolator_Shift(levels, from - half, low - half, PitchInterpolator_kJapaneseAccent / 2);
            PitchInterpolator_Shift(levels, from + half, low + half, PitchInterpolator_kJapaneseAccent / 2);
            next = end + 1;
        }
        if(vowel && s->_plan->Pitch.PronounAccent && (ctrl & kPronounWord) != 0) {
            PitchInterpolator_Shift(levels, start[i], start[i + 1], PitchInterpolator_kPronounAccent);
        }
        if(vowel && (ctrl & kSyllableTypeField & kTerm_End) != 0) {
            const int32_t at = start[i] + PitchInterpolator_kBoundaryLag, dur = start[i + 1] - start[i];
            if(punct == _Quest_) {
                // rise lands on voicing rather than on a trailing voiceless consonant
                PitchInterpolator_Shift(levels, at, INT32_MAX, PitchInterpolator_kQuestionLow);
                PitchInterpolator_Shift(levels, at + dur * 3 / 4, INT32_MAX, PitchInterpolator_kQuestionHigh - PitchInterpolator_kQuestionLow);
            } else if(punct == _Tilde_) {
                PitchInterpolator_Shift(levels, at, INT32_MAX, PitchInterpolator_kTildeStart);
                PitchInterpolator_Shift(levels, at + dur * 2 / 5, INT32_MAX, PitchInterpolator_kTildePeak - PitchInterpolator_kTildeStart);
                PitchInterpolator_Shift(levels, at + dur, INT32_MAX, PitchInterpolator_kTildeEnd - PitchInterpolator_kTildePeak);
            } else if(punct == _Comma_ && mora) {
                PitchInterpolator_Shift(levels, at, INT32_MAX, PitchInterpolator_kContinueLow);
                PitchInterpolator_Shift(levels, at + dur, INT32_MAX, PitchInterpolator_kContinueHigh - PitchInterpolator_kContinueLow);
            }
        }
    }
    // Japanese statements sink from last stressed mora, done by 80% of the way to last voiced sound
    if(last >= 0 && (punct == 0 || punct == _Period_) && (PitchInterpolator_GetPhonCtrl(s, last) & kJapaneseMora) != 0) {
        int32_t end = n - 1;
        while(end > last && (plan->PhonBuf[end] == _SIL_ || (Tables_GetFeatureFlags(plan->PhonBuf[end]) & kVoicedF) == 0)) {
            end--;
        }
        const int32_t from = start[last] + PitchInterpolator_kBoundaryLag, span = start[end + 1] - start[last];
        for(int32_t k = 0; k < PitchInterpolator_kJapaneseSinkSteps; k++) {
            PitchInterpolator_Shift(levels, from + span * 4 * (2 * k + 1) / (10 * PitchInterpolator_kJapaneseSinkSteps), INT32_MAX, PitchInterpolator_kJapaneseFinalFall / PitchInterpolator_kJapaneseSinkSteps);
        }
    }
}

// Glides through the levels of the clause and finds the level that lands on PitchHz
static void PitchInterpolator_BuildContour(PitchInterpolatorState* s) {
    const ClausePlan* plan  = s->_plan;
    const int32_t     n	    = plan->PhonBufInIndex;
    int32_t*	      start = NULL;
    arrput(start, 0);
    for(int32_t i = 0; i < n; i++) {
        arrput(start, start[i] + plan->DurBuf[i]);
    }
    PitchInterpolator_PitchPoint* levels = NULL;
    PitchInterpolator_PitchPoint* pulls	 = NULL;
    PitchInterpolator_BuildLevels(s, start, &levels, &pulls);
    PitchInterpolator_AddTones(s, start, &levels);

    const size_t  count = arrlenu(levels);
    const int32_t total = start[n];
    int32_t*	  voiced = NULL;
    double	  glide[3];
    size_t	  next = 0;
    double	  level = count > 0 ? levels[0].level : 0.0;
    glide[0] = glide[1] = glide[2] = level;
    arrsetlen(s->_contour, (size_t)total);
    for(int32_t i = 0; i < n; i++) {
        const bool isVoiced = (Tables_GetFeatureFlags(plan->PhonBuf[i]) & kVoicedF) != 0;
        for(int32_t f = start[i]; f < start[i + 1]; f++) {
            while(next < count && levels[next].frame <= f + PitchInterpolator_kGlideLead) {
                level = levels[next++].level;
            }
            if(f == start[i] && i > 0 && plan->PhonBuf[i - 1] == _SIL_) {
                glide[0] = glide[1] = glide[2] = level; // nothing carries over a pause
            }
            double to = level;
            for(int32_t k = 0; k < 3; k++) {
                glide[k] += (to - glide[k]) * PitchInterpolator_kGlideStep;
                to = glide[k];
            }
            const double tilt = plan->Pitch.BaselineTilt * (1.0 - 2.0 * f / total);
            s->_contour[f]    = (int16_t)lround(to + tilt + PitchInterpolator_PullAt(pulls, f + PitchInterpolator_kPullLead) * PitchInterpolator_kUnitsPerSemitone);
            if(isVoiced) {
                arrput(voiced, s->_contour[f]);
            }
        }
    }
    // Speaking pitch is heard from high points, so PitchHz sets level of highest third.
    const int32_t numVoiced = (int32_t)arrlen(voiced);
    const int32_t top	    = (numVoiced + 2) / 3;
    if(numVoiced > 0) {
        qsort(voiced, (size_t)numVoiced, sizeof(*voiced), PitchInterpolator_Descending);
        int64_t sum = 0;
        for(int32_t i = 0; i < top; ++i) sum += voiced[i];
        s->_centre = (int32_t)(sum / top) - PitchInterpolator_kHighPointLevel;
    }
    arrfree(voiced);
    arrfree(levels);
    arrfree(pulls);
    arrfree(start);
}

// Scales contour around clause centre, in pitch units. Past default range lows stay put and height above
// them stretches more the higher it is, and both ends level off within easy reach.
static double PitchInterpolator_Comfort(int32_t offset, double range) {
    const double perSemitone = 256.0 / 12.0;
    double	 st	     = offset * fmin(range, PitchInterpolator_kDefaultRange) / perSemitone;
    if(range > PitchInterpolator_kDefaultRange) {
        double height = fmax(0.0, st - PitchInterpolator_kLivelyFloor);
        st += PitchInterpolator_kLivelyGain * (1.0 - PitchInterpolator_kDefaultRange / range) * height * height;
    }
    if(st > PitchInterpolator_kEasyTop) {
        st = PitchInterpolator_kEasyTop + PitchInterpolator_kTopRoom * (1.0 - exp((PitchInterpolator_kEasyTop - st) / PitchInterpolator_kTopRoom));
    } else if(st < PitchInterpolator_kEasyBottom) {
        st = PitchInterpolator_kEasyBottom - PitchInterpolator_kBottomRoom * (1.0 - exp((st - PitchInterpolator_kEasyBottom) / PitchInterpolator_kBottomRoom));
    }
    return st * perSemitone;
}

static void PitchInterpolator_Interpolate_Pitch(PitchInterpolatorState* s) {
    const ClausePlan* plan = s->_plan;

    if(!s->_singing) {
        int32_t userPitch = (s->_phonIndexTarg >= 0 && s->_phonIndexTarg < (int32_t)arrlenu(plan->UserPitchBuf))
                                ? plan->UserPitchBuf[s->_phonIndexTarg]
                                : 0;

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

        // pitch set by user is not held to comfort range
        double range	 = (double)s->_vpIntonation * (double)s->_vpPitchRange / (65536.0 * 65536.0);
        double contour	 = PitchInterpolator_Comfort(s->_contour[s->_frame] - s->_centre + s->_clauseLevel, range);
        s->_controlF0	 = s->_vpBaselinePitch + (int32_t)lround(contour + userPitch * range);

        // Phoneme onset spikes (range-independent, applied post-scaling)
        s->_controlF0 += s->_phonPitchOffset1;
        s->_phonPitchOffset1 = (int32_t)(((int64_t)s->_phonPitchOffset1 * 98 * PitchInterpolator_kPct) >> 16);
        s->_controlF0 += s->_uvPhonPitchTarg;
        s->_uvPhonPitchTarg = (int32_t)(((int64_t)s->_uvPhonPitchTarg * 98 * PitchInterpolator_kPct) >> 16);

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
            s->_controlF0 += (int32_t)((vibrato * s->_vibratoDepth) >> 16);
        }
    }

    if(s->_controlF0 < 0) {
        s->_controlF0 = 0;
    }

    s->_timeIntoPhonTarg++;
    s->_frame++;
}

