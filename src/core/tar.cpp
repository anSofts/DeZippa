#include "tar.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

namespace dz {
namespace {

constexpr std::size_t kMaxMeta = 1 << 20;

bool Octal(const unsigned char* field, std::size_t len, std::uint64_t& out) {
    out = 0;
    if (field[0] & 0x80) {  // base-256 (GNU); i negativi non sono ammessi
        if (field[0] != 0x80) return false;
        for (std::size_t i = 1; i < len; ++i) {
            if (out >> 55) return false;
            out = (out << 8) | field[i];
        }
        return true;
    }
    std::size_t i = 0;
    while (i < len && field[i] == ' ') ++i;
    for (; i < len && field[i] && field[i] != ' '; ++i) {
        if (field[i] < '0' || field[i] > '7' || (out >> 60)) return false;
        out = out * 8 + (field[i] - '0');
    }
    return true;
}

std::string Field(const unsigned char* p, std::size_t len) {
    return std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), len));
}

bool Wide(const std::string& utf8, std::wstring& out) {
    out.clear();
    if (utf8.empty()) return true;
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    const UINT page = n ? CP_UTF8 : CP_OEMCP;  // nomi non UTF-8: code page OEM
    const DWORD flags = n ? MB_ERR_INVALID_CHARS : 0;
    const int m = MultiByteToWideChar(page, flags, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (!m) return false;
    out.resize(m);
    return MultiByteToWideChar(page, flags, utf8.data(), static_cast<int>(utf8.size()), out.data(), m) == m;
}

}  // namespace

bool TarParser::LooksLikeHeader(const unsigned char* block) {
    std::uint64_t stored = 0;
    if (!block[0] || !Octal(block + 148, 8, stored)) return false;
    std::uint64_t unsignedSum = 0;
    std::int64_t signedSum = 0;
    for (int i = 0; i < 512; ++i) {
        const unsigned char c = (i >= 148 && i < 156) ? ' ' : block[i];
        unsignedSum += c;
        signedSum += static_cast<signed char>(c);
    }
    return stored == unsignedSum || static_cast<std::int64_t>(stored) == signedSum;
}

Status TarParser::Feed(const void* data, std::size_t size) {
    auto* p = static_cast<const unsigned char*>(data);
    while (size) {
        std::size_t used = 0;
        switch (state_) {
            case State::Done: return Status::Ok;
            case State::Header: {
                used = std::min(size, sizeof(block_) - filled_);
                std::memcpy(block_ + filled_, p, used);
                filled_ += used;
                if (filled_ == sizeof(block_)) {
                    filled_ = 0;
                    const Status s = Header();
                    if (s != Status::Ok) return s;
                }
                break;
            }
            case State::Data: {
                used = static_cast<std::size_t>(std::min<std::uint64_t>(size, remaining_));
                Status s = sink_.Write(p, used);
                if (s != Status::Ok) return s;
                if (!(remaining_ -= used)) {
                    s = sink_.End();
                    if (s != Status::Ok) return s;
                    state_ = State::Skip;
                    remaining_ = padding_;
                    if (!remaining_) state_ = State::Header;
                }
                break;
            }
            case State::Meta: {
                used = static_cast<std::size_t>(std::min<std::uint64_t>(size, remaining_));
                meta_.append(reinterpret_cast<const char*>(p), used);
                if (!(remaining_ -= used)) {
                    const Status s = Meta();
                    if (s != Status::Ok) return s;
                    remaining_ = padding_;
                    state_ = remaining_ ? State::Skip : State::Header;
                }
                break;
            }
            case State::Skip: {
                used = static_cast<std::size_t>(std::min<std::uint64_t>(size, remaining_));
                if (!(remaining_ -= used)) state_ = State::Header;
                break;
            }
        }
        p += used;
        size -= used;
    }
    return Status::Ok;
}

