#ifndef SHARPVOX_SPANISH_PARSER_H
#define SHARPVOX_SPANISH_PARSER_H

#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "Helpers.h"

#ifdef __cplusplus
extern "C" {
#endif

// Appends the word's tokens to tokens (stb_ds), reading its last token to keep b, d and g soft across words.
void SpanishParser_AppendWord(PhonemeToken** tokens, const char* word, size_t len);
// Phoneme ids of a lowercase word (stb_ds, caller frees), stress is the index of the stressed vowel or -1.
int16_t* SpanishParser_WordToIds(const char32_t* w, int32_t n, int16_t prev, int32_t* stress);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_SPANISH_PARSER_H
