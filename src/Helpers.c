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

uint32_t Helpers_Utf8Decode(const unsigned char* s, size_t n, size_t* i) {
    if((*i) >= n) return 0xFFFFFFFF;
    uint8_t b0 = s[(*i)];
    if(b0 < 0x80) {
        (*i)++;
        return b0;
    }
    if((b0 & 0xE0) == 0xC0) {
        if((*i) + 1 >= n) {
            (*i)++;
            return 0xFFFFFFFF;
        }
        uint32_t cp = ((b0 & 0x1F) << 6) | (s[(*i) + 1] & 0x3F);
        (*i) += 2;
        return cp;
    }
    if((b0 & 0xF0) == 0xE0) {
        if((*i) + 2 >= n) {
            (*i)++;
            return 0xFFFFFFFF;
        }
        uint32_t cp = ((b0 & 0x0F) << 12) | ((s[(*i) + 1] & 0x3F) << 6) | (s[(*i) + 2] & 0x3F);
        (*i) += 3;
        return cp;
    }
    if((b0 & 0xF8) == 0xF0) {
        if((*i) + 3 >= n) {
            (*i)++;
            return 0xFFFFFFFF;
        }
        uint32_t cp = ((b0 & 0x07) << 18) | ((s[(*i) + 1] & 0x3F) << 12) |
                  ((s[(*i) + 2] & 0x3F) << 6) | (s[(*i) + 3] & 0x3F);
        (*i) += 4;
        return cp;
    }
    (*i)++;
    return 0xFFFFFFFF;
}
