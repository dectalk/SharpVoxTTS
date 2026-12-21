#include "../include/SpanishNumbers.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const char* const SpanishNumbers_kSmall[] = {
    "cero", "uno", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve",
    "diez", "once", "doce", "trece", "catorce", "quince", "dieciséis", "diecisiete",
    "dieciocho", "diecinueve", "veinte", "veintiuno", "veintidós", "veintitrés",
    "veinticuatro", "veinticinco", "veintiséis", "veintisiete", "veintiocho", "veintinueve"};

static const char* const SpanishNumbers_kTens[] = {
    "treinta", "cuarenta", "cincuenta", "sesenta", "setenta", "ochenta", "noventa"};

static const char* const SpanishNumbers_kHundreds[] = {
    "doscientos", "trescientos", "cuatrocientos", "quinientos",
    "seiscientos", "setecientos", "ochocientos", "novecientos"};

// big units by 6 digit group index, group 1 = 10^6 up to group 4 = 10^24
static const char* const SpanishNumbers_kUnits[]   = {"", "millón", "billón", "trillón", "cuatrillón"};
static const char* const SpanishNumbers_kPlurals[] = {"", "millones", "billones", "trillones", "cuatrillones"};

// counting nouns that take un instead of uno
static const char* const SpanishNumbers_kMasculineUnits[] = {
    "peso", "dólar", "euro", "centavo", "grado", "año", "día", "mes", "minuto", "segundo", "kilo", "metro", "litro"};

enum { SpanishNumbers_kMaxGroups = 5 };

