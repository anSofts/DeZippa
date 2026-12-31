// Coordina un'estrazione nel processo principale: riconoscimento, destinazione, worker, pubblicazione.
#pragma once
#include <string>
#include <vector>

#include "detect.h"
#include "host.h"
#include "types.h"

namespace dz {

struct Outcome {
    Status status = Status::Ok;
    std::wstring output;  // percorso creato, solo se Ok
    std::vector<std::wstring> warnings;
    WorkerStats worker;
};

// Limiti predefiniti adattati alla macchina (memoria: al piu' meta' della RAM).
Limits DefaultLimits();
Format Detect(const std::wstring& path);
// journalDir vuota = nessun registro dei residui.
Outcome Extract(const std::wstring& archivePath, PasswordProvider* passwords, const Limits& limits,
                const std::wstring& journalDir, const Isolation& isolation);

}  // namespace dz
