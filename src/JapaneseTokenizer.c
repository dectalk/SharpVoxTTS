#include "../include/JapaneseTokenizer.h"
#include "../include/AssetArchive.h"
#include "../include/Helpers.h"
#include "../include/JapaneseDict.h"
#include "../include/stb_ds.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static JapaneseDictState JapaneseTokenizer_dict;

#define JapaneseTokenizer_kMaxUnknownGroup ((uint32_t)24)

void JapaneseTokenizer_InitWord(JapaneseWord* w) {
	memset(w, 0, sizeof(*w));
	w->accent = 255;
	w->rule	  = "*";
	w->form	  = "*";
}

bool JapaneseTokenizer_AttachesLeft(const JapaneseWord* w) {
	bool conjunctiveParticle = w->pos == 18, auxiliary = w->pos == 25, verbSuffix = w->pos == 32;
	return conjunctiveParticle || auxiliary || verbSuffix || (w->pos >= 50 && w->pos <= 58);
}

bool JapaneseTokenizer_Init(void) {
	Asset dict = Asset_Find("japanese.dict");
	JapaneseDict_Init(&JapaneseTokenizer_dict);
	return dict.data != NULL && JapaneseDict_Load(&JapaneseTokenizer_dict, dict.data, dict.size);
}

void JapaneseTokenizer_Shutdown(void) {
	JapaneseDict_Init(&JapaneseTokenizer_dict);
}

bool JapaneseTokenizer_IsAvailable(void) {
	return JapaneseDict_IsLoaded(&JapaneseTokenizer_dict);
}

typedef struct JapaneseTokenizer_Node {
	JapaneseDict_Entry entry;
	uint32_t	   begin; // character positions
	uint32_t	   end;
	int32_t		   total;
	int32_t		   prev;
	bool		   unknown;
} JapaneseTokenizer_Node;

typedef struct JapaneseTokenizer_Lattice {
	JapaneseTokenizer_Node* nodes;
	int32_t**		ending; // nodes ending at each character position
	JapaneseDict_Entry*	found;
	bool			any;
} JapaneseTokenizer_Lattice;

static uint16_t JapaneseTokenizer_ColumnOf(const JapaneseTokenizer_Lattice* l, int32_t node) {
	return node == 0 ? JapaneseDict_BoundaryColumn(&JapaneseTokenizer_dict)
			 : JapaneseDict_Column(&JapaneseTokenizer_dict, l->nodes[node].entry.context);
}

static int32_t JapaneseTokenizer_CheapestPrev(const JapaneseTokenizer_Lattice* l, uint32_t at, uint16_t row, int32_t* total) {
	int32_t best = -1;
	*total	     = INT_MAX;
	for(size_t k = arrlenu(l->ending[at]); k-- > 0;) {
		int32_t p = l->ending[at][k];
		int32_t c = l->nodes[p].total + JapaneseDict_Connection(&JapaneseTokenizer_dict, JapaneseTokenizer_ColumnOf(l, p), row);
		if(c < *total) {
			*total = c;
			best   = p;
		}
	}
	return best;
}

static void JapaneseTokenizer_Add(JapaneseTokenizer_Lattice* l, uint32_t at, uint32_t end, bool unknown) {
	// CheapestPrev walks backwards, so the first listed reading wins a tie
	for(size_t k = arrlenu(l->found); k-- > 0;) {
		const JapaneseDict_Entry* e = &l->found[k];
		JapaneseTokenizer_Node	  node;
		node.entry   = *e;
		node.begin   = at;
		node.end     = end;
		node.unknown = unknown;
		node.prev    = JapaneseTokenizer_CheapestPrev(l, at, JapaneseDict_Row(&JapaneseTokenizer_dict, e->context), &node.total);
		node.total += e->cost;
		arrput(l->ending[end], (int32_t)arrlen(l->nodes));
		arrput(l->nodes, node);
		l->any = true;
	}
}

// unknown words run over characters of the same type
static void JapaneseTokenizer_AddUnknown(JapaneseTokenizer_Lattice* l, uint32_t at, uint32_t end, uint8_t defaultType) {
	if(l->found) stbds_header(l->found)->length = 0;
	JapaneseDict_Unknown(&JapaneseTokenizer_dict, defaultType, &l->found);
	JapaneseTokenizer_Add(l, at, end, true);
}

