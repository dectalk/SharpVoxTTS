#include "../include/JapaneseParser.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <string.h>

// Vowel shorthands: JP-specific IDs for formant table lookup
#define JapaneseParser_J_AA ((int16_t)(_JP_A_))
#define JapaneseParser_J_IY ((int16_t)(_JP_I_))
#define JapaneseParser_J_UH ((int16_t)(_JP_U_))
#define JapaneseParser_J_EH ((int16_t)(_JP_E_))
#define JapaneseParser_J_AO ((int16_t)(_JP_O_))

// Consonant shorthands: English IDs
#define JapaneseParser_J_K ((uint8_t)_K_)
#define JapaneseParser_J_G ((uint8_t)_G_)
#define JapaneseParser_J_S ((uint8_t)_S_)
#define JapaneseParser_J_Z ((uint8_t)_Z_)
#define JapaneseParser_J_SH ((uint8_t)_SH_)
#define JapaneseParser_J_JH ((uint8_t)_JH_)
#define JapaneseParser_J_T ((uint8_t)_T_)
#define JapaneseParser_J_D ((uint8_t)_D_)
#define JapaneseParser_J_CH ((uint8_t)_CH_)
#define JapaneseParser_J_N ((uint8_t)_N_)
#define JapaneseParser_J_HH ((uint8_t)_HH_)
#define JapaneseParser_J_F ((uint8_t)_F_)
#define JapaneseParser_J_B ((uint8_t)_B_)
#define JapaneseParser_J_P ((uint8_t)_P_)
#define JapaneseParser_J_M ((uint8_t)_M_)
#define JapaneseParser_J_Y ((uint8_t)_Y_)
#define JapaneseParser_J_DX ((uint8_t)_DX_) // alveolar tap for Japanese /r/
#define JapaneseParser_J_NG ((uint8_t)_NG_)
#define JapaneseParser_J_W ((uint8_t)_W_)
#define JapaneseParser_J_V ((uint8_t)_V_)

// Sentinel values in Mora.vowel (all outside valid int16_t phoneme range when cast to uint8_t)
#define JapaneseParser_JP_GEMINATE ((uint8_t)(0xFE))
#define JapaneseParser_JP_SYLLABIC_N ((uint8_t)(0xFD))
#define JapaneseParser_JP_INVALID ((uint8_t)(0xFF))
#define JapaneseParser_JP_ITER ((uint8_t)(0xF8))
#define JapaneseParser_JP_ITER_DAKU ((uint8_t)(0xF7))
#define JapaneseParser_JP_MIDDLEDOT ((uint8_t)(0xF6))

typedef struct JapaneseParser_Mora {
	uint8_t c1;	     // first consonant, 0xFF = bare vowel
	uint8_t c2;	     // second consonant (tsuu = T+S), 0xFF = none
	uint8_t vowel;	     // JP_* sentinel or JP vowel ID cast to uint8_t
	bool	yoon_base;   // mora ends in /i/ and can take a yoon modifier
	bool	palatalized; // already palatalized (sh/ch/jh): yoon omits Y glide
} JapaneseParser_Mora;

