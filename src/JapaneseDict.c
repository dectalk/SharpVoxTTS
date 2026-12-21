#include "../include/JapaneseDict.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <string.h>

#define JapaneseDict_kVersion ((uint32_t)3)
#define JapaneseDict_kSections ((uint32_t)(8 + 13 * 4))
#define JapaneseDict_kHeaderSize ((uint32_t)(JapaneseDict_kSections + 16 * 4))
#define JapaneseDict_kContextSize ((uint32_t)12)
#define JapaneseDict_kEscape ((uint32_t)255)
#define JapaneseDict_kMaxKey ((uint32_t)255)

enum {
	JapaneseDict_kSecIndex,
	JapaneseDict_kSecBlob,
	JapaneseDict_kSecContexts,
	JapaneseDict_kSecCharRuns,
	JapaneseDict_kSecUnknown,
	JapaneseDict_kSecCosts,
	JapaneseDict_kSecMatrix,
	JapaneseDict_kSecChars,
	JapaneseDict_kSecKinds,
	JapaneseDict_kSecFields,
	JapaneseDict_kSecWordShapes,
	JapaneseDict_kSecRecordShapes,
	JapaneseDict_kSecSegments,
	JapaneseDict_kSecChains,
	JapaneseDict_kSecConjugationTypes,
	JapaneseDict_kSecConjugationForms
};

typedef struct JapaneseDict_Word {
	uint32_t       lcp;
	uint32_t       tailLen;
	const uint8_t* tail;
} JapaneseDict_Word;

typedef struct JapaneseDict_Record {
	bool		   last;
	uint32_t	   gap; // spelling kana at the end that the pronunciation does not share
	uint32_t	   lcp; // bytes shared with the previous pronunciation
	uint32_t	   codeLen;
	const uint8_t*	   code;
	JapaneseDict_Entry entry;
} JapaneseDict_Record;

