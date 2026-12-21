#include "../include/EnglishWords.h"
#include "../include/PhonemeDefs.h"

#include <ctype.h>
#include <string.h>

// Subject pronouns: receive kPronounWord on every phoneme so the backend can
// apply vocal-confidence emphasis (pitch accent + vowel lengthening).
static const char* const EnglishWords_kPronouns[] = {
    "i", "you", "he", "she", "it", "we", "they"};

// Function words do NOT receive kContent_Word, primary dict stress is
// suppressed so they don't drive pitch peaks in the BackEnd pitch algorithm.
// Mirrors POS-based content/function distinction.
static const char* const EnglishWords_kFunctionWords[] = {
    // articles / determiners
    "a",
    "an",
    "the",
    // prepositions
    "of",
    "in",
    "on",
    "at",
    "by",
    "for",
    "to",
    "up",
    "as",
    "into",
    "from",
    "with",
    "about",
    "over",
    "under",
    "out",
    "off",
    "than",
    // coordinating conjunctions
    "and",
    "or",
    "but",
    "nor",
    "yet",
    "so",
    // subordinating conjunctions
    "if",
    "that",
    "than",
    "when",
    "while",
    "because",
    "though",
    "although",
    "unless",
    "until",
    "since",
    "after",
    "before",
    // auxiliaries & copula
    "be",
    "am",
    "is",
    "are",
    "was",
    "were",
    "been",
    "being",
    "have",
    "has",
    "had",
    "do",
    "does",
    "did",
    "will",
    "would",
    "could",
    "should",
    "may",
    "might",
    "shall",
    "can",
    "must",
    "ought",
    // subject / object pronouns
    "i",
    "he",
    "she",
    "we",
    "they",
    "you",
    "it",
    "me",
    "him",
    "her",
    "us",
    "them",
    // possessive determiners
    "my",
    "your",
    "his",
    "its",
    "our",
    "their",
    // other function words
    "not",
    "no",
    "there",
    "here",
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

static bool EnglishWords_IsFunction(const char* word) {
	return EnglishWords_InList(word, EnglishWords_kFunctionWords, EnglishWords_Count(EnglishWords_kFunctionWords));
}

// word is one of the space separated entries of set
static bool EnglishWords_InSet(const char* word, const char* set) {
	size_t n = strlen(word);
	for(const char* p = set; *p != 0;) {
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

bool EnglishWords_IsPronoun(const char* word) {
	return EnglishWords_InList(word, EnglishWords_kPronouns, EnglishWords_Count(EnglishWords_kPronouns));
}

static bool EnglishWords_ContentAt(const char* const* words, size_t count, int32_t i) {
	return i >= 0 && (size_t)i < count && !EnglishWords_IsFunction(words[i]);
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
