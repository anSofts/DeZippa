// DeZippaSetup.exe: installa; copiato come uninstall.exe, rimuove.
//   DeZippaSetup.exe [--quiet]            installa o aggiorna
//   uninstall.exe --uninstall [--quiet]   disinstalla
// Codice di uscita: 0 riuscito, 1 non riuscito, 2 DeZippa in esecuzione, 3 annullato, 4 cartella non nostra.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <string>
#include <string_view>
#include <vector>

#include "associations.h"
#include "setup.h"

namespace {

using dz::setup::Result;

struct Entry {
    int id;  // risorsa RCDATA (setup.rc.in)
    const wchar_t* name;
};
constexpr Entry kPayload[] = {
    {201, L"DeZippa.exe"},       {202, L"DeZippaWorker.exe"},          {203, L"7z.dll"},
    {204, L"LICENSE.txt"},       {205, L"NOTICE.txt"},                 {206, L"README.txt"},
    {207, L"THIRD-PARTY.md"},    {208, L"licenses\\7-Zip-License.txt"}, {209, L"licenses\\LGPL-2.1.txt"},
    {210, L"licenses\\unRAR-License.txt"},
};
constexpr wchar_t kUninstaller[] = L"uninstall.exe";
constexpr wchar_t kTitle[] = L"DeZippa \u2014 experimental pre-release";

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) result = path;
    CoTaskMemFree(path);
    return result;
}

std::wstring Self() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

