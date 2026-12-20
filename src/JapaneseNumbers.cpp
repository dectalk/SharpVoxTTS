#include "../include/JapaneseNumbers.hpp"

#include <cstdint>
#include <string>

namespace KonTalk {
	namespace {
		const char* const kDigitKana[] = {
		    "れい", "いち", "に", "さん", "よん", "ご", "ろく", "なな", "はち", "きゅう"};

		const char* const kThousands[] = {
		    "", "せん", "にせん", "さんぜん", "よんせん", "ごせん", "ろくせん", "ななせん", "はっせん", "きゅうせん"};

		const char* const kHundreds[] = {
		    "", "ひゃく", "にひゃく", "さんびゃく", "よんひゃく", "ごひゃく", "ろっぴゃく", "ななひゃく", "はっぴゃく", "きゅうひゃく"};

		const char* const kTens[] = {
		    "", "じゅう", "にじゅう", "さんじゅう", "よんじゅう", "ごじゅう", "ろくじゅう", "ななじゅう", "はちじゅう", "きゅうじゅう"};

		// big units by 4 digit group index, group 1 = 10^4 up to group 4 = 10^16.
		const char* const kBigUnits[] = {"", "まん", "おく", "ちょう", "けい"};

		bool IsDigit(char c) {
			return c >= '0' && c <= '9';
		}

		bool IsAsciiAlnum(char c) {
			return IsDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
		}

		std::string DigitString(const std::string& digits) {
			std::string out;
			for(char c : digits) {
				if(IsDigit(c)) {
					out += kDigitKana[c - '0'];
				}
			}
			return out;
		}

		// 1..9999.
		std::string ReadGroup(int32_t n) {
			std::string out;
			if(n <= 0 || n > 9999) {
				return out;
			}
			out += kThousands[n / 1000];
			out += kHundreds[(n / 100) % 10];
			out += kTens[(n / 10) % 10];
			const int32_t ones = n % 10;
			if(ones != 0) {
				out += kDigitKana[ones];
			}
			return out;
		}

		struct Ending {
			const char* from;
			const char* to;
		};

		// unit index 1..4. MAN and OKU add no change. CHOU geminates after ICHI, HACHI, JUU, KEI also after ROKU and HYAKU.
		std::string AttachBigUnit(const std::string& reading, int32_t unitIndex) {
			if(unitIndex <= 0 || unitIndex > 4) {
				return reading;
			}
			if(unitIndex <= 2) {
				return reading + kBigUnits[unitIndex];
			}
			static const Ending kChouEndings[] = {
			    {"じゅう", "じゅっ"}, {"いち", "いっ"}, {"はち", "はっ"}};
			static const Ending kKeiEndings[] = {
			    {"じゅう", "じゅっ"}, {"ひゃく", "ひゃっ"}, {"いち", "いっ"}, {"ろく", "ろっ"}, {"はち", "はっ"}};
			std::string body = reading;
			const Ending* endings = unitIndex == 3 ? kChouEndings : kKeiEndings;
			const size_t   count   = unitIndex == 3 ? sizeof(kChouEndings) / sizeof(kChouEndings[0])
							       : sizeof(kKeiEndings) / sizeof(kKeiEndings[0]);
			for(size_t i = 0; i < count; i++) {
				const std::string from = endings[i].from;
				if(body.size() >= from.size() && body.compare(body.size() - from.size(), from.size(), from) == 0) {
					body.replace(body.size() - from.size(), from.size(), endings[i].to);
					break;
				}
			}
			return body + kBigUnits[unitIndex];
		}

		std::string ReadInteger(const std::string& digits) {
			if(digits.empty()) {
				return "れい";
			}
			// leading zeros and very long digit strings are read digit by digit
			if(digits.size() > 20 || (digits.size() > 1 && digits[0] == '0')) {
				return DigitString(digits);
			}
			// fplit from the right into groups of four
			int32_t groups[5]  = {0, 0, 0, 0, 0};
			int32_t groupIndex = 0;
			for(size_t end = digits.size(); end > 0 && groupIndex < 5;) {
				size_t	start = end > 4 ? end - 4 : 0;
				int32_t value = 0;
				for(size_t i = start; i < end; i++) {
					value = value * 10 + (digits[i] - '0');
				}
				groups[groupIndex++] = value;
				end			 = start;
			}
			std::string out;
			for(int32_t gi = groupIndex - 1; gi >= 0; gi--) {
				if(groups[gi] == 0) {
					continue;
				}
				std::string part = ReadGroup(groups[gi]);
				if(gi > 0) {
					part = AttachBigUnit(part, gi);
				}
				out += part;
			}
			return out.empty() ? "れい" : out;
		}

