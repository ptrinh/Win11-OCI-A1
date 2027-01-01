// Synchronous Media Foundation H.264 transform. Only Annex B access units and
// packed NV12 pictures cross the Android boundary; guest output can be planar.
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
#include <thread>
#endif
#include "client.hpp"
#include "layout.hpp"
#include "sps.hpp"

extern "C" LONG NTAPI NtFreeVirtualMemory(HANDLE, PVOID*, PSIZE_T, ULONG);

namespace pntvideo {
namespace {
using Microsoft::WRL::ComPtr;

#define CHECK_HR(expr) do { HRESULT result_ = (expr); if (FAILED(result_)) return result_; } while (0)

std::atomic<long> objects{0};

template<class Derived, class Interface>
struct Object : Interface {
    Object() { ++objects; }
    ~Object() { --objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != __uuidof(IUnknown) && iid != __uuidof(Interface)) {
            return E_NOINTERFACE;
        }
        *out = static_cast<Interface*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = --refs;
        if (!n) delete static_cast<Derived*>(this);
        return n;
    }

private:
    std::atomic<ULONG> refs{1};
};

struct Size {
    UINT32 width = 0, height = 0;

    bool operator==(const Size&) const = default;
    DWORD bytes() const {
        const uint64_t pixels = uint64_t(width) * height;
        if ((width | height) & 1 || pixels > kCapacity * 2 / 3) return 0;
        return DWORD(pixels + pixels / 2);
    }
};

// Output can grow to kCapacity on the very call that changes the format.
// Give a retained sample just its picture, without pinning a full receive area.
struct PictureBuffer final : Object<PictureBuffer, IMFMediaBuffer> {
    BYTE* const data = static_cast<BYTE*>(VirtualAlloc(nullptr, kCapacity, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD capacity = kCapacity;
    std::atomic<DWORD> length{0};

    ~PictureBuffer() {
        if (data) VirtualFree(data, 0, MEM_RELEASE);
    }

    // Only while private to the decoder. PocketNT supports releasing the tail
    // of a private allocation. Fall back to a sized copy if that isn't available.
    bool trim(DWORD bytes) {
        if (capacity != kCapacity) return capacity == bytes;  // Retry after a failed delivery.
        static const DWORD page = [] {
            SYSTEM_INFO info{};
            GetSystemInfo(&info);
            return info.dwPageSize;
        }();
        const DWORD keep = (bytes + page - 1) & ~(page - 1);
        if (keep < bytes || keep > kCapacity) return false;
        void* tail = data + keep;
        SIZE_T size = kCapacity - keep;
        if (size && NtFreeVirtualMemory(GetCurrentProcess(), &tail, &size, MEM_RELEASE) < 0) return false;
        capacity = bytes;
        length = bytes;
        return true;
    }

    HRESULT STDMETHODCALLTYPE Lock(BYTE** out, DWORD* maximum, DWORD* current) override {
        if (!out) return E_POINTER;
        *out = data;
        if (maximum) *maximum = capacity;
        if (current) *current = length;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Unlock() override { return S_OK; }  // Stable until the last Release.
    HRESULT STDMETHODCALLTYPE GetCurrentLength(DWORD* out) override {
        if (!out) return E_POINTER;
        *out = length;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurrentLength(DWORD bytes) override {
        if (bytes > capacity) return E_INVALIDARG;
        length = bytes;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMaxLength(DWORD* out) override {
        if (!out) return E_POINTER;
        *out = capacity;
        return S_OK;
    }
};

HRESULT copy_type(IMFMediaType* type, IMFMediaType** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!type) return MF_E_TRANSFORM_TYPE_NOT_SET;
    ComPtr<IMFMediaType> copy;
    CHECK_HR(MFCreateMediaType(&copy));
    CHECK_HR(type->CopyAllItems(copy.Get()));
    *out = copy.Detach();
    return S_OK;
}

bool video_type(IMFMediaType* type, GUID& subtype) {
    GUID major;
    return SUCCEEDED(type->GetGUID(MF_MT_MAJOR_TYPE, &major)) && major == MFMediaType_Video &&
           SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE, &subtype));
}

HRESULT sequence_header(IMFMediaType* type, std::vector<uint8_t>& config, unsigned& length) {
    UINT32 n = 0;
    HRESULT hr = type->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &n);
    if (hr == MF_E_ATTRIBUTENOTFOUND || (SUCCEEDED(hr) && !n)) return S_OK;  // in-band SPS/PPS
    if (FAILED(hr) || n > kCapacity) return MF_E_INVALIDMEDIATYPE;
    std::vector<uint8_t> header(n);
    CHECK_HR(type->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, header.data(), n, &n));
    if (avcc_header(header.data(), n, config, length)) return S_OK;
    // MPEG2VIDEOINFO can also contain just the length-prefixed parameter sets.
    if (annex_b(header.data(), n, config, 2) || annex_b(header.data(), n, config, 4)) return S_OK;
    return MF_E_INVALIDMEDIATYPE;
}

// Standalone SPS/PPS packets do not produce a frame. Stop at the first VCL NAL
// so we don't scan a whole picture to identify an unmarked IDR.
unsigned first_slice(const std::vector<uint8_t>& packet) {
    for (size_t i = 3; i < packet.size(); ++i) {
        if (packet[i - 1] != 1 || packet[i - 2] || packet[i - 3]) continue;
        unsigned kind = packet[i] & 31;
        if ((kind >= 1 && kind <= 5) || (kind >= 19 && kind <= 21)) return kind;
    }
    return 0;
}

const GUID& video_subtype(layout::Format format) {
    if (format == layout::Format::YV12) return MFVideoFormat_YV12;
    if (format == layout::Format::IYUV) return MFVideoFormat_IYUV;
    return MFVideoFormat_NV12;
}

bool video_format(REFGUID subtype, layout::Format& format) {
    if (subtype == MFVideoFormat_NV12) format = layout::Format::NV12;
    else if (subtype == MFVideoFormat_YV12) format = layout::Format::YV12;
    else if (subtype == MFVideoFormat_IYUV) format = layout::Format::IYUV;
    else return false;
    return true;
}

bool output_layout(Size visible, layout::Format format, int32_t stride, layout::Layout& out) {
    return visible.bytes() && layout::make(format, visible.width, visible.height, stride, out, kCapacity);
}

bool video_u32(IMFMediaType* type, REFGUID key, UINT32 fallback, UINT32& value) {
    HRESULT hr = type->GetUINT32(key, &value);
    if (hr == MF_E_ATTRIBUTENOTFOUND) { value = fallback; return true; }
    return SUCCEEDED(hr);
}

HRESULT set_video_layout(IMFMediaType* type, const layout::Layout& image) {
    CHECK_HR(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    CHECK_HR(type->SetGUID(MF_MT_SUBTYPE, video_subtype(image.format)));
    CHECK_HR(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, image.storage_width, image.storage_height));
    CHECK_HR(type->SetUINT32(MF_MT_DEFAULT_STRIDE, uint32_t(image.stride)));
    CHECK_HR(type->SetUINT32(MF_MT_SAMPLE_SIZE, DWORD(image.bytes)));
    CHECK_HR(type->SetUINT32(MF_MT_COMPRESSED, FALSE));
    CHECK_HR(type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE));
    CHECK_HR(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
    MFVideoArea area{};
    area.Area.cx = LONG(image.width);
    area.Area.cy = LONG(image.height);
    CHECK_HR(type->SetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<const BYTE*>(&area), sizeof area));
    CHECK_HR(type->SetBlob(MF_MT_GEOMETRIC_APERTURE, reinterpret_cast<const BYTE*>(&area), sizeof area));
    CHECK_HR(type->SetUINT32(MF_MT_PAN_SCAN_ENABLED, FALSE));
    return S_OK;
}

