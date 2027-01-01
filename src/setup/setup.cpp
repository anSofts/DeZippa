#include "setup.h"

#include <ktmw32.h>
#include <userenv.h>

#include "associations.h"
#include "fs.h"
#include "sandbox.h"

// L'aggiornamento non e' una transazione unica (file e registro), quindi: la versione nuova si
// prepara in "<dir>.new"; la precedente diventa "<dir>.old" e resta li' finche' tutto non e' riuscito.
// La conferma e' una sola transazione del registro: scrive i dati di "App installate" e segna ".old"
// come superata. Se all'avvio c'e' ".old" senza quel segno, il tentativo e' rimasto a meta' e si torna
// indietro; col segno la versione precedente non si ripristina piu', anche se non si riesce a toglierla.
//
// I file si toccano solo relativamente a un handle della cartella che contiene quella di installazione,
// senza mai attraversare reparse point (giunzioni, collegamenti): nulla si risolve due volte.
namespace dz::setup {
namespace {

constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DeZippa";
// 1 = l'eventuale ".old" e' una versione superata da non ripristinare.
constexpr wchar_t kSuperseded[] = L"PreviousSuperseded";
constexpr int kTrashNames = 100;

std::wstring Parent(const std::wstring& path) { return path.substr(0, path.find_last_of(L'\\')); }
std::wstring Leaf(const std::wstring& path) { return path.substr(path.find_last_of(L'\\') + 1); }

// Solo per le cartelle che contengono quella di installazione: fino a li' il percorso e' quello del sistema.
bool CreateTree(const std::wstring& path) {
    if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
    if (GetLastError() != ERROR_PATH_NOT_FOUND || path.find_last_of(L'\\') == std::wstring::npos) return false;
    return CreateTree(Parent(path)) && CreateDirectoryW(path.c_str(), nullptr);
}

class Handle {
public:
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value) CloseHandle(value); }
    HANDLE value = nullptr;
};

enum class Kind {
    Missing,
    Directory,  // cartella vera
    File,
    Link,   // reparse point, suo o di una cartella attraversata
    Other,  // non si riesce a sapere
};

// La cartella che contiene quella di installazione e, relativi ad essa, i soli oggetti che si toccano.
class Folder {
public:
    explicit Folder(const std::wstring& path) {
        const HANDLE handle = CreateFileW(fs::Long(path).c_str(), fs::kDirAccess,
                                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle != INVALID_HANDLE_VALUE) base_.value = handle;
    }
    bool Open() const { return base_.value != nullptr; }

    Kind Type(const std::wstring& name) const {
        if (!Open()) return Kind::Missing;
        Handle item;
        const NTSTATUS status = At(name, FILE_READ_ATTRIBUTES, FILE_OPEN, 0, item);
        if (status == fs::kReparse) return Kind::Link;
        if (status == static_cast<NTSTATUS>(0xC0000034L) || status == static_cast<NTSTATUS>(0xC000003AL))
            return Kind::Missing;
        if (status < 0) return Kind::Other;
        if (fs::IsReparsePoint(item.value)) return Kind::Link;
        return fs::IsDirectory(item.value) ? Kind::Directory : Kind::File;
    }

    bool CreateDir(const std::wstring& name) const {
        Handle item;
        return At(name, fs::kDirAccess, FILE_OPEN_IF, FILE_DIRECTORY_FILE, item) >= 0 &&
               !fs::IsReparsePoint(item.value);
    }

    bool WriteNew(const std::wstring& name, const File& file) const {
        Handle item;
        if (At(name, FILE_GENERIC_WRITE, FILE_CREATE, FILE_NON_DIRECTORY_FILE, item) < 0) return false;
        DWORD written = 0;
        return WriteFile(item.value, file.data, static_cast<DWORD>(file.size), &written, nullptr) &&
               written == file.size && FlushFileBuffers(item.value);
    }

