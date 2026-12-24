#include "../include/EnglishWords.h"
#include "../include/PhonemeDefs.h"

#include <ctype.h>
#include <string.h>

// Subject pronouns: receive kPronounWord on every phoneme so the backend can
// apply vocal-confidence emphasis (pitch accent + vowel lengthening).
static const char* const EnglishWords_kPronouns[] = {
    "i", "you", "he", "she", "it", "we", "they"};

typedef struct {
	EnglishWords_Kind Kind;
	const char*	  Weak;	  // no kContent_Word, dict stress suppressed so they drive no pitch peaks
	const char*	  Strong; // keep their stress
} KindWords;

static const KindWords EnglishWords_kKinds[] = {
    {EnglishWords_kDeterminer, "A AN THE THAT NO", "THIS THESE THOSE EVERY EACH SOME ANY ALL"},
    {EnglishWords_kPossessive, "MY YOUR HIS ITS OUR THEIR", NULL},
    {EnglishWords_kPronoun, "I HE SHE WE THEY YOU IT ME HIM HER US THEM", "MYSELF YOURSELF HIMSELF HERSELF ITSELF OURSELVES THEMSELVES WHO WHOM WHICH WHAT"},
    {EnglishWords_kPreposition, "OF IN ON AT BY FOR TO UP AS INTO FROM WITH ABOUT OVER UNDER OUT OFF THAN", "UPON BETWEEN THROUGH AGAINST DURING WITHOUT WITHIN TOWARD TOWARDS AMONG ACROSS BEHIND BEYOND DOWN LIKE NEAR"},
    {EnglishWords_kConjunction, "AND OR BUT NOR YET SO IF WHEN WHILE BECAUSE THOUGH ALTHOUGH UNLESS UNTIL SINCE AFTER BEFORE", "WHERE HOW WHY WHETHER"},
    {EnglishWords_kAuxiliaryWord, "BE AM IS ARE WAS WERE BEEN BEING HAVE HAS HAD DO DOES DID WILL WOULD COULD SHOULD MAY MIGHT SHALL CAN MUST OUGHT", "I'M HE'S SHE'S IT'S THAT'S YOU'RE WE'RE THEY'RE I'LL I'D I'VE"},
    {EnglishWords_kNegative, "NOT", "NEVER NOTHING NONE NOBODY CANNOT"},
    {EnglishWords_kPlace, "THERE HERE", NULL},
};

// words after which have/has/had is a main verb rather than an auxiliary
static const char* const EnglishWords_kMainVerbHaveCues[] = {
    "A",
    "AN",
    "THE",
    "MY",
    "YOUR",
    "HIS",
    "HER",
    "ITS",
    "OUR",
    "THEIR",
    "THIS",
    "THAT",
    "THESE",
    "THOSE",
    "SOME",
    "ANY",
    "NO",
    "MANY",
    "MUCH",
    "ENOUGH",
    "LOTS",
    "TO",
};

#define EnglishWords_Count(a) (sizeof(a) / sizeof((a)[0]))

// word equals lowercase entry ignoring case
static bool EnglishWords_Is(const char* word, const char* entry) {
	size_t k = 0;
	for(; word[k] != 0 && entry[k] != 0; k++) {
		if(tolower((unsigned char)word[k]) != entry[k]) {
			return false;
		}
	}
	return word[k] == 0 && entry[k] == 0;
}

static bool EnglishWords_InList(const char* word, const char* const* list, size_t count) {
	for(size_t k = 0; k < count; k++) {
		if(EnglishWords_Is(word, list[k])) {
			return true;
		}
	}
	return false;
}

// word is one of the space separated entries of set
static bool EnglishWords_InSet(const char* word, const char* set) {
	size_t n = word == NULL ? 0 : strlen(word);
	for(const char* p = set == NULL ? "" : set; *p != 0;) {
		while(*p == ' ') {
			p++;
		}
		const char* e = p;
		while(*e != 0 && *e != ' ') {
			e++;
		}
		if(e > p && (size_t)(e - p) == n && memcmp(p, word, n) == 0) {
			return true;
		}
		p = e;
	}
	return false;
}

static bool EnglishWords_IsFunction(const char* word) {
	for(size_t k = 0; k < EnglishWords_Count(EnglishWords_kKinds); k++) {
		if(EnglishWords_InSet(word, EnglishWords_kKinds[k].Weak)) {
			return true;
		}
	}
	return false;
}

typedef struct {
	const char*	  Word;
	const char*	  Before; // the word before is in this set
	const char*	  After;  // or the word after is in this set
	const char*	  Unless; // but not if the word two back is in this set
	EnglishWords_Role Role;
} RoleCue;

