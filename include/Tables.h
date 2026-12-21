#ifndef SHARPVOX_TABLES_H
#define SHARPVOX_TABLES_H

#include <stdbool.h>
#include <stdint.h>

// Control block types
#define Tables_kFreqType ((int32_t)0)
#define Tables_kBWType ((int32_t)1)
#define Tables_kFNZType ((int32_t)2)
#define Tables_kSourceAmpType ((int32_t)3)
#define Tables_kResonAmpType ((int32_t)4)

// Rank types
#define Tables_kFrontR ((int32_t)0)
#define Tables_kMiddleR ((int32_t)1)
#define Tables_kBackR ((int32_t)2)
#define Tables_kRoundR ((int32_t)3)
#define Tables_kConsonantR ((int32_t)4)

// Misc constants
#define Tables_k100pct ((int32_t)0x10000)
#define Tables_kUseEnvList ((int32_t)0x8000)

// Coarticulation types
#define Tables_kControlType ((int32_t)0)
#define Tables_kStressType ((int32_t)1)
#define Tables_kPDType ((int32_t)2)
#define Tables_kBoundryType ((int32_t)3)
#define Tables_kWordBoundType ((int32_t)4)
#define Tables_kTerminatorType ((int32_t)5)

// Language identifiers
#define Tables_kLangEnglish ((int32_t)0)
#define Tables_kLangJapanese ((int32_t)1)
#define Tables_kLangPortuguese ((int32_t)2)
#define Tables_kLangSpanish ((int32_t)3)

// Phoneme block layout
#define Tables_kEnglishBase ((int32_t)0)
#define Tables_kEnglishCoreSize ((int32_t)62) // 0-61 active
#define Tables_kEnglishBlockSize ((int32_t)62) // exactly 62 English phonemes
#define Tables_kJapaneseBase ((int32_t)62)
#define Tables_kJapaneseCoreSize ((int32_t)5) // JP_A..JP_O
#define Tables_kJapaneseBlockSize ((int32_t)32) // 62-93 with spare
#define Tables_kPortugueseBase ((int32_t)94)
#define Tables_kPortugueseCoreSize ((int32_t)19) // PT_AA..PT_KH
#define Tables_kPortugueseBlockSize ((int32_t)19) // 94-112
#define Tables_kSpanishBase ((int32_t)113)
#define Tables_kSpanishCoreSize ((int32_t)35) // ES_AA..ES_YOD
#define Tables_kSpanishBlockSize ((int32_t)35) // 113-147

// Packed phoneme feature flags indexed by phoneme ID.
// 62 entries (0-61 English); see PhonemeDefs.hpp kVowelF etc. for flag layout.
#define Tables_kPhonemeFeatureFlagsLength ((int32_t)62)
#define Tables_kJapanesePhonemeFeatureFlagsLength ((int32_t)5)
#define Tables_kPortuguesePhonemeFeatureFlagsLength ((int32_t)19)

// MinimumDurationTable[phon] = min duration in ms
#define Tables_kMinimumDurationTableLength ((int32_t)62)
#define Tables_kJapaneseMinimumDurationTableLength ((int32_t)5)
#define Tables_kPortugueseMinimumDurationTableLength ((int32_t)19)

// MaximumDurationTable[phon] = max duration in ms
#define Tables_kMaximumDurationTableLength ((int32_t)62)
#define Tables_kJapaneseMaximumDurationTableLength ((int32_t)5)
#define Tables_kPortugueseMaximumDurationTableLength ((int32_t)19)

#define Tables_kBoundaryDurationTableLength ((int32_t)21)
#define Tables_kForwardRankTableLength ((int32_t)62)
#define Tables_kJapaneseForwardRankTableLength ((int32_t)5)
#define Tables_kPortugueseForwardRankTableLength ((int32_t)19)
#define Tables_kBackwardRankTableLength ((int32_t)62)
#define Tables_kJapaneseBackwardRankTableLength ((int32_t)5)
#define Tables_kPortugueseBackwardRankTableLength ((int32_t)19)
#define Tables_kDefaultTargetFrequenciesTableLength ((int32_t)6)
#define Tables_kBurstDurationTableLength ((int32_t)62)
#define Tables_kVowelDurationBase 4.2861 // log ms
#define Tables_kConsonantDurationBase 4.1048

