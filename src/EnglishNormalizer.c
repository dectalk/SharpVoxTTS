#include "../include/EnglishNormalizer.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct EnglishNormalizer_Pair {
	const char* key;
	const char* val;
} EnglishNormalizer_Pair;

// Longest dotted abbreviations first so "w.r.t." doesn't shadow a shorter prefix.
static const EnglishNormalizer_Pair EnglishNormalizer_kDottedAbbreviations[] = {
    {"w.r.t.", "with regard to"},
    {"i.e.", "that is"},
    {"e.g.", "for example"},
    {"a.m.", "ay em"},
    {"p.m.", "pee em"},
    {"p.s.", "postscript"},
    {"b.c.", "bee see"},
    {"a.d.", "ay dee"},
};

static const EnglishNormalizer_Pair EnglishNormalizer_kAbbreviations[] = {
    // Titles
    {"Dr", "Doctor"},
    {"Mr", "Mister"},
    {"Mrs", "Missus"},
    {"Ms", "Miss"},
    {"Prof", "Professor"},
    {"Jr", "Junior"},
    {"Sr", "Senior"},
    // Common
    {"Vs", "versus"},
    {"Etc", "etcetera"},
    {"Approx", "approximately"},
    {"Max", "maximum"},
    {"Min", "minimum"},
    {"Avg", "average"},
    {"Vol", "volume"},
    {"Fig", "figure"},
    {"Ref", "reference"},
    {"Est", "established"},
    {"Cont", "continued"},
    {"Abbr", "abbreviation"},
    {"Attr", "attributed"},
    {"Dist", "district"},
    {"Pop", "population"},
    {"Temp", "temperature"},
    {"Tech", "technical"},
    {"Elec", "electric"},
    // Addresses
    {"St", "Street"},
    {"Ave", "Avenue"},
    {"Blvd", "Boulevard"},
    {"Rd", "Road"},
    {"Ln", "Lane"},
    // Military / ranks
    {"Lt", "Lieutenant"},
    {"Cpt", "Captain"},
    {"Capt", "Captain"},
    {"Gen", "General"},
    {"Sgt", "Sergeant"},
    {"Pvt", "Private"},
    {"Col", "Colonel"},
    {"Maj", "Major"},
    {"Rev", "Reverend"},
    // Org
    {"Dept", "Department"},
    {"Inc", "Incorporated"},
    {"Corp", "Corporation"},
    {"Govt", "government"},
    {"Div", "division"},
    {"Intl", "international"},
    {"Natl", "national"},
    {"Assoc", "association"},
    {"Admin", "administration"},
    {"Asst", "assistant"},
    {"Mgr", "manager"},
    {"Dir", "director"},
    // Months
    {"Jan", "January"},
    {"Feb", "February"},
    {"Mar", "March"},
    {"Apr", "April"},
    {"Jun", "June"},
    {"Jul", "July"},
    {"Aug", "August"},
    {"Sep", "September"},
    {"Sept", "September"},
    {"Oct", "October"},
    {"Nov", "November"},
    {"Dec", "December"},
};

