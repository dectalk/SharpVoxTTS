#include "Tables.hpp"

namespace KonTalk {

	int32_t Tables::PhonemeLanguage(int32_t id) {
		if(id < Tables_kEnglishBlockSize) {
			return Tables_kLangEnglish;
		}
		if(id < Tables_kJapaneseBase + Tables_kJapaneseBlockSize) {
			return Tables_kLangJapanese;
		}
		if(id >= Tables_kPortugueseBase && id < Tables_kPortugueseBase + Tables_kPortugueseBlockSize) {
			return Tables_kLangPortuguese;
		}
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishBlockSize) {
			return Tables_kLangSpanish;
		}
		return -1;
	}
	int32_t Tables::Analog(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishBlockSize) {
			return Tables_SpanishAnalogTable[id - Tables_kSpanishBase];
		}
		return id;
	}

	int32_t Tables::PhonemeLocalIndex(int32_t id) {
		if(id < Tables_kEnglishBlockSize) {
			return id;
		}
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishBlockSize) {
			return id - Tables_kSpanishBase;
		}
		if(id >= Tables_kPortugueseBase) {
			return id - Tables_kPortugueseBase;
		}
		return id - Tables_kJapaneseBase;
	}

	// Per-language table dispatch helpers (do not index arrays directly in engine code).
	uint32_t Tables::GetFeatureFlags(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kPhonemeFeatureFlagsLength) {
			return Tables_PhonemeFeatureFlags[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortuguesePhonemeFeatureFlagsLength) {
				return Tables_PortuguesePhonemeFeatureFlags[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapanesePhonemeFeatureFlagsLength) {
				return Tables_JapanesePhonemeFeatureFlags[local];
			}
		}
		return 0u;
	}

	int16_t Tables::GetMinimumDuration(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kMinimumDurationTableLength) {
			return Tables_MinimumDurationTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortugueseMinimumDurationTableLength) {
				return Tables_PortugueseMinimumDurationTable[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapaneseMinimumDurationTableLength) {
				return Tables_JapaneseMinimumDurationTable[local];
			}
		}
		return 0;
	}

	int16_t Tables::GetMaximumDuration(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kMaximumDurationTableLength) {
			return Tables_MaximumDurationTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortugueseMaximumDurationTableLength) {
				return Tables_PortugueseMaximumDurationTable[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapaneseMaximumDurationTableLength) {
				return Tables_JapaneseMaximumDurationTable[local];
			}
		}
		return 0;
	}

	int16_t Tables::GetForwardRank(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kForwardRankTableLength) {
			return Tables_ForwardRankTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortugueseForwardRankTableLength) {
				return Tables_PortugueseForwardRankTable[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapaneseForwardRankTableLength) {
				return Tables_JapaneseForwardRankTable[local];
			}
		}
		return 0;
	}

	int16_t Tables::GetBackwardRank(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kBackwardRankTableLength) {
			return Tables_BackwardRankTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortugueseBackwardRankTableLength) {
				return Tables_PortugueseBackwardRankTable[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapaneseBackwardRankTableLength) {
				return Tables_JapaneseBackwardRankTable[local];
			}
		}
		return 0;
	}

	int16_t Tables::GetPitch(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kPhonemePitchTableLength) {
			return Tables_PhonemePitchTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			if(local >= 0 && local < Tables_kPortuguesePhonemePitchTableLength) {
				return Tables_PortuguesePhonemePitchTable[local];
			}
		}
		if(id >= Tables_kJapaneseBase) {
			int32_t local = id - Tables_kJapaneseBase;
			if(local >= 0 && local < Tables_kJapanesePhonemePitchTableLength) {
				return Tables_JapanesePhonemePitchTable[local];
			}
		}
		return 0;
	}

	int16_t Tables::GetAmplitudeVoicing(bool male, int32_t id) {
		if(id == Tables_kSpanishBase + 21) {
			// Mexican j is voiceless, voicing reads as an r or g
			return 0;
		}
		id = Analog(id);
		if(male) {
			if(id >= 0 && id < Tables_kMaleAmplitudeVoicingVolumeTableLength) {
				return Tables_MaleAmplitudeVoicingVolumeTable[id];
			}
			if(id >= Tables_kPortugueseBase) {
				int32_t local = id - Tables_kPortugueseBase;
				return (local >= 0 && local < Tables_kPortugueseMaleAmplitudeVoicingVolumeTableLength) ? Tables_PortugueseMaleAmplitudeVoicingVolumeTable[local] : (int16_t)0;
			}
			int32_t local = id - Tables_kJapaneseBase;
			return (local >= 0 && local < Tables_kJapaneseMaleAmplitudeVoicingVolumeTableLength) ? Tables_JapaneseMaleAmplitudeVoicingVolumeTable[local] : (int16_t)0;
		} else {
			if(id >= 0 && id < Tables_kFemaleAmplitudeVoicingVolumeTableLength) {
				return Tables_FemaleAmplitudeVoicingVolumeTable[id];
			}
			if(id >= Tables_kPortugueseBase) {
				int32_t local = id - Tables_kPortugueseBase;
				return (local >= 0 && local < Tables_kPortugueseFemaleAmplitudeVoicingVolumeTableLength) ? Tables_PortugueseFemaleAmplitudeVoicingVolumeTable[local] : (int16_t)0;
			}
			int32_t local = id - Tables_kJapaneseBase;
			return (local >= 0 && local < Tables_kJapaneseFemaleAmplitudeVoicingVolumeTableLength) ? Tables_JapaneseFemaleAmplitudeVoicingVolumeTable[local] : (int16_t)0;
		}
	}

	int16_t Tables::GetNoiseIndex(int32_t id) {
		if(id == Tables_kSpanishBase + 21) {
			// j takes the velar noise shape, energy centred 1-3 kHz
			return Tables_NoiseIndexTable[48];
		}
		id = Analog(id);
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseNoiseIndexTableLength) ? Tables_PortugueseNoiseIndexTable[local] : (int16_t)-1;
		}
		return (id >= 0 && id < Tables_kNoiseIndexTableLength) ? Tables_NoiseIndexTable[id] : (int16_t)-1;
	}

	// Per-language formant dispatch helpers
	int16_t Tables::GetMaleFormant1(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishMaleFormant1FrequencyTableLength) {
			return Tables_SpanishMaleFormant1FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kMaleFormant1FrequencyTableLength) {
			return Tables_MaleFormant1FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleFormant1FrequencyTableLength) ? Tables_PortugueseMaleFormant1FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleFormant1FrequencyTableLength) ? Tables_JapaneseMaleFormant1FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetMaleFormant2(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishMaleFormant2FrequencyTableLength) {
			return Tables_SpanishMaleFormant2FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kMaleFormant2FrequencyTableLength) {
			return Tables_MaleFormant2FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleFormant2FrequencyTableLength) ? Tables_PortugueseMaleFormant2FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleFormant2FrequencyTableLength) ? Tables_JapaneseMaleFormant2FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetMaleFormant3(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishMaleFormant3FrequencyTableLength) {
			return Tables_SpanishMaleFormant3FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kMaleFormant3FrequencyTableLength) {
			return Tables_MaleFormant3FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleFormant3FrequencyTableLength) ? Tables_PortugueseMaleFormant3FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleFormant3FrequencyTableLength) ? Tables_JapaneseMaleFormant3FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetMaleBandwidth1(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kMaleBandwidth1FrequencyTableLength) {
			return Tables_MaleBandwidth1FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleBandwidth1FrequencyTableLength) ? Tables_PortugueseMaleBandwidth1FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleBandwidth1FrequencyTableLength) ? Tables_JapaneseMaleBandwidth1FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetMaleBandwidth2(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kMaleBandwidth2FrequencyTableLength) {
			return Tables_MaleBandwidth2FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleBandwidth2FrequencyTableLength) ? Tables_PortugueseMaleBandwidth2FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleBandwidth2FrequencyTableLength) ? Tables_JapaneseMaleBandwidth2FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetMaleBandwidth3(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kMaleBandwidth3FrequencyTableLength) {
			return Tables_MaleBandwidth3FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseMaleBandwidth3FrequencyTableLength) ? Tables_PortugueseMaleBandwidth3FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseMaleBandwidth3FrequencyTableLength) ? Tables_JapaneseMaleBandwidth3FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleFormant1(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishFemaleFormant1FrequencyTableLength) {
			return Tables_SpanishFemaleFormant1FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kFemaleFormant1FrequencyTableLength) {
			return Tables_FemaleFormant1FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleFormant1FrequencyTableLength) ? Tables_PortugueseFemaleFormant1FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleFormant1FrequencyTableLength) ? Tables_JapaneseFemaleFormant1FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleFormant2(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishFemaleFormant2FrequencyTableLength) {
			return Tables_SpanishFemaleFormant2FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kFemaleFormant2FrequencyTableLength) {
			return Tables_FemaleFormant2FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleFormant2FrequencyTableLength) ? Tables_PortugueseFemaleFormant2FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleFormant2FrequencyTableLength) ? Tables_JapaneseFemaleFormant2FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleFormant3(int32_t id) {
		if(id >= Tables_kSpanishBase && id < Tables_kSpanishBase + Tables_kSpanishFemaleFormant3FrequencyTableLength) {
			return Tables_SpanishFemaleFormant3FrequencyTable[id - Tables_kSpanishBase];
		}
		if(id >= 0 && id < Tables_kFemaleFormant3FrequencyTableLength) {
			return Tables_FemaleFormant3FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleFormant3FrequencyTableLength) ? Tables_PortugueseFemaleFormant3FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleFormant3FrequencyTableLength) ? Tables_JapaneseFemaleFormant3FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleBandwidth1(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kFemaleBandwidth1FrequencyTableLength) {
			return Tables_FemaleBandwidth1FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleBandwidth1FrequencyTableLength) ? Tables_PortugueseFemaleBandwidth1FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleBandwidth1FrequencyTableLength) ? Tables_JapaneseFemaleBandwidth1FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleBandwidth2(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kFemaleBandwidth2FrequencyTableLength) {
			return Tables_FemaleBandwidth2FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleBandwidth2FrequencyTableLength) ? Tables_PortugueseFemaleBandwidth2FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleBandwidth2FrequencyTableLength) ? Tables_JapaneseFemaleBandwidth2FrequencyTable[local] : (int16_t)-1;
	}
	int16_t Tables::GetFemaleBandwidth3(int32_t id) {
		id = Analog(id);
		if(id >= 0 && id < Tables_kFemaleBandwidth3FrequencyTableLength) {
			return Tables_FemaleBandwidth3FrequencyTable[id];
		}
		if(id >= Tables_kPortugueseBase) {
			int32_t local = id - Tables_kPortugueseBase;
			return (local >= 0 && local < Tables_kPortugueseFemaleBandwidth3FrequencyTableLength) ? Tables_PortugueseFemaleBandwidth3FrequencyTable[local] : (int16_t)-1;
		}
		int32_t local = id - Tables_kJapaneseBase;
		return (local >= 0 && local < Tables_kJapaneseFemaleBandwidth3FrequencyTableLength) ? Tables_JapaneseFemaleBandwidth3FrequencyTable[local] : (int16_t)-1;
	}

} // namespace KonTalk
