#include "../include/SpanishNumbers.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace KonTalk {
	namespace {
		const char* const kSmall[] = {
		    "cero", "uno", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve",
		    "diez", "once", "doce", "trece", "catorce", "quince", "dieciséis", "diecisiete",
		    "dieciocho", "diecinueve", "veinte", "veintiuno", "veintidós", "veintitrés",
		    "veinticuatro", "veinticinco", "veintiséis", "veintisiete", "veintiocho", "veintinueve"};

		const char* const kTens[] = {
		    "treinta", "cuarenta", "cincuenta", "sesenta", "setenta", "ochenta", "noventa"};

		const char* const kHundreds[] = {
		    "doscientos", "trescientos", "cuatrocientos", "quinientos",
		    "seiscientos", "setecientos", "ochocientos", "novecientos"};

		// big units by 6 digit group index, group 1 = 10^6 up to group 4 = 10^24.
		const char* const kUnits[]   = {"", "millón", "billón", "trillón", "cuatrillón"};
		const char* const kPlurals[] = {"", "millones", "billones", "trillones", "cuatrillones"};

		const int32_t kMaxGroups = 5;

		bool IsDigit(char c) {
			return c >= '0' && c <= '9';
		}

		// true when the byte before index i ends a letter, including UTF-8 accents
		bool IsWordByteBefore(const std::string& s, size_t i) {
			if(i == 0) {
				return false;
			}
			const unsigned char u = (unsigned char)s[i - 1];
			if((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')) {
				return true;
			}
			return u >= 0x80 && u <= 0xBF && i > 1 && (unsigned char)s[i - 2] == 0xC3;
		}

		// true when the byte at index i starts a letter or another UTF-8 character
		bool IsWordByteAfter(const std::string& s, size_t i) {
			const unsigned char u = (unsigned char)s[i];
			return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u >= 0xC0;
		}

		std::string DigitString(const std::string& digits) {
			static const char* const kDigits[] = {
			    "cero", "uno", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve"};
			std::string out;
			for(char c : digits) {
				if(!IsDigit(c)) {
					continue;
				}
				if(!out.empty()) {
					out += ' ';
				}
				out += kDigits[c - '0'];
			}
			return out;
		}

		// uno to un, veintiuno to veintiún before a masculine noun such as mil or millón
		std::string ApocopeUno(const std::string& s) {
			if(s == "uno") {
				return "un";
			}
			if(s == "veintiuno") {
				return "veintiún";
			}
			const std::string kTwentyOne = "veintiuno";
			if(s.size() > kTwentyOne.size() &&
			   s.compare(s.size() - kTwentyOne.size(), kTwentyOne.size(), kTwentyOne) == 0 &&
			   s[s.size() - kTwentyOne.size() - 1] == ' ') {
				return s.substr(0, s.size() - kTwentyOne.size()) + "veintiún";
			}
			if(s.size() > 4 && s.compare(s.size() - 4, 4, " uno") == 0) {
				return s.substr(0, s.size() - 3) + "un";
			}
			return s;
		}

		// uno becomes un before units and common masculine counting nouns
		bool BeforeMasculineUnit(const std::string& s, size_t pos) {
			static const char* const kUnits[] = {"peso", "dólar", "euro", "centavo", "grado", "año", "día", "mes", "minuto", "segundo", "kilo", "metro", "litro"};
			while(pos < s.size() && s[pos] == ' ') {
				pos++;
			}
			for(const char* unit : kUnits) {
				const size_t len = std::strlen(unit);
				if(s.compare(pos, len, unit) == 0) {
					return true;
				}
			}
			return false;
		}

		// 0..999.
		std::string ReadHundreds(int32_t n) {
			if(n < 30) {
				return kSmall[n];
			}
			if(n < 100) {
				const int32_t tens  = n / 10;
				const int32_t ones  = n % 10;
				std::string   out   = kTens[tens - 3];
				if(ones != 0) {
					out += " y ";
					out += kSmall[ones];
				}
				return out;
			}
			if(n == 100) {
				return "cien";
			}
			if(n < 200) {
				return std::string("ciento ") + ReadHundreds(n - 100);
			}
			const int32_t hundreds = n / 100;
			const int32_t rest     = n % 100;
			std::string   out      = kHundreds[hundreds - 2];
			if(rest != 0) {
				out += ' ';
				out += ReadHundreds(rest);
			}
			return out;
		}

		// 1..999999.
		std::string ReadGroup(int32_t n) {
			std::string out;
			const int32_t thousands = n / 1000;
			const int32_t rest      = n % 1000;
			if(thousands > 0) {
				if(thousands == 1) {
					out = "mil";
				} else {
					out = ApocopeUno(ReadHundreds(thousands)) + " mil";
				}
			}
			if(rest > 0) {
				if(!out.empty()) {
					out += ' ';
				}
				out += ReadHundreds(rest);
			}
			return out;
		}

		std::string ReadInteger(const std::string& digits) {
			if(digits.empty()) {
				return "cero";
			}
			// leading zeros and very long digit strings are read digit by digit
			if((digits.size() > 1 && digits[0] == '0') || digits.size() > (size_t)(kMaxGroups * 6)) {
				return DigitString(digits);
			}
			std::vector<int32_t> groups;
			for(size_t end = digits.size(); end > 0;) {
				const size_t start = end > 6 ? end - 6 : 0;
				int32_t      value = 0;
				for(size_t i = start; i < end; i++) {
					value = value * 10 + (digits[i] - '0');
				}
				groups.push_back(value);
				end = start;
			}
			std::string out;
			for(int32_t gi = (int32_t)groups.size() - 1; gi >= 0; gi--) {
				const int32_t value = groups[(size_t)gi];
				if(value == 0) {
					continue;
				}
				std::string part;
				if(gi == 0) {
					part = ReadGroup(value);
				} else if(value == 1) {
					part = std::string("un ") + kUnits[gi];
				} else {
					part = ApocopeUno(ReadGroup(value)) + " " + kPlurals[gi];
				}
				if(!out.empty()) {
					out += ' ';
				}
				out += part;
			}
			return out.empty() ? "cero" : out;
		}

		// Unsigned number at pos, Mexican style, comma thousands groups and a dot (or ungrouped comma) decimal point
		bool ParseUnsigned(const std::string& s, size_t pos, size_t& end, std::string& intDigits,
				   std::string& fracDigits, char& point) {
			size_t	    p = pos;
			std::string first;
			while(p < s.size() && IsDigit(s[p])) {
				first += s[p++];
			}
			if(first.empty()) {
				return false;
			}
			intDigits = first;
			// commas count as thousands separators only with 1-3 first digits and three-digit groups
			if(p < s.size() && s[p] == ',' && first.size() <= 3 && first[0] != '0') {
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
				if(ok && !collected.empty()) {
					intDigits += collected;
					p = q;
				}
			}
			point = 0;
			fracDigits.clear();
			if(p < s.size() && (s[p] == ',' || s[p] == '.')) {
				size_t	    q = p + 1;
				std::string frac;
				while(q < s.size() && IsDigit(s[q])) {
					frac += s[q++];
				}
				if(!frac.empty()) {
					point	   = s[p];
					fracDigits = frac;
					p	   = q;
				}
			}
			end = p;
			return true;
		}

		std::string ReadUnsigned(const std::string& intDigits, const std::string& fracDigits, char point) {
			std::string out = ReadInteger(intDigits);
			if(point != 0) {
				out += point == '.' ? " punto " : " coma ";
				out += DigitString(fracDigits);
			}
			return out;
		}
	} // namespace

	std::string SpanishNumbers::ToWords(const std::string& number) {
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
		char	    point = 0;
		size_t	    end	  = pos;
		if(!ParseUnsigned(number, pos, end, intDigits, fracDigits, point) || end != number.size()) {
			return "";
		}
		std::string out;
		if(negative) {
			out += "menos ";
		}
		out += ReadUnsigned(intDigits, fracDigits, point);
		return out;
	}

	std::string SpanishNumbers::ReplaceNumbers(const std::string& text) {
		std::string out;
		out.reserve(text.size() + 32);
		for(size_t i = 0; i < text.size();) {
			size_t pos	= i;
			bool   negative = false;
			// A minus sign only counts when it is not glued to a word or another number.
			if(text[pos] == '-' && pos + 1 < text.size() && IsDigit(text[pos + 1]) && !IsWordByteBefore(text, pos)) {
				negative = true;
				pos++;
			}
			if(!IsDigit(text[pos])) {
				out += text[i++];
				continue;
			}
			std::string intDigits, fracDigits;
			char	    point = 0;
			size_t	    end	  = pos;
			if(!ParseUnsigned(text, pos, end, intDigits, fracDigits, point)) {
				out += text[i++];
				continue;
			}
			// keep the words separate from letters next to the digits
			if(IsWordByteBefore(text, i)) {
				out += ' ';
			}
			if(negative) {
				out += "menos ";
			}
			std::string words = ReadUnsigned(intDigits, fracDigits, point);
			if(point == 0 && BeforeMasculineUnit(text, end)) {
				words = ApocopeUno(words);
			}
			out += words;
			if(end < text.size() && IsWordByteAfter(text, end)) {
				out += ' ';
			}
			i = end;
		}
		return out;
	}

} // namespace KonTalk
