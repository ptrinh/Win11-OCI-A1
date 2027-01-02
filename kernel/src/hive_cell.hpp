#pragma once

#include <cstdint>
#include <cstring>

namespace pn {

// A referenced hive cell must be allocated (negative size, including the size field).
// The size is stored as little-endian int32. All supported hosts are little-endian;
// use unsigned arithmetic so a malformed INT32_MIN cannot overflow.
// This checks the cell's local extent, not whether it is a cell boundary in its bin.
inline const uint8_t* hive_cell(const uint8_t* base, uint64_t size, uint32_t off, uint32_t* len = nullptr) {
    constexpr uint64_t kBase = 0x1000;
    const uint64_t at = kBase + off;
    if (off == 0xFFFFFFFF || off < 0x20 || (off & 7) || at + 4 > size) return nullptr;
    uint32_t raw;
    std::memcpy(&raw, base + at, sizeof raw);
    if (raw <= 0x80000000u) return nullptr;  // free, zero, or INT32_MIN
    const uint32_t n = 0u - raw;
    if (n < 8 || (n & 7) || n > size - at) return nullptr;
    if (len) *len = n - 4;
    return base + at + 4;
}

}  // namespace pn
