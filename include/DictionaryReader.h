#ifndef SHARPVOX_DICTIONARY_READER_H
#define SHARPVOX_DICTIONARY_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Longest expanded pronunciation, 32 phonemes each with a stress mark
#define DictionaryReader_kMaxPhons ((int32_t)64)

typedef struct DictionaryReaderState {
	const uint8_t* _data; // blob stays in place (XIP)
	uint32_t       _size;
	uint32_t       _suffixOff;
	uint32_t       _codeOff;
	uint32_t       _pointerOff;
	uint32_t       _payloadOff;
	uint32_t       _blockSize;
	uint32_t       _blockCount;
	uint32_t       _maxCodeLen;
	int32_t	       _wordCount;
} DictionaryReaderState;

typedef void (*DictionaryReader_EntryFn)(void* user, const char* word, int32_t wordLen, const uint8_t* phons,
					 int32_t phonsLen);

void DictionaryReader_Init(DictionaryReaderState* s, const uint8_t* data, int32_t dataLen);

// Writes phoneme bytes for the given word to out (DictionaryReader_kMaxPhons long) and returns
// their count, 0 if not found.
int32_t DictionaryReader_Search(const DictionaryReaderState* s, const char* word, size_t wordLen, uint8_t* out);

// Calls fn for every entry in the dictionary.
void DictionaryReader_EnumerateAll(const DictionaryReaderState* s, DictionaryReader_EntryFn fn, void* user);

int32_t DictionaryReader_WordCount(const DictionaryReaderState* s);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_DICTIONARY_READER_H
