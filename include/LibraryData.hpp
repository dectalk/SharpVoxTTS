#ifndef SHARPVOX_LIBRARY_DATA_HPP
#define SHARPVOX_LIBRARY_DATA_HPP

#include "LibraryData.h"

namespace KonTalk {

	// Number and symbol pronunciations (LibraryDataSymbols.c). Dictionaries are in AssetArchive.
	class LibraryData {
	    public:
		// Number and symbol pronunciation lookup.
		// Returns pointer to flash-resident phoneme data and sets sz, or nullptr if not found.
		static const uint8_t* FindSymbol(const char* key, size_t& sz) {
			return LibraryData_FindSymbol(key, &sz);
		}
	};

} // namespace KonTalk

#endif // SHARPVOX_LIBRARY_DATA_HPP