HRESULT video_output_type(IMFMediaType* input, const layout::Layout& image, IMFMediaType** out) {
    ComPtr<IMFMediaType> type;
    CHECK_HR(MFCreateMediaType(&type));
    CHECK_HR(set_video_layout(type.Get(), image));
    CHECK_HR(type->SetUINT32(MF_MT_INTERLACE_MODE, MFGetAttributeUINT32(input, MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)));
    CHECK_HR(type->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, MFGetAttributeUINT64(input, MF_MT_PIXEL_ASPECT_RATIO, PackSize(1, 1))));
    UINT64 rate;
    if (SUCCEEDED(input->GetUINT64(MF_MT_FRAME_RATE, &rate))) CHECK_HR(type->SetUINT64(MF_MT_FRAME_RATE, rate));
    for (const GUID* key : {&MF_MT_VIDEO_PRIMARIES, &MF_MT_TRANSFER_FUNCTION, &MF_MT_YUV_MATRIX, &MF_MT_VIDEO_NOMINAL_RANGE,
                            &MF_MT_VIDEO_CHROMA_SITING, &MF_MT_VIDEO_LIGHTING, &MF_MT_VIDEO_ROTATION}) {
        UINT32 value;
        if (SUCCEEDED(input->GetUINT32(*key, &value))) CHECK_HR(type->SetUINT32(*key, value));
    }
    // The host already cropped the decoded picture. Its old coded-space crop
    // must not be copied onto our newly padded output allocation.
    *out = type.Detach();
    return S_OK;
}

struct Decoder final : Object<Decoder, IMFTransform> {
#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
    friend int video_mft_layout_regression();
#endif
    ~Decoder() { close(); }

    HRESULT initialize() {
        CHECK_HR(MFCreateAttributes(&attributes_, 5));
        CHECK_HR(MFCreateAttributes(&input_attributes_, 1));
        CHECK_HR(MFCreateAttributes(&output_attributes_, 1));
        CHECK_HR(attributes_->SetUINT32(MF_TRANSFORM_ASYNC, FALSE));
        CHECK_HR(attributes_->SetUINT32(MF_SA_D3D_AWARE, FALSE));
        CHECK_HR(attributes_->SetUINT32(MF_SA_D3D11_AWARE, FALSE));
        CHECK_HR(attributes_->SetGUID(MF_TRANSFORM_CATEGORY_Attribute, MFT_CATEGORY_VIDEO_DECODER));
        return attributes_->SetGUID(MFT_TRANSFORM_CLSID_Attribute, CLSID_CMSH264DecoderMFT);
    }

