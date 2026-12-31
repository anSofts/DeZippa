// Il lettore del protocollo riceve byte arbitrari, come da un worker compromesso.
// Oltre all'assenza di errori di memoria si verifica che al sink arrivino solo sequenze coerenti.
#include <windows.h>

#include <cstdlib>
#include <cstring>

#include "serve.h"

namespace {

class Bytes final : public dz::ipc::Channel {
public:
    Bytes(const std::uint8_t* data, std::size_t size) : data_(data), left_(size) {}
    bool Read(void* out, std::size_t size) override {
        if (size > left_) return false;
        std::memcpy(out, data_, size);
        data_ += size;
        left_ -= size;
        return true;
    }
    bool Write(const void*, std::size_t) override { return true; }

private:
    const std::uint8_t* data_;
    std::size_t left_;
};

class Strict final : public dz::EntrySink {
public:
    dz::Status Expect(std::uint64_t) override {
        if (expected_ || entries_) std::abort();
        expected_ = true;
        return dz::Status::Ok;
    }
    dz::Status Begin(const dz::Entry& entry) override {
        if (open_ || entry.path.size() > dz::ipc::kMaxText) std::abort();
        open_ = true;
        file_ = entry.kind == dz::EntryKind::File;
        ++entries_;
        return dz::Status::Ok;
    }
    dz::Status Write(const void*, std::size_t size) override {
        if (!open_ || !file_ || !size || size > dz::ipc::kMaxData) std::abort();
        return dz::Status::Ok;
    }
    dz::Status End() override {
        if (!open_) std::abort();
        open_ = false;
        return dz::Status::Ok;
    }

private:
    bool open_ = false, file_ = false, expected_ = false;
    std::uint64_t entries_ = 0;
};

class Secret final : public dz::PasswordProvider {
    std::optional<std::wstring> Password() override { return L"segreta"; }
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Bytes channel(data, size);
    Strict sink;
    Secret secret;
    dz::JobInfo job;
    job.limits.maxEntries = 100;
    job.name = L"a.zip";
    dz::ServeContext context{sink};
    context.passwords = &secret;
    context.volume = [](const std::wstring& name, std::uint64_t& handle, std::uint64_t& size_) {
        handle = 4;
        size_ = name.size();
        return name.size() % 2 == 0;
    };
    dz::Serve(channel, job, context);
    return 0;
}
