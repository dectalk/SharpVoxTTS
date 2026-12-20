#include "DictionaryReader.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>
#include <algorithm>

namespace KonTalk {

	// STDICT v2 header layout (all little-endian), then the sections in offset order:
	//   0 magic "STDK", 4 u16 version, 6 u8 block size, 7 u8 max code length, 8 u32 word count
	//   12 u32 blob size, 16 u32 suffix, 20 u32 code, 24 u32 pointer, 28 u32 payload offsets
	static const uint32_t kHeaderSize = 32;
	static const uint32_t kVersion	  = 2;
	static const uint32_t kMaxCodeLen = 24;
	static const uint32_t kMaxLen	  = 32; // letters in a key, stress-merged phonemes in a pronunciation
	static const uint8_t  kEnd	  = 255;

	// Code contexts: letters and phonemes are coded by their predecessor, slot 0 is the start.
	static const uint32_t kCtxSuffix   = 0;
	static const uint32_t kCtxKeyLcp   = 1;
	static const uint32_t kCtxPronLcp  = 2;
	static const uint32_t kCtxLetter   = 3;
	static const uint32_t kCtxPhoneme  = kCtxLetter + 27;
	static const uint32_t kPhonemes	   = 56;
	static const uint32_t kCtxCount	   = kCtxPhoneme + 1 + kPhonemes;
	static const uint8_t  kStressMarks = 55; // plus 1 or 2 gives the stress opcode

	static uint32_t ReadU16LE(const uint8_t* p) {
		return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
	}

	static uint32_t ReadU32LE(const uint8_t* p) {
		return ReadU16LE(p) | (ReadU16LE(p + 2) << 16);
	}

	struct DictReader::Cursor {
		uint32_t pos; // byte offset of the next bit
		uint32_t bit;
		bool	 first; // first entry of a block has no shared prefix
		uint8_t	 keyLen;
		uint8_t	 pronLen;
		uint8_t	 sufPhons; // suffix phonemes of the current entry
		uint32_t sufPos;
		uint8_t	 key[kMaxLen];
		uint8_t	 pron[kMaxLen];
	};

	DictReader::DictReader(const uint8_t* data, int32_t dataLen)
	    : _data(data), _size(0), _suffixOff(0), _codeOff(0), _pointerOff(0), _payloadOff(0),
	      _blockSize(0), _blockCount(0), _maxCodeLen(0), _wordCount(0) {
		// No data is an empty dictionary, every word goes to the letter-to-sound rules
		if(data == nullptr) {
			return;
		}
		if(dataLen < (int32_t)kHeaderSize || std::memcmp(data, "STDK", 4) != 0) {
			_data = nullptr; // unusable, read as an empty dictionary
			return;
		}
		if(ReadU16LE(data + 4) != kVersion) {
			_data = nullptr;
			return;
		}

		_blockSize	= data[6];
		_maxCodeLen	= data[7];
		uint32_t count	= ReadU32LE(data + 8);
		_size		= ReadU32LE(data + 12);
		_suffixOff	= ReadU32LE(data + 16);
		_codeOff	= ReadU32LE(data + 20);
		_pointerOff	= ReadU32LE(data + 24);
		_payloadOff	= ReadU32LE(data + 28);
		bool ordered	= _suffixOff >= kHeaderSize && _suffixOff < _codeOff && _codeOff < _pointerOff &&
			       _pointerOff <= _payloadOff && _payloadOff <= _size && _size <= (uint32_t)dataLen;
		if(!ordered || _blockSize == 0 || _maxCodeLen == 0 || _maxCodeLen > kMaxCodeLen ||
		   _pointerOff - _codeOff < kCtxCount * 2) {
			_data = nullptr;
			return;
		}

		_blockCount = count / _blockSize + (count % _blockSize != 0);
		if(count > 0x7FFFFFFF || _blockCount > (_payloadOff - _pointerOff) / 3) {
			_data = nullptr;
			return;
		}
		_wordCount = (int32_t)count;
	}

