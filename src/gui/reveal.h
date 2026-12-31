// Seleziona in Esplora file l'elemento appena estratto, in una finestra che lo sta gia' mostrando.
#pragma once
#include <windows.h>

#include <string>

namespace dz {

// path: il file o la cartella creati dall'estrazione. Non apre finestre e non porta nulla in primo piano:
// senza una finestra (o il Desktop) sulla sua cartella non fa niente. Torna al piu' tardi dopo timeoutMs,
// anche se Esplora file non risponde. true: l'elemento risulta selezionato.
bool Reveal(const std::wstring& path, DWORD timeoutMs = 4000);

}  // namespace dz
