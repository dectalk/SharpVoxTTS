#ifndef SHARPVOX_JAPANESE_ACCENT_H
#define SHARPVOX_JAPANESE_ACCENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "JapaneseTokenizer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JapaneseAccentPhrase {
	uint32_t firstWord;
	uint32_t wordCount;
	int32_t	 moras;
	int32_t	 accent; // mora before the pitch drop, 0 is flat
} JapaneseAccentPhrase;

// Accent phrases and their accents, by the rules of Open JTalk 1.11 (njd_set_accent_phrase, njd_set_accent_type).
// Returns an stb_ds array, the caller frees it.
JapaneseAccentPhrase* JapaneseAccent_Phrases(const char* text, size_t textLen, const JapaneseWord* words, size_t count);
bool		      JapaneseAccent_StartsMora(uint32_t kana);
int32_t		      JapaneseAccent_CountMoras(const char* kana, size_t len);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_JAPANESE_ACCENT_H