static const char* const EnglishNormalizer_kDigitWords[] = {
    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
static const char* const EnglishNormalizer_kTeenWords[] = {
    "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen",
    "sixteen", "seventeen", "eighteen", "nineteen"};
static const char* const EnglishNormalizer_kOnesOrdinals[] = {
    "zeroth",
    "first",
    "second",
    "third",
    "fourth",
    "fifth",
    "sixth",
    "seventh",
    "eighth",
    "ninth",
    "tenth",
    "eleventh",
    "twelfth",
    "thirteenth",
    "fourteenth",
    "fifteenth",
    "sixteenth",
    "seventeenth",
    "eighteenth",
    "nineteenth",
};
static const char* const EnglishNormalizer_kTensOrdinals[] = {
    "", "", "twentieth", "thirtieth", "fortieth", "fiftieth",
    "sixtieth", "seventieth", "eightieth", "ninetieth"};
static const char* const EnglishNormalizer_kTensWords[] = {
    "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};

static const char* const EnglishNormalizer_kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

#define EnglishNormalizer_Count(a) (sizeof(a) / sizeof((a)[0]))

static bool EnglishNormalizer_DigitAt(const char* s, size_t n, size_t i) {
	return i < n && isdigit((unsigned char)s[i]);
}

static bool EnglishNormalizer_AlnumAt(const char* s, size_t n, size_t i) {
	return i < n && (isalnum((unsigned char)s[i]) || s[i] == '_');
}

static size_t EnglishNormalizer_DigitRunEnd(const char* s, size_t n, size_t i) {
	while(EnglishNormalizer_DigitAt(s, n, i)) {
		i++;
	}
	return i;
}

// True at the first digit of a number that is not the tail of a word, decimal or longer group
static bool EnglishNormalizer_NumberStartsAt(const char* s, size_t n, size_t i) {
	if(!EnglishNormalizer_DigitAt(s, n, i)) {
		return false;
	}
	return i == 0 || !(EnglishNormalizer_AlnumAt(s, n, i - 1) || ((s[i - 1] == '.' || s[i - 1] == ',' || s[i - 1] == ':') && i > 1 && EnglishNormalizer_DigitAt(s, n, i - 2)));
}

// value of at most 18 digits
static int64_t EnglishNormalizer_Parse(const char* s, size_t n) {
	int64_t v = 0;
	for(size_t k = 0; k < n; k++) {
		v = v * 10 + (s[k] - '0');
	}
	return v;
}

static void EnglishNormalizer_AppendInt(char** out, int64_t v) {
	char buf[24];
	snprintf(buf, sizeof(buf), "%lld", (long long)v);
	Helpers_Append(out, buf);
}

static bool EnglishNormalizer_EqNoCase(const char* a, const char* b, size_t n) {
	for(size_t k = 0; k < n; k++) {
		if(tolower((unsigned char)a[k]) != tolower((unsigned char)b[k])) {
			return false;
		}
	}
	return true;
}

static bool EnglishNormalizer_IsAllCaps(const char* s, size_t n) {
	if(n < 2) {
		return false;
	}
	for(size_t k = 0; k < n; k++) {
		if(s[k] < 'A' || s[k] > 'Z') {
			return false;
		}
	}
	return true;
}

static bool EnglishNormalizer_HasVowel(const char* s, size_t n) {
	for(size_t k = 0; k < n; k++) {
		if(s[k] != 0 && strchr("aeiouyAEIOUY", s[k]) != NULL) {
			return true;
		}
	}
	return false;
}

static void EnglishNormalizer_SmallCardinal(char** out, int32_t n) {
	if(n == 0) {
		Helpers_Append(out, "zero");
		return;
	}
	if(n < 10) {
		Helpers_Append(out, EnglishNormalizer_kDigitWords[n]);
		return;
	}
	if(n < 20) {
		Helpers_Append(out, EnglishNormalizer_kTeenWords[n - 10]);
		return;
	}
	int32_t t = n / 10, o = n % 10;
	Helpers_Append(out, EnglishNormalizer_kTensWords[t]);
	if(o > 0) {
		Helpers_Append(out, " ");
		Helpers_Append(out, EnglishNormalizer_kDigitWords[o]);
	}
}

static void EnglishNormalizer_YearToWords(char** out, int32_t y) {
	int32_t hi = y / 100;
	int32_t lo = y % 100;
	if(y == 2000) {
		Helpers_Append(out, "two thousand");
		return;
	}
	if(y > 2000 && y < 2010) {
		Helpers_Append(out, "two thousand ");
		EnglishNormalizer_SmallCardinal(out, lo);
		return;
	}
	EnglishNormalizer_SmallCardinal(out, hi);
	if(lo == 0) {
		Helpers_Append(out, " hundred");
		return;
	}
	Helpers_Append(out, lo < 10 ? " oh " : " ");
	EnglishNormalizer_SmallCardinal(out, lo);
}

static void EnglishNormalizer_OrdinalToWord(char** out, int64_t n) {
	if(n < 0) {
		EnglishNormalizer_AppendInt(out, n);
		return;
	}
	if(n < 20) {
		Helpers_Append(out, EnglishNormalizer_kOnesOrdinals[n]);
		return;
	}
	if(n < 100) {
		int32_t t = (int32_t)(n / 10), o = (int32_t)(n % 10);
		if(o == 0) {
			Helpers_Append(out, EnglishNormalizer_kTensOrdinals[t]);
			return;
		}
		Helpers_Append(out, EnglishNormalizer_kTensWords[t]);
		Helpers_Append(out, " ");
		Helpers_Append(out, EnglishNormalizer_kOnesOrdinals[o]);
		return;
	}
	EnglishNormalizer_AppendInt(out, n); // cardinal fallback for 100+ (rare as ordinal)
}

// Amounts read as cardinals, a bare 4 digit run would be taken for a year
static void EnglishNormalizer_CardinalText(char** out, const char* d, size_t len) {
	size_t first = 0;
	while(first < len && d[first] == '0') {
		first++;
	}
	if(first == len) {
		Helpers_Append(out, "0");
		return;
	}
	if(len - first != 4) {
		Helpers_AppendN(out, d + first, len - first);
		return;
	}
	arrput(*out, d[first]);
	Helpers_Append(out, " thousand");
	size_t nz = first + 1;
	while(nz < len && d[nz] == '0') {
		nz++;
	}
	if(nz < len) {
		Helpers_Append(out, " ");
		Helpers_AppendN(out, d + nz, len - nz);
	}
}

static char* EnglishNormalizer_SplitCamelCase(const char* s, size_t n) {
	char* out = NULL;
	for(size_t i = 0; i < n; i++) {
		char c = s[i];
		if(n >= 2 && i > 0 && isupper((unsigned char)c)) {
			// a capital starts a new piece only between lowercase letters, "DECtalk" is one word
			bool prevLower = islower((unsigned char)s[i - 1]) != 0;
			bool nextLower = (i + 1 < n) && islower((unsigned char)s[i + 1]);
			if(prevLower && nextLower) {
				arrput(out, EnglishNormalizer_kSubwordJoin);
			}
		}
		arrput(out, c);
	}
	return out;
}

// 1,400 to 1 thousand 400. Money keeps plain digits for ReplaceCurrency.
static char* EnglishNormalizer_ReplaceThousands(const char* s, size_t n) {
	char*  out    = NULL;
	char*  digits = NULL;
	size_t i      = 0;
	while(i < n) {
		if(!EnglishNormalizer_NumberStartsAt(s, n, i)) {
			arrput(out, s[i++]);
			continue;
		}
		size_t end = EnglishNormalizer_DigitRunEnd(s, n, i);
		if(digits) {
			stbds_header(digits)->length = 0;
		}
		Helpers_AppendN(&digits, s + i, end - i);
		bool lead   = arrlen(digits) <= 3 && digits[0] != '0';
		bool joined = false;
		while(lead && end < n && s[end] == ',' && EnglishNormalizer_DigitRunEnd(s, n, end + 1) == end + 4) {
			Helpers_AppendN(&digits, s + end + 1, 3);
			end += 4;
			joined = true;
		}
		size_t prev = i;
		while(prev > 0 && isspace((unsigned char)s[prev - 1])) {
			prev--;
		}
		bool money = prev > 0 && s[prev - 1] == '$';
		if(joined && !money) {
			EnglishNormalizer_CardinalText(&out, digits, arrlenu(digits));
		} else {
			Helpers_AppendN(&out, digits, arrlenu(digits));
		}
		i = end;
	}
	arrfree(digits);
	return out;
}

static void EnglishNormalizer_SayGroup(char** out, const char* g, size_t len) {
	if(len == 3 && g[0] != '0' && g[1] == '0' && g[2] == '0') {
		Helpers_Append(out, EnglishNormalizer_kDigitWords[g[0] - '0']);
		Helpers_Append(out, " hundred");
		return;
	}
	for(size_t k = 0; k < len; k++) {
		if(k > 0) {
			arrput(*out, ' ');
		}
		Helpers_Append(out, g[k] == '0' ? "zero" : EnglishNormalizer_kDigitWords[g[k] - '0']);
	}
}

// 800-297-4863 is read digit by digit with a pause between groups
static char* EnglishNormalizer_ReplacePhones(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		bool paren = s[i] == '(';
		bool clear = i == 0 || !(EnglishNormalizer_AlnumAt(s, n, i - 1) || s[i - 1] == '-' || s[i - 1] == '$');
		if(!clear || !(paren || EnglishNormalizer_NumberStartsAt(s, n, i))) {
			arrput(out, s[i++]);
			continue;
		}

		size_t groupAt[3], groupLen[3];
		size_t groups  = 0;
		size_t pos     = i;
		bool   country = !paren && s[pos] == '1' && pos + 1 < n && (s[pos + 1] == '-' || s[pos + 1] == ' ') &&
				 (EnglishNormalizer_DigitAt(s, n, pos + 2) || (pos + 2 < n && s[pos + 2] == '('));
		if(country) {
			pos += 2;
			paren = s[pos] == '(';
		}
		pos += paren ? 1 : 0;

		// area code with parentheses, dash or dot, then exchange and line
		bool ok	 = EnglishNormalizer_DigitRunEnd(s, n, pos) == pos + 3;
		char sep = 0;
		if(ok) {
			size_t after = pos + 3;
			if(paren) {
				ok = after < n && s[after] == ')';
				after++;
				while(ok && after < n && (s[after] == ' ' || s[after] == '-')) {
					after++;
				}
				sep = '-';
			} else {
				sep = after < n ? s[after] : 0;
				ok  = sep == '-' || sep == '.';
				after++;
			}
			groupAt[0]  = pos;
			groupLen[0] = 3;
			if(ok && EnglishNormalizer_DigitRunEnd(s, n, after) == after + 3 && after + 3 < n && (s[after + 3] == '-' || s[after + 3] == sep) &&
			   EnglishNormalizer_DigitRunEnd(s, n, after + 4) == after + 8) {
				groupAt[1]  = after;
				groupLen[1] = 3;
				groupAt[2]  = after + 4;
				groupLen[2] = 4;
				groups	    = 3;
				pos	    = after + 8;
			} else if(ok && !paren && !country && sep == '-' && EnglishNormalizer_DigitRunEnd(s, n, after) == after + 4) {
				groupAt[1]  = after;
				groupLen[1] = 4;
				groups	    = 2;
				pos	    = after + 4;
			}
		}
		bool tail = EnglishNormalizer_AlnumAt(s, n, pos) || (pos < n && s[pos] == '-') || (pos < n && s[pos] == '.' && EnglishNormalizer_DigitAt(s, n, pos + 1));
		if(groups == 0 || tail) {
			arrput(out, s[i++]);
			continue;
		}
		if(country) {
			Helpers_Append(&out, "one, ");
		}
		for(size_t g = 0; g < groups; g++) {
			if(g > 0) {
				Helpers_Append(&out, ", ");
			}
			EnglishNormalizer_SayGroup(&out, s + groupAt[g], groupLen[g]);
		}
		i = pos;
	}
	return out;
}

// 12:31 pm to twelve thirty one PM, the colon is not a clause break
static char* EnglishNormalizer_ReplaceTimes(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		size_t hEnd   = EnglishNormalizer_NumberStartsAt(s, n, i) ? EnglishNormalizer_DigitRunEnd(s, n, i) : i;
		size_t mEnd   = (hEnd > i && hEnd - i <= 2 && hEnd < n && s[hEnd] == ':') ? EnglishNormalizer_DigitRunEnd(s, n, hEnd + 1) : 0;
		bool   ok     = mEnd != 0 && mEnd == hEnd + 3;
		bool   more   = mEnd < n && s[mEnd] == ':' && EnglishNormalizer_DigitAt(s, n, mEnd + 1);
		int    hour   = ok ? (int)EnglishNormalizer_Parse(s + i, hEnd - i) : 99;
		int    minute = ok ? (int)EnglishNormalizer_Parse(s + hEnd + 1, 2) : 99;
		if(!ok || more || hour > 23 || minute > 59) {
			arrput(out, s[i++]);
			continue;
		}

		// optional am, pm, a.m. or p.m.
		size_t m = mEnd;
		while(m < n && (s[m] == ' ' || s[m] == '\n')) {
			m++;
		}
		char	    ap	   = m < n ? (char)tolower((unsigned char)s[m]) : 0;
		bool	    isAp   = ap == 'a' || ap == 'p';
		size_t	    dotted = isAp && m + 1 < n && s[m + 1] == '.' ? 1 : 0;
		bool	    hasM   = isAp && m + 1 + dotted < n && tolower((unsigned char)s[m + 1 + dotted]) == 'm';
		size_t	    apEnd  = m + 2 + dotted;
		const char* suffix = NULL;
		if(hasM && !EnglishNormalizer_AlnumAt(s, n, apEnd)) {
			suffix = ap == 'a' ? " AM" : " PM";
			// the dot of p.m. also ends the sentence when nothing follows on the line
			size_t next = apEnd + 1;
			bool   last = next >= n || s[next] == '\n';
			mEnd	    = dotted && apEnd < n && s[apEnd] == '.' && !last ? apEnd + 1 : apEnd;
		} else if(EnglishNormalizer_AlnumAt(s, n, mEnd)) {
			arrput(out, s[i++]);
			continue;
		}

		EnglishNormalizer_SmallCardinal(&out, hour);
		if(minute > 9) {
			Helpers_Append(&out, " ");
			EnglishNormalizer_SmallCardinal(&out, minute);
		} else if(minute > 0) {
			Helpers_Append(&out, " oh ");
			EnglishNormalizer_SmallCardinal(&out, minute);
		} else if(suffix == NULL) {
			Helpers_Append(&out, (hour >= 1 && hour <= 12) ? " o'clock" : " hundred");
		}
		if(suffix != NULL) {
			Helpers_Append(&out, suffix);
		}
		i = mEnd;
	}
	return out;
}

