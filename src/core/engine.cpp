#include "engine.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>

#include "destination.h"
#include "tar.h"

namespace dz {
namespace {

// Riceve un flusso decompresso: dai primi 512 byte decide se e' un TAR o un singolo file.
class StreamSink final : public EntrySink {
public:
    StreamSink(EntrySink& out, std::wstring singleName, const Limits& limits)
        : out_(out), name_(std::move(singleName)), limits_(limits) {}

    Status Begin(const Entry& entry) override {
        return ++streams_ > 1 || entry.kind != EntryKind::File ? Status::Unsupported : Status::Ok;
    }
    Status Write(const void* data, std::size_t size) override {
        total_ += size;
        if (total_ > limits_.maxBytes) return Status::LimitExceeded;
        if (tar_) return tar_->Feed(data, size);
        if (single_) return out_.Write(data, size);
        head_.append(static_cast<const char*>(data), size);
        return head_.size() >= 512 ? Decide() : Status::Ok;
    }
    Status End() override { return Status::Ok; }  // si chiude in Finish

    Status Finish() {
        if (!tar_ && !single_) {
            const Status s = Decide();
            if (s != Status::Ok) return s;
        }
        return tar_ ? tar_->Finish() : out_.End();
    }

private:
    Status Decide() {
        Status s;
        if (head_.size() >= 512 && TarParser::LooksLikeHeader(reinterpret_cast<const unsigned char*>(head_.data()))) {
            tar_ = std::make_unique<TarParser>(out_, limits_);
            s = tar_->Feed(head_.data(), head_.size());
        } else {
            single_ = true;
            Entry entry;
            entry.path = name_;
            s = out_.Begin(entry);
            if (s == Status::Ok) s = out_.Write(head_.data(), head_.size());
        }
        head_.clear();
        return s;
    }

    EntrySink& out_;
    std::wstring name_;
    Limits limits_;
    std::string head_;
    std::unique_ptr<TarParser> tar_;
    bool single_ = false;
    int streams_ = 0;
    std::uint64_t total_ = 0;
};

struct File {
    HANDLE h;
    explicit File(const std::wstring& path)
        : h(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                        nullptr)) {}
    ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

Status ExtractTar(const std::wstring& path, EntrySink& sink, const Limits& limits) {
    File file(path);
    if (file.h == INVALID_HANDLE_VALUE) return Status::IoError;
    TarParser parser(sink, limits);
    std::vector<char> buffer(1 << 16);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file.h, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) return Status::IoError;
        if (!got) return parser.Finish();
        const Status s = parser.Feed(buffer.data(), got);
        if (s != Status::Ok) return s;
    }
}

std::wstring StreamName(const std::wstring& path) {
    std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
    const auto dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) return name.substr(0, dot);
    return name + L".out";
}

}  // namespace

Format Detect(const std::wstring& path) {
    File file(path);
    if (file.h == INVALID_HANDLE_VALUE) return Format::Unknown;
    unsigned char head[512]{};
    DWORD got = 0;
    if (!ReadFile(file.h, head, sizeof(head), &got, nullptr)) return Format::Unknown;
    auto starts = [&](const char* magic, std::size_t n) { return got >= n && std::memcmp(head, magic, n) == 0; };
    if (starts("PK\x03\x04", 4) || starts("PK\x05\x06", 4)) return Format::Zip;
    if (starts("7z\xBC\xAF\x27\x1C", 6)) return Format::SevenZip;
    if (starts("Rar!\x1A\x07\x01\x00", 8)) return Format::Rar5;
    if (starts("Rar!\x1A\x07\x00", 7)) return Format::Rar4;
    if (starts("\x1F\x8B", 2)) return Format::Gzip;
    if (starts("BZh", 3)) return Format::Bzip2;
    if (starts("\xFD" "7zXZ\x00", 6)) return Format::Xz;
    if (starts("\x28\xB5\x2F\xFD", 4)) return Format::Zstd;
    if (got == 512 && TarParser::LooksLikeHeader(head)) return Format::Tar;
    return Format::Unknown;
}

Outcome Extract(const std::wstring& archivePath, const Decoders& decoders, PasswordProvider* passwords,
                const Limits& limits) {
    Outcome outcome;
    ExtractRequest request{archivePath, Detect(archivePath), passwords, limits};
    const bool rar = request.format == Format::Rar4 || request.format == Format::Rar5;
    if (request.format == Format::Unknown) { outcome.status = Status::Unsupported; return outcome; }
    Decoder* decoder = rar ? decoders.rar : decoders.main;
    if (!decoder && request.format != Format::Tar) {
        outcome.status = rar ? Status::ComponentMissing : Status::Unsupported;
        return outcome;
    }

    Destination destination(archivePath, limits);
    Status status = destination.Prepare();
    if (status == Status::Ok) {
        switch (request.format) {
            case Format::Tar:
                status = ExtractTar(archivePath, destination, limits);
                break;
            case Format::Gzip:
            case Format::Bzip2:
            case Format::Xz:
            case Format::Zstd: {
                StreamSink stream(destination, StreamName(archivePath), limits);
                status = decoder->Extract(request, stream);
                if (status == Status::Ok) status = stream.Finish();
                break;
            }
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
