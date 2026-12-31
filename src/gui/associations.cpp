#include "associations.h"

#include <ktmw32.h>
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
const std::wstring kTheme = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

struct Value {
    std::wstring key, name, data;
};

std::vector<Value> Values(const std::wstring& exe, bool light) {
    const std::wstring command = L"\"" + exe + L"\" \"%1\"";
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
    out.push_back({kRegistered, L"DeZippa", kCapabilities});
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

struct Key {
    HKEY handle = nullptr;
    Key() = default;
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    ~Key() { if (handle) RegCloseKey(handle); }
};

// Tutte le scritture stanno in una transazione del registro: o si vedono tutte insieme alla conferma,
// o nessuna. Se il processo muore prima, ci pensa Windows ad annullare.
class Transaction {
public:
    explicit Transaction(HKEY root)
        : root_(root), handle_(CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr)) {}
    ~Transaction() {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);  // non confermata: annullata
    }
    bool Valid() const { return handle_ != INVALID_HANDLE_VALUE; }
    bool Commit() { return CommitTransaction(handle_) != 0; }

    LSTATUS Open(const std::wstring& path, REGSAM access, Key& key) const {
        return RegOpenKeyTransactedW(root_, path.c_str(), 0, access, &key.handle, handle_, nullptr);
    }
    bool Create(const std::wstring& path, Key& key) const {
        return RegCreateKeyTransactedW(root_, path.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &key.handle,
                                       nullptr, handle_, nullptr) == ERROR_SUCCESS;
    }
    bool Exists(const std::wstring& path) const {
        Key key;
        return Open(path, KEY_QUERY_VALUE, key) != ERROR_FILE_NOT_FOUND;
    }
    bool Set(const std::wstring& path, const std::wstring& name, DWORD type, const std::wstring& data,
             std::size_t characters) const {
        Key key;
        return Create(path, key) &&
               RegSetValueExW(key.handle, name.c_str(), 0, type, reinterpret_cast<const BYTE*>(data.c_str()),
                              static_cast<DWORD>(characters * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
    bool DeleteValue(const std::wstring& path, const std::wstring& name) const {
        Key key;
        LSTATUS status = Open(path, KEY_SET_VALUE, key);
        if (status == ERROR_SUCCESS) status = RegDeleteValueW(key.handle, name.c_str());
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }
    // Elimina la chiave solo se non contiene piu' nulla: puo' contenere cose di altri.
    bool DeleteIfEmpty(const std::wstring& path) const {
        DWORD subkeys = 0, values = 0;
        {
            Key key;
            const LSTATUS status = Open(path, KEY_READ, key);
            if (status != ERROR_SUCCESS) return status == ERROR_FILE_NOT_FOUND;
            if (RegQueryInfoKeyW(key.handle, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr,
                                 nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                return false;
        }
        return subkeys || values ||
               RegDeleteKeyTransactedW(root_, path.c_str(), 0, 0, handle_, nullptr) == ERROR_SUCCESS;
    }
    // Chiavi annotate come create da noi.
    std::set<std::wstring> Created() const {
        std::set<std::wstring> keys;
        Key key;
        DWORD size = 0, type = 0;
        if (Open(kProduct, KEY_QUERY_VALUE, key) != ERROR_SUCCESS ||
            RegQueryValueExW(key.handle, kCreated, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
            type != REG_MULTI_SZ)
            return keys;
        std::vector<wchar_t> text(size / sizeof(wchar_t) + 2, L'\0');
        if (RegQueryValueExW(key.handle, kCreated, nullptr, nullptr, reinterpret_cast<BYTE*>(text.data()), &size) !=
            ERROR_SUCCESS)
            return keys;
        for (const wchar_t* at = text.data(); *at; at += wcslen(at) + 1) keys.insert(at);
        return keys;
    }

private:
    HKEY root_;
    HANDLE handle_;
};

std::vector<std::wstring> Deepest(const std::set<std::wstring>& keys) {
    std::vector<std::wstring> out(keys.begin(), keys.end());
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    return out;
}

void Notify() { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); }

}  // namespace

int Steps() { return static_cast<int>(Values(L"x", true).size()); }

Result Register(const std::wstring& exe, const Options& options) {
    // La shell sostituisce i segnaposto in tutto il comando: un '%' nel percorso lo altererebbe.
    if (exe.find_first_of(L"\"%") != std::wstring::npos) return Result::Failed;
    const Lock lock;
    if (!lock.Held()) return Result::Failed;

    DWORD light = 1, size = sizeof(light);
    RegGetValueW(options.root, kTheme.c_str(), L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    const std::vector<Value> values = Values(exe, light != 0);

    Transaction transaction(options.root);
    if (!transaction.Valid()) return Result::Failed;
    std::set<std::wstring> created = transaction.Created();
    for (const Value& value : values) {
        for (std::wstring key = value.key;;) {
            if (!transaction.Exists(key)) created.insert(key);
            const auto slash = key.find_last_of(L'\\');
            if (slash == std::wstring::npos) break;
            key.resize(slash);
        }
    }
    std::wstring list;
    for (const auto& key : created) list += key + L'\0';
    list += L'\0';
    if (!transaction.Set(kProduct, kCreated, REG_MULTI_SZ, list, list.size())) return Result::Failed;

    for (std::size_t i = 0; i < values.size(); ++i) {
        const Value& value = values[i];
        if (static_cast<int>(i) == options.failAt ||
            !transaction.Set(value.key, value.name, REG_SZ, value.data, value.data.size() + 1))
            return Result::Failed;
    }
    if (options.beforeCommit) options.beforeCommit();
    if (!transaction.Commit()) return Result::Failed;
    Notify();
    return Result::Ok;
}

Result Unregister(const Options& options) {
    const Lock lock;
    if (!lock.Held()) return Result::Failed;

    Transaction transaction(options.root);
    if (!transaction.Valid()) return Result::Failed;
    std::set<std::wstring> empty = transaction.Created();  // da togliere se non resta nulla
    const std::vector<Value> values = Values(L"", true);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const Value& value = values[i];
        if (static_cast<int>(i) == options.failAt || !transaction.DeleteValue(value.key, value.name))
            return Result::Failed;
        // Le chiavi nel nostro spazio dei nomi si tolgono anche senza elenco (registrazioni precedenti).
        for (std::wstring key = value.key;
             key.rfind(kApplication, 0) == 0 || key.rfind(kProduct, 0) == 0 ||
             key.rfind(kClasses + L"anSofts.DeZippa", 0) == 0;
             key.resize(key.find_last_of(L'\\')))
            empty.insert(key);
    }
    if (!transaction.DeleteValue(kProduct, kCreated)) return Result::Failed;
    for (const auto& key : Deepest(empty))
        if (!transaction.DeleteIfEmpty(key)) return Result::Failed;
    if (options.beforeCommit) options.beforeCommit();
    if (!transaction.Commit()) return Result::Failed;
    Notify();
    return Result::Ok;
}

}  // namespace dz::assoc
