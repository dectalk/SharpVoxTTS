#include "../include/SpanishParser.h"
#include "../include/Helpers.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"

#include <string.h>

// Mexican Spanish letter-to-phone and stress rules, after Bonaventura, Giuliani, Garrido and Ortin (1998) with seseo and yeismo

// articles, prepositions, clitic pronouns, conjunctions, left unstressed
static const char32_t* const SpanishParser_kClitics =
    U" el la los las lo le les un una unos unas de del a al en con por para sin y e o u ni que se me te "
    U"nos os mi mis tu tus su sus como cuando donde pero si mas ";

static bool SpanishParser_In(char32_t c, const char32_t* set) {
	if(c == 0) {
		return false;
	}
	for(; *set != 0; set++) {
		if(*set == c) {
			return true;
		}
	}
	return false;
}

static bool SpanishParser_IsVowelLetter(char32_t c) {
	return SpanishParser_In(c, U"aeiouáéíóúü");
}

// a e o, or any vowel carrying an accent, forms its own syllable next to another vowel
static bool SpanishParser_IsStrong(char32_t c) {
	return SpanishParser_In(c, U"aeoáéóíú");
}

static bool SpanishParser_IsAccented(char32_t c) {
	return SpanishParser_In(c, U"áéíóú");
}

static int16_t SpanishParser_VowelId(char32_t c) {
	switch(c) {
		case U'a':
		case U'á':
			return _ES_AA_;
		case U'e':
		case U'é':
			return _ES_EY_;
		case U'i':
		case U'í':
		case U'y':
			return _ES_IY_;
		case U'o':
		case U'ó':
			return _ES_OW_;
		default:
			return _ES_UW_;
	}
}

static bool SpanishParser_IsNasal(int16_t id) {
	return id == _ES_M_ || id == _ES_N_ || id == _ES_NG_ || id == _ES_NY_;
}

static bool SpanishParser_IsGlide(int16_t id) {
	return id == _ES_YOD_ || id == _ES_W_;
}

static bool SpanishParser_IsVowelId(int16_t id) {
	return id >= _ES_AA_ && id <= _ES_UW_;
}

static bool SpanishParser_IsObstruent(int16_t id) {
	return (id >= _ES_P_ && id <= _ES_DH_) || id == _ES_BETA_ || id == _ES_GAMMA_;
}

// letters that start a voiced consonant, for s, z and c voicing assimilation
static bool SpanishParser_VoicedConsonantLetter(char32_t c) {
	return SpanishParser_In(c, U"bdglmnrvyñ");
}

static bool SpanishParser_FrontVowelLetter(char32_t c) {
	return SpanishParser_In(c, U"eiéí");
}
static char32_t SpanishParser_At(const char32_t* w, int32_t n, int32_t i) {
	return i >= 0 && i < n ? w[(size_t)i] : 0;
}

// true when w begins with prefix
static bool SpanishParser_StartsWith(const char32_t* w, int32_t n, const char32_t* prefix) {
	int32_t k = 0;
	for(; prefix[k] != 0; k++) {
		if(k >= n || w[k] != prefix[k]) {
			return false;
		}
	}
	return true;
}

// list holds space separated words with a space at each end
static bool SpanishParser_InList(const char32_t* list, const char32_t* w, int32_t n) {
	for(const char32_t* p = list; *p != 0; p++) {
		if(*p != U' ') {
			continue;
		}
		int32_t k = 0;
		while(k < n && p[1 + k] == w[k]) {
			k++;
		}
		if(k == n && p[1 + n] == U' ') {
			return true;
		}
	}
	return false;
}

