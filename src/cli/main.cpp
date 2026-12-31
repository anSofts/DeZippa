// CLI del prototipo. La password, se serve, si legge da stdin: mai dalla riga di comando.
#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <string>

#include "engine.h"
#include "sevenzip.h"

namespace {

std::string Utf8(const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

class StdinPassword final : public dz::PasswordProvider {
public:
    explicit StdinPassword(bool enabled) {
        if (!enabled) return;
        char line[512]{};
        if (!std::fgets(line, sizeof(line), stdin)) return;
        std::string text(line);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        value_.emplace(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), value_->data(), n);
        SecureZeroMemory(line, sizeof(line));
        SecureZeroMemory(text.data(), text.size());
    }
    ~StdinPassword() override {
        if (value_) SecureZeroMemory(value_->data(), value_->size() * sizeof(wchar_t));
    }
    std::optional<std::wstring> Password() override { return value_; }

private:
    std::optional<std::wstring> value_;
};

const char* Name(dz::Status s) {
    static const char* names[] = {"ok", "cancelled", "unsupported", "password-required",
                                  "wrong-password-or-corrupt", "corrupt", "missing-volume", "unsafe-entry",
                                  "limit-exceeded", "io-error"};
    return names[static_cast<int>(s)];
}

// Tetto reale alla memoria del processo, qualunque sia il decoder.
bool CapMemory(SIZE_T bytes) {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    info.ProcessMemoryLimit = bytes;
    return SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) &&
           AssignProcessToJobObject(job, GetCurrentProcess());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    wchar_t module[32768];
    GetModuleFileNameW(nullptr, module, 32768);
    std::wstring folder(module);
    folder.resize(folder.find_last_of(L'\\') + 1);

    std::wstring archive;
    bool password = false;
    dz::Limits limits;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--password-stdin") password = true;
        else if (a == L"--max-bytes" && i + 1 < argc) limits.maxBytes = _wcstoui64(argv[++i], nullptr, 10);
        else if (a == L"--max-memory" && i + 1 < argc) {
            if (!CapMemory(static_cast<SIZE_T>(_wcstoui64(argv[++i], nullptr, 10)))) return 71;
        } else if (a == L"--describe" && i + 1 < argc) {
            for (const auto& line : dz::DescribeSevenZip(folder + argv[++i])) std::printf("%s\n", Utf8(line).c_str());
            return 0;
        } else archive = a;
    }
    if (archive.empty()) {
        std::fprintf(stderr, "uso: dzproto [--password-stdin] [--max-bytes N] [--max-memory N] ARCHIVIO | --describe DLL\n");
        return 64;
    }
    wchar_t full[32768];
    if (!GetFullPathNameW(archive.c_str(), 32768, full, nullptr)) return 66;

    const auto main7z = dz::LoadSevenZip(folder + L"7z.dll");
    dz::DecoderSet decoders;
    if (main7z) decoders.UseForAll(*main7z);  // un decoder proprio sostituisce un formato con Use()
    StdinPassword provider(password);
    const dz::Outcome outcome = dz::Extract(full, decoders, &provider, limits);
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
        std::printf("peak-memory %llu\n", static_cast<unsigned long long>(memory.PeakPagefileUsage));

    for (const auto& w : outcome.warnings) std::printf("warning %s\n", Utf8(w).c_str());
    std::printf("status %s\n", Name(outcome.status));
    if (outcome.status == dz::Status::Ok) std::printf("output %s\n", Utf8(outcome.output).c_str());
    return static_cast<int>(outcome.status);
}
