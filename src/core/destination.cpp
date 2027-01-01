#include "destination.h"

#include <algorithm>

#include "paths.h"

namespace dz {
namespace {

constexpr std::uint64_t kSpaceCheckEvery = 64ull << 20;
constexpr std::size_t kMaxZone = 64 << 10;
constexpr NTSTATUS kNotFound = static_cast<NTSTATUS>(0xC0000034L);

Status FromNt(NTSTATUS status) {
    if (status == fs::kDiskFull) return Status::DiskFull;
    if (status == fs::kAccessDenied) return Status::AccessDenied;
    if (status == fs::kNotDirectory || status == fs::kCollision || status == fs::kReparse) return Status::UnsafeEntry;
    return Status::IoError;
}

Status FromError(DWORD error) {
    if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL) return Status::DiskFull;
    return error == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::IoError;
}

Status FromLastError() { return FromError(GetLastError()); }

// Legge per intero lo stream del marchio; oltre il limite si rifiuta invece di troncare.
Status ReadStream(HANDLE stream, std::string& out) {
    out.clear();
    char buffer[4096];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(stream, buffer, sizeof(buffer), &got, nullptr)) return FromLastError();
        if (!got) return Status::Ok;
        if (out.size() + got > kMaxZone) return Status::IoError;
        out.append(buffer, got);
    }
}

// Zona dichiarata; un marchio senza numero leggibile conta come Internet.
int ZoneId(const std::string& zone) {
    if (zone.empty()) return -1;
    const auto at = zone.find("ZoneId=");
    return at == std::string::npos ? 3 : atoi(zone.c_str() + at + 7);
}

}  // namespace

Destination::~Destination() {
    CloseFile();
    if (staging_ && !published_) {
        fs::Removal removal;
        fs::RemoveOwned(staging_, owned_, removal);
        const bool gone = fs::Delete(staging_);
        // Con file nostri ancora bloccati il registro resta, per riprovare al prossimo avvio.
        if (gone || !removal.failed) journal_.Remove();
    }
    if (staging_) CloseHandle(staging_);
    if (parent_) CloseHandle(parent_);
}

void Destination::CloseFile() {
    // Su FAT ed exFAT l'identificativo puo' cambiare mentre il file cresce: si registra anche quello finale.
    if (file_ && !stable_) Own(file_);
    if (file_) CloseHandle(file_);
    if (fileParent_ && fileParent_ != staging_) CloseHandle(fileParent_);
    file_ = fileParent_ = nullptr;
}

void Destination::Own(void* handle) {
    fs::Id id;
    if (!fs::Identity(handle, id)) return;  // senza identita' l'oggetto non verra' mai eliminato
    owned_.insert(id);
    journal_.Add(id);
}