		// Unsigned number at pos, with optional thousands commas and decimal fraction
		bool ParseUnsigned(const std::string& s, size_t pos, size_t& end, std::string& intDigits,
				   std::string& fracDigits, bool& hasPoint) {
			size_t	     p = pos;
			std::string first;
			while(p < s.size() && IsDigit(s[p])) {
				first += s[p++];
			}
			if(first.empty()) {
				return false;
			}
			intDigits = first;
			// commas count only with 1-3 first digits and three-digit groups
			if(p < s.size() && s[p] == ',' && first.size() <= 3) {
				size_t	    q = p;
				std::string collected;
				bool	    ok = true;
				while(q < s.size() && s[q] == ',') {
					if(q + 3 >= s.size() || !IsDigit(s[q + 1]) || !IsDigit(s[q + 2]) || !IsDigit(s[q + 3]) ||
					   (q + 4 < s.size() && IsDigit(s[q + 4]))) {
						ok = false;
						break;
					}
					collected += s.substr(q + 1, 3);
					q += 4;
				}
				if(ok) {
					intDigits += collected;
					p = q;
				}
			}
			hasPoint = false;
			fracDigits.clear();
			if(p < s.size() && s[p] == '.') {
				std::string frac;
				size_t	    q = p + 1;
				while(q < s.size() && IsDigit(s[q])) {
					frac += s[q++];
				}
				if(!frac.empty()) {
					hasPoint   = true;
					fracDigits = frac;
					p	   = q;
				}
			}
			end = p;
			return true;
		}

		std::string ReadUnsigned(const std::string& intDigits, const std::string& fracDigits, bool hasPoint) {
			std::string out = ReadInteger(intDigits);
			if(hasPoint) {
				out += "てん";
				out += DigitString(fracDigits);
			}
			return out;
		}

		// full width digit or separator at s[i] to ASCII, advances i past it
		bool FoldChar(const std::string& s, size_t& i, char& out) {
			if(i + 2 >= s.size()) {
				return false;
			}
			const unsigned char b0 = (unsigned char)s[i];
			const unsigned char b1 = (unsigned char)s[i + 1];
			const unsigned char b2 = (unsigned char)s[i + 2];
			if(b0 != 0xEF || b1 != 0xBC) {
				return false;
			}
			if(b2 >= 0x90 && b2 <= 0x99) { // U+FF10-U+FF19 full-width digits
				out = (char)('0' + (b2 - 0x90));
				i += 3;
				return true;
			}
			switch(b2) {
				case 0x8C:
					out = ',';
					i += 3;
					return true; // U+FF0C fullwidth comma
				case 0x8D:
					out = '-';
					i += 3;
					return true; // U+FF0D fullwidth minus
				case 0x8E:
					out = '.';
					i += 3;
					return true; // U+FF0E fullwidth period
				default:
					return false;
			}
		}

		std::string FoldFullNumberChars(const std::string& text) {
			std::string out;
			out.reserve(text.size());
			for(size_t i = 0; i < text.size();) {
				char   folded = 0;
				size_t next   = i;
				if(FoldChar(text, next, folded)) {
					out += folded;
					i = next;
				} else {
					out += text[i++];
				}
			}
			return out;
		}
	} // namespace

	std::string JapaneseNumbers::ToKana(const std::string& number) {
		if(number.empty()) {
			return "";
		}
		size_t pos	= 0;
		bool   negative = false;
		if(number[pos] == '-') {
			negative = true;
			pos++;
		}
		std::string intDigits, fracDigits;
		bool	    hasPoint = false;
		size_t	    end	     = pos;
		if(!ParseUnsigned(number, pos, end, intDigits, fracDigits, hasPoint) || end != number.size()) {
			return "";
		}
		std::string out;
		if(negative) {
			out += "まいなす";
		}
		out += ReadUnsigned(intDigits, fracDigits, hasPoint);
		return out;
	}

	std::string JapaneseNumbers::ReplaceNumbers(const std::string& text) {
		const std::string folded = FoldFullNumberChars(text);
		std::string	  out;
		out.reserve(folded.size());
		for(size_t i = 0; i < folded.size();) {
			size_t pos	= i;
			bool   negative = false;
			// A minus sign only counts when it is not glued to a word or another number.
			if(folded[pos] == '-' && pos + 1 < folded.size() && IsDigit(folded[pos + 1]) &&
			   (pos == 0 || !IsAsciiAlnum(folded[pos - 1]))) {
				negative = true;
				pos++;
			}
			if(!IsDigit(folded[pos])) {
				out += folded[i++];
				continue;
			}
			std::string intDigits, fracDigits;
			bool	    hasPoint = false;
			size_t	    end	     = pos;
			if(!ParseUnsigned(folded, pos, end, intDigits, fracDigits, hasPoint)) {
				out += folded[i++];
				continue;
			}
			if(negative) {
				out += "まいなす";
			}
			out += ReadUnsigned(intDigits, fracDigits, hasPoint);
			i = end;
		}
		return out;
	}

} // namespace KonTalk
