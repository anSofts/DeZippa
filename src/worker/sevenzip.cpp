// Unico file che conosce le interfacce di 7-Zip (header LGPL, vedi THIRD-PARTY.md).
#include <windows.h>
#include <cstring>
#include <oleauto.h>

#include "Common/MyInitGuid.h"

#include "7zip/Archive/IArchive.h"
#include "7zip/IPassword.h"

#include <set>

#include "sevenzip.h"

namespace dz {
namespace {

using CreateObjectFn = HRESULT(WINAPI*)(const GUID*, const GUID*, void**);
using GetCountFn = HRESULT(WINAPI*)(UInt32*);
using GetPropFn = HRESULT(WINAPI*)(UInt32, PROPID, PROPVARIANT*);

template <class T>
struct Ref {
    T* p = nullptr;
    Ref() = default;
    explicit Ref(T* v) : p(v) { if (p) p->AddRef(); }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; }
};

#define DZ_REFCOUNT                                                  \
    ULONG refs_ = 0;                                                 \
    STDMETHOD_(ULONG, AddRef)() noexcept override { return ++refs_; } \
    STDMETHOD_(ULONG, Release)() noexcept override {                 \
        const ULONG n = --refs_;                                     \
        if (!n) delete this;                                         \
        return n;                                                    \
    }

#define DZ_QI(Iface)                                     \
    if (iid == IID_##Iface) {                            \
        *out = static_cast<Iface*>(this);                \
        AddRef();                                        \
        return S_OK;                                     \
    }

// Flusso di lettura su uno o piu' file concatenati (volumi .001, .002, ...).
class InStream final : public IInStream {
public:
    DZ_REFCOUNT
    STDMETHOD(QueryInterface)(REFIID iid, void** out) noexcept override {
        *out = nullptr;
        if (iid == IID_IUnknown) { *out = static_cast<IInStream*>(this); AddRef(); return S_OK; }
        DZ_QI(ISequentialInStream)
        DZ_QI(IInStream)
        return E_NOINTERFACE;
    }
    ~InStream() { for (auto& part : parts_) CloseHandle(part.handle); }

    void Add(const Volume& volume) {
        parts_.push_back({static_cast<HANDLE>(volume.handle), total_, volume.size});
        total_ += volume.size;
    }
    STDMETHOD(Read)(void* data, UInt32 size, UInt32* processed) noexcept override {
        if (processed) *processed = 0;
        if (!size || pos_ >= total_) return S_OK;
        for (auto& part : parts_) {
            if (pos_ >= part.start + part.size) continue;
            // Posizione nella richiesta: non dipende dal puntatore dell'oggetto file, condiviso col padre.
            OVERLAPPED at{};
            const UInt64 offset = pos_ - part.start;
            at.Offset = static_cast<DWORD>(offset);
            at.OffsetHigh = static_cast<DWORD>(offset >> 32);
            const UInt64 left = part.start + part.size - pos_;
            DWORD got = 0;
            if (!ReadFile(part.handle, data, left < size ? static_cast<DWORD>(left) : size, &got, &at) &&
                GetLastError() != ERROR_HANDLE_EOF)
                return E_FAIL;
            pos_ += got;
            if (processed) *processed = got;
            return S_OK;
        }
        return S_OK;
    }

    STDMETHOD(Seek)(Int64 offset, UInt32 origin, UInt64* newPosition) noexcept override {
        if (origin > STREAM_SEEK_END) return STG_E_INVALIDFUNCTION;
        const Int64 base = origin == STREAM_SEEK_SET ? 0 : static_cast<Int64>(origin == STREAM_SEEK_CUR ? pos_ : total_);
        if (offset > 0 && offset > INT64_MAX - base) return E_INVALIDARG;
        if (offset < 0 && offset < -base) return HRESULT_FROM_WIN32(ERROR_NEGATIVE_SEEK);
        pos_ = static_cast<UInt64>(base + offset);
        if (newPosition) *newPosition = pos_;
        return S_OK;
    }

private:
    struct Part { HANDLE handle; UInt64 start; UInt64 size; };
    std::vector<Part> parts_;
    UInt64 total_ = 0, pos_ = 0;

public:
    UInt64 Total() const { return total_; }
};

// Adatta il ByteReader del core a ISequentialInStream.
class SequentialIn final : public ISequentialInStream {
public:
    DZ_REFCOUNT
    explicit SequentialIn(ByteReader& source) : source_(source) {}
    STDMETHOD(QueryInterface)(REFIID iid, void** out) noexcept override {
        *out = nullptr;
        if (iid == IID_IUnknown) { *out = static_cast<ISequentialInStream*>(this); AddRef(); return S_OK; }
        DZ_QI(ISequentialInStream)
        return E_NOINTERFACE;
    }
    STDMETHOD(Read)(void* data, UInt32 size, UInt32* processed) noexcept override {
        std::size_t got = 0;
        const Status status = source_.Read(data, size, got);
        if (processed) *processed = static_cast<UInt32>(got);
        return status == Status::Ok ? S_OK : E_ABORT;
    }

private:
    ByteReader& source_;
};

struct Session {
    PasswordProvider* passwords = nullptr;
    bool passwordAsked = false;
    bool passwordMissing = false;
    bool zip = false;  // vedi FromOem
    bool missingVolume = false;
    Status status = Status::Ok;

