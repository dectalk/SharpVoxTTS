#ifndef SHARPVOX_DICTIONARY_READER_H
#define SHARPVOX_DICTIONARY_READER_H

#include <cstdint>
#include <string>
#include <vector>
#include <functional>

namespace KonTalk {

	class DictReader {
	    public:
		explicit DictReader(const uint8_t* data, int32_t dataLen);

		// Returns phoneme bytes for the given word, or empty vector if not found.
		std::vector<uint8_t> Search(const std::string& word) const;

		// Calls callback(word, phons) for every entry in the dictionary.
		void EnumerateAll(std::function<void(const std::string&, const std::vector<uint8_t>&)> callback) const;

		int32_t WordCount() const {
			return _wordCount;
		}

	    private:
		struct Cursor;

		const uint8_t* _data; // blob stays in place (XIP)
		uint32_t       _size;
		uint32_t       _suffixOff;
		uint32_t       _codeOff;
		uint32_t       _pointerOff;
		uint32_t       _payloadOff;
		uint32_t       _blockSize;
		uint32_t       _blockCount;
		uint32_t       _maxCodeLen;
		int32_t	       _wordCount;

		bool ReadSymbol(Cursor& c, uint32_t ctx, uint8_t& sym) const;
		bool FindSuffix(Cursor& c, uint32_t code) const;
		void OpenBlock(Cursor& c, uint32_t block) const;
		bool DecodeKey(Cursor& c) const;
		bool DecodePron(Cursor& c) const;
		static std::vector<uint8_t> ExpandPron(const Cursor& c);
	};

} // namespace KonTalk

#endif // SHARPVOX_DICTIONARY_READER_H
