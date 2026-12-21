#ifndef SHARPVOX_PORTUGUESE_PARSER_H
#define SHARPVOX_PORTUGUESE_PARSER_H

#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "Helpers.h"

#ifdef __cplusplus
extern "C" {
#endif

// One phone name, a leading ' marks the stressed vowel and a trailing ~ nasality
typedef struct PortugueseParser_Phone {
	char s[4];
} PortugueseParser_Phone;

// Appends the word's tokens to tokens (stb_ds).
void PortugueseParser_AppendWord(PhonemeToken** tokens, const char* word, size_t len);
// Phones of a lowercase word (stb_ds, caller frees).
PortugueseParser_Phone* PortugueseParser_WordToPhones(const char32_t* w, int32_t n);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PORTUGUESE_PARSER_H