// Words with cues of their own. First match wins, a cue with no sets is the default
static const RoleCue EnglishWords_kRoleCues[] = {
    {"LIVE", "GO GOES WENT STREAM STREAMED BROADCAST AIRED A THE", "MUSIC CONCERT SHOW PERFORMANCE WIRE WIRES AMMUNITION AMMO BAIT ROUND FIRE BROADCAST EVENT GAME GAMES STREAM STREAMS STREAMING TV", NULL, EnglishWords_kAdjective},
    {"LIVE", NULL, NULL, NULL, EnglishWords_kVerb},
    {"LIVES", "THEIR OUR YOUR THE MANY SAVE SAVED LOST NINE", NULL, NULL, EnglishWords_kNoun},
    {"LIVES", "HE SHE IT WHO", "IN AT ON NEAR ALONE HERE THERE WITH", NULL, EnglishWords_kVerb},
    {"LIVES", NULL, NULL, NULL, EnglishWords_kNoun},
    {"READ", "HE SHE IT WAS WERE BEEN IS ARE WIDELY WELL", "YESTERDAY", "DOES DID DIDN'T DOESN'T WILL CAN COULD SHOULD WOULD MUST MAY MIGHT LET HELP HELPED MAKE", EnglishWords_kPast},
    {"READ", "HAD HAVE HAS ALREADY JUST NEVER I'VE YOU'VE WE'VE THEY'VE WHO'VE", NULL, NULL, EnglishWords_kPast},
    {"READ", NULL, NULL, NULL, EnglishWords_kVerb},
    {"WIND", "TO WILL CAN COULD WOULD LET LETS", "UP DOWN BACK THROUGH AROUND", NULL, EnglishWords_kVerb},
    {"WIND", NULL, NULL, NULL, EnglishWords_kNoun},
    {"WOUND", NULL, "UP DOWN BACK AROUND THROUGH", NULL, EnglishWords_kPast},
    {"WOUND", NULL, NULL, NULL, EnglishWords_kNoun},
    {"TEAR", "A THE ONE MY HER HIS YOUR EACH EVERY SINGLE", "DUCT DUCTS DROP DROPS GAS JERKER STAINED", NULL, EnglishWords_kNoun},
    {"TEAR", NULL, NULL, NULL, EnglishWords_kVerb},
    {"CLOSE", "VERY TOO SO QUITE FAIRLY PRETTY REALLY THAT THIS COME STAY REMAIN REMAINS IS WAS ARE WERE BE A IT'S GET GETS CAME GETTING STAYING", "TO BY ENOUGH CALL FRIEND FRIENDS CONTACT SHAVE QUARTERS TOGETHER", NULL, EnglishWords_kAdjective},
    {"CLOSE", NULL, NULL, NULL, EnglishWords_kVerb},
    {"TEARS", "HE SHE IT WHO", "UP APART", NULL, EnglishWords_kVerb},
    {"TEARS", NULL, NULL, NULL, EnglishWords_kNoun},
    {"WINDS", "HE SHE IT ROAD RIVER PATH TRAIL STREAM", NULL, NULL, EnglishWords_kVerb},
    {"WINDS", NULL, NULL, NULL, EnglishWords_kNoun},
    {"SOW", "A THE OLD", NULL, NULL, EnglishWords_kNoun},
    {"SOW", NULL, NULL, NULL, EnglishWords_kVerb},
    {"DOVE", "HE SHE THEY WE I IT", "INTO UNDER DOWN HEADFIRST", NULL, EnglishWords_kPast},
    {"DOVE", NULL, NULL, NULL, EnglishWords_kNoun},
    {"MINUTE", "VERY SO TOO", "DETAIL DETAILS AMOUNT AMOUNTS QUANTITIES TRACES PARTICLES", NULL, EnglishWords_kAdjective},
    {"MINUTE", NULL, NULL, NULL, EnglishWords_kNoun},
    {"POLISH", NULL, "LANGUAGE PEOPLE ARMY GOVERNMENT FOOD BORDER SAUSAGE", NULL, EnglishWords_kAdjective},
    {"POLISH", NULL, NULL, NULL, EnglishWords_kVerb},
    {"CONTENT", "IS WAS ARE WERE BE AM FEEL FELT QUITE PERFECTLY", NULL, NULL, EnglishWords_kAdjective},
    {"CONTENT", NULL, NULL, NULL, EnglishWords_kNoun},
    {"RESUME", "A MY YOUR HIS HER THE", NULL, NULL, EnglishWords_kNoun},
    {"RESUME", NULL, NULL, NULL, EnglishWords_kVerb},
    {"USED", "GET GETS GOT GETTING GROWN", NULL, NULL, EnglishWords_kAdjective},
    {"USED", NULL, NULL, NULL, EnglishWords_kPast},
};

