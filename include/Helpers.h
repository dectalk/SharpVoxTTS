#ifndef SHARPVOX_HELPERS_H
#define SHARPVOX_HELPERS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Text helpers shared by the C modules, out is an stb_ds dynamic char array
bool Helpers_IsDigit(char c);
bool Helpers_IsAsciiAlnum(char c);
void Helpers_Append(char** out, const char* text);
void Helpers_AppendN(char** out, const char* text, size_t length);
bool Helpers_StartsWithAt(const char* s, size_t length, size_t pos, const char* prefix);
bool Helpers_EndsWith(const char* s, size_t length, const char* suffix);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_HELPERS_H
