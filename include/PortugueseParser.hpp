#ifndef SHARPVOX_PORTUGUESE_PARSER_H
#define SHARPVOX_PORTUGUESE_PARSER_H

#include <string>
#include <vector>
#include "../include/AudioProcessor.hpp"

namespace KonTalk {
	class PortugueseParser {
	    public:
		static void AppendWord(std::vector<PhonemeToken>& tokens, const std::string& word);
		static std::vector<std::string> WordToPhones(const std::u32string& word);
	};
} // namespace KonTalk

#endif // SHARPVOX_PORTUGUESE_PARSER_H
