#include "../include/KlattschParser.h"
#include "../include/PhonemeDefs.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct KlattschParser_Pause {
	const char* tok;
	float	    ms;
} KlattschParser_Pause;

static const KlattschParser_Pause KlattschParser_kPauseTable[] = {{",", 100.0f}, {";", 200.0f}, {".", 300.0f}};

static const int32_t KlattschParser_kNoteSemitones[7][2] = {{'C', 0}, {'D', 2}, {'E', 4}, {'F', 5}, {'G', 7}, {'A', 9}, {'B', 11}};

typedef struct KlattschParser_Homoglyph {
	char32_t cp;
	char	 ascii;
} KlattschParser_Homoglyph;

// Greek and Cyrillic characters that look identical to Latin letters in most fonts.
// Notation files pasted from score editors or other systems may silently contain them.
// Keys are Unicode code points (char32_t), values are their ASCII replacements.
static const KlattschParser_Homoglyph KlattschParser_kHomoglyphs[] = {
    // Greek uppercase
    {U'Α', 'A'},
    {U'Β', 'B'},
    {U'Ε', 'E'},
    {U'Η', 'H'},
    {U'Ι', 'I'},
    {U'Κ', 'K'},
    {U'Μ', 'M'},
    {U'Ν', 'N'},
    {U'Ο', 'O'},
    {U'Ρ', 'P'},
    {U'Τ', 'T'},
    {U'Υ', 'Y'},
    {U'Ζ', 'Z'},
    // Cyrillic uppercase
    {U'А', 'A'},
    {U'В', 'B'},
    {U'С', 'C'},
    {U'Е', 'E'},
    {U'Н', 'H'},
    {U'К', 'K'},
    {U'М', 'M'},
    {U'О', 'O'},
    {U'Р', 'P'},
    {U'Т', 'T'},
    // Cyrillic lowercase
    {U'а', 'a'},
    {U'с', 'c'},
    {U'е', 'e'},
    {U'о', 'o'},
    {U'р', 'p'},
};

typedef struct KlattschParser_KeyName {
	char		   letter;
	const char*	   name;
	KlattschParser_Key key;
} KlattschParser_KeyName;

static const KlattschParser_KeyName KlattschParser_kKeys[] = {
    {'b', "base", KlattschParser_kBase},
    {'r', "rate", KlattschParser_kRate},
    {'p', "pause", KlattschParser_kPause},
    {'s', "scale", KlattschParser_kScale},
    {'v', "vibrato", KlattschParser_kVibrato},
    {'w', "vibratoRate", KlattschParser_kVibratoRate},
    {'m', "tremolo", KlattschParser_kTremolo},
    {'n', "tremoloRate", KlattschParser_kTremoloRate},
    {'h', "aspiration", KlattschParser_kAspiration},
    {'t', "tilt", KlattschParser_kTilt},
    {'g', "effort", KlattschParser_kEffort},
};
#define KlattschParser_kKeyCount (sizeof(KlattschParser_kKeys) / sizeof(KlattschParser_kKeys[0]))

static bool KlattschParser_IsStop(int16_t phon) {
	return phon == _P_ || phon == _B_ || phon == _T_ || phon == _D_ || phon == _K_ || phon == _G_ || phon == _CH_ || phon == _JH_;
}

typedef struct KlattschParser_Name {
	int16_t	    id;
	const char* name;
} KlattschParser_Name;

