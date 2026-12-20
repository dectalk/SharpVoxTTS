#include "../include/JapaneseDict.hpp"
#include <algorithm>
#include <cstring>

namespace KonTalk {

	static const uint32_t kVersion	   = 3;
	static const uint32_t kSections	   = 8 + 13 * 4;
	static const uint32_t kHeaderSize  = kSections + 16 * 4;
	static const uint32_t kContextSize = 12;
	static const uint32_t kEscape	   = 255;
	static const uint32_t kMaxKey	   = 255;

	enum {
		kSecIndex,
		kSecBlob,
		kSecContexts,
		kSecCharRuns,
		kSecUnknown,
		kSecCosts,
		kSecMatrix,
		kSecChars,
		kSecKinds,
		kSecFields,
		kSecWordShapes,
		kSecRecordShapes,
		kSecSegments,
		kSecChains,
		kSecConjugationTypes,
		kSecConjugationForms
	};

	static uint16_t U16(const uint8_t* p) {
		return (uint16_t)(p[0] | (p[1] << 8));
	}

	static uint32_t U32(const uint8_t* p) {
		return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
	}

	static uint32_t U24(const uint8_t* p) {
		return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
	}

	const uint8_t* JapaneseDict::Section(int n) const {
		return _data + U32(_data + kSections + 4 * n);
	}

	bool JapaneseDict::Load(const uint8_t* data, size_t size) {
		_data = nullptr;
		if(size < kHeaderSize || std::memcmp(data, "NJDC", 4) != 0 || U32(data + 4) != kVersion) {
			return false;
		}
		if(U32(data + kSections + 4 * kSecConjugationForms) >= size || U32(data + 16) == 0) {
			return false;
		}
		_data		= data;
		_size		= size;
		_entryCount	= U32(data + 8);
		_blockSize	= U32(data + 12);
		_blockCount	= U32(data + 16);
		_contextCount	= U32(data + 20);
		_runCount	= U32(data + 24);
		_typeCount	= U32(data + 28);
		_rowBytes	= (U32(data + 32) * 14 + 7) / 8;
		_kanaCount	= U32(data + 36);
		_commonCount	= U32(data + 40);
		_restCount	= U32(data + 44);
		_fieldsOne	= U32(data + 48);
		_boundaryRow	= (uint16_t)U32(data + 52);
		_boundaryColumn = (uint16_t)U32(data + 56);

		const uint8_t* segments = Section(kSecSegments);
		uint32_t       at	= 0;
		for(int i = 0; i < 256; i++) {
			_segments[i] = (uint16_t)at;
			at += 1 + segments[at];
		}
		return true;
	}