    // Toglie il file con quel nome (anche di sola lettura); se e' un collegamento, il collegamento.
    void Erase(const std::wstring& name) const {
        Handle item;
        if (At(name, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_OPEN, FILE_NON_DIRECTORY_FILE,
               item) < 0)
            return;
        if (fs::Delete(item.value)) return;
        FILE_BASIC_INFO basic{};  // filesystem senza semantica POSIX: prima si toglie la sola lettura
        basic.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        if (SetFileInformationByHandle(item.value, FileBasicInfo, &basic, sizeof(basic))) fs::Delete(item.value);
    }

    // Una cartella vera, e solo se vuota.
    bool RemoveEmpty(const std::wstring& name) const {
        Handle item;
        return At(name, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE, item) >= 0 &&
               !fs::IsReparsePoint(item.value) && fs::Delete(item.value);
    }

    // Rinomina una cartella vera; non sostituisce nulla.
    bool Move(const std::wstring& from, const std::wstring& to) const {
        Handle item;
        return At(from, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE, item) >= 0 &&
               !fs::IsReparsePoint(item.value) && fs::RenameAt(item.value, base_.value, to) >= 0;
    }

    // Elimina i soli file nostri; le cartelle solo se restano vuote.
    void RemoveOurs(const std::wstring& dir, const std::vector<std::wstring>& names) const {
        if (Type(dir) != Kind::Directory) return;
        for (const auto& name : names) {
            const std::wstring path = dir + L"\\" + name;
            Erase(path);
            if (name.find(L'\\') != std::wstring::npos) RemoveEmpty(Parent(path));
        }
        RemoveEmpty(dir);
    }

    // Sposta in "into" cio' che e' rimasto in "from": sono file che l'utente ha messo nella cartella.
    // Nulla viene sovrascritto o cancellato; cio' che non si puo' spostare resta dov'e'.
    void Merge(const std::wstring& from, const std::wstring& into, int depth = 0) const {
        if (depth > 64) return;
        {
            Handle source, target;
            if (At(from, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES, FILE_OPEN, FILE_DIRECTORY_FILE,
                   source) < 0 ||
                At(into, fs::kDirAccess, FILE_OPEN, FILE_DIRECTORY_FILE, target) < 0 ||
                fs::IsReparsePoint(source.value) || fs::IsReparsePoint(target.value))
                return;
            std::vector<std::wstring> entries;
            fs::List(source.value, entries);
            for (const auto& name : entries) {
                {
                    Handle item;  // un collegamento dell'utente si sposta com'e', senza seguirlo
                    if (At(from + L"\\" + name, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN, 0, item) >= 0 &&
                        fs::RenameAt(item.value, target.value, name) >= 0)
                        continue;
                }
                Merge(from + L"\\" + name, into + L"\\" + name, depth + 1);  // cartelle omonime
            }
        }
        RemoveEmpty(from);
    }

    // Toglie una versione non piu' in uso, riportando in "into" i file dell'utente.
    void Discard(const std::wstring& version, const std::wstring& into, const std::vector<std::wstring>& names) const {
        RemoveOurs(version, names);
        Merge(version, into);
    }

private:
    NTSTATUS At(const std::wstring& name, ACCESS_MASK access, ULONG disposition, ULONG options, Handle& out) const {
        if (!base_.value) return static_cast<NTSTATUS>(0xC000003AL);
        return fs::OpenAt(base_.value, name, access, disposition, options, out.value);
    }

    Handle base_;
};

// Assente, oppure una cartella vera: le sole forme che una cartella di lavoro dell'installer puo' avere.
bool Usable(const Folder& at, const std::wstring& name) {
    const Kind kind = at.Type(name);
    return kind == Kind::Missing || kind == Kind::Directory;
}

std::wstring Trash(const std::wstring& leaf, int n) {
    return leaf + L".trash" + (n > 1 ? L"-" + std::to_wstring(n) : L"");
}