static JapaneseParser_Mora JapaneseParser_LookupMora(uint32_t cp) {
	JapaneseParser_Mora m  = {0xFF, 0xFF, JapaneseParser_JP_INVALID, false, false};
	uint8_t		    va = (uint8_t)JapaneseParser_J_AA, vi = (uint8_t)JapaneseParser_J_IY, vu = (uint8_t)JapaneseParser_J_UH,
			    ve = (uint8_t)JapaneseParser_J_EH, vo = (uint8_t)JapaneseParser_J_AO;
	switch(cp) {
		// -- bare vowels --
		case 0x3041:
		case 0x3042:
			m.vowel = va;
			break; // a  a
		case 0x3043:
		case 0x3044:
			m.vowel = vi;
			break; // i  i
		case 0x3045:
		case 0x3046:
			m.vowel = vu;
			break; // u  u
		case 0x3047:
		case 0x3048:
			m.vowel = ve;
			break; // e  e
		case 0x3049:
		case 0x304A:
			m.vowel = vo;
			break; // o  o
		// -- K-row --
		case 0x304B:
			m.c1	= JapaneseParser_J_K;
			m.vowel = va;
			break;
		case 0x304C:
			m.c1	= JapaneseParser_J_G;
			m.vowel = va;
			break;
		case 0x304D:
			m.c1	    = JapaneseParser_J_K;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x304E:
			m.c1	    = JapaneseParser_J_G;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x304F:
			m.c1	= JapaneseParser_J_K;
			m.vowel = vu;
			break;
		case 0x3050:
			m.c1	= JapaneseParser_J_G;
			m.vowel = vu;
			break;
		case 0x3051:
			m.c1	= JapaneseParser_J_K;
			m.vowel = ve;
			break;
		case 0x3052:
			m.c1	= JapaneseParser_J_G;
			m.vowel = ve;
			break;
		case 0x3053:
			m.c1	= JapaneseParser_J_K;
			m.vowel = vo;
			break;
		case 0x3054:
			m.c1	= JapaneseParser_J_G;
			m.vowel = vo;
			break;
		// -- S-row --
		case 0x3055:
			m.c1	= JapaneseParser_J_S;
			m.vowel = va;
			break;
		case 0x3056:
			m.c1	= JapaneseParser_J_Z;
			m.vowel = va;
			break;
		case 0x3057:
			m.c1	      = JapaneseParser_J_SH;
			m.vowel	      = vi;
			m.yoon_base   = true;
			m.palatalized = true;
			break;
		case 0x3058:
			m.c1	      = JapaneseParser_J_JH;
			m.vowel	      = vi;
			m.yoon_base   = true;
			m.palatalized = true;
			break;
		case 0x3059:
			m.c1	= JapaneseParser_J_S;
			m.vowel = vu;
			break;
		case 0x305A:
			m.c1	= JapaneseParser_J_Z;
			m.vowel = vu;
			break;
		case 0x305B:
			m.c1	= JapaneseParser_J_S;
			m.vowel = ve;
			break;
		case 0x305C:
			m.c1	= JapaneseParser_J_Z;
			m.vowel = ve;
			break;
		case 0x305D:
			m.c1	= JapaneseParser_J_S;
			m.vowel = vo;
			break;
		case 0x305E:
			m.c1	= JapaneseParser_J_Z;
			m.vowel = vo;
			break;
		// -- T-row --
		case 0x305F:
			m.c1	= JapaneseParser_J_T;
			m.vowel = va;
			break;
		case 0x3060:
			m.c1	= JapaneseParser_J_D;
			m.vowel = va;
			break;
		case 0x3061:
			m.c1	      = JapaneseParser_J_CH;
			m.vowel	      = vi;
			m.yoon_base   = true;
			m.palatalized = true;
			break;
		case 0x3062:
			m.c1	      = JapaneseParser_J_JH;
			m.vowel	      = vi;
			m.yoon_base   = true;
			m.palatalized = true;
			break;
		case 0x3063:
			m.vowel = JapaneseParser_JP_GEMINATE;
			break;
		case 0x3064:
			m.c1	= JapaneseParser_J_T;
			m.c2	= JapaneseParser_J_S;
			m.vowel = vu;
			break; // T+S+u
		case 0x3065:
			m.c1	= JapaneseParser_J_Z;
			m.vowel = vu;
			break;
		case 0x3066:
			m.c1	= JapaneseParser_J_T;
			m.vowel = ve;
			break;
		case 0x3067:
			m.c1	= JapaneseParser_J_D;
			m.vowel = ve;
			break;
		case 0x3068:
			m.c1	= JapaneseParser_J_T;
			m.vowel = vo;
			break;
		case 0x3069:
			m.c1	= JapaneseParser_J_D;
			m.vowel = vo;
			break;
		// -- N-row --
		case 0x306A:
			m.c1	= JapaneseParser_J_N;
			m.vowel = va;
			break;
		case 0x306B:
			m.c1	    = JapaneseParser_J_N;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x306C:
			m.c1	= JapaneseParser_J_N;
			m.vowel = vu;
			break;
		case 0x306D:
			m.c1	= JapaneseParser_J_N;
			m.vowel = ve;
			break;
		case 0x306E:
			m.c1	= JapaneseParser_J_N;
			m.vowel = vo;
			break;
		// -- H/B/P-row --
		case 0x306F:
			m.c1	= JapaneseParser_J_HH;
			m.vowel = va;
			break;
		case 0x3070:
			m.c1	= JapaneseParser_J_B;
			m.vowel = va;
			break;
		case 0x3071:
			m.c1	= JapaneseParser_J_P;
			m.vowel = va;
			break;
		case 0x3072:
			m.c1	    = JapaneseParser_J_HH;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x3073:
			m.c1	    = JapaneseParser_J_B;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x3074:
			m.c1	    = JapaneseParser_J_P;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x3075:
			m.c1	= JapaneseParser_J_F;
			m.vowel = vu;
			break;
		case 0x3076:
			m.c1	= JapaneseParser_J_B;
			m.vowel = vu;
			break;
		case 0x3077:
			m.c1	= JapaneseParser_J_P;
			m.vowel = vu;
			break;
		case 0x3078:
			m.c1	= JapaneseParser_J_HH;
			m.vowel = ve;
			break;
		case 0x3079:
			m.c1	= JapaneseParser_J_B;
			m.vowel = ve;
			break;
		case 0x307A:
			m.c1	= JapaneseParser_J_P;
			m.vowel = ve;
			break;
		case 0x307B:
			m.c1	= JapaneseParser_J_HH;
			m.vowel = vo;
			break;
		case 0x307C:
			m.c1	= JapaneseParser_J_B;
			m.vowel = vo;
			break;
		case 0x307D:
			m.c1	= JapaneseParser_J_P;
			m.vowel = vo;
			break;
		// -- M-row --
		case 0x307E:
			m.c1	= JapaneseParser_J_M;
			m.vowel = va;
			break;
		case 0x307F:
			m.c1	    = JapaneseParser_J_M;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x3080:
			m.c1	= JapaneseParser_J_M;
			m.vowel = vu;
			break;
		case 0x3081:
			m.c1	= JapaneseParser_J_M;
			m.vowel = ve;
			break;
		case 0x3082:
			m.c1	= JapaneseParser_J_M;
			m.vowel = vo;
			break;
		// -- Y-row --
		case 0x3083:
		case 0x3084:
			m.c1	= JapaneseParser_J_Y;
			m.vowel = va;
			break;
		case 0x3085:
		case 0x3086:
			m.c1	= JapaneseParser_J_Y;
			m.vowel = vu;
			break;
		case 0x3087:
		case 0x3088:
			m.c1	= JapaneseParser_J_Y;
			m.vowel = vo;
			break;
		// -- R-row: alveolar tap --
		case 0x3089:
			m.c1	= JapaneseParser_J_DX;
			m.vowel = va;
			break;
		case 0x308A:
			m.c1	    = JapaneseParser_J_DX;
			m.vowel	    = vi;
			m.yoon_base = true;
			break;
		case 0x308B:
			m.c1	= JapaneseParser_J_DX;
			m.vowel = vu;
			break;
		case 0x308C:
			m.c1	= JapaneseParser_J_DX;
			m.vowel = ve;
			break;
		case 0x308D:
			m.c1	= JapaneseParser_J_DX;
			m.vowel = vo;
			break;
		// -- W-row + particles --
		case 0x308E:
		case 0x308F:
			m.c1	= JapaneseParser_J_W;
			m.vowel = va;
			break;
		case 0x3090:
			m.c1	= JapaneseParser_J_W;
			m.vowel = vi;
			break;
		case 0x3091:
			m.c1	= JapaneseParser_J_W;
			m.vowel = ve;
			break;
		case 0x3092:
			m.vowel = vo;
			break; // particle wo
		case 0x3093:
			m.vowel = JapaneseParser_JP_SYLLABIC_N;
			break;
		case 0x3094:
			m.c1	= JapaneseParser_J_V;
			m.vowel = vu;
			break;
		case 0x3095:
			m.c1	= JapaneseParser_J_K;
			m.vowel = va;
			break;
		case 0x3096:
			m.c1	= JapaneseParser_J_K;
			m.vowel = ve;
			break;
		// iteration marks, repeat previous mora (handled in main loop)
		case 0x309D:
			m.vowel = JapaneseParser_JP_ITER;
			break;
		case 0x309E:
			m.vowel = JapaneseParser_JP_ITER_DAKU;
			break;
		// middle dot, word separator
		case 0x30FB:
			m.vowel = JapaneseParser_JP_MIDDLEDOT;
			break;
	}
	return m;
}

