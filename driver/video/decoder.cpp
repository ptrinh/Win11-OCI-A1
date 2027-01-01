// Android end of the synchronous AVC and AAC bridge. Only handle() owns codec buffers.
#include <android/api-level.h>
#include <dlfcn.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "client.hpp"

namespace pntvideo {
namespace {

#ifdef PNT_VIDEO_TRACE
#define TRACE(...) fprintf(stderr, "[video] " __VA_ARGS__)
#else
#define TRACE(...) ((void)0)
#endif

constexpr char kAvc[] = "video/avc";
constexpr char kAac[] = "audio/mp4a-latm";
constexpr int32_t kI420 = 19, kNV12 = 21, kQcomNV12 = 0x7fa30c00;
constexpr size_t kMaxSets = 128 * 1024;  // per kind, no access units retained

// An SDK check in main is too late if the loader has already bound API-28
// imports. Resolve those entries only after the check; API-21 imports stay linked.
struct NativeApi {
    void* library = nullptr;
    bool (*get_rect)(AMediaFormat*, const char*, int32_t*, int32_t*, int32_t*, int32_t*) = nullptr;
    AMediaFormat* (*get_buffer_format)(AMediaCodec*, size_t) = nullptr;
    const char* crop = "crop";
#ifdef PNT_VIDEO_TRACE
    media_status_t (*get_name)(AMediaCodec*, char**) = nullptr;
    void (*release_name)(AMediaCodec*, char*) = nullptr;
#endif
};

const NativeApi& native_api() {
    static const NativeApi api = [] {
        NativeApi out;
        if (android_get_device_api_level() < 28) return out;
        void* library = dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
        if (!library) return out;
        out.get_rect = reinterpret_cast<decltype(out.get_rect)>(dlsym(library, "AMediaFormat_getRect"));
        out.get_buffer_format = reinterpret_cast<decltype(out.get_buffer_format)>(dlsym(library, "AMediaCodec_getBufferFormat"));
        if (!out.get_rect || !out.get_buffer_format) {
            dlclose(library);
            return NativeApi{};
        }
        auto* crop = reinterpret_cast<const char* const*>(dlsym(library, "AMEDIAFORMAT_KEY_DISPLAY_CROP"));
        if (crop && *crop) out.crop = *crop;
#ifdef PNT_VIDEO_TRACE
        out.get_name = reinterpret_cast<decltype(out.get_name)>(dlsym(library, "AMediaCodec_getName"));
        out.release_name = reinterpret_cast<decltype(out.release_name)>(dlsym(library, "AMediaCodec_releaseName"));
#endif
        out.library = library;  // Retain code and key pointers until process exit.
        return out;
    }();
    return api;
}

// Standalone native processes have no app runtime to start Binder. Codec2
// needs its callbacks serviced to return input slots and deliver output.
bool start_binder_pool() {
    // The platform exports this entry point outside the NDK link stubs.
    void* lib = dlopen("libbinder_ndk.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
    auto start = reinterpret_cast<void (*)()>(dlsym(lib, "ABinderProcess_startThreadPool"));
    if (!start) {
        dlclose(lib);
        return false;
    }
    start();  // Keep the library loaded for the lifetime of the pool.
    return true;
}

bool fits_nv12(uint32_t width, uint32_t height) {
    return width && height && !((width | height) & 1) &&
           uint64_t(width) * height <= kCapacity * 2 / 3;
}

// Return the first byte after either length of Annex B prefix.
const uint8_t* next_nal(const uint8_t* p, const uint8_t* end) {
    while (end - p >= 3) {
        if (!p[0] && !p[1] && p[2] == 1) return p + 3;
        ++p;
    }
    return end;
}

struct Headers {
    std::vector<uint8_t> sps, pps;

    bool empty() const { return sps.empty() && pps.empty(); }
    bool complete() const { return !sps.empty() && !pps.empty(); }

    bool parse(const uint8_t* data, size_t size, bool& picture) {
        const uint8_t* end = data + size;
        const uint8_t* nal = data;
        while (nal < end && !*nal) ++nal;
        if (nal - data < 2 || end - nal < 2 || *nal != 1) return false;
        ++nal;
        while (nal < end) {
            unsigned type = *nal & 31;
            if (*nal & 0x80) return false;
            // Stop at the first slice, without walking the compressed picture.
            if ((type >= 1 && type <= 5) || type == 19 || type == 20 || type == 21) {
                picture = true;
                break;
            }
            const uint8_t* next = next_nal(nal, end);
            if (type == 7 || type == 8) {
                const uint8_t* limit = next == end ? end : next - 3;
                while (limit > nal && !limit[-1]) --limit;
                size_t bytes = size_t(limit - nal);
                auto& sets = type == 7 ? sps : pps;
                if (bytes < 2 || bytes + 4 > kMaxSets - sets.size()) return false;
                sets.insert(sets.end(), {0, 0, 0, 1});
                sets.insert(sets.end(), nal, limit);
            }
            nal = next;
        }
        return true;
    }

    void update(Headers& newer) {
        if (!newer.sps.empty()) sps.swap(newer.sps);
        if (!newer.pps.empty()) pps.swap(newer.pps);
    }
};

struct Layout {
    int32_t color = 0;
    size_t stride = 0, slice = 0, left = 0, top = 0;
    uint32_t width = 0, height = 0;

    bool read(AMediaFormat* format) {
        int32_t w = 0, h = 0;
        if (!AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_WIDTH, &w) || w <= 0 ||
            !AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_HEIGHT, &h) || h <= 0 ||
            !AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_COLOR_FORMAT, &color)) return false;
        int32_t pitch = 0, rows = 0;
        AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_STRIDE, &pitch);
        AMediaFormat_getInt32(format, "slice-height", &rows);
        if (!pitch) pitch = w;
        if (!rows) rows = h;
        int32_t x = 0, y = 0, right = w - 1, bottom = h - 1;
        const auto& api = native_api();
        if (!api.get_rect) return false;
        if (!api.get_rect(format, api.crop, &x, &y, &right, &bottom) &&
            !api.get_rect(format, "crop", &x, &y, &right, &bottom)) {
            AMediaFormat_getInt32(format, "crop-left", &x);
            AMediaFormat_getInt32(format, "crop-top", &y);
            AMediaFormat_getInt32(format, "crop-right", &right);
            AMediaFormat_getInt32(format, "crop-bottom", &bottom);
        }
        if (x < 0 || y < 0 || right < x || bottom < y || right >= w || bottom >= h ||
            ((x | y) & 1) || pitch < w || rows < h) return false;
        stride = size_t(pitch);
        slice = size_t(rows);
        left = size_t(x);
        top = size_t(y);
        width = uint32_t(right - x + 1);
        height = uint32_t(bottom - y + 1);
        // Flexible and tiled formats alone do not identify a linear UV layout.
        return fits_nv12(width, height) && (color == kNV12 || color == kI420 || color == kQcomNV12);
    }

    bool copy(const uint8_t* src, size_t offset, size_t available, uint8_t* dst, Request& r) const {
        const size_t pixels = size_t(width) * height;
        const size_t bytes = pixels + pixels / 2;
        if (bytes > r.bytes) return false;

        // Plane starts depend on the allocation, not the visible rectangle.
        const size_t ySize = stride * slice;
        const size_t y = top * stride + left;
        const bool planar = color == kI420;
        const size_t cStride = planar ? (stride + 1) / 2 : stride;
        const size_t cSize = cStride * ((slice + 1) / 2);
        const size_t u = ySize + top / 2 * cStride + (planar ? left / 2 : left);
        const size_t last = u + (planar ? cSize : 0) + (height / 2 - 1) * cStride;
        const size_t required = last + (planar ? width / 2 : width);
        // Older codecs can report the origin of the crop itself as BufferInfo.offset.
        // Accept that interpretation only if the usual one cannot fit the valid range.
        if (required <= available) src += offset;
        else if (offset != y || required > offset + available) return false;

        // Contiguous NV12 needs one copy. Keep the visible rows separate for
        // cropped, padded and planar pictures, after the same bounds checks.
        if (!planar && stride == width && u == y + pixels) {
            memcpy(dst, src + y, bytes);
            r.width = width;
            r.height = height;
            r.bytes = static_cast<uint32_t>(bytes);
            return true;
        }
        for (size_t row = 0; row < height; ++row)
            memcpy(dst + row * width, src + y + row * stride, width);
        for (size_t row = 0; row < height / 2; ++row) {
            const uint8_t* line = src + u + row * cStride;
            uint8_t* uv = dst + pixels + row * width;
            if (!planar) {
                memcpy(uv, line, width);
            } else {
                for (size_t x = 0; x < width / 2; ++x) {
                    uv[2 * x] = line[x];
                    uv[2 * x + 1] = line[cSize + x];
                }
            }
        }
        r.width = width;
        r.height = height;
        r.bytes = static_cast<uint32_t>(bytes);
        return true;
    }
};

