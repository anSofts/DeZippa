#include "engine.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <thread>

#include "destination.h"
#include "fs.h"
#include "pipe.h"

namespace dz {
namespace {

bool LooksLikeTar(const unsigned char* block) {
    if (!block[0]) return false;
    std::uint64_t stored = 0, sum = 0;
    for (int i = 148; i < 156; ++i)
        if (block[i] >= '0' && block[i] <= '7') stored = stored * 8 + (block[i] - '0');
    for (int i = 0; i < 512; ++i) sum += (i >= 148 && i < 156) ? ' ' : block[i];
    return stored == sum;
}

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

Status ExtractCompressed(const ExtractRequest& request, Decoder& decompressor, const DecoderSet& decoders,
                         const std::wstring& singleName, std::uint64_t inputBytes, EntrySink& sink) {
    Pipe pipe(request.limits, inputBytes);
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
            inner = CopyToFile(source, singleName, sink);
        }
    } catch (...) {
        inner = Status::LimitExceeded;
    }
    pipe.Abandon();
    producer.join();
    // Un errore del decompressore spiega meglio quello che ne deriva a valle.
    return outer != Status::Ok && outer != Status::Cancelled ? outer : inner;
}

struct File {
    HANDLE h;
    explicit File(const std::wstring& path)
        : h(CreateFileW(fs::Long(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

std::wstring StreamName(const std::wstring& path) {
    std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
    const auto dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) return name.substr(0, dot);
    return name + L".out";
}

}  // namespace

// Record di fine catalogo ZIP: sta negli ultimi 22 byte, piu' un commento di al massimo 64 KiB.
static bool HasZipTrailer(HANDLE file) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return false;
    const LONGLONG length = std::min<LONGLONG>(size.QuadPart, 22 + 65535);
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart - length;
    std::string tail(static_cast<std::size_t>(length), '\0');
    DWORD got = 0;
    if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN) ||
        !ReadFile(file, tail.data(), static_cast<DWORD>(tail.size()), &got, nullptr))
        return false;
    tail.resize(got);
    return tail.find("PK\x05\x06", 0, 4) != std::string::npos;
}

Limits DefaultLimits() {
    Limits limits;
    MEMORYSTATUSEX memory{sizeof(memory)};
    if (GlobalMemoryStatusEx(&memory))
        limits.maxDecoderMemory = std::min<std::uint64_t>(limits.maxDecoderMemory, memory.ullTotalPhys / 2);
    return limits;
}

Format Detect(const std::wstring& path) {
    File file(path);
    if (file.h == INVALID_HANDLE_VALUE) return Format::Unknown;
    unsigned char head[512]{};
    DWORD got = 0;
    if (!ReadFile(file.h, head, sizeof(head), &got, nullptr)) return Format::Unknown;
    const Format format = DetectBytes(head, got);
    // ZIP con dati in testa o diviso in .z01/.zip: la firma non e' all'inizio, il catalogo in coda si'.
    if (format == Format::Unknown && path.size() > 4 && _wcsicmp(path.c_str() + path.size() - 4, L".zip") == 0 &&
        HasZipTrailer(file.h))
        return Format::Zip;
    return format;
}

Format DetectBytes(const unsigned char* head, std::size_t got) {
    auto starts = [&](const char* magic, std::size_t n) { return got >= n && std::memcmp(head, magic, n) == 0; };
    if (starts("PK\x03\x04", 4) || starts("PK\x05\x06", 4)) return Format::Zip;
    if (starts("7z\xBC\xAF\x27\x1C", 6)) return Format::SevenZip;
    if (starts("Rar!\x1A\x07\x01\x00", 8)) return Format::Rar5;
    if (starts("Rar!\x1A\x07\x00", 7)) return Format::Rar4;
    if (starts("\x1F\x8B", 2)) return Format::Gzip;
    if (starts("BZh", 3)) return Format::Bzip2;
    if (starts("\xFD" "7zXZ\x00", 6)) return Format::Xz;
    if (starts("\x28\xB5\x2F\xFD", 4)) return Format::Zstd;
    if (got >= 512 && LooksLikeTar(head)) return Format::Tar;
    return Format::Unknown;
}

Outcome Extract(const std::wstring& archivePath, const DecoderSet& decoders, PasswordProvider* passwords,
                const Limits& limits, const std::wstring& journalDir) {
    Outcome outcome;
    const ExtractRequest request{archivePath, Detect(archivePath), passwords, limits};
    Decoder* decoder = decoders.For(request.format);
    if (request.format == Format::Unknown || !decoder) {
        outcome.status = Status::Unsupported;
        return outcome;
    }

    Destination destination(archivePath, limits, journalDir);
    Status status = destination.Prepare();
    if (status == Status::Ok) {
        switch (request.format) {
            case Format::Gzip:
            case Format::Bzip2:
            case Format::Xz:
            case Format::Zstd:
            {
                WIN32_FILE_ATTRIBUTE_DATA data{};
                GetFileAttributesExW(fs::Long(archivePath).c_str(), GetFileExInfoStandard, &data);
                const std::uint64_t input = (std::uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
                status = ExtractCompressed(request, *decoder, decoders, StreamName(archivePath), input, destination);
            }
                break;
            default:
                status = decoder->Extract(request, destination);
        }
    }
    if (status == Status::Ok) status = destination.Publish(outcome.output);
    outcome.status = status;
    outcome.warnings = destination.Warnings();
    return outcome;
}

}  // namespace dz
