#include "../include/TextCommands.h"
#include "../include/Helpers.h"
#include "../include/JapaneseParser.h"
#include "../include/Language.h"
#include "../include/PhonemeDefs.h"
#include "../include/Tables.h"
#include "../include/stb_ds.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Singing note fields stop growing at the cap, so long digit runs cannot overflow
#define TextCommands_kMaxNoteMs 100000
#define TextCommands_kMaxNoteValue 32767

static int32_t TextCommands_AddDigit(int32_t value, char digit, int32_t cap) {
	value = value * 10 + (digit - '0');
	return value > cap ? cap : value;
}

// helper for manual stoi checks ig
static bool TextCommands_IsSmallInt(const char* s, size_t n) {
	size_t d = (n > 0 && s[0] == '-') ? 1 : 0;
	if(n <= d || n - d > 9) {
		return false;
	}
	for(size_t i = d; i < n; i++) {
		if(!isdigit((unsigned char)s[i])) {
			return false;
		}
	}
	return true;
}

// value of a string IsSmallInt accepted
static int32_t TextCommands_ToInt(const char* s, size_t n) {
	char buf[16];
	memcpy(buf, s, n);
	buf[n] = 0;
	return (int32_t)strtol(buf, NULL, 10);
}

typedef struct TextCommands_Span {
	const char* s;
	size_t	    n;
} TextCommands_Span;

// Splits like repeated getline, a trailing delimiter adds no empty field. Fills up to 3 fields, returns the count.
static int32_t TextCommands_Split(const char* s, size_t n, char delim, TextCommands_Span out[3]) {
	int32_t count = 0;
	size_t	start = 0;
	while(start < n) {
		size_t end = start;
		while(end < n && s[end] != delim) {
			end++;
		}
		if(count < 3) {
			out[count].s = s + start;
			out[count].n = end - start;
		}
		count++;
		start = end + 1;
	}
	return count;
}

static const char* const TextCommands_kDECtalkNoteNames[37] = {// add 1 to index for note id
							       "C2", "C#2", "D2", "D#2", "E2", "F2", "F#2", "G2", "G#2", "A2", "A#2", "B2",
							       "C3", "C#3", "D3", "D#3", "E3", "F3", "F#3", "G3", "G#3", "A3", "A#3", "B3",
							       "C4", "C#4", "D4", "D#4", "E4", "F4", "F#4", "G4", "G#4", "A4", "A#4", "B4",
							       "C5"};

// ASCII note name (C5, A#4, Bb3) -> Hz using equal temperament (A4 = 440 Hz)
static int32_t TextCommands_NoteNameToHz(const char* name, size_t size) {
	if(size < 2) {
		return 0;
	}
	char	letter = (char)toupper((unsigned char)name[0]);
	int32_t semitone;
	switch(letter) {
		case 'C':
			semitone = 0;
			break;
		case 'D':
			semitone = 2;
			break;
		case 'E':
			semitone = 4;
			break;
		case 'F':
			semitone = 5;
			break;
		case 'G':
			semitone = 7;
			break;
		case 'A':
			semitone = 9;
			break;
		case 'B':
			semitone = 11;
			break;
		default:
			return 0;
	}
	int32_t pos = 1;
	if(pos < (int32_t)size && name[pos] == '#') {
		semitone++;
		pos++;
	} else if(pos < (int32_t)size && name[pos] == 'b') {
		semitone--;
		pos++;
	}
	if(pos >= (int32_t)size) {
		return 0;
	}
	// Parse remaining digits as octave number
	for(int32_t k = pos; k < (int32_t)size; k++) {
		if(!isdigit((unsigned char)name[k])) {
			return 0;
		}
	}
	if(!TextCommands_IsSmallInt(name + pos, size - (size_t)pos)) {
		return 0;
	}
	int32_t octave = TextCommands_ToInt(name + pos, size - (size_t)pos);
	int32_t midi   = 12 * (octave + 1) + semitone;
	return (int32_t)round(440.0 * pow(2.0, (midi - 69) / 12.0));
}

