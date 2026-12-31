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

// Elimina i soli file nostri; le cartelle solo se restano vuote.
void RemoveOurs(const std::wstring& dir, const std::vector<std::wstring>& names) {
    for (const auto& name : names) {
        const std::wstring path = dir + L"\\" + name;
        DeleteFileW(path.c_str());
        if (name.find(L'\\') != std::wstring::npos) RemoveDirectoryW(Parent(path).c_str());
    }
    RemoveDirectoryW(dir.c_str());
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
    RemoveOurs(dir + L".trash", names);
    const std::wstring old = dir + L".old";
    if (!Exists(old)) return true;
    RemoveOurs(dir, names);
    return MoveFileW(old.c_str(), dir.c_str()) != 0;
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

    const bool update = Exists(dir + L"\\DeZippa.exe");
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
        if (swapped) RemoveOurs(dir, names);
        if (Exists(old)) MoveFileW(old.c_str(), dir.c_str());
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
        const std::wstring trash = dir + L".trash";
        if (MoveFileW(old.c_str(), trash.c_str())) RemoveOurs(trash, names);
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
    if (Exists(dir + L"\\DeZippa.exe")) return Result::Failed;  // la voce resta: si puo' riprovare
    if (!options.dataDir.empty()) {
        // Un registro non vuoto descrive estrazioni da recuperare: si conserva.
        RemoveDirectoryW((options.dataDir + L"\\journal").c_str());
        RemoveDirectoryW(options.dataDir.c_str());
    }
    const LSTATUS removed = RegDeleteKeyW(options.root, kUninstallKey);
    return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND ? Result::Ok : Result::Failed;
}

}  // namespace dz::setup
