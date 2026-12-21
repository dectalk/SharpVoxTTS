cmake_minimum_required(VERSION 3.25)
project(sharpvox_gui C CXX)

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS ${ROOT}/src/*.c)
include(${ROOT}/cmake/SharpVoxAssets.cmake)

# Windows builds use the static wxWidgets from build-windows-deps.sh
if(WIN32)
	set(WIN_DEPS ${CMAKE_CURRENT_SOURCE_DIR}/build/win-deps CACHE PATH "Prefix of the cross-built wxWidgets")
	set(WX_CONFIG ${WIN_DEPS}/bin/wx-config CACHE FILEPATH "wx-config to build against")
else()
	set(WX_CONFIG wx-config CACHE FILEPATH "wx-config to build against")
endif()
execute_process(COMMAND sh -c "${WX_CONFIG} --cxxflags" OUTPUT_VARIABLE WX_CXXFLAGS OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND sh -c "${WX_CONFIG} --libs core,base" OUTPUT_VARIABLE WX_LIBS OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
separate_arguments(WX_CXXFLAGS UNIX_COMMAND "${WX_CXXFLAGS}")
separate_arguments(WX_LIBS UNIX_COMMAND "${WX_LIBS}")

# Engine stays free of wx flags
add_library(sharpvox_engine STATIC ${ROOT}/platform/lib/SharpVox.c ${ENGINE_SOURCES} ${SHARPVOX_ASSETS_SOURCE})
set_target_properties(sharpvox_engine PROPERTIES C_STANDARD 11)
target_include_directories(sharpvox_engine PUBLIC ${ROOT}/include ${ROOT}/platform/lib)
target_compile_definitions(sharpvox_engine PRIVATE BLD_SHARPVOX)
target_compile_options(sharpvox_engine PRIVATE $<$<COMPILE_LANGUAGE:C>:-ffp-contract=fast>)

add_executable(sharpvox-gui WIN32 Main.cpp)
set_target_properties(sharpvox-gui PROPERTIES CXX_STANDARD 17)
target_compile_options(sharpvox-gui PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${WX_CXXFLAGS};-pthread>")
target_link_libraries(sharpvox-gui PRIVATE sharpvox_engine ${WX_LIBS})

if(WIN32)
	# windres takes only the -I and -D part of the wx flags
	list(FILTER WX_CXXFLAGS INCLUDE REGEX "^-[ID]")
	target_sources(sharpvox-gui PRIVATE ${WIN_DEPS}/include/wx-3.4/wx/msw/wx.rc)
	set_source_files_properties(${WIN_DEPS}/include/wx-3.4/wx/msw/wx.rc PROPERTIES COMPILE_OPTIONS "${WX_CXXFLAGS}")
	target_link_options(sharpvox-gui PRIVATE -static -static-libgcc -static-libstdc++ -pthread)
else()
	target_link_libraries(sharpvox-gui PRIVATE -pthread dl m)
endif()
