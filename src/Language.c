#include "../include/Language.h"

#include <string.h>

static bool Language_Is(const char* code, size_t len, const char* name) {
	return len == strlen(name) && memcmp(code, name, len) == 0;
}

bool Language_FromCode(const char* code, size_t len, Language* out) {
	if(Language_Is(code, len, "en")) {
		*out = Language_English;
	} else if(Language_Is(code, len, "ja") || Language_Is(code, len, "jp")) {
		*out = Language_Japanese;
	} else if(Language_Is(code, len, "pt") || Language_Is(code, len, "pt-br") || Language_Is(code, len, "ptbr")) {
		*out = Language_Portuguese;
	} else if(Language_Is(code, len, "es") || Language_Is(code, len, "es-mx")) {
		*out = Language_Spanish;
	} else {
		return false;
	}
	return true;
}