    HRESULT STDMETHODCALLTYPE GetStreamLimits(DWORD* min_in, DWORD* max_in, DWORD* min_out, DWORD* max_out) override {
        if (!min_in || !max_in || !min_out || !max_out) return E_POINTER;
        *min_in = *max_in = *min_out = *max_out = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamCount(DWORD* inputs, DWORD* outputs) override {
        if (!inputs || !outputs) return E_POINTER;
        *inputs = *outputs = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamIDs(DWORD inputs, DWORD* in, DWORD outputs, DWORD* out) override {
        if (!inputs || !outputs) return MF_E_BUFFERTOOSMALL;
        if (!in || !out) return E_POINTER;
        *in = *out = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetInputStreamInfo(DWORD id, MFT_INPUT_STREAM_INFO* info) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (!info) return E_POINTER;
        *info = {};
        info->dwFlags = MFT_INPUT_STREAM_WHOLE_SAMPLES | MFT_INPUT_STREAM_SINGLE_SAMPLE_PER_BUFFER | MFT_INPUT_STREAM_DOES_NOT_ADDREF;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOutputStreamInfo(DWORD id, MFT_OUTPUT_STREAM_INFO* info) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (!info) return E_POINTER;
        std::lock_guard lock(mutex_);
        *info = {};
        info->dwFlags = MFT_OUTPUT_STREAM_WHOLE_SAMPLES | MFT_OUTPUT_STREAM_SINGLE_SAMPLE_PER_BUFFER |
                        MFT_OUTPUT_STREAM_FIXED_SAMPLE_SIZE | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES;
        layout::Layout image;
        info->cbSize = effective_layout(image) ? DWORD(image.bytes) : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAttributes(IMFAttributes** out) override {
        return out ? attributes_.CopyTo(out) : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE GetInputStreamAttributes(DWORD id, IMFAttributes** out) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        return out ? input_attributes_.CopyTo(out) : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE GetOutputStreamAttributes(DWORD id, IMFAttributes** out) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        return out ? output_attributes_.CopyTo(out) : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE DeleteInputStream(DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE AddInputStreams(DWORD, DWORD*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE GetInputAvailableType(DWORD id, DWORD index, IMFMediaType** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (index > 1) return MF_E_NO_MORE_TYPES;
        ComPtr<IMFMediaType> type;
        CHECK_HR(MFCreateMediaType(&type));
        CHECK_HR(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        CHECK_HR(type->SetGUID(MF_MT_SUBTYPE, index ? MFVideoFormat_H264_ES : MFVideoFormat_H264));
        CHECK_HR(type->SetUINT32(MF_MT_COMPRESSED, TRUE));
        *out = type.Detach();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOutputAvailableType(DWORD id, DWORD index, IMFMediaType** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard lock(mutex_);
        if (!input_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        constexpr layout::Format formats[] = {layout::Format::NV12, layout::Format::YV12, layout::Format::IYUV};
        if (index >= 3) return MF_E_NO_MORE_TYPES;
        layout::Layout image;
        if (!output_layout(size_, formats[index], 0, image)) return MF_E_INVALIDMEDIATYPE;
        return video_output_type(input_.Get(), image, out);
    }

    HRESULT STDMETHODCALLTYPE SetInputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (flags & ~MFT_SET_TYPE_TEST_ONLY) return E_INVALIDARG;
        std::lock_guard lock(mutex_);
        Size size;
        unsigned length = 0;
        std::vector<uint8_t> config;
        ComPtr<IMFMediaType> input;
        if (type) {
            GUID subtype;
            if (!video_type(type, subtype) || (subtype != MFVideoFormat_H264 && subtype != MFVideoFormat_H264_ES))
                return MF_E_INVALIDMEDIATYPE;
            // H.264 clients may supply nothing except the subtype. A provisional
            // output type is renegotiated when the first picture arrives.
            if (FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &size.width, &size.height)) || (!size.width && !size.height))
                size = {1920, 1080};
            if (!size.bytes()) return MF_E_INVALIDMEDIATYPE;
            CHECK_HR(sequence_header(type, config, length));
            sps_size(config.data(), config.size(), size.width, size.height);
            if (!size.bytes()) return MF_E_INVALIDMEDIATYPE;
            layout::Layout image;
            if (!output_layout(size, layout::Format::NV12, 0, image)) return MF_E_INVALIDMEDIATYPE;
        }
        if (flags & MFT_SET_TYPE_TEST_ONLY) return S_OK;
        if (frame_.bytes || !times_.empty() || drain_ != DrainState::Idle)
            return MF_E_TRANSFORM_CANNOT_CHANGE_MEDIATYPE_WHILE_PROCESSING;
        if (type) CHECK_HR(copy_type(type, &input));
        ComPtr<IMFMediaType> output;
        if (type && output_ && size.width == output_layout_.width && size.height == output_layout_.height)
            CHECK_HR(video_output_type(input.Get(), output_layout_, &output));
        close();
        output_ = std::move(output);
        if (!output_) output_layout_ = {};
        input_ = std::move(input);
        size_ = size;
        format_change_ = output_ && !output_matches_size();
        config_ = std::move(config);
        length_ = length;
        stopped_ = false;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetOutputType(DWORD id, IMFMediaType* type, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (flags & ~MFT_SET_TYPE_TEST_ONLY) return E_INVALIDARG;
        std::lock_guard lock(mutex_);
        if (!type) {
            if (!flags) {
                output_.Reset();
                output_layout_ = {};
                interrupt();
            }
            return S_OK;
        }
        if (!input_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        GUID subtype;
        layout::Format format;
        if (!video_type(type, subtype) || !video_format(subtype, format)) return MF_E_INVALIDMEDIATYPE;
        layout::Layout image;
        if (!output_layout(size_, format, 0, image)) return MF_E_INVALIDMEDIATYPE;
        UINT32 stride_bits;
        if (!video_u32(type, MF_MT_DEFAULT_STRIDE, uint32_t(image.stride), stride_bits)) return MF_E_INVALIDMEDIATYPE;
        int32_t stride;
        std::memcpy(&stride, &stride_bits, sizeof stride);
        if (!stride || !output_layout(size_, format, stride, image)) return MF_E_INVALIDMEDIATYPE;
        const UINT64 dims = PackSize(image.storage_width, image.storage_height);
        UINT64 frame_size = dims;
        HRESULT frame_hr = type->GetUINT64(MF_MT_FRAME_SIZE, &frame_size);
        if (frame_hr == MF_E_ATTRIBUTENOTFOUND) frame_size = dims;
        UINT32 bytes, compressed, fixed, pan;
        if ((FAILED(frame_hr) && frame_hr != MF_E_ATTRIBUTENOTFOUND) || frame_size != dims ||
            !video_u32(type, MF_MT_SAMPLE_SIZE, DWORD(image.bytes), bytes) || bytes != image.bytes ||
            !video_u32(type, MF_MT_COMPRESSED, FALSE, compressed) || compressed ||
            !video_u32(type, MF_MT_FIXED_SIZE_SAMPLES, TRUE, fixed) || !fixed ||
            !video_u32(type, MF_MT_PAN_SCAN_ENABLED, FALSE, pan) || pan)
            return MF_E_INVALIDMEDIATYPE;
        for (const GUID* key : {&MF_MT_MINIMUM_DISPLAY_APERTURE, &MF_MT_GEOMETRIC_APERTURE, &MF_MT_PAN_SCAN_APERTURE}) {
            MFVideoArea area{};
            UINT32 bytes = 0;
            HRESULT hr = type->GetBlobSize(*key, &bytes);
            if (hr == MF_E_ATTRIBUTENOTFOUND) continue;
            if (FAILED(hr) || bytes != sizeof area ||
                FAILED(type->GetBlob(*key, reinterpret_cast<BYTE*>(&area), sizeof area, &bytes)) ||
                bytes != sizeof area ||
                area.OffsetX.value || area.OffsetX.fract || area.OffsetY.value || area.OffsetY.fract ||
                area.Area.cx != LONG(image.width) || area.Area.cy != LONG(image.height)) return MF_E_INVALIDMEDIATYPE;
        }
        if (flags & MFT_SET_TYPE_TEST_ONLY) return S_OK;
        ComPtr<IMFMediaType> output;
        CHECK_HR(video_output_type(input_.Get(), image, &output));
        CHECK_HR(type->CopyAllItems(output.Get()));
        CHECK_HR(set_video_layout(output.Get(), image));
        output_ = std::move(output);
        output_layout_ = image;
        format_change_ = false;
        interrupt();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetInputCurrentType(DWORD id, IMFMediaType** out) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard lock(mutex_);
        return copy_type(input_.Get(), out);
    }
    HRESULT STDMETHODCALLTYPE GetOutputCurrentType(DWORD id, IMFMediaType** out) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        std::lock_guard lock(mutex_);
        return copy_type(output_.Get(), out);
    }
    HRESULT STDMETHODCALLTYPE GetInputStatus(DWORD id, DWORD* flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (!flags) return E_POINTER;
        std::lock_guard lock(mutex_);
        if (blocked_ && output_ && !stopped_) CHECK_HR(poll());
        *flags = input_ && output_ && accepting() ? MFT_INPUT_STATUS_ACCEPT_DATA : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOutputStatus(DWORD* flags) override {
        if (!flags) return E_POINTER;
        std::lock_guard lock(mutex_);
        *flags = 0;
        if (input_ && output_ && !stopped_) {
            CHECK_HR(poll());
            if (frame_.bytes) *flags = MFT_OUTPUT_STATUS_SAMPLE_READY;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetOutputBounds(LONGLONG, LONGLONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ProcessEvent(DWORD id, IMFMediaEvent* event) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        return event ? E_NOTIMPL : E_POINTER;
    }

    HRESULT STDMETHODCALLTYPE ProcessMessage(MFT_MESSAGE_TYPE message, ULONG_PTR param) override {
        std::lock_guard lock(mutex_);
        switch (message) {
            case MFT_MESSAGE_COMMAND_DRAIN:
                if (drain_ != DrainState::Idle) return S_OK;
                if (!session_) {
                    drain_ = DrainState::Finished;
                    changed_.notify_all();
                    return S_OK;
                }
                drain_ = DrainState::Pending;
                changed_.notify_all();
                return queue_eos();
            case MFT_MESSAGE_COMMAND_FLUSH:
            case MFT_MESSAGE_COMMAND_FLUSH_OUTPUT_STREAM:
                return flush();
            case MFT_MESSAGE_NOTIFY_END_STREAMING:
                close();
                return S_OK;
            case MFT_MESSAGE_NOTIFY_BEGIN_STREAMING:
                stopped_ = false;
                interrupt();
                return S_OK;
            case MFT_MESSAGE_NOTIFY_START_OF_STREAM:
                stopped_ = false;
                if (input_ended_ || drain_ != DrainState::Idle) return flush();
                interrupt();
                return S_OK;
            case MFT_MESSAGE_NOTIFY_END_OF_STREAM:
                input_ended_ = true;
                changed_.notify_all();
                return S_OK;
            case MFT_MESSAGE_SET_D3D_MANAGER:
                return param ? E_NOTIMPL : S_OK;
            default:
                return S_OK;
        }
    }

    HRESULT STDMETHODCALLTYPE ProcessInput(DWORD id, IMFSample* sample, DWORD flags) override {
        if (id) return MF_E_INVALIDSTREAMNUMBER;
        if (!sample) return E_POINTER;
        if (flags) return E_INVALIDARG;
        std::unique_lock lock(mutex_);
        if (!input_ || !output_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        if (stopped_) return MF_E_SHUTDOWN;
        if (!accepting()) return MF_E_NOTACCEPTING;
        CHECK_HR(resume_after_drain());
        Activity active{*this, input_busy_};
        const uint64_t epoch = epoch_;

        ComPtr<IMFMediaBuffer> buffer;
        CHECK_HR(sample->ConvertToContiguousBuffer(&buffer));
        BYTE* data;
        DWORD n;
        CHECK_HR(buffer->Lock(&data, nullptr, &n));
        bool valid = annex_b(data, n, packet_, length_);
        CHECK_HR(buffer->Unlock());
        if (!valid || packet_.empty() || packet_.size() > kCapacity) return MF_E_INVALID_STREAM_DATA;

        Time time{};
        if (FAILED(sample->GetSampleTime(&time.pts))) time.pts = next_time_;
        if (FAILED(sample->GetSampleDuration(&time.duration)) || time.duration <= 0) time.duration = frame_duration();
        time.discontinuity = next_discontinuity_ || MFGetAttributeUINT32(sample, MFSampleExtension_Discontinuity, FALSE);
        const unsigned slice = first_slice(packet_);
        bool sync = slice == 5 || MFGetAttributeUINT32(sample, MFSampleExtension_CleanPoint, FALSE) != 0;
        CHECK_HR(open());
        const auto until = Clock::now() + std::chrono::milliseconds(50);
        for (;;) {
            if (stopped_) return MF_E_SHUTDOWN;
            if (epoch != epoch_ || input_ended_ || drain_ != DrainState::Idle) return MF_E_NOTACCEPTING;
            if (!input_ || !output_) return MF_E_TRANSFORM_TYPE_NOT_SET;
            if (frame_.bytes) return MF_E_NOTACCEPTING;
            Request r{.op = Input, .id = session_, .bytes = uint32_t(packet_.size()), .flags = sync ? 1u : 0u,
                      .pts = time.pts / 10, .data = uintptr_t(packet_.data())};
            if (!send(r)) return MF_E_INVALID_STREAM_DATA;
            if (r.result == Ok) {
                blocked_ = false;
                break;
            }
            if (r.result != Again) return E_FAIL;
            blocked_ = true;
            CHECK_HR(poll());
            if (frame_.bytes) return MF_E_NOTACCEPTING;
            if (Clock::now() >= until) return MF_E_NOTACCEPTING;
            // Again did not consume this access unit. Give Codec2 time to
            // return an input slot, releasing the MFT lock while waiting.
            pause(lock, until);
        }
        if (!slice) return S_OK;
        next_discontinuity_ = false;
        // Bound the history for corrupt pictures that produce no output.
        if (times_.size() == 128) times_.pop_front();
        times_.push_back(time);
        if (time.pts <= INT64_MAX - time.duration) next_time_ = time.pts + time.duration;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ProcessOutput(DWORD flags, DWORD count, MFT_OUTPUT_DATA_BUFFER* out, DWORD* status) override {
        if (!out || !status) return E_POINTER;
        *status = 0;
        if (count != 1 || (flags & ~MFT_PROCESS_OUTPUT_DISCARD_WHEN_NO_BUFFER)) return E_INVALIDARG;
        if (out->dwStreamID) return MF_E_INVALIDSTREAMNUMBER;
        out->pEvents = nullptr;
        out->dwStatus = 0;
        std::unique_lock lock(mutex_);
        if (!input_ || !output_) return MF_E_TRANSFORM_TYPE_NOT_SET;
        if (stopped_) return MF_E_SHUTDOWN;
        if (output_busy_) return E_UNEXPECTED;
        Activity active{*this, output_busy_};
        const uint64_t epoch = epoch_;

        if (format_change_ || !output_matches_size()) {
            format_change_ = false;
            output_.Reset();
            output_layout_ = {};
            interrupt();
            out->dwStatus = MFT_OUTPUT_DATA_BUFFER_FORMAT_CHANGE;
            return MF_E_TRANSFORM_STREAM_CHANGE;
        }
        // A synchronous caller takes NEED_MORE_INPUT as the end of drain. Give
        // MediaCodec time to return delayed pictures and then its explicit End.
        const auto until = Clock::now() + std::chrono::seconds(2);
        const auto blocked_until = Clock::now() + std::chrono::milliseconds(50);
        for (;;) {
            if (stopped_) return MF_E_SHUTDOWN;
            if (epoch != epoch_) return MF_E_TRANSFORM_NEED_MORE_INPUT;
            CHECK_HR(poll());
            if (frame_.bytes) break;
            if (drain_ == DrainState::Finished) return MF_E_TRANSFORM_NEED_MORE_INPUT;
            if (drain_ == DrainState::Idle) {
                if (!blocked_ || Clock::now() >= blocked_until) return MF_E_TRANSFORM_NEED_MORE_INPUT;
                pause(lock, blocked_until);
                continue;
            }
            if (Clock::now() >= until) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            pause(lock, until);
        }
        const Size decoded{frame_.width, frame_.height};
        size_ = decoded;
        if (!output_matches_size()) {
            output_.Reset();
            output_layout_ = {};
            interrupt();
            out->dwStatus = MFT_OUTPUT_DATA_BUFFER_FORMAT_CHANGE;
            return MF_E_TRANSFORM_STREAM_CHANGE;
        }
        HRESULT hr = deliver(*out);
        return hr;
    }

private:
    struct Time {
        LONGLONG pts, duration;
        UINT32 discontinuity;
    };
    enum class DrainState { Idle, Pending, Sent, Finished };
    using Clock = std::chrono::steady_clock;
    struct Activity {
        Decoder& owner;
        bool& busy;
        Activity(Decoder& d, bool& value) : owner(d), busy(value) { busy = true; }
        ~Activity() { busy = false; owner.changed_.notify_all(); }
    };

    std::mutex mutex_;
    std::condition_variable changed_;
    uint64_t epoch_ = 0;
    ComPtr<IMFAttributes> attributes_, input_attributes_, output_attributes_;
    ComPtr<IMFMediaType> input_, output_;
    Size size_;
    layout::Layout output_layout_;
    unsigned length_ = 0;
    std::vector<uint8_t> config_, packet_;
    uint32_t session_ = 0;
    DrainState drain_ = DrainState::Idle;
    bool blocked_ = false;
    bool format_change_ = false;
    bool input_busy_ = false, output_busy_ = false;
    bool input_ended_ = false, stopped_ = false;  // input_ended_ is explicit NOTIFY_END_OF_STREAM only.
    bool next_discontinuity_ = false;
    std::deque<Time> times_;
    LONGLONG next_time_ = 0;
    Request frame_;
    ComPtr<PictureBuffer> pixels_;
#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
    bool (*test_transport_)(void*, Request&) = nullptr;
    void* test_context_ = nullptr;
#endif

    bool accepting() const {
        // A previous Again is only a hint: a free input slot can arrive before
        // any output picture. ProcessInput performs the bounded retry.
        return !input_busy_ && !frame_.bytes && !stopped_ && !input_ended_ &&
               (drain_ == DrainState::Idle || drain_ == DrainState::Finished);
    }
    bool output_matches_size() const {
        return output_ && output_layout_.width == size_.width && output_layout_.height == size_.height;
    }
    HRESULT resume_after_drain() {
        if (drain_ != DrainState::Finished) return S_OK;
        if (input_ended_) return MF_E_NOTACCEPTING;
        // MediaCodec has received EOS. Flush it before submitting another AU,
        // retaining inferred timestamps but never the old frame history.
        const LONGLONG next = next_time_;
        const HRESULT result = flush();
        next_time_ = next;
        if (FAILED(result)) {
            drain_ = DrainState::Finished;  // Do not submit into a codec still at EOS.
            return result;
        }
        next_discontinuity_ = true;
        return S_OK;
    }
    bool effective_layout(layout::Layout& out) const {
        if (output_) {
            out = output_layout_;
            return out.bytes != 0;
        }
        return output_layout(size_, layout::Format::NV12, 0, out);
    }
    void interrupt() {
        ++epoch_;
        changed_.notify_all();
    }
    void pause(std::unique_lock<std::mutex>& lock, Clock::time_point until) {
        changed_.wait_until(lock, std::min(until, Clock::now() + std::chrono::milliseconds(1)));
    }

    LONGLONG frame_duration() const {
        UINT32 num, den;
        if (SUCCEEDED(MFGetAttributeRatio(input_.Get(), MF_MT_FRAME_RATE, &num, &den)) && num && den)
            return (10000000LL * den + num / 2) / num;
        return 0;
    }

    bool send(Request& r) {
        bool ok;
#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
        if (test_transport_) ok = test_transport_(test_context_, r);
        else
#endif
        ok = call(r);
        if (ok) return true;
        // A codec error retires its ID on the other side of the bridge.
        session_ = 0;
        reset();
        return false;
    }

    HRESULT open() {
        if (session_) return S_OK;
        Size actual = size_;
        sps_size(packet_.data(), packet_.size(), actual.width, actual.height);
        layout::Layout image;
        if (!output_layout(actual, layout::Format::NV12, 0, image)) return MF_E_INVALIDMEDIATYPE;
        Request r{.op = Open, .width = actual.width, .height = actual.height,
                  .bytes = uint32_t(config_.size()), .data = uintptr_t(config_.data())};
        if (!send(r) || r.result != Ok || !r.id) return MF_E_HW_MFT_FAILED_START_STREAMING;
        session_ = r.id;
        size_ = actual;
        format_change_ = output_ && !output_matches_size();
        return S_OK;
    }

    void reset() {
        interrupt();
        // Flush discards frames, not the negotiated type. An SPS-derived size
        // can differ from that type even before the first decoded picture.
        format_change_ = output_ && !output_matches_size();
        drain_ = DrainState::Idle;
        input_ended_ = false;
        blocked_ = false;
        next_discontinuity_ = true;
        frame_ = {};
        times_.clear();
        next_time_ = 0;
    }

    HRESULT flush() {
        reset();
        if (!session_) return S_OK;
        Request r{.op = Flush, .id = session_};
        return send(r) && r.result == Ok ? S_OK : E_FAIL;
    }

    void close() {
        stopped_ = true;
        interrupt();
        if (session_) {
            Request r{.op = Close, .id = session_};
            send(r);
            session_ = 0;
        }
        reset();
        pixels_.Reset();
    }

    HRESULT queue_eos() {
        Request r{.op = Drain, .id = session_};
        if (!send(r)) return E_FAIL;
        if (r.result == Ok) drain_ = DrainState::Sent;
        else if (r.result != Again) return E_FAIL;
        return S_OK;
    }

    // Keep one picture across status queries, type renegotiation and short buffers.
    HRESULT poll() {
        if (frame_.bytes || !session_ || stopped_ || drain_ == DrainState::Finished) return S_OK;
        // Reuse on Again and for caller-provided buffers. A flush can discard
        // a trimmed picture after a failed AddBuffer.
        if (!pixels_ || pixels_.Get()->capacity != kCapacity) {
            pixels_.Reset();
            pixels_.Attach(new (std::nothrow) PictureBuffer);
            if (!pixels_ || !pixels_.Get()->data) {
                pixels_.Reset();
                return E_OUTOFMEMORY;
            }
        }
        Request r{.op = Output, .id = session_, .bytes = kCapacity, .data = uintptr_t(pixels_.Get()->data)};
        if (!send(r)) return E_FAIL;
        if (r.result == Again) {
            if (drain_ == DrainState::Pending) return queue_eos();
            return S_OK;
        }
        if (r.result == End && drain_ == DrainState::Sent) {
            drain_ = DrainState::Finished;
            blocked_ = false;
            changed_.notify_all();
            return S_OK;
        }
        if (r.result != Ok || !r.bytes || r.bytes != Size{r.width, r.height}.bytes()) return MF_E_INVALID_STREAM_DATA;
        frame_ = r;
        blocked_ = false;
        changed_.notify_all();
        return S_OK;
    }

    HRESULT deliver(MFT_OUTPUT_DATA_BUFFER& out) {
        ComPtr<IMFSample> created;
        IMFSample* sample = out.pSample;
        if (!sample) {
            CHECK_HR(MFCreateSample(&created));
            sample = created.Get();
        }
        DWORD count;
        CHECK_HR(sample->GetBufferCount(&count));
        if (count > 1) return E_INVALIDARG;  // One contiguous negotiated image per picture.
        layout::Layout image;
        if (!effective_layout(image) || image.width != frame_.width || image.height != frame_.height)
            return MF_E_INVALIDMEDIATYPE;

        // Match by codec PTS, not submission order. B pictures can be reordered,
        // and a round trip in microseconds would discard the low 100 ns digit.
        auto it = std::find_if(times_.begin(), times_.end(), [this](const Time& t) { return t.pts / 10 == frame_.pts; });
        if (frame_.pts < INT64_MIN / 10 || frame_.pts > INT64_MAX / 10) return MF_E_INVALID_TIMESTAMP;
        Time time = it != times_.end() ? *it : Time{frame_.pts * 10, frame_duration(), 0};

        PictureBuffer* picture = pixels_.Get();
        const bool direct = !count && image.format == layout::Format::NV12 && image.stride > 0 &&
                            image.pitch == frame_.width && image.storage_height == frame_.height &&
                            image.bytes == frame_.bytes && picture->trim(frame_.bytes);
        ComPtr<IMFMediaBuffer> buffer;
        if (!direct) {
            if (count) CHECK_HR(sample->GetBufferByIndex(0, &buffer));
            else CHECK_HR(MFCreateMemoryBuffer(DWORD(image.bytes), &buffer));
            BYTE* dst;
            DWORD capacity;
            CHECK_HR(buffer->Lock(&dst, &capacity, nullptr));
            const bool copied = capacity >= image.bytes &&
                layout::convert_nv12(picture->data, frame_.bytes, dst, capacity, image);
            CHECK_HR(buffer->Unlock());
            if (capacity < image.bytes) return MF_E_BUFFERTOOSMALL;
            if (!copied) return E_FAIL;
            CHECK_HR(buffer->SetCurrentLength(DWORD(image.bytes)));
        }
        CHECK_HR(sample->SetSampleTime(time.pts));
        CHECK_HR(sample->SetSampleDuration(time.duration));
        CHECK_HR(sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE));
        CHECK_HR(sample->SetUINT32(MFSampleExtension_Discontinuity, time.discontinuity));
        // Publish last so a failed delivery leaves the picture private for retry.
        if (!count) {
            CHECK_HR(sample->AddBuffer(direct ? picture : buffer.Get()));
            if (direct) pixels_.Reset();
        }
        if (created) out.pSample = created.Detach();
        if (it != times_.end()) times_.erase(it);
        frame_ = {};
        blocked_ = false;
        changed_.notify_all();
        return S_OK;
    }
};

#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
// Compile this translation unit with client.cpp and the MF import libraries.
// This test supplies decoded NV12 directly: no codec process or device is used.
int video_mft_layout_regression() {
#define VIDEO_EXPECT(expr) do { if (!(expr)) return __LINE__; } while (0)
    Decoder decoder;
    VIDEO_EXPECT(SUCCEEDED(decoder.initialize()));
    ComPtr<IMFMediaType> input;
    VIDEO_EXPECT(SUCCEEDED(MFCreateMediaType(&input)));
    VIDEO_EXPECT(SUCCEEDED(input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)));
    VIDEO_EXPECT(SUCCEEDED(input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264)));
    VIDEO_EXPECT(SUCCEEDED(MFSetAttributeSize(input.Get(), MF_MT_FRAME_SIZE, 18, 18)));
    VIDEO_EXPECT(SUCCEEDED(MFSetAttributeRatio(input.Get(), MF_MT_FRAME_RATE, 30, 1)));
    VIDEO_EXPECT(SUCCEEDED(decoder.SetInputType(0, input.Get(), 0)));
    const GUID* subtypes[] = {&MFVideoFormat_NV12, &MFVideoFormat_YV12, &MFVideoFormat_IYUV};
    const layout::Format formats[] = {layout::Format::NV12, layout::Format::YV12, layout::Format::IYUV};
    std::vector<uint8_t> source(18 * 18 * 3 / 2);
    for (size_t i = 0; i < 18 * 18; ++i) source[i] = uint8_t(i);
    for (size_t i = 18 * 18; i < source.size(); i += 2) source[i] = 31, source[i + 1] = 197;
    decoder.pixels_.Attach(new (std::nothrow) PictureBuffer);
    VIDEO_EXPECT(decoder.pixels_ && decoder.pixels_.Get()->data);
    for (UINT32 index = 0; index < 3; ++index) {
        ComPtr<IMFMediaType> available;
        VIDEO_EXPECT(SUCCEEDED(decoder.GetOutputAvailableType(0, index, &available)));
        GUID subtype;
        VIDEO_EXPECT(SUCCEEDED(available->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == *subtypes[index]);
        VIDEO_EXPECT(MFGetAttributeUINT64(available.Get(), MF_MT_FRAME_SIZE, 0) == PackSize(32, 32));
        VIDEO_EXPECT(MFGetAttributeUINT32(available.Get(), MF_MT_DEFAULT_STRIDE, 0) == 32);
        for (int32_t stride : {32, -32, 64, -64}) {
            layout::Layout image;
            VIDEO_EXPECT(output_layout({18, 18}, formats[index], stride, image));
            ComPtr<IMFMediaType> selected;
            VIDEO_EXPECT(SUCCEEDED(copy_type(available.Get(), &selected)));
            VIDEO_EXPECT(SUCCEEDED(selected->SetUINT32(MF_MT_DEFAULT_STRIDE, uint32_t(stride))));
            VIDEO_EXPECT(SUCCEEDED(selected->SetUINT32(MF_MT_SAMPLE_SIZE, DWORD(image.bytes))));
            VIDEO_EXPECT(SUCCEEDED(decoder.SetOutputType(0, nullptr, 0)));
            VIDEO_EXPECT(SUCCEEDED(decoder.SetOutputType(0, selected.Get(), MFT_SET_TYPE_TEST_ONLY)));
            ComPtr<IMFMediaType> current;
            VIDEO_EXPECT(decoder.GetOutputCurrentType(0, &current) == MF_E_TRANSFORM_TYPE_NOT_SET);
            VIDEO_EXPECT(SUCCEEDED(decoder.SetOutputType(0, selected.Get(), 0)));
            VIDEO_EXPECT(SUCCEEDED(decoder.GetOutputCurrentType(0, &current)));
            VIDEO_EXPECT(SUCCEEDED(current->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == *subtypes[index]);
            VIDEO_EXPECT(MFGetAttributeUINT32(current.Get(), MF_MT_DEFAULT_STRIDE, 0) == uint32_t(stride));
            VIDEO_EXPECT(MFGetAttributeUINT32(current.Get(), MF_MT_SAMPLE_SIZE, 0) == image.bytes);
            MFVideoArea area{};
            UINT32 area_bytes = 0;
            VIDEO_EXPECT(SUCCEEDED(current->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE,
                reinterpret_cast<BYTE*>(&area), sizeof area, &area_bytes)));
            VIDEO_EXPECT(area_bytes == sizeof area && !area.OffsetX.value && !area.OffsetX.fract &&
                !area.OffsetY.value && !area.OffsetY.fract && area.Area.cx == 18 && area.Area.cy == 18);
            MFT_OUTPUT_STREAM_INFO info{};
            VIDEO_EXPECT(SUCCEEDED(decoder.GetOutputStreamInfo(0, &info)) && info.cbSize == image.bytes);
            std::memcpy(decoder.pixels_.Get()->data, source.data(), source.size());
            decoder.frame_ = {.width = 18, .height = 18, .bytes = uint32_t(source.size()), .pts = 100};
            ComPtr<IMFSample> short_sample;
            ComPtr<IMFMediaBuffer> short_buffer;
            VIDEO_EXPECT(SUCCEEDED(MFCreateSample(&short_sample)));
            VIDEO_EXPECT(SUCCEEDED(MFCreateMemoryBuffer(1, &short_buffer)));
            VIDEO_EXPECT(SUCCEEDED(short_sample->AddBuffer(short_buffer.Get())));
            MFT_OUTPUT_DATA_BUFFER frame{};
            frame.pSample = short_sample.Get();
            DWORD status = 0;
            VIDEO_EXPECT(decoder.ProcessOutput(0, 1, &frame, &status) == MF_E_BUFFERTOOSMALL);
            VIDEO_EXPECT(decoder.frame_.bytes == source.size());
            frame = {};
            VIDEO_EXPECT(SUCCEEDED(decoder.ProcessOutput(0, 1, &frame, &status)));
            ComPtr<IMFSample> sample;
            sample.Attach(frame.pSample);
            VIDEO_EXPECT(sample && !frame.pEvents && !status && !decoder.frame_.bytes);
            ComPtr<IMFMediaBuffer> pixels;
            VIDEO_EXPECT(SUCCEEDED(sample->GetBufferByIndex(0, &pixels)));
            BYTE* data;
            DWORD capacity, bytes;
            VIDEO_EXPECT(SUCCEEDED(pixels->Lock(&data, &capacity, &bytes)));
            std::vector<uint8_t> expected(image.bytes);
            bool correct = bytes == image.bytes && capacity >= bytes &&
                layout::convert_nv12(source.data(), source.size(), expected.data(), expected.size(), image) &&
                !std::memcmp(data, expected.data(), image.bytes);
            VIDEO_EXPECT(SUCCEEDED(pixels->Unlock()));
            VIDEO_EXPECT(correct);
        }
        // Bad sizes and INT_MIN stride must fail without changing the current type.
        VIDEO_EXPECT(SUCCEEDED(available->SetUINT32(MF_MT_SAMPLE_SIZE, 1)));
        VIDEO_EXPECT(decoder.SetOutputType(0, available.Get(), MFT_SET_TYPE_TEST_ONLY) == MF_E_INVALIDMEDIATYPE);
        VIDEO_EXPECT(SUCCEEDED(available->SetUINT32(MF_MT_SAMPLE_SIZE, 1536)));
        VIDEO_EXPECT(SUCCEEDED(available->SetUINT32(MF_MT_DEFAULT_STRIDE, uint32_t(INT32_MIN))));
        VIDEO_EXPECT(decoder.SetOutputType(0, available.Get(), MFT_SET_TYPE_TEST_ONLY) == MF_E_INVALIDMEDIATYPE);
    }
    ComPtr<IMFMediaType> none;
    VIDEO_EXPECT(decoder.GetOutputAvailableType(0, 3, &none) == MF_E_NO_MORE_TYPES && !none);
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0)));
    VIDEO_EXPECT(decoder.drain_ == Decoder::DrainState::Finished);
    VIDEO_EXPECT(!decoder.input_ended_ && decoder.accepting());
    VIDEO_EXPECT(SUCCEEDED(decoder.resume_after_drain()));
    VIDEO_EXPECT(decoder.drain_ == Decoder::DrainState::Idle && decoder.next_discontinuity_);
    VIDEO_EXPECT(SUCCEEDED(decoder.poll()));
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
    VIDEO_EXPECT(decoder.drain_ == Decoder::DrainState::Idle);
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0)));
    VIDEO_EXPECT(decoder.stopped_);
    ComPtr<IMFSample> empty;
    VIDEO_EXPECT(SUCCEEDED(MFCreateSample(&empty)));
    VIDEO_EXPECT(decoder.ProcessInput(0, empty.Get(), 0) == MF_E_SHUTDOWN);
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0)));
    VIDEO_EXPECT(!decoder.stopped_);
    decoder.blocked_ = true;
    VIDEO_EXPECT(decoder.accepting());  // Again with no picture must allow another bounded input attempt.
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0)));
    VIDEO_EXPECT(!decoder.accepting());
    VIDEO_EXPECT(SUCCEEDED(decoder.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
    VIDEO_EXPECT(decoder.accepting());
    struct Transport {
        unsigned opens = 0, flushes = 0, inputs = 0;
        uint32_t width = 0, height = 0;
        bool eos = false, fail_flush = false;
        static bool send(void* context, Request& r) {
            auto& self = *static_cast<Transport*>(context);
            r.result = Ok;
            switch (r.op) {
                case Open:
                    ++self.opens;
                    self.width = r.width, self.height = r.height;
                    self.eos = false;
                    r.id = 7;
                    break;
                case Input:
                    if (self.eos) r.result = Error;
                    else ++self.inputs;
                    break;
                case Drain: self.eos = true; break;
                case Flush:
                    if (self.fail_flush) r.result = Error;
                    else { ++self.flushes; self.eos = false; }
                    break;
                case Output:
                    r.bytes = 0;
                    r.result = self.eos ? End : Again;
                    break;
                case Close: break;
                default: return false;
            }
            return true;
        }
    };
    // Open learns an SPS size before the first frame. Flush must preserve the
    // mismatch against the negotiated layout, even when size_ already agrees.
    for (DWORD index = 0; index < 3; ++index) {
        Transport transport;
        Decoder changed;
        changed.test_transport_ = Transport::send;
        changed.test_context_ = &transport;
        VIDEO_EXPECT(SUCCEEDED(changed.initialize()));
        VIDEO_EXPECT(SUCCEEDED(changed.SetInputType(0, input.Get(), 0)));
        ComPtr<IMFMediaType> selected;
        VIDEO_EXPECT(SUCCEEDED(changed.GetOutputAvailableType(0, index, &selected)));
        VIDEO_EXPECT(SUCCEEDED(changed.SetOutputType(0, selected.Get(), 0)));
        // Existing standalone SPS fixture: visible 640x480.
        changed.packet_ = {0, 0, 0, 1, 0x67, 0x42, 0, 0x28, 0xa4, 0, 0, 3, 2, 0, 0, 6, 0x80, 0xa0, 0x3d, 0x90};
        VIDEO_EXPECT(SUCCEEDED(changed.open()));
        VIDEO_EXPECT(transport.width == 640 && transport.height == 480 && changed.format_change_);
        VIDEO_EXPECT(SUCCEEDED(changed.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
        VIDEO_EXPECT(SUCCEEDED(changed.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
        VIDEO_EXPECT(changed.format_change_ && transport.flushes == 2);
        changed.pixels_.Attach(new (std::nothrow) PictureBuffer);
        VIDEO_EXPECT(changed.pixels_ && changed.pixels_.Get()->data);
        const DWORD bytes = changed.size_.bytes();
        std::memset(changed.pixels_.Get()->data, 128, bytes);
        changed.frame_ = {.width = 640, .height = 480, .bytes = bytes};
        changed.format_change_ = false;  // The negotiated-layout check is independently sufficient.
        MFT_OUTPUT_DATA_BUFFER frame{};
        DWORD status = 0;
        VIDEO_EXPECT(changed.ProcessOutput(0, 1, &frame, &status) == MF_E_TRANSFORM_STREAM_CHANGE);
        VIDEO_EXPECT(frame.dwStatus == MFT_OUTPUT_DATA_BUFFER_FORMAT_CHANGE && changed.frame_.bytes == bytes);
        selected.Reset();
        VIDEO_EXPECT(SUCCEEDED(changed.GetOutputAvailableType(0, index, &selected)));
        VIDEO_EXPECT(SUCCEEDED(changed.SetOutputType(0, selected.Get(), 0)));
        frame = {};
        VIDEO_EXPECT(SUCCEEDED(changed.ProcessOutput(0, 1, &frame, &status)));
        ComPtr<IMFSample> produced;
        produced.Attach(frame.pSample);
        VIDEO_EXPECT(produced && !changed.frame_.bytes);
        // Visible dimensions can change while the 16-aligned storage stays the same.
        changed.size_.width = 638;
        VIDEO_EXPECT(SUCCEEDED(changed.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
        VIDEO_EXPECT(changed.format_change_ && !changed.output_matches_size());
    }
    {
        Transport transport;
        Decoder continuing;
        continuing.test_transport_ = Transport::send;
        continuing.test_context_ = &transport;
        VIDEO_EXPECT(SUCCEEDED(continuing.initialize()));
        VIDEO_EXPECT(SUCCEEDED(continuing.SetInputType(0, input.Get(), 0)));
        ComPtr<IMFMediaType> selected;
        VIDEO_EXPECT(SUCCEEDED(continuing.GetOutputAvailableType(0, 0, &selected)));
        VIDEO_EXPECT(SUCCEEDED(continuing.SetOutputType(0, selected.Get(), 0)));
        ComPtr<IMFSample> compressed;
        ComPtr<IMFMediaBuffer> access_unit;
        VIDEO_EXPECT(SUCCEEDED(MFCreateSample(&compressed)));
        VIDEO_EXPECT(SUCCEEDED(MFCreateMemoryBuffer(6, &access_unit)));
        BYTE* data;
        VIDEO_EXPECT(SUCCEEDED(access_unit->Lock(&data, nullptr, nullptr)));
        const BYTE idr[] = {0, 0, 0, 1, 0x65, 0x88};
        std::memcpy(data, idr, sizeof idr);
        VIDEO_EXPECT(SUCCEEDED(access_unit->Unlock()));
        VIDEO_EXPECT(SUCCEEDED(access_unit->SetCurrentLength(sizeof idr)));
        VIDEO_EXPECT(SUCCEEDED(compressed->AddBuffer(access_unit.Get())));
        VIDEO_EXPECT(SUCCEEDED(compressed->SetSampleTime(900)));
        VIDEO_EXPECT(SUCCEEDED(compressed->SetSampleDuration(300)));
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessInput(0, compressed.Get(), 0)));
        for (unsigned round = 0; round < 2; ++round) {
            VIDEO_EXPECT(SUCCEEDED(continuing.ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0)));
            VIDEO_EXPECT(transport.eos && !continuing.input_ended_);
            VIDEO_EXPECT(continuing.ProcessInput(0, compressed.Get(), 0) == MF_E_NOTACCEPTING);
            MFT_OUTPUT_DATA_BUFFER frame{};
            DWORD status = 0;
            VIDEO_EXPECT(continuing.ProcessOutput(0, 1, &frame, &status) == MF_E_TRANSFORM_NEED_MORE_INPUT);
            VIDEO_EXPECT(continuing.drain_ == Decoder::DrainState::Finished);
            DWORD input_status = 0;
            VIDEO_EXPECT(SUCCEEDED(continuing.GetInputStatus(0, &input_status)));
            VIDEO_EXPECT(input_status == MFT_INPUT_STATUS_ACCEPT_DATA);
            VIDEO_EXPECT(SUCCEEDED(continuing.ProcessInput(0, compressed.Get(), 0)));
            VIDEO_EXPECT(!transport.eos && transport.flushes == round + 1 && transport.inputs == round + 2);
            VIDEO_EXPECT(continuing.times_.size() == 1 && continuing.times_.front().discontinuity);
            VIDEO_EXPECT(!continuing.next_discontinuity_);
        }
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0)));
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0)));
        VIDEO_EXPECT(SUCCEEDED(continuing.poll()));
        VIDEO_EXPECT(continuing.drain_ == Decoder::DrainState::Finished && !continuing.accepting());
        const unsigned sent = transport.inputs;
        VIDEO_EXPECT(continuing.ProcessInput(0, compressed.Get(), 0) == MF_E_NOTACCEPTING && transport.inputs == sent);
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0)));
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessInput(0, compressed.Get(), 0)));
        VIDEO_EXPECT(continuing.times_.back().discontinuity);
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0)));
        VIDEO_EXPECT(SUCCEEDED(continuing.poll()));
        transport.fail_flush = true;
        VIDEO_EXPECT(FAILED(continuing.ProcessInput(0, compressed.Get(), 0)));
        VIDEO_EXPECT(continuing.drain_ == Decoder::DrainState::Finished && transport.eos);
        transport.fail_flush = false;
        VIDEO_EXPECT(SUCCEEDED(continuing.ProcessInput(0, compressed.Get(), 0)));
        VIDEO_EXPECT(!transport.eos && continuing.times_.back().discontinuity);
    }
    {
        std::unique_lock lock(decoder.mutex_);
        bool acquired = false;
        std::thread control([&] {
            decoder.ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
            std::lock_guard guard(decoder.mutex_);
            acquired = true;
            decoder.changed_.notify_all();
        });
        // The control thread can take the MFT lock while this waiter is asleep.
        const auto until = Decoder::Clock::now() + std::chrono::seconds(1);
        while (!acquired && Decoder::Clock::now() < until) decoder.pause(lock, until);
        const bool interrupted = acquired;
        lock.unlock();
        control.join();
        VIDEO_EXPECT(interrupted && decoder.stopped_);
    }
