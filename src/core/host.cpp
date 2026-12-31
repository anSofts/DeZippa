#include "host.h"

#include <psapi.h>

#include <atomic>
#include <map>
#include <thread>

#include "fs.h"
#include "paths.h"
#include "sandbox.h"
#include "serve.h"

namespace dz {
namespace {

struct LowerLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const { return _wcsicmp(a.c_str(), b.c_str()) < 0; }
};

// File che il padre ha aperto per questa estrazione, una volta sola per nome.
class Volumes {
public:
    Volumes(const std::wstring& path, EntrySink& sink) : sink_(sink) {
        const auto slash = path.find_last_of(L'\\');
        folder_ = path.substr(0, slash + 1);
        main_ = path.substr(slash + 1);
    }
    ~Volumes() {
        for (auto& [name, file] : open_) CloseHandle(file.handle);
    }
    const std::wstring& Main() const { return main_; }

    // Il file principale e' quello gia' aperto da chi coordina: nessuna seconda risoluzione del percorso.
    bool Adopt(HANDLE source) {
        File file;
        LARGE_INTEGER size{};
        if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &file.handle, 0, FALSE,
                             DUPLICATE_SAME_ACCESS))
            return false;
        if (!GetFileSizeEx(file.handle, &size)) {
            CloseHandle(file.handle);
            return false;
        }
        file.size = static_cast<std::uint64_t>(size.QuadPart);
        open_.emplace(main_, file);
        return true;
    }

    // Duplica nel worker un handle di sola lettura. error: perche' non si e' potuto.
    bool Give(const std::wstring& name, HANDLE worker, std::uint64_t& handle, std::uint64_t& size,
              DWORD* error = nullptr) {
        if (!paths::IsVolumeName(main_, name)) return false;
        auto found = open_.find(name);
        if (found == open_.end()) {
            const bool isMain = _wcsicmp(name.c_str(), main_.c_str()) == 0;
            File file;
            if (!Open(folder_ + name, isMain, file)) {
                if (error) *error = GetLastError();
                return false;
            }
            // Un volume successivo con piu' nomi potrebbe essere un altro file dell'utente, messo li' apposta.
            BY_HANDLE_FILE_INFORMATION links{};
            if (!isMain && (!GetFileInformationByHandle(file.handle, &links) || links.nNumberOfLinks > 1)) {
                CloseHandle(file.handle);
                return false;
            }
            found = open_.emplace(name, file).first;
            if (!isMain) sink_.AddInput(file.size);  // conta cio' che il padre ha davvero aperto
        }
        HANDLE copy = nullptr;
        // Lettura dei dati e degli attributi: al decoder non serve altro.
        if (!DuplicateHandle(GetCurrentProcess(), found->second.handle, worker, &copy,
                             FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE, FALSE, 0)) {
            if (error) *error = GetLastError();
            return false;
        }
        handle = reinterpret_cast<std::uint64_t>(copy);
        size = found->second.size;
        return true;
    }

private:
    struct File { HANDLE handle = nullptr; std::uint64_t size = 0; };

    static bool Open(const std::wstring& path, bool follow, File& file) {
        const DWORD flags = FILE_FLAG_SEQUENTIAL_SCAN | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT);
        HANDLE h = CreateFileW(fs::Long(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, flags,
                               nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        if (!follow) {
            // Un volume non puo' essere un collegamento verso altrove; i file cloud sono ammessi.
            FILE_ATTRIBUTE_TAG_INFO tag{};
            const bool known = GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) != 0;
            if (!known || ((tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(tag.ReparseTag))) {
                CloseHandle(h);
                return false;
            }
            if (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                // File cloud: si riapre seguendolo, e deve essere lo stesso oggetto appena controllato.
                fs::Id first, second;
                const bool same = Open(path, true, file) && fs::Identity(h, first) && fs::Identity(file.handle, second) &&
                                  first == second;
                CloseHandle(h);
                if (!same && file.handle) {
                    CloseHandle(file.handle);
                    file = {};
                }
                return same;
            }
        }
        LARGE_INTEGER size{};
        if (GetFileType(h) != FILE_TYPE_DISK || !GetFileSizeEx(h, &size)) {
            CloseHandle(h);
            return false;
        }
        file = {h, static_cast<std::uint64_t>(size.QuadPart)};
        return true;
    }

    EntrySink& sink_;
    std::wstring folder_, main_;
    std::map<std::wstring, File, LowerLess> open_;
};

// Termina il worker se si annulla o se resta muto mentre il padre lo aspetta.
class Watchdog {
public:
    Watchdog(const WorkerProcess& worker, const Isolation& isolation)
        : stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
        if (!stop_) return;
        thread_ = std::thread([this, &worker, &isolation] {
              const HANDLE events[2] = {stop_, isolation.cancel};
              DWORD result;
              while ((result = WaitForMultipleObjects(isolation.cancel ? 2 : 1, events, FALSE, 100)) == WAIT_TIMEOUT) {
                  const ULONGLONG since = blockedSince;
                  if (since && GetTickCount64() - since > isolation.idleTimeoutMs) {
                      timedOut = true;
                      worker.Kill();
                      return;
                  }
              }
              // Se non si puo' sorvegliare, il worker non deve restare.
              if (result == WAIT_FAILED ||
                  (isolation.cancel && WaitForSingleObject(isolation.cancel, 0) == WAIT_OBJECT_0))
                  worker.Kill();
          });
    }
    ~Watchdog() {
        if (!stop_) return;
        SetEvent(stop_);
        thread_.join();
        CloseHandle(stop_);
    }
    bool Active() const { return stop_ != nullptr; }
    std::atomic<ULONGLONG> blockedSince{0};
    std::atomic<bool> timedOut{false};

