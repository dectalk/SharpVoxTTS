#ifndef SHARPVOX_JAPANESE_TOKENIZER_H
#define SHARPVOX_JAPANESE_TOKENIZER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JapaneseWord {
	uint32_t    begin; // bytes into the source text
	uint32_t    len;
	char*	    pron; // hiragana (stb_ds char array, not NUL-terminated), NULL when the word has no known reading
	uint16_t    pos;
	uint8_t	    accent;
	const char* rule;	  // accent combining rule
	const char* form;	  // conjugation form
	bool	    compoundUnit; // continues a dictionary compound with its own accent
	bool	    unknown;
} JapaneseWord;

void JapaneseTokenizer_InitWord(JapaneseWord* w);
// Endings and suffixes continue the previous word. Ids follow NAIST-jdic pos-id.def.
bool JapaneseTokenizer_AttachesLeft(const JapaneseWord* w);

// Splits Japanese text into the cheapest word sequence (Kudo et al. 2004, Nagata 1994).
bool JapaneseTokenizer_Init(void);
void JapaneseTokenizer_Shutdown(void);
bool JapaneseTokenizer_IsAvailable(void);
// Returns an stb_ds array, release it with JapaneseTokenizer_FreeWords.
JapaneseWord* JapaneseTokenizer_Tokenize(const char* text, size_t len);
void	      JapaneseTokenizer_FreeWords(JapaneseWord* words);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_JAPANESE_TOKENIZER_H
