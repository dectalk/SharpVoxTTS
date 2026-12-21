#include "../include/RomanceNormalizer.h"
#include "../include/stb_ds.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const char* from;
    const char* to;
} RomanceNormalizer_Pair;

// Mexican and Brazilian letter names, A to Z
static const char* const RomanceNormalizer_kLetters[2][26] = {
    {"a", "be", "ce", "de", "e", "efe", "ge", "hache", "i", "jota", "ka", "ele", "eme",
     "ene", "o", "pe", "cu", "erre", "ese", "te", "u", "ve", "doble u", "equis", "i griega", "zeta"},
    {"á", "bê", "cê", "dê", "é", "efe", "gê", "agá", "i", "jota", "cá", "ele", "eme",
     "ene", "ó", "pê", "quê", "erre", "esse", "tê", "u", "vê", "dáblio", "xis", "ípsilon", "zê"}};

// one-letter capitals that are also words, read as words when another word follows
static const char* const RomanceNormalizer_kLetterWords[2] = {"AEOUY", "AEO"};

static const RomanceNormalizer_Pair RomanceNormalizer_kAbbrevEs[] = {
    {"EE. UU.", "Estados Unidos"}, {"EE.UU.", "Estados Unidos"}, {"Srta.", "señorita"}, {"Sra.", "señora"},
    {"Sr.", "señor"}, {"Dra.", "doctora"}, {"Dr.", "doctor"}, {"Lic.", "licenciado"}, {"Ing.", "ingeniero"},
    {"Prof.", "profesor"}, {"Av.", "avenida"}, {"Núm.", "número"}, {"núm.", "número"}};

static const RomanceNormalizer_Pair RomanceNormalizer_kAbbrevPt[] = {
    {"Sra.", "senhora"}, {"Sr.", "senhor"}, {"Dra.", "doutora"}, {"Dr.", "doutor"}, {"Prof.", "professor"},
    {"Av.", "avenida"}, {"Nº", "número"}, {"nº", "número"}};

static const char* const RomanceNormalizer_kOrdinals[2][2][10] = {
    {{"primero", "segundo", "tercero", "cuarto", "quinto", "sexto", "séptimo", "octavo", "noveno", "décimo"},
     {"primera", "segunda", "tercera", "cuarta", "quinta", "sexta", "séptima", "octava", "novena", "décima"}},
    {{"primeiro", "segundo", "terceiro", "quarto", "quinto", "sexto", "sétimo", "oitavo", "nono", "décimo"},
     {"primeira", "segunda", "terceira", "quarta", "quinta", "sexta", "sétima", "oitava", "nona", "décima"}}};

// currency, singular and plural, by language
typedef struct {
    const char* symbol;
    const char* one;
    const char* many;
} RomanceNormalizer_Currency;

static const RomanceNormalizer_Currency RomanceNormalizer_kCurrencyEs[] = {
    {"US$", "dólar", "dólares"}, {"$", "peso", "pesos"}, {"\xe2\x82\xac", "euro", "euros"}};

static const RomanceNormalizer_Currency RomanceNormalizer_kCurrencyPt[] = {
    {"US$", "dólar", "dólares"}, {"R$", "real", "reais"}, {"$", "dólar", "dólares"}, {"\xe2\x82\xac", "euro", "euros"}};

static bool RomanceNormalizer_IsDigit(char c) {
    return c >= '0' && c <= '9';
}

static bool RomanceNormalizer_IsUpper(char c) {
    return c >= 'A' && c <= 'Z';
}

static bool RomanceNormalizer_IsLetterByte(char c) {
    unsigned char u = (unsigned char)c;
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u >= 0x80;
}

static bool RomanceNormalizer_IsWordByte(char c) {
    return RomanceNormalizer_IsLetterByte(c) || RomanceNormalizer_IsDigit(c);
}

static void RomanceNormalizer_PutN(char** out, const char* text, size_t n) {
    for(size_t i = 0; i < n; i++) {
        arrput(*out, text[i]);
    }
}

static void RomanceNormalizer_Put(char** out, const char* text) {
    RomanceNormalizer_PutN(out, text, strlen(text));
}

static bool RomanceNormalizer_StartsWith(const char* s, size_t n, size_t i, const char* prefix) {
    size_t k = strlen(prefix);
    return i + k <= n && memcmp(s + i, prefix, k) == 0;
}

