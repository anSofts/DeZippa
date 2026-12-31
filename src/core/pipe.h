// Tubo a memoria limitata tra due decoder: il primo scrive (EntrySink), il secondo legge (ByteReader).
// Serve ai TAR compressi: nessun file temporaneo, memoria indipendente dalla dimensione.
#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <vector>

#include "types.h"

namespace dz {

class Pipe final : public EntrySink, public ByteReader {
public:
    Pipe(const Limits& limits, std::uint64_t inputBytes) : limits_(limits), input_(inputBytes), ring_(1 << 20) {}

    // Lato scrittura
    void AddInput(std::uint64_t bytes) override {
        std::lock_guard lock(mutex_);
        input_ += bytes;
    }
    Status Begin(const Entry& entry) override {
        return ++streams_ > 1 || entry.kind != EntryKind::File ? Status::Unsupported : Status::Ok;
    }
    Status Write(const void* data, std::size_t size) override {
        auto* p = static_cast<const char*>(data);
        std::unique_lock lock(mutex_);
        if ((total_ += size) > limits_.maxBytes) return Status::LimitExceeded;
        if (limits_.RatioExceeded(total_, input_)) return Status::RatioExceeded;
        while (size) {
            changed_.wait(lock, [&] { return count_ < ring_.size() || abandoned_; });
            if (abandoned_) return Status::Cancelled;
            const std::size_t tail = (head_ + count_) % ring_.size();
            const std::size_t n = std::min({size, ring_.size() - count_, ring_.size() - tail});
            std::memcpy(ring_.data() + tail, p, n);
            count_ += n;
            p += n;
            size -= n;
            changed_.notify_all();
        }
        return Status::Ok;
    }
    Status End() override { return Status::Ok; }
    void CloseWrite() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        changed_.notify_all();
    }

    // Lato lettura
    Status Read(void* data, std::size_t size, std::size_t& got) override {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [&] { return count_ || closed_; });
        got = std::min({size, count_, ring_.size() - head_});
        std::memcpy(data, ring_.data() + head_, got);
        head_ = (head_ + got) % ring_.size();
        count_ -= got;
        changed_.notify_all();
        return Status::Ok;
    }
    void Abandon() {
        std::lock_guard lock(mutex_);
        abandoned_ = true;
        changed_.notify_all();
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    Limits limits_;
    std::uint64_t input_, total_ = 0;
    std::vector<char> ring_;
    std::size_t head_ = 0, count_ = 0;
    int streams_ = 0;
    bool closed_ = false, abandoned_ = false;
};

}  // namespace dz
