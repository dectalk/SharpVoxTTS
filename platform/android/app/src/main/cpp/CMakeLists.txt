cmake_minimum_required(VERSION 3.22.0)

project("sharpvox")

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../")
file(GLOB ENGINE_SOURCES "${REPO_ROOT}/src/*.cpp" "${REPO_ROOT}/src/*.c")
file(GLOB LIB_SOURCES "${REPO_ROOT}/platform/lib/*.cpp")

include("${REPO_ROOT}/cmake/SharpVoxAssets.cmake")

add_library(${CMAKE_PROJECT_NAME} SHARED
        ${ENGINE_SOURCES}
        ${LIB_SOURCES}
        ${SHARPVOX_ASSETS_SOURCE}
        native-lib.cpp
)

target_include_directories(${CMAKE_PROJECT_NAME} PUBLIC
        "${REPO_ROOT}/include"
        "${REPO_ROOT}/platform/lib"
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-std=c++17>
        -DNO_FILESYSTEM
)

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE BLD_SHARPVOX)

target_link_libraries(${CMAKE_PROJECT_NAME}
        android
        log)
