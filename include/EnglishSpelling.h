#ifndef SHARPVOX_ENGLISH_SPELLING_H
#define SHARPVOX_ENGLISH_SPELLING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Letter names of the A to Z characters in upper, as one word of phonemes. Returns an stb_ds byte array, NULL when there are none.
uint8_t* EnglishSpelling_SpellOut(const char* upper, size_t length);
// Fixed phonemes of a word the normalizer can produce, given uppercase, or NULL
const uint8_t* EnglishSpelling_Word(const char* word, size_t length, size_t* phonemeCount);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_ENGLISH_SPELLING_H