// Il marchio dell'archivio e quello degli altri volumi della serie: vince la zona meno fidata.
Status Destination::ReadOrigin(void* source) {
    HANDLE stream = nullptr;
    if (source) {
        const NTSTATUS status = fs::OpenAt(source, L":Zone.Identifier", GENERIC_READ, FILE_OPEN,
                                           FILE_NON_DIRECTORY_FILE, stream);
        if (status < 0 && streams_ && status != kNotFound) return FromNt(status);
    } else {
        stream = CreateFileW((fs::Long(archive_) + L":Zone.Identifier").c_str(), GENERIC_READ, FILE_SHARE_READ,
                             nullptr, OPEN_EXISTING, 0, nullptr);
        const DWORD error = GetLastError();
        if (stream == INVALID_HANDLE_VALUE) {
            stream = nullptr;
            if (streams_ && error != ERROR_FILE_NOT_FOUND) return FromError(error);
        }
    }
    if (stream) {
        const Status status = ReadStream(stream, zone_);
        CloseHandle(stream);
        if (status != Status::Ok) return status;
    }

    const std::wstring main = archive_.substr(folder_.size() + 1);
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(fs::Long(folder_ + L"\\" + main.substr(0, main.find(L'.')) + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return Status::Ok;
    Status status = Status::Ok;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || _wcsicmp(data.cFileName, main.c_str()) == 0 ||
            !paths::IsVolumeName(main, data.cFileName))
            continue;
        HANDLE other = CreateFileW((fs::Long(folder_ + L"\\" + data.cFileName) + L":Zone.Identifier").c_str(),
                                   GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        const DWORD error = GetLastError();
        if (other == INVALID_HANDLE_VALUE) {
            if (streams_ && error != ERROR_FILE_NOT_FOUND) status = FromError(error);
            continue;
        }
        std::string zone;
        status = ReadStream(other, zone);
        CloseHandle(other);
        if (status == Status::Ok && ZoneId(zone) > ZoneId(zone_)) zone_ = zone;
    } while (status == Status::Ok && FindNextFileW(find, &data));
    FindClose(find);
    return status;
}

Status Destination::Prepare(void* source) {
    folder_ = archive_.substr(0, archive_.find_last_of(L'\\'));
    // La cartella dell'archivio e' scelta dall'utente: qui i reparse point sono legittimi.
    parent_ = CreateFileW(fs::Long(folder_ + L"\\").c_str(), fs::kDirAccess, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    const DWORD opened = GetLastError();
    if (parent_ == INVALID_HANDLE_VALUE) { parent_ = nullptr; return FromError(opened); }

    DWORD flags = 0;
    wchar_t filesystem[16]{};
    streams_ = GetVolumeInformationByHandleW(parent_, nullptr, 0, nullptr, nullptr, &flags, filesystem, 16) &&
               (flags & FILE_NAMED_STREAMS);
    // Recupero e controllo prima della pubblicazione si fidano degli identificativi: solo NTFS e ReFS.
    stable_ = wcscmp(filesystem, L"NTFS") == 0 || wcscmp(filesystem, L"ReFS") == 0;
    if (!journalDir_.empty() && !stable_) {
        journalDir_.clear();
        warnings_.push_back(L"recupero-non-disponibile");
    }

    LARGE_INTEGER size{};
    if (source) {
        if (!GetFileSizeEx(source, &size)) return FromLastError();
        input_ = static_cast<std::uint64_t>(size.QuadPart);
    } else {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(fs::Long(archive_).c_str(), GetFileExInfoStandard, &data)) return FromLastError();
        input_ = (std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }
    const Status origin = ReadOrigin(source);
    if (origin != Status::Ok) return origin;
    if (!zone_.empty() && !streams_) warnings_.push_back(L"motw-non-supportato");

    const Status space = CheckFreeSpace(0);
    if (space != Status::Ok) return space;

    for (int attempt = 0; attempt < 16; ++attempt) {
        LARGE_INTEGER tick;
        QueryPerformanceCounter(&tick);
        const std::wstring name = L".dezippa-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(tick.QuadPart) + L"-" + std::to_wstring(attempt);
        // Il registro nasce prima della cartella: un arresto in mezzo non lascia residui ignoti.
        const bool journaled = journal_.Create(journalDir_, folder_, name);
        const NTSTATUS status = fs::OpenAt(parent_, name, fs::kDirAccess | DELETE | FILE_WRITE_ATTRIBUTES,
                                           FILE_CREATE, FILE_DIRECTORY_FILE, staging_);
        if (status >= 0) {
            stagingName_ = name;
            fs::Id id;
            if (fs::Identity(staging_, id)) journal_.Add(id);
            if (!journaled && !journalDir_.empty()) warnings_.push_back(L"registro-non-disponibile");
            return Status::Ok;
        }
        journal_.Remove();
        if (status != fs::kCollision) return FromNt(status);
    }
    return Status::IoError;
}

Status Destination::CheckFreeSpace(std::uint64_t needed) const {
    ULARGE_INTEGER available{};
    if (freeSpace)
        available.QuadPart = freeSpace();
    else if (!GetDiskFreeSpaceExW(fs::Long(folder_ + L"\\").c_str(), &available, nullptr, nullptr))
        return Status::Ok;  // non disponibile: restano gli errori di scrittura
    if (available.QuadPart < limits_.minFreeBytes || needed > available.QuadPart - limits_.minFreeBytes)
        return Status::DiskFull;
    return Status::Ok;
}

// Limite assoluto e rapporto di espansione sono controlli indipendenti.
Status Destination::Check(std::uint64_t output) const {
    if (output > limits_.maxBytes) return Status::LimitExceeded;
    if (limits_.RatioExceeded(output, input_)) return Status::RatioExceeded;
    return Status::Ok;
}

// Dimensione dichiarata dall'archivio: permette di rifiutare prima di scrivere.
Status Destination::Expect(std::uint64_t total) {
    const Status status = Check(total);
    if (status != Status::Ok) return status;
    if (progress_) progress_->total = total;
    return CheckFreeSpace(total);
}

Status Destination::Begin(const Entry& entry) {
    CloseFile();
    if (++entries_ > limits_.maxEntries) return Status::LimitExceeded;
    std::vector<std::wstring> parts;
    if (!paths::Split(entry.path, parts)) return Status::UnsafeEntry;
    if (parts.empty()) return entry.kind == EntryKind::Directory ? Status::Ok : Status::UnsafeEntry;
    if (entry.kind == EntryKind::Link) {
        if (++links_ <= 1000) warnings_.push_back(L"link-ignorato " + entry.path);
        return Status::Ok;
    }
    if (entry.size && *entry.size > limits_.maxBytes - bytes_) return Status::LimitExceeded;

    HANDLE current = staging_;
    const std::size_t folders = parts.size() - (entry.kind == EntryKind::File ? 1 : 0);
    for (std::size_t i = 0; i < folders; ++i) {
        HANDLE next = nullptr;
        bool created = false;
        const NTSTATUS status = fs::OpenAt(current, parts[i], fs::kDirAccess, FILE_OPEN_IF, FILE_DIRECTORY_FILE,
                                           next, &created);
        if (current != staging_) CloseHandle(current);
        if (status < 0) return FromNt(status);
        current = next;
        if (fs::IsReparsePoint(current)) {
            CloseHandle(current);
            return Status::UnsafeEntry;
        }
        if (created) Own(current);  // una cartella trovata gia' presente non diventa nostra
        if (owned_.size() > limits_.maxEntries) {
            CloseHandle(current);
            return Status::LimitExceeded;
        }
    }
    if (entry.kind == EntryKind::Directory) {
        if (current != staging_) CloseHandle(current);
        return Status::Ok;
    }

    NTSTATUS status = 0;
    for (int n = 1; n <= 1000; ++n) {
        const std::wstring name = paths::Numbered(parts.back(), n, false);
        status = fs::OpenAt(current, name, GENERIC_WRITE | FILE_READ_ATTRIBUTES, FILE_CREATE,
                            FILE_NON_DIRECTORY_FILE, file_);
        if (status >= 0) {
            fileParent_ = current;
            fileName_ = name;
            mtime_ = entry.mtime;
            Own(file_);
            return Status::Ok;
        }
        if (status != fs::kCollision && status != fs::kIsDirectory) break;
    }
    if (current != staging_) CloseHandle(current);
    // Nomi tutti occupati: una collisione, non una violazione.
    return status == fs::kCollision || status == fs::kIsDirectory ? Status::IoError : FromNt(status);
}

Status Destination::Write(const void* data, std::size_t size) {
    if (!file_) return Status::Ok;  // voce ignorata
    const Status limit = Check(bytes_ + size);
    if (limit != Status::Ok) return limit;
    bytes_ += size;
    if (progress_) progress_->done = bytes_;
    if (bytes_ >= nextSpaceCheck_) {  // altri programmi possono consumare spazio nel frattempo
        nextSpaceCheck_ = bytes_ + kSpaceCheckEvery;
        const Status space = CheckFreeSpace(size);
        if (space != Status::Ok) return space;
    }
    auto* p = static_cast<const char*>(data);
    while (size) {
        DWORD written = 0;
        if (!WriteFile(file_, p, static_cast<DWORD>(std::min<std::size_t>(size, 1u << 30)), &written, nullptr))
            return FromLastError();
        if (!written) return Status::IoError;
        p += written;
        size -= written;
    }
    return Status::Ok;
}

Status Destination::MarkOfTheWeb(void* parent, const std::wstring& name) {
    if (zone_.empty() || !streams_) return Status::Ok;
    HANDLE stream = nullptr;
    const NTSTATUS status = fs::OpenAt(parent, name + L":Zone.Identifier", GENERIC_WRITE, FILE_OVERWRITE_IF,
                                       FILE_NON_DIRECTORY_FILE, stream);
    if (status < 0) return FromNt(status);
    DWORD written = 0;
    const BOOL ok = WriteFile(stream, zone_.data(), static_cast<DWORD>(zone_.size()), &written, nullptr);
    const Status result = ok && written == zone_.size() ? Status::Ok : FromLastError();
    CloseHandle(stream);
    return result;
}

void Destination::Remember(void* file) {
    fs::Id id;
    FILE_STANDARD_INFO standard{};
    FILE_BASIC_INFO basic{};
    if (fs::Identity(file, id) && GetFileInformationByHandleEx(file, FileStandardInfo, &standard, sizeof(standard)) &&
        GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic)))
        stamps_[id] = {standard.EndOfFile.QuadPart, basic.LastWriteTime.QuadPart};
}

