#include "../include/Phonemizer.hpp"
#include "../include/AudioProcessor.h"
#include "../include/Tables.h"
#include "../include/LetterToSoundFlite.h"
#include "../include/DictionaryReader.h"
#include "../include/HeteronymResolver.h"
#include "../include/stb_ds.h"
#include "../include/LibraryData.h"
#include "../include/TextCommands.h"
#include "../include/JapaneseNumbers.h"
#include "../include/JapaneseParser.h"
#include "../include/PortugueseParser.h"
#include "../include/SpanishParser.h"
#include "../include/SpanishNumbers.h"
#include "../include/PortugueseNumbers.h"
#include "../include/RomanceNormalizer.h"
#include "../include/EnglishNormalizer.h"
#include "../include/EnglishSpelling.h"
#include "../include/EnglishWords.h"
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


	static std::vector<uint8_t> ResolveHeteronym(const std::vector<const char*>& words, int32_t index) {
		uint8_t* resolved = HeteronymResolver_Resolve(words.data(), words.size(), index);
		std::vector<uint8_t> stream;
		if(resolved != NULL) {
			stream.assign(resolved, resolved + arrlen(resolved));
			arrfree(resolved);
		}
		return stream;
	}

	static const char* const DigitNames[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
	static const char* const TeenNames[]  = {"10", "11", "12", "13", "14", "15", "16", "17", "18", "19"};
	static const char* const TensNames[]  = {"", "", "20", "30", "40", "50", "60", "70", "80", "90"};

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
			return std::isalpha(c) || c == EnglishNormalizer_kSubwordJoin || (latin && (c == 0xC3 || (c & 0xC0) == 0x80));
		};
		std::vector<Token> out;
		for(size_t i = 0, n = s.size(); i < n;) {
			unsigned char c = (unsigned char)s[i];
			if(std::isdigit(c)) {
				size_t start = i;
				while(i < n && std::isdigit((unsigned char)s[i])) ++i;
				out.push_back({TokKind::Digits, (uint32_t)start, (uint32_t)(i - start)});
			} else if(std::isalpha(c) || c == EnglishNormalizer_kSubwordJoin || (latin && c == 0xC3)) {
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

		TempCppTools_Segments segments(text);

		for(const auto& seg : segments) {
			if(seg.Kind == TextCommands_kCmd) {
				continue; // handled by TtsEngine, not FrontEnd
			}

			if(seg.Kind == TextCommands_kSinging) {
				// Each singing block is its own clause  never mix with speech
				if(arrlen(seg.Singing) > 0) {
					emit(std::vector<PhonemeToken>(seg.Singing, seg.Singing + arrlenu(seg.Singing)), 0);
				}
				continue;
			}

			// Split at sentence boundaries (.!?) and clause boundaries (,;:).
			// Each clause gets its own BackEnd.Process call so pitch resets cleanly.
			const bool  pt		    = Lang == Language_Portuguese || Lang == Language_Spanish;
			std::string plain	    = NormalizeForLanguage(TempCppTools_SegText(seg));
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
				_aside		 = plain.find(EnglishNormalizer_kAsideMark, sentStart) < clauseEnd;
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
		const bool  pt		       = Lang == Language_Portuguese || Lang == Language_Spanish;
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
				if(Lang == Language_Spanish) {
					TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, TempCppTools_TakeString(SpanishNumbers_ToWords(number.data(), number.size())));
				} else {
					TempCppTools_AppendWord(tokens, PortugueseParser_AppendWord, TempCppTools_TakeString(PortugueseNumbers_ToWords(number.data(), number.size())));
				}
				continue;
			} else if(pt && t.kind == TokKind::Word) {
				if(Lang == Language_Spanish) {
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
					stream = TempCppTools_TakeBytes(EnglishSpelling_SpellOut(upper.data(), upper.size()));
				}
				if(stream.empty()) {
					stream = WordToPhonStream(upper);
				}
				bool isContent = EnglishWords_IsContent(ctxWordPtrs.data(), ctxWordPtrs.size(), wordIdx);
				AppendWordTokens(tokens, stream, isContent,
						 EnglishWords_IsPronoun(ctxWordPtrs[wordIdx]), EnglishWords_PitchWord(ctxWordPtrs.data(), ctxWordPtrs.size(), wordIdx, isContent));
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
		TempCppTools_Segments segments(text);

		for(const auto& seg : segments) {
			if(seg.Kind == TextCommands_kCmd) {
				continue; // handled by TtsEngine, not FrontEnd
			}

			if(seg.Kind == TextCommands_kSinging) {
				for(size_t k = 0; k < arrlenu(seg.Singing); k++) {
					tokens.push_back(seg.Singing[k]);
				}
				continue;
			}

						const bool  pt		       = Lang == Language_Portuguese || Lang == Language_Spanish;
			std::string normalized = NormalizeForLanguage(TempCppTools_SegText(seg));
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
					if(Lang == Language_Spanish) {
						const std::string number = normalized.substr(t.pos, t.len);
						TempCppTools_AppendWord(tokens, SpanishParser_AppendWord, TempCppTools_TakeString(SpanishNumbers_ToWords(number.data(), number.size())));
					}
					continue; // portuguese numbers are not read yet
				} else if(pt && t.kind == TokKind::Word) {
					if(Lang == Language_Spanish) {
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
					bool isContent = EnglishWords_IsContent(ctxWordPtrs.data(), ctxWordPtrs.size(), wordIdx);
					auto stream = ResolveHeteronym(ctxWordPtrs, wordIdx);
					if(stream.empty()) {
						std::string upper = word;
						for(char& c : upper) {
							c = (char)std::toupper((unsigned char)c);
						}
						stream = WordToPhonStream(upper);
					}
					AppendWordTokens(tokens, stream, isContent,
							 EnglishWords_IsPronoun(ctxWordPtrs[wordIdx]), EnglishWords_PitchWord(ctxWordPtrs.data(), ctxWordPtrs.size(), wordIdx, isContent));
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
		case Language_Spanish: {
			const std::string n = TempCppTools_TakeString(RomanceNormalizer_Normalize(text.data(), text.size(), RomanceNormalizer_kSpanish));
			return TempCppTools_TakeString(SpanishNumbers_ReplaceNumbers(n.data(), n.size()));
		}
		case Language_Portuguese: {
			const std::string n = TempCppTools_TakeString(RomanceNormalizer_Normalize(text.data(), text.size(), RomanceNormalizer_kPortuguese));
			return TempCppTools_TakeString(PortugueseNumbers_ReplaceNumbers(n.data(), n.size()));
		}
		case Language_Japanese:
			return TempCppTools_TakeString(JapaneseNumbers_ReplaceNumbers(text.data(), text.size()));
		default:
			return TempCppTools_TakeString(EnglishNormalizer_Normalize(text.data(), text.size()));
		}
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
		if(upperWord.find(EnglishNormalizer_kSubwordJoin) != std::string::npos) {
			// a camel case word listed whole in the dictionary is not split
			std::string whole;
			for(char c : upperWord) {
				if(c != EnglishNormalizer_kSubwordJoin && c != '\'') {
					whole += c;
				}
			}
			if(DictHas(whole)) {
				return WordToPhonStream(whole);
			}
			std::vector<uint8_t> out;
			size_t		     p		= 0;
			while(p < upperWord.size()) {
				size_t e = upperWord.find(EnglishNormalizer_kSubwordJoin, p);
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
		size_t	       len  = 0;
		const uint8_t* data = EnglishSpelling_Word(upperWord.data(), upperWord.size(), &len);
		if(data != NULL) {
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

		// flite LTS model when the dictionary has no entry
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
		if(phons.empty()) {
			phons = TempCppTools_TakeBytes(EnglishSpelling_SpellOut(upperWord.data(), upperWord.size()));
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
