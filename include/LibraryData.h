#ifndef SHARPVOX_LIBRARY_DATA_H
#define SHARPVOX_LIBRARY_DATA_H

#include <cstdint>
#include <cstddef>
#include <string>

namespace KonTalk {

	// Number and symbol pronunciations (LibraryDataSymbols.cpp). Dictionaries are in AssetArchive.
	class LibraryData {
	    public:
		// Number and symbol pronunciation lookup.
		// Returns pointer to flash-resident phoneme data and sets sz, or nullptr if not found.
		static const uint8_t* FindSymbol(const char* key, size_t& sz);
	};

} // namespace KonTalk

#endif // SHARPVOX_LIBRARY_DATA_H
