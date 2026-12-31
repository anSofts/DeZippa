// Riconoscimento del formato, scelta del decoder e catena di streaming.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "types.h"

namespace dz {

struct Outcome {
    Status status = Status::Ok;
    std::wstring output;
    std::vector<std::wstring> warnings;
};

// Un decoder per formato: si puo' sostituire un solo formato con un'implementazione propria.
class DecoderSet {
public:
    void Use(Format format, Decoder& decoder) { decoders_[static_cast<std::size_t>(format)] = &decoder; }
    void UseForAll(Decoder& decoder) { decoders_.fill(&decoder); }
    Decoder* For(Format format) const { return decoders_[static_cast<std::size_t>(format)]; }

private:
    std::array<Decoder*, static_cast<std::size_t>(Format::Zstd) + 1> decoders_{};
};

// Limiti predefiniti adattati alla macchina (memoria: al piu' meta' della RAM).
Limits DefaultLimits();
Format DetectBytes(const unsigned char* head, std::size_t size);
Format Detect(const std::wstring& path);
// journalDir vuota = nessun registro dei residui.
Outcome Extract(const std::wstring& archivePath, const DecoderSet& decoders, PasswordProvider* passwords,
                const Limits& limits, const std::wstring& journalDir = {});

}  // namespace dz