bool Superseded(const Options& options) {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(options.root, kUninstallKey, kSuperseded, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
               ERROR_SUCCESS &&
           value == 1;
}

bool ClearSuperseded(const Options& options) {
    const LSTATUS status = RegDeleteKeyValueW(options.root, kUninstallKey, kSuperseded);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

// Toglie ".old" dopo la conferma. Se non si puo' spostare (qualcuno la tiene aperta) si svuota sul posto
// cio' che si riesce; il segno di "superata" resta finche' la cartella esiste.
void Retire(const Folder& at, const std::wstring& leaf, const std::vector<std::wstring>& names,
            const Options& options) {
    const std::wstring old = leaf + L".old";
    for (int n = 1; n <= kTrashNames; ++n) {
        if (!at.Move(old, Trash(leaf, n))) continue;
        at.Discard(Trash(leaf, n), leaf, names);
        break;
    }
    at.Discard(old, leaf, names);
    if (at.Type(old) == Kind::Missing) ClearSuperseded(options);
}

// Rimette al suo posto la versione di prima, conservando i file dell'utente.
bool Restore(const Folder& at, const std::wstring& leaf, const std::vector<std::wstring>& names) {
    const std::wstring old = leaf + L".old";
    if (at.Type(old) != Kind::Directory) return true;
    at.Discard(leaf, old, names);
    return at.Move(old, leaf);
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

// Scrive i dati di "App installate" in una transazione: tutti insieme, o nessuno anche se il processo
// viene terminato. "beforeCommit" che torna falso annulla.
bool Record(const Options& options, std::size_t bytes, bool update, const std::function<bool()>& beforeCommit) {
    Handle transaction;
    const HANDLE created = CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr);
    if (created == INVALID_HANDLE_VALUE) return false;
    transaction.value = created;
    HKEY key = nullptr;
    if (RegCreateKeyTransactedW(options.root, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr,
                                transaction.value, nullptr) != ERROR_SUCCESS)
        return false;
    int written = 0;
    auto text = [&](const wchar_t* name, const std::wstring& value) {
        return written++ != options.failValueAt &&
               RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                              static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    auto number = [&](const wchar_t* name, DWORD value) {
        return written++ != options.failValueAt &&
               RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
                   ERROR_SUCCESS;
    };
    const std::wstring remove = L"\"" + options.dir + L"\\uninstall.exe\" --uninstall";
    bool ok = text(L"DisplayName", std::wstring(L"DeZippa (") + kWarning + L")") &&
              text(L"DisplayVersion", kVersion) && text(L"Publisher", L"anSofts") &&
              text(L"InstallLocation", options.dir) && text(L"DisplayIcon", options.dir + L"\\DeZippa.exe") &&
              text(L"UninstallString", remove) && text(L"QuietUninstallString", remove + L" --quiet") &&
              number(L"EstimatedSize", static_cast<DWORD>(bytes / 1024)) && number(L"NoModify", 1) &&
              number(L"NoRepair", 1) && (!update || number(kSuperseded, 1));
    RegCloseKey(key);
    return ok && beforeCommit() && CommitTransaction(transaction.value);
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
bool Recover(const Folder& at, const std::wstring& leaf, const std::vector<std::wstring>& names,
             const Options& options) {
    at.RemoveOurs(leaf + L".new", names);
    for (int n = 1; n <= kTrashNames; ++n) at.Discard(Trash(leaf, n), leaf, names);
    if (at.Type(leaf + L".old") != Kind::Directory) return true;
    if (!Superseded(options)) return Restore(at, leaf, names);
    Retire(at, leaf, names, options);
    return true;
}

}  // namespace

Result Install(const std::vector<File>& files, const Options& options) {
    const std::wstring& dir = options.dir;
    const std::wstring leaf = Leaf(dir), fresh = leaf + L".new", old = leaf + L".old";
    std::vector<std::wstring> names;
    std::size_t bytes = 0;
    for (const auto& file : files) {
        names.push_back(file.name);
        bytes += file.size;
    }
    if (!CreateTree(Parent(dir))) return Result::Failed;
    const Folder at(Parent(dir));
    if (!at.Open()) return Result::Failed;
    if (!Usable(at, leaf) || !Usable(at, fresh) || !Usable(at, old)) return Result::Foreign;
    if (InUse(dir, names) || InUse(dir + L".old", names)) return Result::InUse;
    if (!Recover(at, leaf, names, options)) return Result::Failed;
    if (at.Type(old) != Kind::Missing) return Result::InUse;  // superata ma ancora trattenuta da qualcuno

    const bool update = at.Type(leaf + L"\\DeZippa.exe") != Kind::Missing ||
                        (at.Type(leaf) == Kind::Directory && Listed(options));
    // Una cartella non nostra si toglie solo se vuota.
    if (!update && at.Type(leaf) != Kind::Missing && !at.RemoveEmpty(leaf)) return Result::Foreign;
    const bool registered = Registered(options.root);

    bool swapped = false, profiled = false, associated = false;
    auto passed = [&](int step) {
        if (options.afterStep) options.afterStep(step);
        return options.failAt != step;
    };
    auto undo = [&] {
        if (associated && !(update && registered)) {
            assoc::Options assoc;
            assoc.root = options.root;
            assoc::Unregister(assoc);
        }
        if (profiled && !update) DeleteAppContainerProfile(kWorkerContainer);
        if (at.Type(old) == Kind::Directory) Restore(at, leaf, names);
        else if (swapped) at.RemoveOurs(leaf, names);
        at.RemoveOurs(fresh, names);
        return Result::Failed;
    };

    if (!at.CreateDir(fresh)) return Result::Failed;
    for (const auto& file : files) {
        const std::wstring path = fresh + L"\\" + file.name;
        if (!at.CreateDir(Parent(path)) || !at.WriteNew(path, file)) return undo();
    }
    if (!passed(kCopied)) return undo();

    if (update) {
        if (!ClearSuperseded(options)) return undo();  // il segno vale per la ".old" precedente
        if (!at.Move(leaf, old)) {
            at.RemoveOurs(fresh, names);
            return Result::InUse;
        }
    }
    if (!at.Move(fresh, leaf)) return undo();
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

    // La conferma: da qui la versione nuova resta, anche se il processo viene interrotto.
    if (!Record(options, bytes, update, [&] { return passed(kRecorded); })) return undo();
    if (options.afterStep) options.afterStep(kCommitted);
    if (update) Retire(at, leaf, names, options);
    return Result::Ok;
}

Result Uninstall(const std::vector<std::wstring>& names, const Options& options) {
    const std::wstring& dir = options.dir;
    const std::wstring leaf = Leaf(dir);
    {
        const Folder at(Parent(dir));
        if (!at.Open() && GetFileAttributesW(Parent(dir).c_str()) != INVALID_FILE_ATTRIBUTES) return Result::Failed;
        if (!Usable(at, leaf)) return Result::Foreign;
        if (InUse(dir, names)) return Result::InUse;
        if (!Recover(at, leaf, names, options)) return Result::Failed;
        // Una versione superata che contiene ancora file nostri: la voce resta, col suo segno.
        for (const auto& name : names)
            if (at.Type(leaf + L".old\\" + name) == Kind::File) return Result::Failed;

        assoc::Options assoc;
        assoc.root = options.root;
        if (assoc::Unregister(assoc) != assoc::Result::Ok) return Result::Failed;
        if (options.profile) DeleteAppContainerProfile(kWorkerContainer);
        at.RemoveOurs(leaf, names);
        for (const auto& name : names) {
            const Kind kind = at.Type(leaf + L"\\" + name);
            // Dietro un collegamento messo da altri non c'e' nulla di nostro.
            if (kind != Kind::Missing && kind != Kind::Link) return Result::Failed;  // la voce resta: si riprova
        }
    }
    if (!options.dataDir.empty()) {
        // Un registro non vuoto descrive estrazioni da recuperare: si conserva.
        const Folder data(Parent(options.dataDir));
        data.RemoveEmpty(Leaf(options.dataDir) + L"\\journal");
        data.RemoveEmpty(Leaf(options.dataDir));
    }
    const LSTATUS removed = RegDeleteKeyW(options.root, kUninstallKey);
    return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND ? Result::Ok : Result::Failed;
}

}  // namespace dz::setup
