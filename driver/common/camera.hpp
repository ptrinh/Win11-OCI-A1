// How camera frames get from Android to Windows programs. Three parts share this file:
// the Media Foundation camera library (driver/camera, a Windows DLL), the kernel
// (kernel/src/nt/camera.cpp), and the process that has Android's Camera2 NDK
// (driver/camera_host).
//
// A small triple-buffered NV12 ring lives in memory that every process of the session shares
// with the camera daemon. The library talks to the kernel's device \Device\PntCamera; the
// kernel tracks open streams, forwards requests, and copies NV12 frames into guest buffers.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace camera {

constexpr uint32_t kMaxCameras = 4;
constexpr uint32_t kMaxClients = 8;
constexpr uint32_t kMaxWidth = 1280;
constexpr uint32_t kMaxHeight = 720;
constexpr uint32_t kMaxFrameBytes = kMaxWidth * kMaxHeight * 3 / 2;  // tightly-packed NV12
constexpr uint32_t kRingFrames = 3;
constexpr uint32_t kDefaultWidth = 640;
constexpr uint32_t kDefaultHeight = 480;
constexpr uint32_t kDefaultFps = 30;

constexpr uint32_t kFormatNv12 = 1;

constexpr uint32_t kFacingBack = 0;
constexpr uint32_t kFacingFront = 1;
constexpr uint32_t kFacingExternal = 2;

constexpr uint32_t kErrNone = 0;
constexpr uint32_t kErrPermissionDenied = 1;
constexpr uint32_t kErrOpenFailed = 2;
constexpr uint32_t kErrNoCamera = 3;

struct Info {
    char id[32];
    char name[64];  // UTF-8 friendly name, e.g. "Back Camera (Android)"
    uint32_t facing;
    uint32_t width;
    uint32_t height;
    uint32_t fps;
    uint32_t orientation;  // 0, 90, 180, 270
};

struct FrameHeader {
    uint64_t seq;
    uint64_t timestamp_ns;
    uint32_t width;
    uint32_t height;
    uint32_t stride;  // Y plane row stride in bytes (= width for tightly-packed NV12)
    uint32_t format;  // kFormatNv12
    uint32_t bytes;   // valid bytes in payload
    uint32_t cam_index;
};

// What programs are offered, the usual one first. A camera that has another size, or that another program wants in another one, gives
// what it has, and each program's picture is cut from the middle of it.
constexpr struct { uint32_t width, height; } kSizes[] = {{640, 480}, {1280, 720}, {320, 240}};
constexpr uint32_t kSizeCount = sizeof kSizes / sizeof kSizes[0];

inline void fit_nv12(const uint8_t* from, uint32_t fw, uint32_t fh, uint8_t* to, uint32_t w, uint32_t h) {
    // The largest part of it with the shape that is wanted.
    uint32_t cw = fw, ch = fh;
    if (uint64_t(fw) * h > uint64_t(fh) * w) cw = uint32_t(uint64_t(fh) * w / h) & ~1u;
    else ch = uint32_t(uint64_t(fw) * h / w) & ~1u;
    const uint32_t x0 = (fw - cw) / 2 & ~1u, y0 = (fh - ch) / 2 & ~1u;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = from + size_t(y0 + uint64_t(y) * ch / h) * fw + x0;
        for (uint32_t x = 0; x < w; ++x) to[size_t(y) * w + x] = row[uint64_t(x) * cw / w];
    }
    const uint8_t* colors = from + size_t(fw) * fh;
    uint8_t* out = to + size_t(w) * h;
    for (uint32_t y = 0; y < h / 2; ++y) {
        const uint8_t* row = colors + size_t(y0 / 2 + uint64_t(y) * ch / h) * fw + x0;
        for (uint32_t x = 0; x < w / 2; ++x) {
            const uint32_t at = uint32_t(uint64_t(x) * cw / w) * 2;
            out[size_t(y) * w + x * 2] = row[at], out[size_t(y) * w + x * 2 + 1] = row[at + 1];
        }
    }
}

