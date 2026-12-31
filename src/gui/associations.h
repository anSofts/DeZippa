// Associazioni per l'utente corrente: DeZippa si propone, la scelta resta all'utente.
#pragma once
#include <windows.h>

#include <string>

namespace dz::assoc {

enum class Result {
    Ok,
    Failed,       // non riuscita; per la registrazione, lo stato precedente e' stato ripristinato
    Incomplete,   // non riuscita e nemmeno il ripristino: resta qualcosa da sistemare
};

struct Options {
    HKEY root = HKEY_CURRENT_USER;  // le prove usano una chiave di appoggio
    int failAt = -1;                // solo prove: la scrittura con questo indice fallisce
    bool failRestore = false;       // solo prove: fallisce anche il ripristino
};

// Aggiunge ProgID, voci di "Apri con" e capacita' per le app predefinite. Non tocca UserChoice
// ne' il valore predefinito delle estensioni. exe = percorso assoluto di DeZippa.exe.
// Se una scrittura fallisce ripristina quanto modificato; non e' una transazione: un arresto del
// processo a meta' lascia scritture parziali, che una nuova registrazione o rimozione sistema.
Result Register(const std::wstring& exe, const Options& options = {});
// Toglie i valori che Register scrive e le chiavi che ha creato, se rimaste vuote.
Result Unregister(const Options& options = {});
// Numero di scritture di una registrazione (per le prove).
int Steps();

}  // namespace dz::assoc
