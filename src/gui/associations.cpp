#include "associations.h"

#include <windows.h>
#include <shlobj.h>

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

std::wstring ProgId(const Type& type) { return std::wstring(L"anSofts.DeZippa") + type.extension; }

bool Set(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(),
                           static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool Gone(LSTATUS status) { return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND; }

bool DeleteTree(const std::wstring& key) { return Gone(RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str())); }

bool DeleteValue(const std::wstring& key, const std::wstring& name) {
    return Gone(RegDeleteKeyValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str()));
}

// Elimina la chiave solo se non contiene piu' nulla: puo' essere di altri.
void DeleteIfEmpty(const std::wstring& key) {
    HKEY handle = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS) return;
    DWORD subkeys = 0, values = 0;
    const LSTATUS status = RegQueryInfoKeyW(handle, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values,
                                            nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(handle);
    if (status == ERROR_SUCCESS && !subkeys && !values) RegDeleteKeyW(HKEY_CURRENT_USER, key.c_str());
}

// Icona degli archivi (101) o variante con bordo chiaro (102) secondo il tema di adesso: nessun
// processo segue i cambi, basta registrare di nuovo.
int ArchiveIcon() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light ? 101 : 102;
}

}  // namespace

bool Register(const std::wstring& exe) {
    const std::wstring command = L"\"" + exe + L"\" \"%1\"";
    const std::wstring icon = L"\"" + exe + L"\",-" + std::to_wstring(ArchiveIcon());
    bool ok = Set(kApplication, L"FriendlyAppName", L"DeZippa") &&
              Set(kApplication + L"\\shell\\open\\command", nullptr, command) &&
              Set(kApplication + L"\\shell\\open", L"MultiSelectModel", L"Player") &&
              Set(kCapabilities, L"ApplicationName", L"DeZippa") &&
              Set(kCapabilities, L"ApplicationDescription", L"Double-click. Done. Archive extraction by anSofts.") &&
              Set(kCapabilities, L"ApplicationIcon", L"\"" + exe + L"\",0");
    for (const Type& type : kTypes) {
        const std::wstring progId = ProgId(type), key = kClasses + progId;
        ok = ok && Set(key, nullptr, type.description) && Set(key + L"\\DefaultIcon", nullptr, icon) &&
             Set(key + L"\\shell\\open\\command", nullptr, command) &&
             // Senza, Explorer limita a 15 i file selezionati che si possono aprire insieme.
             Set(key + L"\\shell\\open", L"MultiSelectModel", L"Player") &&
             Set(kClasses + type.extension + L"\\OpenWithProgids", progId.c_str(), L"") &&
             Set(kApplication + L"\\SupportedTypes", type.extension, L"") &&
             Set(kCapabilities + L"\\FileAssociations", type.extension, progId);
    }
    ok = ok && Set(kRegistered, L"DeZippa", kCapabilities);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

bool Unregister() {
    bool ok = DeleteValue(kRegistered, L"DeZippa");
    for (const Type& type : kTypes) {
        const std::wstring progId = ProgId(type), extension = kClasses + type.extension;
        ok = DeleteValue(extension + L"\\OpenWithProgids", progId) && ok;
        DeleteIfEmpty(extension + L"\\OpenWithProgids");
        DeleteIfEmpty(extension);
        ok = DeleteTree(kClasses + progId) && ok;
    }
    ok = DeleteTree(kApplication) && ok;
    ok = DeleteTree(kProduct) && ok;
    DeleteIfEmpty(L"Software\\anSofts");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return ok;
}

}  // namespace dz::assoc
