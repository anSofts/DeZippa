// Associazioni per l'utente corrente: DeZippa si propone, la scelta resta all'utente.
#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace dz::assoc {

enum class Result {
    Ok,
    Failed,  // non riuscita: il registro e' rimasto com'era
};

struct Options {
    HKEY root = HKEY_CURRENT_USER;  // le prove usano una chiave di appoggio
    int failAt = -1;                // solo prove: il passo con questo indice fallisce
    std::function<void()> beforeCommit;  // solo prove
};

// Aggiunge ProgID, voci di "Apri con" e capacita' per le app predefinite. Non tocca UserChoice
// ne' il valore predefinito delle estensioni. exe = percorso assoluto di DeZippa.exe.
// Tutto o niente: le scritture stanno in una transazione del registro, annullata da Windows anche se
// il processo viene terminato.
Result Register(const std::wstring& exe, const Options& options = {});
// Toglie i valori che Register scrive e le chiavi che ha creato, se rimaste vuote. Tutto o niente.
Result Unregister(const Options& options = {});
// Numero di scritture di una registrazione (per le prove).
int Steps();

}  // namespace dz::assoc
