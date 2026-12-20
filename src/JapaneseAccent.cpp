#include "../include/JapaneseAccent.hpp"
#include <cstdlib>
#include <cstring>
#include "../include/JapaneseParser.hpp"

namespace KonTalk {

	// word classes by NAIST-jdic pos-id.def
	static bool Between(uint16_t pos, int lo, int hi) {
		return pos >= lo && pos <= hi;
	}
	static bool IsSymbol(uint16_t p) {
		return Between(p, 3, 9);
	}
	static bool IsAdjective(uint16_t p) {
		return Between(p, 10, 12);
	}
	static bool IsParticle(uint16_t p) {
		return Between(p, 13, 24);
	}
	static bool IsAuxiliary(uint16_t p) {
		return p == 25;
	}
	static bool IsPrefix(uint16_t p) {
		return Between(p, 27, 30);
	}
	static bool IsVerb(uint16_t p) {
		return Between(p, 31, 33);
	}
	static bool IsNoun(uint16_t p) {
		return Between(p, 36, 67);
	}
	static bool IsSuffix(uint16_t p) {
		return p == 11 || p == 32 || Between(p, 50, 58);
	}
	// adverb, conjunction, adnominal
	static bool StandsAlone(uint16_t p) {
		return p == 34 || p == 35 || p == 26 || p == 68;
	}
	static const uint16_t kConjunctiveParticle = 18;
	static const uint16_t kAdjectiveDependent  = 12;
	static const uint16_t kVerbDependent	   = 33;
	static const uint16_t kVerbalNoun	   = 36;
	static const uint16_t kAdjectivalNoun	   = 40;
	static const uint16_t kSurname		   = 43;
	static const uint16_t kGivenName	   = 44;
	static const uint16_t kAdverbialNoun	   = 67;

	static const char* ClassName(uint16_t p) {
		if(IsNoun(p)) return "\xE5\x90\x8D\xE8\xA9\x9E";					     // noun
		if(IsVerb(p)) return "\xE5\x8B\x95\xE8\xA9\x9E";					     // verb
		if(IsAdjective(p)) return "\xE5\xBD\xA2\xE5\xAE\xB9\xE8\xA9\x9E";		     // adjective
		if(IsAuxiliary(p)) return "\xE5\x8A\xA9\xE5\x8B\x95\xE8\xA9\x9E";		     // auxiliary verb
		if(IsParticle(p)) return "\xE5\x8A\xA9\xE8\xA9\x9E";				     // particle
		return "";
	}

	static bool IsContinuative(const JapaneseWord& w) {
		return std::strncmp(w.form, "\xE9\x80\xA3\xE7\x94\xA8", 6) == 0;
	}

	// Rules 1 to 18 of njd_set_accent_phrase, later rules win.
	static bool Joins(const std::string& text, const JapaneseWord& prev, const JapaneseWord& w) {
		const uint16_t a = prev.pos, b = w.pos;
		if(w.compoundUnit) return false;

		bool join = true;
		if(IsAdjective(a) && IsNoun(b)) join = false;
		if(a == kAdjectivalNoun && IsNoun(b)) join = false;
		if(IsVerb(a) && (IsAdjective(b) || IsNoun(b))) join = false;
		if(StandsAlone(a) || StandsAlone(b)) join = false;
		if(a == kAdverbialNoun || b == kAdverbialNoun) join = false;
		if(IsAuxiliary(b) || IsParticle(b)) join = true;
		if((IsAuxiliary(a) || IsParticle(a)) && !IsAuxiliary(b) && !IsParticle(b)) join = false;
		if(IsSuffix(a) && IsNoun(b)) join = false;
		if(b == kAdjectiveDependent) {
			if((IsVerb(a) || IsAdjective(a)) && IsContinuative(prev)) join = true;
			if(a == kConjunctiveParticle) {
				std::string s = text.substr(prev.begin, prev.len);
				if(s == "\xE3\x81\xA6" || s == "\xE3\x81\xA7") join = true; // te, de
			}
		}
		if(b == kVerbDependent && ((IsVerb(a) && IsContinuative(prev)) || a == kVerbalNoun)) join = true;
		if(IsNoun(a) && (IsVerb(b) || IsAdjective(b) || b == kAdjectivalNoun)) join = false;
		if(IsSymbol(a) || IsSymbol(b)) join = false;
		if(IsPrefix(b)) join = false;
		if(a == kSurname && IsNoun(b)) join = false;
		if(IsNoun(a) && b == kGivenName) join = false;
		if(IsSuffix(b)) join = true;
		return join;
	}

