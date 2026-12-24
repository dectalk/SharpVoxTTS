#include "../include/HeteronymResolver.h"
#include "../include/PhonemeDefs.h"
#include "../include/stb_ds.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static const uint8_t END = 255;

// The sets are words separated and surrounded by spaces
typedef struct {
	const char* Word;
	const char* Before;	  // the word before is in this set
	const char* After;	  // or the word after is in this set
	uint8_t	    Phonemes[12]; // ends at END
} Rule;

// Same role, different meaning, so only neighbours tell. First match wins, a rule with no sets is the default
static const Rule HeteronymResolver_Rules[] = {
    {"LEAD", " BLACK MOLTEN OF CONTAINS PENCIL ", " PIPE PIPES PAINT PENCIL POISONING BULLET BULLETS SHOT WEIGHT WEIGHTS FREE ", {_L_, kOpStress1, _EH_, _D_, END}},
    {"LEAD", NULL, NULL, {_L_, kOpStress1, _IY_, _D_, END}},
    {"BOW", " TAKE TAKES TOOK MAKE MADE GIVE GIVES GAVE DEEP ", " DOWN TO BEFORE OUT ", {_B_, kOpStress1, _AW_, END}},
    {"BOW", NULL, NULL, {_B_, kOpStress1, _OW_, END}},
    {"BOWS", " HE SHE ", " DOWN TO BEFORE OUT ", {_B_, kOpStress1, _AW_, _Z_, END}},
    {"BOWS", NULL, NULL, {_B_, kOpStress1, _OW_, _Z_, END}},
    {"BASS", " SEA LARGEMOUTH SMALLMOUTH STRIPED CAUGHT ", " FISH FISHING BOAT ", {_B_, kOpStress1, _AE_, _S_, END}},
    {"BASS", NULL, NULL, {_B_, kOpStress1, _EY_, _S_, END}},
};

typedef struct {
	const char*	  Word;
	EnglishWords_Role Role;
	uint8_t		  Phonemes[12]; // ends at END
} RoleSound;