static const KlattschParser_Name KlattschParser_kNames[] = {
    {_IY_, "IY"},
    {_IH_, "IH"},
    {_EH_, "EH"},
    {_AE_, "AE"},
    {_AA_, "AA"},
    {_AO_, "AO"},
    {_AH_, "AH"},
    {_UH_, "UH"},
    {_UW_, "UW"},
    {_ER_, "ER"},
    {_AY_, "AY"},
    {_AW_, "AW"},
    {_EY_, "EY"},
    {_OW_, "OW"},
    {_OY_, "OY"},
    {_W_, "W"},
    {_Y_, "Y"},
    {_R_, "R"},
    {_L_, "L"},
    {_M_, "M"},
    {_N_, "N"},
    {_NG_, "NG"},
    {_HH_, "HH"},
    {_F_, "F"},
    {_TH_, "TH"},
    {_S_, "S"},
    {_SH_, "SH"},
    {_V_, "V"},
    {_DH_, "DH"},
    {_Z_, "Z"},
    {_ZH_, "ZH"},
    {_P_, "P"},
    {_B_, "B"},
    {_T_, "T"},
    {_D_, "D"},
    {_K_, "K"},
    {_G_, "G"},
    {_CH_, "CH"},
    {_JH_, "JH"},
    {_AX_, "AX"},
    {_IX_, "IX"},
    {_YU_, "YU"},
    {_RX_, "RX"},
    {_LX_, "LX"},
    {_EL_, "EL"},
    {_EN_, "EN"},
    {_DX_, "DX"},
    {_TX_, "TX"},
    {_AYX_, "AYX"},
    {_EYX_, "EYX"},
    {_OYX_, "OYX"},
    {_AWX_, "AWX"},
    {_OWX_, "OWX"},
    {_YUX_, "YUX"},
    {_JP_A_, "JP_A"},
    {_JP_I_, "JP_I"},
    {_JP_U_, "JP_U"},
    {_JP_E_, "JP_E"},
    {_JP_O_, "JP_O"},
    {_PT_AA_, "PT_AA"},
    {_PT_EY_, "PT_EY"},
    {_PT_EH_, "PT_EH"},
    {_PT_IY_, "PT_IY"},
    {_PT_OW_, "PT_OW"},
    {_PT_AO_, "PT_AO"},
    {_PT_UW_, "PT_UW"},
    {_PT_AX_, "PT_AX"},
    {_PT_IH_, "PT_IH"},
    {_PT_UH_, "PT_UH"},
    {_PT_AXN_, "PT_AXN"},
    {_PT_EYN_, "PT_EYN"},
    {_PT_IYN_, "PT_IYN"},
    {_PT_OWN_, "PT_OWN"},
    {_PT_UWN_, "PT_UWN"},
    {_PT_YN_, "PT_YN"},
    {_PT_WN_, "PT_WN"},
    {_PT_DX_, "PT_DX"},
    {_PT_KH_, "PT_KH"},
};

const char* KlattschParser_PhonemeName(int16_t phon) {
	for(size_t k = 0; k < sizeof(KlattschParser_kNames) / sizeof(KlattschParser_kNames[0]); k++) {
		if(KlattschParser_kNames[k].id == phon) {
			return KlattschParser_kNames[k].name;
		}
	}
	return NULL;
}

typedef struct KlattschParser_Code {
	const char* k;
	int16_t	    v;
} KlattschParser_Code;

static const KlattschParser_Code KlattschParser_kCodes[] = {
    {"IY", _IY_},
    {"IH", _IH_},
    {"EH", _EH_},
    {"AE", _AE_},
    {"AA", _AA_},
    {"AO", _AO_},
    {"AH", _AH_},
    {"UH", _UH_},
    {"UW", _UW_},
    {"ER", _ER_},
    {"AY", _AY_},
    {"AW", _AW_},
    {"EY", _EY_},
    {"OW", _OW_},
    {"OY", _OY_},
    {"W", _W_},
    {"Y", _Y_},
    {"R", _R_},
    {"L", _L_},
    {"M", _M_},
    {"N", _N_},
    {"NG", _NG_},
    {"F", _F_},
    {"TH", _TH_},
    {"S", _S_},
    {"SH", _SH_},
    {"V", _V_},
    {"DH", _DH_},
    {"Z", _Z_},
    {"ZH", _ZH_},
    {"HH", _HH_},
    {"P", _P_},
    {"B", _B_},
    {"T", _T_},
    {"D", _D_},
    {"K", _K_},
    {"G", _G_},
    {"CH", _CH_},
    {"JH", _JH_},
    {"AX", _AX_},
    {"IX", _IX_},
    {"YU", _YU_},
    {"RX", _RX_},
    {"LX", _LX_},
    {"EL", _EL_},
    {"EN", _EN_},
    {"DX", _DX_},
    {"TX", _TX_},
    {"AYX", _AYX_},
    {"EYX", _EYX_},
    {"OYX", _OYX_},
    {"AWX", _AWX_},
    {"OWX", _OWX_},
    {"YUX", _YUX_},
    {"_", _SIL_},
    {"A", _JP_A_},
    {"I", _JP_I_},
    {"U", _JP_U_},
    {"E", _JP_E_},
    {"O", _JP_O_},
    {"JP_A", _JP_A_},
    {"JP_I", _JP_I_},
    {"JP_U", _JP_U_},
    {"JP_E", _JP_E_},
    {"JP_O", _JP_O_},
    {"PT_AA", _PT_AA_},
    {"PT_EY", _PT_EY_},
    {"PT_EH", _PT_EH_},
    {"PT_IY", _PT_IY_},
    {"PT_OW", _PT_OW_},
    {"PT_AO", _PT_AO_},
    {"PT_UW", _PT_UW_},
    {"PT_AX", _PT_AX_},
    {"PT_IH", _PT_IH_},
    {"PT_UH", _PT_UH_},
    {"PT_AXN", _PT_AXN_},
    {"PT_EYN", _PT_EYN_},
    {"PT_IYN", _PT_IYN_},
    {"PT_OWN", _PT_OWN_},
    {"PT_UWN", _PT_UWN_},
    {"PT_YN", _PT_YN_},
    {"PT_WN", _PT_WN_},
    {"PT_DX", _PT_DX_},
    {"PT_KH", _PT_KH_},
};