Status Destination::End() {
    if (!file_) return Status::Ok;
    // Il marchio va scritto prima della pubblicazione; la data dopo, perche' scrivere lo stream la cambia.
    const Status marked = MarkOfTheWeb(fileParent_, fileName_);
    if (marked == Status::Ok) {
        // La data si fissa sempre: cosi' non cambia piu' alla chiusura e si puo' ricontrollare.
        FILETIME time;
        GetSystemTimeAsFileTime(&time);
        if (mtime_) time = {static_cast<DWORD>(*mtime_), static_cast<DWORD>(*mtime_ >> 32)};
        SetFileTime(file_, nullptr, nullptr, &time);
        if (stable_) Remember(file_);
    }
    CloseFile();
    return marked;
}

// Creato da questa estrazione e, se e' un file, non modificato dopo.
bool Destination::Unchanged(void* item) const {
    fs::Id id;
    if (fs::IsReparsePoint(item) || !fs::Identity(item, id) || !owned_.count(id)) return false;
    if (fs::IsDirectory(item)) return true;
    const auto stamp = stamps_.find(id);
    FILE_STANDARD_INFO standard{};
    FILE_BASIC_INFO basic{};
    return stamp != stamps_.end() &&
           GetFileInformationByHandleEx(item, FileStandardInfo, &standard, sizeof(standard)) &&
           GetFileInformationByHandleEx(item, FileBasicInfo, &basic, sizeof(basic)) &&
           standard.EndOfFile.QuadPart == stamp->second.size && basic.LastWriteTime.QuadPart == stamp->second.written;
}