typedef struct TextCommands_PhonemeName {
	const char* name;
	int16_t	    id;
} TextCommands_PhonemeName;

static const TextCommands_PhonemeName TextCommands_kPhonemes[] = {
    // Vowels
    {"iy", _IY_},
    {"ih", _IH_},
    {"eh", _EH_},
    {"ae", _AE_},
    {"aa", _AA_},
    {"ah", _AH_},
    {"ao", _AO_},
    {"uh", _UH_},
    {"ax", _AX_},
    {"er", _ER_},
    {"ey", _EY_},
    {"ay", _AY_},
    {"oy", _OY_},
    {"aw", _AW_},
    {"ow", _OW_},
    {"uw", _UW_},
    {"ix", _IX_},
    // Single-char vowel shortcuts, "i"->IH, "e"->EH, "a"->AE, "o"->AO, "u"->UW
    // Allows compact notation like "KIT" instead of "KIHT".
    {"i", _IH_},
    {"e", _EH_},
    {"a", _AE_},
    {"o", _AO_},
    {"u", _UW_},
    // Sonorants
    {"w", _W_},
    {"y", _Y_},
    {"r", _R_},
    {"l", _L_},
    // Nasals
    {"m", _M_},
    {"n", _N_},
    {"ng", _NG_},
    // Fricatives
    {"hh", _HH_},
    {"f", _F_},
    {"v", _V_},
    {"th", _TH_},
    {"dh", _DH_},
    {"s", _S_},
    {"z", _Z_},
    {"sh", _SH_},
    {"zh", _ZH_},
    // Stops
    {"p", _P_},
    {"b", _B_},
    {"t", _T_},
    {"d", _D_},
    {"dx", _DX_},
    {"k", _K_},
    {"g", _G_},
    // Affricates
    {"ch", _CH_},
    {"jh", _JH_},
    // Japanese vowels
    {"jp_iy", _JP_I_},
    {"jp_eh", _JP_E_},
    {"jp_aa", _JP_A_},
    {"jp_ow", _JP_O_},
    {"jp_uw", _JP_U_},
    // Portuguese vowels and glides, a trailing ~ marks the nasal ones
    {"pt_aa", _PT_AA_},
    {"pt_ey", _PT_EY_},
    {"pt_eh", _PT_EH_},
    {"pt_iy", _PT_IY_},
    {"pt_ow", _PT_OW_},
    {"pt_ao", _PT_AO_},
    {"pt_uw", _PT_UW_},
    {"pt_ax", _PT_AX_},
    {"pt_ih", _PT_IH_},
    {"pt_uh", _PT_UH_},
    {"pt_ax~", _PT_AXN_},
    {"pt_ey~", _PT_EYN_},
    {"pt_iy~", _PT_IYN_},
    {"pt_ow~", _PT_OWN_},
    {"pt_uw~", _PT_UWN_},
    {"pt_y~", _PT_YN_},
    {"pt_w~", _PT_WN_},
    // Portuguese tap and the velar fricative of strong r
    {"pt_dx", _PT_DX_},
    {"pt_kh", _PT_KH_},
    // Silence / rest
    {"_", _SIL_},
};

// Map a lowercase phoneme name to a phoneme ID; returns -1 on failure.
static int16_t TextCommands_MapPhoneme(const char* p) {
	for(size_t k = 0; k < sizeof(TextCommands_kPhonemes) / sizeof(TextCommands_kPhonemes[0]); k++) {
		if(strcmp(p, TextCommands_kPhonemes[k].name) == 0) {
			return TextCommands_kPhonemes[k].id;
		}
	}
	return -1;
}

// s[0, n) equals the whole of lit
static bool TextCommands_Eq(const char* s, size_t n, const char* lit) {
	return n == strlen(lit) && memcmp(s, lit, n) == 0;
}

// NUL-terminated stb_ds copy of s[0, n)
static char* TextCommands_Copy(const char* s, size_t n) {
	char* out = NULL;
	for(size_t k = 0; k < n; k++) {
		arrput(out, s[k]);
	}
	arrput(out, 0);
	return out;
}

