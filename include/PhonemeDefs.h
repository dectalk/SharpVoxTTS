#ifndef SHARPVOX_PHONEME_DEFS_H
#define SHARPVOX_PHONEME_DEFS_H

#include <stdint.h>

// Shared phoneme IDs, stream opcodes, control flags, and feature flags.
// Single source of truth; all tables across the engine are indexed by these values.

#ifdef __cplusplus
#define SVX_ENUM_TYPE(type) : type
#else
#define SVX_ENUM_TYPE(type)
#endif

enum SVX_ENUM_TYPE(int16_t) {
	// Phoneme IDs
	_IY_ = 0,
	_IH_ = 1, // close/near-close front
	_EH_ = 2,
	_AE_ = 3, // open-mid/near-open front
	_IX_ = 4,
	_AX_ = 5, // central: reduced-i, schwa
	_ER_ = 6,
	_AH_ = 7, // r-colored mid-central, open-mid back
	_AA_ = 8,
	_AO_ = 9, // open back, open-mid back rounded
	_UH_ = 10,
	_UW_ = 11, // near-close/close back rounded
	_EY_ = 12,
	_AY_ = 13, // diphthongs
	_OY_ = 14,
	_AW_ = 15,
	_OW_ = 16,
	_YU_ = 17,
	_IR_ = 18,
	_XR_ = 19, // r-colored vowels
	_AR_ = 20,
	_OR_ = 21,
	_UR_ = 22,
	_SIL_ = 23, // silence
	_M_ = 24,
	_N_ = 25, // nasals
	_NG_ = 26,
	_W_ = 27, // velar nasal; bilabial-velar approx.
	_Y_ = 28,
	_R_ = 29, // approximants
	_L_ = 30,
	_RX_ = 31, // lateral; syllabic r
	_LX_ = 32,
	_EL_ = 33, // syllabic consonants
	_EN_ = 34,
	_F_ = 35, // syllabic n; labiodental fric.
	_V_ = 36,
	_TH_ = 37, // fricatives
	_DH_ = 38,
	_S_ = 39,
	_Z_ = 40,
	_SH_ = 41,
	_ZH_ = 42,
	_HH_ = 43, // glottal fricative
	_P_ = 44,
	_B_ = 45, // plosives
	_T_ = 46,
	_D_ = 47,
	_K_ = 48,
	_G_ = 49,
	_CH_ = 50,
	_JH_ = 51, // affricates
	_TX_ = 52,
	_DX_ = 53, // allophones
	_QX_ = 54,
	_DD_ = 55,
	// Extra vowel target phonemes (no glide): English block 56-61
	_AYX_ = 56,
	_EYX_ = 57, // AY/EY targets
	_OYX_ = 58,
	_AWX_ = 59, // OY/AW targets
	_OWX_ = 60,
	_YUX_ = 61, // OW/YU targets
	// Japanese phonemes: block 62-66 (local indices 0-4 = JP_A..JP_O)
	_JP_A_ = 62,
	_JP_I_ = 63,
	_JP_U_ = 64,
	_JP_E_ = 65,
	_JP_O_ = 66,
	_Comma_ = 67,
	_Period_ = 68,
	_Quest_ = 69,
	_Exclam_ = 70,
	_Tilde_ = 71,
	_Ellipsis_ = 72,
	// brazilian Portuguese phonemes: block 94-112 (local indices 0-18 = PT_AA..PT_KH)
	_PT_AA_ = 94,
	_PT_EY_ = 95,
	_PT_EH_ = 96,
	_PT_IY_ = 97,
	_PT_OW_ = 98,
	_PT_AO_ = 99,
	_PT_UW_ = 100,
	_PT_AX_ = 101,
	_PT_IH_ = 102,
	_PT_UH_ = 103,
	_PT_AXN_ = 104,
	_PT_EYN_ = 105,
	_PT_IYN_ = 106,
	_PT_OWN_ = 107,
	_PT_UWN_ = 108,
	_PT_YN_ = 109,
	_PT_WN_ = 110,
	_PT_DX_ = 111,
	_PT_KH_ = 112,
	// Spanish phonemes, block 113-147, vowels then consonants in formant table order
	_ES_AA_ = 113,
	_ES_EY_ = 114,
	_ES_IY_ = 115,
	_ES_OW_ = 116,
	_ES_UW_ = 117,
	_ES_P_ = 118,
	_ES_B_ = 119,
	_ES_T_ = 120,
	_ES_D_ = 121,
	_ES_K_ = 122,
	_ES_G_ = 123,
	_ES_F_ = 124,
	_ES_V_ = 125,
	_ES_TH_ = 126,
	_ES_DH_ = 127,
	_ES_S_ = 128,
	_ES_Z_ = 129,
	_ES_SH_ = 130,
	_ES_ZH_ = 131,
	_ES_CH_ = 132,
	_ES_JH_ = 133,
	_ES_X_ = 134,
	_ES_M_ = 135,
	_ES_N_ = 136,
	_ES_NY_ = 137,
	_ES_NG_ = 138,
	_ES_L_ = 139,
	_ES_LY_ = 140,
	_ES_R_ = 141,
	_ES_RR_ = 142,
	_ES_Y_ = 143,
	_ES_W_ = 144,
	_ES_BETA_ = 145,
	_ES_GAMMA_ = 146,
	_ES_YOD_ = 147
};

// Phoneme stream opcodes, shared by all files that build phoneme arrays
enum SVX_ENUM_TYPE(uint8_t) {
	kOpStress1 = 56,
	kOpStress2 = 57,
	kOpEmphStress = 58,
	kOpSyll = 63,
	kOpWord = 64,
	kOpPrep = 65,
	kOpVerb = 66,
	kOpComma = 67,
	kOpPeriod = 68,
	kOpQuest = 69,
	kOpExclam = 70
};

