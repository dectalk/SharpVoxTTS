cmake_minimum_required(VERSION 3.25)
project(sharpvox_wasm C CXX)

if(NOT EMSCRIPTEN)
	message(FATAL_ERROR "Configure with emcmake, e.g. emcmake cmake -S platform/wasm -B platform/wasm/build")
endif()

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(WWWROOT ${CMAKE_CURRENT_SOURCE_DIR}/wwwroot)
file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS ${ROOT}/src/*.c)
include(${ROOT}/cmake/SharpVoxAssets.cmake)

add_executable(sharpvox SharpVoxWasm.cpp ${ROOT}/platform/lib/SharpVox.c ${ENGINE_SOURCES} ${SHARPVOX_ASSETS_SOURCE})
set_target_properties(sharpvox PROPERTIES C_STANDARD 11 CXX_STANDARD 17 SUFFIX ".js" RUNTIME_OUTPUT_DIRECTORY ${WWWROOT}/js)
target_include_directories(sharpvox PRIVATE ${ROOT}/include ${ROOT}/platform/lib)
target_compile_definitions(sharpvox PRIVATE BLD_SHARPVOX)
target_compile_options(sharpvox PRIVATE $<$<COMPILE_LANGUAGE:C>:-ffp-contract=fast> $<$<COMPILE_LANGUAGE:CXX>:-fwasm-exceptions>)
target_link_options(sharpvox PRIVATE
	--bind
	-fwasm-exceptions
	-sALLOW_MEMORY_GROWTH=1
	-sINITIAL_MEMORY=134217728
	-sSTACK_SIZE=2097152
	-sMODULARIZE=1
	-sEXPORT_NAME=SharpVoxModule
	"-sEXPORTED_RUNTIME_METHODS=['UTF8ToString']"
	-sEXPORT_ES6=1
	-sENVIRONMENT=web
)

# build.txt busts the browser cache when the wasm changes
add_custom_command(TARGET sharpvox POST_BUILD
	COMMAND sh -c "cksum '${WWWROOT}/js/sharpvox.wasm' | cut -d' ' -f1 > '${WWWROOT}/js/build.txt'"
	VERBATIM)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(host
	COMMAND ${Python3_EXECUTABLE} -m http.server 8080 --directory ${WWWROOT}
	DEPENDS sharpvox
	USES_TERMINAL)