typedef struct TextCommands_Parser {
	TextCommands_Segment* segments;
	char*		      plain;
	bool		      klattschMode;
} TextCommands_Parser;

static void TextCommands_FlushPlain(TextCommands_Parser* P) {
	if(arrlen(P->plain) > 0) {
		TextCommands_Segment seg;
		memset(&seg, 0, sizeof(seg));
		seg.Kind = P->klattschMode ? TextCommands_kKlattschText : TextCommands_kPlainText;
		seg.Text = P->plain;
		arrput(P->segments, seg);
		P->plain = NULL;
	}
}

static void TextCommands_PushCmd(TextCommands_Parser* P, const TextCommands_Command* cmd) {
	TextCommands_Segment seg;
	memset(&seg, 0, sizeof(seg));
	seg.Kind = TextCommands_kCmd;
	seg.Cmd	 = *cmd;
	arrput(P->segments, seg);
}

static TextCommands_Command TextCommands_MakeCmd(TextCommands_CmdKind type, int32_t value) {
	TextCommands_Command c;
	memset(&c, 0, sizeof(c));
	c.Type	= type;
	c.Value = value;
	return c;
}

static TextCommands_Command TextCommands_MakeTone(uint32_t a, uint32_t b) {
	TextCommands_Command c = TextCommands_MakeCmd(TextCommands_kTone, 0);
	c.ToneArgs[0]	       = a;
	c.ToneArgs[1]	       = b;
	return c;
}

// two comma separated positive integers to a tone command
static void TextCommands_ParseTone(TextCommands_Parser* P, const char* args, size_t n) {
	TextCommands_Span arglist[3];
	if(TextCommands_Split(args, n, ',', arglist) == 2) {
		if(TextCommands_IsSmallInt(arglist[0].s, arglist[0].n) && TextCommands_IsSmallInt(arglist[1].s, arglist[1].n)) {
			int32_t a = TextCommands_ToInt(arglist[0].s, arglist[0].n);
			int32_t b = TextCommands_ToInt(arglist[1].s, arglist[1].n);
			if(a > 0 && b > 0) {
				TextCommands_FlushPlain(P);
				TextCommands_Command c = TextCommands_MakeTone((uint32_t)a, (uint32_t)b);
				TextCommands_PushCmd(P, &c);
			}
		}
	}
}