// Control buffer flags for PhonemeToken::Ctrl
#define kSyllableTypeField ((int64_t)0x0F)
#define kWord_End ((int64_t)0x0001)
#define kPrep_End ((int64_t)0x0002)
#define kVerb_End ((int64_t)0x0004)
#define kTerm_End ((int64_t)0x0008)
#define kWord_Initial_Consonant ((int64_t)0x0080)
#define kSyllableOrderField ((int64_t)0x0300)
#define kFirst_Syllable_In_Word ((int64_t)0x0100)
#define kMid_Syllable_In_Word ((int64_t)0x0200)
#define kLast_Syllable_In_Word ((int64_t)0x0300)
#define kPrimaryStress ((int64_t)0x0400)
#define kSecondaryStress ((int64_t)0x0800)
#define kEmphaticStress ((int64_t)0x1000)
#define kStressField ((int64_t)0x1C00)
#define kIsStressed ((int64_t)0x1C00)
#define kPrimOrEmphStress ((int64_t)0x1400)
#define kContent_Word ((int64_t)0x2000)
#define kPronounWord ((int64_t)0x80000000L)
#define kBoundryTypeField ((int64_t)0xF0000L)
#define kWord_Start ((int64_t)0x10000L)
#define kPrep_Start ((int64_t)0x20000L)
#define kVerb_Start ((int64_t)0x40000L)
#define kTerm_Bound ((int64_t)0x80000L)
#define kSilenceTypeField ((int64_t)0x00F00000L)
#define kSilenceTypeShift ((int32_t)20)
#define kSilenceDuration ((int64_t)0x01000000L)
#define kSingingDuration ((int64_t)0x40000000L)
#define kSingingPhon ((int64_t)0x20000000L)
#define kSyllable_Start ((int64_t)0x10000000L)
#define kPitchRise ((int64_t)0x0020L)
#define kPitchFall ((int64_t)0x0040L)
#define kPitchRise1 ((int64_t)0x04000000L)
#define kPitchFall1 ((int64_t)0x08000000L)
#define kLowVibrato ((int64_t)0x10L)
#define kCompoundNoun ((int64_t)0x8000L)
#define kJapaneseMora ((int64_t)0x100000000LL)
// content word that is usually left unaccented or weakly accented like light verbs, quantifiers, degree adverbs, set on every phoneme
// Portuguese word, english allophone rules are skipped
#define kPortugueseWord ((int64_t)0x400000000LL)
// Spanish word, english allophone rules are skipped
#define kSpanishWord ((int64_t)0x800000000LL)
// word kinds with their own pitch level, set on every phoneme
#define kPitchWordField ((int64_t)0x3000000000LL)
#define kPitchObject ((int64_t)0x1000000000LL)
#define kPitchNegative ((int64_t)0x2000000000LL)
#define kPitchTo ((int64_t)0x3000000000LL)
#define kPlosive_Release ((int64_t)0x4000)

// BND types for silence, index into BoundaryDurationTable
enum SVX_ENUM_TYPE(int32_t) {
	kBND_Pause = 1,
	kBND_Decl = 2,
	kBND_Quest = 3,
	kBND_Emph = 4,
	kBND_Ellipsis = 14
};

// Phoneme feature flags, layout of Tables::PhonemeFeatureFlags entries
#define kVowelF ((uint32_t)(1u << 0))
#define kConsonantF ((uint32_t)(1u << 1))
#define kVoicedF ((uint32_t)(1u << 2))
#define kVowel1F ((uint32_t)(1u << 3))
#define kSonorantF ((uint32_t)(1u << 4))
#define kSonorant1F ((uint32_t)(1u << 5))
#define kNasalF ((uint32_t)(1u << 6))
#define kLiqGlideF ((uint32_t)(1u << 7))
#define kSonorConsonF ((uint32_t)(1u << 8))
#define kPlosiveF ((uint32_t)(1u << 9))
#define kPlosFricF ((uint32_t)(1u << 10))
#define kObstF ((uint32_t)(1u << 11))
#define kStopF ((uint32_t)(1u << 12))
#define kAlveolarF ((uint32_t)(1u << 13))
#define kVelar ((uint32_t)(1u << 14))
#define kLabialF ((uint32_t)(1u << 15))
#define kDentalF ((uint32_t)(1u << 16))
#define kPalatalF ((uint32_t)(1u << 17))
#define kYGlideStartF ((uint32_t)(1u << 18))
#define kYGlideEndF ((uint32_t)(1u << 19))
#define kFrontF ((uint32_t)(1u << 21))
#define kDiphthongF ((uint32_t)(1u << 22))
#define kHasReleaseF ((uint32_t)(1u << 23))
#define kAffricateF ((uint32_t)(1u << 24))
#define kLiqGlide2F ((uint32_t)(1u << 25))
#define kNasalVowelF ((uint32_t)(1u << 26)) // vowel or glide with the velum lowered
#define kFric ((uint32_t)(1u << 27))

// Pitch buffer event flags
enum SVX_ENUM_TYPE(int16_t) {
	kPitchStress_Flg = 0x1,
	kPitchRiseFall_Flg = 0x2,
	kPitchBoundry_Flg = 0x4,
	kResetDecline = 0x8,
	kPhraseReset = 0x10,
	kPitchRiseFall1_Flg = 0x20,
	kPitchJapanese_Flg = 0x40,
	kPitchPrePause_Flg = 0x80 // the accent ends at a pause, no hang
};

#endif // SHARPVOX_PHONEME_DEFS_H
