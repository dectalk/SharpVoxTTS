#ifndef SHARPVOX_JAPANESE_DICT_H
#define SHARPVOX_JAPANESE_DICT_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace KonTalk {

	// Read-only view of the NAIST-jdic blob written by data/compile_japanese.py.
	class JapaneseDict {
	    public:
		static constexpr uint8_t  kNoAccent = 255;
		static constexpr uint32_t kNoBlock  = 0xFFFFFFFF;

		struct Entry {
			uint16_t context = 0;
			int16_t	 cost	 = 0;
			uint8_t	 accent	 = kNoAccent; // mora of the pitch drop, 0 is flat
			uint8_t	 chain	 = 0;	      // accent combining rule
			uint32_t block	 = kNoBlock;  // where the pronunciation is, with the record's order in the block
			uint16_t record	 = 0;
		};

		struct CharClass {
			uint32_t types;
			uint8_t	 defaultType;
			uint8_t	 length;
			bool	 group;
			bool	 invoke;
		};

		bool Load(const uint8_t* data, size_t size);

		bool IsLoaded() const {
			return _data != nullptr;
		}

		// Appends the dictionary's code for a character, returns false when no word has it.
		bool EncodeChar(uint32_t cp, std::string& out) const;

		// Entries whose spelling, in character codes, is exactly key. False when no entry starts with key either.
		bool Find(const uint8_t* key, size_t len, std::vector<Entry>& out) const;

		CharClass Classify(uint32_t cp) const;
		void	  Unknown(uint8_t type, std::vector<Entry>& out) const;

		uint16_t PosId(uint16_t context) const;
		// Names from the source dictionary, stored in place.
		const char* ConjugationForm(uint16_t context) const;
		const char* ChainRule(uint8_t chain) const;
		// Connection table row of a word's left side and column of its right side.
		uint16_t Row(uint16_t context) const;
		uint16_t Column(uint16_t context) const;
		uint16_t BoundaryRow() const {
			return _boundaryRow;
		}
		uint16_t BoundaryColumn() const {
			return _boundaryColumn;
		}
		int16_t Connection(uint16_t column, uint16_t row) const;

		// Katakana offsets from U+30A0, 0 devoices, 255 and an accent start a compound unit.
		std::string Pronunciation(const Entry& e) const;
		static std::string PronToHiragana(const std::string& pron);

	    private:
		struct Word {
			uint32_t lcp;
			uint32_t tailLen;
			const uint8_t* tail;
		};

		struct Record {
			bool	 last;
			uint32_t gap;	  // spelling kana at the end that the pronunciation does not share
			uint32_t lcp;	  // bytes shared with the previous pronunciation
			uint32_t codeLen;
			const uint8_t* code;
			Entry	 entry;
		};

		const uint8_t* Section(int n) const;
		const char*    Name(int section, uint32_t n) const;
		const uint8_t* BlockStart(uint32_t block) const;
		const uint8_t* ReadWord(const uint8_t* p, Word& w) const;
		const uint8_t* ReadRecord(const uint8_t* p, Record& r) const;
		uint32_t FindChar(uint32_t first, uint32_t count, uint32_t cp) const;
		uint32_t TrailingKana(const uint8_t* key, size_t len, std::string& kana) const;

		const uint8_t* _data	       = nullptr;
		size_t	       _size	       = 0;
		uint32_t       _entryCount     = 0;
		uint32_t       _blockSize      = 0;
		uint32_t       _blockCount     = 0;
		uint32_t       _contextCount   = 0;
		uint32_t       _runCount       = 0;
		uint32_t       _typeCount      = 0;
		uint32_t       _rowBytes       = 0;
		uint32_t       _kanaCount      = 0;
		uint32_t       _commonCount    = 0;
		uint32_t       _restCount      = 0;
		uint32_t       _fieldsOne      = 0;
		uint16_t       _boundaryRow    = 0;
		uint16_t       _boundaryColumn = 0;
		uint16_t       _segments[256]; // offsets of the pronunciation segments
	};

} // namespace KonTalk

#endif // SHARPVOX_JAPANESE_DICT_H
