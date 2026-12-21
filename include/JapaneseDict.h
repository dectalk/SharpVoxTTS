#ifndef SHARPVOX_JAPANESE_DICT_H
#define SHARPVOX_JAPANESE_DICT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Read-only view of the NAIST-jdic blob written by data/compile_japanese.py.

#define JapaneseDict_kNoAccent ((uint8_t)255)
#define JapaneseDict_kNoBlock ((uint32_t)0xFFFFFFFF)

typedef struct JapaneseDict_Entry {
	uint16_t context;
	int16_t	 cost;
	uint8_t	 accent; // mora of the pitch drop, 0 is flat
	uint8_t	 chain;	 // accent combining rule
	uint32_t block;	 // where the pronunciation is, with the record's order in the block
	uint16_t record;
} JapaneseDict_Entry;

typedef struct JapaneseDict_CharClass {
	uint32_t types;
	uint8_t	 defaultType;
	uint8_t	 length;
	bool	 group;
	bool	 invoke;
} JapaneseDict_CharClass;

typedef struct JapaneseDictState {
	const uint8_t* _data;
	size_t	       _size;
	uint32_t       _entryCount;
	uint32_t       _blockSize;
	uint32_t       _blockCount;
	uint32_t       _contextCount;
	uint32_t       _runCount;
	uint32_t       _typeCount;
	uint32_t       _rowBytes;
	uint32_t       _kanaCount;
	uint32_t       _commonCount;
	uint32_t       _restCount;
	uint32_t       _fieldsOne;
	uint16_t       _boundaryRow;
	uint16_t       _boundaryColumn;
	uint16_t       _segments[256]; // offsets of the pronunciation segments
} JapaneseDictState;

void JapaneseDict_InitEntry(JapaneseDict_Entry* e);
void JapaneseDict_Init(JapaneseDictState* s);

bool JapaneseDict_Load(JapaneseDictState* s, const uint8_t* data, size_t size);
bool JapaneseDict_IsLoaded(const JapaneseDictState* s);

// Writes the dictionary's code for a character (1 or 2 bytes) to out and returns its length, 0 when no word has it.
int32_t JapaneseDict_EncodeChar(const JapaneseDictState* s, uint32_t cp, uint8_t out[2]);

// Appends to out (stb_ds array) the entries whose spelling, in character codes, is exactly key. False when no entry
// starts with key either.
bool JapaneseDict_Find(const JapaneseDictState* s, const uint8_t* key, size_t len, JapaneseDict_Entry** out);

JapaneseDict_CharClass JapaneseDict_Classify(const JapaneseDictState* s, uint32_t cp);
void		       JapaneseDict_Unknown(const JapaneseDictState* s, uint8_t type, JapaneseDict_Entry** out);

uint16_t JapaneseDict_PosId(const JapaneseDictState* s, uint16_t context);
// Names from the source dictionary, stored in place.
const char* JapaneseDict_ConjugationForm(const JapaneseDictState* s, uint16_t context);
const char* JapaneseDict_ChainRule(const JapaneseDictState* s, uint8_t chain);

// Connection table row of a word's left side and column of its right side.
uint16_t JapaneseDict_Row(const JapaneseDictState* s, uint16_t context);
uint16_t JapaneseDict_Column(const JapaneseDictState* s, uint16_t context);
uint16_t JapaneseDict_BoundaryRow(const JapaneseDictState* s);
uint16_t JapaneseDict_BoundaryColumn(const JapaneseDictState* s);
int16_t	 JapaneseDict_Connection(const JapaneseDictState* s, uint16_t column, uint16_t row);

// Katakana offsets from U+30A0, 0 devoices, 255 and an accent start a compound unit.
// Replaces out (stb_ds char array, not NUL-terminated) with the entry's pronunciation.
void JapaneseDict_Pronunciation(const JapaneseDictState* s, const JapaneseDict_Entry* e, char** out);
// Writes UTF-8 hiragana to out (3 * len bytes) and returns its length.
size_t JapaneseDict_PronToHiragana(const char* pron, size_t len, char* out);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_JAPANESE_DICT_H
