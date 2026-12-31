// Esegue un'estrazione con il worker indicato e stampa l'esito e le righe diagnostiche.
// Uso: dz_sandbox_test WORKER ARCHIVIO JOURNAL [FILE_SEGRETO] [timeout_ms] [cpu_s] [annulla_dopo_ms]
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "destination.h"
#include "engine.h"

namespace {

std::string Utf8(const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 64;
    dz::Isolation isolation;
    isolation.workerPath = argv[1];
    const std::wstring archive = argv[2], journal = argv[3];
    dz::Limits limits = dz::DefaultLimits();
    if (argc > 5) isolation.idleTimeoutMs = static_cast<DWORD>(_wtoi(argv[5]));
    if (argc > 6) limits.maxCpuSeconds = static_cast<std::uint64_t>(_wtoi(argv[6]));

    if (archive.size() > 9 && archive.compare(archive.size() - 9, 9, L"probe.zip") == 0) {
        // La sonda deve sapere chi e' il suo vero padre.
        HANDLE file = CreateFileW(archive.c_str(), FILE_APPEND_DATA, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        const std::string line = "padre=" + std::to_string(GetCurrentProcessId()) + "\n";
        DWORD written = 0;
        WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        CloseHandle(file);
    }

    // Un handle ereditabile verso un segreto: il worker non deve riceverlo.
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE secret = INVALID_HANDLE_VALUE;
    if (argc > 4)
        secret = CreateFileW(argv[4], GENERIC_READ, FILE_SHARE_READ, &inherit, OPEN_EXISTING, 0, nullptr);

    std::thread canceller;
    if (argc > 7) {
        isolation.cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        canceller = std::thread([event = isolation.cancel, delay = _wtoi(argv[7])] {
            Sleep(delay);
            SetEvent(event);
        });
    }

    dz::Destination destination(archive, limits, journal);
    dz::Status status = destination.Prepare();
    dz::WorkerStats stats;
    std::vector<std::wstring> lines;
    if (status == dz::Status::Ok)
        status = dz::DecodeIsolated(isolation, archive, dz::Format::Zip, nullptr, limits, destination, stats, &lines);
    for (const auto& line : lines) std::printf("%s\n", Utf8(line).c_str());
    std::printf("launch-error %lu\n", stats.launchError);
    std::printf("status %d\n", static_cast<int>(status));
    if (secret != INVALID_HANDLE_VALUE) CloseHandle(secret);
    if (canceller.joinable()) canceller.join();
    return 0;  // nessuna pubblicazione: il distruttore annulla
}
