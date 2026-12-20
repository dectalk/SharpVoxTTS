#ifndef SHARPVOX_HETERONYM_RESOLVER_H
#define SHARPVOX_HETERONYM_RESOLVER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Contextual heteronym disambiguation.
// For each ambiguous word there is a default pronunciation and a list of
// context rules; the first matching rule wins. A word in the before-set
// immediately before, or in the after-set immediately after, the target matches.
//
// words is an array of uppercase words. Returns the full phoneme stream
// (OP_WORD + phonemes) as an stb_ds dynamic array, or NULL when no rule
// matches. The caller owns the result and must free it with arrfree().
uint8_t* HeteronymResolver_Resolve(const char* const* words, size_t wordCount, int32_t index);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_HETERONYM_RESOLVER_H