// end of a number at i (digits with inner dot or comma separators)
static size_t RomanceNormalizer_NumberEnd(const char* s, size_t n, size_t i) {
    size_t p = i;
    while(p < n && (RomanceNormalizer_IsDigit(s[p]) ||
                    ((s[p] == '.' || s[p] == ',') && p > i && p + 1 < n && RomanceNormalizer_IsDigit(s[p + 1])))) {
        p++;
    }
    return p;
}

static char* RomanceNormalizer_Abbreviations(const char* s, size_t n, int lang) {
    const RomanceNormalizer_Pair* table = lang == RomanceNormalizer_kSpanish ? RomanceNormalizer_kAbbrevEs : RomanceNormalizer_kAbbrevPt;
    size_t count = lang == RomanceNormalizer_kSpanish ? sizeof(RomanceNormalizer_kAbbrevEs) / sizeof(RomanceNormalizer_kAbbrevEs[0])
                                                      : sizeof(RomanceNormalizer_kAbbrevPt) / sizeof(RomanceNormalizer_kAbbrevPt[0]);
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        bool matched = false;
        if(i == 0 || !RomanceNormalizer_IsWordByte(s[i - 1])) {
            for(size_t k = 0; k < count; k++) {
                size_t len = strlen(table[k].from);
                if(RomanceNormalizer_StartsWith(s, n, i, table[k].from) && (i + len >= n || !RomanceNormalizer_IsLetterByte(s[i + len]))) {
                    RomanceNormalizer_Put(&out, table[k].to);
                    i += len;
                    matched = true;
                    break;
                }
            }
        }
        if(!matched) {
            arrput(out, s[i]);
            i++;
        }
    }
    return out;
}

// 1º 1ª 1.º and Spanish 1er 3er
static char* RomanceNormalizer_Ordinals(const char* s, size_t n, int lang) {
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        if(!RomanceNormalizer_IsDigit(s[i]) || (i > 0 && RomanceNormalizer_IsWordByte(s[i - 1]))) {
            arrput(out, s[i]);
            i++;
            continue;
        }
        size_t  p     = i;
        int32_t value = 0;
        while(p < n && RomanceNormalizer_IsDigit(s[p]) && p - i < 6) {
            value = value * 10 + (s[p] - '0');
            p++;
        }
        size_t q = p < n && s[p] == '.' ? p + 1 : p;
        int    gender = -1;
        size_t after  = q;
        if(RomanceNormalizer_StartsWith(s, n, q, "\xc2\xba")) {
            gender = 0;
            after  = q + 2;
        } else if(RomanceNormalizer_StartsWith(s, n, q, "\xc2\xaa")) {
            gender = 1;
            after  = q + 2;
        } else if(lang == RomanceNormalizer_kSpanish && RomanceNormalizer_StartsWith(s, n, p, "er") &&
                  (p + 2 >= n || !RomanceNormalizer_IsLetterByte(s[p + 2])) && (value == 1 || value == 3)) {
            RomanceNormalizer_Put(&out, value == 1 ? "primer" : "tercer");
            i = p + 2;
            continue;
        }
        if(gender < 0) {
            RomanceNormalizer_PutN(&out, s + i, p - i);
            i = p;
            continue;
        }
        if(value >= 1 && value <= 10) {
            RomanceNormalizer_Put(&out, RomanceNormalizer_kOrdinals[lang][gender][value - 1]);
        } else {
            RomanceNormalizer_PutN(&out, s + i, p - i);
        }
        i = after;
    }
    return out;
}

