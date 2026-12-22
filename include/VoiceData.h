#ifndef SHARPVOX_VOICE_DATA_H
#define SHARPVOX_VOICE_DATA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VoiceData {
	// Baseline pitch; JSON voice presets override this.
	int16_t PitchHz; // 208 was an octave high (pre-HzToPitch-fix tuning)
	float TractScale;
	int16_t PitchRange;
	int16_t StressGain;
	int16_t Rate;
	int16_t VoiceType;
	int16_t VGain;
	int16_t AGain;
	int16_t ACycle;

	int16_t TremoloDepth; // 0-100; maps to Frame.TremDepth byte (/100 -> 0.0-1.0)
	int16_t TremoloRate; // 0-200; maps to Frame.TremRate byte (/10 -> 0-20 Hz)

	int16_t Jitter; // 0-100: random cycle-to-cycle F0 perturbation (0=none, 100=+/-5% period)
	int16_t Shimmer; // 0-100: random cycle-to-cycle amplitude perturbation (0=none, 100=+/-20%)
	int16_t Diplophonia; // 0-100: alternating strong/weak pulse pattern -> subharmonic at F0/2
	int16_t FryAmount; // 0-100: vocal fry - random period extension creating irregular creak
	int16_t SubglottalAmt; // 0-100: subglottal resonance coupling (~350 Hz chest cavity texture)
	int16_t IdentityProfile; // 0 none, else IdentityProfiles ID (LPC identity layer)
	int16_t BreathAmt; // 0-100: cycle-synchronous breathiness - open-phase noise via glottal waveform envelope
	int16_t OpenQuotient; // 0=pressed/bright (short open phase), 50=neutral, 100=breathy/dark (long open phase)
	int16_t OQStressLink; // 0-100: effort->pressed (stressed syllables push OQ down - brighter/more harmonic)
	int16_t OQF0Link; // 0-100: F0->breathy (higher pitch pushes OQ up - models head voice / falsetto)
	int16_t LarynxOffset; // Hz: shifts F1-F6 up/down coherently; >0 raised larynx (brighter), <0 lowered (darker/operatic)
	int16_t PharyngealAmt; // 0-100: pharyngeal constriction - F1 up (+1 Hz/unit), F2 dn (-2 Hz/unit)
	int16_t PitchOffsetHz; // Hz: shifts F0 up/down for all speech and singing; transposes explicit notes
	int16_t LipRounding; // -100=spread (F1 up,F2++,F3 up), 0=neutral, +100=rounded (F1 dn,F2--,F3 dn)
	int16_t OnsetHardness; // 0=soft breathy onset (slow ramp), 50=natural, 100=hard glottal attack (instant)

	int16_t F4Freq;
	int16_t F4BW;
	int16_t F5Freq;
	int16_t F5BW;

	int16_t NasalBase;
	int16_t NasalTarg;
	int16_t NasalBW;

	int16_t Locus;
	int16_t BwGain1;
	int16_t BwGain2;
	int16_t BwGain3;
	int16_t F2_Offset;
	int16_t Chorus;
	int16_t NGain;

	int16_t SGain;

	int16_t NasalAmt;

	int16_t RiseAmt;
	int16_t FallAmt;
	int16_t RiseAmt1; // accent peak target above the phrase floor, pitch units
	int16_t FallAmt1;
	int32_t Assertiveness;
	int16_t BaselineFall;
	int16_t StressDurTime;
	int16_t VibratoDepth1Raw;
	int16_t VibratoDepth2Raw;
	int16_t VibratoFreqRaw; // 5.8hz
	int16_t Intonation;

	// Fujisaki intonation model (replaces Taylor-tilt).  Command amplitudes
	// are log-F0 (neper) units; Q16 = 16.16 fixed.
	int32_t FujisakiPhraseAmpQ16; // phrase command amplitude
	int32_t FujisakiPrimaryAccentAmpQ16; // nuclear / primary-stress accent
	int32_t FujisakiHeadAccentAmpQ16; // pre-nuclear head accent (L+H*/H*)
	int32_t FujisakiSecondaryAccentAmpQ16; // pronoun / light stress accent
	int32_t FujisakiEmphaticAccentAmpQ16; // emphatic-stress accent
	int16_t FujisakiMonoAccentDurScalePct; // mono-syllable accent duration scale (100 = 1.0)
	int16_t FujisakiFinalDropPct; // statement final drop (15 -> end ~0.85x)

	int16_t UptalkAmt; // 0-100: sentence-final rising tendency (0=natural fall, 100=strong uptalk/rise)
	int16_t StressEarly; // -50 to +50: stress peak alignment (-50=early/assertive, 0=natural, +50=late/hesitant)
	int16_t BreakStrength; // 0-100: phrase boundary reset strength (0=smooth carry-over, 50=natural, 100=hard reset)
	int16_t EmphasisBoost; // 0-100: extra pitch height for emphatic vs primary stress
	int16_t VocalConfidence; // 0-100: pronoun emphasis - subject pronouns (I/you/he/she/it/we/they) get a rise-fall pitch accent and vowel lengthening
} VoiceData;

// Baseline voice defaults
void VoiceData_Init(VoiceData* v);
// Baseline with the whisper overrides
void VoiceData_InitWhisper(VoiceData* v);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_VOICE_DATA_H
