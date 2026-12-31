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
    return 0;
}
