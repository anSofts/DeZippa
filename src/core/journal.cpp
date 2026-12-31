// Formato: "DZJ1", cartella dell'archivio, nome della cartella di appoggio, poi record da 24 byte
// (volume + id). Il primo record e' la cartella di appoggio. Un record troncato si ignora.
#include "journal.h"

#include <cstring>
#include <memory>

namespace dz {
namespace {

constexpr std::size_t kRecord = 24;
constexpr LONGLONG kMaxJournal = 64 << 20;

bool WriteAll(HANDLE file, const void* data, std::size_t size) {
    DWORD written = 0;
    return WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) && written == size;
}

void AppendText(std::vector<char>& out, const std::wstring& text) {
    const auto length = static_cast<std::uint16_t>(text.size());
    out.insert(out.end(), reinterpret_cast<const char*>(&length), reinterpret_cast<const char*>(&length) + 2);
    const char* p = reinterpret_cast<const char*>(text.data());
    out.insert(out.end(), p, p + text.size() * sizeof(wchar_t));
}

bool ReadText(const std::vector<char>& data, std::size_t& at, std::wstring& text) {
    std::uint16_t length = 0;
    if (data.size() - at < 2) return false;
    std::memcpy(&length, data.data() + at, 2);
    at += 2;
    if (data.size() - at < length * sizeof(wchar_t)) return false;
    text.resize(length);
    std::memcpy(text.data(), data.data() + at, length * sizeof(wchar_t));
    at += length * sizeof(wchar_t);
    return true;
}

void RecoverOne(HANDLE file, Recovery& result) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > kMaxJournal) { ++result.kept; return; }
    std::vector<char> data(static_cast<std::size_t>(size.QuadPart));
    DWORD got = 0;
    if (!ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &got, nullptr) || got != data.size()) {
        ++result.busy;
        return;
    }
    std::size_t at = 4;
    std::wstring parent, staging;
    const bool valid = data.size() >= 4 && std::memcmp(data.data(), "DZJ1", 4) == 0 && ReadText(data, at, parent) &&
                       ReadText(data, at, staging) && staging.size() <= 255 && staging.rfind(L".dezippa-", 0) == 0 &&
                       staging.find_first_of(L"\\/:") == std::wstring::npos;
    if (!valid) { fs::Delete(file); return; }  // registro incompleto: nessun dato da toccare

    std::vector<fs::Id> ids;
    for (; data.size() - at >= kRecord; at += kRecord) {
        fs::Id id;
        std::memcpy(&id.first, data.data() + at, 8);
        std::memcpy(id.second.data(), data.data() + at + 8, 16);
        ids.push_back(id);
    }

    HANDLE parentHandle = CreateFileW(fs::Long(parent + L"\\").c_str(), fs::kDirAccess,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (parentHandle == INVALID_HANDLE_VALUE) { ++result.busy; return; }  // unita' scollegata: si riprova
    HANDLE folder = nullptr;
    const NTSTATUS opened = fs::OpenAt(parentHandle, staging, fs::kDirAccess | DELETE, FILE_OPEN,
                                       FILE_DIRECTORY_FILE, folder);
    CloseHandle(parentHandle);
    constexpr NTSTATUS kNotFound = static_cast<NTSTATUS>(0xC0000034L);
    if (opened < 0) {
        if (opened == kNotFound) fs::Delete(file);  // pubblicata o gia' rimossa
        else if (opened == fs::kReparse || opened == fs::kNotDirectory) { fs::Delete(file); ++result.kept; }
        else ++result.busy;
        return;
    }

    fs::Id current;
    if (ids.empty()) {
        // Interrotto subito dopo la creazione: si toglie solo se vuota.
        if (fs::Delete(folder)) ++result.cleaned;
        else ++result.kept;
        fs::Delete(file);
    } else if (!fs::Identity(folder, current) || current != ids.front() || fs::IsReparsePoint(folder)) {
        ++result.kept;  // stesso nome, oggetto diverso: non e' nostro
        fs::Delete(file);
    } else {
        fs::Removal removal;
        fs::RemoveOwned(folder, std::set<fs::Id>(ids.begin() + 1, ids.end()), removal);
        if (removal.failed) {
            ++result.busy;
        } else {
            fs::Delete(folder) ? ++result.cleaned : ++result.kept;
            fs::Delete(file);
        }
    }
    CloseHandle(folder);
}

}  // namespace

bool Journal::Create(const std::wstring& journalDir, const std::wstring& parent, const std::wstring& staging) {
    if (journalDir.empty() || parent.size() > 32000) return false;
    const auto slash = journalDir.find_last_of(L'\\');
    if (slash != std::wstring::npos) CreateDirectoryW(fs::Long(journalDir.substr(0, slash)).c_str(), nullptr);
    CreateDirectoryW(fs::Long(journalDir).c_str(), nullptr);
    file_ = CreateFileW(fs::Long(journalDir + L"\\" + staging.substr(1) + L".dzj").c_str(), GENERIC_WRITE | DELETE, 0,
                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) return false;
    std::vector<char> header{'D', 'Z', 'J', '1'};
    AppendText(header, parent);
    AppendText(header, staging);
    return WriteAll(file_, header.data(), header.size());
}

void Journal::Add(const fs::Id& id) {
    if (file_ == INVALID_HANDLE_VALUE) return;
    char record[kRecord];
    std::memcpy(record, &id.first, 8);
    std::memcpy(record + 8, id.second.data(), 16);
    WriteAll(file_, record, sizeof(record));  // se fallisce, il recupero conserva l'oggetto
}

void Journal::Remove() {
    if (file_ == INVALID_HANDLE_VALUE) return;
    fs::Delete(file_);
    CloseHandle(file_);
    file_ = INVALID_HANDLE_VALUE;
}

Recovery Recover(const std::wstring& journalDir) {
    Recovery result;
    if (journalDir.empty()) return result;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(fs::Long(journalDir + L"\\*.dzj").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return result;
    do {
        HANDLE file = CreateFileW(fs::Long(journalDir + L"\\" + data.cFileName).c_str(), GENERIC_READ | DELETE, 0,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE) { ++result.busy; continue; }  // estrazione in corso
        RecoverOne(file, result);
        CloseHandle(file);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return result;
}

}  // namespace dz
