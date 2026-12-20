#ifndef SHARPVOX_TABLES_H
#define SHARPVOX_TABLES_H

#include <cstdint>

namespace KonTalk {

	class Tables {
	    public:
		// Control block types
		static constexpr int32_t kFreqType	= 0;
		static constexpr int32_t kBWType	= 1;
		static constexpr int32_t kFNZType	= 2;
		static constexpr int32_t kSourceAmpType = 3;
		static constexpr int32_t kResonAmpType	= 4;

		// Rank types
		static constexpr int32_t kFrontR     = 0;
		static constexpr int32_t kMiddleR    = 1;
		static constexpr int32_t kBackR	     = 2;
		static constexpr int32_t kRoundR     = 3;
		static constexpr int32_t kConsonantR = 4;

		// Misc constants
		static constexpr int32_t k100pct    = 0x10000;
		static constexpr int32_t UseEnvList = 0x8000;

		// Coarticulation types
		static constexpr int32_t kControlType	 = 0;
		static constexpr int32_t kStressType	 = 1;
		static constexpr int32_t kPDType	 = 2;
		static constexpr int32_t kBoundryType	 = 3;
		static constexpr int32_t kWordBoundType	 = 4;
		static constexpr int32_t kTerminatorType = 5;

		// Language identifiers
		static constexpr int32_t kLangEnglish	 = 0;
		static constexpr int32_t kLangJapanese	 = 1;
		static constexpr int32_t kLangPortuguese = 2;
		static constexpr int32_t kLangSpanish	 = 3;

		// Phoneme block layout
		static constexpr int32_t kEnglishBase	      = 0;
		static constexpr int32_t kEnglishCoreSize     = 62; // 0-61 active
		static constexpr int32_t kEnglishBlockSize    = 62; // exactly 62 English phonemes
		static constexpr int32_t kJapaneseBase	      = 62;
		static constexpr int32_t kJapaneseCoreSize    = 5;  // JP_A..JP_O
		static constexpr int32_t kJapaneseBlockSize   = 32; // 62-93 with spare
		static constexpr int32_t kPortugueseBase      = 94;
		static constexpr int32_t kPortugueseCoreSize  = 19; // PT_AA..PT_KH
		static constexpr int32_t kPortugueseBlockSize = 19; // 94-112
		static constexpr int32_t kSpanishBase	      = 113;
		static constexpr int32_t kSpanishCoreSize     = 35; // ES_AA..ES_YOD
		static constexpr int32_t kSpanishBlockSize    = 35; // 113-147

		static int32_t PhonemeLanguage(int32_t id);
		// Spanish IDs resolve to their English or Portuguese counterpart for everything but F1-F3 and B1-B3
		static int32_t Analog(int32_t id);
		static const int16_t SpanishAnalogTable[];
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

		// Packed phoneme feature flags indexed by phoneme ID.
		// 62 entries (0-61 English); see PhonemeDefs.hpp kVowelF etc. for flag layout.
		static constexpr int32_t PhonemeFeatureFlagsLength	     = 62;
		static constexpr int32_t JapanesePhonemeFeatureFlagsLength   = 5;
		static constexpr int32_t PortuguesePhonemeFeatureFlagsLength = 19;
		static const uint32_t	 PhonemeFeatureFlags[];
		static const uint32_t	 JapanesePhonemeFeatureFlags[];
		static const uint32_t	 PortuguesePhonemeFeatureFlags[];

		// MinimumDurationTable[phon] = min duration in ms
		static constexpr int32_t MinimumDurationTableLength	      = 62;
		static constexpr int32_t JapaneseMinimumDurationTableLength   = 5;
		static constexpr int32_t PortugueseMinimumDurationTableLength = 19;
		static const int16_t	 MinimumDurationTable[];
		static const int16_t	 JapaneseMinimumDurationTable[];
		static const int16_t	 PortugueseMinimumDurationTable[];

