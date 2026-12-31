#include "serve.h"

namespace dz {
namespace {

constexpr std::uint32_t kMaxVolumeRequests = 10'000;
constexpr std::size_t kMaxLines = 1000;

struct Secret {
    std::optional<std::wstring> value;
    bool asked = false;
    ~Secret() { if (value) Wipe(*value); }
};

// Gli esiti che il worker puo' dichiarare. Gli altri li decide il padre: annullamento, percorsi non
// sicuri, spazio, accessi, stato del worker e dell'isolamento.
bool FromWorker(std::uint32_t status) {
    switch (static_cast<Status>(status)) {
        case Status::Ok:
        case Status::Unsupported:
        case Status::PasswordRequired:
        case Status::WrongPasswordOrCorrupt:
        case Status::Corrupt:
        case Status::MissingVolume:
        case Status::LimitExceeded:
        case Status::IoError:
        case Status::RatioExceeded:
        case Status::DecoderUnavailable:  // solo il worker sa se 7z.dll si carica; cambia il solo messaggio
            return true;
        default:
            return false;
    }
}

bool SendJob(ipc::Channel& channel, const JobInfo& job) {
    ipc::Out out;
    out.Put(ipc::kVersion);
    out.Put(static_cast<std::uint32_t>(job.format));
    out.Put(static_cast<std::uint32_t>(job.describe));
    out.Put(job.limits.maxBytes);
    out.Put(job.limits.maxEntries);
    out.Put(job.limits.maxDecoderMemory);
    out.Put(job.limits.maxRatio);
    out.Put(job.limits.ratioFloor);
    out.Put(job.handle);
    out.Put(job.size);
    out.Text(job.name);
    return ipc::Send(channel, ipc::Msg::Job, out.data.data(), out.data.size()) && channel.Flush();
}

}  // namespace

Status Serve(ipc::Channel& channel, const JobInfo& job, ServeContext& context) {
    using ipc::Msg;
    constexpr Status kBroken = Status::WorkerFailed;

    Msg type;
    std::vector<char> data;
    std::uint32_t version = 0;
    if (!ipc::Receive(channel, type, data) || type != Msg::Hello) return kBroken;
    {
        ipc::In in(data);
        if (!in.Get(version) || version != ipc::kVersion || in.left) return kBroken;
    }
    if (context.ready) context.ready();
    if (!SendJob(channel, job)) return kBroken;

    Secret secret;
    bool open = false, takesData = false, expected = false;
    std::uint32_t volumes = 0;
    std::uint64_t entries = 0, passwords = 0;
    std::optional<std::uint64_t> declared;  // dimensione della voce aperta, se l'archivio la indica
    std::uint64_t received = 0;

    for (;;) {
        if (context.cancelled && context.cancelled()) return Status::Cancelled;
        if (!ipc::Receive(channel, type, data)) return kBroken;
        ipc::In in(data);
        Status status = Status::Ok;
        switch (type) {
            case Msg::Expect: {
                std::uint64_t total = 0;
                if (expected || entries || !in.Get(total) || in.left) return kBroken;
                expected = true;
                status = context.sink.Expect(total);
                break;
            }
            case Msg::Entry: {
                std::uint8_t kind = 0, flags = 0;
                std::uint64_t size = 0, mtime = 0;
                Entry entry;
                if (open || !in.Get(kind) || !in.Get(flags) || !in.Get(size) || !in.Get(mtime) || !in.Text(entry.path) ||
                    in.left || kind > 2 || flags > 3 || entry.path.find(L'\0') != std::wstring::npos)
                    return kBroken;
                if (++entries > job.limits.maxEntries) return Status::LimitExceeded;
                entry.kind = static_cast<EntryKind>(kind);
                if (flags & 1) entry.size = size;
                if (flags & 2) entry.mtime = mtime;
                status = context.sink.Begin(entry);
                open = true;
                takesData = entry.kind == EntryKind::File;
                declared = takesData ? entry.size : std::nullopt;
                received = 0;
                break;
            }
            case Msg::Data:
                if (!open || !takesData || data.empty()) return kBroken;
                // Contenuto diverso dal dichiarato: dati incoerenti, si annulla tutto.
                if (declared && data.size() > *declared - received) return Status::Corrupt;
                received += data.size();
                status = context.sink.Write(data.data(), data.size());
                break;
            case Msg::End:
                if (!open || !data.empty()) return kBroken;
                if (declared && received != *declared) return Status::Corrupt;
                status = context.sink.End();
                open = false;
                break;
            case Msg::NeedVolume: {
                std::wstring name;
                if (++volumes > kMaxVolumeRequests || !in.Text(name) || in.left) return kBroken;
                std::uint64_t handle = 0, size = 0;
                const bool found = context.volume && context.volume(name, handle, size);
                ipc::Out out;
                out.Put(static_cast<std::uint8_t>(found));
                out.Put(handle);
                out.Put(size);
                if (!ipc::Send(channel, Msg::VolumeReply, out.data.data(), out.data.size()) || !channel.Flush())
                    return kBroken;
                break;
            }
            case Msg::NeedPassword: {
                // 7-Zip puo' richiederla per ogni voce: il limite segue quello delle voci.
                if (!data.empty() || ++passwords > job.limits.maxEntries + 16) return kBroken;
                if (!secret.asked) {
                    secret.asked = true;
                    if (context.passwords) {
                        auto given = context.passwords->Password();
                        if (given) {
                            secret.value.emplace(*given);
                            Wipe(*given);
                        }
                    }
                    if (secret.value && secret.value->size() > ipc::kMaxText) secret.value.reset();
                }
                ipc::Out out;
                out.Put(static_cast<std::uint8_t>(secret.value.has_value()));
                if (secret.value) {
                    out.data.reserve(8 + secret.value->size() * sizeof(wchar_t));  // nessuna copia abbandonata
                    out.Text(*secret.value);
                }
                const bool sent = ipc::Send(channel, Msg::PasswordReply, out.data.data(), out.data.size()) &&
                                  channel.Flush();
                SecureZeroMemory(out.data.data(), out.data.size());
                if (!sent) return kBroken;
                break;
            }
            case Msg::Line: {
                std::wstring line;
                if (!job.diagnostics || context.lines.size() >= kMaxLines || !in.Text(line) || in.left) return kBroken;
                context.lines.push_back(std::move(line));
                break;
            }
            case Msg::Done: {
                std::uint32_t result = 0;
                if (!in.Get(result) || in.left || !FromWorker(result)) return kBroken;
                if (open && static_cast<Status>(result) == Status::Ok) return kBroken;
                return static_cast<Status>(result);
            }
            default:
                return kBroken;
        }
        if (status != Status::Ok) return status;
    }
}

}  // namespace dz
