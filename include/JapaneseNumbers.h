#ifndef SHARPVOX_JAPANESE_NUMBERS_H
#define SHARPVOX_JAPANESE_NUMBERS_H

#include <string>

namespace SharpVox {
	// Reads Japanese numbers as hiragana.
	class JapaneseNumbers {
	    public:
		// Replace numeric expressions with hiragana readings, folding full-width digits and separators.
		// Handles a leading minus, thousands commas and a decimal point.
		static std::string ReplaceNumbers(const std::string& text);

		// Numeric string to hiragana, empty on invalid input.
		static std::string ToKana(const std::string& number);
	};
} // namespace SharpVox

#endif // SHARPVOX_JAPANESE_NUMBERS_H
