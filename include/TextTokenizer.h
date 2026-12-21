#ifndef SHARPVOX_TEXT_TOKENIZER_H
#define SHARPVOX_TEXT_TOKENIZER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum TextTokenizer_Kind {
	TextTokenizer_kDigits,
	TextTokenizer_kWord,
	TextTokenizer_kClausePunct,
	TextTokenizer_kSentPunct,
	TextTokenizer_kSpace,
	TextTokenizer_kJapanese
} TextTokenizer_Kind;

typedef struct TextTokenizer_Token {
	TextTokenizer_Kind Kind;
	uint32_t	   Pos;
	uint32_t	   Len;
} TextTokenizer_Token;

// Splits normalized text into digit runs, words, punctuation, spaces and Japanese runs, skipping anything else.
// latin lets UTF-8 Latin letters into words. Returns an stb_ds array (free with arrfree).
TextTokenizer_Token* TextTokenizer_Tokenize(const char* text, size_t length, bool latin);
// End punctuation of a sentence punctuation token
int16_t TextTokenizer_EndPunct(const char* text, const TextTokenizer_Token* token);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_TEXT_TOKENIZER_H