// Verbs unless something says otherwise
static const char EnglishWords_kUsualVerbs[] = "PRODUCE PERMIT USE EXCUSE REFUSE CONDUCT CONVERT CONVICT SUSPECT REJECT";

static bool EnglishWords_IsDeterminer(const char* w) {
	return EnglishWords_InSet(w, "A AN THE THIS THESE THOSE MY YOUR HIS HER ITS OUR THEIR NO ANY SOME EACH EVERY ANOTHER");
}

static bool EnglishWords_IsNounCue(const char* w) {
	return EnglishWords_IsDeterminer(w) || EnglishWords_InSet(w, "OF IN FOR ON WITH FROM BY GOOD BETTER BEST MUCH LITTLE NEW OLD COMMON SINGLE FAIR PERSONAL PUBLIC FIRST LAST NEXT IS ARE WAS WERE VERY");
}

static bool EnglishWords_IsVerbCue(const char* w) {
	return EnglishWords_InSet(w, "TO WILL WOULD CAN COULD MAY MIGHT MUST SHALL SHOULD CANNOT DO DID DOES DON'T DIDN'T DOESN'T WON'T CAN'T COULDN'T WOULDN'T SHOULDN'T I WE YOU THEY I'LL WE'LL YOU'LL THEY'LL HE'LL SHE'LL LET'S PLEASE WHO HELP");
}

static bool EnglishWords_IsHelper(const char* w) {
	return EnglishWords_InSet(w, "LET LETS HELP HELPS HELPED MAKE MAKES MADE");
}

// usual is taken when no cue decides
static EnglishWords_Role EnglishWords_NounOrVerb(const char* prev2, const char* prev, const char* next, bool plural, EnglishWords_Role usual) {
	if(EnglishWords_IsNounCue(prev)) {
		return !plural && EnglishWords_InSet(prev, "HER") && EnglishWords_IsHelper(prev2) ? EnglishWords_kVerb : EnglishWords_kNoun;
	}
	if(plural) {
		if(EnglishWords_InSet(prev, "HE SHE IT WHO WHICH NOBODY SOMEONE EVERYONE")) {
			return EnglishWords_kVerb;
		}
		return EnglishWords_IsDeterminer(next) || EnglishWords_InSet(next, "ONLY IT THEM") ? usual : EnglishWords_kNoun;
	}
	// "does not record" against "is not perfect"
	if(EnglishWords_InSet(prev, "NOT ALSO") && EnglishWords_IsVerbCue(prev2) && !EnglishWords_InSet(prev2, "I WE YOU THEY WHO")) {
		return EnglishWords_kVerb;
	}
	if(EnglishWords_IsVerbCue(prev) || (EnglishWords_IsHelper(prev2) && EnglishWords_InSet(prev, "HIM THEM US ME IT"))) {
		return EnglishWords_kVerb;
	}
	if(EnglishWords_InSet(next, "OF")) {
		return EnglishWords_kNoun;
	}
	// Imperative
	bool start = prev == NULL || EnglishWords_InSet(prev, "AND THEN OR ALWAYS NEVER ALSO");
	if(start && (EnglishWords_IsDeterminer(next) || EnglishWords_InSet(next, "IT THEM"))) {
		return EnglishWords_kVerb;
	}
	return usual;
}

