#include "../include/HeteronymResolver.h"
#include "../include/AudioProcessor.h"
#include "../include/LibraryData.h"
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>

namespace KonTalk {

	static const int16_t S1		  = 56; // OP_STRESS1
	static const int16_t S2		  = 57; // OP_STRESS2
	static const uint8_t OP_WORD_BYTE = 64; // word boundary marker

	static const uint8_t END = 255;

	// The sets are words separated and surrounded by spaces
	struct Rule {
		const char* Word;
		const char* Before;	 // the word before is in this set
		const char* After;	 // or the word after is in this set
		const char* Unless;	 // but not if the word two back is in this set
		uint8_t	    Phonemes[12]; // ends at END
	};

	// First match wins, a rule with no sets is the default and closes the word
	static const Rule Rules[] = {
	    {"LIVE", " GO GOES WENT STREAM STREAMED BROADCAST AIRED A THE ", " MUSIC CONCERT SHOW PERFORMANCE WIRE WIRES AMMUNITION AMMO BAIT ROUND FIRE BROADCAST EVENT GAME GAMES STREAM STREAMS STREAMING TV ", nullptr, {_L_, S1, _AY_, _V_, END}},
	    {"LIVE", nullptr, nullptr, nullptr, {_L_, S1, _IH_, _V_, END}},
	    {"LIVES", " THEIR OUR YOUR THE MANY SAVE SAVED LOST NINE ", nullptr, nullptr, {_L_, S1, _AY_, _V_, _Z_, END}},
	    {"LIVES", " HE SHE IT WHO ", " IN AT ON NEAR ALONE HERE THERE WITH ", nullptr, {_L_, S1, _IH_, _V_, _Z_, END}},
	    {"LIVES", nullptr, nullptr, nullptr, {_L_, S1, _AY_, _V_, _Z_, END}},
	    {"READ", " HE SHE IT WAS WERE BEEN IS ARE WIDELY WELL ", " YESTERDAY ", " DOES DID DIDN'T DOESN'T WILL CAN COULD SHOULD WOULD MUST MAY MIGHT LET HELP HELPED MAKE ", {_R_, S1, _EH_, _D_, END}},
	    {"READ", " HAD HAVE HAS ALREADY JUST NEVER I'VE YOU'VE WE'VE THEY'VE WHO'VE ", nullptr, nullptr, {_R_, S1, _EH_, _D_, END}},
	    {"READ", nullptr, nullptr, nullptr, {_R_, S1, _IY_, _D_, END}},
	    {"LEAD", " BLACK MOLTEN OF CONTAINS PENCIL ", " PIPE PIPES PAINT PENCIL POISONING BULLET BULLETS SHOT WEIGHT WEIGHTS FREE ", nullptr, {_L_, S1, _EH_, _D_, END}},
	    {"LEAD", nullptr, nullptr, nullptr, {_L_, S1, _IY_, _D_, END}},
	    {"WIND", " TO WILL CAN COULD WOULD LET LETS ", " UP DOWN BACK THROUGH AROUND ", nullptr, {_W_, S1, _AY_, _N_, _D_, END}},
	    {"WIND", nullptr, nullptr, nullptr, {_W_, S1, _IH_, _N_, _D_, END}},
	    {"WOUND", nullptr, " UP DOWN BACK AROUND THROUGH ", nullptr, {_W_, S1, _AW_, _N_, _D_, END}},
	    {"WOUND", nullptr, nullptr, nullptr, {_W_, S1, _UW_, _N_, _D_, END}},
	    {"TEAR", " A THE ONE MY HER HIS YOUR EACH EVERY SINGLE ", " DUCT DUCTS DROP DROPS GAS JERKER STAINED ", nullptr, {_T_, S1, _IH_, _R_, END}},
	    {"TEAR", nullptr, nullptr, nullptr, {_T_, S1, _EH_, _R_, END}},
	    {"BOW", " TAKE TAKES TOOK MAKE MADE GIVE GIVES GAVE DEEP ", " DOWN TO BEFORE OUT ", nullptr, {_B_, S1, _AW_, END}},
	    {"BOW", nullptr, nullptr, nullptr, {_B_, S1, _OW_, END}},
	    {"CLOSE", " VERY TOO SO QUITE FAIRLY PRETTY REALLY THAT THIS COME STAY REMAIN REMAINS IS WAS ARE WERE BE A IT'S GET GETS CAME GETTING STAYING ", " TO BY ENOUGH CALL FRIEND FRIENDS CONTACT SHAVE QUARTERS TOGETHER ", nullptr, {_K_, _L_, S1, _OW_, _S_, END}},
	    {"CLOSE", nullptr, nullptr, nullptr, {_K_, _L_, S1, _OW_, _Z_, END}},
	    {"TEARS", " HE SHE IT WHO ", " UP APART ", nullptr, {_T_, S1, _EH_, _R_, _Z_, END}},
	    {"TEARS", nullptr, nullptr, nullptr, {_T_, S1, _IH_, _R_, _Z_, END}},
	    {"WINDS", " HE SHE IT ROAD RIVER PATH TRAIL STREAM ", nullptr, nullptr, {_W_, S1, _AY_, _N_, _D_, _Z_, END}},
	    {"WINDS", nullptr, nullptr, nullptr, {_W_, S1, _IH_, _N_, _D_, _Z_, END}},
	    {"BOWS", " HE SHE ", " DOWN TO BEFORE OUT ", nullptr, {_B_, S1, _AW_, _Z_, END}},
	    {"BOWS", nullptr, nullptr, nullptr, {_B_, S1, _OW_, _Z_, END}},
	    {"SOW", " A THE OLD ", nullptr, nullptr, {_S_, S1, _AW_, END}},
	    {"SOW", nullptr, nullptr, nullptr, {_S_, S1, _OW_, END}},
	    {"DOVE", " HE SHE THEY WE I IT ", " INTO UNDER DOWN HEADFIRST ", nullptr, {_D_, S1, _OW_, _V_, END}},
	    {"DOVE", nullptr, nullptr, nullptr, {_D_, S1, _AH_, _V_, END}},
	    {"BASS", " SEA LARGEMOUTH SMALLMOUTH STRIPED CAUGHT ", " FISH FISHING BOAT ", nullptr, {_B_, S1, _AE_, _S_, END}},
	    {"BASS", nullptr, nullptr, nullptr, {_B_, S1, _EY_, _S_, END}},
	    {"MINUTE", " VERY SO TOO ", " DETAIL DETAILS AMOUNT AMOUNTS QUANTITIES TRACES PARTICLES ", nullptr, {_M_, _AY_, _N_, S1, _UW_, _T_, END}},
	    {"MINUTE", nullptr, nullptr, nullptr, {_M_, S1, _IH_, _N_, _AX_, _T_, END}},
	    {"POLISH", nullptr, " LANGUAGE PEOPLE ARMY GOVERNMENT FOOD BORDER SAUSAGE ", nullptr, {_P_, S1, _OW_, _L_, _IH_, _SH_, END}},
	    {"POLISH", nullptr, nullptr, nullptr, {_P_, S1, _AA_, _L_, _IH_, _SH_, END}},
	    {"CONTENT", " IS WAS ARE WERE BE AM FEEL FELT QUITE PERFECTLY ", nullptr, nullptr, {_K_, _AX_, _N_, _T_, S1, _EH_, _N_, _T_, END}},
	    {"CONTENT", nullptr, nullptr, nullptr, {_K_, S1, _AA_, _N_, _T_, _EH_, _N_, _T_, END}},
	    {"RESUME", " A MY YOUR HIS HER THE ", nullptr, nullptr, {_R_, S1, _EH_, _Z_, _AX_, _M_, S2, _EY_, END}},
	    {"RESUME", nullptr, nullptr, nullptr, {_R_, _IX_, _Z_, S1, _UW_, _M_, END}},
	    {"USED", " IS ARE WAS WERE BE BEEN BEING ", nullptr, nullptr, {_Y_, S1, _UW_, _Z_, _D_, END}},
	    {"USED", " GET GETS GOT GETTING GROWN ", nullptr, nullptr, {_Y_, S1, _UW_, _S_, _T_, END}},
	    {"USED", nullptr, nullptr, nullptr, {_Y_, S1, _UW_, _Z_, _D_, END}},
	};

