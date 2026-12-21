#include "../include/SpanishParser.hpp"
#include "../include/JapaneseParser.hpp"
#include "../include/PhonemeDefs.h"

// Mexican Spanish letter-to-phone and stress rules, after Bonaventura, Giuliani, Garrido and Ortin (1998) with seseo and yeismo

namespace KonTalk {

	namespace {
		// articles, prepositions, clitic pronouns, conjunctions, left unstressed
		const char32_t* const kClitics =
		    U" el la los las lo le les un una unos unas de del a al en con por para sin y e o u ni que se me te "
		    U"nos os mi mis tu tus su sus como cuando donde pero si mas ";

		bool In(char32_t c, const char32_t* set) {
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

		bool IsVowelLetter(char32_t c) {
			return In(c, U"aeiouáéíóúü");
		}

		// a e o, or any vowel carrying an accent, forms its own syllable next to another vowel
		bool IsStrong(char32_t c) {
			return In(c, U"aeoáéóíú");
		}

		bool IsAccented(char32_t c) {
			return In(c, U"áéíóú");
		}

		int16_t VowelId(char32_t c) {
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

		bool IsNasal(int16_t id) {
			return id == _ES_M_ || id == _ES_N_ || id == _ES_NG_ || id == _ES_NY_;
		}

		bool IsGlide(int16_t id) {
			return id == _ES_YOD_ || id == _ES_W_;
		}

		bool IsVowelId(int16_t id) {
			return id >= _ES_AA_ && id <= _ES_UW_;
		}

		bool IsObstruent(int16_t id) {
			return (id >= _ES_P_ && id <= _ES_DH_) || id == _ES_BETA_ || id == _ES_GAMMA_;
		}

		// letters that start a voiced consonant, for s, z and c voicing assimilation
		bool VoicedConsonantLetter(char32_t c) {
			return In(c, U"bdglmnrvyñ");
		}

		bool FrontVowelLetter(char32_t c) {
			return In(c, U"eiéí");
		}
	} // namespace

	std::vector<int16_t> SpanishParser::WordToIds(const std::u32string& w, int16_t prev, int32_t& stress) {
		std::vector<int16_t> ids;
		stress	    = -1;
		const int32_t n = (int32_t)w.size();
		auto	      at = [&](int32_t i) -> char32_t { return i >= 0 && i < n ? w[(size_t)i] : 0; };

		if(w == U"y") {
			ids.push_back(_ES_IY_);
			return ids;
		}

		// role of each letter as a vowel, 0 none, 1 nucleus, 2 glide
		std::vector<int32_t> role((size_t)n, 0);
		std::vector<int32_t> group((size_t)n, -1);
		for(int32_t i = 0; i < n; i++) {
			char32_t c = at(i);
			if(c == U'u' && (at(i - 1) == U'q' || at(i - 1) == U'g') && FrontVowelLetter(at(i + 1))) {
				continue; // silent u in que, qui, gue, gui
			}
			if(IsVowelLetter(c) || (c == U'y' && i == n - 1 && i > 0 && IsVowelLetter(at(i - 1)))) {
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
				bool split = k > start && ((IsStrong(at(k)) && IsStrong(at(k - 1))) || (IsAccented(at(k)) && !In(at(k), U"áéó")) ||
							   (IsAccented(at(k - 1)) && !In(at(k - 1), U"áéó")));
				if(split) {
					groups++;
					start = k;
				}
				group[(size_t)k] = groups;
			}
			groups++;
			i = j;
		}
		std::vector<int32_t> nucleus((size_t)groups, -1);
		for(int32_t i = 0; i < n; i++) {
			if(role[(size_t)i] == 0 || (at(i) == U'y' && i == n - 1)) {
				continue;
			}
			int32_t& nu = nucleus[(size_t)group[(size_t)i]];
			if(nu < 0 || IsAccented(at(i)) || (IsStrong(at(i)) && !IsAccented(at(nu))) ||
			   (!IsStrong(at(i)) && !IsStrong(at(nu)))) {
				nu = i; // strong vowel wins, between two weak ones the second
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
			if(IsAccented(at(i)) && role[(size_t)i] == 1) {
				stressGroup = group[(size_t)i];
			}
		}
		if(stressGroup < 0 && groups > 0) {
			char32_t last = at(n - 1);
			bool	 penult = In(last, U"aeioun") || last == U's';
			stressGroup	= penult && groups > 1 ? groups - 2 : groups - 1;
		}

		auto last = [&]() -> int16_t { return ids.empty() ? prev : ids.back(); };
		for(int32_t i = 0; i < n; i++) {
			char32_t c = at(i), c1 = at(i + 1), c2 = at(i + 2);
			if(role[(size_t)i] == 1) {
				if(group[(size_t)i] == stressGroup) {
					stress = (int32_t)ids.size();
				}
				ids.push_back(VowelId(c));
				continue;
			}
			if(role[(size_t)i] == 2) {
				ids.push_back(In(c, U"iy") ? _ES_YOD_ : _ES_W_);
				continue;
			}
			int16_t p = last();
			switch(c) {
				case U'b':
				case U'v':
					ids.push_back(p < 0 || IsNasal(p) ? _ES_B_ : _ES_BETA_);
					break;
				case U'd':
					ids.push_back(p < 0 || IsNasal(p) || p == _ES_L_ ? _ES_D_ : _ES_DH_);
					break;
				case U'g':
					if(FrontVowelLetter(c1)) {
						ids.push_back(_ES_X_);
					} else {
						ids.push_back(p < 0 || IsNasal(p) ? _ES_G_ : _ES_GAMMA_);
					}
					break;
				case U'c':
					if(c1 == U'h') {
						ids.push_back(_ES_CH_);
						i++;
					} else if(FrontVowelLetter(c1)) {
						ids.push_back(_ES_S_);
					} else {
						ids.push_back(VoicedConsonantLetter(c1) ? _ES_GAMMA_ : _ES_K_);
					}
					break;
				case U'q':
				case U'k':
					ids.push_back(_ES_K_);
					break;
				case U'z':
					ids.push_back(VoicedConsonantLetter(c1) ? _ES_Z_ : _ES_S_);
					break;
				case U's':
					ids.push_back(VoicedConsonantLetter(c1) ? _ES_Z_ : _ES_S_);
					break;
				case U'j':
					ids.push_back(_ES_X_);
					break;
				case U'h':
					// hie and hue open with a consonantal glide
					if(c1 == U'i' && IsVowelLetter(c2)) {
						ids.push_back(_ES_Y_);
						i++;
					} else if(c1 == U'u' && IsVowelLetter(c2)) {
						ids.push_back(_ES_W_);
						i++;
					}
					break;
				case U'l':
					if(c1 == U'l') {
						ids.push_back(p < 0 || p == _ES_N_ || p == _ES_L_ ? _ES_JH_ : _ES_Y_);
						i++;
					} else {
						ids.push_back(_ES_L_);
					}
					break;
				case U'ñ':
					ids.push_back(_ES_NY_);
					break;
				case U'n':
					// place assimilation to the next consonant
					if(In(c1, U"pbvmf")) {
						ids.push_back(_ES_M_);
					} else if(In(c1, U"kgjq") || (c1 == U'c' && !FrontVowelLetter(c2))) {
						ids.push_back(_ES_NG_);
					} else {
						ids.push_back(_ES_N_);
					}
					break;
				case U'm':
					ids.push_back(_ES_M_);
					break;
				case U'r':
					if(c1 == U'r') {
						ids.push_back(_ES_RR_);
						i++;
					} else if(i == 0 || p == _ES_N_ || p == _ES_L_ || p == _ES_S_ || p == _ES_Z_) {
						ids.push_back(_ES_RR_);
					} else {
						ids.push_back(_ES_R_);
					}
					break;
				case U'p':
					if(!(i == 0 && c1 == U's')) {
						ids.push_back(_ES_P_);
					}
					break;
				case U't':
					ids.push_back(_ES_T_);
					break;
				case U'f':
					ids.push_back(_ES_F_);
					break;
				case U'x':
					if(i == 2 && (w.compare(0, 2, U"me") == 0 || w.compare(0, 2, U"m\u00e9") == 0 || w.compare(0, 2, U"oa") == 0 || w.compare(0, 4, U"texa") == 0)) {
						// old spelling of the j sound kept in Mexico, Oaxaca and Texas and their derivatives
						ids.push_back(_ES_X_);
					} else if(i == 0) {
						ids.push_back(_ES_S_);
					} else {
						ids.push_back(_ES_K_);
						ids.push_back(_ES_S_);
					}
					break;
				case U'y':
					ids.push_back(p < 0 || p == _ES_N_ || p == _ES_L_ ? _ES_JH_ : _ES_Y_);
					break;
				case U'w':
					ids.push_back(_ES_W_);
					break;
				default:
					break;
			}
		}
		return ids;
	}

	void SpanishParser::AppendWord(std::vector<PhonemeToken>& tokens, const std::string& word) {
		std::u32string w;
		const auto*    bytes = reinterpret_cast<const unsigned char*>(word.data());
		for(size_t i = 0; i < word.size();) {
			char32_t c = JapaneseParser::Utf8Decode(bytes, word.size(), i);
			if(c >= U'A' && c <= U'Z') {
				c += 32;
			} else if(c >= 0xC0 && c <= 0xDE && c != 0xD7) {
				c += 32; // Latin-1 capitals
			}
			if(c != U'\'') {
				w.push_back(c);
			}
		}

		// b, d and g after a vowel or approximant stay soft across the word boundary
		int16_t prev = -1;
		if(!tokens.empty() && (tokens.back().Ctrl & kSpanishWord) != 0) {
			prev = tokens.back().Phon;
		}
		int32_t		     stress = -1;
		std::vector<int16_t> ids    = WordToIds(w, prev, stress);
		if(ids.empty()) {
			return;
		}
		const bool content = std::u32string(kClitics).find(U" " + w + U" ") == std::u32string::npos;

		std::vector<int64_t> ctrl(ids.size(), 0);
		if(stress >= 0 && content) {
			ctrl[(size_t)stress] |= kPrimaryStress;
		}

		// syllable starts by maximal onset, glides join their nucleus, obstruent plus l or r clusters
		int32_t prevNuc = -1;
		for(int32_t k = 0; k < (int32_t)ids.size(); k++) {
			if(!IsVowelId(ids[(size_t)k])) {
				continue;
			}
			int32_t j = k;
			while(j - 1 > prevNuc && IsGlide(ids[(size_t)j - 1])) {
				j--;
			}
			int32_t start = j;
			if(prevNuc < 0) {
				start = 0;
			} else if(j - 1 > prevNuc) {
				start	      = j - 1;
				int16_t onset = ids[(size_t)j - 1];
				if(j - 2 > prevNuc && (onset == _ES_L_ || onset == _ES_R_) && IsObstruent(ids[(size_t)j - 2])) {
					start = j - 2;
				}
			}
			ctrl[(size_t)start] |= kSyllable_Start;
			prevNuc = k;
		}
		ctrl[0] |= kWord_Start | (content ? kContent_Word : 0);
		for(size_t k = 0; k < ids.size(); k++) {
			PhonemeToken tok{};
			tok.Phon = ids[k];
			tok.Ctrl = ctrl[k] | kSpanishWord;
			tokens.push_back(tok);
		}
	}

} // namespace KonTalk