static bool JapaneseParser_IsHiragana(uint32_t cp) {
	return (cp >= 0x3041 && cp <= 0x3096) || cp == 0x30FC || cp == 0x309D || cp == 0x309E // iteration marks
	       || cp == 0x30FB;								      // middle dot
}

// remap は/へ to their spoken form, mark particle boundaries so vowel-length rules skip them,
// へ skips if followed by ん (not a particle)
static void JapaneseParser_NormalizeParticles(uint32_t* cps, size_t count, bool* boundary) {
	bool hadKana = false;
	for(size_t i = 0; i < count; i++) {
		uint32_t cp = cps[i];
		if(cp == 0x306F && hadKana) {
			cps[i]	    = 0x308F;
			boundary[i] = true;
		} else if(cp == 0x3078 && hadKana) {
			bool followedByN = (i + 1 < count && cps[i + 1] == 0x3093);
			if(!followedByN) {
				cps[i]	    = 0x3048;
				boundary[i] = true;
			}
		} else if(cp == 0x3092) {
			boundary[i] = true;
		} // を particle
		if(JapaneseParser_IsHiragana(cp)) hadKana = true;
	}
}

static bool JapaneseParser_IsSmallYoon(uint32_t cp) {
	return cp == 0x3083 || cp == 0x3085 || cp == 0x3087;
}

static int16_t JapaneseParser_SmallYoonVowel(uint32_t cp) {
	if(cp == 0x3083) return JapaneseParser_J_AA;
	if(cp == 0x3085) return JapaneseParser_J_UH;
	return JapaneseParser_J_AO; // 0x3087
}

// Small vowel modifiers (loanword combos: fa, ti, di, wi, tsa, etc.)
// These are the small forms: small-a/i/u/e/o (0x3041/3043/3045/3047/3049).
static bool JapaneseParser_IsSmallVowelMod(uint32_t cp) {
	return cp == 0x3041 || cp == 0x3043 || cp == 0x3045 || cp == 0x3047 || cp == 0x3049;
}

static int16_t JapaneseParser_SmallVowelModVowel(uint32_t cp) {
	if(cp == 0x3041) return JapaneseParser_J_AA;
	if(cp == 0x3043) return JapaneseParser_J_IY;
	if(cp == 0x3045) return JapaneseParser_J_UH;
	if(cp == 0x3047) return JapaneseParser_J_EH;
	return JapaneseParser_J_AO; // 0x3049
}

