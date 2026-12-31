#include "destination.h"

#include <windows.h>
#include <winternl.h>

#include <algorithm>

#ifndef OBJ_DONT_REPARSE
#define OBJ_DONT_REPARSE 0x00001000L
#endif

extern "C" NTSTATUS NTAPI NtSetInformationFile(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);

namespace dz {
namespace {

constexpr NTSTATUS kCollision = static_cast<NTSTATUS>(0xC0000035L);  // STATUS_OBJECT_NAME_COLLISION
constexpr NTSTATUS kNotDirectory = static_cast<NTSTATUS>(0xC0000103L);
constexpr NTSTATUS kIsDirectory = static_cast<NTSTATUS>(0xC00000BAL);
constexpr NTSTATUS kReparse = static_cast<NTSTATUS>(0xC000050BL);  // STATUS_REPARSE_POINT_ENCOUNTERED

// Una junction messa al posto di una cartella si apre come oggetto a se': va riconosciuta.
bool IsReparsePoint(HANDLE handle) {
    FILE_ATTRIBUTE_TAG_INFO info{};
    return !GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof(info)) ||
           (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

std::wstring Long(const std::wstring& path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    if (path.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + path.substr(2);
    return L"\\\\?\\" + path;
}

// Apertura relativa a un handle di cartella gia' verificato, senza seguire reparse point.
NTSTATUS OpenAt(HANDLE root, const std::wstring& name, ACCESS_MASK access, ULONG disposition, ULONG options,
                HANDLE& out) {
    UNICODE_STRING text;
    text.Buffer = const_cast<PWSTR>(name.data());
    text.Length = text.MaximumLength = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &text, OBJ_CASE_INSENSITIVE | OBJ_DONT_REPARSE, root, nullptr);
    IO_STATUS_BLOCK io{};
    out = nullptr;
    return NtCreateFile(&out, access | SYNCHRONIZE, &attributes, &io, nullptr, FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, disposition,
                        options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT, nullptr, 0);
}

constexpr ACCESS_MASK kDirAccess = FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY |
                                   FILE_READ_ATTRIBUTES;

// Rinomina dentro `root` senza mai sostituire.
NTSTATUS RenameAt(HANDLE item, HANDLE root, const std::wstring& name) {
    struct Info {
        BOOLEAN ReplaceIfExists;
        HANDLE RootDirectory;
        ULONG FileNameLength;
        WCHAR FileName[1];
    };
    std::vector<unsigned char> buffer(sizeof(Info) + name.size() * sizeof(wchar_t));
    auto* info = reinterpret_cast<Info*>(buffer.data());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = root;
    info->FileNameLength = static_cast<ULONG>(name.size() * sizeof(wchar_t));
    memcpy(info->FileName, name.data(), info->FileNameLength);
    IO_STATUS_BLOCK io{};
    return NtSetInformationFile(item, &io, info, static_cast<ULONG>(buffer.size()), 10 /* FileRenameInformation */);
}

std::wstring Numbered(const std::wstring& name, int n, bool directory) {
    if (n < 2) return name;
    const auto dot = directory ? std::wstring::npos : name.find_last_of(L'.');
    const std::wstring number = L" " + std::to_wstring(n);
    if (dot == std::wstring::npos || dot == 0) return name + number;
    return name.substr(0, dot) + number + name.substr(dot);
}

bool Reserved(const std::wstring& name) {
    std::wstring stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (auto& c : stem) c = static_cast<wchar_t>(towupper(c));
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" || stem == L"CONIN$" || stem == L"CONOUT$")
        return true;
    if (stem.size() == 4 && (stem.rfind(L"COM", 0) == 0 || stem.rfind(L"LPT", 0) == 0))
        return std::wstring(L"123456789\u00B9\u00B2\u00B3").find(stem[3]) != std::wstring::npos;
    return false;
}

// Divide in componenti semplici. false = percorso pericoloso, si rifiuta l'intera estrazione.
bool Split(const std::wstring& path, std::vector<std::wstring>& parts) {
    parts.clear();
    if (path.empty() || path[0] == L'\\' || path[0] == L'/') return false;
    if (path.size() > 1 && path[1] == L':') return false;
    std::size_t at = 0;
    while (at <= path.size()) {
        std::size_t end = path.find_first_of(L"\\/", at);
        if (end == std::wstring::npos) end = path.size();
        std::wstring part = path.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..") return false;
        for (auto& c : part)
            if (c < 32 || std::wstring(L"<>:\"|?*").find(c) != std::wstring::npos) c = L'_';
        // Win32 toglie punti e spazi finali: l'ultimo diventa '_' per non creare nomi ambigui.
        if (part.back() == L'.' || part.back() == L' ') part.back() = L'_';
        if (Reserved(part)) part.insert(0, L"_");
        if (part.size() > 255) return false;
        parts.push_back(part);
    }
    return parts.size() <= 128;  // vuoto: la voce indica la radice, es. "./"
}

// Elimina un albero senza attraversare reparse point.
void RemoveTree(const std::wstring& path) {
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = data.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring child = path + L"\\" + name;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(child.c_str());
            else if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(child.c_str());
            else RemoveTree(child);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

std::wstring BaseName(const std::wstring& archive) {
    std::wstring name = archive.substr(archive.find_last_of(L'\\') + 1);
    auto strip = [&](const wchar_t* extension) {
        const std::size_t n = wcslen(extension);
        if (name.size() > n && _wcsicmp(name.c_str() + name.size() - n, extension) == 0) {
            name.resize(name.size() - n);
            return true;
        }
        return false;
    };
    strip(L".001");
    for (const wchar_t* e : {L".zip", L".7z", L".rar", L".tar", L".gz", L".bz2", L".xz", L".zst", L".tgz"})
        if (strip(e)) break;
    strip(L".tar");
    strip(L".part1");
    strip(L".part01");
    return name.empty() ? L"archivio" : name;
}

}  // namespace

Destination::~Destination() {
    CloseFile();
    if (staging_) CloseHandle(staging_);
    if (!published_ && !stagingName_.empty()) RemoveTree(Long(folder_ + L"\\" + stagingName_));
    if (parent_) CloseHandle(parent_);
}

void Destination::CloseFile() {
    if (file_) CloseHandle(file_);
    if (fileParent_ && fileParent_ != staging_) CloseHandle(fileParent_);
    file_ = fileParent_ = nullptr;
}

Status Destination::Prepare() {
    folder_ = archive_.substr(0, archive_.find_last_of(L'\\'));
    // La cartella dell'archivio e' scelta dall'utente: qui i reparse point sono legittimi.
    parent_ = CreateFileW(Long(folder_ + L"\\").c_str(), kDirAccess, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (parent_ == INVALID_HANDLE_VALUE) { parent_ = nullptr; return Status::IoError; }

    DWORD flags = 0;
    streams_ = GetVolumeInformationByHandleW(parent_, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) &&
               (flags & FILE_NAMED_STREAMS);

    HANDLE zone = CreateFileW((Long(archive_) + L":Zone.Identifier").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, 0, nullptr);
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

    for (int attempt = 0; attempt < 16; ++attempt) {
        LARGE_INTEGER tick;
        QueryPerformanceCounter(&tick);
        const std::wstring name = L".dezippa-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(tick.QuadPart) + L"-" + std::to_wstring(attempt);
        const NTSTATUS status =
            OpenAt(parent_, name, kDirAccess | DELETE, FILE_CREATE, FILE_DIRECTORY_FILE, staging_);
        if (status >= 0) { stagingName_ = name; return Status::Ok; }
        if (status != kCollision) break;
    }
    return Status::IoError;
}

Status Destination::Begin(const Entry& entry) {
    CloseFile();
    if (++entries_ > limits_.maxEntries) return Status::LimitExceeded;
    std::vector<std::wstring> parts;
    if (!Split(entry.path, parts)) return Status::UnsafeEntry;
    if (parts.empty()) return entry.kind == EntryKind::Directory ? Status::Ok : Status::UnsafeEntry;
    if (entry.kind == EntryKind::Link) {
        warnings_.push_back(L"link-ignorato " + entry.path);
        return Status::Ok;
    }
    if (entry.size && *entry.size > limits_.maxBytes - bytes_) return Status::LimitExceeded;

    HANDLE current = staging_;
    const std::size_t folders = parts.size() - (entry.kind == EntryKind::File ? 1 : 0);
    for (std::size_t i = 0; i < folders; ++i) {
        HANDLE next = nullptr;
        const NTSTATUS status = OpenAt(current, parts[i], kDirAccess, FILE_OPEN_IF, FILE_DIRECTORY_FILE, next);
        if (current != staging_) CloseHandle(current);
        if (status < 0)
            return status == kNotDirectory || status == kCollision || status == kReparse ? Status::UnsafeEntry : Status::IoError;
        current = next;
        if (IsReparsePoint(current)) {
            CloseHandle(current);
            return Status::UnsafeEntry;
        }
    }
    if (entry.kind == EntryKind::Directory) {
        if (current != staging_) CloseHandle(current);
        return Status::Ok;
    }

    for (int n = 1; n <= 1000; ++n) {
        const std::wstring name = Numbered(parts.back(), n, false);
        const NTSTATUS status = OpenAt(current, name, GENERIC_WRITE | FILE_READ_ATTRIBUTES, FILE_CREATE,
                                       FILE_NON_DIRECTORY_FILE, file_);
        if (status >= 0) {
            fileParent_ = current;
            fileName_ = name;
            mtime_ = entry.mtime;
            return Status::Ok;
        }
        if (status != kCollision && status != kIsDirectory) break;
    }
    if (current != staging_) CloseHandle(current);
    return Status::IoError;
}

Status Destination::Write(const void* data, std::size_t size) {
    if (!file_) return Status::Ok;  // voce ignorata
    if (size > limits_.maxBytes - bytes_) return Status::LimitExceeded;
    bytes_ += size;
    auto* p = static_cast<const char*>(data);
    while (size) {
        DWORD written = 0;
        if (!WriteFile(file_, p, static_cast<DWORD>(std::min<std::size_t>(size, 1u << 30)), &written, nullptr) || !written)
            return Status::IoError;
        p += written;
        size -= written;
    }
    return Status::Ok;
}

Status Destination::MarkOfTheWeb(void* parent, const std::wstring& name) {
    if (zone_.empty() || !streams_) return Status::Ok;
    HANDLE stream = nullptr;
    if (OpenAt(parent, name + L":Zone.Identifier", GENERIC_WRITE, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, stream) < 0)
        return Status::IoError;
    DWORD written = 0;
    const BOOL ok = WriteFile(stream, zone_.data(), static_cast<DWORD>(zone_.size()), &written, nullptr);
    CloseHandle(stream);
    return ok && written == zone_.size() ? Status::Ok : Status::IoError;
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
    const std::wstring stagingPath = Long(folder_ + L"\\" + stagingName_);
    std::vector<std::pair<std::wstring, bool>> top;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((stagingPath + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return Status::IoError;
    do {
        const std::wstring name = data.cFileName;
        if (name != L"." && name != L"..")
            top.push_back({name, (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    } while (top.size() < 2 && FindNextFileW(find, &data));
    FindClose(find);

    HANDLE item = staging_;
    std::wstring wanted = BaseName(archive_);
    bool directory = true;
    if (top.size() == 1) {
        wanted = top[0].first;
        directory = top[0].second;
        if (OpenAt(staging_, wanted, DELETE, FILE_OPEN, 0, item) < 0) return Status::IoError;
    }
    Status status = Status::IoError;
    for (int n = 1; n <= 1000; ++n) {
        const std::wstring name = Numbered(wanted, n, directory);
        const NTSTATUS renamed = RenameAt(item, parent_, name);
        if (renamed >= 0) {
            result = folder_ + L"\\" + name;
            status = Status::Ok;
            break;
        }
        if (renamed != kCollision) break;
    }
    if (item != staging_) CloseHandle(item);
    if (status != Status::Ok) return status;
    published_ = true;
    CloseHandle(staging_);
    staging_ = nullptr;
    if (top.size() == 1) RemoveDirectoryW(stagingPath.c_str());
    return Status::Ok;
}

}  // namespace dz
