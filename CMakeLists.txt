cmake_minimum_required(VERSION 3.28)
project(DeZippa VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/bin")

set(SEVENZIP "${CMAKE_SOURCE_DIR}/third_party/7zip/CPP")

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_compile_options(/utf-8 /W4 /permissive- /guard:cf /sdl)
add_link_options(/guard:cf /DYNAMICBASE /HIGHENTROPYVA /CETCOMPAT)

add_library(dzcore STATIC
    src/core/destination.cpp
    src/core/engine.cpp
    src/core/sevenzip.cpp)
target_include_directories(dzcore PUBLIC src/core)
# Gli header 7-Zip sono visibili solo dentro il core, e usati solo dall'adapter.
target_include_directories(dzcore SYSTEM PRIVATE "${SEVENZIP}")
target_link_libraries(dzcore PUBLIC ntdll oleaut32 ole32)

add_executable(dzproto src/cli/main.cpp)
target_link_libraries(dzproto PRIVATE dzcore psapi)

add_executable(dz_reparse_test tests/reparse_test.cpp)
target_link_libraries(dz_reparse_test PRIVATE dzcore)
