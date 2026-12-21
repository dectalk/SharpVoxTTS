#ifndef SHARPVOX_LETTER_TO_SOUND_FLITE_H
#define SHARPVOX_LETTER_TO_SOUND_FLITE_H

// Adapted from the CMU flite speech synthesis system (festvox/flite v2.2),
// src/lexicon/cst_lts.c and include/cst_lts.h. Copyright (c) 1999 Language
// Technologies Institute, Carnegie Mellon University, BSD-style license, see
// THIRD_PARTY_NOTICES.md. The .c is flite's engine adapted to this project's
// PhonemeDefs output and documents every modification.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Rule-based letter-to-sound fallback built on the CMU flite decision-tree
// LTS model (see THIRD_PARTY_NOTICES.md). This is a compiled decision tree,
// not a statistical/neural model, and it runs entirely in-process.
//
// Pipeline position: dictionary lookup -> this model (primary fallback) ->
// LetterToSoundNRL (secondary fallback, NRL Report 7948 rules). The NRL
// rules run only when this path is disabled, emits nothing, or the build
// leaves the flite.lts asset out. LetterToSoundFlite_SetEnabled() is a runtime rollback lever.

// Loads the model from the flite.lts asset, owners call it before Convert. Repeat calls do nothing.
void LetterToSoundFlite_Init(void);

// Convert a word to a PhonemeDefs id sequence.
//
// The word is normalized exactly like the NRL path: case-folded to
// lowercase and any character outside a-z dropped (flite's model only
// understands lowercase a-z; the NRL rules ignore the same characters).
//
// phons  : one PhonemeDefs id per emitted phone, in order (stb_ds array, caller frees).
// stress : parallel per-phone stress level (0 none, 1 primary). The
//          compact CMU model carries no secondary-stress symbol, so this
//          path never produces secondary stress.
//
// Returns false when the model asset is missing or disabled, or when the
// word yields no phone; the caller should then try the NRL fallback.
bool LetterToSoundFlite_Convert(const char* word, size_t wordLen, uint8_t** phons, uint8_t** stress);

// Runtime rollback lever: enable/disable this fallback without rebuilding.
void LetterToSoundFlite_SetEnabled(bool enabled);
bool LetterToSoundFlite_Enabled(void);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_LETTER_TO_SOUND_FLITE_H
