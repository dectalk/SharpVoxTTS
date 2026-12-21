#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "stb_ds.h"

#include <string>

// Copies an stb_ds char array into a string and frees it, NULL gives an empty string
inline std::string TempCppTools_TakeString(char* array) {
	std::string out;
	if(array != NULL) {
		out.assign(array, arrlenu(array));
		arrfree(array);
	}
	return out;
}

#endif // SHARPVOX_TEMP_CPP_TOOLS_HPP
