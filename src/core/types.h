// Tipi del core. Nessun tipo di librerie di decompressione deve comparire qui.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace dz {

enum class Status {
    Ok,
    Cancelled,
    Unsupported,
    PasswordRequired,
    WrongPasswordOrCorrupt,
    Corrupt,
    MissingVolume,
    UnsafeEntry,
    LimitExceeded,
    IoError,
};

enum class Format { Unknown, Zip, SevenZip, Rar4, Rar5, Tar, Gzip, Bzip2, Xz, Zstd };

enum class EntryKind { File, Directory, Link };

struct Entry {
    std::wstring path;  // come dichiarato nell'archivio: NON fidato
    EntryKind kind = EntryKind::File;
    std::optional<std::uint64_t> size;
    std::optional<std::uint64_t> mtime;  // FILETIME
};

struct Limits {
    std::uint64_t maxBytes = 64ull << 30;
    std::uint64_t maxEntries = 500'000;
    std::uint64_t maxDecoderMemory = 2ull << 30;
};

// Riceve il contenuto decodificato. E' il confine di scrittura, non una sandbox.
class EntrySink {
public:
    virtual ~EntrySink() = default;
    virtual Status Begin(const Entry& entry) = 0;
    virtual Status Write(const void* data, std::size_t size) = 0;
    virtual Status End() = 0;
};

class PasswordProvider {
public:
    virtual ~PasswordProvider() = default;
    virtual std::optional<std::wstring> Password() = 0;
};

struct ExtractRequest {
    std::wstring archivePath;  // percorso assoluto
    Format format = Format::Unknown;
    PasswordProvider* passwords = nullptr;
    Limits limits;
};

// Flusso sequenziale. got == 0 con Ok significa fine dei dati.
class ByteReader {
public:
    virtual ~ByteReader() = default;
    virtual Status Read(void* data, std::size_t size, std::size_t& got) = 0;
};

// Un decoder di terze parti o proprio. Si assegna per formato (vedi DecoderSet).
class Decoder {
public:
    virtual ~Decoder() = default;
    // Da file: il decoder puo' spostarsi liberamente e cercare gli altri volumi.
    virtual Status Extract(const ExtractRequest& request, EntrySink& sink) = 0;
    // Da flusso sequenziale (es. TAR dentro un file compresso).
    virtual Status ExtractStream(Format format, ByteReader& source, const Limits& limits, EntrySink& sink) = 0;
};

}  // namespace dz
