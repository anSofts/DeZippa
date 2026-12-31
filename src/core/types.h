// Tipi del core. Nessun tipo di librerie di decompressione deve comparire qui.
#pragma once
#include <atomic>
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
    RatioExceeded,  // espansione anomala rispetto all'archivio
    DiskFull,
    WorkerFailed,          // il processo di decodifica e' terminato o ha violato il protocollo
    IsolationUnavailable,  // non si puo' creare l'ambiente isolato: non si decodifica altrimenti
    AccessDenied,          // deciso solo dal processo principale: archivio o cartella non accessibili
    DecoderUnavailable,    // 7z.dll assente, incompatibile o non caricabile
};

// Azzera anche la memoria oltre la lunghezza attuale (stringhe corte, stringhe svuotate da un move).
inline void Wipe(std::wstring& text) {
    text.resize(text.capacity());  // non rialloca
    for (volatile wchar_t* p = text.data(), *end = p + text.size(); p != end; ++p) *p = 0;
    text.clear();
}

enum class Format { Unknown, Zip, SevenZip, Rar4, Rar5, Tar, Gzip, Bzip2, Xz, Zstd };

enum class EntryKind { File, Directory, Link };

struct Entry {
    std::wstring path;  // come dichiarato nell'archivio: NON fidato
    EntryKind kind = EntryKind::File;
    std::optional<std::uint64_t> size;
    std::optional<std::uint64_t> mtime;  // FILETIME
};

// Valori predefiniti; il prodotto potra' renderli configurabili.
struct Limits {
    std::uint64_t maxBytes = 256ull << 30;          // totale estratto, sempre applicato
    std::uint64_t maxEntries = 1'000'000;
    std::uint64_t maxDecoderMemory = 4ull << 30;    // vedi DefaultLimits()
    std::uint64_t maxRatio = 1000;                  // 0 = controllo disattivato
    std::uint64_t ratioFloor = 1ull << 30;          // sotto questa soglia il rapporto non conta
    std::uint64_t minFreeBytes = 256ull << 20;      // spazio da lasciare sul disco
    std::uint64_t maxCpuSeconds = 7200;             // tempo di CPU del worker; 0 = nessun limite

    bool RatioExceeded(std::uint64_t output, std::uint64_t input) const {
        if (!maxRatio || output <= ratioFloor) return false;
        return output / maxRatio >= (input ? input : 1);
    }
};

// Avanzamento leggibile da un altro thread. total viene dall'archivio (non fidato): 0 = ignoto.
struct Progress {
    std::atomic<std::uint64_t> done{0}, total{0};
};

// Riceve il contenuto decodificato. E' il confine di scrittura, non una sandbox.
class EntrySink {
public:
    virtual ~EntrySink() = default;
    // Byte compressi letti oltre il file principale (altri volumi).
    virtual void AddInput(std::uint64_t) {}
    // Dimensione totale dichiarata, se nota prima di iniziare.
    virtual Status Expect(std::uint64_t) { return Status::Ok; }
    virtual Status Begin(const Entry& entry) = 0;
    virtual Status Write(const void* data, std::size_t size) = 0;
    virtual Status End() = 0;
};

class PasswordProvider {
public:
    virtual ~PasswordProvider() = default;
    virtual std::optional<std::wstring> Password() = 0;
};

// File gia' aperto in sola lettura. Chi lo riceve ne diventa proprietario.
struct Volume {
    void* handle = nullptr;
    std::uint64_t size = 0;
};

// Volumi dell'archivio, per nome semplice. Il decoder non conosce percorsi.
class VolumeSource {
public:
    virtual ~VolumeSource() = default;
    virtual bool Open(const std::wstring& name, Volume& volume) = 0;
};

struct ExtractRequest {
    std::wstring name;  // nome del file principale
    VolumeSource* volumes = nullptr;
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