// Jan. 1 to January first
static char* EnglishNormalizer_ReplaceDates(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		bool   start = isupper((unsigned char)s[i]) && (i == 0 || !EnglishNormalizer_AlnumAt(s, n, i - 1));
		size_t end   = i;
		while(start && end < n && isalpha((unsigned char)s[end])) {
			end++;
		}
		const char* month = NULL;
		for(size_t k = 0; k < EnglishNormalizer_Count(EnglishNormalizer_kMonths); k++) {
			const char* name = EnglishNormalizer_kMonths[k];
			size_t	    len	 = end - i;
			size_t	    full = strlen(name);
			bool	    abbr = len == 3 || (len == 4 && strncmp(name, "Sept", 4) == 0);
			if(len > 2 && len <= full && (len == full || abbr) && memcmp(s + i, name, len) == 0) {
				month = name;
			}
		}
		size_t day = end;
		if(month != NULL) {
			day += (day < n && s[day] == '.') ? 1 : 0;
			size_t sp = day;
			while(day < n && isspace((unsigned char)s[day])) {
				day++;
			}
			day = day > sp ? day : n;
		}
		size_t	dEnd	 = month != NULL ? EnglishNormalizer_DigitRunEnd(s, n, day) : day;
		int64_t num	 = (dEnd > day && dEnd - day <= 2) ? EnglishNormalizer_Parse(s + day, dEnd - day) : 0;
		bool	more	 = EnglishNormalizer_AlnumAt(s, n, dEnd) || (dEnd < n && (s[dEnd] == ':' || s[dEnd] == '%' || s[dEnd] == '.') && EnglishNormalizer_DigitAt(s, n, dEnd + 1));
		size_t	thousand = dEnd < n ? dEnd : n;
		more		 = more || (dEnd < n && s[dEnd] == '%') || (thousand + 9 <= n && memcmp(s + thousand, " thousand", 9) == 0);
		if(month == NULL || num < 1 || num > 31 || more) {
			size_t stop = end > i ? end : i + 1;
			Helpers_AppendN(&out, s + i, stop - i);
			i = stop;
			continue;
		}
		Helpers_Append(&out, month);
		Helpers_Append(&out, " ");
		EnglishNormalizer_OrdinalToWord(&out, num);
		i = dEnd;
	}
	return out;
}