		// MaximumDurationTable[phon] = max duration in ms
		static constexpr int32_t MaximumDurationTableLength	      = 62;
		static constexpr int32_t JapaneseMaximumDurationTableLength   = 5;
		static constexpr int32_t PortugueseMaximumDurationTableLength = 19;
		static const int16_t	 MaximumDurationTable[];
		static const int16_t	 JapaneseMaximumDurationTable[];
		static const int16_t	 PortugueseMaximumDurationTable[];

		static constexpr int32_t BoundaryDurationTableLength	     = 21;
		static constexpr int32_t ForwardRankTableLength		     = 62;
		static constexpr int32_t JapaneseForwardRankTableLength	     = 5;
		static constexpr int32_t PortugueseForwardRankTableLength    = 19;
		static constexpr int32_t BackwardRankTableLength	     = 62;
		static constexpr int32_t JapaneseBackwardRankTableLength     = 5;
		static constexpr int32_t PortugueseBackwardRankTableLength   = 19;
		static constexpr int32_t DefaultTargetFrequenciesTableLength = 6;
		static constexpr int32_t BurstDurationTableLength	     = 62;
		static const int16_t	 BoundaryDurationTable[];
		static const int16_t	 ForwardRankTable[];
		static const int16_t	 JapaneseForwardRankTable[];
		static const int16_t	 PortugueseForwardRankTable[];
		static const int16_t	 BackwardRankTable[];
		static const int16_t	 JapaneseBackwardRankTable[];
		static const int16_t	 PortugueseBackwardRankTable[];
		static const int16_t	 DefaultTargetFrequenciesTable[];
		static const int16_t	 BurstDurationTable[];

		// English durations as log sums of context factors, hundredths of a neper (van Santen 1992, 1994)
		static const int8_t VowelDuration[35][3][3];
		static const int8_t VowelDurationStress[3][3][2];
		static const int8_t VowelDurationBefore[14];
		static const int8_t VowelDurationSyllable[3][2];
		static const int8_t VowelDurationAfter[3][18];
		static const int8_t ConsonantDuration[32][8];
		static const int8_t ConsonantDurationAfter[6][23];
		static const int8_t ConsonantDurationBefore[6][14];
		static const int8_t ConsonantDurationStress[6][3][3];
		static const int8_t ConsonantDurationPhrase[3][2][10];
		static const int8_t ConsonantDurationWord[3];
		static constexpr double kVowelDurationBase = 4.2861; // log ms
		static constexpr double kConsonantDurationBase = 4.1048;

		static constexpr int32_t PhonemePitchTableLength	   = 62;
		static constexpr int32_t JapanesePhonemePitchTableLength   = 5;
		static constexpr int32_t PortuguesePhonemePitchTableLength = 19;
		static const int16_t	 PhonemePitchTable[];
		static const int16_t	 JapanesePhonemePitchTable[];
		static const int16_t	 PortuguesePhonemePitchTable[];