// voiced counterpart of a voiceless onset, dakuten voicing for iteration marks.
static uint8_t JapaneseParser_DakutenOf(uint8_t phon) {
	if(phon == JapaneseParser_J_K) return JapaneseParser_J_G;
	if(phon == JapaneseParser_J_S) return JapaneseParser_J_Z;
	if(phon == JapaneseParser_J_SH) return JapaneseParser_J_JH;
	if(phon == JapaneseParser_J_T) return JapaneseParser_J_D;
	if(phon == JapaneseParser_J_CH) return JapaneseParser_J_JH;
	if(phon == JapaneseParser_J_HH) return JapaneseParser_J_B;
	if(phon == JapaneseParser_J_F) return JapaneseParser_J_B;
	return phon;
}

// Returns the vowel quality ('a','i','u','e','o') at the end of the mora at cps[i].
// peek is cps[i+1] — needed to detect yoon compounds.
static char JapaneseParser_MoraEndVowelQuality(uint32_t cp, uint32_t peek) {
	if(JapaneseParser_IsSmallYoon(peek)) {
		JapaneseParser_Mora m = JapaneseParser_LookupMora(cp);
		if(m.yoon_base) {
			if(peek == 0x3083) return 'a';
			if(peek == 0x3085) return 'u';
			return 'o'; // 0x3087
		}
	}
	JapaneseParser_Mora m = JapaneseParser_LookupMora(cp);
	if(m.vowel == JapaneseParser_JP_INVALID || m.vowel == JapaneseParser_JP_GEMINATE || m.vowel == JapaneseParser_JP_SYLLABIC_N) return 0;
	uint8_t v = m.vowel;
	if(v == (uint8_t)JapaneseParser_J_AA) return 'a';
	if(v == (uint8_t)JapaneseParser_J_IY) return 'i';
	if(v == (uint8_t)JapaneseParser_J_UH) return 'u';
	if(v == (uint8_t)JapaneseParser_J_EH) return 'e';
	if(v == (uint8_t)JapaneseParser_J_AO) return 'o';
	return 0;
}

// true when cp is a bare hiragana vowel that lengthens a mora of quality prevQ,
// rules: same vowel repeats, ou -> o:, ei -> e:, small forms excluded as loanword modifiers
static bool JapaneseParser_IsLengtheningVowel(char prevQ, uint32_t cp) {
	if(prevQ == 0) return false;
	char q = 0;
	if(cp == 0x3042) q = 'a';
	else if(cp == 0x3044)
		q = 'i';
	else if(cp == 0x3046)
		q = 'u';
	else if(cp == 0x3048)
		q = 'e';
	else if(cp == 0x304A)
		q = 'o';
	else
		return false;
	return (prevQ == q) || (prevQ == 'o' && q == 'u') || (prevQ == 'e' && q == 'i');
}

// replaces length-marking vowels (ou, ei, aa, ii, uu, ee, oo) with the long vowel mark so the
// main loop treats them as duration extensions, skips positions marked in boundary (particle-remapped codepoints)
static void JapaneseParser_NormalizeVowelLength(uint32_t* cps, size_t count, const bool* boundary) {
	for(size_t i = 0; i + 1 < count; i++) {
		if(boundary[i]) continue;
		uint32_t peek = cps[i + 1];
		char	 q    = JapaneseParser_MoraEndVowelQuality(cps[i], peek);
		if(q == 0) continue;
		bool   yoonConsumed = JapaneseParser_IsSmallYoon(peek) && JapaneseParser_LookupMora(cps[i]).yoon_base;
		size_t nextIdx	    = yoonConsumed ? i + 2 : i + 1;
		if(nextIdx < count && !boundary[nextIdx] && JapaneseParser_IsLengtheningVowel(q, cps[nextIdx])) {
			cps[nextIdx] = 0x30FC;
		}
	}
}

typedef struct JapaneseParser_HighVowel {
	size_t	 index;
	uint32_t span;
} JapaneseParser_HighVowel;

// Running state of CodepointsToPhonemes shared by its emit helpers
typedef struct JapaneseParser_Emitter {
	PhonemeToken*		  out;
	bool			  wordStart;
	int16_t			  lastVowel;
	size_t			  firstSecondaryIdx;
	int32_t			  consAccum;
	bool			  gemClosure;
	uint8_t			  lastCons;
	int16_t			  lastVowelPhon;
	uint32_t		  span;
	JapaneseParser_HighVowel* highVowels;
} JapaneseParser_Emitter;

// consonant lengths (ms) at kMora_Speech_Rate
static int16_t JapaneseParser_ConsDurMs(const JapaneseParser_Emitter* e, uint8_t phon) {
	bool afterCons = arrlen(e->out) > 0 && (arrlast(e->out).Ctrl & (kSecondaryStress | kPrimaryStress)) == 0 && e->consAccum > 0;
	if(phon == JapaneseParser_J_DX || phon == JapaneseParser_J_W) return 30;
	if(phon == JapaneseParser_J_Y) return afterCons ? 15 : 40;
	if(phon == JapaneseParser_J_N || phon == JapaneseParser_J_NG) return 45;
	if(phon == JapaneseParser_J_M) return 55;
	if(phon == JapaneseParser_J_D) return 40;
	if(phon == JapaneseParser_J_G || phon == JapaneseParser_J_B) return 50;
	if(phon == JapaneseParser_J_T || phon == JapaneseParser_J_P || phon == JapaneseParser_J_JH) return 60;
	if(phon == JapaneseParser_J_HH || phon == JapaneseParser_J_F || phon == JapaneseParser_J_Z) return 65;
	if(phon == JapaneseParser_J_K || phon == JapaneseParser_J_S || phon == JapaneseParser_J_SH) return 75;
	if(phon == JapaneseParser_J_CH) return 95;
	return 45;
}

