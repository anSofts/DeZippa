// Catena di decodifica, eseguita nel worker: DecoderSet (DAL) e TAR compressi in streaming.
#pragma once
#include <array>

#include "types.h"

namespace dz {

// Un decoder per formato: si puo' sostituire una libreria con un decoder proprio
// per un solo formato senza toccare il resto.
class DecoderSet {
public:
    void Use(Format format, Decoder& decoder) { decoders_[static_cast<std::size_t>(format)] = &decoder; }
    void UseForAll(Decoder& decoder) { decoders_.fill(&decoder); }
    Decoder* For(Format format) const { return decoders_[static_cast<std::size_t>(format)]; }

private:
    std::array<Decoder*, static_cast<std::size_t>(Format::Zstd) + 1> decoders_{};
};

Status Decode(const ExtractRequest& request, const DecoderSet& decoders, std::uint64_t mainSize, EntrySink& sink);

}  // namespace dz