Status TarParser::Header() {
    if (std::all_of(std::begin(block_), std::end(block_), [](unsigned char c) { return !c; })) {
        state_ = State::Done;  // blocco di fine archivio
        return Status::Ok;
    }
    std::uint64_t size = 0, mtime = 0;
    if (!LooksLikeHeader(block_) || !Octal(block_ + 124, 12, size)) return Status::Corrupt;
    Octal(block_ + 136, 12, mtime);
    if (++entries_ > limits_.maxEntries) return Status::LimitExceeded;
    const char type = static_cast<char>(block_[156]);

    if (type == 'x' || type == 'g' || type == 'L' || type == 'K') {
        if (size > kMaxMeta) return Status::LimitExceeded;
        metaType_ = type;
        meta_.clear();
        remaining_ = size;
        padding_ = (512 - size % 512) % 512;
        state_ = size ? State::Meta : State::Header;
        return Status::Ok;
    }
    if (type == 'S') return Status::Unsupported;

    if (hasPaxSize_) size = paxSize_;
    std::string name = !paxPath_.empty() ? paxPath_ : longName_;
    if (name.empty()) {
        name = Field(block_, 100);
        if (std::memcmp(block_ + 257, "ustar\0", 6) == 0) {
            const std::string prefix = Field(block_ + 345, 155);
            if (!prefix.empty()) name = prefix + "/" + name;
        }
    }
    paxPath_.clear();
    longName_.clear();
    hasPaxSize_ = false;

    Entry entry;
    if (!Wide(name, entry.path)) return Status::Corrupt;
    if (type == '5' || (!name.empty() && name.back() == '/')) entry.kind = EntryKind::Directory;
    else if (type == '0' || type == 0 || type == '7') entry.kind = EntryKind::File;
    else entry.kind = EntryKind::Link;  // link, device, FIFO: non vengono creati
    if (mtime < (1ull << 40)) entry.mtime = (mtime + 11644473600ull) * 10000000ull;

    const bool hasData = entry.kind == EntryKind::File;
    if (entry.kind == EntryKind::Directory || type == '1' || type == '2') size = 0;
    entry.size = size;
    if (size > limits_.maxBytes) return Status::LimitExceeded;

    // La voce "./" prodotta da molti tar indica la radice: nulla da creare.
    const bool root = entry.path == L"./" || entry.path == L".";
    if (!root) {
        const Status s = sink_.Begin(entry);
        if (s != Status::Ok) return s;
    }
    padding_ = (512 - size % 512) % 512;
    remaining_ = size;
    if (hasData && size) {
        state_ = State::Data;
        return Status::Ok;
    }
    if (!root) {
        const Status s = sink_.End();
        if (s != Status::Ok) return s;
    }
    remaining_ = size + padding_;
    state_ = remaining_ ? State::Skip : State::Header;
    return Status::Ok;
}

Status TarParser::Meta() {
    if (metaType_ == 'L') longName_ = meta_.substr(0, meta_.find('\0'));
    if (metaType_ != 'x') return Status::Ok;  // 'K' (link) e 'g' ignorati: i link non si creano
    std::size_t at = 0;
    while (at < meta_.size() && meta_[at]) {
        std::size_t i = at, length = 0;
        while (i < meta_.size() && meta_[i] >= '0' && meta_[i] <= '9' && length <= kMaxMeta)
            length = length * 10 + (meta_[i++] - '0');
        if (i >= meta_.size() || meta_[i] != ' ' || length > meta_.size() - at || at + length <= i + 1 ||
            meta_[at + length - 1] != '\n')
            return Status::Corrupt;
        const std::string record = meta_.substr(i + 1, at + length - i - 2);
        const auto eq = record.find('=');
        if (eq == std::string::npos) return Status::Corrupt;
        const std::string key = record.substr(0, eq), value = record.substr(eq + 1);
        if (key == "path") {
            if (value.find('\0') != std::string::npos) return Status::Corrupt;
            paxPath_ = value;
        } else if (key == "size") {
            paxSize_ = 0;
            for (char c : value) {
                if (c < '0' || c > '9' || paxSize_ > limits_.maxBytes) return Status::Corrupt;
                paxSize_ = paxSize_ * 10 + (c - '0');
            }
            hasPaxSize_ = true;
        } else if (key.rfind("GNU.sparse", 0) == 0) {
            return Status::Unsupported;
        }
        at += length;
    }
    return Status::Ok;
}

Status TarParser::Finish() {
    // Valido solo al confine di un'intestazione (con o senza blocco finale).
    if (state_ == State::Done || (state_ == State::Header && !filled_ && entries_)) return Status::Ok;
    return Status::Corrupt;
}

}  // namespace dz