private:
    HANDLE stop_;
    std::thread thread_;
};

class Nothing final : public EntrySink {
public:
    Status Begin(const Entry&) override { return Status::WorkerFailed; }
    Status Write(const void*, std::size_t) override { return Status::WorkerFailed; }
    Status End() override { return Status::WorkerFailed; }
};

}  // namespace

std::wstring DefaultWorkerPath() {
    wchar_t module[32768];
    const DWORD n = GetModuleFileNameW(nullptr, module, 32768);
    std::wstring path(module, n);
    return path.substr(0, path.find_last_of(L'\\') + 1) + L"DeZippaWorker.exe";
}

Status DecodeIsolated(const Isolation& isolation, const std::wstring& path, Format format,
                      PasswordProvider* passwords, const Limits& limits, EntrySink& sink, WorkerStats& stats,
                      std::vector<std::wstring>* lines, HANDLE source) {
    std::uint64_t memory = isolation.jobMemory ? isolation.jobMemory : limits.maxDecoderMemory + (512ull << 20);
#ifdef __SANITIZE_ADDRESS__
    memory = 0;  // ASan riserva molta memoria per se'
#endif
    LARGE_INTEGER frequency, started, now;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&started);

    const std::wstring dll = isolation.workerPath.substr(0, isolation.workerPath.find_last_of(L'\\') + 1) + L"7z.dll";
    if (GetFileAttributesW(fs::Long(isolation.workerPath).c_str()) != INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(fs::Long(dll).c_str()) == INVALID_FILE_ATTRIBUTES)
        return Status::DecoderUnavailable;

    WorkerProcess worker;
    if (!LaunchWorker(isolation.workerPath, memory, limits.maxCpuSeconds, worker, stats.launchError))
        return Status::IsolationUnavailable;

    Nothing nothing;
    const bool describe = path.empty();
    Volumes volumes(path, sink);
    JobInfo job;
    job.describe = describe;
    job.diagnostics = lines != nullptr;
    job.format = format;
    job.limits = limits;
    if (!describe) {
        job.name = volumes.Main();
        DWORD error = 0;
        if ((source && !volumes.Adopt(source)) ||
            !volumes.Give(job.name, worker.process, job.handle, job.size, &error))
            return error == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::IoError;
    }

    Status status;
    bool timedOut = false;
    {
        Watchdog watchdog(worker, isolation);
        if (!watchdog.Active()) return Status::IsolationUnavailable;
        ipc::PipeChannel channel(worker.read, worker.write, &watchdog.blockedSince);
        ServeContext context{describe ? static_cast<EntrySink&>(nothing) : sink};
        context.volume = [&](const std::wstring& name, std::uint64_t& handle, std::uint64_t& size) {
            return volumes.Give(name, worker.process, handle, size);
        };
        context.passwords = passwords;
        context.ready = [&] {
            QueryPerformanceCounter(&now);
            stats.startMs = (now.QuadPart - started.QuadPart) * 1000.0 / frequency.QuadPart;
        };
        context.cancelled = [&] {
            return isolation.cancel && WaitForSingleObject(isolation.cancel, 0) == WAIT_OBJECT_0;
        };
        status = Serve(channel, job, context);
        if (lines) *lines = std::move(context.lines);
        timedOut = watchdog.timedOut;
    }

    // Il worker attende la chiusura del canale: qui e' ancora vivo e misurabile.
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(worker.process, &counters, sizeof(counters))) {
        stats.peakCommit = counters.PeakPagefileUsage;
        stats.peakWorkingSet = counters.PeakWorkingSetSize;
    }
    CloseHandle(worker.write);
    worker.write = nullptr;
    CloseHandle(worker.read);
    worker.read = nullptr;
    if (WaitForSingleObject(worker.process, status == Status::Ok ? 5000 : 500) != WAIT_OBJECT_0) {
        worker.Kill();
        WaitForSingleObject(worker.process, 5000);
    }

    if (isolation.cancel && WaitForSingleObject(isolation.cancel, 0) == WAIT_OBJECT_0) return Status::Cancelled;
    if (status == Status::WorkerFailed) {
        DWORD code = 0;
        GetExitCodeProcess(worker.process, &code);
        if (timedOut) return Status::WorkerFailed;
        // Tempo di CPU esaurito: il Job termina il processo con STATUS_QUOTA_EXCEEDED.
        if (code == 0xC0000044 || code == ERROR_NOT_ENOUGH_QUOTA) return Status::LimitExceeded;
    }
    return status;
}

}  // namespace dz
