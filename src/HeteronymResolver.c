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
	const char* Unless;	  // but not if the word two back is in this set
	uint8_t	    Phonemes[12]; // ends at END
} Rule;

// First match wins, a rule with no sets is the default and closes the word
static const Rule HeteronymResolver_Rules[] = {
    {"LIVE", " GO GOES WENT STREAM STREAMED BROADCAST AIRED A THE ", " MUSIC CONCERT SHOW PERFORMANCE WIRE WIRES AMMUNITION AMMO BAIT ROUND FIRE BROADCAST EVENT GAME GAMES STREAM STREAMS STREAMING TV ", NULL, {_L_, kOpStress1, _AY_, _V_, END}},
    {"LIVE", NULL, NULL, NULL, {_L_, kOpStress1, _IH_, _V_, END}},
    {"LIVES", " THEIR OUR YOUR THE MANY SAVE SAVED LOST NINE ", NULL, NULL, {_L_, kOpStress1, _AY_, _V_, _Z_, END}},
    {"LIVES", " HE SHE IT WHO ", " IN AT ON NEAR ALONE HERE THERE WITH ", NULL, {_L_, kOpStress1, _IH_, _V_, _Z_, END}},
    {"LIVES", NULL, NULL, NULL, {_L_, kOpStress1, _AY_, _V_, _Z_, END}},
    {"READ", " HE SHE IT WAS WERE BEEN IS ARE WIDELY WELL ", " YESTERDAY ", " DOES DID DIDN'T DOESN'T WILL CAN COULD SHOULD WOULD MUST MAY MIGHT LET HELP HELPED MAKE ", {_R_, kOpStress1, _EH_, _D_, END}},
    {"READ", " HAD HAVE HAS ALREADY JUST NEVER I'VE YOU'VE WE'VE THEY'VE WHO'VE ", NULL, NULL, {_R_, kOpStress1, _EH_, _D_, END}},
    {"READ", NULL, NULL, NULL, {_R_, kOpStress1, _IY_, _D_, END}},
    {"LEAD", " BLACK MOLTEN OF CONTAINS PENCIL ", " PIPE PIPES PAINT PENCIL POISONING BULLET BULLETS SHOT WEIGHT WEIGHTS FREE ", NULL, {_L_, kOpStress1, _EH_, _D_, END}},
    {"LEAD", NULL, NULL, NULL, {_L_, kOpStress1, _IY_, _D_, END}},
    {"WIND", " TO WILL CAN COULD WOULD LET LETS ", " UP DOWN BACK THROUGH AROUND ", NULL, {_W_, kOpStress1, _AY_, _N_, _D_, END}},
    {"WIND", NULL, NULL, NULL, {_W_, kOpStress1, _IH_, _N_, _D_, END}},
    {"WOUND", NULL, " UP DOWN BACK AROUND THROUGH ", NULL, {_W_, kOpStress1, _AW_, _N_, _D_, END}},
    {"WOUND", NULL, NULL, NULL, {_W_, kOpStress1, _UW_, _N_, _D_, END}},
    {"TEAR", " A THE ONE MY HER HIS YOUR EACH EVERY SINGLE ", " DUCT DUCTS DROP DROPS GAS JERKER STAINED ", NULL, {_T_, kOpStress1, _IH_, _R_, END}},
    {"TEAR", NULL, NULL, NULL, {_T_, kOpStress1, _EH_, _R_, END}},
    {"BOW", " TAKE TAKES TOOK MAKE MADE GIVE GIVES GAVE DEEP ", " DOWN TO BEFORE OUT ", NULL, {_B_, kOpStress1, _AW_, END}},
    {"BOW", NULL, NULL, NULL, {_B_, kOpStress1, _OW_, END}},
    {"CLOSE", " VERY TOO SO QUITE FAIRLY PRETTY REALLY THAT THIS COME STAY REMAIN REMAINS IS WAS ARE WERE BE A IT'S GET GETS CAME GETTING STAYING ", " TO BY ENOUGH CALL FRIEND FRIENDS CONTACT SHAVE QUARTERS TOGETHER ", NULL, {_K_, _L_, kOpStress1, _OW_, _S_, END}},
    {"CLOSE", NULL, NULL, NULL, {_K_, _L_, kOpStress1, _OW_, _Z_, END}},
    {"TEARS", " HE SHE IT WHO ", " UP APART ", NULL, {_T_, kOpStress1, _EH_, _R_, _Z_, END}},
    {"TEARS", NULL, NULL, NULL, {_T_, kOpStress1, _IH_, _R_, _Z_, END}},
    {"WINDS", " HE SHE IT ROAD RIVER PATH TRAIL STREAM ", NULL, NULL, {_W_, kOpStress1, _AY_, _N_, _D_, _Z_, END}},
    {"WINDS", NULL, NULL, NULL, {_W_, kOpStress1, _IH_, _N_, _D_, _Z_, END}},
    {"BOWS", " HE SHE ", " DOWN TO BEFORE OUT ", NULL, {_B_, kOpStress1, _AW_, _Z_, END}},
    {"BOWS", NULL, NULL, NULL, {_B_, kOpStress1, _OW_, _Z_, END}},
    {"SOW", " A THE OLD ", NULL, NULL, {_S_, kOpStress1, _AW_, END}},
    {"SOW", NULL, NULL, NULL, {_S_, kOpStress1, _OW_, END}},
    {"DOVE", " HE SHE THEY WE I IT ", " INTO UNDER DOWN HEADFIRST ", NULL, {_D_, kOpStress1, _OW_, _V_, END}},
    {"DOVE", NULL, NULL, NULL, {_D_, kOpStress1, _AH_, _V_, END}},
    {"BASS", " SEA LARGEMOUTH SMALLMOUTH STRIPED CAUGHT ", " FISH FISHING BOAT ", NULL, {_B_, kOpStress1, _AE_, _S_, END}},
    {"BASS", NULL, NULL, NULL, {_B_, kOpStress1, _EY_, _S_, END}},
    {"MINUTE", " VERY SO TOO ", " DETAIL DETAILS AMOUNT AMOUNTS QUANTITIES TRACES PARTICLES ", NULL, {_M_, _AY_, _N_, kOpStress1, _UW_, _T_, END}},
    {"MINUTE", NULL, NULL, NULL, {_M_, kOpStress1, _IH_, _N_, _AX_, _T_, END}},
    {"POLISH", NULL, " LANGUAGE PEOPLE ARMY GOVERNMENT FOOD BORDER SAUSAGE ", NULL, {_P_, kOpStress1, _OW_, _L_, _IH_, _SH_, END}},
    {"POLISH", NULL, NULL, NULL, {_P_, kOpStress1, _AA_, _L_, _IH_, _SH_, END}},
    {"CONTENT", " IS WAS ARE WERE BE AM FEEL FELT QUITE PERFECTLY ", NULL, NULL, {_K_, _AX_, _N_, _T_, kOpStress1, _EH_, _N_, _T_, END}},
    {"CONTENT", NULL, NULL, NULL, {_K_, kOpStress1, _AA_, _N_, _T_, _EH_, _N_, _T_, END}},
    {"RESUME", " A MY YOUR HIS HER THE ", NULL, NULL, {_R_, kOpStress1, _EH_, _Z_, _AX_, _M_, kOpStress2, _EY_, END}},
    {"RESUME", NULL, NULL, NULL, {_R_, _IX_, _Z_, kOpStress1, _UW_, _M_, END}},
    {"USED", " IS ARE WAS WERE BE BEEN BEING ", NULL, NULL, {_Y_, kOpStress1, _UW_, _Z_, _D_, END}},
    {"USED", " GET GETS GOT GETTING GROWN ", NULL, NULL, {_Y_, kOpStress1, _UW_, _S_, _T_, END}},
    {"USED", NULL, NULL, NULL, {_Y_, kOpStress1, _UW_, _Z_, _D_, END}},
};

