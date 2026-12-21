#ifndef SHARPVOX_JAPANESE_PARSER_H
#define SHARPVOX_JAPANESE_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "JapaneseAccent.h"
#include "JapaneseTokenizer.h"

#ifdef __cplusplus
extern "C" {
#endif

// Converts a UTF-8 hiragana span directly to PhonemeToken objects.
// Vowels use JP phoneme IDs (62-66); consonants use English IDs.
// Japanese /r/ uses DX (alveolar tap).

// Most phonemes one codepoint yields, two consonants and a vowel
#define JapaneseParser_kMaxMoraPhonemes 3

// Returns an stb_ds array, the caller frees it.
PhonemeToken* JapaneseParser_SpanToPhonemes(const char* text, size_t pos, size_t len, bool normalizeParticles);
// Same for words already split and read by the tokenizer.
PhonemeToken* JapaneseParser_WordsToPhonemes(const char* text, size_t textLen, const JapaneseWord* words, size_t count);

// Map a single hiragana codepoint to a sequence of phoneme IDs.
// Supports basic moras, voiced versions, and small tsu (geminate).
// Does NOT handle yoon (clusters) here; those should be handled by the caller or
// by passing multiple codepoints.
// Writes them to out and returns their count.
int32_t JapaneseParser_GetPhonemes(uint32_t cp, int16_t out[JapaneseParser_kMaxMoraPhonemes]);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_JAPANESE_PARSER_H
