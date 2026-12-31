// Decodifica nel worker isolato. Il padre apre i file, concede gli handle e scrive il risultato.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "types.h"

namespace dz {

struct Isolation {
    std::wstring workerPath;               // percorso assoluto di DeZippaWorker.exe
    DWORD idleTimeoutMs = 120'000;         // silenzio del worker oltre il quale lo si termina
    std::uint64_t jobMemory = 0;           // 0 = maxDecoderMemory + 512 MiB
    HANDLE cancel = nullptr;               // evento: se segnalato si annulla
};

struct WorkerStats {
    double startMs = 0;                    // dall'avvio al primo messaggio
    std::uint64_t peakCommit = 0, peakWorkingSet = 0;
    DWORD launchError = 0;
};

// DeZippaWorker.exe accanto all'eseguibile corrente.
std::wstring DefaultWorkerPath();

// path vuoto = solo diagnostica (lines riceve formati e metodi di 7z.dll).
Status DecodeIsolated(const Isolation& isolation, const std::wstring& path, Format format,
                      PasswordProvider* passwords, const Limits& limits, EntrySink& sink, WorkerStats& stats,
                      std::vector<std::wstring>* lines = nullptr, HANDLE source = nullptr);

}  // namespace dz