static const RoleSound HeteronymResolver_RoleSounds[] = {
    {"LIVE", EnglishWords_kAdjective, {_L_, kOpStress1, _AY_, _V_, END}},
    {"LIVE", EnglishWords_kVerb, {_L_, kOpStress1, _IH_, _V_, END}},
    {"LIVES", EnglishWords_kNoun, {_L_, kOpStress1, _AY_, _V_, _Z_, END}},
    {"LIVES", EnglishWords_kVerb, {_L_, kOpStress1, _IH_, _V_, _Z_, END}},
    {"READ", EnglishWords_kPast, {_R_, kOpStress1, _EH_, _D_, END}},
    {"READ", EnglishWords_kVerb, {_R_, kOpStress1, _IY_, _D_, END}},
    {"WIND", EnglishWords_kVerb, {_W_, kOpStress1, _AY_, _N_, _D_, END}},
    {"WIND", EnglishWords_kNoun, {_W_, kOpStress1, _IH_, _N_, _D_, END}},
    {"WOUND", EnglishWords_kPast, {_W_, kOpStress1, _AW_, _N_, _D_, END}},
    {"WOUND", EnglishWords_kNoun, {_W_, kOpStress1, _UW_, _N_, _D_, END}},
    {"TEAR", EnglishWords_kNoun, {_T_, kOpStress1, _IH_, _R_, END}},
    {"TEAR", EnglishWords_kVerb, {_T_, kOpStress1, _EH_, _R_, END}},
    {"CLOSE", EnglishWords_kAdjective, {_K_, _L_, kOpStress1, _OW_, _S_, END}},
    {"CLOSE", EnglishWords_kVerb, {_K_, _L_, kOpStress1, _OW_, _Z_, END}},
    {"TEARS", EnglishWords_kVerb, {_T_, kOpStress1, _EH_, _R_, _Z_, END}},
    {"TEARS", EnglishWords_kNoun, {_T_, kOpStress1, _IH_, _R_, _Z_, END}},
    {"WINDS", EnglishWords_kVerb, {_W_, kOpStress1, _AY_, _N_, _D_, _Z_, END}},
    {"WINDS", EnglishWords_kNoun, {_W_, kOpStress1, _IH_, _N_, _D_, _Z_, END}},
    {"SOW", EnglishWords_kNoun, {_S_, kOpStress1, _AW_, END}},
    {"SOW", EnglishWords_kVerb, {_S_, kOpStress1, _OW_, END}},
    {"DOVE", EnglishWords_kPast, {_D_, kOpStress1, _OW_, _V_, END}},
    {"DOVE", EnglishWords_kNoun, {_D_, kOpStress1, _AH_, _V_, END}},
    {"MINUTE", EnglishWords_kAdjective, {_M_, _AY_, _N_, kOpStress1, _UW_, _T_, END}},
    {"MINUTE", EnglishWords_kNoun, {_M_, kOpStress1, _IH_, _N_, _AX_, _T_, END}},
    {"POLISH", EnglishWords_kAdjective, {_P_, kOpStress1, _OW_, _L_, _IH_, _SH_, END}},
    {"POLISH", EnglishWords_kVerb, {_P_, kOpStress1, _AA_, _L_, _IH_, _SH_, END}},
    {"CONTENT", EnglishWords_kAdjective, {_K_, _AX_, _N_, _T_, kOpStress1, _EH_, _N_, _T_, END}},
    {"CONTENT", EnglishWords_kNoun, {_K_, kOpStress1, _AA_, _N_, _T_, _EH_, _N_, _T_, END}},
    {"RESUME", EnglishWords_kNoun, {_R_, kOpStress1, _EH_, _Z_, _AX_, _M_, kOpStress2, _EY_, END}},
    {"RESUME", EnglishWords_kVerb, {_R_, _IX_, _Z_, kOpStress1, _UW_, _M_, END}},
    {"USED", EnglishWords_kAdjective, {_Y_, kOpStress1, _UW_, _S_, _T_, END}},
    {"USED", EnglishWords_kPast, {_Y_, kOpStress1, _UW_, _Z_, _D_, END}},
    {"USED", EnglishWords_kAuxiliary, {_Y_, kOpStress1, _UW_, _S_, _T_, END}},
};

// True when word appears as a space-separated member of set.
static bool HeteronymResolver_OneOf(const char* word, const char* set) {
	if(word == NULL || set == NULL) {
		return false;
	}
	size_t len = strlen(word);
	if(len == 0) {
		return strstr(set, "  ") != NULL;
	}
	for(const char* p = set; (p = strstr(p, word)) != NULL; p++) {
		if(p > set && p[-1] == ' ' && p[len] == ' ') {
			return true;
		}
	}
	return false;
}

static uint8_t* HeteronymResolver_Stream(const uint8_t* phonemes) {
	uint8_t* out = NULL;
	arrput(out, kOpWord);
	while(*phonemes != END) {
		arrput(out, *phonemes++);
	}
	return out;
}

// Noun or adjective against verb, covers the S form
typedef struct {
	const char* Word;
	uint8_t	    Noun[16]; // ends at END
	uint8_t	    Verb[16];
} NounVerb;