	// The rule that applies after a word of this class, "class%rule@add" parts separated by slashes.
	static std::string PickRule(const char* rules, const char* prevClass, int32_t& add) {
		add = 0;
		for(const char* p = rules; *p != 0;) {
			const char* end = std::strchr(p, '/');
			std::string part(p, end != nullptr ? (size_t)(end - p) : std::strlen(p));
			p		= end != nullptr ? end + 1 : p + part.size();
			size_t percent	= part.find('%');
			if(percent != std::string::npos && std::strstr(prevClass, part.substr(0, percent).c_str()) == nullptr) {
				continue;
			}
			if(percent != std::string::npos) part = part.substr(percent + 1);
			size_t at = part.find('@');
			if(at != std::string::npos) {
				add  = std::atoi(part.c_str() + at + 1);
				part = part.substr(0, at);
			}
			return part;
		}
		return "*";
	}

	bool JapaneseAccent::StartsMora(uint32_t cp) {
		if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
		bool small = cp == 0x3041 || cp == 0x3043 || cp == 0x3045 || cp == 0x3047 || cp == 0x3049 ||
			     cp == 0x3083 || cp == 0x3085 || cp == 0x3087 || cp == 0x308E;
		return !small && ((cp >= 0x3041 && cp <= 0x3096) || cp == 0x30FC);
	}

	int32_t JapaneseAccent::CountMoras(const std::string& kana) {
		const unsigned char* s	   = reinterpret_cast<const unsigned char*>(kana.data());
		int32_t		     moras = 0;
		for(size_t i = 0; i < kana.size();) {
			if(StartsMora(JapaneseParser::Utf8Decode(s, kana.size(), i))) moras++;
		}
		return moras;
	}

	std::vector<JapaneseAccentPhrase> JapaneseAccent::Phrases(const std::string& text,
								  const std::vector<JapaneseWord>& words) {
		std::vector<JapaneseAccentPhrase> out;
		for(size_t i = 0; i < words.size(); i++) {
			const JapaneseWord& w	   = words[i];
			int32_t		    moras  = CountMoras(w.unknown ? text.substr(w.begin, w.len) : w.pron);
			int32_t		    accent = w.accent == 255 ? 0 : w.accent;
			if(i == 0 || !Joins(text, words[i - 1], w)) {
				JapaneseAccentPhrase p;
				p.firstWord = (uint32_t)i;
				p.wordCount = 1;
				p.moras	    = moras;
				p.accent    = accent;
				out.push_back(p);
				continue;
			}

			JapaneseAccentPhrase& p = out.back();
			int32_t		      add;
			std::string	      rule = PickRule(w.rule, ClassName(words[i - 1].pos), add);
			if(rule == "F2") {
				if(p.accent == 0) p.accent = p.moras + add;
			} else if(rule == "F3") {
				if(p.accent != 0) p.accent = p.moras + add;
			} else if(rule == "F4") {
				p.accent = p.moras + add;
			} else if(rule == "F5" || rule == "C4" || rule == "P6") {
				p.accent = 0;
			} else if(rule == "C1") {
				p.accent = p.moras + accent;
			} else if(rule == "C2") {
				p.accent = p.moras + 1;
			} else if(rule == "C3") {
				p.accent = p.moras;
			} else if(rule == "P1") {
				p.accent = accent == 0 ? 0 : p.moras + accent;
			} else if(rule == "P2") {
				p.accent = p.moras + (accent == 0 ? 1 : accent);
			} else if(rule == "P14") {
				if(accent != 0) p.accent = p.moras + accent;
			}
			p.moras += moras;
			p.wordCount++;
		}
		return out;
	}

} // namespace KonTalk
