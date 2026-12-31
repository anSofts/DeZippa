// Parser TAR interno, "push": riceve blocchi di qualsiasi dimensione e alimenta un EntrySink.
// Stato: prototipo. ustar, pax (path, size, linkpath), GNU long name/link. Sparse rifiutati.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "types.h"

namespace dz {

class TarParser {
public:
    TarParser(EntrySink& sink, const Limits& limits) : sink_(sink), limits_(limits) {}
    Status Feed(const void* data, std::size_t size);
    Status Finish();
    static bool LooksLikeHeader(const unsigned char* block);

private:
    enum class State { Header, Data, Meta, Skip, Done };
    Status Header();
    Status Meta();

    EntrySink& sink_;
    Limits limits_;
    State state_ = State::Header;
    unsigned char block_[512]{};
    std::size_t filled_ = 0;
    std::uint64_t remaining_ = 0, padding_ = 0, entries_ = 0;
    char metaType_ = 0;
    std::string meta_;
    std::string longName_, paxPath_;
    bool hasPaxSize_ = false;
    std::uint64_t paxSize_ = 0;
};

}  // namespace dz
