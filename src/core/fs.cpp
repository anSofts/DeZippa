#include "fs.h"

#include <cstring>

#ifndef OBJ_DONT_REPARSE
#define OBJ_DONT_REPARSE 0x00001000L
#endif

extern "C" NTSTATUS NTAPI NtSetInformationFile(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);

namespace dz::fs {

std::wstring Long(const std::wstring& path) {
    if (path.rfind(L"\\\\?\\", 0) == 0) return path;
    if (path.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + path.substr(2);
    return L"\\\\?\\" + path;
}

NTSTATUS OpenAt(HANDLE root, const std::wstring& name, ACCESS_MASK access, ULONG disposition, ULONG options,
                HANDLE& out, bool* created) {
    out = nullptr;
    // UNICODE_STRING conta i byte in 16 bit: oltre, si aprirebbe un nome diverso da quello convalidato.
    if (name.size() > 32767) return static_cast<NTSTATUS>(0xC0000106L);  // STATUS_NAME_TOO_LONG
    UNICODE_STRING text;
    text.Buffer = const_cast<PWSTR>(name.data());
    text.Length = text.MaximumLength = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &text, OBJ_CASE_INSENSITIVE | OBJ_DONT_REPARSE, root, nullptr);
    IO_STATUS_BLOCK io{};
    const NTSTATUS status =
        NtCreateFile(&out, access | SYNCHRONIZE, &attributes, &io, nullptr, FILE_ATTRIBUTE_NORMAL,
                     FILE_SHARE_READ | FILE_SHARE_WRITE, disposition,
                     options | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT, nullptr, 0);
    if (created) *created = status >= 0 && io.Information == 2 /* FILE_CREATED */;
    return status;
}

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
    std::memcpy(info->FileName, name.data(), info->FileNameLength);
    IO_STATUS_BLOCK io{};
    return NtSetInformationFile(item, &io, info, static_cast<ULONG>(buffer.size()), 10 /* FileRenameInformation */);
}

bool Identity(HANDLE handle, Id& id) {
    FILE_ID_INFO info{};
    if (GetFileInformationByHandleEx(handle, FileIdInfo, &info, sizeof(info))) {
        id.first = info.VolumeSerialNumber;
        std::memcpy(id.second.data(), info.FileId.Identifier, 16);
        return true;
    }
    BY_HANDLE_FILE_INFORMATION basic{};
    if (!GetFileInformationByHandle(handle, &basic)) return false;
    id.first = basic.dwVolumeSerialNumber;
    id.second.fill(0);
    std::memcpy(id.second.data(), &basic.nFileIndexLow, 4);
    std::memcpy(id.second.data() + 4, &basic.nFileIndexHigh, 4);
    return true;
}

static DWORD Attributes(HANDLE handle) {
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof(info)))
        return INVALID_FILE_ATTRIBUTES;  // tutti i bit: trattato come reparse point
    return info.FileAttributes;
}

bool IsReparsePoint(HANDLE handle) { return (Attributes(handle) & FILE_ATTRIBUTE_REPARSE_POINT) != 0; }
bool IsDirectory(HANDLE handle) { return (Attributes(handle) & FILE_ATTRIBUTE_DIRECTORY) != 0; }

bool List(HANDLE directory, std::vector<std::wstring>& names) {
    names.clear();
    alignas(8) unsigned char buffer[1 << 16];
    auto kind = FileIdBothDirectoryRestartInfo;
    while (GetFileInformationByHandleEx(directory, kind, buffer, sizeof(buffer))) {
        kind = FileIdBothDirectoryInfo;
        for (auto* item = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(buffer);;) {
            std::wstring name(item->FileName, item->FileNameLength / sizeof(wchar_t));
            if (name != L"." && name != L"..") names.push_back(std::move(name));
            if (!item->NextEntryOffset) break;
            item = reinterpret_cast<FILE_ID_BOTH_DIR_INFO*>(reinterpret_cast<unsigned char*>(item) + item->NextEntryOffset);
        }
    }
    return GetLastError() == ERROR_NO_MORE_FILES;
}

bool Delete(HANDLE handle) {
    FILE_DISPOSITION_INFO_EX extended{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                                      FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
    if (SetFileInformationByHandle(handle, FileDispositionInfoEx, &extended, sizeof(extended))) return true;
    if (GetLastError() == ERROR_DIR_NOT_EMPTY) return false;
    FILE_DISPOSITION_INFO basic{TRUE};  // filesystem senza semantica POSIX
    return SetFileInformationByHandle(handle, FileDispositionInfo, &basic, sizeof(basic)) != 0;
}

void RemoveOwned(HANDLE directory, const std::set<Id>& owned, Removal& result, int depth) {
    std::vector<std::wstring> names;
    if (depth > 130 || !List(directory, names)) { ++result.failed; return; }
    for (const auto& name : names) {
        HANDLE child = nullptr;
        const NTSTATUS status = OpenAt(directory, name, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES |
                                       FILE_LIST_DIRECTORY | FILE_TRAVERSE, FILE_OPEN, 0, child);
        if (status < 0) {
            status == kReparse ? ++result.foreign : ++result.failed;  // DeZippa non crea reparse point
            continue;
        }
        Id id;
        if (IsReparsePoint(child) || !Identity(child, id) || !owned.count(id)) {
            ++result.foreign;
        } else {
            const int before = result.foreign + result.failed;
            if (IsDirectory(child)) RemoveOwned(child, owned, result, depth + 1);
            if (!Delete(child) && result.foreign + result.failed == before) ++result.failed;
        }
        CloseHandle(child);
    }
}

}  // namespace dz::fs
