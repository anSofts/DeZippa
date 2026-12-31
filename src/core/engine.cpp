#include "engine.h"

#include <windows.h>

#include <algorithm>

#include "destination.h"
#include "fs.h"

namespace dz {
namespace {

struct File {
    HANDLE h;
    explicit File(const std::wstring& path)
        : h(CreateFileW(fs::Long(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

// Record di fine catalogo ZIP: sta negli ultimi 22 byte, piu' un commento di al massimo 64 KiB.
bool HasZipTrailer(HANDLE file) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return false;
    const LONGLONG length = std::min<LONGLONG>(size.QuadPart, 22 + 65535);
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart - length;
    std::string tail(static_cast<std::size_t>(length), '\0');
    DWORD got = 0;
    if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) ||
        !ReadFile(file, tail.data(), static_cast<DWORD>(tail.size()), &got, nullptr))
        return false;
    tail.resize(got);
    return tail.find("PK\x05\x06", 0, 4) != std::string::npos;
}

}  // namespace

Limits DefaultLimits() {
    Limits limits;
    MEMORYSTATUSEX memory{sizeof(memory)};
    if (GlobalMemoryStatusEx(&memory))
        limits.maxDecoderMemory = std::min<std::uint64_t>(limits.maxDecoderMemory, memory.ullTotalPhys / 2);
    return limits;
}

std::wstring DefaultJournalDir() {
    wchar_t local[32768];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
    return n && n < 32768 ? std::wstring(local) + L"\\Dezippa\\journal" : std::wstring();
}

Format Detect(const std::wstring& path) {
    File file(path);
    if (file.h == INVALID_HANDLE_VALUE) return Format::Unknown;
    unsigned char head[512]{};
    DWORD got = 0;
    if (!ReadFile(file.h, head, sizeof(head), &got, nullptr)) return Format::Unknown;
    const Format format = DetectBytes(head, got);
    // ZIP con dati in testa o diviso in .z01/.zip: la firma non e' all'inizio, il catalogo in coda si'.
    if (format == Format::Unknown && path.size() > 4 && _wcsicmp(path.c_str() + path.size() - 4, L".zip") == 0 &&
        HasZipTrailer(file.h))
        return Format::Zip;
    return format;
}

Outcome Extract(const std::wstring& archivePath, PasswordProvider* passwords, const Limits& limits,
                const std::wstring& journalDir, const Isolation& isolation, Progress* progress) {
    Outcome outcome;
    // Un archivio che non si apre non e' un formato sconosciuto.
    if (const File probe(archivePath); probe.h == INVALID_HANDLE_VALUE) {
        outcome.status = GetLastError() == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::IoError;
        return outcome;
    }
    const Format format = Detect(archivePath);
    if (format == Format::Unknown) {
        outcome.status = Status::Unsupported;
        return outcome;
    }

    Destination destination(archivePath, limits, journalDir, progress);
    Status status = destination.Prepare();
    if (status == Status::Ok)
        status = DecodeIsolated(isolation, archivePath, format, passwords, limits, destination, outcome.worker);
    if (status == Status::Ok && isolation.cancel && WaitForSingleObject(isolation.cancel, 0) == WAIT_OBJECT_0)
        status = Status::Cancelled;
    if (status == Status::Ok) status = destination.Publish(outcome.output);
    outcome.status = status;
    outcome.warnings = destination.Warnings();
    return outcome;
}

}  // namespace dz
