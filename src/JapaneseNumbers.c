#include "../include/JapaneseNumbers.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const char* const JapaneseNumbers_kDigitKana[] = {
    "れい", "いち", "に", "さん", "よん", "ご", "ろく", "なな", "はち", "きゅう"};

static const char* const JapaneseNumbers_kThousands[] = {
    "", "せん", "にせん", "さんぜん", "よんせん", "ごせん", "ろくせん", "ななせん", "はっせん", "きゅうせん"};

static const char* const JapaneseNumbers_kHundreds[] = {
    "", "ひゃく", "にひゃく", "さんびゃく", "よんひゃく", "ごひゃく", "ろっぴゃく", "ななひゃく", "はっぴゃく", "きゅうひゃく"};

static const char* const JapaneseNumbers_kTens[] = {
    "", "じゅう", "にじゅう", "さんじゅう", "よんじゅう", "ごじゅう", "ろくじゅう", "ななじゅう", "はちじゅう", "きゅうじゅう"};

// big units by 4 digit group index, group 1 = 10^4 up to group 4 = 10^16.
static const char* const JapaneseNumbers_kBigUnits[] = {"", "まん", "おく", "ちょう", "けい"};

typedef struct {
    const char* from;
    const char* to;
} JapaneseNumbers_Ending;

// unit index 1..4. MAN and OKU add no change. CHOU geminates after ICHI, HACHI, JUU, KEI also after ROKU and HYAKU.
static const JapaneseNumbers_Ending JapaneseNumbers_kChouEndings[] = {
    {"じゅう", "じゅっ"}, {"いち", "いっ"}, {"はち", "はっ"}};

static const JapaneseNumbers_Ending JapaneseNumbers_kKeiEndings[] = {
    {"じゅう", "じゅっ"}, {"ひゃく", "ひゃっ"}, {"いち", "いっ"}, {"ろく", "ろっ"}, {"はち", "はっ"}};

static void JapaneseNumbers_DigitString(char** out, const char* digits, size_t length) {
    for(size_t i = 0; i < length; i++) {
        if(Helpers_IsDigit(digits[i])) {
            Helpers_Append(out, JapaneseNumbers_kDigitKana[(size_t)(digits[i] - '0')]);
        }
    }
}

// 1..9999
static void JapaneseNumbers_ReadGroup(char** out, int32_t n) {
    Helpers_Append(out, JapaneseNumbers_kThousands[n / 1000]);
    Helpers_Append(out, JapaneseNumbers_kHundreds[(n / 100) % 10]);
    Helpers_Append(out, JapaneseNumbers_kTens[(n / 10) % 10]);
    int32_t ones = n % 10;
    if(ones != 0) {
        Helpers_Append(out, JapaneseNumbers_kDigitKana[ones]);
    }
}

// unit after the group reading that starts at start in out, chou and kei change the group's last sound
static void JapaneseNumbers_AttachBigUnit(char** out, size_t start, int32_t unitIndex) {
    if(unitIndex > 2) {
        const JapaneseNumbers_Ending* endings = unitIndex == 3 ? JapaneseNumbers_kChouEndings : JapaneseNumbers_kKeiEndings;
        size_t count = unitIndex == 3 ? sizeof(JapaneseNumbers_kChouEndings) / sizeof(JapaneseNumbers_kChouEndings[0])
                                      : sizeof(JapaneseNumbers_kKeiEndings) / sizeof(JapaneseNumbers_kKeiEndings[0]);
        for(size_t i = 0; i < count; i++) {
            if(Helpers_EndsWith(*out + start, arrlenu(*out) - start, endings[i].from)) {
                arrsetlen(*out, arrlenu(*out) - strlen(endings[i].from));
                Helpers_Append(out, endings[i].to);
                break;
            }
        }
    }
    Helpers_Append(out, JapaneseNumbers_kBigUnits[unitIndex]);
}

