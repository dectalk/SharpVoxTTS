#ifndef SHARPVOX_PHONEMIZER_H
#define SHARPVOX_PHONEMIZER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "DictionaryReader.h"
#include "Language.h"

#ifdef __cplusplus
extern "C" {
#endif

// Phonemes of a number or unit symbol ("7", "100", "1E1"), NULL when missing
typedef const uint8_t* (*Phonemizer_SymbolFn)(const char* key, size_t* size);
// Receives one clause, isLast marks the final one of the text. Return false to stop.
typedef bool (*Phonemizer_Sink)(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user);

typedef struct PhonemizerState {
	int32_t		      StatDict;
	int32_t		      StatLts;
	int16_t		      LastEndPunct;
	uint8_t		      BaseEffort; // vocal effort for plain text, set by [:effort]
	Language	      Lang;
	DictionaryReaderState Dict;

	Phonemizer_SymbolFn _symbols;
	int16_t		    _sentEnd; // end punctuation and word count of the sentence being tokenized
	int32_t		    _sentWords;
	bool		    _aside;
} PhonemizerState;

void Phonemizer_Init(PhonemizerState* s, const uint8_t* dictData, size_t dictSize, Phonemizer_SymbolFn symbols);
void Phonemizer_ResetStats(PhonemizerState* s);

// Split text into sentence/clause chunks, invoking sink per chunk.
// Streams with one-chunk lookahead so memory is bounded by the longest sentence,
// not the whole input. Returns false when the sink stopped it.
bool Phonemizer_TextToSentenceTokens(PhonemizerState* s, const char* text, size_t length, Phonemizer_Sink sink, void* user);

// Process a pure-text span (no embedded commands) into phoneme tokens, an stb_ds array.
PhonemeToken* Phonemizer_TextSegmentToPhonemes(PhonemizerState* s, const char* text, size_t length);
// The whole text as one token list, singing blocks included, an stb_ds array.
PhonemeToken* Phonemizer_TextToPhonemes(PhonemizerState* s, const char* text, size_t length);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PHONEMIZER_H