static const uint8_t HeteronymResolver_UsedTo[] = {_Y_, kOpStress1, _UW_, _S_, _T_, END};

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

// Noun or adjective against verb. These share one set of cues and cover the S form.
typedef struct {
	const char* Word;
	uint8_t	    Noun[16]; // ends at END
	uint8_t	    Verb[16];
	bool	    DefaultVerb;
} NounVerb;

static const NounVerb HeteronymResolver_NounVerbs[] = {
    {"RECORD", {_R_, kOpStress1, _EH_, _K_, _ER_, _D_, END}, {_R_, _IX_, _K_, kOpStress1, _AO_, _R_, _D_, END}, false},
    {"OBJECT", {kOpStress1, _AA_, _B_, _JH_, _EH_, _K_, _T_, END}, {_AX_, _B_, _JH_, kOpStress1, _EH_, _K_, _T_, END}, false},
    {"SUBJECT", {_S_, kOpStress1, _AH_, _B_, _JH_, _IX_, _K_, _T_, END}, {_S_, _AX_, _B_, _JH_, kOpStress1, _EH_, _K_, _T_, END}, false},
    {"PROJECT", {_P_, _R_, kOpStress1, _AA_, _JH_, _EH_, _K_, _T_, END}, {_P_, _R_, _AX_, _JH_, kOpStress1, _EH_, _K_, _T_, END}, false},
    {"PRESENT", {_P_, _R_, kOpStress1, _EH_, _Z_, _AX_, _N_, _T_, END}, {_P_, _R_, _IX_, _Z_, kOpStress1, _EH_, _N_, _T_, END}, false},
    {"PRODUCE", {_P_, _R_, kOpStress1, _OW_, _D_, _UW_, _S_, END}, {_P_, _R_, _AX_, _D_, kOpStress1, _UW_, _S_, END}, true},
    {"PERMIT", {_P_, kOpStress1, _ER_, _M_, _IX_, _T_, END}, {_P_, _ER_, _M_, kOpStress1, _IH_, _T_, END}, true},
    {"PERFECT", {_P_, kOpStress1, _ER_, _F_, _IX_, _K_, _T_, END}, {_P_, _ER_, _F_, kOpStress1, _EH_, _K_, _T_, END}, false},
    {"USE", {_Y_, kOpStress1, _UW_, _S_, END}, {_Y_, kOpStress1, _UW_, _Z_, END}, true},
    {"EXCUSE", {_IX_, _K_, _S_, _K_, _Y_, kOpStress1, _UW_, _S_, END}, {_IX_, _K_, _S_, _K_, _Y_, kOpStress1, _UW_, _Z_, END}, true},
    {"ABUSE", {_AX_, _B_, _Y_, kOpStress1, _UW_, _S_, END}, {_AX_, _B_, _Y_, kOpStress1, _UW_, _Z_, END}, false},
    {"REFUSE", {_R_, kOpStress1, _EH_, _F_, _Y_, _UW_, _S_, END}, {_R_, _IX_, _F_, _Y_, kOpStress1, _UW_, _Z_, END}, true},
    {"CONDUCT", {_K_, kOpStress1, _AA_, _N_, _D_, _AX_, _K_, _T_, END}, {_K_, _AX_, _N_, _D_, kOpStress1, _AH_, _K_, _T_, END}, true},
    {"CONTRACT", {_K_, kOpStress1, _AA_, _N_, _T_, _R_, kOpStress2, _AE_, _K_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, kOpStress1, _AE_, _K_, _T_, END}, false},
    {"CONTRAST", {_K_, kOpStress1, _AA_, _N_, _T_, _R_, _AE_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, kOpStress1, _AE_, _S_, _T_, END}, false},
    {"CONFLICT", {_K_, kOpStress1, _AA_, _N_, _F_, _L_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _F_, _L_, kOpStress1, _IH_, _K_, _T_, END}, false},
    {"CONTEST", {_K_, kOpStress1, _AA_, _N_, _T_, _EH_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, kOpStress1, _EH_, _S_, _T_, END}, false},
    {"CONVERT", {_K_, kOpStress1, _AA_, _N_, _V_, _ER_, _T_, END}, {_K_, _AX_, _N_, _V_, kOpStress1, _ER_, _T_, END}, true},
    {"CONVICT", {_K_, kOpStress1, _AA_, _N_, _V_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _V_, kOpStress1, _IH_, _K_, _T_, END}, true},
    {"SUSPECT", {_S_, kOpStress1, _AH_, _S_, _P_, _EH_, _K_, _T_, END}, {_S_, _AX_, _S_, _P_, kOpStress1, _EH_, _K_, _T_, END}, true},
    {"INCREASE", {kOpStress1, _IH_, _N_, _K_, _R_, kOpStress2, _IY_, _S_, END}, {_IX_, _N_, _K_, _R_, kOpStress1, _IY_, _S_, END}, false},
    {"DECREASE", {_D_, kOpStress1, _IY_, _K_, _R_, kOpStress2, _IY_, _S_, END}, {_D_, _IX_, _K_, _R_, kOpStress1, _IY_, _S_, END}, false},
    {"INSULT", {kOpStress1, _IH_, _N_, _S_, _AX_, _L_, _T_, END}, {_IX_, _N_, _S_, kOpStress1, _AH_, _L_, _T_, END}, false},
    {"REBEL", {_R_, kOpStress1, _EH_, _B_, _AX_, _L_, END}, {_R_, _IX_, _B_, kOpStress1, _EH_, _L_, END}, false},
    {"REJECT", {_R_, kOpStress1, _IY_, _JH_, _EH_, _K_, _T_, END}, {_R_, _IX_, _JH_, kOpStress1, _EH_, _K_, _T_, END}, true},
    {"EXTRACT", {kOpStress1, _EH_, _K_, _S_, _T_, _R_, kOpStress2, _AE_, _K_, _T_, END}, {_IX_, _K_, _S_, _T_, _R_, kOpStress1, _AE_, _K_, _T_, END}, false},
    {"IMPORT", {kOpStress1, _IH_, _M_, _P_, _AO_, _R_, _T_, END}, {_IX_, _M_, _P_, kOpStress1, _AO_, _R_, _T_, END}, false},
    {"EXPORT", {kOpStress1, _EH_, _K_, _S_, _P_, _AO_, _R_, _T_, END}, {_IX_, _K_, _S_, _P_, kOpStress1, _AO_, _R_, _T_, END}, false},
    {"PROGRESS", {_P_, _R_, kOpStress1, _AA_, _G_, _R_, kOpStress2, _EH_, _S_, END}, {_P_, _R_, _AX_, _G_, _R_, kOpStress1, _EH_, _S_, END}, false},
    {"PROTEST", {_P_, _R_, kOpStress1, _OW_, _T_, kOpStress2, _EH_, _S_, _T_, END}, {_P_, _R_, _AX_, _T_, kOpStress1, _EH_, _S_, _T_, END}, false},
    {"TRANSFER", {_T_, _R_, kOpStress1, _AE_, _N_, _S_, _F_, _ER_, END}, {_T_, _R_, _AE_, _N_, _S_, _F_, kOpStress1, _ER_, END}, false},
    {"TRANSPORT", {_T_, _R_, kOpStress1, _AE_, _N_, _S_, _P_, _AO_, _R_, _T_, END}, {_T_, _R_, _AE_, _N_, _S_, _P_, kOpStress1, _AO_, _R_, _T_, END}, false},
    {"DESERT", {_D_, kOpStress1, _EH_, _Z_, _ER_, _T_, END}, {_D_, _IX_, _Z_, kOpStress1, _ER_, _T_, END}, false},
    {"ATTRIBUTE", {kOpStress1, _AE_, _T_, _R_, _AX_, _B_, _Y_, kOpStress2, _UW_, _T_, END}, {_AX_, _T_, _R_, kOpStress1, _IH_, _B_, _Y_, _UW_, _T_, END}, false},
    {"SEPARATE", {_S_, kOpStress1, _EH_, _P_, _ER_, _AX_, _T_, END}, {_S_, kOpStress1, _EH_, _P_, _ER_, kOpStress2, _EY_, _T_, END}, false},
    {"ESTIMATE", {kOpStress1, _EH_, _S_, _T_, _AX_, _M_, _AX_, _T_, END}, {kOpStress1, _EH_, _S_, _T_, _AX_, _M_, kOpStress2, _EY_, _T_, END}, false},
    {"MODERATE", {_M_, kOpStress1, _AA_, _D_, _ER_, _AX_, _T_, END}, {_M_, kOpStress1, _AA_, _D_, _ER_, kOpStress2, _EY_, _T_, END}, false},
    {"ALTERNATE", {kOpStress1, _AO_, _L_, _T_, _ER_, _N_, _AX_, _T_, END}, {kOpStress1, _AO_, _L_, _T_, _ER_, _N_, kOpStress2, _EY_, _T_, END}, false},
    {"DUPLICATE", {_D_, kOpStress1, _UW_, _P_, _L_, _AX_, _K_, _AX_, _T_, END}, {_D_, kOpStress1, _UW_, _P_, _L_, _AX_, _K_, kOpStress2, _EY_, _T_, END}, false},
    {"GRADUATE", {_G_, _R_, kOpStress1, _AE_, _JH_, _AX_, _W_, _AX_, _T_, END}, {_G_, _R_, kOpStress1, _AE_, _JH_, _AX_, _W_, kOpStress2, _EY_, _T_, END}, false},
    {"DELIBERATE", {_D_, _IX_, _L_, kOpStress1, _IH_, _B_, _ER_, _AX_, _T_, END}, {_D_, _IX_, _L_, kOpStress1, _IH_, _B_, _ER_, kOpStress2, _EY_, _T_, END}, false},
    {"ELABORATE", {_IX_, _L_, kOpStress1, _AE_, _B_, _R_, _AX_, _T_, END}, {_IX_, _L_, kOpStress1, _AE_, _B_, _ER_, kOpStress2, _EY_, _T_, END}, false},
    {"APPROPRIATE", {_AX_, _P_, _R_, kOpStress1, _OW_, _P_, _R_, _IY_, _AX_, _T_, END}, {_AX_, _P_, _R_, kOpStress1, _OW_, _P_, _R_, _IY_, kOpStress2, _EY_, _T_, END}, false},
    {"ASSOCIATE", {_AX_, _S_, kOpStress1, _OW_, _S_, _IY_, _AX_, _T_, END}, {_AX_, _S_, kOpStress1, _OW_, _S_, _IY_, kOpStress2, _EY_, _T_, END}, false},
    {"ADVOCATE", {kOpStress1, _AE_, _D_, _V_, _AX_, _K_, _AX_, _T_, END}, {kOpStress1, _AE_, _D_, _V_, _AX_, _K_, kOpStress2, _EY_, _T_, END}, false},
    {"DELEGATE", {_D_, kOpStress1, _EH_, _L_, _AX_, _G_, _AX_, _T_, END}, {_D_, kOpStress1, _EH_, _L_, _AX_, _G_, kOpStress2, _EY_, _T_, END}, false},
};