static void JapaneseParser_EmitCons(JapaneseParser_Emitter* e, uint8_t phon) {
	PhonemeToken tok;
	memset(&tok, 0, sizeof(tok));
	tok.Phon = (int16_t)phon;
	tok.Ctrl = kContent_Word | kJapaneseMora;
	if(e->wordStart) {
		tok.Ctrl |= kWord_Start;
		e->wordStart = false;
	}
	int16_t d = e->gemClosure ? (int16_t)80 : JapaneseParser_ConsDurMs(e, phon);
	// ts is one affricate split into T and S
	if(!e->gemClosure && phon == JapaneseParser_J_S && e->lastCons == JapaneseParser_J_T && e->consAccum > 0) {
		arrlast(e->out).UserDur = 35;
		e->consAccum		= 35;
		d			= 60;
	}
	tok.UserDur = d;
	e->consAccum += d;
	e->lastCons = phon;
	arrput(e->out, tok);
}

static void JapaneseParser_EmitVowel(JapaneseParser_Emitter* e, int16_t phon) {
	PhonemeToken tok;
	memset(&tok, 0, sizeof(tok));
	tok.Phon = phon;
	tok.Ctrl = kContent_Word | kSecondaryStress | kJapaneseMora;
	if(e->wordStart) {
		tok.Ctrl |= kWord_Start;
		e->wordStart = false;
	}
	// vowels barely shorten after long consonants, light moras (moraic nasals, vowels right after vowels) are short
	int32_t budget	   = e->consAccum + 93 - e->consAccum * 16 / 100;
	bool	afterVowel = arrlen(e->out) > 0 && (arrlast(e->out).Ctrl & (kSecondaryStress | kPrimaryStress)) != 0;
	if(phon == JapaneseParser_J_N || phon == JapaneseParser_J_M || phon == JapaneseParser_J_NG) {
		budget = 45;
	} else if(e->consAccum == 0 && afterVowel) {
		budget = 84;
	}
	int32_t dur  = budget - e->consAccum;
	tok.UserDur  = (dur < (int32_t)30) ? (int32_t)30 : dur;
	e->consAccum = 0;
	if(e->firstSecondaryIdx == (size_t)-1) e->firstSecondaryIdx = arrlenu(e->out);
	if(e->span != 0) {
		JapaneseParser_HighVowel hv = {arrlenu(e->out), e->span};
		arrput(e->highVowels, hv);
	}
	arrput(e->out, tok);
	e->lastVowel	 = phon;
	e->lastVowelPhon = phon;
}

static void JapaneseParser_EmitGeminate(JapaneseParser_Emitter* e, uint8_t phon) {
	e->gemClosure = true;
	JapaneseParser_EmitCons(e, phon);
	e->gemClosure = false;
	e->consAccum  = 0;
}

static bool JapaneseParser_IsVoiceless(uint8_t c) {
	return c == JapaneseParser_J_K || c == JapaneseParser_J_S || c == JapaneseParser_J_SH || c == JapaneseParser_J_T ||
	       c == JapaneseParser_J_CH || c == JapaneseParser_J_HH || c == JapaneseParser_J_F || c == JapaneseParser_J_P;
}

static bool JapaneseParser_IsException(uint8_t onset, uint8_t next) {
	if(onset == JapaneseParser_J_S && (next == JapaneseParser_J_S || next == JapaneseParser_J_SH)) return true;
	if(onset == JapaneseParser_J_F && (next == JapaneseParser_J_F || next == JapaneseParser_J_HH)) return true;
	if(onset == JapaneseParser_J_HH && (next == JapaneseParser_J_HH || next == JapaneseParser_J_F)) return true;
	return false;
}

// Graduated reduction, phrase-final is strongest, /u/ devoices more than /i/.
// Values in ms within a ~120ms mora budget.
static int16_t JapaneseParser_DevoiceDur(int16_t phon, bool phraseFinal) {
	if(phon == JapaneseParser_J_UH) {
		return phraseFinal ? 10 : 22; // /u/, strong reduction, weak rounding
	} else {
		return phraseFinal ? 18 : 38; // /i/, more active tongue protects voicing
	}
}

