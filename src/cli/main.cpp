// CLI del prototipo (processo principale). La password, se serve, si legge da stdin: mai dalla riga
// di comando. La decodifica avviene in DeZippaWorker.exe: qui 7z.dll non viene mai caricata.
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <string>
#include <thread>

#include "engine.h"
#include "journal.h"

namespace {

std::string Utf8(const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

class StdinPassword final : public dz::PasswordProvider {
public:
    explicit StdinPassword(bool enabled) {
        if (!enabled) return;
        char line[512]{};
        if (!std::fgets(line, sizeof(line), stdin)) return;
        std::string text(line);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        value_.emplace(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), value_->data(), n);
        SecureZeroMemory(line, sizeof(line));
        SecureZeroMemory(text.data(), text.size());
    }
    ~StdinPassword() override {
        if (value_) SecureZeroMemory(value_->data(), value_->size() * sizeof(wchar_t));
    }
    std::optional<std::wstring> Password() override { return value_; }

private:
    std::optional<std::wstring> value_;
};

const char* Name(dz::Status s) {
    static const char* names[] = {"ok", "cancelled", "unsupported", "password-required",
                                  "wrong-password-or-corrupt", "corrupt", "missing-volume", "unsafe-entry",
                                  "limit-exceeded", "io-error", "ratio-exceeded", "disk-full", "worker-failed",
                                  "isolation-unavailable"};
    return names[static_cast<int>(s)];
}

HANDLE cancelEvent;

BOOL WINAPI OnControl(DWORD) {
    SetEvent(cancelEvent);
    return TRUE;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    std::wstring archive, journal;
    bool password = false, recoverOnly = false, describe = false;
    DWORD cancelAfter = INFINITE;
    dz::Limits limits = dz::DefaultLimits();
    dz::Isolation isolation;
    isolation.workerPath = dz::DefaultWorkerPath();
    wchar_t local[32768];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
    if (n && n < 32768) journal = std::wstring(local) + L"\\Dezippa\\journal";

    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        auto number = [&] { return i + 1 < argc ? _wcstoui64(argv[++i], nullptr, 10) : 0; };
        if (a == L"--password-stdin") password = true;
        else if (a == L"--recover") recoverOnly = true;
        else if (a == L"--describe") describe = true;
        else if (a == L"--journal" && i + 1 < argc) journal = argv[++i];
        else if (a == L"--max-bytes") limits.maxBytes = number();
        else if (a == L"--max-entries") limits.maxEntries = number();
        else if (a == L"--max-ratio") limits.maxRatio = number();
        else if (a == L"--ratio-floor") limits.ratioFloor = number();
        else if (a == L"--min-free") limits.minFreeBytes = number();
        else if (a == L"--max-memory") isolation.jobMemory = limits.maxDecoderMemory = number();
        else if (a == L"--max-cpu") limits.maxCpuSeconds = number();
        else if (a == L"--idle-timeout") isolation.idleTimeoutMs = static_cast<DWORD>(number());
        else if (a == L"--cancel-after") cancelAfter = static_cast<DWORD>(number());
        else archive = a;
    }
    if (archive.empty() && !recoverOnly && !describe) {
        std::fprintf(stderr, "uso: dzproto [opzioni] ARCHIVIO | --recover | --describe\n");
        return 64;
    }

    if (describe) {
        std::vector<std::wstring> lines;
        dz::WorkerStats stats;
        struct : dz::EntrySink {
            dz::Status Begin(const dz::Entry&) override { return dz::Status::WorkerFailed; }
            dz::Status Write(const void*, std::size_t) override { return dz::Status::WorkerFailed; }
            dz::Status End() override { return dz::Status::WorkerFailed; }
        } nothing;
        const dz::Status status = dz::DecodeIsolated(isolation, L"", dz::Format::Unknown, nullptr, limits, nothing,
                                                     stats, &lines);
        for (const auto& line : lines) std::printf("%s\n", Utf8(line).c_str());
        return static_cast<int>(status);
    }

    const dz::Recovery recovery = dz::Recover(journal);
    if (recovery.cleaned || recovery.kept || recovery.busy)
        std::printf("recovery cleaned=%d kept=%d busy=%d\n", recovery.cleaned, recovery.kept, recovery.busy);
    if (recoverOnly) return 0;

    wchar_t full[32768];
    if (!GetFullPathNameW(archive.c_str(), 32768, full, nullptr)) return 66;

    cancelEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(OnControl, TRUE);
    isolation.cancel = cancelEvent;
    if (cancelAfter != INFINITE) std::thread([cancelAfter] { Sleep(cancelAfter); SetEvent(cancelEvent); }).detach();

    StdinPassword provider(password);
    const dz::Outcome outcome = dz::Extract(full, &provider, limits, journal, isolation);
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory))) {
        // peak-commit: memoria privata impegnata; peak-working-set: pagine residenti, DLL comprese.
        std::printf("peak-commit %llu\n", static_cast<unsigned long long>(memory.PeakPagefileUsage));
        std::printf("peak-working-set %llu\n", static_cast<unsigned long long>(memory.PeakWorkingSetSize));
    }
    std::printf("worker-peak-commit %llu\n", static_cast<unsigned long long>(outcome.worker.peakCommit));
    std::printf("worker-peak-working-set %llu\n", static_cast<unsigned long long>(outcome.worker.peakWorkingSet));
    std::printf("worker-start-ms %.1f\n", outcome.worker.startMs);
    if (outcome.worker.launchError) std::printf("worker-launch-error %lu\n", outcome.worker.launchError);

    for (const auto& w : outcome.warnings) std::printf("warning %s\n", Utf8(w).c_str());
    std::printf("status %s\n", Name(outcome.status));
    if (outcome.status == dz::Status::Ok) std::printf("output %s\n", Utf8(outcome.output).c_str());
    return static_cast<int>(outcome.status);
}
