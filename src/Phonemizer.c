#include "../include/Helpers.h"
#include "../include/Phonemizer.h"
#include "../include/AssetArchive.h"
#include "../include/EnglishNormalizer.h"
#include "../include/EnglishSpelling.h"
#include "../include/EnglishWords.h"
#include "../include/HeteronymResolver.h"
#include "../include/JapaneseNumbers.h"
#include "../include/JapaneseParser.h"
#include "../include/JapaneseTokenizer.h"
#include "../include/LibraryData.h"
#include "../include/PortugueseNumbers.h"
#include "../include/RomanceNormalizer.h"
#include "../include/SpanishNumbers.h"
#include "../include/Tables.h"
#include "../include/TextCommands.h"
#include "../include/TextTokenizer.h"
#include "../include/stb_ds.h"

#include <ctype.h>
#include <string.h>

// Forced clause-split threshold for unpunctuated run-ons (see TextToSentenceTokens).
#define Phonemizer_kMaxClauseWords 96

static const char* const Phonemizer_kDigitNames[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
static const char* const Phonemizer_kTeenNames[]  = {"10", "11", "12", "13", "14", "15", "16", "17", "18", "19"};
static const char* const Phonemizer_kTensNames[]  = {"", "", "20", "30", "40", "50", "60", "70", "80", "90"};

// Token span of a word and whether it is a caps word read as a word, for effort
typedef struct Phonemizer_Span {
	size_t first;
	size_t second;
	bool   caps;
} Phonemizer_Span;

// Uppercase copies of the words of a span, NUL separated, with pointers for the context lookups
typedef struct Phonemizer_Context {
	char*	     text;
	const char** words;
} Phonemizer_Context;

static void Phonemizer_ContextInit(Phonemizer_Context* c, const char* s, const TextTokenizer_Token* toks) {
	c->text		= NULL;
	c->words	= NULL;
	size_t* offsets = NULL;
	for(size_t k = 0; k < arrlenu(toks); k++) {
		if(toks[k].Kind != TextTokenizer_kWord) {
			continue;
		}
		arrput(offsets, arrlenu(c->text));
		for(uint32_t i = 0; i < toks[k].Len; i++) {
			arrput(c->text, (char)toupper((unsigned char)s[toks[k].Pos + i]));
		}
		arrput(c->text, 0);
	}
	for(size_t k = 0; k < arrlenu(offsets); k++) {
		arrput(c->words, c->text + offsets[k]);
	}
	arrfree(offsets);
}

static void Phonemizer_ContextFree(Phonemizer_Context* c) {
	arrfree(c->text);
	arrfree(c->words);
}

static char* Phonemizer_Upper(const char* s, size_t n) {
	char* out = NULL;
	for(size_t i = 0; i < n; i++) {
		arrput(out, (char)toupper((unsigned char)s[i]));
	}
	return out;
}

static void Phonemizer_AppendBytes(uint8_t** out, const uint8_t* data, size_t n) {
	for(size_t i = 0; i < n; i++) {
		arrput(*out, data[i]);
	}
}

static void Phonemizer_AppendTokens(PhonemeToken** out, const PhonemeToken* toks, size_t n) {
	for(size_t i = 0; i < n; i++) {
		arrput(*out, toks[i]);
	}
}

static int64_t Phonemizer_ParseDigits(const char* s, size_t n) {
	int64_t v = 0;
	for(size_t i = 0; i < n; i++) {
		v = v * 10 + (s[i] - '0');
	}
	return v;
}

static void Phonemizer_AppendJapanese(PhonemeToken** tokens, const char* span, size_t n) {
	PhonemeToken* jp;
	if(JapaneseTokenizer_IsAvailable()) {
		JapaneseWord* words = JapaneseTokenizer_Tokenize(span, n);
		jp		    = JapaneseParser_WordsToPhonemes(span, n, words, arrlenu(words));
		JapaneseTokenizer_FreeWords(words);
	} else {
		jp = JapaneseParser_SpanToPhonemes(span, 0, n, true);
	}
	Phonemizer_AppendTokens(tokens, jp, arrlenu(jp));
	arrfree(jp);
}

static bool Phonemizer_DictHas(const PhonemizerState* s, const char* word, size_t n) {
	uint8_t found[DictionaryReader_kMaxPhons];
	return DictionaryReader_Search(&s->Dict, word, n, found) > 0;
}

static bool Phonemizer_IsAllCaps(const char* word, size_t n) {
	if(n < 2) {
		return false;
	}
	for(size_t i = 0; i < n; i++) {
		if(word[i] < 'A' || word[i] > 'Z') {
			return false;
		}
	}
	return true;
}

// numbers, letters and symbols written out for the active language
static char* Phonemizer_NormalizeForLanguage(const PhonemizerState* s, const char* text, size_t n) {
	char* first;
	char* out;
	switch(s->Lang) {
		case Language_Spanish:
			first = RomanceNormalizer_Normalize(text, n, RomanceNormalizer_kSpanish);
			out   = SpanishNumbers_ReplaceNumbers(first, arrlenu(first));
			arrfree(first);
			return out;
		case Language_Portuguese:
			first = RomanceNormalizer_Normalize(text, n, RomanceNormalizer_kPortuguese);
			out   = PortugueseNumbers_ReplaceNumbers(first, arrlenu(first));
			arrfree(first);
			return out;
		case Language_Japanese:
			return JapaneseNumbers_ReplaceNumbers(text, n);
		default:
			return EnglishNormalizer_Normalize(text, n);
	}
}

static int16_t Phonemizer_PhoneId(const char* prefix, const char* name) {
	const size_t len = strlen(prefix);
	for(int32_t id = 0; id < AudioProcessor_PhonemeNamesCount; id++) {
		const char* full = AudioProcessor_PhonemeNamesTable[id];
		if(full != NULL && strncmp(full, prefix, len) == 0 && strcmp(full + len, name) == 0) {
			return (int16_t)id;
		}
	}
	return -1;
}

// Spells a word by a language's rules, NULL when the build lacks them. Phones carry the language's prefix in the
// name table, prev is the last one of the word before or -1. Main stress is the only flag set.
static PhonemeToken* Phonemizer_SpellWord(const DeltaProgram* p, const char* prefix, const char* word, size_t n, int16_t prev) {
	if(p->Data == NULL) {
		return NULL;
	}
	const int32_t  letters = DeltaProgram_Stream(p, "letter");
	const int32_t  phones  = DeltaProgram_Stream(p, "phone");
	const int32_t  before  = DeltaProgram_Stream(p, "before");
	const uint32_t main    = DeltaProgram_Feature(p, phones, "main");
	const uint32_t vowel   = DeltaProgram_Feature(p, phones, "V");
	PhonemeToken*  out     = NULL;
	DeltaState     d       = {0};
	Delta_Token    t;
	Delta_Start(&d, p);
	for(size_t i = 0; i < n;) {
		const size_t from = i;
		Helpers_Utf8Decode((const unsigned char*)word, n, &i);
		char	     letter[4];
		const size_t len = i - from;
		memcpy(letter, word + from, len);
		if(len == 1) {
			letter[0] = (char)tolower((unsigned char)letter[0]);
		} else if((uint8_t)letter[0] == 0xC3 && (uint8_t)letter[1] <= 0x9E) {
			letter[1] = (char)(letter[1] + 0x20); // Latin-1 capitals
		}
		if(DeltaProgram_Token(p, letters, letter, len, &t)) {
			Delta_Step(&d);
			Delta_Put(&d, letters, t);
		}
	}
	if(prev >= 0 && before >= 0) {
		const char* name = AudioProcessor_PhonemeNamesTable[prev] + strlen(prefix);
		if(DeltaProgram_Token(p, before, name, strlen(name), &t)) {
			Delta_Put(&d, before, t);
		}
	}
	if(Delta_Run(&d)) {
		int32_t		   mark = 0;
		const Delta_Token* phone;
		while((phone = Delta_Next(&d, phones, &mark)) != NULL) {
			PhonemeToken tok = {0};
			tok.Phon	 = Phonemizer_PhoneId(prefix, DeltaProgram_Text(p, phone->Name));
			tok.Ctrl	 = (phone->Features & main) && (phone->Features & vowel) ? kPrimaryStress : 0;
			if(tok.Phon >= 0) {
				arrput(out, tok);
			}
		}
	}
	Delta_Free(&d);
	return out;
}

// Dictionary sounds of an uppercase word, empty when not listed. A possessive falls back on its base word.
static uint8_t* Phonemizer_LookUp(const PhonemizerState* s, const char* word, size_t n) {
	char* key = NULL;
	for(size_t i = 0; i < n; i++) {
		if(word[i] != '\'' && word[i] != EnglishNormalizer_kSubwordJoin) {
			arrput(key, word[i]);
		}
	}
	const bool possessive = n > 2 && word[n - 2] == '\'' && word[n - 1] == 'S';
	uint8_t	   found[DictionaryReader_kMaxPhons];
	uint8_t*   phons = NULL;
	int32_t	   count = DictionaryReader_Search(&s->Dict, key, arrlenu(key), found);
	const bool base	 = count <= 0 && possessive;
	if(base) {
		count = DictionaryReader_Search(&s->Dict, key, arrlenu(key) - 1, found);
	}
	Phonemizer_AppendBytes(&phons, found, count > 0 ? (size_t)count : 0);
	if(base && arrlen(phons) > 0) {
		const uint8_t end = arrlast(phons);
		if(end == _S_ || end == _Z_ || end == _SH_ || end == _ZH_ || end == _CH_ || end == _JH_) {
			arrput(phons, (uint8_t)_AX_);
			arrput(phons, (uint8_t)_Z_);
		} else {
			arrput(phons, (uint8_t)((Tables_GetFeatureFlags(end) & kVoicedF) != 0 ? _Z_ : _S_));
		}
	}
	arrfree(key);
	return phons;
}

static uint8_t* Phonemizer_WordToPhonStream(PhonemizerState* s, const char* upperWord, size_t n) {
	if(memchr(upperWord, EnglishNormalizer_kSubwordJoin, n) != NULL) {
		// a camel case word listed whole in the dictionary is not split
		uint8_t* out = Phonemizer_LookUp(s, upperWord, n);
		if(arrlen(out) > 0) {
			arrins(out, 0, (uint8_t)kOpWord);
			return out;
		}
		size_t	 p   = 0;
		while(p < n) {
			const char* join = (const char*)memchr(upperWord + p, EnglishNormalizer_kSubwordJoin, n - p);
			size_t	    e	 = join != NULL ? (size_t)(join - upperWord) : n;
			size_t	    from = p;
			p		 = e + 1;
			if(e == from) {
				continue;
			}
			uint8_t* piece = Phonemizer_WordToPhonStream(s, upperWord + from, e - from);
			Phonemizer_AppendBytes(&out, piece, arrlenu(piece));
			arrfree(piece);
		}
		return out;
	}

	// Normalizer word table bypasses the dict entirely
	size_t	       len  = 0;
	const uint8_t* data = EnglishSpelling_Word(upperWord, n, &len);
	if(data != NULL) {
		uint8_t* nb = NULL;
		arrput(nb, (uint8_t)kOpWord);
		Phonemizer_AppendBytes(&nb, data, len);
		return nb;
	}

	uint8_t* phons = Phonemizer_LookUp(s, upperWord, n);
	if(arrlen(phons) == 0) {
		arrfree(phons);
		phons		       = NULL;
		PhonemeToken* spelled = Phonemizer_SpellWord(&s->Spelling, "", upperWord, n, -1);
		for(size_t i = 0; i < arrlenu(spelled); i++) {
			if(spelled[i].Ctrl & kPrimaryStress) {
				arrput(phons, (uint8_t)kOpStress1);
			}
			arrput(phons, (uint8_t)spelled[i].Phon);
		}
		arrfree(spelled);
	}

	// spelled out when no rule gives a sound or the build has no rules
	if(arrlen(phons) == 0) {
		arrfree(phons);
		phons = EnglishSpelling_SpellOut(upperWord, n);
	}

	// Prepend OP_WORD marker
	uint8_t* buf = NULL;
	arrput(buf, (uint8_t)kOpWord);
	Phonemizer_AppendBytes(&buf, phons, arrlenu(phons));
	arrfree(phons);
	return buf;
}

static void Phonemizer_AppendSymbol(const PhonemizerState* s, uint8_t** buf, const char* sym) {
	if(arrlen(*buf) == 0) {
		arrput(*buf, (uint8_t)kOpWord);
	}
	size_t	       outLen = 0;
	const uint8_t* phons  = LibraryData_FindSymbol(sym, &outLen);
	if(phons == NULL) {
		return;
	}
	Phonemizer_AppendBytes(buf, phons, outLen);
}

static void Phonemizer_BuildNumberPhons(const PhonemizerState* s, uint8_t** buf, int64_t n) {
	// "minus" via billion slot TODO: add MINUS to symbols
	if(n < 0) {
		Phonemizer_AppendSymbol(s, buf, "1E3");
		Phonemizer_BuildNumberPhons(s, buf, -n);
		return;
	}
	if(n == 0) {
		Phonemizer_AppendSymbol(s, buf, "0");
		return;
	}

	if(n >= 1000000000LL) {
		Phonemizer_BuildNumberPhons(s, buf, n / 1000000000LL);
		Phonemizer_AppendSymbol(s, buf, "1E3"); // billion
		n %= 1000000000LL;
	}
	if(n >= 1000000LL) {
		Phonemizer_BuildNumberPhons(s, buf, n / 1000000LL);
		Phonemizer_AppendSymbol(s, buf, "1E2"); // million
		n %= 1000000LL;
	}
	if(n >= 1000LL) {
		Phonemizer_BuildNumberPhons(s, buf, n / 1000LL);
		Phonemizer_AppendSymbol(s, buf, "1E1"); // thousand
		n %= 1000LL;
	}
	if(n >= 100) {
		Phonemizer_AppendSymbol(s, buf, Phonemizer_kDigitNames[n / 100]);
		Phonemizer_AppendSymbol(s, buf, "100"); // hundred
		n %= 100;
	}
	if(n >= 20) {
		Phonemizer_AppendSymbol(s, buf, Phonemizer_kTensNames[n / 10]);
		n %= 10;
		if(n > 0) {
			Phonemizer_AppendSymbol(s, buf, Phonemizer_kDigitNames[n]);
		}
	} else if(n >= 10) {
		Phonemizer_AppendSymbol(s, buf, Phonemizer_kTeenNames[n - 10]);
	} else if(n > 0) {
		Phonemizer_AppendSymbol(s, buf, Phonemizer_kDigitNames[n]);
	}
}

// Stream -> PhonemeToken list
static void Phonemizer_AppendWordTokens(PhonemeToken** tokens, const uint8_t* stream, size_t n,
					bool isContent, bool isPronoun, int64_t kind) {
	int64_t pending	   = 0;
	int64_t persistent = (isPronoun ? kPronounWord : 0LL) | kind;
	size_t	startIdx   = arrlenu(*tokens);
	bool	hadPrimary = false;

	for(size_t k = 0; k < n; k++) {
		uint8_t b = stream[k];
		switch(b) {
			case kOpWord:
				pending |= kWord_Start;
				if(isContent) {
					pending |= kContent_Word;
				}
				break;
			case kOpStress1:
				// Function words: demote dict primary stress to secondary so they
				// don't trigger pitch peaks in the BackEnd pitch algorithm.
				if(isContent) {
					pending |= kPrimaryStress;
					hadPrimary = true;
				} else {
					pending |= kSecondaryStress;
				}
				break;
			case kOpStress2:
				pending |= kSecondaryStress;
				break;
			case kOpEmphStress:
				pending |= kEmphaticStress;
				break;
			case kOpSyll:
				pending |= kSyllable_Start;
				break;
			case kOpPrep:
				pending |= kPrep_Start;
				break;
			case kOpVerb:
				pending |= kVerb_Start;
				break;
			case kOpComma:
			case kOpPeriod:
			case kOpQuest:
			case kOpExclam:
			{
				PhonemeToken tok;
				memset(&tok, 0, sizeof(tok));
				tok.Phon = (int16_t)b;
				tok.Ctrl = kTerm_Bound;
				arrput(*tokens, tok);
				pending = 0;
				break;
			}
			default:
				if(b <= 55) {
					PhonemeToken tok;
					memset(&tok, 0, sizeof(tok));
					tok.Phon = (int16_t)b;
					tok.Ctrl = pending | persistent;
					arrput(*tokens, tok);
					pending = 0;
				}
				break;
		}
	}

	// Content word with only secondary stress gets promoted to primary
	if(isContent && !hadPrimary) {
		for(size_t i = startIdx; i < arrlenu(*tokens); i++) {
			if(((*tokens)[i].Ctrl & kSecondaryStress) != 0) {
				(*tokens)[i].Ctrl = ((*tokens)[i].Ctrl & ~kSecondaryStress) | kPrimaryStress;
				break;
			}
		}
	}
}

static void Phonemizer_SetEffort(const PhonemizerState* s, PhonemeToken* tokens, size_t a, size_t b, int32_t delta, bool contentOnly) {
	size_t n = arrlenu(tokens);
	for(size_t i = a; i < b && i < n; ++i) {
		if(contentOnly && (tokens[i].Ctrl & kContent_Word) == 0) continue;
		int32_t e	 = tokens[i].Effort > s->BaseEffort + delta ? tokens[i].Effort : s->BaseEffort + delta;
		tokens[i].Effort = (uint8_t)(e < 1 ? 1 : e > 100 ? 100
								 : e);
	}
}

// Effort is set from text the way speakers raise it, by sentence and word. A caps word is focus,
// an all-caps ! sentence is a shout, and a parenthetical is an aside. A ! sentence lifts its content
// words, and a last word of several syllables gets emphatic stress on its stressed one (a-MAY-zing).
static void Phonemizer_SetWordEffort(const PhonemizerState* s, PhonemeToken* tokens, const Phonemizer_Span* spans) {
	size_t n      = arrlenu(tokens);
	size_t nSpans = arrlenu(spans);
	size_t nCaps  = 0;
	for(size_t w = 0; w < nSpans; w++) nCaps += spans[w].caps ? 1 : 0;
	int16_t end	= s->_sentEnd != 0 ? s->_sentEnd : s->LastEndPunct;
	bool	exclaim = end == _Exclam_;
	bool	shout	= exclaim && nSpans > 0 && nCaps == nSpans;
	Phonemizer_SetEffort(s, tokens, 0, n, 0, false);
	if(shout) {
		Phonemizer_SetEffort(s, tokens, 0, n, 50, false);
	} else if(s->_aside) {
		for(size_t i = 0; i < n; i++) tokens[i].Effort = (uint8_t)(s->BaseEffort - 15 > 1 ? s->BaseEffort - 15 : 1);
	} else if(exclaim) {
		if(s->_sentWords <= 2) {
			Phonemizer_SetEffort(s, tokens, 0, n, 35, false);
		} else {
			Phonemizer_SetEffort(s, tokens, 0, n, 15, false);
			Phonemizer_SetEffort(s, tokens, 0, n, 30, true);
		}
		size_t last = nSpans == 0 ? 0 : nSpans - 1, nVowels = 0;
		for(size_t i = nSpans == 0 ? 0 : spans[last].first; nSpans > 0 && i < spans[last].second && i < n; ++i) {
			nVowels += (Tables_GetFeatureFlags(tokens[i].Phon) & kVowelF) != 0;
		}
		if(s->LastEndPunct == _Exclam_ && nCaps == 0 && nVowels >= 2) {
			for(size_t i = spans[last].first; i < spans[last].second && i < n; ++i) {
				if((tokens[i].Ctrl & kStressField) != kPrimaryStress) continue;
				tokens[i].Ctrl = (tokens[i].Ctrl & ~kStressField) | kEmphaticStress;
				Phonemizer_SetEffort(s, tokens, i, i + 1, 45, false);
			}
		}
	}
	for(size_t w = 0; w < nSpans; ++w) {
		if(spans[w].caps && nCaps < nSpans) {
			Phonemizer_SetEffort(s, tokens, spans[w].first, spans[w].second, 40, false);
			for(size_t i = spans[w].first; i < spans[w].second && i < n; ++i) {
				if((tokens[i].Ctrl & kStressField) == kPrimaryStress) tokens[i].Ctrl = (tokens[i].Ctrl & ~kStressField) | kEmphaticStress;
			}
		}
	}
}

static void Phonemizer_AppendPause(PhonemeToken** tokens) {
	PhonemeToken tok;
	memset(&tok, 0, sizeof(tok));
	tok.Phon = _SIL_;
	tok.Ctrl = kTerm_Bound | ((int64_t)kBND_Pause << kSilenceTypeShift);
	arrput(*tokens, tok);
}

static void Phonemizer_AppendDigits(PhonemizerState* s, PhonemeToken** tokens, const char* digits, uint32_t len) {
	// too long for a cardinal, read digit by digit
	size_t step = len < 16 ? len : 1;
	for(uint32_t k = 0; k < len; k += (uint32_t)step) {
		uint8_t* stream = NULL;
		Phonemizer_BuildNumberPhons(s, &stream, Phonemizer_ParseDigits(digits + k, step));
		Phonemizer_AppendWordTokens(tokens, stream, arrlenu(stream), true, false, 0);
		arrfree(stream);
	}
}

static PhonemeToken* Phonemizer_SpellRomanceWord(const PhonemizerState* s, const char* word, size_t n, int16_t prev) {
	if(s->Lang == Language_Spanish) {
		return Phonemizer_SpellWord(&s->SpanishSpelling, "ES_", word, n, prev);
	}
	const size_t  stem = n > 7 && strncasecmp(word + n - 5, "mente", 5) == 0 ? n - 5 : 0;
	PhonemeToken* out  = NULL;
	if(stem > 0) {
		// adverbs keep the vowels of their adjective, + tells the rules more follows
		char* adjective = NULL;
		memcpy(arraddnptr(adjective, stem), word, stem);
		arrput(adjective, '+');
		out = Phonemizer_SpellWord(&s->PortugueseSpelling, "", adjective, stem + 1, prev);
		arrfree(adjective);
	}
	PhonemeToken* rest = Phonemizer_SpellWord(&s->PortugueseSpelling, "", word + stem, n - stem, prev);
	for(size_t k = 0; k < arrlenu(rest); k++) {
		arrput(out, rest[k]);
	}
	arrfree(rest);
	return out;
}

static bool Phonemizer_IsGlide(int16_t id) {
	return id == _W_ || id == _Y_ || id == _ES_W_ || id == _ES_YOD_;
}

// Consonants that share a syllable start with a following l or r
static bool Phonemizer_JoinsLiquid(int16_t id) {
	return (id >= _P_ && id <= _G_) || id == _F_ || id == _V_ || (id >= _ES_P_ && id <= _ES_DH_) || id == _ES_BETA_ || id == _ES_GAMMA_;
}

static void Phonemizer_AppendRomanceWord(const PhonemizerState* s, PhonemeToken** tokens, const char* word, size_t n) {
	const int64_t language = s->Lang == Language_Spanish ? kSpanishWord : kPortugueseWord;
	const bool    joined   = arrlen(*tokens) > 0 && (arrlast(*tokens).Ctrl & language) != 0;
	PhonemeToken* w	       = Phonemizer_SpellRomanceWord(s, word, n, joined ? arrlast(*tokens).Phon : -1);
	const int32_t count    = (int32_t)arrlen(w);
	if(count == 0) {
		arrfree(w);
		return;
	}

	// syllable starts by maximal onset, glides join their nucleus, obstruent plus l or r clusters
	bool	content = false;
	int32_t prevNuc = -1;
	for(int32_t k = 0; k < count; k++) {
		content = content || (w[k].Ctrl & kPrimaryStress) != 0;
		w[k].Ctrl |= language;
		if((Tables_GetFeatureFlags(w[k].Phon) & kVowelF) == 0) {
			continue;
		}
		int32_t start = k;
		while(start - 1 > prevNuc && Phonemizer_IsGlide(w[start - 1].Phon)) {
			start--;
		}
		if(prevNuc < 0) {
			start = 0;
		} else if(start - 1 > prevNuc) {
			start--;
			const int16_t onset  = w[start].Phon;
			const bool    liquid = onset == _L_ || onset == _PT_DX_ || onset == _ES_L_ || onset == _ES_R_;
			start -= liquid && start - 1 > prevNuc && Phonemizer_JoinsLiquid(w[start - 1].Phon);
		}
		w[start].Ctrl |= kSyllable_Start;
		prevNuc = k;
	}
	w[0].Ctrl |= kWord_Start | (content || prevNuc < 0 ? kContent_Word : 0);
	for(int32_t k = 0; k < count; k++) {
		arrput(*tokens, w[k]);
	}
	arrfree(w);
}

static void Phonemizer_AppendEnglishWord(PhonemeToken** tokens, uint8_t* stream, const Phonemizer_Context* ctx, int32_t wordIdx) {
	size_t	count	  = arrlenu(ctx->words);
	bool	isContent = EnglishWords_IsContent(ctx->words, count, wordIdx);
	int64_t kind	  = EnglishWords_KindOf(ctx->words, count, wordIdx);
	Phonemizer_AppendWordTokens(tokens, stream, arrlenu(stream), isContent, EnglishWords_IsPronoun(ctx->words[wordIdx]), kind << kWordKindShift);
}

PhonemeToken* Phonemizer_TextSegmentToPhonemes(PhonemizerState* s, const char* text, size_t length) {
	PhonemeToken* tokens = NULL;
	s->LastEndPunct	     = 0;

	// eng normalizer would turn numbers and abbreviations to english words
	const bool	     pt		= s->Lang == Language_Portuguese || s->Lang == Language_Spanish;
	char*		     normalized = Phonemizer_NormalizeForLanguage(s, text, length);
	TextTokenizer_Token* toks	= TextTokenizer_Tokenize(normalized, arrlenu(normalized), pt);

	Phonemizer_Context ctx;
	Phonemizer_ContextInit(&ctx, normalized, toks);
	int32_t wordIdx = 0;

	Phonemizer_Span* spans = NULL;
	bool		 open  = false;

	for(size_t k = 0; k < arrlenu(toks); k++) {
		const TextTokenizer_Token* t	= &toks[k];
		const char*		   word = normalized + t->Pos;
		if(open) {
			arrlast(spans).second = arrlenu(tokens);
			open		      = false;
		}
		if(t->Kind == TextTokenizer_kWord) {
			Phonemizer_Span span = {arrlenu(tokens), arrlenu(tokens), Phonemizer_IsAllCaps(word, t->Len) && Phonemizer_DictHas(s, word, t->Len)};
			arrput(spans, span);
			open = true;
		}
		if(pt && t->Kind == TextTokenizer_kDigits) {
			char* words = s->Lang == Language_Spanish ? SpanishNumbers_ToWords(word, t->Len) : PortugueseNumbers_ToWords(word, t->Len);
			Phonemizer_AppendRomanceWord(s, &tokens, words, arrlenu(words));
			arrfree(words);
			continue;
		} else if(pt && t->Kind == TextTokenizer_kWord) {
			Phonemizer_AppendRomanceWord(s, &tokens, word, t->Len);
			wordIdx++;
		} else if(t->Kind == TextTokenizer_kDigits) {
			Phonemizer_AppendDigits(s, &tokens, word, t->Len);
		} else if(t->Kind == TextTokenizer_kWord) {
			char*	 upper	= Phonemizer_Upper(word, t->Len);
			uint8_t* stream = HeteronymResolver_Resolve(ctx.words, arrlenu(ctx.words), wordIdx, EnglishWords_RoleOf(ctx.words, arrlenu(ctx.words), wordIdx));
			// single capital letter is spelled, except pronoun I and a sentence-initial word with more after it
			bool letter = t->Len == 1 && word[0] >= 'A' && word[0] <= 'Z' && word[0] != 'I' && (wordIdx > 0 || arrlenu(ctx.words) == 1);
			if(arrlen(stream) == 0 && (letter || (Phonemizer_IsAllCaps(word, t->Len) && !Phonemizer_DictHas(s, upper, arrlenu(upper))))) {
				arrfree(stream);
				stream = EnglishSpelling_SpellOut(upper, arrlenu(upper));
			}
			if(arrlen(stream) == 0) {
				arrfree(stream);
				stream = Phonemizer_WordToPhonStream(s, upper, arrlenu(upper));
			}
			Phonemizer_AppendEnglishWord(&tokens, stream, &ctx, wordIdx);
			arrfree(stream);
			arrfree(upper);
			wordIdx++;
		} else if(t->Kind == TextTokenizer_kJapanese) {
			Phonemizer_AppendJapanese(&tokens, word, t->Len);
		} else if(t->Kind == TextTokenizer_kClausePunct) {
			Phonemizer_AppendPause(&tokens);
			s->LastEndPunct = _Comma_;
		} else if(t->Kind == TextTokenizer_kSentPunct) {
			s->LastEndPunct = TextTokenizer_EndPunct(normalized, t);
		}
	}

	if(open) {
		arrlast(spans).second = arrlenu(tokens);
	}
	Phonemizer_SetWordEffort(s, tokens, spans);

	arrfree(spans);
	Phonemizer_ContextFree(&ctx);
	arrfree(toks);
	arrfree(normalized);
	return tokens;
}

static PhonemeToken* Phonemizer_TextToPhonemes(PhonemizerState* s, const char* text, size_t length) {
	PhonemeToken* tokens = NULL;
	s->LastEndPunct	     = _Period_;

	const bool	     pt		= s->Lang == Language_Portuguese || s->Lang == Language_Spanish;
	char*		     normalized = Phonemizer_NormalizeForLanguage(s, text, length);
	TextTokenizer_Token* toks	= TextTokenizer_Tokenize(normalized, arrlenu(normalized), pt);

	// Pre-extract word list for heteronym context resolution.
	Phonemizer_Context ctx;
	Phonemizer_ContextInit(&ctx, normalized, toks);
	int32_t wordIdx = 0;

	for(size_t k = 0; k < arrlenu(toks); k++) {
		const TextTokenizer_Token* t	= &toks[k];
		const char*		   word = normalized + t->Pos;
		if(pt && t->Kind == TextTokenizer_kDigits) {
			if(s->Lang == Language_Spanish) {
				char* words = SpanishNumbers_ToWords(word, t->Len);
				Phonemizer_AppendRomanceWord(s, &tokens, words, arrlenu(words));
				arrfree(words);
			}
			continue; // portuguese numbers are not read yet
		} else if(pt && t->Kind == TextTokenizer_kWord) {
			Phonemizer_AppendRomanceWord(s, &tokens, word, t->Len);
			wordIdx++;
		} else if(t->Kind == TextTokenizer_kDigits) {
			Phonemizer_AppendDigits(s, &tokens, word, t->Len);
		} else if(t->Kind == TextTokenizer_kWord) {
			uint8_t* stream = HeteronymResolver_Resolve(ctx.words, arrlenu(ctx.words), wordIdx, EnglishWords_RoleOf(ctx.words, arrlenu(ctx.words), wordIdx));
			if(arrlen(stream) == 0) {
				char* upper = Phonemizer_Upper(word, t->Len);
				arrfree(stream);
				stream = Phonemizer_WordToPhonStream(s, upper, arrlenu(upper));
				arrfree(upper);
			}
			Phonemizer_AppendEnglishWord(&tokens, stream, &ctx, wordIdx);
			arrfree(stream);
			wordIdx++;
		} else if(t->Kind == TextTokenizer_kJapanese) {
			Phonemizer_AppendJapanese(&tokens, word, t->Len);
		} else if(t->Kind == TextTokenizer_kClausePunct) {
			Phonemizer_AppendPause(&tokens);
			s->LastEndPunct = _Comma_;
		} else if(t->Kind == TextTokenizer_kSentPunct) {
			s->LastEndPunct = TextTokenizer_EndPunct(normalized, t);
		}
	}
	Phonemizer_ContextFree(&ctx);
	arrfree(toks);
	arrfree(normalized);
	return tokens;
}

void Phonemizer_Init(PhonemizerState* s, const uint8_t* dictData, size_t dictSize) {
	memset(s, 0, sizeof(*s));
	s->LastEndPunct = _Period_;
	s->BaseEffort	= 50;
	s->Lang		= Language_English;
	DictionaryReader_Init(&s->Dict, dictData, (int32_t)dictSize);
	Asset spelling = Asset_Find("english/g2p.delta");
	DeltaProgram_Open(&s->Spelling, spelling.data, spelling.size);
	spelling = Asset_Find("spanish/g2p.delta");
	DeltaProgram_Open(&s->SpanishSpelling, spelling.data, spelling.size);
	spelling = Asset_Find("portuguese/g2p.delta");
	DeltaProgram_Open(&s->PortugueseSpelling, spelling.data, spelling.size);
}

// One-chunk lookahead: hold the previous chunk so the final one can be flagged isLast.
typedef struct Phonemizer_Emitter {
	Phonemizer_Sink sink;
	void*		user;
	PhonemeToken*	pending;
	int16_t		pendingPunct;
	bool		havePending;
} Phonemizer_Emitter;

// Takes ownership of tokens, returns false when the sink stopped
static bool Phonemizer_Emit(Phonemizer_Emitter* e, PhonemeToken* tokens, int16_t endPunct) {
	if(arrlen(tokens) == 0) {
		arrfree(tokens);
		return true;
	} // nothing to say dont make clause
	if(e->havePending && !e->sink(e->pending, arrlenu(e->pending), e->pendingPunct, false, e->user)) {
		arrfree(tokens);
		return false;
	}
	arrfree(e->pending);
	e->pending	= tokens;
	e->pendingPunct = endPunct;
	e->havePending	= true;
	return true;
}

// clauses take the punctuation and length of the sentence they belong to
static void Phonemizer_FindSentence(PhonemizerState* s, const char* plain, size_t plainLen, const TextTokenizer_Token* toks, size_t k) {
	size_t count	 = arrlenu(toks);
	s->_sentEnd	 = 0;
	s->_sentWords	 = 0;
	size_t sentStart = 0;
	for(size_t j = k; j-- > 0;) {
		if(toks[j].Kind == TextTokenizer_kSentPunct) {
			sentStart = toks[j].Pos + toks[j].Len;
			break;
		}
		s->_sentWords += toks[j].Kind == TextTokenizer_kWord;
	}
	size_t	    clauseEnd = k < count ? toks[k].Pos + toks[k].Len : plainLen;
	const char* aside     = sentStart < plainLen ? (const char*)memchr(plain + sentStart, EnglishNormalizer_kAsideMark, plainLen - sentStart) : NULL;
	s->_aside	      = aside != NULL && (size_t)(aside - plain) < clauseEnd;
	for(; k < count; ++k) {
		if(toks[k].Kind == TextTokenizer_kSentPunct) {
			s->_sentEnd = TextTokenizer_EndPunct(plain, &toks[k]);
			return;
		}
		s->_sentWords += toks[k].Kind == TextTokenizer_kWord;
	}
}

// Splits one text segment into clauses, returns false when the sink stopped
static bool Phonemizer_SplitClauses(PhonemizerState* s, Phonemizer_Emitter* e, const char* text, size_t length) {
	// Split at sentence boundaries (.!?) and clause boundaries (,;:).
	// Each clause gets its own BackEnd.Process call so pitch resets cleanly.
	const bool	     pt		     = s->Lang == Language_Portuguese || s->Lang == Language_Spanish;
	char*		     plain	     = Phonemizer_NormalizeForLanguage(s, text, length);
	size_t		     plainLen	     = arrlenu(plain);
	size_t		     start	     = 0;
	int32_t		     wordsSinceStart = 0;
	TextTokenizer_Token* toks	     = TextTokenizer_Tokenize(plain, plainLen, pt);
	bool		     ok		     = true;
	for(size_t k = 0; ok && k < arrlenu(toks); ++k) {
		const TextTokenizer_Token* t = &toks[k];
		if(t->Kind == TextTokenizer_kWord || t->Kind == TextTokenizer_kDigits) wordsSinceStart++;
		// set a cap on clause length to limit how much memory is used at once
		if(t->Kind == TextTokenizer_kSpace && wordsSinceStart >= Phonemizer_kMaxClauseWords) {
			Phonemizer_FindSentence(s, plain, plainLen, toks, k);
			PhonemeToken* tokens = Phonemizer_TextSegmentToPhonemes(s, plain + start, t->Pos - start);
			ok		     = Phonemizer_Emit(e, tokens, s->LastEndPunct);
			start		     = t->Pos + t->Len;
			wordsSinceStart	     = 0;
			continue;
		}
		if(t->Kind != TextTokenizer_kSentPunct && t->Kind != TextTokenizer_kClausePunct) continue;
		Phonemizer_FindSentence(s, plain, plainLen, toks, k);
		PhonemeToken* tokens = Phonemizer_TextSegmentToPhonemes(s, plain + start, (t->Pos + t->Len) - start);
		ok		     = Phonemizer_Emit(e, tokens, s->LastEndPunct);
		start		     = t->Pos + t->Len;
		wordsSinceStart	     = 0;
	}
	if(ok && start < plainLen) {
		bool content = false;
		for(size_t i = start; i < plainLen && !content; i++) {
			content = plain[i] == 0 || strchr(" \t\r\n", plain[i]) == NULL;
		}
		if(content) {
			Phonemizer_FindSentence(s, plain, plainLen, toks, arrlenu(toks));
			PhonemeToken* tokens = Phonemizer_TextSegmentToPhonemes(s, plain + start, plainLen - start);
			ok		     = Phonemizer_Emit(e, tokens, s->LastEndPunct);
		}
	}
	arrfree(toks);
	arrfree(plain);
	return ok;
}

bool Phonemizer_TextToSentenceTokens(PhonemizerState* s, const char* text, size_t length, Phonemizer_Sink sink, void* user) {
	Phonemizer_Emitter e;
	memset(&e, 0, sizeof(e));
	e.sink	= sink;
	e.user	= user;
	bool ok = Phonemizer_SplitClauses(s, &e, text, length);

	if(ok && !e.havePending) {
		// read before TextToPhonemes, which changes it
		int16_t punct = s->LastEndPunct;
		ok	      = Phonemizer_Emit(&e, Phonemizer_TextToPhonemes(s, text, length), punct);
	}
	if(ok) {
		s->_sentEnd   = 0;
		s->_sentWords = 0;
		s->_aside     = false;

		if(e.havePending) {
			ok = e.sink(e.pending, arrlenu(e.pending), e.pendingPunct, true, e.user);
		}
	}
	arrfree(e.pending);
	return ok;
}