// s[0, len) equals the whole of lit
static bool KlattschParser_Eq(const char* s, size_t len, const char* lit) {
	return len == strlen(lit) && memcmp(s, lit, len) == 0;
}

static int16_t KlattschParser_LookupPhoneme(const char* code, size_t len) {
	for(size_t k = 0; k < sizeof(KlattschParser_kCodes) / sizeof(KlattschParser_kCodes[0]); k++) {
		if(KlattschParser_Eq(code, len, KlattschParser_kCodes[k].k)) {
			return KlattschParser_kCodes[k].v;
		}
	}
	return -1;
}

void KlattschParser_Init(KlattschParserState* s) {
	KlattschParser_Reset(s);
}

void KlattschParser_Reset(KlattschParserState* s) {
	s->_curF0	 = 120.0f;
	s->_curRate	 = 110.0f;
	s->_curScale	 = 1.0f;
	s->_curVibDepth	 = 0.0f;
	s->_curVibRate	 = 6.5f;
	s->_curTremDepth = 0.0f;
	s->_curTremRate	 = 5.0f;
	s->_curAsp	 = 0.0f;
	s->_curTilt	 = 0.0f;
	s->_curEffort	 = 0.5f;
}

void KlattschParser_ResetVoice(KlattschParserState* s, const VoiceData* v) {
	s->_curF0	 = (float)v->PitchHz;
	s->_curRate	 = (float)v->Rate;
	s->_curScale	 = v->TractScale;
	s->_curVibDepth	 = (float)v->TremoloDepth;
	s->_curVibRate	 = (float)v->TremoloRate / 10.0f;
	s->_curTremDepth = 0.0f;
	s->_curTremRate	 = 5.0f;
	s->_curAsp	 = (float)v->AGain / 100.0f;
	s->_curTilt	 = 0.0f; // mapped by klattsch directives if present
	s->_curEffort	 = 0.5f;
}

// NFKC-normalize, strip zero-width characters (ZWSP, ZWNJ, ZWJ, WJ, BOM),
// then replace any remaining homoglyphs so downstream parsing sees plain ASCII.
//
// Full Unicode NFKC normalization is complex; in practice Klattsch source is
// ASCII-based, so we do a simplified pass: decode UTF-8 to code points, drop
// zero-width joiners/separators, apply the homoglyph map, then re-encode.
// Result is an stb_ds char array, caller frees.
static char* KlattschParser_Normalize(const char* input, size_t size) {
	char*  result = NULL;
	size_t i      = 0;
	while(i < size) {
		unsigned char byte0  = (unsigned char)input[i];
		char32_t      cp     = 0;
		size_t	      seqLen = 1;

		// Decode one UTF-8 code point
		if(byte0 < 0x80) {
			cp     = byte0;
			seqLen = 1;
		} else if((byte0 & 0xE0) == 0xC0 && i + 1 < size) {
			cp = (char32_t)(byte0 & 0x1F) << 6;
			cp |= ((unsigned char)input[i + 1] & 0x3F);
			seqLen = 2;
		} else if((byte0 & 0xF0) == 0xE0 && i + 2 < size) {
			cp = (char32_t)(byte0 & 0x0F) << 12;
			cp |= (char32_t)((unsigned char)input[i + 1] & 0x3F) << 6;
			cp |= ((unsigned char)input[i + 2] & 0x3F);
			seqLen = 3;
		} else if((byte0 & 0xF8) == 0xF0 && i + 3 < size) {
			cp = (char32_t)(byte0 & 0x07) << 18;
			cp |= (char32_t)((unsigned char)input[i + 1] & 0x3F) << 12;
			cp |= (char32_t)((unsigned char)input[i + 2] & 0x3F) << 6;
			cp |= ((unsigned char)input[i + 3] & 0x3F);
			seqLen = 4;
		} else {
			// Malformed byte: pass through unchanged
			arrput(result, input[i++]);
			continue;
		}
		i += seqLen;

		// Strip zero-width characters (ZWSP, ZWNJ, ZWJ, WJ, BOM)
		if(cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x2060 || cp == 0xFEFF) {
			continue;
		}

		// Replace homoglyphs with their ASCII equivalents
		bool replaced = false;
		for(size_t k = 0; k < sizeof(KlattschParser_kHomoglyphs) / sizeof(KlattschParser_kHomoglyphs[0]); k++) {
			if(KlattschParser_kHomoglyphs[k].cp == cp) {
				arrput(result, KlattschParser_kHomoglyphs[k].ascii);
				replaced = true;
				break;
			}
		}
		if(replaced) {
			continue;
		}

		// Re-encode the code point as UTF-8 (or ASCII for low range)
		if(cp < 0x80) {
			arrput(result, (char)cp);
		} else if(cp < 0x800) {
			arrput(result, (char)(0xC0 | (cp >> 6)));
			arrput(result, (char)(0x80 | (cp & 0x3F)));
		} else if(cp < 0x10000) {
			arrput(result, (char)(0xE0 | (cp >> 12)));
			arrput(result, (char)(0x80 | ((cp >> 6) & 0x3F)));
			arrput(result, (char)(0x80 | (cp & 0x3F)));
		} else {
			arrput(result, (char)(0xF0 | (cp >> 18)));
			arrput(result, (char)(0x80 | ((cp >> 12) & 0x3F)));
			arrput(result, (char)(0x80 | ((cp >> 6) & 0x3F)));
			arrput(result, (char)(0x80 | (cp & 0x3F)));
		}
	}
	return result;
}

