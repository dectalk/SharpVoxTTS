#ifndef SHARPVOX_ROMANCE_NORMALIZER_H
#define SHARPVOX_ROMANCE_NORMALIZER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
	RomanceNormalizer_kSpanish    = 0,
	RomanceNormalizer_kPortuguese = 1
};

// Spell letters and unpronounceable acronyms, expand abbreviations, ordinals, times, percent, currency and symbols.
// Numbers stay as digits for the language's number reader. Returns an stb_ds dynamic char array
// (free with arrfree), or NULL when the input is NULL or empty.
char* RomanceNormalizer_Normalize(const char* text, size_t length, int language);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_ROMANCE_NORMALIZER_H
