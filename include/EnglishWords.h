#ifndef SHARPVOX_ENGLISH_WORDS_H
#define SHARPVOX_ENGLISH_WORDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// words holds the uppercase words of one span, index is the word being read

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
