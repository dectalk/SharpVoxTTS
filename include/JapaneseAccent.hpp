#ifndef SHARPVOX_JAPANESE_ACCENT_H
#define SHARPVOX_JAPANESE_ACCENT_H

#include <cstdint>
#include <vector>
#include "JapaneseTokenizer.hpp"

namespace KonTalk {

	struct JapaneseAccentPhrase {
		uint32_t firstWord = 0;
		uint32_t wordCount = 0;
		int32_t	 moras	   = 0;
		int32_t	 accent	   = 0; // mora before the pitch drop, 0 is flat
	};

	// Accent phrases and their accents, by the rules of Open JTalk 1.11 (njd_set_accent_phrase, njd_set_accent_type).
	class JapaneseAccent {
	    public:
		static std::vector<JapaneseAccentPhrase> Phrases(const std::string& text, const std::vector<JapaneseWord>& words);

		static bool    StartsMora(uint32_t kana);
		static int32_t CountMoras(const std::string& kana);
	};

} // namespace KonTalk

#endif // SHARPVOX_JAPANESE_ACCENT_H
