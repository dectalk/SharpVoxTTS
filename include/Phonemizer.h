#ifndef SHARPVOX_PHONEMIZER_H
#define SHARPVOX_PHONEMIZER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioProcessor.h"
#include "Delta.h"
#include "DictionaryReader.h"
#include "Language.h"

#ifdef __cplusplus
extern "C" {
#endif

// Receives one clause, isLast marks the final one of the text. Return false to stop.
typedef bool (*Phonemizer_Sink)(const PhonemeToken* tokens, size_t count, int16_t endPunct, bool isLast, void* user);

typedef struct PhonemizerState {
	int16_t		      LastEndPunct;
	uint8_t		      BaseEffort; // vocal effort for plain text, set by [:effort]
	Language	      Lang;
	DictionaryReaderState Dict;
	DeltaProgram	      Spelling; // sounds of words the dictionary lacks
	DeltaProgram	      SpanishSpelling;
	DeltaProgram	      PortugueseSpelling;

	int16_t		    _sentEnd; // end punctuation and word count of the sentence being tokenized
	int32_t		    _sentWords;
	bool		    _aside;
} PhonemizerState;

void Phonemizer_Init(PhonemizerState* s, const uint8_t* dictData, size_t dictSize);

// Split text into sentence/clause chunks, invoking sink per chunk.
// Streams with one-chunk lookahead so memory is bounded by the longest sentence,
// not the whole input. Returns false when the sink stopped it.
bool Phonemizer_TextToSentenceTokens(PhonemizerState* s, const char* text, size_t length, Phonemizer_Sink sink, void* user);

// Process a pure-text span (no embedded commands) into phoneme tokens, an stb_ds array.
PhonemeToken* Phonemizer_TextSegmentToPhonemes(PhonemizerState* s, const char* text, size_t length);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_PHONEMIZER_H
