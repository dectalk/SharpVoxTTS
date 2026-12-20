#ifndef SHARPVOX_JAPANESE_NUMBERS_HPP
#define SHARPVOX_JAPANESE_NUMBERS_HPP

#include "JapaneseNumbers.h"
#include "stb_ds.h"

#include <string>

namespace KonTalk {
	class JapaneseNumbers {
	    private:
		static std::string TakeResult(char* result) {
			std::string out;
			if(result != NULL) {
				out.assign(result, arrlenu(result));
				arrfree(result);
			}
			return out;
		}

	    public:
		static std::string ReplaceNumbers(const std::string& text) {
			return TakeResult(JapaneseNumbers_ReplaceNumbers(text.data(), text.size()));
		}
		static std::string ToKana(const std::string& number) {
			return TakeResult(JapaneseNumbers_ToKana(number.data(), number.size()));
		}
	};
} // namespace KonTalk

#endif // SHARPVOX_JAPANESE_NUMBERS_HPP