EnglishWords_Role EnglishWords_RoleOf(const char* const* words, size_t count, int32_t index) {
	if(words == NULL || index < 0 || (size_t)index >= count || words[index] == NULL) {
		return EnglishWords_kUnknown;
	}
	const char* word  = words[index];
	const char* prev2 = index > 1 ? words[index - 2] : NULL;
	const char* prev  = index > 0 ? words[index - 1] : NULL;
	const char* next  = (size_t)index + 1 < count ? words[index + 1] : NULL;

	// "he used to go" against "a tool used to cut"
	if(strcmp(word, "USED") == 0 && EnglishWords_InSet(next, "TO") && EnglishWords_InSet(prev, "I YOU WE HE SHE IT THEY THERE WHO PEOPLE")) {
		return EnglishWords_kAuxiliary;
	}
	for(size_t k = 0; k < EnglishWords_Count(EnglishWords_kRoleCues); k++) {
		const RoleCue* c = &EnglishWords_kRoleCues[k];
		if(strcmp(word, c->Word) != 0) {
			continue;
		}
		bool isDefault = c->Before == NULL && c->After == NULL;
		if(isDefault || (!EnglishWords_InSet(prev2, c->Unless) && (EnglishWords_InSet(prev, c->Before) || EnglishWords_InSet(next, c->After)))) {
			return c->Role;
		}
	}
	if(EnglishWords_IsFunction(word)) {
		return EnglishWords_kFunction;
	}

	char   base[32];
	size_t n      = strlen(word);
	bool   plural = n > 2 && n <= sizeof(base) && word[n - 1] == 'S' && word[n - 2] != 'S';
	if(plural) {
		memcpy(base, word, n - 1);
		base[n - 1] = 0;
	}
	bool usualVerb = EnglishWords_InSet(plural ? base : word, EnglishWords_kUsualVerbs);
	return EnglishWords_NounOrVerb(prev2, prev, next, plural, usualVerb ? EnglishWords_kVerb : EnglishWords_kUnknown);
}

bool EnglishWords_IsContent(const char* const* words, size_t count, int32_t index) {
	const char* word = words[index];
	if(!EnglishWords_IsFunction(word)) {
		return true;
	}
	if((EnglishWords_Is(word, "have") || EnglishWords_Is(word, "has") || EnglishWords_Is(word, "had")) && (size_t)index + 1 < count) {
		for(size_t k = 0; k < EnglishWords_Count(EnglishWords_kMainVerbHaveCues); k++) {
			if(strcmp(words[index + 1], EnglishWords_kMainVerbHaveCues[k]) == 0) {
				return true;
			}
		}
	}
	return false;
}

static bool EnglishWords_ContentAt(const char* const* words, size_t count, int32_t i) {
	return i >= 0 && (size_t)i < count && !EnglishWords_IsFunction(words[i]);
}

EnglishWords_Kind EnglishWords_KindOf(const char* const* words, size_t count, int32_t index) {
	const char* word = words[index];
	size_t	    n	 = strlen(word);
	if(n > 3 && strcmp(word + n - 3, "N'T") == 0) {
		return EnglishWords_kNegative;
	}
	if(EnglishWords_InSet(word, "HAVE HAS HAD") && EnglishWords_IsContent(words, count, index)) {
		return EnglishWords_kContent;
	}
	// "her book" against "saw her"
	if(strcmp(word, "HER") == 0 && EnglishWords_ContentAt(words, count, index + 1)) {
		return EnglishWords_kPossessive;
	}
	for(size_t k = 0; k < EnglishWords_Count(EnglishWords_kKinds); k++) {
		const KindWords* w = &EnglishWords_kKinds[k];
		if(EnglishWords_InSet(word, w->Weak) || EnglishWords_InSet(word, w->Strong)) {
			return w->Kind;
		}
	}
	return EnglishWords_kContent;
}

bool EnglishWords_IsPronoun(const char* word) {
	return EnglishWords_InList(word, EnglishWords_kPronouns, EnglishWords_Count(EnglishWords_kPronouns));
}

int64_t EnglishWords_PitchWord(const char* const* words, size_t count, int32_t index, bool isContent) {
	if(isContent) {
		return 0;
	}
	const char* word = words[index];
	size_t	    n	 = strlen(word);
	if(EnglishWords_InSet(word, "NOT NO NEVER NOR NOTHING") || (n > 3 && strcmp(word + n - 3, "N'T") == 0)) {
		return kPitchNegative;
	}
	if(strcmp(word, "TO") == 0) {
		return kPitchTo;
	}
	bool afterVerb = EnglishWords_ContentAt(words, count, index - 1) || (index > 0 && EnglishWords_InSet(words[index - 1], "OF IN FOR ON WITH FROM BY AT TO INTO OVER ABOUT"));
	// IT and YOU before verb or auxiliary are subjects, as in "the book you read"
	bool nextVerb = EnglishWords_ContentAt(words, count, index + 1) ||
			((size_t)index + 1 < count && EnglishWords_InSet(words[index + 1], "AM ARE IS WAS WERE WILL CAN COULD WOULD SHOULD MAY MIGHT MUST DO DID DOES HAVE HAD HAS"));
	bool object   = EnglishWords_InSet(word, "HIM ME US THEM") || (strcmp(word, "HER") == 0 && !EnglishWords_ContentAt(words, count, index + 1)) ||
			(EnglishWords_InSet(word, "IT YOU") && afterVerb && !nextVerb);
	return object ? kPitchObject : 0;
}