// COMMAND.TXT to command dot TXT, an inner dot is not a sentence end
static char* EnglishNormalizer_ReplaceInnerDots(const char* s, size_t n) {
	char*  out  = NULL;
	char*  part = NULL;
	size_t i    = 0;
	while(i < n) {
		if(!isalpha((unsigned char)s[i]) || (i > 0 && EnglishNormalizer_AlnumAt(s, n, i - 1))) {
			arrput(out, s[i++]);
			continue;
		}
		size_t end = i;
		while(EnglishNormalizer_AlnumAt(s, n, end)) {
			end++;
		}
		if(part) {
			stbds_header(part)->length = 0;
		}
		Helpers_AppendN(&part, s + i, end - i);
		i = end;
		while(end + 1 < n && s[end] == '.' && isalpha((unsigned char)s[end + 1])) {
			size_t extEnd = end + 1;
			while(EnglishNormalizer_AlnumAt(s, n, extEnd)) {
				extEnd++;
			}
			const char* ext	     = s + end + 1;
			size_t	    extLen   = extEnd - end - 1;
			size_t	    partLen  = arrlenu(part);
			bool	    sentence = extLen > 1 && isupper((unsigned char)ext[0]) && islower((unsigned char)ext[1]);
			if(partLen < 2 || extLen < 2 || extLen > 5 || sentence) {
				break;
			}
			// a shouted file name is a word, not an acronym
			if(partLen > 3 && EnglishNormalizer_IsAllCaps(part, partLen)) {
				for(size_t k = 0; k < partLen; k++) {
					part[k] = (char)tolower((unsigned char)part[k]);
				}
			}
			// parts without a vowel are spelled
			if(!EnglishNormalizer_HasVowel(part, partLen)) {
				for(size_t k = 0; k < partLen; k++) {
					part[k] = (char)toupper((unsigned char)part[k]);
				}
			}
			Helpers_AppendN(&out, part, partLen);
			Helpers_Append(&out, " dot ");
			stbds_header(part)->length = 0;
			Helpers_AppendN(&part, ext, extLen);
			if(!EnglishNormalizer_HasVowel(part, extLen)) {
				for(size_t k = 0; k < extLen; k++) {
					part[k] = (char)toupper((unsigned char)part[k]);
				}
			}
			end = extEnd;
			i   = end;
		}
		Helpers_AppendN(&out, part, arrlenu(part));
	}
	arrfree(part);
	return out;
}