// highSpan may be shorter than cps, missing entries are 0
static PhonemeToken* JapaneseParser_CodepointsToPhonemes(const uint32_t* cps, size_t count, const bool* wordBoundary,
							 const uint32_t* highSpan, size_t highLen) {
	bool			geminate = false;
	JapaneseParser_Emitter	em;
	JapaneseParser_Emitter* e = &em;
	e->out			  = NULL;
	e->wordStart		  = true;
	e->lastVowel		  = -1;
	e->firstSecondaryIdx	  = (size_t)-1;
	e->consAccum		  = 0;
	e->gemClosure		  = false;
	e->lastCons		  = 0xFF;
	e->lastVowelPhon	  = -1;
	e->span			  = 0;
	e->highVowels		  = NULL;

	for(size_t ci = 0; ci < count; ci++) {
		uint32_t cp = cps[ci];
		if(cp == 0xFFFFFFFF) break;
		e->span = ci < highLen ? highSpan[ci] : 0;

		// Particle boundary, mark mora break for acoustic model.
		if(wordBoundary[ci]) e->wordStart = true;

		// Space or ideographic space, word boundary.
		if(cp == 0x0020 || cp == 0x3000) e->wordStart = true;

		// Long vowel mark: repeat previous vowel
		if(cp == 0x30FC) {
			if(e->lastVowel >= 0) JapaneseParser_EmitVowel(e, e->lastVowel);
			continue;
		}

		// middle dot, treat as word separator
		if(cp == 0x30FB) {
			e->wordStart = true;
			continue;
		}

		// iteration marks, repeat previous mora, dakuten variant voices the consonant
		if(cp == 0x309D || cp == 0x309E) {
			bool daku = (cp == 0x309E);
			if(e->lastVowelPhon >= 0) {
				if(e->lastCons != 0xFF) {
					JapaneseParser_EmitCons(e, daku ? JapaneseParser_DakutenOf(e->lastCons) : e->lastCons);
				}
				JapaneseParser_EmitVowel(e, e->lastVowelPhon);
			}
			continue;
		}

		JapaneseParser_Mora m = JapaneseParser_LookupMora(cp);
		if(m.vowel == JapaneseParser_JP_INVALID) continue;

		if(m.vowel == JapaneseParser_JP_GEMINATE) {
			geminate = true;
			continue;
		}

		// Syllabic N (ん): context-sensitive nasal assimilation
		if(m.vowel == JapaneseParser_JP_SYLLABIC_N) {
			if(geminate) {
				JapaneseParser_EmitGeminate(e, JapaneseParser_J_N);
				geminate = false;
			}
			uint8_t nasal = JapaneseParser_J_N;
			if(ci + 1 < count) {
				JapaneseParser_Mora nm = JapaneseParser_LookupMora(cps[ci + 1]);
				if(nm.c1 == JapaneseParser_J_B || nm.c1 == JapaneseParser_J_P || nm.c1 == JapaneseParser_J_M) nasal = JapaneseParser_J_M;
				else if(nm.c1 == JapaneseParser_J_K || nm.c1 == JapaneseParser_J_G)
					nasal = JapaneseParser_J_NG;
			}
			JapaneseParser_EmitVowel(e, (int16_t)nasal);
			continue;
		}

		// Yoon / small-vowel-modifier lookahead
		if(ci + 1 < count) {
			uint32_t next_cp = cps[ci + 1];
			if(m.yoon_base && JapaneseParser_IsSmallYoon(next_cp)) {
				int16_t yv = JapaneseParser_SmallYoonVowel(next_cp);
				ci++;
				if(geminate && m.c1 != 0xFF) {
					JapaneseParser_EmitGeminate(e, m.c1);
					geminate = false;
				}
				if(m.c1 != 0xFF) JapaneseParser_EmitCons(e, m.c1);
				if(!m.palatalized) JapaneseParser_EmitCons(e, JapaneseParser_J_Y);
				JapaneseParser_EmitVowel(e, yv);
				continue;
			}
			if(JapaneseParser_IsSmallVowelMod(next_cp)) {
				int16_t sv = JapaneseParser_SmallVowelModVowel(next_cp);
				ci++;
				if(geminate && m.c1 != 0xFF) {
					JapaneseParser_EmitGeminate(e, m.c1);
					geminate = false;
				}
				// bare u (0x3046) + small i/e/o -> w + vowel (wi, we, wo)
				if(cp == 0x3046 && sv != JapaneseParser_J_UH) {
					JapaneseParser_EmitCons(e, JapaneseParser_J_W);
					JapaneseParser_EmitVowel(e, sv);
					continue;
				}
				// bare i (0x3044) + small e -> y + e (ye)
				if(cp == 0x3044 && sv == JapaneseParser_J_EH) {
					JapaneseParser_EmitCons(e, JapaneseParser_J_Y);
					JapaneseParser_EmitVowel(e, JapaneseParser_J_EH);
					continue;
				}
				if(m.c1 != 0xFF) {
					JapaneseParser_EmitCons(e, m.c1);
					if(m.c2 != 0xFF) JapaneseParser_EmitCons(e, m.c2);
					// yoon_base + small vowel mod: insert Y glide unless palatalized
					if(m.yoon_base && !m.palatalized) JapaneseParser_EmitCons(e, JapaneseParser_J_Y);
					JapaneseParser_EmitVowel(e, sv);
					continue;
				}
				// fallback: bare vowel + same-quality small mod -> emit base
				JapaneseParser_EmitVowel(e, (int16_t)m.vowel);
				continue;
			}
		}

		// Normal mora
		if(geminate && m.c1 != 0xFF) {
			JapaneseParser_EmitGeminate(e, m.c1);
			geminate = false;
		}
		if(m.c1 != 0xFF) JapaneseParser_EmitCons(e, m.c1);
		if(m.c2 != 0xFF) JapaneseParser_EmitCons(e, m.c2);
		JapaneseParser_EmitVowel(e, (int16_t)m.vowel);
	}

	PhonemeToken* out  = e->out;
	size_t	      outN = arrlenu(out);

	// the last vowel before a pause is longer
	for(size_t j = outN; j-- > 0;) {
		int16_t ph = out[j].Phon;
		if((out[j].Ctrl & (kSecondaryStress | kPrimaryStress)) != 0 && ph != JapaneseParser_J_N && ph != JapaneseParser_J_M &&
		   ph != JapaneseParser_J_NG) {
			out[j].UserDur += 50;
			break;
		}
	}

	// Vowel devoicing, /u/ and /i/ between voiceless consonants, phrase-finally only in desu/masu.
	// /u/ reduces more than /i/, consecutive devoiced moras suppressed.
	// Spirant exception chains, s->s/sh, f->f/h, h->f/h resist. (Maekawa/CSJ)
	{
		const int64_t kVowelBit = kSecondaryStress | kPrimaryStress;

		bool prevDevoiced = false;
		for(size_t j = 0; j < outN; j++) {
			bool isVowel = (out[j].Ctrl & kVowelBit) != 0;
			if(!isVowel) continue;

			int16_t phon = out[j].Phon;
			if(phon != JapaneseParser_J_IY && phon != JapaneseParser_J_UH) {
				prevDevoiced = false;
				continue;
			}

			// Find immediate consonant before this vowel
			uint8_t onset = 0xFF;
			for(size_t jj = j; jj-- > 0;) {
				if(out[jj].Ctrl & kVowelBit) break;
				onset = (uint8_t)out[jj].Phon;
				break;
			}

			if(onset == 0xFF || !JapaneseParser_IsVoiceless(onset)) {
				prevDevoiced = false;
				continue;
			}

			// Find first consonant of next mora
			uint8_t nextCons = 0xFF;
			for(size_t jj = j + 1; jj < outN; jj++) {
				if(out[jj].Ctrl & kVowelBit) break;
				nextCons = (uint8_t)out[jj].Phon;
				break;
			}

			// a vowel straight after keeps this one voiced, only the end of the phrase has no next mora
			if(nextCons == 0xFF && j + 1 < outN) {
				prevDevoiced = false;
				continue;
			}
			bool phraseFinal = (nextCons == 0xFF);
			// a final mora keeps its voicing (and its consonant release) except the su of desu/masu
			if(phraseFinal) {
				bool politeSu = phon == JapaneseParser_J_UH && onset == JapaneseParser_J_S && j >= 3 &&
						((out[j - 2].Phon == JapaneseParser_J_EH && out[j - 3].Phon == JapaneseParser_J_D) ||
						 (out[j - 2].Phon == JapaneseParser_J_AA && out[j - 3].Phon == JapaneseParser_J_M));
				if(!politeSu) {
					prevDevoiced = false;
					continue;
				}
			} else if(!JapaneseParser_IsVoiceless(nextCons)) {
				// /u/ before a voiced consonant stays voiced but short
				if(phon == JapaneseParser_J_UH) {
					out[j].UserDur = 40;
				}
				prevDevoiced = false;
				continue;
			}
			if(!phraseFinal && JapaneseParser_IsException(onset, nextCons)) {
				prevDevoiced = false;
				continue;
			}
			if(prevDevoiced) {
				prevDevoiced = false;
				continue;
			}

			out[j].UserDur = JapaneseParser_DevoiceDur(phon, phraseFinal);
			prevDevoiced   = true;
		}
	}

	// Promote first secondary to primary (no function-word demotion for Japanese)
	if(e->firstSecondaryIdx != (size_t)-1) {
		out[e->firstSecondaryIdx].Ctrl = (out[e->firstSecondaryIdx].Ctrl & ~kSecondaryStress) | kPrimaryStress;
	}

	// one accent command per phrase, from its first high vowel to its last
	const JapaneseParser_HighVowel* hv  = e->highVowels;
	size_t				hvN = arrlenu(hv);
	for(size_t i = 0; i < hvN; i++) {
		if(i == 0 || hv[i - 1].span != hv[i].span) out[hv[i].index].Ctrl |= kPitchRise;
		if(i + 1 == hvN || hv[i + 1].span != hv[i].span) out[hv[i].index].Ctrl |= kPitchFall;
	}
	arrfree(e->highVowels);
	return out;
}