// H:MM clock times, the colon would otherwise split the clause
static char* RomanceNormalizer_Times(const char* s, size_t n, int lang) {
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        if(!RomanceNormalizer_IsDigit(s[i]) || (i > 0 && (RomanceNormalizer_IsWordByte(s[i - 1]) || s[i - 1] == ':'))) {
            arrput(out, s[i]);
            i++;
            continue;
        }
        size_t p = i;
        while(p < n && RomanceNormalizer_IsDigit(s[p])) {
            p++;
        }
        bool ok = (p - i == 1 || p - i == 2) && p + 2 < n && s[p] == ':' && RomanceNormalizer_IsDigit(s[p + 1]) &&
                  RomanceNormalizer_IsDigit(s[p + 2]) && !(p + 3 < n && RomanceNormalizer_IsWordByte(s[p + 3]));
        int32_t hour = 0;
        for(size_t k = i; k < p; k++) {
            hour = hour * 10 + (s[k] - '0');
        }
        int32_t minute = ok ? (s[p + 1] - '0') * 10 + (s[p + 2] - '0') : 0;
        if(!ok || hour > 24 || minute > 59) {
            RomanceNormalizer_PutN(&out, s + i, p - i);
            i = p;
            continue;
        }
        // hours are feminine (la una, uma hora)
        const char* hourWord = NULL;
        if(lang == RomanceNormalizer_kSpanish) {
            hourWord = hour == 1 ? "una" : (hour == 21 ? "veintiuna" : NULL);
        } else {
            hourWord = hour == 1 ? "uma" : (hour == 2 ? "duas" : (hour == 21 ? "vinte e uma" : (hour == 22 ? "vinte e duas" : NULL)));
        }
        if(hourWord != NULL) {
            RomanceNormalizer_Put(&out, hourWord);
        } else {
            RomanceNormalizer_PutN(&out, s + i, p - i);
        }
        if(minute == 0) {
            if(lang == RomanceNormalizer_kSpanish) {
                RomanceNormalizer_Put(&out, " en punto");
            } else {
                RomanceNormalizer_Put(&out, hour == 1 ? " hora" : " horas");
            }
        } else if(lang == RomanceNormalizer_kSpanish) {
            arrput(out, ' ');
            RomanceNormalizer_PutN(&out, s + p + 1, 2);
        } else {
            RomanceNormalizer_Put(&out, " e ");
            if(s[p + 1] != '0') {
                arrput(out, s[p + 1]);
            }
            arrput(out, s[p + 2]);
        }
        i = p + 3;
    }
    return out;
}

static void RomanceNormalizer_PutAmount(char** out, const char* s, size_t start, size_t end, int lang,
                                        const RomanceNormalizer_Currency* cur) {
    // two digits after the decimal mark are cents
    char   decimal = lang == RomanceNormalizer_kSpanish ? '.' : ',';
    size_t intEnd  = end;
    bool   cents   = false;
    if(end - start >= 4 && s[end - 3] == decimal && RomanceNormalizer_IsDigit(s[end - 2]) && RomanceNormalizer_IsDigit(s[end - 1])) {
        intEnd = end - 3;
        cents  = true;
    }
    RomanceNormalizer_PutN(out, s + start, intEnd - start);
    arrput(*out, ' ');
    bool one = intEnd - start == 1 && s[start] == '1';
    RomanceNormalizer_Put(out, one ? cur->one : cur->many);
    if(cents && !(s[end - 2] == '0' && s[end - 1] == '0')) {
        RomanceNormalizer_Put(out, lang == RomanceNormalizer_kSpanish ? " con " : " e ");
        if(s[end - 2] != '0') {
            arrput(*out, s[end - 2]);
        }
        arrput(*out, s[end - 1]);
        RomanceNormalizer_Put(out, s[end - 2] == '0' && s[end - 1] == '1' ? " centavo" : " centavos");
    }
}

static char* RomanceNormalizer_Currencies(const char* s, size_t n, int lang) {
    const RomanceNormalizer_Currency* table = lang == RomanceNormalizer_kSpanish ? RomanceNormalizer_kCurrencyEs : RomanceNormalizer_kCurrencyPt;
    size_t count = lang == RomanceNormalizer_kSpanish ? sizeof(RomanceNormalizer_kCurrencyEs) / sizeof(RomanceNormalizer_kCurrencyEs[0])
                                                      : sizeof(RomanceNormalizer_kCurrencyPt) / sizeof(RomanceNormalizer_kCurrencyPt[0]);
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        bool done = false;
        for(size_t k = 0; k < count && !done; k++) {
            size_t len = strlen(table[k].symbol);
            if(!RomanceNormalizer_StartsWith(s, n, i, table[k].symbol)) {
                continue;
            }
            // symbol before the amount
            size_t p = i + len;
            while(p < n && s[p] == ' ') {
                p++;
            }
            if(p < n && RomanceNormalizer_IsDigit(s[p])) {
                size_t end = RomanceNormalizer_NumberEnd(s, n, p);
                RomanceNormalizer_PutAmount(&out, s, p, end, lang, &table[k]);
                i    = end;
                done = true;
            }
        }
        if(done) {
            continue;
        }
        // amount before the symbol, as in 50 € or 50€
        if(RomanceNormalizer_IsDigit(s[i]) && (i == 0 || !RomanceNormalizer_IsWordByte(s[i - 1]))) {
            size_t end = RomanceNormalizer_NumberEnd(s, n, i);
            size_t q   = end < n && s[end] == ' ' ? end + 1 : end;
            for(size_t k = 0; k < count && !done; k++) {
                size_t len = strlen(table[k].symbol);
                if(RomanceNormalizer_StartsWith(s, n, q, table[k].symbol) && strcmp(table[k].symbol, "\xe2\x82\xac") == 0) {
                    RomanceNormalizer_PutAmount(&out, s, i, end, lang, &table[k]);
                    i    = q + len;
                    done = true;
                }
            }
            if(!done) {
                RomanceNormalizer_PutN(&out, s + i, end - i);
                i = end;
            }
            continue;
        }
        arrput(out, s[i]);
        i++;
    }
    return out;
}

