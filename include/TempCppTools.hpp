#ifndef SHARPVOX_TEMP_CPP_TOOLS_HPP
#define SHARPVOX_TEMP_CPP_TOOLS_HPP

// C++ helpers for code not yet ported to C, removed once their callers are C
#include "VoiceData.h"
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

// Baseline VoiceData as a value, for constructor delegation and member initializers
inline VoiceData TempCppTools_BaselineVoice() {
	VoiceData v;
	VoiceData_Init(&v);
	return v;
}

#endif // SHARPVOX_TEMP_CPP_TOOLS_HPP