PhonemeToken* JapaneseParser_SpanToPhonemes(const char* text, size_t pos, size_t len, bool normalizeParticles) {
	const unsigned char* s = (const unsigned char*)text + pos;
	size_t		     n = len;

	// Decode entire span to codepoints, then normalize particles.
	uint32_t* cps = NULL;
	{
		size_t i = 0;
		while(i < n) {
			uint32_t cp = Helpers_Utf8Decode(s, n, &i);
			if(cp != 0xFFFFFFFF) arrput(cps, cp);
		}
	}
	size_t count = arrlenu(cps);
	// Katakana (U+30A1-U+30F6) maps 1:1 to hiragana via a fixed offset.
	for(size_t i = 0; i < count; i++) {
		if(cps[i] >= 0x30A1 && cps[i] <= 0x30F6) cps[i] -= 0x60;
	}
	bool* particleBoundary = NULL;
	for(size_t i = 0; i < count; i++) arrput(particleBoundary, false);
	if(normalizeParticles) {
		JapaneseParser_NormalizeParticles(cps, count, particleBoundary);
	}
	JapaneseParser_NormalizeVowelLength(cps, count, particleBoundary);
	PhonemeToken* out = JapaneseParser_CodepointsToPhonemes(cps, count, particleBoundary, NULL, 0);
	arrfree(cps);
	arrfree(particleBoundary);
	return out;
}