static const NounVerb HeteronymResolver_NounVerbs[] = {
    {"RECORD", {_R_, kOpStress1, _EH_, _K_, _ER_, _D_, END}, {_R_, _IX_, _K_, kOpStress1, _AO_, _R_, _D_, END}},
    {"OBJECT", {kOpStress1, _AA_, _B_, _JH_, _EH_, _K_, _T_, END}, {_AX_, _B_, _JH_, kOpStress1, _EH_, _K_, _T_, END}},
    {"SUBJECT", {_S_, kOpStress1, _AH_, _B_, _JH_, _IX_, _K_, _T_, END}, {_S_, _AX_, _B_, _JH_, kOpStress1, _EH_, _K_, _T_, END}},
    {"PROJECT", {_P_, _R_, kOpStress1, _AA_, _JH_, _EH_, _K_, _T_, END}, {_P_, _R_, _AX_, _JH_, kOpStress1, _EH_, _K_, _T_, END}},
    {"PRESENT", {_P_, _R_, kOpStress1, _EH_, _Z_, _AX_, _N_, _T_, END}, {_P_, _R_, _IX_, _Z_, kOpStress1, _EH_, _N_, _T_, END}},
    {"PRODUCE", {_P_, _R_, kOpStress1, _OW_, _D_, _UW_, _S_, END}, {_P_, _R_, _AX_, _D_, kOpStress1, _UW_, _S_, END}},
    {"PERMIT", {_P_, kOpStress1, _ER_, _M_, _IX_, _T_, END}, {_P_, _ER_, _M_, kOpStress1, _IH_, _T_, END}},
    {"PERFECT", {_P_, kOpStress1, _ER_, _F_, _IX_, _K_, _T_, END}, {_P_, _ER_, _F_, kOpStress1, _EH_, _K_, _T_, END}},
    {"USE", {_Y_, kOpStress1, _UW_, _S_, END}, {_Y_, kOpStress1, _UW_, _Z_, END}},
    {"EXCUSE", {_IX_, _K_, _S_, _K_, _Y_, kOpStress1, _UW_, _S_, END}, {_IX_, _K_, _S_, _K_, _Y_, kOpStress1, _UW_, _Z_, END}},
    {"ABUSE", {_AX_, _B_, _Y_, kOpStress1, _UW_, _S_, END}, {_AX_, _B_, _Y_, kOpStress1, _UW_, _Z_, END}},
    {"REFUSE", {_R_, kOpStress1, _EH_, _F_, _Y_, _UW_, _S_, END}, {_R_, _IX_, _F_, _Y_, kOpStress1, _UW_, _Z_, END}},
    {"CONDUCT", {_K_, kOpStress1, _AA_, _N_, _D_, _AX_, _K_, _T_, END}, {_K_, _AX_, _N_, _D_, kOpStress1, _AH_, _K_, _T_, END}},
    {"CONTRACT", {_K_, kOpStress1, _AA_, _N_, _T_, _R_, kOpStress2, _AE_, _K_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, kOpStress1, _AE_, _K_, _T_, END}},
    {"CONTRAST", {_K_, kOpStress1, _AA_, _N_, _T_, _R_, _AE_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, kOpStress1, _AE_, _S_, _T_, END}},
    {"CONFLICT", {_K_, kOpStress1, _AA_, _N_, _F_, _L_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _F_, _L_, kOpStress1, _IH_, _K_, _T_, END}},
    {"CONTEST", {_K_, kOpStress1, _AA_, _N_, _T_, _EH_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, kOpStress1, _EH_, _S_, _T_, END}},
    {"CONVERT", {_K_, kOpStress1, _AA_, _N_, _V_, _ER_, _T_, END}, {_K_, _AX_, _N_, _V_, kOpStress1, _ER_, _T_, END}},
    {"CONVICT", {_K_, kOpStress1, _AA_, _N_, _V_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _V_, kOpStress1, _IH_, _K_, _T_, END}},
    {"SUSPECT", {_S_, kOpStress1, _AH_, _S_, _P_, _EH_, _K_, _T_, END}, {_S_, _AX_, _S_, _P_, kOpStress1, _EH_, _K_, _T_, END}},
    {"INCREASE", {kOpStress1, _IH_, _N_, _K_, _R_, kOpStress2, _IY_, _S_, END}, {_IX_, _N_, _K_, _R_, kOpStress1, _IY_, _S_, END}},
    {"DECREASE", {_D_, kOpStress1, _IY_, _K_, _R_, kOpStress2, _IY_, _S_, END}, {_D_, _IX_, _K_, _R_, kOpStress1, _IY_, _S_, END}},
    {"INSULT", {kOpStress1, _IH_, _N_, _S_, _AX_, _L_, _T_, END}, {_IX_, _N_, _S_, kOpStress1, _AH_, _L_, _T_, END}},
    {"REBEL", {_R_, kOpStress1, _EH_, _B_, _AX_, _L_, END}, {_R_, _IX_, _B_, kOpStress1, _EH_, _L_, END}},
    {"REJECT", {_R_, kOpStress1, _IY_, _JH_, _EH_, _K_, _T_, END}, {_R_, _IX_, _JH_, kOpStress1, _EH_, _K_, _T_, END}},
    {"EXTRACT", {kOpStress1, _EH_, _K_, _S_, _T_, _R_, kOpStress2, _AE_, _K_, _T_, END}, {_IX_, _K_, _S_, _T_, _R_, kOpStress1, _AE_, _K_, _T_, END}},
    {"IMPORT", {kOpStress1, _IH_, _M_, _P_, _AO_, _R_, _T_, END}, {_IX_, _M_, _P_, kOpStress1, _AO_, _R_, _T_, END}},
    {"EXPORT", {kOpStress1, _EH_, _K_, _S_, _P_, _AO_, _R_, _T_, END}, {_IX_, _K_, _S_, _P_, kOpStress1, _AO_, _R_, _T_, END}},
    {"PROGRESS", {_P_, _R_, kOpStress1, _AA_, _G_, _R_, kOpStress2, _EH_, _S_, END}, {_P_, _R_, _AX_, _G_, _R_, kOpStress1, _EH_, _S_, END}},
    {"PROTEST", {_P_, _R_, kOpStress1, _OW_, _T_, kOpStress2, _EH_, _S_, _T_, END}, {_P_, _R_, _AX_, _T_, kOpStress1, _EH_, _S_, _T_, END}},
    {"TRANSFER", {_T_, _R_, kOpStress1, _AE_, _N_, _S_, _F_, _ER_, END}, {_T_, _R_, _AE_, _N_, _S_, _F_, kOpStress1, _ER_, END}},
    {"TRANSPORT", {_T_, _R_, kOpStress1, _AE_, _N_, _S_, _P_, _AO_, _R_, _T_, END}, {_T_, _R_, _AE_, _N_, _S_, _P_, kOpStress1, _AO_, _R_, _T_, END}},
    {"DESERT", {_D_, kOpStress1, _EH_, _Z_, _ER_, _T_, END}, {_D_, _IX_, _Z_, kOpStress1, _ER_, _T_, END}},
    {"ATTRIBUTE", {kOpStress1, _AE_, _T_, _R_, _AX_, _B_, _Y_, kOpStress2, _UW_, _T_, END}, {_AX_, _T_, _R_, kOpStress1, _IH_, _B_, _Y_, _UW_, _T_, END}},
    {"SEPARATE", {_S_, kOpStress1, _EH_, _P_, _ER_, _AX_, _T_, END}, {_S_, kOpStress1, _EH_, _P_, _ER_, kOpStress2, _EY_, _T_, END}},
    {"ESTIMATE", {kOpStress1, _EH_, _S_, _T_, _AX_, _M_, _AX_, _T_, END}, {kOpStress1, _EH_, _S_, _T_, _AX_, _M_, kOpStress2, _EY_, _T_, END}},
    {"MODERATE", {_M_, kOpStress1, _AA_, _D_, _ER_, _AX_, _T_, END}, {_M_, kOpStress1, _AA_, _D_, _ER_, kOpStress2, _EY_, _T_, END}},
    {"ALTERNATE", {kOpStress1, _AO_, _L_, _T_, _ER_, _N_, _AX_, _T_, END}, {kOpStress1, _AO_, _L_, _T_, _ER_, _N_, kOpStress2, _EY_, _T_, END}},
    {"DUPLICATE", {_D_, kOpStress1, _UW_, _P_, _L_, _AX_, _K_, _AX_, _T_, END}, {_D_, kOpStress1, _UW_, _P_, _L_, _AX_, _K_, kOpStress2, _EY_, _T_, END}},
    {"GRADUATE", {_G_, _R_, kOpStress1, _AE_, _JH_, _AX_, _W_, _AX_, _T_, END}, {_G_, _R_, kOpStress1, _AE_, _JH_, _AX_, _W_, kOpStress2, _EY_, _T_, END}},
    {"DELIBERATE", {_D_, _IX_, _L_, kOpStress1, _IH_, _B_, _ER_, _AX_, _T_, END}, {_D_, _IX_, _L_, kOpStress1, _IH_, _B_, _ER_, kOpStress2, _EY_, _T_, END}},
    {"ELABORATE", {_IX_, _L_, kOpStress1, _AE_, _B_, _R_, _AX_, _T_, END}, {_IX_, _L_, kOpStress1, _AE_, _B_, _ER_, kOpStress2, _EY_, _T_, END}},
    {"APPROPRIATE", {_AX_, _P_, _R_, kOpStress1, _OW_, _P_, _R_, _IY_, _AX_, _T_, END}, {_AX_, _P_, _R_, kOpStress1, _OW_, _P_, _R_, _IY_, kOpStress2, _EY_, _T_, END}},
    {"ASSOCIATE", {_AX_, _S_, kOpStress1, _OW_, _S_, _IY_, _AX_, _T_, END}, {_AX_, _S_, kOpStress1, _OW_, _S_, _IY_, kOpStress2, _EY_, _T_, END}},
    {"ADVOCATE", {kOpStress1, _AE_, _D_, _V_, _AX_, _K_, _AX_, _T_, END}, {kOpStress1, _AE_, _D_, _V_, _AX_, _K_, kOpStress2, _EY_, _T_, END}},
    {"DELEGATE", {_D_, kOpStress1, _EH_, _L_, _AX_, _G_, _AX_, _T_, END}, {_D_, kOpStress1, _EH_, _L_, _AX_, _G_, kOpStress2, _EY_, _T_, END}},
};