// NoteToHz (Klattsch variant, supports negative octave and no-remainder check)
static float KlattschParser_NoteToHz(const char* name, size_t size) {
	if(size < 2) {
		return 0.0f;
	}
	char	letter = (char)toupper((unsigned char)name[0]);
	int32_t base   = -1;
	for(int32_t k = 0; k < 7; k++) {
		if(KlattschParser_kNoteSemitones[k][0] == letter) {
			base = KlattschParser_kNoteSemitones[k][1];
		}
	}
	if(base < 0) {
		return 0.0f;
	}
	int32_t i	= 1;
	int32_t semiadj = 0;
	if(i < (int32_t)size && name[i] == '#') {
		semiadj = 1;
		i++;
	} else if(i < (int32_t)size && name[i] == 'b') {
		semiadj = -1;
		i++;
	}
	if(i >= (int32_t)size) {
		return 0.0f;
	}
	bool neg = name[i] == '-';
	if(neg) {
		i++;
	}
	if(i >= (int32_t)size || !isdigit((unsigned char)name[i])) {
		return 0.0f;
	}
	int32_t octave = 0;
	while(i < (int32_t)size && isdigit((unsigned char)name[i])) {
		octave = octave * 10 + (name[i] - '0');
		i++;
	}
	if(i != (int32_t)size) {
		return 0.0f;
	}
	if(neg) {
		octave = -octave;
	}
	int32_t semi = base + semiadj;
	int32_t midi = (octave + 1) * 12 + semi;
	return (float)(440.0 * pow(2.0, (midi - 69) / 12.0));
}

// Parse a float filling exactly s[offset, offset + length)
static bool KlattschParser_TryParseFloat(const char* s, size_t offset, size_t length, float* out) {
	if(length == 0) {
		return false;
	}
	char* sub = (char*)malloc(length + 1);
	memcpy(sub, s + offset, length);
	sub[length] = 0;
	char* end   = NULL;
	float v	    = strtof(sub, &end);
	bool  ok    = end == sub + length && isfinite(v);
	free(sub);
	if(!ok) {
		return false;
	}
	*out = v;
	return true;
}

static void KlattschParser_Clear(KlattschParser_Token* out, KlattschParser_TokenType type) {
	memset(out, 0, sizeof(*out));
	out->Type = type;
	out->Key  = KlattschParser_kKeyNone;
	out->Phon = -1;
}