bool Run(const std::wstring& exe, std::wstring command, const std::wstring& folder, DWORD flags) {
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, flags, nullptr, folder.c_str(), &startup,
                        &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

int Report(Result result, bool quiet, const wchar_t* done) {
    const wchar_t* message = done;
    int code = 0;
    if (result == Result::InUse) {
        message = L"DeZippa is running. Close it and try again. Nothing was changed.";
        code = 2;
    } else if (result == Result::Foreign) {
        message = L"The installation folder contains other files. Nothing was changed.";
        code = 4;
    } else if (result == Result::Failed) {
        message = L"The operation failed. The previous state was restored where possible.";
        code = 1;
    }
    if (!quiet) MessageBoxW(nullptr, message, kTitle, code ? MB_ICONERROR : MB_ICONINFORMATION);
    return code;
}

// Le estensioni che Windows non apre ancora con DeZippa (scelta gia' fatta, o richiesta a ogni apertura):
// solo l'utente puo' assegnarle.
std::wstring HeldElsewhere(const std::wstring& exe) {
    std::wstring list;
    for (const auto& extension : dz::assoc::Extensions()) {
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, extension.c_str(), L"open", path, &size)) &&
            CompareStringOrdinal(path, -1, exe.c_str(), -1, TRUE) == CSTR_EQUAL)
            continue;
        list += (list.empty() ? L"" : L", ") + extension;
    }
    return list;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool quiet = false, uninstall = false;
    DWORD waitFor = 0;
    for (int i = 1; argv && i < argc; ++i) {
        const std::wstring_view argument = argv[i];
        if (argument == L"--quiet") quiet = true;
        else if (argument == L"--uninstall") uninstall = true;
        else if (argument == L"--from-temp" && i + 1 < argc) waitFor = static_cast<DWORD>(_wtoi64(argv[++i]));
        else return 1;
    }

    const std::wstring local = KnownFolder(FOLDERID_LocalAppData);
    if (local.empty()) return Report(Result::Failed, quiet, L"");
    dz::setup::Options options;
    options.dir = local + L"\\Programs\\DeZippa";
    options.dataDir = local + L"\\Dezippa";

    std::vector<std::wstring> names{kUninstaller};
    for (const auto& entry : kPayload) names.push_back(entry.name);

    if (uninstall) {
        std::wstring temp(MAX_PATH + 1, L'\0');
        temp.resize(GetTempPathW(static_cast<DWORD>(temp.size()), temp.data()));
        if (!waitFor) {
            // Il disinstallatore non puo' cancellare se stesso: prosegue una copia nella cartella temporanea.
            if (!quiet && MessageBoxW(nullptr, L"Remove DeZippa and its file associations?", kTitle,
                                      MB_YESNO | MB_ICONQUESTION) != IDYES)
                return 3;
            const std::wstring copy = temp + L"dezippa-uninstall-" + std::to_wstring(GetCurrentProcessId()) + L".exe";
            std::wstring command = L"\"" + copy + L"\" --uninstall --from-temp " + std::to_wstring(GetCurrentProcessId());
            if (quiet) command += L" --quiet";
            if (!CopyFileW(Self().c_str(), copy.c_str(), TRUE) || !Run(copy, command, temp, 0))
                return Report(Result::Failed, quiet, L"");
            return 0;
        }
        if (const HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, waitFor)) {
            WaitForSingleObject(parent, 30000);
            CloseHandle(parent);
        }
        const int code = Report(dz::setup::Uninstall(names, options), quiet, L"DeZippa has been removed.");
        // La copia temporanea si cancella poco dopo la propria uscita; il nome non contiene spazi.
        const std::wstring self = Self();
        std::wstring shell(MAX_PATH, L'\0');
        shell.resize(GetSystemDirectoryW(shell.data(), MAX_PATH));
        const std::wstring command = L"cmd.exe /d /c \"" + shell + L"\\ping.exe\" -n 3 127.0.0.1 >nul & del /f /q " +
                                     self.substr(self.find_last_of(L'\\') + 1);
        Run(shell + L"\\cmd.exe", command, temp, CREATE_NO_WINDOW);
        return code;
    }

    const std::wstring question = std::wstring(dz::setup::kWarning) +
        L"\n\nDeZippa " + dz::setup::kVersion + L" will be installed for the current user only, in:\n" + options.dir +
        L"\n\nIt makes DeZippa the app for the supported archive files. The executables are not signed by a recognised publisher."
        L"\n\nInstall?";
    if (!quiet && MessageBoxW(nullptr, question.c_str(), kTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return 3;

    std::vector<dz::setup::File> files;
    auto resource = [](int id, dz::setup::File& file) {
        const HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
        const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
        if (!loaded) return false;
        file.data = LockResource(loaded);
        file.size = SizeofResource(nullptr, found);
        return true;
    };
    for (const auto& entry : kPayload) {
        dz::setup::File file{entry.name};
        if (!resource(entry.id, file)) return Report(Result::Failed, quiet, L"");
        files.push_back(file);
    }
    // Il disinstallatore e' questo stesso programma.
    std::vector<char> self;
    const HANDLE handle = CreateFileW(Self().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    LARGE_INTEGER size{};
    DWORD read = 0;
    if (handle != INVALID_HANDLE_VALUE && GetFileSizeEx(handle, &size) && size.QuadPart < (64 << 20)) {
        self.resize(static_cast<std::size_t>(size.QuadPart));
        if (!ReadFile(handle, self.data(), static_cast<DWORD>(self.size()), &read, nullptr) || read != self.size())
            self.clear();
    }
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    if (self.empty()) return Report(Result::Failed, quiet, L"");
    files.push_back({kUninstaller, self.data(), self.size()});

    const Result result = dz::setup::Install(files, options);
    const int code = Report(result, quiet, L"DeZippa is installed.\n\nExperimental pre-release \u2014 not production-ready.");
    if (quiet || result != Result::Ok) return code;
    const std::wstring held = HeldElsewhere(options.dir + L"\\DeZippa.exe");
    if (held.empty()) return code;
    const std::wstring ask = L"Windows does not yet open these file types with DeZippa:\n\n" + held +
        L"\n\nOnly you can confirm that. Open Windows Settings to assign them to DeZippa?";
    if (MessageBoxW(nullptr, ask.c_str(), kTitle, MB_YESNO | MB_ICONQUESTION) == IDYES)
        ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=DeZippa", nullptr, nullptr,
                      SW_SHOWNORMAL);
    return code;
}
