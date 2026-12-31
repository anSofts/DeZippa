// Avvio del worker: AppContainer senza capability, mitigazioni di processo, Job Object dedicato,
// due sole pipe ereditate. Nessuna alternativa meno protetta: se fallisce, non si estrae.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

namespace dz {

// Nome del profilo AppContainer del worker: l'installer lo crea, il disinstallatore lo toglie.
constexpr wchar_t kWorkerContainer[] = L"anSofts.DeZippa.Worker";

struct WorkerProcess {
    HANDLE process = nullptr;
    HANDLE job = nullptr;
    HANDLE read = nullptr;   // dal worker
    HANDLE write = nullptr;  // verso il worker

    WorkerProcess() = default;
    WorkerProcess(const WorkerProcess&) = delete;
    WorkerProcess& operator=(const WorkerProcess&) = delete;
    ~WorkerProcess();
    void Kill() const { if (job) TerminateJobObject(job, 1); }
};

// memoryBytes e cpuSeconds: 0 = nessun limite. error: codice Win32 del passo fallito.
bool LaunchWorker(const std::wstring& exe, std::uint64_t memoryBytes, std::uint64_t cpuSeconds,
                  WorkerProcess& worker, DWORD& error);

}  // namespace dz