// Classify one whitespace-delimited token from the Klattsch source.
// Tries each shape in priority order: punctuation, bracket directives [KEY=N],
// note names (bC4), compact directives (b120 r+10), phoneme codes (AE IY ...).
// Returns false if the token is syntactically valid but produces no output (e.g. bare "p").
static bool KlattschParser_ClassifyPart(const char* part, size_t size, KlattschParser_Token* out) {
	if(KlattschParser_Eq(part, size, "(")) {
		KlattschParser_Clear(out, KlattschParser_kSyllableOpen);
		return true;
	}
	if(KlattschParser_Eq(part, size, ")")) {
		KlattschParser_Clear(out, KlattschParser_kSyllableClose);
		return true;
	}
	for(size_t k = 0; k < sizeof(KlattschParser_kPauseTable) / sizeof(KlattschParser_kPauseTable[0]); k++) {
		if(KlattschParser_Eq(part, size, KlattschParser_kPauseTable[k].tok)) {
			KlattschParser_Clear(out, KlattschParser_kPauseTok);
			out->Ms = KlattschParser_kPauseTable[k].ms;
			return true;
		}
	}
	if(KlattschParser_Eq(part, size, "!") || KlattschParser_Eq(part, size, "'")) {
		KlattschParser_Clear(out, KlattschParser_kStressMark);
		return true;
	}

	// [KEY=value] bracket directive
	if(size >= 5 && part[0] == '[' && part[size - 1] == ']') {
		const char* eqp = (const char*)memchr(part + 1, '=', size - 1);
		size_t	    eq	= eqp ? (size_t)(eqp - part) : 0;
		if(eqp != NULL && eq < size - 1 && eq > 1) {
			bool keyOk = true;
			for(size_t ki = 1; ki < eq && keyOk; ki++) {
				if(!isalnum((unsigned char)part[ki]) && part[ki] != '_') {
					keyOk = false;
				}
			}
			float bval = 0.0f;
			if(keyOk && KlattschParser_TryParseFloat(part, eq + 1, size - eq - 2, &bval)) {
				KlattschParser_Clear(out, KlattschParser_kDirective);
				for(size_t k = 0; k < KlattschParser_kKeyCount; k++) {
					if(KlattschParser_Eq(part + 1, eq - 1, KlattschParser_kKeys[k].name)) {
						out->Key = KlattschParser_kKeys[k].key;
					}
				}
				out->Value    = bval;
				out->Relative = false;
				return true;
			}
		}
	}

	// note name directive: b[=]NoteOctave (e.g. bC4, b=A#3)
	if(size >= 3 && (part[0] == 'b' || part[0] == 'B')) {
		size_t npos = 1;
		if(part[npos] == '=') {
			npos++;
		}
		float hz = KlattschParser_NoteToHz(part + npos, size - npos);
		if(hz > 0.0f) {
			KlattschParser_Clear(out, KlattschParser_kDirective);
			out->Key      = KlattschParser_kBase;
			out->Value    = hz;
			out->Relative = false;
			return true;
		}
	}

	// compact directive: single lowercase key letter + optional [=][+-]number
	if(size > 0 && part[0] >= 'a' && part[0] <= 'z') {
		const KlattschParser_KeyName* found = NULL;
		for(size_t k = 0; k < KlattschParser_kKeyCount; k++) {
			if(KlattschParser_kKeys[k].letter == part[0]) {
				found = &KlattschParser_kKeys[k];
			}
		}
		if(found != NULL) {
			KlattschParser_Key key = found->key;
			if(size == 1) {
				if(key != KlattschParser_kPause) {
					KlattschParser_Clear(out, KlattschParser_kDirective);
					out->Key   = key;
					out->Reset = true;
					return true;
				}
				return false; // bare "p" produces no output
			}
			size_t pos   = 1;
			bool   hasEq = (part[pos] == '=');
			if(hasEq) {
				pos++;
			}
			size_t numStart = pos;
			bool   hasSign	= (pos < size && (part[pos] == '+' || part[pos] == '-'));
			if(hasSign) {
				pos++;
			}
			if(pos < size && isdigit((unsigned char)part[pos])) {
				while(pos < size && isdigit((unsigned char)part[pos])) {
					pos++;
				}
				if(pos < size && part[pos] == '.' && pos + 1 < size && isdigit((unsigned char)part[pos + 1])) {
					pos++;
					while(pos < size && isdigit((unsigned char)part[pos])) {
						pos++;
					}
				}
				if(pos == size) {
					float value = 0.0f;
					if(KlattschParser_TryParseFloat(part, numStart, size - numStart, &value)) {
						KlattschParser_Clear(out, KlattschParser_kDirective);
						out->Key      = key;
						out->Value    = value;
						out->Relative = !hasEq && hasSign;
						return true;
					}
				}
			}
		}
	}

	// phoneme token: optional [-^] slur, uppercase letters (code), optional ['!] stress,
	// optional pitch delta as (+-N) transient or +-N sticky
	{
		size_t pos     = 0;
		bool   slurred = (pos < size && (part[pos] == '-' || part[pos] == '^'));
		if(slurred) {
			pos++;
		}
		size_t codeStart = pos;
		while(pos < size && (isupper((unsigned char)part[pos]) ||
				     (part[pos] == '_' && pos > codeStart && pos + 1 < size && isupper((unsigned char)part[pos + 1])))) {
			pos++;
		}
		if(pos > codeStart) {
			int16_t phon = KlattschParser_LookupPhoneme(part + codeStart, pos - codeStart);
			if(phon >= 0) {
				bool stressed = (pos < size && (part[pos] == '\'' || part[pos] == '!'));
				if(stressed) {
					pos++;
				}
				float transientDelta = 0.0f;
				bool  hasTransient   = false;
				float stickyDelta    = 0.0f;
				bool  hasSticky	     = false;
				if(pos < size && part[pos] == '(') {
					pos++;
					size_t numStart = pos;
					if(pos < size && (part[pos] == '+' || part[pos] == '-')) {
						pos++;
					}
					while(pos < size && (isdigit((unsigned char)part[pos]) || part[pos] == '.')) {
						pos++;
					}
					float tv = 0.0f;
					if(pos < size && part[pos] == ')' && KlattschParser_TryParseFloat(part, numStart, pos - numStart, &tv)) {
						transientDelta = tv;
						hasTransient   = true;
						pos++;
					}
				} else if(pos < size && (part[pos] == '+' || part[pos] == '-')) {
					size_t numStart = pos++;
					while(pos < size && (isdigit((unsigned char)part[pos]) || part[pos] == '.')) {
						pos++;
					}
					float sv = 0.0f;
					if(pos == size && KlattschParser_TryParseFloat(part, numStart, pos - numStart, &sv)) {
						stickyDelta = sv;
						hasSticky   = true;
					}
				}
				if(pos == size) {
					float pitchDelta = 0.0f;
					bool  transient	 = false;
					if(hasTransient) {
						pitchDelta = transientDelta;
						transient  = true;
					} else if(hasSticky) {
						pitchDelta = stickyDelta;
					}
					KlattschParser_Clear(out, KlattschParser_kPhoneme);
					out->Phon	= phon;
					out->Slurred	= slurred;
					out->Stressed	= stressed;
					out->PitchDelta = pitchDelta;
					out->Transient	= transient;
					return true;
				}
			}
		}
	}

	KlattschParser_Clear(out, KlattschParser_kUnknown);
	return true;
}

