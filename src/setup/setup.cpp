#include "setup.h"

#include <userenv.h>

#include "associations.h"
#include "sandbox.h"

// L'aggiornamento non e' una transazione unica (file e registro), quindi: la versione nuova si
// prepara in "<dir>.new"; la precedente diventa "<dir>.old" e resta li' finche' tutto non e' riuscito.
// Solo allora diventa "<dir>.trash". Se all'avvio c'e' ".old", il tentativo e' rimasto a meta'.
namespace dz::setup {
namespace {

constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DeZippa";

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring Parent(const std::wstring& path) { return path.substr(0, path.find_last_of(L'\\')); }

bool CreateTree(const std::wstring& path) {
    if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
    if (GetLastError() != ERROR_PATH_NOT_FOUND || path.find_last_of(L'\\') == std::wstring::npos) return false;
    return CreateTree(Parent(path)) && CreateDirectoryW(path.c_str(), nullptr);
}

bool WriteNew(const std::wstring& path, const File& file) {
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(handle, file.data, static_cast<DWORD>(file.size), &written, nullptr) &&
                    written == file.size && FlushFileBuffers(handle);
    CloseHandle(handle);
    return ok;
}

// Anche se qualcuno lo ha segnato di sola lettura.
void Erase(const std::wstring& path) {
    if (DeleteFileW(path.c_str()) || GetLastError() != ERROR_ACCESS_DENIED) return;
    if (SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL)) DeleteFileW(path.c_str());
}

// Elimina i soli file nostri; le cartelle solo se restano vuote.
void RemoveOurs(const std::wstring& dir, const std::vector<std::wstring>& names) {
    for (const auto& name : names) {
        const std::wstring path = dir + L"\\" + name;
        Erase(path);
        if (name.find(L'\\') != std::wstring::npos) RemoveDirectoryW(Parent(path).c_str());
    }
    RemoveDirectoryW(dir.c_str());
}

bool PlainDirectory(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
}

// Sposta in "into" cio' che e' rimasto in "from": sono file che l'utente ha messo nella cartella. Nulla
// viene sovrascritto o cancellato; cio' che non si puo' spostare resta dov'e'.
void Merge(const std::wstring& from, const std::wstring& into) {
    if (!PlainDirectory(from) || !PlainDirectory(into)) return;
    std::vector<std::wstring> entries;
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((from + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = data.cFileName;
            if (name != L"." && name != L"..") entries.push_back(name);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    for (const auto& name : entries) {
        const std::wstring source = from + L"\\" + name, target = into + L"\\" + name;
        if (!MoveFileW(source.c_str(), target.c_str())) Merge(source, target);
    }
    RemoveDirectoryW(from.c_str());
}

// Toglie una versione non piu' in uso, riportando nella cartella installata i file dell'utente.
void Discard(const std::wstring& version, const std::wstring& dir, const std::vector<std::wstring>& names) {
    RemoveOurs(version, names);
    Merge(version, dir);
}

// Rimette al suo posto la versione di prima, conservando i file dell'utente.
bool Restore(const std::wstring& dir, const std::vector<std::wstring>& names) {
    const std::wstring old = dir + L".old";
    if (!Exists(old)) return true;
    Discard(dir, old, names);
    return MoveFileW(old.c_str(), dir.c_str()) != 0;
}

// La cartella e' quella annotata nella voce di "App installate": e' nostra anche se manca l'eseguibile.
bool Listed(const Options& options) {
    wchar_t location[32768];
    DWORD size = sizeof(location);
    return RegGetValueW(options.root, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, location, &size) ==
               ERROR_SUCCESS &&
           CompareStringOrdinal(location, -1, options.dir.c_str(), -1, TRUE) == CSTR_EQUAL;
}

// Un eseguibile in esecuzione non si apre in scrittura.
bool InUse(const std::wstring& dir, const std::vector<std::wstring>& names) {
    for (const auto& name : names) {
        const HANDLE handle = CreateFileW((dir + L"\\" + name).c_str(), GENERIC_WRITE,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                          OPEN_EXISTING, 0, nullptr);
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        else if (GetLastError() == ERROR_SHARING_VIOLATION) return true;
    }
    return false;
}

bool Registered(HKEY root) {
    return RegGetValueW(root, L"Software\\RegisteredApplications", L"DeZippa", RRF_RT_REG_SZ, nullptr, nullptr,
                        nullptr) == ERROR_SUCCESS;
}

bool Record(const Options& options, std::size_t bytes) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(options.root, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;
    auto text = [&](const wchar_t* name, const std::wstring& value) {
        return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                              static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    auto number = [&](const wchar_t* name, DWORD value) {
        return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
               ERROR_SUCCESS;
    };
    const std::wstring remove = L"\"" + options.dir + L"\\uninstall.exe\" --uninstall";
    const bool ok = text(L"DisplayName", std::wstring(L"DeZippa (") + kWarning + L")") &&
                    text(L"DisplayVersion", kVersion) && text(L"Publisher", L"anSofts") &&
                    text(L"InstallLocation", options.dir) && text(L"DisplayIcon", options.dir + L"\\DeZippa.exe") &&
                    text(L"UninstallString", remove) && text(L"QuietUninstallString", remove + L" --quiet") &&
                    number(L"EstimatedSize", static_cast<DWORD>(bytes / 1024)) && number(L"NoModify", 1) &&
                    number(L"NoRepair", 1);
    RegCloseKey(key);
    return ok;
}

bool CreateProfile(bool& created) {
    PSID sid = nullptr;
    const HRESULT result = CreateAppContainerProfile(kWorkerContainer, L"DeZippa decoder worker",
                                                     L"Isolated archive decoder", nullptr, 0, &sid);
    if (sid) FreeSid(sid);
    created = SUCCEEDED(result);
    return created || result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

// Riporta a uno stato coerente cio' che un tentativo interrotto ha lasciato.
bool Recover(const std::wstring& dir, const std::vector<std::wstring>& names) {
    RemoveOurs(dir + L".new", names);
    Discard(dir + L".trash", dir, names);
    return Restore(dir, names);
}

}  // namespace

Result Install(const std::vector<File>& files, const Options& options) {
    const std::wstring& dir = options.dir;
    const std::wstring fresh = dir + L".new", old = dir + L".old";
    std::vector<std::wstring> names;
    std::size_t bytes = 0;
    for (const auto& file : files) {
        names.push_back(file.name);
        bytes += file.size;
    }
    if (InUse(dir, names) || InUse(dir + L".old", names)) return Result::InUse;
    if (!Recover(dir, names)) return Result::Failed;

    const bool update = Exists(dir + L"\\DeZippa.exe") || (Exists(dir) && Listed(options));
    if (!update && Exists(dir) && !RemoveDirectoryW(dir.c_str())) return Result::Foreign;  // si toglie solo se vuota
    const bool registered = Registered(options.root);

    bool swapped = false, profiled = false, associated = false, recorded = false;
    auto passed = [&](Step step) {
        if (options.afterStep) options.afterStep(step);
        return options.failAt != step;
    };
    auto undo = [&] {
        if (associated && !(update && registered)) {
            assoc::Options assoc;
            assoc.root = options.root;
            assoc::Unregister(assoc);
        }
        if (recorded && !update) RegDeleteKeyW(options.root, kUninstallKey);
        if (profiled && !update) DeleteAppContainerProfile(kWorkerContainer);
        if (Exists(old)) Restore(dir, names);
        else if (swapped) RemoveOurs(dir, names);
        RemoveOurs(fresh, names);
        return Result::Failed;
    };

    if (!CreateTree(fresh)) return Result::Failed;
    for (const auto& file : files) {
        const std::wstring path = fresh + L"\\" + file.name;
        if (!CreateTree(Parent(path)) || !WriteNew(path, file)) return undo();
    }
    if (!passed(kCopied)) return undo();

    if (update && !MoveFileW(dir.c_str(), old.c_str())) {
        RemoveOurs(fresh, names);
        return Result::InUse;
    }
    if (!MoveFileW(fresh.c_str(), dir.c_str())) return undo();
    swapped = true;
    if (!passed(kSwapped)) return undo();

    if (options.profile) {
        bool created = false;
        if (!CreateProfile(created)) return undo();
        profiled = created;
    }
    if (!passed(kProfile)) return undo();

    assoc::Options assoc;
    assoc.root = options.root;
    assoc.takeDefaults = true;
    if (assoc::Register(dir + L"\\DeZippa.exe", assoc) != assoc::Result::Ok) return undo();
    associated = true;
    if (!passed(kAssociated)) return undo();

    recorded = true;
    if (!Record(options, bytes) || !passed(kRecorded)) return undo();

    if (update) {
        // Da qui la versione nuova e' confermata: un'interruzione non la fa piu' tornare indietro. Se
        // ".trash" e' ancora occupata da un residuo che non si e' potuto svuotare, si usa un altro nome:
        // lasciare ".old" farebbe ripristinare la versione vecchia al prossimo avvio.
        for (int n = 1; n <= 100; ++n) {
            const std::wstring trash = dir + L".trash" + (n > 1 ? L"-" + std::to_wstring(n) : L"");
            if (!MoveFileW(old.c_str(), trash.c_str())) continue;
            Discard(trash, dir, names);
            break;
        }
    }
    return Result::Ok;
}

Result Uninstall(const std::vector<std::wstring>& names, const Options& options) {
    const std::wstring& dir = options.dir;
    if (InUse(dir, names)) return Result::InUse;
    if (!Recover(dir, names)) return Result::Failed;

    assoc::Options assoc;
    assoc.root = options.root;
    if (assoc::Unregister(assoc) != assoc::Result::Ok) return Result::Failed;
    if (options.profile) DeleteAppContainerProfile(kWorkerContainer);
    RemoveOurs(dir, names);
    for (const auto& name : names)
        if (Exists(dir + L"\\" + name)) return Result::Failed;  // la voce resta: si puo' riprovare
    if (!options.dataDir.empty()) {
        // Un registro non vuoto descrive estrazioni da recuperare: si conserva.
        RemoveDirectoryW((options.dataDir + L"\\journal").c_str());
        RemoveDirectoryW(options.dataDir.c_str());
    }
    const LSTATUS removed = RegDeleteKeyW(options.root, kUninstallKey);
    return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND ? Result::Ok : Result::Failed;
}

}  // namespace dz::setup
