// Standalone Android test. Link with driver/video/decoder.cpp, -lmediandk and -ldl.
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

/* Generated locally from silence, with no input files.
ffmpeg -v error -f lavfi -i 'anullsrc=r=48000:cl=stereo' -frames:a 6 \
    -c:a aac -profile:a aac_low -flags:a +bitexact -b:a 128k \
    -movflags empty_moov+frag_keyframe -f mp4 - | \
    ffprobe -v error -show_entries stream=profile,sample_rate,channels,extradata:packet=pts,size,data -show_data -
Open gets the MP4 AudioSpecificConfig. All raw access units are identical.
*/
constexpr uint8_t kConfig[] = {0x11, 0x90, 0x56, 0xe5, 0x00};
constexpr uint8_t kSilence[] = {0x21, 0x10, 0x04, 0x60, 0x8c, 0x1c};
constexpr uint32_t kRate = 48000, kChannels = 2, kSamplesPerAu = 1024;
constexpr uint32_t kFrameBytes = kChannels * sizeof(int16_t);
constexpr uint32_t kFirstPackets = 4;
uint8_t buffer[kFirstPackets * kSamplesPerAu * kFrameBytes];
static_assert(sizeof buffer <= kCapacity);

Request request(Operation op, uint32_t id = 0) {
    Request r;
    r.op = op;
    r.id = id;
    r.flags = kAudio;
    return r;
}

// Convert the cumulative sample count to avoid rounding every AU to 21333 us.
int64_t pts(int64_t start, uint32_t samples) {
    return start + int64_t(samples) * 1000000 / kRate;
}

Request output(uint32_t id) {
    Request r = request(Output, id);
    r.bytes = sizeof buffer;
    memset(buffer, 0xa5, sizeof buffer);  // Missing or partial writes must fail the silence check.
    handle(r, buffer);
    return r;
}

bool check_pcm(const Request& r, int64_t expectedPts, uint32_t available) {
    printf("PCM16 pts=%" PRId64 " rate=%u channels=%u bytes=%u\n", r.pts, r.width, r.height, r.bytes);
    if (r.width != kRate || r.height != kChannels || r.pts != expectedPts ||
        !r.bytes || r.bytes > sizeof buffer || r.bytes % kFrameBytes || r.bytes / kFrameBytes > available) {
        fprintf(stderr, "expected %u Hz stereo PCM16 pts=%" PRId64 " available frames=%u\n",
                kRate, expectedPts, available);
        return false;
    }
    for (uint32_t i = 0; i < r.bytes; ++i) {
        if (buffer[i]) {
            fprintf(stderr, "expected silence at byte %u, got %#x\n", i, unsigned(buffer[i]));
            return false;
        }
    }
    return true;
}

bool flush(uint32_t id) {
    Request r = request(Flush, id);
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

bool segment(uint32_t id, int64_t start, uint32_t packets, bool discard = false) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    // Count PCM frames per channel so output buffers may split or combine AUs.
    const uint32_t expected = packets * kSamplesPerAu;
    uint32_t sent = 0, received = 0;
    bool draining = false;
    while (Clock::now() < deadline) {
        if (!draining) {
            Request r = request(sent < expected ? Input : Drain, id);
            if (r.op == Input) {
                r.pts = pts(start, sent);
                r.bytes = sizeof kSilence;
                memcpy(buffer, kSilence, sizeof kSilence);  // Restore the AU on every retry.
            }
            handle(r, buffer);
            if (r.result == Ok) {
                if (r.op == Drain) {
                    draining = true;
                } else {
                    sent += kSamplesPerAu;
                    if (sent == expected) {
                        if (discard) return flush(id);
                        continue;  // Queue EOS with the last AU still pending.
                    }
                }
            } else if (r.result != Again) {
                fprintf(stderr, "%s failed after %u packets, result=%u\n",
                        r.op == Input ? "Input" : "Drain", sent / kSamplesPerAu, r.result);
                return false;
            }
        }
        Request r = output(id);
        if (r.result == Again) {
            usleep(1000);
            continue;
        }
        if (r.result == End && draining && received == expected) {
            printf("Drain OK, End after %u PCM frames\n", received);
            return true;
        }
        if (r.result != Ok) {
            fprintf(stderr, "unexpected Output result=%u sent=%u received=%u expected=%u draining=%d\n",
                    r.result, sent, received, expected, draining);
            return false;
        }
        if (!check_pcm(r, pts(start, received), sent - received)) return false;
        received += r.bytes / kFrameBytes;
    }
    fprintf(stderr, "timeout sent=%u received=%u draining=%d\n", sent, received, draining);
    return false;
}
}  // namespace

int main() {
    using namespace pntvideo;
    Request open = request(Open);
    open.width = kRate;
    open.height = kChannels;
    open.bytes = sizeof kConfig;
    memcpy(buffer, kConfig, sizeof kConfig);
    handle(open, buffer);
    if (open.result != Ok || !(open.id & kAudio)) {
        fprintf(stderr, "AAC Open failed, result=%u id=%#x\n", open.result, open.id);
        return 1;
    }

    // Flush after EOS and again with a pending AU. Resume past 32-bit PTS without resending ASC.
    bool ok = segment(open.id, 1000123, kFirstPackets) && flush(open.id) &&
              segment(open.id, 2000123, 1, true) && segment(open.id, 5000000123, 2);
    Request close = request(Close, open.id);
    handle(close, buffer);
    if (close.result != Ok) fprintf(stderr, "Close failed, result=%u\n", close.result);
    if (!ok || close.result != Ok) return 1;
    puts("PASS audio_codec");
    return 0;
}