// Ogni oggetto nella cartella di appoggio deve essere stato creato da questa estrazione.
bool Destination::OnlyOwned(void* directory, int depth) const {
    std::vector<std::wstring> names;
    if (depth > 130 || !fs::List(directory, names)) return false;
    for (const auto& name : names) {
        HANDLE child = nullptr;
        if (fs::OpenAt(directory, name, FILE_READ_ATTRIBUTES, FILE_OPEN, 0, child) < 0) return false;
        fs::Id id;
        bool ours = fs::Identity(child, id) && Unchanged(child);
        const bool folder = ours && fs::IsDirectory(child);
        CloseHandle(child);
        if (folder) {
            if (fs::OpenAt(directory, name, fs::kDirAccess, FILE_OPEN, FILE_DIRECTORY_FILE, child) < 0) return false;
            fs::Id again;
            ours = fs::Identity(child, again) && again == id && OnlyOwned(child, depth + 1);
            CloseHandle(child);
        }
        if (!ours) return false;
    }
    return true;
}

// Il controllo si ripete dopo la rinomina: cio' che fosse comparso nel frattempo annulla la pubblicazione.
Status Destination::Publish(std::wstring& result) {
    CloseFile();
    if (stable_ && !OnlyOwned(staging_, 0)) return Status::UnsafeEntry;
    std::vector<std::wstring> top;
    if (!fs::List(staging_, top)) return Status::IoError;

    HANDLE item = staging_;
    std::wstring original = stagingName_, wanted = paths::BaseName(archive_);
    bool directory = true;
    if (top.size() == 1) {
        original = wanted = top[0];
        // I diritti di lettura della cartella servono al controllo dopo la rinomina: riaprirla non si puo',
        // perche' le aperture non condividono la cancellazione e questo handle ha DELETE.
        if (fs::OpenAt(staging_, wanted, DELETE | FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY | FILE_TRAVERSE,
                       FILE_OPEN, 0, item) < 0)
            return Status::IoError;
        directory = fs::IsDirectory(item);
    }
    if (beforeRename) beforeRename();

    Status status = Status::IoError;
    std::wstring name;
    for (int n = 1; n <= 1000; ++n) {
        name = paths::Numbered(wanted, n, directory);
        const NTSTATUS renamed = fs::RenameAt(item, parent_, name);
        if (renamed >= 0) {
            status = Status::Ok;
            break;
        }
        if (renamed != fs::kCollision) {
            status = FromNt(renamed) == Status::AccessDenied ? Status::AccessDenied : Status::IoError;
            break;
        }
    }

    bool removeItem = false;
    if (status == Status::Ok && stable_) {
        bool intact = true;
        if (item == staging_) {
            intact = OnlyOwned(staging_, 0);
        } else {
            intact = Unchanged(item) && (!directory || OnlyOwned(item, 0));
        }
        if (!intact) {
            status = Status::UnsafeEntry;
            // Si torna indietro; se non si puo', si elimina il nostro e il resto resta dov'e'.
            removeItem = fs::RenameAt(item, item == staging_ ? parent_ : staging_, original) < 0 && item != staging_;
        }
    }
    if (removeItem) {
        if (directory) {
            fs::Removal removal;
            fs::RemoveOwned(item, owned_, removal);
        }
        fs::Delete(item);
    }
    if (item != staging_) CloseHandle(item);
    if (status != Status::Ok) return status;

    result = folder_ + L"\\" + name;
    published_ = true;
    if (top.size() == 1) fs::Delete(staging_);  // vuota
    journal_.Remove();
    CloseHandle(staging_);
    staging_ = nullptr;
    return Status::Ok;
}

}  // namespace dz
