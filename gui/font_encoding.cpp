#include "font_encoding.h"

#include <cstddef>

namespace {

// Big-endian numbers from the file, or 0 past its end: the file can hold anything.
unsigned read16(const std::string& d, std::size_t at) {
    if (at + 2 > d.size()) return 0;
    return static_cast<unsigned>(static_cast<unsigned char>(d[at])) << 8 | static_cast<unsigned char>(d[at + 1]);
}
std::size_t read32(const std::string& d, std::size_t at) {
    return static_cast<std::size_t>(read16(d, at)) << 16 | read16(d, at + 2);
}

} // namespace

void acceptOldEncodings(std::string& data) {
    constexpr unsigned UNICODE = 0, MAC = 1, WINDOWS = 3; // platforms
    constexpr unsigned SYMBOL = 0, BMP = 1, FULL = 10;    // Windows encodings
    const unsigned tables = read16(data, 4);
    std::size_t cmap = 0;
    for (unsigned i = 0; i < tables; ++i) {
        const std::size_t record = 12 + 16 * static_cast<std::size_t>(i);
        if (record + 16 > data.size()) return;
        if (data.compare(record, 4, "cmap") == 0) cmap = read32(data, record + 8);
    }
    if (cmap == 0 || cmap + 4 > data.size()) return;
    std::size_t symbol = 0;
    std::size_t mac = 0;
    const unsigned encodings = read16(data, cmap + 2);
    for (unsigned i = 0; i < encodings; ++i) {
        const std::size_t record = cmap + 4 + 8 * static_cast<std::size_t>(i);
        if (record + 8 > data.size()) return;
        const unsigned platform = read16(data, record);
        const unsigned encoding = read16(data, record + 2);
        if (platform == UNICODE || (platform == WINDOWS && (encoding == BMP || encoding == FULL))) return; // fine as it is
        if (platform == WINDOWS && encoding == SYMBOL) symbol = record;
        if (platform == MAC) mac = record;
    }
    const std::size_t use = symbol ? symbol : mac;
    if (use == 0) return;
    data[use] = 0;
    data[use + 1] = static_cast<char>(WINDOWS);
    data[use + 2] = 0;
    data[use + 3] = static_cast<char>(BMP);
}