	uint32_t JapaneseDict::FindChar(uint32_t first, uint32_t count, uint32_t cp) const {
		const uint8_t* chars = Section(kSecChars) + 3 * first;
		uint32_t       lo = 0, hi = count;
		while(lo < hi) {
			uint32_t mid = lo + (hi - lo) / 2;
			if(U24(chars + 3 * mid) < cp) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		return lo < count && U24(chars + 3 * lo) == cp ? lo : count;
	}

	// One byte for kana and the commonest others, two for the rest.
	bool JapaneseDict::EncodeChar(uint32_t cp, std::string& out) const {
		const uint32_t singles = _kanaCount + _commonCount;
		uint32_t       i       = FindChar(0, _kanaCount, cp);
		if(i < _kanaCount) {
			out += (char)i;
			return true;
		}
		i = FindChar(_kanaCount, _commonCount, cp);
		if(i < _commonCount) {
			out += (char)(_kanaCount + i);
			return true;
		}
		i = FindChar(singles, _restCount, cp);
		if(i < _restCount) {
			out += (char)(singles + (i >> 8));
			out += (char)(i & 255);
			return true;
		}
		return false;
	}

	const uint8_t* JapaneseDict::BlockStart(uint32_t block) const {
		return Section(kSecBlob) + U24(Section(kSecIndex) + 3 * block);
	}

	const uint8_t* JapaneseDict::ReadWord(const uint8_t* p, Word& w) const {
		const uint8_t* shape = p + 1;
		uint32_t       code  = *p++;
		if(code == kEscape) {
			p += 2;
		} else {
			shape = Section(kSecWordShapes) + 2 * code;
		}
		w.lcp	  = shape[0];
		w.tailLen = shape[1];
		w.tail	  = p;
		return p + w.tailLen;
	}

	const uint8_t* JapaneseDict::ReadRecord(const uint8_t* p, Record& r) const {
		const uint8_t* shape = p + 1;
		uint32_t       code  = *p++;
		if(code == kEscape) {
			p += 4;
		} else {
			shape = Section(kSecRecordShapes) + 4 * code;
		}
		r.last	  = shape[0] != 0;
		r.gap	  = shape[1];
		r.lcp	  = shape[2];
		r.codeLen = shape[3];

		const uint8_t* fields = p + 1;
		code		      = *p++;
		if(code == kEscape) {
			p += 4;
		} else {
			if(code >= _fieldsOne) code = _fieldsOne + ((code - _fieldsOne) << 8) + *p++;
			fields = Section(kSecFields) + 4 * code;
		}
		const uint8_t* kind = Section(kSecKinds) + 4 * U16(fields);
		r.entry.context	    = U16(kind);
		r.entry.accent	    = kind[2];
		r.entry.chain	    = kind[3];
		r.entry.cost	    = (int16_t)U16(fields + 2);
		r.code		    = p;
		return p + r.codeLen;
	}

	bool JapaneseDict::Find(const uint8_t* key, size_t len, std::vector<Entry>& out) const {
		auto compare = [&](const uint8_t* word, size_t wordLen) -> int {
			int c = std::memcmp(word, key, std::min(wordLen, len));
			if(c != 0) return c;
			return wordLen < len ? -1 : (wordLen > len ? 1 : 0);
		};

		// last block whose first key is <= key
		Word	 w;
		uint32_t lo = 0, hi = _blockCount;
		while(hi - lo > 1) {
			uint32_t mid = lo + (hi - lo) / 2;
			ReadWord(BlockStart(mid), w);
			if(compare(w.tail, w.tailLen) <= 0) {
				lo = mid;
			} else {
				hi = mid;
			}
		}

		// the blob is continuous, so a longer key may open the next block
		uint8_t	       word[kMaxKey];
		const uint8_t* p	   = BlockStart(lo);
		uint32_t       first	   = lo * _blockSize;
		uint16_t       record	   = 0;
		for(uint32_t n = first; n < _entryCount && n <= first + _blockSize; n++) {
			p	       = ReadWord(p, w);
			size_t wordLen = w.lcp + w.tailLen;
			std::memcpy(word + w.lcp, w.tail, w.tailLen);
			int c = compare(word, wordLen);
			if(c > 0) {
				return wordLen >= len && std::memcmp(word, key, len) == 0;
			}
			Record r;
			do {
				p = ReadRecord(p, r);
				if(c == 0) {
					r.entry.block  = lo;
					r.entry.record = record;
					out.push_back(r.entry);
				}
				record++;
			} while(!r.last);
			if(c == 0) return true;
		}
		return false;
	}

	// Kana offsets ending the spelling, katakana and hiragana alike.
	uint32_t JapaneseDict::TrailingKana(const uint8_t* key, size_t len, std::string& kana) const {
		kana.clear();
		const uint8_t* chars = Section(kSecChars);
		for(size_t i = 0; i < len; i++) {
			uint32_t offset = 0;
			if(key[i] < _kanaCount) {
				uint32_t cp = U24(chars + 3 * key[i]);
				if(cp <= 0x3096) {
					offset = cp - 0x3040;
				} else if(cp >= 0x30A1) {
					offset = cp - 0x30A0;
				}
			} else if(key[i] >= _kanaCount + _commonCount) {
				i++;
			}
			if(offset == 0) {
				kana.clear();
			} else {
				kana += (char)offset;
			}
		}
		return (uint32_t)kana.size();
	}

	std::string JapaneseDict::Pronunciation(const Entry& e) const {
		std::string pron, kana;
		if(e.block == kNoBlock) return pron;

		uint8_t	       word[kMaxKey];
		const uint8_t* segments = Section(kSecSegments);
		const uint8_t* p	= BlockStart(e.block);
		for(uint32_t n = 0;;) {
			Word w;
			p = ReadWord(p, w);
			std::memcpy(word + w.lcp, w.tail, w.tailLen);
			uint32_t run = TrailingKana(word, w.lcp + w.tailLen, kana);
			Record	 r;
			do {
				p = ReadRecord(p, r);
				pron.resize(r.lcp);
				for(uint32_t i = 0; i < r.codeLen; i++) {
					const uint8_t* s = segments + _segments[r.code[i]];
					pron.append(reinterpret_cast<const char*>(s + 1), s[0]);
				}
				pron.append(kana, r.gap, run - r.gap);
				if(n++ == e.record) return pron;
			} while(!r.last);
		}
	}

	JapaneseDict::CharClass JapaneseDict::Classify(uint32_t cp) const {
		if(cp > 0xFFFE) cp = 0;
		const uint8_t* runs = Section(kSecCharRuns);
		uint32_t       lo = 0, hi = _runCount;
		while(hi - lo > 1) {
			uint32_t mid = lo + (hi - lo) / 2;
			if(U32(runs + 8 * mid) <= cp) {
				lo = mid;
			} else {
				hi = mid;
			}
		}
		uint32_t  v = U32(runs + 8 * lo + 4);
		CharClass c;
		c.types	      = v & 0x3FFFF;
		c.defaultType = (uint8_t)((v >> 18) & 0xFF);
		c.length      = (uint8_t)((v >> 26) & 0xF);
		c.group	      = ((v >> 30) & 1) != 0;
		c.invoke      = (v >> 31) != 0;
		return c;
	}

	void JapaneseDict::Unknown(uint8_t type, std::vector<Entry>& out) const {
		const uint8_t* p = Section(kSecUnknown);
		for(uint32_t t = 0; t < _typeCount; t++) {
			uint32_t count = *p++;
			for(uint32_t i = 0; i < count; i++, p += 6) {
				if(t != type) continue;
				Entry e;
				e.context = U16(p);
				e.cost	  = (int16_t)U16(p + 2);
				e.accent  = p[4];
				e.chain	  = p[5];
				out.push_back(e);
			}
		}
	}

	uint16_t JapaneseDict::PosId(uint16_t context) const {
		return U16(Section(kSecContexts) + kContextSize * context + 4);
	}

	const char* JapaneseDict::Name(int section, uint32_t n) const {
		const char* name = reinterpret_cast<const char*>(Section(section));
		for(; n > 0; n--) name += std::strlen(name) + 1;
		return name;
	}

	const char* JapaneseDict::ConjugationForm(uint16_t context) const {
		return Name(kSecConjugationForms, Section(kSecContexts)[kContextSize * context + 7]);
	}

	const char* JapaneseDict::ChainRule(uint8_t chain) const {
		return Name(kSecChains, chain);
	}

	uint16_t JapaneseDict::Row(uint16_t context) const {
		return U16(Section(kSecContexts) + kContextSize * context + 8);
	}

	uint16_t JapaneseDict::Column(uint16_t context) const {
		return U16(Section(kSecContexts) + kContextSize * context + 10);
	}

	int16_t JapaneseDict::Connection(uint16_t column, uint16_t row) const {
		uint32_t       bit  = 14u * column;
		const uint8_t* cell = Section(kSecMatrix) + (size_t)_rowBytes * row + bit / 8;
		uint32_t       id   = (U24(cell) >> (bit & 7)) & 0x3FFF;
		return (int16_t)U16(Section(kSecCosts) + 2 * id);
	}

	std::string JapaneseDict::PronToHiragana(const std::string& pron) {
		std::string out;
		for(size_t i = 0; i < pron.size(); i++) {
			uint8_t kana = (uint8_t)pron[i];
			if(kana == 0) continue;
			uint32_t cp = 0x30A0u + kana;
			if(cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
			out += (char)(0xE0 | (cp >> 12));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
		return out;
	}

} // namespace KonTalk
