// Synchronous requests from a Windows Media Foundation transform to the Android decoder.
// The kernel copies one payload at a time into a shared, anonymous transfer buffer.
#pragma once
#include <stdint.h>

namespace pntvideo {
constexpr uint32_t kMagic = 0x56444e50;  // PNDV
constexpr uint32_t kCapacity = 16u << 20;
// Audio uses the same operations. Open takes AudioSpecificConfig, rate and
// channel count. Output returns interleaved signed 16-bit PCM and its PTS.
constexpr uint32_t kAudio = 0x80000000u;
constexpr bool audio_format(uint32_t rate, uint32_t channels) {
    return rate >= 7350 && rate <= 192000 && channels >= 1 && channels <= 8;
}
constexpr int kSocket = 3, kMemory = 4;
enum Operation : uint32_t { Probe = 0, Open = 1, Input, Output, Drain, Flush, Close };
enum Result : uint32_t { Ok, Again, End, Error };
struct Request {
    uint32_t magic = kMagic, op = 0, id = 0, result = Error;
    uint32_t width = 0, height = 0, bytes = 0, flags = 0;
    int64_t pts = 0;        // microseconds, signed
    uint64_t data = 0;      // guest address, never passed to Android
};
static_assert(sizeof(Request) == 48);
// Open: width/height and optional Annex B codec configuration, returns nonzero id.
// Input: one Annex B access unit, flags & 1 for sync, Again if not consumed.
// Output: bytes is the destination capacity, returns packed NV12, bytes, width,
// height and pts. Again if the decoder has no picture yet. End after drain.
// Drain queues EOS (Again if busy). Flush resets the decoder for a new segment.
}  // namespace pntvideo
