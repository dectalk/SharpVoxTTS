#ifndef SHARPVOX_JAPANESE_NUMBERS_H
#define SHARPVOX_JAPANESE_NUMBERS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Replace numbers in text with their Japanese kana readings.
// Returns a char array as an stb_ds dynamic array. Use arrlenu() for its
// length. The caller owns the result and must free it with arrfree().
// Returns NULL when the input pointer is NULL, the input is empty, or the
// result is empty.
char* JapaneseNumbers_ReplaceNumbers(const char* text, size_t length);

// Read one number as Japanese kana. Returns an stb_ds dynamic char array,
// or NULL when the number is NULL, empty, or invalid, or the result is empty.
char* JapaneseNumbers_ToKana(const char* number, size_t length);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_JAPANESE_NUMBERS_H
