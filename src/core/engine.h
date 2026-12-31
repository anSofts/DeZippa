// Riconoscimento del formato, scelta del decoder e catena di streaming.
#pragma once
#include <string>
#include <vector>

#include "types.h"

namespace dz {

struct Outcome {
    Status status = Status::Ok;
    std::wstring output;
    std::vector<std::wstring> warnings;
};

struct Decoders {
    Decoder* main = nullptr;  // 7z.dll
    Decoder* rar = nullptr;   // dz-rar.dll, facoltativa
};

Format Detect(const std::wstring& path);
Outcome Extract(const std::wstring& archivePath, const Decoders& decoders, PasswordProvider* passwords,
                const Limits& limits = {});

}  // namespace dz