static uint16_t JapaneseDict_U16(const uint8_t* p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t JapaneseDict_U32(const uint8_t* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t JapaneseDict_U24(const uint8_t* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static const uint8_t* JapaneseDict_Section(const JapaneseDictState* s, int n) {
	return s->_data + JapaneseDict_U32(s->_data + JapaneseDict_kSections + 4 * n);
}

void JapaneseDict_InitEntry(JapaneseDict_Entry* e) {
	memset(e, 0, sizeof(*e));
	e->accent = JapaneseDict_kNoAccent;
	e->block  = JapaneseDict_kNoBlock;
}

void JapaneseDict_Init(JapaneseDictState* s) {
	memset(s, 0, sizeof(*s));
}

bool JapaneseDict_Load(JapaneseDictState* s, const uint8_t* data, size_t size) {
	s->_data = NULL;
	if(size < JapaneseDict_kHeaderSize || memcmp(data, "NJDC", 4) != 0 || JapaneseDict_U32(data + 4) != JapaneseDict_kVersion) {
		return false;
	}
	if(JapaneseDict_U32(data + JapaneseDict_kSections + 4 * JapaneseDict_kSecConjugationForms) >= size ||
	   JapaneseDict_U32(data + 16) == 0) {
		return false;
	}
	s->_data	   = data;
	s->_size	   = size;
	s->_entryCount	   = JapaneseDict_U32(data + 8);
	s->_blockSize	   = JapaneseDict_U32(data + 12);
	s->_blockCount	   = JapaneseDict_U32(data + 16);
	s->_contextCount   = JapaneseDict_U32(data + 20);
	s->_runCount	   = JapaneseDict_U32(data + 24);
	s->_typeCount	   = JapaneseDict_U32(data + 28);
	s->_rowBytes	   = (JapaneseDict_U32(data + 32) * 14 + 7) / 8;
	s->_kanaCount	   = JapaneseDict_U32(data + 36);
	s->_commonCount	   = JapaneseDict_U32(data + 40);
	s->_restCount	   = JapaneseDict_U32(data + 44);
	s->_fieldsOne	   = JapaneseDict_U32(data + 48);
	s->_boundaryRow	   = (uint16_t)JapaneseDict_U32(data + 52);
	s->_boundaryColumn = (uint16_t)JapaneseDict_U32(data + 56);

	const uint8_t* segments = JapaneseDict_Section(s, JapaneseDict_kSecSegments);
	uint32_t       at	= 0;
	for(int i = 0; i < 256; i++) {
		s->_segments[i] = (uint16_t)at;
		at += 1 + segments[at];
	}
	return true;
}

bool JapaneseDict_IsLoaded(const JapaneseDictState* s) {
	return s->_data != NULL;
}

static uint32_t JapaneseDict_FindChar(const JapaneseDictState* s, uint32_t first, uint32_t count, uint32_t cp) {
	const uint8_t* chars = JapaneseDict_Section(s, JapaneseDict_kSecChars) + 3 * first;
	uint32_t       lo = 0, hi = count;
	while(lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if(JapaneseDict_U24(chars + 3 * mid) < cp) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo < count && JapaneseDict_U24(chars + 3 * lo) == cp ? lo : count;
}

// One byte for kana and the commonest others, two for the rest.
int32_t JapaneseDict_EncodeChar(const JapaneseDictState* s, uint32_t cp, uint8_t out[2]) {
	const uint32_t singles = s->_kanaCount + s->_commonCount;
	uint32_t       i       = JapaneseDict_FindChar(s, 0, s->_kanaCount, cp);
	if(i < s->_kanaCount) {
		out[0] = (uint8_t)i;
		return 1;
	}
	i = JapaneseDict_FindChar(s, s->_kanaCount, s->_commonCount, cp);
	if(i < s->_commonCount) {
		out[0] = (uint8_t)(s->_kanaCount + i);
		return 1;
	}
	i = JapaneseDict_FindChar(s, singles, s->_restCount, cp);
	if(i < s->_restCount) {
		out[0] = (uint8_t)(singles + (i >> 8));
		out[1] = (uint8_t)(i & 255);
		return 2;
	}
	return 0;
}

static const uint8_t* JapaneseDict_BlockStart(const JapaneseDictState* s, uint32_t block) {
	return JapaneseDict_Section(s, JapaneseDict_kSecBlob) +
	       JapaneseDict_U24(JapaneseDict_Section(s, JapaneseDict_kSecIndex) + 3 * block);
}

static const uint8_t* JapaneseDict_ReadWord(const JapaneseDictState* s, const uint8_t* p, JapaneseDict_Word* w) {
	const uint8_t* shape = p + 1;
	uint32_t       code  = *p++;
	if(code == JapaneseDict_kEscape) {
		p += 2;
	} else {
		shape = JapaneseDict_Section(s, JapaneseDict_kSecWordShapes) + 2 * code;
	}
	w->lcp	   = shape[0];
	w->tailLen = shape[1];
	w->tail	   = p;
	return p + w->tailLen;
}

static const uint8_t* JapaneseDict_ReadRecord(const JapaneseDictState* s, const uint8_t* p, JapaneseDict_Record* r) {
	const uint8_t* shape = p + 1;
	uint32_t       code  = *p++;
	if(code == JapaneseDict_kEscape) {
		p += 4;
	} else {
		shape = JapaneseDict_Section(s, JapaneseDict_kSecRecordShapes) + 4 * code;
	}
	r->last	   = shape[0] != 0;
	r->gap	   = shape[1];
	r->lcp	   = shape[2];
	r->codeLen = shape[3];

	const uint8_t* fields = p + 1;
	code		      = *p++;
	if(code == JapaneseDict_kEscape) {
		p += 4;
	} else {
		if(code >= s->_fieldsOne) code = s->_fieldsOne + ((code - s->_fieldsOne) << 8) + *p++;
		fields = JapaneseDict_Section(s, JapaneseDict_kSecFields) + 4 * code;
	}
	const uint8_t* kind = JapaneseDict_Section(s, JapaneseDict_kSecKinds) + 4 * JapaneseDict_U16(fields);
	JapaneseDict_InitEntry(&r->entry);
	r->entry.context = JapaneseDict_U16(kind);
	r->entry.accent	 = kind[2];
	r->entry.chain	 = kind[3];
	r->entry.cost	 = (int16_t)JapaneseDict_U16(fields + 2);
	r->code		 = p;
	return p + r->codeLen;
}

static int JapaneseDict_Compare(const uint8_t* word, size_t wordLen, const uint8_t* key, size_t len) {
	int c = memcmp(word, key, (len < wordLen) ? len : wordLen);
	if(c != 0) return c;
	return wordLen < len ? -1 : (wordLen > len ? 1 : 0);
}

bool JapaneseDict_Find(const JapaneseDictState* s, const uint8_t* key, size_t len, JapaneseDict_Entry** out) {
	// last block whose first key is <= key
	JapaneseDict_Word w;
	uint32_t	  lo = 0, hi = s->_blockCount;
	while(hi - lo > 1) {
		uint32_t mid = lo + (hi - lo) / 2;
		JapaneseDict_ReadWord(s, JapaneseDict_BlockStart(s, mid), &w);
		if(JapaneseDict_Compare(w.tail, w.tailLen, key, len) <= 0) {
			lo = mid;
		} else {
			hi = mid;
		}
	}

	// the blob is continuous, so a longer key may open the next block
	uint8_t	       word[JapaneseDict_kMaxKey];
	const uint8_t* p      = JapaneseDict_BlockStart(s, lo);
	uint32_t       first  = lo * s->_blockSize;
	uint16_t       record = 0;
	for(uint32_t n = first; n < s->_entryCount && n <= first + s->_blockSize; n++) {
		p	       = JapaneseDict_ReadWord(s, p, &w);
		size_t wordLen = w.lcp + w.tailLen;
		memcpy(word + w.lcp, w.tail, w.tailLen);
		int c = JapaneseDict_Compare(word, wordLen, key, len);
		if(c > 0) {
			return wordLen >= len && memcmp(word, key, len) == 0;
		}
		JapaneseDict_Record r;
		do {
			p = JapaneseDict_ReadRecord(s, p, &r);
			if(c == 0) {
				r.entry.block  = lo;
				r.entry.record = record;
				arrput(*out, r.entry);
			}
			record++;
		} while(!r.last);
		if(c == 0) return true;
	}
	return false;
}

// Kana offsets ending the spelling, katakana and hiragana alike.
static uint32_t JapaneseDict_TrailingKana(const JapaneseDictState* s, const uint8_t* key, size_t len, char* kana) {
	uint32_t       count = 0;
	const uint8_t* chars = JapaneseDict_Section(s, JapaneseDict_kSecChars);
	for(size_t i = 0; i < len; i++) {
		uint32_t offset = 0;
		if(key[i] < s->_kanaCount) {
			uint32_t cp = JapaneseDict_U24(chars + 3 * key[i]);
			if(cp <= 0x3096) {
				offset = cp - 0x3040;
			} else if(cp >= 0x30A1) {
				offset = cp - 0x30A0;
			}
		} else if(key[i] >= s->_kanaCount + s->_commonCount) {
			i++;
		}
		if(offset == 0) {
			count = 0;
		} else {
			kana[count++] = (char)offset;
		}
	}
	return count;
}

void JapaneseDict_Pronunciation(const JapaneseDictState* s, const JapaneseDict_Entry* e, char** out) {
	arrfree(*out);
	if(e->block == JapaneseDict_kNoBlock) return;

	uint8_t	       word[JapaneseDict_kMaxKey];
	char	       kana[JapaneseDict_kMaxKey];
	const uint8_t* segments = JapaneseDict_Section(s, JapaneseDict_kSecSegments);
	const uint8_t* p	= JapaneseDict_BlockStart(s, e->block);
	for(uint32_t n = 0;;) {
		JapaneseDict_Word w;
		p = JapaneseDict_ReadWord(s, p, &w);
		memcpy(word + w.lcp, w.tail, w.tailLen);
		uint32_t	    run = JapaneseDict_TrailingKana(s, word, w.lcp + w.tailLen, kana);
		JapaneseDict_Record r;
		do {
			p = JapaneseDict_ReadRecord(s, p, &r);
			// string resize, growth fills with zero
			size_t had = arrlenu(*out);
			arrsetlen(*out, r.lcp);
			if(r.lcp > had) memset(*out + had, 0, r.lcp - had);
			for(uint32_t i = 0; i < r.codeLen; i++) {
				const uint8_t* seg = segments + s->_segments[r.code[i]];
				Helpers_AppendN(out, (const char*)(seg + 1), seg[0]);
			}
			Helpers_AppendN(out, kana + r.gap, run - r.gap);
			if(n++ == e->record) return;
		} while(!r.last);
	}
}

JapaneseDict_CharClass JapaneseDict_Classify(const JapaneseDictState* s, uint32_t cp) {
	if(cp > 0xFFFE) cp = 0;
	const uint8_t* runs = JapaneseDict_Section(s, JapaneseDict_kSecCharRuns);
	uint32_t       lo = 0, hi = s->_runCount;
	while(hi - lo > 1) {
		uint32_t mid = lo + (hi - lo) / 2;
		if(JapaneseDict_U32(runs + 8 * mid) <= cp) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	uint32_t	       v = JapaneseDict_U32(runs + 8 * lo + 4);
	JapaneseDict_CharClass c;
	c.types	      = v & 0x3FFFF;
	c.defaultType = (uint8_t)((v >> 18) & 0xFF);
	c.length      = (uint8_t)((v >> 26) & 0xF);
	c.group	      = ((v >> 30) & 1) != 0;
	c.invoke      = (v >> 31) != 0;
	return c;
}

void JapaneseDict_Unknown(const JapaneseDictState* s, uint8_t type, JapaneseDict_Entry** out) {
	const uint8_t* p = JapaneseDict_Section(s, JapaneseDict_kSecUnknown);
	for(uint32_t t = 0; t < s->_typeCount; t++) {
		uint32_t count = *p++;
		for(uint32_t i = 0; i < count; i++, p += 6) {
			if(t != type) continue;
			JapaneseDict_Entry e;
			JapaneseDict_InitEntry(&e);
			e.context = JapaneseDict_U16(p);
			e.cost	  = (int16_t)JapaneseDict_U16(p + 2);
			e.accent  = p[4];
			e.chain	  = p[5];
			arrput(*out, e);
		}
	}
}

uint16_t JapaneseDict_PosId(const JapaneseDictState* s, uint16_t context) {
	return JapaneseDict_U16(JapaneseDict_Section(s, JapaneseDict_kSecContexts) + JapaneseDict_kContextSize * context + 4);
}

static const char* JapaneseDict_Name(const JapaneseDictState* s, int section, uint32_t n) {
	const char* name = (const char*)JapaneseDict_Section(s, section);
	for(; n > 0; n--) name += strlen(name) + 1;
	return name;
}

const char* JapaneseDict_ConjugationForm(const JapaneseDictState* s, uint16_t context) {
	return JapaneseDict_Name(s, JapaneseDict_kSecConjugationForms,
				 JapaneseDict_Section(s, JapaneseDict_kSecContexts)[JapaneseDict_kContextSize * context + 7]);
}

const char* JapaneseDict_ChainRule(const JapaneseDictState* s, uint8_t chain) {
	return JapaneseDict_Name(s, JapaneseDict_kSecChains, chain);
}

uint16_t JapaneseDict_Row(const JapaneseDictState* s, uint16_t context) {
	return JapaneseDict_U16(JapaneseDict_Section(s, JapaneseDict_kSecContexts) + JapaneseDict_kContextSize * context + 8);
}

uint16_t JapaneseDict_Column(const JapaneseDictState* s, uint16_t context) {
	return JapaneseDict_U16(JapaneseDict_Section(s, JapaneseDict_kSecContexts) + JapaneseDict_kContextSize * context + 10);
}

uint16_t JapaneseDict_BoundaryRow(const JapaneseDictState* s) {
	return s->_boundaryRow;
}

uint16_t JapaneseDict_BoundaryColumn(const JapaneseDictState* s) {
	return s->_boundaryColumn;
}

int16_t JapaneseDict_Connection(const JapaneseDictState* s, uint16_t column, uint16_t row) {
	uint32_t       bit  = 14u * column;
	const uint8_t* cell = JapaneseDict_Section(s, JapaneseDict_kSecMatrix) + (size_t)s->_rowBytes * row + bit / 8;
	uint32_t       id   = (JapaneseDict_U24(cell) >> (bit & 7)) & 0x3FFF;
	return (int16_t)JapaneseDict_U16(JapaneseDict_Section(s, JapaneseDict_kSecCosts) + 2 * id);
}

size_t JapaneseDict_PronToHiragana(const char* pron, size_t len, char* out) {
	size_t n = 0;
	for(size_t i = 0; i < len; i++) {
		uint8_t kana = (uint8_t)pron[i];
		if(kana == 0) continue;
		uint32_t cp = 0x30A0u + kana;
		if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
		out[n++] = (char)(0xE0 | (cp >> 12));
		out[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[n++] = (char)(0x80 | (cp & 0x3F));
	}
	return n;
}