static bool HeteronymResolver_IsDeterminer(const char* w) {
	return HeteronymResolver_OneOf(w, " A AN THE THIS THESE THOSE MY YOUR HIS HER ITS OUR THEIR NO ANY SOME EACH EVERY ANOTHER ");
}

static bool HeteronymResolver_IsNounCue(const char* w) {
	return HeteronymResolver_IsDeterminer(w) || HeteronymResolver_OneOf(w, " OF IN FOR ON WITH FROM BY GOOD BETTER BEST MUCH LITTLE NEW OLD COMMON SINGLE FAIR PERSONAL PUBLIC FIRST LAST NEXT IS ARE WAS WERE VERY ");
}

static bool HeteronymResolver_IsVerbCue(const char* w) {
	return HeteronymResolver_OneOf(w, " TO WILL WOULD CAN COULD MAY MIGHT MUST SHALL SHOULD CANNOT DO DID DOES DON'T DIDN'T DOESN'T WON'T CAN'T COULDN'T WOULDN'T SHOULDN'T I WE YOU THEY I'LL WE'LL YOU'LL THEY'LL HE'LL SHE'LL LET'S PLEASE WHO HELP ");
}

// Helping verbs take a bare verb after their object, as in "let her record"
static bool HeteronymResolver_IsHelper(const char* w) {
	return HeteronymResolver_OneOf(w, " LET LETS HELP HELPS HELPED MAKE MAKES MADE ");
}

