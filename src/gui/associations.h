// Associazioni per l'utente corrente. La scelta fatta dall'utente in Windows (UserChoice) non si tocca.
#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace dz::assoc {

enum class Result {
    Ok,
    Failed,  // non riuscita: il registro e' rimasto com'era
};

struct Options {
    HKEY root = HKEY_CURRENT_USER;  // le prove usano una chiave di appoggio
    bool takeDefaults = false;      // installer: DeZippa diventa il predefinito di ogni estensione
    int failAt = -1;                // solo prove: il passo con questo indice fallisce
    std::function<void()> beforeCommit;  // solo prove
};

// Aggiunge ProgID, voci di "Apri con" e capacita' per le app predefinite. Con takeDefaults scrive anche
// il valore predefinito delle estensioni, annotando il precedente: vale dove Windows non ha gia' una
// scelta dell'utente. Non tocca UserChoice. exe = percorso assoluto di DeZippa.exe.
// Tutto o niente: le scritture stanno in una transazione del registro, annullata da Windows anche se
// il processo viene terminato.
Result Register(const std::wstring& exe, const Options& options = {});
// Toglie i valori che Register scrive e le chiavi che ha creato, se rimaste vuote; le estensioni ancora
// assegnate a DeZippa tornano al predefinito di prima. Tutto o niente.
Result Unregister(const Options& options = {});
// Numero di scritture di una registrazione (per le prove).
int Steps(bool takeDefaults = false);
// Le estensioni supportate, con il punto.
std::vector<std::wstring> Extensions();

}  // namespace dz::assoc
