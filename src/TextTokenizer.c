#include "../include/TextTokenizer.h"
#include "../include/EnglishNormalizer.h"
#include "../include/JapaneseTokenizer.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"

#include <ctype.h>

static bool TextTokenizer_Letter(const char* s, size_t i, bool latin) {
	unsigned char c = (unsigned char)s[i];
	return isalpha(c) || c == EnglishNormalizer_kSubwordJoin || (latin && (c == 0xC3 || (c & 0xC0) == 0x80));
}

// kana, the long vowel mark and, with a dictionary, kanji
static bool TextTokenizer_IsJapanese(uint8_t t0, uint8_t t1, uint8_t t2, bool kanji) {
	if(t0 == 0xE3) {
		if(t1 == 0x81 || t1 == 0x82) return true;		 // U+3040-U+30BF
		if(t1 == 0x83) return t2 <= 0xB6 || t2 == 0xBC;		 // U+30C0-U+30F6, U+30FC
		if(kanji && t1 == 0x80) return t2 >= 0x85 && t2 <= 0x87; // U+3005-U+3007
		if(kanji && t1 >= 0x90) return true;			 // U+3400-U+3FFF
	}
	if(kanji && t0 >= 0xE4 && t0 <= 0xE9) return true; // U+4000-U+9FFF
	return false;
}

static void TextTokenizer_Push(TextTokenizer_Token** out, TextTokenizer_Kind kind, size_t pos, size_t len) {
	TextTokenizer_Token t = {kind, (uint32_t)pos, (uint32_t)len};
	arrput(*out, t);
}

// Mirrors: (\d+)|([a-zA-Z]+(?:'[a-zA-Z]+)*)|([,;:])|(\.\.\.|\.| !|\?|~)|(\s+)
TextTokenizer_Token* TextTokenizer_Tokenize(const char* s, size_t n, bool latin) {
	TextTokenizer_Token* out = NULL;
	for(size_t i = 0; i < n;) {
		unsigned char c = (unsigned char)s[i];
		if(isdigit(c)) {
			size_t start = i;
			while(i < n && isdigit((unsigned char)s[i])) ++i;
			TextTokenizer_Push(&out, TextTokenizer_kDigits, start, i - start);
		} else if(isalpha(c) || c == EnglishNormalizer_kSubwordJoin || (latin && c == 0xC3)) {
			size_t start = i;
			while(i < n && TextTokenizer_Letter(s, i, latin)) ++i;
			while(i < n && s[i] == '\'' &&
			      i + 1 < n && TextTokenizer_Letter(s, i + 1, latin)) {
				++i;
				while(i < n && TextTokenizer_Letter(s, i, latin)) ++i;
			}
			TextTokenizer_Push(&out, TextTokenizer_kWord, start, i - start);
		} else if(c == ',' || c == ';' || c == ':') {
			TextTokenizer_Push(&out, TextTokenizer_kClausePunct, i, 1);
			++i;
		} else if(c == '.' && i + 2 < n && s[i + 1] == '.' && s[i + 2] == '.') {
			TextTokenizer_Push(&out, TextTokenizer_kSentPunct, i, 3);
			i += 3;
		} else if(c == '.') {
			TextTokenizer_Push(&out, TextTokenizer_kSentPunct, i, 1);
			++i;
		} else if(c == ' ' && i + 1 < n && s[i + 1] == '!') {
			TextTokenizer_Push(&out, TextTokenizer_kSentPunct, i, 2); // " !"
			i += 2;
		} else if(c == '?' || c == '~' || c == '!') {
			TextTokenizer_Push(&out, TextTokenizer_kSentPunct, i, 1);
			++i;
		} else if(isspace(c)) {
			size_t start = i;
			while(i < n && isspace((unsigned char)s[i])) ++i;
			TextTokenizer_Push(&out, TextTokenizer_kSpace, start, i - start);
		} else if((c == 0xE3 || c == 0xE4 || c == 0xE5 ||
			   c == 0xE6 || c == 0xE7 || c == 0xE8 ||
			   c == 0xE9 || c == 0xF0) &&
			  i + 2 < n) {
			uint8_t	   b1	 = (unsigned char)s[i + 1];
			uint8_t	   b2	 = (unsigned char)s[i + 2];
			const bool kanji = JapaneseTokenizer_IsAvailable();
			if(b1 == 0x80 && b2 == 0x82) { // U+3002 = 。
				TextTokenizer_Push(&out, TextTokenizer_kSentPunct, i, 3);
				i += 3;
			} else if(b1 == 0x80 && b2 == 0x81) { // U+3001 = 、
				TextTokenizer_Push(&out, TextTokenizer_kClausePunct, i, 3);
				i += 3;
			} else if(b1 == 0x83 && b2 == 0xBB) { // U+30FB = ・
				TextTokenizer_Push(&out, TextTokenizer_kClausePunct, i, 3);
				i += 3;
			} else if(TextTokenizer_IsJapanese(c, b1, b2, kanji)) {
				// one token per run, the tokenizer matches words across scripts
				size_t start = i;
				while(i + 2 < n && TextTokenizer_IsJapanese((unsigned char)s[i], (unsigned char)s[i + 1], (unsigned char)s[i + 2], kanji)) {
					i += 3;
				}
				TextTokenizer_Push(&out, TextTokenizer_kJapanese, start, i - start);
			} else {
				++i;
			}
		} else {
			++i;
		}
	}
	return out;
}

int16_t TextTokenizer_EndPunct(const char* s, const TextTokenizer_Token* token) {
	size_t pos = token->Pos;
	if(token->Len == 3) {
		// U+3002 = 。 (Japanese period) maps to period, not ellipsis
		if((unsigned char)s[pos] == 0xE3 &&
		   (unsigned char)s[pos + 1] == 0x80 &&
		   (unsigned char)s[pos + 2] == 0x82)
			return _Period_;
		return _Ellipsis_;
	}
	if(token->Len == 1) {
		char c = s[pos];
		if(c == '?') return _Quest_;
		if(c == '!') return _Exclam_;
		if(c == '~') return _Tilde_;
	}
	return _Period_;
}