#define Tables_kPhonemePitchTableLength ((int32_t)62)
#define Tables_kJapanesePhonemePitchTableLength ((int32_t)5)
#define Tables_kPortuguesePhonemePitchTableLength ((int32_t)19)

#define Tables_kNoiseIndexTableLength ((int32_t)62)
#define Tables_kPortugueseNoiseIndexTableLength ((int32_t)19)
#define Tables_kMaleFormant1FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleFormant1FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleFormant1FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleFormant1FrequencyTableLength ((int32_t)19)
#define Tables_kMaleFormant2FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleFormant2FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleFormant2FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleFormant2FrequencyTableLength ((int32_t)19)
#define Tables_kMaleFormant3FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleFormant3FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleFormant3FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleFormant3FrequencyTableLength ((int32_t)19)
#define Tables_kMaleBandwidth1FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleBandwidth1FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleBandwidth1FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleBandwidth1FrequencyTableLength ((int32_t)19)
#define Tables_kMaleBandwidth2FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleBandwidth2FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleBandwidth2FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleBandwidth2FrequencyTableLength ((int32_t)19)
#define Tables_kMaleBandwidth3FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseMaleBandwidth3FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishMaleBandwidth3FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseMaleBandwidth3FrequencyTableLength ((int32_t)19)
#define Tables_kMaleAmplitudeVoicingVolumeTableLength ((int32_t)62)
#define Tables_kJapaneseMaleAmplitudeVoicingVolumeTableLength ((int32_t)5)
#define Tables_kPortugueseMaleAmplitudeVoicingVolumeTableLength ((int32_t)19)
#define Tables_kFemaleFormant1FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleFormant1FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleFormant1FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleFormant1FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleFormant2FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleFormant2FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleFormant2FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleFormant2FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleFormant3FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleFormant3FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleFormant3FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleFormant3FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleBandwidth1FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleBandwidth1FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleBandwidth1FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleBandwidth1FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleBandwidth2FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleBandwidth2FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleBandwidth2FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleBandwidth2FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleBandwidth3FrequencyTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleBandwidth3FrequencyTableLength ((int32_t)5)
#define Tables_kSpanishFemaleBandwidth3FrequencyTableLength ((int32_t)35)
#define Tables_kPortugueseFemaleBandwidth3FrequencyTableLength ((int32_t)19)
#define Tables_kFemaleAmplitudeVoicingVolumeTableLength ((int32_t)62)
#define Tables_kJapaneseFemaleAmplitudeVoicingVolumeTableLength ((int32_t)5)
#define Tables_kPortugueseFemaleAmplitudeVoicingVolumeTableLength ((int32_t)19)
#define Tables_kLogarithmicToLinearTableLength ((int32_t)32)
#define Tables_kLogarithmBase2TableLength ((int32_t)512)
// Maps each of the 15 control block indices (kF1..kAB) to its type.
#define Tables_kControlBlockTypeTableLength ((int32_t)15)

// Locus tables: each consonant phoneme has 9 entries [F1_locus,F1_pct,F1_time, F2_locus,F2_pct,F2_time, F3_locus,F3_pct,F3_time].
// locus_freq: Hz value toward which the formant transitions at the C boundary.
// locus_pct: how far (0-100%) the onset/offset moves toward the locus.
// trans_time_ms: transition duration in ms.
// Locus frequencies sourced from:
//   Klatt, D.H. (1980). Software for a cascade/parallel formant synthesizer.
//   J. Acoust. Soc. Am., 67(3), 971-995. Table III.
// locus_pct and trans_time_ms retained from prior empirical tuning.
#define Tables_kMaleLocusTableLength ((int32_t)450)
#define Tables_kFemaleLocusTableLength ((int32_t)450)

// FrontLocusTable[phonId] = byte offset into MaleLocusTable/FemaleLocusTable for front-vowel context.
// MiddleLocusTable/BackLocusTable: same layout for mid/back vowel contexts. -1 = no locus data.
#define Tables_kFrontLocusTableLength ((int32_t)56)
#define Tables_kMiddleLocusTableLength ((int32_t)56)
#define Tables_kBackLocusTableLength ((int32_t)56)

#define Tables_kMaleNoiseAmplitudeTableLength ((int32_t)456)
#define Tables_kFemaleNoiseAmplitudeTableLength ((int32_t)456)
#define Tables_kReciprocalTableLength ((int32_t)100)
#define Tables_kMaleEnvelopeTableLength ((int32_t)188)
#define Tables_kFemaleEnvelopeTableLength ((int32_t)200)

