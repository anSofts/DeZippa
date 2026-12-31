// Operazioni relative a handle: nessun percorso viene risolto due volte.
#pragma once
#include <windows.h>
#include <winternl.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include <array>
#include <cstdint>

namespace dz::fs {

constexpr NTSTATUS kCollision = static_cast<NTSTATUS>(0xC0000035L);
constexpr NTSTATUS kNotDirectory = static_cast<NTSTATUS>(0xC0000103L);
constexpr NTSTATUS kIsDirectory = static_cast<NTSTATUS>(0xC00000BAL);
constexpr NTSTATUS kReparse = static_cast<NTSTATUS>(0xC000050BL);
constexpr NTSTATUS kAccessDenied = static_cast<NTSTATUS>(0xC0000022L);
constexpr NTSTATUS kDiskFull = static_cast<NTSTATUS>(0xC000007FL);

constexpr ACCESS_MASK kDirAccess = FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY |
                                   FILE_READ_ATTRIBUTES;

// Identita' di un oggetto: (volume, id a 128 bit).
using Id = std::pair<std::uint64_t, std::array<std::uint8_t, 16>>;

std::wstring Long(const std::wstring& path);
NTSTATUS OpenAt(HANDLE root, const std::wstring& name, ACCESS_MASK access, ULONG disposition, ULONG options,
                HANDLE& out, bool* created = nullptr);
NTSTATUS RenameAt(HANDLE item, HANDLE root, const std::wstring& name);
bool Identity(HANDLE handle, Id& id);
bool IsReparsePoint(HANDLE handle);
bool IsDirectory(HANDLE handle);
bool List(HANDLE directory, std::vector<std::wstring>& names);
bool Delete(HANDLE handle);

struct Removal {
    int foreign = 0;  // non creati da DeZippa: lasciati dove sono
    int failed = 0;   // nostri ma non eliminabili ora (es. aperti da un altro programma)
};

// Elimina, dentro `directory`, solo gli oggetti il cui identificativo e' in `owned`.
// Non attraversa mai reparse point. La cartella stessa non viene eliminata.
void RemoveOwned(HANDLE directory, const std::set<Id>& owned, Removal& result, int depth = 0);

}  // namespace dz::fs