static char* EnglishNormalizer_ReplaceCurrency(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		if(s[i] != '$') {
			arrput(out, s[i++]);
			continue;
		}
		size_t start = i++;
		while(i < n && isspace((unsigned char)s[i])) {
			i++;
		}
		if(i >= n || !isdigit((unsigned char)s[i])) {
			arrput(out, '$');
			i = start + 1;
			continue;
		}
		size_t dolStart = i;
		while(i < n && isdigit((unsigned char)s[i])) {
			i++;
		}
		size_t	dolLen	= i - dolStart;
		int64_t dollars = dolLen < 19 ? EnglishNormalizer_Parse(s + dolStart, dolLen) : 2;
		size_t	dolPos	= arrlenu(out);
		EnglishNormalizer_CardinalText(&out, s + dolStart, dolLen);
		Helpers_Append(&out, (dollars == 1) ? " dollar" : " dollars");
		if(i + 1 < n && s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
			i++;
			size_t centsStart = i;
			size_t centsLen	  = 0;
			while(i < n && isdigit((unsigned char)s[i]) && centsLen < 2) {
				i++;
				centsLen++;
			}
			int64_t cents = EnglishNormalizer_Parse(s + centsStart, centsLen) * (centsLen == 1 ? 10 : 1);
			if(cents > 0) {
				if(dollars == 0) {
					stbds_header(out)->length = dolPos;
				} else {
					Helpers_Append(&out, " and ");
				}
				EnglishNormalizer_AppendInt(&out, cents);
				Helpers_Append(&out, (cents == 1) ? " cent" : " cents");
			}
		}
	}
	return out;
}

