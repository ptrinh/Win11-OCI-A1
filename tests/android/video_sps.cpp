// Standalone Annex B SPS fixtures. No decoder or Android runtime required.
#include <cassert>
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include "../../driver/video/sps.hpp"

using Bytes = std::vector<uint8_t>;

static void expect_size(const Bytes& data, uint32_t w, uint32_t h) {
    uint32_t width = 0, height = 0;
    assert(pntvideo::sps_size(data.data(), data.size(), width, height));
    assert(width == w && height == h);
}

static void reject(const uint8_t* data, size_t size) {
    uint32_t width = 123, height = 456;
    assert(!pntvideo::sps_size(data, size, width, height));
    assert(width == 123 && height == 456);
}

int main() {
    // AUD, baseline SPS (1920x1088, bottom crop of four 4:2:0 units), PPS.
    expect_size({0, 0, 0, 1, 0x09, 0xf0, 0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4,
                 0x03, 0xc0, 0x11, 0x3f, 0x2a, 0, 0, 0, 1, 0x68, 0xce, 0x3c, 0x80}, 1920, 1080);
    // POC type 1, with an emulation prevention byte inside a signed offset.
    expect_size({0, 0, 0, 1, 0x67, 0x42, 0, 0x28, 0xa4, 0, 0, 3, 2, 0, 0, 6,
                 0x80, 0xa0, 0x3d, 0x90}, 640, 480);
    // Interlaced 720x576, crop offsets (1, 2, 1, 2) in 2x4 units.
    expect_size({0, 0, 1, 0x67, 0x4d, 0, 0x28, 0xf4, 0x05, 0xa1, 0x23, 0x4d, 0x34}, 714, 564);
    // High profile, explicit 4x4 scaling list and default 8x8 list (delta -8).
    const Bytes high{0, 0, 0, 1, 0x67, 0x64, 0, 0x28, 0xad, 0xa7, 0xff, 0xf8,
                     0x21, 0x17, 0x40, 0x28, 0x02, 0xdc, 0x80};
    expect_size(high, 1280, 720);
    // x264 High 4:2:2 with VUI timing, HRD and escaped 00 00 03 03.
    const Bytes vui{0, 0, 0, 1, 0x67, 0x7a, 0, 0x1e, 0xbc, 0xd9, 0x40, 0xa0, 0x2f, 0xea,
                    0x2b, 1, 0x10, 0, 0, 3, 0, 0x10, 0, 0, 3, 3, 0x26, 6, 0, 0x0f, 0x42,
                    0x40, 1, 0xe8, 0x4a, 0x6c, 0x30, 7, 0x8b, 0x16, 0xcb};
    expect_size(vui, 638, 359);
    Bytes stream{0, 0, 1, 0x67, 0x64};  // Truncated first SPS, followed by a complete one.
    stream.insert(stream.end(), high.begin(), high.end());
    expect_size(stream, 1280, 720);
    reject(nullptr, 1);
    reject(high.data() + 4, high.size() - 4);  // Missing start code.
    for (const auto* fixture : {&high, &vui})
        for (size_t n = 0; n < fixture->size(); ++n) reject(fixture->data(), n);
    for (const Bytes& bad : {
             Bytes{0, 0, 1, 0x68, 0xce, 0x3c, 0x80},  // PPS only.
             // The crop offsets must not consume bytes from the next NAL unit.
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0x03, 0xc0, 0x11, 0x3f, 0, 0, 1, 0x68, 0x80},
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0xf9, 0x4b, 0xa0},  // Zero width.
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0xff, 0x14, 0x80},  // Crop exceeds height.
             // Width in macroblocks minus one = 2^28, left crop = 2^31, then an overlong ue(v).
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0, 0, 3, 0, 8, 0, 0, 3, 0, 0xf2},
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0xf8, 0, 0, 3, 0, 8, 0, 0, 3, 0, 0x1e, 0x80},
             Bytes{0, 0, 1, 0x67, 0x42, 0, 0x28, 0xf4, 0xf8, 0, 0, 3, 0, 4, 0, 0, 3, 0, 7, 0xa0},
         })
        reject(bad.data(), bad.size());
}
