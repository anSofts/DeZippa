#include "protocol.h"

#include <algorithm>

namespace dz::ipc {

bool PipeChannel::ReadSome(void* data, std::size_t size, DWORD& got) {
    if (blockedSince_ && !inMessage_) *blockedSince_ = GetTickCount64();
    const BOOL ok = ReadFile(in_, data, static_cast<DWORD>(size), &got, nullptr);
    if (blockedSince_ && !inMessage_) *blockedSince_ = 0;
    return ok && got != 0;
}

bool PipeChannel::Read(void* data, std::size_t size) {
    char* out = static_cast<char*>(data);
    while (size) {
        if (begin_ == end_) {
            DWORD got = 0;
            if (size >= incoming_.size()) {  // blocco grande: direttamente a destinazione
                if (!ReadSome(out, size, got)) return false;
                out += got;
                size -= got;
                continue;
            }
            if (!ReadSome(incoming_.data(), incoming_.size(), got)) return false;
            begin_ = 0;
            end_ = got;
        }
        const std::size_t n = std::min(size, end_ - begin_);
        std::memcpy(out, incoming_.data() + begin_, n);
        begin_ += n;
        out += n;
        size -= n;
    }
    return true;
}

bool PipeChannel::WriteAll(const char* data, std::size_t size) {
    while (size) {
        DWORD written = 0;
        if (blockedSince_) *blockedSince_ = GetTickCount64();
        const BOOL ok = WriteFile(out_, data, static_cast<DWORD>(size), &written, nullptr);
        if (blockedSince_) *blockedSince_ = 0;
        if (!ok || !written) return false;
        data += written;
        size -= written;
    }
    return true;
}

bool PipeChannel::Write(const void* data, std::size_t size) {
    const char* p = static_cast<const char*>(data);
    if (outgoing_.size() + size > outgoing_.capacity() && !Flush()) return false;
    if (size > outgoing_.capacity()) return WriteAll(p, size);
    outgoing_.insert(outgoing_.end(), p, p + size);
    return true;
}

bool PipeChannel::Flush() {
    const bool ok = WriteAll(outgoing_.data(), outgoing_.size());
    SecureZeroMemory(outgoing_.data(), outgoing_.size());  // puo' contenere la password
    outgoing_.clear();
    return ok;
}

bool Send(Channel& channel, Msg type, const void* data, std::size_t size) {
    const std::uint32_t header[2] = {static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(size)};
    return channel.Write(header, sizeof(header)) && (!size || channel.Write(data, size));
}

bool Receive(Channel& channel, Msg& type, std::vector<char>& data) {
    struct Waiting {
        Channel& channel;
        explicit Waiting(Channel& c) : channel(c) { channel.BeginMessage(); }
        ~Waiting() { channel.EndMessage(); }
    } waiting(channel);
    std::uint32_t header[2];
    if (!channel.Read(header, sizeof(header))) return false;
    type = static_cast<Msg>(header[0]);
    const bool known = (header[0] >= 1 && header[0] <= 3) || (header[0] >= 100 && header[0] <= 108);
    if (!known || header[1] > (type == Msg::Data ? kMaxData : kMaxControl)) return false;
    data.resize(header[1]);
    return !header[1] || channel.Read(data.data(), header[1]);
}

}  // namespace dz::ipc