	static const uint8_t UsedTo[] = {_Y_, S1, _UW_, _S_, _T_, END};

	static bool OneOf(const std::string* w, const char* set) {
		return w != nullptr && set != nullptr && std::strstr(set, (" " + *w + " ").c_str()) != nullptr;
	}

	static std::vector<uint8_t> Stream(const uint8_t* phonemes) {
		std::vector<uint8_t> out(1, OP_WORD_BYTE);
		while(*phonemes != END) {
			out.push_back(*phonemes++);
		}
		return out;
	}

	// Noun or adjective against verb. These share one set of cues and cover the S form.
	struct NounVerb {
		const char*	     Word;
		uint8_t		     Noun[16]; // ends at END
		uint8_t		     Verb[16];
		bool		     DefaultVerb;
	};

	static const NounVerb NounVerbs[] = {
	    {"RECORD", {_R_, S1, _EH_, _K_, _ER_, _D_, END}, {_R_, _IX_, _K_, S1, _AO_, _R_, _D_, END}, false},
	    {"OBJECT", {S1, _AA_, _B_, _JH_, _EH_, _K_, _T_, END}, {_AX_, _B_, _JH_, S1, _EH_, _K_, _T_, END}, false},
	    {"SUBJECT", {_S_, S1, _AH_, _B_, _JH_, _IX_, _K_, _T_, END}, {_S_, _AX_, _B_, _JH_, S1, _EH_, _K_, _T_, END}, false},
	    {"PROJECT", {_P_, _R_, S1, _AA_, _JH_, _EH_, _K_, _T_, END}, {_P_, _R_, _AX_, _JH_, S1, _EH_, _K_, _T_, END}, false},
	    {"PRESENT", {_P_, _R_, S1, _EH_, _Z_, _AX_, _N_, _T_, END}, {_P_, _R_, _IX_, _Z_, S1, _EH_, _N_, _T_, END}, false},
	    {"PRODUCE", {_P_, _R_, S1, _OW_, _D_, _UW_, _S_, END}, {_P_, _R_, _AX_, _D_, S1, _UW_, _S_, END}, true},
	    {"PERMIT", {_P_, S1, _ER_, _M_, _IX_, _T_, END}, {_P_, _ER_, _M_, S1, _IH_, _T_, END}, true},
	    {"PERFECT", {_P_, S1, _ER_, _F_, _IX_, _K_, _T_, END}, {_P_, _ER_, _F_, S1, _EH_, _K_, _T_, END}, false},
	    {"USE", {_Y_, S1, _UW_, _S_, END}, {_Y_, S1, _UW_, _Z_, END}, true},
	    {"EXCUSE", {_IX_, _K_, _S_, _K_, _Y_, S1, _UW_, _S_, END}, {_IX_, _K_, _S_, _K_, _Y_, S1, _UW_, _Z_, END}, true},
	    {"ABUSE", {_AX_, _B_, _Y_, S1, _UW_, _S_, END}, {_AX_, _B_, _Y_, S1, _UW_, _Z_, END}, false},
	    {"REFUSE", {_R_, S1, _EH_, _F_, _Y_, _UW_, _S_, END}, {_R_, _IX_, _F_, _Y_, S1, _UW_, _Z_, END}, true},
	    {"CONDUCT", {_K_, S1, _AA_, _N_, _D_, _AX_, _K_, _T_, END}, {_K_, _AX_, _N_, _D_, S1, _AH_, _K_, _T_, END}, true},
	    {"CONTRACT", {_K_, S1, _AA_, _N_, _T_, _R_, S2, _AE_, _K_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, S1, _AE_, _K_, _T_, END}, false},
	    {"CONTRAST", {_K_, S1, _AA_, _N_, _T_, _R_, _AE_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, _R_, S1, _AE_, _S_, _T_, END}, false},
	    {"CONFLICT", {_K_, S1, _AA_, _N_, _F_, _L_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _F_, _L_, S1, _IH_, _K_, _T_, END}, false},
	    {"CONTEST", {_K_, S1, _AA_, _N_, _T_, _EH_, _S_, _T_, END}, {_K_, _AX_, _N_, _T_, S1, _EH_, _S_, _T_, END}, false},
	    {"CONVERT", {_K_, S1, _AA_, _N_, _V_, _ER_, _T_, END}, {_K_, _AX_, _N_, _V_, S1, _ER_, _T_, END}, true},
	    {"CONVICT", {_K_, S1, _AA_, _N_, _V_, _IX_, _K_, _T_, END}, {_K_, _AX_, _N_, _V_, S1, _IH_, _K_, _T_, END}, true},
	    {"SUSPECT", {_S_, S1, _AH_, _S_, _P_, _EH_, _K_, _T_, END}, {_S_, _AX_, _S_, _P_, S1, _EH_, _K_, _T_, END}, true},
	    {"INCREASE", {S1, _IH_, _N_, _K_, _R_, S2, _IY_, _S_, END}, {_IX_, _N_, _K_, _R_, S1, _IY_, _S_, END}, false},
	    {"DECREASE", {_D_, S1, _IY_, _K_, _R_, S2, _IY_, _S_, END}, {_D_, _IX_, _K_, _R_, S1, _IY_, _S_, END}, false},
	    {"INSULT", {S1, _IH_, _N_, _S_, _AX_, _L_, _T_, END}, {_IX_, _N_, _S_, S1, _AH_, _L_, _T_, END}, false},
	    {"REBEL", {_R_, S1, _EH_, _B_, _AX_, _L_, END}, {_R_, _IX_, _B_, S1, _EH_, _L_, END}, false},
	    {"REJECT", {_R_, S1, _IY_, _JH_, _EH_, _K_, _T_, END}, {_R_, _IX_, _JH_, S1, _EH_, _K_, _T_, END}, true},
	    {"EXTRACT", {S1, _EH_, _K_, _S_, _T_, _R_, S2, _AE_, _K_, _T_, END}, {_IX_, _K_, _S_, _T_, _R_, S1, _AE_, _K_, _T_, END}, false},
	    {"IMPORT", {S1, _IH_, _M_, _P_, _AO_, _R_, _T_, END}, {_IX_, _M_, _P_, S1, _AO_, _R_, _T_, END}, false},
	    {"EXPORT", {S1, _EH_, _K_, _S_, _P_, _AO_, _R_, _T_, END}, {_IX_, _K_, _S_, _P_, S1, _AO_, _R_, _T_, END}, false},
	    {"PROGRESS", {_P_, _R_, S1, _AA_, _G_, _R_, S2, _EH_, _S_, END}, {_P_, _R_, _AX_, _G_, _R_, S1, _EH_, _S_, END}, false},
	    {"PROTEST", {_P_, _R_, S1, _OW_, _T_, S2, _EH_, _S_, _T_, END}, {_P_, _R_, _AX_, _T_, S1, _EH_, _S_, _T_, END}, false},
	    {"TRANSFER", {_T_, _R_, S1, _AE_, _N_, _S_, _F_, _ER_, END}, {_T_, _R_, _AE_, _N_, _S_, _F_, S1, _ER_, END}, false},
	    {"TRANSPORT", {_T_, _R_, S1, _AE_, _N_, _S_, _P_, _AO_, _R_, _T_, END}, {_T_, _R_, _AE_, _N_, _S_, _P_, S1, _AO_, _R_, _T_, END}, false},
	    {"DESERT", {_D_, S1, _EH_, _Z_, _ER_, _T_, END}, {_D_, _IX_, _Z_, S1, _ER_, _T_, END}, false},
	    {"ATTRIBUTE", {S1, _AE_, _T_, _R_, _AX_, _B_, _Y_, S2, _UW_, _T_, END}, {_AX_, _T_, _R_, S1, _IH_, _B_, _Y_, _UW_, _T_, END}, false},
	    {"SEPARATE", {_S_, S1, _EH_, _P_, _ER_, _AX_, _T_, END}, {_S_, S1, _EH_, _P_, _ER_, S2, _EY_, _T_, END}, false},
	    {"ESTIMATE", {S1, _EH_, _S_, _T_, _AX_, _M_, _AX_, _T_, END}, {S1, _EH_, _S_, _T_, _AX_, _M_, S2, _EY_, _T_, END}, false},
	    {"MODERATE", {_M_, S1, _AA_, _D_, _ER_, _AX_, _T_, END}, {_M_, S1, _AA_, _D_, _ER_, S2, _EY_, _T_, END}, false},
	    {"ALTERNATE", {S1, _AO_, _L_, _T_, _ER_, _N_, _AX_, _T_, END}, {S1, _AO_, _L_, _T_, _ER_, _N_, S2, _EY_, _T_, END}, false},
	    {"DUPLICATE", {_D_, S1, _UW_, _P_, _L_, _AX_, _K_, _AX_, _T_, END}, {_D_, S1, _UW_, _P_, _L_, _AX_, _K_, S2, _EY_, _T_, END}, false},
	    {"GRADUATE", {_G_, _R_, S1, _AE_, _JH_, _AX_, _W_, _AX_, _T_, END}, {_G_, _R_, S1, _AE_, _JH_, _AX_, _W_, S2, _EY_, _T_, END}, false},
	    {"DELIBERATE", {_D_, _IX_, _L_, S1, _IH_, _B_, _ER_, _AX_, _T_, END}, {_D_, _IX_, _L_, S1, _IH_, _B_, _ER_, S2, _EY_, _T_, END}, false},
	    {"ELABORATE", {_IX_, _L_, S1, _AE_, _B_, _R_, _AX_, _T_, END}, {_IX_, _L_, S1, _AE_, _B_, _ER_, S2, _EY_, _T_, END}, false},
	    {"APPROPRIATE", {_AX_, _P_, _R_, S1, _OW_, _P_, _R_, _IY_, _AX_, _T_, END}, {_AX_, _P_, _R_, S1, _OW_, _P_, _R_, _IY_, S2, _EY_, _T_, END}, false},
	    {"ASSOCIATE", {_AX_, _S_, S1, _OW_, _S_, _IY_, _AX_, _T_, END}, {_AX_, _S_, S1, _OW_, _S_, _IY_, S2, _EY_, _T_, END}, false},
	    {"ADVOCATE", {S1, _AE_, _D_, _V_, _AX_, _K_, _AX_, _T_, END}, {S1, _AE_, _D_, _V_, _AX_, _K_, S2, _EY_, _T_, END}, false},
	    {"DELEGATE", {_D_, S1, _EH_, _L_, _AX_, _G_, _AX_, _T_, END}, {_D_, S1, _EH_, _L_, _AX_, _G_, S2, _EY_, _T_, END}, false},
	};