int16_t* SpanishParser_WordToIds(const char32_t* w, int32_t n, int16_t prev, int32_t* stress) {
	int16_t* ids = NULL;
	*stress	     = -1;

	if(n == 1 && w[0] == U'y') {
		arrput(ids, _ES_IY_);
		return ids;
	}

	// role of each letter as a vowel, 0 none, 1 nucleus, 2 glide
	int32_t* role  = NULL;
	int32_t* group = NULL;
	for(int32_t i = 0; i < n; i++) {
		arrput(role, 0);
		arrput(group, -1);
	}
	for(int32_t i = 0; i < n; i++) {
		char32_t c = SpanishParser_At(w, n, i);
		if(c == U'u' && (SpanishParser_At(w, n, i - 1) == U'q' || SpanishParser_At(w, n, i - 1) == U'g') && SpanishParser_FrontVowelLetter(SpanishParser_At(w, n, i + 1))) {
			continue; // silent u in que, qui, gue, gui
		}
		if(SpanishParser_IsVowelLetter(c) || (c == U'y' && i == n - 1 && i > 0 && SpanishParser_IsVowelLetter(SpanishParser_At(w, n, i - 1)))) {
			role[(size_t)i] = 2;
		}
	}

	// vowel runs split at hiatus, each group gets one nucleus
	int32_t groups = 0;
	for(int32_t i = 0; i < n; i++) {
		if(role[(size_t)i] == 0) {
			continue;
		}
		int32_t j = i;
		while(j + 1 < n && role[(size_t)j + 1] != 0) {
			j++;
		}
		int32_t start = i;
		for(int32_t k = i; k <= j; k++) {
			bool split = k > start && ((SpanishParser_IsStrong(SpanishParser_At(w, n, k)) && SpanishParser_IsStrong(SpanishParser_At(w, n, k - 1))) || (SpanishParser_IsAccented(SpanishParser_At(w, n, k)) && !SpanishParser_In(SpanishParser_At(w, n, k), U"áéó")) ||
						   (SpanishParser_IsAccented(SpanishParser_At(w, n, k - 1)) && !SpanishParser_In(SpanishParser_At(w, n, k - 1), U"áéó")));
			if(split) {
				groups++;
				start = k;
			}
			group[(size_t)k] = groups;
		}
		groups++;
		i = j;
	}
	int32_t* nucleus = NULL;
	for(int32_t g = 0; g < groups; g++) {
		arrput(nucleus, -1);
	}
	for(int32_t i = 0; i < n; i++) {
		if(role[(size_t)i] == 0 || (SpanishParser_At(w, n, i) == U'y' && i == n - 1)) {
			continue;
		}
		int32_t* nu = &nucleus[(size_t)group[(size_t)i]];
		if(*nu < 0 || SpanishParser_IsAccented(SpanishParser_At(w, n, i)) || (SpanishParser_IsStrong(SpanishParser_At(w, n, i)) && !SpanishParser_IsAccented(SpanishParser_At(w, n, *nu))) ||
		   (!SpanishParser_IsStrong(SpanishParser_At(w, n, i)) && !SpanishParser_IsStrong(SpanishParser_At(w, n, *nu)))) {
			*nu = i; // strong vowel wins, between two weak ones the second
		}
	}
	for(int32_t g = 0; g < groups; g++) {
		if(nucleus[(size_t)g] >= 0) {
			role[(size_t)nucleus[(size_t)g]] = 1;
		}
	}

	// written accent, else penultimate after a final vowel, n or s, else last
	int32_t stressGroup = -1;
	for(int32_t i = 0; i < n; i++) {
		if(SpanishParser_IsAccented(SpanishParser_At(w, n, i)) && role[(size_t)i] == 1) {
			stressGroup = group[(size_t)i];
		}
	}
	if(stressGroup < 0 && groups > 0) {
		char32_t last	= SpanishParser_At(w, n, n - 1);
		bool	 penult = SpanishParser_In(last, U"aeioun") || last == U's';
		stressGroup	= penult && groups > 1 ? groups - 2 : groups - 1;
	}

	for(int32_t i = 0; i < n; i++) {
		char32_t c = SpanishParser_At(w, n, i), c1 = SpanishParser_At(w, n, i + 1), c2 = SpanishParser_At(w, n, i + 2);
		if(role[(size_t)i] == 1) {
			if(group[(size_t)i] == stressGroup) {
				*stress = (int32_t)arrlen(ids);
			}
			arrput(ids, SpanishParser_VowelId(c));
			continue;
		}
		if(role[(size_t)i] == 2) {
			arrput(ids, SpanishParser_In(c, U"iy") ? _ES_YOD_ : _ES_W_);
			continue;
		}
		int16_t p = arrlen(ids) == 0 ? prev : arrlast(ids);
		switch(c) {
			case U'b':
			case U'v':
				arrput(ids, p < 0 || SpanishParser_IsNasal(p) ? _ES_B_ : _ES_BETA_);
				break;
			case U'd':
				arrput(ids, p < 0 || SpanishParser_IsNasal(p) || p == _ES_L_ ? _ES_D_ : _ES_DH_);
				break;
			case U'g':
				if(SpanishParser_FrontVowelLetter(c1)) {
					arrput(ids, _ES_X_);
				} else {
					arrput(ids, p < 0 || SpanishParser_IsNasal(p) ? _ES_G_ : _ES_GAMMA_);
				}
				break;
			case U'c':
				if(c1 == U'h') {
					arrput(ids, _ES_CH_);
					i++;
				} else if(SpanishParser_FrontVowelLetter(c1)) {
					arrput(ids, _ES_S_);
				} else {
					arrput(ids, SpanishParser_VoicedConsonantLetter(c1) ? _ES_GAMMA_ : _ES_K_);
				}
				break;
			case U'q':
			case U'k':
				arrput(ids, _ES_K_);
				break;
			case U'z':
				arrput(ids, SpanishParser_VoicedConsonantLetter(c1) ? _ES_Z_ : _ES_S_);
				break;
			case U's':
				arrput(ids, SpanishParser_VoicedConsonantLetter(c1) ? _ES_Z_ : _ES_S_);
				break;
			case U'j':
				arrput(ids, _ES_X_);
				break;
			case U'h':
				// hie and hue open with a consonantal glide
				if(c1 == U'i' && SpanishParser_IsVowelLetter(c2)) {
					arrput(ids, _ES_Y_);
					i++;
				} else if(c1 == U'u' && SpanishParser_IsVowelLetter(c2)) {
					arrput(ids, _ES_W_);
					i++;
				}
				break;
			case U'l':
				if(c1 == U'l') {
					arrput(ids, p < 0 || p == _ES_N_ || p == _ES_L_ ? _ES_JH_ : _ES_Y_);
					i++;
				} else {
					arrput(ids, _ES_L_);
				}
				break;
			case U'ñ':
				arrput(ids, _ES_NY_);
				break;
			case U'n':
				// place assimilation to the next consonant
				if(SpanishParser_In(c1, U"pbvmf")) {
					arrput(ids, _ES_M_);
				} else if(SpanishParser_In(c1, U"kgjq") || (c1 == U'c' && !SpanishParser_FrontVowelLetter(c2))) {
					arrput(ids, _ES_NG_);
				} else {
					arrput(ids, _ES_N_);
				}
				break;
			case U'm':
				arrput(ids, _ES_M_);
				break;
			case U'r':
				if(c1 == U'r') {
					arrput(ids, _ES_RR_);
					i++;
				} else if(i == 0 || p == _ES_N_ || p == _ES_L_ || p == _ES_S_ || p == _ES_Z_) {
					arrput(ids, _ES_RR_);
				} else {
					arrput(ids, _ES_R_);
				}
				break;
			case U'p':
				if(!(i == 0 && c1 == U's')) {
					arrput(ids, _ES_P_);
				}
				break;
			case U't':
				arrput(ids, _ES_T_);
				break;
			case U'f':
				arrput(ids, _ES_F_);
				break;
			case U'x':
				if(i == 2 && (SpanishParser_StartsWith(w, n, U"me") || SpanishParser_StartsWith(w, n, U"m\u00e9") || SpanishParser_StartsWith(w, n, U"oa") || SpanishParser_StartsWith(w, n, U"texa"))) {
					// old spelling of the j sound kept in Mexico, Oaxaca and Texas and their derivatives
					arrput(ids, _ES_X_);
				} else if(i == 0) {
					arrput(ids, _ES_S_);
				} else {
					arrput(ids, _ES_K_);
					arrput(ids, _ES_S_);
				}
				break;
			case U'y':
				arrput(ids, p < 0 || p == _ES_N_ || p == _ES_L_ ? _ES_JH_ : _ES_Y_);
				break;
			case U'w':
				arrput(ids, _ES_W_);
				break;
			default:
				break;
		}
	}
	arrfree(role);
	arrfree(group);
	arrfree(nucleus);
	return ids;
}