// first index of "*/" at or after from, -1 when there is none
static int32_t KlattschParser_FindCommentEnd(const char* s, int32_t len, int32_t from) {
	for(int32_t k = from; k + 1 < len; k++) {
		if(s[k] == '*' && s[k + 1] == '/') {
			return k;
		}
	}
	return -1;
}

// Scan Klattsch source text into a flat Token list.
// Handles: # line comments, /* block comments (including mid-token),
// syllable-group parens ( ), pause punctuation , ; . and stress marks ! '.
// Stress marks retroactively mark the most recent phoneme token as stressed.
KlattschParser_Token* KlattschParser_Tokenize(const char* rawInput, size_t rawLen) {
	char*		      source = KlattschParser_Normalize(rawInput, rawLen);
	int32_t		      len    = (int32_t)arrlen(source);
	KlattschParser_Token* tokens = NULL;
	char*		      part   = NULL;
	int32_t		      i	     = 0;

	while(i < len) {
		char c = source[i];
		if(isspace((unsigned char)c)) {
			i++;
			continue;
		}
		if(c == '#' && (i == 0 || isspace((unsigned char)source[i - 1]))) {
			while(i < len && source[i] != '\n') {
				i++;
			}
			continue;
		}
		if(c == '/' && i + 1 < len && source[i + 1] == '*') {
			int32_t endPos = KlattschParser_FindCommentEnd(source, len, i + 2);
			i	       = endPos < 0 ? len : endPos + 2;
			continue;
		}

		if(part) {
			stbds_header(part)->length = 0;
		}
		while(i < len && !isspace((unsigned char)source[i])) {
			char cur = source[i];
			if(cur == '/' && i + 1 < len && source[i + 1] == '*') {
				int32_t endPos = KlattschParser_FindCommentEnd(source, len, i + 2);
				i	       = endPos < 0 ? len : endPos + 2;
				continue;
			}
			size_t partLen = arrlenu(part);
			// ) is a syllable-close token unless it ends a pitch expression (AE(+15)),
			// in which case it always follows a digit. Split it off when it follows anything else.
			if(cur == ')' && partLen > 0 && !isdigit((unsigned char)part[partLen - 1])) {
				break;
			}
			// , ; . are pause tokens, split them off when adjacent to phoneme content.
			// Exception: . inside decimal notation always follows a digit (AE+1.5).
			if((cur == ',' || cur == ';') && partLen > 0) {
				break;
			}
			if(cur == '.' && partLen > 0 && !isdigit((unsigned char)part[partLen - 1])) {
				break;
			}
			arrput(part, cur);
			i++;
		}
		if(arrlenu(part) == 0) {
			continue;
		}

		KlattschParser_Token tok;
		if(!KlattschParser_ClassifyPart(part, arrlenu(part), &tok)) {
			continue;
		}

		if(tok.Type == KlattschParser_kStressMark) {
			for(int32_t j = (int32_t)arrlen(tokens) - 1; j >= 0; j--) {
				if(tokens[j].Type == KlattschParser_kPhoneme) {
					tokens[j].Stressed = true;
					break;
				}
			}
			continue;
		}
		arrput(tokens, tok);
	}
	arrfree(part);
	arrfree(source);
	return tokens;
}

// Float to integer casts of out of range values are undefined, so clamp first
static int16_t KlattschParser_ToNote(float hz) {
	return (int16_t)(hz < -32767.0f ? -32767.0f : hz > 32767.0f ? 32767.0f : hz);
}