	static bool IsDeterminer(const std::string* w) {
		return OneOf(w, " A AN THE THIS THESE THOSE MY YOUR HIS HER ITS OUR THEIR NO ANY SOME EACH EVERY ANOTHER ");
	}

	static bool IsNounCue(const std::string* w) {
		return IsDeterminer(w) || OneOf(w, " OF IN FOR ON WITH FROM BY GOOD BETTER BEST MUCH LITTLE NEW OLD COMMON SINGLE FAIR PERSONAL PUBLIC FIRST LAST NEXT IS ARE WAS WERE VERY ");
	}

	static bool IsVerbCue(const std::string* w) {
		return OneOf(w, " TO WILL WOULD CAN COULD MAY MIGHT MUST SHALL SHOULD CANNOT DO DID DOES DON'T DIDN'T DOESN'T WON'T CAN'T COULDN'T WOULDN'T SHOULDN'T I WE YOU THEY I'LL WE'LL YOU'LL THEY'LL HE'LL SHE'LL LET'S PLEASE WHO HELP ");
	}

	// Helping verbs take a bare verb after their object, as in "let her record"
	static bool IsHelper(const std::string* w) {
		return OneOf(w, " LET LETS HELP HELPS HELPED MAKE MAKES MADE ");
	}

	static bool IsNounVerbVerb(const NounVerb& nv, bool plural, const std::string* prev2, const std::string* prev, const std::string* next) {
		if(IsNounCue(prev)) {
			return !plural && OneOf(prev, " HER ") && IsHelper(prev2);
		}
		if(plural) {
			return OneOf(prev, " HE SHE IT WHO WHICH NOBODY SOMEONE EVERYONE ") || (nv.DefaultVerb && (IsDeterminer(next) || OneOf(next, " ONLY IT THEM ")));
		}
		// "does not record" against "is not perfect"
		if(OneOf(prev, " NOT ALSO ") && IsVerbCue(prev2) && !OneOf(prev2, " I WE YOU THEY WHO ")) {
			return true;
		}
		if(IsVerbCue(prev) || (IsHelper(prev2) && OneOf(prev, " HIM THEM US ME IT "))) {
			return true;
		}
		if(OneOf(next, " OF ")) {
			return false;
		}
		// Imperative
		bool start = prev == nullptr || OneOf(prev, " AND THEN OR ALWAYS NEVER ALSO ");
		if(start && (IsDeterminer(next) || OneOf(next, " IT THEM "))) {
			return true;
		}
		return nv.DefaultVerb;
	}

