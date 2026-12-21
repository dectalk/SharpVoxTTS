#ifndef SHARPVOX_TABLES_HPP
#define SHARPVOX_TABLES_HPP

#include <cstdint>
#include "Tables.h"

namespace KonTalk {

	class Tables {
	    public:
		static int32_t PhonemeLanguage(int32_t id);
		// Spanish IDs resolve to their English or Portuguese counterpart for everything but F1-F3 and B1-B3
		static int32_t Analog(int32_t id);
		static int32_t PhonemeLocalIndex(int32_t id);

		// Per-language table dispatch helpers (do not index arrays directly in engine code).
		static uint32_t GetFeatureFlags(int32_t id);
		static int16_t	GetMinimumDuration(int32_t id);
		static int16_t	GetMaximumDuration(int32_t id);
		static int16_t	GetForwardRank(int32_t id);
		static int16_t	GetBackwardRank(int32_t id);
		static int16_t	GetPitch(int32_t id);
		static int16_t	GetAmplitudeVoicing(bool male, int32_t id);
		static int16_t	GetNoiseIndex(int32_t id);

		// Per-language formant dispatch helpers
		static int16_t GetMaleFormant1(int32_t id);
		static int16_t GetMaleFormant2(int32_t id);
		static int16_t GetMaleFormant3(int32_t id);
		static int16_t GetMaleBandwidth1(int32_t id);
		static int16_t GetMaleBandwidth2(int32_t id);
		static int16_t GetMaleBandwidth3(int32_t id);
		static int16_t GetFemaleFormant1(int32_t id);
		static int16_t GetFemaleFormant2(int32_t id);
		static int16_t GetFemaleFormant3(int32_t id);
		static int16_t GetFemaleBandwidth1(int32_t id);
		static int16_t GetFemaleBandwidth2(int32_t id);
		static int16_t GetFemaleBandwidth3(int32_t id);
	};

} // namespace KonTalk

#endif // SHARPVOX_TABLES_HPP