static void JapaneseNumbers_ReadInteger(char** out, const char* digits, size_t length) {
    // leading zeros and very long digit strings are read digit by digit
    if(length > 20 || (length > 1 && digits[0] == '0')) {
        JapaneseNumbers_DigitString(out, digits, length);
        return;
    }
    // split from the right into groups of four
    int32_t groups[5]  = {0, 0, 0, 0, 0};
    int32_t groupIndex = 0;
    for(size_t end = length; end > 0 && groupIndex < 5;) {
        size_t  start = end > 4 ? end - 4 : 0;
        int32_t value = 0;
        for(size_t i = start; i < end; i++) {
            value = value * 10 + (digits[i] - '0');
        }
        groups[groupIndex++] = value;
        end                  = start;
    }
    size_t begin = arrlenu(*out);
    for(int32_t gi = groupIndex - 1; gi >= 0; gi--) {
        if(groups[gi] == 0) {
            continue;
        }
        size_t part = arrlenu(*out);
        JapaneseNumbers_ReadGroup(out, groups[gi]);
        if(gi > 0) {
            JapaneseNumbers_AttachBigUnit(out, part, gi);
        }
    }
    if(arrlenu(*out) == begin) {
        Helpers_Append(out, "れい");
    }
}

// Unsigned number at pos, with optional thousands commas and decimal fraction
static bool JapaneseNumbers_ParseUnsigned(const char* s, size_t length, size_t pos, size_t* end, char** intDigits,
					  char** fracDigits, bool* hasPoint) {
    size_t p     = pos;
    char*  first = NULL;
    while(p < length && Helpers_IsDigit(s[p])) {
        arrput(first, s[p++]);
    }
    if(first == NULL) {
        return false;
    }
    // commas count only with 1-3 first digits and three-digit groups
    if(p < length && s[p] == ',' && arrlenu(first) <= 3) {
        size_t q	  = p;
        size_t before = arrlenu(first);
        bool   ok	  = true;
        while(q < length && s[q] == ',') {
            if(length - q < 4 || !Helpers_IsDigit(s[q + 1]) || !Helpers_IsDigit(s[q + 2]) ||
               !Helpers_IsDigit(s[q + 3]) || (length - q > 4 && Helpers_IsDigit(s[q + 4]))) {
                ok = false;
                break;
            }
            Helpers_AppendN(&first, s + q + 1, 3);
            q += 4;
        }
        if(ok) {
            p = q;
        } else {
            arrsetlen(first, before);
        }
    }
    char* frac  = NULL;
    bool  point = false;
    if(p < length && s[p] == '.') {
        size_t q = p + 1;
        while(q < length && Helpers_IsDigit(s[q])) {
            arrput(frac, s[q++]);
        }
        if(frac != NULL) {
            point = true;
            p     = q;
        }
    }
    *end	= p;
    *intDigits	= first;
    *fracDigits	= frac;
    *hasPoint	= point;
    return true;
}

static void JapaneseNumbers_ReadUnsigned(char** out, const char* intDigits, const char* fracDigits, bool hasPoint) {
    JapaneseNumbers_ReadInteger(out, intDigits, arrlenu(intDigits));
    if(hasPoint) {
        Helpers_Append(out, "てん");
        JapaneseNumbers_DigitString(out, fracDigits, arrlenu(fracDigits));
    }
}

// full width ASCII letters, digits and number symbols (U+FF0x-U+FF5x, U+FFE5, U+2212) to ASCII, returns bytes consumed
static size_t JapaneseNumbers_FoldChar(const char* s, size_t length, size_t i, char** out) {
    if(length - i < 3) {
        return 0;
    }
    const unsigned char b0 = (unsigned char)s[i];
    const unsigned char b1 = (unsigned char)s[i + 1];
    const unsigned char b2 = (unsigned char)s[i + 2];
    uint32_t		cp = ((uint32_t)(b0 & 0x0F) << 12) | ((uint32_t)(b1 & 0x3F) << 6) | (b2 & 0x3F);
    if((b0 & 0xF0) != 0xE0) {
        return 0;
    }
    if((cp >= 0xFF10 && cp <= 0xFF19) || (cp >= 0xFF21 && cp <= 0xFF3A) || (cp >= 0xFF41 && cp <= 0xFF5A)) {
        arrput(*out, (char)(cp - 0xFF00 + 0x20));
        return 3;
    }
    switch(cp) {
        case 0xFF05: arrput(*out, '%'); return 3;
        case 0xFF0C: arrput(*out, ','); return 3;
        case 0xFF0D: arrput(*out, '-'); return 3;
        case 0x2212: arrput(*out, '-'); return 3;
        case 0xFF0E: arrput(*out, '.'); return 3;
        case 0xFF1A: arrput(*out, ':'); return 3;
        case 0xFFE5: Helpers_Append(out, "\xc2\xa5"); return 3;
        default: return 0;
    }
}

