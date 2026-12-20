#include "../include/JapaneseNumbers.h"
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

static bool JapaneseNumbers_IsDigit(char c) {
    return c >= '0' && c <= '9';
}

static bool JapaneseNumbers_IsAsciiAlnum(char c) {
    return JapaneseNumbers_IsDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static void JapaneseNumbers_AppendN(char** out, const char* text, size_t length) {
    for(size_t i = 0; i < length; i++) {
        arrput(*out, text[i]);
    }
}

static void JapaneseNumbers_AppendString(char** out, const char* text) {
    JapaneseNumbers_AppendN(out, text, strlen(text));
}

static char* JapaneseNumbers_Copy(const char* text, size_t length) {
    char* out = NULL;
    arrsetcap(out, length);
    memcpy(out, text, length);
    arrsetlen(out, length);
    return out;
}

static char* JapaneseNumbers_CopyString(const char* text) {
    return JapaneseNumbers_Copy(text, strlen(text));
}

static char* JapaneseNumbers_DigitString(const char* digits, size_t length) {
    char* out = NULL;
    for(size_t i = 0; i < length; i++) {
        const char c = digits[i];
        if(JapaneseNumbers_IsDigit(c)) {
            JapaneseNumbers_AppendString(&out, JapaneseNumbers_kDigitKana[(size_t)(c - '0')]);
        }
    }
    return out;
}

// 1..9999.
static char* JapaneseNumbers_ReadGroup(int32_t n) {
    char* out = NULL;
    JapaneseNumbers_AppendString(&out, JapaneseNumbers_kThousands[n / 1000]);
    JapaneseNumbers_AppendString(&out, JapaneseNumbers_kHundreds[(n / 100) % 10]);
    JapaneseNumbers_AppendString(&out, JapaneseNumbers_kTens[(n / 10) % 10]);
    const int32_t ones = n % 10;
    if(ones != 0) {
        JapaneseNumbers_AppendString(&out, JapaneseNumbers_kDigitKana[ones]);
    }
    return out;
}

static char* JapaneseNumbers_AttachBigUnit(const char* reading, size_t length, int32_t unitIndex) {
    if(unitIndex <= 2) {
        char* out = JapaneseNumbers_Copy(reading, length);
        JapaneseNumbers_AppendString(&out, JapaneseNumbers_kBigUnits[unitIndex]);
        return out;
    }
    char* body = JapaneseNumbers_Copy(reading, length);
    const JapaneseNumbers_Ending* endings = unitIndex == 3 ? JapaneseNumbers_kChouEndings : JapaneseNumbers_kKeiEndings;
    const size_t		    count   = unitIndex == 3 ? sizeof(JapaneseNumbers_kChouEndings) / sizeof(JapaneseNumbers_kChouEndings[0])
					       : sizeof(JapaneseNumbers_kKeiEndings) / sizeof(JapaneseNumbers_kKeiEndings[0]);
    for(size_t i = 0; i < count; i++) {
        const char* from    = endings[i].from;
        const size_t fromLen = strlen(from);
        const size_t bodyLen = arrlenu(body);
        if(bodyLen >= fromLen && memcmp(body + (bodyLen - fromLen), from, fromLen) == 0) {
            arrsetlen(body, bodyLen - fromLen);
            JapaneseNumbers_AppendString(&body, endings[i].to);
            break;
        }
    }
    JapaneseNumbers_AppendString(&body, JapaneseNumbers_kBigUnits[unitIndex]);
    return body;
}

static char* JapaneseNumbers_ReadInteger(const char* digits, size_t length) {
    // leading zeros and very long digit strings are read digit by digit
    if(length > 20 || (length > 1 && digits[0] == '0')) {
        return JapaneseNumbers_DigitString(digits, length);
    }
    // split from the right into groups of four
    int32_t groups[5]  = {0, 0, 0, 0, 0};
    int32_t groupIndex = 0;
    for(size_t end = length; end > 0 && groupIndex < 5;) {
        size_t	start = end > 4 ? end - 4 : 0;
        int32_t value = 0;
        for(size_t i = start; i < end; i++) {
            value = value * 10 + (digits[i] - '0');
        }
        groups[groupIndex++] = value;
        end		     = start;
    }
    char* out = NULL;
    for(int32_t gi = groupIndex - 1; gi >= 0; gi--) {
        if(groups[gi] == 0) {
            continue;
        }
        char* part = JapaneseNumbers_ReadGroup(groups[gi]);
        if(gi > 0) {
            char* attached = JapaneseNumbers_AttachBigUnit(part, arrlenu(part), gi);
            arrfree(part);
            part = attached;
        }
        JapaneseNumbers_AppendN(&out, part, arrlenu(part));
        arrfree(part);
    }
    return out == NULL ? JapaneseNumbers_CopyString("れい") : out;
}

// Unsigned number at pos, with optional thousands commas and decimal fraction
static bool JapaneseNumbers_ParseUnsigned(const char* s, size_t length, size_t pos, size_t* end, char** intDigits,
					  char** fracDigits, bool* hasPoint) {
    size_t p     = pos;
    char*  first = NULL;
    while(p < length && JapaneseNumbers_IsDigit(s[p])) {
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
            if(length - q < 4 || !JapaneseNumbers_IsDigit(s[q + 1]) || !JapaneseNumbers_IsDigit(s[q + 2]) ||
               !JapaneseNumbers_IsDigit(s[q + 3]) || (length - q > 4 && JapaneseNumbers_IsDigit(s[q + 4]))) {
                ok = false;
                break;
            }
            JapaneseNumbers_AppendN(&first, s + q + 1, 3);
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
        while(q < length && JapaneseNumbers_IsDigit(s[q])) {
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

static char* JapaneseNumbers_ReadUnsigned(const char* intDigits, size_t intLength, const char* fracDigits, size_t fracLength,
					  bool hasPoint) {
    char* out = JapaneseNumbers_ReadInteger(intDigits, intLength);
    if(hasPoint) {
        JapaneseNumbers_AppendString(&out, "てん");
        char* frac = JapaneseNumbers_DigitString(fracDigits, fracLength);
        JapaneseNumbers_AppendN(&out, frac, arrlenu(frac));
        arrfree(frac);
    }
    return out;
}

// full width digit or separator at s[i] to ASCII, advances i past it
static bool JapaneseNumbers_FoldChar(const char* s, size_t length, size_t* index, char* out) {
    size_t i = *index;
    if(i > length || length - i < 3) {
        return false;
    }
    const unsigned char b0 = (unsigned char)s[i];
    const unsigned char b1 = (unsigned char)s[i + 1];
    const unsigned char b2 = (unsigned char)s[i + 2];
    if(b0 != 0xEF || b1 != 0xBC) {
        return false;
    }
    if(b2 >= 0x90 && b2 <= 0x99) { // U+FF10-U+FF19 full-width digits
        *out   = (char)('0' + (b2 - 0x90));
        *index = i + 3;
        return true;
    }
    switch(b2) {
        case 0x8C:
            *out   = ',';
            *index = i + 3;
            return true; // U+FF0C fullwidth comma
        case 0x8D:
            *out   = '-';
            *index = i + 3;
            return true; // U+FF0D fullwidth minus
        case 0x8E:
            *out   = '.';
            *index = i + 3;
            return true; // U+FF0E fullwidth period
        default:
            return false;
    }
}

static char* JapaneseNumbers_FoldFullNumberChars(const char* text, size_t length) {
    char* out = NULL;
    arrsetcap(out, length);
    for(size_t i = 0; i < length;) {
        char   folded = 0;
        size_t next   = i;
        if(JapaneseNumbers_FoldChar(text, length, &next, &folded)) {
            arrput(out, folded);
            i = next;
        } else {
            arrput(out, text[i++]);
        }
    }
    return out;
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
        JapaneseNumbers_AppendString(&out, "まいなす");
    }
    char* body = JapaneseNumbers_ReadUnsigned(intDigits, arrlenu(intDigits), fracDigits, fracDigits == NULL ? 0 : arrlenu(fracDigits), hasPoint);
    JapaneseNumbers_AppendN(&out, body, arrlenu(body));
    arrfree(body);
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
        if(folded[pos] == '-' && pos + 1 < foldedLength && JapaneseNumbers_IsDigit(folded[pos + 1]) &&
           (pos == 0 || !JapaneseNumbers_IsAsciiAlnum(folded[pos - 1]))) {
            negative = true;
            pos++;
        }
        if(!JapaneseNumbers_IsDigit(folded[pos])) {
            arrput(out, folded[i++]);
            continue;
        }
        char*  intDigits = NULL;
        char*  fracDigits = NULL;
        bool   hasPoint = false;
        size_t end	 = pos;
        // IsDigit() above guarantees that ParseUnsigned() succeeds.
        (void)JapaneseNumbers_ParseUnsigned(folded, foldedLength, pos, &end, &intDigits, &fracDigits, &hasPoint);
        if(negative) {
            JapaneseNumbers_AppendString(&out, "まいなす");
        }
        char* body = JapaneseNumbers_ReadUnsigned(intDigits, arrlenu(intDigits), fracDigits, fracDigits == NULL ? 0 : arrlenu(fracDigits), hasPoint);
        JapaneseNumbers_AppendN(&out, body, arrlenu(body));
        arrfree(body);
        arrfree(intDigits);
        arrfree(fracDigits);
        i = end;
    }
    arrfree(folded);
    return out;
}
