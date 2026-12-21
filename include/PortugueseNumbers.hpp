#ifndef SHARPVOX_PORTUGUESE_NUMBERS_HPP
#define SHARPVOX_PORTUGUESE_NUMBERS_HPP

#include "PortugueseNumbers.h"
#include "stb_ds.h"

#include <string>

namespace KonTalk {

	class PortugueseNumbers {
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
			return TakeResult(PortugueseNumbers_ReplaceNumbers(text.data(), text.size()));
		}
		static std::string ToWords(const std::string& number) {
			return TakeResult(PortugueseNumbers_ToWords(number.data(), number.size()));
		}
	};

} // namespace KonTalk

#endif // SHARPVOX_PORTUGUESE_NUMBERS_HPP