	// Canonical decoding, Moffat and Turpin (1997), IEEE Trans. Commun. 45(10), CANONICAL-DECODE.
	// Shorter codes take smaller values here, and base is derived from the per-length counts.
	bool DictReader::ReadSymbol(Cursor& c, uint32_t ctx, uint8_t& sym) const {
		uint32_t rel = ReadU16LE(_data + _codeOff + ctx * 2);
		uint32_t len = _pointerOff - _codeOff;
		if(rel == 0 || rel + _maxCodeLen > len) {
			return false;
		}

		const uint8_t* counts = _data + _codeOff + rel;
		uint32_t       code = 0, base = 0, index = 0;
		for(uint32_t i = 0; i < _maxCodeLen; i++) {
			if(c.pos >= _size) {
				return false;
			}
			code = (code << 1) | ((_data[c.pos] >> (7 - c.bit)) & 1u);
			c.bit++;
			c.pos += c.bit >> 3;
			c.bit &= 7;

			uint32_t n = counts[i];
			if(code - base < n) {
				index += code - base;
				if(rel + _maxCodeLen + index >= len) {
					return false;
				}
				sym = counts[_maxCodeLen + index];
				return true;
			}
			index += n;
			base = (base + n) << 1;
		}
		return false;
	}

	// Leaves sufPos at the suffix letters record.
	bool DictReader::FindSuffix(Cursor& c, uint32_t code) const {
		if(code > _data[_suffixOff]) {
			return false;
		}
		uint32_t pos = _suffixOff + 1;
		for(uint32_t i = 1; i < code; i++) {
			for(int field = 0; field < 2; field++) {
				if(pos >= _codeOff) {
					return false;
				}
				pos += 1 + (uint32_t)_data[pos];
			}
		}
		c.sufPos = pos;
		return true;
	}

	void DictReader::OpenBlock(Cursor& c, uint32_t block) const {
		const uint8_t* p = _data + _pointerOff + block * 3;
		c.pos		 = _payloadOff + (ReadU16LE(p) | ((uint32_t)p[2] << 16));
		c.bit		 = 0;
		c.first		 = true;
		c.keyLen	 = 0;
		c.pronLen	 = 0;
		c.sufPos	 = 0;
		c.sufPhons	 = 0;
	}

	bool DictReader::DecodeKey(Cursor& c) const {
		uint8_t code, lcp = 0, sym;
		if(!ReadSymbol(c, kCtxSuffix, code) || (code != 0 && !FindSuffix(c, code))) {
			return false;
		}
		if(!c.first && (!ReadSymbol(c, kCtxKeyLcp, lcp) || lcp > c.keyLen)) {
			return false;
		}

		uint32_t n = lcp;
		for(;;) {
			if(!ReadSymbol(c, kCtxLetter + (n > 0 ? c.key[n - 1] - 'A' + 1 : 0), sym)) {
				return false;
			}
			if(sym == kEnd) {
				break;
			}
			if(sym < 'A' || sym > 'Z' || n >= kMaxLen) {
				return false;
			}
			c.key[n++] = sym;
		}

		c.sufPhons = 0;
		if(code != 0) {
			// The letters record is followed by the phonemes record
			if(c.sufPos >= _codeOff) {
				return false;
			}
			uint32_t letters = _data[c.sufPos];
			if(c.sufPos + 1 + letters >= _codeOff || n + letters > kMaxLen) {
				return false;
			}
			for(uint32_t i = 0; i < letters; i++) {
				uint8_t ch = _data[c.sufPos + 1 + i];
				if(ch < 'A' || ch > 'Z') {
					return false;
				}
				c.key[n++] = ch;
			}
			c.sufPos += 1 + letters;
			c.sufPhons = _data[c.sufPos];
			if(c.sufPos + 1 + c.sufPhons > _codeOff) {
				return false;
			}
		}
		c.keyLen = (uint8_t)n;
		return true;
	}

