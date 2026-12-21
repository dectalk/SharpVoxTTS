#ifndef SHARPVOX_HELPERS_H
#define SHARPVOX_HELPERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// char32_t for U"" literals, C11 spells it uint_least32_t and not every libc ships uchar.h
#ifndef __cplusplus
typedef uint_least32_t char32_t;
#endif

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
// Decodes the UTF-8 code point at *i and advances past it, 0xFFFFFFFF for a bad or cut sequence
uint32_t Helpers_Utf8Decode(const unsigned char* s, size_t n, size_t* i);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_HELPERS_H