#ifdef __cplusplus
extern "C" {
#endif

extern const int16_t Tables_SpanishAnalogTable[];
extern const uint32_t Tables_PhonemeFeatureFlags[];
extern const uint32_t Tables_JapanesePhonemeFeatureFlags[];
extern const uint32_t Tables_PortuguesePhonemeFeatureFlags[];
extern const int16_t Tables_MinimumDurationTable[];
extern const int16_t Tables_JapaneseMinimumDurationTable[];
extern const int16_t Tables_PortugueseMinimumDurationTable[];
extern const int16_t Tables_MaximumDurationTable[];
extern const int16_t Tables_JapaneseMaximumDurationTable[];
extern const int16_t Tables_PortugueseMaximumDurationTable[];
extern const int16_t Tables_BoundaryDurationTable[];
extern const int16_t Tables_ForwardRankTable[];
extern const int16_t Tables_JapaneseForwardRankTable[];
extern const int16_t Tables_PortugueseForwardRankTable[];
extern const int16_t Tables_BackwardRankTable[];
extern const int16_t Tables_JapaneseBackwardRankTable[];
extern const int16_t Tables_PortugueseBackwardRankTable[];
extern const int16_t Tables_DefaultTargetFrequenciesTable[];
extern const int16_t Tables_BurstDurationTable[];

// English durations as log sums of context factors, hundredths of a neper (van Santen 1992, 1994)
extern const int8_t Tables_VowelDuration[35][3][3];
extern const int8_t Tables_VowelDurationStress[3][3][2];
extern const int8_t Tables_VowelDurationBefore[14];
extern const int8_t Tables_VowelDurationSyllable[3][2];
extern const int8_t Tables_VowelDurationAfter[3][18];
extern const int8_t Tables_ConsonantDuration[32][8];
extern const int8_t Tables_ConsonantDurationAfter[6][23];
extern const int8_t Tables_ConsonantDurationBefore[6][14];
extern const int8_t Tables_ConsonantDurationStress[6][3][3];
extern const int8_t Tables_ConsonantDurationPhrase[3][2][10];
extern const int8_t Tables_ConsonantDurationWord[3];
extern const int16_t Tables_PhonemePitchTable[];
extern const int16_t Tables_JapanesePhonemePitchTable[];
extern const int16_t Tables_PortuguesePhonemePitchTable[];
extern const int16_t Tables_NoiseIndexTable[];
extern const int16_t Tables_PortugueseNoiseIndexTable[];
extern const int16_t Tables_MaleFormant1FrequencyTable[];
extern const int16_t Tables_JapaneseMaleFormant1FrequencyTable[];
extern const int16_t Tables_PortugueseMaleFormant1FrequencyTable[];
extern const int16_t Tables_SpanishMaleFormant1FrequencyTable[];
extern const int16_t Tables_MaleFormant2FrequencyTable[];
extern const int16_t Tables_JapaneseMaleFormant2FrequencyTable[];
extern const int16_t Tables_PortugueseMaleFormant2FrequencyTable[];
extern const int16_t Tables_SpanishMaleFormant2FrequencyTable[];
extern const int16_t Tables_MaleFormant3FrequencyTable[];
extern const int16_t Tables_JapaneseMaleFormant3FrequencyTable[];
extern const int16_t Tables_PortugueseMaleFormant3FrequencyTable[];
extern const int16_t Tables_SpanishMaleFormant3FrequencyTable[];
extern const int16_t Tables_MaleBandwidth1FrequencyTable[];
extern const int16_t Tables_JapaneseMaleBandwidth1FrequencyTable[];
extern const int16_t Tables_PortugueseMaleBandwidth1FrequencyTable[];
extern const int16_t Tables_SpanishMaleBandwidth1FrequencyTable[];
extern const int16_t Tables_MaleBandwidth2FrequencyTable[];
extern const int16_t Tables_JapaneseMaleBandwidth2FrequencyTable[];
extern const int16_t Tables_PortugueseMaleBandwidth2FrequencyTable[];
extern const int16_t Tables_SpanishMaleBandwidth2FrequencyTable[];
extern const int16_t Tables_MaleBandwidth3FrequencyTable[];
extern const int16_t Tables_JapaneseMaleBandwidth3FrequencyTable[];
extern const int16_t Tables_PortugueseMaleBandwidth3FrequencyTable[];
extern const int16_t Tables_SpanishMaleBandwidth3FrequencyTable[];
extern const int16_t Tables_MaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_JapaneseMaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_PortugueseMaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_FemaleFormant1FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleFormant1FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleFormant1FrequencyTable[];
extern const int16_t Tables_SpanishFemaleFormant1FrequencyTable[];
extern const int16_t Tables_FemaleFormant2FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleFormant2FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleFormant2FrequencyTable[];
extern const int16_t Tables_SpanishFemaleFormant2FrequencyTable[];
extern const int16_t Tables_FemaleFormant3FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleFormant3FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleFormant3FrequencyTable[];
extern const int16_t Tables_SpanishFemaleFormant3FrequencyTable[];
extern const int16_t Tables_FemaleBandwidth1FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleBandwidth1FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleBandwidth1FrequencyTable[];
extern const int16_t Tables_SpanishFemaleBandwidth1FrequencyTable[];
extern const int16_t Tables_FemaleBandwidth2FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleBandwidth2FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleBandwidth2FrequencyTable[];
extern const int16_t Tables_SpanishFemaleBandwidth2FrequencyTable[];
extern const int16_t Tables_FemaleBandwidth3FrequencyTable[];
extern const int16_t Tables_JapaneseFemaleBandwidth3FrequencyTable[];
extern const int16_t Tables_PortugueseFemaleBandwidth3FrequencyTable[];
extern const int16_t Tables_SpanishFemaleBandwidth3FrequencyTable[];
extern const int16_t Tables_FemaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_JapaneseFemaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_PortugueseFemaleAmplitudeVoicingVolumeTable[];
extern const int16_t Tables_LogarithmicToLinearTable[];
extern const int16_t Tables_LogarithmBase2Table[];
extern const int16_t Tables_ControlBlockTypeTable[];
extern const int16_t Tables_MaleLocusTable[];
extern const int16_t Tables_FemaleLocusTable[];
extern const int16_t Tables_FrontLocusTable[];
extern const int16_t Tables_MiddleLocusTable[];
extern const int16_t Tables_BackLocusTable[];
extern const int16_t Tables_MaleNoiseAmplitudeTable[];
extern const int16_t Tables_FemaleNoiseAmplitudeTable[];
extern const uint32_t Tables_ReciprocalTable[];
extern const int16_t Tables_MaleEnvelopeTable[];
extern const int16_t Tables_FemaleEnvelopeTable[];

int32_t Tables_PhonemeLanguage(int32_t id);
// Spanish IDs resolve to their English or Portuguese counterpart for everything but F1-F3 and B1-B3
int32_t Tables_Analog(int32_t id);
int32_t Tables_PhonemeLocalIndex(int32_t id);

// Per-language table dispatch helpers (do not index arrays directly in engine code).
uint32_t Tables_GetFeatureFlags(int32_t id);
int16_t Tables_GetMinimumDuration(int32_t id);
int16_t Tables_GetMaximumDuration(int32_t id);
int16_t Tables_GetForwardRank(int32_t id);
int16_t Tables_GetBackwardRank(int32_t id);
int16_t Tables_GetPitch(int32_t id);
int16_t Tables_GetAmplitudeVoicing(bool male, int32_t id);
int16_t Tables_GetNoiseIndex(int32_t id);

// Per-language formant dispatch helpers
int16_t Tables_GetMaleFormant1(int32_t id);
int16_t Tables_GetMaleFormant2(int32_t id);
int16_t Tables_GetMaleFormant3(int32_t id);
int16_t Tables_GetMaleBandwidth1(int32_t id);
int16_t Tables_GetMaleBandwidth2(int32_t id);
int16_t Tables_GetMaleBandwidth3(int32_t id);
int16_t Tables_GetFemaleFormant1(int32_t id);
int16_t Tables_GetFemaleFormant2(int32_t id);
int16_t Tables_GetFemaleFormant3(int32_t id);
int16_t Tables_GetFemaleBandwidth1(int32_t id);
int16_t Tables_GetFemaleBandwidth2(int32_t id);
int16_t Tables_GetFemaleBandwidth3(int32_t id);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_TABLES_H
