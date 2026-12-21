#include "../include/PortugueseNumbers.h"
#include "../include/stb_ds.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const char* const PortugueseNumbers_kSmall[] = {
    "zero", "um", "dois", "três", "quatro", "cinco", "seis", "sete", "oito", "nove",
    "dez", "onze", "doze", "treze", "catorze", "quinze", "dezesseis", "dezessete", "dezoito", "dezenove"};

static const char* const PortugueseNumbers_kTens[] = {
    "", "", "vinte", "trinta", "quarenta", "cinquenta", "sessenta", "setenta", "oitenta", "noventa"};

static const char* const PortugueseNumbers_kHundreds[] = {
    "", "cento", "duzentos", "trezentos", "quatrocentos", "quinhentos", "seiscentos", "setecentos", "oitocentos", "novecentos"};

// big units by 3 digit group index, singular then plural, group 1 (mil) has no plural form
static const char* const PortugueseNumbers_kUnitOne[]  = {"", "mil", "um milhão", "um bilhão", "um trilhão"};
static const char* const PortugueseNumbers_kUnitMany[] = {"", "mil", "milhões", "bilhões", "trilhões"};

enum { PortugueseNumbers_kMaxGroups = 5 };

static bool PortugueseNumbers_IsDigit(char c) {
    return c >= '0' && c <= '9';
}

static void PortugueseNumbers_Append(char** out, const char* text) {
    size_t n = strlen(text);
    for(size_t i = 0; i < n; i++) {
        arrput(*out, text[i]);
    }
}