		static constexpr int32_t NoiseIndexTableLength				   = 62;
		static constexpr int32_t PortugueseNoiseIndexTableLength		   = 19;
		static constexpr int32_t MaleFormant1FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleFormant1FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleFormant1FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleFormant1FrequencyTableLength	   = 19;
		static constexpr int32_t MaleFormant2FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleFormant2FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleFormant2FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleFormant2FrequencyTableLength	   = 19;
		static constexpr int32_t MaleFormant3FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleFormant3FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleFormant3FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleFormant3FrequencyTableLength	   = 19;
		static constexpr int32_t MaleBandwidth1FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleBandwidth1FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleBandwidth1FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleBandwidth1FrequencyTableLength	   = 19;
		static constexpr int32_t MaleBandwidth2FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleBandwidth2FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleBandwidth2FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleBandwidth2FrequencyTableLength	   = 19;
		static constexpr int32_t MaleBandwidth3FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseMaleBandwidth3FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishMaleBandwidth3FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseMaleBandwidth3FrequencyTableLength	   = 19;
		static constexpr int32_t MaleAmplitudeVoicingVolumeTableLength		   = 62;
		static constexpr int32_t JapaneseMaleAmplitudeVoicingVolumeTableLength	   = 5;
		static constexpr int32_t PortugueseMaleAmplitudeVoicingVolumeTableLength   = 19;
		static constexpr int32_t FemaleFormant1FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleFormant1FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleFormant1FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleFormant1FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleFormant2FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleFormant2FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleFormant2FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleFormant2FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleFormant3FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleFormant3FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleFormant3FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleFormant3FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleBandwidth1FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleBandwidth1FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleBandwidth1FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleBandwidth1FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleBandwidth2FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleBandwidth2FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleBandwidth2FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleBandwidth2FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleBandwidth3FrequencyTableLength		   = 62;
		static constexpr int32_t JapaneseFemaleBandwidth3FrequencyTableLength	   = 5;
		static constexpr int32_t SpanishFemaleBandwidth3FrequencyTableLength	   = 35;
		static constexpr int32_t PortugueseFemaleBandwidth3FrequencyTableLength	   = 19;
		static constexpr int32_t FemaleAmplitudeVoicingVolumeTableLength	   = 62;
		static constexpr int32_t JapaneseFemaleAmplitudeVoicingVolumeTableLength   = 5;
		static constexpr int32_t PortugueseFemaleAmplitudeVoicingVolumeTableLength = 19;
		static constexpr int32_t LogarithmicToLinearTableLength			   = 32;
		static constexpr int32_t LogarithmBase2TableLength			   = 512;
		// Maps each of the 15 control block indices (kF1..kAB) to its type.
		static constexpr int32_t ControlBlockTypeTableLength = 15;
		static const int16_t	 NoiseIndexTable[];
		static const int16_t	 PortugueseNoiseIndexTable[];
		static const int16_t	 MaleFormant1FrequencyTable[];
		static const int16_t	 JapaneseMaleFormant1FrequencyTable[];
		static const int16_t	 PortugueseMaleFormant1FrequencyTable[];
		static const int16_t	 SpanishMaleFormant1FrequencyTable[];
		static const int16_t	 MaleFormant2FrequencyTable[];
		static const int16_t	 JapaneseMaleFormant2FrequencyTable[];
		static const int16_t	 PortugueseMaleFormant2FrequencyTable[];
		static const int16_t	 SpanishMaleFormant2FrequencyTable[];
		static const int16_t	 MaleFormant3FrequencyTable[];
		static const int16_t	 JapaneseMaleFormant3FrequencyTable[];
		static const int16_t	 PortugueseMaleFormant3FrequencyTable[];
		static const int16_t	 SpanishMaleFormant3FrequencyTable[];
		static const int16_t	 MaleBandwidth1FrequencyTable[];
		static const int16_t	 JapaneseMaleBandwidth1FrequencyTable[];
		static const int16_t	 PortugueseMaleBandwidth1FrequencyTable[];
		static const int16_t	 SpanishMaleBandwidth1FrequencyTable[];
		static const int16_t	 MaleBandwidth2FrequencyTable[];
		static const int16_t	 JapaneseMaleBandwidth2FrequencyTable[];
		static const int16_t	 PortugueseMaleBandwidth2FrequencyTable[];
		static const int16_t	 SpanishMaleBandwidth2FrequencyTable[];
		static const int16_t	 MaleBandwidth3FrequencyTable[];
		static const int16_t	 JapaneseMaleBandwidth3FrequencyTable[];
		static const int16_t	 PortugueseMaleBandwidth3FrequencyTable[];
		static const int16_t	 SpanishMaleBandwidth3FrequencyTable[];
		static const int16_t	 MaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 JapaneseMaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 PortugueseMaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 FemaleFormant1FrequencyTable[];
		static const int16_t	 JapaneseFemaleFormant1FrequencyTable[];
		static const int16_t	 PortugueseFemaleFormant1FrequencyTable[];
		static const int16_t	 SpanishFemaleFormant1FrequencyTable[];
		static const int16_t	 FemaleFormant2FrequencyTable[];
		static const int16_t	 JapaneseFemaleFormant2FrequencyTable[];
		static const int16_t	 PortugueseFemaleFormant2FrequencyTable[];
		static const int16_t	 SpanishFemaleFormant2FrequencyTable[];
		static const int16_t	 FemaleFormant3FrequencyTable[];
		static const int16_t	 JapaneseFemaleFormant3FrequencyTable[];
		static const int16_t	 PortugueseFemaleFormant3FrequencyTable[];
		static const int16_t	 SpanishFemaleFormant3FrequencyTable[];
		static const int16_t	 FemaleBandwidth1FrequencyTable[];
		static const int16_t	 JapaneseFemaleBandwidth1FrequencyTable[];
		static const int16_t	 PortugueseFemaleBandwidth1FrequencyTable[];
		static const int16_t	 SpanishFemaleBandwidth1FrequencyTable[];
		static const int16_t	 FemaleBandwidth2FrequencyTable[];
		static const int16_t	 JapaneseFemaleBandwidth2FrequencyTable[];
		static const int16_t	 PortugueseFemaleBandwidth2FrequencyTable[];
		static const int16_t	 SpanishFemaleBandwidth2FrequencyTable[];
		static const int16_t	 FemaleBandwidth3FrequencyTable[];
		static const int16_t	 JapaneseFemaleBandwidth3FrequencyTable[];
		static const int16_t	 PortugueseFemaleBandwidth3FrequencyTable[];
		static const int16_t	 SpanishFemaleBandwidth3FrequencyTable[];
		static const int16_t	 FemaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 JapaneseFemaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 PortugueseFemaleAmplitudeVoicingVolumeTable[];
		static const int16_t	 LogarithmicToLinearTable[];
		static const int16_t	 LogarithmBase2Table[];
		static const int16_t	 ControlBlockTypeTable[];

