#ifndef SHARPVOX_ENGLISH_NORMALIZER_H
#define SHARPVOX_ENGLISH_NORMALIZER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Marks a camelCase join inside a word and the start of a parenthesized aside, both skipped by the tokenizer
#define EnglishNormalizer_kSubwordJoin '\x01'
#define EnglishNormalizer_kAsideMark '\x01'

// Expand phone numbers, times, dates, money, percent, ordinals, years, decimals and abbreviations into words,
// split camelCase and file names, and turn dashes into breaks. Returns an stb_ds dynamic char array (free with arrfree).
char* EnglishNormalizer_Normalize(const char* text, size_t length);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_ENGLISH_NORMALIZER_H
