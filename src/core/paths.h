// Trasformazioni pure sui nomi provenienti dall'archivio (nessun accesso al disco).
#pragma once
#include <string>
#include <vector>

namespace dz::paths {

// Divide in componenti sicuri. false = percorso pericoloso, si rifiuta l'intera estrazione.
// Un risultato vuoto indica la radice (es. "./").
bool Split(const std::wstring& path, std::vector<std::wstring>& parts);
bool Reserved(const std::wstring& name);
std::wstring Numbered(const std::wstring& name, int n, bool directory);
std::wstring BaseName(const std::wstring& archive);
// true se candidate puo' essere un volume dell'archivio main (stessa cartella, stessa serie).
bool IsVolumeName(const std::wstring& main, const std::wstring& candidate);
// Come mostrare un nome non fidato: i caratteri che riordinano o nascondono il testo diventano visibili
// ([U+202E]) e un nome oltre limit perde la parte centrale, non l'estensione. Il percorso non cambia.
std::wstring Display(const std::wstring& name, std::size_t limit = 80);

}  // namespace dz::paths
