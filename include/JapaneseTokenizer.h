#ifndef SHARPVOX_JAPANESE_TOKENIZER_H
#define SHARPVOX_JAPANESE_TOKENIZER_H

#include <cstdint>
#include <string>
#include <vector>

namespace KonTalk {

	struct JapaneseWord {
		uint32_t    begin = 0; // bytes into the source text
		uint32_t    len	  = 0;
		std::string pron; // hiragana, empty when the word has no known reading
		uint16_t    pos	    = 0;
		uint8_t	    accent  = 255;
		const char* rule    = "*"; // accent combining rule
		const char* form    = "*"; // conjugation form
		bool	    compoundUnit = false; // continues a dictionary compound with its own accent
		bool	    unknown = false;

		// Endings and suffixes continue the previous word. Ids follow NAIST-jdic pos-id.def.
		bool AttachesLeft() const {
			bool conjunctiveParticle = pos == 18, auxiliary = pos == 25, verbSuffix = pos == 32;
			return conjunctiveParticle || auxiliary || verbSuffix || (pos >= 50 && pos <= 58);
		}
	};

	// Splits Japanese text into the cheapest word sequence (Kudo et al. 2004, Nagata 1994).
	class JapaneseTokenizer {
	    public:
		static bool Init();
		static void Shutdown();
		static bool IsAvailable();

		static std::vector<JapaneseWord> Tokenize(const std::string& text);
	};

} // namespace KonTalk

#endif // SHARPVOX_JAPANESE_TOKENIZER_H
