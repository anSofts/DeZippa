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

}  // namespace dz::paths