    HRESULT GivePassword(BSTR* out) {
        passwordAsked = true;
        auto password = passwords ? passwords->Password() : std::nullopt;
        if (!password) { passwordMissing = true; return E_ABORT; }
        *out = SysAllocString(password->c_str());
        Wipe(*password);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
};

class OpenCallback final : public IArchiveOpenCallback,
                           public IArchiveOpenVolumeCallback,
                           public ICryptoGetTextPassword {
public:
    DZ_REFCOUNT
    OpenCallback(Session& session, const ExtractRequest& request, EntrySink& sink)
        : session_(session), sink_(sink), volumes_(*request.volumes), name_(request.name) {}
    STDMETHOD(QueryInterface)(REFIID iid, void** out) noexcept override {
        *out = nullptr;
        if (iid == IID_IUnknown) { *out = static_cast<IArchiveOpenCallback*>(this); AddRef(); return S_OK; }
        DZ_QI(IArchiveOpenCallback)
        DZ_QI(IArchiveOpenVolumeCallback)
        DZ_QI(ICryptoGetTextPassword)
        return E_NOINTERFACE;
    }
    STDMETHOD(SetTotal)(const UInt64*, const UInt64*) noexcept override { return S_OK; }
    STDMETHOD(SetCompleted)(const UInt64*, const UInt64*) noexcept override { return S_OK; }
    STDMETHOD(CryptoGetTextPassword)(BSTR* password) noexcept override { return session_.GivePassword(password); }

    STDMETHOD(GetProperty)(PROPID propID, PROPVARIANT* value) noexcept override {
        if (propID == kpidName) {
            value->vt = VT_BSTR;
            value->bstrVal = SysAllocString(name_.c_str());
            if (!value->bstrVal) return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    STDMETHOD(GetStream)(const wchar_t* name, IInStream** stream) noexcept override {
        *stream = nullptr;
        // Il nome del volume viene dal motore: si accettano solo file accanto all'archivio.
        const std::wstring volume = name ? name : L"";
        if (volume.empty() || volume.find_first_of(L"\\/:") != std::wstring::npos) return S_FALSE;
        Volume opened;
        if (!volumes_.Open(volume, opened)) {
            session_.missingVolume = true;
            return S_FALSE;
        }
        auto* in = new InStream;
        in->AddRef();
        in->Add(opened);
        if (counted_.insert(volume).second && _wcsicmp(volume.c_str(), name_.c_str()) != 0)
            sink_.AddInput(opened.size);
        *stream = in;
        return S_OK;
    }

private:    Session& session_;
    EntrySink& sink_;
    VolumeSource& volumes_;
    std::set<std::wstring> counted_;
    std::wstring name_;
};

class OutStream final : public ISequentialOutStream {
public:
    DZ_REFCOUNT
    OutStream(Session& session, EntrySink& sink) : session_(session), sink_(sink) {}
    STDMETHOD(QueryInterface)(REFIID iid, void** out) noexcept override {
        *out = nullptr;
        if (iid == IID_IUnknown) { *out = static_cast<ISequentialOutStream*>(this); AddRef(); return S_OK; }
        DZ_QI(ISequentialOutStream)
        return E_NOINTERFACE;
    }
    STDMETHOD(Write)(const void* data, UInt32 size, UInt32* processed) noexcept override {
        if (processed) *processed = 0;
        const Status status = sink_.Write(data, size);
        if (status != Status::Ok) { session_.status = status; return E_ABORT; }
        if (processed) *processed = size;
        return S_OK;
    }

private:
    Session& session_;
    EntrySink& sink_;
};

struct Property {
    PROPVARIANT v{};
    Property() = default;
    // Una copia libererebbe due volte la stessa stringa: si puo' solo spostare.
    Property(const Property&) = delete;
    Property& operator=(const Property&) = delete;
    Property(Property&& other) noexcept : v(other.v) { other.v = {}; }
    ~Property() { PropVariantClear(&v); }
    bool Flag() const { return v.vt == VT_BOOL && v.boolVal != VARIANT_FALSE; }
    std::wstring Text() const { return v.vt == VT_BSTR && v.bstrVal ? v.bstrVal : L""; }
    std::optional<std::uint64_t> Number() const {
        if (v.vt == VT_UI8) return v.uhVal.QuadPart;
        if (v.vt == VT_UI4) return v.ulVal;
        return std::nullopt;
    }
};

// 7-Zip rappresenta come U+EF80..U+EFFF i byte che non sono UTF-8 valido. Negli ZIP senza il flag
// UTF-8 (per esempio quelli di tar.exe) sono nella pagina OEM, ed e' cosi' che li legge Esplora file.
std::wstring FromOem(const std::wstring& name) {
    std::string bytes;
    bool escaped = false;
    for (const wchar_t c : name) {
        if (c < 0x80) {
            bytes += static_cast<char>(c);
        } else if (c >= 0xEF80 && c <= 0xEFFF) {
            bytes += static_cast<char>(c - 0xEF00);
            escaped = true;
        } else {
            return name;  // misto: non si indovina
        }
    }
    if (!escaped) return name;
    std::wstring out(bytes.size(), L'\0');
    const int n = MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), static_cast<int>(bytes.size()), out.data(),
                                      static_cast<int>(out.size()));
    if (n <= 0) return name;
    out.resize(n);
    return out;
}

// Dizionario LZMA2 piu' grande dichiarato, da una stringa come "LZMA2:24" (log2) o "LZMA2:1536m".
// Il gestore XZ non chiede il permesso di allocare e riporta l'allocazione fallita come dati corrotti.
std::uint64_t DeclaredDictionary(const std::wstring& method) {
    std::uint64_t largest = 0;
    for (std::size_t at = method.find(L"LZMA2:"); at != std::wstring::npos; at = method.find(L"LZMA2:", at + 6)) {
        wchar_t* end = nullptr;
        const std::uint64_t n = _wcstoui64(method.c_str() + at + 6, &end, 10);
        std::uint64_t size = 0;
        if (*end == L'k') size = n << 10;
        else if (*end == L'm') size = n << 20;
        else if (*end == L'g') size = n << 30;
        else if (n < 64) size = 1ull << n;
        if (size > largest) largest = size;
    }
    return largest;
}

class ExtractCallback final : public IArchiveExtractCallback,
                              public ICryptoGetTextPassword,
                              public IArchiveRequestMemoryUseCallback {
public:
    DZ_REFCOUNT
    ExtractCallback(Session& session, IInArchive* archive, EntrySink& sink, const Limits& limits)
        : session_(session), archive_(archive), sink_(sink), limits_(limits) {}
    STDMETHOD(QueryInterface)(REFIID iid, void** out) noexcept override {
        *out = nullptr;
        if (iid == IID_IUnknown) { *out = static_cast<IArchiveExtractCallback*>(this); AddRef(); return S_OK; }
        DZ_QI(IArchiveExtractCallback)
        DZ_QI(ICryptoGetTextPassword)
        DZ_QI(IArchiveRequestMemoryUseCallback)
        return E_NOINTERFACE;
    }
    STDMETHOD(SetTotal)(UInt64) noexcept override { return S_OK; }
    STDMETHOD(SetCompleted)(const UInt64*) noexcept override { return S_OK; }
    STDMETHOD(CryptoGetTextPassword)(BSTR* password) noexcept override { return session_.GivePassword(password); }

    STDMETHOD(RequestMemoryUse)(UInt32, UInt32, UInt32, const wchar_t*, UInt64 required,
                                UInt64* allowed, UInt32* answer) noexcept override {
        if (required <= limits_.maxDecoderMemory) {
            if (allowed) *allowed = limits_.maxDecoderMemory;
            *answer = NRequestMemoryAnswerFlags::k_Allow;
        } else {
            session_.status = Status::LimitExceeded;
            *answer = NRequestMemoryAnswerFlags::k_Stop;
        }
        return S_OK;
    }

    STDMETHOD(GetStream)(UInt32 index, ISequentialOutStream** out, Int32 mode) noexcept override {
        *out = nullptr;
        open_ = false;
        if (mode != NArchive::NExtract::NAskMode::kExtract) return S_OK;

        Entry entry;
        entry.path = Get(index, kpidPath).Text();
        if (session_.zip) entry.path = FromOem(entry.path);
        encrypted_ = Get(index, kpidEncrypted).Flag();
        const auto attributes = Get(index, kpidAttrib).Number().value_or(0);
        const bool unixLink = (attributes & 0x8000) && (((attributes >> 16) & 0170000) == 0120000);
        if (unixLink || !Get(index, kpidSymLink).Text().empty() || !Get(index, kpidHardLink).Text().empty())
            entry.kind = EntryKind::Link;
        else if (Get(index, kpidIsDir).Flag())
            entry.kind = EntryKind::Directory;
        entry.size = Get(index, kpidSize).Number();
        const Property time = Get(index, kpidMTime);
        if (time.v.vt == VT_FILETIME)
            entry.mtime = (std::uint64_t(time.v.filetime.dwHighDateTime) << 32) | time.v.filetime.dwLowDateTime;

        const Status status = sink_.Begin(entry);
        if (status != Status::Ok) { session_.status = status; return E_ABORT; }
        open_ = true;
        if (entry.kind == EntryKind::File) {
            auto* stream = new OutStream(session_, sink_);
            stream->AddRef();
            *out = stream;
            return S_OK;
        }
        // Senza flusso 7-Zip puo' non chiamare SetOperationResult: la voce si chiude qui.
        const Status closed = sink_.End();
        if (closed != Status::Ok) { session_.status = closed; return E_ABORT; }
        open_ = false;
        return S_OK;
    }

    STDMETHOD(PrepareOperation)(Int32) noexcept override { return S_OK; }

    STDMETHOD(SetOperationResult)(Int32 result) noexcept override {
        using namespace NArchive::NExtract::NOperationResult;
        Status status = Status::Ok;
        if (result == kWrongPassword) status = Status::WrongPasswordOrCorrupt;
        else if (result == kUnsupportedMethod) status = Status::Unsupported;
        else if (result == kUnavailable) status = Status::MissingVolume;
        else if (result != kOK) status = encrypted_ ? Status::WrongPasswordOrCorrupt : Status::Corrupt;
        if (status == Status::Ok && open_) status = sink_.End();
        open_ = false;
        if (status != Status::Ok && session_.status == Status::Ok) session_.status = status;
        return status == Status::Ok ? S_OK : E_ABORT;
    }

private:
    Property Get(UInt32 index, PROPID id) {
        Property p;
        if (archive_->GetProperty(index, id, &p.v) != S_OK) p.v.vt = VT_EMPTY;
        return p;
    }
    Session& session_;
    IInArchive* archive_;
    EntrySink& sink_;
    const Limits& limits_;
    bool open_ = false, encrypted_ = false;
};

struct Library {
    HMODULE module = nullptr;
    CreateObjectFn create = nullptr;
    GetCountFn formatCount = nullptr;
    GetPropFn formatProperty = nullptr;

