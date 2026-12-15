#ifndef SHARPVOX_LANGUAGE_H
#define SHARPVOX_LANGUAGE_H

#include <cstdint>
#include <string>

namespace SharpVox {
	enum class Language : uint8_t {
		English	   = 0,
		Japanese   = 1,
		Portuguese = 2,
		Spanish	   = 3
	};

	// Lowercase code from [:lang xx] to a language, false if unknown
	inline bool LanguageFromCode(const std::string& code, Language& out) {
		if(code == "en") {
			out = Language::English;
		} else if(code == "ja" || code == "jp") {
			out = Language::Japanese;
		} else if(code == "pt" || code == "pt-br" || code == "ptbr") {
			out = Language::Portuguese;
		} else if(code == "es" || code == "es-mx") {
			out = Language::Spanish;
		} else {
			return false;
		}
		return true;
	}

} // namespace SharpVox

#endif // SHARPVOX_LANGUAGE_H
