// libFuzzer: sequenze di voci ostili verso Destination, dentro una cartella di prova.
// Invariante: fuori dalla cartella dell'archivio non compare mai nulla.
// Uso: la variabile DZ_FUZZ_DIR indica una cartella vuota; il fuzzer crea "box\a.zip" al suo interno.
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "destination.h"
#include "fs.h"

namespace {

std::wstring root, box, archive;

void Empty(const std::wstring& folder) {
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(dz::fs::Long(folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L".." || name == L"a.zip") continue;
        const std::wstring path = folder + L"\\" + name;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            Empty(path);
            RemoveDirectoryW(dz::fs::Long(path).c_str());
        } else {
            DeleteFileW(dz::fs::Long(path).c_str());
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

int Count(const std::wstring& folder) {
    int n = 0;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return -1;
    do ++n;
    while (FindNextFileW(find, &data));
    FindClose(find);
    return n - 2;  // "." e ".."
}

void Setup() {
    wchar_t dir[32768];
    if (!GetEnvironmentVariableW(L"DZ_FUZZ_DIR", dir, 32768)) std::abort();
    root = dir;
    box = root + L"\\box";
    archive = box + L"\\a.zip";
    CreateDirectoryW(box.c_str(), nullptr);
    CloseHandle(CreateFileW(archive.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const bool ready = (Setup(), true);
    (void)ready;
    {
        dz::Limits limits;
        limits.maxEntries = 32;
        limits.minFreeBytes = 0;
        dz::Destination destination(archive, limits);
        if (destination.Prepare() != dz::Status::Ok) std::abort();

        // Record: tipo (1 byte), lunghezza (1 byte), nome UTF-16.
        std::size_t at = 0;
        bool failed = false;
        while (!failed && size - at >= 2) {
            const std::uint8_t kind = data[at] % 3;
            const std::size_t length = std::min<std::size_t>(data[at + 1], (size - at - 2) / 2);
            at += 2;
            dz::Entry entry;
            entry.kind = static_cast<dz::EntryKind>(kind);
            entry.path.assign(reinterpret_cast<const wchar_t*>(data + at), 0);
            for (std::size_t i = 0; i < length; ++i)
                entry.path += static_cast<wchar_t>(data[at + 2 * i] | data[at + 2 * i + 1] << 8);
            at += 2 * length;
            failed = destination.Begin(entry) != dz::Status::Ok || destination.Write("x", 1) != dz::Status::Ok ||
                     destination.End() != dz::Status::Ok;
        }
        std::wstring output;
        if (!failed && size % 2 == 0) destination.Publish(output);
    }
    if (Count(root) != 1) std::abort();  // solo "box"
    Empty(box);
    if (Count(box) != 1) std::abort();  // solo "a.zip": rollback e pulizia completi
    return 0;
}