JapaneseWord* JapaneseTokenizer_Tokenize(const char* text, size_t len) {
	JapaneseWord* words = NULL;
	if(!JapaneseDict_IsLoaded(&JapaneseTokenizer_dict) || len == 0) {
		return words;
	}

	const uint8_t*		bytes	  = (const uint8_t*)text;
	uint32_t*		offset	  = NULL;
	uint32_t*		keyOffset = NULL;
	bool*			known	  = NULL;
	uint8_t*		key	  = NULL; // the text in dictionary character codes
	JapaneseDict_CharClass* cls	  = NULL;
	for(size_t i = 0; i < len;) {
		arrput(offset, (uint32_t)i);
		uint32_t cp = Helpers_Utf8Decode(bytes, len, &i);
		arrput(cls, JapaneseDict_Classify(&JapaneseTokenizer_dict, cp));
		arrput(keyOffset, (uint32_t)arrlen(key));
		uint8_t code[2];
		int32_t codeLen = JapaneseDict_EncodeChar(&JapaneseTokenizer_dict, cp, code);
		for(int32_t c = 0; c < codeLen; c++) arrput(key, code[c]);
		arrput(known, codeLen > 0);
	}
	const uint32_t n = (uint32_t)arrlen(offset);
	arrput(offset, (uint32_t)len);
	arrput(keyOffset, (uint32_t)arrlen(key));
	const uint8_t* keyBytes = key;

	JapaneseTokenizer_Lattice l;
	l.nodes	 = NULL;
	l.ending = (int32_t**)calloc(n + 1, sizeof(int32_t*));
	l.found	 = NULL;
	l.any	 = false;
	JapaneseTokenizer_Node bos;
	JapaneseDict_InitEntry(&bos.entry);
	bos.begin = bos.end = 0;
	bos.total	    = 0;
	bos.prev	    = -1;
	bos.unknown	    = false;
	arrput(l.nodes, bos);
	arrput(l.ending[0], 0);

	for(uint32_t at = 0; at < n; at++) {
		if(arrlen(l.ending[at]) == 0) continue;
		l.any = false;

		for(uint32_t end = at + 1; end <= n && known[end - 1]; end++) {
			if(l.found) stbds_header(l.found)->length = 0;
			bool more = JapaneseDict_Find(&JapaneseTokenizer_dict, keyBytes + keyOffset[at], keyOffset[end] - keyOffset[at], &l.found);
			JapaneseTokenizer_Add(&l, at, end, false);
			if(!more) break;
		}

		const JapaneseDict_CharClass c = cls[at];
		if(l.any && !c.invoke) continue;

		uint32_t groupEnd = 0;
		if(c.group) {
			groupEnd = at + 1;
			while(groupEnd < n && (cls[groupEnd - 1].types & cls[groupEnd].types) != 0) groupEnd++;
			if(groupEnd - at <= JapaneseTokenizer_kMaxUnknownGroup + 1) JapaneseTokenizer_AddUnknown(&l, at, groupEnd, c.defaultType);
		}
		uint32_t end = at + 1;
		for(uint32_t ulen = 1; ulen <= c.length && end <= n; ulen++) {
			if(end != groupEnd) JapaneseTokenizer_AddUnknown(&l, at, end, c.defaultType);
			if(end >= n || (c.types & cls[end].types) == 0) break;
			end++;
		}
		if(!l.any) JapaneseTokenizer_AddUnknown(&l, at, at + 1, c.defaultType);
	}

	int32_t total;
	int32_t last = JapaneseTokenizer_CheapestPrev(&l, n, JapaneseDict_BoundaryRow(&JapaneseTokenizer_dict), &total);
	char*	pron = NULL;
	char*	hira = NULL;
	for(; last > 0; last = l.nodes[last].prev) {
		const JapaneseTokenizer_Node* node = &l.nodes[last];
		JapaneseWord		      w;
		JapaneseTokenizer_InitWord(&w);
		w.begin	  = offset[node->begin];
		w.len	  = offset[node->end] - w.begin;
		w.pos	  = JapaneseDict_PosId(&JapaneseTokenizer_dict, node->entry.context);
		w.form	  = JapaneseDict_ConjugationForm(&JapaneseTokenizer_dict, node->entry.context);
		w.rule	  = JapaneseDict_ChainRule(&JapaneseTokenizer_dict, node->entry.chain);
		w.accent  = node->entry.accent;
		w.unknown = node->unknown;

		// a compound is one word per accent unit, the list is reversed below
		JapaneseDict_Pronunciation(&JapaneseTokenizer_dict, &node->entry, &pron);
		size_t pronLen = arrlenu(pron);
		size_t first   = arrlenu(words);
		for(size_t at = 0;;) {
			const char* mark    = at < pronLen ? (const char*)memchr(pron + at, 0xFF, pronLen - at) : NULL;
			size_t	    end	    = mark != NULL ? (size_t)(mark - pron) : pronLen;
			size_t	    unitLen = end - at;
			arrsetlen(hira, unitLen * 3);
			w.pron = NULL;
			Helpers_AppendN(&w.pron, hira, JapaneseDict_PronToHiragana(pron + at, unitLen, hira));
			arrput(words, w);
			memmove(&words[first + 1], &words[first], (arrlenu(words) - 1 - first) * sizeof(*words));
			words[first] = w;
			if(mark == NULL) break;
			w.accent       = end + 1 < pronLen ? (uint8_t)pron[end + 1] : 0;
			w.compoundUnit = true;
			at	       = end + 2 < pronLen ? end + 2 : pronLen;
		}
	}
	arrfree(pron);
	arrfree(hira);

	for(size_t a = 0, b = arrlenu(words); b-- > a + 1; a++) {
		JapaneseWord t = words[a];
		words[a]       = words[b];
		words[b]       = t;
	}

	for(uint32_t i = 0; i <= n; i++) arrfree(l.ending[i]);
	free(l.ending);
	arrfree(l.nodes);
	arrfree(l.found);
	arrfree(offset);
	arrfree(keyOffset);
	arrfree(known);
	arrfree(key);
	arrfree(cls);
	return words;
}

void JapaneseTokenizer_FreeWords(JapaneseWord* words) {
	for(size_t i = 0; i < arrlenu(words); i++) arrfree(words[i].pron);
	arrfree(words);
}
