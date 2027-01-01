// Installazione per il solo utente corrente, senza amministratore.
#pragma once
#include <windows.h>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "dz_version.h"  // generato da CMake

namespace dz::setup {

struct File {
    std::wstring name;  // relativo alla cartella di installazione, al piu' un livello di sottocartella
    const void* data = nullptr;
    std::size_t size = 0;
};

enum class Result {
    Ok,
    InUse,    // DeZippa e' in esecuzione o i suoi file sono trattenuti: la versione installata non cambia
    Foreign,  // la cartella contiene altro, o e' un collegamento: nulla e' cambiato
    Failed,   // non riuscita: si e' tornati allo stato precedente
};

// Passi dell'installazione dopo i quali una prova puo' far fallire o interrompere.
// kRecorded: i dati del registro sono scritti ma non confermati. kCommitted: dopo la conferma, dove si puo'
// solo interrompere (failAt non vale).
enum Step { kCopied, kSwapped, kProfile, kAssociated, kRecorded, kSteps, kCommitted = kSteps };

struct Options {
    std::wstring dir;               // cartella di installazione, percorso assoluto
    HKEY root = HKEY_CURRENT_USER;  // le prove usano una chiave di appoggio
    bool profile = true;            // le prove non toccano il profilo AppContainer
    std::wstring dataDir;           // registro dei residui da togliere se vuoto; vuota = nessuno
    int failAt = -1;                      // solo prove: il passo indicato fallisce
    int failValueAt = -1;                 // solo prove: fallisce la scrittura di questo valore del registro
    std::function<void(int)> afterStep;   // solo prove
};

constexpr wchar_t kVersion[] = DZ_VERSION_W;
constexpr wchar_t kWarning[] = L"Experimental pre-release \u2014 not production-ready";

// Nuova installazione o aggiornamento. Un'installazione interrotta in precedenza viene prima annullata.
Result Install(const std::vector<File>& files, const Options& options);
// Toglie associazioni, voce in "App installate", profilo AppContainer e i soli file elencati.
// Ripetibile dopo un'interruzione.
Result Uninstall(const std::vector<std::wstring>& names, const Options& options);

}  // namespace dz::setup
