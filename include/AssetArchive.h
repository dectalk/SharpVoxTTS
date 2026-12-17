#ifndef SHARPVOX_ASSET_ARCHIVE_H
#define SHARPVOX_ASSET_ARCHIVE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// for now.....
#ifdef __cplusplus
extern "C" {
#endif

// The linked tar, defined by data/assets.S
extern const uint8_t sharpvox_assets[];
extern const uint8_t sharpvox_assets_end[];

typedef struct {
	// start 0
	const uint8_t* data;
	size_t	       size;
} Asset;

Asset Asset_Find(const char* name);

#ifdef __cplusplus
}
#endif

#endif // SHARPVOX_ASSET_ARCHIVE_H
