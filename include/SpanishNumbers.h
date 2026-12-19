#ifndef SHARPVOX_SPANISH_NUMBERS_H
#define SHARPVOX_SPANISH_NUMBERS_H

#include <string>

namespace SharpVox {
	class SpanishNumbers {
	    public:
		static std::string ReplaceNumbers(const std::string& text);
		static std::string ToWords(const std::string& number);
	};
} // namespace SharpVox

#endif // SHARPVOX_SPANISH_NUMBERS_H
