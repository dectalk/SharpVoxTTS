#ifndef SHARPVOX_LIBRARY_DATA_H
#define SHARPVOX_LIBRARY_DATA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Number and symbol pronunciation lookup.
// Returns a pointer to flash-resident phoneme data and sets *sz, or NULL if not found.
// A NULL key returns NULL. sz may be NULL.
const uint8_t* LibraryData_FindSymbol(const char* key, size_t* sz);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_LIBRARY_DATA_H