// Longer phonemes overflow the renderer's fixed point timing, so cap at 100 s
#define KlattschParser_kMaxMs 100000.0f

static int32_t KlattschParser_ToMs(float ms) {
	return (int32_t)(ms < 0.0f ? 0.0f : ms > KlattschParser_kMaxMs ? KlattschParser_kMaxMs : ms);
}

static uint8_t KlattschParser_ClampByte(float v, float lo, float hi) {
	// NaN fails every comparison, so test for in range rather than below
	if(!(v >= lo)) {
		v = lo;
	}
	if(v > hi) {
		v = hi;
	}
	return (uint8_t)v;
}

static void KlattschParser_EmitPhoneme(KlattschParserState* s, const KlattschParser_Token* t, float durationMs, bool isStartOfBeat,
				       bool isEndOfBeat, PhonemeToken** result) {
	if(t->Phon < 0) {
		return;
	}

	float startF0 = t->Stressed ? s->_curF0 + 8.0f : s->_curF0;
	float endF0   = startF0 + t->PitchDelta;

	// Singing flags. We treat each beat as a word for coarticulation purposes.
	int64_t ctrl = kSingingPhon | kSingingDuration | kContent_Word;
	if(isStartOfBeat && !t->Slurred) {
		ctrl |= kWord_Start | kSyllable_Start;
	}
	if(isEndOfBeat) {
		ctrl |= kWord_End;
	}

	// Positive note (IIR settle) for stable-pitch phonemes, snaps to target fast,
	// avoids linear portamento glide from stale TTS pitch at block start.
	// Negative note (portamento) for pitch-delta phonemes, linear glide to endF0.
	int16_t note = (t->PitchDelta != 0.0f) ? KlattschParser_ToNote(-endF0) : KlattschParser_ToNote(startF0);

	PhonemeToken tok;
	memset(&tok, 0, sizeof(tok));
	tok.Phon       = t->Phon;
	tok.Ctrl       = ctrl;
	tok.UserNote   = note;
	tok.UserDur    = KlattschParser_ToMs(5.0f < durationMs ? durationMs : 5.0f);
	tok.Aspiration = KlattschParser_ClampByte(s->_curAsp * 100.0f, 0.0f, 100.0f);
	tok.Tilt       = KlattschParser_ClampByte(s->_curTilt * 100.0f, 0.0f, 100.0f);
	tok.Effort     = KlattschParser_ClampByte(s->_curEffort * 100.0f, 1.0f, 100.0f);
	tok.VibDepth   = KlattschParser_ClampByte(s->_curVibDepth, 0.0f, 255.0f);
	tok.VibRate    = KlattschParser_ClampByte(s->_curVibRate * 10.0f, 0.0f, 255.0f);
	tok.TremDepth  = KlattschParser_ClampByte(s->_curTremDepth * 100.0f, 0.0f, 100.0f);
	tok.TremRate   = KlattschParser_ClampByte(s->_curTremRate * 10.0f, 0.0f, 255.0f);
	arrput(*result, tok);

	if(!t->Transient) {
		s->_curF0 += t->PitchDelta;
	}
}

static void KlattschParser_FlushSyllable(KlattschParserState* s, KlattschParser_Token** syllableQueue, bool* inSyllable,
					 PhonemeToken** result) {
	int32_t count = (int32_t)arrlen(*syllableQueue);
	if(count == 0) {
		*inSyllable = false;
		return;
	}

	// Stops/affricates get a short burst slot; the saved time flows to non-stops.
	// Mirrors Klattsch JS, burstMs = min(stopBurstMs, equalSlot * 0.3).
	float	equalSlot = s->_curRate / (float)count;
	float	stopBurst = equalSlot * 0.3f < 25.0f ? equalSlot * 0.3f : 25.0f;
	int32_t nStops	  = 0;
	for(int32_t k = 0; k < count; k++) {
		if(KlattschParser_IsStop((*syllableQueue)[k].Phon)) {
			nStops++;
		}
	}
	int32_t nOther	 = count - nStops;
	float	otherDur = (nOther > 0) ? (s->_curRate - nStops * stopBurst) / (float)nOther : equalSlot;

	for(int32_t idx = 0; idx < count; idx++) {
		const KlattschParser_Token* t	= &(*syllableQueue)[idx];
		float			    dur = KlattschParser_IsStop(t->Phon) ? stopBurst : otherDur;
		KlattschParser_EmitPhoneme(s, t, dur, idx == 0, idx == count - 1, result);
	}
	stbds_header(*syllableQueue)->length = 0;
	*inSyllable			     = false;
}

