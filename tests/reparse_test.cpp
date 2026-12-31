// Simula un TOCTOU: una junction compare dentro la cartella di appoggio durante l'estrazione.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "destination.h"

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 64;
    const std::wstring archive = argv[1], outside = argv[2];
    const std::wstring folder = archive.substr(0, archive.find_last_of(L'\\'));
    bool ok = false;
    std::wstring staging;
    {
        dz::Destination destination(archive, {});
        if (destination.Prepare() != dz::Status::Ok) return 2;
        WIN32_FIND_DATAW data;
        HANDLE find = FindFirstFileW((folder + L"\\.dezippa-*").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) return 3;
        FindClose(find);
        staging = data.cFileName;
        const std::wstring link = folder + L"\\" + data.cFileName + L"\\d";
        if (_wsystem((L"mklink /J \"" + link + L"\" \"" + outside + L"\" >nul").c_str())) return 4;

        dz::Entry entry;
        entry.path = L"d\\evaso.txt";
        const dz::Status status = destination.Begin(entry);
        ok = status == dz::Status::UnsafeEntry;
        std::printf("junction: %s\n", ok ? "rifiutata" : "NON rifiutata");
    }
    // La junction non e' stata creata da DeZippa: resta dov'e' e non viene mai attraversata.
    ok = ok && GetFileAttributesW((folder + L"\\" + staging + L"\\d").c_str()) != INVALID_FILE_ATTRIBUTES &&
GetFileAttributesW((outside + L"\\sentinella.txt").c_str()) != INVALID_FILE_ATTRIBUTES &&
         GetFileAttributesW((outside + L"\\evaso.txt").c_str()) == INVALID_FILE_ATTRIBUTES;
    return ok ? 0 : 1;
}
