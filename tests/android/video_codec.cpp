// Standalone Android test. Link with driver/video/decoder.cpp and -lmediandk.
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <chrono>

#include "../../driver/common/video.hpp"

namespace pntvideo {
void handle(Request& r, uint8_t* data);
}

namespace {
using namespace pntvideo;

constexpr uint32_t kWidth = 320, kHeight = 180, kPixels = kWidth * kHeight;
uint8_t buffer[kPixels * 3 / 2];
static_assert(sizeof buffer <= kCapacity);

/* Generated locally, with no input files. The coded height is 192, cropped to 180.
ffmpeg -v error -f lavfi -i \
    'color=red:s=320x180:r=25:d=0.08[a];color=blue:s=320x180:r=25:d=0.08[b];[a][b]concat=n=2:v=1:a=0,format=yuv420p' \
    -c:v libx264 -profile:v main -threads 1 -qp 12 -g 2 -bf 0 \
    -x264-params ref=1:weightp=0:scenecut=0 -bsf:v filter_units=remove_types=6 -f h264 -
Split at NAL boundaries, normalize start codes to four bytes and store the
identical SPS/PPS and P slices once. Only Open supplies the parameter sets.
*/
constexpr uint8_t kConfig[] = {
    0x00, 0x00, 0x00, 0x01, 0x67, 0x4d, 0x40, 0x0c, 0xda, 0x05, 0x06, 0x7e, 0x7c, 0x04,
    0x40, 0x00, 0x00, 0x03, 0x00, 0x40, 0x00, 0x00, 0x0c, 0x83, 0xc5, 0x0a, 0xa8, 0x00,
    0x00, 0x00, 0x01, 0x68, 0xee, 0x03, 0xb2, 0xc8,
};
constexpr uint8_t kRedIdr[] = {
    0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x3a, 0xfe, 0xe3, 0xab, 0xf8, 0x14, 0xd1,
    0xaf, 0xa1, 0xcf, 0x77, 0xa4, 0x51, 0x37, 0xaf, 0xf4, 0x63, 0x4f, 0xcf, 0x14, 0x97,
    0x6c, 0xf2, 0x13, 0x37, 0x1c, 0xaf, 0xfe, 0x07, 0x7d, 0x35, 0x60, 0x00, 0x2c, 0x61,
    0x96, 0xf4, 0x29, 0xc6, 0x4c, 0x95, 0x46, 0xd0, 0x01, 0x2c, 0x00, 0x00, 0x12, 0xc0,
    0xcd, 0x86, 0x30, 0x9a, 0xa9, 0xc9, 0x3d, 0x6d, 0x81,
};
constexpr uint8_t kBlueIdr[] = {
    0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x82, 0x0e, 0xbf, 0xfe, 0xe3, 0xab, 0xf8, 0x14,
    0xd8, 0x50, 0x54, 0x74, 0x4c, 0xc5, 0x28, 0xfe, 0x85, 0xb4, 0x63, 0x4f, 0xcf, 0x14,
    0x97, 0x6c, 0xf2, 0x13, 0x37, 0x1c, 0xaf, 0xfe, 0x07, 0x7d, 0x35, 0x60, 0x00, 0x2c,
    0x61, 0x96, 0xf4, 0x29, 0xc6, 0x4c, 0x95, 0x46, 0xd0, 0x01, 0x2c, 0x00, 0x00, 0x12,
    0xc0, 0xcd, 0x86, 0x30, 0x9a, 0xa9, 0xc9, 0x3d, 0x6d, 0x81,
};
constexpr uint8_t kRepeat[] = {
    0x00, 0x00, 0x00, 0x01, 0x41, 0x9a, 0x23, 0x5f, 0xfe, 0x8c, 0xb0, 0x00, 0x0f, 0xb8,
};

struct Color {
    const char* name;
    int y, u, v;
};
constexpr Color kRed{"red", 81, 90, 240}, kBlue{"blue", 41, 240, 110};

struct Frame {
    const uint8_t* au;
    uint32_t bytes, sync;
    int64_t pts;
    Color color;
};

bool check_frame(const Request& r, const Frame& frame) {
    const Color& c = frame.color;
    printf("%s pts=%" PRId64 " %ux%u NV12 bytes=%u YUV=%d,%d,%d\n", c.name, r.pts,
           r.width, r.height, r.bytes, buffer[0], buffer[kPixels], buffer[kPixels + 1]);
    if (r.width != kWidth || r.height != kHeight || r.bytes != sizeof buffer || r.pts != frame.pts) {
        fprintf(stderr, "expected %ux%u NV12 bytes=%zu pts=%" PRId64 "\n",
                kWidth, kHeight, sizeof buffer, frame.pts);
        return false;
    }
    // Check the whole visible rectangle, including the last row and each UV pair.
    for (size_t i = 0; i < sizeof buffer; ++i) {
        int expected = i < kPixels ? c.y : (i % 2 ? c.v : c.u);
        int delta = buffer[i] - expected;
        if (delta < -4 || delta > 4) {
            fprintf(stderr, "%s NV12 byte %zu: got %d, expected %d +/- 4\n",
                    c.name, i, buffer[i], expected);
            return false;
        }
    }
    return true;
}

Request output(uint32_t id) {
    Request r;
    r.op = Output;
    r.id = id;
    r.bytes = sizeof buffer;
    memset(buffer, 0, sizeof buffer);  // An incomplete copy must not reuse the previous picture.
    handle(r, buffer);
    return r;
}

bool flush(uint32_t id) {
    Request r;
    r.op = Flush;
    r.id = id;
    handle(r, buffer);
    if (r.result != Ok) {
        fprintf(stderr, "Flush failed, result=%u\n", r.result);
        return false;
    }
    Request empty = output(id);
    if (empty.result != Again) {
        fprintf(stderr, "expected Again after Flush, result=%u pts=%" PRId64 "\n", empty.result, empty.pts);
        return false;
    }
    puts("Flush OK");
    return true;
}

template <size_t N>
bool segment(uint32_t id, const Frame (&frames)[N], bool discard = false) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    size_t sent = 0, received = 0;
    bool draining = false;
    while (Clock::now() < deadline) {
        if (!draining) {
            Request r;
            r.id = id;
            if (sent < N) {
                const Frame& frame = frames[sent];
                r.op = Input;
                r.bytes = frame.bytes;
                r.flags = frame.sync;
                r.pts = frame.pts;
                // Output overwrites the shared payload, including on an Input retry.
                memcpy(buffer, frame.au, frame.bytes);
            } else {
                r.op = Drain;
            }
            handle(r, buffer);
            if (r.result == Ok) {
                if (r.op == Input) {
                    ++sent;
                    if (sent == N) {
                        if (discard) return flush(id);
                        continue;  // Queue EOS before collecting the last frame.
                    }
                } else {
                    draining = true;
                }
            } else if (r.result != Again) {
                fprintf(stderr, "%s failed after %zu inputs, result=%u\n",
                        r.op == Input ? "Input" : "Drain", sent, r.result);
                return false;
            }
        }
        // On backpressure free an output slot before retrying the same AU or EOS.
        Request r = output(id);
        if (r.result == Again) {
            usleep(1000);
            continue;
        }
        if (r.result == End && draining && received == N) {
            printf("Drain OK, End after %zu frames\n", received);
            return true;
        }
        if (r.result != Ok || received >= sent) {
            fprintf(stderr, "unexpected Output result=%u sent=%zu received=%zu expected=%zu draining=%d\n",
                    r.result, sent, received, N, draining);
            return false;
        }
        if (!check_frame(r, frames[received])) return false;
        ++received;
    }
    fprintf(stderr, "timeout sent=%zu received=%zu draining=%d\n", sent, received, draining);
    return false;
}
}  // namespace