// reset, relative or absolute update of one directive value
static void KlattschParser_Apply(float* v, const KlattschParser_Token* t, float resetValue) {
	if(t->Reset) {
		*v = resetValue;
	} else if(t->Relative) {
		*v += t->Value;
	} else {
		*v = t->Value;
	}
}

static void KlattschParser_PushSilence(PhonemeToken** result, int64_t ctrl, int32_t ms, float f0) {
	PhonemeToken silTok;
	memset(&silTok, 0, sizeof(silTok));
	silTok.Phon	= _SIL_;
	silTok.Ctrl	= ctrl;
	silTok.UserDur	= ms;
	silTok.UserNote = KlattschParser_ToNote(-f0);
	arrput(*result, silTok);
}

// Convert a Klattsch token list to PhonemeTokens ready for AudioProcessor.
//
// Directives update persistent state (_curF0, _curRate, etc.) as they are encountered.
// Phonemes outside syllable groups get full beat duration (_curRate ms, x1.5 if stressed).
// Phonemes inside ( ) groups share the beat: stops get a short burst, others split the rest.
// Pauses and p-directives emit SIL tokens with exact millisecond durations.
// A trailing SIL with kTerm_End is always appended so AudioProcessor sees a clean clause end.
PhonemeToken* KlattschParser_CompileToTokens(KlattschParserState* s, const KlattschParser_Token* tokens, size_t count) {
	PhonemeToken*	      result	    = NULL;
	bool		      inSyllable    = false;
	KlattschParser_Token* syllableQueue = NULL;

	for(size_t k = 0; k < count; k++) {
		const KlattschParser_Token* t = &tokens[k];
		if(t->Type == KlattschParser_kSyllableOpen) {
			inSyllable = true;
			continue;
		}
		if(t->Type == KlattschParser_kSyllableClose) {
			KlattschParser_FlushSyllable(s, &syllableQueue, &inSyllable, &result);
			continue;
		}
		if(t->Type == KlattschParser_kPauseTok) {
			KlattschParser_FlushSyllable(s, &syllableQueue, &inSyllable, &result);
			KlattschParser_PushSilence(&result, kSingingPhon | kSingingDuration | kWord_End, KlattschParser_ToMs(t->Ms), s->_curF0);
			continue;
		}
		if(t->Type == KlattschParser_kDirective) {
			// Update persistent state according to each directive key
			switch(t->Key) {
				case KlattschParser_kBase:
					KlattschParser_Apply(&s->_curF0, t, 120.0f);
					break;
				case KlattschParser_kRate:
					KlattschParser_Apply(&s->_curRate, t, 110.0f);
					break;
				case KlattschParser_kScale:
					KlattschParser_Apply(&s->_curScale, t, 1.0f);
					break;
				case KlattschParser_kVibrato:
					KlattschParser_Apply(&s->_curVibDepth, t, 0.0f);
					break;
				case KlattschParser_kVibratoRate:
					KlattschParser_Apply(&s->_curVibRate, t, 5.0f);
					break;
				case KlattschParser_kTremolo:
					KlattschParser_Apply(&s->_curTremDepth, t, 0.0f);
					break;
				case KlattschParser_kTremoloRate:
					KlattschParser_Apply(&s->_curTremRate, t, 5.0f);
					break;
				case KlattschParser_kAspiration:
					KlattschParser_Apply(&s->_curAsp, t, 0.0f);
					break;
				case KlattschParser_kTilt:
					KlattschParser_Apply(&s->_curTilt, t, 0.0f);
					break;
				case KlattschParser_kEffort:
					KlattschParser_Apply(&s->_curEffort, t, 0.5f);
					break;
				case KlattschParser_kPause:
					KlattschParser_PushSilence(&result, kSingingPhon | kSingingDuration | kWord_End, KlattschParser_ToMs(fabsf(t->Value)), s->_curF0);
					break;
				default:
					break;
			}
			continue;
		}
		if(t->Type == KlattschParser_kPhoneme) {
			if(inSyllable) {
				arrput(syllableQueue, *t);
			} else {
				float phoneDur = t->Stressed ? s->_curRate * 1.5f : s->_curRate;
				KlattschParser_EmitPhoneme(s, t, phoneDur, true, true, &result);
			}
		}
	}
	if(inSyllable) {
		KlattschParser_FlushSyllable(s, &syllableQueue, &inSyllable, &result);
	}
	arrfree(syllableQueue);

	// Trailing terminal silence so AudioProcessor sees a clean clause end.
	// Long enough for the final note's TAIL ramp to settle fully into silence
	// (a gentle release toward this SIL's low AV target) plus a little trailing silence.
	KlattschParser_PushSilence(&result, kSingingPhon | kSingingDuration | kTerm_End | kWord_End, 150, s->_curF0);

	return result;
}