static char* EnglishNormalizer_ReplacePercent(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		if(!isdigit((unsigned char)s[i])) {
			arrput(out, s[i++]);
			continue;
		}
		size_t numStart = i;
		while(i < n && isdigit((unsigned char)s[i])) {
			i++;
		}
		size_t numEnd = i;
		size_t ws     = i;
		while(ws < n && isspace((unsigned char)s[ws])) {
			ws++;
		}
		Helpers_AppendN(&out, s + numStart, numEnd - numStart);
		if(ws < n && s[ws] == '%') {
			Helpers_Append(&out, " percent");
			i = ws + 1;
		}
	}
	return out;
}

static bool EnglishNormalizer_IsOrdinalSuffixAt(const char* s, size_t n, size_t pos) {
	if(pos + 2 > n) {
		return false;
	}
	char s0	      = (char)tolower((unsigned char)s[pos]);
	char s1	      = (char)tolower((unsigned char)s[pos + 1]);
	bool isSuffix = (s0 == 's' && s1 == 't') || (s0 == 'n' && s1 == 'd') ||
			(s0 == 'r' && s1 == 'd') || (s0 == 't' && s1 == 'h');
	return isSuffix && (pos + 2 >= n || !isalnum((unsigned char)s[pos + 2]));
}

static char* EnglishNormalizer_ReplaceOrdinals(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		if(!isdigit((unsigned char)s[i]) || (i > 0 && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_'))) {
			arrput(out, s[i++]);
			continue;
		}
		size_t numStart = i;
		while(i < n && isdigit((unsigned char)s[i])) {
			i++;
		}
		size_t numEnd = i;
		size_t ws     = i;
		while(ws < n && isspace((unsigned char)s[ws])) {
			ws++;
		}
		if(EnglishNormalizer_IsOrdinalSuffixAt(s, n, ws) && numEnd - numStart < 19) {
			EnglishNormalizer_OrdinalToWord(&out, EnglishNormalizer_Parse(s + numStart, numEnd - numStart));
			i = ws + 2;
		} else {
			Helpers_AppendN(&out, s + numStart, numEnd - numStart);
		}
	}
	return out;
}