static bool HeteronymResolver_IsNounVerbVerb(const NounVerb* nv, bool plural, const char* prev2, const char* prev, const char* next) {
	if(HeteronymResolver_IsNounCue(prev)) {
		return !plural && HeteronymResolver_OneOf(prev, " HER ") && HeteronymResolver_IsHelper(prev2);
	}
	if(plural) {
		return HeteronymResolver_OneOf(prev, " HE SHE IT WHO WHICH NOBODY SOMEONE EVERYONE ") || (nv->DefaultVerb && (HeteronymResolver_IsDeterminer(next) || HeteronymResolver_OneOf(next, " ONLY IT THEM ")));
	}
	// "does not record" against "is not perfect"
	if(HeteronymResolver_OneOf(prev, " NOT ALSO ") && HeteronymResolver_IsVerbCue(prev2) && !HeteronymResolver_OneOf(prev2, " I WE YOU THEY WHO ")) {
		return true;
	}
	if(HeteronymResolver_IsVerbCue(prev) || (HeteronymResolver_IsHelper(prev2) && HeteronymResolver_OneOf(prev, " HIM THEM US ME IT "))) {
		return true;
	}
	if(HeteronymResolver_OneOf(next, " OF ")) {
		return false;
	}
	// Imperative
	bool start = prev == NULL || HeteronymResolver_OneOf(prev, " AND THEN OR ALWAYS NEVER ALSO ");
	if(start && (HeteronymResolver_IsDeterminer(next) || HeteronymResolver_OneOf(next, " IT THEM "))) {
		return true;
	}
	return nv->DefaultVerb;
}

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

