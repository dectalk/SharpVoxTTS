#ifndef SHARPVOX_SPANISH_PARSER_H
#define SHARPVOX_SPANISH_PARSER_H

#include <string>
#include <vector>
#include "../include/AudioProcessor.h"

namespace SharpVox {
	class SpanishParser {
	    public:
		static void AppendWord(std::vector<PhonemeToken>& tokens, const std::string& word);
		// Phoneme IDs of one lowercase word, stressed vowel index in stress, prev is the phoneme before the word or -1
		static std::vector<int16_t> WordToIds(const std::u32string& word, int16_t prev, int32_t& stress);
	};
} // namespace SharpVox

#endif // SHARPVOX_SPANISH_PARSER_H