static char* JapaneseNumbers_FoldFullNumberChars(const char* text, size_t length) {
    char* out = NULL;
    arrsetcap(out, length);
    for(size_t i = 0; i < length;) {
        size_t used = JapaneseNumbers_FoldChar(text, length, i, &out);
        if(used > 0) {
            i += used;
        } else {
            arrput(out, text[i++]);
        }
    }
    return out;
}

// units read after a number, longest first so km is not taken as m
static const JapaneseNumbers_Ending JapaneseNumbers_kUnits[] = {
    {"km", "きろめーとる"}, {"kg", "きろぐらむ"}, {"cm", "せんちめーとる"}, {"mm", "みりめーとる"}, {"ml", "みりりっとる"},
    {"mL", "みりりっとる"}, {"GB", "ぎがばいと"}, {"MB", "めがばいと"}, {"KB", "きろばいと"}, {"kB", "きろばいと"},
    {"m", "めーとる"}, {"g", "ぐらむ"}, {"L", "りっとる"}};

static size_t JapaneseNumbers_ReadUnit(const char* s, size_t length, size_t pos, char** out) {
    for(size_t k = 0; k < sizeof(JapaneseNumbers_kUnits) / sizeof(JapaneseNumbers_kUnits[0]); k++) {
        size_t n = strlen(JapaneseNumbers_kUnits[k].from);
        if(length - pos >= n && memcmp(s + pos, JapaneseNumbers_kUnits[k].from, n) == 0 &&
           !(pos + n < length && Helpers_IsAsciiAlnum(s[pos + n]))) {
            Helpers_Append(out, JapaneseNumbers_kUnits[k].to);
            return n;
        }
    }
    return 0;
}

static const char* const JapaneseNumbers_kMinuteOnes[] = {
    "", "いっぷん", "にふん", "さんぷん", "よんぷん", "ごふん", "ろっぷん", "ななふん", "はっぷん", "きゅうふん"};

// H:MM clock time at pos, read as hours ji and minutes fun with their sound changes
static bool JapaneseNumbers_ReadTime(const char* s, size_t length, size_t pos, size_t* end, char** out) {
    size_t p = pos;
    while(p < length && Helpers_IsDigit(s[p])) {
        p++;
    }
    if(p - pos < 1 || p - pos > 2 || p + 3 > length || s[p] != ':' || !Helpers_IsDigit(s[p + 1]) ||
       !Helpers_IsDigit(s[p + 2]) || (p + 3 < length && Helpers_IsDigit(s[p + 3]))) {
        return false;
    }
    int32_t hour   = p - pos == 2 ? (s[pos] - '0') * 10 + (s[pos + 1] - '0') : s[pos] - '0';
    int32_t minute = (s[p + 1] - '0') * 10 + (s[p + 2] - '0');
    if(hour > 24 || minute > 59) {
        return false;
    }
    // 4, 7 and 9 o'clock take yo, shichi and ku
    int32_t ones = hour % 10;
    if(hour >= 10) {
        Helpers_Append(out, JapaneseNumbers_kTens[hour / 10]);
    }
    if(ones == 4) {
        Helpers_Append(out, "よ");
    } else if(ones == 7) {
        Helpers_Append(out, "しち");
    } else if(ones == 9) {
        Helpers_Append(out, "く");
    } else if(ones != 0 || hour == 0) {
        Helpers_Append(out, JapaneseNumbers_kDigitKana[ones]);
    }
    Helpers_Append(out, "じ");
    if(minute > 0) {
        if(minute >= 10) {
            const char* tens = JapaneseNumbers_kTens[minute / 10];
            // a round ten geminates, juu to jup
            if(minute % 10 == 0) {
                Helpers_AppendN(out, tens, strlen(tens) - strlen("う"));
                Helpers_Append(out, "っぷん");
            } else {
                Helpers_Append(out, tens);
            }
        }
        Helpers_Append(out, JapaneseNumbers_kMinuteOnes[minute % 10]);
    }
    *end = p + 3;
    return true;
}

