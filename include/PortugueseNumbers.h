#ifndef SHARPVOX_PORTUGUESE_NUMBERS_H
#define SHARPVOX_PORTUGUESE_NUMBERS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Replace numbers in text with Brazilian Portuguese words (dot thousands, comma decimal).
// Returns an stb_ds dynamic char array, use arrlenu() for its length and free it with arrfree().
// Returns NULL when the input is NULL or empty.
char* PortugueseNumbers_ReplaceNumbers(const char* text, size_t length);

// Read one number as words. Returns an stb_ds dynamic char array, or NULL when it is not a number.
char* PortugueseNumbers_ToWords(const char* number, size_t length);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PORTUGUESE_NUMBERS_H
