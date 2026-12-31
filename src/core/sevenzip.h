// Adapter 7-Zip: l'intestazione non espone nulla di 7-Zip.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "types.h"

namespace dz {

// Carica una DLL 7-Zip da percorso assoluto; nullptr se assente o non valida.
std::unique_ptr<Decoder> LoadSevenZip(const std::wstring& dllPath);

// Diagnostica: nomi di formati e metodi registrati nella DLL.
std::vector<std::wstring> DescribeSevenZip(const std::wstring& dllPath);

}  // namespace dz
