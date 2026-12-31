#include "decode.h"

#include <algorithm>
#include <cstring>
#include <thread>
#include <vector>

#include "detect.h"
#include "pipe.h"

namespace dz {
namespace {

// Restituisce prima i byte gia' letti per il riconoscimento, poi il resto del flusso.
class Replay final : public ByteReader {
public:
    Replay(const std::vector<char>& head, ByteReader& rest) : head_(head), rest_(rest) {}
    Status Read(void* data, std::size_t size, std::size_t& got) override {
        if (at_ == head_.size()) return rest_.Read(data, size, got);
        got = std::min(size, head_.size() - at_);
        std::memcpy(data, head_.data() + at_, got);
        at_ += got;
        return Status::Ok;
    }

private:
    const std::vector<char>& head_;
    ByteReader& rest_;
    std::size_t at_ = 0;
};

// Scrive un flusso che non e' un TAR come singolo file.
Status CopyToFile(ByteReader& source, const std::wstring& name, EntrySink& sink) {
    Entry entry;
    entry.path = name;
    Status status = sink.Begin(entry);
    std::vector<char> buffer(1 << 16);
    std::size_t got = 1;
    while (status == Status::Ok && got) {
        status = source.Read(buffer.data(), buffer.size(), got);
        if (status == Status::Ok && got) status = sink.Write(buffer.data(), got);
    }
    return status == Status::Ok ? sink.End() : status;
}

std::wstring StreamName(const std::wstring& name) {
    const auto dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) return name.substr(0, dot);
    return name + L".out";
}

Status ExtractCompressed(const ExtractRequest& request, Decoder& decompressor, const DecoderSet& decoders,
                         std::uint64_t mainSize, EntrySink& sink) {
    Pipe pipe(request.limits, mainSize);
    Status outer = Status::Ok;
    std::thread producer([&] {
        try {
            outer = decompressor.Extract(request, pipe);
        } catch (...) {
            outer = Status::LimitExceeded;  // memoria esaurita
        }
        pipe.CloseWrite();
    });

    Status inner = Status::Ok;
    try {
        std::vector<char> head(512);
        std::size_t filled = 0, got = 1;
        while (filled < head.size() && got) {
            pipe.Read(head.data() + filled, head.size() - filled, got);
            filled += got;
        }
        head.resize(filled);
        Replay source(head, pipe);
        if (filled == 512 && LooksLikeTar(reinterpret_cast<const unsigned char*>(head.data()))) {
            Decoder* tar = decoders.For(Format::Tar);
            inner = tar ? tar->ExtractStream(Format::Tar, source, request.limits, sink) : Status::Unsupported;
            // Il TAR puo' finire prima del flusso: si consuma tutto per verificare anche il CRC finale.
            std::vector<char> rest(1 << 16);
            for (got = 1; inner == Status::Ok && got;) pipe.Read(rest.data(), rest.size(), got);
        } else {
            inner = CopyToFile(source, StreamName(request.name), sink);
        }
    } catch (...) {
        inner = Status::LimitExceeded;
    }
    pipe.Abandon();
    producer.join();
    // Un errore del decompressore spiega meglio quello che ne deriva a valle.
    return outer != Status::Ok && outer != Status::Cancelled ? outer : inner;
}

}  // namespace

Status Decode(const ExtractRequest& request, const DecoderSet& decoders, std::uint64_t mainSize, EntrySink& sink) {
    Decoder* decoder = decoders.For(request.format);
    if (request.format == Format::Unknown || !decoder) return Status::Unsupported;
    switch (request.format) {
        case Format::Gzip:
        case Format::Bzip2:
        case Format::Xz:
        case Format::Zstd:
            return ExtractCompressed(request, *decoder, decoders, mainSize, sink);
        default:
            return decoder->Extract(request, sink);
    }
}

}  // namespace dz