static uint8_t* HeteronymResolver_NounVerbStream(const uint8_t* base, bool plural) {
	uint8_t* out = HeteronymResolver_Stream(base);
	if(plural) {
		uint8_t last	 = arrlast(out);
		bool	sibilant = last == _S_ || last == _Z_;
		if(sibilant) {
			arrput(out, _IX_);
		}
		arrput(out, (!sibilant && (last == _T_ || last == _K_ || last == _P_)) ? _S_ : _Z_);
	}
	return out;
}

uint8_t* HeteronymResolver_Resolve(const char* const* words, size_t wordCount, int32_t index, EnglishWords_Role role) {
	if(words == NULL || index < 0 || (size_t)index >= wordCount) {
		return NULL;
	}
	const char* word = words[index];
	if(word == NULL) {
		return NULL;
	}
	const char* prev = index > 0 ? words[index - 1] : NULL;
	const char* next = (size_t)index + 1 < wordCount ? words[index + 1] : NULL;

	for(size_t i = 0; i < sizeof(HeteronymResolver_RoleSounds) / sizeof(HeteronymResolver_RoleSounds[0]); i++) {
		const RoleSound* rs = &HeteronymResolver_RoleSounds[i];
		if(rs->Role == role && strcmp(word, rs->Word) == 0) {
			return HeteronymResolver_Stream(rs->Phonemes);
		}
	}

	for(size_t i = 0; i < sizeof(HeteronymResolver_Rules) / sizeof(HeteronymResolver_Rules[0]); i++) {
		const Rule* rule = &HeteronymResolver_Rules[i];
		if(strcmp(word, rule->Word) != 0) {
			continue;
		}
		bool isDefault = rule->Before == NULL && rule->After == NULL;
		if(isDefault || HeteronymResolver_OneOf(prev, rule->Before) || HeteronymResolver_OneOf(next, rule->After)) {
			return HeteronymResolver_Stream(rule->Phonemes);
		}
	}

	size_t wordLen = strlen(word);
	bool   plural  = wordLen > 1 && word[wordLen - 1] == 'S';
	for(size_t i = 0; i < sizeof(HeteronymResolver_NounVerbs) / sizeof(HeteronymResolver_NounVerbs[0]); i++) {
		const NounVerb* nv = &HeteronymResolver_NounVerbs[i];
		bool		pl = plural && strlen(nv->Word) == wordLen - 1 && memcmp(word, nv->Word, wordLen - 1) == 0;
		if(pl || strcmp(word, nv->Word) == 0) {
			return HeteronymResolver_NounVerbStream(role == EnglishWords_kVerb ? nv->Verb : nv->Noun, pl);
		}
	}
	return NULL;
}
