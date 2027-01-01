cmake_minimum_required(VERSION 3.28)
project(DeZippa VERSION 0.2.0 LANGUAGES CXX RC)
# Unico punto in cui si cambia la versione. Suffisso vuoto = versione definitiva.
set(DZ_VERSION_SUFFIX "pre1")
set(DZ_VERSION "${PROJECT_VERSION}")
set(DZ_PRERELEASE_FLAG 0)
if(DZ_VERSION_SUFFIX)
    string(APPEND DZ_VERSION "-${DZ_VERSION_SUFFIX}")
    set(DZ_PRERELEASE_FLAG 0x2)  # VS_FF_PRERELEASE
endif()
configure_file(resources/version.h.in "${CMAKE_BINARY_DIR}/generated/dz_version.h" @ONLY)
include_directories("${CMAKE_BINARY_DIR}/generated")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/bin")

set(SEVENZIP "${CMAKE_SOURCE_DIR}/third_party/7zip/CPP")

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/guard:cf;/sdl>")
# /DEPENDENTLOADFLAG:0x800: le DLL importate si cercano solo in System32.
# /Brepro: stesso sorgente e stessa toolchain, stessi byte.
add_link_options(/guard:cf /DYNAMICBASE /HIGHENTROPYVA /CETCOMPAT /Brepro)

# Solo per le verifiche (scripts/sanitize.ps1): mai per i binari distribuiti.
option(DZ_ASAN "Compila con AddressSanitizer" OFF)
option(DZ_FUZZ "Compila i bersagli libFuzzer al posto degli eseguibili" OFF)
if(DZ_ASAN OR DZ_FUZZ)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/fsanitize=address;/Zi>")
    add_link_options(/DEBUG /INCREMENTAL:NO)
else()
    add_link_options(/DEPENDENTLOADFLAG:0x800)  # con ASan il runtime sta accanto all'exe
endif()
if(DZ_FUZZ)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/fsanitize=fuzzer>")
endif()

include(resources/resources.cmake)

# Protocollo IPC, condiviso dai due processi.
add_library(dzipc STATIC src/ipc/protocol.cpp)
target_include_directories(dzipc PUBLIC src/ipc src/core)

# Riconoscimento del formato, usato da entrambi.
add_library(dzdetect STATIC src/core/detect.cpp)
target_include_directories(dzdetect PUBLIC src/core)

# Processo principale: l'unico che crea file. Non contiene decoder.
add_library(dzcore STATIC
    src/core/destination.cpp
    src/core/engine.cpp
    src/core/fs.cpp
    src/core/host.cpp
    src/core/journal.cpp
    src/core/paths.cpp
    src/core/sandbox.cpp
    src/core/serve.cpp)
target_link_libraries(dzcore PUBLIC dzipc dzdetect ntdll advapi32 userenv psapi ole32)

# Decodifica: solo nel worker. Non contiene Destination.
add_library(dzdecode STATIC
    src/worker/decode.cpp
    src/worker/sevenzip.cpp)
target_include_directories(dzdecode PUBLIC src/worker)
# Gli header 7-Zip sono visibili solo qui, e usati solo dall'adapter.
target_include_directories(dzdecode SYSTEM PRIVATE "${SEVENZIP}")
target_link_libraries(dzdecode PUBLIC dzipc dzdetect oleaut32 ole32)

if(DZ_FUZZ)
    foreach(target names destination journal protocol)
        add_executable(fuzz_${target} tests/fuzz/fuzz_${target}.cpp)
        target_link_libraries(fuzz_${target} PRIVATE dzcore)
    endforeach()
else()
    add_executable(dzproto src/cli/main.cpp)
    target_link_libraries(dzproto PRIVATE dzcore)
    dz_resources(dzproto "DeZippa - prototype command line" ARCHIVE_ICONS)

    # L'applicazione: nessuna finestra principale.
    add_executable(DeZippa WIN32 src/gui/main.cpp src/gui/associations.cpp src/gui/reveal.cpp
        resources/ui.rc resources/app.manifest)
    target_include_directories(DeZippa PRIVATE src/gui)
    target_link_libraries(DeZippa PRIVATE dzcore comctl32 shell32 advapi32 ktmw32 ole32)
    dz_resources(DeZippa "DeZippa" ARCHIVE_ICONS)

    add_executable(DeZippaWorker WIN32 src/worker/main.cpp)
    target_link_libraries(DeZippaWorker PRIVATE dzdecode)
    dz_resources(DeZippaWorker "DeZippa decoder worker (isolated)")

    # Installer per utente: contiene i tre binari (7z.dll da build-7zip.ps1) e le licenze.
    set(DZ_BINARIES "${CMAKE_SOURCE_DIR}/build/bin")
    set(setup_rc "${CMAKE_BINARY_DIR}/resources/setup-payload.rc")
    configure_file(resources/setup.rc.in "${setup_rc}" @ONLY)
    if(NOT DZ_ASAN AND EXISTS "${DZ_BINARIES}/7z.dll")
        add_executable(DeZippaSetup WIN32 src/setup/main.cpp src/setup/setup.cpp src/gui/associations.cpp
            "${setup_rc}" resources/app.manifest)
        target_include_directories(DeZippaSetup PRIVATE src/gui)
        target_link_libraries(DeZippaSetup PRIVATE dzcore shell32 advapi32 ktmw32 ole32 shlwapi)
        dz_resources(DeZippaSetup "DeZippa Setup - experimental pre-release")
        add_dependencies(DeZippaSetup DeZippa DeZippaWorker)
        set_source_files_properties("${setup_rc}" PROPERTIES OBJECT_DEPENDS
            "${DZ_BINARIES}/DeZippa.exe;${DZ_BINARIES}/DeZippaWorker.exe;${DZ_BINARIES}/7z.dll;${CMAKE_SOURCE_DIR}/packaging/README.txt;${CMAKE_SOURCE_DIR}/NOTICE;${CMAKE_SOURCE_DIR}/LICENSE;${CMAKE_SOURCE_DIR}/THIRD-PARTY.md;${CMAKE_SOURCE_DIR}/licenses/7-Zip-License.txt;${CMAKE_SOURCE_DIR}/licenses/LGPL-2.1.txt;${CMAKE_SOURCE_DIR}/licenses/unRAR-License.txt")
    endif()

    add_executable(dz_unit_test tests/unit_test.cpp src/gui/associations.cpp src/setup/setup.cpp)
    target_include_directories(dz_unit_test PRIVATE src/gui src/setup)
    target_link_libraries(dz_unit_test PRIVATE dzcore shell32 advapi32 ktmw32)

    add_executable(dz_cloud_test tests/cloud_test.cpp)
    target_link_libraries(dz_cloud_test PRIVATE cldapi)

    add_executable(dz_reparse_test tests/reparse_test.cpp)
    target_link_libraries(dz_reparse_test PRIVATE dzcore)

    # Solo per le prove di isolamento: mai distribuiti.
    add_executable(dz_probe_worker WIN32 tests/probe_worker.cpp)
    target_link_libraries(dz_probe_worker PRIVATE dzipc ws2_32 advapi32 user32 userenv ole32)
    add_executable(dz_sandbox_test tests/sandbox_test.cpp)
    target_link_libraries(dz_sandbox_test PRIVATE dzcore)
endif()
