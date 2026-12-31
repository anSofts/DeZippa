// libFuzzer: registro dei residui arbitrario. Il recupero non deve toccare la cartella di controllo.
// Uso: DZ_FUZZ_DIR indica una cartella vuota.
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <string>

#include "journal.h"

namespace {

std::wstring journal, guard;

void Put(const std::wstring& path, const void* data, std::size_t size) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) std::abort();
    DWORD written = 0;
    WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
    CloseHandle(file);
}

void Setup() {
    wchar_t dir[32768];
    if (!GetEnvironmentVariableW(L"DZ_FUZZ_DIR", dir, 32768)) std::abort();
    const std::wstring root = dir;
    journal = root + L"\\journal";
    guard = root + L"\\controllo";
    CreateDirectoryW(journal.c_str(), nullptr);
    CreateDirectoryW(guard.c_str(), nullptr);
    CreateDirectoryW((guard + L"\\.dezippa-seme").c_str(), nullptr);
    Put(guard + L"\\.dezippa-seme\\dati.txt", "resta", 5);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const bool ready = (Setup(), true);
    (void)ready;
    // Intestazione valida che punta alla cartella di controllo, poi byte arbitrari (identificativi).
    std::string bytes("DZJ1");
    auto text = [&](const std::wstring& s) {
        const auto n = static_cast<std::uint16_t>(s.size());
        bytes.append(reinterpret_cast<const char*>(&n), 2);
        bytes.append(reinterpret_cast<const char*>(s.data()), s.size() * 2);
    };
    if (size && data[0] % 2) {
        text(guard);
        text(L".dezippa-seme");
        bytes.append(reinterpret_cast<const char*>(data), size);
    } else {
        bytes.assign(reinterpret_cast<const char*>(data), size);
    }
    Put(journal + L"\\f.dzj", bytes.data(), bytes.size());
    dz::Recover(journal);
    if (GetFileAttributesW((guard + L"\\.dezippa-seme\\dati.txt").c_str()) == INVALID_FILE_ATTRIBUTES) std::abort();
    return 0;
}
