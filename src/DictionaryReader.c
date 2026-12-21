#include "../include/DictionaryReader.h"

#include <string.h>

// STDICT v2 header layout (all little-endian), then the sections in offset order:
//   0 magic "STDK", 4 u16 version, 6 u8 block size, 7 u8 max code length, 8 u32 word count
//   12 u32 blob size, 16 u32 suffix, 20 u32 code, 24 u32 pointer, 28 u32 payload offsets
#define DictionaryReader_kHeaderSize ((uint32_t)(32))
#define DictionaryReader_kVersion ((uint32_t)(2))
#define DictionaryReader_kMaxCodeLen ((uint32_t)(24))
#define DictionaryReader_kMaxLen ((uint32_t)(32)) // letters in a key, stress-merged phonemes in a pronunciation
#define DictionaryReader_kEnd ((uint8_t)(255))

// Code contexts: letters and phonemes are coded by their predecessor, slot 0 is the start.
#define DictionaryReader_kCtxSuffix ((uint32_t)(0))
#define DictionaryReader_kCtxKeyLcp ((uint32_t)(1))
#define DictionaryReader_kCtxPronLcp ((uint32_t)(2))
#define DictionaryReader_kCtxLetter ((uint32_t)(3))
#define DictionaryReader_kCtxPhoneme ((uint32_t)(DictionaryReader_kCtxLetter + 27))
#define DictionaryReader_kPhonemes ((uint32_t)(56))
#define DictionaryReader_kCtxCount ((uint32_t)(DictionaryReader_kCtxPhoneme + 1 + DictionaryReader_kPhonemes))
#define DictionaryReader_kStressMarks ((uint8_t)(55)) // plus 1 or 2 gives the stress opcode

