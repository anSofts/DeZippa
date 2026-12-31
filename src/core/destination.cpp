#include "destination.h"

#include <algorithm>

#include "paths.h"

namespace dz {
namespace {

constexpr std::uint64_t kSpaceCheckEvery = 64ull << 20;

Status FromNt(NTSTATUS status) {
    if (status == fs::kDiskFull) return Status::DiskFull;
    if (status == fs::kAccessDenied) return Status::AccessDenied;
    if (status == fs::kNotDirectory || status == fs::kCollision || status == fs::kReparse) return Status::UnsafeEntry;
    return Status::IoError;
}

Status FromLastError() {
    const DWORD error = GetLastError();
    if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL) return Status::DiskFull;
    return error == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::IoError;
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

Status Destination::Prepare() {
    folder_ = archive_.substr(0, archive_.find_last_of(L'\\'));
    // La cartella dell'archivio e' scelta dall'utente: qui i reparse point sono legittimi.
    parent_ = CreateFileW(fs::Long(folder_ + L"\\").c_str(), fs::kDirAccess, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (parent_ == INVALID_HANDLE_VALUE) { parent_ = nullptr; return FromLastError(); }

    DWORD flags = 0;
    wchar_t filesystem[16]{};
    streams_ = GetVolumeInformationByHandleW(parent_, nullptr, 0, nullptr, nullptr, &flags, filesystem, 16) &&
               (flags & FILE_NAMED_STREAMS);
    // Il recupero si fida degli identificativi dei file, stabili solo su NTFS e ReFS.
    if (!journalDir_.empty() && wcscmp(filesystem, L"NTFS") != 0 && wcscmp(filesystem, L"ReFS") != 0) {
        journalDir_.clear();
        warnings_.push_back(L"recupero-non-disponibile");
    }

    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(fs::Long(archive_).c_str(), GetFileExInfoStandard, &data)) return Status::IoError;
    input_ = (std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;

    HANDLE zone = CreateFileW((fs::Long(archive_) + L":Zone.Identifier").c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    if (zone != INVALID_HANDLE_VALUE) {
        char buffer[4096];
        DWORD got = 0;
        const BOOL ok = ReadFile(zone, buffer, sizeof(buffer), &got, nullptr);
        CloseHandle(zone);
        if (!ok) return Status::IoError;  // non si perde il marchio in silenzio
        zone_.assign(buffer, got);
    } else {
        const DWORD error = GetLastError();
        if (streams_ && error != ERROR_FILE_NOT_FOUND) return Status::IoError;
    }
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
    if (!GetDiskFreeSpaceExW(fs::Long(folder_ + L"\\").c_str(), &available, nullptr, nullptr))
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
    return FromNt(status) == Status::UnsafeEntry ? Status::IoError : FromNt(status);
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

Status Destination::End() {
    if (!file_) return Status::Ok;
    // Il marchio va scritto prima della pubblicazione; la data dopo, perche' scrivere lo stream la cambia.
    const Status marked = MarkOfTheWeb(fileParent_, fileName_);
    if (marked == Status::Ok && mtime_) {
        FILETIME time{static_cast<DWORD>(*mtime_), static_cast<DWORD>(*mtime_ >> 32)};
        SetFileTime(file_, nullptr, nullptr, &time);
    }
    CloseFile();
    return marked;
}

Status Destination::Publish(std::wstring& result) {
    CloseFile();
    std::vector<std::wstring> top;
    if (!fs::List(staging_, top)) return Status::IoError;

    HANDLE item = staging_;
    std::wstring wanted = paths::BaseName(archive_);
    bool directory = true;
    if (top.size() == 1) {
        wanted = top[0];
        if (fs::OpenAt(staging_, wanted, DELETE | FILE_READ_ATTRIBUTES, FILE_OPEN, 0, item) < 0)
            return Status::IoError;
        directory = fs::IsDirectory(item);
    }
    Status status = Status::IoError;
    for (int n = 1; n <= 1000; ++n) {
        const std::wstring name = paths::Numbered(wanted, n, directory);
        const NTSTATUS renamed = fs::RenameAt(item, parent_, name);
        if (renamed >= 0) {
            result = folder_ + L"\\" + name;
            status = Status::Ok;
            break;
        }
        if (renamed != fs::kCollision) {
            status = FromNt(renamed) == Status::AccessDenied ? Status::AccessDenied : Status::IoError;
            break;
        }
    }
    if (item != staging_) CloseHandle(item);
    if (status != Status::Ok) return status;
    published_ = true;
    if (top.size() == 1) fs::Delete(staging_);  // vuota
    journal_.Remove();
    CloseHandle(staging_);
    staging_ = nullptr;
    return Status::Ok;
}

}  // namespace dz