static char* EnglishNormalizer_ReplaceYears(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		if(!isdigit((unsigned char)s[i])) {
			arrput(out, s[i++]);
			continue;
		}
		size_t runStart = i;
		while(i < n && isdigit((unsigned char)s[i])) {
			i++;
		}
		size_t runLen = i - runStart;
		bool   asYear = false;
		if(runLen == 4) {
			char d0 = s[runStart], d1 = s[runStart + 1];
			bool inRange = d0 == '1' || (d0 == '2' && d1 == '0');
			if(inRange) {
				char   p      = runStart > 0 ? s[runStart - 1] : 0;
				bool   prevOk = (runStart == 0) ||
						(p != '.' && p != '$' && p != (char)0xE2 && // euro/pound handled differently
						 !isalnum((unsigned char)p) && p != '_');
				size_t la     = i;
				while(la < n && isspace((unsigned char)s[la])) {
					la++;
				}
				bool blocked = (la < n) && (isdigit((unsigned char)s[la]) || s[la] == '%' || EnglishNormalizer_IsOrdinalSuffixAt(s, n, la));
				asYear	     = prevOk && !blocked;
			}
		}
		if(asYear) {
			EnglishNormalizer_YearToWords(&out, (int32_t)EnglishNormalizer_Parse(s + runStart, 4));
		} else {
			Helpers_AppendN(&out, s + runStart, runLen);
		}
	}
	return out;
}

static char* EnglishNormalizer_ReplaceDecimals(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		if(!isdigit((unsigned char)s[i]) || (i > 0 && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_'))) {
			arrput(out, s[i++]);
			continue;
		}
		size_t numStart = i;
		while(i < n && isdigit((unsigned char)s[i])) {
			i++;
		}
		if(i + 1 < n && s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
			size_t fracStart = i + 1;
			size_t j	 = fracStart;
			while(j < n && isdigit((unsigned char)s[j])) {
				j++;
			}
			if(j >= n || !isalnum((unsigned char)s[j])) {
				Helpers_AppendN(&out, s + numStart, i - numStart);
				Helpers_Append(&out, " point");
				for(size_t k = fracStart; k < j; k++) {
					arrput(out, ' ');
					Helpers_Append(&out, EnglishNormalizer_kDigitWords[s[k] - '0']);
				}
				i = j;
				continue;
			}
		}
		Helpers_AppendN(&out, s + numStart, i - numStart);
	}
	return out;
}

static char* EnglishNormalizer_ReplaceDottedAbbrevs(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		bool prevIsWord = (i > 0) && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_');
		bool found	= false;
		for(size_t k = 0; !prevIsWord && k < EnglishNormalizer_Count(EnglishNormalizer_kDottedAbbreviations); k++) {
			const EnglishNormalizer_Pair* kv  = &EnglishNormalizer_kDottedAbbreviations[k];
			size_t			      len = strlen(kv->key);
			if(i + len <= n && EnglishNormalizer_EqNoCase(s + i, kv->key, len)) {
				size_t end = i + len;
				if(end >= n || !(isalnum((unsigned char)s[end]) || s[end] == '_')) {
					Helpers_Append(&out, kv->val);
					i     = end;
					found = true;
					break;
				}
			}
		}
		if(!found) {
			arrput(out, s[i++]);
		}
	}
	return out;
}

