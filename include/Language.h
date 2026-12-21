#ifndef SHARPVOX_LANGUAGE_H
#define SHARPVOX_LANGUAGE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum Language {
	Language_English    = 0,
	Language_Japanese   = 1,
	Language_Portuguese = 2,
	Language_Spanish    = 3
} Language;

// Lowercase code from [:lang xx] to a language, false if unknown
bool Language_FromCode(const char* code, size_t len, Language* out);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_LANGUAGE_H