static void RomanceNormalizer_PutSpaced(char** out, const char* word) {
    if(arrlenu(*out) > 0 && (*out)[arrlenu(*out) - 1] != ' ') {
        arrput(*out, ' ');
    }
    RomanceNormalizer_Put(out, word);
    arrput(*out, ' ');
}

static char* RomanceNormalizer_Symbols(const char* s, size_t n, int lang) {
    bool  es  = lang == RomanceNormalizer_kSpanish;
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        char c    = s[i];
        bool prevDigit = i > 0 && (RomanceNormalizer_IsDigit(s[i - 1]) || (s[i - 1] == ' ' && i > 1 && RomanceNormalizer_IsDigit(s[i - 2])));
        if(c == '%') {
            RomanceNormalizer_PutSpaced(&out, es ? "por ciento" : "por cento");
            i++;
        } else if(c == '&') {
            RomanceNormalizer_PutSpaced(&out, es ? "y" : "e");
            i++;
        } else if(c == '@') {
            RomanceNormalizer_PutSpaced(&out, "arroba");
            i++;
        } else if(c == '=') {
            RomanceNormalizer_PutSpaced(&out, "igual a");
            i++;
        } else if(c == '+' && (prevDigit || (i > 0 && s[i - 1] == ' ')) && i + 1 < n && (s[i + 1] == ' ' || RomanceNormalizer_IsDigit(s[i + 1]))) {
            RomanceNormalizer_PutSpaced(&out, es ? "más" : "mais");
            i++;
        } else if(c == '#' && i + 1 < n && RomanceNormalizer_IsDigit(s[i + 1])) {
            RomanceNormalizer_PutSpaced(&out, "número");
            i++;
        } else if(RomanceNormalizer_StartsWith(s, n, i, "\xc2\xb0") && prevDigit) {
            RomanceNormalizer_PutSpaced(&out, es ? "grados" : "graus");
            i += 2;
            // scale letter after the degree sign
            if(i < n && (s[i] == 'C' || s[i] == 'F') && (i + 1 >= n || !RomanceNormalizer_IsLetterByte(s[i + 1]))) {
                i++;
            }
        } else {
            arrput(out, c);
            i++;
        }
    }
    return out;
}

static bool RomanceNormalizer_IsVowelLetter(char c) {
    return c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U';
}

static bool RomanceNormalizer_LegalOnset(const char* c, size_t len, int lang) {
    if(len <= 1) {
        return true;
    }
    if(len != 2) {
        return false;
    }
    static const char* const kClusters[] = {"PL", "PR", "BL", "BR", "FL", "FR", "CL", "CR", "GL", "GR",
                                             "TR", "DR", "KL", "KR", "CH", "LL", "RR"};
    for(size_t k = 0; k < sizeof(kClusters) / sizeof(kClusters[0]); k++) {
        if(c[0] == kClusters[k][0] && c[1] == kClusters[k][1]) {
            return true;
        }
    }
    return lang == RomanceNormalizer_kPortuguese && c[1] == 'H' && (c[0] == 'N' || c[0] == 'L');
}

static bool RomanceNormalizer_LegalMedialCoda(const char* c, size_t len) {
    return len == 0 || (len == 1 && strchr("NSLRMXZ", c[0]) != NULL);
}

