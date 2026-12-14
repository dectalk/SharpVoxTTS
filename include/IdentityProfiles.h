#pragma once

#include <cstdint>

// Solve reads every Nth table bin, 2 halves the per-frame cost with no audible change
#ifndef SVX_ID_BIN_STEP
#define SVX_ID_BIN_STEP 1
#endif

namespace SharpVox {

	// Voice identity as spectral corrections keyed on articulatory features rather than phonemes
	struct IdentityProfiles {
		static constexpr int   kNumFeatures = 13;
		static constexpr int   kNumTerms    = kNumFeatures + 1; // features then bias
		static constexpr int   kNumBins	    = 257;
		static constexpr float kMaxHz	    = 12000.0f;
		static constexpr int   kLpcOrder    = 28;
		static constexpr int   kSolveStep   = SVX_ID_BIN_STEP;
		static constexpr int   kSolveBins   = (kNumBins - 1) / kSolveStep + 1;
		static_assert((kNumBins - 1) % kSolveStep == 0, "SVX_ID_BIN_STEP must divide kNumBins - 1");

		// Feature bits per phoneme ID, in order front back high low round rhotic lateral nasal glide stop fricative voiced vowel
		static const uint16_t kPhonFeatures[];
		static const int      kNumPhonFeatures;

		// Tables in steps of kDbStep dB
		static constexpr float kDbStep = 0.25f;

		static const int8_t kDan[kNumTerms][kNumBins];
		static const int8_t kDanCap[kNumBins];

		// Correction table for a profile ID, nullptr for none
		static const int8_t (*Get(int16_t id))[kNumBins];

		// Per-bin upper bound for the summed correction, keeps rare feature combinations in trained range
		static const int8_t* GetCap(int16_t id);

		// Vocal effort rule strength (0 off) and output trim for headroom
		static float GetEffort(int16_t id);
		static float GetGain(int16_t id);
	};

} // namespace SharpVox