TextCommands_Segment* TextCommands_ParseSegments(const char* text, size_t textLen, KlattschParserState* klattsch) {
	TextCommands_Parser P;
	memset(&P, 0, sizeof(P));
	int32_t i   = 0;
	int32_t len = (int32_t)textLen;

	while(i < len) {
		if(text[i] != '[') {
			arrput(P.plain, text[i++]);
			continue;
		}

		// Found a '['. Check if it's a command '[:' or a singing block.
		if(i + 1 < len && text[i + 1] == ':') {
			i += 2; // consume '[:'
			int32_t cmdStart = i;
			while(i < len && !isspace((unsigned char)text[i]) && text[i] != ']') {
				i++;
			}
			char*  cmd    = TextCommands_Copy(text + cmdStart, (size_t)(i - cmdStart));
			size_t cmdLen = (size_t)(i - cmdStart);
			for(size_t k = 0; k < cmdLen; k++) {
				cmd[k] = (char)tolower((unsigned char)cmd[k]);
			}
			while(i < len && isspace((unsigned char)text[i])) {
				i++;
			}
			int32_t argStart = i;
			while(i < len && text[i] != ']') {
				i++;
			}
			// Trim leading/trailing whitespace
			int32_t b = argStart, e = i;
			while(b < e && strchr(" \t\r\n", text[b]) != NULL && text[b] != 0) {
				b++;
			}
			while(e > b && strchr(" \t\r\n", text[e - 1]) != NULL && text[e - 1] != 0) {
				e--;
			}
			char*  argStr = TextCommands_Copy(text + b, (size_t)(e - b));
			size_t argLen = (size_t)(e - b);
			for(size_t k = 0; k < argLen; k++) {
				argStr[k] = (char)tolower((unsigned char)argStr[k]);
			}
			if(i < len) {
				i++; // consume ']'
			}

			if(TextCommands_Eq(cmd, cmdLen, "klattsch")) {
				TextCommands_FlushPlain(&P);
				if(TextCommands_Eq(argStr, argLen, "on")) {
					P.klattschMode = true;
					if(klattsch) {
						KlattschParser_Reset(klattsch);
					}
				} else if(TextCommands_Eq(argStr, argLen, "off")) {
					P.klattschMode = false;
				}
			} else if(TextCommands_Eq(cmd, cmdLen, "custom")) {
				TextCommands_FlushPlain(&P);
				TextCommands_Command vc = TextCommands_MakeCmd(TextCommands_kCustom, 0);
				const char*	     p	= argStr;
				while(*p) {
					while(*p && isspace((unsigned char)*p)) p++;
					if(!*p) break;
					const char* ns = p;
					while(*p && !isspace((unsigned char)*p)) p++;
					size_t nameLen = (size_t)(p - ns);
					while(*p && isspace((unsigned char)*p)) p++;
					if(!*p) break;
					char* end;
					float val = (float)strtod(p, &end);
					if(end == p) break;
					p = end;
					TextCommands_Param param;
					param.Name  = TextCommands_Copy(ns, nameLen);
					param.Value = val;
					arrput(vc.Params, param);
				}
				if(arrlen(vc.Params) > 0) {
					TextCommands_PushCmd(&P, &vc);
				}
			} else if(TextCommands_Eq(cmd, cmdLen, "lang")) {
				Language lang;
				if(Language_FromCode(argStr, argLen, &lang)) {
					TextCommands_FlushPlain(&P);
					TextCommands_Command c = TextCommands_MakeCmd(TextCommands_kLanguage, (int32_t)lang);
					TextCommands_PushCmd(&P, &c);
				}
			} else if(TextCommands_Eq(cmd, cmdLen, "voice") || TextCommands_Eq(cmd, cmdLen, "name")) {
				TextCommands_FlushPlain(&P);
				TextCommands_Command c = TextCommands_MakeCmd(TextCommands_kVoice, 0);
				c.VoiceName	       = TextCommands_Copy(argStr, argLen);
				TextCommands_PushCmd(&P, &c);
			} else if(cmdLen == 2 && cmd[0] == 'n') { // dectalk name compat
				TextCommands_FlushPlain(&P);
				// this sucks and i love it
				TextCommands_Command c = TextCommands_MakeCmd(TextCommands_kVoice, 0);
				c.VoiceName	       = TextCommands_Copy(cmd + 1, 1);
				TextCommands_PushCmd(&P, &c);
			} else if(TextCommands_Eq(cmd, cmdLen, "sing") || TextCommands_Eq(cmd, cmdLen, "talk") || TextCommands_Eq(cmd, cmdLen, "stop")) {
				// Recognised for backward compatibility but no longer needed:
				// note-less phoneme groups inside [...] always sing now.
			} else if(cmdLen >= 4 && memcmp(cmd, "dial", 4) == 0) { // dectalk style DTMF dialing
				static const char     keys[] = "123A456B789C*0#D";
				static const uint32_t rows[] = {697, 770, 852, 941}, cols[] = {1209, 1336, 1477, 1633};
				TextCommands_FlushPlain(&P);
				for(int32_t p = cmdStart + 4; p < len && text[p] != ']'; p++) {
					if(isspace((unsigned char)text[p])) continue;
					const char*	     found = (const char*)memchr(keys, text[p], 16);
					TextCommands_Command tone  = TextCommands_MakeTone(0, 100);
					TextCommands_PushCmd(&P, &tone); // 100 ms gap
					if(found != NULL) {
						size_t key	 = (size_t)(found - keys);
						tone.ToneArgs[0] = rows[key / 4];
						tone.Value	 = (int32_t)cols[key % 4]; // second frequency
					}
					TextCommands_PushCmd(&P, &tone);
				}
			} else if((TextCommands_Eq(cmd, cmdLen, "tone") || TextCommands_Eq(cmd, cmdLen, "t")) && argLen > 0) { // dectalk style tone command
				bool isNum = argLen > 0;
				for(size_t k = 0; k < argLen; k++) {
					char c = argStr[k];
					if(!isdigit((unsigned char)c) && c != '-' && c != ',') {
						isNum = false;
						break;
					}
				}
				if(isNum) {
					TextCommands_ParseTone(&P, argStr, argLen);
				}
			} else if(cmd[0] == 't') { // dectalk style tone alias
				// Try numeric argument (rate, pitch, volume)
				const char* args  = cmd + 1;
				size_t	    n	  = cmdLen - 1;
				bool	    isNum = n > 0;
				for(size_t k = 0; k < n; k++) {
					if(!isdigit((unsigned char)args[k]) && args[k] != ',') {
						isNum = false;
						break;
					}
				}
				if(isNum) {
					TextCommands_ParseTone(&P, args, n);
				}
			} else {
				// Try numeric argument (rate, pitch, volume)
				bool isNum = argLen > 0;
				for(size_t k = 0; k < argLen; k++) {
					char c = argStr[k];
					if(!isdigit((unsigned char)c) && c != '-') {
						isNum = false;
						break;
					}
				}
				if(isNum && argLen > 0) {
					int32_t argVal = 0;
					if(TextCommands_IsSmallInt(argStr, argLen)) {
						argVal = TextCommands_ToInt(argStr, argLen);
					} else {
						isNum = false;
					}
					if(isNum) {
						TextCommands_CmdKind kind    = TextCommands_kRate;
						bool		     hasKind = true;
						if(TextCommands_Eq(cmd, cmdLen, "rate")) {
							kind = TextCommands_kRate;
						} else if(TextCommands_Eq(cmd, cmdLen, "pitch")) {
							kind = TextCommands_kPitch;
						} else if(TextCommands_Eq(cmd, cmdLen, "volume")) {
							kind = TextCommands_kVolume;
						} else if(TextCommands_Eq(cmd, cmdLen, "effort")) {
							kind = TextCommands_kEffort;
						} else {
							hasKind = false;
						}
						if(hasKind) {
							TextCommands_FlushPlain(&P);
							TextCommands_Command c = TextCommands_MakeCmd(kind, argVal);
							TextCommands_PushCmd(&P, &c);
						}
					}
				}
			}
			arrfree(cmd);
			arrfree(argStr);
			continue;
		}

		if(P.klattschMode) {
			// In Klattsch mode, '[' is literal if not followed by ':'
			arrput(P.plain, text[i++]);
			continue;
		}

		// Phoneme block [phoneme<dur,note> ...]
		i++; // consume '['
		PhonemeToken* blockSing	   = NULL;
		int16_t*      group	   = NULL;
		bool	      firstPhon	   = true;
		bool	      firstInBlock = true; // Track first note in the [...] block
		int16_t	      lastPitch	   = 0;	   // inherited by trailing consonants with no <note>

		while(i < len && text[i] != ']') {
			while(i < len && text[i] == ' ') {
				i++;
			}
			if(i >= len || text[i] == ']') {
				break;
			}

			unsigned char b0 = (unsigned char)text[i];
			if(b0 == '_' || isalpha(b0) || b0 >= 0x80) {
				// Collect all phonemes up to '<', ']', or ' '
				// "dey<600,24>" -> [d, ey] with dur=600 note=24
				if(group) {
					stbds_header(group)->length = 0;
				}
				while(i < len && text[i] != '<' && text[i] != ']' && text[i] != ' ') {
					size_t	 nextIdx = (size_t)i;
					uint32_t cp	 = Helpers_Utf8Decode((const unsigned char*)text, (size_t)len, &nextIdx);
					if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60; // Katakana -> Hiragana

					if(cp >= 0x3041 && cp <= 0x3096) {
						int16_t phons[JapaneseParser_kMaxMoraPhonemes];
						int32_t phonCount = JapaneseParser_GetPhonemes(cp, phons);
						// If this is a small yoon (ya/yu/yo) and the previous phoneme was JP_I,
						// remove the JP_I to properly form the contraction (e.g. KI + YA -> KYA).
						if((cp == 0x3083 || cp == 0x3085 || cp == 0x3087) && arrlen(group) > 0 && arrlast(group) == _JP_I_) {
							stbds_header(group)->length--;
						}
						for(int32_t k = 0; k < phonCount; k++) {
							arrput(group, phons[k]);
						}
						i = (int32_t)nextIdx;
						continue;
					}

					// language prefixed phoneme: jp_ or pt_, then two or one letters and an optional ~
					char c0 = (char)tolower((unsigned char)text[i]);
					char c1 = i + 1 < len ? (char)tolower((unsigned char)text[i + 1]) : 0;
					if(((c0 == 'j' && c1 == 'p') || (c0 == 'p' && c1 == 't')) && i + 3 < len && text[i + 2] == '_') {
						bool matchedPre = false;
						for(int32_t n = 2; n >= 1 && !matchedPre; n--) {
							int32_t end = i + 3 + n;
							if(end > len) {
								continue;
							}
							char   code[8] = {c0, c1, '_'};
							size_t codeLen = 3;
							bool   letters = true;
							for(int32_t k = i + 3; k < end; k++) {
								letters		= letters && isalpha((unsigned char)text[k]);
								code[codeLen++] = (char)tolower((unsigned char)text[k]);
							}
							if(!letters) {
								continue;
							}
							char tilde[8];
							memcpy(tilde, code, codeLen);
							tilde[codeLen]	   = '~';
							tilde[codeLen + 1] = 0;
							code[codeLen]	   = 0;
							int16_t pn	   = (end < len && text[end] == '~') ? TextCommands_MapPhoneme(tilde) : (int16_t)-1;
							if(pn >= 0) {
								end++;
							} else {
								pn = TextCommands_MapPhoneme(code);
							}
							if(pn >= 0) {
								arrput(group, pn);
								i	   = end;
								matchedPre = true;
							}
						}
						if(matchedPre) {
							continue;
						}
					}
					if(text[i] == '_') {
						arrput(group, (int16_t)_SIL_);
						i++;
						continue;
					}
					bool matched2 = false;
					if(i + 1 < len && isalpha((unsigned char)text[i + 1])) {
						char	two[3] = {(char)tolower((unsigned char)text[i]), (char)tolower((unsigned char)text[i + 1]), 0};
						int16_t op2    = TextCommands_MapPhoneme(two);
						if(op2 >= 0) {
							arrput(group, op2);
							i += 2;
							matched2 = true;
						}
					}
					if(!matched2) {
						char	one[2] = {(char)tolower((unsigned char)text[i]), 0};
						int16_t op1    = TextCommands_MapPhoneme(one);
						arrput(group, op1 >= 0 ? op1 : (int16_t)_SIL_);
						i++;
					}
				}

				int32_t dur = 0, note = 0;
				bool	hasNote = false, noteIsNamed = false;
				if(i < len && text[i] == '<') {
					hasNote = true;
					i++;
					while(i < len && isdigit((unsigned char)text[i])) {
						dur = TextCommands_AddDigit(dur, text[i++], TextCommands_kMaxNoteMs);
					}
					if(i < len && text[i] == ',') {
						i++;
						while(i < len && text[i] == ' ') {
							i++;
						}
						if(i < len && isalpha((unsigned char)text[i])) {
							int32_t nameStart = i;
							while(i < len && text[i] != '>' && text[i] != ']') {
								i++;
							}
							// Trim and convert note name
							int32_t nb = nameStart, ne = i;
							while(nb < ne && (text[nb] == ' ' || text[nb] == '\t')) {
								nb++;
							}
							while(ne > nb && (text[ne - 1] == ' ' || text[ne - 1] == '\t')) {
								ne--;
							}
							note	    = TextCommands_NoteNameToHz(text + nb, (size_t)(ne - nb));
							noteIsNamed = true;
						} else {
							int32_t value = 0;
							while(i < len && isdigit((unsigned char)text[i])) {
								value = TextCommands_AddDigit(value, text[i++], TextCommands_kMaxNoteValue);
							}
							if(value >= 38) {
								note = value;
							} else {		    // DECtalk notename compatability
								noteIsNamed = true; // for vibrato like named notes
								if(value >= 1) {
									note = TextCommands_NoteNameToHz(TextCommands_kDECtalkNoteNames[value - 1],
													 strlen(TextCommands_kDECtalkNoteNames[value - 1]));
								}
							}
						}
					}
					while(i < len && text[i] != '>' && text[i] != ']') {
						i++;
					}
					if(i < len && text[i] == '>') {
						i++;
					}
				}

				int32_t groupN = (int32_t)arrlen(group);
				if(groupN == 0) {
					continue;
				}

				// Pitch and duration are both optional. An explicit numeric/named
				// note sets the pitch and becomes the inherited value for trailing
				// groups; otherwise inherit the last note, or 0 which the synth
				// resolves to the voice's natural PitchHz.
				bool	pitchSpecified = hasNote && note != 0;
				bool	durSpecified   = hasNote && dur > 0;
				int16_t pitch;
				if(pitchSpecified) {
					pitch	  = noteIsNamed ? (int16_t)note : (int16_t)(-note);
					lastPitch = pitch;
				} else {
					pitch = lastPitch;
				}

				int32_t durIdx = groupN - 1;

				// Subtract every other phoneme's minimum duration from the
				// user-specified duration so the whole cluster fits the beat.
				// We account for the 5ms initial silence and backend frame rounding.
				int32_t overhead = firstInBlock ? 5 : 0;
				firstInBlock	 = false;
				for(int32_t gi2 = 0; gi2 < groupN; gi2++) {
					if(gi2 == durIdx) {
						continue;
					}
					int16_t p = group[gi2];
					int32_t m = (p == _SIL_) ? 5 : Tables_GetMinimumDuration(p);
					overhead += (m / 5) * 5;
				}
				int32_t adjustedDur = 5 < dur - overhead ? dur - overhead : 5;

				for(int32_t gi = 0; gi < groupN; gi++) {
					int64_t ctrl = kWord_Start | kContent_Word | kSingingPhon;
					if(gi == durIdx) {
						ctrl |= kSingingDuration;
					}
					if(firstPhon) {
						firstPhon = false;
					} else {
						ctrl &= ~(kWord_Start | kContent_Word);
					}
					PhonemeToken tok;
					memset(&tok, 0, sizeof(tok));
					tok.Phon     = group[gi];
					tok.Ctrl     = ctrl;
					tok.UserDur  = (gi == durIdx && durSpecified) ? adjustedDur : 0;
					tok.UserNote = (gi == durIdx) ? pitch : (int16_t)0;
					arrput(blockSing, tok);
				}
			} else {
				i++;
			}
		}
		arrfree(group);
		if(i < len && text[i] == ']') {
			i++;
		}

		if(arrlen(blockSing) > 0) {
			TextCommands_FlushPlain(&P);
			TextCommands_Segment seg;
			memset(&seg, 0, sizeof(seg));
			seg.Kind    = TextCommands_kSinging;
			seg.Singing = blockSing;
			arrput(P.segments, seg);
		} else {
			arrfree(blockSing);
		}
	}

	TextCommands_FlushPlain(&P);
	arrfree(P.plain);
	return P.segments;
}

void TextCommands_FreeSegments(TextCommands_Segment* segments) {
	for(size_t k = 0; k < arrlenu(segments); k++) {
		TextCommands_Segment* seg = &segments[k];
		arrfree(seg->Text);
		arrfree(seg->Singing);
		arrfree(seg->Cmd.VoiceName);
		for(size_t p = 0; p < arrlenu(seg->Cmd.Params); p++) {
			arrfree(seg->Cmd.Params[p].Name);
		}
		arrfree(seg->Cmd.Params);
	}
	arrfree(segments);
}
