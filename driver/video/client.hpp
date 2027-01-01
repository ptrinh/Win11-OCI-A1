#pragma once
#include <stddef.h>
#include <vector>
#include "../common/video.hpp"

namespace pntvideo {
// Capability query: zero id/payload/dimensions/PTS, flags may contain only kAudio.
// The kernel must gate/forward it before advertising the replacement transform.
inline constexpr uint32_t kProbeOperation = 0;
bool call(Request& r);
bool available(uint32_t flags = 0);  // guest: bridge API support, not stream/profile support
bool platform_available();  // Android daemon: API >= 28 and required system symbols

inline bool start_code(const uint8_t* p, size_t n) {
    return n >= 3 && !p[0] && !p[1] && (p[2] == 1 || (n >= 4 && !p[2] && p[3] == 1));
}

inline bool append_unit(const uint8_t*& data, size_t& size, std::vector<uint8_t>& out, unsigned length) {
    if (length < 1 || length > 4 || size < length) return false;
    uint32_t bytes = 0;
    for (unsigned i = 0; i < length; ++i) bytes = (bytes << 8) | *data++;
    size -= length;
    if (!bytes || bytes > size || bytes > kCapacity - 4 || out.size() > kCapacity - 4 - bytes || (*data & 0x80)) return false;
    out.insert(out.end(), {0, 0, 0, 1});
    out.insert(out.end(), data, data + bytes);
    data += bytes;
    size -= bytes;
    return true;
}

// The MPEG sequence header can already have start codes, or be an AVC
// configuration record with a 16-bit size before each SPS and PPS.
inline bool avcc_header(const uint8_t* data, size_t size, std::vector<uint8_t>& out, unsigned& length) {
    out.clear();
    length = 0;
    if (!data || size > kCapacity) return false;
    if (start_code(data, size)) {
        out.assign(data, data + size);
        return true;
    }
    if (size < 7 || data[0] != 1) return false;
    const unsigned n = (data[4] & 3) + 1;
    data += 5;
    size -= 5;
    for (unsigned group = 0; group < 2; ++group) {
        if (!size) { out.clear(); return false; }
        unsigned count = *data++ & (group ? 255 : 31);
        --size;
        while (count--)
            if (!append_unit(data, size, out, 2)) { out.clear(); return false; }
    }
    length = n;
    return !out.empty();
}

inline bool annex_b(const uint8_t* data, size_t size, std::vector<uint8_t>& out, unsigned length) {
    out.clear();
    if (!data || !size || size > kCapacity || length > 4) return false;
    // A length of 256..511 also begins with 00 00 01. Prefer a complete
    // length-prefixed packet if the header declared that representation.
    const uint8_t* p = data;
    size_t left = size;
    if (length || !start_code(data, size)) {
        while (append_unit(p, left, out, length ? length : 4))
            if (!left) return true;
        out.clear();
    }
    if (!start_code(data, size) || size <= (data[2] ? 3u : 4u)) return false;
    out.assign(data, data + size);
    return true;
}
}  // namespace pntvideo
