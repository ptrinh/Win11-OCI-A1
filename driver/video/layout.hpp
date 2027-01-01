// CPU output layouts for the Media Foundation transform. The codec protocol
// remains tightly packed, top-down NV12 at the visible resolution.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace pntvideo::layout {

enum class Format { NV12, YV12, IYUV };

struct Layout {
    Format format = Format::NV12;
    uint32_t width = 0, height = 0;  // visible pixels, never scaled
    uint32_t storage_width = 0, storage_height = 0;
    int32_t stride = 0;
    uint32_t pitch = 0, chroma_pitch = 0;
    size_t y_bytes = 0, chroma_bytes = 0, bytes = 0;
    bool operator==(const Layout&) const = default;

    size_t row(size_t plane, uint32_t pitch_bytes, uint32_t rows, uint32_t y) const {
        return plane + size_t(stride < 0 ? rows - 1 - y : y) * pitch_bytes;
    }
    size_t y_row(uint32_t y) const { return row(0, pitch, storage_height, y); }
    size_t uv_row(uint32_t y) const { return row(y_bytes, chroma_pitch, storage_height / 2, y); }
    size_t u_row(uint32_t y) const {
        return row(y_bytes + (format == Format::YV12 ? chroma_bytes : 0), chroma_pitch, storage_height / 2, y);
    }
    size_t v_row(uint32_t y) const {
        return row(y_bytes + (format == Format::IYUV ? chroma_bytes : 0), chroma_pitch, storage_height / 2, y);
    }
};

inline bool make(Format format, uint32_t width, uint32_t height, int32_t stride, Layout& out,
                 size_t limit = std::numeric_limits<uint32_t>::max()) {
    out = {};
    if (format != Format::NV12 && format != Format::YV12 && format != Format::IYUV) return false;
    if (!width || !height || ((width | height) & 1)) return false;
    const uint64_t w = (uint64_t(width) + 15) & ~uint64_t(15);
    const uint64_t h = (uint64_t(height) + 15) & ~uint64_t(15);
    if (w > INT32_MAX || h > INT32_MAX) return false;
    const uint64_t pitch = stride ? uint64_t(stride < 0 ? -int64_t(stride) : int64_t(stride)) : w;
    if (pitch < w || pitch > INT32_MAX || (pitch & 15)) return false;
    const uint64_t chroma_pitch = format == Format::NV12 ? pitch : pitch / 2;
    const uint64_t y_bytes = pitch * h, chroma_bytes = chroma_pitch * (h / 2);
    const uint64_t bytes = y_bytes + chroma_bytes * (format == Format::NV12 ? 1 : 2);
    if (bytes > limit || bytes > std::numeric_limits<uint32_t>::max() ||
        bytes > std::numeric_limits<size_t>::max()) return false;
    out = {format, width, height, uint32_t(w), uint32_t(h), stride ? stride : int32_t(pitch),
           uint32_t(pitch), uint32_t(chroma_pitch), size_t(y_bytes), size_t(chroma_bytes), size_t(bytes)};
    return true;
}

inline bool convert_nv12(const uint8_t* src, size_t source_bytes, uint8_t* dst, size_t capacity, const Layout& out) {
    Layout checked;
    if (!src || !dst || !make(out.format, out.width, out.height, out.stride, checked, capacity) || checked != out) return false;
    const uint64_t pixels = uint64_t(out.width) * out.height, source_required = pixels + pixels / 2;
    if (source_required > source_bytes || source_required > std::numeric_limits<size_t>::max()) return false;
    // The destination is cleared before copying. Overlap would destroy unread source pixels.
    const auto from = reinterpret_cast<uintptr_t>(src), to = reinterpret_cast<uintptr_t>(dst);
    if (from <= to ? to - from < source_required : from - to < out.bytes) return false;
    std::memset(dst, 0, out.y_bytes);
    std::memset(dst + out.y_bytes, 128, out.bytes - out.y_bytes);
    for (uint32_t y = 0; y < out.height; ++y)
        std::memcpy(dst + out.y_row(y), src + size_t(y) * out.width, out.width);
    const uint8_t* uv = src + size_t(pixels);
    for (uint32_t y = 0; y < out.height / 2; ++y) {
        const uint8_t* row = uv + size_t(y) * out.width;
        if (out.format == Format::NV12) {
            std::memcpy(dst + out.uv_row(y), row, out.width);
        } else {
            uint8_t* u = dst + out.u_row(y);
            uint8_t* v = dst + out.v_row(y);
            for (uint32_t x = 0; x < out.width / 2; ++x) {
                u[x] = row[2 * x];
                v[x] = row[2 * x + 1];
            }
        }
    }
    return true;
}

}  // namespace pntvideo::layout