static uint32_t DictionaryReader_ReadU16LE(const uint8_t* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t DictionaryReader_ReadU32LE(const uint8_t* p) {
	return DictionaryReader_ReadU16LE(p) | (DictionaryReader_ReadU16LE(p + 2) << 16);
}

typedef struct DictionaryReader_Cursor {
	uint32_t pos; // byte offset of the next bit
	uint32_t bit;
	bool	 first; // first entry of a block has no shared prefix
	uint8_t	 keyLen;
	uint8_t	 pronLen;
	uint8_t	 sufPhons; // suffix phonemes of the current entry
	uint32_t sufPos;
	uint8_t	 key[DictionaryReader_kMaxLen];
	uint8_t	 pron[DictionaryReader_kMaxLen];
} DictionaryReader_Cursor;

void DictionaryReader_Init(DictionaryReaderState* s, const uint8_t* data, int32_t dataLen) {
	memset(s, 0, sizeof(*s));
	s->_data = data;
	// No data is an empty dictionary, every word goes to the letter-to-sound rules
	if(data == NULL) {
		return;
	}
	if(dataLen < (int32_t)DictionaryReader_kHeaderSize || memcmp(data, "STDK", 4) != 0) {
		s->_data = NULL; // unusable, read as an empty dictionary
		return;
	}
	if(DictionaryReader_ReadU16LE(data + 4) != DictionaryReader_kVersion) {
		s->_data = NULL;
		return;
	}

	s->_blockSize  = data[6];
	s->_maxCodeLen = data[7];
	uint32_t count = DictionaryReader_ReadU32LE(data + 8);
	s->_size       = DictionaryReader_ReadU32LE(data + 12);
	s->_suffixOff  = DictionaryReader_ReadU32LE(data + 16);
	s->_codeOff    = DictionaryReader_ReadU32LE(data + 20);
	s->_pointerOff = DictionaryReader_ReadU32LE(data + 24);
	s->_payloadOff = DictionaryReader_ReadU32LE(data + 28);
	bool ordered   = s->_suffixOff >= DictionaryReader_kHeaderSize && s->_suffixOff < s->_codeOff && s->_codeOff < s->_pointerOff &&
			 s->_pointerOff <= s->_payloadOff && s->_payloadOff <= s->_size && s->_size <= (uint32_t)dataLen;
	if(!ordered || s->_blockSize == 0 || s->_maxCodeLen == 0 || s->_maxCodeLen > DictionaryReader_kMaxCodeLen ||
	   s->_pointerOff - s->_codeOff < DictionaryReader_kCtxCount * 2) {
		s->_data = NULL;
		return;
	}

	s->_blockCount = count / s->_blockSize + (count % s->_blockSize != 0);
	if(count > 0x7FFFFFFF || s->_blockCount > (s->_payloadOff - s->_pointerOff) / 3) {
		s->_data = NULL;
		return;
	}
	s->_wordCount = (int32_t)count;
}

// Canonical decoding, Moffat and Turpin (1997), IEEE Trans. Commun. 45(10), CANONICAL-DECODE.
// Shorter codes take smaller values here, and base is derived from the per-length counts.
static bool DictionaryReader_ReadSymbol(const DictionaryReaderState* s, DictionaryReader_Cursor* c, uint32_t ctx, uint8_t* sym) {
	uint32_t rel = DictionaryReader_ReadU16LE(s->_data + s->_codeOff + ctx * 2);
	uint32_t len = s->_pointerOff - s->_codeOff;
	if(rel == 0 || rel + s->_maxCodeLen > len) {
		return false;
	}

	const uint8_t* counts = s->_data + s->_codeOff + rel;
	uint32_t       code = 0, base = 0, index = 0;
	for(uint32_t i = 0; i < s->_maxCodeLen; i++) {
		if(c->pos >= s->_size) {
			return false;
		}
		code = (code << 1) | ((s->_data[c->pos] >> (7 - c->bit)) & 1u);
		c->bit++;
		c->pos += c->bit >> 3;
		c->bit &= 7;

		uint32_t n = counts[i];
		if(code - base < n) {
			index += code - base;
			if(rel + s->_maxCodeLen + index >= len) {
				return false;
			}
			*sym = counts[s->_maxCodeLen + index];
			return true;
		}
		index += n;
		base = (base + n) << 1;
	}
	return false;
}

// Leaves sufPos at the suffix letters record.
static bool DictionaryReader_FindSuffix(const DictionaryReaderState* s, DictionaryReader_Cursor* c, uint32_t code) {
	if(code > s->_data[s->_suffixOff]) {
		return false;
	}
	uint32_t pos = s->_suffixOff + 1;
	for(uint32_t i = 1; i < code; i++) {
		for(int field = 0; field < 2; field++) {
			if(pos >= s->_codeOff) {
				return false;
			}
			pos += 1 + (uint32_t)s->_data[pos];
		}
	}
	c->sufPos = pos;
	return true;
}

static void DictionaryReader_OpenBlock(const DictionaryReaderState* s, DictionaryReader_Cursor* c, uint32_t block) {
	const uint8_t* p = s->_data + s->_pointerOff + block * 3;
	c->pos		 = s->_payloadOff + (DictionaryReader_ReadU16LE(p) | ((uint32_t)p[2] << 16));
	c->bit		 = 0;
	c->first	 = true;
	c->keyLen	 = 0;
	c->pronLen	 = 0;
	c->sufPos	 = 0;
	c->sufPhons	 = 0;
}

static bool DictionaryReader_DecodeKey(const DictionaryReaderState* s, DictionaryReader_Cursor* c) {
	uint8_t code, lcp = 0, sym;
	if(!DictionaryReader_ReadSymbol(s, c, DictionaryReader_kCtxSuffix, &code) || (code != 0 && !DictionaryReader_FindSuffix(s, c, code))) {
		return false;
	}
	if(!c->first && (!DictionaryReader_ReadSymbol(s, c, DictionaryReader_kCtxKeyLcp, &lcp) || lcp > c->keyLen)) {
		return false;
	}

	uint32_t n = lcp;
	for(;;) {
		if(!DictionaryReader_ReadSymbol(s, c, DictionaryReader_kCtxLetter + (n > 0 ? c->key[n - 1] - 'A' + 1 : 0), &sym)) {
			return false;
		}
		if(sym == DictionaryReader_kEnd) {
			break;
		}
		if(sym < 'A' || sym > 'Z' || n >= DictionaryReader_kMaxLen) {
			return false;
		}
		c->key[n++] = sym;
	}

	c->sufPhons = 0;
	if(code != 0) {
		// The letters record is followed by the phonemes record
		if(c->sufPos >= s->_codeOff) {
			return false;
		}
		uint32_t letters = s->_data[c->sufPos];
		if(c->sufPos + 1 + letters >= s->_codeOff || n + letters > DictionaryReader_kMaxLen) {
			return false;
		}
		for(uint32_t i = 0; i < letters; i++) {
			uint8_t ch = s->_data[c->sufPos + 1 + i];
			if(ch < 'A' || ch > 'Z') {
				return false;
			}
			c->key[n++] = ch;
		}
		c->sufPos += 1 + letters;
		c->sufPhons = s->_data[c->sufPos];
		if(c->sufPos + 1 + c->sufPhons > s->_codeOff) {
			return false;
		}
	}
	c->keyLen = (uint8_t)n;
	return true;
}

static bool DictionaryReader_DecodePron(const DictionaryReaderState* s, DictionaryReader_Cursor* c) {
	uint8_t lcp = 0, sym;
	if(!c->first && (!DictionaryReader_ReadSymbol(s, c, DictionaryReader_kCtxPronLcp, &lcp) || lcp > c->pronLen)) {
		return false;
	}

	uint32_t n = lcp;
	for(;;) {
		if(!DictionaryReader_ReadSymbol(s, c, DictionaryReader_kCtxPhoneme + (n > 0 ? (c->pron[n - 1] & 63u) + 1 : 0), &sym)) {
			return false;
		}
		if(sym == DictionaryReader_kEnd) {
			break;
		}
		if((sym & 63u) >= DictionaryReader_kPhonemes || (sym >> 6) > 2 || n >= DictionaryReader_kMaxLen) {
			return false;
		}
		c->pron[n++] = sym;
	}

	if(n + c->sufPhons > DictionaryReader_kMaxLen) {
		return false;
	}
	for(uint32_t i = 0; i < c->sufPhons; i++) {
		uint8_t ph = s->_data[c->sufPos + 1 + i];
		if((ph & 63u) >= DictionaryReader_kPhonemes || (ph >> 6) > 2) {
			return false;
		}
		c->pron[n++] = ph;
	}
	c->pronLen = (uint8_t)n;
	c->first   = false;
	return true;
}

static int32_t DictionaryReader_ExpandPron(const DictionaryReader_Cursor* c, uint8_t* phons) {
	int32_t n = 0;
	for(uint32_t i = 0; i < c->pronLen; i++) {
		uint8_t stress = c->pron[i] >> 6;
		if(stress != 0) {
			phons[n++] = (uint8_t)(DictionaryReader_kStressMarks + stress);
		}
		phons[n++] = c->pron[i] & 63u;
	}
	return n;
}

static int DictionaryReader_Compare(const char* word, uint32_t wLen, const DictionaryReader_Cursor* c) {
	uint32_t n    = (c->keyLen < wLen) ? (uint32_t)c->keyLen : wLen;
	int	 diff = memcmp(word, c->key, n);
	return diff != 0 ? diff : (int)wLen - (int)c->keyLen;
}

// Bucketed front coding, Martinez-Prieto et al. (2016), Inf. Syst. 56, locate(p):
// binary search on the block heads, then sequential decoding inside one block.
int32_t DictionaryReader_Search(const DictionaryReaderState* s, const char* word, size_t wordLen, uint8_t* out) {
	if(s->_wordCount == 0 || wordLen == 0 || wordLen > DictionaryReader_kMaxLen) {
		return 0;
	}
	for(size_t i = 0; i < wordLen; i++) {
		if(word[i] < 'A' || word[i] > 'Z') {
			return 0;
		}
	}

	DictionaryReader_Cursor	 cur;
	DictionaryReader_Cursor* c    = &cur;
	uint32_t		 wLen = (uint32_t)wordLen;

	uint32_t lo = 0, hi = s->_blockCount;
	while(lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		DictionaryReader_OpenBlock(s, c, mid);
		if(!DictionaryReader_DecodeKey(s, c)) {
			return 0;
		}
		if(DictionaryReader_Compare(word, wLen, c) < 0) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	if(lo == 0) {
		return 0;
	}

	uint32_t block = lo - 1;
	uint32_t rest  = (uint32_t)s->_wordCount - block * s->_blockSize;
	uint32_t left  = (rest < s->_blockSize) ? rest : s->_blockSize;
	DictionaryReader_OpenBlock(s, c, block);
	for(; left > 0; left--) {
		if(!DictionaryReader_DecodeKey(s, c)) {
			return 0;
		}
		int diff = DictionaryReader_Compare(word, wLen, c);
		if(diff < 0 || !DictionaryReader_DecodePron(s, c)) {
			return 0;
		}
		if(diff == 0) {
			return DictionaryReader_ExpandPron(c, out);
		}
	}
	return 0;
}

void DictionaryReader_EnumerateAll(const DictionaryReaderState* s, DictionaryReader_EntryFn fn, void* user) {
	DictionaryReader_Cursor	 cur;
	DictionaryReader_Cursor* c = &cur;
	uint8_t			 phons[DictionaryReader_kMaxPhons];
	uint32_t		 left = (uint32_t)s->_wordCount;
	for(uint32_t block = 0; block < s->_blockCount; block++) {
		DictionaryReader_OpenBlock(s, c, block);
		for(uint32_t i = 0; i < s->_blockSize && left > 0; i++, left--) {
			if(!DictionaryReader_DecodeKey(s, c) || !DictionaryReader_DecodePron(s, c)) {
				return;
			}
			int32_t n = DictionaryReader_ExpandPron(c, phons);
			fn(user, (const char*)c->key, c->keyLen, phons, n);
		}
	}
}

int32_t DictionaryReader_WordCount(const DictionaryReaderState* s) {
	return s->_wordCount;
}