    explicit Library(const std::wstring& path) {
        module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) return;
        create = reinterpret_cast<CreateObjectFn>(GetProcAddress(module, "CreateObject"));
        formatCount = reinterpret_cast<GetCountFn>(GetProcAddress(module, "GetNumberOfFormats"));
        formatProperty = reinterpret_cast<GetPropFn>(GetProcAddress(module, "GetHandlerProperty2"));
    }
    ~Library() { if (module) FreeLibrary(module); }
    bool Ok() const { return create && formatCount && formatProperty; }

    bool ClassId(const wchar_t* format, GUID& id) const {
        UInt32 count = 0;
        formatCount(&count);
        for (UInt32 i = 0; i < count; ++i) {
            Property name, clsid;
            formatProperty(i, NArchive::NHandlerPropID::kName, &name.v);
            if (_wcsicmp(name.Text().c_str(), format) != 0) continue;
            formatProperty(i, NArchive::NHandlerPropID::kClassID, &clsid.v);
            if (clsid.v.vt != VT_BSTR || SysStringByteLen(clsid.v.bstrVal) != sizeof(GUID)) return false;
            memcpy(&id, clsid.v.bstrVal, sizeof(GUID));
            return true;
        }
        return false;
    }
};

// Errori che il motore registra sull'archivio senza far fallire Extract (es. file troncato).
bool ArchiveDamaged(IInArchive* archive) {
    Property flags;
    if (archive->GetArchiveProperty(kpidErrorFlags, &flags.v) != S_OK) return false;
    return (flags.Number().value_or(0) & (kpv_ErrorFlags_IsNotArc | kpv_ErrorFlags_HeadersError |
            kpv_ErrorFlags_UnexpectedEnd | kpv_ErrorFlags_DataError | kpv_ErrorFlags_CrcError |
            kpv_ErrorFlags_UnavailableStart | kpv_ErrorFlags_UnconfirmedStart)) != 0;
}

const wchar_t* HandlerName(Format format) {
    switch (format) {
        case Format::Zip: return L"zip";
        case Format::SevenZip: return L"7z";
        case Format::Rar4: return L"Rar";
        case Format::Rar5: return L"Rar5";
        case Format::Tar: return L"tar";
        case Format::Gzip: return L"gzip";
        case Format::Bzip2: return L"bzip2";
        case Format::Xz: return L"xz";
        case Format::Zstd: return L"zstd";
        default: return nullptr;
    }
}

// "nome.7z.001" -> aggiunge .002, .003 ... finche' ci sono. Restituisce i byte aggiunti.
std::uint64_t AddNumberedParts(InStream& in, const ExtractRequest& request) {
    const std::wstring& name = request.name;
    std::uint64_t added = 0;
    if (name.size() > 4 && name.compare(name.size() - 4, 4, L".001") == 0) {
        const std::wstring stem = name.substr(0, name.size() - 3);
        for (int n = 2; n <= 999; ++n) {
            wchar_t suffix[8];
            swprintf_s(suffix, L"%03d", n);
            Volume volume;
            if (!request.volumes->Open(stem + suffix, volume)) break;
            in.Add(volume);
            added += volume.size;
        }
    }
    return added;
}
// L'intestazione 7z dice dove finisce l'archivio: se i volumi presenti sono piu' corti, ne manca uno.
bool SevenZipTruncated(InStream& in) {
    unsigned char head[32]{};
    UInt32 got = 0;
    if (in.Seek(0, 0, nullptr) != S_OK || in.Read(head, sizeof(head), &got) != S_OK || got != sizeof(head))
        return false;
    UInt64 offset = 0, size = 0;
    std::memcpy(&offset, head + 12, 8);
    std::memcpy(&size, head + 20, 8);
    const UInt64 total = in.Total() - sizeof(head);
    return offset > total || size > total - offset;
}

class SevenZipDecoder final : public Decoder {
public:
    explicit SevenZipDecoder(const std::wstring& path) : library_(path) {}
    bool Ok() const { return library_.Ok(); }