void SpanishParser_AppendWord(PhonemeToken** tokens, const char* word, size_t len) {
	char32_t*	     w	   = NULL;
	const unsigned char* bytes = (const unsigned char*)word;
	for(size_t i = 0; i < len;) {
		char32_t c = Helpers_Utf8Decode(bytes, len, &i);
		if(c >= U'A' && c <= U'Z') {
			c += 32;
		} else if(c >= 0xC0 && c <= 0xDE && c != 0xD7) {
			c += 32; // Latin-1 capitals
		}
		if(c != U'\'') {
			arrput(w, c);
		}
	}
	int32_t n = (int32_t)arrlen(w);

	// b, d and g after a vowel or approximant stay soft across the word boundary
	int16_t prev = -1;
	if(arrlen(*tokens) > 0 && (arrlast(*tokens).Ctrl & kSpanishWord) != 0) {
		prev = arrlast(*tokens).Phon;
	}
	int32_t	 stress = -1;
	int16_t* ids	= SpanishParser_WordToIds(w, n, prev, &stress);
	int32_t	 count	= (int32_t)arrlen(ids);
	if(count == 0) {
		arrfree(w);
		arrfree(ids);
		return;
	}
	const bool content = !SpanishParser_InList(SpanishParser_kClitics, w, n);
	arrfree(w);

	int64_t* ctrl = NULL;
	for(int32_t k = 0; k < count; k++) {
		arrput(ctrl, 0);
	}
	if(stress >= 0 && content) {
		ctrl[(size_t)stress] |= kPrimaryStress;
	}

	// syllable starts by maximal onset, glides join their nucleus, obstruent plus l or r clusters
	int32_t prevNuc = -1;
	for(int32_t k = 0; k < count; k++) {
		if(!SpanishParser_IsVowelId(ids[(size_t)k])) {
			continue;
		}
		int32_t j = k;
		while(j - 1 > prevNuc && SpanishParser_IsGlide(ids[(size_t)j - 1])) {
			j--;
		}
		int32_t start = j;
		if(prevNuc < 0) {
			start = 0;
		} else if(j - 1 > prevNuc) {
			start	      = j - 1;
			int16_t onset = ids[(size_t)j - 1];
			if(j - 2 > prevNuc && (onset == _ES_L_ || onset == _ES_R_) && SpanishParser_IsObstruent(ids[(size_t)j - 2])) {
				start = j - 2;
			}
		}
		ctrl[(size_t)start] |= kSyllable_Start;
		prevNuc = k;
	}
	ctrl[0] |= kWord_Start | (content ? kContent_Word : 0);
	for(int32_t k = 0; k < count; k++) {
		PhonemeToken tok;
		memset(&tok, 0, sizeof(tok));
		tok.Phon = ids[k];
		tok.Ctrl = ctrl[k] | kSpanishWord;
		arrput(*tokens, tok);
	}
	arrfree(ids);
	arrfree(ctrl);
}