// byte before i ends a letter, UTF-8 accents included
static bool SpanishNumbers_IsWordByteBefore(const char* s, size_t i) {
    if(i == 0) {
        return false;
    }
    unsigned char u = (unsigned char)s[i - 1];
    if((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')) {
        return true;
    }
    return u >= 0x80 && u <= 0xBF && i > 1 && (unsigned char)s[i - 2] == 0xC3;
}

// byte at i starts a letter or another UTF-8 character
static bool SpanishNumbers_IsWordByteAfter(const char* s, size_t i) {
    unsigned char u = (unsigned char)s[i];
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u >= 0xC0;
}

static void SpanishNumbers_DigitString(char** out, const char* digits, size_t length) {
    size_t start = arrlenu(*out);
    for(size_t i = 0; i < length; i++) {
        if(!Helpers_IsDigit(digits[i])) {
            continue;
        }
        if(arrlenu(*out) > start) {
            arrput(*out, ' ');
        }
        Helpers_Append(out, SpanishNumbers_kSmall[digits[i] - '0']);
    }
}

// uno to un, veintiuno to veintiun before a masculine noun such as mil or millon, on out from start
static void SpanishNumbers_ApocopeUno(char** out, size_t start) {
    const char* s      = *out + start;
    size_t      length = arrlenu(*out) - start;
    if(length == 3 && memcmp(s, "uno", 3) == 0) {
        arrsetlen(*out, start + 2);
        return;
    }
    if(length == 9 && memcmp(s, "veintiuno", 9) == 0) {
        arrsetlen(*out, start + 6);
        Helpers_Append(out, "ún");
        return;
    }
    if(length > 9 && Helpers_EndsWith(s, length, "veintiuno") && s[length - 10] == ' ') {
        arrsetlen(*out, arrlenu(*out) - 9);
        Helpers_Append(out, "veintiún");
        return;
    }
    if(length > 4 && Helpers_EndsWith(s, length, " uno")) {
        arrsetlen(*out, arrlenu(*out) - 1);
    }
}

// uno becomes un before units and common masculine counting nouns
static bool SpanishNumbers_BeforeMasculineUnit(const char* s, size_t length, size_t pos) {
    while(pos < length && s[pos] == ' ') {
        pos++;
    }
    for(size_t k = 0; k < sizeof(SpanishNumbers_kMasculineUnits) / sizeof(SpanishNumbers_kMasculineUnits[0]); k++) {
        if(Helpers_StartsWithAt(s, length, pos, SpanishNumbers_kMasculineUnits[k])) {
            return true;
        }
    }
    return false;
}

// 0..999
static void SpanishNumbers_ReadHundreds(char** out, int32_t n) {
    if(n < 30) {
        Helpers_Append(out, SpanishNumbers_kSmall[n]);
        return;
    }
    if(n < 100) {
        int32_t tens = n / 10;
        int32_t ones = n % 10;
        Helpers_Append(out, SpanishNumbers_kTens[tens - 3]);
        if(ones != 0) {
            Helpers_Append(out, " y ");
            Helpers_Append(out, SpanishNumbers_kSmall[ones]);
        }
        return;
    }
    if(n == 100) {
        Helpers_Append(out, "cien");
        return;
    }
    if(n < 200) {
        Helpers_Append(out, "ciento ");
        SpanishNumbers_ReadHundreds(out, n - 100);
        return;
    }
    int32_t hundreds = n / 100;
    int32_t rest     = n % 100;
    Helpers_Append(out, SpanishNumbers_kHundreds[hundreds - 2]);
    if(rest != 0) {
        arrput(*out, ' ');
        SpanishNumbers_ReadHundreds(out, rest);
    }
}

// 1..999999
static void SpanishNumbers_ReadGroup(char** out, int32_t n) {
    size_t  start     = arrlenu(*out);
    int32_t thousands = n / 1000;
    int32_t rest      = n % 1000;
    if(thousands > 0) {
        if(thousands == 1) {
            Helpers_Append(out, "mil");
        } else {
            SpanishNumbers_ReadHundreds(out, thousands);
            SpanishNumbers_ApocopeUno(out, start);
            Helpers_Append(out, " mil");
        }
    }
    if(rest > 0) {
        if(arrlenu(*out) > start) {
            arrput(*out, ' ');
        }
        SpanishNumbers_ReadHundreds(out, rest);
    }
}

static void SpanishNumbers_ReadInteger(char** out, const char* digits, size_t length) {
    if(length == 0) {
        Helpers_Append(out, "cero");
        return;
    }
    // leading zeros and very long digit strings are read digit by digit
    if((length > 1 && digits[0] == '0') || length > (size_t)(SpanishNumbers_kMaxGroups * 6)) {
        SpanishNumbers_DigitString(out, digits, length);
        return;
    }
    int32_t groups[SpanishNumbers_kMaxGroups];
    int32_t count = 0;
    for(size_t end = length; end > 0;) {
        size_t  start = end > 6 ? end - 6 : 0;
        int32_t value = 0;
        for(size_t i = start; i < end; i++) {
            value = value * 10 + (digits[i] - '0');
        }
        groups[count++] = value;
        end             = start;
    }
    size_t begin = arrlenu(*out);
    for(int32_t gi = count - 1; gi >= 0; gi--) {
        int32_t value = groups[gi];
        if(value == 0) {
            continue;
        }
        if(arrlenu(*out) > begin) {
            arrput(*out, ' ');
        }
        if(gi == 0) {
            SpanishNumbers_ReadGroup(out, value);
        } else if(value == 1) {
            Helpers_Append(out, "un ");
            Helpers_Append(out, SpanishNumbers_kUnits[gi]);
        } else {
            size_t part = arrlenu(*out);
            SpanishNumbers_ReadGroup(out, value);
            SpanishNumbers_ApocopeUno(out, part);
            arrput(*out, ' ');
            Helpers_Append(out, SpanishNumbers_kPlurals[gi]);
        }
    }
    if(arrlenu(*out) == begin) {
        Helpers_Append(out, "cero");
    }
}

// Unsigned number at pos, Mexican style, comma thousands groups and a dot (or ungrouped comma) decimal point
static bool SpanishNumbers_Parse(const char* s, size_t length, size_t pos, size_t* end, char** intDigits,
                                 char** fracDigits, char* point) {
    size_t p = pos;
    while(p < length && Helpers_IsDigit(s[p])) {
        p++;
    }
    if(p == pos) {
        return false;
    }
    size_t firstLength = p - pos;
    Helpers_AppendN(intDigits, s + pos, firstLength);
    // commas count as thousands separators only with 1-3 first digits and three-digit groups
    if(p < length && s[p] == ',' && firstLength <= 3 && s[pos] != '0') {
        size_t q         = p;
        size_t collected = 0;
        bool   ok        = true;
        while(q < length && s[q] == ',') {
            if(q + 3 >= length || !Helpers_IsDigit(s[q + 1]) || !Helpers_IsDigit(s[q + 2]) ||
               !Helpers_IsDigit(s[q + 3]) || (q + 4 < length && Helpers_IsDigit(s[q + 4]))) {
                ok = false;
                break;
            }
            collected += 3;
            q += 4;
        }
        if(ok && collected > 0) {
            for(size_t g = p; g < q; g += 4) {
                Helpers_AppendN(intDigits, s + g + 1, 3);
            }
            p = q;
        }
    }
    *point = 0;
    if(p < length && (s[p] == ',' || s[p] == '.')) {
        size_t q = p + 1;
        while(q < length && Helpers_IsDigit(s[q])) {
            q++;
        }
        if(q > p + 1) {
            *point = s[p];
            Helpers_AppendN(fracDigits, s + p + 1, q - p - 1);
            p = q;
        }
    }
    *end = p;
    return true;
}

static void SpanishNumbers_ReadParsed(char** out, const char* intDigits, const char* fracDigits, char point) {
    SpanishNumbers_ReadInteger(out, intDigits, arrlenu(intDigits));
    if(point != 0) {
        Helpers_Append(out, point == '.' ? " punto " : " coma ");
        SpanishNumbers_DigitString(out, fracDigits, arrlenu(fracDigits));
    }
}

char* SpanishNumbers_ToWords(const char* number, size_t length) {
    if(number == NULL || length == 0) {
        return NULL;
    }
    size_t pos      = 0;
    bool   negative = false;
    if(number[pos] == '-') {
        negative = true;
        pos++;
    }
    char*  intDigits  = NULL;
    char*  fracDigits = NULL;
    char   point      = 0;
    size_t end        = pos;
    char*  out        = NULL;
    if(SpanishNumbers_Parse(number, length, pos, &end, &intDigits, &fracDigits, &point) && end == length) {
        if(negative) {
            Helpers_Append(&out, "menos ");
        }
        SpanishNumbers_ReadParsed(&out, intDigits, fracDigits, point);
    }
    arrfree(intDigits);
    arrfree(fracDigits);
    return out;
}

char* SpanishNumbers_ReplaceNumbers(const char* text, size_t length) {
    if(text == NULL || length == 0) {
        return NULL;
    }
    char* out = NULL;
    arrsetcap(out, length + 32);
    for(size_t i = 0; i < length;) {
        size_t pos      = i;
        bool   negative = false;
        // a minus sign only counts when it is not glued to a word or another number
        if(text[pos] == '-' && pos + 1 < length && Helpers_IsDigit(text[pos + 1]) &&
           !SpanishNumbers_IsWordByteBefore(text, pos)) {
            negative = true;
            pos++;
        }
        if(!Helpers_IsDigit(text[pos])) {
            arrput(out, text[i++]);
            continue;
        }
        char*  intDigits  = NULL;
        char*  fracDigits = NULL;
        char   point      = 0;
        size_t end        = pos;
        SpanishNumbers_Parse(text, length, pos, &end, &intDigits, &fracDigits, &point);
        // keep the words separate from letters next to the digits
        if(SpanishNumbers_IsWordByteBefore(text, i)) {
            arrput(out, ' ');
        }
        if(negative) {
            Helpers_Append(&out, "menos ");
        }
        size_t words = arrlenu(out);
        SpanishNumbers_ReadParsed(&out, intDigits, fracDigits, point);
        if(point == 0 && SpanishNumbers_BeforeMasculineUnit(text, length, end)) {
            SpanishNumbers_ApocopeUno(&out, words);
        }
        arrfree(intDigits);
        arrfree(fracDigits);
        if(end < length && SpanishNumbers_IsWordByteAfter(text, end)) {
            arrput(out, ' ');
        }
        i = end;
    }
    return out;
}
