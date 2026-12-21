#include "../include/JapaneseAccent.h"
#include "../include/Helpers.h"
#include "../include/stb_ds.h"

#include <stdlib.h>
#include <string.h>

// word classes by NAIST-jdic pos-id.def
static bool JapaneseAccent_Between(uint16_t pos, int lo, int hi) {
	return pos >= lo && pos <= hi;
}
static bool JapaneseAccent_IsSymbol(uint16_t p) {
	return JapaneseAccent_Between(p, 3, 9);
}
static bool JapaneseAccent_IsAdjective(uint16_t p) {
	return JapaneseAccent_Between(p, 10, 12);
}
static bool JapaneseAccent_IsParticle(uint16_t p) {
	return JapaneseAccent_Between(p, 13, 24);
}
static bool JapaneseAccent_IsAuxiliary(uint16_t p) {
	return p == 25;
}
static bool JapaneseAccent_IsPrefix(uint16_t p) {
	return JapaneseAccent_Between(p, 27, 30);
}
static bool JapaneseAccent_IsVerb(uint16_t p) {
	return JapaneseAccent_Between(p, 31, 33);
}
static bool JapaneseAccent_IsNoun(uint16_t p) {
	return JapaneseAccent_Between(p, 36, 67);
}
static bool JapaneseAccent_IsSuffix(uint16_t p) {
	return p == 11 || p == 32 || JapaneseAccent_Between(p, 50, 58);
}
// adverb, conjunction, adnominal
static bool JapaneseAccent_StandsAlone(uint16_t p) {
	return p == 34 || p == 35 || p == 26 || p == 68;
}
#define JapaneseAccent_kConjunctiveParticle ((uint16_t)18)
#define JapaneseAccent_kAdjectiveDependent ((uint16_t)12)
#define JapaneseAccent_kVerbDependent ((uint16_t)33)
#define JapaneseAccent_kVerbalNoun ((uint16_t)36)
#define JapaneseAccent_kAdjectivalNoun ((uint16_t)40)
#define JapaneseAccent_kSurname ((uint16_t)43)
#define JapaneseAccent_kGivenName ((uint16_t)44)
#define JapaneseAccent_kAdverbialNoun ((uint16_t)67)

static const char* JapaneseAccent_ClassName(uint16_t p) {
	if(JapaneseAccent_IsNoun(p)) return "\xE5\x90\x8D\xE8\xA9\x9E";			 // noun
	if(JapaneseAccent_IsVerb(p)) return "\xE5\x8B\x95\xE8\xA9\x9E";			 // verb
	if(JapaneseAccent_IsAdjective(p)) return "\xE5\xBD\xA2\xE5\xAE\xB9\xE8\xA9\x9E"; // adjective
	if(JapaneseAccent_IsAuxiliary(p)) return "\xE5\x8A\xA9\xE5\x8B\x95\xE8\xA9\x9E"; // auxiliary verb
	if(JapaneseAccent_IsParticle(p)) return "\xE5\x8A\xA9\xE8\xA9\x9E";		 // particle
	return "";
}

static bool JapaneseAccent_IsContinuative(const JapaneseWord* w) {
	return strncmp(w->form, "\xE9\x80\xA3\xE7\x94\xA8", 6) == 0;
}

// Rules 1 to 18 of njd_set_accent_phrase, later rules win.
static bool JapaneseAccent_Joins(const char* text, const JapaneseWord* prev, const JapaneseWord* w) {
	const uint16_t a = prev->pos, b = w->pos;
	if(w->compoundUnit) return false;

	bool join = true;
	if(JapaneseAccent_IsAdjective(a) && JapaneseAccent_IsNoun(b)) join = false;
	if(a == JapaneseAccent_kAdjectivalNoun && JapaneseAccent_IsNoun(b)) join = false;
	if(JapaneseAccent_IsVerb(a) && (JapaneseAccent_IsAdjective(b) || JapaneseAccent_IsNoun(b))) join = false;
	if(JapaneseAccent_StandsAlone(a) || JapaneseAccent_StandsAlone(b)) join = false;
	if(a == JapaneseAccent_kAdverbialNoun || b == JapaneseAccent_kAdverbialNoun) join = false;
	if(JapaneseAccent_IsAuxiliary(b) || JapaneseAccent_IsParticle(b)) join = true;
	if((JapaneseAccent_IsAuxiliary(a) || JapaneseAccent_IsParticle(a)) && !JapaneseAccent_IsAuxiliary(b) && !JapaneseAccent_IsParticle(b)) join = false;
	if(JapaneseAccent_IsSuffix(a) && JapaneseAccent_IsNoun(b)) join = false;
	if(b == JapaneseAccent_kAdjectiveDependent) {
		if((JapaneseAccent_IsVerb(a) || JapaneseAccent_IsAdjective(a)) && JapaneseAccent_IsContinuative(prev)) join = true;
		if(a == JapaneseAccent_kConjunctiveParticle) {
			const char* s = text + prev->begin;
			if(prev->len == 3 && (memcmp(s, "\xE3\x81\xA6", 3) == 0 || memcmp(s, "\xE3\x81\xA7", 3) == 0)) join = true; // te, de
		}
	}
	if(b == JapaneseAccent_kVerbDependent && ((JapaneseAccent_IsVerb(a) && JapaneseAccent_IsContinuative(prev)) || a == JapaneseAccent_kVerbalNoun)) join = true;
	if(JapaneseAccent_IsNoun(a) && (JapaneseAccent_IsVerb(b) || JapaneseAccent_IsAdjective(b) || b == JapaneseAccent_kAdjectivalNoun)) join = false;
	if(JapaneseAccent_IsSymbol(a) || JapaneseAccent_IsSymbol(b)) join = false;
	if(JapaneseAccent_IsPrefix(b)) join = false;
	if(a == JapaneseAccent_kSurname && JapaneseAccent_IsNoun(b)) join = false;
	if(JapaneseAccent_IsNoun(a) && b == JapaneseAccent_kGivenName) join = false;
	if(JapaneseAccent_IsSuffix(b)) join = true;
	return join;
}

