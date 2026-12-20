#ifndef SHARPVOX_JAPANESE_NUMBERS_H
#define SHARPVOX_JAPANESE_NUMBERS_H

#include <string>

namespace KonTalk {
	class JapaneseNumbers {
	    public:
		static std::string ReplaceNumbers(const std::string& text);
		static std::string ToKana(const std::string& number);
	};
} // namespace KonTalk

#endif // SHARPVOX_JAPANESE_NUMBERS_H
