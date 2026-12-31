#include "detect.h"

#include <cstdint>
#include <cstring>

namespace dz {

bool LooksLikeTar(const unsigned char* block) {
    if (!block[0]) return false;
    std::uint64_t stored = 0, sum = 0;
    for (int i = 148; i < 156; ++i)
        if (block[i] >= '0' && block[i] <= '7') stored = stored * 8 + (block[i] - '0');
    for (int i = 0; i < 512; ++i) sum += (i >= 148 && i < 156) ? ' ' : block[i];
    return stored == sum;
}

Format DetectBytes(const unsigned char* head, std::size_t got) {
    auto starts = [&](const char* magic, std::size_t n) { return got >= n && std::memcmp(head, magic, n) == 0; };
    if (starts("PK\x03\x04", 4) || starts("PK\x05\x06", 4)) return Format::Zip;
    if (starts("7z\xBC\xAF\x27\x1C", 6)) return Format::SevenZip;
    if (starts("Rar!\x1A\x07\x01\x00", 8)) return Format::Rar5;
    if (starts("Rar!\x1A\x07\x00", 7)) return Format::Rar4;
    if (starts("\x1F\x8B", 2)) return Format::Gzip;
    if (starts("BZh", 3)) return Format::Bzip2;
    if (starts("\xFD" "7zXZ\x00", 6)) return Format::Xz;
    if (starts("\x28\xB5\x2F\xFD", 4)) return Format::Zstd;
    if (got >= 512 && LooksLikeTar(head)) return Format::Tar;
    return Format::Unknown;
}

}  // namespace dz
