// libFuzzer: riconoscimento del formato e trasformazione dei nomi provenienti dall'archivio.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "engine.h"
#include "paths.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // Copia della dimensione esatta: ASan vede ogni lettura oltre la fine.
    const std::vector<unsigned char> head(data, data + size);
    dz::DetectBytes(head.data(), head.size());

    std::wstring name(size / sizeof(wchar_t), L'\0');
    if (!name.empty()) std::memcpy(name.data(), data, name.size() * sizeof(wchar_t));

    std::vector<std::wstring> parts;
    if (dz::paths::Split(name, parts)) {
        for (const auto& part : parts) {
            const bool bad = part.empty() || part == L"." || part == L".." || part.size() > 255 ||
                             part.find_first_of(L"\\/:<>\"|?*") != std::wstring::npos || part.back() == L'.' ||
                             part.back() == L' ' || dz::paths::Reserved(part);
            if (bad) std::abort();
        }
    }
    const std::wstring base = dz::paths::BaseName(name);
    if (base.empty() || base.find_first_of(L"\\/:") != std::wstring::npos) std::abort();
    dz::paths::Numbered(base, 2, false);

    // Nome mostrato: nessun carattere di controllo o di direzione, e mai oltre il limite.
    const std::size_t limit = 16 + size % 200;
    const std::wstring shown = dz::paths::Display(name, limit);
    if (shown.size() > limit) std::abort();
    for (const wchar_t c : shown)
        if (c < 0x20 || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) std::abort();

    // Un volume accettato non esce dalla cartella e non indica un flusso alternativo.
    const std::wstring main = name.substr(0, name.size() / 2), other = name.substr(name.size() / 2);
    if (dz::paths::IsVolumeName(main, other) && other.find_first_of(std::wstring(L"\\/:\0", 4)) != std::wstring::npos)
        std::abort();
    return 0;
}