// The rule that applies after a word of this class, "class%rule@add" parts separated by slashes.
// Sets the rule to its span in rules, or to "*".
static void JapaneseAccent_PickRule(const char* rules, const char* prevClass, int32_t* add, const char** rule, size_t* ruleLen) {
	*add = 0;
	for(const char* p = rules; *p != 0;) {
		const char* end	    = strchr(p, '/');
		const char* part    = p;
		size_t	    partLen = end != NULL ? (size_t)(end - p) : strlen(p);
		p		    = end != NULL ? end + 1 : p + partLen;
		const char* percent = (const char*)memchr(part, '%', partLen);
		if(percent != NULL) {
			// a class longer than the buffer can't occur in the short class names
			char   cls[64];
			size_t clsLen = (size_t)(percent - part);
			if(clsLen >= sizeof(cls)) continue;
			memcpy(cls, part, clsLen);
			cls[clsLen] = 0;
			if(strstr(prevClass, cls) == NULL) continue;
			partLen -= clsLen + 1;
			part = percent + 1;
		}
		const char* at = (const char*)memchr(part, '@', partLen);
		if(at != NULL) {
			char   num[32];
			size_t numLen = partLen - (size_t)(at - part) - 1;
			if(numLen >= sizeof(num)) numLen = sizeof(num) - 1;
			memcpy(num, at + 1, numLen);
			num[numLen] = 0;
			*add	    = atoi(num);
			partLen	    = (size_t)(at - part);
		}
		*rule	 = part;
		*ruleLen = partLen;
		return;
	}
	*rule	 = "*";
	*ruleLen = 1;
}

static bool JapaneseAccent_RuleIs(const char* rule, size_t len, const char* name) {
	return len == strlen(name) && memcmp(rule, name, len) == 0;
}

bool JapaneseAccent_StartsMora(uint32_t cp) {
	if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
	bool small = cp == 0x3041 || cp == 0x3043 || cp == 0x3045 || cp == 0x3047 || cp == 0x3049 ||
		     cp == 0x3083 || cp == 0x3085 || cp == 0x3087 || cp == 0x308E;
	return !small && ((cp >= 0x3041 && cp <= 0x3096) || cp == 0x30FC);
}

int32_t JapaneseAccent_CountMoras(const char* kana, size_t len) {
	const unsigned char* s	   = (const unsigned char*)kana;
	int32_t		     moras = 0;
	for(size_t i = 0; i < len;) {
		if(JapaneseAccent_StartsMora(Helpers_Utf8Decode(s, len, &i))) moras++;
	}
	return moras;
}

JapaneseAccentPhrase* JapaneseAccent_Phrases(const char* text, size_t textLen, const JapaneseWord* words, size_t count) {
	JapaneseAccentPhrase* out = NULL;
	for(size_t i = 0; i < count; i++) {
		const JapaneseWord* w = &words[i];
		// an unknown word is counted from its spelling, clamped to the text like a substring
		size_t	spell  = w->begin < textLen ? textLen - w->begin : 0;
		int32_t moras  = w->unknown ? JapaneseAccent_CountMoras(text + w->begin, w->len < spell ? w->len : spell)
					    : JapaneseAccent_CountMoras(w->pron, arrlenu(w->pron));
		int32_t accent = w->accent == 255 ? 0 : w->accent;
		if(i == 0 || !JapaneseAccent_Joins(text, &words[i - 1], w)) {
			JapaneseAccentPhrase np;
			np.firstWord = (uint32_t)i;
			np.wordCount = 1;
			np.moras     = moras;
			np.accent    = accent;
			arrput(out, np);
			continue;
		}

		JapaneseAccentPhrase* p = &arrlast(out);
		int32_t		      add;
		const char*	      rule;
		size_t		      ruleLen;
		JapaneseAccent_PickRule(w->rule, JapaneseAccent_ClassName(words[i - 1].pos), &add, &rule, &ruleLen);
		if(JapaneseAccent_RuleIs(rule, ruleLen, "F2")) {
			if(p->accent == 0) p->accent = p->moras + add;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "F3")) {
			if(p->accent != 0) p->accent = p->moras + add;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "F4")) {
			p->accent = p->moras + add;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "F5") || JapaneseAccent_RuleIs(rule, ruleLen, "C4") || JapaneseAccent_RuleIs(rule, ruleLen, "P6")) {
			p->accent = 0;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "C1")) {
			p->accent = p->moras + accent;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "C2")) {
			p->accent = p->moras + 1;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "C3")) {
			p->accent = p->moras;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "P1")) {
			p->accent = accent == 0 ? 0 : p->moras + accent;
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "P2")) {
			p->accent = p->moras + (accent == 0 ? 1 : accent);
		} else if(JapaneseAccent_RuleIs(rule, ruleLen, "P14")) {
			if(accent != 0) p->accent = p->moras + accent;
		}
		p->moras += moras;
		p->wordCount++;
	}
	return out;
}