	bool DictReader::DecodePron(Cursor& c) const {
		uint8_t lcp = 0, sym;
		if(!c.first && (!ReadSymbol(c, kCtxPronLcp, lcp) || lcp > c.pronLen)) {
			return false;
		}

		uint32_t n = lcp;
		for(;;) {
			if(!ReadSymbol(c, kCtxPhoneme + (n > 0 ? (c.pron[n - 1] & 63u) + 1 : 0), sym)) {
				return false;
			}
			if(sym == kEnd) {
				break;
			}
			if((sym & 63u) >= kPhonemes || (sym >> 6) > 2 || n >= kMaxLen) {
				return false;
			}
			c.pron[n++] = sym;
		}

		if(n + c.sufPhons > kMaxLen) {
			return false;
		}
		for(uint32_t i = 0; i < c.sufPhons; i++) {
			uint8_t ph = _data[c.sufPos + 1 + i];
			if((ph & 63u) >= kPhonemes || (ph >> 6) > 2) {
				return false;
			}
			c.pron[n++] = ph;
		}
		c.pronLen = (uint8_t)n;
		c.first	  = false;
		return true;
	}

	std::vector<uint8_t> DictReader::ExpandPron(const Cursor& c) {
		std::vector<uint8_t> phons;
		phons.reserve(c.pronLen * 2u);
		for(uint32_t i = 0; i < c.pronLen; i++) {
			uint8_t stress = c.pron[i] >> 6;
			if(stress != 0) {
				phons.push_back((uint8_t)(kStressMarks + stress));
			}
			phons.push_back(c.pron[i] & 63u);
		}
		return phons;
	}

	// Bucketed front coding, Martinez-Prieto et al. (2016), Inf. Syst. 56, locate(p):
	// binary search on the block heads, then sequential decoding inside one block.
	std::vector<uint8_t> DictReader::Search(const std::string& word) const {
		if(_wordCount == 0 || word.empty() || word.size() > kMaxLen) {
			return {};
		}
		for(char ch : word) {
			if(ch < 'A' || ch > 'Z') {
				return {};
			}
		}

		Cursor	 c;
		uint32_t wLen	 = (uint32_t)word.size();
		auto	 compare = [&]() {
			int diff = std::memcmp(word.data(), c.key, std::min(wLen, (uint32_t)c.keyLen));
			return diff != 0 ? diff : (int)wLen - (int)c.keyLen;
		};

		uint32_t lo = 0, hi = _blockCount;
		while(lo < hi) {
			uint32_t mid = lo + (hi - lo) / 2;
			OpenBlock(c, mid);
			if(!DecodeKey(c)) {
				return {};
			}
			if(compare() < 0) {
				hi = mid;
			} else {
				lo = mid + 1;
			}
		}
		if(lo == 0) {
			return {};
		}

		uint32_t block = lo - 1;
		uint32_t left  = std::min(_blockSize, (uint32_t)_wordCount - block * _blockSize);
		OpenBlock(c, block);
		for(; left > 0; left--) {
			if(!DecodeKey(c)) {
				return {};
			}
			int diff = compare();
			if(diff < 0 || !DecodePron(c)) {
				return {};
			}
			if(diff == 0) {
				return ExpandPron(c);
			}
		}
		return {};
	}

	void DictReader::EnumerateAll(
	    std::function<void(const std::string&, const std::vector<uint8_t>&)> callback) const {
		Cursor	 c;
		uint32_t left = (uint32_t)_wordCount;
		for(uint32_t block = 0; block < _blockCount; block++) {
			OpenBlock(c, block);
			for(uint32_t i = 0; i < _blockSize && left > 0; i++, left--) {
				if(!DecodeKey(c) || !DecodePron(c)) {
					return;
				}
				callback(std::string(reinterpret_cast<const char*>(c.key), c.keyLen), ExpandPron(c));
			}
		}
	}

} // namespace KonTalk