char* JapaneseNumbers_ToKana(const char* number, size_t length) {
    if(number == NULL || length == 0) {
        return NULL;
    }
    size_t pos	= 0;
    bool   negative = false;
    if(number[pos] == '-') {
        negative = true;
        pos++;
    }
    char* intDigits	 = NULL;
    char* fracDigits	 = NULL;
    bool  hasPoint	 = false;
    size_t end		 = pos;
    if(!JapaneseNumbers_ParseUnsigned(number, length, pos, &end, &intDigits, &fracDigits, &hasPoint) || end != length) {
        arrfree(intDigits);
        arrfree(fracDigits);
        return NULL;
    }
    char* out = NULL;
    if(negative) {
        Helpers_Append(&out, "まいなす");
    }
    JapaneseNumbers_ReadUnsigned(&out, intDigits, fracDigits, hasPoint);
    arrfree(intDigits);
    arrfree(fracDigits);
    return out;
}

char* JapaneseNumbers_ReplaceNumbers(const char* text, size_t length) {
    if(text == NULL || length == 0) {
        return NULL;
    }
    char*  folded	  = JapaneseNumbers_FoldFullNumberChars(text, length);
    size_t foldedLength = arrlenu(folded);
    char*  out	  = NULL;
    for(size_t i = 0; i < foldedLength;) {
        size_t pos	= i;
        bool   negative = false;
        // A minus sign only counts when it is not glued to a word or another number.
        if(folded[pos] == '-' && pos + 1 < foldedLength && Helpers_IsDigit(folded[pos + 1]) &&
           (pos == 0 || !Helpers_IsAsciiAlnum(folded[pos - 1]))) {
            negative = true;
            pos++;
        }
        // yen sign before the amount is read after it
        bool yen = false;
        if(!negative && foldedLength - pos > 2 && (unsigned char)folded[pos] == 0xC2 && (unsigned char)folded[pos + 1] == 0xA5 &&
           Helpers_IsDigit(folded[pos + 2])) {
            yen = true;
            pos += 2;
        }
        if(!Helpers_IsDigit(folded[pos])) {
            arrput(out, folded[i++]);
            continue;
        }
        size_t timeEnd = pos;
        if(!negative && !yen && JapaneseNumbers_ReadTime(folded, foldedLength, pos, &timeEnd, &out)) {
            i = timeEnd;
            continue;
        }
        char*  intDigits = NULL;
        char*  fracDigits = NULL;
        bool   hasPoint = false;
        size_t end	 = pos;
        // IsDigit() above guarantees that ParseUnsigned() succeeds.
        (void)JapaneseNumbers_ParseUnsigned(folded, foldedLength, pos, &end, &intDigits, &fracDigits, &hasPoint);
        if(negative) {
            Helpers_Append(&out, "まいなす");
        }
        JapaneseNumbers_ReadUnsigned(&out, intDigits, fracDigits, hasPoint);
        arrfree(intDigits);
        arrfree(fracDigits);
        if(end < foldedLength && folded[end] == '%') {
            Helpers_Append(&out, "ぱーせんと");
            end++;
        } else if(end < foldedLength) {
            end += JapaneseNumbers_ReadUnit(folded, foldedLength, end, &out);
        }
        if(yen) {
            Helpers_Append(&out, "えん");
        }
        i = end;
    }
    arrfree(folded);
    return out;
}