struct Decoder {
    uint32_t id = 0;
    AMediaCodec* codec = nullptr;
    Headers headers;
    std::vector<uint8_t> asc;
    Layout layout;
    bool needHeaders = false, draining = false, ended = false;
    unsigned idle = 0;

    ~Decoder() { close(); }

    void close() {
        if (codec) {
            AMediaCodec_stop(codec);
            AMediaCodec_delete(codec);
            codec = nullptr;
        }
        headers = {};
        asc.clear();
        id = 0;
    }

    void reset() {
        layout = {};
        draining = ended = false;
        idle = 0;
        needHeaders = true;
    }

    bool start(AMediaFormat* format, int32_t color, const char* name = nullptr) {
        const char* mime = asc.empty() ? kAvc : kAac;
        AMediaCodec* candidate = name ? AMediaCodec_createCodecByName(name) : AMediaCodec_createDecoderByType(mime);
        if (!candidate) return false;
        if (color) AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_COLOR_FORMAT, color);
        media_status_t status = AMediaCodec_configure(candidate, format, nullptr, nullptr, 0);
        if (status == AMEDIA_OK) status = AMediaCodec_start(candidate);
        if (status != AMEDIA_OK) {
            TRACE("cannot start %s color=%d status=%d\n", name ? name : mime, color, int(status));
            AMediaCodec_delete(candidate);
            return false;
        }
        codec = candidate;
#ifdef PNT_VIDEO_TRACE
        char* component = nullptr;
        const auto& api = native_api();
        if (api.get_name && api.release_name && api.get_name(codec, &component) == AMEDIA_OK && component) {
            TRACE("using %s requested color=%d\n", component, color);
            api.release_name(codec, component);
        }
#endif
        return true;
    }

    bool open(const Request& r, const uint8_t* data) {
        if (r.flags & kAudio) {
            if (!audio_format(r.width, r.height) || r.bytes < 2 || r.bytes > 4096) return false;
            asc.assign(data, data + r.bytes);
        } else {
            if (!fits_nv12(r.width, r.height)) return false;
            bool picture = false;
            if (r.bytes && (!headers.parse(data, r.bytes, picture) || picture)) return false;
        }
        static const bool binderStarted = start_binder_pool();
        if (!binderStarted) TRACE("Binder pool startup unavailable, trying MediaCodec directly\n");
        AMediaFormat* format = AMediaFormat_new();
        if (!format) return false;
        if (!asc.empty()) {
            reset();
            AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, kAac);
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, r.width);
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, r.height);
            AMediaFormat_setBuffer(format, "csd-0", asc.data(), asc.size());
            AMediaFormat_setInt32(format, "pcm-encoding", 2);  // ENCODING_PCM_16BIT
            const bool ok = start(format, 0);
            AMediaFormat_delete(format);
            needHeaders = false;
            return ok;
        }
        AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, kAvc);
        AMediaFormat_setInt32(format, "low-latency", 1);
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_WIDTH, int32_t(r.width));
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_HEIGHT, int32_t(r.height));
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE,
                             std::clamp(int32_t(r.width * r.height), 256 << 10, 4 << 20));
        reset();
        if (headers.complete()) {
            AMediaFormat_setBuffer(format, "csd-0", headers.sps.data(), headers.sps.size());
            AMediaFormat_setBuffer(format, "csd-1", headers.pps.data(), headers.pps.size());
            needHeaders = false;
        }
        // Prefer Android's selected decoder. Retry at the same size and bit depth.
        bool ok = start(format, kNV12) || start(format, kI420) ||
                  start(format, kI420, "c2.android.avc.decoder") ||
                  start(format, kI420, "OMX.google.h264.decoder");
        AMediaFormat_delete(format);
        TRACE("open %ux%u csd=%u started=%d\n", r.width, r.height, r.bytes, ok);
        return ok;
    }

    Result queue(const uint8_t* data, size_t bytes, int64_t pts, uint32_t flags,
                 const uint8_t* extra = nullptr, size_t tail = 0) {
        ssize_t slot = AMediaCodec_dequeueInputBuffer(codec, 0);
        if (slot == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return Again;
        if (slot < 0) return Error;
        size_t index = size_t(slot);
        if (bytes || tail) {
            size_t capacity = 0;
            uint8_t* buf = AMediaCodec_getInputBuffer(codec, index, &capacity);
            if (!buf || bytes + tail > capacity) return Error;
            if (bytes) memcpy(buf, data, bytes);
            if (tail) memcpy(buf + bytes, extra, tail);
        }
        auto status = AMediaCodec_queueInputBuffer(codec, index, 0, bytes + tail, uint64_t(pts), flags);
        return status == AMEDIA_OK ? Ok : Error;
    }

    Result input(const Request& r, const uint8_t* data) {
        if (draining || ended) return Error;
        if (!asc.empty()) {
            if (needHeaders) {
                Result result = queue(asc.data(), asc.size(), 0, AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG);
                if (result != Ok) return result;
                needHeaders = false;
            }
            return queue(data, r.bytes, r.pts, 0);
        }
        Headers in;
        bool picture = false;
        if (!in.parse(data, r.bytes, picture)) return Error;
        if (!picture && !in.empty()) {
            // Parameter sets can arrive in distinct packets before the first slice.
            headers.update(in);
            needHeaders = true;
            return Ok;
        }
        if (needHeaders) {
            const auto& sps = in.sps.empty() ? headers.sps : in.sps;
            const auto& pps = in.pps.empty() ? headers.pps : in.pps;
            if (!sps.empty() && !pps.empty()) {
                Result result = queue(sps.data(), sps.size(), 0, AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG,
                                      pps.data(), pps.size());
                if (result != Ok) return result;
                // If the AU itself gets Again, do not enqueue CSD again on retry.
                needHeaders = false;
            }
        }
        uint32_t flags = (r.flags & 1) ? AMEDIACODEC_BUFFER_FLAG_KEY_FRAME : 0;
        Result result = queue(data, r.bytes, r.pts, flags);
        if (result == Ok) headers.update(in);
        return result;
    }

    Result drain() {
        if (draining || ended) return Ok;
        Result result = queue(nullptr, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
        if (result == Ok) draining = true;
        return result;
    }

    bool frame(size_t index, const AMediaCodecBufferInfo& info, Request& r, uint8_t* data) {
        if (!layout.width) {
            AMediaFormat* format = native_api().get_buffer_format(codec, index);
            if (!format) format = AMediaCodec_getOutputFormat(codec);
            if (!format) return false;
            bool valid;
            if (asc.empty()) valid = layout.read(format);
            else {
                int32_t rate = 0, channels = 0, encoding = 2;
                AMediaFormat_getInt32(format, "pcm-encoding", &encoding);
                valid = encoding == 2 && AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate) &&
                        AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels) && audio_format(rate, channels);
                layout.width = rate;
                layout.height = channels;
            }
            AMediaFormat_delete(format);
            TRACE("format %ux%u color=%#x stride=%zu slice=%zu crop=%zu,%zu valid=%d\n",
                  layout.width, layout.height, uint32_t(layout.color), layout.stride, layout.slice,
                  layout.left, layout.top, valid);
            if (!valid) return false;
        }
        size_t capacity = 0;
        const uint8_t* buf = AMediaCodec_getOutputBuffer(codec, index, &capacity);
        if (!buf || info.offset < 0 || size_t(info.offset) > capacity ||
            size_t(info.size) > capacity - size_t(info.offset)) return false;
        r.pts = info.presentationTimeUs;
        if (!asc.empty()) {
            if (uint32_t(info.size) > r.bytes || info.size % (layout.height * 2)) return false;
            r.width = layout.width;
            r.height = layout.height;
            r.bytes = info.size;
            memcpy(data, buf + info.offset, r.bytes);
            return true;
        }
        return layout.copy(buf, size_t(info.offset), size_t(info.size), data, r);
    }

    Result output(Request& r, uint8_t* data) {
        if (ended) return End;
        // Wait at most once per request, even across format changes or empty buffers.
        int64_t wait = draining ? 10000 : 600;
        for (unsigned i = 0; i < 8; ++i) {
            AMediaCodecBufferInfo info{};
            ssize_t slot = AMediaCodec_dequeueOutputBuffer(codec, &info, wait);
            wait = 0;
            if (slot == AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
            if (slot == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                layout = {};
                continue;
            }
            if (slot == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
            if (slot < 0) return Error;
            size_t index = size_t(slot);
            bool picture = info.size > 0 && !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG);
            bool ok = info.size >= 0 && (!picture || frame(index, info, r, data));
            if (AMediaCodec_releaseOutputBuffer(codec, index, false) != AMEDIA_OK || !ok) return Error;
            ended = info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
            if (picture) {
                idle = 0;
                return Ok;  // EOS may be attached to the last picture.
            }
            if (ended) return End;
        }
        // A broken codec must not keep a draining client polling forever.
        if (draining && ++idle >= 100) return Error;
        return Again;
    }
};