static char* EnglishNormalizer_ReplaceAbbrevs(const char* s, size_t n) {
	char*  out = NULL;
	size_t i   = 0;
	while(i < n) {
		bool prevIsWord = (i > 0) && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_');
		if(prevIsWord || !isalpha((unsigned char)s[i])) {
			arrput(out, s[i++]);
			continue;
		}
		size_t wordStart = i;
		while(i < n && isalpha((unsigned char)s[i])) {
			i++;
		}
		size_t len   = i - wordStart;
		bool   found = false;
		for(size_t k = 0; i < n && s[i] == '.' && k < EnglishNormalizer_Count(EnglishNormalizer_kAbbreviations); k++) {
			const EnglishNormalizer_Pair* kv = &EnglishNormalizer_kAbbreviations[k];
			if(strlen(kv->key) == len && EnglishNormalizer_EqNoCase(s + wordStart, kv->key, len)) {
				Helpers_Append(&out, kv->val);
				i++;
				found = true;
				break;
			}
		}
		if(!found) {
			Helpers_AppendN(&out, s + wordStart, len);
		}
	}
	return out;
}

// Replace (content) with ", content~ ", consuming any trailing space before '('.
// kAsideMark (skipped by the tokenizer) marks where the aside starts.
static char* EnglishNormalizer_ReplaceParentheses(const char* s, size_t n) {
	char* out = NULL;
	for(size_t i = 0; i < n;) {
		const char* close = s[i] == '(' ? (const char*)memchr(s + i + 1, ')', n - i - 1) : NULL;
		if(close != NULL) {
			while(arrlen(out) > 0 && arrlast(out) == ' ') {
				stbds_header(out)->length--;
			}
			Helpers_Append(&out, ", ");
			arrput(out, EnglishNormalizer_kAsideMark);
			Helpers_AppendN(&out, s + i + 1, (size_t)(close - s) - i - 1);
			Helpers_Append(&out, "~ ");
			i = (size_t)(close - s) + 1;
			continue;
		}
		arrput(out, s[i++]);
	}
	return out;
}

// turn all forms of hyphens into breaks, a dash before a space is a pause, joined hyphens are not
static char* EnglishNormalizer_ReplaceDashes(const char* s, size_t n) {
	char* out = NULL;
	for(size_t i = 0; i < n;) {
		if(i + 3 <= n && (memcmp(s + i, "\xe2\x80\x94", 3) == 0 || memcmp(s + i, "\xe2\x80\x93", 3) == 0)) { // em and en dash
			Helpers_Append(&out, ". ");
			i += 3;
		} else if(i + 2 <= n && s[i] == '-' && s[i + 1] == '-') {
			Helpers_Append(&out, ". ");
			i += 2;
		} else if(i + 2 <= n && s[i] == '-' && s[i + 1] == ' ') {
			Helpers_Append(&out, ", ");
			i += 2;
		} else {
			arrput(out, s[i] == '-' ? ' ' : s[i]);
			i++;
		}
	}
	return out;
}

char* EnglishNormalizer_Normalize(const char* text, size_t length) {
	typedef char* (*Pass)(const char*, size_t);
	static const Pass passes[] = {
	    EnglishNormalizer_SplitCamelCase,
	    EnglishNormalizer_ReplaceInnerDots,
	    EnglishNormalizer_ReplacePhones,
	    EnglishNormalizer_ReplaceThousands,
	    EnglishNormalizer_ReplaceTimes,
	    EnglishNormalizer_ReplaceDates,
	    EnglishNormalizer_ReplaceParentheses,
	    EnglishNormalizer_ReplaceCurrency,
	    EnglishNormalizer_ReplacePercent,
	    EnglishNormalizer_ReplaceOrdinals,
	    EnglishNormalizer_ReplaceYears,
	    EnglishNormalizer_ReplaceDecimals,
	    EnglishNormalizer_ReplaceDottedAbbrevs,
	    EnglishNormalizer_ReplaceAbbrevs,
	    EnglishNormalizer_ReplaceDashes,
	};
	char* t = passes[0](text, length);
	for(size_t k = 1; k < EnglishNormalizer_Count(passes); k++) {
		char* next = passes[k](t, arrlenu(t));
		arrfree(t);
		t = next;
	}
	return t;
}
