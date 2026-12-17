#include "../include/AssetArchive.h"
#include <string.h>

// ustar header fields
static const size_t kBlock	= 512;
static const size_t kNameSize	= 100;
static const size_t kSizeOffset = 124;
static const size_t kSizeDigits = 11;
static const size_t kTypeOffset = 156;

Asset Asset_Find(const char* name) {
	size_t tarSize = (size_t)((uintptr_t)sharpvox_assets_end - (uintptr_t)sharpvox_assets);
	Asset  asset = {0};
	size_t len = strlen(name);
	if(len >= kNameSize) return asset;

	size_t pos = 0;
	while(tarSize - pos >= kBlock) {
		const uint8_t* header = sharpvox_assets + pos;
		if(header[0] == 0) break; // zero block ends the archive

		size_t size = 0;
		for(size_t i = 0; i < kSizeDigits; i++) {
			uint8_t d = header[kSizeOffset + i];
			if(d < '0' || d > '7') break;
			size = size * 8 + (size_t)(d - '0');
		}
		size_t room = tarSize - pos - kBlock;
		if(size > room) break;

		bool file = header[kTypeOffset] == '0' || header[kTypeOffset] == 0;
		if(file && memcmp(header, name, len + 1) == 0) {
			asset.data = header + kBlock;
			asset.size = size;
			return asset;
		}
		size_t padded = (size + kBlock - 1) / kBlock * kBlock;
		if(padded > room) break;
		pos += kBlock + padded;
	}
	return asset;
}