Decoder slots[8];  // video plus its audio track, up to four pairs
uint32_t nextId = 0;

Decoder* find(uint32_t id) {
    for (auto& d : slots)
        if (d.id == id) return &d;
    return nullptr;
}

}  // namespace

bool platform_available() {
    return native_api().library != nullptr;
}

void handle(Request& r, uint8_t* data) {
    r.result = Error;
    if (r.magic != kMagic || r.bytes > kCapacity || !platform_available()) return;
    if (r.op == kProbeOperation) {
        if (!r.id && !r.bytes && !r.data && !r.width && !r.height && !r.pts && !(r.flags & ~kAudio)) r.result = Ok;
        return;
    }
    if (!data) return;
    if (r.op == Open) {
        r.id = 0;
        Decoder* d = find(0);
        if (!d) return;
        if (!d->open(r, data)) {
            d->close();
            return;
        }
        do nextId = ((nextId + 1) & ~kAudio) | (r.flags & kAudio); while (!(nextId & ~kAudio) || find(nextId));
        r.id = d->id = nextId;
        r.result = Ok;
        return;
    }
    Decoder* d = r.id ? find(r.id) : nullptr;
    if (!d || ((r.id ^ r.flags) & kAudio)) return;
    switch (r.op) {
        case Input: r.result = d->input(r, data); break;
        case Output:
            r.result = d->output(r, data);
            if (r.result != Ok) {
                r.width = r.height = r.bytes = 0;
                r.pts = 0;
            }
            break;
        case Drain: r.result = d->drain(); break;
        case Flush:
            if (AMediaCodec_flush(d->codec) == AMEDIA_OK) {
                d->reset();
                r.result = Ok;
            }
            break;
        case Close:
            d->close();
            r.result = Ok;
            return;
        default: return;
    }
    if (r.result == Error) {
        TRACE("decoder %u failed op=%u\n", r.id, r.op);
        d->close();  // Also reclaims any input index that could not be queued.
    }
}
}  // namespace pntvideo
