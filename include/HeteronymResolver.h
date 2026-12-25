#ifndef SHARPVOX_HETERONYM_RESOLVER_H
#define SHARPVOX_HETERONYM_RESOLVER_H

#include "EnglishWords.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Sound of a word whose spelling has several, picked by its role, or by its neighbours when only meaning differs.
// words are uppercase. Returns kOpWord and phonemes as an stb_ds array the caller frees, or NULL for other words.
uint8_t* HeteronymResolver_Resolve(const char* const* words, size_t wordCount, int32_t index, EnglishWords_Role role);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_HETERONYM_RESOLVER_H
