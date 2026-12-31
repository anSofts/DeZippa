// Associazioni per l'utente corrente: DeZippa si propone, la scelta resta all'utente.
#pragma once
#include <string>

namespace dz::assoc {

// Aggiunge ProgID, voci di "Apri con" e capacita' per le app predefinite. Non tocca UserChoice
// ne' il valore predefinito delle estensioni. exe = percorso assoluto di DeZippa.exe.
bool Register(const std::wstring& exe);
// Toglie solo cio' che Register ha scritto.
bool Unregister();

}  // namespace dz::assoc