// true when the capitals read as a syllable string (UNAM, PEMEX), false when they must be spelled (FBI, CDMX)
static bool RomanceNormalizer_Pronounceable(const char* w, size_t n, int lang) {
    bool vowel[64];
    if(n > sizeof(vowel)) {
        return true;
    }
    bool any = false;
    for(size_t i = 0; i < n; i++) {
        vowel[i] = RomanceNormalizer_IsVowelLetter(w[i]);
    }
    // Y between consonants acts as a vowel
    for(size_t i = 0; i < n; i++) {
        if(w[i] == 'Y' && (i == 0 || !vowel[i - 1]) && (i + 1 >= n || !RomanceNormalizer_IsVowelLetter(w[i + 1]))) {
            vowel[i] = true;
        }
        any = any || vowel[i];
    }
    if(!any) {
        return false;
    }
    size_t i = 0;
    while(i < n && !vowel[i]) {
        i++;
    }
    if(!RomanceNormalizer_LegalOnset(w, i, lang)) {
        return false;
    }
    while(i < n) {
        while(i < n && vowel[i]) {
            i++;
        }
        size_t start = i;
        while(i < n && !vowel[i]) {
            i++;
        }
        size_t len = i - start;
        if(i >= n) {
            return len <= 1 || (len == 2 && w[start] == 'N' && w[start + 1] == 'S');
        }
        bool ok = false;
        for(size_t k = 0; k <= len && !ok; k++) {
            ok = RomanceNormalizer_LegalMedialCoda(w + start, k) && RomanceNormalizer_LegalOnset(w + start + k, len - k, lang);
        }
        if(!ok) {
            return false;
        }
    }
    return true;
}

static void RomanceNormalizer_Spell(char** out, const char* w, size_t n, int lang) {
    for(size_t i = 0; i < n; i++) {
        if(i > 0) {
            arrput(*out, ' ');
        }
        char c = w[i];
        if(c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        RomanceNormalizer_Put(out, RomanceNormalizer_kLetters[lang][c - 'A']);
    }
}

static char* RomanceNormalizer_Letters(const char* s, size_t n, int lang) {
    char* out = NULL;
    for(size_t i = 0; i < n;) {
        if(!RomanceNormalizer_IsLetterByte(s[i])) {
            arrput(out, s[i]);
            i++;
            continue;
        }
        size_t end   = i;
        bool   ascii = true;
        bool   upper = true;
        while(end < n && RomanceNormalizer_IsLetterByte(s[end])) {
            ascii = ascii && (unsigned char)s[end] < 0x80;
            upper = upper && RomanceNormalizer_IsUpper(s[end]);
            end++;
        }
        size_t len = end - i;
        // letters glued to digits (MP3, T2) are spelled like acronyms
        bool nearDigit = (i > 0 && RomanceNormalizer_IsDigit(s[i - 1])) || (end < n && RomanceNormalizer_IsDigit(s[end]));
        bool spell     = false;
        if(len == 2 && memcmp(s + i, "\xc3\x91", 2) == 0) {
            RomanceNormalizer_Put(&out, lang == RomanceNormalizer_kSpanish ? "eñe" : "ene til");
            i = end;
            continue;
        }
        if(ascii && len == 1) {
            char c        = s[i];
            char cu       = RomanceNormalizer_IsUpper(c) ? c : (char)(c - 'a' + 'A');
            bool wordLike = strchr(RomanceNormalizer_kLetterWords[lang], cu) != NULL;
            size_t q      = end;
            while(q < n && s[q] == ' ') {
                q++;
            }
            bool wordFollows = q > end && q < n && RomanceNormalizer_IsLetterByte(s[q]);
            // lowercase vowels sound like their names, lowercase y is the Spanish "and"
            if(RomanceNormalizer_IsUpper(c)) {
                spell = !(wordLike && wordFollows);
            } else {
                spell = !wordLike && !RomanceNormalizer_IsVowelLetter(cu);
            }
        } else if(ascii && upper && len >= 2) {
            spell = nearDigit || !RomanceNormalizer_Pronounceable(s + i, len, lang);
        }
        if(spell) {
            RomanceNormalizer_Spell(&out, s + i, len, lang);
        } else {
            RomanceNormalizer_PutN(&out, s + i, len);
        }
        i = end;
    }
    return out;
}

typedef char* (*RomanceNormalizer_PassFn)(const char*, size_t, int);

char* RomanceNormalizer_Normalize(const char* text, size_t length, int language) {
    if(text == NULL || length == 0) {
        return NULL;
    }
    int lang = language == RomanceNormalizer_kPortuguese ? RomanceNormalizer_kPortuguese : RomanceNormalizer_kSpanish;
    static const RomanceNormalizer_PassFn kPasses[] = {RomanceNormalizer_Abbreviations, RomanceNormalizer_Ordinals,
                                                       RomanceNormalizer_Times, RomanceNormalizer_Currencies,
                                                       RomanceNormalizer_Symbols, RomanceNormalizer_Letters};
    char* current = NULL;
    RomanceNormalizer_PutN(&current, text, length);
    for(size_t k = 0; k < sizeof(kPasses) / sizeof(kPasses[0]); k++) {
        if(current == NULL) {
            break;
        }
        char* next = kPasses[k](current, arrlenu(current), lang);
        arrfree(current);
        current = next;
    }
    return current;
}