    Status Extract(const ExtractRequest& request, EntrySink& sink) override {
        Session session;  // distrutta dopo la chiusura dell'archivio, che tiene i callback
        Archive archive(library_, request.format);
        if (!archive.p) return Status::Unsupported;

        session.passwords = request.passwords;
        Ref<InStream> in(new InStream);
        Volume first;
        if (!request.volumes || !request.volumes->Open(request.name, first)) return Status::IoError;
        in.p->Add(first);
        session.zip = request.format == Format::Zip;
        sink.AddInput(AddNumberedParts(*in.p, request));
        Ref<OpenCallback> open(new OpenCallback(session, request, sink));
        const UInt64 scan = 1 << 22;
        const HRESULT opened = archive.p->Open(in.p, &scan, open.p);
        if (session.passwordMissing) return Status::PasswordRequired;
        if (opened != S_OK) {
            if (session.missingVolume) return Status::MissingVolume;
            if (request.format == Format::SevenZip && request.name.ends_with(L".001") && SevenZipTruncated(*in.p))
                return Status::MissingVolume;
            if (opened == E_OUTOFMEMORY) return Status::LimitExceeded;
            return session.passwordAsked ? Status::WrongPasswordOrCorrupt : Status::Corrupt;
        }
        // Aperto un volume successivo al primo: si estrarrebbe solo la coda dell'archivio.
        if (request.format == Format::Rar4 || request.format == Format::Rar5) {
            Property index;
            if (archive.p->GetArchiveProperty(kpidVolumeIndex, &index.v) == S_OK && index.Number().value_or(0) > 0)
                return Status::MissingVolume;
        }
        UInt32 count = 0;
        if (archive.p->GetNumberOfItems(&count) != S_OK) return Status::Corrupt;
        if (count > request.limits.maxEntries) return Status::LimitExceeded;
        std::uint64_t total = 0;
        for (UInt32 i = 0; i < count; ++i) {
            Property size;
            if (archive.p->GetProperty(i, kpidSize, &size.v) != S_OK) continue;
            const std::uint64_t n = size.Number().value_or(0);
            total = n > UINT64_MAX - total ? UINT64_MAX : total + n;
        }
        const Status expected = sink.Expect(total);
        if (expected != Status::Ok) return expected;
        if (request.format == Format::Xz) {
            Property method;
            if (archive.p->GetArchiveProperty(kpidMethod, &method.v) == S_OK &&
                DeclaredDictionary(method.Text()) > request.limits.maxDecoderMemory)
                return Status::LimitExceeded;
        }
        return Run(archive.p, session, request.limits, sink);
    }

