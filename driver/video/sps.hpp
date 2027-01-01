#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pntvideo {
namespace sps_detail {
// Read one NAL payload without copying it. Zero runs count encoded bytes,
// so 00 00 03 03 yields a literal 03 after removing the escape.
struct Bits {
    const uint8_t* p;
    const uint8_t* end;
    unsigned zeros = 0, byte = 0, left = 0;
    bool ok = true;

    uint32_t read(unsigned count = 1) {
        uint32_t value = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (!left) {
                if (!ok || p == end) return fail();
                byte = *p++;
                if (zeros == 2 && byte <= 3) {
                    if (byte != 3 || p == end || *p > 3) return fail();
                    byte = *p++;
                    zeros = 0;
                }
                zeros = byte ? 0 : zeros + 1;
                left = 8;
            }
            value = (value << 1) | ((byte >> --left) & 1);
        }
        return value;
    }

    uint32_t fail() {
        ok = false;
        return 0;
    }

    uint32_t ue() {
        unsigned n = 0;
        while (!read())
            if (!ok || ++n > 31) return fail();
        return ((1u << n) - 1) + read(n);
    }

    bool finished() {
        return read() == 1 && read(left) == 0 && ok && p == end;
    }
};

inline bool scaling_lists(Bits& b, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (!b.read()) continue;
        int scale = 8;
        for (unsigned j = 0; scale && j < (i < 6 ? 16u : 64u); ++j) {
            const uint32_t code = b.ue();
            if (!b.ok || code > 256 || code == 255) return false;  // delta_scale in [-128, 127]
            const int delta = (code & 1) ? int(code / 2 + 1) : -int(code / 2);
            scale = (scale + delta + 256) % 256;
        }
    }
    return b.ok;
}

// Consume optional VUI syntax so a truncated SPS cannot borrow its stop bit
// for a crop offset or flag. Aspect ratio does not change the sample count.
inline bool skip_vui(Bits& b) {
    if (b.read() && b.read(8) == 255) b.read(32);
    if (b.read()) b.read();
    if (b.read()) {
        b.read(4);
        if (b.read()) b.read(24);
    }
    if (b.read()) {
        b.ue();
        b.ue();
    }
    if (b.read()) {
        b.read(32);
        b.read(32);
        b.read();
    }
    bool hrd = false;
    for (unsigned i = 0; i < 2; ++i) {  // NAL and VCL HRD parameters
        if (!b.read()) continue;
        hrd = true;
        const uint32_t last = b.ue();
        if (!b.ok || last > 31) return false;
        b.read(8);
        for (unsigned j = 0; j <= last; ++j) {
            b.ue();
            b.ue();
            b.read();
        }
        b.read(20);
    }
    if (hrd) b.read();
    b.read();  // pic_struct_present_flag
    if (b.read()) {
        b.read();
        for (unsigned i = 0; i < 6; ++i) b.ue();
    }
    return b.ok;
}

inline bool parse(Bits b, uint32_t& width, uint32_t& height) {
    const unsigned profile = b.read(8);
    if (b.read(8) & 3) return false;  // reserved_zero_2bits
    b.read(8);  // level_idc
    if (b.ue() > 31) return false;
    unsigned chroma = 1;
    switch (profile) {
    case 66: case 77: case 88:
        break;
    case 44: case 83: case 86: case 100: case 110: case 118: case 122:
    case 128: case 134: case 135: case 138: case 139: case 144: case 244:
        chroma = b.ue();
        if (chroma > 3) return false;
        if (chroma == 3) b.read();  // separate planes and 4:4:4 have identical crop units
        if (b.ue() > 6 || b.ue() > 6) return false;
        b.read();  // qpprime_y_zero_transform_bypass_flag
        if (b.read() && !scaling_lists(b, chroma == 3 ? 12 : 8)) return false;
        break;
    default:
        return false;
    }
    if (b.ue() > 12) return false;  // log2_max_frame_num_minus4
    const uint32_t poc = b.ue();
    if (poc == 0) {
        if (b.ue() > 12) return false;
    } else if (poc == 1) {
        b.read();
        b.ue();  // Signed offsets use the same code lengths as unsigned values.
        b.ue();
        const uint32_t cycle = b.ue();
        if (!b.ok || cycle > 255) return false;
        for (unsigned i = 0; i < cycle; ++i) b.ue();
    } else if (poc != 2) return false;
    if (!b.ok || b.ue() > 16) return false;  // max_num_ref_frames
    b.read();
    const uint64_t cols = uint64_t(b.ue()) + 1;
    const uint64_t rows = uint64_t(b.ue()) + 1;
    const unsigned frame_factor = 2 - b.read();  // frame_mbs_only_flag
    // Annex A, largest MaxFS across AVC levels. Bound both factors before multiplying.
    constexpr unsigned max_fs = 139264;
    if (!b.ok || cols > max_fs || rows > max_fs || cols * rows * frame_factor > max_fs) return false;
    if (frame_factor == 2) b.read();
    b.read();  // direct_8x8_inference_flag
    uint64_t crop_x = 0, crop_y = 0;
    if (b.read()) {
        crop_x = b.ue();
        crop_x += b.ue();
        crop_y = b.ue();
        crop_y += b.ue();
        crop_x *= (chroma == 1 || chroma == 2) ? 2 : 1;
        crop_y *= (chroma == 1 ? 2 : 1) * frame_factor;
    }
    if (b.read() && !skip_vui(b)) return false;
    if (!b.finished() || crop_x >= cols * 16 || crop_y >= rows * 16 * frame_factor) return false;
    width = uint32_t(cols * 16 - crop_x);
    height = uint32_t(rows * 16 * frame_factor - crop_y);
    return true;
}
}  // namespace sps_detail

// Return the first complete Annex B SPS's visible dimensions in luma samples.
// Leave both outputs unchanged if no usable SPS is present.
inline bool sps_size(const uint8_t* data, size_t size, uint32_t& width, uint32_t& height) {
    if (!data || size < 4 || size > PTRDIFF_MAX) return false;
    const uint8_t* end = data + size;
    const uint8_t* nal = nullptr;
    for (const uint8_t* p = data; ; ) {
        // The three-byte prefix also matches the end of a four-byte start code.
        while (end - p >= 3 && (p[0] || p[1] || p[2] != 1)) ++p;
        const bool last = end - p < 3;
        const uint8_t* limit = last ? end : p;
        // SPS has type 7, forbidden_zero_bit clear and nonzero nal_ref_idc.
        if (nal && nal < limit && (*nal & 0x9f) == 7 && (*nal & 0x60)) {
            while (limit > nal + 1 && !limit[-1]) --limit;
            if (sps_detail::parse({nal + 1, limit}, width, height)) return true;
        }
        if (last) return false;
        p += 3;
        nal = p;
    }
}
}  // namespace pntvideo
