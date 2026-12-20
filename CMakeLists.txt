cmake_minimum_required(VERSION 3.25)
project(sharpvox)

include(GNUInstallDirs)

option(SHARPVOX_INSTALL "Generate install rules for sharpvox" ${PROJECT_IS_TOP_LEVEL})

file(GLOB SOURCES src/*.cpp src/*.c platform/lib/*.cpp)
include(cmake/SharpVoxAssets.cmake)
list(APPEND SOURCES ${SHARPVOX_ASSETS_SOURCE})

add_library(sharpvox STATIC ${SOURCES})
add_library(sharpvox::sharpvox ALIAS sharpvox)
target_compile_definitions(sharpvox PRIVATE BLD_SHARPVOX)

target_include_directories(sharpvox PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/platform/lib>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/sharpvox/include>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/sharpvox/platform/lib>
)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Windows")
	target_link_libraries(sharpvox PUBLIC m)
endif()

if(PROJECT_IS_TOP_LEVEL)
	file(GLOB CLI_SOURCES platform/cli/*.cpp)

	add_executable(sharpvox-cli ${CLI_SOURCES})
	set_target_properties(sharpvox-cli PROPERTIES OUTPUT_NAME "sharpvox")
	target_link_libraries(sharpvox-cli PRIVATE sharpvox)

	if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		find_package(ALSA)

		if(${ALSA_FOUND})
			target_compile_definitions(sharpvox-cli PRIVATE HAVE_ALSA)
			target_link_libraries(sharpvox-cli PRIVATE ALSA::ALSA)
		endif()
	endif()
endif()

if(SHARPVOX_INSTALL)
	include(CMakePackageConfigHelpers)

	install(TARGETS sharpvox EXPORT sharpvoxTargets
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
	)
	install(DIRECTORY include/
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/sharpvox/include
		FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp"
	)
	install(FILES platform/lib/SharpVox.hpp platform/lib/DTCompat.hpp
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/sharpvox/platform/lib
	)
	if(TARGET sharpvox-cli)
		install(TARGETS sharpvox-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
	endif()

	file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sharpvox-config.cmake"
		"include(\"\${CMAKE_CURRENT_LIST_DIR}/sharpvoxTargets.cmake\")\n")
	install(EXPORT sharpvoxTargets
		NAMESPACE sharpvox::
		DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/sharpvox
	)
	install(FILES "${CMAKE_CURRENT_BINARY_DIR}/sharpvox-config.cmake"
		DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/sharpvox
	)
endif()