// byte before i ends a letter, UTF-8 accents included
static bool PortugueseNumbers_IsWordByteBefore(const char* s, size_t i) {
    if(i == 0) {
        return false;
    }
    unsigned char c = (unsigned char)s[i - 1];
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

static bool PortugueseNumbers_IsWordByteAfter(const char* s, size_t length, size_t i) {
    if(i >= length) {
        return false;
    }
    unsigned char c = (unsigned char)s[i];
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

static void PortugueseNumbers_DigitString(char** out, const char* digits, size_t length) {
    for(size_t i = 0; i < length; i++) {
        if(i > 0) {
            arrput(*out, ' ');
        }
        PortugueseNumbers_Append(out, PortugueseNumbers_kSmall[digits[i] - '0']);
    }
}

// 1..999, parts joined by "e"
static void PortugueseNumbers_ReadHundreds(char** out, int32_t n) {
    if(n == 100) {
        PortugueseNumbers_Append(out, "cem");
        return;
    }
    int32_t hundreds = n / 100;
    int32_t rest     = n % 100;
    if(hundreds > 0) {
        PortugueseNumbers_Append(out, PortugueseNumbers_kHundreds[hundreds]);
        if(rest == 0) {
            return;
        }
        PortugueseNumbers_Append(out, " e ");
    }
    if(rest < 20) {
        PortugueseNumbers_Append(out, PortugueseNumbers_kSmall[rest]);
        return;
    }
    PortugueseNumbers_Append(out, PortugueseNumbers_kTens[rest / 10]);
    if(rest % 10 != 0) {
        PortugueseNumbers_Append(out, " e ");
        PortugueseNumbers_Append(out, PortugueseNumbers_kSmall[rest % 10]);
    }
}

static void PortugueseNumbers_ReadInteger(char** out, const char* digits, size_t length) {
    // leading zeros and very long digit strings are read digit by digit
    if((length > 1 && digits[0] == '0') || length > (size_t)PortugueseNumbers_kMaxGroups * 3) {
        PortugueseNumbers_DigitString(out, digits, length);
        return;
    }
    int32_t groups[PortugueseNumbers_kMaxGroups] = {0};
    int32_t count = 0;
    for(size_t end = length; end > 0 && count < PortugueseNumbers_kMaxGroups;) {
        size_t  start = end > 3 ? end - 3 : 0;
        int32_t value = 0;
        for(size_t i = start; i < end; i++) {
            value = value * 10 + (digits[i] - '0');
        }
        groups[count++] = value;
        end = start;
    }
    int32_t last = -1;
    for(int32_t gi = 0; gi < count; gi++) {
        if(groups[gi] != 0) {
            last = gi;
            break;
        }
    }
    if(last < 0) {
        PortugueseNumbers_Append(out, "zero");
        return;
    }
    bool first = true;
    for(int32_t gi = count - 1; gi >= 0; gi--) {
        int32_t value = groups[gi];
        if(value == 0) {
            continue;
        }
        // "e" before the last part when it is under a hundred or a round hundred
        if(!first) {
            PortugueseNumbers_Append(out, (gi == last && (value < 100 || value % 100 == 0)) ? " e " : " ");
        }
        first = false;
        if(gi == 0) {
            PortugueseNumbers_ReadHundreds(out, value);
        } else if(value == 1) {
            PortugueseNumbers_Append(out, PortugueseNumbers_kUnitOne[gi]);
        } else {
            PortugueseNumbers_ReadHundreds(out, value);
            arrput(*out, ' ');
            PortugueseNumbers_Append(out, PortugueseNumbers_kUnitMany[gi]);
        }
    }
}

// unsigned number at pos, dot thousands groups, comma (or a dot that is not a group) as decimal point
static bool PortugueseNumbers_Parse(const char* s, size_t length, size_t pos, size_t* end, char** intDigits,
                                    char** fracDigits, char* point) {
    size_t p = pos;
    while(p < length && PortugueseNumbers_IsDigit(s[p])) {
        arrput(*intDigits, s[p]);
        p++;
    }
    size_t firstLength = arrlenu(*intDigits);
    if(firstLength == 0) {
        return false;
    }
    if(p < length && s[p] == '.' && firstLength <= 3 && s[pos] != '0') {
        size_t q     = p;
        size_t added = 0;
        while(q + 3 < length && s[q] == '.' && PortugueseNumbers_IsDigit(s[q + 1]) && PortugueseNumbers_IsDigit(s[q + 2]) &&
              PortugueseNumbers_IsDigit(s[q + 3]) && !(q + 4 < length && PortugueseNumbers_IsDigit(s[q + 4]))) {
            arrput(*intDigits, s[q + 1]);
            arrput(*intDigits, s[q + 2]);
            arrput(*intDigits, s[q + 3]);
            q += 4;
            added++;
        }
        if(added > 0) {
            p = q;
        }
    }
    *point = 0;
    if(p + 1 < length && (s[p] == ',' || s[p] == '.') && PortugueseNumbers_IsDigit(s[p + 1])) {
        *point = s[p];
        p++;
        while(p < length && PortugueseNumbers_IsDigit(s[p])) {
            arrput(*fracDigits, s[p]);
            p++;
        }
    }
    *end = p;
    return true;
}

static void PortugueseNumbers_ReadParsed(char** out, const char* intDigits, const char* fracDigits, char point) {
    PortugueseNumbers_ReadInteger(out, intDigits, arrlenu(intDigits));
    if(point != 0) {
        PortugueseNumbers_Append(out, point == ',' ? " vírgula " : " ponto ");
        PortugueseNumbers_DigitString(out, fracDigits, arrlenu(fracDigits));
    }
}

char* PortugueseNumbers_ToWords(const char* number, size_t length) {
    if(number == NULL || length == 0) {
        return NULL;
    }
    size_t pos      = 0;
    bool   negative = number[0] == '-';
    if(negative) {
        pos++;
    }
    char*  intDigits  = NULL;
    char*  fracDigits = NULL;
    char   point      = 0;
    size_t end        = pos;
    char*  out        = NULL;
    if(PortugueseNumbers_Parse(number, length, pos, &end, &intDigits, &fracDigits, &point) && end == length) {
        if(negative) {
            PortugueseNumbers_Append(&out, "menos ");
        }
        PortugueseNumbers_ReadParsed(&out, intDigits, fracDigits, point);
    }
    arrfree(intDigits);
    arrfree(fracDigits);
    return out;
}

char* PortugueseNumbers_ReplaceNumbers(const char* text, size_t length) {
    if(text == NULL || length == 0) {
        return NULL;
    }
    char* out = NULL;
    for(size_t i = 0; i < length;) {
        size_t pos      = i;
        bool   negative = false;
        // a minus sign counts only when it is not glued to a word
        if(text[pos] == '-' && pos + 1 < length && PortugueseNumbers_IsDigit(text[pos + 1]) &&
           !PortugueseNumbers_IsWordByteBefore(text, pos) && !(pos > 0 && PortugueseNumbers_IsDigit(text[pos - 1]))) {
            negative = true;
            pos++;
        }
        if(!PortugueseNumbers_IsDigit(text[pos])) {
            arrput(out, text[i]);
            i++;
            continue;
        }
        char*  intDigits  = NULL;
        char*  fracDigits = NULL;
        char   point      = 0;
        size_t end        = pos;
        PortugueseNumbers_Parse(text, length, pos, &end, &intDigits, &fracDigits, &point);
        if(PortugueseNumbers_IsWordByteBefore(text, i)) {
            arrput(out, ' ');
        }
        if(negative) {
            PortugueseNumbers_Append(&out, "menos ");
        }
        PortugueseNumbers_ReadParsed(&out, intDigits, fracDigits, point);
        if(PortugueseNumbers_IsWordByteAfter(text, length, end)) {
            arrput(out, ' ');
        }
        arrfree(intDigits);
        arrfree(fracDigits);
        i = end;
    }
    return out;
}