	static std::vector<uint8_t> NounVerbStream(const uint8_t* base, bool plural) {
		std::vector<uint8_t> out = Stream(base);
		if(plural) {
			uint8_t last	 = out.back();
			bool	sibilant = last == _S_ || last == _Z_;
			if(sibilant) {
				out.push_back(_IX_);
			}
			out.push_back((!sibilant && (last == _T_ || last == _K_ || last == _P_)) ? _S_ : _Z_);
		}
		return out;
	}

	// Returns the full phoneme stream (OP_WORD + phonemes) if a rule matches, otherwise return null
	std::vector<uint8_t> HeteronymResolver::Resolve(const std::vector<std::string>& words, int32_t index) {
		const std::string& word = words[index];
		const std::string* prev2 = (index > 1) ? &words[index - 2] : nullptr;
		const std::string* prev	 = (index > 0) ? &words[index - 1] : nullptr;
		const std::string* next	 = (index < (int32_t)words.size() - 1) ? &words[index + 1] : nullptr;

		// "he used to go" against "a tool used to cut"
		if(word == "USED" && OneOf(next, " TO ") && OneOf(prev, " I YOU WE HE SHE IT THEY THERE WHO PEOPLE ")) {
			return Stream(UsedTo);
		}

		for(const Rule& rule : Rules) {
			if(word != rule.Word) {
				continue;
			}
			bool isDefault = rule.Before == nullptr && rule.After == nullptr;
			if(isDefault || (!OneOf(prev2, rule.Unless) && (OneOf(prev, rule.Before) || OneOf(next, rule.After)))) {
				return Stream(rule.Phonemes);
			}
		}

		bool plural = word.size() > 1 && word.back() == 'S';
		for(const NounVerb& nv : NounVerbs) {
			bool pl = plural && word.compare(0, word.size() - 1, nv.Word) == 0;
			if(pl || word == nv.Word) {
				return NounVerbStream(IsNounVerbVerb(nv, pl, prev2, prev, next) ? nv.Verb : nv.Noun, pl);
			}
		}
		return {};
	}

} // namespace KonTalk