    Status ExtractStream(Format format, ByteReader& source, const Limits& limits, EntrySink& sink) override {
        Session session;
        Archive archive(library_, format);
        if (!archive.p) return Status::Unsupported;
        IArchiveOpenSeq* sequential = nullptr;
        if (archive.p->QueryInterface(IID_IArchiveOpenSeq, reinterpret_cast<void**>(&sequential)) != S_OK || !sequential)
            return Status::Unsupported;
        Ref<SequentialIn> in(new SequentialIn(source));
        const HRESULT opened = sequential->OpenSeq(in.p);
        sequential->Release();
        if (opened != S_OK) return Status::Corrupt;
        return Run(archive.p, session, limits, sink);
    }

private:
    struct Archive {
        IInArchive* p = nullptr;
        Archive(const Library& library, Format format) {
            const wchar_t* name = HandlerName(format);
            GUID id{};
            if (name && library.ClassId(name, id) &&
                library.create(&id, &IID_IInArchive, reinterpret_cast<void**>(&p)) != S_OK)
                p = nullptr;
        }
        ~Archive() {
            if (p) { p->Close(); p->Release(); }
        }
    };

    static Status Run(IInArchive* archive, Session& session, const Limits& limits, EntrySink& sink) {
        Ref<ExtractCallback> callback(new ExtractCallback(session, archive, sink, limits));
        const HRESULT result = archive->Extract(nullptr, static_cast<UInt32>(-1), 0, callback.p);
        if (session.passwordMissing) return Status::PasswordRequired;
        if (session.status == Status::Ok && result == S_OK && !session.missingVolume && !ArchiveDamaged(archive))
            return Status::Ok;
        // La causa piu' specifica vince sull'errore generico del motore.
        if (session.missingVolume) return Status::MissingVolume;
        if (session.status != Status::Ok && session.status != Status::Corrupt) return session.status;
        if (result == E_OUTOFMEMORY) return Status::LimitExceeded;
        return session.passwordAsked ? Status::WrongPasswordOrCorrupt : Status::Corrupt;
    }
private:
    Library library_;
};

}  // namespace

std::unique_ptr<Decoder> LoadSevenZip(const std::wstring& dllPath) {
    auto decoder = std::make_unique<SevenZipDecoder>(dllPath);
    if (!decoder->Ok()) return nullptr;
    return decoder;
}

std::vector<std::wstring> DescribeSevenZip(const std::wstring& dllPath) {
    std::vector<std::wstring> lines;
    Library library(dllPath);
    if (!library.Ok()) return lines;
    UInt32 count = 0;
    library.formatCount(&count);
    for (UInt32 i = 0; i < count; ++i) {
        Property name;
        library.formatProperty(i, NArchive::NHandlerPropID::kName, &name.v);
        lines.push_back(L"format " + name.Text());
    }
    auto methods = reinterpret_cast<GetCountFn>(GetProcAddress(library.module, "GetNumberOfMethods"));
    auto method = reinterpret_cast<GetPropFn>(GetProcAddress(library.module, "GetMethodProperty"));
    if (methods && method && methods(&count) == S_OK) {
        for (UInt32 i = 0; i < count; ++i) {
            Property name;
            method(i, 1 /* NMethodPropID::kName */, &name.v);
            lines.push_back(L"method " + name.Text());
        }
    }
    return lines;
}

}  // namespace dz