		// Locus tables: each consonant phoneme has 9 entries [F1_locus,F1_pct,F1_time, F2_locus,F2_pct,F2_time, F3_locus,F3_pct,F3_time].
		// locus_freq: Hz value toward which the formant transitions at the C boundary.
		// locus_pct: how far (0-100%) the onset/offset moves toward the locus.
		// trans_time_ms: transition duration in ms.
		// Locus frequencies sourced from:
		//   Klatt, D.H. (1980). Software for a cascade/parallel formant synthesizer.
		//   J. Acoust. Soc. Am., 67(3), 971-995. Table III.
		// locus_pct and trans_time_ms retained from prior empirical tuning.
		static constexpr int32_t MaleLocusTableLength	= 450;
		static constexpr int32_t FemaleLocusTableLength = 450;
		static const int16_t	 MaleLocusTable[];
		static const int16_t	 FemaleLocusTable[];

		// FrontLocusTable[phonId] = byte offset into MaleLocusTable/FemaleLocusTable for front-vowel context.
		// MiddleLocusTable/BackLocusTable: same layout for mid/back vowel contexts. -1 = no locus data.
		static constexpr int32_t FrontLocusTableLength	= 56;
		static constexpr int32_t MiddleLocusTableLength = 56;
		static constexpr int32_t BackLocusTableLength	= 56;
		static const int16_t	 FrontLocusTable[];
		static const int16_t	 MiddleLocusTable[];
		static const int16_t	 BackLocusTable[];

		static constexpr int32_t MaleNoiseAmplitudeTableLength	 = 456;
		static constexpr int32_t FemaleNoiseAmplitudeTableLength = 456;
		static constexpr int32_t ReciprocalTableLength		 = 100;
		static constexpr int32_t MaleEnvelopeTableLength	 = 188;
		static constexpr int32_t FemaleEnvelopeTableLength	 = 200;
		static const int16_t	 MaleNoiseAmplitudeTable[];
		static const int16_t	 FemaleNoiseAmplitudeTable[];
		static const uint32_t	 ReciprocalTable[];
		static const int16_t	 MaleEnvelopeTable[];
		static const int16_t	 FemaleEnvelopeTable[];
	};

} // namespace KonTalk

#endif // SHARPVOX_TABLES_H
