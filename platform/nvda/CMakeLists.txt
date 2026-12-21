cmake_minimum_required(VERSION 3.25)
project(sharpvox_nvda C CXX)

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS ${ROOT}/src/*.c)
include(${ROOT}/cmake/SharpVoxAssets.cmake)

add_library(sharpvox SHARED sharpvox_capi.cpp ${ROOT}/platform/lib/SharpVox.c ${ENGINE_SOURCES} ${SHARPVOX_ASSETS_SOURCE})
# NVDA loads sharpvox.dll, without the lib prefix
set_target_properties(sharpvox PROPERTIES PREFIX "" C_STANDARD 11 CXX_STANDARD 11)
target_include_directories(sharpvox PRIVATE ${ROOT}/include ${ROOT}/platform/lib)
target_compile_definitions(sharpvox PRIVATE BLD_SHARPVOX SHARPVOX_CAPI_EXPORTS)
target_compile_options(sharpvox PRIVATE $<$<COMPILE_LANGUAGE:C>:-ffp-contract=fast>)
target_link_options(sharpvox PRIVATE -static)
