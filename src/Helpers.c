#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <string.h>

bool Helpers_IsDigit(char c) {
    return c >= '0' && c <= '9';
}

bool Helpers_IsAsciiAlnum(char c) {
    return Helpers_IsDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

void Helpers_Append(char** out, const char* text) {
    Helpers_AppendN(out, text, strlen(text));
}

void Helpers_AppendN(char** out, const char* text, size_t length) {
    if(length == 0) {
        return;
    }
    memcpy(arraddnptr(*out, length), text, length);
}

bool Helpers_StartsWithAt(const char* s, size_t length, size_t pos, const char* prefix) {
    size_t n = strlen(prefix);
    return pos <= length && length - pos >= n && memcmp(s + pos, prefix, n) == 0;
}

bool Helpers_EndsWith(const char* s, size_t length, const char* suffix) {
    size_t n = strlen(suffix);
    return length >= n && memcmp(s + length - n, suffix, n) == 0;
}
