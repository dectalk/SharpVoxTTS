# Packs SHARPVOX_ASSETS, paths in data/assets/ and all of it unless set, and sets SHARPVOX_ASSETS_SOURCE to the file that links it.
get_filename_component(SHARPVOX_ASSETS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT SHARPVOX_ASSETS)
	file(GLOB_RECURSE SHARPVOX_ASSETS RELATIVE "${SHARPVOX_ASSETS_ROOT}/data/assets" "${SHARPVOX_ASSETS_ROOT}/data/assets/*")
endif()

set(SHARPVOX_ASSETS_SOURCE "${SHARPVOX_ASSETS_ROOT}/data/assets.S")
set(SHARPVOX_ASSETS_TAR "${CMAKE_CURRENT_BINARY_DIR}/sharpvox_assets.tar")

# ESP-IDF evaluates components once in script mode, without a build directory
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
	enable_language(ASM)
	set(paths ${SHARPVOX_ASSETS})
	list(TRANSFORM paths PREPEND "${SHARPVOX_ASSETS_ROOT}/data/assets/")
	add_custom_command(
		OUTPUT "${SHARPVOX_ASSETS_TAR}"
		# fixed mode, owner and date make it reproducible, -b1 drops padding to 10 KB
		COMMAND tar --format=ustar -b1 --mode=644 --owner=0 --group=0 --numeric-owner --mtime=@0 -cf "${SHARPVOX_ASSETS_TAR}" -C "${SHARPVOX_ASSETS_ROOT}/data/assets" ${SHARPVOX_ASSETS}
		DEPENDS ${paths}
		VERBATIM)
	set_source_files_properties("${SHARPVOX_ASSETS_SOURCE}" PROPERTIES
		COMPILE_OPTIONS "-DSHARPVOX_ASSETS_PATH=\"${SHARPVOX_ASSETS_TAR}\""
		OBJECT_DEPENDS "${SHARPVOX_ASSETS_TAR}")
endif()
