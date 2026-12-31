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

# Solo per le verifiche (scripts/sanitize.ps1): mai per i binari distribuiti.
option(DZ_ASAN "Compila con AddressSanitizer" OFF)
option(DZ_FUZZ "Compila i bersagli libFuzzer al posto degli eseguibili" OFF)
if(DZ_ASAN OR DZ_FUZZ)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_compile_options(/fsanitize=address /Zi)
    add_link_options(/DEBUG /INCREMENTAL:NO)
endif()
if(DZ_FUZZ)
    add_compile_options(/fsanitize=fuzzer)
endif()
add_library(dzcore STATIC
    src/core/destination.cpp
    src/core/engine.cpp
    src/core/fs.cpp
    src/core/journal.cpp
    src/core/paths.cpp
    src/core/sevenzip.cpp)
target_include_directories(dzcore PUBLIC src/core)
# Gli header 7-Zip sono visibili solo dentro il core, e usati solo dall'adapter.
target_include_directories(dzcore SYSTEM PRIVATE "${SEVENZIP}")
target_link_libraries(dzcore PUBLIC ntdll oleaut32 ole32)

if(DZ_FUZZ)
    foreach(target names destination journal)
        add_executable(fuzz_${target} tests/fuzz/fuzz_${target}.cpp)
        target_link_libraries(fuzz_${target} PRIVATE dzcore)
    endforeach()
else()
    add_executable(dzproto src/cli/main.cpp)
    target_link_libraries(dzproto PRIVATE dzcore psapi)

    add_executable(dz_reparse_test tests/reparse_test.cpp)
    target_link_libraries(dz_reparse_test PRIVATE dzcore)
endif()