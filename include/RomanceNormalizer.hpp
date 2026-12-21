#ifndef SHARPVOX_ROMANCE_NORMALIZER_HPP
#define SHARPVOX_ROMANCE_NORMALIZER_HPP

#include "RomanceNormalizer.h"
#include "stb_ds.h"

#include <string>

namespace KonTalk {

	class RomanceNormalizer {
	    public:
		static std::string Normalize(const std::string& text, int language) {
			std::string out;
			char*	    result = RomanceNormalizer_Normalize(text.data(), text.size(), language);
			if(result != NULL) {
				out.assign(result, arrlenu(result));
				arrfree(result);
			}
			return out;
		}
	};

} // namespace KonTalk

#endif // SHARPVOX_ROMANCE_NORMALIZER_HPP