#undef VIDEO_EXPECT
    return 0;
}
#endif

#include "aac.hpp"

struct Factory final : Object<Factory, IClassFactory> {
    bool audio;
    explicit Factory(bool aac) : audio(aac) {}
    template<class T>
    static HRESULT create(REFIID iid, void** out) {
        auto* decoder = new (std::nothrow) T;
        if (!decoder) return E_OUTOFMEMORY;
        HRESULT hr = decoder->initialize();
        if (SUCCEEDED(hr)) hr = decoder->QueryInterface(iid, out);
        decoder->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        if (!available(audio ? kAudio : 0)) return CLASS_E_CLASSNOTAVAILABLE;
        return audio ? create<AudioDecoder>(iid, out) : create<Decoder>(iid, out);
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        lock ? ++objects : --objects;
        return S_OK;
    }
};
}  // namespace

extern "C" HRESULT WINAPI PntGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != CLSID_CMSH264DecoderMFT && clsid != CLSID_CMSAACDecMFT) return CLASS_E_CLASSNOTAVAILABLE;
    const bool audio = clsid == CLSID_CMSAACDecMFT;
    // Manual LoadLibrary/DllGetClassObject must obey the same platform gate
    // as the kernel's scoped decoder redirection. No stream is opened here.
    if (!available(audio ? kAudio : 0)) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) Factory(audio);
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}

extern "C" HRESULT WINAPI PntCanUnloadNow() { return objects ? S_FALSE : S_OK; }
}  // namespace pntvideo

#ifdef PNT_VIDEO_MFT_LAYOUT_TEST
int main() {
    if (FAILED(MFStartup(MF_VERSION))) return 1;
    int result = pntvideo::video_mft_layout_regression();
    MFShutdown();
    return result;
}
#endif
