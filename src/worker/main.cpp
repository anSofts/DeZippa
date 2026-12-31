// DeZippaWorker: unico processo che carica 7z.dll. Gira in AppContainer, non apre file per nome
// (tranne la propria DLL) e non scrive nulla: tutto passa dal padre attraverso le due pipe.
#include <windows.h>

#include <algorithm>
#include <mutex>

#include "decode.h"
#include "protocol.h"
#include "sevenzip.h"

namespace {

using dz::ipc::Msg;
using dz::Status;

struct Link {
    dz::ipc::PipeChannel channel{GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE)};
    std::mutex writing;   // messaggi interi: con i TAR compressi scrivono due thread
    std::mutex asking;    // una sola domanda aperta

    bool Send(Msg type, const void* data = nullptr, std::size_t size = 0, bool flush = false) {
        std::lock_guard lock(writing);
        return dz::ipc::Send(channel, type, data, size) && (!flush || channel.Flush());
    }
    bool Ask(Msg question, const dz::ipc::Out& out, Msg answer, std::vector<char>& reply) {
        Msg type;
        return Send(question, out.data.data(), out.data.size(), true) && dz::ipc::Receive(channel, type, reply) &&
               type == answer;
    }
};

class RemoteSink final : public dz::EntrySink {
public:
    explicit RemoteSink(Link& link) : link_(link) {}
    Status Expect(std::uint64_t total) override { return Result(link_.Send(Msg::Expect, &total, sizeof(total))); }
    Status Begin(const dz::Entry& entry) override {
        if (entry.path.size() > dz::ipc::kMaxText) return Status::Unsupported;
        dz::ipc::Out out;
        out.Put(static_cast<std::uint8_t>(entry.kind));
        out.Put(static_cast<std::uint8_t>((entry.size ? 1 : 0) | (entry.mtime ? 2 : 0)));
        out.Put(entry.size.value_or(0));
        out.Put(entry.mtime.value_or(0));
        out.Text(entry.path);
        return Result(link_.Send(Msg::Entry, out.data.data(), out.data.size()));
    }
    Status Write(const void* data, std::size_t size) override {
        const char* p = static_cast<const char*>(data);
        while (size) {
            const std::size_t n = std::min<std::size_t>(size, dz::ipc::kMaxData);
            if (!link_.Send(Msg::Data, p, n)) return Status::Cancelled;
            p += n;
            size -= n;
        }
        return Status::Ok;
    }
    Status End() override { return Result(link_.Send(Msg::End)); }

private:
    static Status Result(bool sent) { return sent ? Status::Ok : Status::Cancelled; }  // il padre ha chiuso
    Link& link_;
};

class RemoteVolumes final : public dz::VolumeSource {
public:
    RemoteVolumes(Link& link, const std::wstring& main, dz::Volume first) : link_(link), main_(main), first_(first) {}
    bool Open(const std::wstring& name, dz::Volume& volume) override {
        std::lock_guard lock(link_.asking);
        if (first_.handle && name == main_) {  // gia' consegnato con il lavoro
            volume = first_;
            first_.handle = nullptr;
            return true;
        }
        if (name.size() > dz::ipc::kMaxText) return false;
        dz::ipc::Out out;
        out.Text(name);
        std::vector<char> reply;
        if (!link_.Ask(Msg::NeedVolume, out, Msg::VolumeReply, reply)) return false;
        dz::ipc::In in(reply);
        std::uint8_t found = 0;
        std::uint64_t handle = 0, size = 0;
        if (!in.Get(found) || !in.Get(handle) || !in.Get(size) || !found) return false;
        volume = {reinterpret_cast<void*>(handle), size};
        return true;
    }

private:
    Link& link_;
    std::wstring main_;
    dz::Volume first_;
};

class RemotePassword final : public dz::PasswordProvider {
public:
    explicit RemotePassword(Link& link) : link_(link) {}
    ~RemotePassword() override {
        if (value_) dz::Wipe(*value_);
    }
    std::optional<std::wstring> Password() override {
        std::lock_guard lock(link_.asking);
        if (!asked_) {
            std::vector<char> reply;
            const bool answered = link_.Ask(Msg::NeedPassword, {}, Msg::PasswordReply, reply);
            asked_ = true;
            std::wstring text;
            if (answered) {
                dz::ipc::In in(reply);
                std::uint8_t present = 0;
                if (in.Get(present) && present && in.Text(text)) value_.emplace(text);
            }
            SecureZeroMemory(reply.data(), reply.size());
            link_.channel.WipeReceived();
            dz::Wipe(text);
        }
        return value_;
    }

private:
    Link& link_;
    bool asked_ = false;
    std::optional<std::wstring> value_;
};

std::wstring DllPath() {
    wchar_t module[32768];
    const DWORD n = GetModuleFileNameW(nullptr, module, 32768);
    std::wstring path(module, n);
    return path.substr(0, path.find_last_of(L'\\') + 1) + L"7z.dll";
}

Status Run(Link& link) {
    Msg type;
    std::vector<char> data;
    if (!dz::ipc::Receive(link.channel, type, data) || type != Msg::Job) return Status::WorkerFailed;
    dz::ipc::In in(data);
    std::uint32_t version = 0, format = 0, describe = 0;
    dz::ExtractRequest request;
    dz::Volume first;
    std::uint64_t handle = 0;
    if (!in.Get(version) || version != dz::ipc::kVersion || !in.Get(format) || !in.Get(describe) ||
        !in.Get(request.limits.maxBytes) || !in.Get(request.limits.maxEntries) ||
        !in.Get(request.limits.maxDecoderMemory) || !in.Get(request.limits.maxRatio) ||
        !in.Get(request.limits.ratioFloor) || !in.Get(handle) || !in.Get(first.size) || !in.Text(request.name) ||
        format > static_cast<std::uint32_t>(dz::Format::Zstd))
        return Status::WorkerFailed;

    if (describe) {
        for (const auto& line : dz::DescribeSevenZip(DllPath())) {
            dz::ipc::Out out;
            out.Text(line);
            if (!link.Send(Msg::Line, out.data.data(), out.data.size())) return Status::Cancelled;
        }
        return Status::Ok;
    }

    first.handle = reinterpret_cast<void*>(handle);
    const auto main7z = dz::LoadSevenZip(DllPath());
    if (!main7z) return Status::DecoderUnavailable;
    dz::DecoderSet decoders;
    decoders.UseForAll(*main7z);  // un decoder proprio sostituisce un formato con Use()

    RemoteVolumes volumes(link, request.name, first);
    RemotePassword password(link);
    request.format = static_cast<dz::Format>(format);
    request.volumes = &volumes;
    request.passwords = &password;
    RemoteSink sink(link);
    return dz::Decode(request, decoders, first.size, sink);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    Link link;
    const std::uint32_t version = dz::ipc::kVersion;
    if (!link.Send(Msg::Hello, &version, sizeof(version), true)) return 2;
    std::uint32_t status;
    try {
        status = static_cast<std::uint32_t>(Run(link));
    } catch (...) {
        status = static_cast<std::uint32_t>(Status::LimitExceeded);  // memoria esaurita
    }
    link.Send(Msg::Done, &status, sizeof(status), true);
    char byte;
    link.channel.Read(&byte, 1);  // attende che il padre chiuda, dopo aver misurato il processo
    return 0;
}
