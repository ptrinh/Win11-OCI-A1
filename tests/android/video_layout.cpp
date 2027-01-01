// Pure CPU regression source; no codec, Windows runtime or device is required.
#include "../../driver/video/layout.hpp"
#include <algorithm>
#include <cassert>
#include <vector>

using namespace pntvideo::layout;

static void padded_frame(Format format, int32_t stride) {
    constexpr uint32_t width = 18, height = 18;
    Layout out;
    assert(make(format, width, height, stride, out));
    assert(out.storage_width == 32 && out.storage_height == 32);
    assert(out.pitch == uint32_t(stride < 0 ? -int64_t(stride) : stride));
    assert(out.bytes == size_t(out.pitch) * 32 * 3 / 2);
    std::vector<uint8_t> src(width * height * 3 / 2);
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) src[y * width + x] = uint8_t(1 + y * 7 + x);
    for (uint32_t y = 0; y < height / 2; ++y)
        for (uint32_t x = 0; x < width / 2; ++x) {
            src[width * height + y * width + 2 * x] = uint8_t(10 + y * 3 + x);
            src[width * height + y * width + 2 * x + 1] = uint8_t(150 + y * 3 + x);
        }
    const auto original = src;
    std::vector<uint8_t> allocation(out.bytes + 32, 0xcd), expected(out.bytes, 128);
    std::fill(expected.begin(), expected.begin() + out.y_bytes, 0);
    for (uint32_t y = 0; y < height; ++y) {
        size_t row = size_t(stride < 0 ? 31 - y : y) * out.pitch;
        for (uint32_t x = 0; x < width; ++x) expected[row + x] = src[y * width + x];
    }
    for (uint32_t y = 0; y < height / 2; ++y) {
        size_t row = size_t(stride < 0 ? 15 - y : y);
        for (uint32_t x = 0; x < width / 2; ++x) {
            auto u = src[width * height + y * width + 2 * x];
            auto v = src[width * height + y * width + 2 * x + 1];
            if (format == Format::NV12) {
                expected[out.y_bytes + row * out.pitch + 2 * x] = u;
                expected[out.y_bytes + row * out.pitch + 2 * x + 1] = v;
            } else {
                size_t first = out.y_bytes + row * (out.pitch / 2) + x;
                size_t second = first + out.y_bytes / 4;
                expected[first] = format == Format::YV12 ? v : u;
                expected[second] = format == Format::YV12 ? u : v;
            }
        }
    }
    assert(convert_nv12(src.data(), src.size(), allocation.data() + 16, out.bytes, out));
    assert(src == original);
    assert(std::equal(expected.begin(), expected.end(), allocation.begin() + 16));
    for (size_t i = 0; i < 16; ++i) assert(allocation[i] == 0xcd && allocation[out.bytes + 16 + i] == 0xcd);

    const auto saved = allocation;
    assert(!convert_nv12(src.data(), src.size() - 1, allocation.data() + 16, out.bytes, out));
    assert(!convert_nv12(src.data(), src.size(), allocation.data() + 16, out.bytes - 1, out));
    assert(!convert_nv12(nullptr, src.size(), allocation.data() + 16, out.bytes, out));
    assert(!convert_nv12(src.data(), src.size(), nullptr, out.bytes, out));
    assert(allocation == saved);
}

int main() {
    for (auto format : {Format::NV12, Format::YV12, Format::IYUV})
        for (int32_t stride : {32, -32, 64, -64}) padded_frame(format, stride);
    Layout out;
    assert(!make(Format::NV12, 0, 16, 0, out));
    assert(!make(Format::NV12, 17, 16, 0, out));
    assert(!make(Format::IYUV, 16, 17, 0, out));
    assert(!make(Format::YV12, 18, 18, 16, out));
    assert(!make(Format::YV12, 18, 18, -16, out));
    assert(!make(Format::NV12, 18, 18, 33, out));
    assert(!make(Format::NV12, 16, 16, INT32_MIN, out));
    assert(!make(Format::NV12, UINT32_MAX, 16, 0, out));
    assert(!make(Format::NV12, 16, UINT32_MAX, 0, out));
    assert(!make(Format::NV12, 18, 18, 32, out, 1535));
    assert(!make(Format(99), 16, 16, 0, out));
    assert(make(Format::NV12, 16, 16, 0, out));
    assert(out.bytes == 384 && out.storage_width == 16 && out.storage_height == 16);
    std::vector<uint8_t> src(out.bytes, 0x31), dst(out.bytes, 0x81);
    assert(!convert_nv12(src.data(), src.size(), src.data(), src.size(), out));
    assert(!convert_nv12(src.data(), src.size(), src.data() + 1, src.size(), out));
    assert(convert_nv12(src.data(), src.size(), dst.data(), dst.size(), out));
    assert(src == dst);
    out.bytes -= 1;
    assert(!convert_nv12(src.data(), src.size(), dst.data(), dst.size(), out));
}
