#ifndef SHARPVOX_IDENTITY_PROFILES_H
#define SHARPVOX_IDENTITY_PROFILES_H

#include <stdint.h>

// Solve reads every Nth table bin, 2 halves the per-frame cost with no audible change
#ifndef SVX_ID_BIN_STEP
#define SVX_ID_BIN_STEP 1
#endif

// Voice identity as spectral corrections keyed on articulatory features rather than phonemes
enum {
	IdentityProfiles_kNumFeatures = 13,
	IdentityProfiles_kNumTerms    = IdentityProfiles_kNumFeatures + 1, // features then bias
	IdentityProfiles_kNumBins     = 257,
	IdentityProfiles_kLpcOrder    = 28,
	IdentityProfiles_kSolveStep   = SVX_ID_BIN_STEP,
	IdentityProfiles_kSolveBins   = (IdentityProfiles_kNumBins - 1) / IdentityProfiles_kSolveStep + 1,
	IdentityProfiles_kNumKeys     = 88,
	IdentityProfiles_kNumCepstra  = 41,
	IdentityProfiles_kNumShifts   = 34,
	IdentityProfiles_kNumTonePoints = 8,
	IdentityProfiles_kNumToneKeys   = IdentityProfiles_kNumFeatures + 7 // features, formant terms, bias
};

#ifdef __cplusplus
static_assert((IdentityProfiles_kNumBins - 1) % IdentityProfiles_kSolveStep == 0,
              "SVX_ID_BIN_STEP must divide IdentityProfiles_kNumBins - 1");
#else
_Static_assert((IdentityProfiles_kNumBins - 1) % IdentityProfiles_kSolveStep == 0,
               "SVX_ID_BIN_STEP must divide IdentityProfiles_kNumBins - 1");
#endif

#define IdentityProfiles_kMaxHz 12000.0f
// Allpass warp of the predicted cepstrum, defined at a 24 kHz rate
#define IdentityProfiles_kWarp 0.66f
// Tables in steps of IdentityProfiles_kDbStep dB
#define IdentityProfiles_kDbStep 0.25f

#ifdef __cplusplus
extern "C" {
#endif

// Tone correction linear in articulation, neighbouring sounds, level, pitch and stress, as a warped cepstrum
typedef struct IdentityProfiles_Predictor {
	int8_t Weights[IdentityProfiles_kNumKeys][IdentityProfiles_kNumCepstra];
	float  Step[IdentityProfiles_kNumCepstra];
	int8_t FormantShift[IdentityProfiles_kNumShifts][3]; // per phoneme ID, 1/256 octave
	// Upper tone at kToneHz, dB re 200 to 1000 Hz
	int8_t Tone[IdentityProfiles_kNumToneKeys][IdentityProfiles_kNumTonePoints];  // boost
	int8_t Usual[IdentityProfiles_kNumToneKeys][IdentityProfiles_kNumTonePoints]; // average level without boost
	float  ToneStep, UsualStep;
} IdentityProfiles_Predictor;

// Feature bits per phoneme ID, in order front back high low round rhotic lateral nasal glide stop fricative voiced vowel
extern const uint16_t IdentityProfiles_kPhonFeatures[];
extern const int      IdentityProfiles_kNumPhonFeatures;

extern const int8_t IdentityProfiles_kDan[IdentityProfiles_kNumTerms][IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kDanCap[IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kMika[IdentityProfiles_kNumTerms][IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kMikaCap[IdentityProfiles_kNumBins];
extern const IdentityProfiles_Predictor IdentityProfiles_kReader;
extern const int16_t  IdentityProfiles_kToneHz[IdentityProfiles_kNumTonePoints];

// Correction table for a profile ID, NULL for none
const int8_t (*IdentityProfiles_Get(int16_t id))[IdentityProfiles_kNumBins];

// Per-bin upper bound for the summed correction, keeps rare feature combinations in trained range
const int8_t* IdentityProfiles_GetCap(int16_t id);

// NULL unless the profile predicts its correction instead of using the feature table
const IdentityProfiles_Predictor* IdentityProfiles_GetPredictor(int16_t id);

// Output trim for headroom
float IdentityProfiles_GetGain(int16_t id);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_IDENTITY_PROFILES_H