PhonemeToken* JapaneseParser_WordsToPhonemes(const char* text, size_t textLen, const JapaneseWord* words, size_t count) {
	uint32_t*	      cps      = NULL;
	bool*		      boundary = NULL;
	uint32_t*	      highSpan = NULL; // accent phrase number where pitch is high, else 0
	uint32_t*	      word     = NULL;
	bool*		      noBreak  = NULL;
	JapaneseAccentPhrase* phrases  = JapaneseAccent_Phrases(text, textLen, words, count);
	size_t		      phrase   = 0;
	int32_t		      mora     = 0;
	for(size_t wi = 0; wi < count; wi++) {
		const JapaneseWord* w = &words[wi];
		if(wi >= phrases[phrase].firstWord + phrases[phrase].wordCount) {
			phrase++;
			mora = 0;
		}
		// unknown words are spelled out, kanji without a reading stay silent
		const unsigned char* s = w->unknown ? (const unsigned char*)text + w->begin : (const unsigned char*)w->pron;
		size_t		     n = w->unknown ? w->len : arrlenu(w->pron);
		if(word) stbds_header(word)->length = 0;
		for(size_t i = 0; i < n;) {
			uint32_t cp = Helpers_Utf8Decode(s, n, &i);
			if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
			if(cp != 0xFFFFFFFF) arrput(word, cp);
		}
		size_t wordLen = arrlenu(word);
		if(wordLen == 0) continue;
		if(w->unknown) {
			if(noBreak) stbds_header(noBreak)->length = 0;
			for(size_t i = 0; i < wordLen; i++) arrput(noBreak, false);
			JapaneseParser_NormalizeVowelLength(word, wordLen, noBreak);
		}
		size_t start = arrlenu(cps);
		for(size_t i = 0; i < wordLen; i++) {
			arrput(cps, word[i]);
			arrput(boundary, false);
		}
		boundary[start] = !JapaneseTokenizer_AttachesLeft(w);

		const JapaneseAccentPhrase* p	     = &phrases[phrase];
		bool			    prePause = phrase + 1 >= arrlenu(phrases) || phrases[phrase + 1].moras == 0;
		for(size_t i = 0; i < wordLen; i++) {
			if(JapaneseAccent_StartsMora(word[i])) mora++;
			// a flat phrase before a pause sinks over its last two moras
			int32_t flatEnd = prePause ? ((p->moras - 2 < 2) ? 2 : p->moras - 2) : p->moras;
			bool	high	= p->accent == 1 ? mora == 1 : mora >= 2 && (p->accent == 0 ? mora <= flatEnd : mora <= p->accent);
			// a one mora phrase without a drop is high throughout
			if(p->moras == 1) high = true;
			arrput(highSpan, high ? (uint32_t)phrase + 1 : 0);
		}
	}
	arrfree(phrases);
	arrfree(word);
	arrfree(noBreak);
	PhonemeToken* out = JapaneseParser_CodepointsToPhonemes(cps, arrlenu(cps), boundary, highSpan, arrlenu(highSpan));
	arrfree(cps);
	arrfree(boundary);
	arrfree(highSpan);
	return out;
}

int32_t JapaneseParser_GetPhonemes(uint32_t cp, int16_t out[JapaneseParser_kMaxMoraPhonemes]) {
	int32_t		    n = 0;
	JapaneseParser_Mora m = JapaneseParser_LookupMora(cp);
	if(m.vowel == JapaneseParser_JP_INVALID) return n;

	if(m.vowel == JapaneseParser_JP_GEMINATE) {
		// In a singing context, small tsu is often treated as a glottal stop or silence.
		// But here we'll just return SIL to let the caller handle it.
		out[n++] = (int16_t)_SIL_;
		return n;
	}
	if(m.vowel == JapaneseParser_JP_SYLLABIC_N) {
		out[n++] = (int16_t)_N_;
		return n;
	}

	if(m.c1 != 0xFF) out[n++] = (int16_t)m.c1;
	if(m.c2 != 0xFF) out[n++] = (int16_t)m.c2;
	if(m.vowel != 0xFF) out[n++] = (int16_t)m.vowel;

	return n;
}
