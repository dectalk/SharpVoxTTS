#ifndef SHARPVOX_ENGLISH_WORDS_H
#define SHARPVOX_ENGLISH_WORDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	EnglishWords_kUnknown,
	EnglishWords_kNoun, // or adjective, where the cues do not separate them
	EnglishWords_kVerb,
	EnglishWords_kPast, // past tense or participle
	EnglishWords_kAdjective,
	EnglishWords_kAuxiliary,
	EnglishWords_kFunction,
} EnglishWords_Role;

typedef enum {
	EnglishWords_kContent,
	EnglishWords_kDeterminer,
	EnglishWords_kPossessive,
	EnglishWords_kPronoun,
	EnglishWords_kPreposition,
	EnglishWords_kConjunction,
	EnglishWords_kAuxiliaryWord,
	EnglishWords_kNegative,
	EnglishWords_kPlace, // here and there
} EnglishWords_Kind;

// words holds the uppercase words of one span, index is the word being read

// Part the word plays in its sentence, judged from the word and its neighbours
EnglishWords_Role EnglishWords_RoleOf(const char* const* words, size_t count, int32_t index);
// Grammatical kind, also given to small words that keep their stress
EnglishWords_Kind EnglishWords_KindOf(const char* const* words, size_t count, int32_t index);
// Content word, false for function words except have/has/had used as a main verb
bool EnglishWords_IsContent(const char* const* words, size_t count, int32_t index);
// Subject pronoun, given the uppercase word
bool EnglishWords_IsPronoun(const char* word);
// kPitchNegative, kPitchTo or kPitchObject for function words pitched apart from the others, else 0
int64_t EnglishWords_PitchWord(const char* const* words, size_t count, int32_t index, bool isContent);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_ENGLISH_WORDS_H
