// Protocollo tra DeZippa (padre) e DeZippaWorker su due pipe anonime. Vedi docs/protocollo-ipc.md.
// Messaggio: tipo (u32), lunghezza (u32), dati. Interi little-endian, testi UTF-16 con lunghezza.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace dz::ipc {

constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kMaxData = 1u << 20;        // contenuto di un file, a blocchi
constexpr std::uint32_t kMaxText = 32767;           // caratteri di un testo
constexpr std::uint32_t kMaxControl = 2 * kMaxText + 128;

enum class Msg : std::uint32_t {
    Job = 1, VolumeReply, PasswordReply,                                   // padre -> worker
    Hello = 100, Expect, Entry, Data, End, NeedVolume, NeedPassword, Line, Done,  // worker -> padre
};

class Channel {
public:
    virtual ~Channel() = default;
    virtual bool Read(void* data, std::size_t size) = 0;          // esattamente size byte
    virtual bool Write(const void* data, std::size_t size) = 0;   // puo' restare in un buffer
    virtual bool Flush() { return true; }
    // Attesa di un messaggio intero: chi sorveglia misura questa, non le singole letture.
    virtual void BeginMessage() {}
    virtual void EndMessage() {}
};

// Buffer in entrambe le direzioni. blockedSince: istante d'inizio dell'operazione bloccante in corso
// (0 = nessuna), usato dal padre per riconoscere un worker che non risponde.
class PipeChannel final : public Channel {
public:
    PipeChannel(HANDLE in, HANDLE out, std::atomic<ULONGLONG>* blockedSince = nullptr)
        : in_(in), out_(out), blockedSince_(blockedSince), incoming_(1 << 18) { outgoing_.reserve(1 << 18); }
    ~PipeChannel() override {
        SecureZeroMemory(incoming_.data(), incoming_.size());
        SecureZeroMemory(outgoing_.data(), outgoing_.size());
    }
    // Cancella i byte gia' consegnati al chiamante: dopo aver letto una password.
    void WipeReceived() {
        SecureZeroMemory(incoming_.data(), begin_);
    }
    void BeginMessage() override {
        inMessage_ = true;
        if (blockedSince_) *blockedSince_ = GetTickCount64();
    }
    void EndMessage() override {
        inMessage_ = false;
        if (blockedSince_) *blockedSince_ = 0;
    }
    bool Read(void* data, std::size_t size) override;
    bool Write(const void* data, std::size_t size) override;
    bool Flush() override;

private:
    bool ReadSome(void* data, std::size_t size, DWORD& got);
    bool WriteAll(const char* data, std::size_t size);
    HANDLE in_, out_;
    std::atomic<ULONGLONG>* blockedSince_;
    std::vector<char> incoming_, outgoing_;
    std::size_t begin_ = 0, end_ = 0;
    bool inMessage_ = false;
};

bool Send(Channel& channel, Msg type, const void* data = nullptr, std::size_t size = 0);
// Rifiuta tipi sconosciuti e lunghezze oltre il massimo del tipo, prima di allocare.
bool Receive(Channel& channel, Msg& type, std::vector<char>& data);

struct Out {
    std::vector<char> data;
    template <class T>
    void Put(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        const char* p = reinterpret_cast<const char*>(&value);
        data.insert(data.end(), p, p + sizeof(T));
    }
    void Text(const std::wstring& text) {
        Put(static_cast<std::uint32_t>(text.size()));
        const char* p = reinterpret_cast<const char*>(text.data());
        data.insert(data.end(), p, p + text.size() * sizeof(wchar_t));
    }
};

struct In {
    const char* at;
    std::size_t left;
    explicit In(const std::vector<char>& data) : at(data.data()), left(data.size()) {}
    template <class T>
    bool Get(T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (left < sizeof(T)) return false;
        std::memcpy(&value, at, sizeof(T));
        at += sizeof(T);
        left -= sizeof(T);
        return true;
    }
    bool Text(std::wstring& text) {
        std::uint32_t n = 0;
        if (!Get(n) || n > kMaxText || left < n * sizeof(wchar_t)) return false;
        text.resize(n);
        std::memcpy(text.data(), at, n * sizeof(wchar_t));
        at += n * sizeof(wchar_t);
        left -= n * sizeof(wchar_t);
        return true;
    }
};

}  // namespace dz::ipc
