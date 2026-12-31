// Registro dei residui: un file per estrazione, tenuto aperto in esclusiva finche' il processo vive.
#pragma once
#include <string>

#include "fs.h"

namespace dz {

class Journal {
public:
    Journal() = default;
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;
    ~Journal() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }  // il file resta: serve al recupero

    bool Create(const std::wstring& journalDir, const std::wstring& parent, const std::wstring& staging);
    void Add(const fs::Id& id);
    void Remove();

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
};

struct Recovery {
    int cleaned = 0;  // cartelle di appoggio eliminate
    int kept = 0;     // cartelle lasciate perche' contengono dati estranei o non verificabili
    int busy = 0;     // estrazioni ancora in corso o file non eliminabili ora
};

// Elimina i residui di estrazioni interrotte. Tocca solo cio' che risulta creato da DeZippa.
Recovery Recover(const std::wstring& journalDir);

}  // namespace dz
