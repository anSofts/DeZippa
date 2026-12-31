#include "associations.h"

#include <shlobj.h>

#include <algorithm>
#include <set>
#include <vector>

namespace dz::assoc {
namespace {

struct Type {
    const wchar_t* extension;
    const wchar_t* description;
};

// Solo i formati che il core estrae e che la suite verifica. ".001" e' il primo volume di 7z e ZIP.
constexpr Type kTypes[] = {
    {L".zip", L"ZIP archive"},     {L".7z", L"7z archive"},        {L".rar", L"RAR archive"},
    {L".tar", L"TAR archive"},     {L".gz", L"Gzip archive"},      {L".tgz", L"Gzip TAR archive"},
    {L".bz2", L"Bzip2 archive"},   {L".tbz2", L"Bzip2 TAR archive"}, {L".xz", L"XZ archive"},
    {L".txz", L"XZ TAR archive"},  {L".zst", L"Zstandard archive"},  {L".tzst", L"Zstandard TAR archive"},
    {L".001", L"Split archive"},
};

const std::wstring kClasses = L"Software\\Classes\\";
const std::wstring kApplication = kClasses + L"Applications\\DeZippa.exe";
const std::wstring kProduct = L"Software\\anSofts\\DeZippa";
const std::wstring kCapabilities = kProduct + L"\\Capabilities";
const std::wstring kRegistered = L"Software\\RegisteredApplications";
constexpr wchar_t kCreated[] = L"CreatedKeys";  // chiavi che non esistevano prima di noi

struct Value {
    std::wstring key, name, data;
};

std::vector<Value> Values(const std::wstring& exe) {
    const std::wstring command = L"\"" + exe + L"\" \"%1\"";
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    // Icona normale (101) o con bordo chiaro (102) secondo il tema di adesso.
    const std::wstring icon = L"\"" + exe + L"\",-" + (light ? L"101" : L"102");

    std::vector<Value> out = {
        {kApplication, L"FriendlyAppName", L"DeZippa"},
        {kApplication + L"\\shell\\open\\command", L"", command},
        {kApplication + L"\\shell\\open", L"MultiSelectModel", L"Player"},
        {kCapabilities, L"ApplicationName", L"DeZippa"},
        {kCapabilities, L"ApplicationDescription", L"Double-click. Done. Archive extraction by anSofts."},
        {kCapabilities, L"ApplicationIcon", L"\"" + exe + L"\",0"},
    };
    for (const Type& type : kTypes) {
        const std::wstring progId = std::wstring(L"anSofts.DeZippa") + type.extension, key = kClasses + progId;
        out.push_back({key, L"", type.description});
        out.push_back({key + L"\\DefaultIcon", L"", icon});
        out.push_back({key + L"\\shell\\open\\command", L"", command});
        // Senza, Explorer limita a 15 i file selezionati che si possono aprire insieme.
        out.push_back({key + L"\\shell\\open", L"MultiSelectModel", L"Player"});
        out.push_back({kClasses + type.extension + L"\\OpenWithProgids", progId, L""});
        out.push_back({kApplication + L"\\SupportedTypes", type.extension, L""});
        out.push_back({kCapabilities + L"\\FileAssociations", type.extension, progId});
    }
    out.push_back({kRegistered, L"DeZippa", kCapabilities});  // per ultima: ci annuncia a cose fatte
    return out;
}

// Registrazioni e rimozioni di processi diversi, una alla volta.
class Lock {
public:
    Lock() : mutex_(CreateMutexW(nullptr, FALSE, L"Local\\anSofts.DeZippa.Association")) {
        if (!mutex_) return;
        const DWORD wait = WaitForSingleObject(mutex_, 30'000);
        held_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
    ~Lock() {
        if (held_) ReleaseMutex(mutex_);
        if (mutex_) CloseHandle(mutex_);
    }
    bool Held() const { return held_; }

private:
    HANDLE mutex_;
    bool held_ = false;
};

bool Exists(HKEY root, const std::wstring& key) {
    HKEY handle = nullptr;
    const LSTATUS status = RegOpenKeyExW(root, key.c_str(), 0, KEY_QUERY_VALUE, &handle);
    if (status == ERROR_SUCCESS) RegCloseKey(handle);
    return status != ERROR_FILE_NOT_FOUND;
}

struct Previous {
    bool present = false;
    DWORD type = 0;
    std::vector<BYTE> data;
};

bool Read(HKEY root, const Value& value, Previous& previous) {
    DWORD size = 0;
    LSTATUS status = RegGetValueW(root, value.key.c_str(), value.name.c_str(), RRF_RT_ANY | RRF_NOEXPAND,
                                  &previous.type, nullptr, &size);
    if (status == ERROR_FILE_NOT_FOUND) return true;
    if (status != ERROR_SUCCESS) return false;
    previous.data.resize(size);
    status = RegGetValueW(root, value.key.c_str(), value.name.c_str(), RRF_RT_ANY | RRF_NOEXPAND, &previous.type,
                          previous.data.data(), &size);
    previous.data.resize(size);
    previous.present = status == ERROR_SUCCESS;
    return previous.present;
}

bool Set(HKEY root, const std::wstring& key, const std::wstring& name, DWORD type, const void* data, std::size_t size) {
    return RegSetKeyValueW(root, key.c_str(), name.c_str(), type, data, static_cast<DWORD>(size)) == ERROR_SUCCESS;
}

bool DeleteValue(HKEY root, const std::wstring& key, const std::wstring& name) {
    const LSTATUS status = RegDeleteKeyValueW(root, key.c_str(), name.c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

// Elimina la chiave solo se non contiene piu' nulla: puo' contenere cose di altri.
bool DeleteIfEmpty(HKEY root, const std::wstring& key) {
    HKEY handle = nullptr;
    LSTATUS status = RegOpenKeyExW(root, key.c_str(), 0, KEY_READ, &handle);
    if (status != ERROR_SUCCESS) return status == ERROR_FILE_NOT_FOUND;
    DWORD subkeys = 0, values = 0;
    status = RegQueryInfoKeyW(handle, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr,
                              nullptr, nullptr);
    RegCloseKey(handle);
    if (status != ERROR_SUCCESS) return false;
    return subkeys || values || RegDeleteKeyW(root, key.c_str()) == ERROR_SUCCESS;
}

std::vector<std::wstring> Deepest(const std::set<std::wstring>& keys) {
    std::vector<std::wstring> out(keys.begin(), keys.end());
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    return out;
}

std::set<std::wstring> ReadCreated(HKEY root) {
    std::set<std::wstring> keys;
    DWORD size = 0;
    if (RegGetValueW(root, kProduct.c_str(), kCreated, RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return keys;
    std::vector<wchar_t> text(size / sizeof(wchar_t) + 2, L'\0');
    if (RegGetValueW(root, kProduct.c_str(), kCreated, RRF_RT_REG_MULTI_SZ, nullptr, text.data(), &size) !=
        ERROR_SUCCESS)
        return keys;
    for (const wchar_t* at = text.data(); *at; at += wcslen(at) + 1) keys.insert(at);
    return keys;
}

bool WriteCreated(HKEY root, const std::set<std::wstring>& keys) {
    std::wstring text;
    for (const auto& key : keys) text += key + L'\0';
    text += L'\0';
    return Set(root, kProduct, kCreated, REG_MULTI_SZ, text.data(), text.size() * sizeof(wchar_t));
}

void Notify() { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); }

}  // namespace

int Steps() { return static_cast<int>(Values(L"x").size()); }

Result Register(const std::wstring& exe, const Options& options) {
    // La shell sostituisce i segnaposto in tutto il comando: un '%' nel percorso lo altererebbe.
    if (exe.find_first_of(L"\"%") != std::wstring::npos) return Result::Failed;
    const Lock lock;
    if (!lock.Held()) return Result::Failed;

    const std::vector<Value> values = Values(exe);
    std::set<std::wstring> fresh;  // chiavi che nasceranno ora
    auto note = [&](std::wstring key) {
        for (;;) {
            if (!Exists(options.root, key)) fresh.insert(key);
            const auto slash = key.find_last_of(L'\\');
            if (slash == std::wstring::npos) return;
            key.resize(slash);
        }
    };
    for (const Value& value : values) note(value.key);

    Previous list;
    if (!Read(options.root, {kProduct, kCreated, L""}, list)) return Result::Failed;
    std::set<std::wstring> created = ReadCreated(options.root);
    created.insert(fresh.begin(), fresh.end());

    std::vector<std::pair<const Value*, Previous>> done;
    bool ok = WriteCreated(options.root, created);  // prima delle chiavi: si sa sempre cosa togliere
    for (std::size_t i = 0; ok && i < values.size(); ++i) {
        const Value& value = values[i];
        Previous previous;
        ok = static_cast<int>(i) != options.failAt && Read(options.root, value, previous) &&
             Set(options.root, value.key, value.name, REG_SZ, value.data.c_str(),
                 (value.data.size() + 1) * sizeof(wchar_t));
        if (ok) done.emplace_back(&value, std::move(previous));
    }
    if (ok) {
        Notify();
        return Result::Ok;
    }

    bool restored = !options.failRestore;
    for (auto it = done.rbegin(); restored && it != done.rend(); ++it) {
        const auto& [value, previous] = *it;
        restored = previous.present ? Set(options.root, value->key, value->name, previous.type, previous.data.data(),
                                          previous.data.size())
                                    : DeleteValue(options.root, value->key, value->name);
    }
    if (restored) {
        restored = list.present ? Set(options.root, kProduct, kCreated, list.type, list.data.data(), list.data.size())
                                : DeleteValue(options.root, kProduct, kCreated);
        for (const auto& key : Deepest(fresh)) restored = DeleteIfEmpty(options.root, key) && restored;
    }
    Notify();
    return restored ? Result::Failed : Result::Incomplete;
}

Result Unregister(const Options& options) {
    const Lock lock;
    if (!lock.Held()) return Result::Failed;

    const std::vector<Value> values = Values(L"");
    const std::set<std::wstring> created = ReadCreated(options.root);
    std::set<std::wstring> empty = created;  // da togliere se non resta nulla
    bool ok = true;
    for (const Value& value : values) {
        ok = DeleteValue(options.root, value.key, value.name) && ok;
        // Le chiavi nel nostro spazio dei nomi si tolgono anche senza elenco (registrazioni precedenti).
        for (std::wstring key = value.key;
             key.rfind(kApplication, 0) == 0 || key.rfind(kProduct, 0) == 0 ||
             key.rfind(kClasses + L"anSofts.DeZippa", 0) == 0;
             key.resize(key.find_last_of(L'\\')))
            empty.insert(key);
    }
    ok = DeleteValue(options.root, kProduct, kCreated) && ok;
    for (const auto& key : Deepest(empty)) ok = DeleteIfEmpty(options.root, key) && ok;
    Notify();
    return ok ? Result::Ok : Result::Failed;
}

}  // namespace dz::assoc