int main() {
    using namespace pntvideo;
    Request open;
    open.op = Open;
    open.width = kWidth;
    open.height = kHeight;
    open.bytes = sizeof kConfig;
    memcpy(buffer, kConfig, sizeof kConfig);
    handle(open, buffer);
    if (open.result != Ok || !open.id) {
        fprintf(stderr, "Open failed, result=%u id=%u\n", open.result, open.id);
        return 1;
    }

    constexpr Frame first[] = {
        {kRedIdr, sizeof kRedIdr, 1, 1000123, kRed},
        {kRepeat, sizeof kRepeat, 0, 1040123, kRed},
        {kBlueIdr, sizeof kBlueIdr, 1, 1080123, kBlue},
        {kRepeat, sizeof kRepeat, 0, 1120123, kBlue},
    };
    constexpr Frame pending[] = {{kRedIdr, sizeof kRedIdr, 1, 2000123, kRed}};
    constexpr Frame resumed[] = {
        {kBlueIdr, sizeof kBlueIdr, 1, 5000000123, kBlue},
        {kRepeat, sizeof kRepeat, 0, 5000040123, kBlue},
    };
    // Reset once after EOS and again with an uncollected red IDR. Reuse the same decoder.
    bool ok = segment(open.id, first) && flush(open.id) &&
              segment(open.id, pending, true) && segment(open.id, resumed);
    Request close;
    close.op = Close;
    close.id = open.id;
    handle(close, buffer);
    if (close.result != Ok) fprintf(stderr, "Close failed, result=%u\n", close.result);
    if (!ok || close.result != Ok) return 1;
    puts("PASS video_codec");
    return 0;
}
