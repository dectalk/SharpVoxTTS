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
	IdentityProfiles_kSolveBins   = (IdentityProfiles_kNumBins - 1) / IdentityProfiles_kSolveStep + 1
};

#ifdef __cplusplus
static_assert((IdentityProfiles_kNumBins - 1) % IdentityProfiles_kSolveStep == 0,
              "SVX_ID_BIN_STEP must divide IdentityProfiles_kNumBins - 1");
#else
_Static_assert((IdentityProfiles_kNumBins - 1) % IdentityProfiles_kSolveStep == 0,
               "SVX_ID_BIN_STEP must divide IdentityProfiles_kNumBins - 1");
#endif

#define IdentityProfiles_kMaxHz 12000.0f
// Tables in steps of IdentityProfiles_kDbStep dB
#define IdentityProfiles_kDbStep 0.25f

#ifdef __cplusplus
extern "C" {
#endif

// Feature bits per phoneme ID, in order front back high low round rhotic lateral nasal glide stop fricative voiced vowel
extern const uint16_t IdentityProfiles_kPhonFeatures[];
extern const int      IdentityProfiles_kNumPhonFeatures;

extern const int8_t IdentityProfiles_kDan[IdentityProfiles_kNumTerms][IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kDanCap[IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kMika[IdentityProfiles_kNumTerms][IdentityProfiles_kNumBins];
extern const int8_t IdentityProfiles_kMikaCap[IdentityProfiles_kNumBins];

// Correction table for a profile ID, NULL for none
const int8_t (*IdentityProfiles_Get(int16_t id))[IdentityProfiles_kNumBins];

// Per-bin upper bound for the summed correction, keeps rare feature combinations in trained range
const int8_t* IdentityProfiles_GetCap(int16_t id);

// Output trim for headroom
float IdentityProfiles_GetGain(int16_t id);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_IDENTITY_PROFILES_H