#ifndef _WIN32
}
#include <atomic>
namespace camera {

struct ClientSlot {
    std::atomic<uint32_t> pid;      // owning Windows host pid; 0 if free
    std::atomic<uint32_t> running;  // 1 while this handle has an active stream
    std::atomic<uint32_t> cam;      // selected camera index
    std::atomic<uint32_t> width;
    std::atomic<uint32_t> height;
    std::atomic<uint32_t> fps;
};

struct FrameSlot {
    std::atomic<uint64_t> seq;      // 0 while being written or empty; matches header.seq when ready
    std::atomic<uint64_t> timestamp_ns;
    std::atomic<uint32_t> width;
    std::atomic<uint32_t> height;
    std::atomic<uint32_t> stride;
    std::atomic<uint32_t> format;
    std::atomic<uint32_t> bytes;
    std::atomic<uint32_t> cam_index;
    uint8_t data[kMaxFrameBytes];
};

struct Shared {
    std::atomic<uint32_t> tick;         // incremented on every published frame; waiters wait here
    std::atomic<uint32_t> wake;         // incremented on open/start/stop/enum requests
    std::atomic<uint32_t> alive;        // 1 while pntcamera runs
    std::atomic<uint32_t> wanted;       // 1 when the session host should launch pntcamera
    std::atomic<uint32_t> enum_ready;   // 1 once pntcamera has queried Camera2
    std::atomic<uint32_t> count;        // number of entries in cameras[]
    std::atomic<uint32_t> running;      // 1 while any client stream is running
    std::atomic<uint32_t> active_cam;   // camera index currently requested
    std::atomic<uint32_t> req_width;
    std::atomic<uint32_t> req_height;
    std::atomic<uint32_t> req_fps;
    std::atomic<uint64_t> frame_seq;    // latest completed frame sequence number
    std::atomic<uint32_t> perm_needed;  // 1 when Android CAMERA permission is needed
    std::atomic<uint32_t> last_error;   // kErr*
    Info cameras[kMaxCameras];
    ClientSlot clients[kMaxClients];
};

constexpr uint64_t kHeader = 16384;
static_assert(sizeof(Shared) <= kHeader);
constexpr uint64_t kFrameSlotSize = (sizeof(FrameSlot) + 4095ull) & ~4095ull;
constexpr uint64_t kSize = kHeader + uint64_t(kRingFrames) * kFrameSlotSize;

inline FrameSlot* slot(Shared* s, uint32_t idx) {
    return reinterpret_cast<FrameSlot*>(reinterpret_cast<char*>(s) + kHeader + uint64_t(idx % kRingFrames) * kFrameSlotSize);
}
#endif

// Requests to \Device\PntCamera as control codes: {Request} in, struct or frame out.
constexpr uint32_t code(uint32_t n) { return 0x0022C000 | (n << 2); }
constexpr uint32_t kEnum = code(1);       // EnumResult out
constexpr uint32_t kOpen = code(2);       // Request{cam, width, height, fps} in; starts stream
constexpr uint32_t kStop = code(3);       // stops this handle's stream
constexpr uint32_t kReadFrame = code(4);  // Request{after_seq} in; FrameHeader + NV12 bytes out
constexpr uint32_t kWaitFrame = code(5);  // Request{after_seq} in; waits briefly, then FrameHeader + NV12 bytes out
constexpr uint32_t kStatus = code(6);     // Status out

struct Request {
    uint64_t after_seq;
    uint32_t cam;
    uint32_t width;
    uint32_t height;
    uint32_t fps;
};

struct EnumResult {
    uint32_t count;
    uint32_t alive;
    uint32_t enum_ready;
    uint32_t perm_needed;
    uint32_t last_error;
    uint32_t reserved;
    Info cameras[kMaxCameras];
};

struct Status {
    uint64_t frame_seq;
    uint32_t alive;
    uint32_t running;
    uint32_t active_cam;
    uint32_t width;
    uint32_t height;
    uint32_t fps;
    uint32_t perm_needed;
    uint32_t last_error;
};

}  // namespace camera
