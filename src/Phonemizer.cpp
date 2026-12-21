#include "../include/Phonemizer.hpp"
#include "../include/AudioProcessor.h"
#include "../include/Tables.h"
#include "../include/LetterToSoundNRL.hpp"
#include "../include/LetterToSoundFlite.h"
#include "../include/DictionaryReader.h"
#include "../include/HeteronymResolver.h"
#include "../include/stb_ds.h"
#include "../include/LibraryData.h"
#include "../include/TextCommands.hpp"
#include "../include/JapaneseNumbers.h"
#include "../include/JapaneseParser.h"
#include "../include/PortugueseParser.h"
#include "../include/SpanishParser.h"
#include "../include/SpanishNumbers.h"
#include "../include/PortugueseNumbers.h"
#include "../include/RomanceNormalizer.h"
#include "../include/TempCppTools.hpp"
#include "../include/JapaneseTokenizer.h"
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace KonTalk {

	// Local aliases for AudioProcessor opcode constants
	static const uint8_t OP_STRESS1	   = kOpStress1;
	static const uint8_t OP_STRESS2	   = kOpStress2;
	static const uint8_t OP_EMPHSTRESS = kOpEmphStress;
	static const uint8_t OP_SYLL	   = kOpSyll;
	static const uint8_t OP_WORD	   = kOpWord;
	static const uint8_t OP_PREP	   = kOpPrep;
	static const uint8_t OP_VERB	   = kOpVerb;
	static const uint8_t OP_COMMA	   = kOpComma;
	static const uint8_t OP_PERIOD	   = kOpPeriod;
	static const uint8_t OP_QUEST	   = kOpQuest;
	static const uint8_t OP_EXCLAM	   = kOpExclam;

	// Forced clause-split threshold for unpunctuated run-ons (see TextToSentenceTokens).
	static const int32_t kMaxClauseWords = 96;

	static const char kSubwordJoin = '\x01';

	static std::vector<uint8_t> ResolveHeteronym(const std::vector<const char*>& words, int32_t index) {
		uint8_t* resolved = HeteronymResolver_Resolve(words.data(), words.size(), index);
		std::vector<uint8_t> stream;
		if(resolved != NULL) {
			stream.assign(resolved, resolved + arrlen(resolved));
			arrfree(resolved);
		}
		return stream;
	}

	// Subject pronouns: receive kPronounWord on every phoneme so the backend can
	// apply vocal-confidence emphasis (pitch accent + vowel lengthening).
	static const char* const PronounWordsTableArr[] = {
	    "i", "you", "he", "she", "it", "we", "they"};

	// Function words do NOT receive kContent_Word, primary dict stress is
	// suppressed so they don't drive pitch peaks in the BackEnd pitch algorithm.
	// Mirrors POS-based content/function distinction.
	static const char* const FunctionWordsTableArr[] = {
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

	static bool IsFunctionWord(const std::string& w) {
		for(const char* s : FunctionWordsTableArr)
			if(w == s) return true;
		return false;
	}

	// words after which have/has/had is a main verb rather than an auxiliary
	static const char* const MainVerbHaveCueArr[] = {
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

	// content/function/light classification for one word of a span
	static void ClassifyWord(const std::vector<std::string>& ctxWords, int32_t idx,
				 const std::string& wordLower, bool& isContent) {
		isContent = !IsFunctionWord(wordLower);
		if(!isContent && (wordLower == "have" || wordLower == "has" || wordLower == "had") && idx + 1 < (int32_t)ctxWords.size()) {
			for(const char* cue : MainVerbHaveCueArr) {
				if(ctxWords[idx + 1] == cue) {
					isContent = true;
					break;
				}
			}
		}
	}

	// word kinds pitched apart from other function words
	static int64_t PitchWordOf(const std::vector<std::string>& ctxWords, int32_t idx, bool isContent) {
		if(isContent) {
			return 0;
		}
		auto in = [](const std::string& w, const char* set) { return std::strstr(set, (" " + w + " ").c_str()) != nullptr; };
		auto content = [&](int32_t i) {
			if(i < 0 || i >= (int32_t)ctxWords.size()) {
				return false;
			}
			std::string w = ctxWords[i];
			std::transform(w.begin(), w.end(), w.begin(), [](unsigned char c) { return (char)std::tolower(c); });
			return !IsFunctionWord(w);
		};
		const std::string& word = ctxWords[idx];
		if(in(word, " NOT NO NEVER NOR NOTHING ") || (word.size() > 3 && word.compare(word.size() - 3, 3, "N'T") == 0)) {
			return kPitchNegative;
		}
		if(word == "TO") {
			return kPitchTo;
		}
		bool afterVerb = content(idx - 1) || (idx > 0 && in(ctxWords[idx - 1], " OF IN FOR ON WITH FROM BY AT TO INTO OVER ABOUT "));
		// IT and YOU before verb or auxiliary are subjects, as in "the book you read"
		bool nextVerb  = content(idx + 1) || (idx + 1 < (int32_t)ctxWords.size() && in(ctxWords[idx + 1], " AM ARE IS WAS WERE WILL CAN COULD WOULD SHOULD MAY MIGHT MUST DO DID DOES HAVE HAD HAS "));
		bool object    = in(word, " HIM ME US THEM ") || (word == "HER" && !content(idx + 1)) || (in(word, " IT YOU ") && afterVerb && !nextVerb);
		return object ? kPitchObject : 0;
	}

	static bool IsPronounWord(const std::string& w) {
		for(const char* s : PronounWordsTableArr)
			if(w == s) return true;
		return false;
	}

	// Hardcoded letter pronunciations - A-Z indexed by (char - 'A').
	// Stress opcode placed immediately before the stressed vowel.
	// Never routed through dict or LTS so missing entries can't break them.
	static const uint8_t LetterPhonemesTable_A[] = {0x38, 0x0C};					       // A  -> EY
	static const uint8_t LetterPhonemesTable_B[] = {0x2D, 0x38, 0x00};				       // B  -> B IY
	static const uint8_t LetterPhonemesTable_C[] = {0x27, 0x38, 0x00};				       // C  -> S IY
	static const uint8_t LetterPhonemesTable_D[] = {0x2F, 0x38, 0x00};				       // D  -> D IY
	static const uint8_t LetterPhonemesTable_E[] = {0x38, 0x00};					       // E  -> IY
	static const uint8_t LetterPhonemesTable_F[] = {0x38, 0x02, 0x23};				       // F  -> EH F
	static const uint8_t LetterPhonemesTable_G[] = {0x33, 0x38, 0x00};				       // G  -> JH IY
	static const uint8_t LetterPhonemesTable_H[] = {0x38, 0x0C, 0x32};				       // H  -> EY CH  (aitch)
	static const uint8_t LetterPhonemesTable_I[] = {0x38, 0x0D};					       // I  -> AY
	static const uint8_t LetterPhonemesTable_J[] = {0x33, 0x38, 0x0C};				       // J  -> JH EY
	static const uint8_t LetterPhonemesTable_K[] = {0x30, 0x38, 0x0C};				       // K  -> K EY
	static const uint8_t LetterPhonemesTable_L[] = {0x38, 0x02, 0x1E};				       // L  -> EH L
	static const uint8_t LetterPhonemesTable_M[] = {0x38, 0x02, 0x18};				       // M  -> EH M
	static const uint8_t LetterPhonemesTable_N[] = {0x38, 0x02, 0x19};				       // N  -> EH N
	static const uint8_t LetterPhonemesTable_O[] = {0x38, 0x10};					       // O  -> OW
	static const uint8_t LetterPhonemesTable_P[] = {0x2C, 0x38, 0x00};				       // P  -> P IY
	static const uint8_t LetterPhonemesTable_Q[] = {0x30, 0x1C, 0x38, 0x0B};			       // Q  -> K Y UW  (cue)
	static const uint8_t LetterPhonemesTable_R[] = {0x38, 0x08, 0x1D};				       // R  -> AA R
	static const uint8_t LetterPhonemesTable_S[] = {0x38, 0x02, 0x27};				       // S  -> EH S
	static const uint8_t LetterPhonemesTable_T[] = {0x2E, 0x38, 0x00};				       // T  -> T IY
	static const uint8_t LetterPhonemesTable_U[] = {0x1C, 0x38, 0x0B};				       // U  -> Y UW
	static const uint8_t LetterPhonemesTable_V[] = {0x24, 0x38, 0x00};				       // V  -> V IY
	static const uint8_t LetterPhonemesTable_W[] = {0x2F, 0x38, 0x07, 0x2D, 0x05, 0x1E, 0x1C, 0x38, 0x0B}; // W  -> D AH B AX L Y UW  (double-you)
	static const uint8_t LetterPhonemesTable_X[] = {0x38, 0x02, 0x30, 0x27};			       // X  -> EH K S
	static const uint8_t LetterPhonemesTable_Y[] = {0x1B, 0x38, 0x0D};				       // Y  -> W AY
	static const uint8_t LetterPhonemesTable_Z[] = {0x28, 0x38, 0x00};				       // Z  -> Z IY

	struct LetterPhonEntry {
		const uint8_t* data;
		size_t	       len;
	};
	static const LetterPhonEntry LetterPhonemesTable[26] = {
	    {LetterPhonemesTable_A, sizeof(LetterPhonemesTable_A)},
	    {LetterPhonemesTable_B, sizeof(LetterPhonemesTable_B)},
	    {LetterPhonemesTable_C, sizeof(LetterPhonemesTable_C)},
	    {LetterPhonemesTable_D, sizeof(LetterPhonemesTable_D)},
	    {LetterPhonemesTable_E, sizeof(LetterPhonemesTable_E)},
	    {LetterPhonemesTable_F, sizeof(LetterPhonemesTable_F)},
	    {LetterPhonemesTable_G, sizeof(LetterPhonemesTable_G)},
	    {LetterPhonemesTable_H, sizeof(LetterPhonemesTable_H)},
	    {LetterPhonemesTable_I, sizeof(LetterPhonemesTable_I)},
	    {LetterPhonemesTable_J, sizeof(LetterPhonemesTable_J)},
	    {LetterPhonemesTable_K, sizeof(LetterPhonemesTable_K)},
	    {LetterPhonemesTable_L, sizeof(LetterPhonemesTable_L)},
	    {LetterPhonemesTable_M, sizeof(LetterPhonemesTable_M)},
	    {LetterPhonemesTable_N, sizeof(LetterPhonemesTable_N)},
	    {LetterPhonemesTable_O, sizeof(LetterPhonemesTable_O)},
	    {LetterPhonemesTable_P, sizeof(LetterPhonemesTable_P)},
	    {LetterPhonemesTable_Q, sizeof(LetterPhonemesTable_Q)},
	    {LetterPhonemesTable_R, sizeof(LetterPhonemesTable_R)},
	    {LetterPhonemesTable_S, sizeof(LetterPhonemesTable_S)},
	    {LetterPhonemesTable_T, sizeof(LetterPhonemesTable_T)},
	    {LetterPhonemesTable_U, sizeof(LetterPhonemesTable_U)},
	    {LetterPhonemesTable_V, sizeof(LetterPhonemesTable_V)},
	    {LetterPhonemesTable_W, sizeof(LetterPhonemesTable_W)},
	    {LetterPhonemesTable_X, sizeof(LetterPhonemesTable_X)},
	    {LetterPhonemesTable_Y, sizeof(LetterPhonemesTable_Y)},
	    {LetterPhonemesTable_Z, sizeof(LetterPhonemesTable_Z)},
	};

	// Phoneme sequences for every word the normalizer can produce.
	// Checked before dict + LTS so dictionary swaps never affect normalizer output.
	struct NormWordEntry {
		const char*    key;
		const uint8_t* data;
		size_t	       len;
	};

	static const uint8_t nw_ZERO[]	= {0x28, 0x38, 0x01, 0x1D, 0x10};
	static const uint8_t nw_ONE[]	= {0x1B, 0x38, 0x07, 0x19};
	static const uint8_t nw_TWO[]	= {0x2E, 0x38, 0x0B};
	static const uint8_t nw_THREE[] = {0x25, 0x1D, 0x38, 0x00};
	static const uint8_t nw_FOUR[]	= {0x23, 0x38, 0x09, 0x1D};
	static const uint8_t nw_FIVE[]	= {0x23, 0x38, 0x0D, 0x24};
	static const uint8_t nw_SIX[]	= {0x27, 0x38, 0x01, 0x30, 0x27};
	static const uint8_t nw_SEVEN[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19};
	static const uint8_t nw_EIGHT[] = {0x38, 0x0C, 0x2E};
	static const uint8_t nw_NINE[]	= {0x19, 0x38, 0x0D, 0x19};
	//    Teens
	static const uint8_t nw_TEN[]	    = {0x2E, 0x38, 0x02, 0x19};
	static const uint8_t nw_ELEVEN[]    = {0x04, 0x1E, 0x38, 0x02, 0x24, 0x05, 0x19};
	static const uint8_t nw_TWELVE[]    = {0x2E, 0x1B, 0x38, 0x02, 0x1E, 0x24};
	static const uint8_t nw_THIRTEEN[]  = {0x25, 0x38, 0x06, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_FOURTEEN[]  = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_FIFTEEN[]   = {0x23, 0x04, 0x23, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_SIXTEEN[]   = {0x27, 0x04, 0x30, 0x27, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_SEVENTEEN[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_EIGHTEEN[]  = {0x0C, 0x2E, 0x38, 0x00, 0x19};
	static const uint8_t nw_NINETEEN[]  = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x38, 0x00, 0x19};
	//    Tens
	static const uint8_t nw_TWENTY[]  = {0x2E, 0x1B, 0x38, 0x02, 0x19, 0x2E, 0x00};
	static const uint8_t nw_THIRTY[]  = {0x25, 0x38, 0x06, 0x2F, 0x39, 0x00};
	static const uint8_t nw_FORTY[]	  = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x00};
	static const uint8_t nw_FIFTY[]	  = {0x23, 0x38, 0x01, 0x23, 0x2E, 0x00};
	static const uint8_t nw_SIXTY[]	  = {0x27, 0x38, 0x01, 0x30, 0x27, 0x2E, 0x00};
	static const uint8_t nw_SEVENTY[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x00};
	static const uint8_t nw_EIGHTY[]  = {0x38, 0x0C, 0x2E, 0x00};
	static const uint8_t nw_NINETY[]  = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x00};
	//    Large / misc number
	static const uint8_t nw_HUNDRED[]  = {0x2B, 0x38, 0x07, 0x19, 0x2F, 0x1D, 0x05, 0x2F};
	static const uint8_t nw_THOUSAND[] = {0x25, 0x38, 0x0F, 0x28, 0x05, 0x19, 0x2F};
	static const uint8_t nw_MILLION[]  = {0x18, 0x38, 0x01, 0x1E, 0x1C, 0x05, 0x19};
	static const uint8_t nw_BILLION[]  = {0x2D, 0x38, 0x01, 0x1E, 0x1C, 0x05, 0x19};
	static const uint8_t nw_OH[]	   = {0x38, 0x10};
	static const uint8_t nw_POINT[]	   = {0x2C, 0x38, 0x0E, 0x19, 0x2E};
	static const uint8_t nw_AND[]	   = {0x05, 0x19, 0x2F};
	//    Currency / percent
	static const uint8_t nw_DOLLAR[]  = {0x2F, 0x38, 0x08, 0x1E, 0x06};
	static const uint8_t nw_DOLLARS[] = {0x2F, 0x38, 0x08, 0x1E, 0x06, 0x28};
	static const uint8_t nw_CENT[]	  = {0x27, 0x38, 0x02, 0x19, 0x2E};
	static const uint8_t nw_CENTS[]	  = {0x27, 0x38, 0x02, 0x19, 0x2E, 0x27};
	static const uint8_t nw_PERCENT[] = {0x2C, 0x06, 0x27, 0x38, 0x02, 0x19, 0x2E};
	//    Ordinals
	static const uint8_t nw_ZEROTH[]      = {0x28, 0x38, 0x00, 0x1D, 0x10, 0x25};
	static const uint8_t nw_FIRST[]	      = {0x23, 0x38, 0x06, 0x27, 0x2E};
	static const uint8_t nw_SECOND[]      = {0x27, 0x38, 0x02, 0x30, 0x05, 0x19, 0x2F};
	static const uint8_t nw_THIRD[]	      = {0x25, 0x38, 0x06, 0x2F};
	static const uint8_t nw_FOURTH[]      = {0x23, 0x38, 0x09, 0x1D, 0x25};
	static const uint8_t nw_FIFTH[]	      = {0x23, 0x38, 0x01, 0x23, 0x25};
	static const uint8_t nw_SIXTH[]	      = {0x27, 0x38, 0x01, 0x30, 0x27, 0x25};
	static const uint8_t nw_SEVENTH[]     = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x25};
	static const uint8_t nw_EIGHTH[]      = {0x38, 0x0C, 0x2E, 0x25};
	static const uint8_t nw_NINTH[]	      = {0x19, 0x38, 0x0D, 0x19, 0x25};
	static const uint8_t nw_TENTH[]	      = {0x2E, 0x38, 0x02, 0x19, 0x25};
	static const uint8_t nw_ELEVENTH[]    = {0x04, 0x1E, 0x38, 0x02, 0x24, 0x05, 0x19, 0x25};
	static const uint8_t nw_TWELFTH[]     = {0x2E, 0x1B, 0x38, 0x02, 0x1E, 0x23, 0x25};
	static const uint8_t nw_THIRTEENTH[]  = {0x25, 0x38, 0x06, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_FOURTEENTH[]  = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_FIFTEENTH[]   = {0x23, 0x04, 0x23, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_SIXTEENTH[]   = {0x27, 0x04, 0x30, 0x27, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_SEVENTEENTH[] = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_EIGHTEENTH[]  = {0x0C, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_NINETEENTH[]  = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x38, 0x00, 0x19, 0x25};
	static const uint8_t nw_TWENTIETH[]   = {0x2E, 0x1B, 0x38, 0x02, 0x19, 0x2E, 0x00, 0x05, 0x25};
	static const uint8_t nw_THIRTIETH[]   = {0x25, 0x38, 0x06, 0x2E, 0x00, 0x05, 0x25};
	static const uint8_t nw_FORTIETH[]    = {0x23, 0x38, 0x09, 0x1D, 0x2E, 0x00, 0x04, 0x25};
	static const uint8_t nw_FIFTIETH[]    = {0x23, 0x38, 0x01, 0x23, 0x2E, 0x00, 0x04, 0x25};
	static const uint8_t nw_SIXTIETH[]    = {0x27, 0x38, 0x01, 0x30, 0x27, 0x2E, 0x00, 0x04, 0x25};
	static const uint8_t nw_SEVENTIETH[]  = {0x27, 0x38, 0x02, 0x24, 0x05, 0x19, 0x2E, 0x00, 0x04, 0x25};
	static const uint8_t nw_EIGHTIETH[]   = {0x38, 0x0C, 0x2E, 0x00, 0x04, 0x25};
	static const uint8_t nw_NINETIETH[]   = {0x19, 0x38, 0x0D, 0x19, 0x2E, 0x00, 0x04, 0x25};
	//    Letter names (used by dotted abbreviation expansions)
	static const uint8_t nw_AY[]  = {0x38, 0x0C};
	static const uint8_t nw_BEE[] = {0x2D, 0x38, 0x00};
	static const uint8_t nw_SEE[] = {0x27, 0x38, 0x00};
	static const uint8_t nw_DEE[] = {0x2F, 0x38, 0x00};
	static const uint8_t nw_EF[]  = {0x38, 0x02, 0x23};
	static const uint8_t nw_EM[]  = {0x38, 0x02, 0x18};
	static const uint8_t nw_PEE[] = {0x2C, 0x38, 0x00};
	//    Dotted abbreviation expansions
	static const uint8_t nw_THAT[]	     = {0x26, 0x38, 0x03, 0x2E};
	static const uint8_t nw_IS[]	     = {0x38, 0x01, 0x28};
	static const uint8_t nw_FOR[]	     = {0x23, 0x38, 0x09, 0x1D};
	static const uint8_t nw_EXAMPLE[]    = {0x04, 0x31, 0x28, 0x38, 0x03, 0x18, 0x2C, 0x05, 0x1E};
	static const uint8_t nw_POSTSCRIPT[] = {0x2C, 0x38, 0x10, 0x27, 0x30, 0x1D, 0x39, 0x01, 0x2C, 0x2E};
	static const uint8_t nw_WITH[]	     = {0x1B, 0x38, 0x01, 0x26};
	static const uint8_t nw_REGARD[]     = {0x1D, 0x04, 0x31, 0x38, 0x08, 0x1D, 0x2F};
	static const uint8_t nw_TO[]	     = {0x2E, 0x38, 0x0B};
	//    Titles
	static const uint8_t nw_DOCTOR[]    = {0x2F, 0x38, 0x08, 0x30, 0x2E, 0x06};
	static const uint8_t nw_MISTER[]    = {0x18, 0x38, 0x01, 0x27, 0x2E, 0x06};
	static const uint8_t nw_MISSUS[]    = {0x18, 0x38, 0x01, 0x27, 0x04, 0x28};
	static const uint8_t nw_MISS[]	    = {0x18, 0x38, 0x01, 0x27};
	static const uint8_t nw_PROFESSOR[] = {0x2C, 0x1D, 0x05, 0x23, 0x38, 0x02, 0x27, 0x06};
	static const uint8_t nw_JUNIOR[]    = {0x33, 0x38, 0x0B, 0x19, 0x1C, 0x06};
	static const uint8_t nw_SENIOR[]    = {0x27, 0x38, 0x00, 0x19, 0x1C, 0x06};
	//    Common abbreviation expansions
	static const uint8_t nw_VERSUS[]	= {0x24, 0x38, 0x06, 0x27, 0x05, 0x27};
	static const uint8_t nw_ETCETERA[]	= {0x38, 0x02, 0x2E, 0x27, 0x38, 0x02, 0x2E, 0x06, 0x05};
	static const uint8_t nw_APPROXIMATELY[] = {0x05, 0x2C, 0x1D, 0x38, 0x08, 0x30, 0x27, 0x05, 0x18, 0x05, 0x2E, 0x1E, 0x00};
	static const uint8_t nw_MAXIMUM[]	= {0x18, 0x38, 0x03, 0x30, 0x27, 0x05, 0x18, 0x05, 0x18};
	static const uint8_t nw_MINIMUM[]	= {0x18, 0x38, 0x01, 0x19, 0x05, 0x18, 0x05, 0x18};
	static const uint8_t nw_AVERAGE[]	= {0x38, 0x03, 0x24, 0x06, 0x04, 0x33};
	static const uint8_t nw_VOLUME[]	= {0x24, 0x38, 0x08, 0x1E, 0x1C, 0x0B, 0x18};
	static const uint8_t nw_FIGURE[]	= {0x23, 0x38, 0x01, 0x31, 0x1C, 0x06};
	static const uint8_t nw_REFERENCE[]	= {0x1D, 0x38, 0x02, 0x23, 0x06, 0x05, 0x19, 0x27};
	static const uint8_t nw_ESTABLISHED[]	= {0x04, 0x27, 0x2E, 0x38, 0x03, 0x2D, 0x1E, 0x04, 0x29, 0x2E};
	static const uint8_t nw_CONTINUED[]	= {0x30, 0x05, 0x19, 0x2E, 0x38, 0x01, 0x19, 0x1C, 0x0B, 0x2F};
	static const uint8_t nw_ABBREVIATION[]	= {0x05, 0x2D, 0x1D, 0x39, 0x00, 0x24, 0x00, 0x38, 0x0C, 0x29, 0x05, 0x19};
	static const uint8_t nw_ATTRIBUTED[]	= {0x05, 0x2E, 0x1D, 0x38, 0x01, 0x2D, 0x1C, 0x05, 0x2E, 0x04, 0x2F};
	static const uint8_t nw_DISTRICT[]	= {0x2F, 0x38, 0x01, 0x27, 0x2E, 0x1D, 0x04, 0x30, 0x2E};
	static const uint8_t nw_POPULATION[]	= {0x2C, 0x39, 0x08, 0x2C, 0x1C, 0x05, 0x1E, 0x38, 0x0C, 0x29, 0x05, 0x19};
	static const uint8_t nw_TEMPERATURE[]	= {0x2E, 0x38, 0x02, 0x18, 0x2C, 0x1D, 0x05, 0x32, 0x06};
	static const uint8_t nw_TECHNICAL[]	= {0x2E, 0x38, 0x02, 0x30, 0x19, 0x04, 0x30, 0x05, 0x1E};
	static const uint8_t nw_ELECTRIC[]	= {0x04, 0x1E, 0x38, 0x02, 0x30, 0x2E, 0x1D, 0x04, 0x30};
	//    Address
	static const uint8_t nw_STREET[]    = {0x27, 0x2E, 0x1D, 0x38, 0x00, 0x2E};
	static const uint8_t nw_AVENUE[]    = {0x38, 0x03, 0x24, 0x05, 0x19, 0x39, 0x0B};
	static const uint8_t nw_BOULEVARD[] = {0x2D, 0x38, 0x0A, 0x1E, 0x05, 0x24, 0x39, 0x08, 0x1D, 0x2F};
	static const uint8_t nw_ROAD[]	    = {0x1D, 0x38, 0x10, 0x2F};
	static const uint8_t nw_LANE[]	    = {0x1E, 0x38, 0x0C, 0x19};
	//    Military
	static const uint8_t nw_LIEUTENANT[] = {0x1E, 0x0B, 0x2E, 0x38, 0x02, 0x19, 0x05, 0x19, 0x2E};
	static const uint8_t nw_CAPTAIN[]    = {0x30, 0x38, 0x03, 0x2C, 0x2E, 0x05, 0x19};
	static const uint8_t nw_GENERAL[]    = {0x33, 0x38, 0x02, 0x19, 0x06, 0x05, 0x1E};
	static const uint8_t nw_SERGEANT[]   = {0x27, 0x38, 0x08, 0x1D, 0x33, 0x05, 0x19, 0x2E};
	static const uint8_t nw_PRIVATE[]    = {0x2C, 0x1D, 0x38, 0x0D, 0x24, 0x05, 0x2E};
	static const uint8_t nw_COLONEL[]    = {0x30, 0x38, 0x06, 0x19, 0x05, 0x1E};
	static const uint8_t nw_MAJOR[]	     = {0x18, 0x38, 0x0C, 0x33, 0x06};
	static const uint8_t nw_REVEREND[]   = {0x1D, 0x38, 0x02, 0x24, 0x06, 0x05, 0x19, 0x2F};
	//    Org
	static const uint8_t nw_DEPARTMENT[]	 = {0x2F, 0x04, 0x2C, 0x38, 0x08, 0x1D, 0x2E, 0x18, 0x05, 0x19, 0x2E};
	static const uint8_t nw_INCORPORATED[]	 = {0x39, 0x01, 0x19, 0x30, 0x38, 0x09, 0x1D, 0x2C, 0x06, 0x39, 0x0C, 0x2E, 0x04, 0x2F};
	static const uint8_t nw_CORPORATION[]	 = {0x30, 0x39, 0x09, 0x1D, 0x2C, 0x06, 0x38, 0x0C, 0x29, 0x05, 0x19};
	static const uint8_t nw_GOVERNMENT[]	 = {0x31, 0x38, 0x07, 0x24, 0x06, 0x18, 0x05, 0x19, 0x2E};
	static const uint8_t nw_DIVISION[]	 = {0x2F, 0x04, 0x24, 0x38, 0x01, 0x2A, 0x05, 0x19};
	static const uint8_t nw_INTERNATIONAL[]	 = {0x39, 0x01, 0x19, 0x2E, 0x06, 0x19, 0x38, 0x03, 0x29, 0x05, 0x19, 0x05, 0x1E};
	static const uint8_t nw_NATIONAL[]	 = {0x19, 0x38, 0x03, 0x29, 0x05, 0x19, 0x05, 0x1E};
	static const uint8_t nw_ASSOCIATION[]	 = {0x05, 0x27, 0x39, 0x10, 0x27, 0x00, 0x38, 0x0C, 0x29, 0x05, 0x19};
	static const uint8_t nw_ADMINISTRATION[] = {0x03, 0x2F, 0x18, 0x39, 0x01, 0x19, 0x04, 0x27, 0x2E, 0x1D, 0x38, 0x0C, 0x29, 0x05, 0x19};
	static const uint8_t nw_ASSISTANT[]	 = {0x05, 0x27, 0x38, 0x01, 0x27, 0x2E, 0x05, 0x19, 0x2E};
	static const uint8_t nw_MANAGER[]	 = {0x18, 0x38, 0x03, 0x19, 0x05, 0x33, 0x06};
	static const uint8_t nw_DIRECTOR[]	 = {0x2F, 0x06, 0x38, 0x02, 0x30, 0x2E, 0x06};
	//    Months
	static const uint8_t nw_JANUARY[]   = {0x33, 0x38, 0x03, 0x19, 0x1C, 0x0B, 0x39, 0x02, 0x1D, 0x00};
	static const uint8_t nw_FEBRUARY[]  = {0x23, 0x38, 0x02, 0x2D, 0x1C, 0x05, 0x1B, 0x39, 0x02, 0x1D, 0x00};
	static const uint8_t nw_MARCH[]	    = {0x18, 0x38, 0x08, 0x1D, 0x32};
	static const uint8_t nw_APRIL[]	    = {0x38, 0x0C, 0x2C, 0x1D, 0x05, 0x1E};
	static const uint8_t nw_JUNE[]	    = {0x33, 0x38, 0x0B, 0x19};
	static const uint8_t nw_JULY[]	    = {0x33, 0x39, 0x0B, 0x1E, 0x38, 0x0D};
	static const uint8_t nw_AUGUST[]    = {0x38, 0x08, 0x31, 0x05, 0x27, 0x2E};
	static const uint8_t nw_SEPTEMBER[] = {0x27, 0x02, 0x2C, 0x2E, 0x38, 0x02, 0x18, 0x2D, 0x06};
	static const uint8_t nw_OCTOBER[]   = {0x08, 0x30, 0x2E, 0x38, 0x10, 0x2D, 0x06};
	static const uint8_t nw_NOVEMBER[]  = {0x19, 0x10, 0x24, 0x38, 0x02, 0x18, 0x2D, 0x06};
	static const uint8_t nw_DECEMBER[]  = {0x2F, 0x04, 0x27, 0x38, 0x02, 0x18, 0x2D, 0x06};
	//    I-contractions (stripped "ILL"/"ID" are real words with wrong vowel)
	static const uint8_t nw_I_M[]  = {0x38, 0x0D, 0x18};
	static const uint8_t nw_I_LL[] = {0x38, 0x0D, 0x1E};
	static const uint8_t nw_I_VE[] = {0x38, 0x0D, 0x24};
	static const uint8_t nw_I_D[]  = {0x38, 0x0D, 0x2F};
	//    YOU-contractions
	static const uint8_t nw_YOU_RE[] = {0x1C, 0x38, 0x0A, 0x1D};
	static const uint8_t nw_YOU_LL[] = {0x1C, 0x38, 0x0B, 0x1E};
	static const uint8_t nw_YOU_VE[] = {0x1C, 0x38, 0x0B, 0x24};
	static const uint8_t nw_YOU_D[]	 = {0x1C, 0x38, 0x0B, 0x2F};
	//    HE/SHE-contractions (stripped "HED"/"HELL"/"SHED"/"SHELL" are real words)
	static const uint8_t nw_HE_S[]	 = {0x2B, 0x38, 0x00, 0x28};
	static const uint8_t nw_HE_D[]	 = {0x2B, 0x38, 0x00, 0x2F};
	static const uint8_t nw_HE_LL[]	 = {0x2B, 0x38, 0x00, 0x1E};
	static const uint8_t nw_SHE_S[]	 = {0x29, 0x38, 0x00, 0x28};
	static const uint8_t nw_SHE_D[]	 = {0x29, 0x38, 0x00, 0x2F};
	static const uint8_t nw_SHE_LL[] = {0x29, 0x38, 0x00, 0x1E};
	//    WE-contractions (stripped "WERE"/"WED"/"WELL" are real words with wrong vowel)
	static const uint8_t nw_WE_RE[] = {0x1B, 0x38, 0x00, 0x1D};
	static const uint8_t nw_WE_VE[] = {0x1B, 0x38, 0x00, 0x24};
	static const uint8_t nw_WE_D[]	= {0x1B, 0x38, 0x00, 0x2F};
	static const uint8_t nw_WE_LL[] = {0x1B, 0x38, 0x00, 0x1E};
	//    THEY-contractions
	static const uint8_t nw_THEY_RE[] = {0x26, 0x38, 0x0C, 0x1D};
	static const uint8_t nw_THEY_VE[] = {0x26, 0x38, 0x0C, 0x24};
	static const uint8_t nw_THEY_D[]  = {0x26, 0x38, 0x0C, 0x2F};
	static const uint8_t nw_THEY_LL[] = {0x26, 0x38, 0x0C, 0x1E};
	//    Negation contractions
	static const uint8_t nw_ISN_T[]	    = {0x38, 0x01, 0x28, 0x05, 0x19, 0x2E};
	static const uint8_t nw_AREN_T[]    = {0x38, 0x08, 0x1D, 0x05, 0x19, 0x2E};
	static const uint8_t nw_WASN_T[]    = {0x1B, 0x38, 0x07, 0x28, 0x05, 0x19, 0x2E};
	static const uint8_t nw_WEREN_T[]   = {0x1B, 0x38, 0x06, 0x05, 0x19, 0x2E};
	static const uint8_t nw_HASN_T[]    = {0x2B, 0x38, 0x03, 0x28, 0x05, 0x19, 0x2E};
	static const uint8_t nw_HAVEN_T[]   = {0x2B, 0x38, 0x03, 0x24, 0x05, 0x19, 0x2E};
	static const uint8_t nw_HADN_T[]    = {0x2B, 0x38, 0x03, 0x2F, 0x05, 0x19, 0x2E};
	static const uint8_t nw_DOESN_T[]   = {0x2F, 0x38, 0x07, 0x28, 0x05, 0x19, 0x2E};
	static const uint8_t nw_DIDN_T[]    = {0x2F, 0x38, 0x01, 0x2F, 0x05, 0x19, 0x2E};
	static const uint8_t nw_WOULDN_T[]  = {0x1B, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
	static const uint8_t nw_COULDN_T[]  = {0x30, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
	static const uint8_t nw_SHOULDN_T[] = {0x29, 0x38, 0x0A, 0x2F, 0x05, 0x19, 0x2E};
	static const uint8_t nw_MUSTN_T[]   = {0x18, 0x38, 0x07, 0x27, 0x05, 0x19, 0x2E};
	static const uint8_t nw_NEEDN_T[]   = {0x19, 0x38, 0x00, 0x2F, 0x05, 0x19, 0x2E};
	//    Common contractions
	static const uint8_t nw_THAT_S[]  = {0x26, 0x38, 0x03, 0x2E, 0x27};
	static const uint8_t nw_WHAT_S[]  = {0x1B, 0x38, 0x07, 0x2E, 0x27};
	static const uint8_t nw_THERE_S[] = {0x26, 0x38, 0x02, 0x1D, 0x28};
	static const uint8_t nw_HERE_S[]  = {0x2B, 0x38, 0x01, 0x1D, 0x28};
	static const uint8_t nw_WHERE_S[] = {0x1B, 0x38, 0x02, 0x1D, 0x28};
	static const uint8_t nw_HOW_S[]	  = {0x2B, 0x38, 0x0F, 0x28};
	static const uint8_t nw_WHO_S[]	  = {0x2B, 0x38, 0x0B, 0x28};
	static const uint8_t nw_WHO_D[]	  = {0x2B, 0x38, 0x0B, 0x2F};
	static const uint8_t nw_WHO_LL[]  = {0x2B, 0x38, 0x0B, 0x1E};

#define NW(key, arr) {key, arr, sizeof(arr)}
	static const NormWordEntry NormalizationWordsTableArr[] = {
	    //    Digits
	    NW("ZERO", nw_ZERO),
	    NW("ONE", nw_ONE),
	    NW("TWO", nw_TWO),
	    NW("THREE", nw_THREE),
	    NW("FOUR", nw_FOUR),
	    NW("FIVE", nw_FIVE),
	    NW("SIX", nw_SIX),
	    NW("SEVEN", nw_SEVEN),
	    NW("EIGHT", nw_EIGHT),
	    NW("NINE", nw_NINE),
	    //    Teens
	    NW("TEN", nw_TEN),
	    NW("ELEVEN", nw_ELEVEN),
	    NW("TWELVE", nw_TWELVE),
	    NW("THIRTEEN", nw_THIRTEEN),
	    NW("FOURTEEN", nw_FOURTEEN),
	    NW("FIFTEEN", nw_FIFTEEN),
	    NW("SIXTEEN", nw_SIXTEEN),
	    NW("SEVENTEEN", nw_SEVENTEEN),
	    NW("EIGHTEEN", nw_EIGHTEEN),
	    NW("NINETEEN", nw_NINETEEN),
	    //    Tens
	    NW("TWENTY", nw_TWENTY),
	    NW("THIRTY", nw_THIRTY),
	    NW("FORTY", nw_FORTY),
	    NW("FIFTY", nw_FIFTY),
	    NW("SIXTY", nw_SIXTY),
	    NW("SEVENTY", nw_SEVENTY),
	    NW("EIGHTY", nw_EIGHTY),
	    NW("NINETY", nw_NINETY),
	    //    Large / misc number
	    NW("HUNDRED", nw_HUNDRED),
	    NW("THOUSAND", nw_THOUSAND),
	    NW("MILLION", nw_MILLION),
	    NW("BILLION", nw_BILLION),
	    NW("OH", nw_OH),
	    NW("POINT", nw_POINT),
	    NW("AND", nw_AND),
	    //    Currency / percent
	    NW("DOLLAR", nw_DOLLAR),
	    NW("DOLLARS", nw_DOLLARS),
	    NW("CENT", nw_CENT),
	    NW("CENTS", nw_CENTS),
	    NW("PERCENT", nw_PERCENT),
	    //    Ordinals
	    NW("ZEROTH", nw_ZEROTH),
	    NW("FIRST", nw_FIRST),
	    NW("SECOND", nw_SECOND),
	    NW("THIRD", nw_THIRD),
	    NW("FOURTH", nw_FOURTH),
	    NW("FIFTH", nw_FIFTH),
	    NW("SIXTH", nw_SIXTH),
	    NW("SEVENTH", nw_SEVENTH),
	    NW("EIGHTH", nw_EIGHTH),
	    NW("NINTH", nw_NINTH),
	    NW("TENTH", nw_TENTH),
	    NW("ELEVENTH", nw_ELEVENTH),
	    NW("TWELFTH", nw_TWELFTH),
	    NW("THIRTEENTH", nw_THIRTEENTH),
	    NW("FOURTEENTH", nw_FOURTEENTH),
	    NW("FIFTEENTH", nw_FIFTEENTH),
	    NW("SIXTEENTH", nw_SIXTEENTH),
	    NW("SEVENTEENTH", nw_SEVENTEENTH),
	    NW("EIGHTEENTH", nw_EIGHTEENTH),
	    NW("NINETEENTH", nw_NINETEENTH),
	    NW("TWENTIETH", nw_TWENTIETH),
	    NW("THIRTIETH", nw_THIRTIETH),
	    NW("FORTIETH", nw_FORTIETH),
	    NW("FIFTIETH", nw_FIFTIETH),
	    NW("SIXTIETH", nw_SIXTIETH),
	    NW("SEVENTIETH", nw_SEVENTIETH),
	    NW("EIGHTIETH", nw_EIGHTIETH),
	    NW("NINETIETH", nw_NINETIETH),
	    //    Letter names (used by dotted abbreviation expansions)
	    NW("AY", nw_AY),
	    NW("BEE", nw_BEE),
	    NW("SEE", nw_SEE),
	    NW("DEE", nw_DEE),
	    NW("EF", nw_EF),
	    NW("EM", nw_EM),
	    NW("PEE", nw_PEE),
	    //    Dotted abbreviation expansions
	    NW("THAT", nw_THAT),
	    NW("IS", nw_IS),
	    NW("FOR", nw_FOR),
	    NW("EXAMPLE", nw_EXAMPLE),
	    NW("POSTSCRIPT", nw_POSTSCRIPT),
	    NW("WITH", nw_WITH),
	    NW("REGARD", nw_REGARD),
	    NW("TO", nw_TO),
	    //    Titles
	    NW("DOCTOR", nw_DOCTOR),
	    NW("MISTER", nw_MISTER),
	    NW("MISSUS", nw_MISSUS),
	    NW("MISS", nw_MISS),
	    NW("PROFESSOR", nw_PROFESSOR),
	    NW("JUNIOR", nw_JUNIOR),
	    NW("SENIOR", nw_SENIOR),
	    //    Common abbreviation expansions
	    NW("VERSUS", nw_VERSUS),
	    NW("ETCETERA", nw_ETCETERA),
	    NW("APPROXIMATELY", nw_APPROXIMATELY),
	    NW("MAXIMUM", nw_MAXIMUM),
	    NW("MINIMUM", nw_MINIMUM),
	    NW("AVERAGE", nw_AVERAGE),
	    NW("VOLUME", nw_VOLUME),
	    NW("FIGURE", nw_FIGURE),
	    NW("REFERENCE", nw_REFERENCE),
	    NW("ESTABLISHED", nw_ESTABLISHED),
	    NW("CONTINUED", nw_CONTINUED),
	    NW("ABBREVIATION", nw_ABBREVIATION),
	    NW("ATTRIBUTED", nw_ATTRIBUTED),
	    NW("DISTRICT", nw_DISTRICT),
	    NW("POPULATION", nw_POPULATION),
	    NW("TEMPERATURE", nw_TEMPERATURE),
	    NW("TECHNICAL", nw_TECHNICAL),
	    NW("ELECTRIC", nw_ELECTRIC),
	    //    Address
	    NW("STREET", nw_STREET),
	    NW("AVENUE", nw_AVENUE),
	    NW("BOULEVARD", nw_BOULEVARD),
	    NW("ROAD", nw_ROAD),
	    NW("LANE", nw_LANE),
	    //    Military
	    NW("LIEUTENANT", nw_LIEUTENANT),
	    NW("CAPTAIN", nw_CAPTAIN),
	    NW("GENERAL", nw_GENERAL),
	    NW("SERGEANT", nw_SERGEANT),
	    NW("PRIVATE", nw_PRIVATE),
	    NW("COLONEL", nw_COLONEL),
	    NW("MAJOR", nw_MAJOR),
	    NW("REVEREND", nw_REVEREND),
	    //    Org
	    NW("DEPARTMENT", nw_DEPARTMENT),
	    NW("INCORPORATED", nw_INCORPORATED),
	    NW("CORPORATION", nw_CORPORATION),
	    NW("GOVERNMENT", nw_GOVERNMENT),
	    NW("DIVISION", nw_DIVISION),
	    NW("INTERNATIONAL", nw_INTERNATIONAL),
	    NW("NATIONAL", nw_NATIONAL),
	    NW("ASSOCIATION", nw_ASSOCIATION),
	    NW("ADMINISTRATION", nw_ADMINISTRATION),
	    NW("ASSISTANT", nw_ASSISTANT),
	    NW("MANAGER", nw_MANAGER),
	    NW("DIRECTOR", nw_DIRECTOR),
	    //    Months
	    NW("JANUARY", nw_JANUARY),
	    NW("FEBRUARY", nw_FEBRUARY),
	    NW("MARCH", nw_MARCH),
	    NW("APRIL", nw_APRIL),
	    NW("JUNE", nw_JUNE),
	    NW("JULY", nw_JULY),
	    NW("AUGUST", nw_AUGUST),
	    NW("SEPTEMBER", nw_SEPTEMBER),
	    NW("OCTOBER", nw_OCTOBER),
	    NW("NOVEMBER", nw_NOVEMBER),
	    NW("DECEMBER", nw_DECEMBER),
	    //    I-contractions
	    NW("I'M", nw_I_M),
	    NW("I'LL", nw_I_LL),
	    NW("I'VE", nw_I_VE),
	    NW("I'D", nw_I_D),
	    //    YOU-contractions
	    NW("YOU'RE", nw_YOU_RE),
	    NW("YOU'LL", nw_YOU_LL),
	    NW("YOU'VE", nw_YOU_VE),
	    NW("YOU'D", nw_YOU_D),
	    //    HE-contractions
	    NW("HE'S", nw_HE_S),
	    NW("HE'D", nw_HE_D),
	    NW("HE'LL", nw_HE_LL),
	    //    SHE-contractions
	    NW("SHE'S", nw_SHE_S),
	    NW("SHE'D", nw_SHE_D),
	    NW("SHE'LL", nw_SHE_LL),
	    //    WE-contractions
	    NW("WE'RE", nw_WE_RE),
	    NW("WE'VE", nw_WE_VE),
	    NW("WE'D", nw_WE_D),
	    NW("WE'LL", nw_WE_LL),
	    //    THEY-contractions
	    NW("THEY'RE", nw_THEY_RE),
	    NW("THEY'VE", nw_THEY_VE),
	    NW("THEY'D", nw_THEY_D),
	    NW("THEY'LL", nw_THEY_LL),
	    //    Negation contractions
	    NW("ISN'T", nw_ISN_T),
	    NW("AREN'T", nw_AREN_T),
	    NW("WASN'T", nw_WASN_T),
	    NW("WEREN'T", nw_WEREN_T),
	    NW("HASN'T", nw_HASN_T),
	    NW("HAVEN'T", nw_HAVEN_T),
	    NW("HADN'T", nw_HADN_T),
	    NW("DOESN'T", nw_DOESN_T),
	    NW("DIDN'T", nw_DIDN_T),
	    NW("WOULDN'T", nw_WOULDN_T),
	    NW("COULDN'T", nw_COULDN_T),
	    NW("SHOULDN'T", nw_SHOULDN_T),
	    NW("MUSTN'T", nw_MUSTN_T),
	    NW("NEEDN'T", nw_NEEDN_T),
	    //    Common contractions
	    NW("THAT'S", nw_THAT_S),
	    NW("WHAT'S", nw_WHAT_S),
	    NW("THERE'S", nw_THERE_S),
	    NW("HERE'S", nw_HERE_S),
	    NW("WHERE'S", nw_WHERE_S),
	    NW("HOW'S", nw_HOW_S),
	    NW("WHO'S", nw_WHO_S),
	    NW("WHO'D", nw_WHO_D),
	    NW("WHO'LL", nw_WHO_LL),
	};
#undef NW

	static const NormWordEntry* LookupNormWord(const std::string& key) {
		for(const auto& e : NormalizationWordsTableArr)
			if(key == e.key) return &e;
		return nullptr;
	}

	static const char* const DigitNames[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
	static const char* const TeenNames[]  = {"10", "11", "12", "13", "14", "15", "16", "17", "18", "19"};
	static const char* const TensNames[]  = {"", "", "20", "30", "40", "50", "60", "70", "80", "90"};

	// Normalizer implementation

	// Longest dotted abbreviations first so "w.r.t." doesn't shadow a shorter prefix.
	static const char* const DottedAbbrevKeys[] = {
	    "w.r.t.", "i.e.", "e.g.", "a.m.", "p.m.", "p.s.", "b.c.", "a.d."};

	struct StrPair {
		const char* key;
		const char* val;
	};
	static const StrPair DottedAbbreviationMapTable[] = {
	    {"i.e.", "that is"},
	    {"e.g.", "for example"},
	    {"a.m.", "ay em"},
	    {"p.m.", "pee em"},
	    {"p.s.", "postscript"},
	    {"w.r.t.", "with regard to"},
	    {"b.c.", "bee see"},
	    {"a.d.", "ay dee"},
	};

	static const StrPair AbbreviationMapTable[] = {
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

	static const char* const DigitWordsTable[] = {
	    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
	static const char* const TeenWordsTable[] = {
	    "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen",
	    "sixteen", "seventeen", "eighteen", "nineteen"};
	static const char* const OnesOrdinalTable[] = {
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
	static const char* const TensOrdinalTable[] = {
	    "", "", "twentieth", "thirtieth", "fortieth", "fiftieth",
	    "sixtieth", "seventieth", "eightieth", "ninetieth"};
	static const char* const TensWordsTable[] = {
	    "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};

	std::string Phonemizer::Normalizer::SmallCardinal(int32_t n) {
		if(n == 0) {
			return "zero";
		}
		if(n < 10) {
			return DigitWordsTable[n];
		}
		if(n < 20) {
			return TeenWordsTable[n - 10];
		}
		int32_t	    t = n / 10, o = n % 10;
		std::string result = TensWordsTable[t];
		if(o > 0) {
			result += " ";
			result += DigitWordsTable[o];
		}
		return result;
	}

	std::string Phonemizer::Normalizer::YearToWords(int32_t y) {
		int32_t hi = y / 100;
		int32_t lo = y % 100;
		if(y == 2000) {
			return "two thousand";
		}
		if(y > 2000 && y < 2010) {
			return "two thousand " + SmallCardinal(lo);
		}
		std::string hiPart = SmallCardinal(hi);
		if(lo == 0) {
			return hiPart + " hundred";
		}
		if(lo < 10) {
			return hiPart + " oh " + SmallCardinal(lo);
		}
		return hiPart + " " + SmallCardinal(lo);
	}

	std::string Phonemizer::Normalizer::OrdinalToWord(int64_t n) {
		if(n < 0) {
			return std::to_string(n);
		}
		if(n < 20) {
			return OnesOrdinalTable[n];
		}
		if(n < 100) {
			int32_t t = (int32_t)(n / 10), o = (int32_t)(n % 10);
			if(o == 0) {
				return TensOrdinalTable[t];
			}
			return std::string(TensWordsTable[t]) + " " + OnesOrdinalTable[o];
		}
		return std::to_string(n); // cardinal fallback for 100+ (rare as ordinal)
	}

	std::string Phonemizer::Normalizer::SplitCamelCase(const std::string& text) {
		if(text.size() < 2) {
			return text;
		}
		std::string result;
		result.reserve(text.size() + 4);
		for(size_t i = 0; i < text.size(); i++) {
			char c = text[i];
			if(i > 0 && std::isupper((unsigned char)c)) {
				// a capital starts a new piece only between lowercase letters, "DECtalk" is one word
				bool prevLower = std::islower((unsigned char)text[i - 1]) != 0;
				bool nextLower = (i + 1 < text.size()) && std::islower((unsigned char)text[i + 1]);
				if(prevLower && nextLower) {
					result += kSubwordJoin;
				}
			}
			result += c;
		}
		return result;
	}

	static bool IsDigitAt(const std::string& s, size_t i) {
		return i < s.size() && std::isdigit((unsigned char)s[i]);
	}

	static bool IsAlnumAt(const std::string& s, size_t i) {
		return i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_');
	}

	static size_t DigitRunEnd(const std::string& s, size_t i) {
		while(IsDigitAt(s, i)) {
			i++;
		}
		return i;
	}

	// True at the first digit of a number that is not the tail of a word, decimal or longer group
	static bool NumberStartsAt(const std::string& s, size_t i) {
		if(!IsDigitAt(s, i)) {
			return false;
		}
		return i == 0 || !(IsAlnumAt(s, i - 1) || ((s[i - 1] == '.' || s[i - 1] == ',' || s[i - 1] == ':') && i > 1 && IsDigitAt(s, i - 2)));
	}

	// Amounts read as cardinals, a bare 4 digit run would be taken for a year
	std::string Phonemizer::Normalizer::CardinalText(const std::string& digits) {
		size_t first = digits.find_first_not_of('0');
		if(first == std::string::npos) {
			return "0";
		}
		std::string n = digits.substr(first);
		if(n.size() != 4) {
			return n;
		}
		std::string rest = n.substr(1);
		size_t	    nz	 = rest.find_first_not_of('0');
		return n.substr(0, 1) + " thousand" + (nz == std::string::npos ? "" : " " + rest.substr(nz));
	}

	// 1,400 to 1 thousand 400. Money keeps plain digits for ReplaceCurrency.
	std::string Phonemizer::Normalizer::ReplaceThousands(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			if(!NumberStartsAt(text, i)) {
				result += text[i++];
				continue;
			}
			size_t	    end	   = DigitRunEnd(text, i);
			std::string digits = text.substr(i, end - i);
			bool	    lead   = digits.size() <= 3 && digits[0] != '0';
			bool	    joined = false;
			while(lead && end < text.size() && text[end] == ',' && DigitRunEnd(text, end + 1) == end + 4) {
				digits += text.substr(end + 1, 3);
				end += 4;
				joined = true;
			}
			size_t prev = i;
			while(prev > 0 && std::isspace((unsigned char)text[prev - 1])) {
				prev--;
			}
			bool money = prev > 0 && text[prev - 1] == '$';
			result += (joined && !money) ? CardinalText(digits) : digits;
			i = end;
		}
		return result;
	}

	// 800-297-4863 is read digit by digit with a pause between groups
	std::string Phonemizer::Normalizer::ReplacePhones(const std::string& text) {
		auto say = [](const std::string& group) {
			if(group.size() == 3 && group[0] != '0' && group[1] == '0' && group[2] == '0') {
				return std::string(DigitWordsTable[group[0] - '0']) + " hundred";
			}
			std::string out;
			for(char c : group) {
				if(!out.empty()) {
					out += ' ';
				}
				out += (c == '0') ? "zero" : DigitWordsTable[c - '0'];
			}
			return out;
		};
		std::string result;
		result.reserve(text.size() + 32);
		size_t i = 0;
		while(i < text.size()) {
			bool paren = text[i] == '(';
			bool clear = i == 0 || !(IsAlnumAt(text, i - 1) || text[i - 1] == '-' || text[i - 1] == '$');
			if(!clear || !(paren || NumberStartsAt(text, i))) {
				result += text[i++];
				continue;
			}

			std::vector<std::string> groups;
			size_t			 pos	 = i;
			bool			 country = !paren && text[pos] == '1' && pos + 1 < text.size() && (text[pos + 1] == '-' || text[pos + 1] == ' ') &&
				       (IsDigitAt(text, pos + 2) || (pos + 2 < text.size() && text[pos + 2] == '('));
			if(country) {
				pos += 2;
				paren = text[pos] == '(';
			}
			pos += paren ? 1 : 0;

			// area code with parentheses, dash or dot, then exchange and line
			bool ok = DigitRunEnd(text, pos) == pos + 3;
			char sep = 0;
			if(ok) {
				size_t after = pos + 3;
				std::string area = text.substr(pos, 3);
				if(paren) {
					ok = after < text.size() && text[after] == ')';
					after++;
					while(ok && after < text.size() && (text[after] == ' ' || text[after] == '-')) {
						after++;
					}
					sep = '-';
				} else {
					sep = after < text.size() ? text[after] : 0;
					ok  = sep == '-' || sep == '.';
					after++;
				}
				if(ok && DigitRunEnd(text, after) == after + 3 && after + 3 < text.size() && (text[after + 3] == '-' || text[after + 3] == sep) &&
				   DigitRunEnd(text, after + 4) == after + 8) {
					groups = {area, text.substr(after, 3), text.substr(after + 4, 4)};
					pos    = after + 8;
				} else if(ok && !paren && !country && sep == '-' && DigitRunEnd(text, after) == after + 4) {
					groups = {area, text.substr(after, 4)};
					pos    = after + 4;
				}
			}
			bool tail = IsAlnumAt(text, pos) || (pos < text.size() && text[pos] == '-') || (pos < text.size() && text[pos] == '.' && IsDigitAt(text, pos + 1));
			if(groups.empty() || tail) {
				result += text[i++];
				continue;
			}
			if(country) {
				result += "one, ";
			}
			for(size_t g = 0; g < groups.size(); g++) {
				result += (g > 0 ? ", " : "") + say(groups[g]);
			}
			i = pos;
		}
		return result;
	}

	// 12:31 pm to twelve thirty one PM, the colon is not a clause break
	std::string Phonemizer::Normalizer::ReplaceTimes(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 32);
		size_t i = 0;
		while(i < text.size()) {
			size_t hEnd = NumberStartsAt(text, i) ? DigitRunEnd(text, i) : i;
			size_t mEnd = (hEnd > i && hEnd - i <= 2 && hEnd < text.size() && text[hEnd] == ':') ? DigitRunEnd(text, hEnd + 1) : 0;
			bool   ok   = mEnd != 0 && mEnd == hEnd + 3;
			bool more   = mEnd < text.size() && text[mEnd] == ':' && IsDigitAt(text, mEnd + 1);
			int  hour   = ok ? std::stoi(text.substr(i, hEnd - i)) : 99;
			int  minute = ok ? std::stoi(text.substr(hEnd + 1, 2)) : 99;
			if(!ok || more || hour > 23 || minute > 59) {
				result += text[i++];
				continue;
			}

			// optional am, pm, a.m. or p.m.
			size_t m = mEnd;
			while(m < text.size() && (text[m] == ' ' || text[m] == '\n')) {
				m++;
			}
			char	    ap	   = m < text.size() ? (char)std::tolower((unsigned char)text[m]) : 0;
			bool	    isAp   = ap == 'a' || ap == 'p';
			size_t	    dotted = isAp && m + 1 < text.size() && text[m + 1] == '.' ? 1 : 0;
			bool	    hasM   = isAp && m + 1 + dotted < text.size() && std::tolower((unsigned char)text[m + 1 + dotted]) == 'm';
			size_t	    apEnd  = m + 2 + dotted;
			std::string suffix;
			if(hasM && !IsAlnumAt(text, apEnd)) {
				suffix = ap == 'a' ? " AM" : " PM";
				// the dot of p.m. also ends the sentence when nothing follows on the line
				size_t next = apEnd + 1;
				bool   last = next >= text.size() || text[next] == '\n';
				mEnd	    = dotted && apEnd < text.size() && text[apEnd] == '.' && !last ? apEnd + 1 : apEnd;
			} else if(IsAlnumAt(text, mEnd)) {
				result += text[i++];
				continue;
			}

			result += SmallCardinal(hour);
			if(minute > 9) {
				result += " " + SmallCardinal(minute);
			} else if(minute > 0) {
				result += " oh " + SmallCardinal(minute);
			} else if(suffix.empty()) {
				result += (hour >= 1 && hour <= 12) ? " o'clock" : " hundred";
			}
			result += suffix;
			i = mEnd;
		}
		return result;
	}

	// Jan. 1 to January first
	std::string Phonemizer::Normalizer::ReplaceDates(const std::string& text) {
		static const char* const months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			bool   start = std::isupper((unsigned char)text[i]) && (i == 0 || !IsAlnumAt(text, i - 1));
			size_t end   = i;
			while(start && end < text.size() && std::isalpha((unsigned char)text[end])) {
				end++;
			}
			const char* month = nullptr;
			for(const char* name : months) {
				size_t len  = end - i;
				size_t full = strlen(name);
				bool   abbr = len == 3 || (len == 4 && strncmp(name, "Sept", 4) == 0);
				if(len > 2 && len <= full && (len == full || abbr) && strncmp(text.c_str() + i, name, len) == 0) {
					month = name;
				}
			}
			size_t day = end;
			if(month != nullptr) {
				day += (day < text.size() && text[day] == '.') ? 1 : 0;
				size_t sp = day;
				while(day < text.size() && std::isspace((unsigned char)text[day])) {
					day++;
				}
				day = day > sp ? day : text.size();
			}
			size_t dEnd = month != nullptr ? DigitRunEnd(text, day) : day;
			int    n    = (dEnd > day && dEnd - day <= 2) ? std::stoi(text.substr(day, dEnd - day)) : 0;
			bool   more = IsAlnumAt(text, dEnd) || (dEnd < text.size() && (text[dEnd] == ':' || text[dEnd] == '%' || text[dEnd] == '.') && IsDigitAt(text, dEnd + 1));
			more	    = more || (dEnd < text.size() && text[dEnd] == '%') || text.compare(dEnd < text.size() ? dEnd : text.size(), 9, " thousand") == 0;
			if(month == nullptr || n < 1 || n > 31 || more) {
				size_t stop = end > i ? end : i + 1;
				result += text.substr(i, stop - i);
				i = stop;
				continue;
			}
			result += std::string(month) + " " + OrdinalToWord(n);
			i = dEnd;
		}
		return result;
	}

	// COMMAND.TXT to command dot TXT, an inner dot is not a sentence end
	std::string Phonemizer::Normalizer::ReplaceInnerDots(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			if(!std::isalpha((unsigned char)text[i]) || (i > 0 && IsAlnumAt(text, i - 1))) {
				result += text[i++];
				continue;
			}
			size_t end = i;
			while(IsAlnumAt(text, end)) {
				end++;
			}
			std::string part = text.substr(i, end - i);
			i		 = end;
			while(end + 1 < text.size() && text[end] == '.' && std::isalpha((unsigned char)text[end + 1])) {
				size_t extEnd = end + 1;
				while(IsAlnumAt(text, extEnd)) {
					extEnd++;
				}
				std::string ext	     = text.substr(end + 1, extEnd - end - 1);
				bool	    sentence = ext.size() > 1 && std::isupper((unsigned char)ext[0]) && std::islower((unsigned char)ext[1]);
				if(part.size() < 2 || ext.size() < 2 || ext.size() > 5 || sentence) {
					break;
				}
				// a shouted file name is a word, not an acronym
				if(part.size() > 3 && IsAllCaps(part)) {
					for(char& c : part) {
						c = (char)std::tolower((unsigned char)c);
					}
				}
				// parts without a vowel are spelled
				for(std::string* piece : {&part, &ext}) {
					if(piece->find_first_of("aeiouyAEIOUY") == std::string::npos) {
						for(char& c : *piece) {
							c = (char)std::toupper((unsigned char)c);
						}
					}
				}
				result += part + " dot ";
				part = ext;
				end  = extEnd;
				i    = end;
			}
			result += part;
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplaceCurrency(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			if(text[i] != '$') {
				result += text[i++];
				continue;
			}
			size_t start = i++;
			while(i < text.size() && std::isspace((unsigned char)text[i])) {
				i++;
			}
			if(i >= text.size() || !std::isdigit((unsigned char)text[i])) {
				result += '$';
				i = start + 1;
				continue;
			}
			size_t dolStart = i;
			while(i < text.size() && std::isdigit((unsigned char)text[i])) {
				i++;
			}
			std::string dolStr  = text.substr(dolStart, i - dolStart);
			int64_t	    dollars = dolStr.size() < 19 ? std::stoll(dolStr) : 2;
			size_t dolPos = result.size();
			result += CardinalText(dolStr);
			result += (dollars == 1) ? " dollar" : " dollars";
			if(i + 1 < text.size() && text[i] == '.' && std::isdigit((unsigned char)text[i + 1])) {
				i++;
				size_t centsStart = i;
				size_t centsLen	  = 0;
				while(i < text.size() && std::isdigit((unsigned char)text[i]) && centsLen < 2) {
					i++;
					centsLen++;
				}
				std::string centsStr = text.substr(centsStart, centsLen);
				while(centsStr.size() < 2) {
					centsStr += '0';
				}
				centsStr      = centsStr.substr(0, 2);
				int64_t cents = std::stoll(centsStr);
				if(cents > 0) {
					if(dollars == 0) {
						result.erase(dolPos);
					} else {
						result += " and ";
					}
					result += std::to_string(cents);
					result += (cents == 1) ? " cent" : " cents";
				}
			}
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplacePercent(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 8);
		size_t i = 0;
		while(i < text.size()) {
			if(!std::isdigit((unsigned char)text[i])) {
				result += text[i++];
				continue;
			}
			size_t numStart = i;
			while(i < text.size() && std::isdigit((unsigned char)text[i])) {
				i++;
			}
			size_t numEnd = i;
			size_t ws     = i;
			while(ws < text.size() && std::isspace((unsigned char)text[ws])) {
				ws++;
			}
			if(ws < text.size() && text[ws] == '%') {
				result += text.substr(numStart, numEnd - numStart);
				result += " percent";
				i = ws + 1;
			} else {
				result += text.substr(numStart, numEnd - numStart);
			}
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplaceOrdinals(const std::string& text) {
		std::string result;
		result.reserve(text.size());
		size_t i = 0;
		while(i < text.size()) {
			if(!std::isdigit((unsigned char)text[i]) ||
			   (i > 0 && (std::isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_'))) {
				result += text[i++];
				continue;
			}
			size_t numStart = i;
			while(i < text.size() && std::isdigit((unsigned char)text[i])) {
				i++;
			}
			size_t numEnd = i;
			size_t ws     = i;
			while(ws < text.size() && std::isspace((unsigned char)text[ws])) {
				ws++;
			}
			bool   isOrdinal   = false;
			size_t afterSuffix = ws + 2;
			if(ws + 2 <= text.size()) {
				char s0	       = (char)std::tolower((unsigned char)text[ws]);
				char s1	       = (char)std::tolower((unsigned char)text[ws + 1]);
				bool hasSuffix = (s0 == 's' && s1 == 't') || (s0 == 'n' && s1 == 'd') ||
						 (s0 == 'r' && s1 == 'd') || (s0 == 't' && s1 == 'h');
				if(hasSuffix && (afterSuffix >= text.size() || !std::isalnum((unsigned char)text[afterSuffix]))) {
					isOrdinal = true;
				}
			}
			if(isOrdinal && numEnd - numStart < 19) {
				int64_t n = std::stoll(text.substr(numStart, numEnd - numStart));
				result += OrdinalToWord(n);
				i = afterSuffix;
			} else {
				result += text.substr(numStart, numEnd - numStart);
			}
		}
		return result;
	}

	bool Phonemizer::Normalizer::IsOrdinalSuffixAt(const std::string& text, int32_t pos) {
		if(pos + 2 > (int32_t)text.size()) {
			return false;
		}
		char s0	      = (char)std::tolower((unsigned char)text[pos]);
		char s1	      = (char)std::tolower((unsigned char)text[pos + 1]);
		bool isSuffix = (s0 == 's' && s1 == 't') || (s0 == 'n' && s1 == 'd') ||
				(s0 == 'r' && s1 == 'd') || (s0 == 't' && s1 == 'h');
		return isSuffix && (pos + 2 >= (int32_t)text.size() || !std::isalnum((unsigned char)text[pos + 2]));
	}

	std::string Phonemizer::Normalizer::ReplaceYears(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			if(!std::isdigit((unsigned char)text[i])) {
				result += text[i++];
				continue;
			}
			size_t runStart = i;
			while(i < text.size() && std::isdigit((unsigned char)text[i])) {
				i++;
			}
			size_t runLen = i - runStart;
			bool   asYear = false;
			if(runLen == 4) {
				char d0 = text[runStart], d1 = text[runStart + 1];
				bool inRange = d0 == '1' || (d0 == '2' && d1 == '0');
				if(inRange) {
					bool   prevOk = (runStart == 0) ||
							(text[runStart - 1] != '.' && text[runStart - 1] != '$' &&
							 text[runStart - 1] != static_cast<char>(0xE2) && // euro/pound handled differently
							 !std::isalnum((unsigned char)text[runStart - 1]) && text[runStart - 1] != '_');
					size_t la     = i;
					while(la < text.size() && std::isspace((unsigned char)text[la])) {
						la++;
					}
					bool blocked = (la < text.size()) &&
						       (std::isdigit((unsigned char)text[la]) || text[la] == '%' ||
							IsOrdinalSuffixAt(text, (int32_t)la));
					asYear	     = prevOk && !blocked;
				}
			}
			if(asYear) {
				int32_t yr = std::stoi(text.substr(runStart, 4));
				result += YearToWords(yr);
			} else {
				result += text.substr(runStart, runLen);
			}
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplaceDecimals(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			if(!std::isdigit((unsigned char)text[i]) ||
			   (i > 0 && (std::isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_'))) {
				result += text[i++];
				continue;
			}
			size_t numStart = i;
			while(i < text.size() && std::isdigit((unsigned char)text[i])) {
				i++;
			}
			if(i + 1 < text.size() && text[i] == '.' && std::isdigit((unsigned char)text[i + 1])) {
				size_t fracStart = i + 1;
				size_t j	 = fracStart;
				while(j < text.size() && std::isdigit((unsigned char)text[j])) {
					j++;
				}
				if(j >= text.size() || !std::isalnum((unsigned char)text[j])) {
					result += text.substr(numStart, i - numStart);
					result += " point";
					for(size_t k = fracStart; k < j; k++) {
						result += ' ';
						result += DigitWordsTable[text[k] - '0'];
					}
					i = j;
					continue;
				}
			}
			result += text.substr(numStart, i - numStart);
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplaceDottedAbbrevs(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 16);
		size_t i = 0;
		while(i < text.size()) {
			bool prevIsWord = (i > 0) && (std::isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_');
			if(!prevIsWord) {
				bool found = false;
				for(const char* abbr : DottedAbbrevKeys) {
					size_t abbrLen = strlen(abbr);
					if(i + abbrLen <= text.size() &&
					   strncasecmp(text.c_str() + i, abbr, abbrLen) == 0) {
						size_t end = i + abbrLen;
						if(end >= text.size() || !(std::isalnum((unsigned char)text[end]) || text[end] == '_')) {
							// Look up in DottedAbbreviationMapTable
							for(const auto& kv : DottedAbbreviationMapTable) {
								if(strncasecmp(abbr, kv.key, abbrLen) == 0) {
									result += kv.val;
									break;
								}
							}
							i     = end;
							found = true;
							break;
						}
					}
				}
				if(found) {
					continue;
				}
			}
			result += text[i++];
		}
		return result;
	}

	std::string Phonemizer::Normalizer::ReplaceAbbrevs(const std::string& text) {
		std::string result;
		result.reserve(text.size() + 32);
		size_t i = 0;
		while(i < text.size()) {
			bool prevIsWord = (i > 0) && (std::isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_');
			if(!prevIsWord && std::isalpha((unsigned char)text[i])) {
				size_t wordStart = i;
				while(i < text.size() && std::isalpha((unsigned char)text[i])) {
					i++;
				}
				if(i < text.size() && text[i] == '.') {
					std::string word = text.substr(wordStart, i - wordStart);
					// Case-insensitive lookup in AbbreviationMapTable
					bool found = false;
					for(const auto& kv : AbbreviationMapTable) {
						if(strcasecmp(word.c_str(), kv.key) == 0) {
							result += kv.val;
							i++;
							found = true;
							break;
						}
					}
					if(found) {
						continue;
					}
				}
				result += text.substr(wordStart, i - wordStart);
				continue;
			}
			result += text[i++];
		}
		return result;
	}

	// Regex-free helpers (replaces std::regex usage throughout this file)

	// Fixed-string find-and-replace in s (modifies in place).
	static void ReplaceAll(std::string& s,
			       const char* from, size_t fromLen,
			       const char* to, size_t toLen) {
		size_t pos = 0;
		while((pos = s.find(from, pos, fromLen)) != std::string::npos) {
			s.replace(pos, fromLen, to, toLen);
			pos += toLen;
		}
	}

	static const char kAsideMark = '\x01';

	// Replace (content) with ", content~ ", consuming any trailing space before '('.
	// kAsideMark (skipped by the tokenizer) marks where the aside starts.
	static std::string ReplaceParentheses(const std::string& s) {
		std::string out;
		out.reserve(s.size() + 4);
		for(size_t i = 0, n = s.size(); i < n;) {
			if(s[i] == '(') {
				size_t close = s.find(')', i + 1);
				if(close != std::string::npos) {
					while(!out.empty() && out.back() == ' ') out.pop_back();
					out += ", ";
					out += kAsideMark;
					out.append(s, i + 1, close - i - 1);
					out += "~ ";
					i = close + 1;
					continue;
				}
			}
			out += s[i++];
		}
		return out;
	}

	// Tokenizer  replaces the three identical static std::regex TokenRe objects.
	// Mirrors: (\d+)|([a-zA-Z]+(?:'[a-zA-Z]+)*)|([,;:])|(\.\.\.|\.| !|\?|~)|(\s+)
	enum class TokKind : uint8_t {
		Digits,
		Word,
		ClausePunct,
		SentPunct,
		Space,
		Japanese
	};
	struct Token {
		TokKind	 kind;
		uint32_t pos;
		uint32_t len;
	};

	static void AppendJapanese(std::vector<PhonemeToken>& tokens, const std::string& span) {
		PhonemeToken* jp;
		if(JapaneseTokenizer_IsAvailable()) {
			JapaneseWord* words = JapaneseTokenizer_Tokenize(span.data(), span.size());
			jp		    = JapaneseParser_WordsToPhonemes(span.data(), span.size(), words, arrlenu(words));
			JapaneseTokenizer_FreeWords(words);
		} else {
			jp = JapaneseParser_SpanToPhonemes(span.data(), 0, span.size(), true);
		}
		tokens.insert(tokens.end(), jp, jp + arrlenu(jp));
		arrfree(jp);
	}

	static std::vector<Token> TokenizeText(const std::string& s, bool latin = false) {
		auto letter = [&](size_t i) {
			unsigned char c = (unsigned char)s[i];
			return std::isalpha(c) || c == kSubwordJoin || (latin && (c == 0xC3 || (c & 0xC0) == 0x80));
		};
		std::vector<Token> out;
		for(size_t i = 0, n = s.size(); i < n;) {
			unsigned char c = (unsigned char)s[i];
			if(std::isdigit(c)) {
				size_t start = i;
				while(i < n && std::isdigit((unsigned char)s[i])) ++i;
				out.push_back({TokKind::Digits, (uint32_t)start, (uint32_t)(i - start)});
			} else if(std::isalpha(c) || c == kSubwordJoin || (latin && c == 0xC3)) {
				size_t start = i;
				while(i < n && letter(i)) ++i;
				while(i < n && s[i] == '\'' &&
				      i + 1 < n && letter(i + 1)) {
					++i;
					while(i < n && letter(i)) ++i;
				}
				out.push_back({TokKind::Word, (uint32_t)start, (uint32_t)(i - start)});
			} else if(c == ',' || c == ';' || c == ':') {
				out.push_back({TokKind::ClausePunct, (uint32_t)i, 1});
				++i;
			} else if(c == '.' && i + 2 < n && s[i + 1] == '.' && s[i + 2] == '.') {
				out.push_back({TokKind::SentPunct, (uint32_t)i, 3});
				i += 3;
			} else if(c == '.') {
				out.push_back({TokKind::SentPunct, (uint32_t)i, 1});
				++i;
			} else if(c == ' ' && i + 1 < n && s[i + 1] == '!') {
				out.push_back({TokKind::SentPunct, (uint32_t)i, 2}); // " !"
				i += 2;
			} else if(c == '?' || c == '~' || c == '!') {
				out.push_back({TokKind::SentPunct, (uint32_t)i, 1});
				++i;
			} else if(std::isspace(c)) {
				size_t start = i;
				while(i < n && std::isspace((unsigned char)s[i])) ++i;
				out.push_back({TokKind::Space, (uint32_t)start, (uint32_t)(i - start)});
			} else if((c == 0xE3 || c == 0xE4 || c == 0xE5 ||
				   c == 0xE6 || c == 0xE7 || c == 0xE8 ||
				   c == 0xE9 || c == 0xF0) &&
				  i + 2 < n) {
				uint8_t b1 = (unsigned char)s[i + 1];
				uint8_t b2 = (unsigned char)s[i + 2];
				// kana, the long vowel mark and, with a dictionary, kanji
				const bool kanji = JapaneseTokenizer_IsAvailable();
				auto isJapanese = [kanji](uint8_t t0, uint8_t t1, uint8_t t2) -> bool {
					if(t0 == 0xE3) {
						if(t1 == 0x81 || t1 == 0x82) return true;		    // U+3040-U+30BF
						if(t1 == 0x83) return t2 <= 0xB6 || t2 == 0xBC;		    // U+30C0-U+30F6, U+30FC
						if(kanji && t1 == 0x80) return t2 >= 0x85 && t2 <= 0x87; // U+3005-U+3007
						if(kanji && t1 >= 0x90) return true; // U+3400-U+3FFF
					}
					if(kanji && t0 >= 0xE4 && t0 <= 0xE9) return true; // U+4000-U+9FFF
					return false;
				};
				if(b1 == 0x80 && b2 == 0x82) { // U+3002 = 。
					out.push_back({TokKind::SentPunct, (uint32_t)i, 3});
					i += 3;
				} else if(b1 == 0x80 && b2 == 0x81) { // U+3001 = 、
					out.push_back({TokKind::ClausePunct, (uint32_t)i, 3});
					i += 3;
				} else if(b1 == 0x83 && b2 == 0xBB) { // U+30FB = ・
					out.push_back({TokKind::ClausePunct, (uint32_t)i, 3});
					i += 3;
				} else if(isJapanese(c, b1, b2)) {
					// one token per run, the tokenizer matches words across scripts
					size_t start = i;
					while(i + 2 < n && isJapanese((unsigned char)s[i], (unsigned char)s[i + 1], (unsigned char)s[i + 2])) {
						i += 3;
					}
					out.push_back({TokKind::Japanese, (uint32_t)start, (uint32_t)(i - start)});
				} else {
					++i;
				}
			} else {
				++i;
			}
		}
		return out;
	}

	// Map a SentPunct token string to a LastEndPunct value.
	static int16_t SentPunctToEndPunct(const std::string& s, size_t pos, size_t len) {
		if(len == 3) {
			// U+3002 = 。 (Japanese period) maps to period, not ellipsis
			if((unsigned char)s[pos] == 0xE3 &&
			   (unsigned char)s[pos + 1] == 0x80 &&
			   (unsigned char)s[pos + 2] == 0x82)
				return _Period_;
			return _Ellipsis_;
		}
		if(len == 1) {
			char c = s[pos];
			if(c == '?') return _Quest_;
			if(c == '!') return _Exclam_;
			if(c == '~') return _Tilde_;
		}
		return _Period_;
	}

	std::string Phonemizer::Normalizer::Normalize(const std::string& text) {
		std::string t = text;

		t = SplitCamelCase(t);
		t = ReplaceInnerDots(t);
		t = ReplacePhones(t);
		t = ReplaceThousands(t);
		t = ReplaceTimes(t);
		t = ReplaceDates(t);
		t = ReplaceParentheses(t);
		t = ReplaceCurrency(t);
		t = ReplacePercent(t);
		t = ReplaceOrdinals(t);
		t = ReplaceYears(t);
		t = ReplaceDecimals(t);
		t = ReplaceDottedAbbrevs(t);
		t = ReplaceAbbrevs(t);

		// turn all forms of hyphens into breaks
		ReplaceAll(t, "\xe2\x80\x94", 3, ". ", 2); // em dash (UTF-8)
		ReplaceAll(t, "\xe2\x80\x93", 3, ". ", 2); // en dash (UTF-8)
		ReplaceAll(t, "--", 2, ". ", 2);
		ReplaceAll(t, "- ", 2, ", ", 2); // dash before space is a pause, joined hyphens are not
		for(char& c : t) {
			if(c == '-') {
				c = ' ';
			}
		}

		return t;
	}

	// Phonemizer constructor and methods

	bool Phonemizer::DictHas(const std::string& word) const {
		uint8_t found[DictionaryReader_kMaxPhons];
		return DictionaryReader_Search(&_dict, word.data(), word.size(), found) > 0;
	}

	Phonemizer::Phonemizer(const uint8_t* dictData, size_t dictSize,
			       std::function<const uint8_t*(const std::string&, size_t&)> symbolsTable)
	    : StatDict(0), StatLts(0),
	      LastEndPunct(_Period_),
	      _symbols(std::move(symbolsTable)) {
		DictionaryReader_Init(&_dict, dictData, (int32_t)dictSize);
		LetterToSoundFlite_Init();
	}

	void Phonemizer::TextToSentenceTokens(const std::string&							  text,
					      const std::function<void(const std::vector<PhonemeToken>&, int16_t, bool)>& sink) {
		// One-chunk lookahead: hold the previous chunk so the final one can be flagged isLast.
		std::vector<PhonemeToken> pending;
		int16_t			  pendingPunct = 0;
		bool			  havePending  = false;
		auto			  emit	       = [&](std::vector<PhonemeToken>&& tokens, int16_t endPunct) {
			if(tokens.empty()) {
				return;
			} // nothing to say dont make clause
			if(havePending) {
				sink(pending, pendingPunct, false);
			}
			pending	     = std::move(tokens);
			pendingPunct = endPunct;
			havePending  = true;
		};

		auto segments = EmbeddedCmd::ParseSegments(text);

		for(const auto& seg : segments) {
			if(seg.IsCommand()) {
				continue; // handled by TtsEngine, not FrontEnd
			}

			if(seg.IsSinging()) {
				// Each singing block is its own clause  never mix with speech
				if(!seg.singing.empty()) {
					emit(std::vector<PhonemeToken>(seg.singing), 0);
				}
				continue;
			}

			// Split at sentence boundaries (.!?) and clause boundaries (,;:).
			// Each clause gets its own BackEnd.Process call so pitch resets cleanly.
			const bool  pt		    = Lang == Language::Portuguese || Lang == Language::Spanish;
			std::string plain	    = NormalizeForLanguage(seg.plainText);
			size_t	    start	    = 0;
			int32_t	    wordsSinceStart = 0;
			auto	    toks	    = TokenizeText(plain, pt);
			// clauses take the punctuation and length of the sentence they belong to
			auto findSentence = [&](size_t k) {
				_sentEnd	 = 0;
				_sentWords	 = 0;
				size_t sentStart = 0;
				for(size_t j = k; j-- > 0;) {
					if(toks[j].kind == TokKind::SentPunct) {
						sentStart = toks[j].pos + toks[j].len;
						break;
					}
					_sentWords += toks[j].kind == TokKind::Word;
				}
				size_t clauseEnd = k < toks.size() ? toks[k].pos + toks[k].len : plain.size();
				_aside		 = plain.find(kAsideMark, sentStart) < clauseEnd;
				for(; k < toks.size(); ++k) {
					if(toks[k].kind == TokKind::SentPunct) {
						_sentEnd = SentPunctToEndPunct(plain, toks[k].pos, toks[k].len);
						return;
					}
					_sentWords += toks[k].kind == TokKind::Word;
				}
			};
			for(size_t k = 0; k < toks.size(); ++k) {
				const auto& t = toks[k];
				if(t.kind == TokKind::Word || t.kind == TokKind::Digits) wordsSinceStart++;
				// set a cap on clause length to limit how much memory is used at once
				if(t.kind == TokKind::Space && wordsSinceStart >= kMaxClauseWords) {
					std::string sentence = plain.substr(start, t.pos - start);
					findSentence(k);
					auto	    tokens   = TextSegmentToPhonemes(sentence);
					emit(std::move(tokens), LastEndPunct);
					start		= t.pos + t.len;
					wordsSinceStart = 0;
					continue;
				}
				if(t.kind != TokKind::SentPunct && t.kind != TokKind::ClausePunct) continue;
				std::string sentence = plain.substr(start, (t.pos + t.len) - start);
				findSentence(k);
				auto	    tokens   = TextSegmentToPhonemes(sentence);
				emit(std::move(tokens), LastEndPunct);
				start		= t.pos + t.len;
				wordsSinceStart = 0;
			}
			if(start < plain.size()) {
				std::string remaining = plain.substr(start);
				if(remaining.find_first_not_of(" \t\r\n") != std::string::npos) {
					findSentence(toks.size());
					auto tokens = TextSegmentToPhonemes(remaining);
					emit(std::move(tokens), LastEndPunct);
				}
			}
		}

		if(!havePending) {
			emit(TextToPhonemes(text), LastEndPunct);
		}
		_sentEnd   = 0;
		_sentWords = 0;
		_aside	   = false;

		if(havePending) {
			sink(pending, pendingPunct, true);
		}
	}

	// Process a pure-text span into phoneme tokens.
	std::vector<PhonemeToken> Phonemizer::TextSegmentToPhonemes(const std::string& text) {
		std::vector<PhonemeToken> tokens;
		LastEndPunct = 0;

				// eng normalizer would turn numbers and abbreviations to english words
		const bool  pt		       = Lang == Language::Portuguese || Lang == Language::Spanish;
		std::string normalized = NormalizeForLanguage(text);
		auto	    toks       = TokenizeText(normalized, pt);

		std::vector<std::string> ctxWords;
		for(const auto& t : toks) {
			if(t.kind == TokKind::Word) {
				std::string w = normalized.substr(t.pos, t.len);
				for(char& c : w) {
					c = (char)std::toupper((unsigned char)c);
				}
				ctxWords.push_back(w);
			}
		}
		std::vector<const char*> ctxWordPtrs;
		for(const auto& w : ctxWords) {
			ctxWordPtrs.push_back(w.c_str());
		}
		int32_t wordIdx = 0;

		// token span of each word and whether it is a caps word read as a word, for effort
		std::vector<std::pair<size_t, size_t>> spans;
		std::vector<bool>		       caps;
		bool				       open = false;

		for(const auto& t : toks) {
			if(open) {
				spans.back().second = tokens.size();
				open		    = false;
			}
			if(t.kind == TokKind::Word) {
				std::string upper = normalized.substr(t.pos, t.len);
				spans.push_back({tokens.size(), tokens.size()});
				caps.push_back(IsAllCaps(upper) && DictHas(upper));
				open = true;
			}
			if(pt && t.kind == TokKind::Digits) {
				const std::string number = normalized.substr(t.pos, t.len);
				if(Lang == Language::Spanish) {
					TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, TempCppTools_TakeString(SpanishNumbers_ToWords(number.data(), number.size())));
				} else {
					TempCppTools_AppendWord(tokens, PortugueseParser_AppendWord, TempCppTools_TakeString(PortugueseNumbers_ToWords(number.data(), number.size())));
				}
				continue;
			} else if(pt && t.kind == TokKind::Word) {
				if(Lang == Language::Spanish) {
					TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, normalized.substr(t.pos, t.len));
				} else {
					TempCppTools_AppendWord(tokens, PortugueseParser_AppendWord, normalized.substr(t.pos, t.len));
				}
				wordIdx++;
			} else if(t.kind == TokKind::Digits) {
				// too long for a cardinal, read digit by digit
				size_t step = t.len < 16 ? t.len : 1;
				for(uint32_t k = 0; k < t.len; k += (uint32_t)step) {
					int64_t n = std::stoll(normalized.substr(t.pos + k, step));
					AppendWordTokens(tokens, NumberToPhonStream(n), true);
				}
			} else if(t.kind == TokKind::Word) {
				std::string word  = normalized.substr(t.pos, t.len);
				std::string upper = word;
				for(char& c : upper) {
					c = (char)std::toupper((unsigned char)c);
				}
				auto stream = ResolveHeteronym(ctxWordPtrs, wordIdx);
				// single capital letter is spelled, except pronoun I and a sentence-initial word with more after it
				bool letter = word.size() == 1 && word[0] >= 'A' && word[0] <= 'Z' && word != "I" && (wordIdx > 0 || ctxWords.size() == 1);
				if(stream.empty() && (letter || (IsAllCaps(word) && !DictHas(upper)))) {
					stream = SpellOutAcronym(upper);
				}
				if(stream.empty()) {
					stream = WordToPhonStream(upper);
				}
				std::string wordLower = word;
				for(char& c : wordLower) {
					c = (char)std::tolower((unsigned char)c);
				}
				bool isContent;
				ClassifyWord(ctxWords, wordIdx, wordLower, isContent);
				AppendWordTokens(tokens, stream, isContent,
						 IsPronounWord(wordLower), PitchWordOf(ctxWords, wordIdx, isContent));
				wordIdx++;
			} else if(t.kind == TokKind::Japanese) {
				AppendJapanese(tokens, normalized.substr(t.pos, t.len));
			} else if(t.kind == TokKind::ClausePunct) {
				PhonemeToken tok{};
				tok.Phon = _SIL_;
				tok.Ctrl = kTerm_Bound | ((int64_t)kBND_Pause << kSilenceTypeShift);
				tokens.push_back(tok);
				LastEndPunct = _Comma_;
			} else if(t.kind == TokKind::SentPunct) {
				LastEndPunct = SentPunctToEndPunct(normalized, t.pos, t.len);
			}
		}

		if(open) {
			spans.back().second = tokens.size();
		}
		SetWordEffort(tokens, spans, caps);

		return tokens;
	}

	std::vector<PhonemeToken> Phonemizer::TextToPhonemes(const std::string& text) {
		std::vector<PhonemeToken> tokens;
		LastEndPunct = _Period_;

		// Split into ordered segments
		auto segments = EmbeddedCmd::ParseSegments(text);

		for(const auto& seg : segments) {
			if(seg.IsCommand()) {
				continue; // handled by TtsEngine, not FrontEnd
			}

			if(seg.IsSinging()) {
				for(const auto& tok : seg.singing) {
					tokens.push_back(tok);
				}
				continue;
			}

						const bool  pt		       = Lang == Language::Portuguese || Lang == Language::Spanish;
			std::string normalized = NormalizeForLanguage(seg.plainText);
			auto	    toks       = TokenizeText(normalized, pt);

			// Pre-extract word list for heteronym context resolution.
			std::vector<std::string> ctxWords;
			for(const auto& t : toks) {
				if(t.kind == TokKind::Word) {
					std::string w = normalized.substr(t.pos, t.len);
					for(char& c : w) {
						c = (char)std::toupper((unsigned char)c);
					}
					ctxWords.push_back(w);
				}
			}
			std::vector<const char*> ctxWordPtrs;
			for(const auto& w : ctxWords) {
				ctxWordPtrs.push_back(w.c_str());
			}
			int32_t wordIdx = 0;

			for(const auto& t : toks) {
				if(pt && t.kind == TokKind::Digits) {
					if(Lang == Language::Spanish) {
						const std::string number = normalized.substr(t.pos, t.len);
						TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, TempCppTools_TakeString(SpanishNumbers_ToWords(number.data(), number.size())));
					}
					continue; // portuguese numbers are not read yet
				} else if(pt && t.kind == TokKind::Word) {
					if(Lang == Language::Spanish) {
						TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, normalized.substr(t.pos, t.len));
					} else {
						TempCppTools_AppendWord(tokens, PortugueseParser_AppendWord, normalized.substr(t.pos, t.len));
					}
					wordIdx++;
				} else if(t.kind == TokKind::Digits) {
					// too long for a cardinal, read digit by digit
					size_t step = t.len < 16 ? t.len : 1;
					for(uint32_t k = 0; k < t.len; k += (uint32_t)step) {
						int64_t n = std::stoll(normalized.substr(t.pos + k, step));
						AppendWordTokens(tokens, NumberToPhonStream(n), true);
					}
				} else if(t.kind == TokKind::Word) {
					std::string word      = normalized.substr(t.pos, t.len);
					std::string wordLower = word;
					for(char& c : wordLower) {
						c = (char)std::tolower((unsigned char)c);
					}
					bool isContent;
					ClassifyWord(ctxWords, wordIdx, wordLower, isContent);
					auto stream = ResolveHeteronym(ctxWordPtrs, wordIdx);
					if(stream.empty()) {
						std::string upper = word;
						for(char& c : upper) {
							c = (char)std::toupper((unsigned char)c);
						}
						stream = WordToPhonStream(upper);
					}
					AppendWordTokens(tokens, stream, isContent,
							 IsPronounWord(wordLower), PitchWordOf(ctxWords, wordIdx, isContent));
					wordIdx++;
				} else if(t.kind == TokKind::Japanese) {
					AppendJapanese(tokens, normalized.substr(t.pos, t.len));
				} else if(t.kind == TokKind::ClausePunct) {
					PhonemeToken tok{};
					tok.Phon = _SIL_;
					tok.Ctrl = kTerm_Bound | ((int64_t)kBND_Pause << kSilenceTypeShift);
					tokens.push_back(tok);
					LastEndPunct = _Comma_;
				} else if(t.kind == TokKind::SentPunct) {
					LastEndPunct = SentPunctToEndPunct(normalized, t.pos, t.len);
				}
			}
		}
		return tokens;
	}

	// Effort is set from text the way speakers raise it, by sentence and word. A caps word is focus,
	// an all-caps ! sentence is a shout, and a parenthetical is an aside. A ! sentence lifts its content
	// words, and a last word of several syllables gets emphatic stress on its stressed one (a-MAY-zing).
	void Phonemizer::SetWordEffort(std::vector<PhonemeToken>& tokens, const std::vector<std::pair<size_t, size_t>>& spans,
				       const std::vector<bool>& caps) {
		size_t nCaps = 0;
		for(bool c : caps) nCaps += c ? 1 : 0;
		int16_t end	= _sentEnd != 0 ? _sentEnd : LastEndPunct;
		bool	exclaim = end == _Exclam_;
		bool	shout	= exclaim && !caps.empty() && nCaps == caps.size();
		auto set     = [&](size_t a, size_t b, int32_t delta, bool contentOnly) {
			    for(size_t i = a; i < b && i < tokens.size(); ++i) {
				    if(contentOnly && (tokens[i].Ctrl & kContent_Word) == 0) continue;
				    int32_t e	     = std::max<int32_t>(tokens[i].Effort, BaseEffort + delta);
				    tokens[i].Effort = (uint8_t)std::max<int32_t>(1, std::min<int32_t>(100, e));
			    }
		};
		set(0, tokens.size(), 0, false);
		if(shout) {
			set(0, tokens.size(), 50, false);
		} else if(_aside) {
			for(auto& t : tokens) t.Effort = (uint8_t)std::max(1, BaseEffort - 15);
		} else if(exclaim) {
			if(_sentWords <= 2) {
				set(0, tokens.size(), 35, false);
			} else {
				set(0, tokens.size(), 15, false);
				set(0, tokens.size(), 30, true);
			}
			size_t last = spans.empty() ? 0 : spans.size() - 1, nVowels = 0;
			for(size_t i = spans.empty() ? 0 : spans[last].first; !spans.empty() && i < spans[last].second && i < tokens.size(); ++i) {
				nVowels += (Tables_GetFeatureFlags(tokens[i].Phon) & kVowelF) != 0;
			}
			if(LastEndPunct == _Exclam_ && nCaps == 0 && nVowels >= 2) {
				for(size_t i = spans[last].first; i < spans[last].second && i < tokens.size(); ++i) {
					if((tokens[i].Ctrl & kStressField) != kPrimaryStress) continue;
					tokens[i].Ctrl = (tokens[i].Ctrl & ~kStressField) | kEmphaticStress;
					set(i, i + 1, 45, false);
				}
			}
		}
		for(size_t w = 0; w < spans.size(); ++w) {
			if(caps[w] && nCaps < caps.size()) {
				set(spans[w].first, spans[w].second, 40, false);
				for(size_t i = spans[w].first; i < spans[w].second && i < tokens.size(); ++i) {
					if((tokens[i].Ctrl & kStressField) == kPrimaryStress) tokens[i].Ctrl = (tokens[i].Ctrl & ~kStressField) | kEmphaticStress;
				}
			}
		}
	}

	std::string Phonemizer::NormalizeForLanguage(const std::string& text) const {
		switch(Lang) {
		case Language::Spanish: {
			const std::string n = TempCppTools_TakeString(RomanceNormalizer_Normalize(text.data(), text.size(), RomanceNormalizer_kSpanish));
			return TempCppTools_TakeString(SpanishNumbers_ReplaceNumbers(n.data(), n.size()));
		}
		case Language::Portuguese: {
			const std::string n = TempCppTools_TakeString(RomanceNormalizer_Normalize(text.data(), text.size(), RomanceNormalizer_kPortuguese));
			return TempCppTools_TakeString(PortugueseNumbers_ReplaceNumbers(n.data(), n.size()));
		}
		case Language::Japanese:
			return TempCppTools_TakeString(JapaneseNumbers_ReplaceNumbers(text.data(), text.size()));
		default:
			return Normalizer::Normalize(text);
		}
	}

	// things made of entirely capital letters should be said as an acronym, like TTS to T IY T IY EH S
	std::vector<uint8_t> Phonemizer::SpellOutAcronym(const std::string& upper) {
		std::vector<uint8_t> buf;
		buf.reserve(upper.size() * 4);
		bool firstLetter = true;
		for(char c : upper) {
			if(c < 'A' || c > 'Z') {
				continue;
			}
			if(firstLetter) {
				buf.push_back(OP_WORD);
				firstLetter = false;
			}
			const auto& entry = LetterPhonemesTable[c - 'A'];
			for(size_t k = 0; k < entry.len; k++) {
				buf.push_back(entry.data[k]);
			}
		}
		return buf;
	}

	bool Phonemizer::IsAllCaps(const std::string& word) {
		if(word.size() < 2) {
			return false;
		}
		for(char c : word) {
			if(c < 'A' || c > 'Z') {
				return false;
			}
		}
		return true;
	}

	std::vector<uint8_t> Phonemizer::WordToPhonStream(const std::string& upperWord) {
		if(upperWord.find(kSubwordJoin) != std::string::npos) {
			// a camel case word listed whole in the dictionary is not split
			std::string whole;
			for(char c : upperWord) {
				if(c != kSubwordJoin && c != '\'') {
					whole += c;
				}
			}
			if(DictHas(whole)) {
				return WordToPhonStream(whole);
			}
			std::vector<uint8_t> out;
			size_t		     p		= 0;
			while(p < upperWord.size()) {
				size_t e = upperWord.find(kSubwordJoin, p);
				if(e == std::string::npos) {
					e = upperWord.size();
				}
				std::string piece = upperWord.substr(p, e - p);
				p		  = e + 1;
				if(piece.empty()) {
					continue;
				}
				std::vector<uint8_t> piecePhons = WordToPhonStream(piece);
				out.insert(out.end(), piecePhons.begin(), piecePhons.end());
			}
			return out;
		}

		// Contractions are stored in the dict without apostrophes
		std::string lookupWord = upperWord;
		if(lookupWord.find('\'') != std::string::npos) {
			std::string stripped;
			stripped.reserve(lookupWord.size());
			for(char c : lookupWord) {
				if(c != '\'') {
					stripped += c;
				}
			}
			lookupWord = stripped;
		}

		// Normalizer word table bypasses the dict entirely
		const NormWordEntry* normIt = LookupNormWord(upperWord);
		if(normIt != nullptr) {
			const uint8_t*	     data = normIt->data;
			size_t		     len  = normIt->len;
			std::vector<uint8_t> nb(len + 1);
			nb[0] = OP_WORD;
			memcpy(nb.data() + 1, data, len);
			return nb;
		}

		// try dictionary directly
		uint8_t		     found[DictionaryReader_kMaxPhons];
		int32_t		     foundLen = DictionaryReader_Search(&_dict, lookupWord.data(), lookupWord.size(), found);
		std::vector<uint8_t> phons(found, found + foundLen);
		if(!phons.empty()) {
			StatDict++;
		}

		// Prefer the flite LTS model over the NRL rules when available.
		if(phons.empty() && LetterToSoundFlite_Enabled()) {
			uint8_t* fliteStress = NULL;
			uint8_t* flitePhons  = NULL;
			if(LetterToSoundFlite_Convert(upperWord.data(), upperWord.size(), &flitePhons, &fliteStress)) {
				StatLts++;
				// Splice OP_STRESS1 before each primary vowel, like dict output.
				phons.reserve(arrlenu(flitePhons) + 2);
				for(size_t i = 0; i < arrlenu(flitePhons); i++) {
					if(i < arrlenu(fliteStress) && fliteStress[i] == 1) {
						phons.push_back(OP_STRESS1);
					}
					phons.push_back(flitePhons[i]);
				}
			}
			arrfree(flitePhons);
			arrfree(fliteStress);
		}

		// spell things that even FLITE.lts fail to phonemize
		// TODO: remove legacy NRL fallback that used to be here
		if(phons.empty()) {
			phons = SpellOutAcronym(upperWord);
		}

		// Prepend OP_WORD marker
		std::vector<uint8_t> buf(phons.size() + 1);
		buf[0] = OP_WORD;
		memcpy(buf.data() + 1, phons.data(), phons.size());
		return buf;
	}

	std::vector<uint8_t> Phonemizer::NumberToPhonStream(int64_t n) {
		std::vector<uint8_t> buf;
		BuildNumberPhons(buf, n);
		return buf;
	}

	void Phonemizer::BuildNumberPhons(std::vector<uint8_t>& buf, int64_t n) {
		// "minus" via billion slot TODO: add MINUS to symbols
		if(n < 0) {
			AppendSymbol(buf, "1E3");
			BuildNumberPhons(buf, -n);
			return;
		}
		if(n == 0) {
			AppendSymbol(buf, "0");
			return;
		}

		if(n >= 1000000000LL) {
			BuildNumberPhons(buf, n / 1000000000LL);
			AppendSymbol(buf, "1E3"); // billion
			n %= 1000000000LL;
		}
		if(n >= 1000000LL) {
			BuildNumberPhons(buf, n / 1000000LL);
			AppendSymbol(buf, "1E2"); // million
			n %= 1000000LL;
		}
		if(n >= 1000LL) {
			BuildNumberPhons(buf, n / 1000LL);
			AppendSymbol(buf, "1E1"); // thousand
			n %= 1000LL;
		}
		if(n >= 100) {
			AppendDigit(buf, (int32_t)(n / 100));
			AppendSymbol(buf, "100"); // hundred
			n %= 100;
		}
		if(n >= 20) {
			AppendTens(buf, (int32_t)(n / 10));
			n %= 10;
			if(n > 0) {
				AppendDigit(buf, (int32_t)n);
			}
		} else if(n >= 10) {
			AppendTeen(buf, (int32_t)n);
		} else if(n > 0) {
			AppendDigit(buf, (int32_t)n);
		}
	}

	void Phonemizer::AppendDigit(std::vector<uint8_t>& buf, int32_t d) {
		AppendSymbol(buf, DigitNames[d]);
	}

	void Phonemizer::AppendTeen(std::vector<uint8_t>& buf, int32_t n) {
		AppendSymbol(buf, TeenNames[n - 10]);
	}

	void Phonemizer::AppendTens(std::vector<uint8_t>& buf, int32_t t) {
		AppendSymbol(buf, TensNames[t]);
	}

	void Phonemizer::AppendSymbol(std::vector<uint8_t>& buf, const std::string& sym) {
		if(buf.empty()) {
			buf.push_back(OP_WORD);
		}
		size_t	       outLen = 0;
		const uint8_t* phons  = _symbols(sym, outLen);
		if(phons == nullptr) {
			return;
		}
		buf.insert(buf.end(), phons, phons + outLen);
	}

	void Phonemizer::AppendWordTokens(std::vector<PhonemeToken>& tokens, const std::vector<uint8_t>& stream,
					  bool isContent, bool isPronoun, int64_t pitchWord) {
		int64_t pending	   = 0;
		int64_t persistent = (isPronoun ? kPronounWord : 0LL) | pitchWord;
		size_t	startIdx   = tokens.size();
		bool	hadPrimary = false;

		for(uint8_t b : stream) {
			switch(b) {
				case OP_WORD:
					pending |= kWord_Start;
					if(isContent) {
						pending |= kContent_Word;
					}
					break;
				case OP_STRESS1:
					// Function words: demote dict primary stress to secondary so they
					// don't trigger pitch peaks in the BackEnd pitch algorithm.
					if(isContent) {
						pending |= kPrimaryStress;
						hadPrimary = true;
					} else {
						pending |= kSecondaryStress;
					}
					break;
				case OP_STRESS2:
					pending |= kSecondaryStress;
					break;
				case OP_EMPHSTRESS:
					pending |= kEmphaticStress;
					break;
				case OP_SYLL:
					pending |= kSyllable_Start;
					break;
				case OP_PREP:
					pending |= kPrep_Start;
					break;
				case OP_VERB:
					pending |= kVerb_Start;
					break;
				case OP_COMMA:
				case OP_PERIOD:
				case OP_QUEST:
				case OP_EXCLAM:
				{
					PhonemeToken tok{};
					tok.Phon = (int16_t)b;
					tok.Ctrl = kTerm_Bound;
					tokens.push_back(tok);
					pending = 0;
					break;
				}
				default:
					if(b <= 55) {
						PhonemeToken tok{};
						tok.Phon = (int16_t)b;
						tok.Ctrl = pending | persistent;
						tokens.push_back(tok);
						pending = 0;
					}
					break;
			}
		}

		// Content word with only secondary stress gets promoted to primary
		if(isContent && !hadPrimary) {
			for(size_t i = startIdx; i < tokens.size(); i++) {
				if((tokens[i].Ctrl & kSecondaryStress) != 0) {
					tokens[i].Ctrl = (tokens[i].Ctrl & ~kSecondaryStress) | kPrimaryStress;
					break;
				}
			}
		}
	}

} // namespace KonTalk