uint8_t* HeteronymResolver_Resolve(const char* const* words, size_t wordCount, int32_t index) {
	if(words == NULL || index < 0 || (size_t)index >= wordCount) {
		return NULL;
	}
	const char* word = words[index];
	if(word == NULL) {
		return NULL;
	}
	const char* prev2 = index > 1 ? words[index - 2] : NULL;
	const char* prev  = index > 0 ? words[index - 1] : NULL;
	const char* next  = (size_t)index + 1 < wordCount ? words[index + 1] : NULL;

	// "he used to go" against "a tool used to cut"
	if(strcmp(word, "USED") == 0 && HeteronymResolver_OneOf(next, " TO ") && HeteronymResolver_OneOf(prev, " I YOU WE HE SHE IT THEY THERE WHO PEOPLE ")) {
		return HeteronymResolver_Stream(HeteronymResolver_UsedTo);
	}

	for(size_t i = 0; i < sizeof(HeteronymResolver_Rules) / sizeof(HeteronymResolver_Rules[0]); i++) {
		const Rule* rule = &HeteronymResolver_Rules[i];
		if(strcmp(word, rule->Word) != 0) {
			continue;
		}
		bool isDefault = rule->Before == NULL && rule->After == NULL;
		if(isDefault || (!HeteronymResolver_OneOf(prev2, rule->Unless) && (HeteronymResolver_OneOf(prev, rule->Before) || HeteronymResolver_OneOf(next, rule->After)))) {
			return HeteronymResolver_Stream(rule->Phonemes);
		}
	}

	size_t wordLen = strlen(word);
	bool   plural  = wordLen > 1 && word[wordLen - 1] == 'S';
	for(size_t i = 0; i < sizeof(HeteronymResolver_NounVerbs) / sizeof(HeteronymResolver_NounVerbs[0]); i++) {
		const NounVerb* nv = &HeteronymResolver_NounVerbs[i];
		bool		pl = plural && strlen(nv->Word) == wordLen - 1 && memcmp(word, nv->Word, wordLen - 1) == 0;
		if(pl || strcmp(word, nv->Word) == 0) {
			return HeteronymResolver_NounVerbStream(HeteronymResolver_IsNounVerbVerb(nv, pl, prev2, prev, next) ? nv->Verb : nv->Noun, pl);
		}
	}
	return NULL;
}
